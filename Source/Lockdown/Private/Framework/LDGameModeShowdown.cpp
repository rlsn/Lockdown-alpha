#include "Framework/LDGameMode.h"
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
    // The final runs on the field streets. The turfs and delivery gates are their semantic anchors, wherever the author
    // placed them.
    TArray<FLDCaptureCircle> Circles;
    TurfFloorZ.Reset();
    GateFloorZ.Reset();
    for (int32 Index = 0; Index < LDDemoWorld::FinalTurfCount; ++Index)
    {
        const FName Id(*LDDemoWorld::FinalTurfId(Index));
        const FLDMapBinding* Binding = Registry->Resolve(Id, Registry->Generation);
        if (!Binding || !Binding->Floor.IsValid())
        {
            Error = FString::Printf(TEXT("Turf Rush needs the registered turf anchor %s on its ground."), *Id.ToString());
            return false;
        }
        FLDCaptureCircle& Circle = Circles.AddDefaulted_GetRef();
        Circle.CaptureId = Id;
        Circle.CenterCm = FVector2D(Binding->Position);
        Circle.Ground = Binding->Floor;
        Circle.RadiusCm = CaptureBaseRadiusCm;
        Circle.bAnyGround = false;
        TurfFloorZ.Add(Binding->Position.Z);
    }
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
    Rush.DropKeepMs = Settings.DropKeepMs;
    Rush.PickupRadiusCm = Settings.PickupRadiusCm;
    const FLDProtoSettings& Proto = LDProto::Settings();
    Rush.bContestPauses = Proto.bDeliveryContest;
    const FLDDemoContentParameters& ContentParams = DemoContent->Get().Parameters;
    CaptureCircle = Circles[0];
    ++CaptureCircleSerial;
    CaptureReducer.SetShowdownRatchets(ContentParams.ShowdownSprayRatchetMs, ContentParams.ShowdownGuardRatchetMs);
    if (!TurfRush.Begin(Rush, Gates, Error)) { return false; }
    CaptureReducer.SetMintPrototype(Proto.bMintReset, Proto.TurfDormantMs);
    ExtraTurfs.Reset();
    for (int32 Index = 1; Index < Circles.Num(); ++Index)
    {
        FLDExtraTurf& Turf = ExtraTurfs.AddDefaulted_GetRef();
        Turf.Circle = Circles[Index];
        if (!Turf.Reducer.BeginSibling(CaptureReducer, Error)) { return false; }
    }
    // The streets hold only the final: the field's monsters leave (the rest already cleared recovery packs, airdrops and
    // ground effects, and every field event is over).
    if (!Camps->ClearForFinal(Permit, Error)) { return false; }
    TurfLastFoot.Reset();
    TurfLastDelivery.Reset();
    TurfMarkerCm.Reset();
    PendingEmblemKnocks.Reset();
    CarrierTrails.Reset();
    TurfMarkerAtMs = 0;
    Showdown = {};
    Showdown.bStarted = true;
    Showdown.StartedAtMs = Permit.GetBoundary().AtMs;
    if (!LDMatchLifecycle::AddDurationMs(Showdown.StartedAtMs, Settings.DurationMs, Showdown.EndsAtMs, Error)) { return false; }
    Showdown.SprayMs = Settings.SprayMs;
    Showdown.GuardMs = Settings.GuardMs;
    Showdown.DeliverMs = Settings.DeliverMs;
    Showdown.WinScore = Settings.WinScore;
    bShowdownClosePending = false;
    int64 OpensAt = 0;
    if (!LDMatchLifecycle::AddDurationMs(Showdown.StartedAtMs, Settings.UnlockDelayMs, OpensAt, Error)
        || !CaptureReducer.ScheduleOpen(OpensAt, Error)) { return false; }
    for (FLDExtraTurf& Turf : ExtraTurfs)
    {
        if (!Turf.Reducer.ScheduleOpen(OpensAt, Error)) { return false; }
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_SHOWDOWN_BEGIN generation=%u at_ms=%lld opens_at_ms=%lld ends_at_ms=%lld turfs=%d gates=%d"),
        MatchContext.Generation, Showdown.StartedAtMs, OpensAt, Showdown.EndsAtMs, Circles.Num(), Gates.Num());
    TRACE_BOOKMARK(TEXT("LD showdown"));
    return true;
}

