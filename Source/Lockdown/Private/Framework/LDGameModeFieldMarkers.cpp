#include "Framework/LDGameMode.h"
#include "Core/LDLog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthDirector.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDFieldRewardEvents.h"
#include "World/LDCampDirector.h"

// #198 outer §5 camp markers and map event reward payment. The reveal schedule, draws and claim identity are the pure
// FLDFieldMarkerState / LDFieldMarkers rules keyed to field progress T; this file only drives them: reveals at the
// RespawnsAndWorld boundary while a field segment runs, the claim from the camp owner's committed clearing death
// (DeathsAndRewards), and the expiry at the segment's rest entry. Every map event reward (airdrop excepted, whose drop
// itself waits on the ground) is paid here, retried at later Transactions boundaries while growth refuses it as retryable.

namespace
{
    void LogMarker(const TCHAR* Event, const FLDFieldMarkerState& State, const FLDFieldMarker& Marker, int64 FieldMs)
    {
        const LDFieldMarkers::FCandidate* Camp = State.CampOf(Marker);
        UE_LOG(LogLDWorld, Display, TEXT("LD_MARKER_%s segment=%u kind=%s camp=%s field_t_ms=%lld"), Event, uint32(State.Segment),
            LDFieldMarkers::KindName(Marker.Kind), Camp ? *Camp->CampId.ToString() : TEXT("none"), FieldMs);
    }
}

int64 ALDGameMode::NextFieldMarkerDueMs() const
{
    if (!FieldMarkers.IsActive() || !IsFieldRunning()) { return MAX_int64; }
    const int64 FieldDue = FieldMarkers.NextDueMs(GetFieldNowMs());
    return FieldDue == MAX_int64 ? MAX_int64 : FieldDueAuthorityMs(FieldDue);
}

bool ALDGameMode::AdvanceFieldMarkers(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !FieldMarkers.IsActive())
    {
        Error = TEXT("The camp marker schedule requires the current RespawnsAndWorld permit and an active schedule.");
        return false;
    }
    if (!IsFieldRunning()) { return true; }
    const int64 FieldMs = GetFieldNowMs();
    TArray<FLDFieldMarker> Revealed, Expired;
    if (FieldMarkers.Advance(FieldMs, Revealed, Expired))
    {
        for (const FLDFieldMarker& Marker : Expired) { LogMarker(TEXT("EXPIRE"), FieldMarkers, Marker, FieldMs); }
        for (const FLDFieldMarker& Marker : Revealed) { LogMarker(TEXT("REVEAL"), FieldMarkers, Marker, FieldMs); }
        bPublicMatchDirty = true;
    }
    // D3: the personal commissions come with the same reveal.
    AdvanceFieldCommissions(FieldMs);
    return true;
}

uint8 ALDGameMode::CampAvailability(FName CampId) const
{
    const FLDCampMatchState* State = Camps ? &Camps->GetState() : nullptr;
    const FLDCampRoster* Roster = State && State->IsActive() ? State->GetRoster() : nullptr;
    const FLDCampGroupState* Camp = Roster ? State->FindCamp(Roster->FindCamp(CampId)) : nullptr;
    if (!Camp || Camp->Members.ContainsByPredicate([](const FLDCampMemberState& Member) { return Member.bAlive; })) { return 0; }
    // A full clear with no respawn pending (one inside this segment's last stretch) stays empty for the segment.
    return Camp->bRespawnPending ? 1 : 2;
}

TArray<FName> ALDGameMode::MarkedCampIds() const
{
    TArray<FName> Out;
    for (const FLDFieldMarker* Marker : {&FieldMarkers.High, &FieldMarkers.Elite})
    {
        if (const LDFieldMarkers::FCandidate* Camp = FieldMarkers.CampOf(*Marker)) { Out.Add(Camp->CampId); }
    }
    return Out;
}

