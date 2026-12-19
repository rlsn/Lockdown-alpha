#include "Misc/AutomationTest.h"
#include "Character/LDCameraMotion.h"
#include "UI/LDHudBeats.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDMotionTokens.h"
#include "UI/LDUIRoot.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    // Each point is a seat (X) and its score (Y).
    TArray<LDHudBeats::FSeatScore> BeatsSeats(std::initializer_list<FIntPoint> Pairs)
    {
        TArray<LDHudBeats::FSeatScore> Out;
        for(const FIntPoint& Pair:Pairs){LDHudBeats::FSeatScore Seat;Seat.Seat=Pair.X;Seat.Score=Pair.Y;Out.Add(Seat);}
        return LDHudBeats::RankSeats(Out);
    }
}

// The score bar orders seats by delivered emblems (ties keep seat order), crowns only a seat alone at the top, and only a
// confirmed change after the first sample rolls a figure, swaps two plates or moves the gold.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsScoreRaceTest,"Lockdown.Rules.HudBeats.ScoreRace",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsScoreRaceTest::RunTest(const FString& Parameters)
{
    const TArray<LDHudBeats::FSeatScore> Start=BeatsSeats({{0,1},{1,2},{2,1}});
    TestTrue(TEXT("Most emblems first, ties in seat order"),Start[0].Seat==1&&Start[1].Seat==0&&Start[2].Seat==2);
    TestEqual(TEXT("A seat alone at the top leads"),LDHudBeats::LeaderOf(Start),1);
    TestEqual(TEXT("A tie at the top has no leader"),LDHudBeats::LeaderOf(BeatsSeats({{0,2},{1,2}})),int32(INDEX_NONE));
    TestEqual(TEXT("Nobody leads before a delivery"),LDHudBeats::LeaderOf(BeatsSeats({{0,0},{1,0}})),int32(INDEX_NONE));

    LDHudBeats::FScoreRace Race;
    Race.Observe(3,Start,10.);
    TestTrue(TEXT("The first sample only primes"),Race.Rows[1].ScoreAt<0.&&Race.Rows[0].MovedAt<0.&&Race.Leader==1&&Race.LeaderAt<0.);
    Race.Observe(3,BeatsSeats({{0,1},{1,2},{2,2}}),11.);
    TestTrue(TEXT("A score change rolls from the old figure"),Race.Rows[2].ScoreAt==11.&&Race.Rows[2].Was==TEXT("1"));
    TestEqual(TEXT("A new tie at the top cuts the old gold"),Race.Leader,int32(INDEX_NONE));
    TestEqual(TEXT("The old leader is kept for its cut"),Race.OldLeader,1);
    Race.Observe(3,BeatsSeats({{0,1},{1,2},{2,3}}),12.);
    TestTrue(TEXT("The riser swaps up and takes the gold"),Race.Rows[2].bRose&&Race.Rows[2].MovedAt==12.&&Race.Leader==2&&Race.LeaderAt==12.);
    TestTrue(TEXT("The passed seat sinks below the riser"),!Race.Rows[1].bRose&&Race.Rows[1].Place==1);
    TestEqual(TEXT("Nothing moves before the swap's delay"),Race.PlaceOf(2,12.+LDHudBeats::SwapDelay*.5),1.f);
    TestTrue(TEXT("Halfway the riser is lifted over the other"),Race.LiftOf(2,12.+LDHudBeats::SwapDelay+LDHudBeats::SwapSeconds*.5)<-LDHudBeats::SwapLift*.9f);
    TestTrue(TEXT("Halfway the passed seat dims"),Race.DimOf(1,12.+LDHudBeats::SwapDelay+LDHudBeats::SwapSeconds*.5)<.6f);
    const double Done=12.+LDHudBeats::SwapDelay+LDHudBeats::SwapSeconds+.3;
    TestTrue(TEXT("After the swap both rest at their places"),Race.PlaceOf(2,Done)==0.f&&Race.PlaceOf(1,Done)==1.f&&Race.LiftOf(2,Done)==0.f&&Race.DimOf(1,Done)==1.f);
    Race.Observe(4,BeatsSeats({{0,0},{1,0}}),20.);
    TestTrue(TEXT("A new match primes again"),Race.Rows.Num()==2&&Race.Rows[0].ScoreAt<0.&&Race.LeaderAt<0.);
    return true;
}

