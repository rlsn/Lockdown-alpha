#include "Framework/LDGameMode.h"
#include "Evaluation/LDEvaluationSeeds.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDGrowthDirector.h"
#include "Framework/LDPlayerController.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "World/LDCampDirector.h"
#include "World/LDFieldEcology.h"
#include "Engine/World.h"
#include "Misc/ScopeExit.h"

// P6 field pacing (spec §10-§11): the hotspot vote and its periodic triggers, the mid-field objectives (spray mini flags and
// the arena), the death screen's spawn choice, delivery lockers and the second-hand dealer.
// The rules are pure (World/LDFieldPacing.h); this file feeds them the committed feet and pays their rewards through the
// growth composite. Every timer is field progress T, so a rest pauses them like the other field timers.

namespace LDGameModePacingDetail
{
uint64 SeedOf(const FGuid& Match, uint64 Salt)
{
    return LDAirdrop::Mix((uint64(Match.A) << 32 | Match.B) ^ LDAirdrop::Mix((uint64(Match.C) << 32 | Match.D) + Salt));
}

double Cm(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; }

// One line per objective phase change, its end included. At the arena's close: how many contenders stood alive inside and
// how many had scored damage inside, so a winnerless arena tells an empty circle from one nobody fought in.
void LogObjective(const FLDObjectiveState& Objective, int64 T, const TArray<LDFieldPacing::FPresence>* Living = nullptr)
{
    const FLDObjectiveView& View = Objective.View;
    FString Close;
    if (Living)
    {
        int32 Inside = 0;
        for (const LDFieldPacing::FPresence& Presence : *Living)
        {
            Inside += View.ContainsFoot(Presence.FootCm) ? 1 : 0;
        }
        Close = FString::Printf(TEXT(" inside=%d entrants=%d scorers=%d close=%s"), Inside, Objective.ArenaEntrants.Num(), Objective.ArenaDamageP2.Num(),
            T >= View.ClosesAtT ? TEXT("timeout") : View.Winner.IsValid() ? TEXT("last_standing") : TEXT("empty"));
    }
    UE_LOG(LogLDWorld, Display, TEXT("LD_OBJECTIVE serial=%u kind=%s phase=%u anchor=%s field_t_ms=%lld winner=%s%s"), View.Serial,
        View.Kind == ELDObjectiveKind::Arena ? TEXT("arena") : TEXT("mini_flag"), uint32(View.Phase), *View.AnchorId.ToString(), T,
        *LDLog::Id(View.Winner), *Close);
}
}

void ALDGameMode::ResetPacing()
{
    SegmentDaily.Init(ELDDailyModifier::None, LDPacing::DailySegments);
    DailyVote = FDailyVote();
    DailyWind = FVector2D::ZeroVector;
    DailySwapPairs.Reset();
    DailySwapAtCm.Reset();
    DailyMarks.Reset();
    DailyMarksAtMs = -1;
    DailyFiredT = -1;
    DailyWarnedT = -1;
    bDailyArmed = false;
    Objective = FLDObjectiveState();
    bObjectiveRewardOwed = false;
    ObjectiveRewardScale = 1;
    Lockers = FLDLockerState();
    Peddler = FLDPeddlerPlan();
    SpawnChoices.Reset();
    ScoutCamps.Reset();
    ScoutCampsAtMs = -1;
    ObjectiveTakeovers.Reset();
    PacingControlled.Reset();
    PacingSprayBroken.Reset();
    PacingCheckedAtMs = 0;
    BountyDeaths.Reset();
    TrendingRuns.Reset();
    TrendingPointsOwed.Reset();
}

