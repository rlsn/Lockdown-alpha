#include "Tests/LDNativeMotionProbe.h"
#include "Character/LDCharacter.h"
#include "Navigation/LDPathSteering.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/ScopedMovementUpdate.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "HAL/IConsoleManager.h"
#include "PhysicsEngine/BodySetup.h"
#include "Serialization/JsonSerializer.h"
#include "AssetCompilingManager.h"
#include "FileHelpers.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDDemoEntry.h"
#include "Misc/PackageName.h"
#include "Region/LDMapRegistry.h"
#include "World/LDSpawnPlacement.h"
#include "World/LDNativeGround.h"
#include "Development/LDDemoContentCatalog.h"
#include "UObject/UObjectIterator.h"

ALDNativeMotionProbeCharacter::ALDNativeMotionProbeCharacter(const FObjectInitializer& Initializer)
    : Super(Initializer.SetDefaultSubobjectClass<ULDNativeMotionProbeMovement>(ACharacter::CharacterMovementComponentName))
{
    PrimaryActorTick.bCanEverTick=false;
    GetCapsuleComponent()->InitCapsuleSize(40,90);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
    GetCapsuleComponent()->SetCanEverAffectNavigation(false);
    auto* Move=GetCharacterMovement();
    Move->SetComponentTickEnabled(false);
    Move->bRunPhysicsWithNoController=true;
    Move->MaxWalkSpeed=1200;
    Move->GroundFriction=0;
    Move->BrakingDecelerationWalking=0;
    Move->MaxStepHeight=35;
    Move->MaxSimulationTimeStep=1;
    Move->bCanWalkOffLedges=false;
}

int32 ULDNativeMotionProbeMovement::BeginTrace(FName Kind, double Seconds, double Fraction) const
{
    if (!Tracing || !UpdatedComponent) { return INDEX_NONE; }
    FLDNativeMotionTraceRow Row;
    Row.Kind=Kind;
    Row.From=Row.To=UpdatedComponent->GetComponentLocation();
    Row.NativeSeconds=Seconds;
    Row.NativeFraction=Fraction;
    Row.GroundedBefore=Row.GroundedAfter=IsMovingOnGround() && CurrentFloor.IsWalkableFloor();
    for (const auto* Scope=UpdatedComponent->GetCurrentScopedMovement(); Scope; Scope=Scope->GetOuterDeferredScope())
    { ++Row.ScopeDepth; }
    return Trace.Add(MoveTemp(Row));
}

void ULDNativeMotionProbeMovement::EndTrace(int32 Index, bool Result) const
{
    if (Index==INDEX_NONE) { return; }
    auto& Row=Trace[Index];
    Row.To=UpdatedComponent->GetComponentLocation();
    Row.Result=Result;
    Row.GroundedAfter=IsMovingOnGround() && CurrentFloor.IsWalkableFloor();
}

bool ULDNativeMotionProbeMovement::PrepareGround()
{
    SetMovementMode(MOVE_Walking);
    FindFloor(UpdatedComponent->GetComponentLocation(),CurrentFloor,false,nullptr);
    SetBaseFromFloor(CurrentFloor);
    return HasValidData() && CurrentFloor.IsWalkableFloor();
}

void ULDNativeMotionProbeMovement::TraceWalking(const FVector& InVelocity, float Seconds)
{
    Trace.Reset();
    Velocity=InVelocity;
    Acceleration=FVector::ZeroVector;
    TGuardValue<bool> Guard(Tracing,true);
    const int32 Index=BeginTrace(TEXT("PerformMovement"),Seconds);
    if (!BeginIsolatedNativeMotionProbe(Seconds,CaptureError)) { EndTrace(Index,false); return; }
    PerformMovement(Seconds);
    EndIsolatedNativeMotionProbe(Captured,CaptureError);
    EndTrace(Index,true);
}

void ULDNativeMotionProbeMovement::TraceFalling(const FVector& InVelocity, const FVector& InAcceleration, float Seconds)
{
    Trace.Reset();
    SetMovementMode(MOVE_Falling);
    Velocity=InVelocity;
    Acceleration=InAcceleration;
    TGuardValue<bool> Guard(Tracing,true);
    const int32 Index=BeginTrace(TEXT("PerformMovement"),Seconds);
    if (!BeginIsolatedNativeMotionProbe(Seconds,CaptureError)) { EndTrace(Index,false); return; }
    PerformMovement(Seconds);
    EndIsolatedNativeMotionProbe(Captured,CaptureError);
    EndTrace(Index,true);
}

void ULDNativeMotionProbeMovement::TraceFlying(const FVector& InVelocity, const FVector& InAcceleration, float Seconds)
{
    Trace.Reset();
    SetMovementMode(MOVE_Flying);
    Velocity=InVelocity;
    Acceleration=InAcceleration;
    if (!BeginIsolatedNativeMotionProbe(Seconds,CaptureError)) { return; }
    PerformMovement(Seconds);
    EndIsolatedNativeMotionProbe(Captured,CaptureError);
}

void ULDNativeMotionProbeMovement::TraceUnrecordedMove()
{
    Captured.Reset();
    if (!BeginIsolatedNativeMotionProbe(.1f,CaptureError)) { return; }
    UpdatedComponent->SetWorldLocation(UpdatedComponent->GetComponentLocation()+FVector(10,0,0));
    EndIsolatedNativeMotionProbe(Captured,CaptureError);
}

bool ULDNativeMotionProbeMovement::TraceDash(const FVector& Direction, double DistanceCm, double DurationSeconds,
    float StepSeconds, int32 Steps, FString& Error, bool bKnockback)
{
    Trace.Reset();
    Velocity=FVector::ZeroVector;
    Acceleration=FVector::ZeroVector;
    SetKnockbackMotionForProbe(bKnockback);
    if (!ApplyDashRootMotion(Direction,DistanceCm,DurationSeconds,Error)) { return false; }
    for (int32 Step=0; Step<Steps; ++Step) { PerformMovement(StepSeconds); }
    return true;
}

void ULDNativeMotionProbeMovement::PerformMovement(float DeltaSeconds)
{
    SkippedStationary=CheckStationary && TryAdvanceStationaryMovement(DeltaSeconds);
    if (!SkippedStationary) { Super::PerformMovement(DeltaSeconds); }
}

bool ULDNativeMotionProbeMovement::TraceStationary(const FVector& Input)
{
    Captured.Reset();
    TGuardValue<bool> Guard(CheckStationary,true);
    if (!BeginIsolatedNativeMotionProbe(.05f,CaptureError)) { return false; }
    ControlledCharacterMove(Input,.05f);
    EndIsolatedNativeMotionProbe(Captured,CaptureError);
    return SkippedStationary;
}

void ULDNativeMotionProbeMovement::SteerWalking(const FVector& Input, float Seconds)
{
    Acceleration=ScaleInputAcceleration(ConstrainInputAcceleration(Input));
    AnalogInputModifier=ComputeAnalogInputModifier();
    PerformMovement(Seconds);
}

void ULDNativeMotionProbeMovement::MoveAlongFloor(const FVector& InVelocity, float DeltaSeconds, FStepDownResult* OutStepDownResult)
{
    const int32 Index=BeginTrace(TEXT("MoveAlongFloor"),DeltaSeconds);
    Super::MoveAlongFloor(InVelocity,DeltaSeconds,OutStepDownResult);
    EndTrace(Index,true);
}

bool ULDNativeMotionProbeMovement::StepUp(const FVector& GravDir, const FVector& Delta,
    const FHitResult& InHit, FStepDownResult* OutStepDownResult)
{
    const int32 Index=BeginTrace(TEXT("StepUp"));
    const int32 FirstChild=Trace.Num();
    const bool Result=Super::StepUp(GravDir,Delta,InHit,OutStepDownResult);
    EndTrace(Index,Result);
    if (Index!=INDEX_NONE && !Result)
    {
        for (int32 Child=FirstChild; Child<Trace.Num(); ++Child) { Trace[Child].DiscardedStepUp=true; }
    }
    return Result;
}

float ULDNativeMotionProbeMovement::SlideAlongSurface(const FVector& Delta, float Time,
    const FVector& Normal, FHitResult& Hit, bool HandleImpact)
{
    const int32 Index=BeginTrace(TEXT("SlideAlongSurface"),0,Time);
    const float Result=Super::SlideAlongSurface(Delta,Time,Normal,Hit,HandleImpact);
    EndTrace(Index,Result>0);
    return Result;
}

bool ULDNativeMotionProbeMovement::SafeMoveUpdatedComponent(const FVector& Delta, const FQuat& Rotation,
    bool Sweep, FHitResult& Hit, ETeleportType Teleport)
{
    const int32 Index=BeginTrace(TEXT("SafeMove"));
    const bool Result=Super::SafeMoveUpdatedComponent(Delta,Rotation,Sweep,Hit,Teleport);
    EndTrace(Index,Result);
    if (Index!=INDEX_NONE) { Trace[Index].NativeFraction=Hit.Time; }
    return Result;
}

bool ULDNativeMotionProbeMovement::MoveUpdatedComponentImpl(const FVector& Delta, const FQuat& Rotation,
    bool Sweep, FHitResult* Hit, ETeleportType Teleport)
{
    const int32 Index=BeginTrace(TEXT("Move"));
    const bool Result=Super::MoveUpdatedComponentImpl(Delta,Rotation,Sweep,Hit,Teleport);
    EndTrace(Index,Result);
    if (Index!=INDEX_NONE && Hit) { Trace[Index].NativeFraction=Hit->Time; }
    return Result;
}

bool ULDNativeMotionProbeMovement::ResolvePenetrationImpl(const FVector& Adjustment, const FHitResult& Hit, const FQuat& Rotation)
{
    const int32 Index=BeginTrace(TEXT("ResolvePenetration"));
    const bool Result=Super::ResolvePenetrationImpl(Adjustment,Hit,Rotation);
    EndTrace(Index,Result);
    return Result;
}

FVector ULDNativeMotionProbeMovement::GetLedgeMove(const FVector& OldLocation, const FVector& Delta, const FFindFloorResult& OldFloor) const
{
    const int32 Index=BeginTrace(TEXT("GetLedgeMove"));
    const FVector Result=Super::GetLedgeMove(OldLocation,Delta,OldFloor);
    EndTrace(Index,!Result.IsZero());
    return Result;
}

bool ULDNativeMotionProbeMovement::CheckFall(const FFindFloorResult& OldFloor, const FHitResult& Hit,
    const FVector& Delta, const FVector& OldLocation, float RemainingTime, float TimeTick, int32 Iterations, bool MustJump)
{
    const int32 Index=BeginTrace(TEXT("CheckFall"),TimeTick);
    const bool Result=Super::CheckFall(OldFloor,Hit,Delta,OldLocation,RemainingTime,TimeTick,Iterations,MustJump);
    EndTrace(Index,Result);
    return Result;
}

void ULDNativeMotionProbeMovement::OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode)
{
    const int32 Index=BeginTrace(TEXT("MovementMode"));
    Super::OnMovementModeChanged(PreviousMovementMode,PreviousCustomMode);
    EndTrace(Index,true);
}