int64 ALDGameMode::NextShowdownDueMs() const
{
    if (!IsGameplayWriteOpen(MatchContext) || !Showdown.bStarted || Timeline.IsCountdownPaused()) { return MAX_int64; }
    int64 Due = Showdown.EndsAtMs;
    // Delivery channels and ground emblems land exactly on their instants.
    for (const auto& Pair : TurfRush.GetDeliveries())
    {
        if (Pair.Value.DueAtMs > AuthorityNowMs) { Due = FMath::Min(Due, Pair.Value.DueAtMs); }
    }
    for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
    {
        if (!Emblem.IsCarried() && Emblem.ExpireAtMs > AuthorityNowMs) { Due = FMath::Min(Due, Emblem.ExpireAtMs); }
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
        for (int32 Index = 0; Index < TurfCount(); ++Index)
        {
            const FLDCaptureReducer& Reducer = TurfReducer(Index);
            Row.TurfsOwned += Reducer.GetGraffitiOwner() == Id ? 1 : 0;
            Row.GuardMs += Reducer.GetBankedGuardMs(Id);
        }
    }
}

void ALDGameMode::FillResultDecider(FLDResultView& View) const
{
    View.Decider = ELDResultDecider::None;
    View.DecidingGate = 0;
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
        const TPair<uint8, int32>* Delivery = TurfLastDelivery.Find(View.Winner);
        if (Delivery && Delivery->Value > 0 && Delivery->Value == TurfRush.GetScore(View.Winner))
        {
            View.Decider = ELDResultDecider::Delivery;
            View.DecidingGate = Delivery->Key;
            View.DecidingEmblem = Delivery->Value;
        }
    }
    else if (View.Reason == ELDMatchEndReason::ScoreTimeout)
    {
        TArray<FLDTurfStanding> Rows;
        FillTurfStandings(Rows);
        static const ELDResultDecider ByCriterion[] = {ELDResultDecider::Score, ELDResultDecider::EarlierScore,
            ELDResultDecider::TurfsHeld, ELDResultDecider::GuardTime};
        const int32 Criterion = FLDTurfRush::TimeoutDecidingCriterion(Rows, View.Winner);
        if (Criterion >= 0 && Criterion < int32(UE_ARRAY_COUNT(ByCriterion))) { View.Decider = ByCriterion[Criterion]; }
    }
}

void ALDGameMode::LogTurfEvents(const TArray<FLDTurfEvent>& Events) const
{
    static const TCHAR* Names[] = {TEXT("MINT"), TEXT("DROP"), TEXT("PICKUP"), TEXT("EXPIRE"), TEXT("DELIVER_START"),
        TEXT("DELIVER_BREAK"), TEXT("DELIVER")};
    for (const FLDTurfEvent& Event : Events)
    {
        UE_LOG(LogLDMatch, Display, TEXT("LD_TURF_%s generation=%u contender=%s emblem=%llu turf=%u gate=%s score=%d at_ms=%lld pos=%s"),
            Names[uint8(Event.Kind)], MatchContext.Generation, *LDLog::Id(Event.Contender), Event.Emblem, uint32(Event.Turf),
            *Event.Gate.ToString(), Event.Score, Event.AtMs, *LDLog::Cm(Event.PositionCm));
    }
}

