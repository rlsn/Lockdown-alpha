#include "Combat/LDGroundLanding.h"
#include "Character/LDCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "World/LDSpawnPlacement.h"
#include "World/LDNativeGround.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Core/LDGroundQueries.h"
#include "Navigation/LDPathSteering.h"
#include "Region/LDMapRegistry.h"
#include "Framework/LDDemoEntry.h"
#include "Development/LDDemoContentCatalog.h"
#include "AssetCompilingManager.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "NavigationSystem.h"
#include "NavigationData.h"

// A ground-point skill over the saved Demo world (native collision and navigation): open ground lands where aimed, a
// block standing on the aim (its wall and its roof, which has standing room but no walk to it) lands short on legal
// ground back toward the caster, and a caster in the air lands nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundLandingTest, "Lockdown.Rules.DemoGround.SkillLanding",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDGroundLandingTest::RunTest(const FString& Parameters)
{
    UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(
        FPackageName::LongPackageNameToFilename(LDDemoEntry::WorldMap, FPackageName::GetMapPackageExtension()));
    if (!TestNotNull(TEXT("Saved Demo world"), World)) { return false; }
    FlushAsyncLoading();
    FAssetCompilingManager::Get().FinishAllCompilation();
    auto* Registry = World->GetSubsystem<ULDMapRegistry>();
    FString Error;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FCollisionShape Capsule;
    if (!TestNotNull(TEXT("Registry"), Registry)
        || !TestTrue(TEXT("Native world binding: ") + Error, Registry->Rebuild(Error))
        || !TestTrue(TEXT("Runtime content"), LDDemoEntry::LoadRuntimeContent(Content, Error))
        || !TestTrue(TEXT("Approved capsule"), ULDMapRegistry::ContentCapsule(*Content, Capsule, Error))
        || !TestTrue(TEXT("The world has a field site"), !Registry->Sites().IsEmpty())) { return false; }
    const FVector Caster = Registry->Sites()[0].Position;
    constexpr double Range = 450., Aim = 320.;

    // An open direction from the site: the aimed point lands exactly where it was aimed.
    FVector Requested = FVector::ZeroVector, Direction = FVector::ZeroVector;
    for (int32 Turn = 0; Turn < 16 && Direction.IsZero(); ++Turn)
    {
        const FVector Candidate = FVector(1, 0, 0).RotateAngleAxis(Turn * 22.5, FVector::UpVector);
        TOptional<FVector> Landed;
        if (!LDGroundLanding::Resolve(*Registry, Caster, Caster + Candidate * Aim, Range, Capsule, Landed, Error))
        { return TestTrue(TEXT("Landing query: ") + Error, false); }
        if (Landed && FVector::Dist2D(*Landed, Caster + Candidate * Aim) < 1.) { Direction = Candidate; Requested = Caster + Candidate * Aim; }
    }
    if (!TestFalse(TEXT("Some direction from the site is open ground"), Direction.IsZero())) { return false; }
    {
        TOptional<FVector> Far;
        TestTrue(TEXT("A point beyond the reach is clamped to it"), LDGroundLanding::Resolve(*Registry, Caster, Caster + Direction * 2000.,
            Aim, Capsule, Far, Error) && Far && FMath::Abs(FVector::Dist2D(*Far, Caster) - Aim) < 1.);
    }

    const auto SpawnBlock = [World](const FVector& Centre, const FVector& Extent)
    {
        AActor* Actor = World->SpawnActor<AActor>();
        auto* Part = NewObject<UBoxComponent>(Actor);
        Actor->SetRootComponent(Part);
        Actor->AddInstanceComponent(Part);
        Part->SetBoxExtent(Extent);
        Part->SetCollisionObjectType(ECC_WorldStatic);
        Part->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Part->SetCollisionResponseToAllChannels(ECR_Block);
        Part->SetCanEverAffectNavigation(false);
        Part->RegisterComponent();
        Actor->SetActorLocation(Centre);
        return Part;
    };
    const FName Surface(*Registry->GetGeometry()->Surfaces[0].Id);
    {
        FLDLegalGround Standing;
        ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
        if (!TestTrue(TEXT("The canopy fixture starts on legal ground"),
            Registry->QueryGround(Registry->Revision(), Requested, Capsule, Surface, Standing, Failure, Error))) { return false; }
        const FVector StandingFoot = LDSpawnPlacement::StandingOrigin(Standing) - FVector(0, 0, Capsule.GetCapsuleHalfHeight());
        const FVector Roof = StandingFoot + FVector(0, 0, Capsule.GetCapsuleHalfHeight() * 2. + 10.);
        auto* CanopyPart = SpawnBlock(Roof, FVector(55, 55, 4));
        auto* Canopy = CanopyPart->GetOwner();
        // A slope or another face of one component can qualify the whole component as terrain.
        Canopy->Tags.Add(TEXT("LDDemoTerrain"));
        ON_SCOPE_EXIT { Canopy->Destroy(); };
        if (!TestTrue(TEXT("The canopy fixture binds"), Registry->Rebuild(Error))) { return false; }
        TestTrue(TEXT("The overhead fixture belongs to the admitted terrain set"), Registry->IsTerrainFloor(CanopyPart));
        FLDLegalGround UnderCanopy;
        TestTrue(TEXT("An admitted overhead component cannot block a clear standing pose"),
            Registry->QueryGround(Registry->Revision(), StandingFoot, Capsule, Surface, UnderCanopy, Failure, Error));
        Canopy->SetActorLocation(Roof - FVector(0, 0, 18));
        TestFalse(TEXT("A lamp arm in the actual standing capsule still blocks that destination"),
            Registry->QueryGround(Registry->Revision(), StandingFoot, Capsule, Surface, UnderCanopy, Failure, Error));
    }
    {
        // P1-A 界外磁吸贴边: the shore anchor follows the walk from the body toward the click to where it leaves the navmesh.
        auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
        const ANavigationData* Data = Nav ? Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) : nullptr;
        if (!TestNotNull(TEXT("The saved Demo world has its navigation"), Data)) { return false; }
        const double StepHeight = GetDefault<ALDCharacter>()->GetCharacterMovement()->MaxStepHeight;
        FVector NavFrom = Caster;
        LDPathSteering::VerticalNavPoint(*Data, Caster, StepHeight, NavFrom);
        const FVector Far = Caster + Direction * 1.e5;
        FVector Shore = FVector::ZeroVector, OnMesh = FVector::ZeroVector;
        const bool bShore = LDPathSteering::ShoreAnchor(*Data, NavFrom, Far, Shore);
        const FVector Run = FVector(Shore.X - Caster.X, Shore.Y - Caster.Y, 0.);
        const double Lateral = FMath::Abs(Run.X * Direction.Y - Run.Y * Direction.X);
        TestTrue(FString::Printf(TEXT("A click far past the world clamps along the walk toward it to where the navmesh ends (%.1f cm out, %.2f cm off the line)"),
            Run.Size(), Lateral),
            bShore && FVector::DotProduct(Run, Direction) > 0. && Run.Size() < 1.e5 - 1. && Lateral < 2.
            && LDPathSteering::SameLayerNavPoint(*Data, Shore, 4., StepHeight, OnMesh));

        // The sea under a pier: a registered floor far below the open ground the caster aims at has no navmesh of its own, so
        // only the shore anchor answers, with the navmesh point over the click.
        auto* SeaPart = SpawnBlock(FVector(Requested.X, Requested.Y, Caster.Z - 2500.), FVector(300, 300, 4));
        AActor* Sea = SeaPart->GetOwner();
        Sea->Tags.Add(TEXT("LDDemoTerrain"));
        ON_SCOPE_EXIT
        {
            if (IsValid(Sea)) { Sea->Destroy(); }
            FString Restore;
            Registry->Rebuild(Restore);
        };
        if (!TestTrue(TEXT("The sea floor fixture binds: ") + Error, Registry->Rebuild(Error))
            || !TestTrue(TEXT("The sea floor is registered terrain"), Registry->IsTerrainFloor(SeaPart))) { return false; }
        const FVector SeaClick(Requested.X, Requested.Y, Caster.Z - 2500. + 4.);
        TestFalse(TEXT("The sea floor has no navmesh on its own layer"),
            LDPathSteering::SameLayerNavPoint(*Data, SeaClick, 500., StepHeight, OnMesh));
        FLDLegalGround From, Clamped;
        FLDCompletePath Route;
        ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
        if (!TestTrue(TEXT("The sea fixture's caster stands on legal ground: ") + Error,
            Registry->QueryGround(Registry->Revision(), Caster, Capsule, Surface, From, Failure, Error))) { return false; }
        const bool bPlanned = LDPathSteering::PlanRoute(*Registry, From, SeaClick, Surface, LDPathSteering::EGoal::Ground, Capsule,
            Route, Clamped, Failure, Error);
        const FVector Walked(Clamped.SurfaceCm.X - Caster.X, Clamped.SurfaceCm.Y - Caster.Y, 0.);
        const double Along = FVector::DotProduct(Walked, Direction), Off = FMath::Abs(Walked.X * Direction.Y - Walked.Y * Direction.X);
        TestTrue(FString::Printf(TEXT("A click on the sea under open ground walks toward it along the caster's line (%.1f cm along, %.1f cm off): %s"),
            Along, Off, *Error),
            bPlanned && Along > 0. && Along <= Aim + Capsule.GetCapsuleRadius() && Off < Capsule.GetCapsuleRadius()
            && FMath::Abs(Clamped.SurfaceCm.Z - Caster.Z) < 100.);
    }
    {
        FLDLegalGround Start;
        ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
        if (!TestTrue(TEXT("The pole detour starts on legal ground"),
            Registry->QueryGround(Registry->Revision(), Caster, Capsule, Surface, Start, Failure, Error))) { return false; }
        // A prop added after the navigation bake can sit on a route the navmesh still considers open.
        auto* Pole = SpawnBlock(FMath::Lerp(Caster, Requested, .35) + FVector(0, 0, 120), FVector(17, 17, 120))->GetOwner();
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Body = World->SpawnActor<ALDCharacter>(LDSpawnPlacement::StandingOrigin(Start), FRotator::ZeroRotator, Spawn);
        ON_SCOPE_EXIT { if (Body) { Body->Destroy(); } Pole->Destroy(); };
        if (!TestNotNull(TEXT("Body for the pole detour"), Body)
            || !TestTrue(TEXT("Body uses the approved capsule: ") + Error, Body->ConfigureDemoMovement(*Content, Error))) { return false; }
        auto* Move = Body->GetCharacterMovement();
        Move->SetMovementMode(MOVE_Walking);
        TArray<FVector> Route{Caster, Requested};
        int32 Index = 1;
        TestTrue(TEXT("A narrow prop on the route produces a swept detour toward the original goal"),
            LDPathSteering::TryBlockerDetour(Route, Index, *Body) && Route.Num() > 2 && Route.Last() == Requested
            && !LDPathSteering::Steering(Route, Index, *Body).IsNearlyZero());

        // A lane the thinner contact capsule fits through but the body does not: a thin post on the route, a wall closing its
        // left side and a wall 1 cm inside the body's width on its right. No detour fits, so none is taken; 3 cm wider, it is.
        Pole->SetActorEnableCollision(false);
        const FVector Foot = Body->GetNavAgentLocation();
        const FVector Forward = (Requested - Foot).GetSafeNormal2D();
        const FVector Left(-Forward.Y, Forward.X, 0.);
        const double Radius = Capsule.GetCapsuleRadius();
        const FVector Along = Foot + Forward * (Radius * 2.5) + FVector(0, 0, 120);
        const FRotator Lane(0, Forward.Rotation().Yaw, 0);
        auto* Post = SpawnBlock(Foot + Forward * (Radius * 2.) + FVector(0, 0, 120), FVector(8, 8, 120))->GetOwner();
        auto* Closed = SpawnBlock(Along + Left * (Radius + 5. + 10.), FVector(Radius * 5.5, 10, 120))->GetOwner();
        auto* Narrow = SpawnBlock(Along - Left * (Radius * 2.5 - 1. + 10.), FVector(Radius * 5.5, 10, 120))->GetOwner();
        Closed->SetActorRotation(Lane);
        Narrow->SetActorRotation(Lane);
        ON_SCOPE_EXIT { Post->Destroy(); Closed->Destroy(); Narrow->Destroy(); };
        TArray<FVector> Gap{Foot, Requested};
        int32 GapIndex = 1;
        TestFalse(TEXT("A detour lane narrower than the body is not taken"), LDPathSteering::TryBlockerDetour(Gap, GapIndex, *Body));
        Narrow->SetActorLocation(Narrow->GetActorLocation() - Left * 3.);
        Gap = {Foot, Requested};
        GapIndex = 1;
        TestTrue(TEXT("A detour lane as wide as the body is taken"), LDPathSteering::TryBlockerDetour(Gap, GapIndex, *Body));
    }
    {
        // A dash's corner turn (PlanDashLanding): a post the capsule only grazes, its centre line clear, turns the dash away
        // from it; a pillar its centre line clips near the pillar's edge turns it past that edge; a long wall met obliquely, which
        // its centre line meets far from any edge, keeps the aim (the dash slides along it), and so does a thick box met
        // obliquely, whose landing no longer stops short at its face: the dash keeps the budget to slide along it.
        const FVector Foot = Caster;
        const FVector Left(-Direction.Y, Direction.X, 0.);
        const double Radius = Capsule.GetCapsuleRadius();
        constexpr double DashCm = 300.;
        const auto Plan = [&](FVector& End, double Cm)
        { return ULDCharacterMovementComponent::PlanDashLanding(*Registry, Foot, Direction, Cm, Capsule, End, Error); };
        {
            auto* Post = SpawnBlock(Foot + Direction * 180. + Left * (Radius * .5 + 15.) + FVector(0, 0, 120), FVector(15, 15, 120))->GetOwner();
            ON_SCOPE_EXIT { Post->Destroy(); };
            FVector End;
            TestTrue(TEXT("A post the capsule grazes, its centre line clear, turns the dash away from it: ") + Error,
                Plan(End, DashCm) && FVector::DotProduct(End.GetSafeNormal2D(), Direction) < .99999 && FVector::DotProduct(End, Left) < 0.);
        }
        {
            // The centre line runs 5 cm inside the left pillar's right edge: within DashEdgeRadii radii of it, the dash turns
            // right, past that edge, instead of stopping on the pillar.
            auto* Pillar = SpawnBlock(Foot + Direction * 220. + Left * 5. + FVector(0, 0, 120), FVector(10, 10, 120))->GetOwner();
            Pillar->SetActorRotation(FRotator(0, Direction.Rotation().Yaw, 0));
            ON_SCOPE_EXIT { Pillar->Destroy(); };
            FVector End;
            TestTrue(TEXT("A pillar the centre line clips near its edge turns the dash past that edge: ") + Error,
                Plan(End, DashCm) && FVector::DotProduct(End.GetSafeNormal2D(), Direction) < .99999 && FVector::DotProduct(End, Left) < 0.
                && FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(End.GetSafeNormal2D(), Direction), -1., 1.)))
                    <= ULDCharacterMovementComponent::DashSlipDegrees + .01);
        }
        {
            // 30 degrees off a 450 cm dash, crossing its centre line 250 cm out and running 150 cm to either side: no edge.
            auto* Wall = SpawnBlock(Foot + Direction * 250. + FVector(0, 0, 120), FVector(10, 150, 120))->GetOwner();
            Wall->SetActorRotation(FRotator(0, Direction.Rotation().Yaw - 60., 0));
            ON_SCOPE_EXIT { Wall->Destroy(); };
            FVector End;
            const bool bPlanned = Plan(End, 450.);
            TestTrue(TEXT("A long wall the dash's centre line meets obliquely keeps the aim: ") + Error, bPlanned &&
                (End.IsNearlyZero() || FVector::DotProduct(End.GetSafeNormal2D(), Direction) > .99999));
        }
        {
            // A thick box whose face crosses the centre line 150 cm out at 25 degrees to it: the straight landing ends before
            // the face (the dash's end would lie inside the box), yet the dash keeps its aim and the budget to slide on past it.
            const double FaceCm = 150., FaceDegrees = 25., Depth = 200.;
            const FVector Face = Direction.RotateAngleAxis(FaceDegrees, FVector::UpVector);
            FVector Inward(-Face.Y, Face.X, 0.);
            if (FVector::DotProduct(Inward, Direction) < 0.) { Inward = -Inward; }
            auto* Box = SpawnBlock(Foot + Direction * FaceCm + Inward * Depth + FVector(0, 0, 120), FVector(300, Depth, 120))->GetOwner();
            Box->SetActorRotation(FRotator(0, Face.Rotation().Yaw, 0));
            ON_SCOPE_EXIT { Box->Destroy(); };
            TOptional<FVector> Straight;
            if (!TestTrue(TEXT("The straight landing query: ") + Error,
                LDGroundLanding::Resolve(*Registry, Foot, Foot + Direction * DashCm, DashCm, Capsule, Straight, Error))) { return false; }
            const double StraightCm = Straight ? FVector::Dist2D(Foot, *Straight) : 0.;
            FVector End;
            const bool bPlanned = Plan(End, DashCm);
            TestTrue(FString::Printf(TEXT("An oblique thick box does not stop the dash short: it keeps the aim past the face (%.0f cm, the straight landing %.0f): %s"),
                End.Size2D(), StraightCm, *Error),
                bPlanned && StraightCm < FaceCm && FVector::DotProduct(End.GetSafeNormal2D(), Direction) > .99999 && End.Size2D() > FaceCm);
        }
    }
    {
        FLDLegalGround Start;
        ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
        if (!TestTrue(TEXT("The body detour starts on legal ground"),
            Registry->QueryGround(Registry->Revision(), Caster, Capsule, Surface, Start, Failure, Error))) { return false; }
        // Walking uses soft body collision, so standing bodies alone leave the navigation route unchanged.
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Body = World->SpawnActor<ALDCharacter>(LDSpawnPlacement::StandingOrigin(Start), FRotator::ZeroRotator, Spawn);
        FLDLegalGround Middle;
        ON_SCOPE_EXIT { if (Body) { Body->Destroy(); } };
        if (!TestTrue(TEXT("Walker uses the approved capsule: ") + Error, Body && Body->ConfigureDemoMovement(*Content, Error))) { return false; }
        Body->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
        const FVector Forward = (Requested - Caster).GetSafeNormal2D();
        const double Radius = Capsule.GetCapsuleRadius();
        // Check one body ahead, one overlapping the walker's capsule and two overlapping from opposite sides.
        const double Pressed = Radius * 2. - .5;
        const TArray<TArray<FVector>> Cases{
            {Forward * (Radius * 2.5)},
            {Forward.RotateAngleAxis(40., FVector::UpVector) * Pressed},
            {Forward.RotateAngleAxis(40., FVector::UpVector) * Pressed, Forward.RotateAngleAxis(-40., FVector::UpVector) * Pressed}};
        for (const TArray<FVector>& Offsets : Cases)
        {
            TArray<ALDCharacter*> Standers;
            ON_SCOPE_EXIT { for (ALDCharacter* Stander : Standers) { Stander->Destroy(); } };
            for (const FVector& Offset : Offsets)
            {
                const bool bMiddle = Registry->QueryGround(Registry->Revision(), Caster + Offset, Capsule, Surface, Middle, Failure, Error);
                ALDCharacter* Stander = bMiddle
                    ? World->SpawnActor<ALDCharacter>(LDSpawnPlacement::StandingOrigin(Middle), FRotator::ZeroRotator, Spawn) : nullptr;
                if (!TestNotNull(TEXT("Standing body on the walker's route"), Stander)) { return false; }
                Standers.Add(Stander);
                if (!TestTrue(TEXT("Standing body uses the approved capsule: ") + Error, Stander->ConfigureDemoMovement(*Content, Error))) { return false; }
            }
            const TArray<FVector> OriginalRoute{Caster, Requested};
            TArray<FVector> Route = OriginalRoute;
            int32 Index = 1;
            TestFalse(FString::Printf(TEXT("%d standing bodies (nearest %.1f cm) leave the soft-collision route in place"),
                Offsets.Num(), Offsets[0].Size2D()), LDPathSteering::TryBlockerDetour(Route, Index, *Body));
            TestTrue(TEXT("The route and active waypoint stay the same"), Route == OriginalRoute && Index == 1);
        }
    }
    {
        // A broad lamp foot or a tree root can physically support the capsule inside the native step height,
        // even when that prop is not accepted as a route endpoint by the ground registry.
        FLDLegalGround Pavement;
        ELDWorldQueryFailure Failure;
        if (!TestTrue(TEXT("The walk-off fixture starts on pavement"),
            Registry->QueryGround(Registry->Revision(), Requested, Capsule, Surface, Pavement, Failure, Error))) { return false; }
        constexpr double Rise = 30.;
        auto* Base = SpawnBlock(Pavement.SurfaceCm + FVector(0, 0, Rise * .5), FVector(16, 16, Rise * .5));
        const FVector Standing = Pavement.SurfaceCm + FVector(0, 0, Rise + Capsule.GetCapsuleHalfHeight() + 2.);
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Body = World->SpawnActor<ALDCharacter>(Standing, FRotator::ZeroRotator, Spawn);
        ON_SCOPE_EXIT { if (Body) { Body->Destroy(); } Base->GetOwner()->Destroy(); };
        if (!TestNotNull(TEXT("Body standing on the prop"), Body)
            || !TestTrue(TEXT("Approved capsule for the walk-off fixture"), Body->ConfigureDemoMovement(*Content, Error))) { return false; }
        auto* Move = Body->GetCharacterMovement();
        Move->SetMovementMode(MOVE_Walking);
        FHitResult Support;
        FCollisionQueryParams Query = LDNativeGround::Query(*World);
        Query.AddIgnoredActor(Body);
        if (!TestTrue(TEXT("Native capsule can stand on the prop"), LDNativeGround::Sweep(*World, Support, Standing,
            Standing - FVector(0, 0, 10), Capsule, Query) && Support.GetComponent() == Base && Move->IsWalkable(Support))) { return false; }
        Move->CurrentFloor.SetFromSweep(Support, Support.Distance, true);
        FLDLegalGround Exit;
        TestFalse(TEXT("The prop remains invalid as a regular terrain destination"),
            Registry->QueryGround(Registry->Revision(), Body->GetNavAgentLocation(), Capsule, Surface, Exit, Failure, Error));
        TestTrue(TEXT("A grounded player can walk off the prop onto registered terrain"),
            LDPathSteering::FindTerrainExit(*Registry, *Body, Caster, Surface, Exit)
            && Registry->IsTerrainFloor(Exit.Floor.Get()) && Body->GetActorLocation() == Standing);
        Move->SetMovementMode(MOVE_Falling);
        TestFalse(TEXT("An airborne body cannot use the walk-off recovery"),
            LDPathSteering::FindTerrainExit(*Registry, *Body, Caster, Surface, Exit));
    }
    {
        // P1-A: a body the native movement left pressed a centimetre into a wall (its stance refused as Blocked) slides out
        // of it with the contact-skin capsule instead of being locked where it stands.
        FLDLegalGround Pavement;
        ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
        if (!TestTrue(TEXT("The pressed-body fixture starts on pavement"),
            Registry->QueryGround(Registry->Revision(), Requested, Capsule, Surface, Pavement, Failure, Error))) { return false; }
        const FVector Standing = Pavement.SurfaceCm + FVector(0, 0, Capsule.GetCapsuleHalfHeight() + 2.);
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* Body = World->SpawnActor<ALDCharacter>(Standing, FRotator::ZeroRotator, Spawn);
        UBoxComponent* Wall = nullptr;
        ON_SCOPE_EXIT { if (Body) { Body->Destroy(); } if (Wall) { Wall->GetOwner()->Destroy(); } };
        if (!TestNotNull(TEXT("Body pressed against the wall"), Body)
            || !TestTrue(TEXT("Approved capsule for the pressed-body fixture"), Body->ConfigureDemoMovement(*Content, Error))) { return false; }
        auto* Move = Body->GetCharacterMovement();
        Move->SetMovementMode(MOVE_Walking);
        FHitResult Support;
        FCollisionQueryParams Query = LDNativeGround::Query(*World);
        Query.AddIgnoredActor(Body);
        if (!TestTrue(TEXT("The pressed body stands on the pavement"), LDNativeGround::Sweep(*World, Support, Standing,
            Standing - FVector(0, 0, 10), Capsule, Query) && Move->IsWalkable(Support))) { return false; }
        Move->CurrentFloor.SetFromSweep(Support, Support.Distance, true);
        // The wall's face stands 1 cm inside the body's radius, on its +Y side.
        Wall = SpawnBlock(Standing + FVector(0, Capsule.GetCapsuleRadius() - 1. + 10., 0), FVector(120, 10, 120));
        FLDLegalGround Exit;
        TestFalse(TEXT("The pressed body's own stance is refused"),
            Registry->QueryGround(Registry->Revision(), Body->GetNavAgentLocation(), Capsule, Surface, Exit, Failure, Error));
        TestTrue(TEXT("A body pressed a centimetre into a wall walks off it with the thinner contact capsule"),
            LDPathSteering::FindTerrainExit(*Registry, *Body, Requested + Direction * 100., Surface, Exit)
            && Exit.SurfaceCm.Y < Pavement.SurfaceCm.Y - 1.);
    }
    // A 4 m block standing on the aim: its top is standing room the body cannot walk to, its sides are walls.
    auto* Box = SpawnBlock(Requested + FVector(0, 0, 200), FVector(90, 90, 200));
    AActor* Block = Box->GetOwner();
    ON_SCOPE_EXIT
    {
        if (IsValid(Block)) { Block->Destroy(); }
        FString Restore;
        Registry->Rebuild(Restore);
    };
    if (!TestTrue(TEXT("The block binds as ordinary scene support: ") + Error, Registry->Rebuild(Error))) { return false; }
    // Rooftop & minimap regression: elevated 4 m block roof is excluded from walkable terrain floors, pointer/ground rays pass
    // through it to the walkable floor below, and minimap/PlanRoute project obstacle clicks to connected ground.
    TestFalse(TEXT("4 m elevated block roof is never admitted as a walkable terrain floor"), Registry->IsTerrainFloor(Box));
    {
        const FVector Start = Requested + FVector(0, 0, 1100) + Direction * 430.;
        const FVector End = Requested - FVector(0, 0, 100) - Direction * 40.;
        FHitResult Baseline;
        if (!TestTrue(TEXT("An oblique pointer ray passes through the building to the floor"),
            Registry->TraceGround(Start, End, Baseline) && Baseline.GetComponent() != Box)) { return false; }
        TArray<AActor*> StackedProps;
        ON_SCOPE_EXIT { for (AActor* Prop : StackedProps) { Prop->Destroy(); } };
        // Spawn these after the registry rebuild so the cached collision exclusion list cannot hide the regression.
        for (int32 Index = 1; Index <= 10; ++Index)
        {
            StackedProps.Add(SpawnBlock(FMath::Lerp(Start, End, Index * .05), FVector(20, 20, 10))->GetOwner());
        }
        FHitResult ThroughStack;
        TestTrue(TEXT("An oblique pointer ray reaches the same floor through ten unregistered blockers"),
            Registry->TraceGround(Start, End, ThroughStack) && ThroughStack.GetComponent() == Baseline.GetComponent()
            && ThroughStack.ImpactPoint.Equals(Baseline.ImpactPoint, 1.));
    }
    {
        FHitResult PointerRayHit;
        TestTrue(TEXT("Pointer/terrain floor trace ignores 4 m rooftop and hits the walkable ground underneath"),
            Registry->TraceGround(Requested + FVector(0, 0, 1000), Requested - FVector(0, 0, 1000), PointerRayHit)
            && PointerRayHit.GetComponent() != Box && FMath::Abs(PointerRayHit.ImpactPoint.Z - Caster.Z) < 10.);
        FLDLegalGround RoofAttempt;
        ELDWorldQueryFailure RoofFail = ELDWorldQueryFailure::None;
        TestFalse(TEXT("QueryGround strictly rejects standing on the 4 m rooftop"),
            Registry->QueryGround(Registry->Revision(), Requested + FVector(0, 0, 400), Capsule,
                FName(*Registry->GetGeometry()->Surfaces[0].Id), RoofAttempt, RoofFail, Error));
        FVector MinimapSurface = FVector::ZeroVector;
        TestTrue(TEXT("Minimap MapSurface resolves walkable ground beneath the 4 m block instead of failing"),
            LDGround::MapSurface(World, FVector(Requested.X, Requested.Y, 0.), MinimapSurface)
            && FMath::Abs(MinimapSurface.Z - Caster.Z) < 10.);
        FLDLegalGround CasterGround, ProjectedGoal;
        FLDCompletePath ProjectedPath;
        ELDWorldQueryFailure RouteFail = ELDWorldQueryFailure::None;
        const FName SurfaceId(*Registry->GetGeometry()->Surfaces[0].Id);
        if (TestTrue(TEXT("Caster stands on legal ground"),
            Registry->QueryGround(Registry->Revision(), Caster, Capsule, SurfaceId, CasterGround, RouteFail, Error)))
        {
            TestTrue(TEXT("Minimap click inside 4 m block projects to a reachable connected ground point: ") + Error,
                LDPathSteering::PlanRoute(*Registry, CasterGround, MinimapSurface, SurfaceId, LDPathSteering::EGoal::Ground,
                    Capsule, ProjectedPath, ProjectedGoal, RouteFail, Error)
                && FMath::Abs(ProjectedGoal.SurfaceCm.Z - Caster.Z) < 100.
                && FVector::Dist2D(ProjectedGoal.SurfaceCm, Requested) >= 90.);
            // Near-edge click within capsule radius of the block wall (where Clicked ~= Recast edge): must also project cleanly.
            const FVector NearWallEdge = Requested - Direction * (90. + Capsule.GetCapsuleRadius() * .5);
            FVector NearEdgeSurface = FVector::ZeroVector;
            TestTrue(TEXT("Minimap near-wall-edge click resolves and routes without false Unreachable"),
                LDGround::MapSurface(World, NearWallEdge, NearEdgeSurface)
                && LDPathSteering::PlanRoute(*Registry, CasterGround, NearEdgeSurface, SurfaceId, LDPathSteering::EGoal::Ground,
                    Capsule, ProjectedPath, ProjectedGoal, RouteFail, Error));
            // Also verify a registered StaticGeometryTag blocker in L_Demo (e.g. tree or wall) resolves on minimap and projects.
            for (const FLDDemoWorldBlocker& Blocker : Registry->GetGeometry()->Blockers)
            {
                if (!Blocker.BlocksMovement) { continue; }
                FVector BlockerPt = FVector::ZeroVector;
                if (Blocker.Shape == ELDDemoWorldBlockerShape::Cylinder)
                {
                    if (!Blocker.CenterCm.ToVector(BlockerPt, Error)) { continue; }
                }
                else
                {
                    for (const FLDDemoWorldPoint& Corner : Blocker.PolygonCm)
                    {
                        FVector C;
                        if (Corner.ToVector(C, Error)) { BlockerPt += C / double(Blocker.PolygonCm.Num()); }
                    }
                }
                const double BlockerHeight = Blocker.HeightCm.Denominator > 0
                    ? double(Blocker.HeightCm.Numerator) / double(Blocker.HeightCm.Denominator) : 0.;
                if (BlockerHeight < 120. || FVector::Dist2D(BlockerPt, Caster) > 3500.) { continue; }
                FVector BlockerSurface = FVector::ZeroVector;
                TestTrue(TEXT("Minimap click directly on a registered scene blocker resolves walkable ground below its roof and routes: ") + Blocker.Id,
                    LDGround::MapSurface(World, BlockerPt, BlockerSurface)
                    && BlockerSurface.Z < BlockerPt.Z + BlockerHeight - 50.
                    && LDPathSteering::PlanRoute(*Registry, CasterGround, BlockerSurface, SurfaceId, LDPathSteering::EGoal::Ground,
                        Capsule, ProjectedPath, ProjectedGoal, RouteFail, Error));
                break;
            }
        }
    }
    TOptional<FVector> Short;
    if (!TestTrue(TEXT("Landing beside the block: ") + Error,
        LDGroundLanding::Resolve(*Registry, Caster, Requested, Range, Capsule, Short, Error))) { return false; }
    TestTrue(TEXT("A point on the roof or inside the walls lands short, outside the block, back toward the caster"),
        Short && FVector::Dist2D(*Short, Caster) < Aim - 90. && FVector::Dist2D(*Short, Caster) > 0.
        && FMath::Abs(Short->Z - Caster.Z) < 100.);
    if (Short)
    {
        FLDLegalGround Ground;
        ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
        TestTrue(TEXT("The landing is legal ground"), Registry->QueryGround(Registry->Revision(), *Short, Capsule,
            FName(*Registry->GetGeometry()->Surfaces[0].Id), Ground, Failure, Error));
    }

    // A caster with no ground under it vouches for no route: nothing lands, and that is no error.
    TOptional<FVector> Airborne;
    TestTrue(TEXT("An airborne caster lands nothing"), LDGroundLanding::Resolve(*Registry, Caster + FVector(0, 0, 600), Requested - Direction * 150.,
        Range, Capsule, Airborne, Error) && !Airborne.IsSet());
    return true;
}