void ALDGameMode::AdvanceFieldCommissions(int64 FieldMs)
{
    if (!FieldCommissions.IsActive()) { return; }
    TArray<FLDCommissionEvent> Events;
    if (FieldCommissions.Segment > 0 && FieldMs >= FieldCommissions.EndAtMs) { FieldCommissions.EndSegment(Events); }
    const uint8 Segment = FieldMarkers.Segment;
    int64 EndAt = 0;
    if (Segment > FieldCommissions.Segment && FieldCommissions.Offers(Segment) && FieldMarkers.Schedule.EndAtMs(Segment, EndAt)
        && FieldMs < EndAt)
    {
        // Every present contender, seated by its roster position (the reward serial).
        TArray<LDFieldCommissions::FContender> Present;
        for (int32 Seat = 0; Seat < RosterOrder.Num() && Seat < LDFieldCommissions::MaxSeats; ++Seat)
        {
            if (IsMemberPresent(RosterOrder[Seat])) { Present.Add({RosterOrder[Seat], uint8(Seat)}); }
        }
        FieldCommissions.Assign(FieldMarkers.Schedule, Segment, EndAt, MarkedCampIds(), Present,
            [this](FName CampId) { return CampAvailability(CampId); }, Events);
    }
    PublishCommissionEvents(Events, FieldMs);
}

void ALDGameMode::PublishCommissionEvents(TConstArrayView<FLDCommissionEvent> Events, int64 FieldMs)
{
    TArray<FGuid, TInlineAllocator<LDMatchLifecycle::MaxContenders>> Touched;
    const uint32 Segment = FieldCommissions.Segment;
    for (const FLDCommissionEvent& E : Events)
    {
        const FString Who = LDLog::Id(E.Contender);
        const TCHAR* Route = LDFieldCommissions::RouteName(E.Route);
        const FString Camp = E.Camp.IsNone() ? FString(TEXT("none")) : E.Camp.ToString();
        switch (E.Kind)
        {
        case ELDCommissionEventKind::Assign:
            UE_LOG(LogLDWorld, Display, TEXT("LD_COMMISSION_ASSIGN segment=%u contender=%s route=%s camp=%s need=%d xp=%lld field_t_ms=%lld"),
                Segment, *Who, Route, *Camp, E.Need, E.RewardXP, FieldMs);
            break;
        case ELDCommissionEventKind::Progress:
            UE_LOG(LogLDWorld, Display, TEXT("LD_COMMISSION_PROGRESS segment=%u contender=%s route=%s camp=%s done=%d need=%d field_t_ms=%lld"),
                Segment, *Who, Route, *Camp, E.Done, E.Need, FieldMs);
            break;
        case ELDCommissionEventKind::Lost:
            UE_LOG(LogLDWorld, Display, TEXT("LD_COMMISSION_LOST segment=%u contender=%s route=%s camp=%s by=%s done=%d need=%d field_t_ms=%lld"),
                Segment, *Who, Route, *Camp, E.By.IsValid() ? *LDLog::Id(E.By) : TEXT("none"), E.Done, E.Need, FieldMs);
            break;
        case ELDCommissionEventKind::Complete:
            UE_LOG(LogLDWorld, Display, TEXT("LD_COMMISSION_COMPLETE segment=%u contender=%s route=%s camp=%s xp=%lld serial=%llu field_t_ms=%lld"),
                Segment, *Who, Route, *Camp, E.RewardXP, E.Serial, FieldMs);
            break;
        case ELDCommissionEventKind::Expire:
            UE_LOG(LogLDWorld, Display, TEXT("LD_COMMISSION_EXPIRE segment=%u contender=%s camp=%s reason=%s mid_done=%d field_t_ms=%lld"),
                Segment, *Who, *Camp, E.Reason, E.Done, FieldMs);
            break;
        }
        Touched.AddUnique(E.Contender);
    }
    for (const FGuid& Contender : Touched)
    {
        if (ALDPlayerController* Controller = FindContenderController(Contender)) { SyncOwner(Controller); }
    }
}

