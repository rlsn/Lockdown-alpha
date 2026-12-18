#include "Framework/LDVFXTestGameMode.h"
#include "Framework/LDPlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/World.h"
#include "Engine/NetDriver.h"
#include "Framework/LDDemoEntry.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "Framework/LDPracticeRoom.h"
#include "Framework/LDShowdownSettings.h"
#include "AI/LDOpponentRequests.h"
#include "Combat/LDCombatDirector.h"
#include "Core/LDLog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Navigation/LDNavigationComponent.h"
#include "Region/LDMapRegistry.h"
#include "World/LDCampDirector.h"
#include "World/LDCampLifecycle.h"
#include "World/LDWorldQueryTypes.h"

namespace
{
FName SpawnTag(int32 Seat)
{
    if (Seat == 0) { return TEXT("VFXPlayer"); }
    if (Seat < LDMatchLifecycle::VFXMaxPlayers) { return FName(*FString::Printf(TEXT("VFXPlayer%d"), Seat + 1)); }
    return FName(*FString::Printf(TEXT("VFXDummy%d"), Seat - LDMatchLifecycle::VFXMaxPlayers + 1));
}
}

bool ALDVFXTestGameMode::IsTestWorld(const UWorld* World)
{
    if (!World) { return false; }
    const ALDGameState* State = World->GetGameState<ALDGameState>();
    if (const ALDGameMode* Mode = World->GetAuthGameMode<ALDGameMode>()) { return Mode->IsVFXTestMode(); }
    if (State && State->GameModeClass) { return State->GameModeClass == StaticClass(); }
    // Initial replication can publish the roster before GameModeClass reaches the client.
    return LDDemoEntry::ExpectedGameMode(World) == StaticClass();
}

bool ALDVFXTestGameMode::IsSpawnTag(FName Tag)
{
    for (int32 Seat = 0; Seat < LDMatchLifecycle::VFXMaxContenders; ++Seat)
    {
        if (Tag == SpawnTag(Seat)) { return true; }
    }
    return false;
}

bool ALDVFXTestGameMode::CollectStarts(UWorld* World, TArray<APlayerStart*>& Out, FString& Error)
{
    Out.Reset();
    TMap<FName,APlayerStart*> Tagged;
    for (TActorIterator<APlayerStart> It(World); It; ++It)
    {
        const FName Tag = It->PlayerStartTag;
        if (It->IsEditorOnly() || !IsSpawnTag(Tag)) { continue; }
        if (APlayerStart* Existing = Tagged.FindRef(Tag))
        {
            if (Tag != SpawnTag(0)) { Error = TEXT("Duplicate VFX test spawn: ") + Tag.ToString(); return false; }
            // The geometry registry and the match must choose the same authored player start.
            if (Existing->GetPathName() < It->GetPathName()) { continue; }
        }
        Tagged.Add(Tag, *It);
    }
    for (int32 Seat = 0; Seat < LDMatchLifecycle::VFXMaxContenders; ++Seat)
    {
        const FName Tag = SpawnTag(Seat);
        APlayerStart* Start = Tagged.FindRef(Tag);
        if (!Start) { Error = TEXT("Missing VFX test spawn: ") + Tag.ToString(); return false; }
        Out.Add(Start);
    }
    return true;
}

void ALDVFXTestGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    ExpectedPlayers = FMath::Clamp(UGameplayStatics::GetIntOption(Options, TEXT("LDVFXPlayers"), 1),
        1, LDMatchLifecycle::VFXMaxPlayers);
    Super::InitGame(MapName, Options, ErrorMessage);
}

void ALDVFXTestGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);
    TryStartTest();
}

void ALDVFXTestGameMode::StartPlay()
{
    Super::StartPlay();
    bWorldReady = true;
    if (HasAuthority() && !RoomState)
    {
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        RoomState = GetWorld()->SpawnActor<ALDPracticeRoomState>(Spawn);
        PublishRoomState();
    }
    GetWorldTimerManager().SetTimer(ArrivalTimer, this, &ALDVFXTestGameMode::TryStartTest, .25f, true);
    TryStartTest();
}

