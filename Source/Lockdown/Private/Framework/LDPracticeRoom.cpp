#include "Framework/LDPracticeRoom.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "World/LDShowdownRingMarker.h"

bool LDPracticeRoom::IsBudget(int64 Amount)
{
    if (Amount == UnlimitedBudget) { return true; }
    for (const int64 Level : BudgetLevels) { if (Amount == Level) { return true; } }
    return false;
}

bool LDPracticeRoom::BudgetGrantXP(const FLDDemoProgressionDefinition& Progression, int64 CurrentXP, uint8 CurrentLevel,
    uint8 TargetLevel, int64& OutGrant, bool& bOutRebuild)
{
    OutGrant = 0;
    bOutRebuild = false;
    // XPThresholds[i] is the cumulative XP of level i + 1 (level 1 at 0).
    if (TargetLevel < 1 || TargetLevel > Progression.MaxLevel || !Progression.XPThresholds.IsValidIndex(int32(TargetLevel) - 1)
        || CurrentXP < 0) { return false; }
    if (CurrentLevel == TargetLevel) { return true; }
    const int64 Needed = Progression.XPThresholds[int32(TargetLevel) - 1];
    // Above the target the contender is rebuilt from the match start (zero XP), so the whole threshold is granted again.
    bOutRebuild = CurrentLevel > TargetLevel;
    OutGrant = FMath::Max<int64>(0, Needed - (bOutRebuild ? 0 : CurrentXP));
    return true;
}

void LDPracticeRoom::RunnerRingCandidates(const FVector& StartCm, TArray<FVector>& Out)
{
    Out.Reset();
    constexpr int32 RingDirections = 16;
    const double RingSpans[] = {(RunnerRouteMinCm + RunnerRouteMaxCm) / 2., RunnerRouteMinCm, RunnerRouteMaxCm};
    for (const double RingSpan : RingSpans)
    {
        for (int32 Index = 0; Index < RingDirections; ++Index)
        {
            const double RingAngle = 2. * UE_DOUBLE_PI * double(Index) / double(RingDirections);
            Out.Add(StartCm + FVector(FMath::Cos(RingAngle) * RingSpan, FMath::Sin(RingAngle) * RingSpan, 0.));
        }
    }
}

void LDPracticeRoom::CourseRingCandidates(const FVector& SeatCm, TArray<FVector>& Out)
{
    Out.Reset();
    constexpr int32 RingDirections = 16;
    for (const double RingSpan : {1300., 1000., 1600., 2000., 2500.})
    {
        for (int32 Index = 0; Index < RingDirections; ++Index)
        {
            const double RingAngle = 2. * UE_DOUBLE_PI * double(Index) / double(RingDirections);
            Out.Add(SeatCm + FVector(FMath::Cos(RingAngle) * RingSpan, FMath::Sin(RingAngle) * RingSpan, 0.));
        }
    }
}

bool LDPracticeRoom::IsRunnerSpan(const FVector& StartCm, const FVector& RingCm)
{
    // A centimetre of slack for the ground projection of a candidate laid exactly on the band's edge.
    const double RouteSpan = FVector::Dist2D(StartCm, RingCm);
    return RouteSpan >= RunnerRouteMinCm - 1. && RouteSpan <= RunnerRouteMaxCm + 1.;
}

bool LDPracticeRoom::IsolatesHit(bool bDuel, bool bSourceHuman, bool bTargetHuman, bool bSameEntity)
{
    return !bDuel && bSourceHuman && bTargetHuman && !bSameEntity;
}

int64 LDPracticeRoom::RespawnWaitMs(bool bDuel, bool bHuman, int64 OrdinaryMs)
{
    return bDuel && bHuman ? DuelRespawnWaitMs : OrdinaryMs;
}

bool LDPracticeRoom::MonstersStandStill(ELDPracticeSparring Mode)
{
    return Mode == ELDPracticeSparring::Dummies;
}