void ULDNativeMotionProbeMovement::FindFloor(const FVector& CapsuleLocation, FFindFloorResult& OutFloorResult,
    bool UseCachedLocation, const FHitResult* DownwardSweepResult) const
{
    const int32 Index=&OutFloorResult==&CurrentFloor?BeginTrace(TEXT("CurrentFloor")):INDEX_NONE;
    Super::FindFloor(CapsuleLocation,OutFloorResult,UseCachedLocation,DownwardSweepResult);
    EndTrace(Index,OutFloorResult.IsWalkableFloor());
}

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    struct FNativeWorld
    {
        UWorld* World=nullptr;
        explicit FNativeWorld(bool StartPlay=true)
        {
            const auto Values=UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
                .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(true).CreateFXSystem(false);
            World=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&Values);
            if (World)
            {
                GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
                World->InitializeActorsForPlay(FURL(),false);
                if (StartPlay)
                {
                    World->BeginPlay();
                    World->GetWorldSettings()->NotifyBeginPlay();
                    for (int32 Tick=0; Tick<8; ++Tick) { World->Tick(LEVELTICK_TimeOnly,.25f); }
                }
            }
        }
        ~FNativeWorld()
        {
            if (World)
            {
                World->EndPlay(EEndPlayReason::Destroyed);
                World->DestroyWorld(false);
                GEngine->DestroyWorldContext(World);
            }
        }
        UBoxComponent* Box(FVector Centre, FVector Extent, bool Walkable=true, bool Movable=false)
        {
            auto* Actor=World->SpawnActor<AActor>();
            if (!Actor) { return nullptr; }
            auto* Shape=NewObject<UBoxComponent>(Actor);
            Actor->SetRootComponent(Shape);
            Actor->AddInstanceComponent(Shape);
            Shape->SetWorldLocation(Centre);
            Shape->SetBoxExtent(Extent);
            Shape->SetMobility(Movable?EComponentMobility::Movable:EComponentMobility::Static);
            Shape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
            Shape->SetCollisionObjectType(ECC_WorldStatic);
            Shape->SetCollisionResponseToAllChannels(ECR_Block);
            Shape->CanCharacterStepUpOn=ECB_Yes;
            Shape->SetCanEverAffectNavigation(false);
            if (!Walkable) { Shape->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Unwalkable,0)); }
            Shape->RegisterComponentWithWorld(World);
            return Shape;
        }
        ALDNativeMotionProbeCharacter* Body(FVector Foot)
        {
            FActorSpawnParameters Spawn;
            Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            auto* Result=World->SpawnActor<ALDNativeMotionProbeCharacter>(Foot+FVector(0,0,92.15),FRotator::ZeroRotator,Spawn);
            if (Result) { Result->GetCharacterMovement()->SetComponentTickEnabled(false); }
            return Result;
        }
        UStaticMeshComponent* ConvexFloor(bool Ramp=false)
        {
            auto* Actor=World->SpawnActor<AActor>();
            if (!Actor) { return nullptr; }
            auto* Mesh=NewObject<UStaticMesh>();
            Mesh->CreateBodySetup();
            auto* Setup=Mesh->GetBodySetup();
            FKConvexElem Hull;
            for (double X : {Ramp?0.:-500.,Ramp?220.:500.})
            {
                for (double Y : {-500.,500.})
                {
                    for (double Z : {-20.,Ramp?X*50./220.:0.}) { Hull.VertexData.Add(FVector(X,Y,Z)); }
                }
            }
            Hull.UpdateElemBox();
            Setup->AggGeom.ConvexElems.Add(MoveTemp(Hull));
            Setup->CollisionTraceFlag=CTF_UseSimpleAsComplex;
            Setup->CreatePhysicsMeshes();
            auto* Shape=NewObject<UStaticMeshComponent>(Actor);
            Actor->SetRootComponent(Shape);
            Actor->AddInstanceComponent(Shape);
            Shape->SetStaticMesh(Mesh);
            Shape->SetMobility(EComponentMobility::Static);
            Shape->SetCollisionProfileName(TEXT("BlockAll"));
            Shape->CanCharacterStepUpOn=ECB_No;
            Shape->SetCanEverAffectNavigation(false);
            Shape->RegisterComponentWithWorld(World);
            return Shape;
        }
    };

    bool SaveTrace(FAutomationTestBase& Test, const TCHAR* Case, const ULDNativeMotionProbeMovement& Move, bool Passed)
    {
        Passed&=Test.TestTrue(TEXT("Production native recorder accepted the real scope and rollback"),
            Move.Captured.IsValid() && Move.CaptureError.IsEmpty());
        if (!Move.CaptureError.IsEmpty()) { Test.AddError(Move.CaptureError); }
        auto Report=MakeShared<FJsonObject>();
        Report->SetStringField(TEXT("scope"),TEXT("Isolated native engine hook/rollback probe, not production CT06 segments or provider fences."));
        Report->SetStringField(TEXT("case"),Case);
        Report->SetBoolField(TEXT("passed"),Passed);
        Report->SetNumberField(TEXT("native_world_seconds"),Move.GetWorld()->GetTimeSeconds());
        Report->SetNumberField(TEXT("movement_mode"),uint8(Move.MovementMode));
        Report->SetStringField(TEXT("capture_error"),Move.CaptureError);
        if (Move.Captured)
        {
            Report->SetNumberField(TEXT("committed_records"),Move.Captured->Records.Num());
            Report->SetNumberField(TEXT("reverted_trials"),Move.Captured->RevertedTrials);
            TArray<TSharedPtr<FJsonValue>> Records;
            for (const auto& Record : Move.Captured->Records)
            {
                auto Row=MakeShared<FJsonObject>();
                Row->SetNumberField(TEXT("kind"),uint8(Record.Kind));
                Row->SetStringField(TEXT("from"),Record.FromFootCm.ToString());
                Row->SetStringField(TEXT("to"),Record.ToFootCm.ToString());
                Row->SetNumberField(TEXT("start_seconds"),Record.StartServerSeconds);
                Row->SetNumberField(TEXT("end_seconds"),Record.EndServerSeconds);
                Row->SetBoolField(TEXT("grounded"),Record.Support.Grounded);
                Records.Add(MakeShared<FJsonValueObject>(Row));
            }
            Report->SetArrayField(TEXT("committed"),Records);
        }
        TArray<TSharedPtr<FJsonValue>> Rows;
        for (const auto& Event : Move.Trace)
        {
            auto Row=MakeShared<FJsonObject>();
            Row->SetStringField(TEXT("kind"),Event.Kind.ToString());
            Row->SetStringField(TEXT("from"),Event.From.ToString());
            Row->SetStringField(TEXT("to"),Event.To.ToString());
            Row->SetNumberField(TEXT("native_seconds"),Event.NativeSeconds);
            Row->SetNumberField(TEXT("native_fraction"),Event.NativeFraction);
            Row->SetNumberField(TEXT("scope_depth"),Event.ScopeDepth);
            Row->SetBoolField(TEXT("result"),Event.Result);
            Row->SetBoolField(TEXT("discarded_step_up"),Event.DiscardedStepUp);
            Row->SetBoolField(TEXT("grounded_before"),Event.GroundedBefore);
            Row->SetBoolField(TEXT("grounded_after"),Event.GroundedAfter);
            Rows.Add(MakeShared<FJsonValueObject>(Row));
        }
        Report->SetArrayField(TEXT("trace"),Rows);
        const FString Directory=FPaths::ProjectDir()/TEXT("Artifacts")/TEXT("CT06NativeProbe")/FGuid::NewGuid().ToString(EGuidFormats::Digits);
        FString Json;
        return Test.TestTrue(TEXT("Persist isolated native trace"),
            IFileManager::Get().MakeDirectory(*Directory,true)
            && FJsonSerializer::Serialize(Report,TJsonWriterFactory<>::Create(&Json))
            && FFileHelper::SaveStringToFile(Json,*(Directory/FString(Case).Append(TEXT(".json"))),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) && Passed;
    }

    ULDNativeMotionProbeMovement* Prepare(FAutomationTestBase& Test, ALDNativeMotionProbeCharacter* Body)
    {
        if (!Test.TestNotNull(TEXT("Native transient character"),Body)) { return nullptr; }
        auto* Movement=CastChecked<ULDNativeMotionProbeMovement>(Body->GetCharacterMovement());
        if (!Test.TestTrue(TEXT("Native CMC has real walkable support"),Movement->PrepareGround())) { return nullptr; }
        return Movement;
    }

    // The saved Demo map with its registry bound (native collision and navigation), and its colliding meshes copied as they
    // are into a game physics world where the native movement runs; the registry and navigation stay the saved map's.
    struct FDemoMapWorld
    {
        UWorld* Editor=nullptr;
        ULDMapRegistry* Registry=nullptr;
        FBox2D Area=FBox2D(ForceInit);
        TUniquePtr<FNativeWorld> Game;

        bool Load(FAutomationTestBase& Test)
        {
            Editor=UEditorLoadingAndSavingUtils::LoadMap(
                FPackageName::LongPackageNameToFilename(LDDemoEntry::WorldMap,FPackageName::GetMapPackageExtension()));
            if (!Test.TestNotNull(TEXT("Saved Demo world"),Editor)) { return false; }
            FlushAsyncLoading();
            FAssetCompilingManager::Get().FinishAllCompilation();
            Registry=Editor->GetSubsystem<ULDMapRegistry>();
            FString Error;
            if (!Test.TestNotNull(TEXT("Registry"),Registry)
                || !Test.TestTrue(TEXT("Native world binding: ")+Error,Registry->Rebuild(Error))) { return false; }
            for (TObjectIterator<UPrimitiveComponent> It; It; ++It)
            {
                if (It->GetWorld()==Editor && Registry->IsTerrainFloor(*It))
                { Area+=FVector2D(It->Bounds.GetBox().Min); Area+=FVector2D(It->Bounds.GetBox().Max); }
            }
            if (!Test.TestTrue(TEXT("The Demo map has terrain floors"),Area.bIsValid)) { return false; }
            Game=MakeUnique<FNativeWorld>();
            if (!Test.TestNotNull(TEXT("Native physics world"),Game->World)) { return false; }
            for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
            {
                if (It->GetWorld()!=Editor || !It->GetStaticMesh() || !It->IsQueryCollisionEnabled()) { continue; }
                auto* Actor=Game->World->SpawnActor<AActor>();
                auto* Mesh=NewObject<UStaticMeshComponent>(Actor);
                Actor->SetRootComponent(Mesh);
                Actor->AddInstanceComponent(Mesh);
                Mesh->SetStaticMesh(It->GetStaticMesh());
                Mesh->SetMobility(EComponentMobility::Static);
                Mesh->SetWorldTransform(It->GetComponentTransform());
                Mesh->SetCollisionProfileName(It->GetCollisionProfileName());
                Mesh->SetCollisionEnabled(It->GetCollisionEnabled());
                Mesh->SetCollisionObjectType(It->GetCollisionObjectType());
                Mesh->SetCollisionResponseToChannels(It->GetCollisionResponseToChannels());
                Mesh->CanCharacterStepUpOn=It->CanCharacterStepUpOn;
                Mesh->SetWalkableSlopeOverride(It->GetWalkableSlopeOverride());
                Mesh->SetCanEverAffectNavigation(false);
                Mesh->RegisterComponentWithWorld(Game->World);
            }
            return true;
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeStationaryProbe, "Lockdown.Rules.DemoMotionProbe.Stationary",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeStationaryProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)
        || !TestNotNull(TEXT("Static floor"),Fixture.ConvexFloor())) { return false; }
    auto* Move=Prepare(*this,Fixture.Body(FVector::ZeroVector));
    if (!Move) { return false; }
    TestFalse(TEXT("Newly grounded body must first run native CMC"),Move->TraceStationary());
    Move->TraceWalking(FVector::ZeroVector,.05f);
    const auto Full=Move->Captured;
    if (!TestNotNull(TEXT("Full idle batch"),Full.Get())) { return false; }
    TestTrue(TEXT("Settled body skips native physics"),Move->TraceStationary());
    const auto Idle=Move->Captured;
    if (!TestNotNull(TEXT("Skipped idle batch"),Idle.Get())) { return false; }
    TestTrue(TEXT("Full and skipped batches have identical stationary positions and support"),
        Full->StartFootCm==Idle->StartFootCm && Full->EndFootCm==Idle->EndFootCm
        && Full->InitialSupport.Grounded==Idle->InitialSupport.Grounded
        && Full->FinalSupport.Grounded==Idle->FinalSupport.Grounded
        && Full->FinalSupport.Floor==Idle->FinalSupport.Floor);
    TestTrue(TEXT("Both paths submit no fabricated movement, adjustment or support transition"),
        Full->Records.IsEmpty() && Idle->Records.IsEmpty() && Idle->PreviousSequence==Idle->ThroughSequence
        && Idle->Step.EndServerSeconds>Idle->Step.StartServerSeconds && Move->CaptureError.IsEmpty());
    TestFalse(TEXT("New steering wakes the body in the same step"),Move->TraceStationary({1,0,0}));
    TestTrue(TEXT("Steering moved through native CMC"),Move->Velocity.X>0);
    Move->StopMovementImmediately();
    TestFalse(TEXT("Just stopped velocity still requires a native update"),Move->TraceStationary());
    TestTrue(TEXT("Following settled step skips again"),Move->TraceStationary());
    Move->bForceNextFloorCheck=true;
    TestFalse(TEXT("Explicit floor invalidation wakes the body"),Move->TraceStationary());
    TestTrue(TEXT("Revalidated floor sleeps again"),Move->TraceStationary());
    Move->AddImpulse({100,0,0},true);
    TestFalse(TEXT("Pending impulse cannot be skipped"),Move->TraceStationary());
    Move->StopMovementImmediately();
    Move->TraceWalking(FVector::ZeroVector,.05f);
    Move->AddForce({100,0,0});
    TestFalse(TEXT("Pending force cannot be skipped"),Move->TraceStationary());
    Move->StopMovementImmediately();
    Move->TraceWalking(FVector::ZeroVector,.05f);
    FString Error;
    TestTrue(TEXT("Committed displacement source"),Move->TraceDash({1,0,0},100,.2,0,0,Error));
    TestFalse(TEXT("Pending root motion/knockback cannot be skipped"),Move->TraceStationary());
    TestTrue(TEXT("Root motion produced a witnessed displacement"),
        Move->Captured && Move->Captured->Records.ContainsByPredicate([](const auto& Record) { return Record.RootMotion; }));
    Move->Launch({0,0,200});
    TestFalse(TEXT("Pending launch cannot be skipped"),Move->TraceStationary());
    Move->SetMovementMode(MOVE_None);
    TestFalse(TEXT("Disabled/dead movement cannot be skipped"),Move->TraceStationary());
    Move->StopMovementImmediately();
    Move->UpdatedComponent->SetWorldLocation({0,0,92.15},false,nullptr,ETeleportType::TeleportPhysics);
    TestTrue(TEXT("Respawn support prepared"),Move->PrepareGround());
    TestFalse(TEXT("Repositioned respawn must run full CMC"),Move->TraceStationary());
    TestTrue(TEXT("Respawn settles normally"),Move->TraceStationary());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeSoftBodyProbe, "Lockdown.Rules.DemoMotionProbe.SoftBodies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
// PO 2026-12-11 soft body collision: walking passes through other bodies; a forced push still stops at them.
bool FLDNativeSoftBodyProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)
        || !TestNotNull(TEXT("Ground box"),Fixture.Box({0,0,-10},{1000,1000,10}))) { return false; }
    auto* WalkerBody=Fixture.Body({-200,0,0});
    auto* OtherBody=Fixture.Body({200,0,0});
    auto* Walker=Prepare(*this,WalkerBody);
    auto* Other=Prepare(*this,OtherBody);
    if (!Walker || !Other) { return false; }
    // Production capsules block each other (the probe character ignores bodies by default).
    WalkerBody->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
    OtherBody->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
    // Head-on: both walk toward each other; neither stalls on the other.
    for (int32 Step=0; Step<20; ++Step)
    {
        Walker->TraceWalking({600,0,0},.05f);
        Other->TraceWalking({-600,0,0},.05f);
    }
    TestTrue(TEXT("Two bodies walking head-on pass each other without a stall"),
        WalkerBody->GetActorLocation().X>350 && OtherBody->GetActorLocation().X<-350);
    TestTrue(TEXT("Both still walk on the ground"),Walker->IsMovingOnGround() && Other->IsMovingOnGround());
    // A forced push (knockback) into a standing body stops at it.
    Walker->StopMovementImmediately();
    Other->StopMovementImmediately();
    WalkerBody->SetActorLocation({-200,0,92.15},false,nullptr,ETeleportType::TeleportPhysics);
    OtherBody->SetActorLocation({0,0,92.15},false,nullptr,ETeleportType::TeleportPhysics);
    Walker->PrepareGround();
    Other->PrepareGround();
    FString Error;
    TestTrue(TEXT("Knockback source"),Walker->TraceDash({1,0,0},400,.4,.05f,10,Error,true));
    const double Gap=OtherBody->GetActorLocation().X-WalkerBody->GetActorLocation().X;
    TestTrue(FString::Printf(TEXT("A knockback into a body still collides (gap %.1f cm)"),Gap),Gap>=79 && Gap<=82);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeStationarySupportProbe, "Lockdown.Rules.DemoMotionProbe.StationarySupport",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeStationarySupportProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    auto* Floor=Fixture.ConvexFloor(true);
    if (!TestNotNull(TEXT("Ramp floor"),Floor)) { return false; }
    auto* Move=Prepare(*this,Fixture.Body({100,0,100.*50./220.}));
    if (!Move) { return false; }
    Move->TraceWalking(FVector::ZeroVector,.05f);
    Move->TraceWalking(FVector::ZeroVector,.05f);
    TestTrue(TEXT("Static walkable slope can sleep"),Move->TraceStationary());
    const FVector Position=Move->UpdatedComponent->GetComponentLocation();
    // A body or prop that ends inside the sleeper is movable; static collision only changes with the registered world.
    auto* Intruder=Fixture.Box(Position+FVector(35,0,0),{10,10,10},false,true);
    if (!TestNotNull(TEXT("New blocking penetration"),Intruder)) { return false; }
    TestFalse(TEXT("Actual penetration wakes CMC even with cached clean floor flags"),Move->TraceStationary());
    Intruder->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Move->TraceWalking(FVector::ZeroVector,.05f);
    Floor->SetMobility(EComponentMobility::Movable);
    TestFalse(TEXT("Moving base requires native based movement"),Move->TraceStationary());
    Floor->SetMobility(EComponentMobility::Static);
    Move->TraceWalking(FVector::ZeroVector,.05f);
    Move->CurrentFloor.HitResult.bStartPenetrating=true;
    TestFalse(TEXT("Pending floor penetration requires native resolution"),Move->TraceStationary());
    Floor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    TestFalse(TEXT("Disabled support cannot keep a stationary floor alive"),Move->TraceStationary());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeSlideProbe, "Lockdown.Rules.DemoMotionProbe.Slide",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeSlideProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    if (!TestNotNull(TEXT("Ground box"),Fixture.Box({0,0,-10},{500,500,10}))
        || !TestNotNull(TEXT("Blocking wall"),Fixture.Box({110,0,200},{10,400,200}))) { return false; }
    auto* Move=Prepare(*this,Fixture.Body(FVector::ZeroVector));
    if (!Move) { return false; }
    Move->TraceWalking({600,300,0},.25f);
    const auto* Floor=Move->Trace.FindByPredicate([](const auto& Row) { return Row.Kind==TEXT("MoveAlongFloor"); });
    const auto* Slide=Move->Trace.FindByPredicate([](const auto& Row) { return Row.Kind==TEXT("SlideAlongSurface") && Row.Result; });
    TArray<const FLDNativeMotionTraceRow*> Horizontal;
    for (const auto& Row : Move->Trace)
    {
        if (Row.Kind==TEXT("Move") && !Row.DiscardedStepUp && FVector::DistSquared2D(Row.From,Row.To)>1)
        { Horizontal.Add(&Row); }
    }
    bool Bent=false;
    for (int32 Index=1; Index<Horizontal.Num(); ++Index)
    {
        const auto A=(Horizontal[Index-1]->To-Horizontal[Index-1]->From).GetSafeNormal2D();
        const auto B=(Horizontal[Index]->To-Horizontal[Index]->From).GetSafeNormal2D();
        Bent|=FVector::DotProduct(A,B)<.99;
    }
    bool Passed=TestTrue(TEXT("Real wall contact creates a committed bent native path, not one start/end chord"),Bent);
    Passed&=TestTrue(TEXT("Native walking supplies its actual time slice"),Floor && Floor->NativeSeconds==.25);
    Passed&=TestTrue(TEXT("Native slide supplies a remaining-time fraction"),Slide && Slide->NativeFraction>0 && Slide->NativeFraction<=1);
    Passed&=TestTrue(TEXT("Final body still has actual walkable support"),Move->CurrentFloor.IsWalkableFloor());
    if (Move->Captured)
    {
        const auto* NativeFirst=Move->Trace.FindByPredicate([](const auto& Row) { return Row.Kind==TEXT("Move") && Row.Result; });
        const auto* RecordedFirst=Move->Captured->Records.FindByPredicate([](const auto& Row) { return Row.Kind==ELDNativeMotionRecordKind::Movement; });
        Passed&=TestTrue(TEXT("First impact retains its native hit-time fraction, not the frame endpoint"),
            NativeFirst && RecordedFirst && FMath::IsNearlyEqual(RecordedFirst->EndServerSeconds,.25*NativeFirst->NativeFraction,.000000001));
        int32 Movements=0;
        for (const auto& Record : Move->Captured->Records) { Movements+=Record.Kind==ELDNativeMotionRecordKind::Movement?1:0; }
        Passed&=TestTrue(TEXT("Production batch retains multiple committed movement pieces"),Movements>=2);
    }
    return SaveTrace(*this,TEXT("slide"),*Move,Passed) && Passed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeFloorGapProbe, "Lockdown.Rules.DemoMotionProbe.RampSeamSupport",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeFloorGapProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)
        || !TestNotNull(TEXT("Registered-height convex floor"),Fixture.ConvexFloor())) { return false; }
    auto* Body=Fixture.Body({0,0,100});
    if (!TestNotNull(TEXT("Falling native body"),Body)) { return false; }
    auto* Move=CastChecked<ULDNativeMotionProbeMovement>(Body->GetCharacterMovement());
    Move->SetMovementMode(MOVE_Falling);
    for (int32 Step=0; Step<40; ++Step) { Move->PerformMovement(.05f); }
    AddInfo(FString::Printf(TEXT("Settled foot=%.6f native distance=%.6f impactZ=%.6f"),
        Move->GetActorFeetLocation().Z,Move->CurrentFloor.FloorDist,Move->CurrentFloor.HitResult.ImpactPoint.Z));
    bool Passed=TestTrue(TEXT("Landing retains native walkable support"),Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor())
        && TestTrue(TEXT("A settled body fits the strict registered ground gap"),
            Move->GetActorFeetLocation().Z>=0 && Move->GetActorFeetLocation().Z<=UCharacterMovementComponent::MAX_FLOOR_DIST);
    auto* Ramp=Fixture.ConvexFloor(true);
    if (!TestNotNull(TEXT("Adjacent registered-height ramp"),Ramp)) { return false; }
    Body->SetActorLocation(FVector(-1,0,190));
    Move->SetMovementMode(MOVE_Falling);
    for (int32 Step=0; Step<40; ++Step) { Move->PerformMovement(.05f); }
    AddInfo(FString::Printf(TEXT("Ramp seam foot=%.6f native distance=%.6f impactZ=%.6f"),
        Move->GetActorFeetLocation().Z,Move->CurrentFloor.FloorDist,Move->CurrentFloor.HitResult.ImpactPoint.Z));
    Passed&=TestTrue(TEXT("The capsule rests on the ramp while its foot centre remains above flat ground"),
        Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor()
        && Move->CurrentFloor.HitResult.GetComponent()==Ramp && Move->GetActorFeetLocation().X<0
        && Move->GetActorFeetLocation().Z>UCharacterMovementComponent::MAX_FLOOR_DIST
        && Move->CurrentFloor.FloorDist<=UCharacterMovementComponent::MAX_FLOOR_DIST);
    return Passed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeStepUpProbe, "Lockdown.Rules.DemoMotionProbe.StepUpRollback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeStepUpProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    if (!TestNotNull(TEXT("Ground box"),Fixture.Box({0,0,-10},{500,500,10}))
        || !TestNotNull(TEXT("Step with native unwalkable top"),Fixture.Box({135,0,10},{65,100,10},false))) { return false; }
    auto* Move=Prepare(*this,Fixture.Body(FVector::ZeroVector));
    if (!Move) { return false; }
    Move->TraceWalking({600,0,0},.25f);
    const auto* Rejected=Move->Trace.FindByPredicate([](const auto& Row)
    { return Row.Kind==TEXT("StepUp") && !Row.Result; });
    int32 TrialMoves=0;
    for (const auto& Row : Move->Trace)
    { TrialMoves+=Row.Kind==TEXT("Move") && Row.DiscardedStepUp && FVector::DistSquared(Row.From,Row.To)>.01 ? 1 : 0; }
    bool Passed=TestTrue(TEXT("Rejected native StepUp performed nonempty trial movement"),Rejected && TrialMoves>=2);
    Passed&=TestTrue(TEXT("Native deferred rollback restores the exact step-up starting transform"),
        Rejected && Rejected->From.Equals(Rejected->To,0.));
    Passed&=TestTrue(TEXT("Rolled-back trials do not become a successful step"),
        Move->GetActorFeetLocation().X<40 && Move->CurrentFloor.IsWalkableFloor());
    Passed&=TestTrue(TEXT("Production records discard the successful trial sweeps after native StepUp rejection"),
        Move->Captured && Move->Captured->RevertedTrials>0
        && !Move->Captured->Records.ContainsByPredicate([&](const auto& Row)
        { return Row.ToFootCm.X>Move->GetActorFeetLocation().X+.001 || Row.ToFootCm.Z>3; }));
    return SaveTrace(*this,TEXT("step_up_rollback"),*Move,Passed) && Passed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeTerrainTraversal, "Lockdown.Rules.DemoMotionProbe.TerrainTraversal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeTerrainTraversal::RunTest(const FString& Parameters)
{
    const auto* Defaults=GetDefault<ALDCharacter>()->GetCharacterMovement();
    TestTrue(TEXT("Production movement prevents walking/crouching off ledges, with no jump capability"),
        !Defaults->bCanWalkOffLedges && !Defaults->bCanWalkOffLedgesWhenCrouching && !Defaults->NavAgentProps.bCanJump);
    TestEqual(TEXT("Production walkable slope limit is 50 degrees"),Defaults->GetWalkableFloorAngle(),50.f);
    for (double Angle : {49.,51.})
    {
        FHitResult Slope;
        Slope.bBlockingHit=true;
        const double Radians=FMath::DegreesToRadians(Angle);
        Slope.ImpactNormal=Slope.Normal=FVector(-FMath::Sin(Radians),0,FMath::Cos(Radians));
        TestEqual(TEXT("Native floor contact classification uses the production slope limit"),Defaults->IsWalkable(Slope),Angle<50.);
    }
    auto Configure=[Defaults](ULDNativeMotionProbeMovement& Move)
    {
        Move.MaxStepHeight=Defaults->MaxStepHeight;
        Move.bCanWalkOffLedges=Defaults->bCanWalkOffLedges;
        Move.SetWalkableFloorAngle(Defaults->GetWalkableFloorAngle());
        Move.MaxSimulationTimeStep=Defaults->MaxSimulationTimeStep;
    };
    for (double Height : {20., 70.})
    {
        FNativeWorld Fixture;
        if (!TestNotNull(TEXT("Physics world"),Fixture.World)
            || !TestNotNull(TEXT("Lower floor"),Fixture.Box({0,0,-20},{1000,500,20}))
            || !TestNotNull(TEXT("Steppable collision face"),Fixture.Box({200,0,Height*.5},{200,300,Height*.5}))) { return false; }
        auto* Move=Prepare(*this,Fixture.Body({-180,0,0}));
        if (!Move) { return false; }
        Configure(*Move);
        for (int32 Tick=0; Tick<60; ++Tick)
        {
            Move->TraceWalking({300,0,Move->Velocity.Z},1.f/60);
            if (!TestTrue(TEXT("Every native step has a valid motion record"),Move->CaptureError.IsEmpty())) { return false; }
        }
        const FVector Foot=Move->GetActorFeetLocation();
        if (Height<Defaults->MaxStepHeight)
        { TestTrue(TEXT("A 20 cm bump is crossed and supports the body"),Foot.X>80 && Foot.Z>Height && Move->IsMovingOnGround()); }
        else
        { TestTrue(TEXT("A 70 cm face cannot be climbed"),Foot.X<0 && Foot.Z<5 && Move->IsMovingOnGround()); }
    }
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Drop world"),Fixture.World)
        || !TestNotNull(TEXT("Landing floor"),Fixture.Box({500,0,-20},{1000,500,20}))
        || !TestNotNull(TEXT("High platform"),Fixture.Box({-200,0,250},{200,300,250}))) { return false; }
    auto* Body=Fixture.Body({-180,0,500});
    auto* Move=Prepare(*this,Body);
    if (!Move) { return false; }
    Configure(*Move);
    TestFalse(TEXT("The same XY on a lower floor is not already reached"),LDPathSteering::AtGoal(*Body,{-180,0,0},40));
    for (int32 Tick=0; Tick<120; ++Tick)
    {
        Move->TraceWalking({300,0,Move->Velocity.Z},1.f/60);
        if (!TestTrue(TEXT("Blocked edge preserves native motion evidence"),Move->CaptureError.IsEmpty())) { return false; }
        TestTrue(TEXT("Production walking stays supported on the 5 m platform"),Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor()
            && Move->CurrentFloor.HitResult.ImpactPoint.Z>499);
    }
    AddInfo(FString::Printf(TEXT("Ledge support: feet %s, contact %s, walking %d"),*Move->GetActorFeetLocation().ToString(),
        *Move->CurrentFloor.HitResult.ImpactPoint.ToString(),Move->IsMovingOnGround()));
    TestTrue(TEXT("Production walking cannot cross the platform edge"),Move->GetActorFeetLocation().X<40);
    // Falling still exists for externally induced loss of support. Opt this fixture into ledge drops
    // to retain the native falling/substep regression without changing the production walking policy.
    Move->bCanWalkOffLedges=true;
    bool Fell=false, Landed=false;
    for (int32 Tick=0; Tick<180; ++Tick)
    {
        Move->TraceWalking({300,0,Move->Velocity.Z},1.f/60);
        if (!TestTrue(TEXT("Drop and landing preserve native motion evidence"),Move->CaptureError.IsEmpty())) { return false; }
        Fell|=Move->IsFalling();
        Landed|=Fell && Move->IsMovingOnGround() && Move->GetActorFeetLocation().Z<5;
    }
    TestTrue(TEXT("Walk off a 5 m edge, fall natively, then land"),Fell && Landed && Move->GetActorFeetLocation().X>200);
    for (double Height : {36., 75., 300.})
    {
        FNativeWorld Edge;
        Edge.Box({500,0,-20},{1500,500,20});
        Edge.Box({-200,0,Height*.5},{200,300,Height*.5});
        auto* EdgeMove=Prepare(*this,Edge.Body({-90,0,Height}));
        if (!EdgeMove) { return false; }
        Configure(*EdgeMove);
        EdgeMove->bCanWalkOffLedges=true; // Explicit falling regression fixture, not production walking.
        for (int32 Frame=0; Frame<12; ++Frame)
        {
            // A longer frame exercises native refunded walking time and nested landing/walking in one capture.
            EdgeMove->TraceWalking({600,0,EdgeMove->Velocity.Z},.2f);
            if (!TestTrue(FString::Printf(TEXT("Ledge %.0f frame %d preserves native time: "),Height,Frame)+EdgeMove->CaptureError,
                EdgeMove->CaptureError.IsEmpty())) { return false; }
        }
        TestTrue(TEXT("The native body lands and continues walking after a refunded fall"),
            EdgeMove->IsMovingOnGround() && EdgeMove->GetActorFeetLocation().X>400);
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeLedgeProbe, "Lockdown.Rules.DemoMotionProbe.LedgeRevert",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeLedgeProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    if (!TestNotNull(TEXT("Finite narrow ground"),Fixture.Box({-100,0,-10},{100,45,10}))) { return false; }
    auto* Move=Prepare(*this,Fixture.Body({-100,0,0}));
    if (!Move) { return false; }
    Move->TraceWalking({600,0,0},.25f);
    const auto* Whole=Move->Trace.FindByPredicate([](const auto& Row) { return Row.Kind==TEXT("PerformMovement"); });
    const auto* Fall=Move->Trace.FindByPredicate([](const auto& Row) { return Row.Kind==TEXT("CheckFall") && !Row.Result; });
    const auto* Ledge=Move->Trace.FindByPredicate([](const auto& Row) { return Row.Kind==TEXT("GetLedgeMove") && !Row.Result; });
    bool SawTrial=false;
    bool SawReverseHook=false;
    for (const auto& Row : Move->Trace)
    {
        if (Row.Kind!=TEXT("Move")) { continue; }
        SawTrial|=Row.To.X>Row.From.X+10;
        SawReverseHook|=Row.To.X<Row.From.X-10;
    }
    bool Passed=TestTrue(TEXT("Native ground-loss checks explicitly reject walking off the ledge"),Fall && Ledge);
    Passed&=TestTrue(TEXT("The real walking trial is reverted to its original pose"),
        SawTrial && Whole && Whole->From.Equals(Whole->To,.001));
    Passed&=TestFalse(TEXT("CMC MoveUpdatedComponentImpl alone does not observe nonvirtual RevertMove"),SawReverseHook);
    Passed&=TestTrue(TEXT("Reverted support returns to the native old floor"),Move->CurrentFloor.IsWalkableFloor());
    Passed&=TestTrue(TEXT("Production rollback witness removes the forward trial instead of inventing a return segment"),
        Move->Captured && Move->Captured->RevertedTrials>0
        && Move->Captured->StartFootCm.Equals(Move->Captured->EndFootCm,.001)
        && Move->Captured->Records.IsEmpty());
    return SaveTrace(*this,TEXT("ledge_revert"),*Move,Passed) && Passed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeLedgeRetryProbe, "Lockdown.Rules.DemoMotionProbe.LedgeRetryEndsWalking",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeLedgeRetryProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    if (!TestNotNull(TEXT("Finite narrow ground"),Fixture.Box({-100,0,-10},{100,45,10}))) { return false; }
    auto* Move=Prepare(*this,Fixture.Body({-100,0,0}));
    if (!Move) { return false; }
    // Walk to the edge first: CMC only reads a ledge normal from a capsule already perched on it.
    for (int32 Tick=0; Tick<60; ++Tick)
    {
        Move->TraceWalking({300,0,0},1.f/60);
        if (!TestTrue(TEXT("The approach preserves native motion evidence: ")+Move->CaptureError,Move->CaptureError.IsEmpty())) { return false; }
    }
    // An almost perpendicular push: CMC slides the delta along the ledge, leaving a move that is not zero
    // but nearly zero. It reverts the trial, asks for a retry, then ends walking without another floor move.
    Move->TraceWalking({300,.001,0},1.f/60);
    const int32 Retry=Move->Trace.IndexOfByPredicate([](const auto& Row) { return Row.Kind==TEXT("GetLedgeMove") && Row.Result; });
    bool MovedAfterRetry=false;
    for (int32 Index=FMath::Max(Retry,0)+1; Index<Move->Trace.Num(); ++Index) { MovedAfterRetry|=Move->Trace[Index].Kind==TEXT("Move"); }
    bool Passed=TestTrue(TEXT("CMC asks for a ledge retry and never performs it"),Retry!=INDEX_NONE && !MovedAfterRetry);
    Passed&=TestTrue(TEXT("The unconsumed retry is not an authority fault: ")+Move->CaptureError,Move->CaptureError.IsEmpty());
    Passed&=TestTrue(TEXT("The body stays on its walkable floor"),Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor());
    Passed&=TestTrue(TEXT("The reverted trial leaves no record and the batch ends at the native foot"),
        Move->Captured && Move->Captured->RevertedTrials>0
        && Move->Captured->EndFootCm.Equals(Move->GetActorFeetLocation(),.001)
        && !Move->Captured->Records.ContainsByPredicate([&](const auto& Record)
            { return Record.ToFootCm.X>Move->Captured->EndFootCm.X+.001; }));
    return SaveTrace(*this,TEXT("ledge_retry_ends_walking"),*Move,Passed) && Passed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeLedgeRetryFloorAdjustProbe, "Lockdown.Rules.DemoMotionProbe.LedgeRetryThenFloorAdjust",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeLedgeRetryFloorAdjustProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    if (!TestNotNull(TEXT("Finite narrow ground"),Fixture.Box({-100,0,-10},{100,45,10}))) { return false; }
    auto* Body=Fixture.Body({-100,0,0});
    auto* Move=Prepare(*this,Body);
    if (!Move) { return false; }
    for (int32 Tick=0; Tick<60; ++Tick)
    {
        Move->TraceWalking({300,0,0},1.f/60);
        if (!TestTrue(TEXT("The approach preserves native motion evidence: ")+Move->CaptureError,Move->CaptureError.IsEmpty())) { return false; }
    }
    // The body hovers a few centimetres over its floor (beyond CMC's floor band). The nearly perpendicular push reverts the
    // walking trial and asks for a ledge retry; with no retry move left, CMC still pulls the body down to its floor before
    // the walk returns. That adjustment starts on the walk bookmark while the revert is pending.
    Body->SetActorLocation(Body->GetActorLocation()+FVector(0,0,4),false,nullptr,ETeleportType::TeleportPhysics);
    const FVector Hover=Move->GetActorFeetLocation();
    Move->TraceWalking({300,.001,0},1.f/60);
    const int32 Retry=Move->Trace.IndexOfByPredicate([](const auto& Row) { return Row.Kind==TEXT("GetLedgeMove") && Row.Result; });
    bool MovedAfterRetry=false;
    for (int32 Index=FMath::Max(Retry,0)+1; Index<Move->Trace.Num(); ++Index)
    { MovedAfterRetry|=Move->Trace[Index].Kind==TEXT("Move") && !Move->Trace[Index].From.Equals(Move->Trace[Index].To,.001); }
    bool Passed=TestTrue(TEXT("CMC asks for a ledge retry, then adjusts the floor height"),Retry!=INDEX_NONE && MovedAfterRetry);
    Passed&=TestTrue(TEXT("The floor adjustment after a pending revert is not an authority fault: ")+Move->CaptureError,
        Move->CaptureError.IsEmpty());
    Passed&=TestTrue(TEXT("The reverted trial leaves no forward record, the body settles down and the batch ends at the native foot"),
        Move->Captured && Move->Captured->RevertedTrials>0 && Move->GetActorFeetLocation().Z<Hover.Z-1
        && Move->Captured->EndFootCm.Equals(Move->GetActorFeetLocation(),.001)
        && !Move->Captured->Records.ContainsByPredicate([&](const auto& Record) { return Record.ToFootCm.X>Hover.X+.001; }));
    return SaveTrace(*this,TEXT("ledge_retry_then_floor_adjust"),*Move,Passed) && Passed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeLedgeRetryVanishedFloorProbe, "Lockdown.Rules.DemoMotionProbe.LedgeRetryAfterFloorDestroyed",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeLedgeRetryVanishedFloorProbe::RunTest(const FString& Parameters)
{
    // 2026-12-19 playtest fault: a knocked-out bag's blocker is destroyed by combat while a body stands on it. The next walk
    // finds no floor ahead and a lower floor to its side, so CMC reverts the trial for a ledge retry; with its old base gone,
    // RevertMove cannot put the old floor back. The body stands on its bookmark with a support the rollback cannot restore.
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    UBoxComponent* Side=Fixture.Box({0,-300,-70},{500,255,50});
    UBoxComponent* Blocker=Fixture.Box({0,0,-50},{200,40,50},true,true);
    if (!TestNotNull(TEXT("Lower side ground"),Side) || !TestNotNull(TEXT("Movable blocker floor"),Blocker)) { return false; }
    auto* Move=Prepare(*this,Fixture.Body({0,0,0}));
    if (!Move) { return false; }
    if (!TestTrue(TEXT("The body stands on the blocker"),Move->CurrentFloor.HitResult.GetComponent()==Blocker)) { return false; }
    Blocker->GetOwner()->Destroy();
    Move->TraceWalking({1200,0,0},.05f);
    const int32 Retry=Move->Trace.IndexOfByPredicate([](const auto& Row) { return Row.Kind==TEXT("GetLedgeMove") && Row.Result; });
    bool Passed=TestTrue(TEXT("CMC asks for a ledge retry off the destroyed floor"),Retry!=INDEX_NONE);
    Passed&=TestTrue(TEXT("A rollback onto a destroyed floor is not an authority fault: ")+Move->CaptureError,Move->CaptureError.IsEmpty());
    Passed&=TestTrue(TEXT("The reverted trial records the lost support and never ends on the destroyed floor"),
        Move->Captured && Move->Captured->RevertedTrials>0
        && Move->Captured->Records.ContainsByPredicate([](const auto& Record)
            { return Record.Kind==ELDNativeMotionRecordKind::Support && !Record.Support.Grounded; })
        && (!Move->Captured->FinalSupport.Grounded || Move->Captured->FinalSupport.Floor.Get()==Side)
        && Move->Captured->EndFootCm.Equals(Move->GetActorFeetLocation(),.001));
    return SaveTrace(*this,TEXT("ledge_retry_after_floor_destroyed"),*Move,Passed) && Passed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeFallingImpactProbe, "Lockdown.Rules.DemoMotionProbe.FallingImpactAirControl",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeFallingImpactProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    if (!TestNotNull(TEXT("Unwalkable wall"),Fixture.Box({100,0,0},{10,2000,2000},false))) { return false; }
    auto* Body=Fixture.Body({0,0,0});
    if (!TestNotNull(TEXT("Native transient character"),Body)) { return false; }
    auto* Move=CastChecked<ULDNativeMotionProbeMovement>(Body->GetCharacterMovement());
    // An airborne body steering with input reaches the wall mid-step. CMC then recomputes the fall velocity
    // without air control to deflect the slide; that second NewFallVelocity opens no new time slice.
    Move->TraceFalling({600,300,0},{0,1000,0},.25f);
    int32 Moves=0;
    for (const auto& Row : Move->Trace) { Moves+=Row.Kind==TEXT("Move") && !Row.From.Equals(Row.To,.001); }
    bool Passed=TestTrue(TEXT("The body reaches the wall and slides along it in the same step"),
        Moves>=2 && Move->IsFalling() && Move->GetActorFeetLocation().Y>40);
    Passed&=TestTrue(TEXT("The impact's air-control probe is not an authority fault: ")+Move->CaptureError,Move->CaptureError.IsEmpty());
    Passed&=TestTrue(TEXT("Every record stays inside the issued step and the batch ends at the native foot"),
        Move->Captured && Move->Captured->EndFootCm.Equals(Move->GetActorFeetLocation(),.001)
        && !Move->Captured->Records.ContainsByPredicate([](const auto& Record)
            { return Record.EndServerSeconds>.25+.000001 || Record.EndServerSeconds<Record.StartServerSeconds; }));
    return SaveTrace(*this,TEXT("falling_impact_air_control"),*Move,Passed) && Passed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeFallingApexProbe, "Lockdown.Rules.DemoMotionProbe.FallingApexNoRefund",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeFallingApexProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    auto* Body=Fixture.Body({0,0,0});
    if (!TestNotNull(TEXT("Native transient character"),Body)) { return false; }
    auto* Move=CastChecked<ULDNativeMotionProbeMovement>(Body->GetCharacterMovement());
    // A body deflected upward while airborne passes its apex inside a falling substep. CMC's apex substep would refund
    // part of a slice the fall velocity already opened; Demo bodies never jump, so that split is off.
    bool Passed=TestEqual(TEXT("Demo bodies do not split falling slices at an apex"),Move->MaxJumpApexAttemptsPerSimulation,0);
    const double Rise=FMath::Abs(Move->GetGravityZ())*.12;
    Move->TraceFalling({300,0,Rise},FVector::ZeroVector,.25f);
    Passed&=TestTrue(TEXT("Crossing the apex mid-step is not an authority fault: ")+Move->CaptureError,Move->CaptureError.IsEmpty());
    Passed&=TestTrue(TEXT("The body rose and turned down within the step"),Move->IsFalling() && Move->Velocity.Z<0);
    Passed&=TestTrue(TEXT("Every record stays inside the issued step and the batch ends at the native foot"),
        Move->Captured && Move->Captured->EndFootCm.Equals(Move->GetActorFeetLocation(),.001)
        && !Move->Captured->Records.ContainsByPredicate([](const auto& Record)
            { return Record.EndServerSeconds>.25+.000001 || Record.EndServerSeconds<Record.StartServerSeconds; }));
    return SaveTrace(*this,TEXT("falling_apex_no_refund"),*Move,Passed) && Passed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativePinnedDepenetrationProbe, "Lockdown.Rules.DemoMotionProbe.PinnedDepenetration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativePinnedDepenetrationProbe::RunTest(const FString& Parameters)
{
    // A body pressed into a blocking capsule (an AI pinned against a camp monster) resolves penetration every step.
    IConsoleVariable* TraceFeet=IConsoleManager::Get().FindConsoleVariable(TEXT("ld.Motion.TraceRecordedFoot"));
    if (TraceFeet) { TraceFeet->Set(1); }
    ON_SCOPE_EXIT { if (TraceFeet) { TraceFeet->Set(0); } };
    struct FCase { const TCHAR* Name; double Overlap; double Press; double Walk; };
    for (const FCase& Case : {FCase{TEXT("static"),20.,0.,300.},FCase{TEXT("pressed"),5.,3.,300.},FCase{TEXT("pressed_still"),5.,3.,0.}})
    {
        FNativeWorld Fixture;
        if (!TestNotNull(TEXT("Physics world"),Fixture.World) || !TestNotNull(TEXT("Floor"),Fixture.Box({0,0,-20},{2000,2000,20})))
        { return false; }
        auto* Walker=Fixture.Body({0,0,0});
        auto* Blocker=Fixture.Body({80.-Case.Overlap,0,0});
        auto* Move=Prepare(*this,Walker);
        if (!Move || !TestNotNull(TEXT("Blocking capsule"),Blocker)) { return false; }
        Walker->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
        Blocker->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
        for (int32 Frame=0; Frame<90; ++Frame)
        {
            if (Case.Press>0)
            { Blocker->SetActorLocation(Blocker->GetActorLocation()-FVector(Case.Press,0,0),false,nullptr,ETeleportType::TeleportPhysics); }
            Move->TraceWalking({Case.Walk,0,Move->Velocity.Z},1.f/60);
            if (!TestTrue(FString::Printf(TEXT("%s frame %d keeps every native move witnessed: "),Case.Name,Frame)+Move->CaptureError,
                Move->CaptureError.IsEmpty())) { break; }
        }
        AddInfo(FString::Printf(TEXT("%s: walker %s blocker %s"),Case.Name,*Walker->GetActorLocation().ToString(),*Blocker->GetActorLocation().ToString()));
    }
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeSupportProbe, "Lockdown.Rules.DemoMotionProbe.SupportTransitions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeSupportProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    if (!TestNotNull(TEXT("Ground with an actual edge"),Fixture.Box({-100,0,-10},{100,45,10}))) { return false; }
    auto* Move=Prepare(*this,Fixture.Body({-100,0,0}));
    if (!Move) { return false; }
    Move->bCanWalkOffLedges=true;
    Move->TraceWalking({600,0,0},.25f);
    bool Passed=TestTrue(TEXT("Native walking off the edge confirms loss of support"),
        Move->IsFalling() && !Move->CurrentFloor.IsWalkableFloor());
    Passed&=TestTrue(TEXT("Native floor or mode update exposes the support transition"),
        Move->Trace.ContainsByPredicate([](const auto& Row) { return Row.GroundedBefore && !Row.GroundedAfter; }));
    Passed&=TestTrue(TEXT("Production record preserves confirmed support loss"),
        Move->Captured && Move->Captured->Records.ContainsByPredicate([](const auto& Row)
        { return Row.Kind==ELDNativeMotionRecordKind::Support && !Row.Support.Grounded; }));
    Passed&=SaveTrace(*this,TEXT("support_lost"),*Move,Passed);
    const FVector Before=Move->GetActorFeetLocation();
    if (!TestNotNull(TEXT("New ground below the falling body"),Fixture.Box({100,0,-10},{100,120,10}))) { return false; }
    Move->TraceWalking(FVector::ZeroVector,.2f);
    Passed&=TestTrue(TEXT("Real landing restores walkable native support"),
        Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor());
    Passed&=TestTrue(TEXT("A support transition does not require an XY position change"),
        FVector::DistSquared2D(Before,Move->GetActorFeetLocation())<.000001);
    Passed&=TestTrue(TEXT("Landing has a native support/mode witness"),
        Move->Trace.ContainsByPredicate([](const auto& Row) { return !Row.GroundedBefore && Row.GroundedAfter; }));
    Passed&=TestTrue(TEXT("Production record preserves support restoration with no XY movement"),
        Move->Captured && Move->Captured->Records.ContainsByPredicate([](const auto& Row)
        { return Row.Kind==ELDNativeMotionRecordKind::Support && Row.Support.Grounded; }));
    return SaveTrace(*this,TEXT("support_regained"),*Move,Passed) && Passed;
}

// D19: the dash is native root motion, so blocking geometry stops it at the farthest legal capsule position instead of
// passing through or teleporting; an immediately blocked heading is refused before anything is paid.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeDashProbe, "Lockdown.Rules.DemoMotionProbe.DashStopsAtWall",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeDashProbe::RunTest(const FString& Parameters)
{
    // Probe geometry only, not product values: the dash parameters come from the approved content in Combat.
    constexpr double DistanceCm=300, DurationSeconds=.2, WallFaceX=140, CapsuleRadius=40;
    constexpr float StepSeconds=.05f;
    constexpr int32 Steps=6;
    FString Error;
    {
        FNativeWorld Open;
        if (!TestNotNull(TEXT("Native physics world"),Open.World)
            || !TestNotNull(TEXT("Open ground"),Open.Box({0,0,-10},{800,800,10}))) { return false; }
        auto* Move=Prepare(*this,Open.Body(FVector::ZeroVector));
        if (!Move) { return false; }
        const FVector Start=Move->GetActorFeetLocation();
        TestTrue(TEXT("Open ground lets the dash start"),Move->CanStartDash(FVector(1,0,0),20));
        TestTrue(TEXT("Production dash root motion integrates: ")+Error,
            Move->TraceDash(FVector(1,0,0),DistanceCm,DurationSeconds,StepSeconds,Steps,Error));
        const FVector End=Move->GetActorFeetLocation();
        TestTrue(FString::Printf(TEXT("An unblocked dash covers its distance on the ground (moved %.1fcm)"),End.X-Start.X),
            FMath::IsNearlyEqual(End.X-Start.X,DistanceCm,15.) && FMath::Abs(End.Y-Start.Y)<1. && Move->IsMovingOnGround());
        TestTrue(TEXT("The dash ends with zero velocity"),Move->Velocity.Size2D()<1.);

        // Voluntary dash EaseOutCubic: early half (0..0.09s) covers >80% of 450cm and exceeds late half (0.09..0.18s), landing at exact target.
        const FVector CurveStart=Move->GetActorFeetLocation();
        TestTrue(TEXT("EaseOutCubic 450cm/0.18s first half starts: ")+Error,
            Move->TraceDash(FVector(1,0,0),450.,.18,.03f,3,Error));
        const FVector Mid=Move->GetActorFeetLocation();
        for (int32 Step=0; Step<3; ++Step) { Move->PerformMovement(.03f); }
        const FVector CurveEnd=Move->GetActorFeetLocation();
        const double FirstHalf=Mid.X-CurveStart.X;
        const double SecondHalf=CurveEnd.X-Mid.X;
        TestTrue(FString::Printf(TEXT("Voluntary dash EaseOutCubic bursts faster in early half (%.2f cm > %.2f cm)"),FirstHalf,SecondHalf),
            FirstHalf>SecondHalf && FirstHalf>350. && SecondHalf>20.);
        TestTrue(FString::Printf(TEXT("Voluntary dash EaseOutCubic lands at exact 450cm target (%.2f cm)"),CurveEnd.X-CurveStart.X),
            FMath::IsNearlyEqual(CurveEnd.X-CurveStart.X,450.,1.5));
    }
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)
        || !TestNotNull(TEXT("Ground box"),Fixture.Box({0,0,-10},{800,800,10}))
        || !TestNotNull(TEXT("Blocking wall"),Fixture.Box({WallFaceX+10,0,200},{10,400,200}))) { return false; }
    auto* Move=Prepare(*this,Fixture.Body(FVector::ZeroVector));
    if (!Move) { return false; }
    TestTrue(TEXT("Production dash root motion integrates into the wall: ")+Error,
        Move->TraceDash(FVector(1,0,0),DistanceCm,DurationSeconds,StepSeconds,Steps,Error));
    const FVector Stopped=Move->GetActorFeetLocation();
    TestTrue(FString::Printf(TEXT("A blocked dash stops at the farthest legal position before the wall (x=%.1f)"),Stopped.X),
        Stopped.X<=WallFaceX-CapsuleRadius+.5 && Stopped.X>=WallFaceX-CapsuleRadius-5. && FMath::Abs(Stopped.Y)<1.);
    TestTrue(TEXT("The stopped dash keeps walkable support and no velocity"),
        Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor() && Move->Velocity.Size2D()<1.);
    TestFalse(TEXT("A heading straight into touching geometry is refused before release"),Move->CanStartDash(FVector(1,0,0),20));
    TestTrue(TEXT("Turning away from the wall the dash may start"),Move->CanStartDash(FVector(-1,0,0),20));
    // D 丝滑档: only a dead end refuses a nearly head-on dash; one 5 or 20 degrees off slides along the open wall.
    TestTrue(TEXT("5 degrees off head-on, the dash slides along the open wall"),
        Move->CanStartDash(FVector(1,0,0).RotateAngleAxis(5.,FVector::UpVector),20));
    TestTrue(TEXT("20 degrees off head-on, the dash slides along the wall"),
        Move->CanStartDash(FVector(1,0,0).RotateAngleAxis(20.,FVector::UpVector),20));
    // A side wall 5 cm beside the capsule closes the +Y slide: a dead corner.
    if (!TestNotNull(TEXT("Side wall"),Fixture.Box({WallFaceX-60.,CapsuleRadius+15.,200.},{60.,10.,200.}))) { return false; }
    TestFalse(TEXT("Nearly head-on into a dead corner (no slide room that way) is refused"),
        Move->CanStartDash(FVector(1,0,0).RotateAngleAxis(5.,FVector::UpVector),20));
    TestTrue(TEXT("The same angle toward the open side still slides"),
        Move->CanStartDash(FVector(1,0,0).RotateAngleAxis(-5.,FVector::UpVector),20));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPlayerWallContactProbe, "Lockdown.Rules.DemoMotionProbe.PlayerWallContacts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPlayerWallContactProbe::RunTest(const FString& Parameters)
{
    // The production character enters play only in a registered Demo match. Its capsule and movement are usable before play.
    FNativeWorld Fixture(false);
    if (!TestNotNull(TEXT("Physics world"),Fixture.World)) { return false; }
    UBoxComponent* Floor=Fixture.Box({0,0,-10},{800,800,10});
    UBoxComponent* Wall=Fixture.Box({150,0,175},{10,320,175});
    auto* GameMode=Fixture.World->SpawnActor<ALDGameMode>();
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ALDCharacter* Player=Fixture.World->SpawnActor<ALDCharacter>(FVector(0,0,120),FRotator::ZeroRotator,Spawn);
    if (!Floor || !Wall || !GameMode || !TestNotNull(TEXT("Production player capsule"),Player)) { return false; }
    auto* Move=CastChecked<ULDCharacterMovementComponent>(Player->GetCharacterMovement());
    const FLDCombatBodyRef Body{{ELDVictimKind::Contender,FGuid::NewGuid(),1},FGuid::NewGuid()};
    const FCollisionShape Shape=Player->GetCapsuleComponent()->GetCollisionShape();
    const FVector Start(0.,0.,Shape.GetCapsuleHalfHeight()+3.);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDPlayerWallContactProbe),false,Player);
    const auto Sweep=[&](const FVector& Delta, FHitResult& Hit)
    {
        return Fixture.World->SweepSingleByChannel(Hit,Start,Start+Delta,FQuat::Identity,ECC_Visibility,Shape,Query);
    };
    const FVector Straight(280.,0.,0.), Diagonal(280.,130.,0.), Down(0.,0.,-20.);
    FHitResult HeadOn, Oblique, Ground;
    if (!TestTrue(TEXT("Real capsule sweeps hit the wall head-on, diagonally, and the floor vertically"),
        Sweep(Straight,HeadOn) && HeadOn.GetComponent()==Wall && Sweep(Diagonal,Oblique) && Oblique.GetComponent()==Wall
        && Sweep(Down,Ground) && Ground.GetComponent()==Floor)) { return false; }
    TGuardValue<bool> Authority(Move->bAuthorityMovementRunning,true);
    TGuardValue<FLDCombatBodyRef> Binding(Move->NativeBody,Body);
    const auto Process=[&](const FVector& Centre,const FHitResult* Hit,const FVector& Delta)
    {
        Player->SetActorLocation(Centre,false,nullptr,ETeleportType::TeleportPhysics);
        Move->StepWallHits.Reset();
        if (Hit) { Move->HandleImpact(*Hit,.016f,Delta); }
        Move->PublishWallContacts(*GameMode,Body,*Player);
    };
    Process(Start,&Ground,Down);
    TestTrue(TEXT("Walkable ground creates no wall contact"),Move->StepWallHits.IsEmpty() && Move->TouchingWalls.IsEmpty());
    Process(HeadOn.Location,&HeadOn,Straight);
    if (!TestEqual(TEXT("A head-on impact begins one wall contact"),Move->TouchingWalls.Num(),1)) { return false; }
    const FVector FirstPoint=Move->TouchingWalls[0].ImpactPoint;
    TestTrue(TEXT("The effect contact lies on the front wall surface"),FMath::IsNearlyEqual(FirstPoint.X,140.,1.));
    for (int32 Frame=0;Frame<6;++Frame) { Process(HeadOn.Location,&HeadOn,Straight); }
    Process(Oblique.Location,&Oblique,Diagonal);
    TestTrue(TEXT("Pressing and sliding along the same face retain only the original contact"),
        Move->TouchingWalls.Num()==1 && FVector(Move->TouchingWalls[0].ImpactPoint).Equals(FirstPoint,.1));
    Process(Start,nullptr,FVector::ZeroVector);
    TestTrue(TEXT("Moving away releases the previous wall"),Move->TouchingWalls.IsEmpty());
    Process(Oblique.Location,&Oblique,Diagonal);
    TestTrue(TEXT("Hitting again begins a new contact at the actual diagonal strike point"),
        Move->TouchingWalls.Num()==1 && FVector(Move->TouchingWalls[0].ImpactPoint).Equals(Oblique.ImpactPoint,.1)
        && FVector::Dist2D(Oblique.ImpactPoint,FirstPoint)>10.);
    // A push can stop a sampling step before physical contact and must stay latched while stationary.
    Process(Start,nullptr,FVector::ZeroVector);
    const FVector Clamped=HeadOn.Location+HeadOn.ImpactNormal*8.;
    Player->SetActorLocation(Clamped,false,nullptr,ETeleportType::TeleportPhysics);
    Move->PlannedWallHit=HeadOn;
    Move->PlannedWallFoot=Move->GetActorFeetLocation();
    Process(Clamped,nullptr,FVector::ZeroVector);
    TestEqual(TEXT("The planned push emits at the accepted stop"),Move->TouchingWalls.Num(),1);
    Process(Clamped,nullptr,FVector::ZeroVector);
    TestEqual(TEXT("Standing at that stop preserves the contact"),Move->TouchingWalls.Num(),1);
    Process(Start,nullptr,FVector::ZeroVector);
    TestTrue(TEXT("Leaving the short landing releases its wall contact"),Move->TouchingWalls.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeUnrecordedMoveProbe, "Lockdown.Rules.DemoMotionProbe.UnrecordedMoveRejected",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeUnrecordedMoveProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)
        || !TestNotNull(TEXT("Ground box"),Fixture.Box({0,0,-10},{500,500,10}))) { return false; }
    auto* Move=Prepare(*this,Fixture.Body(FVector::ZeroVector));
    if (!Move) { return false; }
    Move->TraceUnrecordedMove();
    TestFalse(TEXT("An unobserved position write cannot produce a completed motion batch"),Move->Captured.IsValid());
    TestTrue(TEXT("A missing native segment fails explicitly instead of filling a chord"),
        Move->CaptureError.Contains(TEXT("unrecorded"),ESearchCase::IgnoreCase)
        || Move->CaptureError.Contains(TEXT("final pose"),ESearchCase::IgnoreCase));
    return true;
}
// A combat leap holds the body in MOVE_Flying while the director places it on its arc; a body still steering (a bot's move
// order, a held direction) must not sweep there, since a flying move has no witnessed time-bearing scope.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeLeapFlyingProbe, "Lockdown.Rules.DemoMotionProbe.LeapFlyingHoldsStill",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeLeapFlyingProbe::RunTest(const FString& Parameters)
{
    FNativeWorld Fixture;
    if (!TestNotNull(TEXT("Native physics world"),Fixture.World)) { return false; }
    auto* Body=Fixture.Body({0,0,300});
    if (!TestNotNull(TEXT("Native transient character"),Body)) { return false; }
    auto* Move=CastChecked<ULDNativeMotionProbeMovement>(Body->GetCharacterMovement());
    const FVector Foot=Move->GetActorFeetLocation();
    Move->TraceFlying({400,0,0},{2000,0,0},.1f);
    bool Passed=TestTrue(TEXT("A steering flying body is not an authority fault: ")+Move->CaptureError,Move->CaptureError.IsEmpty());
    Passed&=TestTrue(TEXT("The step completes with no movement record and the body where the leap put it"),
        Move->Captured && Move->Captured->Records.IsEmpty() && Move->GetActorFeetLocation().Equals(Foot,.001)
        && Move->Captured->EndFootCm.Equals(Foot,.001));
    Passed&=TestTrue(TEXT("Flying keeps no velocity for the landing"),Move->Velocity.IsZero() && Move->IsFlying());
    return Passed;
}