void ALDVFXTestGameMode::TryStartTest()
{
    if (!bWorldReady) { return; }
    if (MatchPhase != ELDMatchPhase::Lobby) { GetWorldTimerManager().ClearTimer(ArrivalTimer); return; }
    if (!LobbyHost.IsValid()) { return; }
    // Seamless travel can finish independently for each connection. A guest who actually disconnects
    // during the transition ceases to count as soon as the retained listen driver drops the connection.
    int32 Needed = ExpectedPlayers;
    if (const UNetDriver* Driver = GetWorld()->GetNetDriver())
    {
        Needed = FMath::Min(Needed, 1 + Driver->ClientConnections.Num());
    }
    if (Contenders.Num() < Needed) { return; }
    GetWorldTimerManager().ClearTimer(ArrivalTimer);
    FString Error;
    TArray<APlayerStart*> Selected;
    if (!CollectStarts(GetWorld(), Selected, Error)) { FaultAuthority(Error); return; }
    Starts.Reset();
    for (APlayerStart* Start : Selected) { Starts.Add(Start); }
    LobbyAISlots.Reset(LDMatchLifecycle::VFXDummyCount);
    for (int32 Slot = 0; Slot < LDMatchLifecycle::VFXDummyCount; ++Slot) { LobbyAISlots.Add(FGuid::NewGuid()); }
    ELDSessionReject Reject;
    if (!CheckDemoStartInputs(Error) || !StartDemoMatch(Reject, Error))
    {
        FaultAuthority(Error.IsEmpty() ? TEXT("Failed to start VFX test field; see LD_MATCH_START_ABORTED.") : Error);
        return;
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_VFX_TEST_FIELD_READY dummies=%d generation=%u humans=%d"), LockedAISlots.Num(),
        MatchContext.Generation, RosterOrder.Num() - LockedAISlots.Num());
    BeginCourse();
}

void ALDVFXTestGameMode::BeginCourse()
{
    FString Error;
    FLDShowdownParameters FinalTerms;
    FVector TurfCm, DeliveryCm;
    FLDPracticeCourse::FTerms CourseTerms;
    bool bLaid = DemoContent && FLDShowdownParameters::FromContent(DemoContent->Get().Parameters, FinalTerms, Error);
    if (bLaid)
    {
        const FLDDemoRational& Radius = DemoContent->Get().Parameters.CaptureRadiusCm;
        CourseTerms.SprayMs = FinalTerms.SprayMs;
        CourseTerms.SprayFloorsMs = FinalTerms.SprayFloorsMs;
        CourseTerms.DeliverMs = FinalTerms.DeliverMs;
        CourseTerms.TurfRadiusCm = Radius.Denominator > 0 ? double(Radius.Numerator) / double(Radius.Denominator) : 0.;
        CourseTerms.DeliveryRadiusCm = FinalTerms.DeliveryRadiusCm;
        bLaid = PlanCourse(CourseTerms.TurfRadiusCm, CourseTerms.DeliveryRadiusCm, TurfCm, DeliveryCm, Error)
            && Course.Begin(CourseTerms, TurfCm, DeliveryCm, GetAuthorityNowMs(), Error);
    }
    if (!bLaid)
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_PRACTICE_COURSE_REFUSED %s"), *Error);
        return;
    }
    GetWorldTimerManager().SetTimer(CourseTimer, this, &ALDVFXTestGameMode::TickCourse, RunnerStepSeconds, true);
    PublishRoomState();
    UE_LOG(LogLDMatch, Display, TEXT("LD_PRACTICE_COURSE_LAID turf=%s delivery=%s"), *LDLog::Cm(TurfCm), *LDLog::Cm(DeliveryCm));
}

void ALDVFXTestGameMode::TickCourse()
{
    if (!Course.IsActive() || !IsGameplayWriteOpen(MatchContext)) { return; }
    TArray<FLDPracticeCourseSample> Samples;
    for (const FGuid& Id : RosterOrder)
    {
        if (!IsPracticeHuman(Id)) { continue; }
        FLDPracticeCourseSample& Sample = Samples.AddDefaulted_GetRef();
        Sample.Contender = Id;
        FLDCombatBodyRef Body;
        Sample.bAlive = ReadLivingBody(Id, Body, Sample.FootCm);
        if (Sample.bAlive) { Sample.Life = Body.Victim.Life; }
    }
    Course.Step(GetAuthorityNowMs(), Samples);
    PublishRoomState();
}