// The emblem's handoff plays only for a change of carrier under the same emblem: a steal, a pickup or a drop; a new emblem,
// a delivery and the first sample play nothing, and only the own contender losing it is an own loss. A drop plays at once;
// the server's steal (a drop, then a pickup within StealMergeSeconds) cuts that drop over into one steal from the dropper.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsEmblemTest,"Lockdown.Rules.HudBeats.Emblem",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsEmblemTest::RunTest(const FString& Parameters)
{
    using LDHudBeats::EEmblemChange;
    const FGuid Self(1,0,0,0),Other(2,0,0,0),Third(3,0,0,0),None;
    LDHudBeats::FEmblemWatch Watch;
    TestTrue(TEXT("The first sample plays nothing"),Watch.Observe(5,7,Self,Self,1.)==EEmblemChange::None&&Watch.At<0.);
    TestTrue(TEXT("Losing it to another directly is a steal and an own loss"),Watch.Observe(5,7,Other,Self,2.)==EEmblemChange::Steal&&Watch.bOwnLoss&&Watch.From==Self&&Watch.To==Other&&!Watch.bFromDrop);
    TestTrue(TEXT("A drop starts at once"),Watch.Observe(5,7,None,Self,3.)==EEmblemChange::Drop&&Watch.At==3.&&Watch.From==Other&&Watch.IsPending(3.));
    TestTrue(TEXT("Picked up within the merge it becomes one steal from the dropper"),Watch.Observe(5,7,Third,Self,3.+LDHudBeats::StealMergeSeconds*.6)==EEmblemChange::Steal
        &&Watch.From==Other&&Watch.To==Third&&Watch.bFromDrop&&!Watch.bOwnLoss&&!Watch.IsPending(3.2));
    TestTrue(TEXT("A drop alone stays a drop"),Watch.Observe(5,7,None,Self,4.)==EEmblemChange::Drop&&Watch.From==Third
        &&Watch.Observe(5,7,None,Self,4.+LDHudBeats::StealMergeSeconds+.01)==EEmblemChange::None&&Watch.Change==EEmblemChange::Drop&&!Watch.IsPending(4.31));
    TestTrue(TEXT("Picking it up after the merge is a pickup"),Watch.Observe(5,7,Self,Self,6.)==EEmblemChange::Pickup&&!Watch.bFromDrop);
    TestTrue(TEXT("An own drop is an own loss"),Watch.Observe(5,7,None,Self,7.)==EEmblemChange::Drop&&Watch.bOwnLoss);
    TestTrue(TEXT("A new emblem plays nothing"),Watch.Observe(5,8,Other,Self,8.)==EEmblemChange::None&&Watch.At==7.);
    TestTrue(TEXT("A delivery ends the serial and plays nothing"),Watch.Observe(5,0,None,Self,9.)==EEmblemChange::None);
    TestTrue(TEXT("Steady samples play nothing"),Watch.Observe(5,9,Other,Self,11.)==EEmblemChange::None&&Watch.Observe(5,9,Other,Self,12.)==EEmblemChange::None);
    return true;
}

// A camp's reward flies home as motes that leave one after another and land in order inside the reward's span; nothing flies
// for nothing earned.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsCampMotesTest,"Lockdown.Rules.HudBeats.CampMotes",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsCampMotesTest::RunTest(const FString& Parameters)
{
    TestEqual(TEXT("No reward, no motes"),LDHudBeats::MotesFor(0,false),0);
    TestTrue(TEXT("A big camp flies more motes"),LDHudBeats::MotesFor(450,true)>LDHudBeats::MotesFor(120,false));
    const int32 Count=LDHudBeats::CampMotesBig;
    const FVector2D From(100.,500.),To(900.,60.);
    FVector2D At;
    TestFalse(TEXT("A mote is not out before it leaves"),LDHudBeats::MoteAt(3,Count,3*LDHudBeats::MoteStagger-.001,From,To,At));
    TestTrue(TEXT("It rises first"),LDHudBeats::MoteAt(0,Count,LDHudBeats::MoteRiseSeconds,From,To,At)&&At.Y<From.Y-LDHudBeats::MoteRisePx*.9f);
    TestTrue(TEXT("It nears the bar just before landing"),LDHudBeats::MoteAt(0,Count,LDHudBeats::MoteLandAt(0)-.001,From,To,At)&&FVector2D::Distance(At,To)<25.);
    TestFalse(TEXT("It is gone once landed"),LDHudBeats::MoteAt(0,Count,LDHudBeats::MoteLandAt(0),From,To,At));
    bool bOrdered=true;
    for(int32 Index=1;Index<Count;++Index){bOrdered&=LDHudBeats::MoteLandAt(Index)>LDHudBeats::MoteLandAt(Index-1);}
    TestTrue(TEXT("Motes land in order"),bOrdered);
    TestTrue(TEXT("The reward lasts past its last landing"),LDHudBeats::CampRewardSeconds(Count)>LDHudBeats::MoteLandAt(Count-1));
    return true;
}