bool LDPracticeRoom::IsSparringAvailable(ELDPracticeSparring Mode)
{
    // Phase 4R: the emblem runner lays its own route and ring on the practice field's flat street (ALDVFXTestGameMode).
    return Mode == ELDPracticeSparring::Dummies || Mode == ELDPracticeSparring::MonstersFightBack
        || Mode == ELDPracticeSparring::EmblemRunner;
}

FString LDPracticeRoom::BudgetLabel(int64 Amount)
{
    if (Amount == UnlimitedBudget) { return TEXT("无限连招"); }
    return FString::Printf(TEXT("L%lld 实战校验"), Amount);
}

FString LDPracticeRoom::SparringLabel(ELDPracticeSparring Mode)
{
    switch (Mode)
    {
    case ELDPracticeSparring::Dummies: return TEXT("木桩");
    case ELDPracticeSparring::MonstersFightBack: return TEXT("野怪反击");
    case ELDPracticeSparring::EmblemRunner: return TEXT("模拟持章冲圈 AI");
    }
    return FString();
}

LDPracticeRoom::FOnBlockReset& LDPracticeRoom::OnBlockReset()
{
    static FOnBlockReset Event;
    return Event;
}

bool FLDPracticeRunnerLoop::Begin(const FLDTurfRushParams& InRush, double RingRadiusCm, const FGuid& InRunner, const FVector& StartCm,
    const FVector& RingCm, int64 InPauseMs, int64 AtMs, FString& Error)
{
    End();
    FLDTurfGate RingGate;
    RingGate.Id = TEXT("practice_ring");
    RingGate.CentreCm = FVector2D(RingCm);
    RingGate.RadiusCm = RingRadiusCm;
    TArray<FLDTurfGate> Gates;
    Gates.Add(RingGate);
    FLDTurfRush RushCheck;
    if (!InRunner.IsValid() || InPauseMs < 0 || AtMs < 0 || StartCm.ContainsNaN() || RingCm.ContainsNaN()
        || !FMath::IsFinite(RingRadiusCm) || !RushCheck.Begin(InRush, Gates, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The practice runner needs a runner, a pause, a start point and the final's terms."); }
        return false;
    }
    // The badge's pickup disk never touches the ring: a pickup is never already a read.
    if (FVector::Dist2D(StartCm, RingCm) <= RingRadiusCm + InRush.PickupRadiusCm)
    {
        Error = TEXT("The practice runner's ring overlaps its start point.");
        return false;
    }
    Params = InRush;
    Gate = RingGate;
    Runner = InRunner;
    Start = StartCm;
    Ring = RingCm;
    Badge = StartCm;
    PauseMs = InPauseMs;
    ResumeAtMs = AtMs;
    LastAtMs = AtMs;
    Phase = ELDPracticeRunnerPhase::Reset;
    Error.Reset();
    return true;
}

bool FLDPracticeRunnerLoop::StartRound(int64 AtMs, uint32 Life, FString& Error)
{
    TArray<FLDTurfGate> Gates;
    Gates.Add(Gate);
    if (!Rush.Begin(Params, Gates, Error)) { return false; }
    TArray<FLDTurfEvent> Events;
    Rush.Place(Start, AtMs, Events);
    ++Rounds;
    RoundLife = Life;
    Phase = ELDPracticeRunnerPhase::Pickup;
    Badge = Start;
    bBadgeOnGround = true;
    return true;
}

void FLDPracticeRunnerLoop::EndRound(ELDPracticeRunnerOutcome Outcome, int64 AtMs, bool bBadgeLies, const FVector& BadgeCm)
{
    Rush.Reset();
    LastOutcome = Outcome;
    ++Finished;
    Phase = ELDPracticeRunnerPhase::Reset;
    ResumeAtMs = AtMs + PauseMs;
    RoundLife = 0;
    bBadgeOnGround = bBadgeLies;
    Badge = BadgeCm;
}

bool FLDPracticeRunnerLoop::Step(int64 AtMs, const FLDPracticeRunnerSample& Sample, TConstArrayView<FLDTurfBodySample> Rivals,
    FString& Error)
{
    if (!IsActive()) { Error = TEXT("The practice runner loop is not running."); return false; }
    if (AtMs < LastAtMs) { Error = TEXT("The practice runner loop cannot step back in time."); return false; }
    LastAtMs = AtMs;
    Error.Reset();
    if (Phase == ELDPracticeRunnerPhase::Reset)
    {
        if (AtMs < ResumeAtMs) { return true; }
        bBadgeOnGround = false;
        Badge = Start;
        return !Sample.bAlive || StartRound(AtMs, Sample.Life, Error);
    }
    TArray<FLDTurfEvent> Events;
    // A death, or a new life seen without its death, loses the badge with the body.
    if (!Sample.bAlive || Sample.Life != RoundLife)
    {
        Rush.Drop(Runner, Sample.FootCm, AtMs, Events, ELDTurfLoss::Shot);
        EndRound(ELDPracticeRunnerOutcome::Killed, AtMs, false, Sample.FootCm);
        return true;
    }
    // 掏兜: a full stack knocks the carried badge down where he stands (FLDTurfRush::Knock, the final's own drop).
    if (Sample.bKnocked && Rush.IsCarrying(Runner))
    {
        Rush.Knock(Runner, Sample.FootCm, AtMs, 0, Events);
        EndRound(ELDPracticeRunnerOutcome::Interrupted, AtMs, true, Sample.FootCm);
        return true;
    }
    // D0: an unheld stun breaks the running read (FLDTurfRush::Interrupt); he keeps the badge and reads again from the start.
    if (Phase == ELDPracticeRunnerPhase::Read && Sample.bStunned)
    {
        Rush.Interrupt(Runner, AtMs, Events);
    }
    TArray<FLDTurfBodySample> Bodies;
    FLDTurfBodySample& Own = Bodies.AddDefaulted_GetRef();
    Own.Contender = Runner;
    Own.Life = Sample.Life;
    Own.FootCm = Sample.FootCm;
    Own.bAlive = true;
    // The humans join only while the badge is carried: they hold a read in the ring but never take the badge.
    if (Rush.IsCarrying(Runner))
    {
        for (const FLDTurfBodySample& Rival : Rivals)
        {
            if (Rival.Contender != Runner) { Bodies.Add(Rival); }
        }
    }
    TArray<FGuid> Reached;
    if (!Rush.Step(AtMs, Bodies, Events, Reached, Error)) { return false; }
    for (const FLDTurfEvent& Event : Events)
    {
        if (Event.Kind == ELDTurfEventKind::Delivered)
        {
            ++Deliveries;
            EndRound(ELDPracticeRunnerOutcome::Delivered, AtMs, false, Event.PositionCm);
            return true;
        }
        if (Event.Kind == ELDTurfEventKind::Expired)
        {
            EndRound(ELDPracticeRunnerOutcome::Expired, AtMs, false, Event.PositionCm);
            return true;
        }
    }
    const FLDEmblem* Carried = Rush.FindCarried(Runner);
    Phase = Rush.GetDeliveries().Contains(Runner) ? ELDPracticeRunnerPhase::Read
        : Carried ? ELDPracticeRunnerPhase::Run : ELDPracticeRunnerPhase::Pickup;
    bBadgeOnGround = !Carried && Rush.HasEmblem();
    Badge = Carried ? Sample.FootCm : Rush.HasEmblem() ? Rush.GetEmblems()[0].PositionCm : Start;
    return true;
}

FVector FLDPracticeRunnerLoop::Goal() const
{
    switch (Phase)
    {
    case ELDPracticeRunnerPhase::Pickup: return Badge;
    case ELDPracticeRunnerPhase::Run:
    case ELDPracticeRunnerPhase::Read: return Ring;
    default: return Start;
    }
}

double FLDPracticeRunnerLoop::GoalReachCm() const
{
    return Phase == ELDPracticeRunnerPhase::Run || Phase == ELDPracticeRunnerPhase::Read ? Gate.RadiusCm : Params.PickupRadiusCm;
}

bool FLDPracticeRunnerLoop::IsReadHeld() const
{
    const FLDTurfDelivery* Channel = Rush.GetDeliveries().Find(Runner);
    return Channel && Channel->bHeld;
}

bool FLDPracticeCourse::Begin(const FTerms& InTerms, const FVector& InTurfCm, const FVector& InDeliveryCm, int64 AtMs, FString& Error)
{
    int64 Previous = 0;
    bool bFloors = true;
    for (const int64 Floor : InTerms.SprayFloorsMs)
    {
        bFloors &= Floor > Previous && Floor < InTerms.SprayMs;
        Previous = Floor;
    }
    if (InTerms.SprayMs <= 0 || InTerms.DeliverMs <= 0 || !bFloors || !(InTerms.TurfRadiusCm > 0.) || !(InTerms.DeliveryRadiusCm > 0.)
        || InTurfCm.ContainsNaN() || InDeliveryCm.ContainsNaN()
        || FVector::Dist2D(InTurfCm, InDeliveryCm) <= InTerms.TurfRadiusCm + InTerms.DeliveryRadiusCm)
    {
        Error = TEXT("Invalid practice course terms or touching rings.");
        return false;
    }
    Terms = InTerms;
    Turf = InTurfCm;
    Delivery = InDeliveryCm;
    LastAtMs = AtMs;
    Rows.Reset();
    Runs.Reset();
    Error.Reset();
    return true;
}

void FLDPracticeCourse::Step(int64 AtMs, TConstArrayView<FLDPracticeCourseSample> Samples)
{
    if (!IsActive()) { return; }
    const int64 Passed = FMath::Max<int64>(0, AtMs - LastAtMs);
    LastAtMs = FMath::Max(LastAtMs, AtMs);
    for (const FLDPracticeCourseSample& Sample : Samples)
    {
        if (!Sample.Contender.IsValid()) { continue; }
        int32 Index = Rows.IndexOfByPredicate([&Sample](const FLDPracticeCourseRow& Each) { return Each.Contender == Sample.Contender; });
        if (Index == INDEX_NONE)
        {
            Index = Rows.AddDefaulted();
            Rows[Index].Contender = Sample.Contender;
            Runs.AddDefaulted_GetRef().Life = Sample.Life;
        }
        FLDPracticeCourseRow& Row = Rows[Index];
        FRun& Run = Runs[Index];
        const bool bNewLife = Sample.bAlive && Sample.Life != Run.Life;
        if (bNewLife) { Run.Life = Sample.Life; }
        if ((!Sample.bAlive || bNewLife) && Row.bHoldsBadge)
        {
            // The badge does not survive its carrier.
            Row.bHoldsBadge = false;
            Run = FRun();
            Run.Life = Sample.Life;
        }
        const bool bInside = Sample.bAlive && FVector::Dist2D(Sample.FootCm, Row.bHoldsBadge ? Delivery : Turf)
            <= (Row.bHoldsBadge ? Terms.DeliveryRadiusCm : Terms.TurfRadiusCm);
        if (bInside && Run.bInside && !bNewLife) { Run.ProgressMs += Passed; }
        if (!Row.bHoldsBadge)
        {
            for (const int64 Floor : Terms.SprayFloorsMs) { if (Run.ProgressMs >= Floor) { Run.FloorMs = FMath::Max(Run.FloorMs, Floor); } }
            if (!bInside || bNewLife) { Run.ProgressMs = Run.FloorMs; }
        }
        Run.bInside = bInside;
        const int64 Need = Row.bHoldsBadge ? Terms.DeliverMs : Terms.SprayMs;
        if (Run.ProgressMs >= Need)
        {
            if (Row.bHoldsBadge) { ++Row.Deliveries; } else { ++Row.Sprays; }
            Row.bHoldsBadge = !Row.bHoldsBadge;
            Run = FRun();
            Run.Life = Sample.Life;
        }
        Row.ProgressBp = int32(FMath::Clamp<int64>(Run.ProgressMs * 10000 / (Row.bHoldsBadge ? Terms.DeliverMs : Terms.SprayMs), 0, 10000));
    }
}

ALDPracticeRoomState::ALDPracticeRoomState()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    SetNetUpdateFrequency(10.f);
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
}