bool ALDVFXTestGameMode::PlanCourse(double TurfRadiusCm, double DeliveryRadiusCm, FVector& OutTurf, FVector& OutDelivery,
    FString& Error) const
{
    const UWorld* World = GetWorld();
    const ULDMapRegistry* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
    const APlayerStart* Home = Starts.IsEmpty() ? nullptr : Starts[0].Get();
    const FLDMapBinding* Seat = Registry && Home ? Registry->Resolve(Home->PlayerStartTag, Registry->Generation) : nullptr;
    FCollisionShape Capsule;
    if (!Registry || !Registry->Enabled() || !Seat || !DemoContent || !ULDMapRegistry::ContentCapsule(*DemoContent, Capsule, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The first seat or the registered practice field is unavailable."); }
        return false;
    }
    ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
    FLDLegalGround From;
    if (!Registry->QueryGround(Registry->Revision(), Seat->Position, Capsule, Seat->Surface, From, Failure, Error)) { return false; }
    // Nobody stands on the rings at the start, and no monster dummy lives in one.
    TArray<FVector2D> Keepouts;
    for (const TWeakObjectPtr<APlayerStart>& Start : Starts)
    {
        const FLDMapBinding* Site = Start.IsValid() ? Registry->Resolve(Start->PlayerStartTag, Registry->Generation) : nullptr;
        if (Site) { Keepouts.Add(FVector2D(Site->Position)); }
    }
    if (const FLDCampRoster* Roster = Camps ? Camps->GetState().GetRoster() : nullptr)
    {
        for (const FLDCampSpec& Camp : Roster->Camps) { Keepouts.Add(FVector2D(Camp.AnchorCm)); }
    }
    TArray<FVector> Tries;
    LDPracticeRoom::CourseRingCandidates(From.FootCm, Tries);
    FString Refused;
    const auto Find = [&](double RadiusCm, const FVector* Apart, double ApartCm, bool bKeepout, FVector& Out)
    {
        const double ClearCm = RadiusCm + Capsule.GetCapsuleRadius();
        for (const FVector& Try : Tries)
        {
            const FVector2D Plan(Try);
            if ((Apart && FVector2D::Distance(FVector2D(*Apart), Plan) < ApartCm)
                || FVector2D::Distance(FVector2D(From.FootCm), Plan) <= ClearCm
                || (bKeepout && Keepouts.ContainsByPredicate([&Plan, ClearCm](const FVector2D& Keep)
                    { return FVector2D::Distance(Keep, Plan) <= ClearCm; }))) { continue; }
            FVector SurfaceCm;
            FLDLegalGround Ground;
            FLDCompletePath Walk;
            if (!Registry->ResolveWalkableGround(Plan, SurfaceCm, nullptr, false)
                || !Registry->QueryGround(Registry->Revision(), SurfaceCm, Capsule, Seat->Surface, Ground, Failure, Refused)
                || !Registry->QueryCompletePath(Registry->Revision(), From, Ground, Capsule, Walk, Failure, Refused)) { continue; }
            Out = Ground.FootCm;
            return true;
        }
        return false;
    };
    // Clear ground first; a field too crowded for it still takes the first reachable pair.
    for (const bool bKeepout : {true, false})
    {
        if (Find(TurfRadiusCm, nullptr, 0., bKeepout, OutTurf)
            && Find(DeliveryRadiusCm, &OutTurf, TurfRadiusCm + DeliveryRadiusCm + LDPracticeRoom::CourseRingGapCm, bKeepout, OutDelivery))
        {
            Error.Reset();
            return true;
        }
    }
    Error = FString::Printf(TEXT("No reachable pair of rings around the first seat %s (last refusal: %s)."), *LDLog::Cm(From.FootCm), *Refused);
    return false;
}

bool ALDVFXTestGameMode::IsDummy(const FGuid& Id) const
{
    return LockedAISlots.Contains(Id);
}

const APlayerStart* ALDVFXTestGameMode::SpawnFor(const FGuid& Id) const
{
    const int32 Dummy = LockedAISlots.IndexOfByKey(Id);
    const int32 Seat = Dummy != INDEX_NONE ? LDMatchLifecycle::VFXMaxPlayers + Dummy : RosterOrder.IndexOfByKey(Id);
    return Starts.IsValidIndex(Seat) ? Starts[Seat].Get() : nullptr;
}

bool ALDVFXTestGameMode::IsPracticeHuman(const FGuid& Id) const
{
    return Id.IsValid() && RosterOrder.Contains(Id) && !LockedAISlots.Contains(Id);
}

bool ALDVFXTestGameMode::IsolatesPracticeHit(const FGuid& Source, const FGuid& Target) const
{
    return LDPracticeRoom::IsolatesHit(bDuel, IsPracticeHuman(Source), IsPracticeHuman(Target), Source == Target);
}

bool ALDVFXTestGameMode::IsSandboxCarrier(const FGuid& Contender) const
{
    const ELDPracticeRunnerPhase Phase = RunnerLoop.GetPhase();
    return Contender.IsValid() && Contender == RunnerLoop.GetRunner()
        && (Phase == ELDPracticeRunnerPhase::Run || Phase == ELDPracticeRunnerPhase::Read);
}

void ALDVFXTestGameMode::NoteSandboxStun(const FGuid& Contender)
{
    if (IsSandboxCarrier(Contender)) { bRunnerStunned = true; }
}

void ALDVFXTestGameMode::PublishRoomState()
{
    if (!RoomState) { return; }
    ALDPracticeRoomState& Room = *RoomState;
    bool bChanged = false;
    const auto WriteField = [&bChanged](auto& Field, const auto& Value)
    {
        if (!(Field == Value)) { Field = Value; bChanged = true; }
    };
    const bool bRunner = RunnerLoop.IsActive();
    WriteField(Room.Sparring, Sparring);
    WriteField(Room.bDuel, bDuel);
    WriteField(Room.ResetSerial, BlockResets);
    WriteField(Room.RunnerSerial, RunnerSerial);
    WriteField(Room.Runner, bRunner ? RunnerLoop.GetRunner() : FGuid());
    WriteField(Room.RunnerPhase, RunnerLoop.GetPhase());
    WriteField(Room.RunnerOutcome, RunnerLoop.GetLastOutcome());
    WriteField(Room.RunnerRounds, RunnerLoop.GetRounds());
    WriteField(Room.RunnerFinished, RunnerLoop.GetFinished());
    WriteField(Room.RunnerDeliveries, RunnerLoop.GetDeliveries());
    WriteField(Room.RingCentreCm, bRunner ? RunnerLoop.GetRing() : FVector::ZeroVector);
    WriteField(Room.RingRadiusCm, bRunner ? float(RunnerLoop.GetRingRadiusCm()) : 0.f);
    WriteField(Room.bBadgeShown, bRunner && RunnerLoop.IsBadgeOnGround());
    WriteField(Room.BadgeCm, bRunner && RunnerLoop.IsBadgeOnGround() ? RunnerLoop.GetBadge() : FVector::ZeroVector);
    WriteField(Room.BadgeRadiusCm, bRunner ? float(RunnerLoop.GetPickupRadiusCm()) : 0.f);
    WriteField(Room.TurfCentreCm, Course.GetTurf());
    WriteField(Room.TurfRadiusCm, float(Course.GetTerms().TurfRadiusCm));
    WriteField(Room.DeliveryCentreCm, Course.GetDelivery());
    WriteField(Room.DeliveryRadiusCm, float(Course.GetTerms().DeliveryRadiusCm));
    WriteField(Room.Course, Course.GetRows());
    if (bChanged) { Room.ForceNetUpdate(); }
}

ELDGrowthReason ALDVFXTestGameMode::SetPracticeBudget(const FGuid& Contender, int64 Amount, const FLDGameplayWritePermit& Permit,
    FString& Detail)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !Combat || !Development || !DemoContent)
    { Detail = TEXT("练功场的战斗尚未就绪"); return ELDGrowthReason::StaleContext; }
    if (!IsPracticeHuman(Contender) || !LDPracticeRoom::IsBudget(Amount))
    { Detail = TEXT("只有练功场里的玩家可以切换连招档位"); return ELDGrowthReason::InvalidTarget; }
    const bool bUnlimited = Amount == LDPracticeRoom::UnlimitedBudget;
    if (!Combat->SetUnlimitedSkills(Contender, bUnlimited, Permit, Detail)) { return ELDGrowthReason::DataInvalid; }
    if (bUnlimited)
    {
        Detail = TEXT("无限连招：零冷却、不花劲");
        return ELDGrowthReason::None;
    }
    const int64 MaxMomentum = DemoContent->Get().Parameters.Momentum.MaxP2 / 100;
    Detail = FString::Printf(TEXT("%s：真实冷却与劲耗，劲条上限 %lld"), *LDPracticeRoom::BudgetLabel(Amount), MaxMomentum);
    return ELDGrowthReason::None;
}