bool ALDGameMode::EndFieldMarkersForRest(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !FieldMarkers.IsActive())
    {
        Error = TEXT("Ending camp markers at a rest requires the current RespawnsAndWorld permit and an active schedule.");
        return false;
    }
    TArray<FLDFieldMarker> Expired;
    FieldMarkers.EndSegment(Expired);
    for (const FLDFieldMarker& Marker : Expired) { LogMarker(TEXT("EXPIRE"), FieldMarkers, Marker, GetFieldNowMs()); }
    if (!Expired.IsEmpty()) { bPublicMatchDirty = true; }
    // D3: unfinished commissions expire with the segment.
    TArray<FLDCommissionEvent> Ended;
    FieldCommissions.EndSegment(Ended);
    PublishCommissionEvents(Ended, GetFieldNowMs());
    return true;
}

bool ALDGameMode::ConsumeCampClear(FName CampId, const FGuid& ClearOwner, int64 FieldMs, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::DeathsAndRewards) != ELDCommitReject::None || !FieldMarkers.IsActive())
    {
        Error = TEXT("A camp clear reaches the camp markers only with the current DeathsAndRewards permit of an active schedule.");
        return false;
    }
    // D3: the clear first advances (or voids) the personal commissions; a contender who is not present counts as nobody.
    if (FieldCommissions.IsActive())
    {
        TArray<FLDCommissionEvent> Events;
        const FGuid Clearer = ClearOwner.IsValid() && IsMemberPresent(ClearOwner) ? ClearOwner : FGuid();
        FieldCommissions.OnClear(CampId, Clearer, FieldMs, Events);
        for (const FLDCommissionEvent& E : Events)
        {
            if (E.Kind != ELDCommissionEventKind::Complete) { continue; }
            // Phase 2D: the commission's XP and its points (COMMISSION.ElitePoints / MidPoints) in one map event reward.
            const auto& P = DemoContent->Get().Parameters;
            const bool bElite = E.Route == ELDCommissionRoute::Elite;
            const int64 Points = bElite ? P.CommissionElitePoints : P.CommissionMidPoints;
            const ELDFieldRewardKind Kind = Points <= 0 ? ELDFieldRewardKind::None
                : bElite ? ELDFieldRewardKind::CommissionElite : ELDFieldRewardKind::CommissionMid;
            if (!PayFieldReward(E.Contender, LDFieldRewardEvent::CampCommission, E.Serial, E.RewardXP, Kind, Permit, Error))
            {
                return false;
            }
        }
        PublishCommissionEvents(Events, FieldMs);
    }
    const FLDFieldMarker* Open = FieldMarkers.OpenMarkerFor(CampId, FieldMs);
    if (!Open) { return true; }
    const ELDFieldMarkerKind Kind = Open->Kind;
    FLDContenderLifeRead Life;
    FString LifeError;
    // Only a contender of this match can take a marker; a clear without one voids it, like a commission route.
    if (!ClearOwner.IsValid() || !IsMemberPresent(ClearOwner) || !ReadContenderLife(MatchContext, ClearOwner, Life, LifeError))
    {
        if (FieldMarkers.Void(Kind)) { bPublicMatchDirty = true; }
        UE_LOG(LogLDWorld, Display, TEXT("LD_MARKER_VOID segment=%u kind=%s camp=%s owner=%s field_t_ms=%lld"),
            uint32(FieldMarkers.Segment), LDFieldMarkers::KindName(Kind), *CampId.ToString(), *LDLog::Id(ClearOwner), FieldMs);
        return true;
    }
    if (!FieldMarkers.Claim(Kind, ClearOwner, FieldMs))
    {
        Error = FString::Printf(TEXT("The open %s camp marker of %s refused its first clear."), LDFieldMarkers::KindName(Kind),
            *CampId.ToString());
        return false;
    }
    bPublicMatchDirty = true;
    UE_LOG(LogLDWorld, Display, TEXT("LD_MARKER_CLAIM segment=%u kind=%s camp=%s contender=%s field_t_ms=%lld"),
        uint32(FieldMarkers.Segment), LDFieldMarkers::KindName(Kind), *CampId.ToString(), *LDLog::Id(ClearOwner), FieldMs);
    return PayFieldReward(ClearOwner, LDFieldMarkers::RewardEvent(Kind), FieldMarkers.Segment, 0,
        Kind == ELDFieldMarkerKind::High ? ELDFieldRewardKind::HighMarker : ELDFieldRewardKind::CardOffer, Permit, Error);
}