void ALDPracticeRoomState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ALDPracticeRoomState, Sparring);
    DOREPLIFETIME(ALDPracticeRoomState, bDuel);
    DOREPLIFETIME(ALDPracticeRoomState, ResetSerial);
    DOREPLIFETIME(ALDPracticeRoomState, RunnerSerial);
    DOREPLIFETIME(ALDPracticeRoomState, Runner);
    DOREPLIFETIME(ALDPracticeRoomState, RunnerPhase);
    DOREPLIFETIME(ALDPracticeRoomState, RunnerOutcome);
    DOREPLIFETIME(ALDPracticeRoomState, RunnerRounds);
    DOREPLIFETIME(ALDPracticeRoomState, RunnerFinished);
    DOREPLIFETIME(ALDPracticeRoomState, RunnerDeliveries);
    DOREPLIFETIME(ALDPracticeRoomState, RingCentreCm);
    DOREPLIFETIME(ALDPracticeRoomState, RingRadiusCm);
    DOREPLIFETIME(ALDPracticeRoomState, bBadgeShown);
    DOREPLIFETIME(ALDPracticeRoomState, BadgeCm);
    DOREPLIFETIME(ALDPracticeRoomState, BadgeRadiusCm);
    DOREPLIFETIME(ALDPracticeRoomState, TurfCentreCm);
    DOREPLIFETIME(ALDPracticeRoomState, TurfRadiusCm);
    DOREPLIFETIME(ALDPracticeRoomState, DeliveryCentreCm);
    DOREPLIFETIME(ALDPracticeRoomState, DeliveryRadiusCm);
    DOREPLIFETIME(ALDPracticeRoomState, Course);
}