ELDGrowthReason ALDVFXTestGameMode::SetPracticeSparring(int64 Mode, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    { Detail = TEXT("练功场尚未就绪"); return ELDGrowthReason::StaleContext; }
    if (Mode < 0 || Mode > int64(ELDPracticeSparring::EmblemRunner)) { Detail = TEXT("没有这个陪练档位"); return ELDGrowthReason::NumericDomain; }
    const ELDPracticeSparring Next = ELDPracticeSparring(Mode);
    if (!LDPracticeRoom::IsSparringAvailable(Next))
    {
        Detail = TEXT("这个陪练档位暂不可用，陪练保持不变");
        return ELDGrowthReason::InvalidTarget;
    }
    // 模拟持章冲圈 AI lays its route before the mode changes; a field without one keeps the current sparring.
    if (Next == ELDPracticeSparring::EmblemRunner && !RunnerLoop.IsActive() && !BeginRunner(Detail))
    {
        return ELDGrowthReason::InvalidTarget;
    }
    if (Next != ELDPracticeSparring::EmblemRunner && RunnerLoop.IsActive()) { EndRunner(); }
    Sparring = Next;
    PublishRoomState();
    Detail = FString(TEXT("陪练：")) + LDPracticeRoom::SparringLabel(Next);
    return ELDGrowthReason::None;
}

