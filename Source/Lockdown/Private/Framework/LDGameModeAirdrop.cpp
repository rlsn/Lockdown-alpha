#include "Framework/LDGameMode.h"
#include "Misc/Crc.h"
#include "Core/LDLog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDGrowthDirector.h"
#include "Region/LDMapRegistry.h"

// D26 (#79): the airdrop. The schedule and claim selection are the pure FLDAirdropState / LDAirdrop rules; this file
// only drives them: the schedule at the RespawnsAndWorld boundary, then the claim in the same step's Transactions phase
// (bodies do not move between the two), paid through the single growth reward composite.

int64 ALDGameMode::NextAirdropDueMs() const
{
    // #198: the schedule is in field progress T; nothing is due while a rest pauses the field.
    return Airdrop.IsActive() && IsFieldRunning() ? FieldDueAuthorityMs(Airdrop.NextDueMs(GetFieldNowMs())) : MAX_int64;
}

bool ALDGameMode::AdvanceAirdrop(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !Airdrop.IsActive())
    {
        Error = TEXT("The airdrop schedule requires the current RespawnsAndWorld permit and an active schedule.");
        return false;
    }
    if (!IsFieldRunning()) { return true; }
    const int64 NowMs = Timeline.FieldMsAt(Permit.GetBoundary().AtMs);
    const auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Registry || !DemoContent)
    {
        Error = TEXT("Airdrop placement requires the registered field and approved content.");
        return false;
    }
    Error.Reset();
    if (Airdrop.Advance(NowMs, [&](uint64 Serial, const LDAirdrop::FPoint* Previous, LDAirdrop::FPoint& Out)
    {
        return LDAirdrop::SampleFieldPoint(*Registry, *DemoContent, Airdrop.Schedule, Serial, Previous, Out, Error);
    }))
    {
        bPublicMatchDirty = true;
        const LDAirdrop::FPoint* Point = Airdrop.CurrentPoint();
        const TCHAR* Event = Airdrop.Phase == ELDAirdropPhase::Expired ? TEXT("EXPIRE")
            : Airdrop.Phase == ELDAirdropPhase::Landed ? TEXT("LAND") : TEXT("ANNOUNCE");
        UE_LOG(LogLDWorld, Display, TEXT("LD_AIRDROP_%s serial=%llu point=%s field_t_ms=%lld"), Event, Airdrop.Serial,
            Point ? *Point->Id.ToString() : TEXT("none"), NowMs);
    }
    return Error.IsEmpty();
}

bool ALDGameMode::ClaimAirdrop(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!Airdrop.IsActive()) { Error = TEXT("The airdrop claim requires an active schedule."); return false; }
    return ClaimDrop(Airdrop, TEXT("airdrop"), Permit, Error);
}

bool ALDGameMode::ClaimRainDrop(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ActiveDaily() != ELDDailyModifier::AirdropRain || !RainDrop.IsActive()) { Error.Reset(); return true; }
    // Each segment's drops count from one again, so the reward key names the segment.
    static const TCHAR* const RainTags[] = {TEXT("daily_airdrop_1"), TEXT("daily_airdrop_2"), TEXT("daily_airdrop_3")};
    return ClaimDrop(RainDrop, RainTags[FMath::Clamp(RainSegment, 0, 2)], Permit, Error);
}