bool ALDGameMode::InitializePacing(FString& Error)
{
    using namespace LDGameModePacingDetail;
    ResetPacing();
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    const FLDDemoWorldGeometry* Geometry = Registry ? Registry->GetGeometry() : nullptr;
    if (!DemoContent || !Registry || !Geometry || !MatchContext.LedgerMatch.IsValid())
    {
        Error = TEXT("Field pacing needs the approved content, the registered Demo world and the match identity.");
        return false;
    }
    const FLDDemoContentDefinitions& Content = DemoContent->Get();
    const auto& P = Content.Parameters;
    bDailyArmed = !bDevDailyOff;
#if WITH_DEV_AUTOMATION_TESTS
    // Build evaluation (-LDBuildEvaluation only): an armed Case plays without hotspots. They change movement, knockback,
    // vision and positions, so a voted one would be an uncontrolled factor of the Case.
    if (LDEvaluationSeeds::Armed()) { bDailyArmed = false; }
#endif
    TArray<LDFieldPacing::FPoint> Flags, LockerPoints;
    TArray<FName> CampAnchors;
    for (const FLDDemoWorldAnchor& Anchor : Geometry->Anchors)
    {
        const FName Id(*Anchor.Id);
        if (Anchor.Kind == ELDDemoWorldAnchorKind::Camp) { CampAnchors.Add(Id); continue; }
        if (Anchor.Kind != ELDDemoWorldAnchorKind::MiniFlag) { continue; }
        const FLDMapBinding* Binding = Registry->Resolve(Id, Registry->Generation);
        if (!Binding)
        {
            Error = FString::Printf(TEXT("Layout point '%s' is not bound to registered ground."), *Anchor.Id);
            return false;
        }
        Flags.Add({Id, Binding->Position});
    }
    const FLDMapBinding* Capture = Registry->Resolve(FName(*Content.World.CaptureId), Registry->Generation);
    if (!Capture
        || !Objective.Begin(P, Flags, Capture->Position, SeedOf(MatchContext.LedgerMatch, 0x0B1E), Error)
        || !LDFieldEcology::ResolveLockerPoints(*Registry, *DemoContent, LockerPoints, Error)
        || !Lockers.Begin(P, LockerPoints, SeedOf(MatchContext.LedgerMatch, 0x10CC), Error)
        || !Peddler.Plan(P, CampAnchors, SeedOf(MatchContext.LedgerMatch, 0x9EDD), Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("Field pacing needs the flagpole anchor."); }
        return false;
    }
    FString Stocked;
    for (const FLDLockerState::FLocker& Locker : Lockers.Lockers) { Stocked += (Stocked.IsEmpty() ? TEXT("") : TEXT(",")) + Locker.Point.Id.ToString(); }
    UE_LOG(LogLDWorld, Display, TEXT("LD_PACING_BEGIN generation=%u hotspots=%d lockers=%s peddler_t_ms=%lld peddler_camp=%s"),
        MatchContext.Generation, bDailyArmed ? 1 : 0, *Stocked, Peddler.AppearT, *Peddler.CampAnchor.ToString());
    Error.Reset();
    return true;
}

int64 ALDGameMode::NextPacingDueMs() const
{
    using namespace LDGameModePacingDetail;
    if (!IsFieldRunning() || IsShowdown() || !DemoContent) { return MAX_int64; }
    const int64 T = GetFieldNowMs();
    int64 Due = FMath::Min(Objective.NextDueT(T), Lockers.NextDueT(T));
    if (!Peddler.bSpawned && Peddler.AppearT > T) { Due = FMath::Min(Due, Peddler.AppearT); }
    if (Peddler.bSpawned && !Peddler.bGone && Peddler.LeaveT > T) { Due = FMath::Min(Due, Peddler.LeaveT); }
    Due = FMath::Min(Due, NextDailyTriggerT(T));
    return Due == MAX_int64 ? MAX_int64 : FieldDueAuthorityMs(Due);
}

void ALDGameMode::BuildPacingPresence(TArray<LDFieldPacing::FPresence>& Out) const
{
    Out.Reset();
    for (const FGuid& Id : RosterOrder)
    {
        FLDCombatBodyRef Body;
        FVector Foot;
        if (!IsMemberPresent(Id) || RestLives.Contains(Id) || !ReadLivingBody(Id, Body, Foot)) { continue; }
        LDFieldPacing::FPresence& Presence = Out.AddDefaulted_GetRef();
        Presence.Contender = Id;
        Presence.FootCm = Foot;
        Presence.bProtected = IsContenderProtected(Id);
        Presence.bControlled = PacingControlled.Contains(Id);
        Presence.bSprayHeld = Presence.bControlled && !PacingSprayBroken.Contains(Id);
        Presence.bDamaged = Combat && Combat->TookDamageSince(Body, PacingCheckedAtMs);
    }
    // 画地: a zone of a contender's own over the open mini flag contests it like standing inside.
    if (Combat && Objective.View.Kind == ELDObjectiveKind::MiniFlag && Objective.View.Phase == ELDObjectivePhase::Open)
    {
        TArray<FGuid> Contesting;
        Combat->ReadZoneContests(FVector2D(Objective.View.CentreCm), Objective.View.RadiusCm, AuthorityNowMs, Contesting);
        for (LDFieldPacing::FPresence& Presence : Out) { Presence.bZoneContest = Contesting.Contains(Presence.Contender); }
    }
}

