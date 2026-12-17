#include "Misc/AutomationTest.h"
#include "UI/LDFxPaint.h"
#include "UI/LDHUDFx.h"
#include "UI/LDMotion.h"
#include "UI/LDResultReport.h"
#include "UI/LDTween.h"
#include "UI/LDUIRoot.h"
#include "UI/LDWorkshopModel.h"
#include "UI/LDWorldFeedback.h"
#include "UI/LDWorldLabels.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    LDHudFx::FOwnSample OwnSample(uint32 Life,bool bAlive,float Health,float Shield=0.f,float Momentum=1.f)
    {
        LDHudFx::FOwnSample Out;
        Out.Match=7;Out.Life=Life;Out.bAlive=bAlive;Out.Health=Health;Out.Shield=Shield;Out.Momentum=Momentum;
        return Out;
    }
}

// The combat HUD's effects answer facts only: the first sample and a respawn at full health set off no heal, slow
// regeneration stays quiet, and a shield that runs out by itself does not shatter.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIMotionOwnWatchTest,"Lockdown.Rules.UIMotion.OwnWatch",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIMotionOwnWatchTest::RunTest(const FString& Parameters)
{
    LDHudFx::FOwnWatch Watch;
    LDHudFx::FOwnAnswer Answer=Watch.Observe(OwnSample(1,true,.5f,.2f),1.);
    TestTrue(TEXT("The first sample sets nothing off"),!Answer.bHit&&!Answer.bRespawned&&Watch.HitAt<0.&&Watch.HealAt<0.&&Watch.ShieldAt<0.);
    Watch.Observe(OwnSample(1,true,.505f,.2f),2.);
    TestTrue(TEXT("Slow regeneration is no heal"),Watch.HealAt<0.);
    Watch.Observe(OwnSample(1,true,.6f,.2f),3.);
    TestEqual(TEXT("A real heal is seen when it lands"),Watch.HealAt,3.);
    Answer=Watch.Observe(OwnSample(1,true,.4f,.2f),4.);
    TestTrue(TEXT("A loss is a hit"),Answer.bHit&&Watch.HitAt==4.);
    Watch.Observe(OwnSample(1,true,.4f,0.f),5.);
    TestTrue(TEXT("A shield that runs out does not shatter"),Watch.BreakAt<0.);
    Watch.Observe(OwnSample(1,true,.4f,.3f),6.);
    TestEqual(TEXT("A new shield is seen"),Watch.ShieldAt,6.);
    LDHudFx::FOwnSample Struck=OwnSample(1,true,.4f,0.f);Struck.bStruck=true;
    Answer=Watch.Observe(Struck,7.);
    TestTrue(TEXT("A struck shield shatters where it ended"),Answer.bHit&&Watch.BreakAt==7.&&FMath::IsNearlyEqual(Watch.BreakEnd,.7f,1e-4f));
    Answer=Watch.Observe(OwnSample(1,true,.4f,0.f,.5f),8.);
    TestTrue(TEXT("A spend remembers where the bar stood"),Answer.bSpent&&Watch.SpendAt==8.&&Watch.SpendFrom==1.f);
    Watch.Observe(OwnSample(1,false,0.f),9.);
    Answer=Watch.Observe(OwnSample(2,true,1.f),10.);
    TestTrue(TEXT("Standing up is a respawn and not a heal"),Answer.bRespawned&&Watch.RespawnAt==10.&&Watch.HealAt==3.);
    LDHudFx::FOwnSample Other=OwnSample(1,true,.2f);Other.Match=8;
    Answer=Watch.Observe(Other,11.);
    TestTrue(TEXT("Another match starts clean"),!Answer.bHit&&Watch.HitAt<0.&&Watch.RespawnAt<0.);
    return true;
}

