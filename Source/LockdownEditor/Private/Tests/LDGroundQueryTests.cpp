#include "Region/LDMapRegistry.h"
#include "Framework/LDDemoEntry.h"
#include "Character/LDCharacter.h"
#include "Combat/LDCombatDirector.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDGameState.h"
#include "World/LDCampDirector.h"
#include "World/LDCampMember.h"
#include "World/LDSpawnPlacement.h"
#include "World/LDFieldEcology.h"
#include "Core/LDLog.h"
#include "AssetCompilingManager.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "FileHelpers.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "UObject/UnrealType.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundQueryParity, "Lockdown.Rules.DemoGround.ParityAndCache",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDGroundQueryParity::RunTest(const FString& Parameters)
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
        || !TestTrue(TEXT("Approved capsule"), ULDMapRegistry::ContentCapsule(*Content, Capsule, Error))) { return false; }

    FLDMatchContext Match{1, FGuid::NewGuid()};
    FLDCombatBodyRef Body{{ELDVictimKind::CampMember, FGuid::NewGuid(), 1}, FGuid::NewGuid()};
    uint64 Epoch = 1;
    const auto* Geometry = Registry->GetGeometry();
    const FName Surface(*Geometry->Surfaces[0].Id);
    // A supported foot below an overhead static mesh must keep its local floor height. The full-height
    // terrain ray still sees the upper face, but it must not become this body's navigation endpoint.
    const auto* Capture = Registry->Resolve(FName(*Content->Get().World.CaptureId), Registry->Generation);
    FLDLegalGround BeforeRoof, UnderRoof;
    ELDWorldQueryFailure RoofFailure;
    if (!TestNotNull(TEXT("The field reference is bound"), Capture)
        || !TestTrue(TEXT("The field reference has local capsule support"), Registry->QueryGround(Registry->Revision(),
            Capture->Position, Capsule, Capture->Surface, BeforeRoof, RoofFailure, Error))) { return false; }
    auto* Overhead = World->SpawnActor<AActor>();
    auto* RoofBox = NewObject<UBoxComponent>(Overhead);
    Overhead->SetRootComponent(RoofBox);
    Overhead->AddInstanceComponent(RoofBox);
    RoofBox->SetBoxExtent(FVector(40, 40, 15));
    RoofBox->SetCollisionObjectType(ECC_WorldStatic);
    RoofBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    RoofBox->SetCollisionResponseToAllChannels(ECR_Block);
    RoofBox->SetCanEverAffectNavigation(false);
    RoofBox->RegisterComponent();
    Overhead->SetActorLocation(Capture->Position + FVector(0, 0, 425));
    ON_SCOPE_EXIT { if (IsValid(Overhead)) { Overhead->Destroy(); } };
    double RoofZ;
    FVector RoofNormal;
    Registry->GetTerrain().Ground(FVector2D(Capture->Position), RoofZ, RoofNormal);
    TestTrue(TEXT("The reproduction has an overhead face above the reachable floor"), RoofZ > BeforeRoof.SurfaceCm.Z + 300);
    TestTrue(TEXT("The same foot still has local support under the roof"), Registry->QueryGround(Registry->Revision(),
        Capture->Position, Capsule, Capture->Surface, UnderRoof, RoofFailure, Error));
    TestTrue(TEXT("Navigation uses the actual local support, never the overhead roof"),
        UnderRoof.SurfaceCm.Equals(BeforeRoof.SurfaceCm, .001) && UnderRoof.Floor == BeforeRoof.Floor
        && UnderRoof.SupportOriginCm.Equals(BeforeRoof.SupportOriginCm, .001));
    const FVector AuthoredFloor = Capture->Position;
    if (!TestTrue(TEXT("The map can rebind with an overhead mesh"), Registry->Rebuild(Error))) { return false; }
    const auto* ReboundCapture = Registry->Resolve(FName(*Content->Get().World.CaptureId), Registry->Generation);
    TestTrue(TEXT("Rebinding keeps the layout reference on its valid local floor"),
        ReboundCapture && ReboundCapture->Position.Equals(AuthoredFloor, .001));
    TestTrue(TEXT("Every field spawn still has its complete native route under an overhead mesh: ") + Error,
        Registry->ValidateFieldSpawnPaths(false, Error));
    Overhead->Destroy();
    if (!TestTrue(TEXT("Removing the overhead test object restores the scene binding"), Registry->Rebuild(Error))) { return false; }
    Geometry = Registry->GetGeometry();
    bool Passed = true;
    TSet<ELDWorldQueryFailure> Seen;
    auto Compare = [&](const FVector& Foot, FName Hint, const FCollisionShape& Shape, bool Cache)
    {
        FLDLegalGround Reference, Optimized;
        ELDWorldQueryFailure RefFailure, Failure;
        FString RefError, Why;
        const bool RefLegal = Registry->QueryGroundReference(Foot, Shape, Hint, Reference, RefFailure, RefError);
        const bool Legal = Registry->QueryGround(Registry->Revision(), Foot, Shape, Hint, Optimized, Failure, Why);
        Seen.Add(RefFailure);
        auto Equal = [&](bool Result)
        {
            return Result == RefLegal && Failure == RefFailure && Why == RefError
                && (!Result || (Optimized.World == Reference.World && Optimized.FootCm == Reference.FootCm
                    && Optimized.SurfaceCm == Reference.SurfaceCm && Optimized.SupportOriginCm == Reference.SupportOriginCm
                    && Optimized.SurfaceId == Reference.SurfaceId
                    && Optimized.Floor == Reference.Floor));
        };
        Passed &= TestTrue(TEXT("Exact unfiltered parity at ") + Foot.ToString(), Equal(Legal));
        if (Cache)
        {
            // A fresh identity makes each sample a miss, then the same sample must perform no native query.
            Body.BodyIdentity = FGuid::NewGuid();
            for (int32 Repeat = 0; Repeat < 2; ++Repeat)
            {
                const uint64 Before = Registry->GroundQueryCountForTests();
                const bool Cached = Registry->QueryBodyGround(Match, Body, Epoch, *Content, Foot, Hint, Optimized, Failure, Why);
                Passed &= TestTrue(TEXT("Cached success/rejection and text match reference"), Equal(Cached));
                Passed &= TestEqual(TEXT("Only the first read runs the query"),
                    Registry->GroundQueryCountForTests() - Before, uint64(Repeat == 0 ? 1 : 0));
            }
        }
        return RefLegal;
    };
    auto SampleXY = [&](const FVector2D& XY)
    {
        double Z;
        FVector Normal;
        Registry->GetTerrain().Ground(XY, Z, Normal);
        // A hole has no native height. Probe finite candidate feet there to exercise NotGrounded and its cache;
        // NaN is deliberately not a stable position key (NaN != NaN).
        if (!FMath::IsFinite(Z)) { Z = 0; }
        for (double Offset : {0., 2.15, -20., 400.})
        { Compare(FVector(XY.X, XY.Y, Z + Offset), Surface, Capsule, true); }
    };
    for (const auto& Site : Registry->Sites()) { SampleXY(FVector2D(Site.Position)); }
    // Both sides and ends of every ramp/plateau edge: seams, rims and cliffs, including capsule-sized offsets.
    const double Radius = Capsule.GetCapsuleRadius();
    for (const auto& Region : Registry->GetTerrain().Regions)
    {
        for (int32 I = 0; I < Region.Polygon.Num(); ++I)
        {
            const FVector2D A = Region.Polygon[I], B = Region.Polygon[(I + 1) % Region.Polygon.Num()];
            const FVector2D Along = (B - A).GetSafeNormal();
            const FVector2D Across(-Along.Y, Along.X);
            for (double T : {0., .5, 1.})
            {
                for (double D : {-Radius - 1., -1., 0., 1., Radius + 1.})
                { SampleXY(A + (B - A) * T + Across * D); }
            }
        }
    }
    int32 Cylinders = 0;
    for (const auto& Blocker : Geometry->Blockers)
    {
        if (Blocker.Shape == ELDDemoWorldBlockerShape::Cylinder)
        {
            if (++Cylinders > 16) { continue; }
            FVector Center;
            if (!Blocker.CenterCm.ToVector(Center, Error)) { return false; }
            const double R = double(Blocker.RadiusCm.Numerator) / Blocker.RadiusCm.Denominator;
            for (double D : {0., R + Radius - 1., R + Radius + 1.})
            { SampleXY(FVector2D(Center) + FVector2D(D, 0)); }
        }
        else
        {
            TArray<FVector2D> Polygon;
            if (!LDDemoWorld::Footprint(Blocker, Polygon, Error)) { return false; }
            for (int32 I = 0; I < Polygon.Num(); ++I)
            {
                const FVector2D A = Polygon[I], B = Polygon[(I + 1) % Polygon.Num()];
                const FVector2D Along = (B - A).GetSafeNormal(), Across(-Along.Y, Along.X);
                for (double D : {-Radius - 1., -1., 1., Radius + 1.})
                { SampleXY((A + B) * .5 + Across * D); }
            }
        }
    }
    FVector Min, Max;
    if (!Geometry->Surfaces[0].MinCm.ToVector(Min, Error) || !Geometry->Surfaces[0].MaxCm.ToVector(Max, Error)) { return false; }
    for (double X : {Min.X, Min.X + Radius - 1., Min.X + Radius + 1., Max.X - Radius - 1., Max.X})
    { SampleXY(FVector2D(X, (Min.Y + Max.Y) * .5)); }
    for (double Y : {Min.Y, Min.Y + Radius - 1., Min.Y + Radius + 1., Max.Y - Radius - 1., Max.Y})
    { SampleXY(FVector2D((Min.X + Max.X) * .5, Y)); }

    // A seam is a small height break between two support pieces under one capsule. The test owns it: the production
    // map may replace or remove every saved ramp, so no captured coordinate or authored ramp identity is assumed.
    const FVector SiteFoot = Registry->Sites()[0].Position;
    FLDLegalGround Flat, Seam;
    ELDWorldQueryFailure SeamFailure;
    if (!TestTrue(TEXT("The first site has flat native support: ") + Error, Registry->QueryGround(Registry->Revision(),
        SiteFoot, Capsule, Surface, Flat, SeamFailure, Error))) { return false; }
    // The raised piece starts half a radius from the centre, where the capsule's lower hemisphere sits Rim above its
    // bottom. One centimetre taller than Rim lifts the capsule; a foot two centimetres up clears it and still finds the
    // lower piece within the native floor gap.
    const double Rim = Radius * (1. - FMath::Sqrt(.75));
    auto* Ledge = World->SpawnActor<AActor>();
    auto* LedgeBox = NewObject<UBoxComponent>(Ledge);
    Ledge->SetRootComponent(LedgeBox);
    Ledge->AddInstanceComponent(LedgeBox);
    LedgeBox->SetBoxExtent(FVector(50, 100, (Rim + 1.) * .5));
    LedgeBox->SetCollisionObjectType(ECC_WorldStatic);
    LedgeBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    LedgeBox->SetCollisionResponseToAllChannels(ECR_Block);
    LedgeBox->SetCanEverAffectNavigation(false);
    LedgeBox->RegisterComponent();
    Ledge->SetActorLocation(FVector(SiteFoot.X + Radius * .5 + 50, SiteFoot.Y, Flat.SurfaceCm.Z + (Rim + 1.) * .5));
    ON_SCOPE_EXIT { if (IsValid(Ledge)) { Ledge->Destroy(); } };
    if (!TestTrue(TEXT("The scene binds the raised piece as ordinary native ground: ") + Error, Registry->Rebuild(Error))) { return false; }
    const FVector SeamFoot(SiteFoot.X, SiteFoot.Y, Flat.SurfaceCm.Z + 2.);
    if (!TestTrue(TEXT("Seam foot has registered physical support: ") + Error,
        Registry->QueryGround(Registry->Revision(), SeamFoot, Capsule, Surface, Seam, SeamFailure, Error))) { return false; }
    Passed &= TestTrue(TEXT("Seam support lifts the capsule above the centre height"),
        Seam.SupportOriginCm.Z > Seam.SurfaceCm.Z + Capsule.GetCapsuleHalfHeight());
    const FVector SeamOrigin = LDSpawnPlacement::StandingOrigin(Seam);
    Passed &= TestTrue(TEXT("Seam support keeps the requested XY"), FVector::DistSquared2D(SeamOrigin, SeamFoot) < UE_KINDA_SMALL_NUMBER);
    Passed &= TestFalse(TEXT("Standing seam capsule is initially clear"),
        LDSpawnPlacement::OverlapsStatic(*World, SeamOrigin, Capsule));
    AActor* Obstacle = World->SpawnActor<AActor>();
    if (!TestNotNull(TEXT("Temporary static obstacle"), Obstacle)) { return false; }
    UBoxComponent* ObstacleBox = NewObject<UBoxComponent>(Obstacle);
    Obstacle->SetRootComponent(ObstacleBox);
    Obstacle->AddInstanceComponent(ObstacleBox);
    ObstacleBox->SetMobility(EComponentMobility::Movable);
    ObstacleBox->SetBoxExtent(FVector(8, 8, 2));
    ObstacleBox->SetCollisionObjectType(ECC_WorldStatic);
    ObstacleBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    ObstacleBox->SetCollisionResponseToAllChannels(ECR_Block);
    ObstacleBox->RegisterComponent();
    Obstacle->SetActorLocation(SeamOrigin + FVector(0, 0, Capsule.GetCapsuleHalfHeight() - 1));
    Passed &= TestTrue(TEXT("Standing capsule detects a static obstruction at its actual origin"),
        LDSpawnPlacement::OverlapsStatic(*World, SeamOrigin, Capsule));
    Obstacle->Destroy();
    Ledge->Destroy();
    if (!TestTrue(TEXT("Removing the raised piece restores the scene binding: ") + Error, Registry->Rebuild(Error))) { return false; }
    Geometry = Registry->GetGeometry();

    const FVector Foot = Registry->Sites()[0].Position;
    Compare(Foot, NAME_None, Capsule, true);
    Compare(Foot, Surface, FCollisionShape::MakeSphere(float(Radius)), false);
    Compare(FVector(std::numeric_limits<double>::infinity(), 0, 0), Surface, Capsule, true);

    FVector CacheFoot = Foot;
    FName CacheSurface = Surface;
    auto QueryBody = [&]()
    {
        FLDLegalGround Ground;
        ELDWorldQueryFailure Failure;
        FString Why;
        return Registry->QueryBodyGround(Match, Body, Epoch, *Content, CacheFoot, CacheSurface, Ground, Failure, Why);
    };
    QueryBody();
    auto MustMiss = [&](const TCHAR* Detail)
    {
        const uint64 Before = Registry->GroundQueryCountForTests();
        QueryBody();
        Passed &= TestEqual(Detail, Registry->GroundQueryCountForTests() - Before, uint64(1));
    };
    CacheFoot.X += .00001;
    MustMiss(TEXT("Even a sub-tolerance foot change invalidates"));
    CacheFoot = Foot;
    MustMiss(TEXT("Restoring the foot still runs a fresh query"));
    CacheSurface = NAME_None;
    MustMiss(TEXT("Surface change invalidates"));
    CacheSurface = Surface;
    MustMiss(TEXT("A cached surface rejection cannot poison a legal surface"));
    ++Epoch;
    MustMiss(TEXT("Completed camp reset epoch invalidates"));
    ++Body.Victim.Life;
    Body.BodyIdentity = FGuid::NewGuid();
    MustMiss(TEXT("A respawned body cannot reuse a dead body's result"));
    Match = {2, FGuid::NewGuid()};
    MustMiss(TEXT("Restart invalidates"));
    const auto Revision = Registry->Revision();
    Passed &= TestTrue(TEXT("Rebind static world"), Registry->Rebuild(Error));
    Passed &= TestTrue(TEXT("Same authored revision"), Registry->Revision() == Revision);
    MustMiss(TEXT("Even same-revision rebuild invalidates"));

    // Production bodies can spawn, move, dash and disappear without world revision changes. Their Pawn object
    // type and ignored ground channel exclude them from both native queries used by legal-ground validation.
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ALDCharacter* Pawn = World->SpawnActor<ALDCharacter>(ALDCharacter::StaticClass(),
        Foot + FVector(0, 0, Capsule.GetCapsuleHalfHeight()), FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("Dynamic production body"), Pawn)) { return false; }
    Passed &= TestEqual(TEXT("Dynamic body is not WorldStatic"), Pawn->GetCapsuleComponent()->GetCollisionObjectType(), ECC_Pawn);
    Passed &= TestEqual(TEXT("Dynamic body cannot become floor support"),
        Pawn->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_GameTraceChannel1), ECR_Ignore);
    auto CompareDynamic = [&]()
    {
        FLDLegalGround Reference, Cached;
        ELDWorldQueryFailure RefFailure, Failure;
        FString RefError, Why;
        const bool Expected = Registry->QueryGroundReference(Foot, Capsule, Surface, Reference, RefFailure, RefError);
        const uint64 Before = Registry->GroundQueryCountForTests();
        const bool Actual = Registry->QueryBodyGround(Match, Body, Epoch, *Content, Foot, Surface, Cached, Failure, Why);
        Passed &= TestTrue(TEXT("Dynamic mutation/despawn preserves complete cached result"),
            Actual == Expected && Failure == RefFailure && Why == RefError
            && (!Actual || (Cached.World == Reference.World && Cached.FootCm == Reference.FootCm
                && Cached.SurfaceCm == Reference.SurfaceCm && Cached.SupportOriginCm == Reference.SupportOriginCm
                && Cached.SurfaceId == Reference.SurfaceId
                && Cached.Floor == Reference.Floor)));
        Passed &= TestEqual(TEXT("Dynamic mutation/despawn retains a cache hit"),
            Registry->GroundQueryCountForTests() - Before, uint64(0));
    };
    CompareDynamic();
    for (int32 I = 0; I < 3; ++I)
    {
        Pawn->SetActorLocation(Foot + FVector(0, 0, 10. * I));
        Pawn->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, I == 0 ? ECR_Ignore : ECR_Block);
        CompareDynamic();
    }
    Pawn->Destroy();
    CompareDynamic();
    Passed &= TestTrue(TEXT("Body despawn leaves authored revision unchanged"), Registry->Revision() == Revision);

    // Static support added after binding reports WrongSurface until Rebuild; dynamic bodies were ignored above.
    AActor* Foreign = World->SpawnActor<AActor>();
    UBoxComponent* Box = NewObject<UBoxComponent>(Foreign);
    Foreign->SetRootComponent(Box);
    Foreign->AddInstanceComponent(Box);
    Box->SetBoxExtent(FVector(100, 100, 10));
    Box->SetCollisionObjectType(ECC_WorldStatic);
    Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Box->SetCollisionResponseToAllChannels(ECR_Ignore);
    Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Box->RegisterComponent();
    Foreign->SetActorLocation(Foot - FVector(0, 0, 10));
    auto* Floor = Registry->Sites()[0].Floor.Get();
    const auto Response = Floor->GetCollisionResponseToChannel(ECC_Pawn);
    Floor->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
    ON_SCOPE_EXIT
    {
        Floor->SetCollisionResponseToChannel(ECC_Pawn, Response);
        Foreign->Destroy();
    };
    Compare(Foot, Surface, Capsule, false);
    for (ELDWorldQueryFailure Required : {ELDWorldQueryFailure::None, ELDWorldQueryFailure::Blocked,
        ELDWorldQueryFailure::NotGrounded, ELDWorldQueryFailure::WrongSurface, ELDWorldQueryFailure::InvalidSurface,
        ELDWorldQueryFailure::InvalidCapsule, ELDWorldQueryFailure::InvalidPosition})
    { Passed &= TestTrue(TEXT("Corpus actually exercises rejection/success ") + FString::FromInt(int32(Required)), Seen.Contains(Required)); }
    return Passed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundBossBodyTest, "Lockdown.Rules.DemoGround.BossBodyAdmission",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDGroundBossBodyTest::RunTest(const FString& Parameters)
{
    UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(
        FPackageName::LongPackageNameToFilename(LDDemoEntry::WorldMap, FPackageName::GetMapPackageExtension()));
    if (!TestNotNull(TEXT("Saved Demo world"), World)) { return false; }
    FlushAsyncLoading();
    FAssetCompilingManager::Get().FinishAllCompilation();
    auto* Registry = World->GetSubsystem<ULDMapRegistry>();
    FString Error;
    if (!Registry || !TestTrue(TEXT("Native ground binding"), Registry->Rebuild(Error))) { return false; }
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Driver = World->SpawnActor<ALDCombatDirector>();
    auto* Camps = World->SpawnActor<ALDCampDirector>();
    auto* Public = World->SpawnActor<ALDGameState>();
    if (!Mode || !Driver || !Camps || !Public) { AddError(TEXT("Body-admission fixture actors did not spawn.")); return false; }
    Mode->GameState = Public;
    auto* Authority = FindFProperty<FObjectPropertyBase>(UWorld::StaticClass(), TEXT("AuthorityGameMode"));
    if (!TestNotNull(TEXT("Engine authority binding"), Authority)) { return false; }
    UObject* PreviousMode = Authority->GetObjectPropertyValue_InContainer(World);
    Authority->SetObjectPropertyValue_InContainer(World, Mode);
    ON_SCOPE_EXIT
    {
        Camps->EndMatch();
        Mode->Camps = nullptr;
        Authority->SetObjectPropertyValue_InContainer(World, PreviousMode);
        Camps->Destroy();
        Driver->Destroy();
        Public->Destroy();
        Mode->Destroy();
    };
    Mode->MatchContext = {1, FGuid::NewGuid()};
    Mode->Camps = Camps;
    Mode->Combat = Driver;
    if (!TestTrue(TEXT("Real camp and separate Boss state initialization"),
        Camps->BeginMatch(Mode->GetMatchContext(), 0, Error))) { return false; }
    const FLDCombatBodyRef Ref{{ELDVictimKind::CampMember, Camps->Boss.EntityId, 1}, FGuid::NewGuid()};
    if (!TestTrue(TEXT("Boss is alive in its separate state"),
        Camps->Boss.Spawned(Ref, Camps->Boss.Rules.AppearAtMs))) { return false; }
    const auto& Site = Registry->Sites()[0];
    FCollisionShape Capsule;
    if (!ULDMapRegistry::ContentCapsule(*Camps->Content, Capsule, Error)) { AddError(Error); return false; }
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Body = World->SpawnActor<ALDCampMemberCharacter>(ALDCampMemberCharacter::StaticClass(),
        Site.Position + FVector(0, 0, Capsule.GetCapsuleHalfHeight() + 2.15), FRotator::ZeroRotator, Spawn);
    if (!TestNotNull(TEXT("Native Boss body"), Body)
        || !TestTrue(TEXT("Approved body dimensions"), Body->ConfigureDemoMovement(*Camps->Content, Error))) { return false; }
    Camps->Bodies.Add(Ref.Victim.EntityId, Body);
    FLDBodyCombatState CombatBody;
    CombatBody.Identity = Ref.BodyIdentity;
    CombatBody.Victim = Ref.Victim;
    Driver->Bodies.Add(Body, MoveTemp(CombatBody));
    auto& Life = Mode->Lives.Add(Ref.Victim.EntityId);
    Life.Kind = ELDVictimKind::CampMember;
    Life.Phase = ELDLifePhase::Alive;
    Life.Life = Ref.Victim.Life;
    Life.Body = Ref;
    Life.Actor = Body;
    auto* Movement = Body->GetCharacterMovement();
    Movement->SetUpdatedComponent(Body->GetCapsuleComponent());
    Movement->SetMovementMode(MOVE_Walking);
    Movement->FindFloor(Body->GetActorLocation(), Movement->CurrentFloor, false);
    if (!TestTrue(FString::Printf(TEXT("Real walkable native support: valid=%d query=%d location=%s hit=%s"),
        Movement->HasValidData(), Body->GetCapsuleComponent()->IsQueryCollisionEnabled(), *Body->GetActorLocation().ToString(),
        *Movement->CurrentFloor.HitResult.ToString()), Movement->CurrentFloor.IsWalkableFloor())) { return false; }
    ALDCharacter* Resolved = nullptr;
    bool Passed = TestTrue(TEXT("Core resolves the Boss, despite its absence from the camp roster"),
        Mode->ResolveBody(Mode->GetMatchContext(), Ref, Resolved) == ELDCommitReject::None
        && Resolved == Body && !Camps->State.FindLiving(Ref) && Camps->Boss.IsBody(Ref));
    const FVector SoundAt = Body->GetActorLocation();
    const int64 HitAt = Camps->Boss.Rules.AppearAtMs + 1000;
    Passed &= TestEqual(TEXT("An unhit Boss publishes no acoustic position"),Camps->BossMusicView(HitAt,SoundAt).Generation,uint32(0));
    Camps->Boss.NoteAttack({},HitAt,true);
    const FLDBossMusicView Nearby = Camps->BossMusicView(HitAt,SoundAt+FVector(2999,0,0));
    Passed &= TestTrue(TEXT("A listener inside thirty metres receives only the active acoustic projection"),
        Nearby.Generation==1&&Nearby.PositionCm==SoundAt&&Nearby.StartedAtMs==HitAt&&Nearby.LastHitAtMs==HitAt);
    const FLDBossMusicView Outside = Camps->BossMusicView(HitAt,SoundAt+FVector(3000,0,0));
    Passed &= TestTrue(TEXT("At thirty metres the server withholds both position and engagement times"),
        Outside.Generation==0&&Outside.PositionCm.IsZero()&&Outside.StartedAtMs==0&&Outside.LastHitAtMs==0);
    Passed &= TestEqual(TEXT("At the five-second timeout even a nearby listener gets no source"),
        Camps->BossMusicView(HitAt+5000,SoundAt).Generation,uint32(0));
    Body->SetActorLocation(SoundAt+FVector(100,0,0));
    Passed &= TestTrue(TEXT("The acoustic source follows the real moving Boss"),
        Camps->BossMusicView(HitAt+100,SoundAt).PositionCm==Body->GetActorLocation());
    Body->SetActorLocation(SoundAt);
    Camps->bRestFrozen=true;
    Passed &= TestEqual(TEXT("A frozen Boss never publishes music"),Camps->BossMusicView(HitAt,SoundAt).Generation,uint32(0));
    Camps->bRestFrozen=false;
    for (int32 Repeat = 0; Repeat < 2; ++Repeat)
    {
        ALDCampDirector::FMemberRead Read;
        const uint64 Before = Registry->GroundQueryCountForTests();
        const bool Readable = Camps->ReadBody(Site.Surface, Ref, Read, Error);
        Passed &= TestTrue(TEXT("ReadBody accepts the registered Boss: ") + Error,
            Readable && Error.IsEmpty() && Read.Body == Body && Read.bGrounded
            && Read.SurfaceId == Site.Surface && Read.FootCm == Movement->GetActorFeetLocation());
        Passed &= TestEqual(TEXT("The Boss without a home-reset cycle still reuses stationary ground"),
            Registry->GroundQueryCountForTests() - Before, uint64(Repeat == 0 ? 1 : 0));
    }
    Life.Phase = ELDLifePhase::Dead;
    ALDCampDirector::FMemberRead Read;
    Passed &= TestFalse(TEXT("A dead Boss cannot use its cached result"), Camps->ReadBody(Site.Surface, Ref, Read, Error));
    Life.Phase = ELDLifePhase::Alive;
    FLDCombatBodyRef Stale = Ref;
    Stale.BodyIdentity = FGuid::NewGuid();
    Passed &= TestFalse(TEXT("A stale Boss body identity is still rejected"), Camps->ReadBody(Site.Surface, Stale, Read, Error));
    Camps->Boss.Phase = ELDBossPhase::Down;
    Passed &= TestFalse(TEXT("Core registration alone cannot admit a body missing from both world-owner states"),
        Camps->ReadBody(Site.Surface, Ref, Read, Error));
    Camps->Boss.Phase = ELDBossPhase::Alive;
    Mode->Lives.Remove(Ref.Victim.EntityId);
    Passed &= TestFalse(TEXT("A world-owner body without core registration is rejected"),
        Camps->ReadBody(Site.Surface, Ref, Read, Error));
    Camps->Boss.Phase = ELDBossPhase::Down;
    Camps->Bodies.Remove(Ref.Victim.EntityId);
    Driver->Bodies.Remove(Body);
    Body->Destroy();
    // Editor worlds omit movement initialization normally performed when actors enter a game world.
    const FDelegateHandle MovementInit = World->AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateLambda([](AActor* Actor)
    {
        if (auto* Member = Cast<ALDCampMemberCharacter>(Actor))
        { Member->GetCharacterMovement()->SetUpdatedComponent(Member->GetCapsuleComponent()); }
    }));
    ON_SCOPE_EXIT { World->RemoveOnActorSpawnedHandler(MovementInit); };
    Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
    Mode->MatchPhase = ELDMatchPhase::Rest;
    Mode->DemoContent = Camps->Content;
    Mode->AuthorityOriginWorldSeconds = World->GetTimeSeconds() - 1.;
    Mode->LastWorldClockSample = World->GetTimeSeconds();
    if (!TestTrue(TEXT("A real rest authority step begins"),
        Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, 1000) == ELDCommitReject::None)) { return false; }
    const bool RestReset = Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Actions, [](const auto&) { return true; }, Error)
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::RespawnsAndWorld, [&](const FLDGameplayWritePermit& Permit)
        {
            const auto CombatOf = [&](const FLDCampMemberState& Member) -> const FLDBodyCombatState*
            {
                ALDCampMemberCharacter* Actor = Camps->Bodies.FindRef(Member.EntityId).Get();
                return Actor ? Driver->Bodies.Find(Actor) : nullptr;
            };
            // P3-F: no camp member acts or trains while a transition's barrier is closed.
            const auto AllFrozen = [&]()
            {
                bool bFrozen = Camps->RestTrainees.IsEmpty();
                for (int32 Camp = 0; Camp < Camps->State.NumCamps(); ++Camp)
                {
                    for (const FLDCampMemberState& Member : Camps->State.FindCamp(Camp)->Members)
                    {
                        const FLDBodyCombatState* CombatState = Member.bAlive ? CombatOf(Member) : nullptr;
                        bFrozen &= !Member.bAlive || (CombatState && CombatState->bSuspended && Member.HostileSources.IsEmpty());
                    }
                }
                return bFrozen;
            };
            // The rest entry's camp slices run on the frames after its boundary; every training group joins the rest
            // group only once all stand.
            const auto FinishRestEntry = [&](const TCHAR* What)
            {
                bool bBarrier = TestTrue(FString(What) + TEXT(": the rest entry's boundary step trains no camp"),
                    Camps->IsRestEntryPending() && AllFrozen());
                const int32 Limit = Camps->State.NumCamps() + 2;
                int32 Frames = 0;
                while (Camps->IsRestEntryPending() && Frames < Limit)
                {
                    ++Camps->DevTransitionFrameOffset;
                    ++Frames;
                    if (!Camps->AdvanceRestTraining(Permit, Error)) { return false; }
                    if (Camps->IsRestEntryPending()) { bBarrier &= AllFrozen(); }
                }
                bBarrier &= TestTrue(FString(What) + TEXT(": every camp stood frozen until the barrier"), bBarrier);
                return TestTrue(FString::Printf(TEXT("%s: the sliced rest entry completes within camps + 1 frames (%d)"), What, Frames),
                    !Camps->IsRestEntryPending() && Frames <= Camps->State.NumCamps() + 1) && bBarrier;
            };
            if (!Camps->FreezeForRest(true, Permit, Error)) { return false; }
            if (!FinishRestEntry(TEXT("First rest"))) { return false; }
            TArray<FLDCombatBodyRef> OldLives;
            for (int32 Camp = 0; Camp < FMath::Min(2, Camps->State.NumCamps()); ++Camp)
            {
                TArray<FLDCombatBodyRef> Retired;
                for (const FLDCampMemberState& Member : Camps->State.FindCamp(Camp)->Members)
                {
                    if (Member.bAlive && (Camp == 0 || Retired.IsEmpty())) { Retired.Add(Member.Body); }
                }
                for (const FLDCombatBodyRef& Dead : Retired)
                {
                    OldLives.Add(Dead);
                    if (!Mode->RetireCampBody(Dead, Permit, Error)) { return false; }
                    if (ALDCampMemberCharacter* Actor = Camps->Bodies.FindRef(Dead.Victim.EntityId).Get()) { Actor->Destroy(); }
                    Camps->Bodies.Remove(Dead.Victim.EntityId);
                    Camps->State.RecordDeath({Mode->MatchContext.LedgerMatch, Dead.Victim}, 1000, Error);
                }
            }
            if (!Camps->FreezeForRest(true, Permit, Error)) { return false; }
            if (!FinishRestEntry(TEXT("Second rest"))) { return false; }
            Passed &= TestFalse(TEXT("The fixture cleared camp members before the rest reset"), OldLives.IsEmpty());
            for (int32 Camp = 0; Camp < Camps->State.NumCamps(); ++Camp)
            {
                Passed &= TestFalse(TEXT("A legal camp finishes its training respawn"), Camps->State.FindCamp(Camp)->bRespawnPending);
                for (const FLDCampMemberState& Member : Camps->State.FindCamp(Camp)->Members)
                {
                    if (!Member.bAlive) { continue; }
                    ALDCampMemberCharacter* Actor = Camps->Bodies.FindRef(Member.EntityId).Get();
                    const FLDBodyCombatState* CombatState = Actor ? Driver->Bodies.Find(Actor) : nullptr;
                    Passed &= TestTrue(TEXT("Respawned camps are full-health, active training bodies"),
                        CombatState && CombatState->Resources.HpP2 == CombatState->Resources.MaxHpP2
                        && !CombatState->bSuspended && CombatState->IsolationGroup == ALDGameMode::RestIsolationGroup());
                }
            }
            for (const FLDCombatBodyRef& Old : OldLives)
            { Passed &= TestNull(TEXT("The replaced life is no longer authoritative"), Camps->State.FindLiving(Old)); }
            // P4 A5: one blocked camp does not wake the others early. Its stand retries behind the held barrier, every
            // group stays frozen, and all training groups join the rest group together once it stands.
            const auto CampHasBody = [&](int32 Camp)
            {
                return Camps->State.FindCamp(Camp)->Members.ContainsByPredicate([](const FLDCampMemberState& M) { return M.bAlive; });
            };
            const auto AllTraining = [&]()
            {
                bool bTraining = true;
                for (int32 Camp = 0; Camp < Camps->State.NumCamps(); ++Camp)
                {
                    bTraining &= !Camps->State.FindCamp(Camp)->bRespawnPending;
                    for (const FLDCampMemberState& Member : Camps->State.FindCamp(Camp)->Members)
                    {
                        const FLDBodyCombatState* CombatState = Member.bAlive ? CombatOf(Member) : nullptr;
                        bTraining &= !Member.bAlive || (CombatState && !CombatState->bSuspended
                            && CombatState->IsolationGroup == ALDGameMode::RestIsolationGroup()
                            && Camps->RestTrainees.Contains(Member.EntityId));
                    }
                }
                return bTraining;
            };
            if (Camps->State.NumCamps() > 1)
            {
                Camps->DevBlockedStands = {0};
                if (!Camps->FreezeForRest(true, Permit, Error)) { return false; }
                const int32 HeldLimit = Camps->State.NumCamps() + 8;
                bool bHeld = Camps->IsRestEntryPending() && AllFrozen();
                for (int32 Frame = 0; Frame < HeldLimit; ++Frame)
                {
                    ++Camps->DevTransitionFrameOffset;
                    if (!Camps->AdvanceRestTraining(Permit, Error)) { return false; }
                    bHeld &= Camps->IsRestEntryPending() && AllFrozen() && Camps->State.FindCamp(0)->bRespawnPending
                        && !CampHasBody(0);
                }
                Passed &= TestTrue(TEXT("One blocked camp does not wake the others early: the barrier holds, every group frozen"),
                    bHeld && CampHasBody(1));
                Camps->DevBlockedStands.Reset();
                ++Camps->DevTransitionFrameOffset;
                if (!Camps->AdvanceRestTraining(Permit, Error)) { return false; }
                Passed &= TestTrue(TEXT("Once the blocked camp's retry stands it, every training group thaws in the same step"),
                    !Camps->IsRestEntryPending() && CampHasBody(0) && AllTraining());

                // Phase 4R: a camp that stays blocked holds every group frozen for the full bound; then it stands once on
                // its deterministic fallback ring and every training group joins the rest group in the same step.
                Camps->DevBlockedStands = {0};
                if (!Camps->FreezeForRest(true, Permit, Error)) { return false; }
                const int32 ExpireLimit = Camps->State.NumCamps() + FLDCampTransitionSlices::MaxBarrierHoldFrames + 3;
                int32 Frames = 0;
                bool bFrozenUntilExpiry = true;
                while (Camps->IsRestEntryPending() && Frames < ExpireLimit)
                {
                    ++Camps->DevTransitionFrameOffset;
                    ++Frames;
                    if (!Camps->AdvanceRestTraining(Permit, Error)) { return false; }
                    if (Camps->IsRestEntryPending()) { bFrozenUntilExpiry &= AllFrozen(); }
                }
                Passed &= TestTrue(FString::Printf(TEXT("A still-blocked camp holds the barrier for the full bound (%d frames)"), Frames),
                    !Camps->IsRestEntryPending() && bFrozenUntilExpiry
                    && Frames > FLDCampTransitionSlices::MaxBarrierHoldFrames);
                Passed &= TestTrue(TEXT("At the bound the blocked camp stands on its fallback ring and every group trains together"),
                    CampHasBody(0) && AllTraining());
                bool bOnFallbackRing = true;
                const FLDCampSpec& Spec0 = Camps->State.Lineup(0);
                for (const FLDCampMemberState& Member : Camps->State.FindCamp(0)->Members)
                {
                    const ALDCampMemberCharacter* Actor = Member.bAlive ? Camps->Bodies.FindRef(Member.EntityId).Get() : nullptr;
                    if (!Actor) { continue; }
                    const FVector Feet = Actor->GetActorLocation();
                    // The fallback ring lies outside the camp's ordinary homes' closest local offset (a member on its own home
                    // spot would mean the hold was ignored and the ordinary placement ran).
                    bOnFallbackRing &= !Spec0.Members.ContainsByPredicate([&Feet](const FLDCampMemberSpec& Slot)
                        { return FVector::DistSquared2D(Slot.HomeCm, Feet) < 1.; });
                }
                Passed &= TestTrue(TEXT("The fallback stand is not the ordinary home placement"), bOnFallbackRing);
                Camps->DevBlockedStands.Reset();
                // Phase 4R: with the ordinary placement and the 2x and 3x rings all taken the search goes on outwards, and
                // the camp still stands before every group thaws together.
                Camps->DevBlockedStands = {0};
                Camps->DevBlockedFallbackRings = true;
                Camps->DevLastFallbackScale = 0.;
                if (!Camps->FreezeForRest(true, Permit, Error)) { return false; }
                int32 OuterFrames = 0;
                bool bOuterFrozen = true;
                while (Camps->IsRestEntryPending() && OuterFrames < ExpireLimit)
                {
                    ++Camps->DevTransitionFrameOffset;
                    ++OuterFrames;
                    if (!Camps->AdvanceRestTraining(Permit, Error)) { return false; }
                    if (Camps->IsRestEntryPending()) { bOuterFrozen &= AllFrozen(); }
                }
                Passed &= TestTrue(FString::Printf(TEXT("Ordinary and 2x/3x rings taken: the camp stands further out (scale %g) and every group trains together"),
                    Camps->DevLastFallbackScale), !Camps->IsRestEntryPending() && bOuterFrozen && CampHasBody(0) && AllTraining()
                    && (Camps->DevLastFallbackScale > 3. || Camps->DevLastFallbackScale == 0.));
                Camps->DevBlockedFallbackRings = false;
                Camps->DevBlockedStands.Reset();
            }
            // Phase 4R: a rest sandbag whose ground the body would slide off never faults the match: the packaged playtest's
            // step edge by (1072, -6618, 1917) and a ground lifted off its support are refused, cleaned up and uncommitted.
            {
                LDFieldEcology::FGroundSampler Sampler;
                FLDLegalGround Edge;
                FString Why;
                const bool bEdge = Sampler.Initialize(*Registry, *Camps->Content, Why)
                    && Sampler.Resolve(FVector2D(1059.860, -6621.523), Edge, 0.);
                Passed &= TestTrue(TEXT("The playtest's step edge resolves to legal ground: ") + Why, bEdge);
                const FLDDemoMonsterDefinition* Low = Camps->Content->Get().Monsters.FindByPredicate(
                    [](const FLDDemoMonsterDefinition& M) { return M.Tier == ELDDemoCampTier::Low; });
                if (bEdge && Low)
                {
                    // The fault's own shape, deterministically: the body cannot stand on its registered support.
                    FLDLegalGround Unsupported = Edge;
                    Unsupported.Floor = nullptr;
                    for (const FLDLegalGround* Ground : {&Edge, &Unsupported})
                    {
                        ALDCampMemberCharacter* Probe = nullptr;
                        bool bUnstable = false;
                        FString ProbeError;
                        const bool bStands = Camps->CreateBody(*Ground, *Low, TEXT("rest_dummy probe"), Probe, ProbeError, &bUnstable);
                        if (IsValid(Probe)) { Probe->Destroy(); }
                        if (Ground == &Edge && bStands) { AddInfo(TEXT("The sandbag settles on the step edge in the editor world: ") + LDLog::Cm(Ground->FootCm)); continue; }
                        Passed &= TestFalse(TEXT("A ground without its registered support cannot hold the sandbag"), bStands);
                        Passed &= TestTrue(TEXT("A failed sandbag stand is a placement refusal, not an allocation fault: ") + ProbeError, bUnstable);
                        const int32 BodiesBefore = Camps->Bodies.Num();
                        FLDCombatBodyRef Sandbag;
                        bool bRefused = false;
                        Passed &= TestTrue(TEXT("A rest sandbag that would slide off its ground never faults the match: ") + Error,
                            Camps->SpawnRestDummy(FGuid::NewGuid(), *Ground, Permit, Sandbag, bRefused, Error));
                        Passed &= TestTrue(TEXT("It is refused, cleaned up and never committed"), bRefused && !Sandbag.IsValid()
                            && Camps->Bodies.Num() == BodiesBefore && Error.IsEmpty());
                    }
                }
            }
            // P3-F: the rest exit freezes every training member at its first step, retires all camps and stands the next
            // segment's groups over the following frames, and reports ready only on a frame after its last slice.
            TArray<FLDCombatBodyRef> Trainees;
            for (int32 Camp = 0; Camp < Camps->State.NumCamps(); ++Camp)
            {
                for (const FLDCampMemberState& Member : Camps->State.FindCamp(Camp)->Members)
                {
                    if (Member.bAlive) { Trainees.Add(Member.Body); }
                }
            }
            bool bExitReady = false;
            if (!Camps->ResetForFieldSegment(1, Permit, bExitReady, Error)) { return false; }
            bool bExitBarrier = !bExitReady && AllFrozen();
            int32 ExitFrames = 0;
            while (!bExitReady && ExitFrames < 2 * Camps->State.NumCamps() + 2)
            {
                ++Camps->DevTransitionFrameOffset;
                ++ExitFrames;
                if (!Camps->ResetForFieldSegment(1, Permit, bExitReady, Error)) { return false; }
                // A held exit trains nobody: the rest's training step leaves every camp to the exit.
                if (!Camps->AdvanceRestTraining(Permit, Error)) { return false; }
                bExitBarrier &= AllFrozen();
            }
            Passed &= TestTrue(TEXT("The held rest exit keeps every camp frozen, without trainees or hostile sources"), bExitBarrier);
            Passed &= TestTrue(FString::Printf(TEXT("The sliced rest exit is ready within 2 x camps + 1 frames (%d)"), ExitFrames),
                bExitReady && ExitFrames <= 2 * Camps->State.NumCamps() + 1);
            for (const FLDCombatBodyRef& Old : Trainees)
            { Passed &= TestNull(TEXT("A training life never reaches the field"), Camps->State.FindLiving(Old)); }
            bool bStood = !Trainees.IsEmpty();
            for (int32 Camp = 0; Camp < Camps->State.NumCamps(); ++Camp)
            {
                bStood &= !Camps->State.FindCamp(Camp)->bRespawnPending;
                for (const FLDCampMemberState& Member : Camps->State.FindCamp(Camp)->Members)
                {
                    const FLDBodyCombatState* CombatState = Member.bAlive ? CombatOf(Member) : nullptr;
                    bStood &= !Member.bAlive || (CombatState && CombatState->Resources.HpP2 == CombatState->Resources.MaxHpP2
                        && CombatState->bSuspended && CombatState->IsolationGroup != ALDGameMode::RestIsolationGroup());
                }
            }
            Passed &= TestTrue(TEXT("The next segment's groups stand full-health and frozen, outside the rest group, until the thaw"), bStood);
            return true;
        }, Error)
        && Mode->FinishAuthorityStep(*Driver, Error);
    Passed &= TestTrue(TEXT("Cleared and partly cleared camps respawn through the real rest path: ") + Error, RestReset);
    return Passed;
}