bool ALDGameMode::AdvanceFieldPacing(const FLDGameplayWritePermit& Permit, FString& Error)
{
    using namespace LDGameModePacingDetail;
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !DemoContent || !Combat || !Camps)
    {
        Error = TEXT("Field pacing advances only under the current RespawnsAndWorld permit with Combat and the camp owner.");
        return false;
    }
    if (!IsFieldRunning() || IsShowdown()) { Error.Reset(); return true; }
    const int64 T = Timeline.FieldMsAt(Permit.GetBoundary().AtMs);
    const auto& P = DemoContent->Get().Parameters;
    if (Objective.Advance(T))
    {
        bPublicMatchDirty = true;
        LogObjective(Objective, T);
    }
    // Judge after the whole death batch, never while processing an individual kill (a mutual KO has no survivor).
    if (Objective.View.IsOpenArena())
    {
        TArray<LDFieldPacing::FPresence> Living;
        BuildPacingPresence(Living);
        if (Objective.SettleArena(T, Living))
        {
            bObjectiveRewardOwed = Objective.View.Winner.IsValid();
            ObjectiveRewardScale = FMath::Max(1, Objective.ArenaEntrants.Num());
            bPublicMatchDirty = true;
            LogObjective(Objective, T, &Living);
        }
    }
    // Spec §11.3: the dealer comes out once beside a camp, and leaves unkilled.
    if (!Peddler.bSpawned && T >= Peddler.AppearT && T < Peddler.LeaveT && T >= Peddler.RetryT)
    {
        bool bBlocked = false;
        if (!Camps->SpawnPeddler(Peddler.CampAnchor, Peddler.OffsetAngleRad, Cm(P.Explore.PeddlerOffsetCm), Permit, bBlocked, Error)) { return false; }
        Peddler.bSpawned = !bBlocked;
        // A blocked spot is searched again a second later, not on every step of the window.
        if (bBlocked) { Peddler.RetryT = T + 1000; }
        if (Peddler.bSpawned) { bPublicMatchDirty = true; }
    }
    if (Peddler.bSpawned && !Peddler.bGone && T >= Peddler.LeaveT)
    {
        if (!Camps->RetirePeddler(Permit, Error)) { return false; }
        Peddler.bGone = true;
    }
    if (!AdvanceDailyField(T, Permit, Error)) { return false; }
    // 摸底: the camp layer refreshes every MILESTONE.ScoutRefreshSec and reaches only the holders of the brains milestone.
    const int64 NowMs = Permit.GetBoundary().AtMs;
    RefreshZoneContestMasks(NowMs);
    RefreshOwnArenas();
    if (LDFieldPacing::ScoutRefreshDue(ScoutCampsAtMs, NowMs, P.Milestone.ScoutRefreshMs))
    {
        Camps->ReadScoutCamps(ScoutCamps);
        ScoutCampsAtMs = NowMs;
        for (const FGuid& Id : RosterOrder)
        {
            if (Combat->MilestoneTierOf(Id, ELDMilestoneStat::Brains) < 1) { continue; }
            if (ALDPlayerController* Controller = FindContenderController(Id)) { SyncOwner(Controller); }
        }
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::PayPacingReward(const FGuid& Recipient, FName Event, uint64 Serial, ELDFieldRewardKind Offer,
    const FLDGameplayWritePermit& Permit, FString& Error, int32 PointScale)
{
    if (!Development)
    {
        Error = TEXT("A field pacing reward needs the development domain.");
        return false;
    }
    return PayFieldReward(Recipient, Event, Serial, 0, Offer, Permit, Error, PointScale);
}

bool ALDGameMode::ClaimFieldPacing(const FLDGameplayWritePermit& Permit, FString& Error)
{
    using namespace LDGameModePacingDetail;
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !DemoContent || !Combat || !Development)
    {
        Error = TEXT("Field pacing claims need the current Transactions permit, Combat and the growth domain.");
        return false;
    }
    const int64 AtMs = Permit.GetBoundary().AtMs;
    ON_SCOPE_EXIT
    {
        PacingControlled.Reset();
        PacingSprayBroken.Reset();
        PacingCheckedAtMs = AtMs;
    };
    if (!IsFieldRunning() || IsShowdown())
    {
        Error.Reset();
        return true;
    }
    const auto& P = DemoContent->Get().Parameters;
    const int64 T = Timeline.FieldMsAt(AtMs);
    TArray<LDFieldPacing::FPresence> Living;
    BuildPacingPresence(Living);
    // Mini flag spray.
    bool bChanged = false;
    if (Objective.StepFlag(T, Living, bChanged))
    {
        const FLDObjectiveView& View = Objective.View;
        LogObjective(Objective, T);
        if (!PayPacingReward(View.Winner, TEXT("mini_flag"), View.Serial, ELDFieldRewardKind::MiniFlagOffer,
            Permit, Error)) { return false; }
    }
    if (bChanged) { bPublicMatchDirty = true; }
    // The arena winner's points.
    if (bObjectiveRewardOwed)
    {
        const FLDObjectiveView& View = Objective.View;
        if (!PayPacingReward(View.Winner, TEXT("arena"), View.Serial, ELDFieldRewardKind::ArenaOffer, Permit, Error, ObjectiveRewardScale))
        { return false; }
        bObjectiveRewardOwed = false;
    }
    // Lockers: the public ones that are out, their channels and openings.
    TArray<TPair<int32, FGuid>> Opened;
    bool bLockerChanged = false;
    Lockers.Step(T, Living, Opened, bLockerChanged);
    if (bLockerChanged) { bPublicMatchDirty = true; }
    RefreshLockerOpeners();
    for (const TPair<int32, FGuid>& Open : Opened)
    {
        const FLDLockerState::FLocker& Locker = Lockers.Lockers[Open.Key];
        UE_LOG(LogLDWorld, Display, TEXT("LD_LOCKER_OPEN locker=%s contender=%s prize=cards field_t_ms=%lld"), *Locker.Point.Id.ToString(),
            *LDLog::Id(Open.Value), T);
        if (!PayPacingReward(Open.Value, TEXT("locker"), uint64(Open.Key) + 1, ELDFieldRewardKind::LockerOffer, Permit, Error))
        { return false; }
    }
    Error.Reset();
    return true;
}

