#include "Misc/AutomationTest.h"
#include "Framework/LDCaptureTypes.h"
#include "UI/LDHudBeats.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    FLDKillNotice MoreBeatsNotice(uint64 Serial,const FGuid& Victim,std::initializer_list<FGuid> Assisters)
    {
        FLDKillNotice Notice;
        Notice.Serial=Serial;Notice.Victim=Victim;Notice.Killer=FGuid(9,0,0,0);Notice.Cause=ELDKillCause::Contender;
        Notice.Assisters=TArray<FGuid>(Assisters);
        return Notice;
    }
}

// 11: the lip reads the server's charge rule; only a later ReadyAtMs spends a charge (never a press), a charge comes back when
// the same track passes it on the clock, the first sample of a life and a change of the charge count only prime, and the
// cancel capsule hides the lip while it stands.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsDashChargesTest,"Lockdown.Rules.HudBeats.DashCharges",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsDashChargesTest::RunTest(const FString& Parameters)
{
    using LDHudBeats::EChargeChange;
    const LDHudBeats::FChargeState Fresh=LDHudBeats::ChargeStateOf(5000,1000,2,4000);
    TestTrue(TEXT("Just spent: one ready, the other at its start"),Fresh.Ready==1&&FMath::IsNearlyZero(Fresh.Refill));
    const LDHudBeats::FChargeState Quarter=LDHudBeats::ChargeStateOf(5000,2000,2,4000);
    TestTrue(TEXT("A quarter of the way back"),Quarter.Ready==1&&FMath::IsNearlyEqual(Quarter.Refill,.25f,.001f));
    const LDHudBeats::FChargeState Full=LDHudBeats::ChargeStateOf(500,1000,2,4000);
    TestTrue(TEXT("A track in the past is every charge"),Full.Ready==2&&FMath::IsNearlyZero(Full.Refill));

    LDHudBeats::FChargeWatch Watch;
    TestTrue(TEXT("The first sample only primes"),Watch.Observe(1,1,2,0,4000,1000,10.)==EChargeChange::None&&Watch.SpentAt<0.&&Watch.BackAt<0.&&Watch.Ready==2);
    TestTrue(TEXT("Steady samples play nothing"),Watch.Observe(1,1,2,0,4000,1100,10.1)==EChargeChange::None);
    TestTrue(TEXT("The server's later track spends the right charge"),Watch.Observe(1,1,2,5000,4000,1000,11.)==EChargeChange::Spend&&Watch.SpentPip==1&&Watch.SpentAt==11.);
    TestTrue(TEXT("The second dash spends the left one"),Watch.Observe(1,1,2,9000,4000,1200,12.)==EChargeChange::Spend&&Watch.SpentPip==0&&Watch.Ready==0);
    TestTrue(TEXT("The clock passing a charge brings it back"),Watch.Observe(1,1,2,9000,4000,5000,13.)==EChargeChange::Back&&Watch.BackPip==0&&Watch.FullAt<0.);
    TestTrue(TEXT("The last one back fills the lip"),Watch.Observe(1,1,2,9000,4000,9000,14.)==EChargeChange::Back&&Watch.BackPip==1&&Watch.FullAt==14.);
    TestTrue(TEXT("A clock stepping back is no spend"),Watch.Observe(1,1,2,9000,4000,8000,15.)==EChargeChange::None&&Watch.SpentAt==12.);
    TestTrue(TEXT("Moving while the return plays"),Watch.IsMoving(14.1)&&!Watch.IsMoving(16.));
    TestTrue(TEXT("A new life only primes"),Watch.Observe(1,2,2,20000,4000,17000,16.)==EChargeChange::None&&Watch.SpentAt<0.&&Watch.FullAt<0.);
    TestTrue(TEXT("A new charge count only primes"),Watch.Observe(1,2,3,30000,4000,17000,17.)==EChargeChange::None&&Watch.Charges==3&&Watch.SpentAt<0.);
    TestTrue(TEXT("A single charge has no lip to watch"),Watch.Observe(1,2,1,0,4000,17000,18.)==EChargeChange::None&&Watch.Charges==0);

    TestTrue(TEXT("The lip stands over spare charges"),LDHudBeats::ChargeLipShown(2,-1.,1.));
    TestFalse(TEXT("The cancel capsule wins while it stands"),LDHudBeats::ChargeLipShown(2,.5,1.));
    TestTrue(TEXT("The lip comes back when the capsule ends"),LDHudBeats::ChargeLipShown(2,1.2,1.));
    TestFalse(TEXT("No lip for a single charge"),LDHudBeats::ChargeLipShown(1,-1.,1.));
    return true;
}

