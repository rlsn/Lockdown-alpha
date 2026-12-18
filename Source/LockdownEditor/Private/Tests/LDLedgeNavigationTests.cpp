#include "LDSceneAuthoringLibrary.h"
#include "Framework/LDDemoEntry.h"
#include "AssetCompilingManager.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "NavigationSystem.h"
#include "NavigationData.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Engine/TargetPoint.h"
#include "NavLinkComponent.h"
#include "NavMesh/RecastNavMesh.h"
#include "Character/LDCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Navigation/LDPathSteering.h"
#include "Region/LDMapRegistry.h"
#include "World/LDFieldEcology.h"
#include "World/LDFieldPacing.h"
#include "GameFramework/CharacterMovementComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLedgeNavigation, "Lockdown.Rules.DemoMotionProbe.LedgeNavigation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLedgeNavigation::RunTest(const FString& Parameters)
{
    UWorld* World=UEditorLoadingAndSavingUtils::LoadMap(
        FPackageName::LongPackageNameToFilename(LDDemoEntry::WorldMap,FPackageName::GetMapPackageExtension()));
    if (!TestNotNull(TEXT("Authored world"),World)) { return false; }
    FlushAsyncLoading();
    FAssetCompilingManager::Get().FinishAllCompilation();
    // Isolated raised tops in the central open space; cleanup never saves the fixture over the author's map.
    TArray<AActor*> Fixtures;
    ON_SCOPE_EXIT { for (auto* Actor : Fixtures) { if (IsValid(Actor)) { Actor->Destroy(); } } };
    auto Box=[&](FVector Centre,FVector Extent)
    {
        auto* Actor=World->SpawnActor<AActor>();
        Fixtures.Add(Actor);
        auto* Shape=NewObject<UBoxComponent>(Actor);
        Actor->SetRootComponent(Shape);
        Actor->AddInstanceComponent(Shape);
        Shape->SetMobility(EComponentMobility::Static);
        Shape->SetBoxExtent(Extent);
        Shape->SetCollisionProfileName(TEXT("BlockAll"));
        Shape->CanCharacterStepUpOn=ECB_Yes;
        Shape->SetCanEverAffectNavigation(true);
        Shape->RegisterComponent();
        Actor->SetActorLocation(Centre);
    };
    Box({0,0,250},{300,300,250});
    Box({0,-1200,10},{200,200,10});
    Box({1000,-1200,35},{200,200,35});
    // Seed obsolete derived data so a bake must actively retire it when ledge walking is disabled.
    auto* PreviousLinks=World->SpawnActor<AActor>();
    Fixtures.Add(PreviousLinks);
    PreviousLinks->Tags.Add(TEXT("LDDerivedLedgeLinks"));
    auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
    if (!TestNotNull(TEXT("Editor navigation system"),Nav)) { return false; }
    UNavigationSystemV1::SetNavigationAutoUpdateEnabled(false,Nav);
    Nav->AddNavigationBuildLock(ENavigationBuildLock::NoUpdateInPIE);
    for (TActorIterator<ARecastNavMesh> It(World); It; ++It) { It->SetActorLocation(FVector(0,0,500)); }
    FString Error;
    if (!TestTrue(TEXT("Bake current edges: ")+Error,ULDSceneAuthoringLibrary::BakeNavigation(World,Error))) { return false; }
    TestTrue(TEXT("Explicit bake restores the engine's temporary PIE lock"),Nav->IsNavigationBuildingLocked(ENavigationBuildLock::NoUpdateInPIE));
    TestFalse(TEXT("A bake deletes obsolete downward link data"),IsValid(PreviousLinks));
    const auto* Movement=GetDefault<ALDCharacter>()->GetCharacterMovement();
    for (TActorIterator<ARecastNavMesh> It(World); It; ++It)
    {
        TestTrue(TEXT("Derived Recast transforms cannot offset saved world-coordinate paths"),It->GetActorTransform().Equals(FTransform::Identity));
        TestEqual(TEXT("Saved navigation and native walking share their slope limit"),It->AgentMaxSlope,Movement->GetWalkableFloorAngle());
        TestFalse(TEXT("No experimental jump links are generated"),It->bGenerateNavLinks);
    }
    Nav->RemoveNavigationBuildLock(ENavigationBuildLock::NoUpdateInPIE,UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
    const auto* Data=Nav?Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate):nullptr;
    if (!TestNotNull(TEXT("Baked native nav data"),Data)) { return false; }
    auto Route=[&](FVector From,FVector To)
    {
        FPathFindingQuery Query(World,*Data,From,To);
        Query.SetAllowPartialPaths(false);
        return Nav->FindPathSync(Data->GetConfig(),Query);
    };
    auto Complete=[](const FPathFindingResult& R)
    { return R.IsSuccessful() && R.Path.IsValid() && !R.Path->IsPartial(); };
    TestFalse(TEXT("Navigation cannot route off an isolated 5 m cliff"),Complete(Route({0,0,500},{800,0,0})));
    TestFalse(TEXT("The same cliff cannot be climbed in reverse"),Complete(Route({800,0,0},{0,0,500})));
    // Small-step traversal is exercised in TerrainTraversal using isolated native collision;
    // this authored map can place different floors under these XY coordinates.
    TestFalse(TEXT("A 70 cm vertical face has no climbing route"),Complete(Route({600,-1200,0},{1000,-1200,70})));

    // An author can remove a platform without managing cached link actors. The normal Play hook rebakes it.
    Fixtures[0]->Destroy();
    FEditorDelegates::PreBeginPIE.Broadcast(false);
    int32 DerivedActors=0;
    bool StaleLink=false;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        if (!It->ActorHasTag(TEXT("LDDerivedLedgeLinks"))) { continue; }
        ++DerivedActors;
        if (const auto* Links=It->FindComponentByClass<UNavLinkComponent>())
        {
            for (const auto& Link : Links->Links)
            {
                StaleLink|=FMath::Abs(Link.Left.X)<400 && FMath::Abs(Link.Left.Y)<400 && Link.Left.Z>400;
            }
        }
    }
    TestEqual(TEXT("Ledge walking disabled produces no downward link actors"),DerivedActors,0);
    TestFalse(TEXT("Play preparation removes links from a deleted platform"),StaleLink);
    return !HasAnyErrors();
}