void ALDPracticeRoomState::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    PaintRunner();
    PaintCourse();
}

const FLDPracticeCourseRow* ALDPracticeRoomState::FindCourse(const FGuid& Contender) const
{
    return Contender.IsValid() ? Course.FindByPredicate([&Contender](const FLDPracticeCourseRow& Each) { return Each.Contender == Contender; })
        : nullptr;
}

void ALDPracticeRoomState::PaintCourse()
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || GetNetMode() == NM_DedicatedServer || bCoursePaintFailed
        || TurfRadiusCm <= 0.f || DeliveryRadiusCm <= 0.f) { return; }
    // Laid once for the field's life, in the contested ground grammar of the final's turf and gates.
    const auto Lay = [this, World](TWeakObjectPtr<ALDShowdownRingMarker>& Weak, const FVector& Centre, float Radius, uint32 Key,
        const FLinearColor& Tint)
    {
        if (Weak.IsValid() || bCoursePaintFailed) { return; }
        FActorSpawnParameters MarkerSpawn;
        MarkerSpawn.ObjectFlags |= RF_Transient;
        ALDShowdownRingMarker* Marker = World->SpawnActor<ALDShowdownRingMarker>(MarkerSpawn);
        FString Error;
        if (!Marker || !Marker->Build(Centre, 1, Key, Tint, Error))
        {
            if (Marker) { Marker->Destroy(); }
            bCoursePaintFailed = true;
            UE_LOG(LogLDUI, Error, TEXT("LD_PRACTICE_COURSE_RING_UNAVAILABLE key=%u %s"), Key,
                Error.IsEmpty() ? TEXT("The ring marker actor could not be spawned.") : *Error);
            return;
        }
        Marker->Show(Radius, false, 0.);
        Weak = Marker;
    };
    Lay(TurfMarker, TurfCentreCm, TurfRadiusCm, MAX_uint32 - 1u, ALDShowdownRingMarker::PreviewColor());
    Lay(DeliveryMarker, DeliveryCentreCm, DeliveryRadiusCm, MAX_uint32 - 2u, ALDShowdownRingMarker::SafeColor());
}