bool ALDGameMode::ClaimDrop(FLDAirdropState& Drop, const TCHAR* Tag, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !Drop.IsActive()
        || !Combat || !Growth || !DemoContent)
    {
        Error = TEXT("The airdrop claim requires the current Transactions permit, an active schedule, Combat and the growth domain.");
        return false;
    }
    if (!IsFieldRunning()) { return true; }
    const int64 NowMs = Timeline.FieldMsAt(Permit.GetBoundary().AtMs);
    if (Drop.Phase != ELDAirdropPhase::Landed) { return true; }
    const LDAirdrop::FPoint* Point = Drop.CurrentPoint();
    TArray<LDAirdrop::FCandidate> Candidates;
    Combat->ReadLivingContenderFeet(Candidates);
    FGuid Claimer;
    if (!Point || !LDAirdrop::PickClaimer(Point->PositionCm, Drop.Schedule.PickupRadiusCm, Candidates, Drop.TieSeed(),
        Claimer)) { return true; }
    const auto& Parameters = DemoContent->Get().Parameters;
    FLDRewardReceipt Receipt;
    ELDGrowthReason Reason = ELDGrowthReason::None;
    // #198 outer §5 / Phase 2D: the segment's airdrop XP (220 / 380 / 550) and its points in one commit.
    const ELDRewardOutcome Outcome = Growth->CommitFieldReward(Claimer, Tag, Drop.Serial,
        Parameters.AirdropRewardXPFor(int32(Timeline.GetFieldSegment())), ELDFieldRewardKind::BuildDraw, Permit, Receipt, Reason);
    if (Outcome == ELDRewardOutcome::RetryableNotCommitted)
    {
        // Nothing was installed; the drop stays on the ground for the next boundary's first toucher.
        UE_LOG(LogLDWorld, Warning, TEXT("LD_AIRDROP_CLAIM_DEFERRED kind=%s serial=%llu contender=%s reason=%s"), Tag, Drop.Serial,
            *Claimer.ToString(), LDGrowthWire::ReasonName(Reason));
        return true;
    }
    if (Outcome != ELDRewardOutcome::Granted || !Drop.Claim(Claimer, NowMs))
    {
        Error = FString::Printf(TEXT("The airdrop %llu payout to %s was refused: outcome %u, %s."), Drop.Serial,
            *Claimer.ToString(), uint32(Outcome), LDGrowthWire::ReasonName(Reason));
        return false;
    }
    bool bApplied = false;
    FLDAirdropRewardFact Effects;
    if (!Combat->ApplyAirdropReward(Claimer, Permit, bApplied, Effects, Error)) { return false; }
    if (!bApplied)
    {
        Error = FString::Printf(TEXT("Airdrop %llu was claimed by %s after its body became unavailable."), Drop.Serial,
            *Claimer.ToString());
        return false;
    }
    bPublicMatchDirty = true;
    UE_LOG(LogLDWorld, Display, TEXT("LD_AIRDROP_CLAIM kind=%s serial=%llu point=%s contender=%s xp=%lld build=%u hp=%s->%s momentum=%s->%s move_speed_until_ms=%lld field_t_ms=%lld"),
        Tag, Drop.Serial, *Point->Id.ToString(), *Claimer.ToString(), Receipt.XPDelta, uint32(Receipt.FieldResult),
        *LDLog::P2(Effects.HpBeforeP2), *LDLog::P2(Effects.HpAfterP2),
        *LDLog::P2(Effects.MomentumBeforeP2), *LDLog::P2(Effects.MomentumAfterP2), Effects.MoveSpeedBonusUntilMs, NowMs);
    return true;
}

void ALDGameMode::AddFieldPickup(const FVector& PositionCm, ELDFieldPickupKind Kind, int64 ExpiresAtMs)
{
    FLDRecoveryOrbView& Pickup = RecoveryOrbs.AddDefaulted_GetRef();
    Pickup.Serial = ++RecoveryOrbSerial;
    Pickup.Kind = Kind;
    Pickup.PositionCm = PositionCm;
    Pickup.ExpireAtMs = ExpiresAtMs;
}

ELDFieldPickupKind ALDGameMode::DrawRune(FRandomStream& Random) const
{
    const auto& P = DemoContent->Get().Parameters;
    int32 Roll = Random.RandRange(0, 9999);
    Roll -= int32(P.RuneSpeedWeightBp);
    if (Roll < 0) { return ELDFieldPickupKind::Speed; }
    Roll -= int32(P.RuneArcaneWeightBp);
    if (Roll < 0) { return ELDFieldPickupKind::Arcane; }
    Roll -= int32(P.RuneStealthWeightBp);
    if (Roll < 0) { return ELDFieldPickupKind::Stealth; }
    Roll -= int32(P.RuneShieldWeightBp);
    return Roll < 0 ? ELDFieldPickupKind::Shield : ELDFieldPickupKind::Damage;
}

void ALDGameMode::DropCampPickups(const FVector& PositionCm, FName CampId, ELDDemoCampTier Tier)
{
    if (!DemoContent || !IsFieldRunning()) { return; }
    const auto& P = DemoContent->Get().Parameters;
    const int64 FieldNow = GetFieldNowMs();
    AddFieldPickup(PositionCm, ELDFieldPickupKind::Recovery, FieldNow + P.CampClearOrbMs);
    UE_LOG(LogLDWorld, Display, TEXT("LD_RECOVERY_ORB_DROP serial=%llu field_t_ms=%lld"), RecoveryOrbSerial, FieldNow);
    int64 ChanceBp = 0;
    switch (Tier)
    {
    case ELDDemoCampTier::Low: ChanceBp = P.RuneLowDropBp; break;
    case ELDDemoCampTier::Mid: ChanceBp = P.RuneMidDropBp; break;
    case ELDDemoCampTier::High: ChanceBp = P.RuneHighDropBp; break;
    case ELDDemoCampTier::Upper: ChanceBp = P.RuneUpperDropBp; break;
    case ELDDemoCampTier::Elite: ChanceBp = P.RuneEliteDropBp; break;
    case ELDDemoCampTier::Ancient: ChanceBp = P.RuneAncientDropBp; break;
    default: return;
    }
    const uint64 CampSeed = LDAirdrop::Mix(FCrc::StrCrc32(*CampId.ToString()) ^ (uint64(Timeline.GetFieldSegment()) << 32));
    FRandomStream Random(int32(LDAirdrop::Mix(Airdrop.Schedule.Seed ^ CampSeed)));
    if (Random.RandRange(0, 9999) < ChanceBp)
    {
        const auto Kind = DrawRune(Random);
        AddFieldPickup(PositionCm, Kind, FieldNow + P.RuneGroundMs);
        UE_LOG(LogLDWorld, Display, TEXT("LD_RUNE_DROP camp=%s kind=%u field_t_ms=%lld"), *CampId.ToString(), uint32(Kind), FieldNow);
    }
}