// The spray freezes and thaws only as the server reports it (a row already frozen when it shows plays no freeze), the crack
// grows in three beats, and the kept stretch ends at the highest floor passed.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsSprayTest,"Lockdown.Rules.HudBeats.Spray",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsSprayTest::RunTest(const FString& Parameters)
{
    LDHudBeats::FFreezeWatch Watch;
    Watch.Observe(true,false,1.);
    TestTrue(TEXT("A first thawed sample plays nothing"),Watch.FrozenAt<0.&&Watch.ThawAt<0.);
    Watch.Observe(true,true,2.);
    TestEqual(TEXT("Freezing is seen when it lands"),Watch.FrozenAt,2.);
    Watch.Observe(true,false,3.);
    TestEqual(TEXT("The thaw is seen when it lands"),Watch.ThawAt,3.);
    LDHudBeats::FFreezeWatch Late;
    Late.Observe(true,true,5.);
    TestTrue(TEXT("A row frozen when it shows skips the freeze"),Late.bFrozen&&5.-Late.FrozenAt>=LDHudBeats::FreezeSeconds);
    Late.Observe(false,false,6.);Late.Observe(true,false,7.);
    TestTrue(TEXT("Hiding the row is no thaw"),Late.ThawAt<0.);
    TestTrue(TEXT("The crack grows in three beats"),LDHudBeats::CrackShare(0.)==.4f&&LDHudBeats::CrackShare(.15)==.7f&&LDHudBeats::CrackShare(.25)==1.f&&LDHudBeats::CrackShare(-1.)==0.f);
    const float Floors[]={.25f,.5f,.75f};
    TestEqual(TEXT("No floor passed keeps nothing"),LDHudBeats::KeptFloor(Floors,.2f),0.f);
    TestEqual(TEXT("The highest floor passed is kept"),LDHudBeats::KeptFloor(Floors,.6f),.5f);
    TestEqual(TEXT("Standing on a floor keeps it"),LDHudBeats::KeptFloor(Floors,.75f),.75f);
    return true;
}

// The vote's winner is stamped down through 1 with a rebound and rests at 1; the brackets lock in; the losers fall only after
// their cut and come to rest at their drop.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsRevealTest,"Lockdown.Rules.HudBeats.Reveal",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsRevealTest::RunTest(const FString& Parameters)
{
    float Lowest=2.f;
    for(int32 Step=0;Step<=100;++Step){Lowest=FMath::Min(Lowest,LDHudBeats::StampScale(LDHudBeats::StampSeconds*Step/100.));}
    TestTrue(TEXT("The stamp starts large"),FMath::IsNearlyEqual(LDHudBeats::StampScale(0.),LDHudBeats::StampFrom));
    TestTrue(TEXT("It rebounds below 1"),Lowest<1.f&&Lowest>.95f);
    TestEqual(TEXT("It rests at 1"),LDHudBeats::StampScale(LDHudBeats::StampSeconds),1.f);
    TestTrue(TEXT("The brackets lock from 18 to 5 px"),LDHudBeats::BracketGap(0.)==18.f&&FMath::IsNearlyEqual(LDHudBeats::BracketGap(1.),5.f));
    TestEqual(TEXT("A loser holds during its cut"),LDHudBeats::LoserDrop(LDHudBeats::LoserCutSeconds),0.f);
    TestTrue(TEXT("A loser rests at its drop"),FMath::IsNearlyEqual(LDHudBeats::LoserDrop(LDHudBeats::LoserCutSeconds+LDHudBeats::LoserDropSeconds+.01),LDHudBeats::LoserDropPx));
    TestTrue(TEXT("The reveal holds past the losers' fall"),LDHudBeats::RevealSeconds>LDHudBeats::LoserCutSeconds+LDHudBeats::LoserDropSeconds);
    return true;
}