bool ALDGameMode::PayFieldReward(const FGuid& Recipient, FName Event, uint64 Serial, int64 XP, ELDFieldRewardKind Kind,
    const FLDGameplayWritePermit& Permit, FString& Error, int32 PointScale)
{
    if ((ValidateWritePermit(Permit, ELDCommitPhase::DeathsAndRewards) != ELDCommitReject::None
            && ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
        || !Growth || !Recipient.IsValid() || Event.IsNone() || Serial == 0)
    {
        Error = TEXT("A map event reward needs the current DeathsAndRewards or Transactions permit, the growth domain and its identity.");
        return false;
    }
    const int32 Segment = Timeline.GetStage() == ELDMatchStage::Field ? int32(Timeline.GetFieldSegment()) : LDProgression::NoFieldSegment;
    return CommitOwedFieldReward({Recipient, Event, Serial, XP, Kind, PointScale, Segment}, Permit, Error);
}

bool ALDGameMode::CommitOwedFieldReward(const FLDOwedFieldReward& Reward, const FLDGameplayWritePermit& Permit, FString& Error)
{
    FLDRewardReceipt Receipt;
    ELDGrowthReason Reason = ELDGrowthReason::None;
    const ELDRewardOutcome Outcome = Growth->CommitFieldReward(Reward.Recipient, Reward.Event, Reward.Serial, Reward.XP, Reward.Kind,
        Permit, Receipt, Reason, Reward.PointScale, Reward.FieldSegment);
    if (Outcome == ELDRewardOutcome::RetryableNotCommitted)
    {
        // Nothing was installed; the reward stays owed to the same recipient.
        OwedFieldRewards.Add(Reward);
        UE_LOG(LogLDWorld, Warning, TEXT("LD_FIELD_REWARD_DEFERRED event=%s serial=%llu contender=%s reason=%s"),
            *Reward.Event.ToString(), Reward.Serial, *LDLog::Id(Reward.Recipient), LDGrowthWire::ReasonName(Reason));
        return true;
    }
    if (Outcome != ELDRewardOutcome::Granted)
    {
        Error = FString::Printf(TEXT("The %s %llu reward to %s was refused: outcome %u, %s."), *Reward.Event.ToString(),
            Reward.Serial, *Reward.Recipient.ToString(), uint32(Outcome), LDGrowthWire::ReasonName(Reason));
        return false;
    }
    UE_LOG(LogLDWorld, Display, TEXT("LD_FIELD_REWARD event=%s serial=%llu contender=%s xp=%lld build=%u field_t_ms=%lld"),
        *Reward.Event.ToString(), Reward.Serial, *LDLog::Id(Reward.Recipient), Receipt.XPDelta, uint32(Receipt.FieldResult),
        GetFieldNowMs());
    Error.Reset();
    return true;
}

bool ALDGameMode::RetryFieldRewards(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if ((ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None
            && ValidateWritePermit(Permit, ELDCommitPhase::DeathsAndRewards) != ELDCommitReject::None) || !Growth)
    {
        Error = TEXT("Owed map event rewards are retried only with the current Transactions or settlement DeathsAndRewards permit and the growth domain.");
        return false;
    }
    const TArray<FLDOwedFieldReward> Owed = MoveTemp(OwedFieldRewards);
    OwedFieldRewards.Reset();
    for (const FLDOwedFieldReward& Reward : Owed)
    {
        if (!CommitOwedFieldReward(Reward, Permit, Error)) { return false; }
    }
    return true;
}
