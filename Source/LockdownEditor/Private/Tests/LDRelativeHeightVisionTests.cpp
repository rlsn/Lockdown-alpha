#include "Vision/LDVisionDirector.h"
#include "Region/LDMapGeometry.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "HAL/PlatformTime.h"
#include "Art/LDArtPlacement.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDDemoEntry.h"
#include "Region/LDMapRegistry.h"
#include "Misc/PackageName.h"
#include "PhysicsEngine/BodySetup.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRelativeHeightVision, "Lockdown.Rules.StaticScene.RelativeHeightVision",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDRelativeHeightVision::RunTest(const FString& Parameters)
{
    auto* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
    ON_SCOPE_EXIT { UEditorLoadingAndSavingUtils::NewBlankMap(false); };
    auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("Native cube collision fixture"), Cube)) { return false; }
    const auto Place = [&](FVector At, FVector Scale, bool bTerrain)
    {
        auto* Actor = World->SpawnActor<AStaticMeshActor>();
        auto* Part = Actor->GetStaticMeshComponent();
        Part->SetStaticMesh(Cube); Part->SetCollisionProfileName(TEXT("BlockAll"));
        if (bTerrain)
        {
            Actor->Tags.Add(LDDemoWorld::TerrainTag);
            Part->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore);
        }
        else { Part->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block); }
        Actor->SetActorScale3D(Scale); Actor->SetActorLocation(At);
        return Actor;
    };
    Place(FVector(0,0,-50), FVector(100,100,1), true);
    auto* Platform = Place(FVector(850,0,40), FVector(4,8,.8), true);
    FLDDemoWorldGeometry Geometry;
    Geometry.LevelStepCm = {50,1}; Geometry.SightSampleHeightCm = {120,1};
    auto& Surface = Geometry.Surfaces.AddDefaulted_GetRef(); Surface.Id = TEXT("test_floor");
    Surface.MinCm.X = {-5000,1}; Surface.MinCm.Y = {-5000,1};
    Surface.MaxCm.X = {5000,1}; Surface.MaxCm.Y = {5000,1};
    FLDDemoVisionRangeParameters Range;
    Range.NeutralHeightCm={35,1}; Range.FullHeightCm={120,1};
    Range.UphillRadiusBp=7500; Range.DownhillRadiusBp=12500;
    FString Error;
    FLDSightGeometry Sight;
    const auto Bind = [&](int32 Radius = 1400)
    {
        LDDemoWorld::FTerrain Terrain;
        if (!Terrain.Build(Geometry, Error)) { return false; }
        Terrain.BindScene(*World,FBox(FVector(-5000,-5000,-100),FVector(5000,5000,1500)));
        return Sight.Build(Geometry,{TEXT("height_sight"),1,1},{Radius,1},Range,Error,World,&Terrain);
    };
    if (!TestTrue(TEXT("Current physical scene binds: ")+Error,Bind())) { return false; }
    TestEqual(TEXT("Flat boundary included"),Sight.Trace(FVector(0,1500,0),FVector(1400,1500,0)),ELDSightResult::Visible);
    TestEqual(TEXT("Flat range does not expand"),Sight.Trace(FVector(0,1500,0),FVector(1400.01,1500,0)),ELDSightResult::OutOfRange);
    TestEqual(TEXT("An airborne point cannot gain range from its visual altitude"),Sight.Trace(FVector(0,1500,500),FVector(1600,1500,0)),ELDSightResult::OutOfRange);
    TestEqual(TEXT("A low platform below eye height is visible"),Sight.Trace(FVector(0,0,0),FVector(900,0,80)),ELDSightResult::Visible);
    auto* LateFence = Place(FVector(700,1500,100), FVector(.2,8,2), false);
    LateFence->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore);
    TestEqual(TEXT("A physics-only fence spawned after binding cannot become terrain occlusion"),
        Sight.Trace(FVector(0,1500,0),FVector(1400,1500,0)),ELDSightResult::Visible);
    LateFence->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block);
    TestEqual(TEXT("A late ordinary obstacle still blocks through its LDVision response"),
        Sight.Trace(FVector(0,1500,0),FVector(1400,1500,0)),ELDSightResult::Blocked);
    LateFence->Destroy();
    Platform->SetActorScale3D(FVector(4,8,3)); Platform->SetActorLocation(FVector(850,0,150));
    if (!TestTrue(TEXT("Raised physical platform binds"),Bind())) { return false; }
    TestEqual(TEXT("A tall cliff blocks its top without a tier prohibition"),Sight.Trace(FVector(0,0,0),FVector(900,0,300)),ELDSightResult::Blocked);
    TestEqual(TEXT("Skill reach climbs the cliff sight cannot see over"),Sight.TraceReach(FVector(0,0,0),FVector(900,0,300)),ELDSightResult::Visible);
    TestEqual(TEXT("Skill reach has no sight radius"),Sight.TraceReach(FVector(900,0,300),FVector(-2500,0,0)),ELDSightResult::Visible);
    TestEqual(TEXT("High platform expands lower range without a foot blind spot"),Sight.Trace(FVector(900,0,300),FVector(-700,0,0)),ELDSightResult::Visible);
    TestEqual(TEXT("The actual near-foot ledge blind spot is exempted"),Sight.Trace(FVector(900,0,300),FVector(600,0,0)),ELDSightResult::Visible);
    TestEqual(TEXT("Downhill boundary is inclusive"),Sight.Trace(FVector(900,0,300),FVector(-850,0,0)),ELDSightResult::Visible);
    TestEqual(TEXT("Downhill range remains bounded"),Sight.Trace(FVector(900,0,300),FVector(-850.01,0,0)),ELDSightResult::OutOfRange);
    TestEqual(TEXT("Reverse uphill range is smaller"),Sight.Trace(FVector(-700,0,0),FVector(900,0,300)),ELDSightResult::OutOfRange);
    Platform->Tags.Reset();
    if (!TestTrue(TEXT("Replacement without semantic id binds"),Bind())) { return false; }
    TestEqual(TEXT("Actual supporting geometry supplies the same downhill rule"),Sight.Trace(FVector(900,0,300),FVector(-700,0,0)),ELDSightResult::Visible);
    Platform->Tags.Add(LDDemoWorld::TerrainTag);
    auto* Ridge=Place(FVector(0,0,300),FVector(1,8,6),true);
    if (!TestTrue(TEXT("Intermediate ridge binds"),Bind())) { return false; }
    TestEqual(TEXT("High ground cannot see through another mountain"),Sight.Trace(FVector(900,0,300),FVector(-700,0,0)),ELDSightResult::Blocked);
    TestEqual(TEXT("Skill reach passes over another mountain"),Sight.TraceReach(FVector(900,0,300),FVector(-700,0,0)),ELDSightResult::Visible);
    Ridge->Destroy();
    auto* LowRidge=Place(FVector(-500,0,75),FVector(1,8,1.5),true);
    if(!TestTrue(TEXT("A lower intervening mountain binds"),Bind())){return false;}
    TestEqual(TEXT("Another lower mountain still occludes its far side"),Sight.Trace(FVector(900,0,300),FVector(-700,0,0)),ELDSightResult::Blocked);
    LowRidge->Destroy();
    auto* ComplexCube=DuplicateObject<UStaticMesh>(Cube,GetTransientPackage());
    auto* ComplexBody=DuplicateObject<UBodySetup>(Cube->GetBodySetup(),ComplexCube,
        MakeUniqueObjectName(ComplexCube,UBodySetup::StaticClass(),TEXT("SightComplexBody")));
    ComplexCube->SetBodySetup(ComplexBody);ComplexBody->CollisionTraceFlag=CTF_UseComplexAsSimple;
    ComplexBody->CreatePhysicsMeshes();Platform->GetStaticMeshComponent()->SetStaticMesh(ComplexCube);
    Platform->GetStaticMeshComponent()->RecreatePhysicsState();
    if(!TestTrue(TEXT("Cooked triangle collision binds"),Bind())){return false;}
    TestEqual(TEXT("Triangle collision preserves the departure-only exemption"),Sight.Trace(FVector(900,0,300),FVector(600,0,0)),ELDSightResult::Visible);
    auto* MergedCube=DuplicateObject<UStaticMesh>(Cube,GetTransientPackage());
    auto* MergedBody=DuplicateObject<UBodySetup>(Cube->GetBodySetup(),MergedCube,
        MakeUniqueObjectName(MergedCube,UBodySetup::StaticClass(),TEXT("SightMergedBody")));
    MergedCube->SetBodySetup(MergedBody);MergedBody->CollisionTraceFlag=CTF_UseSimpleAsComplex;
    auto& ExtraBox=MergedBody->AggGeom.BoxElems.AddDefaulted_GetRef();
    ExtraBox.Center=FVector(-337.5,0,-25);ExtraBox.X=25;ExtraBox.Y=100;ExtraBox.Z=50;
    MergedBody->InvalidatePhysicsData();MergedBody->CreatePhysicsMeshes();
    Platform->GetStaticMeshComponent()->SetStaticMesh(MergedCube);Platform->GetStaticMeshComponent()->RecreatePhysicsState();
    if(!TestTrue(TEXT("Merged source platform and lower ridge bind"),Bind())){return false;}
    TestEqual(TEXT("Merging another mountain into the source model cannot reveal its far side"),
        Sight.Trace(FVector(900,0,300),FVector(-700,0,0)),ELDSightResult::Blocked);
    Platform->GetStaticMeshComponent()->SetStaticMesh(ComplexCube);Platform->GetStaticMeshComponent()->RecreatePhysicsState();
    auto* Wall=Place(FVector(0,0,125),FVector(1,8,2.5),false);
    if (!TestTrue(TEXT("Actual lower wall binds"),Bind())) { return false; }
    TestEqual(TEXT("A lower rooted wall still blocks the eye-to-ground ray"),Sight.Trace(FVector(900,0,300),FVector(-700,0,0)),ELDSightResult::Blocked);
    TestEqual(TEXT("A wall still stops skill reach"),Sight.TraceReach(FVector(-700,0,0),FVector(500,0,0)),ELDSightResult::Blocked);
    TestEqual(TEXT("A high caster never clears a low wall"),Sight.TraceReach(FVector(900,0,300),FVector(-700,0,0)),ELDSightResult::Blocked);
    Wall->SetActorEnableCollision(false);
    auto* PlateauWall=Place(FVector(850,0,400),FVector(.2,8,2),false);
    if (!TestTrue(TEXT("A wall on the platform binds"),Bind())) { return false; }
    TestEqual(TEXT("A low flight never passes under a wall on a platform"),
        Sight.TraceReach(FVector(400,0,0),FVector(1400,0,0)),ELDSightResult::Blocked);
    TestEqual(TEXT("A short low flight step still meets the platform wall"),
        Sight.TraceReach(FVector(800,0,0),FVector(900,0,0),nullptr,true),ELDSightResult::Blocked);
    TestEqual(TEXT("The struck prop never blocks its own reach"),
        Sight.TraceReach(FVector(400,0,0),FVector(1400,0,0),PlateauWall),ELDSightResult::Visible);
    PlateauWall->Destroy();
    Wall->SetActorEnableCollision(true);
    Wall->Tags.Add(TEXT("NoViewBlock"));
    if (!TestTrue(TEXT("Transparent wall binds"),Bind())) { return false; }
    TestEqual(TEXT("NoViewBlock removes only the view obstruction"),Sight.Trace(FVector(900,0,300),FVector(-700,0,0)),ELDSightResult::Visible);
    TestEqual(TEXT("A NoViewBlock wall lets skills through"),Sight.TraceReach(FVector(-700,0,0),FVector(500,0,0)),ELDSightResult::Visible);
    Wall->Destroy();
    // PO 2026-12-20: a building (a static part the camera fades, LDFadeable, that is not see-through) stops a skill flight
    // at its wall, never a targeted skill's reach; a fadeable part that is see-through (NoViewBlock: a tree) stops neither.
    auto* Building=Place(FVector(-300,1500,150),FVector(2,4,3),false);
    Building->GetStaticMeshComponent()->SetCollisionResponseToChannel(ECC_GameTraceChannel2,ECR_Ignore);
    Building->GetStaticMeshComponent()->ComponentTags.Add(FName(TEXT("LDFadeable")));
    if (!TestTrue(TEXT("A building binds"),Bind())) { return false; }
    TestEqual(TEXT("A flight stops at a building's wall"),
        Sight.TraceReach(FVector(-800,1500,0),FVector(200,1500,0),nullptr,true),ELDSightResult::Blocked);
    TestEqual(TEXT("A flight short of the building flies on"),
        Sight.TraceReach(FVector(-800,1500,0),FVector(-450,1500,0),nullptr,true),ELDSightResult::Visible);
    TestEqual(TEXT("A targeted skill's reach still ignores the building"),
        Sight.TraceReach(FVector(-800,1500,0),FVector(200,1500,0)),ELDSightResult::Visible);
    Building->Tags.Add(TEXT("NoViewBlock"));
    if (!TestTrue(TEXT("A see-through fadeable part binds"),Bind())) { return false; }
    TestEqual(TEXT("A see-through fadeable part (a tree) never stops a flight"),
        Sight.TraceReach(FVector(-800,1500,0),FVector(200,1500,0),nullptr,true),ELDSightResult::Visible);
    Building->Destroy();
    Platform->SetActorLocation(FVector(850,0,275)); Platform->SetActorScale3D(FVector(4,8,.5));
    if (!TestTrue(TEXT("Solid bridge with a lower floor binds"),Bind())) { return false; }
    TestEqual(TEXT("Known feet below a roof keep their actual lower support"),Sight.Trace(FVector(900,0,0),FVector(0,0,0)),ELDSightResult::Visible);
    TestEqual(TEXT("Downhill advantage never reveals a unit directly underneath the deck"),Sight.Trace(FVector(900,0,300),FVector(900,0,0)),ELDSightResult::Blocked);
    TestEqual(TEXT("A lower body cannot see through the ceiling"),Sight.Trace(FVector(900,0,0),FVector(900,0,300)),ELDSightResult::Blocked);

    TArray<uint8> Bits;
    const FVector Eye(900,0,300);
    Sight.Coverage(Eye,Bits);
    int32 Compared=0;
    for(int32 I=0;I<LDObservation::CoverageCells;++I)
    {
        const FVector2D P=Sight.CellCentre(I);
        // This open ground strip has one support layer and no obstacle ambiguity.
        if(P.X>-900&&P.X<-300&&FMath::Abs(P.Y)<350)
        {
            TestEqual(TEXT("Coverage and exact ground authorization agree"),LDObservation::CoverageBit(Bits,I),
                Sight.Trace(Eye,FVector(P,0))==ELDSightResult::Visible); ++Compared;
        }
    }
    TestTrue(TEXT("Coverage comparison contains an actual strip"),Compared>20);
    TArray<double> Times;
    for(int32 I=0;I<32;++I)
    {
        const double Start=FPlatformTime::Seconds();
        Sight.Coverage(Eye+FVector(0,I*.5,0),Bits);
        Times.Add((FPlatformTime::Seconds()-Start)*1000.);
    }
    Times.Sort(); double Total=0; for(double T:Times){Total+=T;}
    AddInfo(FString::Printf(TEXT("HEIGHT_VISION_PERF coverage_ms mean=%.3f p95=%.3f max=%.3f samples=%d"),
        Total/Times.Num(),Times[30],Times.Last(),Times.Num()));

    constexpr double LaneY = 2400, Run = 1200, Rise = 360;
    const FVector Along(Run, 0, Rise);
    const FQuat RampRotation = FRotationMatrix::MakeFromXZ(Along, FVector::UpVector).ToQuat();
    auto* Ramp = Place(FVector(0, LaneY, Rise * .5) - RampRotation.GetAxisZ() * 50,
        FVector(Along.Size() / 100., 8, 1), true);
    Ramp->SetActorRotation(RampRotation);
    Place(FVector(1400, LaneY, Rise * .5), FVector(16, 8, Rise / 100.), true);
    if (!TestTrue(TEXT("A walkable ramp and flush landing bind at the playtest radius"), Bind(1120))) { return false; }

    const auto RampFoot = [&](double X) { return FVector(X, LaneY, (X + Run * .5) * Rise / Run); };
    const FVector LandingTargets[] = {{650,LaneY,Rise}, {850,LaneY,Rise}, {1025,LaneY,Rise}};
    int32 FirstVisible[] = {INDEX_NONE, INDEX_NONE, INDEX_NONE};
    for (int32 X = -450; X <= 400; X += 5)
    {
        for (int32 I = 0; I < UE_ARRAY_COUNT(LandingTargets); ++I)
        {
            const bool bVisible = Sight.Trace(RampFoot(X), LandingTargets[I]) == ELDSightResult::Visible;
            if (bVisible && FirstVisible[I] == INDEX_NONE) { FirstVisible[I] = X; }
            TestTrue(TEXT("An open ramp keeps already revealed landing positions visible as the player advances"),
                bVisible || FirstVisible[I] == INDEX_NONE);
        }
    }
    AddInfo(FString::Printf(TEXT("RAMP_REVEAL source_x_cm near=%d middle=%d far=%d"), FirstVisible[0], FirstVisible[1], FirstVisible[2]));
    TestTrue(TEXT("The actual visibility of the landing advances from the lip toward the far side over several steps"),
        FirstVisible[0] != INDEX_NONE && FirstVisible[1] > FirstVisible[0] && FirstVisible[2] > FirstVisible[1]
        && FirstVisible[2] - FirstVisible[0] >= 35);
    TestEqual(TEXT("The lower landing is already visible near its edge from the top of the ramp"),
        Sight.Trace(RampFoot(575), FVector(-650,LaneY,0)), ELDSightResult::Visible);
    TestEqual(TEXT("Distance still hides deeper downhill ground when farther up the ramp"),
        Sight.Trace(RampFoot(575), FVector(-1000,LaneY,0)), ELDSightResult::OutOfRange);
    TestEqual(TEXT("Descending brings that deeper downhill ground into view"),
        Sight.Trace(RampFoot(300), FVector(-1000,LaneY,0)), ELDSightResult::Visible);
    Place(FVector(400,LaneY,400),FVector(.2,8,2),false);
    if (!TestTrue(TEXT("An ordinary wall across the ramp binds"),Bind(1120))) { return false; }
    TestEqual(TEXT("A wall still blocks a landing reached by the higher terrain ray"),
        Sight.Trace(RampFoot(100),LandingTargets[0]),ELDSightResult::Blocked);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRelativeHeightMap, "Lockdown.Rules.StaticScene.RelativeHeightMap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDRelativeHeightMap::RunTest(const FString& Parameters)
{
    auto* World=UEditorLoadingAndSavingUtils::LoadMap(FPackageName::LongPackageNameToFilename(
        LDDemoEntry::WorldMap,FPackageName::GetMapPackageExtension()));
    ON_SCOPE_EXIT { UEditorLoadingAndSavingUtils::NewBlankMap(false); };
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    TSharedPtr<const FLDDemoWorldGeometry> Geometry;
    FString Error;
    if(!TestNotNull(TEXT("Saved formal map"),World)||!TestTrue(TEXT("Approved data: ")+Error,LDArt::LoadDemoWorld(Content,Geometry,Error))){return false;}
    auto* Registry=World->GetSubsystem<ULDMapRegistry>();
    if(!TestTrue(TEXT("Current scene binds: ")+Error,Registry->Rebuild(Error))){return false;}
    FLDSightGeometry Sight,Flat;
    auto Neutral=Content->Get().Parameters.VisionRange;Neutral.UphillRadiusBp=Neutral.DownhillRadiusBp=10000;
    const double Start=FPlatformTime::Seconds();
    if(!TestTrue(TEXT("Height-aware formal map builds: ")+Error,Sight.Build(*Registry->GetGeometry(),Registry->Revision(),
        Content->Get().Parameters.VisionRadiusCm,Content->Get().Parameters.VisionRange,Error,World))
        ||!TestTrue(TEXT("Neutral comparison builds: ")+Error,Flat.Build(*Registry->GetGeometry(),Registry->Revision(),
        Content->Get().Parameters.VisionRadiusCm,Neutral,Error,World))){return false;}
    const double BuildMs=(FPlatformTime::Seconds()-Start)*1000.;
    const FBox2D CoverageBounds=Sight.CoverageBounds();
    const FBox2D RenderBounds=LDObservation::MapCoverageBounds(World);
    const FVector2D Span=CoverageBounds.GetSize();
    TestTrue(TEXT("Authority, fog and minimap share coverage coordinates"),RenderBounds.bIsValid
        && RenderBounds.Min.Equals(CoverageBounds.Min) && RenderBounds.Max.Equals(CoverageBounds.Max));
    TestTrue(TEXT("Formal ground coverage uses square cells"),
        FMath::IsNearlyEqual(Span.X/LDObservation::CoverageWidth,Span.Y/LDObservation::CoverageHeight));
    TArray<FVector> Feet;
    for(const auto& Anchor:Geometry->Anchors)
    {
        const auto* Point=Registry->Resolve(FName(*Anchor.Id),Registry->Generation);
        if(!Point){continue;}
        double Z;int32 Tier;
        if(Registry->GetTerrain().GroundNear(Point->Position,Z,Tier,true))
        {Feet.Add(FVector(Point->Position.X,Point->Position.Y,Z));}
        if(Feet.Num()==24){break;}
    }
    if(!TestTrue(TEXT("Formal map contains supported sampling points"),Feet.Num()>=12)){return false;}
    TArray<double> ActiveTimes,FlatTimes,PointTotals;TArray<uint8> Bits;
    PointTotals.Init(0,Feet.Num());
    for(int32 Pass=0;Pass<3;++Pass){for(int32 P=0;P<Feet.Num();++P)
    {
        const auto& Foot=Feet[P];
        double Before=FPlatformTime::Seconds();Flat.Coverage(Foot,Bits);FlatTimes.Add((FPlatformTime::Seconds()-Before)*1000.);
        Before=FPlatformTime::Seconds();Sight.Coverage(Foot,Bits);ActiveTimes.Add((FPlatformTime::Seconds()-Before)*1000.);
        PointTotals[P]+=ActiveTimes.Last();
    }}
    const auto Summarize=[](TArray<double>& Values,double& Mean,double& P95)
    {Values.Sort();Mean=0;for(double V:Values){Mean+=V;}Mean/=Values.Num();P95=Values[FMath::FloorToInt32((Values.Num()-1)*.95)];};
    double ActiveMean,ActiveP95,FlatMean,FlatP95;
    Summarize(ActiveTimes,ActiveMean,ActiveP95);Summarize(FlatTimes,FlatMean,FlatP95);
    for(int32 P=0;P<Feet.Num();++P)
    {AddInfo(FString::Printf(TEXT("HEIGHT_MAP_POINT foot=%s mean_ms=%.3f"),*Feet[P].ToString(),PointTotals[P]/3.));}
    int32 Traces=0;
    for(const auto& From:Feet){for(const auto& To:Feet)
    {
        const auto Result=Sight.Trace(From,To);
        TestTrue(TEXT("Supported formal points return an ordinary visibility classification"),Result==ELDSightResult::Visible
            ||Result==ELDSightResult::Blocked||Result==ELDSightResult::OutOfRange);
        if(Result==ELDSightResult::Visible)
        {TestTrue(TEXT("Authorized formal target is inside its relative-height radius"),FVector::Dist2D(From,To)<=Sight.RadiusForHeights(From.Z,To.Z)+.001);}
        ++Traces;
    }}
    AddInfo(FString::Printf(TEXT("HEIGHT_MAP_PERF points=%d traces=%d samples=%d build_both_ms=%.2f neutral_mean_ms=%.3f neutral_p95_ms=%.3f height_mean_ms=%.3f height_p95_ms=%.3f"),
        Feet.Num(),Traces,ActiveTimes.Num(),BuildMs,FlatMean,FlatP95,ActiveMean,ActiveP95));
    const auto& D=Sight.QueryDiagnostics();
    AddInfo(FString::Printf(TEXT("HEIGHT_MAP_QUERY terrain_preparations=%llu prop_preparations=%llu departure_calls=%llu scopes=%llu terrain_prep_ms=%.2f prop_prep_ms=%.2f departure_ms=%.2f scope_ms=%.2f"),
        D.TerrainBuilds,D.PropBuilds,D.DepartureCalls,D.Scopes,D.TerrainBuildSeconds*1000.,D.PropBuildSeconds*1000.,D.DepartureSeconds*1000.,D.ScopeSeconds*1000.));

    if(!FParse::Param(FCommandLine::Get(),TEXT("LDReplayPlaytestRamp"))){return true;}
    const auto ReadGround = [&](FVector& Foot)
    {
        int32 Tier=0;
        double Z=0;
        if(!Registry->GetTerrain().GroundNear(Foot,Z,Tier,true)){return false;}
        Foot.Z=Z;
        return true;
    };
    // These sample positions come from the recorded playtest on the saved map.
    constexpr double LandingLaneY=2371;
    const auto VisibleLandingCount = [&](double X) -> int32
    {
        FVector From(X,LandingLaneY,1150);
        if(!ReadGround(From)){return INDEX_NONE;}
        int32 Visible=0;
        for(int32 TargetX:{1760,1900,2050,2250})
        {
            FVector To(TargetX,LandingLaneY,1150);
            if(!ReadGround(To)){return INDEX_NONE;}
            if(Sight.Trace(From,To)==ELDSightResult::Visible){++Visible;}
        }
        return Visible;
    };
    const int32 LandingNear=VisibleLandingCount(1300), LandingMid=VisibleLandingCount(1436), LandingFar=VisibleLandingCount(1550);
    AddInfo(FString::Printf(TEXT("RAMP_PLAYTEST_LANDING visible_targets near=%d mid=%d far=%d of 4"),
        LandingNear,LandingMid,LandingFar));
    TestTrue(TEXT("The recorded ramp reveals one part of the upper landing at a time"),
        LandingNear>0&&LandingNear<LandingMid&&LandingMid<LandingFar&&LandingFar==4);

    FVector ShoulderViewer(2250,2244,1500);
    if(!TestTrue(TEXT("The recorded shoulder viewpoint has authored walkable support"),ReadGround(ShoulderViewer))){return false;}
    AddInfo(FString::Printf(TEXT("RAMP_CREST_GRID cell_cm=%.3f,%.3f"),
        Span.X/LDObservation::CoverageWidth,Span.Y/LDObservation::CoverageHeight));
    FCollisionShape Capsule;
    if (!TestTrue(TEXT("Recorded crossing uses the approved character capsule"),ULDMapRegistry::ContentCapsule(*Content,Capsule,Error))) { return false; }
    const double HalfHeight=Capsule.GetCapsuleHalfHeight();
    const double FloorGap=(UCharacterMovementComponent::MIN_FLOOR_DIST+UCharacterMovementComponent::MAX_FLOOR_DIST)*.5;
    FVector LowGround(1135.520,1386.623,600.);
    if (!TestTrue(TEXT("Recorded low target has support"),ReadGround(LowGround))) { return false; }
    const int32 LowCell=LDObservation::CoverageIndex(CoverageBounds,FVector2D(LowGround));
    FLDSightGeometry LocalSight;
    if (!TestTrue(TEXT("Local terrain coverage initializes on demand"),LocalSight.Build(*Registry->GetGeometry(),
        Registry->Revision(),Content->Get().Parameters.VisionRadiusCm,Content->Get().Parameters.VisionRange,
        Error,World,&Registry->GetTerrain(),true))) { return false; }
    FLDSightGeometry::FCoverageScan LocalScan;
    int32 Samples=0, PeakLost=0;
    for (int32 Y : {1930,1985,2210,2290,2371,2450,2530})
    {
        int32 LaneSamples=0;
        TArray<uint8> PreviousBits;
        const double SeamStart=Y<2000 ? 1659. : 1704.;
        for (int32 Step=0; Step<=64; ++Step)
        {
            const double X=SeamStart+Step*.16;
            FVector From(X,Y,1150);
            if (!ReadGround(From)) { continue; }
            FHitResult SweptFloor;
            if (!World->SweepSingleByChannel(SweptFloor,FVector(X,Y,From.Z+HalfHeight+80),FVector(X,Y,From.Z+HalfHeight-10),
                FQuat::Identity,ECC_Pawn,Capsule) || SweptFloor.bStartPenetrating) { continue; }
            const FVector CapsuleFoot=SweptFloor.Location-FVector(0,0,HalfHeight-FloorGap);
            if (!TestTrue(TEXT("Local terrain scan starts with the character's capsule foot"),LocalSight.BeginCoverage(CapsuleFoot,LocalScan)))
            { return false; }
            if (Y==2371 && Step==32)
            {
                TestFalse(TEXT("The local scan can yield without publishing a partial mask"),
                    LocalSight.ContinueCoverage(LocalScan,FPlatformTime::Seconds()));
                LocalSight.ContinueCoverage(LocalScan);
                Sight.Coverage(CapsuleFoot,Bits);
                TestTrue(TEXT("A resumed local scan exactly matches an unsliced server scan"),LocalScan.Bits==Bits);
            }
            else { LocalSight.ContinueCoverage(LocalScan); }
            Swap(Bits,LocalScan.Bits);
            ++LaneSamples;
            int32 Lost=0;
            if (PreviousBits.Num()==Bits.Num())
            {
                for (int32 I=0; I<Bits.Num(); ++I) { Lost+=FPlatformMath::CountBits(uint32(PreviousBits[I]&~Bits[I])); }
            }
            if (Lost>PeakLost)
            {
                PeakLost=Lost;
                AddInfo(FString::Printf(TEXT("RAMP_CREST_PEAK from=%s foot=%s lost=%d"),*From.ToString(),*CapsuleFoot.ToString(),Lost));
            }
            if (Y==2371)
            {
                TestTrue(FString::Printf(TEXT("The recorded open target stays visible at x=%.2f"),X),
                    Sight.Trace(CapsuleFoot,LowGround)==ELDSightResult::Visible && LDObservation::CoverageBit(Bits,LowCell));
            }
            PreviousBits=Bits;
        }
        TestEqual(TEXT("Each recorded lane sweeps across the whole seam"),LaneSamples,65);
        Samples+=LaneSamples;
    }
    AddInfo(FString::Printf(TEXT("RAMP_CREST_REPLAY samples=%d peak_lost_per_step=%d"),Samples,PeakLost));
    TestTrue(TEXT("Crossing the real ramp seam never discards a large patch of visible terrain"),PeakLost<=8);
    Sight.Coverage(ShoulderViewer,Bits);
    int32 CoveredShoulders=0;
    for(FVector Shoulder: {FVector(2450,2030,1500),FVector(2450,1880,1500),FVector(2530,1880,1500)})
    {
        if(!TestTrue(TEXT("The recorded shoulder point lies on the same elevation"),
            ReadGround(Shoulder)&&FMath::IsNearlyEqual(Shoulder.Z,ShoulderViewer.Z,3.))){return false;}
        TestEqual(TEXT("An open shoulder beside the ramp is visible to gameplay"),
            Sight.Trace(ShoulderViewer,Shoulder),ELDSightResult::Visible);
        CoveredShoulders+=LDObservation::CoverageBit(Bits,LDObservation::CoverageIndex(CoverageBounds,FVector2D(Shoulder)))?1:0;
    }
    TestEqual(TEXT("The rendered coverage includes the recorded shoulder cells"),CoveredShoulders,3);
    return true;
}