void ALDGameMode::RefreshOwnArenas()
{
    const bool bOpen = Objective.View.Kind == ELDObjectiveKind::Arena && Objective.View.Phase == ELDObjectivePhase::Open
        && IsFieldRunning() && !IsShowdown();
    if (!bOpen && OwnArenas.IsEmpty()) { return; }
    TArray<LDFieldPacing::FPresence> Living;
    if (bOpen) { BuildPacingPresence(Living); }
    for (const FGuid& Id : RosterOrder)
    {
        const FLDObjectiveState::FOwnArena Now = bOpen ? Objective.OwnArena(Id, Living) : FLDObjectiveState::FOwnArena();
        const FLDObjectiveState::FOwnArena* Known = OwnArenas.Find(Id);
        if (Known ? *Known == Now : Now == FLDObjectiveState::FOwnArena()) { continue; }
        OwnArenas.Add(Id, Now);
        if (ALDPlayerController* Controller = FindContenderController(Id)) { SyncOwner(Controller); }
    }
    if (!bOpen) { OwnArenas.Reset(); }
}

void ALDGameMode::RefreshLockerOpeners()
{
    TArray<FGuid> Now;
    if (IsFieldRunning() && !IsShowdown())
    {
        for (const FGuid& Id : RosterOrder) { if (Lockers.IsOpening(Id)) { Now.Add(Id); } }
    }
    TArray<FGuid> Changed;
    for (const FGuid& Id : Now) { if (!LockerOpeners.Contains(Id)) { Changed.Add(Id); } }
    for (const FGuid& Id : LockerOpeners) { if (!Now.Contains(Id)) { Changed.Add(Id); } }
    LockerOpeners = MoveTemp(Now);
    for (const FGuid& Id : Changed)
    {
        if (ALDPlayerController* Controller = FindContenderController(Id)) { SyncOwner(Controller); }
    }
}

void ALDGameMode::NoteContenderDamage(const FGuid& Attacker, const FGuid& Victim, int64 DamageP2)
{
    if (Objective.View.Kind != ELDObjectiveKind::Arena || Objective.View.Phase != ELDObjectivePhase::Open || !IsFieldRunning()) { return; }
    FLDCombatBodyRef AttackerBody, VictimBody;
    FVector AttackerFoot, VictimFoot;
    // Spec §10.3: only damage dealt while both stand inside the circle counts.
    if (Attacker == Victim || !ReadLivingBody(Attacker, AttackerBody, AttackerFoot) || !ReadLivingBody(Victim, VictimBody, VictimFoot)
        || !Objective.IsInside(AttackerFoot) || !Objective.IsInside(VictimFoot)) { return; }
    Objective.NoteArenaDamage(Attacker, DamageP2, GetFieldNowMs());
}

const FLDObjectiveView* ALDGameMode::ArenaFenceFor(const FLDCombatBodyRef& Body) const
{
    return Objective.View.IsOpenArena() && Body.Victim.Kind == ELDVictimKind::Contender && IsFieldRunning() && !IsShowdown()
        && !RestLives.Contains(Body.Victim.EntityId) ? &Objective.View : nullptr;
}

bool ALDGameMode::ArenaBlocksTeleport(const FLDCombatBodyRef& Body, const FVector& FromFoot, const FVector& ToFoot) const
{
    const FLDObjectiveView* Fence = ArenaFenceFor(Body);
    return Fence && Fence->BlocksTeleport(FromFoot, ToFoot);
}

void ALDGameMode::OpenSpawnChoice(const FGuid& Contender, uint32 Life, int64 AtMs, int64 RespawnAtMs)
{
    using namespace LDGameModePacingDetail;
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!DemoContent || !Registry || !Registry->Enabled()) { return; }
    const auto& Content = DemoContent->Get();
    FLDSpawnChoice& Choice = SpawnChoices.Add(Contender);
    Choice.Life = Life;
    Choice.Chosen = INDEX_NONE;
    if (Showdown.bStarted)
    {
        // App Spec §2.2: a final death picks any of the five respawns along the turf-to-gate route, in route order,
        // until it stands up again.
        Choice.Candidates.Reset();
        for (int32 Index = 0; Index < LDDemoWorld::FinalRespawns; ++Index) { Choice.Candidates.Add(FName(*LDDemoWorld::FinalRespawnId(Index))); }
        Choice.DeadlineMs = AtMs + ShowdownRules.RespawnMs;
    }
    else
    {
        LDFieldPacing::DrawCandidates(SeedOf(MatchContext.LedgerMatch, 0x5BA7), uint64(Contender.A ^ Contender.D) * 1315423911ull + Life,
            Registry->FieldSpawnAnchors(), Content.Parameters.SpawnChoiceCount, Choice.Candidates);
        // The choice stays open, and can be changed, until the body stands up (never shorter than LIFE.SpawnChoiceSec).
        Choice.DeadlineMs = FMath::Max(AtMs + Content.Parameters.SpawnChoiceMs, RespawnAtMs);
    }
    // Spec §13: an opponent AI chooses at once.
    for (const auto& Pair : Contenders)
    {
        if (Pair.Value.State.ContenderId == Contender && Pair.Value.Kind != ELDContenderKind::Human) { ChooseSpawnForAI(Contender); }
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_SPAWN_CHOICE_OPEN contender=%s life=%u candidates=%s,%s"), *LDLog::Id(Contender), Life,
        Choice.Candidates.IsValidIndex(0) ? *Choice.Candidates[0].ToString() : TEXT("-"),
        Choice.Candidates.IsValidIndex(1) ? *Choice.Candidates[1].ToString() : TEXT("-"));
}