bool ALDVFXTestGameMode::PlanRunnerRoute(const FGuid& Runner, double RingRadiusCm, FVector& OutStart, FVector& OutRing,
    FName& OutSurface, FString& Error) const
{
    const UWorld* World = GetWorld();
    const ULDMapRegistry* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
    const APlayerStart* RunnerHome = SpawnFor(Runner);
    const FLDMapBinding* Seat = Registry && RunnerHome ? Registry->Resolve(RunnerHome->PlayerStartTag, Registry->Generation) : nullptr;
    FCollisionShape Capsule;
    if (!Registry || !Registry->Enabled() || !Seat || !DemoContent || !ULDMapRegistry::ContentCapsule(*DemoContent, Capsule, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The runner's seat or the registered practice field is unavailable."); }
        return false;
    }
    ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
    FLDLegalGround RunnerFrom;
    if (!Registry->QueryGround(Registry->Revision(), Seat->Position, Capsule, Seat->Surface, RunnerFrom, Failure, Error)) { return false; }
    // Nobody waiting at an authored seat or a monster dummy's home stands in the ring.
    TArray<FVector2D> RingKeepouts;
    for (const TWeakObjectPtr<APlayerStart>& Start : Starts)
    {
        const FLDMapBinding* Site = Start.IsValid() ? Registry->Resolve(Start->PlayerStartTag, Registry->Generation) : nullptr;
        if (Site) { RingKeepouts.Add(FVector2D(Site->Position)); }
    }
    if (Camps)
    {
        if (const FLDCampRoster* Roster = Camps->GetState().GetRoster())
        {
            for (const FLDCampSpec& Camp : Roster->Camps) { RingKeepouts.Add(FVector2D(Camp.AnchorCm)); }
        }
    }
    if (Course.IsActive())
    {
        RingKeepouts.Add(FVector2D(Course.GetTurf()));
        RingKeepouts.Add(FVector2D(Course.GetDelivery()));
    }
    const double KeepoutCm = RingRadiusCm + Capsule.GetCapsuleRadius();
    TArray<FVector> RingTries;
    LDPracticeRoom::RunnerRingCandidates(RunnerFrom.FootCm, RingTries);
    FString Refused;
    // The clear ground first; a field too crowded for it still takes the first reachable ring of the band.
    for (const bool bKeepout : {true, false})
    {
        for (const FVector& Try : RingTries)
        {
            const FVector2D TryPlan(Try);
            if (bKeepout && RingKeepouts.ContainsByPredicate([&TryPlan, KeepoutCm](const FVector2D& Keep)
                { return FVector2D::Distance(Keep, TryPlan) <= KeepoutCm; })) { continue; }
            FVector RingSurfaceCm;
            FLDLegalGround RingGround;
            FLDCompletePath RingWalk;
            if (!Registry->ResolveWalkableGround(TryPlan, RingSurfaceCm, nullptr, false)
                || !Registry->QueryGround(Registry->Revision(), RingSurfaceCm, Capsule, Seat->Surface, RingGround, Failure, Refused)
                || !LDPracticeRoom::IsRunnerSpan(RunnerFrom.FootCm, RingGround.FootCm)
                || !Registry->QueryCompletePath(Registry->Revision(), RunnerFrom, RingGround, Capsule, RingWalk, Failure, Refused)
                || RingWalk.LengthCm > LDPracticeRoom::RunnerRouteMaxCm) { continue; }
            OutStart = RunnerFrom.FootCm;
            OutRing = RingGround.FootCm;
            OutSurface = RingGround.SurfaceId.IsNone() ? Seat->Surface : RingGround.SurfaceId;
            Error.Reset();
            return true;
        }
    }
    Error = FString::Printf(TEXT("No reachable ring %.0f-%.0f cm from the runner's seat %s (last refusal: %s)."),
        LDPracticeRoom::RunnerRouteMinCm, LDPracticeRoom::RunnerRouteMaxCm, *LDLog::Cm(RunnerFrom.FootCm), *Refused);
    return false;
}

bool ALDVFXTestGameMode::BeginRunner(FString& Detail)
{
    FString Error;
    FLDShowdownParameters FinalTerms;
    if (LockedAISlots.IsEmpty() || !DemoContent || !FLDShowdownParameters::FromContent(DemoContent->Get().Parameters, FinalTerms, Error))
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_PRACTICE_RUNNER_REFUSED %s"), Error.IsEmpty() ? TEXT("no dummy seat or content") : *Error);
        Detail = TEXT("模拟持章冲圈 AI 缺少假人或决赛的交章规则，陪练保持不变");
        return false;
    }
    // The last dummy seat runs: a registered AI contender whose adapter issues no decisions of its own in the practice field.
    const FGuid Runner = LockedAISlots.Last();
    FVector StartCm, RingCm;
    FName Surface;
    if (!PlanRunnerRoute(Runner, FinalTerms.DeliveryRadiusCm, StartCm, RingCm, Surface, Error))
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_PRACTICE_RUNNER_REFUSED %s"), *Error);
        Detail = TEXT("练功场街面上找不到能走通的起点与交章圈，陪练保持不变");
        return false;
    }
    // The final's own pickup radius, read time and emblem life (TURF.*); the next round waits the dummies' respawn wait.
    FLDTurfRushParams RushTerms;
    RushTerms.WinScore = FinalTerms.WinScore;
    RushTerms.DeliverMs = FinalTerms.DeliverMs;
    RushTerms.LifeMs = FinalTerms.EmblemLifeMs;
    RushTerms.PickupRadiusCm = FinalTerms.PickupRadiusCm;
    if (!RunnerLoop.Begin(RushTerms, FinalTerms.DeliveryRadiusCm, Runner, StartCm, RingCm, DummyRespawnWaitMs, GetAuthorityNowMs(), Error))
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_PRACTICE_RUNNER_REFUSED %s"), *Error);
        Detail = TEXT("模拟持章冲圈 AI 的路线无效，陪练保持不变");
        return false;
    }
    ++RunnerSerial;
    RunnerSurface = Surface;
    bRunnerOrdered = false;
    GetWorldTimerManager().SetTimer(RunnerTimer, this, &ALDVFXTestGameMode::TickRunner, RunnerStepSeconds, true);
    UE_LOG(LogLDMatch, Display, TEXT("LD_PRACTICE_RUNNER_BEGIN route=%u runner=%s start=%s ring=%s span_cm=%.0f ring_cm=%.0f read_ms=%lld pickup_cm=%.0f"),
        RunnerSerial, *LDLog::Id(Runner), *LDLog::Cm(StartCm), *LDLog::Cm(RingCm), FVector::Dist2D(StartCm, RingCm),
        FinalTerms.DeliveryRadiusCm, FinalTerms.DeliverMs, FinalTerms.PickupRadiusCm);
    return true;
}

