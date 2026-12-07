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

// P6 field pacing (spec §10-§11): the match's daily modifiers, the mid-field objectives (spray mini flags and the arena),
// the death screen's spawn choice, delivery lockers, the second-hand dealer and the rain and typhoon.
// The rules are pure (World/LDFieldPacing.h); this file feeds them the committed feet and pays their rewards through the
// growth composite. Every timer is field progress T, so a rest pauses them like the other field timers.

namespace LDGameModePacingDetail
{
uint64 SeedOf(const FGuid& Match, uint64 Salt)
{
    return LDAirdrop::Mix((uint64(Match.A) << 32 | Match.B) ^ LDAirdrop::Mix((uint64(Match.C) << 32 | Match.D) + Salt));
}

double Cm(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; }

// The next multiple of Interval strictly after NowT (field T); MAX_int64 for a bad interval.
int64 NextMultiple(int64 NowT, int64 Interval)
{
    return Interval > 0 ? (NowT / Interval + 1) * Interval : MAX_int64;
}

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
            Inside += FVector::DistSquared2D(View.CentreCm, Presence.FootCm) <= FMath::Square(double(View.RadiusCm)) ? 1 : 0;
        }
        Close = FString::Printf(TEXT(" inside=%d scorers=%d"), Inside, Objective.ArenaDamageP2.Num());
    }
    UE_LOG(LogLDWorld, Display, TEXT("LD_OBJECTIVE serial=%u kind=%s phase=%u anchor=%s field_t_ms=%lld winner=%s%s"), View.Serial,
        View.Kind == ELDObjectiveKind::Arena ? TEXT("arena") : TEXT("mini_flag"), uint32(View.Phase), *View.AnchorId.ToString(), T,
        *LDLog::Id(View.Winner), *Close);
}
}

void ALDGameMode::ResetPacing()
{
    DailyModifiers.Reset();
    Objective = FLDObjectiveState();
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
#if WITH_DEV_AUTOMATION_TESTS
    // Build evaluation (-LDBuildEvaluation only): an armed Case plays without daily modifiers. They change combat (wet,
    // chill, shock, fog) and a typhoon pushes the duelists, so a drawn pair would be an uncontrolled factor of the Case.
    if (LDEvaluationSeeds::Armed()) { DailyModifiers.Reset(); }
    else if (!DevDailyPreset.IsEmpty()) { DailyModifiers = DevDailyPreset; }
    else
#endif
    LDPacing::DrawDailyModifiers(SeedOf(MatchContext.LedgerMatch, 0xDA11), P.Daily.Count, DailyModifiers);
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
    FString Ids;
    for (const ELDDailyModifier Modifier : DailyModifiers) { Ids += FString(Ids.IsEmpty() ? TEXT("") : TEXT(",")) + LDPacing::DailyId(Modifier); }
    FString Stocked;
    for (const FLDLockerState::FLocker& Locker : Lockers.Lockers) { Stocked += (Stocked.IsEmpty() ? TEXT("") : TEXT(",")) + Locker.Point.Id.ToString(); }
    UE_LOG(LogLDWorld, Display, TEXT("LD_PACING_BEGIN generation=%u daily=%s lockers=%s peddler_t_ms=%lld peddler_camp=%s"),
        MatchContext.Generation, *Ids, *Stocked, Peddler.AppearT, *Peddler.CampAnchor.ToString());
    Error.Reset();
    return true;
}