ELDSpawnChoiceResult ALDGameMode::ChooseSpawnForAI(const FGuid& Contender)
{
    FLDSpawnChoice* Choice = SpawnChoices.Find(Contender);
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!Choice || !Registry || Choice->Candidates.IsEmpty()) { return ELDSpawnChoiceResult::NoChoice; }
    TArray<FVector> Positions, Goals;
    for (const FName& Id : Choice->Candidates)
    {
        const FLDMapBinding* Binding = Registry->Resolve(Id, Registry->Generation);
        Positions.Add(Binding ? Binding->Position : FVector(MAX_flt));
    }
    // The nearest public goal: in the final a loose emblem or a carried one's public marker (so 跑没影 still delays it),
    // else the turf; on the field an announced or open objective, else the flagpole.
    if (Showdown.bStarted)
    {
        for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
        {
            const FVector* Marker = Emblem.IsCarried() ? TurfMarkerCm.Find(Emblem.Serial) : nullptr;
            Goals.Add(Marker ? *Marker : Emblem.PositionCm);
        }
    }
    else if (Objective.View.Phase == ELDObjectivePhase::Announced || Objective.View.Phase == ELDObjectivePhase::Open)
    {
        Goals.Add(Objective.View.CentreCm);
    }
    if (Goals.IsEmpty() && DemoContent)
    {
        if (const FLDMapBinding* Capture = Registry->Resolve(FName(*DemoContent->Get().World.CaptureId), Registry->Generation)) { Goals.Add(Capture->Position); }
    }
    Choice->Chosen = FMath::Max(0, LDFieldPacing::NearestCandidate(Positions, Goals));
    return ELDSpawnChoiceResult::Chosen;
}

ELDSpawnChoiceResult ALDGameMode::SubmitSpawnChoice(ALDPlayerController& Controller, uint32 Generation, uint32 Life, uint8 Index)
{
    const FGuid Id = ContenderId(&Controller);
    if (!Id.IsValid() || !IsMemberPresent(Id)) { return ELDSpawnChoiceResult::NotContender; }
    if (Generation != MatchContext.Generation) { return ELDSpawnChoiceResult::StaleMatch; }
    FLDSpawnChoice* Choice = SpawnChoices.Find(Id);
    const FLDLifeRecord* Record = Lives.Find(Id);
    if (!Choice || !Record || Record->Phase != ELDLifePhase::Dead || AuthorityNowMs > Choice->DeadlineMs)
    {
        return ELDSpawnChoiceResult::NoChoice;
    }
    if (Choice->Life != Life || Record->Life != Life) { return ELDSpawnChoiceResult::StaleLife; }
    if (!Choice->Candidates.IsValidIndex(Index)) { return ELDSpawnChoiceResult::OutOfRange; }
    Choice->Chosen = Index;
    UE_LOG(LogLDMatch, Display, TEXT("LD_SPAWN_CHOICE contender=%s life=%u anchor=%s"), *LDLog::Id(Id), Life, *Choice->Candidates[Index].ToString());
    SyncOwner(&Controller);
    return ELDSpawnChoiceResult::Chosen;
}

// ---- APP_SPEC §2.1 hotspots ----
// Each rest's planning window opens with a vote among DAILY.VoteCandidates hotspots for the next segment (R3 votes for the
// final). The vote closes at DAILY.VoteSec, when every human voted, or when the window ends; its winner rules that segment
// only. Typhoon gusts and swaps fire on the segment's own clock and are announced; livestream publishes every position.

ELDDailyModifier ALDGameMode::ActiveDaily() const
{
    if (!Timeline.IsActive() || MatchPhase == ELDMatchPhase::Rest || !Timeline.IsFieldRunning()) { return ELDDailyModifier::None; }
    const int32 Segment = Timeline.GetFieldSegment();
    return SegmentDaily.IsValidIndex(Segment) ? SegmentDaily[Segment] : ELDDailyModifier::None;
}

void ALDGameMode::CountDailyVoters(int32& Humans, int32& Voted) const
{
    Humans = 0;
    Voted = 0;
    for (const auto& Pair : Contenders)
    {
        const FLDContenderRecord& Record = Pair.Value;
        if (Record.bLeft || Record.bDisconnected || Record.Kind != ELDContenderKind::Human || !RosterOrder.Contains(Record.State.ContenderId)) { continue; }
        ++Humans;
        Voted += DailyVote.Ballots.Contains(Record.State.ContenderId) ? 1 : 0;
    }
}