// Countdowns: only an m:ss clock in its last ten seconds flips, the last three knock harder, a figure flips only when it
// changes, and the delivery's last second thickens and turns gold at its own pace.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsCountdownTest,"Lockdown.Rules.HudBeats.Countdown",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsCountdownTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("m:ss reads as seconds"),LDHudBeats::SecondsOf(TEXT("0:07"))==7&&LDHudBeats::SecondsOf(TEXT("1:05"))==65);
    TestTrue(TEXT("Anything else is no clock"),LDHudBeats::SecondsOf(TEXT(""))<0&&LDHudBeats::SecondsOf(TEXT("--"))<0&&LDHudBeats::SecondsOf(TEXT("0:7"))<0);
    TestEqual(TEXT("Above ten seconds the clock does not knock"),LDHudBeats::ClockKnock(11,0.),1.f);
    TestTrue(TEXT("The last three knock harder"),LDHudBeats::ClockKnock(2,0.)>LDHudBeats::ClockKnock(7,0.)&&LDHudBeats::ClockKnock(7,0.)>1.f);
    TestTrue(TEXT("Knocks rest at 1"),LDHudBeats::ClockKnock(2,1.)==1.f&&LDHudBeats::ClockKnock(7,1.)==1.f);
    LDHudBeats::FClockFlip Flip;
    Flip.Show(TEXT("0:10"),1.);
    TestTrue(TEXT("The first figure shown does not flip"),Flip.At<0.);
    Flip.Show(TEXT("0:09"),2.);
    TestTrue(TEXT("A new figure flips from the old"),Flip.At==2.&&Flip.Was==TEXT("0:10"));
    Flip.Show(TEXT("0:09"),2.5);
    TestEqual(TEXT("The same figure does not flip again"),Flip.At,2.);
    constexpr int64 DeliverMs=3000;
    TestEqual(TEXT("The bar is thin before the last second"),LDHudBeats::DeliverBarHeight(.5f,DeliverMs),3.f);
    TestTrue(TEXT("The bar is thick at the end"),FMath::IsNearlyEqual(LDHudBeats::DeliverBarHeight(1.f,DeliverMs),6.f,.01f));
    TestTrue(TEXT("The beats fall in the last second"),FMath::IsNearlyEqual(LDHudBeats::DeliverBeatAt(0,DeliverMs),1.f-1.f/3.f)&&FMath::IsNearlyEqual(LDHudBeats::DeliverBeatAt(4,DeliverMs),1.f));
    TestTrue(TEXT("Gold only in the last second"),LDHudBeats::DeliverGold(.5f,DeliverMs)==0.f&&FMath::IsNearlyEqual(LDHudBeats::DeliverGold(1.f,DeliverMs),1.f,.001f));
    return true;
}

// The overflow plays only for a stat point earned at the maximum level without a level-up, never for the first sample.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsOverflowTest,"Lockdown.Rules.HudBeats.Overflow",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsOverflowTest::RunTest(const FString& Parameters)
{
    LDHudBeats::FOverflowWatch Watch;
    TestFalse(TEXT("The first sample only primes"),Watch.Observe(2,18,18,5,false,1.));
    TestFalse(TEXT("A point from a level-up is no overflow"),Watch.Observe(2,18,18,6,true,2.));
    TestTrue(TEXT("A point at the maximum level overflows"),Watch.Observe(2,18,18,7,false,3.)&&Watch.At==3.&&Watch.Points==1);
    TestFalse(TEXT("Steady points play nothing"),Watch.Observe(2,18,18,7,false,4.));
    LDHudBeats::FOverflowWatch Low;
    Low.Observe(2,9,18,1,false,1.);
    TestFalse(TEXT("Below the maximum level nothing overflows"),Low.Observe(2,9,18,2,false,2.));
    TestFalse(TEXT("A new match primes again"),Watch.Observe(3,18,18,9,false,5.));
    return true;
}

// The respawn lights the health bar cell by cell up to the health it came back with, each cell flashes once, and the skill
// slots brighten one after another.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsRespawnTest,"Lockdown.Rules.HudBeats.Respawn",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsRespawnTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("One cell lights at once"),FMath::IsNearlyEqual(LDHudBeats::RespawnShown(0.,1.f),1.f/LDHudBeats::RespawnCells));
    TestEqual(TEXT("All cells are lit at the end"),LDHudBeats::RespawnShown(1.,1.f),1.f);
    TestEqual(TEXT("Never past the health it came back with"),LDHudBeats::RespawnShown(1.,.6f),.6f);
    TestTrue(TEXT("A cell flashes once when it lights"),LDHudBeats::CellFlash(4,4*LDHudBeats::CellSeconds-.001)==0.f&&LDHudBeats::CellFlash(4,4*LDHudBeats::CellSeconds+.001)>.9f&&LDHudBeats::CellFlash(4,1.)==0.f);
    TestTrue(TEXT("Slots brighten in order"),LDHudBeats::SlotDark(0,.1)<LDHudBeats::SlotDark(1,.1)&&LDHudBeats::SlotDark(1,.1)<LDHudBeats::SlotDark(3,.1));
    TestTrue(TEXT("Slots end bright"),LDHudBeats::SlotDark(4,LDHudBeats::RespawnSeconds())==0.f);
    return true;
}