// A rolled figure takes its first value at once, never shows a stale one for long and ends on the exact words.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIMotionFigureTest,"Lockdown.Rules.UIMotion.Figure",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIMotionFigureTest::RunTest(const FString& Parameters)
{
    LDHudFx::FFigure Figure;
    Figure.Unknown(TEXT("—"));
    TestEqual(TEXT("An unknown value shows its placeholder"),Figure.Advance(0.),FString(TEXT("—")));
    Figure.Set(800.,TEXT("800"));
    TestEqual(TEXT("The first value is taken at once"),Figure.Advance(1.),FString(TEXT("800")));
    Figure.Set(400.,TEXT("400"));
    const int32 Between=FCString::Atoi(*Figure.Advance(5.));
    TestTrue(TEXT("A change after a long rest still rolls"),Between>400&&Between<800);
    FString Shown;
    for(int32 Frame=1;Frame<=60;++Frame){Shown=Figure.Advance(5.+Frame/60.);}
    TestEqual(TEXT("It ends on the exact words"),Shown,FString(TEXT("400")));
    // A lost body's last point: 60 left to roll is over within half a second, not held at 1.
    Figure.Set(60.,TEXT("60"));Figure.Advance(20.);
    for(int32 Frame=1;Frame<=60;++Frame){Figure.Advance(20.+Frame/60.);}
    Figure.Set(0.,TEXT("0"));
    for(int32 Frame=0;Frame<=24;++Frame){Shown=Figure.Advance(22.+Frame/60.);}
    TestEqual(TEXT("It reaches nothing without waiting at 1"),Shown,FString(TEXT("0")));
    LDMotion::FRoll Roll;
    Roll.Advance(100.,0.);
    TestEqual(TEXT("A loss can be shown at once"),Roll.Advance(40.,.016,13.,true),40.);
    return true;
}

// The curves the painters share start and end where they say, so nothing is left displaced once a motion is over.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIMotionCurvesTest,"Lockdown.Rules.UIMotion.Curves",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIMotionCurvesTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Arriving starts at nothing and ends in place"),LDHudFx::Arrive(-.1)==0.f&&LDHudFx::Arrive(.3)==1.f);
    TestTrue(TEXT("A knock starts and ends at rest"),LDHudFx::Settle(-1.,1.5f)==1.f&&LDHudFx::Settle(0.,1.5f)==1.5f&&LDHudFx::Settle(1.,1.5f)==1.f);
    TestTrue(TEXT("A shake is over when it says"),LDMotion::ShakeOffset(-.1,.3,8.f)==0.f&&LDMotion::ShakeOffset(.3,.3,8.f)==0.f);
    TestTrue(TEXT("Nothing blinks before its last two seconds"),LDHudFx::LastCall(2.)==1.f&&LDHudFx::LastCall(9.)==1.f);
    for(int32 Step=0;Step<=40;++Step)
    {
        const float Beat=LDFx::Heartbeat(Step*.05),Blink=LDHudFx::LastCall(Step*.05);
        if(Beat<0.f||Beat>1.f||Blink<.2f||Blink>1.f){AddError(TEXT("A beat or a blink leaves its range"));break;}
    }
    const FVector2D From(10.,20.),To(300.,400.);
    TestTrue(TEXT("A flight leaves and lands on its points"),LDFx::Flight(From,To,0.f).Equals(From,.01)&&LDFx::Flight(From,To,1.f).Equals(To,.01));
    LDTween::FFollow Follow;
    TestEqual(TEXT("A followed state is taken at once"),Follow.To(1.f,5.,.2),1.f);
    TestEqual(TEXT("It sets off from where it is"),Follow.To(0.f,6.,.2),1.f);
    TestEqual(TEXT("It arrives"),Follow.To(0.f,6.3,.2),0.f);
    return true;
}