void ALDPracticeRoomState::EndPlay(const EEndPlayReason::Type Reason)
{
    for (TWeakObjectPtr<ALDShowdownRingMarker>* Weak : {&RingMarker, &BadgeMarker, &TurfMarker, &DeliveryMarker})
    {
        if (ALDShowdownRingMarker* Marker = Weak->Get()) { Marker->Destroy(); }
        Weak->Reset();
    }
    Super::EndPlay(Reason);
}

void ALDPracticeRoomState::PaintRunner()
{
    UWorld* World = GetWorld();
    const bool bPaint = World && !World->bIsTearingDown && GetNetMode() != NM_DedicatedServer && RunnerSerial != 0
        && RunnerPhase != ELDPracticeRunnerPhase::Off;
    // The ring takes the final's delivery-gate key and ink (its contested ground grammar); the badge the rest dummy's plain
    // dashed circle at the pickup radius.
    constexpr uint32 RingKey = MAX_uint32;
    constexpr uint32 BadgeKey = 0xD0000000u | 1u;
    const auto KeepMarker = [this, World](TWeakObjectPtr<ALDShowdownRingMarker>& Weak, bool bShow, const FVector& Centre, uint32 Key,
        const FLinearColor& Tint, bool& bOutBuilt) -> ALDShowdownRingMarker*
    {
        bOutBuilt = false;
        ALDShowdownRingMarker* Marker = Weak.Get();
        if (Marker && (!bShow || Marker->GetGeneration() != RunnerSerial || Marker->GetKey() != Key || !Marker->GetCentre().Equals(Centre, 1.)))
        {
            Marker->Destroy();
            Weak.Reset();
            Marker = nullptr;
        }
        if (!bShow || Marker || PaintFailedSerial == RunnerSerial) { return Marker; }
        FActorSpawnParameters MarkerSpawn;
        MarkerSpawn.ObjectFlags |= RF_Transient;
        Marker = World->SpawnActor<ALDShowdownRingMarker>(MarkerSpawn);
        FString Error;
        if (!Marker || !Marker->Build(Centre, RunnerSerial, Key, Tint, Error))
        {
            if (Marker) { Marker->Destroy(); }
            PaintFailedSerial = RunnerSerial;
            UE_LOG(LogLDUI, Error, TEXT("LD_PRACTICE_RUNNER_RING_UNAVAILABLE route=%u key=%u %s"), RunnerSerial, Key,
                Error.IsEmpty() ? TEXT("The ring marker actor could not be spawned.") : *Error);
            return nullptr;
        }
        Weak = Marker;
        bOutBuilt = true;
        return Marker;
    };
    bool bBuilt = false;
    ALDShowdownRingMarker* RingShown = KeepMarker(RingMarker, bPaint && RingRadiusCm > 0.f, RingCentreCm, RingKey,
        ALDShowdownRingMarker::SafeColor(), bBuilt);
    if (RingShown && bBuilt) { RingShown->Show(RingRadiusCm, false, 0.); }
    ALDShowdownRingMarker* BadgeShown = KeepMarker(BadgeMarker, bPaint && bBadgeShown && BadgeRadiusCm > 0.f, BadgeCm, BadgeKey,
        ALDShowdownRingMarker::PreviewColor(), bBuilt);
    if (BadgeShown && bBuilt) { BadgeShown->Show(0., true, BadgeRadiusCm); }
}

const ALDPracticeRoomState* ALDPracticeRoomState::Find(const UWorld* World)
{
    if (!World) { return nullptr; }
    for (TActorIterator<ALDPracticeRoomState> It(const_cast<UWorld*>(World)); It; ++It)
    {
        if (IsValid(*It)) { return *It; }
    }
    return nullptr;
}