bool ALDGameMode::StepTurfRush(int64 AtMs, TOptional<FLDTurfWin>& Proposal, bool& bOutChanged, FString& Error)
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
        FLDTurfBodySample& Row = Bodies.AddDefaulted_GetRef();
        Row.Contender = Id;
        Row.Life = Body.Victim.Life;
        Row.FootCm = Foot;
        Row.bAlive = true;
        Row.bProtected = Life->ProtectedUntilMs > AtMs;
        Row.Seat = Seat;
    }
    TArray<FLDTurfEvent> Events;
    // A full guard mints at its own instant inside the step; the owner carries it from his foot.
    for (int32 Index = 0; Index < TurfCount(); ++Index)
    {
        FLDCaptureReducer& Reducer = Index == 0 ? CaptureReducer : ExtraTurfs[Index - 1].Reducer;
        for (const FLDCaptureMint& Mint : Reducer.TakeMints())
        {
            const FVector* Foot = TurfLastFoot.Find(Mint.Owner);
            const FVector2D Centre = TurfCircle(Index).CenterCm;
            TurfRush.Mint(Mint.Owner, uint8(Index), Foot ? *Foot : FVector(Centre.X, Centre.Y, TurfFloorZ[Index]), Mint.AtMs, Events);
        }
    }
    // A carrier who died or left since the last boundary drops it where he was last alive.
    TArray<FGuid> Fallen;
    for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
    {
        if (Emblem.IsCarried() && !Bodies.ContainsByPredicate([&](const FLDTurfBodySample& Row) { return Row.Contender == Emblem.Carrier; }))
        { Fallen.Add(Emblem.Carrier); }
    }
    for (const FGuid& Id : Fallen) { TurfRush.Drop(Id, TurfLastFoot.FindRef(Id), AtMs, Events); }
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
    TArray<FGuid> Reached;
    if (!TurfRush.Step(AtMs, Bodies, Events, Reached, Error)) { return false; }
    LogTurfEvents(Events);
    for (const FLDTurfEvent& Event : Events)
    {
        if (Event.Kind != ELDTurfEventKind::Delivered) { continue; }
        const int32 Gate = TurfRush.GetGates().IndexOfByPredicate([&Event](const FLDTurfGate& Each) { return Each.Id == Event.Gate; });
        if (Gate >= 0 && Gate < MAX_uint8) { TurfLastDelivery.Add(Event.Contender, TPair<uint8, int32>(uint8(Gate), Event.Score)); }
    }
    bOutChanged = !Events.IsEmpty();
    // Every turf learns who carries now; a carrier contests a turf but never progresses it.
    for (const FGuid& Id : RosterOrder)
    {
        const FLDCaptureTrack* Track = CaptureTracks.Find(Id);
        if (!Track || !CaptureReducer.IsCommittedAliveBody(Track->Body)) { continue; }
        FLDCaptureEvent Fact;
        Fact.Kind = ELDCaptureEventKind::Carrying;
        Fact.Body = Track->Body;
        Fact.Phase = ELDCommitPhase::Capture;
        Fact.bInside = TurfRush.IsCarrying(Id);
        if (!FLDCaptureEventTime::FromMs(AtMs + 1, Fact.Time, Error)) { return false; }
        for (int32 Index = 0; Index < TurfCount(); ++Index)
        {
            FLDCaptureReducer& Reducer = Index == 0 ? CaptureReducer : ExtraTurfs[Index - 1].Reducer;
            if (Reducer.IsCarrying(Id) != Fact.bInside && !Reducer.Enqueue(Fact, Error)) { return false; }
        }
    }
    // 跑没影: each carried emblem's feet since its pickup; the agility top tier publishes where he stood GhostDelayMs ago.
    const int64 GhostMs = DemoContent ? DemoContent->Get().Parameters.Milestone.GhostDelayMs : 0;
    LDTurfRush::RecordTrails(CarrierTrails, TurfRush.GetEmblems(), [this](const FGuid& Id) { return TurfLastFoot.FindRef(Id); }, AtMs, GhostMs);
    // The carrier markers refresh on their public cadence or whenever an emblem changed hands.
    if (bOutChanged || AtMs >= TurfMarkerAtMs + LDTurfRush::MarkerRefreshMs)
    {
        TMap<uint64, FVector> Markers;
        for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
        {
            if (!Emblem.IsCarried()) { continue; }
            const bool bGhost = GhostMs > 0 && Combat
                && Combat->MilestoneTierOf(Emblem.Carrier, ELDMilestoneStat::Agility) >= LDMilestones::TopTier;
            const LDTurfRush::FEmblemTrail* Trail = CarrierTrails.Find(Emblem.Serial);
            Markers.Add(Emblem.Serial, LDTurfRush::MarkerFoot(Trail ? &Trail->Feet : nullptr, TurfLastFoot.FindRef(Emblem.Carrier), bGhost));
        }
        bOutChanged |= !Markers.IsEmpty() || !TurfMarkerCm.IsEmpty();
        TurfMarkerCm = MoveTemp(Markers);
        TurfMarkerAtMs = AtMs;
    }
    if (!Reached.IsEmpty())
    {
        TArray<FLDTurfStanding> Rows;
        FillTurfStandings(Rows);
        Rows.RemoveAll([&](const FLDTurfStanding& Row) { return !Reached.Contains(Row.Contender); });
        Proposal = FLDTurfWin{FLDTurfRush::ResolveSameInstant(Rows), AtMs};
    }
    return true;
}

bool ALDGameMode::CloseShowdownIfDue(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!Showdown.bStarted || Timeline.IsCountdownPaused()) { return true; }
    const int64 Now = Permit.GetBoundary().AtMs;
    // Respawns are unlimited: the field runs to its end while anyone is still in the room.
    const bool bAnyone = RosterOrder.ContainsByPredicate([this](const FGuid& Id) { return IsMemberPresent(Id); });
    if (Now < Showdown.EndsAtMs && bAnyone) { return true; }
    bShowdownClosePending = true;
    if (HasPendingRewardRetries()) { return true; }
    bShowdownClosePending = false;
    TArray<FLDTurfStanding> Rows;
    FillTurfStandings(Rows);
    const FGuid Winner = bAnyone ? FLDTurfRush::ResolveTimeout(Rows) : FGuid();
    UE_LOG(LogLDMatch, Display, TEXT("LD_TURF_END generation=%u reason=timeout winner=%s at_ms=%lld"), MatchContext.Generation,
        *LDLog::Id(Winner), FMath::Min(Now, Showdown.EndsAtMs));
    return TryCloseMatch(Winner.IsValid() ? ELDMatchEndReason::ScoreTimeout : ELDMatchEndReason::NoChampion,
        Winner, FMath::Min(Now, Showdown.EndsAtMs), Error);
}
