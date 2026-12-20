#include "Misc/AutomationTest.h"
#include "Character/LDModelPicking.h"
#include "UI/LDWorldLabels.h"

#if WITH_DEV_AUTOMATION_TESTS
// A ground ring's cut under bodies consults only the bodies whose bounds meet a triangle of the camera and two neighbouring
// ring points: every segment from the camera to a point of that edge must miss a box the test calls apart.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRingOcclusionNearTest,"Lockdown.Rules.WorldLabels.RingOcclusionNear",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDRingOcclusionNearTest::RunTest(const FString& Parameters)
{
    const FBox Body(FVector(-30.,-30.,0.),FVector(30.,30.,180.));
    const FVector Camera(-900.,0.,1100.);
    TestTrue(TEXT("A ring behind the body meets it"),LDWorldLabels::TriangleTouchesBox(Body,Camera,FVector(60.,-20.,0.),FVector(60.,20.,0.)));
    TestFalse(TEXT("A ring well to the side does not"),LDWorldLabels::TriangleTouchesBox(Body,Camera,FVector(60.,400.,0.),FVector(80.,420.,0.)));
    TestFalse(TEXT("An invalid box meets nothing"),LDWorldLabels::TriangleTouchesBox(FBox(ForceInit),Camera,FVector::ZeroVector,FVector(1.,0.,0.)));
    // Against brute force: wherever the test says apart, no sampled ray from the camera to the edge enters the box.
    FRandomStream Random(4242);
    int32 Apart=0,Wrong=0;
    for(int32 Case=0;Case<4000;++Case)
    {
        const FVector Eye(Random.FRandRange(-1500.,1500.),Random.FRandRange(-1500.,1500.),Random.FRandRange(200.,1500.));
        const FVector P(Random.FRandRange(-200.,200.),Random.FRandRange(-200.,200.),0.),Q=P+FVector(Random.FRandRange(-12.,12.),Random.FRandRange(-12.,12.),0.);
        if(LDWorldLabels::TriangleTouchesBox(Body,Eye,P,Q)){continue;}
        ++Apart;
        for(int32 Step=0;Step<=16;++Step)
        {
            const FVector End=FMath::Lerp(P,Q,Step/16.);
            if(FMath::LineBoxIntersection(Body,Eye,End,End-Eye)){++Wrong;break;}
        }
    }
    TestTrue(TEXT("Many cases are apart"),Apart>500);
    TestEqual(TEXT("No ray of an apart triangle enters the box"),Wrong,0);
    return true;
}

// The occlusion's any-hit query is exactly the nearest-hit trace's "something before the end".
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRingOcclusionBlockedTest,"Lockdown.Rules.WorldLabels.RingOcclusionBlocked",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDRingOcclusionBlockedTest::RunTest(const FString& Parameters)
{
    FRandomStream Random(77);
    TArray<FVector3f> Vertices;TArray<uint32> Indices;
    for(int32 Tri=0;Tri<60;++Tri)
    {
        const FVector3f At(Random.FRandRange(-50.f,50.f),Random.FRandRange(-50.f,50.f),Random.FRandRange(0.f,180.f));
        for(int32 Corner=0;Corner<3;++Corner)
        {
            Indices.Add(uint32(Vertices.Num()));
            Vertices.Add(At+FVector3f(Random.FRandRange(-20.f,20.f),Random.FRandRange(-20.f,20.f),Random.FRandRange(-20.f,20.f)));
        }
    }
    int32 Hidden=0,Disagree=0;
    for(int32 Ray=0;Ray<3000;++Ray)
    {
        const FVector Start(Random.FRandRange(-600.,600.),Random.FRandRange(-600.,600.),Random.FRandRange(300.,900.));
        const FVector End(Random.FRandRange(-80.,80.),Random.FRandRange(-80.,80.),Random.FRandRange(-10.,200.));
        double Fraction=1.;
        const bool bNearest=LDModelPicking::Trace(Vertices,Indices,Start,End,Fraction)&&Fraction<1.;
        const bool bAny=LDModelPicking::Blocked(Vertices,Indices,Start,End);
        Hidden+=bNearest?1:0;
        Disagree+=bNearest!=bAny?1:0;
    }
    TestTrue(TEXT("Some rays are hidden and some are not"),Hidden>100&&Hidden<2900);
    TestEqual(TEXT("Any-hit and nearest-hit agree on every ray"),Disagree,0);
    return true;
}
#endif
