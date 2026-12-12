#include "UI/LDWorldFeedback.h"
#include "Character/LDHitFeel.h"
#include "UI/LDTerms.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentIds.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Vision/LDViewTypes.h"
#include "Vision/LDWorldViewRelay.h"
#include "Vision/LDVisionDirector.h"
#include "Combat/LDCombatCues.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace
{
using FWorldFeedbackTestEvents=TArray<LDWorldFeedback::FEvent>;
struct FWorldFeedbackTestWant
{
    LDWorldFeedback::EKind Kind;
    int64 Amount;
};
FWorldFeedbackTestEvents WorldFeedbackTestObserve(LDWorldFeedback::FTracker& Tracker,const LDWorldFeedback::FSample& Sample)
{
    FWorldFeedbackTestEvents Out;Tracker.Observe(Sample,Out);return Out;
}
// Exactly these kinds and amounts, in this order.
bool WorldFeedbackTestIs(const FWorldFeedbackTestEvents& Events,std::initializer_list<FWorldFeedbackTestWant> Expected)
{
    if(Events.Num()!=int32(Expected.size())){return false;}
    int32 Index=0;
    for(const FWorldFeedbackTestWant& Want:Expected)
    {
        if(Events[Index].Kind!=Want.Kind||Events[Index].Amount!=Want.Amount){return false;}
        ++Index;
    }
    return true;
}
LDWorldFeedback::FSample WorldFeedbackTestSample(uint32 Match,uint32 Life,const FGuid& Self)
{
    LDWorldFeedback::FSample Sample;
    Sample.Match=Match;Sample.Life=Life;Sample.LifePhase=ELDLifePhase::Alive;Sample.Self=Self;
    Sample.PublicGeneration=Match;Sample.bClock=true;Sample.NowMs=100000;
    return Sample;
}
FLDCombatOwnerView WorldFeedbackTestBody(uint32 Match,uint32 Life,uint64 Revision,int64 AsOfMs,int64 HPP2,int64 MaxHPP2=60000)
{
    FLDCombatOwnerView Combat;
    Combat.Generation=Match;Combat.Life=Life;Combat.Revision=Revision;Combat.AsOfMs=AsOfMs;Combat.bHasBody=true;
    Combat.HPP2=HPP2;Combat.MaxHPP2=MaxHPP2;Combat.MomentumP2=20000;Combat.MaxMomentumP2=20000;
    return Combat;
}
FLDCombatStatusView WorldFeedbackTestShield(int64 AmountP2,int64 ExpiresAtMs)
{
    FLDCombatStatusView Status;Status.StatusId=uint8(ELDDemoStatusId::Shield);Status.AmountP2=AmountP2;Status.ExpiresAtMs=ExpiresAtMs;
    return Status;
}
FLDObservedUnitView WorldFeedbackTestUnit(ELDObservedUnitKind Kind,int64 HPP2,int64 MaxP2)
{
    FLDObservedUnitView Unit;
    Unit.Handle=FGuid::NewGuid();Unit.ObservationEpoch=2;Unit.StateRevision=1;Unit.Kind=Kind;
    Unit.AuthorizedFieldMask=Kind==ELDObservedUnitKind::Contender?LDObservation::ContenderFields:LDObservation::CampFields;
    if(Kind==ELDObservedUnitKind::Contender){Unit.ContenderId=FGuid::NewGuid();Unit.Presentation=2;}
    else{Unit.CreatureId=uint8(ELDDemoMonsterId::MonsterScavenger);}
    Unit.Health.CurrentP2=HPP2;Unit.Health.MaxP2=MaxP2;
    return Unit;
}
FLDWorldView WorldFeedbackTestFrame(uint32 Match,uint32 Life,uint32 Generation,uint32 Revision,double SampledAtServerSec)
{
    FLDWorldView Frame;
    Frame.Schema=LDObservation::Schema;Frame.MatchGeneration=Match;Frame.ObserverLife=Life;Frame.Generation=Generation;
    Frame.Revision=Revision;Frame.SampledAtServerSec=SampledAtServerSec;
    return Frame;
}
FLDKillNotice WorldFeedbackTestNotice(uint64 Serial,const FGuid& Killer,const FGuid& Victim,int64 OccurredAtMs)
{
    FLDKillNotice Notice;Notice.Serial=Serial;Notice.Killer=Killer;Notice.Victim=Victim;Notice.Cause=ELDKillCause::Contender;Notice.OccurredAtMs=OccurredAtMs;
    return Notice;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackPrimingTest,"Lockdown.Rules.WorldFeedback.Priming",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackPrimingTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    const FGuid Self=FGuid::NewGuid(),Rival=FGuid::NewGuid();
    LDWorldFeedback::FTracker Tracker;
    // Match 3 is already under way: a wounded and shielded body, XP, a level, a fresh own kill and a hurt unit.
    FLDCombatOwnerView Combat=WorldFeedbackTestBody(3,1,8,20000,30000);
    Combat.ShieldP2=1500;Combat.Statuses.Add(WorldFeedbackTestShield(1500,25000));
    FLDProgressionView Growth;Growth.bValid=true;Growth.Generation=3;Growth.Level=3;Growth.UnspentPoints=9;Growth.CumulativeXP=400;
    FLDKillFeedView Feed;Feed.Generation=3;Feed.Notices.Add(WorldFeedbackTestNotice(4,Self,Rival,99500));
    FLDWorldView Frame=WorldFeedbackTestFrame(3,1,1,7,20.);
    Frame.Units.Add(WorldFeedbackTestUnit(ELDObservedUnitKind::Contender,20000,60000));
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,Self);
    Sample.OwnCombat=&Combat;Sample.Progression=&Growth;Sample.KillFeed=&Feed;Sample.Frame=&Frame;
    Sample.RosterName=[Rival](const FGuid& Id){return Id==Rival?FString(TEXT("玩家甲")):FString();};
    TestTrue(TEXT("The first sample of a match only primes: nothing that happened before it is replayed"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    TestTrue(TEXT("An unchanged sample stays silent"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=9;Combat.AsOfMs=20100;Combat.HPP2=29000;Growth.CumulativeXP=420;
    TestTrue(TEXT("Changes after the first sample are reported against it"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::DamageTaken,10},{EKind::Experience,20}}));

    // Match 4: every projection differs from match 3 and its feed already lists a fresh own kill;
    // it only primes again.
    Sample.Match=4;Sample.PublicGeneration=4;
    Combat=WorldFeedbackTestBody(4,1,1,500,60000);
    Growth.Generation=4;Growth.Level=1;Growth.UnspentPoints=3;Growth.CumulativeXP=0;
    Feed.Generation=4;Feed.Notices={WorldFeedbackTestNotice(1,Self,Rival,Sample.NowMs-100)};
    Frame=WorldFeedbackTestFrame(4,1,1,2,1.);Frame.Units.Add(WorldFeedbackTestUnit(ELDObservedUnitKind::CampMember,1000,30000));
    TestTrue(TEXT("A new match resets every baseline and primes silently"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());

    // Late projections of match 3, a body view of another life and a feed of another public generation.
    FLDCombatOwnerView OldBody=WorldFeedbackTestBody(3,1,10,20200,1000);
    FLDProgressionView OldGrowth=Growth;OldGrowth.Generation=3;OldGrowth.Level=6;OldGrowth.UnspentPoints=18;OldGrowth.CumulativeXP=5000;
    FLDKillFeedView OldFeed;OldFeed.Generation=3;OldFeed.Notices.Add(WorldFeedbackTestNotice(9,Self,Rival,Sample.NowMs-100));
    FLDWorldView OldFrame=Frame;OldFrame.MatchGeneration=3;OldFrame.Revision=9;OldFrame.Units[0].Health.CurrentP2=1;
    LDWorldFeedback::FSample Foreign=Sample;
    Foreign.OwnCombat=&OldBody;Foreign.Progression=&OldGrowth;Foreign.KillFeed=&OldFeed;Foreign.Frame=&OldFrame;
    TestTrue(TEXT("Projections, notices and frames of another match stay silent"),WorldFeedbackTestObserve(Tracker,Foreign).IsEmpty());
    FLDCombatOwnerView OtherLife=WorldFeedbackTestBody(4,2,5,900,100);
    Feed.Notices.Add(WorldFeedbackTestNotice(2,Self,Rival,Sample.NowMs-50));
    Foreign.OwnCombat=&OtherLife;Foreign.KillFeed=&Feed;Foreign.PublicGeneration=5;
    TestTrue(TEXT("A body view of another life and a feed of another public generation stay silent"),WorldFeedbackTestObserve(Tracker,Foreign).IsEmpty());
    Combat.Revision=2;Combat.AsOfMs=600;Combat.HPP2=59000;Growth.CumulativeXP=30;
    const FWorldFeedbackTestEvents After=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("Foreign data moved neither the body nor the kill baseline; growth views of another match only re-prime"),
        WorldFeedbackTestIs(After,{{EKind::DamageTaken,10},{EKind::Kill,1}})&&After[1].Name==TEXT("玩家甲"));
    Growth.CumulativeXP=70;
    TestTrue(TEXT("The re-primed growth then reports the next reward"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Experience,40}}));

    // A paused observation primes the body and the units again but keeps rewards, levels and kills.
    Tracker.Interrupt();
    Combat.Revision=3;Combat.AsOfMs=700;Combat.HPP2=50000;Growth.CumulativeXP=110;
    TestTrue(TEXT("After an interruption the body primes again while rewards keep their baseline"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Experience,40}}));
    Combat.Revision=4;Combat.AsOfMs=800;Combat.HPP2=49000;
    TestTrue(TEXT("The next body change is reported against the new baseline"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::DamageTaken,10}}));

    // ST-01: a resisted control floats its word once over the own body and once over a visible unit.
    Combat.Cues.LastEventCue=LDObservation::EventResisted;Combat.Cues.LastEventCueAtMs=Sample.NowMs-50;
    Frame.Revision=3;Frame.Units[0].EventCue=LDObservation::EventResisted;Frame.Units[0].EventCueAgePlusOneMs=40;
    const FWorldFeedbackTestEvents Resisted=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A resisted control on the own body and on a visible unit floats the resist word"),
        WorldFeedbackTestIs(Resisted,{{EKind::Resisted,1},{EKind::Resisted,1}})&&Resisted[0].bOwn&&!Resisted[1].bOwn
        &&LDWorldFeedback::Text(Resisted[0])==LDTerms::Resisted);
    TestTrue(TEXT("The same resisted cue floats only once"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackOwnDamageAndHealTest,"Lockdown.Rules.WorldFeedback.OwnDamageAndHeal",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackOwnDamageAndHealTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    LDWorldFeedback::FTracker Tracker;
    FLDCombatOwnerView Combat=WorldFeedbackTestBody(3,1,1,1000,50000);
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,FGuid::NewGuid());Sample.OwnCombat=&Combat;
    TestTrue(TEXT("The first body view only primes"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=2;Combat.AsOfMs=1100;Combat.HPP2=46300;
    const FWorldFeedbackTestEvents Hit=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("Lost points are one damage-taken number on the own body"),WorldFeedbackTestIs(Hit,{{EKind::DamageTaken,37}})&&Hit[0].bOwn);
    Combat.Revision=3;Combat.AsOfMs=1200;Combat.HPP2=46450;
    TestTrue(TEXT("A regeneration-sized gain stays quiet"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=4;Combat.AsOfMs=1300;Combat.HPP2=47650;
    TestTrue(TEXT("A gain above the regeneration tolerance is a heal"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Heal,12}}));
    Combat.Revision=5;Combat.AsOfMs=3300;Combat.HPP2=51450;
    TestTrue(TEXT("Two seconds of the fastest regeneration stay quiet"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.HPP2=40000;
    TestTrue(TEXT("A revision is reported once"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=4;
    TestTrue(TEXT("An older revision is ignored"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=6;Combat.AsOfMs=3400;Combat.MaxHPP2=66000;Combat.HPP2=56595;
    TestTrue(TEXT("A changed maximum rescales the points silently"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=7;Combat.AsOfMs=3500;Combat.HPP2=56095;
    TestTrue(TEXT("The next loss counts from the rescaled points"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::DamageTaken,5}}));
    Combat.Revision=8;Combat.AsOfMs=3600;Combat.HPP2=56046;
    TestTrue(TEXT("Less than half a point rounds to nothing"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=9;Combat.AsOfMs=3700;Combat.HPP2=55996;
    TestTrue(TEXT("Half a point rounds up to one"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::DamageTaken,1}}));
    Combat.Revision=10;Combat.bHasBody=false;Combat.HPP2=0;
    TestTrue(TEXT("A view without a body is no hit"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=11;Combat.bHasBody=true;Sample.LifePhase=ELDLifePhase::Dead;
    TestTrue(TEXT("Nothing is reported for a dead owner"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());

    Sample.Life=2;Sample.LifePhase=ELDLifePhase::Alive;Combat=WorldFeedbackTestBody(3,2,1,9000,60000);
    TestTrue(TEXT("The first view of a new life only primes"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=2;Combat.AsOfMs=9100;Combat.HPP2=59000;
    TestTrue(TEXT("The new body reports its own losses"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::DamageTaken,10}}));
    FLDCombatOwnerView OldLife=WorldFeedbackTestBody(3,1,50,9200,100);Sample.OwnCombat=&OldLife;
    TestTrue(TEXT("A late view of the previous life is ignored"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Sample.OwnCombat=&Combat;Combat.Revision=3;Combat.AsOfMs=9300;Combat.HPP2=58000;
    TestTrue(TEXT("...and never became the baseline"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::DamageTaken,10}}));

    // The confirmation word takes the receipt on the clock the body's confirmation layer uses.
    Combat.Cues.LastDealtAtMs=1200;Sample.NowMs=1100;
    TestTrue(TEXT("A receipt ahead of the clock waits"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Sample.NowMs=1250;
    const FWorldFeedbackTestEvents Word=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("...and shows once the clock reaches it, though the revision is unchanged"),
        WorldFeedbackTestIs(Word,{{EKind::DealtConfirm,1}}));
    TestTrue(TEXT("A taken receipt shows once"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Cues.LastDealtAtMs=1300;Sample.NowMs=1300+LDHitFeel::FreshMs;
    TestTrue(TEXT("A stale receipt is skipped"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Cues.LastDealtAtMs=1250;Sample.NowMs=1400;
    TestTrue(TEXT("An older receipt never shows"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackShieldTest,"Lockdown.Rules.WorldFeedback.Shield",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackShieldTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    LDWorldFeedback::FTracker Tracker;
    FLDCombatOwnerView Combat=WorldFeedbackTestBody(3,1,1,1000,50000);
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,FGuid::NewGuid());Sample.OwnCombat=&Combat;
    TestTrue(TEXT("The first body view only primes"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=2;Combat.AsOfMs=1100;Combat.ShieldP2=2000;Combat.Statuses={WorldFeedbackTestShield(2000,4000)};
    const FWorldFeedbackTestEvents Gain=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A new shield is a shield gain"),WorldFeedbackTestIs(Gain,{{EKind::ShieldGain,20}})&&Gain[0].bOwn);
    Combat.Revision=3;Combat.AsOfMs=1200;Combat.ShieldP2=500;Combat.Statuses={WorldFeedbackTestShield(500,4000)};
    TestTrue(TEXT("Shield points lost while it is still listed were absorbed"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::ShieldAbsorbed,15}}));
    Combat.Revision=4;Combat.AsOfMs=1300;Combat.ShieldP2=0;Combat.Statuses.Reset();Combat.HPP2=49000;
    TestTrue(TEXT("A hit through the shield shows the points lost and the shield absorbed"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::DamageTaken,10},{EKind::ShieldAbsorbed,5}}));
    Combat.Revision=5;Combat.AsOfMs=1400;Combat.ShieldP2=3000;Combat.Statuses={WorldFeedbackTestShield(3000,2000)};
    TestTrue(TEXT("A second shield is another gain"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::ShieldGain,30}}));
    Combat.Revision=6;Combat.AsOfMs=2000;Combat.ShieldP2=0;Combat.Statuses.Reset();
    TestTrue(TEXT("A shield that reached its end expires silently"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Combat.Revision=7;Combat.AsOfMs=2100;Combat.ShieldP2=1000;Combat.Statuses={WorldFeedbackTestShield(1000,5000)};
    TestTrue(TEXT("A third shield is a gain"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::ShieldGain,10}}));
    Combat.Revision=8;Combat.AsOfMs=2200;Combat.ShieldP2=0;Combat.Statuses.Reset();
    TestTrue(TEXT("A shield used up exactly before its end was absorbed, though no point was lost"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::ShieldAbsorbed,10}}));
    Combat.Revision=9;Combat.AsOfMs=2300;Combat.ShieldP2=2500;Combat.Statuses={WorldFeedbackTestShield(2500,6000)};
    TestTrue(TEXT("A fresh shield after that is a gain"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::ShieldGain,25}}));
    Combat.Revision=10;Combat.AsOfMs=2400;Combat.ShieldP2=4000;Combat.Statuses={WorldFeedbackTestShield(4000,7000)};
    TestTrue(TEXT("A stronger shield replacing a running one gains the difference"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::ShieldGain,15}}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackVisibleUnitsTest,"Lockdown.Rules.WorldFeedback.VisibleUnits",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackVisibleUnitsTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    LDWorldFeedback::FTracker Tracker;
    const FLDObservedUnitView Rival=WorldFeedbackTestUnit(ELDObservedUnitKind::Contender,50000,60000);
    const FLDObservedUnitView Camp=WorldFeedbackTestUnit(ELDObservedUnitKind::CampMember,30000,30000);
    FLDWorldView Frame=WorldFeedbackTestFrame(3,1,1,1,10.);Frame.Units={Rival,Camp};
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,FGuid::NewGuid());Sample.Frame=&Frame;
    auto Advance=[&Frame](uint32 Revision,double SampledAtServerSec){Frame.Revision=Revision;Frame.SampledAtServerSec=SampledAtServerSec;};
    TestTrue(TEXT("The first frame only primes"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Advance(2,10.1);Frame.Units[0].Health.CurrentP2=46300;Frame.Units[1].Health.CurrentP2=29000;
    const FWorldFeedbackTestEvents Hits=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("Each visible unit's loss between consecutive frames is a number anchored to that unit"),
        WorldFeedbackTestIs(Hits,{{EKind::UnitDamage,37},{EKind::UnitDamage,10}})&&!Hits[0].bOwn&&!Hits[1].bOwn
        &&Hits[0].Handle==Rival.Handle&&Hits[0].Epoch==Rival.ObservationEpoch&&Hits[1].Handle==Camp.Handle&&Hits[1].Epoch==Camp.ObservationEpoch);
    TestTrue(TEXT("A unit number is stamped with the sample time of the frame that showed the change"),
        Hits.Num()==2&&Hits[0].SampledAtServerSec==Frame.SampledAtServerSec&&Hits[1].SampledAtServerSec==Frame.SampledAtServerSec);
    Advance(3,10.2);Frame.Units[0].Health.CurrentP2=46450;Frame.Units[1].Health.CurrentP2=29150;
    const FWorldFeedbackTestEvents Gains=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A contender's regeneration-sized gain stays quiet; a camp member, which never regenerates, heals above one point"),
        WorldFeedbackTestIs(Gains,{{EKind::UnitHeal,2}})&&Gains[0].Handle==Camp.Handle);
    Advance(4,10.3);Frame.Units[0].Health.CurrentP2=47650;Frame.Units[1].Health.CurrentP2=29250;
    const FWorldFeedbackTestEvents Heal=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A contender gain above the regeneration tolerance heals; exactly one camp point does not"),
        WorldFeedbackTestIs(Heal,{{EKind::UnitHeal,12}})&&Heal[0].Handle==Rival.Handle);
    Advance(5,12.3);Frame.Units[0].Health.CurrentP2=51450;
    TestTrue(TEXT("Two seconds of contender regeneration stay quiet"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Frame.Units[1].Health.CurrentP2=1000;
    TestTrue(TEXT("A frame revision is reported once"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Frame.Units[1].Health.CurrentP2=29250;

    const FLDObservedUnitView CampNow=Frame.Units[1];
    Advance(6,12.4);Frame.Units={CampNow};
    TestTrue(TEXT("A unit leaving sight says nothing"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    FLDObservedUnitView Again=Rival;Again.Handle=FGuid::NewGuid();Again.Health.CurrentP2=20000;
    Advance(7,12.5);Frame.Units.Add(Again);
    TestTrue(TEXT("Back in sight under a new handle, the unit only primes: nothing is compared with its last sighting"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Advance(8,12.6);Frame.Units[1].Health.CurrentP2=19000;
    const FWorldFeedbackTestEvents Seen=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("The new handle then reports its own losses"),WorldFeedbackTestIs(Seen,{{EKind::UnitDamage,10}})&&Seen[0].Handle==Again.Handle);
    Advance(9,12.7);Frame.Units.RemoveAt(1);
    TestTrue(TEXT("Missing from a frame"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    FLDObservedUnitView Returned=Again;Returned.Health.CurrentP2=5000;
    Advance(10,12.8);Frame.Units.Add(Returned);
    TestTrue(TEXT("A unit missing from one frame is forgotten, even under the same handle"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Advance(11,12.9);Frame.Units[0].Health.MaxP2=36000;Frame.Units[0].Health.CurrentP2=35000;
    TestTrue(TEXT("A changed maximum rescales silently"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());

    Sample.Frame=nullptr;
    TestTrue(TEXT("No current frame says nothing"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Sample.Frame=&Frame;Advance(12,13.5);Frame.Units[0].Health.CurrentP2=34000;
    TestTrue(TEXT("After a frame gap every unit primes again"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Advance(13,13.6);Frame.Units[0].Health.CurrentP2=33000;
    TestTrue(TEXT("...and then reports again"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::UnitDamage,10}}));
    Advance(14,13.7);Frame.ObserverLife=2;Frame.Units[0].Health.CurrentP2=32000;
    TestTrue(TEXT("A frame of another observer life is a gap"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Frame.ObserverLife=1;Advance(15,13.8);Frame.Units[0].Health.CurrentP2=31000;
    TestTrue(TEXT("The next current frame primes"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Frame.Generation=2;Advance(1,14.);Frame.Units[0].Health.CurrentP2=20000;
    TestTrue(TEXT("A new observation generation primes, whatever its revision"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Advance(2,14.1);Frame.Units[0].Health.CurrentP2=19000;
    TestTrue(TEXT("...and then reports"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::UnitDamage,10}}));
    Advance(3,14.2);
    Frame.Units[0].AuthorizedFieldMask |= LDObservation::DummyHitDamage;
    Frame.Units[0].RecentHitId=FGuid::NewGuid(); Frame.Units[0].DummyHitDamageP2=4200;
    TestTrue(TEXT("A new dummy hit shows its damage at unchanged HP"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::UnitDamage,42}}));
    Advance(4,14.3);
    TestTrue(TEXT("A repeated dummy hit cue cannot duplicate its number"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Sample.LifePhase=ELDLifePhase::Dead;Advance(5,14.4);Frame.Units[0].Health.CurrentP2=18000;
    TestTrue(TEXT("A dead observer sees no unit numbers"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());

    // A unit number shows with the relay's delayed pose of the frame that produced it.
    using LDWorldFeedback::EUnitHold;
    TestTrue(TEXT("A unit number waits while the presentation clock is before its frame"),LDWorldFeedback::UnitHold(true,true,10.05,10.1,.1)==EUnitHold::Hold);
    TestTrue(TEXT("It shows once the presentation clock reaches its frame"),
        LDWorldFeedback::UnitHold(true,true,10.1,10.1,.1)==EUnitHold::Release&&LDWorldFeedback::UnitHold(true,true,10.3,10.1,0.)==EUnitHold::Release);
    TestTrue(TEXT("Without a presentation clock it shows at once"),LDWorldFeedback::UnitHold(true,false,0.,10.1,0.)==EUnitHold::Release);
    TestTrue(TEXT("A number still waits past half a second while the adaptive delay keeps the clock behind"),
        LDWorldFeedback::UnitHold(true,true,9.,10.1,LDObservedPresentation::MaxDelaySeconds)==EUnitHold::Hold);
    TestTrue(TEXT("It never waits longer than the hold limit of local time"),
        LDWorldFeedback::UnitHold(true,true,9.,10.1,LDWorldFeedback::UnitHoldMaxSeconds-.01)==EUnitHold::Hold
        &&LDWorldFeedback::UnitHold(true,true,9.,10.1,LDWorldFeedback::UnitHoldMaxSeconds)==EUnitHold::Release);
    TestTrue(TEXT("A unit no longer presented drops its waiting number, even when it was due"),
        LDWorldFeedback::UnitHold(false,true,11.,10.1,.1)==EUnitHold::Drop&&LDWorldFeedback::UnitHold(false,false,0.,10.1,LDWorldFeedback::UnitHoldMaxSeconds)==EUnitHold::Drop);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackRewardsAndLevelTest,"Lockdown.Rules.WorldFeedback.RewardsAndLevel",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackRewardsAndLevelTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    LDWorldFeedback::FTracker Tracker;
    FLDProgressionView Growth;Growth.bValid=true;Growth.Generation=3;Growth.Level=1;Growth.MaxLevel=10;Growth.UnspentPoints=3;
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,FGuid::NewGuid());Sample.Progression=&Growth;
    FLDDemoContentParameters Rules;Rules.Cards.OfferEveryLevels=3;Sample.Parameters=&Rules;
    TestTrue(TEXT("The first growth sample only primes: the opening points float nothing"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Growth.CumulativeXP=60;
    const FWorldFeedbackTestEvents Reward=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A kill reward floats an experience line on the own body"),
        WorldFeedbackTestIs(Reward,{{EKind::Experience,60}})&&Reward[0].bOwn);
    Growth.CumulativeXP=120;
    TestTrue(TEXT("The next last hit is its own publication and its own +60"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Experience,60}}));
    Growth.CumulativeXP=220;Growth.Level=2;Growth.UnspentPoints=6;
    const FWorldFeedbackTestEvents Up=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A reward reaching a level adds one level-up naming it and the stat points it earned"),
        WorldFeedbackTestIs(Up,{{EKind::Experience,100},{EKind::LevelUp,3}})&&Up[1].Level==2&&Up[1].bOwn);
    FLDStatPointsView& Physique=Growth.StatPoints.AddDefaulted_GetRef();Physique.StatId=FName(TEXT("stat_physique"));Physique.Points=6;
    Growth.UnspentPoints=0;
    TestTrue(TEXT("Allocating points is silent"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Growth.CumulativeXP=260;
    TestTrue(TEXT("A reward without a level-up floats its XP alone"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Experience,40}}));
    Growth.CumulativeXP=760;Growth.Level=4;Growth.UnspentPoints=6;
    const FWorldFeedbackTestEvents Multi=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("Several levels at once are one level-up naming the level reached and every point earned"),
        WorldFeedbackTestIs(Multi,{{EKind::Experience,500},{EKind::LevelUp,6}})&&Multi[1].Level==4);
    TestEqual(TEXT("Crossing levels 3 and 4 counts the one card offer of level 4"),Multi[1].CardOffers,1);
    Growth.CumulativeXP=9000;Growth.Level=10;
    // Four of the 18 new points are allocated in the same publication: the level-up still names all of them.
    Growth.StatPoints[0].Points=10;Growth.UnspentPoints=20;
    const FWorldFeedbackTestEvents Last=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("Reaching the last level is a level-up like any other, and an allocation in the same view never hides a grant"),
        WorldFeedbackTestIs(Last,{{EKind::Experience,8240},{EKind::LevelUp,18}})&&Last[1].Level==10);
    Growth.CumulativeXP=9100;
    TestTrue(TEXT("XP keeps accumulating past the last level, so rewards still float there, without a level-up"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Experience,100}}));

    Growth.bValid=false;Growth.CumulativeXP=9200;
    TestTrue(TEXT("An invalid view is never read"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Growth.bValid=true;Growth.CumulativeXP=9300;
    TestTrue(TEXT("The first valid view after an invalid one only re-primes"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Sample.Progression=nullptr;
    TestTrue(TEXT("A missing view says nothing"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Sample.Progression=&Growth;Growth.CumulativeXP=9400;
    TestTrue(TEXT("The first view after a missing one only re-primes"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Growth.CumulativeXP=9500;
    TestTrue(TEXT("The next reward floats again"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Experience,100}}));

    // The next match: its views reset XP and level to their start, possibly before the owner follows.
    Growth.Generation=4;Growth.Level=1;Growth.UnspentPoints=3;Growth.StatPoints.Reset();Growth.CumulativeXP=0;
    TestTrue(TEXT("Views of a new generation before the owner's match follows are not read"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Sample.Match=4;Sample.PublicGeneration=4;
    TestTrue(TEXT("The new generation's reset only re-primes: nothing floats"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Growth.CumulativeXP=40;
    TestTrue(TEXT("Its first kill reward floats against the reset baseline"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Experience,40}}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackKillTest,"Lockdown.Rules.WorldFeedback.Kill",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackKillTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    LDWorldFeedback::FTracker Tracker;
    const FGuid Self=FGuid::NewGuid(),Rival=FGuid::NewGuid(),Other=FGuid::NewGuid(),Unlisted=FGuid::NewGuid();
    FLDKillFeedView Feed;Feed.Generation=3;
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,Self);Sample.KillFeed=&Feed;
    Sample.RosterName=[Rival,Other](const FGuid& Id){return Id==Rival?FString(TEXT("玩家甲")):Id==Other?FString(TEXT("玩家乙")):FString();};
    TestTrue(TEXT("The first feed of a match only primes"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Feed.Notices.Add(WorldFeedbackTestNotice(1,Self,Rival,Sample.NowMs-500));
    const FWorldFeedbackTestEvents Kill=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A fresh public notice of the own kill confirms it once"),WorldFeedbackTestIs(Kill,{{EKind::Kill,1}})&&Kill[0].bOwn);
    if(Kill.Num()==1)
    {
        TestEqualSensitive(TEXT("The confirmation carries the victim's public roster name"),Kill[0].Name,FString(TEXT("玩家甲")));
        TestEqualSensitive(TEXT("The confirmation reads the glossary kill line"),LDWorldFeedback::Text(Kill[0]),LDTerms::KillFloat(TEXT("玩家甲")));
    }
    TestTrue(TEXT("A notice confirms only once"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Feed.Notices.Add(WorldFeedbackTestNotice(2,Self,Other,Sample.NowMs-LDWorldFeedback::FTracker::KillNoticeFreshMs-1));
    TestTrue(TEXT("An own kill already old when first seen is marked seen silently"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Feed.Notices.Add(WorldFeedbackTestNotice(3,Other,Rival,Sample.NowMs-100));
    TestTrue(TEXT("Someone else's kill is not confirmed"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Feed.Notices.Add(WorldFeedbackTestNotice(4,Other,Self,Sample.NowMs-100));
    Feed.Notices.Add(WorldFeedbackTestNotice(5,Self,Self,Sample.NowMs-100));
    TestTrue(TEXT("The own death is never a kill"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Feed.Notices.Add(WorldFeedbackTestNotice(7,Self,Unlisted,Sample.NowMs-50));
    Feed.Notices.Add(WorldFeedbackTestNotice(6,Self,Other,Sample.NowMs-50));
    const FWorldFeedbackTestEvents Both=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("Several own kills confirm in serial order"),WorldFeedbackTestIs(Both,{{EKind::Kill,1},{EKind::Kill,1}}));
    if(Both.Num()==2)
    {
        TestEqualSensitive(TEXT("The earlier serial comes first"),Both[0].Name,FString(TEXT("玩家乙")));
        TestTrue(TEXT("A victim the roster does not list keeps an empty name, never an invented one"),Both[1].Name.IsEmpty());
        TestEqualSensitive(TEXT("An unlisted victim reads as the glossary's unknown victim"),LDWorldFeedback::Text(Both[1]),LDTerms::KillFloat(LDTerms::UnknownVictim));
    }
    Sample.bClock=false;Feed.Notices.Add(WorldFeedbackTestNotice(8,Self,Rival,0));
    TestTrue(TEXT("Without an authority clock a new own kill is confirmed, like the HUD kill feed"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Kill,1}}));
    Sample.bClock=true;Sample.Self.Invalidate();Feed.Notices.Add(WorldFeedbackTestNotice(9,Self,Rival,Sample.NowMs-100));
    TestTrue(TEXT("Without the own identity nothing is attributed"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Sample.Self=Self;
    TestTrue(TEXT("The waiting notice is confirmed once the identity is known"),WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Kill,1}}));
    FLDKillFeedView OldFeed;OldFeed.Generation=2;OldFeed.Notices.Add(WorldFeedbackTestNotice(20,Self,Rival,Sample.NowMs-10));
    Sample.KillFeed=&OldFeed;
    TestTrue(TEXT("A feed of another match never confirms"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Sample.KillFeed=&Feed;Sample.PublicGeneration=4;Feed.Notices.Add(WorldFeedbackTestNotice(10,Self,Rival,Sample.NowMs-10));
    TestTrue(TEXT("A feed that is not the public match's never confirms"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackTextTest,"Lockdown.Rules.WorldFeedback.Text",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackTextTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    auto Make=[](EKind Kind,int64 Amount){LDWorldFeedback::FEvent Made;Made.Kind=Kind;Made.Amount=Amount;return Made;};
    TestEqualSensitive(TEXT("Damage taken"),LDWorldFeedback::Text(Make(EKind::DamageTaken,37)),FString(TEXT("-37")));
    TestEqualSensitive(TEXT("Damage on a visible unit"),LDWorldFeedback::Text(Make(EKind::UnitDamage,37)),FString(TEXT("-37")));
    TestEqualSensitive(TEXT("Heal"),LDWorldFeedback::Text(Make(EKind::Heal,12)),FString(TEXT("+12")));
    TestEqualSensitive(TEXT("Heal on a visible unit"),LDWorldFeedback::Text(Make(EKind::UnitHeal,12)),FString(TEXT("+12")));
    TestEqualSensitive(TEXT("Shield gained"),LDWorldFeedback::Text(Make(EKind::ShieldGain,20)),FString::Printf(TEXT("+20 %s"),LDTerms::Shield));
    TestEqualSensitive(TEXT("Shield absorbed"),LDWorldFeedback::Text(Make(EKind::ShieldAbsorbed,15)),FString::Printf(TEXT("-15 %s"),LDTerms::Shield));
    TestEqualSensitive(TEXT("Experience"),LDWorldFeedback::Text(Make(EKind::Experience,60)),FString::Printf(TEXT("+60 %s"),LDTerms::Experience));
    LDWorldFeedback::FEvent Up=Make(EKind::LevelUp,3);Up.Level=3;
    TestEqualSensitive(TEXT("Level-up line"),LDWorldFeedback::Text(Up),LDTerms::LevelUp(3));
    TestEqualSensitive(TEXT("Level-up gains for points alone"),LDTerms::LevelUpGains(6,0),FString(TEXT("+6 属性点")));
    TestEqualSensitive(TEXT("Level-up gains with card packs"),LDTerms::LevelUpGains(2,1),FString(TEXT("+2 属性点 · 牌包 ×1")));
    TestTrue(TEXT("A level-up that earned nothing names no gains"),LDTerms::LevelUpGains(0,0).IsEmpty());
    LDWorldFeedback::FEvent Kill=Make(EKind::Kill,1);Kill.Name=TEXT("玩家甲");
    TestEqualSensitive(TEXT("Kill banner"),LDWorldFeedback::Text(Kill),LDTerms::KillFloat(TEXT("玩家甲")));
    Kill.Name.Reset();
    TestEqualSensitive(TEXT("Kill banner for an unlisted victim"),LDWorldFeedback::Text(Kill),LDTerms::KillFloat(LDTerms::UnknownVictim));
    LDWorldFeedback::FEvent Number=Make(EKind::UnitDamage,37);Number.Name=TEXT("玩家甲");Number.Level=7;
    TestEqualSensitive(TEXT("A number shows its amount only, never a name or level"),LDWorldFeedback::Text(Number),FString(TEXT("-37")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackCastsTest,"Lockdown.Rules.WorldFeedback.Casts",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackCastsTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    LDWorldFeedback::FTracker Tracker;
    FLDObservedUnitView Rival=WorldFeedbackTestUnit(ELDObservedUnitKind::Contender,50000,60000);
    FLDWorldView Frame=WorldFeedbackTestFrame(3,1,1,1,10.);Frame.Units={Rival};
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,FGuid::NewGuid());Sample.Frame=&Frame;
    Sample.CastName=[](uint8 Ability){return Ability==7?FString(TEXT("技能甲")):Ability==8?FString(TEXT("技能乙")):FString();};
    auto Step=[&Frame](uint32 Revision,ELDObservedActionCue Cue,uint16 AgeMs,uint8 Ability)
    {
        Frame.Revision=Revision;Frame.SampledAtServerSec=10.+Revision*.1;
        FLDObservedUnitView& Unit=Frame.Units[0];Unit.ActionCue=Cue;Unit.ActionCueAgeMs=AgeMs;Unit.ActionAbility=Ability;
    };
    auto Casts=[&Tracker,&Sample]()
    {
        TArray<LDWorldFeedback::FEvent> Out;
        for(const LDWorldFeedback::FEvent& Event:WorldFeedbackTestObserve(Tracker,Sample)){if(Event.Kind==EKind::UnitCast){Out.Add(Event);}}
        return Out;
    };
    Step(1,ELDObservedActionCue::Cast,40,7);
    TestTrue(TEXT("A unit first seen mid-cast only primes"),Casts().IsEmpty());
    Step(2,ELDObservedActionCue::Cast,140,7);
    TestTrue(TEXT("The same cast seen again stays quiet"),Casts().IsEmpty());
    Step(3,ELDObservedActionCue::None,0,0);Casts();
    Step(4,ELDObservedActionCue::Cast,60,7);
    const TArray<LDWorldFeedback::FEvent> Named=Casts();
    TestTrue(TEXT("A new cast shows its ability's display name once, on that unit, stamped with its frame"),Named.Num()==1&&!Named[0].bOwn
        &&Named[0].Handle==Rival.Handle&&Named[0].SampledAtServerSec==Frame.SampledAtServerSec&&LDWorldFeedback::Text(Named[0])==TEXT("技能甲！"));
    Step(5,ELDObservedActionCue::Cast,20,8);
    const TArray<LDWorldFeedback::FEvent> Other=Casts();
    TestTrue(TEXT("A restarted cast with another ability shows again under that ability's name"),
        Other.Num()==1&&LDWorldFeedback::Text(Other[0])==TEXT("技能乙！"));
    Step(6,ELDObservedActionCue::Attack,10,0);
    TestTrue(TEXT("An attack or a hit never names anything"),Casts().IsEmpty());
    Step(7,ELDObservedActionCue::Cast,10,0);
    TestTrue(TEXT("A cast without a public ability shows nothing"),Casts().IsEmpty());
    LDWorldFeedback::FEvent Unknown;Unknown.Kind=EKind::UnitCast;
    TestEqualSensitive(TEXT("An unknown source reads as a plain cast"),LDWorldFeedback::Text(Unknown),FString(TEXT("施法！")));
    return true;
}
// Spec §12 reaction text: the own body's reaction waits for its instant and shows once, inked by the incoming element; a
// visible unit's repeated reaction of one kind shows again when it is a new occurrence, even at the same age.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackReactionsTest,"Lockdown.Rules.WorldFeedback.Reactions",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackReactionsTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    const auto Reactions=[](const FWorldFeedbackTestEvents& Events)
    {
        FWorldFeedbackTestEvents Out;
        for(const LDWorldFeedback::FEvent& Event:Events){if(Event.Kind==EKind::UnitReaction){Out.Add(Event);}}
        return Out;
    };
    LDWorldFeedback::FTracker Own;
    FLDCombatOwnerView Combat=WorldFeedbackTestBody(3,1,1,1000,50000);
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,FGuid::NewGuid());Sample.OwnCombat=&Combat;
    TestTrue(TEXT("The first body view only primes"),Reactions(WorldFeedbackTestObserve(Own,Sample)).IsEmpty());
    Combat.Cues.LastReaction=1;Combat.Cues.LastReactionAtMs=Sample.NowMs+100;Combat.Cues.LastReactionElement=1;
    TestTrue(TEXT("A reaction ahead of the clock waits"),Reactions(WorldFeedbackTestObserve(Own,Sample)).IsEmpty());
    Sample.NowMs+=150;
    const FWorldFeedbackTestEvents Mine=Reactions(WorldFeedbackTestObserve(Own,Sample));
    TestTrue(TEXT("Then it floats once over the own body, inked by its incoming element"),Mine.Num()==1&&Mine[0].bOwn&&Mine[0].Element==1
        &&Mine[0].Amount==1);
    TestTrue(TEXT("The same reaction never floats twice"),Reactions(WorldFeedbackTestObserve(Own,Sample)).IsEmpty());

    LDWorldFeedback::FTracker Seen;
    FLDObservedUnitView Rival=WorldFeedbackTestUnit(ELDObservedUnitKind::Contender,50000,60000);
    Rival.RecentReaction=1;Rival.RecentReactionAgePlusOneMs=1;Rival.RecentReactionElement=2;
    FLDWorldView Frame=WorldFeedbackTestFrame(3,1,1,1,10.);Frame.Units={Rival};
    LDWorldFeedback::FSample View=WorldFeedbackTestSample(3,1,FGuid::NewGuid());View.Frame=&Frame;
    TestTrue(TEXT("A unit first seen with a reaction only primes"),Reactions(WorldFeedbackTestObserve(Seen,View)).IsEmpty());
    Frame.Revision=2;Frame.SampledAtServerSec=10.1;
    const FWorldFeedbackTestEvents Again=Reactions(WorldFeedbackTestObserve(Seen,View));
    TestTrue(TEXT("The same kind again in the next frame at the same age is a new reaction"),Again.Num()==1&&!Again[0].bOwn&&Again[0].Element==2);
    if(Again.Num()==1&&Mine.Num()==1)
    {
        uint16 Learned=0;
        TestEqualSensitive(TEXT("Veterans keep the compact name"),LDWorldFeedback::ReactionText(Again[0],false,Learned),LDWorldFeedback::Text(Again[0]));
        TestEqualSensitive(TEXT("The first observed combination replaces the original word"),LDWorldFeedback::ReactionText(Again[0],true,Learned),
            FString(TEXT("烫 + 湿 → "))+Again[0].Name);
        TestEqualSensitive(TEXT("Reversing the elements or changing bodies does not teach the reaction again"),
            LDWorldFeedback::ReactionText(Mine[0],true,Learned),LDWorldFeedback::Text(Mine[0]));
    }
    Frame.Revision=3;Frame.SampledAtServerSec=10.2;Frame.Units[0].RecentReactionAgePlusOneMs=101;
    TestTrue(TEXT("The same occurrence seen older stays quiet"),Reactions(WorldFeedbackTestObserve(Seen,View)).IsEmpty());
    return true;
}
// #305: the end of a counted chain floats one word over the own body; the first view only primes.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackChainEndTest,"Lockdown.Rules.WorldFeedback.ChainEnd",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackChainEndTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    const auto Only=[](const FWorldFeedbackTestEvents& Events,EKind Kind)
    {
        FWorldFeedbackTestEvents Out;
        for(const LDWorldFeedback::FEvent& Event:Events){if(Event.Kind==Kind){Out.Add(Event);}}
        return Out;
    };
    LDWorldFeedback::FTracker Own;
    FLDCombatOwnerView Combat=WorldFeedbackTestBody(4,1,1,1000,50000);
    FLDChainEndView Old;Old.Serial=3;Old.Steps=4;
    Combat.Chains={Old};
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(4,1,FGuid::NewGuid());Sample.OwnCombat=&Combat;
    const FWorldFeedbackTestEvents First=WorldFeedbackTestObserve(Own,Sample);
    TestTrue(TEXT("Chains already there when the life is first seen stay quiet"),Only(First,EKind::ChainEnd).IsEmpty());
    FLDChainEndView Fresh;Fresh.Serial=4;Fresh.Steps=5;
    Combat.Chains={Old,Fresh};
    const FWorldFeedbackTestEvents Next=WorldFeedbackTestObserve(Own,Sample);
    const FWorldFeedbackTestEvents Chains=Only(Next,EKind::ChainEnd);
    TestTrue(TEXT("A newly ended chain floats its steps once"),Chains.Num()==1&&Chains[0].Amount==5
        &&LDWorldFeedback::Text(Chains[0])==LDTerms::ChainEndFloat(5));
    const FWorldFeedbackTestEvents Again=WorldFeedbackTestObserve(Own,Sample);
    TestTrue(TEXT("It does not float twice"),Only(Again,EKind::ChainEnd).IsEmpty());
    // A chain that ends while the view is interrupted stays quiet on the resumed body; the next one floats.
    Own.Interrupt();
    FLDChainEndView Missed;Missed.Serial=5;Missed.Steps=6;
    Combat.Chains={Fresh,Missed};
    TestTrue(TEXT("A chain that ended during an interruption does not replay"),
        Only(WorldFeedbackTestObserve(Own,Sample),EKind::ChainEnd).IsEmpty());
    FLDChainEndView After;After.Serial=6;After.Steps=7;
    Combat.Chains={Missed,After};
    const FWorldFeedbackTestEvents Resumed=Only(WorldFeedbackTestObserve(Own,Sample),EKind::ChainEnd);
    TestTrue(TEXT("The first chain after the interruption floats once"),Resumed.Num()==1&&Resumed[0].Amount==7);
    // A chain that ends while dead stays quiet over the next life.
    FLDCombatOwnerView Reborn=WorldFeedbackTestBody(4,2,1,2000,50000);
    FLDChainEndView Posthumous;Posthumous.Serial=7;Posthumous.Steps=8;
    Reborn.Chains={After,Posthumous};
    LDWorldFeedback::FSample NextLife=WorldFeedbackTestSample(4,2,Sample.Self);NextLife.OwnCombat=&Reborn;
    TestTrue(TEXT("A chain that ended before the next life does not float over it"),
        Only(WorldFeedbackTestObserve(Own,NextLife),EKind::ChainEnd).IsEmpty());
    FLDChainEndView Living;Living.Serial=8;Living.Steps=9;
    Reborn.Chains={Posthumous,Living};
    const FWorldFeedbackTestEvents SecondLife=Only(WorldFeedbackTestObserve(Own,NextLife),EKind::ChainEnd);
    TestTrue(TEXT("A chain of the next life floats once"),SecondLife.Num()==1&&SecondLife[0].Amount==9);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackOutcomeWordsTest,"Lockdown.Rules.WorldFeedback.OutcomeWords",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackOutcomeWordsTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    LDWorldFeedback::FTracker Tracker;
    FLDCombatOwnerView Combat=WorldFeedbackTestBody(3,1,1,1000,50000);
    FLDWorldView Frame=WorldFeedbackTestFrame(3,1,1,1,1.);
    Frame.Units.Add(WorldFeedbackTestUnit(ELDObservedUnitKind::Contender,30000,60000));
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,FGuid::NewGuid());Sample.OwnCombat=&Combat;Sample.Frame=&Frame;
    TestTrue(TEXT("The first sample only primes"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());

    // ST-02: a visible hit its shield took whole changes no health; it floats "吸收" instead of nothing.
    Frame.Revision=2;Frame.SampledAtServerSec=1.1;
    Frame.Units[0].RecentHitId=FGuid::NewGuid();Frame.Units[0].RecentHitAgePlusOneMs=20;Frame.Units[0].HitFlags=LDObservation::ShieldAbsorbed;
    const FWorldFeedbackTestEvents Absorbed=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A visible hit the shield took whole floats the absorb word"),
        WorldFeedbackTestIs(Absorbed,{{EKind::Absorbed,1}})&&!Absorbed[0].bOwn&&LDWorldFeedback::Text(Absorbed[0])==LDTerms::Absorbed);
    Frame.Revision=3;Frame.SampledAtServerSec=1.2;
    TestTrue(TEXT("The same hit floats it only once"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    Frame.Revision=4;Frame.SampledAtServerSec=1.3;Frame.Units[0].RecentHitId=FGuid::NewGuid();Frame.Units[0].Health.CurrentP2=27000;
    TestTrue(TEXT("A hit that also took health shows its damage number, not the absorb word"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::UnitDamage,30}}));
    Frame.Revision=5;Frame.SampledAtServerSec=1.35;Frame.Units[0].RecentHitId=FGuid::NewGuid();Frame.Units[0].Health.CurrentP2=27200;
    TestTrue(TEXT("A hit the shield took whole while the target regenerated under the heal tolerance still floats the absorb word"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Absorbed,1}}));
    Frame.Revision=6;Frame.SampledAtServerSec=1.37;Frame.Units[0].RecentHitId=FGuid::NewGuid();Frame.Units[0].Health.CurrentP2=27170;
    TestTrue(TEXT("A partly shielded hit that still took health is no absorb word, however small the loss"),
        WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());

    // ST-02: a hit nullified by respawn protection floats "免疫" over the own body and over a visible unit.
    Combat.Cues.LastEventCue=LDObservation::EventImmune;Combat.Cues.LastEventCueAtMs=Sample.NowMs-50;
    Frame.Revision=7;Frame.SampledAtServerSec=1.4;Frame.Units[0].EventCue=LDObservation::EventImmune;Frame.Units[0].EventCueAgePlusOneMs=40;
    const FWorldFeedbackTestEvents Immune=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A nullified hit on the own body and on a visible unit floats the immune word"),
        WorldFeedbackTestIs(Immune,{{EKind::Immune,1},{EKind::Immune,1}})&&Immune[0].bOwn&&!Immune[1].bOwn
        &&LDWorldFeedback::Text(Immune[0])==LDTerms::Immune);
    Frame.Revision=8;Frame.SampledAtServerSec=1.45;Frame.Units[0].EventCue=LDObservation::EventResisted;Frame.Units[0].EventCueAgePlusOneMs=10;
    TestTrue(TEXT("Another body event kind on the unit floats its own word"),
        WorldFeedbackTestIs(WorldFeedbackTestObserve(Tracker,Sample),{{EKind::Resisted,1}}));
    // CB-06: a visible body the server moved off stuck ground floats "脱困".
    Frame.Revision=9;Frame.SampledAtServerSec=1.5;Frame.Units[0].EventCue=LDObservation::EventRelocated;Frame.Units[0].EventCueAgePlusOneMs=10;
    const FWorldFeedbackTestEvents Moved=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A relocated visible body floats the unstuck word"),WorldFeedbackTestIs(Moved,{{EKind::Relocated,1}})&&!Moved[0].bOwn
        &&LDWorldFeedback::Text(Moved[0])==LDTerms::Relocated);

    // CB-05: the own basic that lost sight of its target floats "未命中" once.
    Combat.Cues.LastMissAtMs=Sample.NowMs-30;
    const FWorldFeedbackTestEvents Missed=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A missed own basic floats the miss word over the own body"),
        WorldFeedbackTestIs(Missed,{{EKind::Missed,1}})&&Missed[0].bOwn&&LDWorldFeedback::Text(Missed[0])==LDTerms::Missed);
    TestTrue(TEXT("The same miss floats only once"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());

    // CB-02: the own dash an enemy right ahead stopped short floats its word once.
    Combat.Cues.LastDashStoppedAtMs=Sample.NowMs-20;
    const FWorldFeedbackTestEvents Stopped=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A dash clamped to nothing tells the own body why it did not move"),
        WorldFeedbackTestIs(Stopped,{{EKind::DashStopped,1}})&&Stopped[0].bOwn&&LDWorldFeedback::Text(Stopped[0])==LDTerms::DashStopped);
    TestTrue(TEXT("The same stop floats only once"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackOffChromeTest,"Lockdown.Rules.WorldFeedback.OffChrome",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackOffChromeTest::RunTest(const FString& Parameters)
{
    // UI-18: a float on the HUD chrome takes the shortest straight step off it, within its reach; a clear one stays.
    const TArray<FBox2D> Chrome={FBox2D(FVector2D(0.,900.),FVector2D(1920.,1080.))};
    const FVector2D Screen(1920.,1080.);
    TestEqual(TEXT("A float clear of the chrome stays"),LDWorldFeedback::OffChrome(FBox2D(FVector2D(900.,500.),FVector2D(960.,530.)),Chrome,140.,Screen),FVector2D::ZeroVector);
    const FVector2D Up=LDWorldFeedback::OffChrome(FBox2D(FVector2D(900.,890.),FVector2D(960.,920.)),Chrome,140.,Screen);
    TestTrue(TEXT("A float dipping into the bottom band steps up just above it"),Up.X==0.&&Up.Y<0.&&920.+Up.Y<=900.&&Up.Y>-40.);
    TestEqual(TEXT("A float deep inside the chrome stays put rather than leave the screen or step past its reach"),
        LDWorldFeedback::OffChrome(FBox2D(FVector2D(900.,1040.),FVector2D(960.,1070.)),Chrome,60.,Screen),FVector2D::ZeroVector);
    // A neighbour the float does not touch: stepping above the bottom band hits the bar above it, so it steps past both.
    const TArray<FBox2D> Stacked={Chrome[0],FBox2D(FVector2D(0.,850.),FVector2D(1920.,880.))};
    const FVector2D Past=LDWorldFeedback::OffChrome(FBox2D(FVector2D(900.,890.),FVector2D(960.,920.)),Stacked,140.,Screen);
    TestTrue(TEXT("A float steps past a neighbouring bar when the near edge is blocked"),Past.X==0.&&920.+Past.Y<=850.&&Past.Y>=-140.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackIncomingTicksTest,"Lockdown.Rules.WorldFeedback.IncomingTicks",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackIncomingTicksTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    LDWorldFeedback::FTracker Tracker;
    FLDCombatOwnerView Combat=WorldFeedbackTestBody(3,1,1,1000,50000);
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,FGuid::NewGuid());Sample.OwnCombat=&Combat;
    LDCombatCues::PushPeriodicTaken(Combat.Cues,7,500);
    TestTrue(TEXT("The first view only primes, ticks included"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    // 100 points lost: two burn ticks of source 7 (20 + 10), one of source 9 (15) and 55 of direct damage.
    LDCombatCues::PushPeriodicTaken(Combat.Cues,7,2000);LDCombatCues::PushPeriodicTaken(Combat.Cues,9,1500);
    LDCombatCues::PushPeriodicTaken(Combat.Cues,7,1000);
    Combat.Revision=2;Combat.AsOfMs=1100;Combat.HPP2=40000;
    const FWorldFeedbackTestEvents Lost=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("Ticks add up per source and the rest of the drop is the direct damage"),
        WorldFeedbackTestIs(Lost,{{EKind::DamageTaken,30},{EKind::DamageTaken,15},{EKind::DamageTaken,55}})
        &&Lost[0].PeriodicSource==7&&Lost[1].PeriodicSource==9&&Lost[2].PeriodicSource==0);
    Combat.Revision=3;Combat.AsOfMs=1200;Combat.HPP2=39000;
    const FWorldFeedbackTestEvents Direct=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("Rows already read are not counted again"),WorldFeedbackTestIs(Direct,{{EKind::DamageTaken,10}})&&Direct[0].PeriodicSource==0);
    for(int32 Index=0;Index<10;++Index){LDCombatCues::PushPeriodicTaken(Combat.Cues,5,100);}
    Combat.Revision=4;Combat.AsOfMs=1300;Combat.HPP2=38000;
    const FWorldFeedbackTestEvents Burst=WorldFeedbackTestObserve(Tracker,Sample);
    TestTrue(TEXT("A ring that ran past its slots keeps its newest rows"),WorldFeedbackTestIs(Burst,{{EKind::DamageTaken,8},{EKind::DamageTaken,2}}));
    TestTrue(TEXT("A source key is never 0 and stable per source and life"),LDCombatCues::PeriodicSourceKey(FGuid(),FGuid())!=0
        &&LDCombatCues::PeriodicSourceKey(FGuid(1,2,3,4),FGuid(5,6,7,8))==LDCombatCues::PeriodicSourceKey(FGuid(1,2,3,4),FGuid(5,6,7,8)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldFeedbackOwnHitsTest,"Lockdown.Rules.WorldFeedback.OwnHits",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldFeedbackOwnHitsTest::RunTest(const FString& Parameters)
{
    using LDWorldFeedback::EKind;
    LDWorldFeedback::FTracker Tracker;
    FLDCombatOwnerView Combat=WorldFeedbackTestBody(3,1,1,1000,50000);
    const FLDObservedUnitView Rival=WorldFeedbackTestUnit(ELDObservedUnitKind::Contender,50000,60000);
    const FLDObservedUnitView Camp=WorldFeedbackTestUnit(ELDObservedUnitKind::CampMember,30000,30000);
    FLDWorldView Frame=WorldFeedbackTestFrame(3,1,1,1,10.);Frame.Units={Rival,Camp};
    LDWorldFeedback::FSample Sample=WorldFeedbackTestSample(3,1,FGuid::NewGuid());Sample.Frame=&Frame;Sample.OwnCombat=&Combat;
    TestTrue(TEXT("The first frame only primes"),WorldFeedbackTestObserve(Tracker,Sample).IsEmpty());
    // The own body landed a critical hit at 10.090 s; the rival shows a new hit 11 ms before the 10.1 s sample, the camp
    // one 40 ms before it.
    Combat.Cues.LastDealtAtMs=10090;Combat.Cues.LastDealtFlags=LDObservation::Critical;
    Frame.Revision=2;Frame.SampledAtServerSec=10.1;
    Frame.Units[0].Health.CurrentP2=46300;Frame.Units[0].RecentHitId=FGuid::NewGuid();Frame.Units[0].RecentHitAgePlusOneMs=11;
    Frame.Units[0].HitFlags=LDObservation::Critical;
    Frame.Units[1].Health.CurrentP2=29000;Frame.Units[1].RecentHitId=FGuid::NewGuid();Frame.Units[1].RecentHitAgePlusOneMs=41;
    FWorldFeedbackTestEvents Hits;
    for(const LDWorldFeedback::FEvent& Event:WorldFeedbackTestObserve(Tracker,Sample)){if(Event.Kind==EKind::UnitDamage){Hits.Add(Event);}}
    TestTrue(TEXT("Each drop carries its unit's new hit instant and flags"),Hits.Num()==2&&Hits[0].HitAtMs==10090&&Hits[1].HitAtMs==10060
        &&(Hits[0].HitFlags&LDObservation::Critical)!=0);
    TestTrue(TEXT("The hit at an own receipt's instant is the own; another unit's hit at another instant is not"),
        Hits.Num()==2&&Tracker.DealtAt(Hits[0].HitAtMs)&&!Tracker.DealtAt(Hits[1].HitAtMs));
    TestTrue(TEXT("No instant is never the own"),!Tracker.DealtAt(0));
    // Damage over time: the owner-only periodic receipt names the raw hit id; scoped to the unit's handle it is that unit's
    // RecentHitId, so the own tick on one unit is told from another source's tick at the same instant on another.
    const FGuid OwnTick=FGuid::NewGuid(),OtherTick=FGuid::NewGuid();
    LDCombatCues::PushPeriodicDealt(Combat.Cues,OwnTick);
    Combat.Revision=2;
    Frame.Revision=3;Frame.SampledAtServerSec=10.6;
    Frame.Units[0].Health.CurrentP2=45300;Frame.Units[0].RecentHitId=LDObservation::ScopedHitId(Rival.Handle,OwnTick);Frame.Units[0].RecentHitAgePlusOneMs=1;
    Frame.Units[1].Health.CurrentP2=28000;Frame.Units[1].RecentHitId=LDObservation::ScopedHitId(Camp.Handle,OtherTick);Frame.Units[1].RecentHitAgePlusOneMs=1;
    FWorldFeedbackTestEvents Ticks;
    for(const LDWorldFeedback::FEvent& Event:WorldFeedbackTestObserve(Tracker,Sample)){if(Event.Kind==EKind::UnitDamage){Ticks.Add(Event);}}
    TestTrue(TEXT("Each tick carries its unit's scoped hit id"),Ticks.Num()==2&&Ticks[0].HitId==Frame.Units[0].RecentHitId&&Ticks[1].HitId==Frame.Units[1].RecentHitId);
    TestTrue(TEXT("The own periodic receipt marks only the own tick"),Ticks.Num()==2&&Tracker.PeriodicDealtOn(Ticks[0].Handle,Ticks[0].HitId)
        &&!Tracker.PeriodicDealtOn(Ticks[1].Handle,Ticks[1].HitId));
    TestTrue(TEXT("A receipt scoped to another handle never matches"),!Tracker.PeriodicDealtOn(Camp.Handle,Frame.Units[0].RecentHitId));
    TestTrue(TEXT("The 3 s guess is gone: no receipt, no own damage"),Ticks.Num()==2&&!Tracker.DealtAt(Ticks[1].HitAtMs));
    TestEqualSensitive(TEXT("A reaction's first line is its name"),LDWorldFeedback::ReactionCountText(TEXT("发酵"),1),FString(TEXT("发酵")));
    TestEqualSensitive(TEXT("The same reaction again on the target counts up"),LDWorldFeedback::ReactionCountText(TEXT("发酵"),3),FString(TEXT("发酵 ×3")));
    return true;
}
#endif
