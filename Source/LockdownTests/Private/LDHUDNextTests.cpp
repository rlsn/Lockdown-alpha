#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Audio/LDAudioCatalog.h"
#include "Combat/LDCombatCues.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDPacingTypes.h"
#include "UI/LDBlueprintPanel.h"
#include "UI/LDBuildPin.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDFxPaint.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDNext.h"
#include "UI/LDResultReport.h"
#include "UI/LDTerms.h"
#include "Vision/LDViewTypes.h"
#include "World/LDFieldPacing.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextKillTest,"Lockdown.Rules.HUDNext.Kills",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextKillTest::RunTest(const FString& Parameters)
{
    LDHudNext::FKillStreak Streak;
    TestEqual(TEXT("The first kill is one"),Streak.Kill(1,1,100.),1);
    TestEqual(TEXT("A second inside the window counts up"),Streak.Kill(1,1,100.+LDHudNext::FKillStreak::WindowSeconds),2);
    TestEqual(TEXT("and a third"),Streak.Kill(1,1,113.),3);
    TestEqual(TEXT("Past the window it starts over"),Streak.Kill(1,1,113.+LDHudNext::FKillStreak::WindowSeconds+.1),1);
    TestEqual(TEXT("A new life starts over"),Streak.Kill(1,2,125.5),1);
    TestEqual(TEXT("So does a new match"),Streak.Kill(2,2,126.),1);

    TestEqual(TEXT("A single kill sounds at its own pitch"),LDHudNext::StreakPitch(1),1.f);
    TestTrue(TEXT("Each kill in a row sounds higher"),LDHudNext::StreakPitch(2)>LDHudNext::StreakPitch(1)&&LDHudNext::StreakPitch(3)>LDHudNext::StreakPitch(2));
    TestEqual(TEXT("at most an octave up"),LDHudNext::StreakPitch(20),2.f);

    FLDDemoContentParameters P;
    P.ShowdownKillHealMaxHPBp=0;P.ShowdownKillMomentumP2=0;P.ShowdownKillPoints=0;
    TestTrue(TEXT("A kill that pays nothing says nothing"),LDHudNext::FinalKillPay(P,true).IsEmpty());
    P.ShowdownKillHealMaxHPBp=3500;P.ShowdownKillMomentumP2=10000;P.ShowdownKillPoints=2;
    const LDHudNext::FKillPay Pay=LDHudNext::FinalKillPay(P,true);
    TestTrue(TEXT("The pay reads the content's own figures"),Pay.Heal==TEXT("35%")&&Pay.Momentum==TEXT("+100")&&Pay.Points==TEXT("+2")&&Pay.XP.IsEmpty());
    const LDHudNext::FKillPay Growing=LDHudNext::FinalKillPay(P,false);
    TestTrue(TEXT("Below the top level the kill pays XP, not attribute points"),Growing.Points.IsEmpty()&&!Growing.XP.IsEmpty()&&Growing.Heal==TEXT("35%"));
    P.ShowdownKillHealMaxHPBp=1250;
    TestEqual(TEXT("A half percent keeps its decimal"),LDHudNext::FinalKillPay(P,true).Heal,FString(TEXT("12.5%")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextControlTest,"Lockdown.Rules.HUDNext.Control",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextControlTest::RunTest(const FString& Parameters)
{
    const auto Held=[](ELDDemoStatusId Id,int64 ExpiresAtMs){FLDCombatStatusView View;View.StatusId=uint8(Id);View.ExpiresAtMs=ExpiresAtMs;return View;};
    const TArray<FLDCombatStatusView> Many{Held(ELDDemoStatusId::Root,9000),Held(ELDDemoStatusId::Stun,2000),Held(ELDDemoStatusId::Silence,9500)};
    TestEqual(TEXT("The hardest control wins over longer softer ones"),LDHudNext::StrongestControl(Many,1000).StatusId,uint8(ELDDemoStatusId::Stun));
    TestEqual(TEXT("Once it ran out, the longest of equals"),LDHudNext::StrongestControl(Many,2000).StatusId,uint8(ELDDemoStatusId::Silence));
    const TArray<FLDCombatStatusView> Soft{Held(ELDDemoStatusId::Shield,9000)};
    TestFalse(TEXT("Anything else is no control"),LDHudNext::StrongestControl(Soft,1000).IsSet());

    LDHudNext::FControlWatch Watch;
    LDHudNext::FControl Stun;Stun.StatusId=uint8(ELDDemoStatusId::Stun);Stun.ExpiresAtMs=3000;
    Watch.Observe(1,1,Stun,1000,10.);
    TestTrue(TEXT("It lands with a full ring"),Watch.LandedAt==10.&&FMath::IsNearlyEqual(Watch.Left(1000),1.f)&&FMath::IsNearlyEqual(Watch.Left(2000),.5f));
    Watch.Observe(1,1,Stun,2000,11.);
    TestTrue(TEXT("The same control does not land again"),Watch.LandedAt==10.&&Watch.SpanMs==2000);
    Watch.Observe(1,1,LDHudNext::FControl(),3000,12.);
    TestTrue(TEXT("Its end is told once, with what it was"),!Watch.Now.IsSet()&&Watch.EndedAt==12.&&Watch.EndedId==uint8(ELDDemoStatusId::Stun));
    Watch.Observe(1,1,LDHudNext::FControl(),3100,13.);
    TestTrue(TEXT("and not again"),Watch.EndedAt==12.);
    Watch.Observe(1,1,Stun,1000,14.);
    Watch.Observe(1,2,LDHudNext::FControl(),3100,15.);
    TestTrue(TEXT("A new life shatters nothing"),Watch.EndedAt<0.);

    const FVector2D Size(1920.,1080.);
    const FVector2D Centre=LDHudNext::ControlCentre(Size,795.f);
    TestTrue(TEXT("The mark and its words end above the notices"),Centre.X==960.&&Centre.Y+LDHudNext::ControlDown<=795.01&&Centre.Y>Size.Y*.5);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextPlacesTest,"Lockdown.Rules.HUDNext.Places",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextPlacesTest::RunTest(const FString& Parameters)
{
    using LDHudNext::EEdge;
    const FVector2D Size(1920.,1080.);
    TestTrue(TEXT("A caster's side is the edge his direction leaves over"),LDHudNext::EdgeOf(FVector2D(-2000.,100.),Size)==EEdge::Left
        &&LDHudNext::EdgeOf(FVector2D(2000.,-100.),Size)==EEdge::Right&&LDHudNext::EdgeOf(FVector2D(900.,-900.),Size)==EEdge::Top
        &&LDHudNext::EdgeOf(FVector2D(100.,900.),Size)==EEdge::Bottom&&LDHudNext::EdgeOf(FVector2D::ZeroVector,Size)==EEdge::None);

    TArray<LDHudNext::FFieldSite> Sites;
    TestEqual(TEXT("No site, no goal"),LDHudNext::PickFieldSite(Sites,FVector::ZeroVector,NAME_None),int32(INDEX_NONE));
    Sites.AddDefaulted(2);
    Sites[0].Key=TEXT("a");Sites[0].AtCm=FVector(1000.,0.,0.);
    Sites[1].Key=TEXT("b");Sites[1].AtCm=FVector(-900.,0.,500.);
    TestEqual(TEXT("The nearest on the ground"),LDHudNext::PickFieldSite(Sites,FVector::ZeroVector,NAME_None),1);
    TestEqual(TEXT("The one shown stays while the other is hardly nearer"),LDHudNext::PickFieldSite(Sites,FVector::ZeroVector,TEXT("a")),0);
    TestEqual(TEXT("and yields once it clearly is"),LDHudNext::PickFieldSite(Sites,FVector(-200.,0.,0.),TEXT("a")),1);
    TestEqual(TEXT("A goal that closed is forgotten"),LDHudNext::PickFieldSite(Sites,FVector(900.,0.,0.),TEXT("gone")),0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextDeliveryJumpTest,"Lockdown.Rules.HUDNext.DeliveryJump",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextDeliveryJumpTest::RunTest(const FString& Parameters)
{
    LDHudNext::FDeliveryJump Jump;
    TestFalse(TEXT("The first read is no jump"),Jump.Observe(.5f,4000,800,10000,1.));
    TestFalse(TEXT("Time passing is no jump"),Jump.Observe(.525f,4000,800,10100,1.1));
    TestTrue(TEXT("A kill's advance is"),Jump.Observe(.75f,4000,800,10200,1.2));
    TestTrue(TEXT("It marks the stretch it skipped"),Jump.At==1.2&&FMath::IsNearlyEqual(Jump.To,.75f)&&FMath::IsNearlyEqual(Jump.From,.55f,.001f));
    TestFalse(TEXT("Without a delivery there is none"),Jump.Observe(-1.f,4000,800,10300,1.3));
    TestFalse(TEXT("Taking a kept read up again is none"),Jump.Observe(.75f,4000,800,10400,1.4));
    TestFalse(TEXT("No advance in the content, no jump"),Jump.Observe(1.f,4000,0,10500,1.5));
    TestEqual(TEXT("The words carry the content's seconds"),LDTerms::DeliveryAdvance(800),FString(TEXT("+0.8 秒")));
    TestEqual(TEXT("whole ones without a decimal"),LDTerms::DeliveryAdvance(2000),FString(TEXT("+2 秒")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextDashCancelTest,"Lockdown.Rules.HUDNext.DashCancel",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextDashCancelTest::RunTest(const FString& Parameters)
{
    FLDCombatOwnerView View;
    View.Generation=1;View.Life=1;View.Revision=1;View.AsOfMs=1000;View.bHasBody=true;
    View.Entries.SetNum(2);
    View.Entries[0].Entry=ELDCombatEntry::W;View.Entries[1].Entry=ELDCombatEntry::Dash;
    LDHudNext::FDashCancelWatch Watch;
    TestFalse(TEXT("At rest nothing is cancelled"),Watch.Observe(View,1.));
    const auto Wind=[&View]()
    {
        ++View.Revision;View.ActionEntry=ELDCombatEntry::W;View.ActionPhase=ELDCombatPhase::Accepted;++View.ActionToken;View.ActionReleaseAtMs=View.AsOfMs+600;
    };
    const auto Rest=[&View]()
    {
        ++View.Revision;View.ActionEntry=ELDCombatEntry::None;View.ActionPhase=ELDCombatPhase::Finished;View.ActionToken=0;View.ActionReleaseAtMs=0;
    };
    Wind();
    TestFalse(TEXT("A windup starts"),Watch.Observe(View,1.1));
    TestTrue(TEXT("and fills to its release"),FMath::IsNearlyEqual(Watch.Windup(1300),.5f)&&Watch.Windup(1600)<0.f);
    // The dash: the windup gone before its release, the dash cooling, the skill on its short recast.
    View.AsOfMs=1300;Rest();View.Entries[1].ReadyAtMs=9000;View.Entries[0].ReadyAtMs=2800;
    TestTrue(TEXT("The dash cancelled it"),Watch.Observe(View,1.4));
    TestTrue(TEXT("It keeps the skill, its recast and where the bar broke"),Watch.At==1.4&&Watch.Entry==ELDCombatEntry::W&&Watch.ReadyAtMs==2800
        &&Watch.RecastMs==1500&&FMath::IsNearlyEqual(Watch.Share,.5f)&&Watch.Windup(1350)<0.f);
    TestFalse(TEXT("The same view again tells nothing"),Watch.Observe(View,1.5));

    View.AsOfMs=10000;Wind();Watch.Observe(View,2.);
    View.AsOfMs=10700;Rest();View.Entries[0].ReadyAtMs=18000;
    TestFalse(TEXT("A release is no cancel"),Watch.Observe(View,2.7));
    View.AsOfMs=20000;Wind();Watch.Observe(View,3.);
    View.AsOfMs=20200;Rest();
    TestFalse(TEXT("An interruption without the dash is none"),Watch.Observe(View,3.2));
    View.AsOfMs=30000;Wind();Watch.Observe(View,4.);
    View.AsOfMs=30200;Rest();View.Life=2;View.Entries[1].ReadyAtMs=40000;
    TestTrue(TEXT("A death is none either, and forgets the last one"),!Watch.Observe(View,4.2)&&Watch.At<0.);
    // A 127 ms self Q first seen 40 ms into its windup still reads, filled from its own start on the authority clock.
    View.AsOfMs=50040;++View.Revision;View.ActionEntry=ELDCombatEntry::W;View.ActionPhase=ELDCombatPhase::Accepted;++View.ActionToken;
    View.ActionReleaseAtMs=50127;
    View.Cues.bActing=true;View.Cues.bActingBasic=false;View.Cues.ActingStartedAtMs=50000;View.Cues.ActingReleaseAtMs=50127;
    Watch.Observe(View,5.);
    TestTrue(TEXT("A short windup reads from its authority start"),FMath::IsNearlyEqual(Watch.Windup(50040),40.f/127.f,.001f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextSealedSpawnTest,"Lockdown.Rules.HUDNext.SealedSpawn",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextSealedSpawnTest::RunTest(const FString& Parameters)
{
    FLDSpawnChoice Choice;
    Choice.Candidates={TEXT("a"),TEXT("b"),TEXT("c")};
    Choice.Chosen=1;
    TestTrue(TEXT("Sealing another place keeps the pick"),Choice.Seal(1)&&Choice.Chosen==1&&Choice.Resolved()==FName(TEXT("b")));
    TestFalse(TEXT("The same seal changes nothing"),Choice.Seal(1));
    TestTrue(TEXT("A sealed pick moves to the first open place"),Choice.Seal(3)&&Choice.Chosen==2&&Choice.Resolved()==FName(TEXT("c")));
    TestTrue(TEXT("Every place stays listed under its number"),Choice.Candidates.Num()==3&&Choice.IsSealed(0)&&Choice.IsSealed(1)&&Choice.IsOpen(2)&&!Choice.IsOpen(3));
    Choice.Chosen=INDEX_NONE;
    TestEqual(TEXT("Without a pick he stands up at the first open place"),Choice.Resolved(),FName(TEXT("c")));

    FLDOwnerState Own;
    Own.Match=4;Own.Life=2;Own.LifePhase=ELDLifePhase::Dead;Own.RespawnAtMs=9000;
    Own.Pacing.SpawnLife=2;Own.Pacing.SpawnCandidates=Choice.Candidates;
    Own.Pacing.SpawnCandidateCm.SetNumZeroed(3);
    Own.Pacing.SpawnChoiceEndsAtMs=5000;Own.Pacing.SpawnSealedMask=1;
    const LDHUD::FSpawnChoiceView Open=LDHUD::SpawnChoice(Own,true,1000);
    TestTrue(TEXT("The death panel lists all three and names the sealed one"),Open.bVisible&&Open.Count==3&&Open.IsSealed(0)&&!Open.IsSealed(1));
    const LDHUD::FSpawnChoiceView Settled=LDHUD::SpawnChoice(Own,true,6000);
    TestTrue(TEXT("Unpicked, it settles on the first open place"),Settled.bLocked&&Settled.bDefaulted&&Settled.Locked==1);
    TestEqual(TEXT("A refused sealed place says why"),LDHUD::SpawnChoiceText(ELDSpawnChoiceResult::Sealed),FString(LDTerms::SpawnSealed));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextLiveKillTest,"Lockdown.Rules.HUDNext.LiveKills",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextLiveKillTest::RunTest(const FString& Parameters)
{
    LDHUD::FEventLine Kill;
    Kill.bKill=true;Kill.KillerSeat=2;Kill.VictimSeat=5;
    TestTrue(TEXT("Another contender's kill shows without Tab"),LDHUD::IsKillRow(Kill)&&LDHUD::ShowsInLiveFeed(Kill));
    Kill.KillerSeat=INDEX_NONE;
    TestFalse(TEXT("A death no contender dealt stays on the board"),LDHUD::IsKillRow(Kill)||LDHUD::ShowsInLiveFeed(Kill));
    TestTrue(TEXT("The row is shorter than any line"),LDHUD::LiveKillSeconds<LDHUD::FEventFeed::LineSeconds);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextHeartTest,"Lockdown.Rules.HUDNext.Heart",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextHeartTest::RunTest(const FString& Parameters)
{
    const int64 Beat=LDHudNext::HeartBeat(11.5+.01);
    TestTrue(TEXT("A beat is told once over its period"),LDHudNext::HeartBeat(12.6)==Beat&&LDHudNext::HeartBeat(12.66)==Beat+1);
    TestTrue(TEXT("and starts as the screen's edges are brightest"),LDFx::Heartbeat(11.5+.01)>.9f&&LDFx::Heartbeat(12.6)<.2f);
    TestTrue(TEXT("The heart and the own kill are one-shots on the effects bus"),!LDAudio::CueLoops(ELDAudioCue::LowHealthHeart)&&!LDAudio::CueLoops(ELDAudioCue::SelfKill)
        &&ULDAudioCatalog::BusOf(ELDAudioCue::LowHealthHeart)==ELDAudioBus::Sfx&&ULDAudioCatalog::BusOf(ELDAudioCue::SelfKill)==ELDAudioBus::Sfx);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextHitmarkTest,"Lockdown.Rules.HUDNext.Hitmark",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextHitmarkTest::RunTest(const FString& Parameters)
{
    using namespace LDHudNext;
    const FHitmark Hit=HitmarkOf(0),Shield=HitmarkOf(LDObservation::ShieldBroken|LDObservation::ShieldAbsorbed),Crit=HitmarkOf(LDObservation::Critical|LDObservation::ShieldBroken),
        Kill=HitmarkOf(LDCombatCues::DealtLethal|LDObservation::Critical);
    TestTrue(TEXT("A plain receipt marks a hit for 90 ms"),Hit.Kind==EHitmark::Hit&&FMath::IsNearlyEqual(Hit.Seconds,.09));
    TestTrue(TEXT("A broken shield marks cyan for 130 ms"),Shield.Kind==EHitmark::Shield&&FMath::IsNearlyEqual(Shield.Seconds,.13));
    TestTrue(TEXT("A critical outranks the shield: two gold layers for 150 ms"),Crit.Kind==EHitmark::Critical&&Crit.Layers==2&&FMath::IsNearlyEqual(Crit.Seconds,.15));
    TestTrue(TEXT("A kill outranks everything for 220 ms"),Kill.Kind==EHitmark::Kill&&FMath::IsNearlyEqual(Kill.Seconds,.22));
    TestTrue(TEXT("Each mark is full at once and gone at its end"),HitmarkAlpha(Hit,0.)==1.f&&HitmarkAlpha(Hit,.09)==0.f&&HitmarkAlpha(Kill,.2)>0.f&&HitmarkAlpha(Kill,-.01)==0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextPointerArcsTest,"Lockdown.Rules.HUDNext.PointerArcs",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextPointerArcsTest::RunTest(const FString& Parameters)
{
    using namespace LDHudNext;
    TestTrue(TEXT("One dash charge and no blink window draw nothing"),PointerArcsOf(0,1,4000,0,0,1000).IsEmpty());
    const FPointerArcs Full=PointerArcsOf(500,2,4000,0,0,1000);
    TestTrue(TEXT("Two ready charges light both pieces"),Full.DashCharges==2&&Full.DashReady==2&&Full.DashRefill==0.f);
    const FPointerArcs Spent=PointerArcsOf(4000,2,4000,0,0,1000);
    TestTrue(TEXT("One spent charge leaves the spare ready and the other filling"),Spent.DashReady==1&&FMath::IsNearlyEqual(Spent.DashRefill,.25f));
    const FPointerArcs Blink=PointerArcsOf(0,1,0,2500,3000,1000);
    TestTrue(TEXT("A blink window arcs the share it has left"),FMath::IsNearlyEqual(Blink.BlinkLeft,.5f)&&Blink.DashCharges==0);
    TestTrue(TEXT("An ended window arcs nothing"),PointerArcsOf(0,1,0,900,3000,1000).BlinkLeft==0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextPerfectDodgeTest,"Lockdown.Rules.HUDNext.PerfectDodge",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextPerfectDodgeTest::RunTest(const FString& Parameters)
{
    using namespace LDHudNext;
    TestFalse(TEXT("A light move has no caliper"),CaliperOf(false,1.f,.5f).bShown);
    TestFalse(TEXT("Nor a windup shorter than 250 ms"),CaliperOf(true,.2f,.5f).bShown);
    const FCaliper Half=CaliperOf(true,.6f,.5f),End=CaliperOf(true,.6f,1.f);
    TestTrue(TEXT("The caliper closes with the windup and flashes at its end"),Half.bShown&&Half.Share==.5f&&Half.Flash==0.f&&End.Share==1.f&&End.Flash==1.f);

    const FGuid Key=FGuid::NewGuid();
    FPerfectDodgeWatch Watch;
    Watch.Tell(Key,10.,true,9.85);Watch.Dash(9.85);
    TestFalse(TEXT("Nothing settles before the release"),Watch.Settle(9.85));
    Watch.Tell(Key,10.,false,9.95);
    TestFalse(TEXT("Out of the shape, still before the release"),Watch.Settle(9.95));
    Watch.Tell(Key,10.,false,10.);
    TestTrue(TEXT("A dash inside 180 ms that leaves the shape dodges at the release"),Watch.Settle(10.)&&Watch.At==10.);

    FPerfectDodgeWatch Early;
    Early.Tell(Key,10.,true,9.7);Early.Dash(9.7);Early.Settle(9.7);
    Early.Tell(Key,10.,false,9.9);
    TestFalse(TEXT("A dash earlier than 180 ms is a plain escape"),Early.Settle(10.1));
    FPerfectDodgeWatch Caught;
    Caught.Tell(Key,10.,true,9.9);Caught.Dash(9.9);Caught.Settle(9.9);
    Caught.Tell(Key,10.,true,10.);
    TestFalse(TEXT("A dash that stays in the shape is no dodge"),Caught.Settle(10.));
    FPerfectDodgeWatch Outside;
    Outside.Tell(Key,10.,false,9.9);Outside.Dash(9.9);
    TestFalse(TEXT("A dash from outside the shape is no dodge"),Outside.Settle(10.));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextShowcaseTest,"Lockdown.Rules.HUDNext.Showcase",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextShowcaseTest::RunTest(const FString& Parameters)
{
    // S3: each recipe debuts once a match; a new match shows it anew.
    LDHudNext::FRecipeDebuts Debuts;
    TestTrue(TEXT("A recipe's first blow debuts it"),Debuts.Take(1,TEXT("recipe_ice"),TEXT("碎冰重击"),10.)&&Debuts.Name==TEXT("碎冰重击")&&Debuts.At==10.);
    TestFalse(TEXT("The same recipe never debuts twice a match"),Debuts.Take(1,TEXT("recipe_ice"),TEXT("碎冰重击"),12.));
    TestEqual(TEXT("and keeps its first plate"),Debuts.At,10.);
    TestTrue(TEXT("Another recipe debuts on its own"),Debuts.Take(1,TEXT("recipe_fire"),TEXT("火"),13.));
    TestFalse(TEXT("No recipe, no debut"),Debuts.Take(1,FString(),TEXT("x"),14.));
    TestTrue(TEXT("A new match debuts it anew"),Debuts.Take(2,TEXT("recipe_ice"),TEXT("碎冰重击"),20.));

    // S4: the chain badge from the fourth step, rising in pitch.
    LDHudNext::FChainBadge Badge;
    TestFalse(TEXT("Three steps show no badge"),Badge.Observe(LDHudNext::ChainBadgeMinSteps-1,true,1.));
    TestTrue(TEXT("Four steps show it"),Badge.Observe(4,false,2.)&&Badge.Steps==4&&!Badge.bRecord&&Badge.At==2.);
    TestTrue(TEXT("A longer record run stamps it"),Badge.Observe(7,true,3.)&&Badge.Steps==7&&Badge.bRecord);
    TestTrue(TEXT("Each step sounds higher"),LDHudNext::ChainPitch(7)>LDHudNext::ChainPitch(4)&&LDHudNext::ChainPitch(14)>LDHudNext::ChainPitch(7));
    TestTrue(TEXT("at most an octave up"),LDHudNext::ChainPitch(200)<=2.f+KINDA_SMALL_NUMBER);

    // A1: the last second of an own delivery read ticks four rising beats.
    TestEqual(TEXT("More than a second left: no beat"),LDHudNext::DeliverUrgeBeat(.5f,3000),-1);
    TestEqual(TEXT("The last second starts at beat 0"),LDHudNext::DeliverUrgeBeat(1.f-900.f/3000.f,3000),0);
    TestEqual(TEXT("and ends at beat 3"),LDHudNext::DeliverUrgeBeat(1.f-100.f/3000.f,3000),3);
    TestEqual(TEXT("A finished read has no beat"),LDHudNext::DeliverUrgeBeat(1.f,3000),-1);
    TestTrue(TEXT("Each beat is higher"),LDHudNext::DeliverUrgePitch(3)>LDHudNext::DeliverUrgePitch(0));

    // A2: the seal before the winner banner.
    FLDResultView Result;
    const FGuid Champ(0xA2,0,0,1);
    Result.Rows.AddDefaulted_GetRef().ContenderId=Champ;
    TestTrue(TEXT("No champion, no seal"),ULDResultReport::SealOf(Result).IsEmpty());
    Result.Winner=Champ;
    Result.Decider=ELDResultDecider::Delivery;
    TestEqual(TEXT("A deciding delivery seals 绝杀交章"),ULDResultReport::SealOf(Result),FString(LDTerms::SealDelivery));
    Result.Decider=ELDResultDecider::Score;
    TestEqual(TEXT("A timeout crown seals 终局落定"),ULDResultReport::SealOf(Result),FString(LDTerms::SealTimeout));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextRitualsTest,"Lockdown.Rules.HUDNext.Rituals",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextRitualsTest::RunTest(const FString& Parameters)
{
    // A4: a card's slot: its skill's Q/W/E, the dash, the body; the library flies nowhere.
    const TArray<TPair<FName,int32>> Actives{{FName(TEXT("craft_q")),0},{FName(TEXT("craft_w")),1}};
    TestEqual(TEXT("A skill card sits on its active's slot"),LDHudNext::InstallSlotOf(2,TEXT("craft_w"),Actives),1);
    TestEqual(TEXT("an unknown active on none"),LDHudNext::InstallSlotOf(2,TEXT("craft_e"),Actives),int32(INDEX_NONE));
    TestEqual(TEXT("A dash card on D"),LDHudNext::InstallSlotOf(3,NAME_None,Actives),3);
    TestEqual(TEXT("A body card on the body"),LDHudNext::InstallSlotOf(4,NAME_None,Actives),LDHudNext::BodyInstallSlot);
    TestEqual(TEXT("A library card on none"),LDHudNext::InstallSlotOf(0,NAME_None,Actives),int32(INDEX_NONE));

    LDHudNext::FInstallWatch Watch;
    TestTrue(TEXT("The first sample only remembers"),Watch.Observe(1,TArray<TPair<int32,int32>>{{10,0},{11,3}}).IsEmpty());
    const TArray<int32> Taken=Watch.Observe(1,TArray<TPair<int32,int32>>{{10,0},{11,3},{12,4}});
    TestTrue(TEXT("A newly installed card flies to its slot"),Taken.Num()==1&&Taken[0]==LDHudNext::BodyInstallSlot);
    const TArray<int32> Moved=Watch.Observe(1,TArray<TPair<int32,int32>>{{10,2},{11,3},{12,4}});
    TestTrue(TEXT("A card moved to another slot flies there"),Moved.Num()==1&&Moved[0]==2);
    TestTrue(TEXT("Nothing new, nothing flies"),Watch.Observe(1,TArray<TPair<int32,int32>>{{10,2},{11,3},{12,4}}).IsEmpty());
    TestTrue(TEXT("A new match only remembers"),Watch.Observe(2,TArray<TPair<int32,int32>>{{20,0}}).IsEmpty());

    // A6: one bit per stat whose tier rose.
    const TArray<uint8> Before{0,1,0,2,0},After{1,1,0,1,2};
    TestEqual(TEXT("Only risen tiers light"),int32(LDHudNext::RisenTiers(Before,After)),int32((1<<0)|(1<<4)));
    TestEqual(TEXT("No change, no light"),int32(LDHudNext::RisenTiers(Before,Before)),0);

    // B5: the pin's cards in five lanes, and the stamp's drop.
    FLDBuildPin Pin;
    Pin.Cards={FLDBuildPinCard{TEXT("a"),0},FLDBuildPinCard{TEXT("b"),3},FLDBuildPinCard{TEXT("c"),0},FLDBuildPinCard{TEXT("d"),4}};
    const TArray<TArray<FName>> Lanes=ULDBlueprintPanel::PinLanes(Pin);
    TestTrue(TEXT("Five lanes, each in the pin's order"),Lanes.Num()==5&&Lanes[0]==TArray<FName>{TEXT("a"),TEXT("c")}
        &&Lanes[1].IsEmpty()&&Lanes[3]==TArray<FName>{TEXT("b")}&&Lanes[4]==TArray<FName>{TEXT("d")});
    TestEqual(TEXT("The stamp starts large"),ULDBlueprintPanel::PinStampScale(0.),ULDBlueprintPanel::StampFrom);
    TestEqual(TEXT("lands at its size"),ULDBlueprintPanel::PinStampScale(ULDBlueprintPanel::StampLand+.1),1.f);
    TestEqual(TEXT("and is gone after its stay"),ULDBlueprintPanel::PinStampScale(ULDBlueprintPanel::StampStay),0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextPolishTest,"Lockdown.Rules.HUDNext.Polish",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextPolishTest::RunTest(const FString& Parameters)
{
    const auto Effect=[](ELDDemoEffectOp Op,int64 Cm,bool bReverse=false)
    {
        FLDDemoEffectDefinition Row;
        Row.Opcode=uint16(Op);
        Row.DistanceCm.Numerator=Cm;
        Row.DistanceCm.Denominator=1;
        Row.bReverse=bReverse;
        return Row;
    };
    // S0: a held self skill's move comes from its compiled cards: ahead, turned backward, or 后坐力's leap off what it strikes.
    const LDHudNext::FSelfMove Ahead=LDHudNext::SelfMoveOf({Effect(ELDDemoEffectOp::Damage,0),Effect(ELDDemoEffectOp::Dash,350)});
    TestTrue(TEXT("A forward dash card runs toward the pointer"),FMath::IsNearlyEqual(Ahead.Cm,350.)&&!Ahead.bBackward&&!Ahead.bOnHit);
    const LDHudNext::FSelfMove Vanish=LDHudNext::SelfMoveOf({Effect(ELDDemoEffectOp::Dash,300,true)});
    TestTrue(TEXT("A backward dash card runs away from it"),FMath::IsNearlyEqual(Vanish.Cm,300.)&&Vanish.bBackward&&!Vanish.bOnHit);
    const LDHudNext::FSelfMove Recoil=LDHudNext::SelfMoveOf({Effect(ELDDemoEffectOp::DashBack,250)});
    TestTrue(TEXT("后坐力 leaps back off the struck body"),FMath::IsNearlyEqual(Recoil.Cm,250.)&&Recoil.bBackward&&Recoil.bOnHit);
    const LDHudNext::FSelfMove Both=LDHudNext::SelfMoveOf({Effect(ELDDemoEffectOp::DashBack,250),Effect(ELDDemoEffectOp::Dash,350)});
    TestTrue(TEXT("The skill's own dash is what the press does"),FMath::IsNearlyEqual(Both.Cm,350.)&&!Both.bBackward);
    TestTrue(TEXT("A blank self skill does not move"),LDHudNext::SelfMoveOf({Effect(ELDDemoEffectOp::Damage,0)}).Cm==0.);
    // S4: the badge takes the last reaction's element.
    TestTrue(TEXT("Shatter, freeze and frostbite read chill"),LDHudNext::ChainStepElement(TEXT("reaction_shatter"))==ELDDemoElement::Chill
        &&LDHudNext::ChainStepElement(TEXT("reaction_frostbite"))==ELDDemoElement::Chill);
    TestTrue(TEXT("Overload and conduct read shock"),LDHudNext::ChainStepElement(TEXT("reaction_overload"))==ELDDemoElement::Electric
        &&LDHudNext::ChainStepElement(TEXT("reaction_conduct"))==ELDDemoElement::Electric);
    TestTrue(TEXT("Melt and methane read fire, fog water, ferment rot"),LDHudNext::ChainStepElement(TEXT("reaction_methane"))==ELDDemoElement::Fire
        &&LDHudNext::ChainStepElement(TEXT("reaction_fog"))==ELDDemoElement::Water&&LDHudNext::ChainStepElement(TEXT("reaction_corrode"))==ELDDemoElement::Rot);
    TestTrue(TEXT("A card or the kill has no element"),LDHudNext::ChainStepElement(TEXT("card_test"))==ELDDemoElement::None
        &&LDHudNext::ChainStepElement(TEXT("kill"))==ELDDemoElement::None);
    const TArray<FName> Key={TEXT("card_a"),TEXT("reaction_melt"),TEXT("reaction_shatter"),TEXT("kill")};
    TestTrue(TEXT("The last step with an element tints the badge"),LDHudNext::ChainEndElement(Key)==ELDDemoElement::Chill);
    TestTrue(TEXT("A chain of cards alone keeps the plain badge"),LDHudNext::ChainEndElement({FName(TEXT("card_a"))})==ELDDemoElement::None);
    TestTrue(TEXT("The codex swatch of a reaction is its element's, of the kill live red"),LDHudNext::ChainStepInk(TEXT("reaction_fog"))==LDBroadcast::Water
        &&LDHudNext::ChainStepInk(TEXT("kill"))==LDBroadcast::LiveRed);
    // A4: the orb leaves the picked card's seat in its colour.
    const FVector2D Centre(960.,540.);
    TestTrue(TEXT("Left, middle and right seats of three"),LDHudNext::SlotFlightOrigin(Centre,0,3,300.)==FVector2D(660.,540.)
        &&LDHudNext::SlotFlightOrigin(Centre,1,3,300.)==Centre&&LDHudNext::SlotFlightOrigin(Centre,2,3,300.)==FVector2D(1260.,540.));
    TestTrue(TEXT("Two cards sit either side of the middle; an unknown pick leaves the middle"),LDHudNext::SlotFlightOrigin(Centre,0,2,300.)==FVector2D(810.,540.)
        &&LDHudNext::SlotFlightOrigin(Centre,5,3,300.)==Centre);
    TestTrue(TEXT("An element card flies in its element's colour, a plain one in gold"),LDHudNext::PickInk(ELDDemoElement::Fire,NAME_None)==LDBroadcast::Fire
        &&LDHudNext::PickInk(ELDDemoElement::None,NAME_None)==LDBroadcast::Gold);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDNextOwnSkillInkTest,"Lockdown.Rules.HUDNext.OwnSkillInk",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHUDNextOwnSkillInkTest::RunTest(const FString&)
{
    // PO 2026-12-19 "基础技能需要consistency": the aim takes OwnSkillInk(its element), the tap and self imprints the same, the
    // windup's ground and the own cast bar OwnSkillInkOfPacked(the cast's elements), the own landing OwnSkillInkOfPacked(the
    // flight's elements). One skill reads one colour at every stage.
    const FLinearColor Plain=LDHudNext::OwnSkillInk(0);
    FLDObservedCastView Cast;
    TestTrue(TEXT("A skill without an element is one colour from its aim to its windup and its landing"),
        LDHudNext::OwnSkillInkOfPacked(Cast.Elements)==Plain&&LDHudNext::OwnSkillInkOfPacked(0)==Plain);
    TestTrue(TEXT("Without an element it is blue, never green"),Plain.B>=Plain.G&&Plain.B>Plain.R);
    // The packed byte's main element sits in bits 0..2, others above (LDObservation::MainElementOf).
    for(const uint8 Element:{uint8(1),uint8(3),uint8(5)})
    {
        const uint8 Packed=uint8(Element|(1<<(2+(Element==1?2:1))));
        TestTrue(FString::Printf(TEXT("Element %d: the aim and the cast read the same colour"),Element),
            LDHudNext::OwnSkillInkOfPacked(Packed)==LDHudNext::OwnSkillInk(Element)&&LDHudNext::OwnSkillInk(Element)!=Plain);
    }
    TestTrue(TEXT("Fire is warm, electric gold, rot green"),LDHudNext::OwnSkillInk(1).R>LDHudNext::OwnSkillInk(1).B
        &&LDHudNext::OwnSkillInk(3).R>LDHudNext::OwnSkillInk(3).B&&LDHudNext::OwnSkillInk(5).G>LDHudNext::OwnSkillInk(5).B
        &&LDHudNext::OwnSkillInk(5).G>LDHudNext::OwnSkillInk(5).R);
    TestTrue(TEXT("Plain, water and chill read apart"),LDHudNext::OwnSkillInk(2)!=Plain&&LDHudNext::OwnSkillInk(4)!=Plain
        &&LDHudNext::OwnSkillInk(2)!=LDHudNext::OwnSkillInk(4));
    return true;
}
#endif