// World bars and marks: a tick of damage never shakes the bar, a shield tells broken from run out, a cut-off cast is told
// from a released one, and a body first seen shows its marks at rest.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIMotionWorldLabelsTest,"Lockdown.Rules.UIMotion.WorldLabels",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIMotionWorldLabelsTest::RunTest(const FString& Parameters)
{
    LDWorldLabels::FBarTrailState Bar;
    const FGuid NoHit;
    LDWorldLabels::AdvanceBarTrail(Bar,100000,100000,20000,0,NoHit,10.);
    LDWorldLabels::AdvanceBarTrail(Bar,99000,100000,20000,0,NoHit,11.);
    TestTrue(TEXT("A 1 % tick is a loss without a shake"),Bar.LastDamagedAtSec==11.&&Bar.LastShakeAtSec<0.);
    LDWorldLabels::AdvanceBarTrail(Bar,94000,100000,20000,0,NoHit,12.);
    TestTrue(TEXT("A 5 % loss shakes lightly"),Bar.LastShakeAtSec==12.&&Bar.ShakePx==3.f);
    LDWorldLabels::AdvanceBarTrail(Bar,70000,100000,20000,0,NoHit,13.);
    TestTrue(TEXT("A heavy loss shakes harder"),Bar.LastShakeAtSec==13.&&Bar.ShakePx==4.f);
    LDWorldLabels::AdvanceBarTrail(Bar,70000,100000,0,0,NoHit,15.);
    TestTrue(TEXT("A shield gone long after the last hit ran out"),Bar.LastShieldEndAtSec==15.&&Bar.LastShieldBreakAtSec<0.);
    LDWorldLabels::AdvanceBarTrail(Bar,70000,100000,20000,0,NoHit,16.);
    TestEqual(TEXT("A new shield is a gain"),Bar.LastShieldGainAtSec,16.);
    LDWorldLabels::AdvanceBarTrail(Bar,70000,100000,9000,0,NoHit,17.);
    LDWorldLabels::AdvanceBarTrail(Bar,70000,100000,0,0,NoHit,17.2);
    TestEqual(TEXT("A shield gone right after a hit was broken"),Bar.LastShieldBreakAtSec,17.2);

    TestTrue(TEXT("A windup that vanishes before its release was cut off"),LDWorldLabels::CastCutOff(true,5.,4.5,false,4.6));
    TestFalse(TEXT("One that reached its release was not"),LDWorldLabels::CastCutOff(true,5.,4.95,false,5.02));
    TestFalse(TEXT("One still shown was not"),LDWorldLabels::CastCutOff(true,5.,4.5,true,4.6));
    TestFalse(TEXT("A gap in the samples says nothing"),LDWorldLabels::CastCutOff(true,5.,4.,false,4.9));

    LDWorldLabels::FMarkTrack Track;
    LDWorldLabels::AdvanceMarks(Track,{LDWorldLabels::FMarkKey{1,1,nullptr}},10.);
    TestEqual(TEXT("A body first seen shows its marks at rest"),LDWorldLabels::MarkScale(Track.Held.FindChecked(1),10.),1.f);
    LDWorldLabels::AdvanceMarks(Track,{LDWorldLabels::FMarkKey{1,2,nullptr},LDWorldLabels::FMarkKey{2,1,nullptr}},11.);
    TestTrue(TEXT("A stack knocks and a new mark pops in"),Track.Held.FindChecked(1).KnockAt==11.&&LDWorldLabels::MarkScale(Track.Held.FindChecked(2),11.)<.5f);
    Track.Held.FindChecked(2).Side=20.f;
    LDWorldLabels::AdvanceMarks(Track,{LDWorldLabels::FMarkKey{1,2,nullptr}},12.);
    TestEqual(TEXT("A drawn mark that ended leaves where it stood"),Track.Leaving.Num(),1);
    LDWorldLabels::AdvanceMarks(Track,{LDWorldLabels::FMarkKey{1,2,nullptr}},12.5);
    TestEqual(TEXT("And is gone soon after"),Track.Leaving.Num(),0);
    TestEqual(TEXT("A long status is steady before its end"),LDWorldLabels::MarkBlink(.8f,8.f,3.2),1.f);
    TestEqual(TEXT("A status too short to warn about never blinks"),LDWorldLabels::MarkBlink(.5f,.5f,3.2),1.f);

    TestTrue(TEXT("A number lands large, rests at its size and leaves smaller"),LDWorldFeedback::NumberScale(0.,0.f)==LDWorldFeedback::BirthScale
        &&LDWorldFeedback::NumberScale(.2,.3f)==1.f&&FMath::IsNearlyEqual(LDWorldFeedback::NumberScale(1.,1.f),LDWorldFeedback::LeaveScale,1e-4f));
    TestTrue(TEXT("The results table at rest is complete"),ULDResultReport::RowIn(-1.f,7)==1.f&&ULDResultReport::CountIn(-1.f)==1.f);
    TestTrue(TEXT("Its rows come in order and all are in by the end"),ULDResultReport::RowIn(.1f,0)>ULDResultReport::RowIn(.1f,2)
        &&ULDResultReport::RowIn(ULDResultReport::RevealSeconds,7)>.99f&&ULDResultReport::CountIn(ULDResultReport::RevealSeconds)==1.f);
    return true;
}

// Wiping into and out of the match: the picture behind the slabs only changes while they cover the screen, and nothing is
// left over once they have opened.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIMotionWipeTest,"Lockdown.Rules.UIMotion.Wipe",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIMotionWipeTest::RunTest(const FString& Parameters)
{
    bool bIn=false,bOut=true,bCovered=true;
    for(int32 Step=0;Step<=600;++Step)
    {
        const double At=Step*.001;
        const LDBumper::FWipe Enter=LDBumper::Wipe(At,-1.),Leave=LDBumper::Wipe(-1.,At);
        if(Enter.bPicture!=bIn){bCovered&=Enter.Closing>=1.;bIn=Enter.bPicture;}
        if(Leave.bPicture!=bOut){bCovered&=Leave.Closing>=1.;bOut=Leave.bPicture;}
    }
    TestTrue(TEXT("The picture only changes behind closed slabs"),bCovered&&bIn&&!bOut);
    TestFalse(TEXT("No slab is left after the entry"),LDBumper::Wipe(LDBumper::CloseSec+LDBumper::OpenSec,-1.).bSlabs);
    TestFalse(TEXT("No slab is left after the exit"),LDBumper::Wipe(-1.,LDBumper::FadeSec).bSlabs);
    TestTrue(TEXT("Without a lobby to close the picture is simply up"),LDBumper::Wipe(-1.,-1.).bPicture&&!LDBumper::Wipe(-1.,-1.).bSlabs);
    return true;
}