// PERF-01: the match's sight samples each coverage column on the first scan that reaches it. Such a sight answers every
// scan bit for bit like one that sampled every column while it was built: on and under a bridge deck and beside a wall,
// from the very first scan and again once warm.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDLazyCoverageParity, "Lockdown.Rules.StaticScene.LazyCoverageParity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDLazyCoverageParity::RunTest(const FString& Parameters)
{
    const auto Compare = [this](const TCHAR* Label, const FLDSightGeometry& Eager, const FLDSightGeometry& Lazy, const TArray<FVector>& Feet)
    {
        bool bGood = true;
        int32 Covered = 0;
        for (int32 Pass = 0; Pass < 2; ++Pass)
        {
            for (const FVector& Foot : Feet)
            {
                TArray<uint8> LazyBits, EagerBits;
                Lazy.Coverage(Foot, LazyBits);
                Eager.Coverage(Foot, EagerBits);
                for (const uint8 Byte : EagerBits) { Covered += FPlatformMath::CountBits(Byte); }
                if (LazyBits != EagerBits)
                {
                    bGood = false;
                    AddError(FString::Printf(TEXT("%s: the %s scan from %s differs"), Label, Pass == 0 ? TEXT("first") : TEXT("warm"), *Foot.ToString()));
                }
            }
        }
        return TestTrue(FString::Printf(TEXT("%s scans cover ground (%d cells)"), Label, Covered), Covered > 0) && bGood;
    };

    auto* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
    auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("Native cube collision fixture"), Cube)) { UEditorLoadingAndSavingUtils::NewBlankMap(false); return false; }
    const auto Place = [&](FVector At, FVector Scale, bool bTerrain)
    {
        auto* Actor = World->SpawnActor<AStaticMeshActor>();
        auto* Part = Actor->GetStaticMeshComponent();
        Part->SetStaticMesh(Cube); Part->SetCollisionProfileName(TEXT("BlockAll"));
        if (bTerrain)
        {
            Actor->Tags.Add(LDDemoWorld::TerrainTag);
            Part->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore);
        }
        else { Part->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Block); }
        Actor->SetActorScale3D(Scale); Actor->SetActorLocation(At);
    };
    Place(FVector(0,0,-50), FVector(100,100,1), true);
    Place(FVector(850,0,275), FVector(4,8,.5), true);
    Place(FVector(-300,600,125), FVector(1,4,2.5), false);
    FLDDemoWorldGeometry Geometry;
    Geometry.LevelStepCm = {50,1}; Geometry.SightSampleHeightCm = {120,1};
    auto& Surface = Geometry.Surfaces.AddDefaulted_GetRef(); Surface.Id = TEXT("test_floor");
    Surface.MinCm.X = {-5000,1}; Surface.MinCm.Y = {-5000,1};
    Surface.MaxCm.X = {5000,1}; Surface.MaxCm.Y = {5000,1};
    FLDDemoVisionRangeParameters Range;
    Range.NeutralHeightCm={35,1}; Range.FullHeightCm={120,1};
    Range.UphillRadiusBp=7500; Range.DownhillRadiusBp=12500;
    FString Error;
    LDDemoWorld::FTerrain Terrain;
    FLDSightGeometry Eager, Lazy;
    bool bGood = TestTrue(TEXT("The bridge scene's terrain builds"), Terrain.Build(Geometry, Error));
    Terrain.BindScene(*World,FBox(FVector(-5000,-5000,-100),FVector(5000,5000,1500)));
    bGood = bGood && TestTrue(TEXT("The bridge scene binds eagerly and lazily: ") + Error,
        Eager.Build(Geometry,{TEXT("lazy_sight"),1,1},{1400,1},Range,Error,World,&Terrain,false)
        && Lazy.Build(Geometry,{TEXT("lazy_sight"),1,1},{1400,1},Range,Error,World,&Terrain,true));
    bGood = bGood && Compare(TEXT("Bridge scene"), Eager, Lazy, {FVector(900,0,300), FVector(900,0,0), FVector(0,0,0),
        FVector(-700,300,0), FVector(1500,-400,0)});
    // On and under the deck share their columns: each also starts from an empty cache of its own.
    for (const FVector& Foot : {FVector(900,0,300), FVector(900,0,0)})
    {
        FLDSightGeometry Cold;
        bGood = bGood && TestTrue(TEXT("A cold bridge sight binds: ") + Error,
            Cold.Build(Geometry,{TEXT("lazy_sight"),1,1},{1400,1},Range,Error,World,&Terrain,true));
        TArray<uint8> ColdBits, EagerBits;
        Cold.Coverage(Foot, ColdBits);
        Eager.Coverage(Foot, EagerBits);
        int32 Cells = 0;
        for (const uint8 Byte : ColdBits) { Cells += FPlatformMath::CountBits(Byte); }
        bGood &= TestTrue(FString::Printf(TEXT("A cold first scan from %s covers ground (%d cells) bit for bit"), *Foot.ToString(), Cells),
            Cells > 0 && ColdBits == EagerBits);
    }
    // A rest's prefill samples the same columns a scan would.
    FLDSightGeometry Prefilled;
    bGood = bGood && TestTrue(TEXT("The prefilled bridge scene binds: ") + Error,
        Prefilled.Build(Geometry,{TEXT("lazy_sight"),1,1},{1400,1},Range,Error,World,&Terrain,true));
    int32 Slices = 0;
    while (bGood && !Prefilled.CoveragePrefilled() && Slices < 1000000) { Prefilled.PrefillCoverage(FPlatformTime::Seconds() - 1.); ++Slices; }
    bGood = bGood && TestTrue(FString::Printf(TEXT("The prefill completes in slices (%d)"), Slices), Prefilled.CoveragePrefilled() && Slices > 1)
        && Compare(TEXT("Prefilled bridge scene"), Eager, Prefilled, {FVector(900,0,300), FVector(900,0,0), FVector(-700,300,0)});
    UEditorLoadingAndSavingUtils::NewBlankMap(false);
    return bGood;
}