int64 ALDGameMode::NextPacingDueMs() const
{
    using namespace LDGameModePacingDetail;
    if (!IsFieldRunning() || IsShowdown() || !DemoContent) { return MAX_int64; }
    const int64 T = GetFieldNowMs();
    const auto& D = DemoContent->Get().Parameters.Daily;
    int64 Due = FMath::Min(Objective.NextDueT(T), Lockers.NextDueT(T));
    if (!Peddler.bSpawned && Peddler.AppearT > T) { Due = FMath::Min(Due, Peddler.AppearT); }
    if (Peddler.bSpawned && !Peddler.bGone && Peddler.LeaveT > T) { Due = FMath::Min(Due, Peddler.LeaveT); }
    if (HasDaily(ELDDailyModifier::Rain)) { Due = FMath::Min(Due, NextMultiple(T, D.RainIntervalMs)); }
    if (HasDaily(ELDDailyModifier::Typhoon)) { Due = FMath::Min(Due, NextMultiple(T, D.TyphoonIntervalMs)); }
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
    // The arena settles at its close: the winner is judged from the living feet now; its reward is paid in Transactions.
    if (Objective.View.Kind == ELDObjectiveKind::Arena && Objective.View.Phase == ELDObjectivePhase::Open && T >= Objective.View.ClosesAtT)
    {
        TArray<LDFieldPacing::FPresence> Living;
        BuildPacingPresence(Living);
        if (Objective.SettleArena(T, Living))
        {
            bObjectiveRewardOwed = Objective.View.Winner.IsValid();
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
    // Spec §11.1 rain: every DAILY.RainIntervalSec of field T, DAILY.RainPuddles puddles at random legal field points.
    if (HasDaily(ELDDailyModifier::Rain) && P.Daily.RainIntervalMs > 0 && T > 0 && T % P.Daily.RainIntervalMs == 0)
    {
        if (!Combat->SpawnDailyRain(SeedOf(MatchContext.LedgerMatch, 0x4A1 + uint64(T)), P.Daily.RainPuddles, Permit, Error)) { return false; }
    }
    // Spec §11.1 typhoon: every DAILY.TyphoonIntervalSec of field T, everyone and every ground state is blown the same way.
    if (HasDaily(ELDDailyModifier::Typhoon) && P.Daily.TyphoonIntervalMs > 0 && T > 0 && T % P.Daily.TyphoonIntervalMs == 0)
    {
        const double Angle = double(SeedOf(MatchContext.LedgerMatch, 0x7F0 + uint64(T)) % 3600) / 3600. * 2. * UE_DOUBLE_PI;
        if (!Combat->ApplyTyphoon(FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)), Cm(P.Daily.TyphoonPushCm), Permit, Error)) { return false; }
    }
    // 摸底: the camp layer refreshes every MILESTONE.ScoutRefreshSec and reaches only the holders of the brains milestone.
    const int64 NowMs = Permit.GetBoundary().AtMs;
    RefreshZoneContestMasks(NowMs);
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
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!Development)
    {
        Error = TEXT("A field pacing reward needs the development domain.");
        return false;
    }
    return PayFieldReward(Recipient, Event, Serial, 0, Offer, Permit, Error);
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
    // The arena winner: a five-card offer.
    if (bObjectiveRewardOwed)
    {
        bObjectiveRewardOwed = false;
        const FLDObjectiveView& View = Objective.View;
        if (!PayPacingReward(View.Winner, TEXT("arena"), View.Serial, ELDFieldRewardKind::ArenaOffer, Permit, Error)) { return false; }
    }
    // Lockers: the public ones that are out, their channels and openings.
    TArray<TPair<int32, FGuid>> Opened;
    bool bLockerChanged = false;
    Lockers.Step(T, Living, Opened, bLockerChanged);
    if (bLockerChanged) { bPublicMatchDirty = true; }
    for (const TPair<int32, FGuid>& Open : Opened)
    {
        const FLDLockerState::FLocker& Locker = Lockers.Lockers[Open.Key];
        // Spec §11.3: every locker holds a card offer.
        UE_LOG(LogLDWorld, Display, TEXT("LD_LOCKER_OPEN locker=%s contender=%s prize=cards field_t_ms=%lld"), *Locker.Point.Id.ToString(),
            *LDLog::Id(Open.Value), T);
        if (!PayPacingReward(Open.Value, TEXT("locker"), uint64(Open.Key) + 1, ELDFieldRewardKind::LockerOffer, Permit, Error))
        { return false; }
    }
    Error.Reset();
    return true;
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

void ALDGameMode::OpenSpawnChoice(const FGuid& Contender, uint32 Life, int64 AtMs)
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
        Choice.DeadlineMs = AtMs + Content.Parameters.SpawnChoiceMs;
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
