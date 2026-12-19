#include "Framework/LDGameMode.h"
#include "Framework/LDFieldRewardEvents.h"
#include "Character/LDCharacter.h"
#include "Combat/LDCombatDirector.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "World/LDCampDirector.h"
#include "Engine/World.h"
#include "Components/CapsuleComponent.h"

bool ALDGameMode::BeginShowdown(const FLDGameplayWritePermit& Permit, FString& Error)
{
    const auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    const FLDShowdownParameters& Settings = ShowdownRules;
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None
        || !DemoContent || !Registry || !Camps || !Settings.Validate(Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("Turf Rush requires the registered world, the camp owner, its configuration and entry permit."); }
        return false;
    }
    // The final runs on the field streets: its only turf is the main flagpole circle, its gates the semantic delivery
    // anchors, wherever the author placed them.
    const FLDMapBinding* Flagpole = Registry->Resolve(CaptureCircle.CaptureId, Registry->Generation);
    if (!Flagpole || !Flagpole->Floor.IsValid() || !CaptureCircle.IsValid())
    {
        Error = TEXT("Turf Rush needs the registered main flagpole on its ground.");
        return false;
    }
    TurfFloorZ = Flagpole->Position.Z;
    GateFloorZ.Reset();
    TArray<FLDTurfGate> Gates;
    for (int32 Index = 0; Index < LDDemoWorld::FinalDeliveryCount; ++Index)
    {
        const FName Id(*LDDemoWorld::FinalDeliveryId(Index));
        const FLDMapBinding* Binding = Registry->Resolve(Id, Registry->Generation);
        if (!Binding)
        {
            Error = FString::Printf(TEXT("Turf Rush needs the registered delivery gate %s."), *Id.ToString());
            return false;
        }
        Gates.Add({Id, FVector2D(Binding->Position), Settings.DeliveryRadiusCm});
        GateFloorZ.Add(Binding->Position.Z);
    }
    FLDTurfRushParams Rush;
    Rush.WinScore = Settings.WinScore;
    Rush.DeliverMs = Settings.DeliverMs;
    Rush.LifeMs = Settings.EmblemLifeMs;
    Rush.PickupRadiusCm = Settings.PickupRadiusCm;
    Rush.PickupFloorMs = Settings.EmblemPickupFloorMs;
    CaptureReducer.SetRatchets(Settings.SprayFloorsMs);
    if (!TurfRush.Begin(Rush, Gates, Error)) { return false; }
    // The streets hold only the final: the field's monsters leave (the rest already cleared recovery packs, airdrops and
    // ground effects, and every field event is over).
    if (!Camps->ClearForFinal(Permit, Error)) { return false; }
    ResetTurfTransients();
    Showdown = {};
    Showdown.bStarted = true;
    Showdown.StartedAtMs = Permit.GetBoundary().AtMs;
    if (!LDMatchLifecycle::AddDurationMs(Showdown.StartedAtMs, Settings.DurationMs, Showdown.EndsAtMs, Error)) { return false; }
    Showdown.SprayMs = Settings.SprayMs;
    Showdown.SprayFloorsMs = Settings.SprayFloorsMs;
    Showdown.DeliverMs = Settings.DeliverMs;
    Showdown.EmblemLifeMs = Settings.EmblemLifeMs;
    Showdown.WinScore = Settings.WinScore;
    // Phase 2F: the 加速带 pads the level placed (none: off) and the turf -> gate main and side routes.
    BeginChase(Gates);
    bShowdownClosePending = false;
    int64 OpensAt = 0;
    if (!LDMatchLifecycle::AddDurationMs(Showdown.StartedAtMs, Settings.UnlockDelayMs, OpensAt, Error)
        || !CaptureReducer.ScheduleOpen(OpensAt, Error)) { return false; }
    UE_LOG(LogLDMatch, Display, TEXT("LD_SHOWDOWN_BEGIN generation=%u at_ms=%lld opens_at_ms=%lld ends_at_ms=%lld gates=%d"),
        MatchContext.Generation, Showdown.StartedAtMs, OpensAt, Showdown.EndsAtMs, Gates.Num());
    TRACE_BOOKMARK(TEXT("LD showdown"));
    return true;
}