// B01: the Boss stood on the low floor beside a raised top in L_Demo; a tall navmesh projection of its foot answered with
// that top (a 71 cm rise), so every route from it was refused and the Boss froze. Its own layer has navmesh within reach,
// and the planner's start now prefers it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPlanStartLayer, "Lockdown.Rules.DemoMotionProbe.PlanStartLayer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPlanStartLayer::RunTest(const FString& Parameters)
{
    UWorld* World=UEditorLoadingAndSavingUtils::LoadMap(
        FPackageName::LongPackageNameToFilename(LDDemoEntry::WorldMap,FPackageName::GetMapPackageExtension()));
    if (!TestNotNull(TEXT("Authored world"),World)) { return false; }
    FlushAsyncLoading();
    auto* Nav=FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
    const ANavigationData* Data=Nav?Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate):nullptr;
    if (!TestNotNull(TEXT("Saved native nav data"),Data)) { return false; }
    const ALDCharacter* Body=GetDefault<ALDCharacter>();
    const double Reach=Body->GetCapsuleComponent()->GetUnscaledCapsuleRadius()*2.;
    const double Step=Body->GetCharacterMovement()->MaxStepHeight;
    const FVector Foot(682.006,2020.499,500.550);
    FNavLocation Tall;
    if (Data->ProjectPoint(Foot,Tall,FVector(Reach,Reach,500.)))
    {
        AddInfo(FString::Printf(TEXT("A tall projection of the foot answers %s (%.1f cm up)"),*Tall.Location.ToString(),Tall.Location.Z-Foot.Z));
    }
    FVector Layer;
    if (!TestTrue(TEXT("The foot's own layer has navmesh within reach and one step"),
        LDPathSteering::SameLayerNavPoint(*Data,Foot,Reach,Step,Layer))) { return false; }
    TestTrue(TEXT("That point is on the floor the Boss stands on"),FMath::Abs(Layer.Z-Foot.Z)<=Step && FVector::Dist2D(Layer,Foot)<=Reach);
    FPathFindingQuery Query(World,*Data,Layer,FVector(329.406,1093.551,500.550));
    Query.SetAllowPartialPaths(false);
    const FPathFindingResult Result=Nav->FindPathSync(Data->GetConfig(),Query);
    TestTrue(TEXT("From it the Boss has a complete route back to its first waypoint"),
        Result.IsSuccessful() && Result.Path.IsValid() && !Result.Path->IsPartial());
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDReachableFieldResources, "Lockdown.Rules.FieldEcology.ReachableResources",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDReachableFieldResources::RunTest(const FString& Parameters)
{
    UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(
        FPackageName::LongPackageNameToFilename(LDDemoEntry::WorldMap, FPackageName::GetMapPackageExtension()));
    if (!TestNotNull(TEXT("Saved Demo world"), World)) { return false; }
    ON_SCOPE_EXIT { UEditorLoadingAndSavingUtils::NewBlankMap(false); };
    FlushAsyncLoading();
    FAssetCompilingManager::Get().FinishAllCompilation();

    auto* Registry = World->GetSubsystem<ULDMapRegistry>();
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    TArray<LDFieldPacing::FPoint> Points;
    FString Error;
    if (!TestNotNull(TEXT("Map registry"), Registry)
        || !TestTrue(TEXT("Load runtime content"), LDDemoEntry::LoadRuntimeContent(Content, Error))
        || !TestTrue(TEXT("Bind the saved map"), Registry->Rebuild(Error))
        || !TestTrue(TEXT("The saved map can stock its lockers"), LDFieldEcology::ResolveLockerPoints(*Registry, *Content, Points, Error)))
    {
        AddInfo(Error);
        return false;
    }
    const FVector FieldFoot = Points[0].PositionCm;
    TArray<ATargetPoint*> Lockers;
    for (TActorIterator<ATargetPoint> It(World); It; ++It)
    {
        if (It->Tags.ContainsByPredicate([](FName Tag) { return Tag.ToString().StartsWith(TEXT("LDSceneAnchor:locker_")); }))
        {
            Lockers.Add(*It);
        }
    }
    // A flat, capsule-clear platform with a one-way link back to the field. An outgoing route alone used to pass
    // random resource sampling, and the locker draw used all grounded anchors without looking for a route.
    const FVector Top = FieldFoot + FVector(300, 0, 1000);
    const FVector Center = Top - FVector(0, 0, 25);
    auto* Platform = World->SpawnActor<AActor>();
    Platform->Tags.Add(LDDemoWorld::TerrainTag);
    auto* Box = NewObject<UBoxComponent>(Platform);
    Platform->SetRootComponent(Box);
    Platform->AddInstanceComponent(Box);
    Box->SetBoxExtent(FVector(240, 240, 25));
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Box->SetMobility(EComponentMobility::Static);
    Box->SetCanEverAffectNavigation(true);
    Box->SetWorldLocation(Center);
    Box->RegisterComponent();
    auto* Links = NewObject<UNavLinkComponent>(Platform);
    Platform->AddInstanceComponent(Links);
    Links->SetupAttachment(Box);
    FNavigationLink& Link = Links->Links[0];
    Link.Left = Top - Center;
    Link.Right = FieldFoot - Center;
    Link.Direction = ENavLinkDirection::LeftToRight;
    Links->RegisterComponent();
    const FName IsolatedId(TEXT("locker_reachability_test"));
    auto* IsolatedLocker = World->SpawnActor<ATargetPoint>(Top, FRotator::ZeroRotator);
    IsolatedLocker->Tags.Add(TEXT("LDSceneAnchor:locker_reachability_test"));
    Lockers.Add(IsolatedLocker);

    LDFieldEcology::FGroundSampler Sampler;
    if (!TestTrue(TEXT("Bake navigation for the temporary platform"), ULDSceneAuthoringLibrary::BakeNavigation(World, Error))
        || !TestTrue(TEXT("The platform still binds as valid authoring support"), Registry->Rebuild(Error))
        || !TestTrue(TEXT("Initialize the field sampler"), Sampler.Initialize(*Registry, *Content, Error)))
    {
        AddInfo(Error);
        return false;
    }
    FLDLegalGround Ground;
    FVector Surface;
    if (!TestTrue(TEXT("The sampler sees the fixture's upper surface"), Registry->ResolveWalkableGround(FVector2D(Top), Surface)
        && Surface.Equals(Top, 1.))) { AddInfo(FString::Printf(TEXT("Expected %s, found %s"), *Top.ToString(), *Surface.ToString())); return false; }
    if (!TestTrue(TEXT("The platform has an outgoing route toward capture"), Sampler.Resolve(FVector2D(Top), Ground, 0.,
        LDFieldEcology::FGroundSampler::ERoute::ToCapture))) { return false; }
    TestFalse(TEXT("The platform cannot receive a map recovery pack"), Sampler.Resolve(FVector2D(Top), Ground));
    TestFalse(TEXT("The flat platform cannot receive an airdrop"), Sampler.Resolve(FVector2D(Top), Ground, 200.));
    if (!TestTrue(TEXT("Other reachable lockers still supply the draw"),
        LDFieldEcology::ResolveLockerPoints(*Registry, *Content, Points, Error))) { AddInfo(Error); return false; }
    // 3B (product decision 2026-12): an anchor with no complete route (a rooftop) is not drawn where it was authored; it
    // stands on the nearest reachable flat street foot instead (LD_LOCKER_POINT_RELOCATED), or is skipped.
    const auto Reachable = [&](const LDFieldPacing::FPoint& Point, FLDLegalGround& OutGround)
    {
        const FLDMapBinding* Binding = Registry->Resolve(Point.Id, Registry->Generation);
        if (!Binding) { return false; }
        FString Reason;
        return FVector2D::Distance(FVector2D(Binding->Position), FVector2D(Point.PositionCm)) <= 1.
            ? Sampler.ResolveAnchor(*Binding, OutGround, Reason)
            : Sampler.Resolve(FVector2D(Point.PositionCm), OutGround, LDFieldEcology::LockerRelocateFlatCm);
    };
    const LDFieldPacing::FPoint* Isolated = Points.FindByPredicate([&](const LDFieldPacing::FPoint& Point) { return Point.Id == IsolatedId; });
    TestTrue(TEXT("The isolated locker is never drawn on its unreachable platform"), !Isolated || (Isolated->PositionCm.Z < Top.Z - 500.
        && Reachable(*Isolated, Ground)));

    FLDLockerState Draw;
    if (!TestTrue(TEXT("Stock lockers using the filtered pool"), Draw.Begin(Content->Get().Parameters, Points, 445, Error)))
    { AddInfo(Error); return false; }
    for (int32 Index = 0; Index < Draw.Lockers.Num(); ++Index)
    {
        const auto& Locker = Draw.Lockers[Index];
        const auto* Binding = Registry->Resolve(Locker.Point.Id, Registry->Generation);
        if (!TestNotNull(TEXT("Stocked locker keeps its authored binding"), Binding)
            || !TestTrue(TEXT("A player has a complete route to the stocked locker"), Reachable(Locker.Point, Ground)))
        { AddInfo(Error); return false; }
        const FGuid Player = FGuid::NewGuid();
        const LDFieldPacing::FPresence Presence{Player, Ground.SurfaceCm};
        TArray<TPair<int32, FGuid>> Opened;
        bool bChanged = false;
        Draw.Step(Locker.AppearT, MakeArrayView(&Presence, 1), Opened, bChanged);
        Draw.Step(Locker.AppearT + Draw.ChannelMs, MakeArrayView(&Presence, 1), Opened, bChanged);
        TestTrue(TEXT("A player at the end of the route can collect the locker reward"),
            Opened.Contains(TPair<int32, FGuid>(Index, Player)));
    }

    for (auto* Locker : Lockers) { Locker->SetActorLocation(Top); }
    if (!TestTrue(TEXT("All relocated lockers still have local floor support"), Registry->Rebuild(Error))
        || !TestTrue(TEXT("Reinitialize the field sampler on the rebuilt revision"), Sampler.Initialize(*Registry, *Content, Error)))
    { AddInfo(Error); return false; }
    if (!TestTrue(TEXT("An entirely rooftop locker pool still stocks from relocated street feet"),
        LDFieldEcology::ResolveLockerPoints(*Registry, *Content, Points, Error))) { AddInfo(Error); return false; }
    for (int32 Index = 0; Index < Points.Num(); ++Index)
    {
        const LDFieldPacing::FPoint& Point = Points[Index];
        TestTrue(FString::Printf(TEXT("Relocated %s leaves the platform for reachable ground"), *Point.Id.ToString()),
            Point.PositionCm.Z < Top.Z - 500. && Reachable(Point, Ground));
        for (int32 Other = Index + 1; Other < Points.Num(); ++Other)
        {
            TestTrue(TEXT("Relocated lockers keep their spacing"),
                FVector2D::Distance(FVector2D(Point.PositionCm), FVector2D(Points[Other].PositionCm)) >= LDFieldEcology::LockerRelocateSpacingCm);
        }
    }
    return !HasAnyErrors();
}