// Every displacement on the saved Demo map: from each wall-side spot (a 300 cm grid of legal ground, eight headings, head-on
// and 30 degrees off) a dash (450 cm / 0.18 s) and a push (180 cm / 0.16 s) clamped by the production LandedDashDistance
// and integrated by the native movement over the map's own collision never leave the body where it cannot walk out.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeDemoMapDashProbe, "Lockdown.Rules.DemoMotionProbe.DashIntoDemoMap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeDemoMapDashProbe::RunTest(const FString& Parameters)
{
    FDemoMapWorld Map;
    if (!Map.Load(*this)) { return false; }
    auto* Registry=Map.Registry;
    const FBox2D Area=Map.Area;
    FNativeWorld& Game=*Map.Game;
    FString Error;
    UWorld* World=Game.World;
    auto* Body=Game.Body(FVector(Area.GetCenter(),5000.));
    if (!TestNotNull(TEXT("Probe body"),Body)) { return false; }
    auto* Move=CastChecked<ULDNativeMotionProbeMovement>(Body->GetCharacterMovement());
    Move->SetWalkableFloorAngle(GetDefault<ALDCharacter>()->GetCharacterMovement()->GetWalkableFloorAngle());
    const float Half=Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const float Radius=Body->GetCapsuleComponent()->GetScaledCapsuleRadius();
    const FCollisionShape Capsule=FCollisionShape::MakeCapsule(Radius,Half);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDMapDashProbe),false,Body);
    const auto Penetrating=[&](const FVector& Centre)
    { return World->OverlapBlockingTestByChannel(Centre,FQuat::Identity,ECC_Pawn,FCollisionShape::MakeCapsule(Radius-2.f,Half-2.f),Query); };
    const auto Place=[&](const FVector& Centre)
    {
        Move->StopDemoDash();
        Body->SetActorLocation(Centre,false,nullptr,ETeleportType::TeleportPhysics);
        return Move->PrepareGround();
    };
    int32 Points=0,Pushes=0,Stuck=0,Overlapping=0;
    for (double X=Area.Min.X; X<=Area.Max.X; X+=300.)
    {
        for (double Y=Area.Min.Y; Y<=Area.Max.Y; Y+=300.)
        {
            FVector Surface;
            FHitResult Rest;
            if (!Registry->ResolveWalkableGround(FVector2D(X,Y),Surface)
                || !World->SweepSingleByChannel(Rest,Surface+FVector(0,0,Half+250.),Surface+FVector(0,0,Half-30.),FQuat::Identity,
                    ECC_Pawn,Capsule,Query) || Rest.bStartPenetrating || Rest.ImpactNormal.Z<.64) { continue; }
            const FVector Start=Rest.Location+FVector(0,0,.5);
            if (Penetrating(Start) || !Place(Start)) { continue; }
            ++Points;
            for (int32 Dir=0; Dir<8; ++Dir)
            {
                const FVector Heading=FRotator(0,Dir*45.,0).Vector();
                FHitResult Wall;
                if (!World->SweepSingleByChannel(Wall,Start,Start+Heading*260.,FQuat::Identity,ECC_Pawn,Capsule,Query)
                    || Wall.ImpactNormal.Z>.6) { continue; }
                for (const double Skew : {0.,30.})
                {
                    for (const bool bPush : {false,true})
                    {
                        const FVector D=Heading.RotateAngleAxis(Skew,FVector::UpVector);
                        const double Cm=bPush?180.:450., Sec=bPush?.16:.18;
                        // A dash lands where the production plan puts it (a grazed corner turns it); a push keeps its line.
                        FVector Landing=FVector::ZeroVector;
                        if (bPush)
                        {
                            double Landed=0;
                            if (!ULDCharacterMovementComponent::LandedDashDistance(*Registry,Start-FVector(0,0,Half),D,Cm,Capsule,Landed,Error,true))
                            { return TestTrue(TEXT("Landing query: ")+Error,false); }
                            Landing=D*Landed;
                        }
                        else if (!ULDCharacterMovementComponent::PlanDashLanding(*Registry,Start-FVector(0,0,Half),D,Cm,Capsule,Landing,Error))
                        { return TestTrue(TEXT("Dash landing: ")+Error,false); }
                        const double Landed=Landing.Size2D();
                        if (Landed<1. || !Place(Start)) { continue; }
                        ++Pushes;
                        if (!Move->TraceDash(Landing.GetSafeNormal2D(),Landed,Sec*Landed/Cm,1.f/60.f,FMath::CeilToInt(Sec*60.)+2,Error))
                        { return TestTrue(TEXT("Dash root motion: ")+Error,false); }
                        const FVector End=Move->UpdatedComponent->GetComponentLocation();
                        Overlapping+=Penetrating(End)?1:0;
                        bool bOut=false;
                        for (int32 Walk=0; Walk<8 && !bOut; ++Walk)
                        {
                            if (!Place(End)) { continue; }
                            for (int32 Step=0; Step<3; ++Step) { Move->Velocity=FRotator(0,Walk*45.,0).Vector()*300.; Move->PerformMovement(.1f); }
                            bOut=FVector::Dist2D(Move->UpdatedComponent->GetComponentLocation(),End)>20.;
                        }
                        if (!bOut && ++Stuck<=10)
                        {
                            AddError(FString::Printf(TEXT("Stuck: from %s heading %.0f %s ended at %s by %s"),*Start.ToCompactString(),
                                Dir*45.+Skew,bPush?TEXT("push"):TEXT("dash"),*End.ToCompactString(),
                                Wall.GetComponent()?*Wall.GetComponent()->GetName():TEXT("-")));
                        }
                    }
                }
            }
        }
    }
    // A capsule resting more than 2 cm into a mesh: the triangle-mesh collision of trees and rocks allows it while walking
    // too (map collision, reported, not judged here).
    AddInfo(FString::Printf(TEXT("Demo map displacements: %d from %d wall-side points, %d stuck, %d resting over 2 cm into a mesh"),
        Pushes,Points,Stuck,Overlapping));
    return TestTrue(TEXT("Enough wall-side displacements were tried"),Pushes>5000) && TestEqual(TEXT("No displacement leaves the body stuck"),Stuck,0);
}
// Slope routes on the saved Demo map: for every scene ramp, routes planned from below it to above it and back down (each
// end straight ahead of the ramp or off to either side) and walked by the native movement with the production steering
// arrive without ever turning the body back toward a corner it has already passed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeDemoRampWalkProbe, "Lockdown.Rules.DemoMotionProbe.RampRouteWalk",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeDemoRampWalkProbe::RunTest(const FString& Parameters)
{
    FDemoMapWorld Map;
    if (!Map.Load(*this)) { return false; }
    FString Error;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FCollisionShape Capsule;
    if (!TestTrue(TEXT("Runtime content: ")+Error,LDDemoEntry::LoadRuntimeContent(Content,Error))
        || !TestTrue(TEXT("Approved capsule: ")+Error,ULDMapRegistry::ContentCapsule(*Content,Capsule,Error))) { return false; }
    const auto& SpeedValue=Content->Get().Parameters.MoveSpeedCmPerSec.Base;
    const double Speed=double(SpeedValue.Numerator)/double(SpeedValue.Denominator);
    // Slopes: sloped walkable ground on a 400 cm grid, one sample per 800 cm, each with its uphill direction.
    struct FSlope { FVector2D Point, Up; };
    TArray<FSlope> Ramps;
    for (double X=Map.Area.Min.X; X<=Map.Area.Max.X; X+=400.)
    {
        for (double Y=Map.Area.Min.Y; Y<=Map.Area.Max.Y; Y+=400.)
        {
            FVector Ground,Normal;
            if (!Map.Registry->ResolveWalkableGround(FVector2D(X,Y),Ground,&Normal) || Normal.Z>.99
                || Normal.Z<GetDefault<ALDCharacter>()->GetCharacterMovement()->GetWalkableFloorZ()) { continue; }
            const FVector2D Point(X,Y);
            if (Ramps.ContainsByPredicate([&](const FSlope& Other) { return FVector2D::Distance(Other.Point,Point)<800.; })) { continue; }
            Ramps.Add({Point,-FVector2D(Normal.X,Normal.Y).GetSafeNormal()});
        }
    }
    if (!TestTrue(TEXT("The Demo map has slopes"),!Ramps.IsEmpty())) { return false; }
    auto* Body=Map.Game->Body(FVector(Map.Area.GetCenter(),5000.));
    if (!TestNotNull(TEXT("Probe body"),Body)) { return false; }
    Body->GetCapsuleComponent()->SetCapsuleSize(Capsule.GetCapsuleRadius(),Capsule.GetCapsuleHalfHeight());
    auto* Move=CastChecked<ULDNativeMotionProbeMovement>(Body->GetCharacterMovement());
    const auto* Defaults=GetDefault<ALDCharacter>()->GetCharacterMovement();
    Move->MaxWalkSpeed=float(Speed);
    Move->MaxAcceleration=Defaults->MaxAcceleration;
    Move->BrakingDecelerationWalking=Defaults->BrakingDecelerationWalking;
    Move->GroundFriction=Defaults->GroundFriction;
    Move->MaxStepHeight=Defaults->MaxStepHeight;
    Move->bMaintainHorizontalGroundVelocity=Defaults->bMaintainHorizontalGroundVelocity;
    Move->MaxSimulationTimeStep=Defaults->MaxSimulationTimeStep;
    Move->bCanWalkOffLedges=false;
    Move->SetWalkableFloorAngle(Defaults->GetWalkableFloorAngle());
    const FName Surface(*Map.Registry->GetGeometry()->Surfaces[0].Id);
    const auto Legal=[&](const FVector2D& Point, FLDLegalGround& Out)
    {
        FVector Ground;
        ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
        FString Ignored;
        return Map.Registry->ResolveWalkableGround(Point,Ground)
            && Map.Registry->QueryGround(Map.Registry->Revision(),Ground,Capsule,Surface,Out,Failure,Ignored);
    };
    constexpr float Tick=1.f/60.f;
    int32 Routes=0,TurnedBack=0,Unarrived=0;
    for (const FSlope& Ramp : Ramps)
    {
        const FVector2D Up=Ramp.Up;
        const FVector2D Side(-Up.Y,Up.X);
        TArray<FVector2D> Below,Above;
        for (const double Offset : {0.,-300.,300.})
        {
            Below.Add(Ramp.Point-Up*450.+Side*Offset);
            Above.Add(Ramp.Point+Up*450.+Side*Offset);
        }
        for (const bool bClimb : {true,false})
        {
            for (const FVector2D& From : bClimb?Below:Above)
            {
                for (const FVector2D& To : bClimb?Above:Below)
                {
                    FLDLegalGround Start,Goal,Planned;
                    FLDCompletePath Path;
                    ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
                    if (!Legal(From,Start) || !Legal(To,Goal) || FMath::Abs(Goal.FootCm.Z-Start.FootCm.Z)<100.
                        || !LDPathSteering::PlanRoute(*Map.Registry,Start,Goal.SurfaceCm,Surface,LDPathSteering::EGoal::Ground,
                            Capsule,Path,Planned,Failure,Error)) { Error.Reset(); continue; }
                    Move->StopDemoDash();
                    Body->SetActorLocation(LDSpawnPlacement::StandingOrigin(Start),false,nullptr,ETeleportType::TeleportPhysics);
                    if (!Move->PrepareGround()) { continue; }
                    ++Routes;
                    TArray<FVector> Points=Path.Points;
                    int32 Index=Points.Num()>1?1:0;
                    bool bArrived=false,bTurned=false;
                    const int32 Ticks=FMath::CeilToInt((Path.LengthCm/Speed*2.+3.)/Tick);
                    for (int32 Step=0; Step<Ticks && !bArrived; ++Step)
                    {
                        bArrived=LDPathSteering::AtGoal(*Body,Points.Last(),40.);
                        if (bArrived) { break; }
                        const int32 Before=Index;
                        const FVector Input=LDPathSteering::Steering(Points,Index,*Body);
                        const FVector Velocity=FVector(Move->Velocity.X,Move->Velocity.Y,0);
                        if (!bTurned && Velocity.Size()>Speed*.5 && FVector::DotProduct(Input.GetSafeNormal2D(),Velocity.GetSafeNormal())<-.5)
                        {
                            bTurned=true;
                            if (++TurnedBack<=12)
                            {
                                const FVector Foot=Body->GetNavAgentLocation();
                                AddError(FString::Printf(TEXT("Turned back: %s slope %s up %s; foot %s floorZ %.3f corner %d/%d (was %d) %s prev %s next %s"),
                                    bClimb?TEXT("climbing"):TEXT("descending"),*Ramp.Point.ToString(),*Ramp.Up.ToString(),
                                    *Foot.ToCompactString(),Move->CurrentFloor.HitResult.ImpactNormal.Z,Index,Points.Num(),Before,
                                    *Points[Index].ToCompactString(),Index>0?*Points[Index-1].ToCompactString():TEXT("-"),
                                    Index+1<Points.Num()?*Points[Index+1].ToCompactString():TEXT("-")));
                            }
                        }
                        Move->SteerWalking(Input,Tick);
                    }
                    if (!bArrived && ++Unarrived<=12)
                    {
                        AddError(FString::Printf(TEXT("Not arrived: %s from %s to %s, stopped at %s on corner %d/%d %s"),
                            bClimb?TEXT("climbing"):TEXT("descending"),*Start.FootCm.ToCompactString(),*Points.Last().ToCompactString(),
                            *Body->GetNavAgentLocation().ToCompactString(),Index,Points.Num(),*Points[Index].ToCompactString()));
                    }
                }
            }
        }
    }
    AddInfo(FString::Printf(TEXT("Demo ramp routes: %d walked over %d ramps, %d turned back, %d not arrived"),Routes,Ramps.Num(),
        TurnedBack,Unarrived));
    return TestTrue(TEXT("Enough ramp routes were walked"),Routes>=Ramps.Num()) && TestEqual(TEXT("No route turns back"),TurnedBack,0)
        && TestEqual(TEXT("Every route arrives"),Unarrived,0);
}
// Dashes that graze a corner on the saved Demo map: from a 300 cm grid of legal ground, sixteen headings each, whenever a
// walking capsule along a dash's straight landing meets static geometry its centre line passes, the planned landing turns
// past the corner, and the native movement over the map's own collision ends the dash on it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeDemoDashCornerProbe, "Lockdown.Rules.DemoMotionProbe.DashPastCorners",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeDemoDashCornerProbe::RunTest(const FString& Parameters)
{
    FDemoMapWorld Map;
    if (!Map.Load(*this)) { return false; }
    FString Error;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FCollisionShape Capsule;
    if (!TestTrue(TEXT("Runtime content: ")+Error,LDDemoEntry::LoadRuntimeContent(Content,Error))
        || !TestTrue(TEXT("Approved capsule: ")+Error,ULDMapRegistry::ContentCapsule(*Content,Capsule,Error))) { return false; }
    UWorld* World=Map.Game->World;
    auto* Body=Map.Game->Body(FVector(Map.Area.GetCenter(),5000.));
    if (!TestNotNull(TEXT("Probe body"),Body)) { return false; }
    Body->GetCapsuleComponent()->SetCapsuleSize(Capsule.GetCapsuleRadius(),Capsule.GetCapsuleHalfHeight());
    auto* Move=CastChecked<ULDNativeMotionProbeMovement>(Body->GetCharacterMovement());
    Move->SetWalkableFloorAngle(GetDefault<ALDCharacter>()->GetCharacterMovement()->GetWalkableFloorAngle());
    const double Half=Capsule.GetCapsuleHalfHeight();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDMapDashCornerProbe),false,Body);
    constexpr double Cm=450., Sec=.18;
    // The native end of a dash from Start to the planar offset Landing, or false when it could not run.
    const auto Dash=[&](const FVector& Start, const FVector& Landing, FVector& End)
    {
        Move->StopDemoDash();
        Body->SetActorLocation(Start,false,nullptr,ETeleportType::TeleportPhysics);
        if (!Move->PrepareGround()) { return false; }
        const double Landed=Landing.Size2D();
        if (!Move->TraceDash(Landing.GetSafeNormal2D(),Landed,Sec*Landed/Cm,1.f/60.f,FMath::CeilToInt(Sec*60.)+2,Error)) { return false; }
        End=Move->GetActorFeetLocation();
        return true;
    };
    int32 Turns=0,Reached=0,StraightCaught=0,Worse=0;
    for (double X=Map.Area.Min.X; X<=Map.Area.Max.X; X+=300.)
    {
        for (double Y=Map.Area.Min.Y; Y<=Map.Area.Max.Y; Y+=300.)
        {
            FVector Surface;
            FHitResult Rest;
            if (!Map.Registry->ResolveWalkableGround(FVector2D(X,Y),Surface)
                || !World->SweepSingleByChannel(Rest,Surface+FVector(0,0,Half+250.),Surface+FVector(0,0,Half-30.),FQuat::Identity,
                    ECC_Pawn,Capsule,Query) || Rest.bStartPenetrating || Rest.ImpactNormal.Z<.64) { continue; }
            const FVector Start=Rest.Location+FVector(0,0,.5);
            const FVector Foot=Start-FVector(0,0,Half);
            for (int32 Dir=0; Dir<16; ++Dir)
            {
                const FVector D=FRotator(0,Dir*22.5,0).Vector();
                FHitResult Wall;
                if (!World->SweepSingleByChannel(Wall,Start,Start+D*Cm,FQuat::Identity,ECC_Pawn,Capsule,Query) || Wall.ImpactNormal.Z>.6) { continue; }
                FVector Landing;
                if (!ULDCharacterMovementComponent::PlanDashLanding(*Map.Registry,Foot,D,Cm,Capsule,Landing,Error))
                { return TestTrue(TEXT("Dash landing: ")+Error,false); }
                if (Landing.IsNearlyZero() || FVector::DotProduct(Landing.GetSafeNormal2D(),D)>.99999) { continue; }
                ++Turns;
                FVector End,StraightEnd;
                // The same dash along the aim, as it ran before the turn.
                const FVector Straight=D*Landing.Size2D();
                if (!Dash(Start,Landing,End) || !Dash(Start,Straight,StraightEnd)) { return TestTrue(TEXT("Dash root motion: ")+Error,false); }
                const double Miss=FVector::Dist2D(End,Foot+Landing), StraightMiss=FVector::Dist2D(StraightEnd,Foot+Straight);
                Reached+=Miss<=10.?1:0;
                StraightCaught+=StraightMiss>30.?1:0;
                if (Miss>StraightMiss+10. && ++Worse<=10)
                {
                    AddInfo(FString::Printf(TEXT("A turned dash missed its landing by %.1f cm, the aimed one by %.1f: from %s heading %.1f landing %s ended %s"),
                        Miss,StraightMiss,*Foot.ToCompactString(),Dir*22.5,*Landing.ToCompactString(),*(End-Foot).ToCompactString()));
                }
            }
        }
    }
    AddInfo(FString::Printf(TEXT("Demo corner turns: %d planned, %d reached their landing; the aimed dash caught on %d of them; %d ran worse"),
        Turns,Reached,StraightCaught,Worse));
    // The turn is planned from scene queries, not a rerun of the native walk: a ledge the walk stops at can still catch one.
    return TestTrue(TEXT("The map has grazed corners"),Turns>=20)
        && TestTrue(TEXT("Nine in ten turned dashes reach their landing"),Reached*10>=Turns*9)
        && TestTrue(TEXT("At most one turned dash in a hundred runs worse than the aimed one"),Worse*100<=Turns);
}
// The saved Demo navigation follows the walking surface: on a 200 cm grid of legal ground, the navigation layer at the same XY
// as each foot is within one native step of it, so a body standing there can start and end a route (QueryCompletePath joins
// a route endpoint to its foot only within a step). With the engine's 6 m detail sampling the navmesh floated or sank up to
// ~1.8 m over uneven ground and a body standing there could not plan any move.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeDemoNavHeightProbe, "Lockdown.Rules.DemoMotionProbe.NavHeightFollowsGround",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDNativeDemoNavHeightProbe::RunTest(const FString& Parameters)
{
    FDemoMapWorld Map;
    if (!Map.Load(*this)) { return false; }
    FString Error;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FCollisionShape Capsule;
    if (!TestTrue(TEXT("Runtime content: ")+Error,LDDemoEntry::LoadRuntimeContent(Content,Error))
        || !TestTrue(TEXT("Approved capsule: ")+Error,ULDMapRegistry::ContentCapsule(*Content,Capsule,Error))) { return false; }
    auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(Map.Editor);
    const auto* Recast=Nav?Cast<ARecastNavMesh>(Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)):nullptr;
    if (!TestNotNull(TEXT("Saved Demo navigation"),Recast)) { return false; }
    const double Step=GetDefault<ALDCharacter>()->GetCharacterMovement()->MaxStepHeight;
    // Search well past any plausible drift so a badly floating or sunken layer is measured, not taken as no navigation.
    // A layer belongs to this foot only when no other walkable floor lies between them.
    const double Reach=Capsule.GetCapsuleHalfHeight()*8.;
    const FCollisionQueryParams Query=LDNativeGround::Query(*Map.Editor);
    const FName Surface(*Map.Registry->GetGeometry()->Surfaces[0].Id);
    int32 Feet=0,Covered=0,Off=0;
    double Worst=0.;
    for (double X=Map.Area.Min.X; X<=Map.Area.Max.X; X+=200.)
    {
        for (double Y=Map.Area.Min.Y; Y<=Map.Area.Max.Y; Y+=200.)
        {
            FVector Ground;
            FLDLegalGround Foot;
            ELDWorldQueryFailure Failure=ELDWorldQueryFailure::None;
            FString Ignored;
            if (!Map.Registry->ResolveWalkableGround(FVector2D(X,Y),Ground,nullptr,false)
                || !Map.Registry->QueryGround(Map.Registry->Revision(),Ground,Capsule,Surface,Foot,Failure,Ignored)) { continue; }
            ++Feet;
            TArray<FNavLocation> Layers;
            if (!Recast->ProjectPointMulti(Foot.SurfaceCm,Layers,FVector(.01,.01,Reach),Foot.SurfaceCm.Z-Reach,Foot.SurfaceCm.Z+Reach))
            { continue; }
            const FNavLocation* Nearest=nullptr;
            for (const FNavLocation& Layer : Layers)
            {
                if (FVector::DistSquared2D(Layer.Location,Foot.SurfaceCm)<=UE_KINDA_SMALL_NUMBER
                    && (!Nearest || FMath::Abs(Layer.Location.Z-Foot.SurfaceCm.Z)<FMath::Abs(Nearest->Location.Z-Foot.SurfaceCm.Z)))
                { Nearest=&Layer; }
            }
            if (!Nearest) { continue; }
            const FVector Layer=Nearest->Location;
            const double Gap=Layer.Z-Foot.SurfaceCm.Z;
            if (FMath::Abs(Gap)>Step)
            {
                // Another floor between them (a roof or deck above, a deck the foot stands on over a lower street) gives the
                // layer another owner. A layer sunk inside the foot's own support starts the upward trace inside it: not a floor.
                FHitResult Between;
                const bool bOtherFloor=(Gap>0
                    ? LDNativeGround::Trace(*Map.Editor,Between,Layer+FVector(0,0,1),Foot.SurfaceCm+FVector(0,0,Step),Query)
                    : LDNativeGround::Trace(*Map.Editor,Between,Layer+FVector(0,0,1),Foot.SurfaceCm-FVector(0,0,Step),Query))
                    && !Between.bStartPenetrating;
                if (bOtherFloor) { continue; }
                // The upward trace can stay in open air between a lower street and a thin deck.
                // A polygon supported by a different walkable component belongs to that lower floor.
                FHitResult LowerSupport;
                if (Gap < -Step && LDNativeGround::Trace(*Map.Editor,LowerSupport,Layer+FVector(0,0,Step),Layer-FVector(0,0,Step),Query)
                    && !LowerSupport.bStartPenetrating && LowerSupport.GetComponent()!=Foot.Floor.Get()
                    && GetDefault<ALDCharacter>()->GetCharacterMovement()->IsWalkable(LowerSupport)
                    && Foot.SurfaceCm.Z-LowerSupport.ImpactPoint.Z>Step)
                { continue; }
            }
            ++Covered;
            Worst=FMath::Max(Worst,FMath::Abs(Gap));
            if (FMath::Abs(Gap)>Step && ++Off<=12)
            { AddError(FString::Printf(TEXT("Navigation %.1f cm off the foot %s"),Gap,*Foot.SurfaceCm.ToCompactString())); }
        }
    }
    AddInfo(FString::Printf(TEXT("Demo navigation height: %d legal feet, %d under navigation, %d beyond a step, worst %.1f cm"),
        Feet,Covered,Off,Worst));
    return TestTrue(TEXT("Most legal ground is under navigation"),Covered*2>Feet)
        && TestEqual(TEXT("Navigation stays within a step of every legal foot"),Off,0);
}
#endif
