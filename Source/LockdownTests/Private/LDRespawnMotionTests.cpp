#include "Misc/AutomationTest.h"
#include "Character/LDCameraMotion.h"

#if WITH_DEV_AUTOMATION_TESTS
// 复活回场 (HUD motion batch 3, bold): the camera drops from 25% higher with a lead along the view over 0.75 s, ease-out
// cubic, blurred over its first 0.3 s, and is exactly at rest outside that span; a reduced drop is shallower.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRespawnMotionCameraDropTest,"Lockdown.Rules.UIMotion.RespawnCameraDrop",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDRespawnMotionCameraDropTest::RunTest(const FString& Parameters)
{
    using namespace LDCameraMotion;
    TestEqual(TEXT("The drop lasts 0.75 s"),RespawnSeconds,.75);
    TestEqual(TEXT("It starts 25% higher"),RespawnArmFactor(0.),1.25f,1e-4f);
    TestEqual(TEXT("Nothing before it starts"),RespawnArmFactor(-.01),1.f);
    TestEqual(TEXT("At rest once it is over"),RespawnArmFactor(RespawnSeconds),1.f);
    TestEqual(TEXT("Ease-out cubic: most of the drop is done halfway"),RespawnArmFactor(RespawnSeconds*.5),1.f+.25f*.125f,1e-4f);
    TestTrue(TEXT("It only falls"),RespawnArmFactor(.1)>RespawnArmFactor(.2)&&RespawnArmFactor(.2)>RespawnArmFactor(.5));
    TestEqual(TEXT("Reduced effects drop less"),RespawnArmFactor(0.,.45f),1.f+.25f*.45f,1e-4f);
    TestEqual(TEXT("No strength, no drop"),RespawnArmFactor(0.,0.f),1.f);
    TestEqual(TEXT("The lead starts whole"),RespawnLead(0.),1.f);
    TestEqual(TEXT("The lead is gone at the end"),RespawnLead(RespawnSeconds),0.f);
    TestEqual(TEXT("The blur starts whole"),RespawnBlur(0.),1.f);
    TestEqual(TEXT("The blur is half way at 0.15 s"),RespawnBlur(.15),.5f,1e-4f);
    TestEqual(TEXT("No blur after 0.3 s"),RespawnBlur(RespawnBlurSeconds),0.f);
    TestEqual(TEXT("A far age moves nothing"),RespawnArmFactor(TNumericLimits<double>::Max()),1.f);
    return true;
}

// The colour comes back as a circle from the body: nothing for its first 60 ms, then 0.6 s ease-out quad to the screen's
// diagonal, the front ring lit 28% and fading over the last part; done after it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRespawnMotionSweepTest,"Lockdown.Rules.UIMotion.RespawnSweep",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDRespawnMotionSweepTest::RunTest(const FString& Parameters)
{
    using namespace LDCameraMotion;
    FSweep Sweep=SweepAt(0.);
    TestTrue(TEXT("Nothing has come back at once"),Sweep.Reach==0.f&&!Sweep.bDone);
    Sweep=SweepAt(SweepDelaySeconds);
    TestTrue(TEXT("The front starts fully lit"),Sweep.Reach==0.f&&FMath::IsNearlyEqual(Sweep.Lift,.28f,1e-4f));
    Sweep=SweepAt(SweepDelaySeconds+SweepSeconds*.5);
    TestEqual(TEXT("Ease-out quad: three quarters out halfway"),Sweep.Reach,.75f,1e-4f);
    TestEqual(TEXT("Still fully lit before the fade"),Sweep.Lift,.28f,1e-4f);
    Sweep=SweepAt(SweepDelaySeconds+SweepSeconds-.001);
    TestTrue(TEXT("The front light is nearly out at the end"),Sweep.Lift<.01f&&Sweep.Reach>.99f);
    Sweep=SweepAt(SweepDelaySeconds+SweepSeconds);
    TestTrue(TEXT("Done: all colour back, no ring"),Sweep.bDone&&Sweep.Reach==1.f&&Sweep.Lift==0.f);
    TestEqual(TEXT("A 260 px feather"),SweepFeatherPx,260.f);
    return true;
}

// Only the accepted owner state's Dead -> Alive in the same match starts the respawn moves; a first sample alive, a new
// match and a body that never fell start nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRespawnMotionWatchTest,"Lockdown.Rules.UIMotion.RespawnWatch",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDRespawnMotionWatchTest::RunTest(const FString& Parameters)
{
    LDCameraMotion::FRespawnWatch Watch;
    TestFalse(TEXT("Alive at the first sample is no respawn"),Watch.Observe(3,false,true,1.));
    TestFalse(TEXT("Staying alive is no respawn"),Watch.Observe(3,false,true,2.));
    TestTrue(TEXT("No age before any"),Watch.Age(2.)<0.);
    TestFalse(TEXT("Falling is no respawn"),Watch.Observe(3,true,false,3.));
    TestFalse(TEXT("A phase between dead and alive keeps waiting"),Watch.Observe(3,false,false,4.));
    TestTrue(TEXT("Standing up again is"),Watch.Observe(3,false,true,5.)&&Watch.At==5.);
    TestEqual(TEXT("Its age runs from then"),Watch.Age(5.5),.5);
    TestFalse(TEXT("Only once"),Watch.Observe(3,false,true,6.));
    Watch.Observe(3,true,false,7.);
    TestFalse(TEXT("A new match forgets the old death"),Watch.Observe(4,false,true,8.));
    TestTrue(TEXT("and its moves"),Watch.At<0.);
    TestFalse(TEXT("Leaving the match (0) is no respawn"),Watch.Observe(0,false,false,9.));
    return true;
}
#endif