// 11 timings: the icon dips its full depth and is back within the dip, the returned segment pops from below full past it
// and rests at 1, the recovering front brightens only over its last fifth, the pointer arc's flash fades over its span.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsDashChargeTimingTest,"Lockdown.Rules.HudBeats.DashChargeTiming",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsDashChargeTimingTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("The dip reaches its depth"),FMath::IsNearlyEqual(LDHudBeats::SpendDip(LDHudBeats::SpendDipDownSeconds),LDHudBeats::SpendDipPx,.01f));
    TestTrue(TEXT("The icon is back after the dip"),LDHudBeats::SpendDip(LDHudBeats::SpendDipSeconds)==0.f&&LDHudBeats::SpendDip(-.01)==0.f);
    float Highest=0.f;
    for(int32 Step=0;Step<=50;++Step){Highest=FMath::Max(Highest,LDHudBeats::BackPop(LDHudBeats::BackPopSeconds*Step/50.));}
    TestTrue(TEXT("The return starts low"),LDHudBeats::BackPop(0.)<.5f);
    TestTrue(TEXT("It pops past full"),Highest>1.2f);
    TestEqual(TEXT("It rests at full"),LDHudBeats::BackPop(LDHudBeats::BackPopSeconds),1.f);
    TestTrue(TEXT("The front is steady until the last fifth"),FMath::IsNearlyEqual(LDHudBeats::RefillHeat(.5f),.6f)&&FMath::IsNearlyEqual(LDHudBeats::RefillHeat(.8f),.6f));
    TestTrue(TEXT("Then it brightens to full"),LDHudBeats::RefillHeat(.9f)>.75f&&FMath::IsNearlyEqual(LDHudBeats::RefillHeat(1.f),1.f));
    TestTrue(TEXT("The arc flashes white at once"),FMath::IsNearlyEqual(LDHudBeats::ArcFlashWhite(0.),1.f));
    TestTrue(TEXT("Its flash is over after its span"),LDHudBeats::ArcFlashWhite(LDHudBeats::ArcFlashSeconds)==0.f&&LDHudBeats::ArcFlashWhite(-.1)==0.f);
    TestTrue(TEXT("The all-back sweep follows the last return"),LDHudBeats::FullSheenDelay>0.&&LDHudBeats::FullSheenSeconds>.3);
    return true;
}