void ALDVFXTestGameMode::EndRunner()
{
    GetWorldTimerManager().ClearTimer(RunnerTimer);
    const FGuid Runner = RunnerLoop.GetRunner();
    const FVector SeatCm = RunnerLoop.GetStart();
    const uint32 FinishedRounds = RunnerLoop.GetFinished();
    RunnerLoop.End();
    bRunnerOrdered = false;
    // The role ends with the mode: the body walks back to its seat and stands as a dummy again.
    FLDCombatBodyRef Body;
    FVector Foot = FVector::ZeroVector;
    if (Runner.IsValid() && IsGameplayWriteOpen(MatchContext) && ReadLivingBody(Runner, Body, Foot))
    {
        SteerRunner(Runner, Body, Foot, SeatCm, 0., GetAuthorityNowMs());
    }
    PublishRoomState();
    UE_LOG(LogLDMatch, Display, TEXT("LD_PRACTICE_RUNNER_END route=%u runner=%s rounds=%u"), RunnerSerial, *LDLog::Id(Runner), FinishedRounds);
}

void ALDVFXTestGameMode::TickRunner()
{
    if (!RunnerLoop.IsActive() || !Combat || !Development || !IsGameplayWriteOpen(MatchContext)) { return; }
    const int64 NowMs = GetAuthorityNowMs();
    const FGuid Runner = RunnerLoop.GetRunner();
    FLDPracticeRunnerSample Sample;
    FLDCombatBodyRef Body;
    FVector Foot = FVector::ZeroVector;
    Sample.bAlive = ReadLivingBody(Runner, Body, Foot);
    if (Sample.bAlive)
    {
        Sample.Life = Body.Victim.Life;
        Sample.FootCm = Foot;
        // The final's D0 breaks only: an unheld stun (NoteSandboxStun) and a full 掏兜 stack (NotePickpocket's knock).
        Sample.bStunned = bRunnerStunned;
        Sample.bKnocked = PendingEmblemKnocks.ContainsByPredicate([&Runner](const FLDEmblemKnock& Knock) { return Knock.Carrier == Runner; });
    }
    bRunnerStunned = false;
    PendingEmblemKnocks.RemoveAll([&Runner](const FLDEmblemKnock& Knock) { return Knock.Carrier == Runner; });
    TArray<FLDTurfBodySample> Rivals;
    for (int32 RosterSeat = 0; RosterSeat < RosterOrder.Num(); ++RosterSeat)
    {
        const FGuid& Id = RosterOrder[RosterSeat];
        FLDCombatBodyRef HumanBody;
        FVector HumanFoot = FVector::ZeroVector;
        if (!IsPracticeHuman(Id) || !ReadLivingBody(Id, HumanBody, HumanFoot)) { continue; }
        FLDTurfBodySample& Row = Rivals.AddDefaulted_GetRef();
        Row.Contender = Id;
        Row.Life = HumanBody.Victim.Life;
        Row.FootCm = HumanFoot;
        Row.bAlive = true;
        Row.bProtected = IsContenderProtected(Id);
        Row.Seat = RosterSeat + 1;
    }
    const ELDPracticeRunnerPhase Before = RunnerLoop.GetPhase();
    FString Error;
    if (!RunnerLoop.Step(NowMs, Sample, Rivals, Error))
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_PRACTICE_RUNNER_FAULT route=%u %s"), RunnerSerial, *Error);
        EndRunner();
        Sparring = ELDPracticeSparring::MonstersFightBack;
        PublishRoomState();
        return;
    }
    if (RunnerLoop.GetPhase() != Before)
    {
        UE_LOG(LogLDMatch, Display, TEXT("LD_PRACTICE_RUNNER_PHASE route=%u round=%u phase=%u outcome=%u finished=%u delivered=%u foot=%s"),
            RunnerSerial, RunnerLoop.GetRounds(), uint32(RunnerLoop.GetPhase()), uint32(RunnerLoop.GetLastOutcome()),
            RunnerLoop.GetFinished(), RunnerLoop.GetDeliveries(), *LDLog::Cm(Sample.FootCm));
    }
    if (Sample.bAlive) { SteerRunner(Runner, Body, Foot, RunnerLoop.Goal(), RunnerLoop.GoalReachCm(), NowMs); }
    PublishRoomState();
}