// P1-D 坡道视线对称: the native walkable profile joins real stairs and floor pieces with a seam a single ray falls through,
// while a 50 cm lip and a face steeper than the walkable floor still break it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWalkableSightProfile, "Lockdown.Rules.StaticScene.WalkableSightProfile",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDWalkableSightProfile::RunTest(const FString& Parameters)
{
    auto* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
    ON_SCOPE_EXIT { UEditorLoadingAndSavingUtils::NewBlankMap(false); };
    auto* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!TestNotNull(TEXT("Native cube collision fixture"), Cube)) { return false; }
    const auto Place = [&](const FVector& At, const FVector& Scale)
    {
        auto* Actor = World->SpawnActor<AStaticMeshActor>();
        auto* Part = Actor->GetStaticMeshComponent();
        Part->SetStaticMesh(Cube); Part->SetCollisionProfileName(TEXT("BlockAll"));
        Part->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore);
        Actor->Tags.Add(LDDemoWorld::TerrainTag);
        Actor->SetActorScale3D(Scale); Actor->SetActorLocation(At);
        return Actor;
    };
    Place(FVector(0,0,-50), FVector(100,100,1));
    // Eight 20 cm risers on 24 cm treads, shorter than the profile's sample spacing, then a landing.
    constexpr double StairTread = 24, StairRiser = 20;
    constexpr int32 StairSteps = 8;
    const double StairEnd = StairSteps * StairTread + 200;
    for (int32 StairStep = 1; StairStep <= StairSteps; ++StairStep)
    {
        Place(FVector((StairStep * StairTread + StairEnd) * .5, 0, StairStep * StairRiser * .5),
            FVector((StairEnd - StairStep * StairTread) / 100., 8, StairStep * StairRiser / 100.));
    }
    // Two floor pieces 50 cm up with a 3 cm seam right under the middle sample of the line across them.
    Place(FVector(-150.75, 1000, 25), FVector(2.985, 8, .5));
    Place(FVector(150.75, 1000, 25), FVector(2.985, 8, .5));
    // A 50 cm lip, as the Demo world's cliffs.
    Place(FVector(150, -1000, 25), FVector(3, 8, .5));
    // A 60 degree face up to a 104 cm landing.
    const FVector SteepAlong(60, 0, 104);
    const FQuat SteepRotation = FRotationMatrix::MakeFromXZ(SteepAlong, FVector::UpVector).ToQuat();
    auto* SteepFace = Place(FVector(0, -2000, 52) - SteepRotation.GetAxisZ() * 50, FVector(SteepAlong.Size() / 100., 8, 1));
    SteepFace->SetActorRotation(SteepRotation);
    Place(FVector(180, -2000, 52), FVector(3, 8, 1.04));
    FLDDemoWorldGeometry Geometry;
    Geometry.LevelStepCm = {50,1}; Geometry.SightSampleHeightCm = {120,1};
    auto& Surface = Geometry.Surfaces.AddDefaulted_GetRef(); Surface.Id = TEXT("test_floor");
    Surface.MinCm.X = {-5000,1}; Surface.MinCm.Y = {-5000,1};
    Surface.MaxCm.X = {5000,1}; Surface.MaxCm.Y = {5000,1};
    FLDDemoVisionRangeParameters Range;
    Range.NeutralHeightCm={35,1}; Range.FullHeightCm={120,1};
    Range.UphillRadiusBp=7500; Range.DownhillRadiusBp=12500;
    FString Error;
    LDDemoWorld::FTerrain Terrain;
    if (!TestTrue(TEXT("The profile scene's terrain builds: ") + Error, Terrain.Build(Geometry, Error))) { return false; }
    Terrain.BindScene(*World, FBox(FVector(-5000,-5000,-100), FVector(5000,5000,1500)));
    FLDSightGeometry Sight;
    if (!TestTrue(TEXT("The profile scene binds: ") + Error,
        Sight.Build(Geometry, {TEXT("walkable_sight"),1,1}, {1400,1}, Range, Error, World, &Terrain))) { return false; }
    const FVector StairLow(-100, 0, 0), StairHigh(StairEnd - 100, 0, StairSteps * StairRiser);
    TestTrue(TEXT("Stairs with treads shorter than the sample spacing join both ways"),
        Sight.WalkableConnection(StairLow, StairHigh) && Sight.WalkableConnection(StairHigh, StairLow));
    TestEqual(TEXT("Terrain sight up and down those stairs is mutual"), Sight.Trace(StairLow, StairHigh), Sight.Trace(StairHigh, StairLow));
    TestTrue(TEXT("A seam between floor pieces does not break the connection"),
        Sight.WalkableConnection(FVector(-200, 1000, 50), FVector(200, 1000, 50)));
    TestTrue(TEXT("A 50 cm lip breaks the connection both ways"),
        !Sight.WalkableConnection(FVector(-200, -1000, 0), FVector(200, -1000, 50))
        && !Sight.WalkableConnection(FVector(200, -1000, 50), FVector(-200, -1000, 0)));
    TestTrue(TEXT("A face steeper than the walkable floor breaks the connection both ways"),
        !Sight.WalkableConnection(FVector(-150, -2000, 0), FVector(150, -2000, 104))
        && !Sight.WalkableConnection(FVector(150, -2000, 104), FVector(-150, -2000, 0)));
    return true;
}