// A forced push (knockback, pull) over the saved Demo world: over open ground it keeps its full length; with a block on its
// straight line it stops on legal ground before the block, never past it or round it the way a ground skill's landing may
// (a body pushed into a mesh could not walk out), and names the block as the wall it was pushed into.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundPushLandingTest, "Lockdown.Rules.DemoGround.PushLanding",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDGroundPushLandingTest::RunTest(const FString& Parameters)
{
    UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(
        FPackageName::LongPackageNameToFilename(LDDemoEntry::WorldMap, FPackageName::GetMapPackageExtension()));
    if (!TestNotNull(TEXT("Saved Demo world"), World)) { return false; }
    FlushAsyncLoading();
    FAssetCompilingManager::Get().FinishAllCompilation();
    auto* Registry = World->GetSubsystem<ULDMapRegistry>();
    FString Error;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FCollisionShape Capsule;
    if (!TestNotNull(TEXT("Registry"), Registry)
        || !TestTrue(TEXT("Native world binding: ") + Error, Registry->Rebuild(Error))
        || !TestTrue(TEXT("Runtime content"), LDDemoEntry::LoadRuntimeContent(Content, Error))
        || !TestTrue(TEXT("Approved capsule"), ULDMapRegistry::ContentCapsule(*Content, Capsule, Error))
        || !TestTrue(TEXT("The world has a field site"), !Registry->Sites().IsEmpty())) { return false; }
    const FVector Foot = Registry->Sites()[0].Position;
    constexpr double PushCm = 700., BlockAt = 320., BlockHalf = 90.;
    TWeakObjectPtr<AActor> Wall;
    FHitResult Contact;
    FVector Direction = FVector::ZeroVector;
    for (int32 Turn = 0; Turn < 16 && Direction.IsZero(); ++Turn)
    {
        const FVector Candidate = FVector(1, 0, 0).RotateAngleAxis(Turn * 22.5, FVector::UpVector);
        double Open = 0;
        if (!ULDCharacterMovementComponent::LandedDashDistance(*Registry, Foot, Candidate, PushCm, Capsule, Open, Error, true, &Wall, &Contact))
        { return TestTrue(TEXT("Push query: ") + Error, false); }
        if (Open >= PushCm - .5) { Direction = Candidate; }
    }
    if (!TestFalse(TEXT("Some direction from the site keeps a full open push"), Direction.IsZero())) { return false; }
    TestFalse(TEXT("A full push over the walkable ground has no wall or contact"), Wall.IsValid() || Contact.bBlockingHit);

    AActor* Block = World->SpawnActor<AActor>();
    auto* Box = NewObject<UBoxComponent>(Block);
    Block->SetRootComponent(Box);
    Block->AddInstanceComponent(Box);
    Box->SetBoxExtent(FVector(BlockHalf, BlockHalf, 200));
    Box->SetCollisionObjectType(ECC_WorldStatic);
    Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Box->SetCollisionResponseToAllChannels(ECR_Block);
    Box->SetCanEverAffectNavigation(false);
    Box->RegisterComponent();
    Block->SetActorLocation(Foot + Direction * BlockAt + FVector(0, 0, 200));
    Block->SetActorRotation(Direction.Rotation());
    ON_SCOPE_EXIT
    {
        if (IsValid(Block)) { Block->Destroy(); }
        FString Restore;
        Registry->Rebuild(Restore);
    };
    if (!TestTrue(TEXT("The block binds as ordinary scene support: ") + Error, Registry->Rebuild(Error))) { return false; }
    double Pushed = 0;
    if (!TestTrue(TEXT("Push into the block: ") + Error,
        ULDCharacterMovementComponent::LandedDashDistance(*Registry, Foot, Direction, PushCm, Capsule, Pushed, Error, true, &Wall, &Contact)))
    { return false; }
    TestTrue(FString::Printf(TEXT("The push stops before the block (%.0f cm)"), Pushed),
        Pushed > 0. && Pushed + Capsule.GetCapsuleRadius() <= BlockAt - BlockHalf + 1.);
    TestTrue(TEXT("and names the block as its wall"), Wall.Get() == Block);
    const auto OnFrontFace = [&](const FHitResult& Hit)
    {
        const FVector Local = Block->GetTransform().InverseTransformPosition(Hit.ImpactPoint);
        return Hit.IsValidBlockingHit() && Hit.GetComponent() == Box && Hit.GetActor() == Block
            && FVector::DotProduct(Hit.ImpactNormal, -Direction) > .98
            && FMath::IsNearlyEqual(Local.X, -BlockHalf, 1.) && FMath::Abs(Local.Y) < BlockHalf
            && FMath::Abs(Local.Z) < 200.;
    };
    TestTrue(TEXT("The head-on hit supplies the actual box face, distinct from the capsule centre"),
        OnFrontFace(Contact) && FVector::Dist2D(Contact.Location, Contact.ImpactPoint) > Capsule.GetCapsuleRadius() * .85);
    const FVector Oblique = Direction.RotateAngleAxis(12., FVector::UpVector);
    double ObliquePush = 0.;
    FHitResult Slanted;
    TestTrue(TEXT("An oblique push also identifies the wall face at the shifted contact point"),
        ULDCharacterMovementComponent::LandedDashDistance(*Registry, Foot, Oblique, PushCm, Capsule, ObliquePush,
            Error, true, nullptr, &Slanted) && ObliquePush < PushCm && OnFrontFace(Slanted)
        && FVector::Dist2D(Slanted.ImpactPoint, Contact.ImpactPoint) > 15.);
    double Clear = 0.;
    TestTrue(TEXT("A later short push over open ground clears both prior outputs"),
        ULDCharacterMovementComponent::LandedDashDistance(*Registry, Foot, Direction, 30., Capsule, Clear,
            Error, true, &Wall, &Contact) && Clear >= 29. && !Wall.IsValid() && !Contact.bBlockingHit);
    FVector End = Foot + Direction * Pushed;
    Registry->ResolveWalkableGround(FVector2D(End.X, End.Y), End);
    FLDLegalGround Ground;
    ELDWorldQueryFailure Failure = ELDWorldQueryFailure::None;
    TestTrue(TEXT("It ends on legal ground: ") + Error, Registry->QueryGround(Registry->Revision(), End, Capsule,
        FName(*Registry->GetGeometry()->Surfaces[0].Id), Ground, Failure, Error));
    return true;
}