// A figure of the build page rolls between two texts it already states: the words stay whole and the end is exact.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIMotionBuildFiguresTest,"Lockdown.Rules.UIMotion.BuildFigures",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIMotionBuildFiguresTest::RunTest(const FString& Parameters)
{
    const FString Between=LDWorkshop::RollFigure(TEXT("100%"),TEXT("200%"),.5f);
    TestTrue(TEXT("The number is mixed and its unit kept"),Between.EndsWith(TEXT("%"))&&FCString::Atoi(*Between)>100&&FCString::Atoi(*Between)<200);
    TestEqual(TEXT("It ends on the exact text"),LDWorkshop::RollFigure(TEXT("100%"),TEXT("200%"),1.f),FString(TEXT("200%")));
    TestEqual(TEXT("Other words are not mixed"),LDWorkshop::RollFigure(TEXT("100 米"),TEXT("200%"),.5f),FString(TEXT("200%")));
    TestEqual(TEXT("A gain is signed"),LDWorkshop::FigureDelta(TEXT("12%"),TEXT("13.5%")),FString(TEXT("+1.5%")));
    TestTrue(TEXT("No change says nothing"),LDWorkshop::FigureDelta(TEXT("12%"),TEXT("12%")).IsEmpty());
    LDWorkshop::FFigureRoll Roll;
    TestEqual(TEXT("The first text is taken at once"),Roll.Shown(TEXT("40"),1.),FString(TEXT("40")));
    Roll.Shown(TEXT("80"),2.);
    TestEqual(TEXT("And the last one is reached"),Roll.Shown(TEXT("80"),2.5),FString(TEXT("80")));
    return true;
}

// A short figure rolls over towards where it went; the first one stands at once and a change can wait for its place.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIMotionRollingTextTest,"Lockdown.Rules.UIMotion.RollingText",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIMotionRollingTextTest::RunTest(const FString& Parameters)
{
    LDHudFx::FRollingText Figure;
    Figure.Show(TEXT("3"),10.);
    TestEqual(TEXT("The first figure stands"),Figure.Turn(10.),1.f);
    Figure.Show(TEXT("3"),11.);
    TestTrue(TEXT("The same figure never rolls"),Figure.At<0.);
    Figure.Show(TEXT("10"),12.,12.5);
    TestTrue(TEXT("More rolls upwards, by value"),Figure.bUp&&Figure.Was==TEXT("3"));
    TestEqual(TEXT("It waits until its place stands"),Figure.Turn(12.4),0.f);
    TestEqual(TEXT("And ends whole"),Figure.Turn(12.5+LDHudFx::RollOverSeconds),1.f);
    Figure.Show(TEXT("9"),20.);
    TestFalse(TEXT("Less rolls downwards"),Figure.bUp);
    Figure.Show(FString(),21.);
    Figure.Show(TEXT("2"),22.);
    TestEqual(TEXT("Out of nothing it stands at once"),Figure.Turn(22.),1.f);
    return true;
}

// The hit arc opens towards the striker: clockwise degrees from the top of the screen.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIMotionBearingTest,"Lockdown.Rules.UIMotion.Bearing",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIMotionBearingTest::RunTest(const FString& Parameters)
{
    const FVector2D Body(400.,300.);
    TestEqual(TEXT("Above"),LDHudFx::BearingOf(Body,Body+FVector2D(0.,-50.)),0.f,.01f);
    TestEqual(TEXT("Right"),LDHudFx::BearingOf(Body,Body+FVector2D(50.,0.)),90.f,.01f);
    TestEqual(TEXT("Below"),LDHudFx::BearingOf(Body,Body+FVector2D(0.,50.)),180.f,.01f);
    TestEqual(TEXT("Left"),LDHudFx::BearingOf(Body,Body+FVector2D(-50.,0.)),270.f,.01f);
    return true;
}
#endif
