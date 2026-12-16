#include "Art/LDStaticScene.h"
#include "Art/LDStaticSceneEditor.h"
#include "LDSceneAuthoringLibrary.h"
#include "Art/LDArtPlacement.h"
#include "Development/LDDemoContentCatalog.h"
#include "AssetCompilingManager.h"
#include "Components/StaticMeshComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Editor.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "Framework/LDDemoEntry.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "Character/LDCharacter.h"
#include "World/LDNativeGround.h"
#include "World/LDSpawnPlacement.h"
#include "Components/BoxComponent.h"
#include "World/LDLayoutPoint.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Vision/LDVisionDirector.h"
#include "Region/LDMapDefinition.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "World/LDBreakableProp.h"

namespace
{
inline FLDDemoVisionRangeParameters LDVisionTestRange()
{
    FLDDemoVisionRangeParameters Range;
    Range.NeutralHeightCm = {35,1}; Range.FullHeightCm = {120,1};
    Range.UphillRadiusBp = 7500; Range.DownhillRadiusBp = 12500;
    return Range;
}

struct FSceneFixture
{
    UWorld* World = nullptr;
    ULDArtCatalog* Catalog = nullptr;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    TSharedPtr<const FLDDemoWorldGeometry> Geometry;
    AStaticMeshActor* Tree = nullptr;
    FString Error;
    bool Load()
    {
        World = UEditorLoadingAndSavingUtils::LoadMap(FPackageName::LongPackageNameToFilename(
            LDDemoEntry::WorldMap, FPackageName::GetMapPackageExtension()));
        Catalog = LoadObject<ULDArtCatalog>(nullptr, ULDArtCatalog::AssetPath);
        if (!World || !Catalog || !LDArt::LoadDemoWorld(Content, Geometry, Error)) { return false; }
        FAssetCompilingManager::Get().FinishAllCompilation();
        return true;
    }
    // The production map may replace or remove every saved tree. Tests that exercise a registered blocker
    // place their own: a licensed visual over a hidden collision instance bound to an approved cylinder identity.
    bool AddTree(const FVector& At)
    {
        const auto* Cylinder = Geometry->Blockers.FindByPredicate([](const FLDDemoWorldBlocker& B) { return B.Shape == ELDDemoWorldBlockerShape::Cylinder; });
        auto* Shape = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
        if (!Cylinder || !Shape || Catalog->Props.IsEmpty() || !Catalog->Props[0].Mesh)
        { Error = TEXT("Approved world has a cylinder blocker and the catalog has a licensed prop."); return false; }
        const double Radius = double(Cylinder->RadiusCm.Numerator) / Cylinder->RadiusCm.Denominator;
        const double Height = double(Cylinder->HeightCm.Numerator) / Cylinder->HeightCm.Denominator;
        Tree = World->SpawnActor<AStaticMeshActor>(At, FRotator::ZeroRotator);
        Tree->Tags = { FName(*Cylinder->Id), LDDemoWorld::StaticGeometryTag, LDStaticScene::VisualTag,
            FName(*(TEXT("LDSceneZone:") + LDArt::ZoneId(ELDArtZone::Blocker))) };
        auto* Visual = Tree->GetStaticMeshComponent();
        Visual->SetMobility(EComponentMobility::Static);
        Visual->SetStaticMesh(Catalog->Props[0].Mesh);
        Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Visual->SetCollisionResponseToAllChannels(ECR_Ignore);
        Visual->SetCanEverAffectNavigation(false);
        if (Catalog->Props[0].bFadeable) { Visual->ComponentTags.Add(ULDArtCatalog::FadeableTag); }
        auto* Body = NewObject<UStaticMeshComponent>(Tree, TEXT("TreeCollision"));
        Body->CreationMethod = EComponentCreationMethod::Instance;
        Body->SetupAttachment(Visual);
        Body->SetMobility(EComponentMobility::Static);
        Body->SetStaticMesh(Shape);
        Body->SetRelativeLocation(FVector(0, 0, Height * .5));
        Body->SetRelativeScale3D(FVector(Radius / 50., Radius / 50., Height / 100.));
        Body->SetCollisionProfileName(TEXT("BlockAll"));
        Body->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
        Body->SetVisibility(false);
        Body->ComponentTags.Add(LDStaticScene::CollisionTag);
        Tree->AddInstanceComponent(Body);
        Body->RegisterComponent();
        return true;
    }
    ~FSceneFixture() { UEditorLoadingAndSavingUtils::NewBlankMap(false); }
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDStaticScenePersistence, "Lockdown.Rules.StaticScene.PersistenceAndBinding",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDStaticScenePersistence::RunTest(const FString& Parameters)
{
    FSceneFixture F;
    if (!TestTrue(TEXT("Saved formal scene loads without requiring a template decoration: ")+F.Error,F.Load())) { return false; }
    auto* Registry=F.World->GetSubsystem<ULDMapRegistry>();
    if(!TestTrue(TEXT("Current authored scene binds: ")+F.Error,Registry->Rebuild(F.Error))){return false;}
    const auto* Definition=LoadObject<ULDMapDefinition>(nullptr,LDDemoEntry::WorldDefinition);
    if(!TestNotNull(TEXT("Saved world definition"),Definition)){return false;}
    FLDDemoWorldGeometry Base;
    TestTrue(TEXT("Authoring reads its complete saved geometry"),Definition->ReadSavedForEditing(Base,F.Error)
        &&FLDDemoWorldGeometry::StaticStruct()->CompareScriptStruct(&Base,F.Geometry.Get(),PPF_None));
    TArray<FName> SavedStarts;
    APlayerStart* EditedStart = nullptr;
    for (TActorIterator<APlayerStart> It(F.World); It; ++It)
    {
        if (It->IsEditorOnly()) { continue; }
        SavedStarts.Add(It->PlayerStartTag);
        if (!EditedStart) { EditedStart = *It; }
    }
    const auto InitialRoster = Registry->FieldSpawnAnchors();
    TestEqual(TEXT("Every saved field start is in the live spawn pool"), InitialRoster.Num(), SavedStarts.Num());
    TestTrue(TEXT("The live pool contains only identities from the saved map"),
        !InitialRoster.ContainsByPredicate([&SavedStarts](FName Id) { return !SavedStarts.Contains(Id); }));
    if (!TestNotNull(TEXT("An authored field start to edit"), EditedStart)) { return false; }
    const FName BeforeEditing = EditedStart->PlayerStartTag;
    const FName NewIdentity(TEXT("regression_field_start"));
    EditedStart->PlayerStartTag = NewIdentity;
    const bool bRebound = Registry->Rebuild(F.Error);
    if (TestTrue(TEXT("An edited field start binds without exporting the old roster: ") + F.Error, bRebound))
    {
        const auto EditedRoster = Registry->FieldSpawnAnchors();
        TestTrue(TEXT("The edited identity enters the live pool"), EditedRoster.Contains(NewIdentity));
        TestFalse(TEXT("The old identity leaves the live pool"), EditedRoster.Contains(BeforeEditing));
        const auto* Spawn = Registry->Resolve(NewIdentity, Registry->Generation);
        TestTrue(TEXT("The new live binding uses the saved player start coordinates"), Spawn
            && FVector2D(Spawn->Position).Equals(FVector2D(EditedStart->GetActorLocation()), .001));
    }
    EditedStart->PlayerStartTag = BeforeEditing;
    if (!TestTrue(TEXT("The original field roster rebinds"), Registry->Rebuild(F.Error))) { return false; }
    TStrongObjectPtr<ULDMapDefinition> Damaged(DuplicateObject<ULDMapDefinition>(Definition,GetTransientPackage()));
    Damaged->Checksum=TEXT("invalid");
    TestFalse(TEXT("Altered checksum is refused"),Damaged->ReadSavedForEditing(Base,F.Error));
    Damaged->Checksum=Definition->Checksum;Damaged->SourceJson+=TEXT(" ");
    TestFalse(TEXT("Altered saved bytes are refused"),Damaged->ReadSavedForEditing(Base,F.Error));
    const auto* Rest=Registry->Resolve(TEXT("rest_spawn_0"),Registry->Generation);
    if(!TestNotNull(TEXT("Semantic rest spawn"),Rest)){return false;}
    // This test owns its meshes. The production map may replace or remove every old tree, wall and visual overlay.
    const FVector Centre(Rest->Position.X,Rest->Position.Y,10000);
    auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
    const auto Place=[&](FVector At,FVector Scale)
    {
        auto* A=F.World->SpawnActor<AStaticMeshActor>();auto* C=A->GetStaticMeshComponent();
        C->SetStaticMesh(Cube);C->SetCollisionProfileName(TEXT("BlockAll"));
        A->SetActorScale3D(Scale);A->SetActorLocation(At);return A;
    };
    Place(Centre-FVector(0,0,50),FVector(40,40,1));
    auto* Model=Place(Centre+FVector(0,0,200),FVector(1,1,4));
    auto* Part=Model->GetStaticMeshComponent();
    Part->SetCollisionResponseToChannel(ECC_GameTraceChannel2,ECR_Block);
    const FString Name=Model->GetName();
    if(!TestTrue(TEXT("Ordinary untagged native meshes bind"),Registry->Rebuild(F.Error))){return false;}
    const auto Revision=Registry->Revision();
    const FVector Before=Model->GetActorLocation(),Delta(600,200,0);
    const auto Hit=[&](const FVector& At)
    {
        FCollisionQueryParams Q;
        for(TActorIterator<AActor> It(F.World);It;++It){if(*It!=Model){Q.AddIgnoredActor(*It);}}
        FHitResult H;
        return F.World->LineTraceSingleByChannel(H,At-FVector(150,0,0),At+FVector(150,0,0),ECC_Pawn,Q)&&H.GetComponent()==Part;
    };
    TestTrue(TEXT("Authored native collision is queryable"),Hit(Before));
    Model->SetActorLocation(Before+Delta);
    TestFalse(TEXT("Moving a mesh clears its previous collision"),Hit(Before));
    TestTrue(TEXT("Collision follows the moved mesh"),Hit(Before+Delta));
    TestTrue(TEXT("A moved native mesh binds without export"),Registry->Rebuild(F.Error));
    TestTrue(TEXT("The physics edit invalidates the world revision"),Registry->Revision()!=Revision);
    FLDSightGeometry Sight;
    const auto Bind=[&]() {return Registry->Rebuild(F.Error)&&Sight.Build(*Registry->GetGeometry(),Registry->Revision(),
        F.Content->Get().Parameters.VisionRadiusCm,F.Content->Get().Parameters.VisionRange,F.Error,F.World);};
    const FVector Left=Centre+Delta-FVector(100,0,0),Right=Centre+Delta+FVector(100,0,0);
    TestTrue(TEXT("Moved native sight binds"),Bind());
    TestEqual(TEXT("The moved native mesh blocks its actual sight location"),Sight.Trace(Left,Right),ELDSightResult::Blocked);
    Part->SetCollisionResponseToChannel(ECC_GameTraceChannel2,ECR_Ignore);
    TestTrue(TEXT("A sight channel edit rebinds"),Bind());
    TestEqual(TEXT("Pawn collision alone does not block sight"),Sight.Trace(Left,Right),ELDSightResult::Visible);
    Part->SetCollisionResponseToChannel(ECC_GameTraceChannel2,ECR_Block);
    const FString Directory=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Artifacts/StaticSceneTest/"));
    IFileManager::Get().MakeDirectory(*Directory,true);FPackageName::RegisterMountPoint(TEXT("/LDStaticSceneTest/"),Directory);
    ON_SCOPE_EXIT {UEditorLoadingAndSavingUtils::NewBlankMap(false);FPackageName::UnRegisterMountPoint(TEXT("/LDStaticSceneTest/"),Directory);};
    if(!TestTrue(TEXT("Edited native scene saves into an isolated fixture"),UEditorLoadingAndSavingUtils::SaveMap(F.World,TEXT("/LDStaticSceneTest/NativeMoved")))){return false;}
    F.World=UEditorLoadingAndSavingUtils::LoadMap(Directory/TEXT("NativeMoved.umap"));
    if(!TestNotNull(TEXT("Native fixture reopens"),F.World)){return false;}
    Model=nullptr;
    for(TActorIterator<AStaticMeshActor> It(F.World);It;++It){if(It->GetName()==Name){Model=*It;break;}}
    if(!TestNotNull(TEXT("Authored model survives reopen"),Model)){return false;}
    Part=Model->GetStaticMeshComponent();
    TestTrue(TEXT("Its transform and collision profile persist"),Model->GetActorLocation().Equals(Before+Delta,.01)
        &&Part->GetCollisionResponseToChannel(ECC_Pawn)==ECR_Block&&Part->GetCollisionResponseToChannel(ECC_GameTraceChannel2)==ECR_Block);
    TestTrue(TEXT("Reloaded collision blocks at its edited position"),Hit(Before+Delta));
    Registry=F.World->GetSubsystem<ULDMapRegistry>();Model->Destroy();
    TestTrue(TEXT("Deleting the model rebinds"),Registry->Rebuild(F.Error));
    Sight.Build(*Registry->GetGeometry(),Registry->Revision(),F.Content->Get().Parameters.VisionRadiusCm,F.Content->Get().Parameters.VisionRange,F.Error,F.World);
    TestEqual(TEXT("Deleted geometry leaves no stale sight blocker"),Sight.Trace(Left,Right),ELDSightResult::Visible);
    return !HasAnyErrors();
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDStaticSceneCopy, "Lockdown.Rules.StaticScene.CopyIdentityAndSafety",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDStaticSceneCopy::RunTest(const FString& Parameters)
{
    FSceneFixture F;
    if (!TestTrue(TEXT("Saved formal scene loads: ") + F.Error, F.Load())) { return false; }
    FVector TreeAt;
    const auto* Cylinder = F.Geometry->Blockers.FindByPredicate([](const FLDDemoWorldBlocker& B) { return B.Shape == ELDDemoWorldBlockerShape::Cylinder; });
    if (!TestNotNull(TEXT("Approved world has a cylinder blocker identity"), Cylinder)
        || !TestTrue(TEXT("Cylinder centre parses: ") + F.Error, Cylinder->CenterCm.ToVector(TreeAt, F.Error))
        || !TestTrue(TEXT("Test-owned registered tree is placed: ") + F.Error, F.AddTree(FVector(TreeAt.X, TreeAt.Y, 10000)))) { return false; }
    FLDDemoWorldGeometry Baseline;
    if (!TestTrue(TEXT("Current editable scene projects"), LDStaticScene::ProjectRuntimeGeometry(*F.World, *F.Geometry, Baseline, F.Error))) { return false; }
    auto* System = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
    auto* Copy = Cast<AStaticMeshActor>(System->DuplicateActor(F.Tree, F.World, FVector(600, 200, 0)));
    if (!TestNotNull(TEXT("Standard editor duplication creates a tree"), Copy)) { return false; }
    TestTrue(TEXT("Copied tree includes its collision"), LDStaticScene::Collision(*Copy) != Copy->GetStaticMeshComponent());
    FLDDemoWorldGeometry Projected;
    TestFalse(TEXT("Explicit source export requires unique identities"), LDStaticScene::ProjectGeometry(*F.World, *F.Geometry, Projected, F.Error));
    TestTrue(TEXT("Play derives stable identities for an ordinary duplicate"), LDStaticScene::ProjectRuntimeGeometry(*F.World, *F.Geometry, Projected, F.Error));
    TestEqual(TEXT("Play retains the copied blocker"), Projected.Blockers.Num(), Baseline.Blockers.Num() + 1);
    TestTrue(TEXT("Synchronization assigns a fresh copy identity: ") + F.Error, LDStaticSceneEditor::NormalizeCopies(*F.World, *F.Geometry, F.Error));
    TestTrue(TEXT("Both copied collision bodies enter the scene projection: ") + F.Error, LDStaticScene::ProjectRuntimeGeometry(*F.World, *F.Geometry, Projected, F.Error));
    TestEqual(TEXT("The extra tree is retained, not ignored"), Projected.Blockers.Num(), Baseline.Blockers.Num() + 1);
    TSet<FString> Ids;
    for (const auto& B : Projected.Blockers) { Ids.Add(B.Id); }
    TestEqual(TEXT("Every blocker identity is unique"), Ids.Num(), Projected.Blockers.Num());
    Copy->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
    TArray<FLDArtDecoration> Rows; TArray<FString> Hidden;
    TestFalse(TEXT("Accidental canopy collision is explicitly rejected"), LDStaticScene::Read(*F.World, *F.Catalog, Rows, Hidden, F.Error));
    Copy->SetActorRotation(FRotator(24, 41, 17));
    Copy->SetActorScale3D(FVector(-.7, 1.3, .4));
    TestTrue(TEXT("Rotated, mirrored and nonuniform meshes remain playable"), LDStaticScene::ProjectRuntimeGeometry(*F.World, *F.Geometry, Projected, F.Error));
    // Rebuilding after a terrain move uses native support and moves runtime anchors, without changing editor markers.
    auto* Registry = F.World->GetSubsystem<ULDMapRegistry>();
    Copy->Destroy();
    if (!TestTrue(TEXT("Native scene binds after deleting the copied collision"), Registry->Rebuild(F.Error))) { return false; }
    // Only ramps the scene still binds by identity keep the approved half-level tier; replaced ramps are ordinary native terrain.
    for (const auto& Ramp : Registry->GetGeometry()->Ramps)
    {
        FVector Centre = FVector::ZeroVector;
        for (const auto& Corner : Ramp.PolygonCm)
        { FVector Point; if (!Corner.ToVector(Point, F.Error)) { return false; } Centre += Point; }
        Centre /= Ramp.PolygonCm.Num();
        TestEqual(TEXT("Native ramps retain the approved half-level sight tier"), Registry->GetTerrain().Tier(FVector2D(Centre)), 2 * Ramp.LowerLevel + 1);
    }
    const auto* Rest = Registry->Resolve(TEXT("rest_spawn_0"), Registry->Generation);
    FHitResult Support;
    if (!TestNotNull(TEXT("Required rest spawn is bound"), Rest)
        || !TestTrue(TEXT("Required spawn has actual support"), Registry->TraceGround(
            Rest->Position + FVector(0,0,100), Rest->Position - FVector(0,0,100), Support))) { return false; }
    auto* Floor = Cast<AStaticMeshActor>(Support.GetActor());
    if (!TestNotNull(TEXT("Editable native ground"), Floor)) { return false; }
    Floor->SetActorLocation(Floor->GetActorLocation() + FVector(0, 0, 10));
    TestTrue(TEXT("Ground height edits bind from actual collision"), Registry->Rebuild(F.Error));
    Floor->Destroy();
    TestFalse(TEXT("Missing ground under required points still fails clearly"), Registry->Rebuild(F.Error));
    TestTrue(TEXT("Failure identifies the ground problem"), F.Error.Contains(TEXT("NotGrounded")));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDStaticSceneReplacementFloor, "Lockdown.Rules.StaticScene.ReplacementFloorAndOverlay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDStaticSceneReplacementFloor::RunTest(const FString& Parameters)
{
    FSceneFixture F;
    if (!TestTrue(TEXT("Saved editable scene loads: ") + F.Error, F.Load())) { return false; }
    auto* Registry = F.World->GetSubsystem<ULDMapRegistry>();
    if (!TestTrue(TEXT("Authored scene binds: ") + F.Error, Registry->Rebuild(F.Error))) { return false; }
    const auto* Rest = Registry->Resolve(TEXT("rest_spawn_0"), Registry->Generation);
    FHitResult Support;
    if (!TestNotNull(TEXT("Required rest spawn is bound"), Rest)
        || !TestTrue(TEXT("Required spawn has actual support"), Registry->TraceGround(
            Rest->Position + FVector(0,0,100), Rest->Position - FVector(0,0,100), Support))) { return false; }
    auto* Original = Cast<AStaticMeshActor>(Support.GetActor());
    if (!TestNotNull(TEXT("Editable supporting mesh exists"), Original)) { return false; }
    const FBox Bounds = Support.GetComponent()->GetBodyInstance()->GetBodyBounds();
    auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    const auto Floor = [&](const FVector& Centre, const FVector& Size)
    {
        auto* Actor = F.World->SpawnActor<AStaticMeshActor>(Centre, FRotator::ZeroRotator);
        auto* Part = Actor->GetStaticMeshComponent();
        Part->SetStaticMesh(Cube);
        Actor->SetActorScale3D(Size / 100.);
        Part->SetCollisionProfileName(TEXT("BlockAll"));
        Part->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
        return Actor;
    };
    // New meshes have no project tags and deliberately do not respond to the old custom ground channel.
    const FVector Size(Bounds.GetSize().X, Bounds.GetSize().Y, FMath::Max(10., Bounds.GetSize().Z));
    const FVector Centre(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z - Size.Z * .5);
    auto* Left = Floor(Centre - FVector(Size.X * .25,0,0), FVector(Size.X * .5,Size.Y,Size.Z));
    auto* Right = Floor(Centre + FVector(Size.X * .25,0,0), FVector(Size.X * .5,Size.Y,Size.Z));
    Original->Destroy();
    TestTrue(TEXT("Deleting the supporting floor and replacing it with two ordinary collision meshes plays: ") + F.Error, Registry->Rebuild(F.Error));
    FHitResult Hit;
    TestTrue(TEXT("Pointer/terrain ray finds ordinary replacement collision"), Registry->TraceGround(
        FVector(Centre.X,Centre.Y,1000),FVector(Centre.X,Centre.Y,-1000),Hit));
    const double Top = Bounds.Max.Z;
    auto* Overlay = Floor(FVector(Centre.X,Centre.Y,Top+2.5),FVector(Size.X,Size.Y,5));
    TestTrue(TEXT("A thin collision overlay updates standing heights: ") + F.Error, Registry->Rebuild(F.Error));
    TestTrue(TEXT("Overlay is the native support on flat terrain"), Registry->TraceGround(
        FVector(Centre.X,Centre.Y,1000),FVector(Centre.X,Centre.Y,-1000),Hit) && Hit.GetActor()==Overlay);
    const auto* Spawn = Registry->Resolve(TEXT("rest_spawn_0"),Registry->Generation);
    if (TestNotNull(TEXT("Spawn remains bound"), Spawn))
    { TestEqual(TEXT("Spawn height follows overlay"), Spawn->Position.Z, Top+5); }
    auto* Body = F.World->SpawnActor<ALDCharacter>(FVector(Centre.X,Centre.Y,Top+95),FRotator::ZeroRotator);
    TestTrue(TEXT("Pawn bodies do not become ground"), Registry->TraceGround(FVector(Centre.X,Centre.Y,1000),FVector(Centre.X,Centre.Y,-1000),Hit)
        && Hit.GetActor()==Overlay);
    Body->Destroy();
    auto* VisualOnly = Floor(FVector(Centre.X,Centre.Y,Top+25),FVector(Size.X,Size.Y,5));
    VisualOnly->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
    VisualOnly->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel1,ECR_Block);
    TestTrue(TEXT("A surface that does not block characters does not prevent Play: ") + F.Error, Registry->Rebuild(F.Error));
    FCollisionShape Capsule;
    FLDLegalGround Standing;
    ELDWorldQueryFailure Failure;
    const auto* RestSpawn = Registry->Resolve(TEXT("rest_spawn_0"), Registry->Generation);
    if (!TestNotNull(TEXT("Rest spawn remains bound under a visual overlay"), RestSpawn)
        || !TestTrue(TEXT("Approved body capsule"), ULDMapRegistry::ContentCapsule(*F.Content, Capsule, F.Error))
        || !TestTrue(TEXT("Rest spawn ground remains legal"), Registry->QueryGround(Registry->Revision(), RestSpawn->Position,
            Capsule, RestSpawn->Surface, Standing, Failure, F.Error))) { return false; }
    TestFalse(TEXT("The same non-Pawn-blocking overlay also permits actual body placement"),
        LDSpawnPlacement::OverlapsStatic(*F.World, LDSpawnPlacement::StandingOrigin(Standing), Capsule));
    const FVector RequiredFoot = RestSpawn->Position;
    Overlay->Destroy(); Left->Destroy(); Right->Destroy(); VisualOnly->Destroy();
    // Authored scenes may contain another genuine floor below the replaced one. Remove that support
    // too in this disposable world, so the assertion tests missing ground rather than a layered layout.
    const auto Query = LDNativeGround::Query(*F.World);
    TSet<UPrimitiveComponent*> Removed;
    FHitResult Remaining;
    while (LDNativeGround::Trace(*F.World, Remaining, RequiredFoot + FVector(0,0,100000),
        RequiredFoot - FVector(0,0,100000), Query))
    {
        auto* Part = Remaining.GetComponent();
        if (!Part || Removed.Contains(Part)) { AddError(TEXT("Failed to remove test support")); return false; }
        Removed.Add(Part);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
    TestFalse(TEXT("Removing actual support still refuses unsafe spawn"), Registry->Rebuild(F.Error));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOptionalAnchorMinimums, "Lockdown.Rules.StaticScene.OptionalAnchorMinimums",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #293 acceptance: the mini flag and locker points are whatever the saved level holds, but a level whose
// definition declares a kind (the Demo world) fails clearly once it holds fewer than that kind's minimum.
bool FLDOptionalAnchorMinimums::RunTest(const FString& Parameters)
{
    auto* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
    ON_SCOPE_EXIT { UEditorLoadingAndSavingUtils::NewBlankMap(false); };
    auto* Floor = World->SpawnActor<AStaticMeshActor>();
    Floor->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
    Floor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->SetActorScale3D(FVector(100,100,1));
    Floor->SetActorLocation(FVector(0,0,-50));
    FLDDemoWorldGeometry Base, Projected;
    auto& Surface = Base.Surfaces.AddDefaulted_GetRef();
    Surface.Id = TEXT("demo_ground");
    TMap<FString, TArray<ALDLayoutPoint*>> Placed;
    const auto Declare = [&](const TCHAR* Prefix, ELDDemoWorldAnchorKind Kind, int32 Count, double Y)
    {
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const FString Id = FString::Printf(TEXT("%s%d"), Prefix, Index);
            auto& Anchor = Base.Anchors.AddDefaulted_GetRef();
            Anchor.Id = Id; Anchor.Kind = Kind; Anchor.SurfaceId = Surface.Id;
            auto* Point = World->SpawnActor<ALDLayoutPoint>();
            Point->SetActorLocation(FVector(500.0 * Index, Y, 0));
            Point->Tags.Add(FName(*(TEXT("LDSceneAnchor:") + Id)));
            Placed.FindOrAdd(Prefix).Add(Point);
        }
    };
    Declare(LDDemoWorld::MiniFlagPrefix(), ELDDemoWorldAnchorKind::MiniFlag, LDDemoWorld::MinMiniFlags, 0);
    Declare(LDDemoWorld::LockerPrefix(), ELDDemoWorldAnchorKind::Locker, LDDemoWorld::MinLockers, 1000);
    FString Error;
    if (!TestTrue(TEXT("A level holding every declared minimum projects: ") + Error,
        LDStaticScene::ProjectRuntimeGeometry(*World, Base, Projected, Error))) { return false; }
    TestEqual(TEXT("Every saved point becomes an anchor"), Projected.Anchors.Num(),
        LDDemoWorld::MinMiniFlags + LDDemoWorld::MinLockers);
    for (const TCHAR* Prefix : {LDDemoWorld::MiniFlagPrefix(), LDDemoWorld::LockerPrefix()})
    {
        TArray<ALDLayoutPoint*>& Points = Placed.FindChecked(Prefix);
        ALDLayoutPoint* Last = Points.Pop();
        Last->Destroy();
        TestFalse(*FString::Printf(TEXT("Deleting one %s* point below the minimum fails"), Prefix),
            LDStaticScene::ProjectRuntimeGeometry(*World, Base, Projected, Error));
        TestTrue(*FString::Printf(TEXT("The diagnostic names the %s* points"), Prefix), Error.Contains(Prefix));
        for (ALDLayoutPoint* Point : Points) { Point->Destroy(); }
        Points.Reset();
        TestFalse(*FString::Printf(TEXT("Deleting every %s* point fails"), Prefix),
            LDStaticScene::ProjectRuntimeGeometry(*World, Base, Projected, Error));
        // Restore the kind before checking the next one.
        const ELDDemoWorldAnchorKind Kind = Base.Anchors.FindByPredicate([Prefix](const FLDDemoWorldAnchor& A) { return A.Id.StartsWith(Prefix); })->Kind;
        const int32 Minimum = Kind == ELDDemoWorldAnchorKind::MiniFlag ? LDDemoWorld::MinMiniFlags : LDDemoWorld::MinLockers;
        Base.Anchors.RemoveAll([Prefix](const FLDDemoWorldAnchor& A) { return A.Id.StartsWith(Prefix); });
        Declare(Prefix, Kind, Minimum, Kind == ELDDemoWorldAnchorKind::MiniFlag ? 0 : 1000);
    }
    TestTrue(TEXT("Restored, the level projects again: ") + Error, LDStaticScene::ProjectRuntimeGeometry(*World, Base, Projected, Error));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDNativeSightEdits, "Lockdown.Rules.StaticScene.NativeSightEdits",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDNativeSightEdits::RunTest(const FString& Parameters)
{
    auto* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
    ON_SCOPE_EXIT { UEditorLoadingAndSavingUtils::NewBlankMap(false); };
    auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    const auto Place = [&](const FVector& Position, const FVector& Scale)
    {
        auto* Actor = World->SpawnActor<AStaticMeshActor>();
        Actor->GetStaticMeshComponent()->SetStaticMesh(Cube);
        Actor->GetStaticMeshComponent()->SetCollisionProfileName(TEXT("BlockAll"));
        Actor->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore);
        Actor->SetActorScale3D(Scale); Actor->SetActorLocation(Position);
        return Actor;
    };
    auto* Floor = Place(FVector(0,0,-50), FVector(100,100,1));
    auto* Plateau = Place(FVector(0,0,25), FVector(1,4,.5));
    Plateau->Tags = { LDDemoWorld::TerrainTag, TEXT("test_plateau") };
    FLDDemoWorldGeometry Geometry;
    Geometry.LevelStepCm = {50,1}; Geometry.SightSampleHeightCm = {150,1};
    auto& Surface = Geometry.Surfaces.AddDefaulted_GetRef(); Surface.Id = TEXT("test_floor");
    Surface.MinCm.X = {-5000,1}; Surface.MinCm.Y = {-5000,1};
    Surface.MaxCm.X = {5000,1}; Surface.MaxCm.Y = {5000,1};
    auto& Region = Geometry.Plateaus.AddDefaulted_GetRef(); Region.Id = TEXT("test_plateau"); Region.Level = 1;
    for (const FVector2D Corner : {FVector2D(-50,-200), FVector2D(50,-200), FVector2D(50,200), FVector2D(-50,200)})
    {
        auto& Point = Region.PolygonCm.AddDefaulted_GetRef();
        Point.X = {int64(Corner.X),1}; Point.Y = {int64(Corner.Y),1}; Point.Z = {50,1};
    }
    FString Error;
    FLDSightGeometry Sight;
    const auto Bind = [&](int32 Radius = 3000)
    {
        LDDemoWorld::FTerrain Terrain;
        if (!Terrain.Build(Geometry, Error)) { return false; }
        FBox Bounds(FVector(-5000,-5000,-100), FVector(5000,5000,1000));
        for (TActorIterator<AActor> It(World); It; ++It)
        {
            TInlineComponentArray<UPrimitiveComponent*> Parts(*It);
            for (auto* Part : Parts)
            { if (LDNativeGround::IsSupport(*Part)) { Bounds += Part->GetBodyInstance()->GetBodyBounds(); } }
        }
        Terrain.BindScene(*World, Bounds);
        return Sight.Build(Geometry, {TEXT("native_sight"),1,1}, {Radius,1}, LDVisionTestRange(), Error, World, &Terrain);
    };
    if (!TestTrue(TEXT("Native terrain sight binds: ") + Error, Bind())) { return false; }
    const FVector Left(-100,0,0), Right(100,0,0);
    TestEqual(TEXT("Intermediate plateau blocks lower observers even below eye height"), Sight.Trace(Left, Right), ELDSightResult::Blocked);
    Plateau->SetActorLocation(FVector(0,1000,25));
    TestTrue(TEXT("Moved terrain rebinds"), Bind());
    TestEqual(TEXT("The old template polygon no longer occludes"), Sight.Trace(Left, Right), ELDSightResult::Visible);
    Plateau->SetActorLocation(FVector(-100,0,25));
    auto* Wall = Place(FVector(150,0,200), FVector(.5,4,4));
    Wall->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
    TestTrue(TEXT("Higher observer and lower wall bind"), Bind());
    TestEqual(TEXT("A tall wall blocks the actual downhill eye-to-ground ray"),
        Sight.Trace(FVector(-100,0,50), FVector(300,0,0)), ELDSightResult::Blocked);
    Wall->Destroy(); Plateau->Destroy();
    auto* Obstacle = Place(FVector(0,0,200), FVector(.5,4,4));
    Obstacle->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
    TestTrue(TEXT("Sight-ignore obstacle binds"), Bind());
    TestEqual(TEXT("Pawn and ground-aim blocking alone do not hide units"), Sight.Trace(Left, Right), ELDSightResult::Visible);
    Obstacle->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
    TestTrue(TEXT("Explicit sight blocker binds"), Bind());
    TestEqual(TEXT("Same-level explicit sight blocker hides units"), Sight.Trace(Left, Right), ELDSightResult::Blocked);

    // A replacement ramp without an imported id spans several 25 cm half-levels in native collision.
    auto* Ramp = Place(FVector(0,2000,160), FVector(8,4,.1));
    Ramp->Tags.Add(LDDemoWorld::TerrainTag);
    Ramp->SetActorRotation(FRotator(20,0,0));
    const FVector RampLow = Ramp->GetActorTransform().TransformPosition(FVector(-40,0,50));
    const FVector RampHigh = Ramp->GetActorTransform().TransformPosition(FVector(40,0,50));
    const FVector FlatBesideRamp(RampLow.X, 1700, 0);
    if (!TestTrue(TEXT("Native ramp binds"), Bind())) { return false; }
    TestEqual(TEXT("Uphill sight crosses height bands on the ramp"), Sight.Trace(RampLow, RampHigh), ELDSightResult::Visible);
    TestEqual(TEXT("Downhill sight crosses height bands on the ramp"), Sight.Trace(RampHigh, RampLow), ELDSightResult::Visible);
    TestEqual(TEXT("A clear eye ray can see over the low side of a real ramp"), Sight.Trace(FlatBesideRamp, RampHigh), ELDSightResult::Visible);
    const int32 RampCell=LDObservation::CoverageIndex(Sight.CoverageBounds(),FVector2D(RampHigh));
    TArray<uint8> Coverage;
    Sight.Coverage(RampLow, Coverage);
    TestTrue(TEXT("Ground coverage reaches the uphill ramp surface"), LDObservation::CoverageBit(Coverage,RampCell));
    Ramp->Tags.Add(TEXT("LDIndependentRamp"));
    if (!TestTrue(TEXT("An independent ramp binds"), Bind())) { return false; }
    Sight.Coverage(RampLow, Coverage);
    TestTrue(TEXT("Ground coverage projects onto the authored ramp body"), LDObservation::CoverageBit(Coverage,RampCell));
    if (!TestTrue(TEXT("Ramp binds with a shorter sight radius"), Bind(400))) { return false; }
    TestEqual(TEXT("Ramp sight still obeys normal range"), Sight.Trace(RampLow, RampHigh), ELDSightResult::OutOfRange);
    auto* RampWall = Place(FVector(0,2000,335), FVector(.2,4,2));
    RampWall->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
    if (!TestTrue(TEXT("Explicit blocker on the ramp binds"), Bind())) { return false; }
    TestEqual(TEXT("A blocker interrupts uphill sight on the ramp"), Sight.Trace(RampLow, RampHigh), ELDSightResult::Blocked);

    RampWall->Destroy();
    const FQuat RampRotation = Ramp->GetActorQuat();
    const double BaseZ = -RampRotation.RotateVector(FVector(-400, 0, 5)).Z;
    Ramp->SetActorLocation(FVector(0, 2000, BaseZ));
    const FVector GroundAtRampBase(-450, 2000, 0);
    const FVector Uphill = Ramp->GetActorTransform().TransformPosition(FVector(40, 0, 50));
    const FVector GroundBesideRaisedSide(Uphill.X, 1700, 0);
    if (!TestTrue(TEXT("Ramp with a walkable entrance at ground level binds"), Bind())) { return false; }
    TestEqual(TEXT("An observer below the ramp can see a target up its walkable entrance"),
        Sight.Trace(GroundAtRampBase, Uphill), ELDSightResult::Visible);
    TestEqual(TEXT("An observer below the raised side still cannot see onto the ramp"),
        Sight.Trace(GroundBesideRaisedSide, Uphill), ELDSightResult::Blocked);
    Sight.Coverage(GroundAtRampBase, Coverage);
    TestTrue(TEXT("A ramp visible from its base also appears in ground coverage"), LDObservation::CoverageBit(Coverage,RampCell));
    auto* EntranceWall = Place(FVector(-420, 2000, 150), FVector(.2, 4, 3));
    EntranceWall->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
    if (!TestTrue(TEXT("Wall across the ramp entrance binds"), Bind())) { return false; }
    TestEqual(TEXT("A wall across the ramp entrance still blocks sight from below"),
        Sight.Trace(GroundAtRampBase, Uphill), ELDSightResult::Blocked);

    // The playable shoreline extends outside the original rectangle and changes grade below sea level.
    // Neither a native support nor an observation height band is restricted to nonnegative Z.
    const auto BeachPiece = [&](double StartX, double LowZ, double HighZ)
    {
        const double Run = 900.;
        const double Pitch = FMath::RadiansToDegrees(FMath::Atan2(HighZ - LowZ, Run));
        const FRotator Rotation(Pitch, 0, 0);
        const FVector TopCentre(StartX + Run * .5, -2000, (LowZ + HighZ) * .5);
        auto* Piece = Place(TopCentre - Rotation.RotateVector(FVector(0,0,5)),
            FVector(FMath::Sqrt(Run * Run + FMath::Square(HighZ - LowZ)) / 100., 4, .1));
        Piece->SetActorRotation(Rotation);
        Piece->Tags.Add(LDDemoWorld::TerrainTag);
        return Piece;
    };
    auto* LowerBeach = BeachPiece(5100, -180, -90);
    auto* UpperBeach = BeachPiece(6000, -90, 90);
    LowerBeach->Tags.Add(TEXT("demo_ground"));
    const FVector Waterline(5400, -2000, -150), Coast(6600, -2000, 30);
    if (!TestTrue(TEXT("Coastal support outside the authored rectangle binds"), Bind())) { return false; }
    TestTrue(TEXT("Both coastal feet are in the native coverage bounds"), Sight.InBounds(Waterline) && Sight.InBounds(Coast));
    LDDemoWorld::FTerrain CoastalTerrain;
    TestTrue(TEXT("Coastal tier fixture builds"), CoastalTerrain.Build(Geometry, Error));
    CoastalTerrain.BindScene(*World, FBox(FVector(-5000,-5000,-300), FVector(7000,5000,1000)));
    TestTrue(TEXT("Waterline retains a signed negative height band"), CoastalTerrain.Tier(FVector2D(Waterline)) < 0);
    TestEqual(TEXT("A below-zero observer sees itself"), Sight.Trace(Waterline, Waterline), ELDSightResult::Visible);
    TestEqual(TEXT("Changing-grade beach is visible uphill from negative Z"), Sight.Trace(Waterline, Coast), ELDSightResult::Visible);
    TestEqual(TEXT("The same changing-grade beach is visible downhill"), Sight.Trace(Coast, Waterline), ELDSightResult::Visible);
    const int32 CoastCell = LDObservation::CoverageIndex(Sight.CoverageBounds(), FVector2D(Coast));
    Sight.Coverage(Waterline, Coverage);
    TestTrue(TEXT("Beach coverage follows the target support above the observer"),
        LDObservation::CoverageBit(Coverage, CoastCell));

    auto* BeachWall = Place(FVector(6000,-2000,80), FVector(.2,4,4));
    BeachWall->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
    TestTrue(TEXT("A real coastal wall rebinds"), Bind());
    TestEqual(TEXT("A real wall still blocks coastal sight"), Sight.Trace(Waterline, Coast), ELDSightResult::Blocked);
    TestEqual(TEXT("A real coastal wall also blocks downhill sight"), Sight.Trace(Coast, Waterline), ELDSightResult::Blocked);
    BeachWall->Tags.Add(TEXT("NoViewBlock"));
    TestTrue(TEXT("View-transparent coastal prop rebinds"), Bind());
    TestEqual(TEXT("NoViewBlock cannot become an uphill terrain barrier"), Sight.Trace(Waterline, Coast), ELDSightResult::Visible);
    TestEqual(TEXT("View-transparent coastal props remain transparent downhill"), Sight.Trace(Coast, Waterline), ELDSightResult::Visible);
    BeachWall->Destroy();

    auto* CliffLow = Place(FVector(5500,-3000,-185), FVector(8,4,.1));
    auto* CliffHigh = Place(FVector(6400,-3000,-25), FVector(10,4,.1));
    CliffLow->Tags.Add(LDDemoWorld::TerrainTag); CliffHigh->Tags.Add(LDDemoWorld::TerrainTag);
    TestTrue(TEXT("A real negative-height cliff rebinds"), Bind());
    TestEqual(TEXT("A negative-height cliff taller than the virtual eye blocks uphill sight"),
        Sight.Trace(FVector(5700,-3000,-180), FVector(6100,-3000,-20)), ELDSightResult::Blocked);

    auto* Guard = Place(FVector(0,1000,100), FVector(.02,4,2));
    Guard->Tags.Add(TEXT("LDDemoCliffGuard"));
    TWeakObjectPtr<AActor> RemovedGuard(Guard);
    TestEqual(TEXT("Legacy derived collision is retired"), LDNativeGround::RetireLegacyCliffGuards(*World), 1);
    TestFalse(TEXT("Derived actor is destroyed rather than kept as a stale hidden fence"), RemovedGuard.IsValid());
    TestTrue(TEXT("Ordinary authored geometry remains"), IsValid(Floor) && IsValid(Obstacle));
    return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDStaticScenePropClearance, "Lockdown.Rules.StaticScene.PropClearance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// P4-D clearance gate on the saved Demo map: every tactical street prop (hydrant, vehicle or power box, soda cooler) within
// PROP.CaptureClearCm of the capture flagpole, within PROP.DeliveryClearCm of a final_delivery_* gate, or on a narrow bridge
// (walkable clear width below PROP.BridgeClearWidthCm between two drops) is pure debris, on the server too; the objective
// distances are measured here from the semantic anchors alone (LEVEL_AUTHORING_CONTRACT: no fixed coordinates).
bool FLDStaticScenePropClearance::RunTest(const FString& Parameters)
{
    UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(
        FPackageName::LongPackageNameToFilename(LDDemoEntry::WorldMap, FPackageName::GetMapPackageExtension()));
    ON_SCOPE_EXIT { UEditorLoadingAndSavingUtils::NewBlankMap(false); };
    if (!TestNotNull(TEXT("Saved Demo world"), World)) { return false; }
    FAssetCompilingManager::Get().FinishAllCompilation();
    FString Error;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    auto* Registry = World->GetSubsystem<ULDMapRegistry>();
    if (!TestTrue(TEXT("Runtime content: ") + Error, LDDemoEntry::LoadRuntimeContent(Content, Error))
        || !Registry || !TestTrue(TEXT("Native ground binding: ") + Error, Registry->Rebuild(Error)) || !Registry->GetGeometry())
    { return false; }
    const FLDDemoWorldGeometry& Geometry = *Registry->GetGeometry();
    const FLDDemoPropParameters& Terms = Content->Get().Parameters.Props;
    const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
    TArray<FVector> Captures, Gates;
    for (const FLDDemoWorldAnchor& Anchor : Geometry.Anchors)
    {
        FVector At;
        if (!Anchor.PositionCm.ToVector(At, Error)) { continue; }
        if (Anchor.Kind == ELDDemoWorldAnchorKind::Capture) { Captures.Add(At); }
        if (Anchor.Kind == ELDDemoWorldAnchorKind::FinalDelivery || Anchor.Id.StartsWith(TEXT("final_delivery_"))) { Gates.Add(At); }
    }
    if (!TestTrue(TEXT("The saved map holds the capture flagpole and a final delivery gate"), !Captures.IsEmpty() && !Gates.IsEmpty()))
    { return false; }
    const auto Nearest = [](TConstArrayView<FVector> Points, const FVector& Foot)
    {
        double Best = TNumericLimits<double>::Max();
        for (const FVector& Point : Points) { Best = FMath::Min(Best, FVector::Dist2D(Point, Foot)); }
        return Best;
    };
    int32 Tactical = 0, Silenced = 0, Bridged = 0;
    for (TActorIterator<ALDBreakableProp> It(World); It; ++It)
    {
        if (It->Tactic() == ELDPropTactic::None) { continue; }
        ++Tactical;
        const FVector Foot = It->FootCm();
        const FLDPropClearance Gate = LDPropClearance::Judge(*World, Geometry, Foot, Terms);
        const double ToCapture = Nearest(Captures, Foot), ToGate = Nearest(Gates, Foot);
        const bool bExpected = ToCapture < Cm(Terms.CaptureClearCm) || ToGate < Cm(Terms.DeliveryClearCm) || Gate.bNarrowBridge;
        const FString Label = FString::Printf(TEXT("%s at %s (capture %.0f cm, gate %.0f cm, deck %.0f cm)"), *It->GetName(),
            *Foot.ToString(), ToCapture, ToGate, Gate.DeckWidthCm);
        TestTrue(Label + TEXT(": the gate reads the semantic anchors"), FMath::IsNearlyEqual(Gate.CaptureCm, ToCapture, 1.)
            && FMath::IsNearlyEqual(Gate.DeliveryCm, ToGate, 1.));
        TestEqual(Label + TEXT(": silenced exactly when near an objective or on a narrow bridge"), Gate.Degrades(), bExpected);
        TestEqual(Label + TEXT(": the server's answer is the gate's"), It->IsTacticalHere(), !Gate.Degrades());
        TestTrue(Label + TEXT(": a narrow bridge is narrower than the clear width"),
            !Gate.bNarrowBridge || (Gate.DeckWidthCm > 0. && Gate.DeckWidthCm < Cm(Terms.BridgeClearWidthCm)));
        Silenced += Gate.Degrades() ? 1 : 0;
        Bridged += Gate.bNarrowBridge ? 1 : 0;
    }
    AddInfo(FString::Printf(TEXT("Tactical street props %d, silenced %d (narrow bridge %d)"), Tactical, Silenced, Bridged));
    // L_Demo places no breakable props yet (they exist as blueprints only): the gate is then proven by the synthetic cases of
    // Lockdown.Rules.BreakableProps.TacticsAndClearance, and this test says so instead of claiming a map check it did not make.
    if (Tactical == 0)
    {
        AddWarning(TEXT("The saved Demo map places no tactical street props; the clearance gate was checked by synthetic cases only."));
    }
    return !HasAnyErrors();
}