void ALDGameMode::OpenDailyVote(uint8 Segment)
{
    using namespace LDGameModePacingDetail;
    const auto& D = DemoContent->Get().Parameters.Daily;
    DailyVote = FDailyVote();
    DailyVote.Segment = Segment;
    DailyVote.bHeld = true;
    TArray<ELDDailyModifier> Used;
    for (const ELDDailyModifier Modifier : SegmentDaily) { if (Modifier != ELDDailyModifier::None) { Used.Add(Modifier); } }
    // DEV panel: a preset hotspot is the only candidate wherever it is allowed, so the vote settles on it at once.
    if (DevDailyPreset != ELDDailyModifier::None && LDPacing::DailyAllowed(DevDailyPreset, Segment)) { DailyVote.Candidates.Add(DevDailyPreset); }
    else { LDPacing::DrawDailyCandidates(SeedOf(MatchContext.LedgerMatch, 0xD0E0 + Segment), Segment, D.VoteCandidates, Used, DailyVote.Candidates); }
    DailyVote.ClosesAtMs = FMath::Min(AuthorityNowMs + D.VoteMs, Timeline.GetStepEndsAtMs());
    DailyVote.bOpen = !DailyVote.Candidates.IsEmpty();
    FString Ids;
    for (const ELDDailyModifier Modifier : DailyVote.Candidates) { Ids += FString(Ids.IsEmpty() ? TEXT("") : TEXT(",")) + LDPacing::DailyId(Modifier); }
    UE_LOG(LogLDMatch, Display, TEXT("LD_DAILY_VOTE_OPEN generation=%u segment=%u candidates=%s closes_at_ms=%lld"), MatchContext.Generation,
        Segment, *Ids, DailyVote.ClosesAtMs);
    bPublicMatchDirty = true;
}

bool ALDGameMode::CloseDailyVote(FString& Error)
{
    using namespace LDGameModePacingDetail;
    if (!DailyVote.bOpen) { Error.Reset(); return true; }
    if (!SegmentDaily.IsValidIndex(DailyVote.Segment))
    {
        Error = FString::Printf(TEXT("The hotspot vote names segment %u outside the match."), DailyVote.Segment);
        return false;
    }
    TArray<LDPacing::FDailyBallot> Ballots;
    for (int32 Order = 0; Order < RosterOrder.Num(); ++Order)
    {
        const FGuid& Id = RosterOrder[Order];
        const uint8* Choice = DailyVote.Ballots.Find(Id);
        if (!Choice) { continue; }
        const FLDGrowthBuild* Build = Development ? Development->FindBuild(Id) : nullptr;
        Ballots.Add({int32(*Choice), Build ? int32(Build->Level) : 0, Order});
    }
    DailyVote.Result = LDPacing::TallyDailyVote(DailyVote.Candidates, Ballots, SeedOf(MatchContext.LedgerMatch, 0xD0F0 + DailyVote.Segment));
    DailyVote.bOpen = false;
    SegmentDaily[DailyVote.Segment] = DailyVote.Result;
    UE_LOG(LogLDMatch, Display, TEXT("LD_DAILY_VOTE_CLOSE generation=%u segment=%u result=%s ballots=%d at_ms=%lld"), MatchContext.Generation,
        DailyVote.Segment, LDPacing::DailyId(DailyVote.Result), Ballots.Num(), AuthorityNowMs);
    bPublicMatchDirty = true;
    Error.Reset();
    return true;
}

bool ALDGameMode::AdvanceDailyVote(FString& Error)
{
    Error.Reset();
    if (!bDailyArmed || !DemoContent || !IsRestPhase(MatchContext)) { return true; }
    const uint8 Segment = Timeline.GetRestIndex();
    if (Timeline.IsRestBuildOpen() && (!DailyVote.bHeld || DailyVote.Segment != Segment) && SegmentDaily.IsValidIndex(Segment)
        && SegmentDaily[Segment] == ELDDailyModifier::None)
    {
        OpenDailyVote(Segment);
    }
    if (!DailyVote.bOpen) { return true; }
    int32 Humans = 0, Voted = 0;
    CountDailyVoters(Humans, Voted);
    const bool bDone = AuthorityNowMs >= DailyVote.ClosesAtMs || Humans == 0 || Voted >= Humans || DailyVote.Candidates.Num() == 1
        || !Timeline.IsRestBuildOpen();
    return bDone ? CloseDailyVote(Error) : true;
}

int64 ALDGameMode::NextDailyVoteDueMs() const
{
    if (!bDailyArmed || !IsRestPhase(MatchContext)) { return MAX_int64; }
    const uint8 Segment = Timeline.GetRestIndex();
    if (Timeline.IsRestBuildOpen() && (!DailyVote.bHeld || DailyVote.Segment != Segment) && SegmentDaily.IsValidIndex(Segment)
        && SegmentDaily[Segment] == ELDDailyModifier::None)
    {
        return AuthorityNowMs;
    }
    if (!DailyVote.bOpen) { return MAX_int64; }
    int32 Humans = 0, Voted = 0;
    CountDailyVoters(Humans, Voted);
    return Humans == 0 || Voted >= Humans || DailyVote.Candidates.Num() == 1 ? AuthorityNowMs : DailyVote.ClosesAtMs;
}