void ALDVFXTestGameMode::SteerRunner(const FGuid& Runner, const FLDCombatBodyRef& Body, const FVector& FootCm, const FVector& Goal,
    double ReachCm, int64 NowMs)
{
    ALDPlayerController* Controller = FindContenderController(Runner);
    if (!Controller || !Controller->Navigation) { return; }
    FLDOrderCaller Caller;
    Caller.Match = MatchContext;
    Caller.Body = Body;
    Caller.Controller = Controller;
    const bool bThere = FVector::Dist2D(FootCm, Goal) <= ReachCm;
    if (bRunnerOrdered && RunnerOrder.Match == MatchContext.Generation && RunnerOrder.Life == Body.Victim.Life
        && RunnerGoalCm.Equals(Goal, 1.))
    {
        const FLDOrderReceipt Receipt = Controller->Navigation->QueryOrder(Caller, RunnerOrder);
        const bool bUnderWay = Receipt.Status == ELDOrderStatus::Queued || Receipt.Status == ELDOrderStatus::Activated
            || Receipt.Status == ELDOrderStatus::Progress;
        // Under way, there, or a refused or interrupted walk (a stun, a push) not yet due again.
        if (bUnderWay || bThere || NowMs < RunnerOrderAtMs + RunnerOrderRetryMs) { return; }
    }
    else if (bThere) { return; }
    FLDMoveIdentity Next;
    if (!LDOpponentRequests::NextMoveIdentity(RunnerOrder, MatchContext.Generation, Body.Victim.Life, false, Next)) { return; }
    FLDSpatialOrderRequest Request;
    Request.Identity = Next;
    Request.Kind = ELDSpatialOrderKind::MoveGround;
    Request.GroundCm = Goal;
    Request.SurfaceHint = RunnerSurface;
    RunnerOrder = Next;
    RunnerGoalCm = Goal;
    RunnerOrderAtMs = NowMs;
    bRunnerOrdered = true;
    const FLDOrderReceipt Receipt = Controller->Navigation->SubmitOrder(Caller, Request);
    if (Receipt.Status == ELDOrderStatus::Rejected)
    {
        UE_LOG(LogLDMatch, Verbose, TEXT("LD_PRACTICE_RUNNER_WALK_REFUSED route=%u order=%u failure=%u goal=%s"), RunnerSerial,
            Next.Order, uint32(Receipt.Failure), *LDLog::Cm(Goal));
    }
}