void ALDGameMode::ResetTurfTransients()
{
    TurfLastFoot.Reset();
    TurfLastDelivery.Reset();
    TurfMarkerCm.Reset();
    PendingEmblemKnocks.Reset();
    PendingDeliveryAdvances.Reset();
    TurfShoves.Reset();
    TurfPrevBodies.Reset();
    TurfPrevStepAtMs = -1;
    PendingMintRewards.Reset();
    CarrierTrails.Reset();
}

int64 ALDGameMode::NextShowdownDueMs() const
{
    if (!IsGameplayWriteOpen(MatchContext) || !Showdown.bStarted || Timeline.IsCountdownPaused()) { return MAX_int64; }
    int64 Due = Showdown.EndsAtMs;
    // Delivery channels and emblem expiries land exactly on their instants.
    for (const auto& Pair : TurfRush.GetDeliveries())
    {
        if (Pair.Value.DueAtMs > AuthorityNowMs) { Due = FMath::Min(Due, Pair.Value.DueAtMs); }
    }
    for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
    {
        if (Emblem.ExpireAtMs > AuthorityNowMs) { Due = FMath::Min(Due, Emblem.ExpireAtMs); }
    }
    // Phase 2F: every sonar pulse and the end of a 画地为牢 hold land on their instants.
    const int64 ChaseDue = NextChaseDueMs();
    if (ChaseDue > AuthorityNowMs) { Due = FMath::Min(Due, ChaseDue); }
    // 终局狂潮: the second hotspot joins on its exact instant, SHOWDOWN.OvertimeDailyRemainingSec before the end.
    if (bDailyArmed && OvertimeDaily == ELDDailyModifier::None && DemoContent)
    {
        const int64 RemainingMs = DemoContent->Get().Parameters.ShowdownOvertimeDailyRemainingMs;
        if (RemainingMs > 0 && Showdown.EndsAtMs - RemainingMs > AuthorityNowMs) { Due = FMath::Min(Due, Showdown.EndsAtMs - RemainingMs); }
    }
    return Due;
}

void ALDGameMode::FillTurfStandings(TArray<FLDTurfStanding>& Rows) const
{
    Rows.Reset();
    for (const FGuid& Id : RosterOrder)
    {
        if (!IsMemberPresent(Id)) { continue; }
        FLDTurfStanding& Row = Rows.AddDefaulted_GetRef();
        Row.Contender = Id;
        if (const FLDTurfScore* Score = TurfRush.GetScores().Find(Id))
        {
            Row.Score = Score->Score;
            Row.ReachedAtMs = Score->ReachedAtMs;
        }
        Row.Sprays = CaptureReducer.GetCompletedSprays(Id);
    }
}