ELDDailyVoteResult ALDGameMode::SubmitDailyVote(ALDPlayerController& Controller, uint32 Generation, uint8 Segment, uint8 Choice)
{
    const FGuid Id = ContenderId(&Controller);
    if (!Id.IsValid() || !IsMemberPresent(Id)) { return ELDDailyVoteResult::NotContender; }
    if (Generation != MatchContext.Generation) { return ELDDailyVoteResult::StaleMatch; }
    const FLDContenderRecord* Record = nullptr;
    for (const auto& Pair : Contenders)
    {
        if (Pair.Value.State.ContenderId == Id) { Record = &Pair.Value; break; }
    }
    if (!Record || Record->bLeft || Record->Kind != ELDContenderKind::Human) { return ELDDailyVoteResult::NotContender; }
    if (DailyVote.bHeld && Segment != DailyVote.Segment) { return ELDDailyVoteResult::StaleVote; }
    if (!DailyVote.bOpen || !IsRestPhase(MatchContext) || AuthorityNowMs >= DailyVote.ClosesAtMs) { return ELDDailyVoteResult::NotOpen; }
    if (Choice >= DailyVote.Candidates.Num()) { return ELDDailyVoteResult::BadChoice; }
    const uint8* Before = DailyVote.Ballots.Find(Id);
    if (!Before || *Before != Choice)
    {
        DailyVote.Ballots.Add(Id, Choice);
        bPublicMatchDirty = true;
        UE_LOG(LogLDMatch, Display, TEXT("LD_DAILY_VOTE contender=%s segment=%u choice=%s"), *LDLog::Id(Id), Segment,
            LDPacing::DailyId(DailyVote.Candidates[Choice]));
    }
    return ELDDailyVoteResult::Accepted;
}

bool ALDGameMode::DailySegmentBounds(int64 T, int64& Start, int64& End) const
{
    if (!DemoContent) { return false; }
    const auto& P = DemoContent->Get().Parameters;
    for (int32 Segment = 0; Segment < FLDTimelineParameters::TimedSegments; ++Segment)
    {
        Start = LDPacing::FieldSegmentStartMs(P, Segment);
        End = LDPacing::FieldSegmentEndMs(P, Segment);
        if (End > Start && T >= Start && T < End) { return true; }
    }
    return false;
}

int64 ALDGameMode::NextDailyTriggerT(int64 T) const
{
    if (!DemoContent || IsShowdown()) { return MAX_int64; }
    const auto& D = DemoContent->Get().Parameters.Daily;
    const ELDDailyModifier Active = ActiveDaily();
    if (Active == ELDDailyModifier::Livestream)
    {
        return DailyMarksAtMs < 0 ? T : DailyMarksAtMs + D.LivestreamRefreshMs;
    }
    const bool bTyphoon = Active == ELDDailyModifier::Typhoon;
    if (!bTyphoon && Active != ELDDailyModifier::Swap) { return MAX_int64; }
    const int64 Interval = bTyphoon ? D.TyphoonIntervalMs : D.SwapIntervalMs;
    const int64 Warn = bTyphoon ? D.TyphoonWarnMs : D.SwapWarnMs;
    int64 Start = 0, End = 0;
    if (Interval <= 0 || !DailySegmentBounds(T, Start, End)) { return MAX_int64; }
    // A trigger missed by a late step still fires; then the next one's warning, then the trigger itself.
    const int64 Last = Start + (T - Start) / Interval * Interval;
    if (Last > Start && Last > DailyFiredT) { return T; }
    const int64 Next = Last + Interval;
    if (Next >= End) { return MAX_int64; }
    return Next > DailyWarnedT ? FMath::Max(T, Next - Warn) : Next;
}