ELDGrowthReason ALDVFXTestGameMode::ResetPracticeBlock(const FLDGameplayWritePermit& Permit, FString& Detail)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !Combat || !Development)
    { Detail = TEXT("练功场的战斗尚未就绪"); return ELDGrowthReason::StaleContext; }
    int32 Ready = 0;
    for (const FGuid& Id : RosterOrder)
    {
        if (!IsPracticeHuman(Id)) { continue; }
        FLDCombatOwnerView View;
        // Unlimited skills readies every track when it turns on; the player's own setting is put back right after.
        if (!Combat->BuildOwnerView(Development->MakeCaller(Id), View)) { continue; }
        FString Ignored;
        if (!Combat->SetUnlimitedSkills(Id, true, Permit, Ignored)) { continue; }
        if (!View.bUnlimitedSkills && !Combat->SetUnlimitedSkills(Id, false, Permit, Ignored))
        { Detail = TEXT("复原冷却时无法恢复玩家的连招档位"); return ELDGrowthReason::DataInvalid; }
        ++Ready;
    }
    ++BlockResets;
    LDPracticeRoom::OnBlockReset().Broadcast(GetWorld());
    PublishRoomState();
    Detail = FString::Printf(TEXT("街区已复原：街具复位，%d 名玩家的冷却就绪"), Ready);
    return ELDGrowthReason::None;
}

ELDGrowthReason ALDVFXTestGameMode::SetPracticeDuel(bool bOn, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    { Detail = TEXT("练功场尚未就绪"); return ELDGrowthReason::StaleContext; }
    bDuel = bOn;
    PublishRoomState();
    Detail = bOn ? TEXT("好友斗牛 PK 开：玩家之间可以互相伤害，倒地 1.5 秒后原地满状态起身") : TEXT("好友斗牛 PK 关：玩家之间互不伤害");
    return ELDGrowthReason::None;
}