// The bumper's bands each finish their share of the wipe in order, the picture settles from 1.04 to 1, and the camera's entry
// settles from 1.05 closer to exactly 1.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsEntranceTest,"Lockdown.Rules.HudBeats.Entrance",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsEntranceTest::RunTest(const FString& Parameters)
{
    TestEqual(TEXT("The bumper leaves in half a second"),LDBumper::FadeSec,.5);
    TestTrue(TEXT("Closing, the lead band goes first"),LDBumper::BandShare(.2,0,false)>LDBumper::BandShare(.2,3,false));
    TestTrue(TEXT("Opening, the fill goes first"),LDBumper::BandShare(.2,3,true)>LDBumper::BandShare(.2,0,true));
    bool bWhole=true;
    for(int32 Band=0;Band<LDBumper::Bands;++Band){bWhole&=LDBumper::BandShare(0.,Band,false)==0.&&LDBumper::BandShare(1.,Band,false)>.9999&&LDBumper::BandShare(1.,Band,true)>.9999;}
    TestTrue(TEXT("Every band goes the whole way within the wipe"),bWhole);
    TestTrue(TEXT("The picture pushes from 1.04 to 1"),FMath::IsNearlyEqual(LDBumper::PictureScale(0.),1.04f)&&FMath::IsNearlyEqual(LDBumper::PictureScale(LDBumper::PushSec),1.f));
    TestTrue(TEXT("The camera enters 1.05 closer"),FMath::IsNearlyEqual(LDCameraMotion::EntryArmFactor(0.),1.f/LDCameraMotion::EntryZoom));
    TestTrue(TEXT("The camera rests exactly at 1"),LDCameraMotion::EntryArmFactor(LDCameraMotion::EntrySeconds)==1.f&&LDCameraMotion::EntryArmFactor(-1.)==1.f);
    return true;
}
// The shared motion tokens keep their documented values, and the constants bound to them still read the same.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHudBeatsMotionTokensTest,"Lockdown.Rules.UIMotion.Tokens",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDHudBeatsMotionTokensTest::RunTest(const FString& Parameters)
{
    namespace T=LDMotionTokens;
    const double Durations[]={T::Hover,T::Flash,T::Snap,T::Leave,T::Flick,T::Enter,T::Knock,T::Land,T::Flip,T::Settle,T::Roll,T::Sheen,T::Burst,T::Ring,T::Wave,T::Glide,T::Moment,T::Hold};
    const double Documented[]={.08,.06,.10,.11,.12,.16,.20,.22,.24,.26,.30,.34,.36,.42,.45,.52,.70,.90};
    bool bSame=true;
    for(int32 Index=0;Index<UE_ARRAY_COUNT(Documented);++Index){bSame&=FMath::IsNearlyEqual(Durations[Index],Documented[Index],1e-9);}
    TestTrue(TEXT("Every duration token keeps its documented value"),bSame);
    TestTrue(TEXT("The staggers keep theirs"),FMath::IsNearlyEqual(T::StaggerStep,.045,1e-9)&&FMath::IsNearlyEqual(T::StaggerSlot,.06,1e-9));
    TestTrue(TEXT("The scales keep theirs"),T::PopScale==1.2f&&T::BurstScale==1.4f&&T::StampScale==1.16f&&T::SettleBig==1.35f&&T::PortraitPop==1.12f);
    TestTrue(TEXT("Bound constants read the token"),LDHUDStyle::MotionPulse==T::Land&&LDBumper::CloseSec==T::Roll&&LDBumper::ExitCloseSec==T::Enter
        &&LDHudBeats::FlipSeconds==T::Flip&&LDHudBeats::MoteStagger==T::StaggerStep&&LDCameraMotion::EntrySeconds==T::Moment);
    return true;
}
#endif