// 12: an own assist is only a new public notice naming the own contender among its assisters; the first sample of a match
// primes; the pay is only the real growth seen with it (within the wait, a level's own points left out), before it nothing;
// a bounty assist needs a trending victim and more points than a plain assist really paid.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsAssistTest,"Lockdown.Rules.HudBeats.Assist",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsAssistTest::RunTest(const FString& Parameters)
{
    const FGuid Self(1,0,0,0),Other(2,0,0,0),Victim(3,0,0,0),Leader(4,0,0,0);
    LDHudBeats::FAssistWatch Watch;
    TArray<FLDKillNotice> Feed{MoreBeatsNotice(1,Victim,{Self})};
    TestTrue(TEXT("The first sample of a match only primes"),Watch.Observe(7,Feed,Self,{},1.).IsEmpty()&&Watch.Pays.IsEmpty());
    TestTrue(TEXT("The first growth sample only primes"),Watch.ObserveGrowth(7,100,5,0,false,1.)==nullptr&&Watch.SampleXP==0);
    Feed.Add(MoreBeatsNotice(2,Victim,{Other}));
    TestTrue(TEXT("Another's assist is not the own"),Watch.Observe(7,Feed,Self,{},2.).IsEmpty());
    Feed.Add(MoreBeatsNotice(3,Victim,{Other,Self}));
    const TArray<uint64> New=Watch.Observe(7,Feed,Self,{},3.);
    TestTrue(TEXT("A new notice with the own contender among its assisters is an own assist"),New.Num()==1&&New[0]==3);
    TestTrue(TEXT("A notice is told once"),Watch.Observe(7,Feed,Self,{},3.1).IsEmpty());
    const LDHudBeats::FAssistWatch::FPay* Waiting=Watch.Find(3);
    TestTrue(TEXT("Until its growth is seen the pay is not known"),Waiting&&!Waiting->IsPaid()&&Waiting->XP==0&&Waiting->Points==0);
    const LDHudBeats::FAssistWatch::FPay* Paid=Watch.ObserveGrowth(7,154,6,0,false,3.2);
    TestTrue(TEXT("The real rise is its pay"),Paid&&Paid->Serial==3&&Paid->XP==54&&Paid->Points==1&&!Paid->bEarly&&Watch.SampleXP==54&&Watch.SamplePoints==1);
    // Later assists may move the pays: keep this one by value.
    const LDHudBeats::FAssistWatch::FPay PlainPay=Paid?*Paid:LDHudBeats::FAssistWatch::FPay();
    TestTrue(TEXT("A later rise is not the assist's"),Watch.ObserveGrowth(7,200,6,0,false,3.5)==nullptr&&Watch.SampleXP==0&&Watch.Find(3)->XP==54);

    Feed.Add(MoreBeatsNotice(4,Victim,{Self}));
    Watch.Observe(7,Feed,Self,{},10.);
    TestTrue(TEXT("A rise after the wait is not its pay"),Watch.ObserveGrowth(7,260,6,0,false,10.+LDHudBeats::AssistPayWaitSeconds+.1)==nullptr&&!Watch.Find(4)->IsPaid());
    Feed.Add(MoreBeatsNotice(5,Victim,{Self}));
    Watch.Observe(7,Feed,Self,{},20.);
    const LDHudBeats::FAssistWatch::FPay* Levelled=Watch.ObserveGrowth(7,560,9,2,true,20.1);
    TestTrue(TEXT("A level's own points are not the assist's"),Levelled&&Levelled->XP==300&&Levelled->Points==1&&Levelled->bLevelUp);
    TestTrue(TEXT("A growth before its notice is loose"),Watch.ObserveGrowth(7,600,10,0,false,30.)==nullptr);
    Feed.Add(MoreBeatsNotice(6,Victim,{Self}));
    Watch.Observe(7,Feed,Self,{},30.3);
    const LDHudBeats::FAssistWatch::FPay* Early=Watch.Find(6);
    TestTrue(TEXT("Just before its notice it is taken, its flights already played"),Early&&Early->IsPaid()&&Early->bEarly&&Early->XP==40&&Early->Points==1);

    const FGuid Trending[]={Leader};
    Feed.Add(MoreBeatsNotice(7,Leader,{Self}));
    Watch.Observe(7,Feed,Self,Trending,40.);
    const LDHudBeats::FAssistWatch::FPay* Bounty=Watch.ObserveGrowth(7,800,13,0,false,40.1);
    TestTrue(TEXT("A trending victim's bounty share is a bounty assist"),Bounty&&Bounty->bTrending&&Bounty->Points==3&&LDHudBeats::IsBountyAssist(*Bounty,1));
    TestEqual(TEXT("One orange mote per point"),LDHudBeats::AssistPointMotes(Bounty->Points),3);
    TestFalse(TEXT("A plain assist's points are no bounty"),LDHudBeats::IsBountyAssist(PlainPay,1));
    Feed.Add(MoreBeatsNotice(8,Leader,{Self}));
    Watch.Observe(7,Feed,Self,{},50.);
    TestTrue(TEXT("The victim trending just before still counts"),Watch.Find(8)&&Watch.Find(8)->bTrending);
    const LDHudBeats::FAssistWatch::FPay* Plain=Watch.ObserveGrowth(7,850,14,0,false,50.1);
    TestFalse(TEXT("A trending victim alone is no bounty"),Plain&&LDHudBeats::IsBountyAssist(*Plain,1));
    TestTrue(TEXT("The motes stop at three"),LDHudBeats::AssistPointMotes(5)==3&&LDHudBeats::AssistPointMotes(1)==1&&LDHudBeats::AssistPointMotes(0)==0);

    Watch.Drop(8);
    TestTrue(TEXT("A dropped assist is gone"),Watch.Find(8)==nullptr);
    TestTrue(TEXT("Without the own contender nothing is an assist"),Watch.Observe(7,Feed,FGuid(),{},60.).IsEmpty());
    Feed.Add(MoreBeatsNotice(9,Victim,{Self}));
    TestTrue(TEXT("A new match primes again"),Watch.Observe(8,Feed,Self,{},70.).IsEmpty()&&Watch.Pays.IsEmpty());
    return true;
}