void ALDGameMode::FillResultDecider(FLDResultView& View) const
{
    View.Decider = ELDResultDecider::None;
    View.DecidingEmblem = 0;
    View.WinnerAtCm = FVector::ZeroVector;
    if (!View.Winner.IsValid()) { return; }
    const FLDLifeRecord* Life = Lives.Find(View.Winner);
    const APawn* Body = Life ? Life->Actor.Get() : nullptr;
    // The champion's feet, as TurfLastFoot records them for a champion without a body.
    if (const auto* Character = Cast<ACharacter>(Body))
    {
        View.WinnerAtCm = Character->GetActorLocation() - FVector(0, 0, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    }
    else if (Body) { View.WinnerAtCm = Body->GetActorLocation(); }
    else if (const FVector* Foot = TurfLastFoot.Find(View.Winner)) { View.WinnerAtCm = *Foot; }
    if (View.Reason == ELDMatchEndReason::ScoreReached)
    {
        // The winning delivery is the champion's latest one, at the winning score.
        const int32* Delivery = TurfLastDelivery.Find(View.Winner);
        if (Delivery && *Delivery > 0 && *Delivery == TurfRush.GetScore(View.Winner))
        {
            View.Decider = ELDResultDecider::Delivery;
            View.DecidingEmblem = *Delivery;
        }
    }
    else if (View.Reason == ELDMatchEndReason::ScoreTimeout)
    {
        TArray<FLDTurfStanding> Rows;
        FillTurfStandings(Rows);
        static const ELDResultDecider ByCriterion[] = {ELDResultDecider::Score, ELDResultDecider::EarlierScore,
            ELDResultDecider::Sprays};
        const int32 Criterion = FLDTurfRush::TimeoutDecidingCriterion(Rows, View.Winner);
        if (Criterion >= 0 && Criterion < int32(UE_ARRAY_COUNT(ByCriterion))) { View.Decider = ByCriterion[Criterion]; }
    }
}

void ALDGameMode::LogTurfEvents(const TArray<FLDTurfEvent>& Events) const
{
    static const TCHAR* Names[] = {TEXT("MINT"), TEXT("DROP"), TEXT("PICKUP"), TEXT("EXPIRE"), TEXT("DELIVER_START"),
        TEXT("DELIVER_BREAK"), TEXT("DELIVER"), TEXT("DELIVER_HELD"), TEXT("DELIVER_RESUME")};
    for (const FLDTurfEvent& Event : Events)
    {
        UE_LOG(LogLDMatch, Display, TEXT("LD_TURF_%s generation=%u contender=%s emblem=%llu gate=%s score=%d at_ms=%lld pos=%s"),
            Names[uint8(Event.Kind)], MatchContext.Generation, *LDLog::Id(Event.Contender), Event.Emblem,
            *Event.Gate.ToString(), Event.Score, Event.AtMs, *LDLog::Cm(Event.PositionCm));
    }
}

bool ALDGameMode::StepTurfRush(const FLDGameplayWritePermit& Permit, int64 AtMs, TOptional<FLDTurfWin>& Proposal, bool& bOutChanged,
    FString& Error)
{
    bOutChanged = false;
    if (!TurfRush.IsActive()) { return true; }
    TArray<FLDTurfBodySample> Bodies;
    for (int32 Seat = 0; Seat < RosterOrder.Num(); ++Seat)
    {
        const FGuid& Id = RosterOrder[Seat];
        const FLDLifeRecord* Life = Lives.Find(Id);
        FLDCombatBodyRef Body;
        FVector Foot;
        if (!IsMemberPresent(Id) || !Life || !ReadLivingBody(Id, Body, Foot)) { continue; }
        TurfLastFoot.Add(Id, Foot);
        // P4-B: a disconnected carrier counts as gone at once (the emblem drops where he stands); he picks nothing up.
        if (IsContenderDisconnected(Id)) { continue; }
        FLDTurfBodySample& Row = Bodies.AddDefaulted_GetRef();
        Row.Contender = Id;
        Row.Life = Body.Victim.Life;
        Row.FootCm = Foot;
        Row.bAlive = true;
        Row.bProtected = Life->ProtectedUntilMs > AtMs;
        Row.Seat = Seat;
        Row.PushSerial = Combat ? Combat->ReadKnockbackSerial(Body) : 0;
    }
    TArray<FLDTurfEvent> Events;
    // A full spray mints the wave's emblem at its own instant inside the step; the sprayer carries it from his foot. His
    // shield lands at once, before any later hit; his attribute points settle at the next Transactions boundary, and no
    // result locks before they do.
    for (const FLDCaptureMint& Mint : CaptureReducer.TakeMints())
    {
        const FVector* Foot = TurfLastFoot.Find(Mint.Owner);
        TurfRush.Mint(Mint.Owner, Foot ? *Foot : FVector(CaptureCircle.CenterCm.X, CaptureCircle.CenterCm.Y, TurfFloorZ), Mint.AtMs, Events);
        const FLDTurfEvent* Minted = Events.FindByPredicate([](const FLDTurfEvent& Each) { return Each.Kind == ELDTurfEventKind::Minted; });
        if (!Minted) { continue; }
        FLDCombatBodyRef Body;
        FVector Living;
        if (Combat && ReadLivingBody(Mint.Owner, Body, Living)
            && !Combat->GrantMintShield(Body, ShowdownRules.MintShieldMaxHPBp, ShowdownRules.MintShieldMs, Permit, Error))
        { return false; }
        const uint32 Spray = CaptureReducer.GetCompletedSprays(Mint.Owner);
        if (Spray <= uint32(FMath::Clamp<int64>(ShowdownRules.SprayPointCap, 0, MAX_uint32)))
        { PendingMintRewards.Add({Mint.Owner, Minted->Emblem, Spray}); }
    }
    // A carrier who died or left since the last boundary drops it where he was last alive (P3-E: 击落 or left, for the
    // result's wave story).
    TArray<FGuid> Fallen;
    for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
    {
        if (Emblem.IsCarried() && !Bodies.ContainsByPredicate([&](const FLDTurfBodySample& Row) { return Row.Contender == Emblem.Carrier; }))
        { Fallen.Add(Emblem.Carrier); }
    }
    for (const FGuid& Id : Fallen)
    {
        TurfRush.Drop(Id, TurfLastFoot.FindRef(Id), AtMs, Events,
            IsMemberPresent(Id) && !IsContenderDisconnected(Id) ? ELDTurfLoss::Shot : ELDTurfLoss::Left);
    }
    // 掏兜: a full pickpocket stack knocks a living carrier's emblem down at his feet; he cannot take it back at once.
    const int64 RegrabMs = DemoContent ? DemoContent->Get().Parameters.Milestone.PickpocketRegrabMs : 0;
    for (const FLDEmblemKnock& Knock : PendingEmblemKnocks)
    {
        if (TurfRush.Knock(Knock.Carrier, TurfLastFoot.FindRef(Knock.Carrier), AtMs, RegrabMs, Events))
        {
            if (Combat) { Combat->NoteEmblemKnocked(Knock.Source, Knock.Carrier); }
            UE_LOG(LogLDMatch, Display, TEXT("LD_MILESTONE_PICKPOCKET generation=%u carrier=%s source=%s at_ms=%lld"), MatchContext.Generation,
                *LDLog::Id(Knock.Carrier), *LDLog::Id(Knock.Source), AtMs);
        }
    }
    PendingEmblemKnocks.Reset();
    // Phase 2F: 画地为牢 holds on the gate and the 加速带 pads, before the reads step.
    if (!StepChaseBeforeRush(Permit, AtMs, Bodies, Error)) { return false; }
    // TURF.DeliverKillAdvanceSec: a reading carrier's push or pull that moved a rival standing in his gate out of it since
    // the last boundary, like his kill of one standing in it (NoteDeliveryKill), advances his read before the reads step,
    // so a read it completes with nobody left in the gate delivers at once.
    for (const auto& Pair : TurfRush.GetDeliveries())
    {
        const FLDTurfDelivery& OpenRead = Pair.Value;
        const FLDTurfGate* ReadGate = OpenRead.bLeftGate ? nullptr
            : TurfRush.GetGates().FindByPredicate([&OpenRead](const FLDTurfGate& Each) { return Each.Id == OpenRead.Gate; });
        if (!ReadGate) { continue; }
        for (const FLDTurfBodySample& Row : Bodies)
        {
            const FLDTurfBodySample* Earlier = TurfPrevBodies.Find(Row.Contender);
            const FLDTurfShove* Shove = TurfShoves.Find(Row.Contender);
            if (Row.Contender == Pair.Key || !Earlier || Earlier->Life != Row.Life || Earlier->bProtected
                || !ReadGate->Contains(Earlier->FootCm) || ReadGate->Contains(Row.FootCm)
                || !Shove || Shove->Source != Pair.Key || Shove->UntilMs < TurfPrevStepAtMs) { continue; }
            PendingDeliveryAdvances.Add({Pair.Key, Row.Contender, false});
        }
    }
    TurfPrevBodies.Reset();
    for (const FLDTurfBodySample& Row : Bodies) { TurfPrevBodies.Add(Row.Contender, Row); }
    TurfPrevStepAtMs = AtMs;
    bool bAdvanced = false;
    const int64 KillAdvanceMs = DemoContent ? DemoContent->Get().Parameters.TurfDeliverKillAdvanceMs : 0;
    for (const FLDDeliveryAdvance& Advance : PendingDeliveryAdvances)
    {
        if (!TurfRush.AdvanceDelivery(Advance.Carrier, KillAdvanceMs, AtMs)) { continue; }
        bAdvanced = true;
        const FLDTurfDelivery& AdvancedRead = TurfRush.GetDeliveries().FindChecked(Advance.Carrier);
        UE_LOG(LogLDMatch, Display, TEXT("LD_TURF_DELIVER_ADVANCE generation=%u contender=%s victim=%s cause=%s gate=%s held=%d kept_ms=%lld due_ms=%lld advance_ms=%lld at_ms=%lld"),
            MatchContext.Generation, *LDLog::Id(Advance.Carrier), *LDLog::Id(Advance.Victim), Advance.bKill ? TEXT("kill") : TEXT("knockout"),
            *AdvancedRead.Gate.ToString(), AdvancedRead.bHeld ? 1 : 0, AdvancedRead.KeptMs, AdvancedRead.DueAtMs, KillAdvanceMs, AtMs);
    }
    PendingDeliveryAdvances.Reset();
    TArray<FGuid> Reached;
    if (!TurfRush.Step(AtMs, Bodies, Events, Reached, Error)) { return false; }
    LogTurfEvents(Events);
    for (const FLDTurfEvent& Event : Events)
    {
        if (Event.Kind == ELDTurfEventKind::Delivered) { TurfLastDelivery.Add(Event.Contender, Event.Score); }
    }
    // 交章读条停表: a read held the emblem's life still, so its public expiry moved on with this boundary.
    bOutChanged = !Events.IsEmpty() || TurfRush.GetFrozenMs() > 0 || bAdvanced;
    // The wave ends once its emblem is gone (delivered or expired): the closed turf reopens a cooldown later.
    if (CaptureReducer.GetState() == ELDCircleState::Closed && CaptureReducer.GetReopenAtMs() == 0 && !TurfRush.HasEmblem())
    {
        int64 ReopenAt = 0;
        if (!LDMatchLifecycle::AddDurationMs(AtMs, ShowdownRules.CooldownMs, ReopenAt, Error)
            || !CaptureReducer.ScheduleReopen(ReopenAt, Error)) { return false; }
        UE_LOG(LogLDMatch, Display, TEXT("LD_TURF_REOPEN_SCHEDULED generation=%u at_ms=%lld reopen_ms=%lld"), MatchContext.Generation,
            AtMs, ReopenAt);
        bOutChanged = true;
    }
    // Phase 2F: the carriers' 8 s stall overheat and their sonar pulses (FLDCarrierLocator, shared with the F3 escort): a
    // marker every CHASE.SonarPulseSec at where he stood CHASE.SonarDelaySec ago (跑没影: MILESTONE.GhostDelaySec), live while
    // he reads at a gate or overheats.
    StepChaseAfterRush(AtMs, bOutChanged);
    // SHOWDOWN.RespawnGate*: the dead contenders' final respawn choices follow the threat on the gates.
    TArray<FGuid> Choosing;
    SpawnChoices.GetKeys(Choosing);
    for (const FGuid& Id : Choosing)
    {
        if (!GuardFinalSpawnChoice(Id)) { continue; }
        if (ALDPlayerController* Controller = FindContenderController(Id)) { SyncOwner(Controller); }
    }
    if (!Reached.IsEmpty())
    {
        // One emblem at a time: at most one delivery wins at an instant.
        Proposal = FLDTurfWin{Reached[0], AtMs};
    }
    return true;
}

void ALDGameMode::NoteDeliveryKill(const FGuid& Killer, const FGuid& Victim, const FVector& VictimFootCm)
{
    const FLDTurfDelivery* OpenRead = TurfRush.IsActive() ? TurfRush.GetDeliveries().Find(Killer) : nullptr;
    const FLDTurfGate* ReadGate = OpenRead && !OpenRead->bLeftGate
        ? TurfRush.GetGates().FindByPredicate([OpenRead](const FLDTurfGate& Each) { return Each.Id == OpenRead->Gate; }) : nullptr;
    if (ReadGate && Killer != Victim && ReadGate->Contains(VictimFootCm)) { PendingDeliveryAdvances.Add({Killer, Victim, true}); }
}

void ALDGameMode::NoteTurfShove(const FGuid& Victim, const FGuid& Source, int64 UntilMs)
{
    if (!TurfRush.IsActive() || !Source.IsValid() || Source == Victim) { return; }
    FLDTurfShove& Shove = TurfShoves.FindOrAdd(Victim);
    Shove.Source = Source;
    Shove.UntilMs = UntilMs;
}

bool ALDGameMode::CloseShowdownIfDue(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!Showdown.bStarted || Timeline.IsCountdownPaused()) { return true; }
    const int64 Now = Permit.GetBoundary().AtMs;
    // Respawns are unlimited: the field runs to its end while anyone is still in the room.
    const bool bAnyone = RosterOrder.ContainsByPredicate([this](const FGuid& Id) { return IsMemberPresent(Id); });
    if (Now < Showdown.EndsAtMs && bAnyone) { return true; }
    bShowdownClosePending = true;
    if (HasPendingRewardRetries())
    {
        // The timeout waits for a settlement boundary at the same instant; one that still owes a reward fails like a held win.
        if (!bSettlementStep) { return true; }
        bShowdownClosePending = false;
        Error = TEXT("The settlement boundary still owes a reward; the timeout cannot lock over it.");
        return false;
    }
    bShowdownClosePending = false;
    TArray<FLDTurfStanding> Rows;
    FillTurfStandings(Rows);
    const FGuid Winner = bAnyone ? FLDTurfRush::ResolveTimeout(Rows) : FGuid();
    UE_LOG(LogLDMatch, Display, TEXT("LD_TURF_END generation=%u reason=timeout winner=%s at_ms=%lld"), MatchContext.Generation,
        *LDLog::Id(Winner), FMath::Min(Now, Showdown.EndsAtMs));
    return TryCloseMatch(Winner.IsValid() ? ELDMatchEndReason::ScoreTimeout : ELDMatchEndReason::NoChampion,
        Winner, FMath::Min(Now, Showdown.EndsAtMs), Error);
}

bool ALDGameMode::SettleMintRewards(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (PendingMintRewards.IsEmpty()) { return true; }
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None
        && ValidateWritePermit(Permit, ELDCommitPhase::DeathsAndRewards) != ELDCommitReject::None)
    {
        Error = TEXT("Spray points settle only with the current Transactions or settlement DeathsAndRewards permit.");
        return false;
    }
    const TArray<FLDMintReward> Due = MoveTemp(PendingMintRewards);
    PendingMintRewards.Reset();
    for (const FLDMintReward& Reward : Due)
    {
        if (!PayFieldReward(Reward.Sprayer, LDFieldRewardEvent::FinalSpray, Reward.Emblem, 0, ELDFieldRewardKind::FinalSpray, Permit, Error))
        { return false; }
    }
    return true;
}