bool ALDGameMode::ClaimRecoveryOrbs(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !Combat || !DemoContent)
    {
        Error = TEXT("A recovery orb claim requires the current Transactions permit, Combat and the approved content.");
        return false;
    }
    if (RecoveryOrbs.IsEmpty() || !IsFieldRunning()) { return true; }
    const int64 NowMs = Timeline.FieldMsAt(Permit.GetBoundary().AtMs);
    const auto& Parameters = DemoContent->Get().Parameters;
    const auto& Radius = Parameters.CampClearOrbRadiusCm;
    const double PickupCm = double(Radius.Numerator) / double(Radius.Denominator);
    TArray<LDAirdrop::FCandidate> Candidates;
    Combat->ReadLivingContenderFeet(Candidates);
    for (int32 Index = RecoveryOrbs.Num() - 1; Index >= 0; --Index)
    {
        const FLDRecoveryOrbView Orb = RecoveryOrbs[Index];
        // Phase 2D: a point orb takes anyone (health full or not) still under its event's pick limit.
        const int32* OwnerIndex = Orb.Kind == ELDFieldPickupKind::PointOrb ? PointOrbOwners.Find(Orb.Serial) : nullptr;
        FLDPointOrbEvent* OrbEvent = OwnerIndex && PointOrbEvents.IsValidIndex(*OwnerIndex) ? &PointOrbEvents[*OwnerIndex] : nullptr;
        TArray<LDAirdrop::FCandidate, TInlineAllocator<6>> Eligible;
        for (const LDAirdrop::FCandidate& Candidate : Candidates)
        {
            if (FVector::DistSquared(Orb.PositionCm, Candidate.FootCm) > FMath::Square(PickupCm)) { continue; }
            const FLDLifeRecord* Life = Lives.Find(Candidate.Contender);
            if (!Life || (Orb.Kind == ELDFieldPickupKind::Recovery && !Combat->CanUseRecoveryPack(Life->Body))) { continue; }
            if (Orb.Kind == ELDFieldPickupKind::PointOrb
                && (!OrbEvent || !OrbEvent->CanPick(Candidate.Contender))) { continue; }
            Eligible.Add({Candidate.Contender, Candidate.FootCm, false});
        }
        FGuid Claimer;
        // An orb at or past its end is gone, never claimed on that boundary.
        if (NowMs < Orb.ExpireAtMs && LDAirdrop::PickClaimer(Orb.PositionCm, PickupCm, Eligible, uint32(Orb.Serial), Claimer))
        {
            const FLDLifeRecord& Life = Lives.FindChecked(Claimer);
            if (Orb.Kind == ELDFieldPickupKind::PointOrb)
            {
                // The recovery orb's heal, then one attribute point through the growth composite (the event point soft cap
                // applies); the pick counts against the event's limit.
                if (!Combat->RecoverContender(Life.Body, 0, Parameters.CampClearHealMaxBp, Parameters.CampClearMomentumP2, Permit, Error,
                    Parameters.CampClearHealFlatP2)) { return false; }
                OrbEvent->NotePick(Claimer);
                UE_LOG(LogLDWorld, Display, TEXT("LD_POINT_ORB_CLAIM serial=%llu event=%s event_serial=%llu contender=%s picks=%d field_t_ms=%lld"),
                    Orb.Serial, *OrbEvent->Event.ToString(), OrbEvent->Serial, *LDLog::Id(Claimer), OrbEvent->Picks.FindRef(Claimer), NowMs);
                RecoveryOrbs.RemoveAt(Index);
                PointOrbOwners.Remove(Orb.Serial);
                if (!PayFieldReward(Claimer, TEXT("point_orb"), Orb.Serial, 0, ELDFieldRewardKind::PointOrb, Permit, Error)) { return false; }
                continue;
            }
            if (Orb.Kind == ELDFieldPickupKind::Recovery)
            {
                if (!Combat->RecoverContender(Life.Body, 0, Parameters.CampClearHealMaxBp,
                    Parameters.CampClearMomentumP2, Permit, Error, Parameters.CampClearHealFlatP2)) { return false; }
                UE_LOG(LogLDWorld, Display, TEXT("LD_RECOVERY_ORB_CLAIM serial=%llu contender=%s field_t_ms=%lld"),
                    Orb.Serial, *LDLog::Id(Claimer), NowMs);
            }
            else
            {
                if (!Combat->ApplyRune(Life.Body, Orb.Kind, Permit, Error)) { return false; }
                UE_LOG(LogLDWorld, Display, TEXT("LD_RUNE_CLAIM serial=%llu kind=%u contender=%s field_t_ms=%lld"),
                    Orb.Serial, uint32(Orb.Kind), *LDLog::Id(Claimer), NowMs);
            }
            RecoveryOrbs.RemoveAt(Index);
        }
        else if (NowMs >= Orb.ExpireAtMs)
        {
            RecoveryOrbs.RemoveAt(Index);
            PointOrbOwners.Remove(Orb.Serial);
        }
    }
    return true;
}