// 12 timings: the plate is one size under the K.O. (46 vs 60 high, 1.3 s); the figures roll from 0 to the real value from when
// it is known; the motes leave in order, never before the pay is known; the moment outlasts its last landing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsAssistTimingTest,"Lockdown.Rules.HudBeats.AssistTiming",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsAssistTimingTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("One size under the K.O."),LDHudBeats::AssistPlateH<60.f&&FMath::IsNearlyEqual(LDHudBeats::AssistPlateW,172.f,1.f));
    TestTrue(TEXT("It lasts 1.3 s"),FMath::IsNearlyEqual(LDHudBeats::AssistSeconds,1.3,.001));
    TestEqual(TEXT("Nothing is rolled before the roll"),LDHudBeats::AssistRolled(54,LDHudBeats::AssistRollAt-.01,-1.,false),int64(0));
    TestEqual(TEXT("The roll lands on the real value"),LDHudBeats::AssistRolled(54,LDHudBeats::AssistRollAt+LDHudBeats::AssistRollSeconds+.01,-1.,false),int64(54));
    const int64 Midway=LDHudBeats::AssistRolled(54,LDHudBeats::AssistRollAt+LDHudBeats::AssistRollSeconds*.3,-1.,false);
    TestTrue(TEXT("Midway it is between"),Midway>0&&Midway<54);
    TestTrue(TEXT("A point figure shows at least one once it moves"),LDHudBeats::AssistRolled(3,LDHudBeats::AssistRollAt+.001,-1.,true)>=1);
    TestEqual(TEXT("A pay known late rolls from then"),LDHudBeats::AssistRolled(54,.5,.6,false),int64(0));
    TestEqual(TEXT("And lands its own roll later"),LDHudBeats::AssistRolled(54,.6+LDHudBeats::AssistRollSeconds+.01,.6,false),int64(54));
    TestTrue(TEXT("The lilac motes leave on time"),FMath::IsNearlyEqual(LDHudBeats::AssistXPMoteLeave(0,-1.),LDHudBeats::AssistXPMoteAt,.001));
    TestTrue(TEXT("No mote before the pay is known"),LDHudBeats::AssistXPMoteLeave(0,.9)>=.9&&LDHudBeats::AssistPointMoteLeave(0,.9)>=.9);
    bool bOrdered=true;
    for(int32 Index=1;Index<LDHudBeats::AssistXPMotes;++Index){bOrdered&=LDHudBeats::AssistXPMoteLeave(Index,-1.)>LDHudBeats::AssistXPMoteLeave(Index-1,-1.);}
    for(int32 Index=1;Index<LDHudBeats::AssistPointMotesMost;++Index){bOrdered&=LDHudBeats::AssistPointMoteLeave(Index,-1.)>LDHudBeats::AssistPointMoteLeave(Index-1,-1.);}
    TestTrue(TEXT("Motes leave in order"),bOrdered);
    TestTrue(TEXT("The moment outlasts its last landing"),LDHudBeats::AssistTailSeconds(-1.)>LDHudBeats::AssistXPMoteLeave(LDHudBeats::AssistXPMotes-1,-1.)+LDHudBeats::AssistXPMoteFly
        &&LDHudBeats::AssistTailSeconds(.9)>LDHudBeats::AssistPointMoteLeave(LDHudBeats::AssistPointMotesMost-1,.9)+LDHudBeats::AssistPointMoteFly);
    TestTrue(TEXT("The exit cut fits in the plate's time"),LDHudBeats::AssistExitSeconds<LDHudBeats::AssistSeconds-LDHudBeats::AssistOpenSeconds);
    return true;
}
#endif