bool ALDGameMode::AdvanceDailyField(int64 T, const FLDGameplayWritePermit& Permit, FString& Error)
{
    using namespace LDGameModePacingDetail;
    Error.Reset();
    const ELDDailyModifier Active = ActiveDaily();
    const auto& D = DemoContent->Get().Parameters.Daily;
    int64 Start = 0, End = 0;
    const bool bTimed = DailySegmentBounds(T, Start, End);
    // Typhoon: one wind per segment, from the match seed.
    const FVector2D Wind = [&]
    {
        if (Active != ELDDailyModifier::Typhoon || !bTimed) { return FVector2D::ZeroVector; }
        const double Angle = double(SeedOf(MatchContext.LedgerMatch, 0x7F0 + uint64(Timeline.GetFieldSegment())) % 3600) / 3600. * 2. * UE_DOUBLE_PI;
        return FVector2D(FMath::Cos(Angle), FMath::Sin(Angle));
    }();
    if (!Wind.Equals(DailyWind)) { DailyWind = Wind; bPublicMatchDirty = true; }
    if (Active != ELDDailyModifier::Swap && !DailySwapPairs.IsEmpty()) { DailySwapPairs.Reset(); DailySwapAtCm.Reset(); bPublicMatchDirty = true; }
    if (Active != ELDDailyModifier::Livestream && !DailyMarks.IsEmpty()) { DailyMarks.Reset(); DailyMarksAtMs = -1; bPublicMatchDirty = true; }
    if (Active == ELDDailyModifier::Livestream && (DailyMarksAtMs < 0 || T >= DailyMarksAtMs + D.LivestreamRefreshMs))
    {
        TArray<LDAirdrop::FCandidate> Feet;
        Combat->ReadLivingContenderFeet(Feet);
        DailyMarks.Reset();
        for (const LDAirdrop::FCandidate& Foot : Feet) { DailyMarks.Add({Foot.Contender, Foot.FootCm}); }
        DailyMarksAtMs = T;
        bPublicMatchDirty = true;
    }
    const bool bTyphoon = Active == ELDDailyModifier::Typhoon;
    if (!bTimed || (!bTyphoon && Active != ELDDailyModifier::Swap)) { return true; }
    const int64 Interval = bTyphoon ? D.TyphoonIntervalMs : D.SwapIntervalMs;
    const int64 Warn = bTyphoon ? D.TyphoonWarnMs : D.SwapWarnMs;
    if (Interval <= 0) { return true; }
    const int64 Last = Start + (T - Start) / Interval * Interval;
    if (Last > Start && Last > DailyFiredT)
    {
        DailyFiredT = Last;
        bPublicMatchDirty = true;
        if (bTyphoon)
        {
            if (!Combat->ApplyTyphoon(DailyWind, Cm(D.TyphoonPushCm), Permit, Error)) { return false; }
        }
        else
        {
            if (!Combat->ApplyDailySwap(DailySwapPairs, Permit, Error)) { return false; }
            DailySwapPairs.Reset();
            DailySwapAtCm.Reset();
        }
    }
    const int64 Next = Last + Interval;
    if (Next < End && Next > DailyWarnedT && T >= Next - Warn)
    {
        DailyWarnedT = Next;
        bPublicMatchDirty = true;
        if (!bTyphoon)
        {
            // Swap pairs: the living contenders in a seeded order, paired off; an odd one out stays put.
            TArray<LDAirdrop::FCandidate> Feet;
            Combat->ReadLivingContenderFeet(Feet);
            Feet.Sort([](const LDAirdrop::FCandidate& A, const LDAirdrop::FCandidate& B) { return A.Contender < B.Contender; });
            uint64 State = SeedOf(MatchContext.LedgerMatch, 0x5A9 + uint64(Next));
            for (int32 Index = Feet.Num() - 1; Index > 0; --Index)
            {
                State = LDAirdrop::Mix(State + 0x9E3779B97F4A7C15ull);
                Feet.Swap(Index, int32(State % uint64(Index + 1)));
            }
            DailySwapPairs.Reset();
            DailySwapAtCm.Reset();
            for (int32 Index = 0; Index + 1 < Feet.Num(); Index += 2)
            {
                DailySwapPairs.Add(Feet[Index].Contender);
                DailySwapPairs.Add(Feet[Index + 1].Contender);
                DailySwapAtCm.Add(Feet[Index].FootCm);
                DailySwapAtCm.Add(Feet[Index + 1].FootCm);
            }
        }
        UE_LOG(LogLDWorld, Display, TEXT("LD_DAILY_WARN t=%lld hotspot=%s fires_t=%lld pairs=%d"), T, LDPacing::DailyId(Active), Next,
            DailySwapPairs.Num() / 2);
    }
    return true;
}

void ALDGameMode::BuildDailyView(FLDDailyView& Out) const
{
    Out = FLDDailyView();
    Out.Segment = DailyVote.Segment;
    Out.Candidates = DailyVote.Candidates;
    for (const FGuid& Id : RosterOrder)
    {
        if (const uint8* Choice = DailyVote.Ballots.Find(Id)) { Out.Ballots.Add({Id, *Choice}); }
    }
    Out.bVoteOpen = DailyVote.bOpen;
    Out.VoteClosesAtMs = DailyVote.bOpen ? DailyVote.ClosesAtMs : 0;
    Out.Result = DailyVote.Result;
    Out.Active = ActiveDaily();
    Out.Wind = DailyWind;
    Out.SwapPairs = DailySwapPairs;
    Out.SwapAtCm = DailySwapAtCm;
    Out.Marks = DailyMarks;
    if (!DemoContent || !IsFieldRunning() || (Out.Active != ELDDailyModifier::Typhoon && Out.Active != ELDDailyModifier::Swap)) { return; }
    const auto& D = DemoContent->Get().Parameters.Daily;
    const bool bTyphoon = Out.Active == ELDDailyModifier::Typhoon;
    const int64 Interval = bTyphoon ? D.TyphoonIntervalMs : D.SwapIntervalMs;
    const int64 T = GetFieldNowMs();
    int64 Start = 0, End = 0;
    if (Interval <= 0 || !DailySegmentBounds(T, Start, End)) { return; }
    const int64 Next = Start + ((T - Start) / Interval + 1) * Interval;
    if (Next >= End) { return; }
    Out.NextTriggerAtMs = FieldDueAuthorityMs(Next);
    // From the converted trigger, so a warning already under way keeps its past start (a field time due now is never due).
    if (Out.NextTriggerAtMs < MAX_int64) { Out.WarnAtMs = Out.NextTriggerAtMs - (bTyphoon ? D.TyphoonWarnMs : D.SwapWarnMs); }
}
