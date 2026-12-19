#include "Audio/LDAudioCatalog.h"
#include "Audio/LDAudioCueTracker.h"
#include "Audio/LDAudioFeel.h"
#include "Character/LDActionMotion.h"
#include "Character/LDBasketballMotion.h"
#include "Character/LDHitFeel.h"
#include "Audio/LDAudioTypes.h"
#include "Audio/LDMusicSelection.h"
#include "UI/LDHUDModel.h"
#include "UI/LDWorldFeedback.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDemoContentIds.h"
#include "Framework/LDCaptureTypes.h"
#include "Misc/AutomationTest.h"
#include "Vision/LDViewTypes.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundWave.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "LDTestApprovedFixture.h"
namespace
{
TArray<ELDAudioCue> AudioSample(FLDAudioCueTracker& Tracker,const FLDAudioFrame& Frame)
{
    TArray<ELDAudioCue> Out;Tracker.Observe(Frame,Out);return Out;
}
bool AudioIs(const TArray<ELDAudioCue>& Cues,std::initializer_list<ELDAudioCue> Expected)
{
    return Cues==TArray<ELDAudioCue>(Expected);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAudioCuePublicTest,"Lockdown.Rules.AudioCuePublic",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDAudioCuePublicTest::RunTest(const FString& Parameters)
{
    FLDAudioCueTracker Tracker;
    const FGuid Self=FGuid::NewGuid(),Other=FGuid::NewGuid();
    FLDPublicMatchView Public;Public.Generation=7;Public.Phase=ELDMatchPhase::Development;Public.Timeline.Stage=ELDMatchStage::Field;
    FLDKillFeedView Feed;Feed.Generation=7;
    FLDResultView Result;
    FLDAudioFrame Frame;Frame.Public=&Public;Frame.KillFeed=&Feed;Frame.Result=&Result;Frame.Self=Self;Frame.bClock=true;Frame.NowMs=100000;Frame.LocalSeconds=10;
    TestTrue(TEXT("The first sample of a match only primes"),AudioSample(Tracker,Frame).IsEmpty());

    // The mid-field mini flag: announced, opened, sprayed, contested, won.
    Public.Objectives.SetNum(1);FLDObjectiveView& Objective=Public.Objectives[0];
    Objective.Serial=1;Objective.Kind=ELDObjectiveKind::MiniFlag;Objective.Phase=ELDObjectivePhase::Announced;Frame.LocalSeconds=10.5;
    TestTrue(TEXT("Announcing the objective sounds once"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::ObjectiveAnnounced}));
    TestTrue(TEXT("A held announcement does not repeat"),AudioSample(Tracker,Frame).IsEmpty());
    Objective.Phase=ELDObjectivePhase::Open;Frame.LocalSeconds=11;
    TestTrue(TEXT("Opening the mini flag sounds once"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::CaptureOpened}));
    TestTrue(TEXT("The same public state never repeats a cue"),AudioSample(Tracker,Frame).IsEmpty());
    Objective.Sprayer=Other;Frame.LocalSeconds=12.5;
    TestTrue(TEXT("A new sole sprayer sounds"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::CaptureStarted}));
    Objective.bContested=true;Frame.LocalSeconds=14;
    TestTrue(TEXT("A contest sounds"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::CaptureContested}));
    Objective.bContested=false;Objective.Sprayer=Self;Frame.LocalSeconds=14.4;
    TestTrue(TEXT("A flap inside the repeat limit stays silent"),AudioSample(Tracker,Frame).IsEmpty());
    Frame.LocalSeconds=20;
    TestTrue(TEXT("A limited change is not replayed later"),AudioSample(Tracker,Frame).IsEmpty());
    Objective.Phase=ELDObjectivePhase::Won;Objective.Winner=Self;Frame.LocalSeconds=20.2;
    TestTrue(TEXT("Winning the mini flag sounds even inside the repeat limit"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::CaptureDone}));
    TestTrue(TEXT("The same win does not sound again"),AudioSample(Tracker,Frame).IsEmpty());

    FLDKillNotice Notice;Notice.Serial=1;Notice.Victim=Other;Notice.Killer=Self;Notice.Cause=ELDKillCause::Contender;Notice.OccurredAtMs=Frame.NowMs-500;
    Feed.Notices={Notice};
    TestTrue(TEXT("A fresh public kill notice sounds"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::KillNotice}));
    TestTrue(TEXT("A notice sounds once by serial"),AudioSample(Tracker,Frame).IsEmpty());
    FLDKillNotice Own=Notice;Own.Serial=2;Own.Victim=Self;Own.Killer=Other;Feed.Notices.Add(Own);
    TestTrue(TEXT("The own death sounds the same public kill notice as any other"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::KillNotice}));
    FLDKillNotice Stale=Notice;Stale.Serial=3;Stale.OccurredAtMs=Frame.NowMs-FLDAudioCueTracker::KillNoticeFreshMs-1;Feed.Notices.Add(Stale);
    TestTrue(TEXT("A notice older than its banner stays silent"),AudioSample(Tracker,Frame).IsEmpty());
    FLDKillNotice Camp=Notice;Camp.Serial=4;Camp.Killer.Invalidate();Camp.Cause=ELDKillCause::CampHigh;
    FLDKillNotice Second=Notice;Second.Serial=5;Feed.Notices.Add(Camp);Feed.Notices.Add(Second);
    TestTrue(TEXT("Several fresh notices in one sample are one cue"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::KillNotice}));
    FLDKillNotice Assist=Notice;Assist.Serial=6;Assist.Killer=Other;Assist.Victim=FGuid::NewGuid();Assist.Assisters={Self};Feed.Notices.Add(Assist);
    TestTrue(TEXT("A notice naming the player as an assister adds the own assist"),
        AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::KillNotice,ELDAudioCue::SelfAssist}));
    FLDKillFeedView OldFeed=Feed;OldFeed.Generation=6;FLDKillNotice Late=Notice;Late.Serial=9;OldFeed.Notices={Late};Frame.KillFeed=&OldFeed;
    TestTrue(TEXT("A feed of another match never sounds"),AudioSample(Tracker,Frame).IsEmpty());
    Frame.KillFeed=&Feed;

    Public.Phase=ELDMatchPhase::Results;Public.ResultId=FGuid::NewGuid();
    Result.Generation=7;Result.ResultId=Public.ResultId;Result.ResultSerial=1;Result.Reason=ELDMatchEndReason::ScoreReached;Result.Winner=Self;Result.EndedAtMs=Frame.NowMs;
    TestTrue(TEXT("The own capture win sounds victory once"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::MatchVictory}));
    TestTrue(TEXT("The frozen result does not repeat"),AudioSample(Tracker,Frame).IsEmpty());

    Public.Generation=8;Public.Phase=ELDMatchPhase::Development;Public.ResultId.Invalidate();
    TestTrue(TEXT("A new match primes again"),AudioSample(Tracker,Frame).IsEmpty());
    Public.Phase=ELDMatchPhase::Results;Public.ResultId=FGuid::NewGuid();Result.Generation=8;Result.ResultId=Public.ResultId;Result.Winner=Other;
    Frame.Self.Invalidate();
    TestTrue(TEXT("Victory or defeat waits for the own identity"),AudioSample(Tracker,Frame).IsEmpty());
    Frame.Self=Self;
    TestTrue(TEXT("Another winner sounds defeat"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::MatchDefeat}));
    Public.Generation=9;Public.Phase=ELDMatchPhase::Development;Public.ResultId.Invalidate();AudioSample(Tracker,Frame);
    Public.Phase=ELDMatchPhase::Results;Public.ResultId=FGuid::NewGuid();Result.Generation=9;Result.ResultId=Public.ResultId;
    Result.Reason=ELDMatchEndReason::HostEnded;Result.Winner.Invalidate();
    TestTrue(TEXT("A Host end without winner has its own cue"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::MatchEndedNoWinner}));
    Public.Generation=10;Public.Phase=ELDMatchPhase::Development;Public.ResultId.Invalidate();AudioSample(Tracker,Frame);
    Public.Phase=ELDMatchPhase::Results;Public.ResultId=FGuid::NewGuid();Result.Generation=10;Result.ResultId=Public.ResultId;
    Result.EndedAtMs=Frame.NowMs-FLDAudioCueTracker::ResultFreshMs-1;
    TestTrue(TEXT("A result first seen long after it froze stays silent"),AudioSample(Tracker,Frame).IsEmpty());
    FLDResultView Mismatch=Result;Mismatch.ResultId=FGuid::NewGuid();Frame.Result=&Mismatch;
    TestTrue(TEXT("A result that is not the public match result never sounds"),AudioSample(Tracker,Frame).IsEmpty());
    Frame.KillFeed=nullptr;Frame.Result=nullptr;
    Public.Generation=11;Public.Phase=ELDMatchPhase::CaptureOpen;Public.Timeline.Stage=ELDMatchStage::FinalField;
    Public.Showdown.bStarted=true;Public.Showdown.EndsAtMs=240000;
    Frame.NowMs=119999;
    TestTrue(TEXT("A first final sample never replays old warnings"),AudioSample(Tracker,Frame).IsEmpty());
    Frame.NowMs=150000;
    TestTrue(TEXT("The middle of the final field has no clock warning"),AudioSample(Tracker,Frame).IsEmpty());
    Frame.NowMs=230000;
    TestTrue(TEXT("The final ten seconds warn independently of replication changes"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::FieldEnding,ELDAudioCue::CountdownTick}));
    Public.Phase=ELDMatchPhase::Results;Frame.NowMs=240000;
    TestTrue(TEXT("An ended match never replays objective warnings"),AudioSample(Tracker,Frame).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAudioCueOwnTest,"Lockdown.Rules.AudioCueOwn",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDAudioCueOwnTest::RunTest(const FString& Parameters)
{
    FLDAudioCueTracker Tracker;
    FLDCombatOwnerView Combat;Combat.Generation=3;Combat.Life=1;Combat.bHasBody=true;Combat.Revision=1;Combat.HPP2=50000;Combat.MaxHPP2=50000;
    Combat.Cues.bReleasedBasic=true;Combat.Cues.ReleasedStartedAtMs=200;Combat.Cues.ReleasedAtMs=500;Combat.AsOfMs=500;
    FLDProgressionView Growth;Growth.bValid=true;Growth.Generation=3;Growth.Life=1;Growth.Level=1;
    FLDAudioFrame Frame;Frame.Self=FGuid::NewGuid();Frame.OwnMatch=3;Frame.OwnLife=1;Frame.OwnLifePhase=ELDLifePhase::Alive;
    Frame.OwnCombat=&Combat;Frame.OwnProgression=&Growth;Frame.LocalSeconds=1;
    TestTrue(TEXT("The first own sample only primes, including a basic attack released before it"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=2;Combat.HPP2=45000;Frame.LocalSeconds=2;
    TestTrue(TEXT("Lost own points sound a hit"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::SelfHit}));
    TestTrue(TEXT("The same revision never repeats"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=3;Combat.HPP2=44000;Frame.LocalSeconds=2.1;
    TestTrue(TEXT("Hits inside the repeat limit stay silent"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=4;Combat.MaxHPP2=40000;Combat.HPP2=40000;Frame.LocalSeconds=3;
    TestTrue(TEXT("A clamp from a smaller maximum is not a hit"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=3;Combat.HPP2=1000;Frame.LocalSeconds=4;
    TestTrue(TEXT("An older combat revision is ignored"),AudioSample(Tracker,Frame).IsEmpty());

    // Shield hit sounds come from the resolved own hit, not from a decrease in shield points.
    FLDCombatStatusView Shield;Shield.StatusId=uint8(ELDDemoStatusId::Shield);Shield.ExpiresAtMs=9000;Shield.AmountP2=3000;
    Combat.Revision=5;Combat.HPP2=40000;Combat.ShieldP2=3000;Combat.Statuses={Shield};Combat.AsOfMs=5000;Frame.LocalSeconds=4.5;
    TestTrue(TEXT("Gaining a shield is silent"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=6;Combat.ShieldP2=1000;Combat.Statuses[0].AmountP2=1000;Combat.AsOfMs=5500;Combat.Cues.LastHitAtMs=5500;
    Combat.Cues.LastHitFlags=LDObservation::ShieldAbsorbed;Frame.LocalSeconds=5;
    TestTrue(TEXT("A hit the shield absorbs whole sounds the shield hit"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::SelfShieldHit}));
    Combat.Revision=7;Combat.ShieldP2=500;Combat.Statuses[0].AmountP2=500;Combat.AsOfMs=5550;Combat.Cues.LastHitAtMs=5550;Frame.LocalSeconds=5.1;
    TestTrue(TEXT("Shield hits share the hit repeat limit"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=8;Combat.ShieldP2=0;Combat.Statuses.Reset();Combat.HPP2=36000;Combat.AsOfMs=6000;
    Combat.Cues.LastHitAtMs=6000;Combat.Cues.LastHitFlags=LDObservation::ShieldAbsorbed|LDObservation::ShieldBroken;Frame.LocalSeconds=5.15;
    TestTrue(TEXT("A shield break sounds distinctly even immediately after a shield hit"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::SelfShieldBreak}));
    ++Combat.Revision;Frame.LocalSeconds=6.5;
    TestTrue(TEXT("A republished shield hit does not sound again"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=10;Combat.ShieldP2=2000;Shield.AmountP2=2000;Shield.ExpiresAtMs=7000;Combat.Statuses={Shield};Combat.AsOfMs=6500;Frame.LocalSeconds=7;
    AudioSample(Tracker,Frame);
    Combat.Revision=11;Combat.ShieldP2=0;Combat.Statuses.Reset();Combat.AsOfMs=7000;Frame.LocalSeconds=8;
    TestTrue(TEXT("A shield that runs out at its end is silent"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=12;Combat.ShieldP2=2000;Shield.ExpiresAtMs=9000;Combat.Statuses={Shield};Combat.AsOfMs=7500;Frame.LocalSeconds=9;
    AudioSample(Tracker,Frame);
    Combat.Revision=13;Combat.ShieldP2=0;Combat.Statuses.Reset();Combat.AsOfMs=7600;Frame.LocalSeconds=9.5;
    TestTrue(TEXT("Shield removal without a new hit stays silent"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=14;Combat.ShieldP2=2000;Combat.Statuses={Shield};Combat.AsOfMs=7700;AudioSample(Tracker,Frame);
    Combat.Revision=15;Combat.ShieldP2=0;Combat.Statuses.Reset();Combat.AsOfMs=7800;Combat.Cues.LastHitAtMs=7800;
    Combat.Cues.LastHitFlags=LDObservation::ShieldAbsorbed|LDObservation::ShieldBroken;Frame.LocalSeconds=10;
    TestTrue(TEXT("A shield broken before its end by a hit sounds the break"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::SelfShieldBreak}));

    {
        FLDAudioCueTracker Rapid;
        FLDCombatOwnerView Hit;Hit.Generation=5;Hit.Life=1;Hit.bHasBody=true;Hit.Revision=1;Hit.HPP2=Hit.MaxHPP2=50000;
        FLDAudioFrame Sample;Sample.OwnMatch=5;Sample.OwnLife=1;Sample.OwnLifePhase=ELDLifePhase::Alive;
        Sample.OwnCombat=&Hit;Sample.LocalSeconds=1;
        AudioSample(Rapid,Sample);
        Hit.Revision=2;Hit.AsOfMs=1100;Hit.Cues.LastHitAtMs=1100;
        Hit.Cues.LastHitFlags=LDObservation::ShieldAbsorbed|LDObservation::ShieldBroken;Sample.LocalSeconds=1.1;
        TestTrue(TEXT("The first break sounds"),AudioIs(AudioSample(Rapid,Sample),{ELDAudioCue::SelfShieldBreak}));
        Hit.Revision=3;Hit.AsOfMs=1150;Hit.Cues.LastHitAtMs=1150;Sample.LocalSeconds=1.15;
        TestTrue(TEXT("Repeated breaks within the break limit stay silent"),AudioSample(Rapid,Sample).IsEmpty());
        Hit.Revision=4;Hit.AsOfMs=1400;Hit.Cues.LastHitAtMs=1400;Sample.LocalSeconds=1.4;
        TestTrue(TEXT("A later break sounds again"),AudioIs(AudioSample(Rapid,Sample),{ELDAudioCue::SelfShieldBreak}));
    }
    {
        // Runes: each receipt sounds its kind's cue, a refresh of the same rune too; 掏兜 stacks sound as they rise.
        FLDAudioCueTracker Runes;
        FLDCombatOwnerView View;View.Generation=6;View.Life=1;View.bHasBody=true;View.Revision=1;View.HPP2=View.MaxHPP2=50000;
        View.Cues.LastRuneAtMs=500;View.Cues.LastRuneKind=1;
        FLDAudioFrame Sample;Sample.OwnMatch=6;Sample.OwnLife=1;Sample.OwnLifePhase=ELDLifePhase::Alive;Sample.OwnCombat=&View;Sample.LocalSeconds=1;
        TestTrue(TEXT("A rune taken before the life's first view primes silently"),AudioSample(Runes,Sample).IsEmpty());
        View.Revision=2;View.AsOfMs=1000;View.Cues.LastRuneAtMs=1000;View.Cues.LastRuneKind=4;
        TestTrue(TEXT("A shield rune sounds its own cue"),AudioIs(AudioSample(Runes,Sample),{ELDAudioCue::RuneShield}));
        View.Revision=3;View.AsOfMs=1100;
        TestTrue(TEXT("The same receipt sounds once"),AudioSample(Runes,Sample).IsEmpty());
        View.Revision=4;View.AsOfMs=2000;View.Cues.LastRuneAtMs=2000;
        TestTrue(TEXT("Refreshing the same rune sounds again"),AudioIs(AudioSample(Runes,Sample),{ELDAudioCue::RuneShield}));
        const FGuid Carrier=FGuid::NewGuid();
        View.Revision=5;View.AsOfMs=2100;View.PickpocketTarget=Carrier;View.PickpocketStacks=1;
        TestTrue(TEXT("A first 掏兜 stack on a carrier sounds"),AudioIs(AudioSample(Runes,Sample),{ELDAudioCue::MilestonePickStack}));
        View.Revision=6;View.AsOfMs=2200;View.PickpocketStacks=2;
        TestTrue(TEXT("The next stack sounds"),AudioIs(AudioSample(Runes,Sample),{ELDAudioCue::MilestonePickStack}));
        View.Revision=7;View.AsOfMs=2300;View.PickpocketTarget=FGuid();View.PickpocketStacks=0;View.KnockedCount=1;
        TestTrue(TEXT("The knock-off leaves the stack cue to MilestonePickKnock"),AudioSample(Runes,Sample).IsEmpty());
    }

    // Own releases sound at the body's presented release (LDAudioFeel), never from the projection sample.
    Combat.Revision=16;Combat.Cues.ReleasedStartedAtMs=7700;Combat.Cues.ReleasedAtMs=8000;Combat.AsOfMs=8000;Frame.LocalSeconds=10.5;
    TestTrue(TEXT("A released own basic attack is left to the body presentation"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=19;Combat.Cues.bReleasedBasic=false;Combat.Cues.ReleasedStartedAtMs=8700;Combat.Cues.ReleasedAtMs=9000;Combat.AsOfMs=9000;Frame.LocalSeconds=11.2;
    TestTrue(TEXT("A released own skill is left to the body presentation"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=20;Combat.Cues.bReleasedBasic=true;Frame.LocalSeconds=11.5;

    Growth.Level=2;
    TestTrue(TEXT("A level up sounds once"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::LevelUp}));
    TestTrue(TEXT("The same level stays silent"),AudioSample(Tracker,Frame).IsEmpty());

    Combat.Revision=21;Combat.HPP2=0;Combat.AsOfMs=9100;Combat.Cues.LastHitAtMs=9100;
    Combat.Cues.LastHitFlags=LDObservation::ShieldAbsorbed|LDObservation::ShieldBroken;Frame.LocalSeconds=12;
    TestTrue(TEXT("A lethal shield hit waits for the death cue even if the life phase is delayed"),AudioSample(Tracker,Frame).IsEmpty());
    Frame.OwnLifePhase=ELDLifePhase::Dead;
    TestTrue(TEXT("The own death has no owner cue (the public kill notice sounds it)"),AudioSample(Tracker,Frame).IsEmpty());
    TestTrue(TEXT("Waiting dead stays silent"),AudioSample(Tracker,Frame).IsEmpty());
    Frame.OwnLife=2;Frame.OwnLifePhase=ELDLifePhase::Alive;
    TestTrue(TEXT("The next life sounds a respawn; the old life's view cannot hit"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::SelfRespawn}));
    Combat.Life=2;Combat.Revision=1;Combat.HPP2=50000;Combat.MaxHPP2=50000;Combat.Cues.ReleasedStartedAtMs=9700;Combat.Cues.ReleasedAtMs=10000;Combat.AsOfMs=10000;
    TestTrue(TEXT("A new life's first combat view primes, including its release"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Life=1;Combat.Revision=20;Combat.Cues.ReleasedAtMs=11000;
    TestTrue(TEXT("A release in the old life's view stays silent"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Life=2;Combat.Revision=2;Combat.Cues.ReleasedStartedAtMs=10700;Combat.Cues.ReleasedAtMs=11000;Combat.AsOfMs=11000;
    TestTrue(TEXT("The new life's own basic attack is left to the body presentation"),AudioSample(Tracker,Frame).IsEmpty());
    Frame.OwnMatch=4;Frame.OwnLife=1;Combat.Generation=4;Combat.Life=1;Growth.Generation=4;Growth.Level=1;
    TestTrue(TEXT("A new match never sounds a respawn or level"),AudioSample(Tracker,Frame).IsEmpty());

    TArray<ELDAudioCue> Out;
    FLDCombatActionReceipt Cast;Cast.Generation=4;Cast.Life=1;Cast.Origin=ELDCombatRequestOrigin::Direct;Cast.DirectSequence=10;Cast.Entry=ELDCombatEntry::Q;
    Cast.Phase=ELDCombatPhase::Accepted;Cast.Reject=ELDCombatReject::None;
    Tracker.ObserveCombatReceipt(Cast,4,1,Out);TestTrue(TEXT("An accepted windup is not a cast yet"),Out.IsEmpty());
    Cast.Phase=ELDCombatPhase::Finished;Tracker.ObserveCombatReceipt(Cast,4,1,Out);
    TestTrue(TEXT("The released own active is left to its presented release"),Out.IsEmpty());
    Out.Reset();Tracker.ObserveCombatReceipt(Cast,4,1,Out);TestTrue(TEXT("A repeated receipt stays silent"),Out.IsEmpty());
    FLDCombatActionReceipt Basic=Cast;Basic.DirectSequence=11;Basic.Entry=ELDCombatEntry::Basic;Tracker.ObserveCombatReceipt(Basic,4,1,Out);
    FLDCombatActionReceipt Refused=Cast;Refused.DirectSequence=12;Refused.Entry=ELDCombatEntry::W;Refused.Phase=ELDCombatPhase::Rejected;Refused.Reject=ELDCombatReject::Cooldown;
    Tracker.ObserveCombatReceipt(Refused,4,1,Out);
    FLDCombatActionReceipt Stopped=Cast;Stopped.DirectSequence=13;Stopped.Reject=ELDCombatReject::Cancelled;Tracker.ObserveCombatReceipt(Stopped,4,1,Out);
    FLDCombatActionReceipt OldLife=Cast;OldLife.DirectSequence=14;OldLife.Generation=3;Tracker.ObserveCombatReceipt(OldLife,4,1,Out);
    OldLife.Generation=4;OldLife.Life=2;Tracker.ObserveCombatReceipt(OldLife,4,1,Out);
    TestTrue(TEXT("Basic attacks, refusals, cancels and receipts of another match or life stay silent"),Out.IsEmpty());
    FLDCombatActionReceipt Dash=Cast;Dash.DirectSequence=15;Dash.Entry=ELDCombatEntry::Dash;
    Dash.Phase=ELDCombatPhase::Accepted;Tracker.ObserveCombatReceipt(Dash,4,1,Out);
    TestTrue(TEXT("A dash windup does not sound as a release"),Out.IsEmpty());
    Dash.Phase=ELDCombatPhase::Released;Tracker.ObserveCombatReceipt(Dash,4,1,Out);
    TestTrue(TEXT("The innate dash uses its own release cue"),AudioIs(Out,{ELDAudioCue::SelfDash}));
    Out.Reset();Dash.Phase=ELDCombatPhase::Finished;Tracker.ObserveCombatReceipt(Dash,4,1,Out);
    TestTrue(TEXT("The same dash's finished receipt does not replay the cue"),Out.IsEmpty());
    Dash.DirectSequence=16;Dash.Reject=ELDCombatReject::Cooldown;Dash.Phase=ELDCombatPhase::Rejected;
    Tracker.ObserveCombatReceipt(Dash,4,1,Out);
    Dash.DirectSequence=17;Dash.Reject=ELDCombatReject::None;Dash.Phase=ELDCombatPhase::Finished;Dash.Life=2;
    Tracker.ObserveCombatReceipt(Dash,4,1,Out);
    TestTrue(TEXT("A refused dash and a dash from another life stay silent"),Out.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAudioFeelSyncTest,"Lockdown.Rules.AudioFeelSync",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDAudioFeelSyncTest::RunTest(const FString& Parameters)
{
    // A swing's whoosh pre-roll peaks on the release frame (at most 40 ms) and never starts before 80 % of the windup, so a
    // predicted swing held at 75 % of its windup stays silent until the authority confirms it.
    for(const float Windup:{.06f,.1f,.18f,.25f,.5f})
    {
        const float PreRoll=LDAudioFeel::SwingPreRollSeconds(Windup);
        TestTrue(FString::Printf(TEXT("Windup %.2f s: pre-roll within 40 ms"),Windup),PreRoll>=0.f&&PreRoll<=.04f+KINDA_SMALL_NUMBER);
        TestTrue(FString::Printf(TEXT("Windup %.2f s: the whoosh starts after the predicted hold"),Windup),
            Windup-PreRoll>LDHitFeel::SwingHoldFraction*Windup);
    }
    TestTrue(TEXT("Only the interface cues use the UI bus"),ULDAudioCatalog::BusOf(ELDAudioCue::UIClick)==ELDAudioBus::UI
        &&ULDAudioCatalog::BusOf(ELDAudioCue::UIAddPoint)==ELDAudioBus::UI&&ULDAudioCatalog::BusOf(ELDAudioCue::UILobbyJoin)==ELDAudioBus::UI
        &&ULDAudioCatalog::BusOf(ELDAudioCue::MilestoneTier1)==ELDAudioBus::Sfx&&ULDAudioCatalog::BusOf(ELDAudioCue::HitBasic)==ELDAudioBus::Sfx
        &&ULDAudioCatalog::BusOf(ELDAudioCue::MatchVictory)==ELDAudioBus::Sfx&&ULDAudioCatalog::BusOf(ELDAudioCue::KillNotice)==ELDAudioBus::Sfx);
    for(int32 Bus=0;Bus<LDAudio::BusCount;++Bus)
    {
        ELDAudioBus Parsed=ELDAudioBus::Count;
        TestTrue(TEXT("Every bus id round-trips"),LDAudio::ParseBusId(LDAudio::BusId(ELDAudioBus(Bus)),Parsed)&&Parsed==ELDAudioBus(Bus));
    }
    ELDAudioBus Parsed=ELDAudioBus::Count;
    TestFalse(TEXT("Bus ids are case-sensitive"),LDAudio::ParseBusId(TEXT("sfx"),Parsed));

    // A creation's appear and natural end: designed looks sound, another's flight whizzes into view, the own one does not
    // (its release already sounded), and a thrown object at rest lands.
    using ELook=ELDObservedProjectileLook;
    TestTrue(TEXT("Shards, a fire area, a bag and flyers sound as they appear"),LDAudioFeel::CreationEdgeCue(true,ELook::ShardBurst,false)==ELDAudioCue::ShardBurst
        &&LDAudioFeel::CreationEdgeCue(false,ELook::AreaFire,false)==ELDAudioCue::AreaIgnite&&LDAudioFeel::CreationEdgeCue(false,ELook::Bag,false)==ELDAudioCue::BagLand
        &&LDAudioFeel::CreationEdgeCue(true,ELook::FlyerArmed,false)==ELDAudioCue::FlyerArmed);
    TestTrue(TEXT("Another's flight passes; the own does not"),LDAudioFeel::CreationEdgeCue(false,ELook::Chalk,false)==ELDAudioCue::FlightPass
        &&LDAudioFeel::CreationEdgeCue(true,ELook::Chalk,false)==ELDAudioCue::None);
    TestTrue(TEXT("A thrown object at rest lands; a fist wind and a burst end silently"),LDAudioFeel::CreationEdgeCue(true,ELook::BookShadow,true)==ELDAudioCue::DropLand
        &&LDAudioFeel::CreationEdgeCue(false,ELook::Sock,true)==ELDAudioCue::DropLand&&LDAudioFeel::CreationEdgeCue(false,ELook::FistWind,true)==ELDAudioCue::None
        &&LDAudioFeel::CreationEdgeCue(false,ELook::ShardBurst,true)==ELDAudioCue::None);
    TestTrue(TEXT("A creation burst keeps its own blast"),LDAudioFeel::CreationEdgeCue(false,ELook::CreationBurst,false)==ELDAudioCue::None);
    // A directional skill flight's speed look (LDObservation::FlightTierOf): a fast flight whistles, a supersonic one whistles
    // higher and booms; standard and heavy flights add nothing.
    {
        const LDAudioFeel::FFlightTierVoice Standard=LDAudioFeel::FlightTierVoiceOf(0),Heavy=LDAudioFeel::FlightTierVoiceOf(1),
            Fast=LDAudioFeel::FlightTierVoiceOf(2),Supersonic=LDAudioFeel::FlightTierVoiceOf(3);
        TestTrue(TEXT("Standard and heavy flights stay silent"),Standard.Whistle==ELDAudioCue::None&&Standard.Boom==ELDAudioCue::None
            &&Heavy.Whistle==ELDAudioCue::None&&Heavy.Boom==ELDAudioCue::None);
        TestTrue(TEXT("A fast flight whistles above the plain pass"),Fast.Whistle==ELDAudioCue::FlightPass&&Fast.WhistlePitch>1.f&&Fast.Boom==ELDAudioCue::None);
        TestTrue(TEXT("A supersonic flight whistles higher and booms low"),Supersonic.Whistle==ELDAudioCue::FlightPass
            &&Supersonic.WhistlePitch>Fast.WhistlePitch&&Supersonic.Boom!=ELDAudioCue::None&&Supersonic.BoomPitch<1.f);
    }

    // The match start: only the first field segment after the opening rest, never replayed for a late joiner.
    {
        FLDPublicMatchView Public;Public.Generation=3;Public.Phase=ELDMatchPhase::Rest;Public.Timeline.Stage=ELDMatchStage::Rest;Public.Timeline.RestIndex=0;
        FLDAudioFrame Frame;Frame.Public=&Public;
        FLDAudioCueTracker Tracker;
        TestTrue(TEXT("The opening rest primes silently"),AudioSample(Tracker,Frame).IsEmpty());
        Public.Phase=ELDMatchPhase::Development;Public.Timeline.Stage=ELDMatchStage::Field;Public.Timeline.FieldSegment=0;
        TestTrue(TEXT("The first field segment starts the match"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::MatchStart}));
        TestTrue(TEXT("The same segment never repeats it"),AudioSample(Tracker,Frame).IsEmpty());
        Public.Phase=ELDMatchPhase::Rest;Public.Timeline.Stage=ELDMatchStage::Rest;Public.Timeline.RestIndex=1;AudioSample(Tracker,Frame);
        Public.Phase=ELDMatchPhase::Development;Public.Timeline.Stage=ELDMatchStage::Field;Public.Timeline.FieldSegment=1;
        TestTrue(TEXT("A later field segment is not a match start"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::FieldStart}));
        FLDAudioCueTracker Late;Public.Phase=ELDMatchPhase::Rest;Public.Timeline.Stage=ELDMatchStage::Rest;Public.Timeline.RestIndex=2;
        TestTrue(TEXT("A late joiner primes in a mid-match rest"),AudioSample(Late,Frame).IsEmpty());
        Public.Phase=ELDMatchPhase::Development;Public.Timeline.Stage=ELDMatchStage::Field;Public.Timeline.FieldSegment=2;
        TestTrue(TEXT("A late joiner hears the segment start, never a match start"),AudioIs(AudioSample(Late,Frame),{ELDAudioCue::FieldStart}));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDActionMotionFamiliesTest,"Lockdown.Rules.ActionMotionFamilies",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDActionMotionFamiliesTest::RunTest(const FString& Parameters)
{
    using LDActionMotion::EFamily;
    TestTrue(TEXT("The combo reads jab, cross, finisher"),LDActionMotion::FamilyOf(true,1,0)==EFamily::Jab
        &&LDActionMotion::FamilyOf(true,2,0)==EFamily::Cross&&LDActionMotion::FamilyOf(true,3,0)==EFamily::Finisher
        &&LDActionMotion::FamilyOf(true,0,0)==EFamily::Jab);
    // A cast's delivery (FLDObservedCastView::Delivery, 1 + the target mode) picks its family.
    const auto DeliveryOf=[](ELDDemoTargetMode Mode){return uint8(uint8(Mode)+1);};
    TestTrue(TEXT("Casts take the family of their delivery"),
        LDActionMotion::FamilyOf(false,0,DeliveryOf(ELDDemoTargetMode::DirectionProjectile))==EFamily::OneHandThrow
        &&LDActionMotion::FamilyOf(false,0,DeliveryOf(ELDDemoTargetMode::Unit))==EFamily::OneHandThrow
        &&LDActionMotion::FamilyOf(false,0,DeliveryOf(ELDDemoTargetMode::GroundPoint))==EFamily::HeavySlam
        &&LDActionMotion::FamilyOf(false,0,DeliveryOf(ELDDemoTargetMode::Self))==EFamily::Ready);
    for(const uint8 Delivery:{DeliveryOf(ELDDemoTargetMode::DirectionLine),DeliveryOf(ELDDemoTargetMode::DirectionCone),uint8(0)})
    {TestTrue(TEXT("Lines, cones and an unknown cast set with both hands"),LDActionMotion::FamilyOf(false,0,Delivery)==EFamily::TwoHandShot);}
    for(int32 F=0;F<=int32(EFamily::Ready);++F)
    {
        const LDActionMotion::FBlend Standing=LDActionMotion::BlendOf(EFamily(F),false),Moving=LDActionMotion::BlendOf(EFamily(F),true);
        TestTrue(FString::Printf(TEXT("%s blends within 0..1 and drives something"),LDActionMotion::FamilyName(EFamily(F))),
            Standing.Full>=0&&Standing.Full<=1&&Standing.Upper>=0&&Standing.Upper<=1&&Standing.Full+Standing.Upper>0);
        TestEqual(FString::Printf(TEXT("%s never drives the legs while moving"),LDActionMotion::FamilyName(EFamily(F))),Moving.Full,0.f);
    }
    // The strike shape turns at the authoritative release and is at rest outside the action.
    for(const EFamily F:{EFamily::Jab,EFamily::Cross,EFamily::Finisher})
    {
        const LDActionMotion::FShape Before=LDActionMotion::ShapeOf(F,-.01f,.18f),After=LDActionMotion::ShapeOf(F,.18f+LDActionMotion::SettleSeconds+.01f,.18f);
        TestTrue(FString::Printf(TEXT("%s rests outside the strike"),LDActionMotion::FamilyName(F)),Before.YawDeg==0&&Before.SideCm==0&&After.YawDeg==0&&After.SideCm==0);
    }
    const LDActionMotion::FShape JabRelease=LDActionMotion::ShapeOf(EFamily::Jab,.18f,.18f),CrossRelease=LDActionMotion::ShapeOf(EFamily::Cross,.18f,.18f);
    const LDActionMotion::FShape JabWind=LDActionMotion::ShapeOf(EFamily::Jab,.126f,.18f),CrossWind=LDActionMotion::ShapeOf(EFamily::Cross,.126f,.18f);
    TestTrue(TEXT("Jab and cross wind and snap in opposite directions"),JabRelease.YawDeg<0&&CrossRelease.YawDeg>0&&JabWind.YawDeg>0&&CrossWind.YawDeg<0
        &&FMath::Abs(CrossRelease.YawDeg)>FMath::Abs(JabRelease.YawDeg)&&CrossRelease.SideCm>0&&JabRelease.SideCm==0);
    TestTrue(TEXT("The finisher drives in hardest"),LDActionMotion::ShapeOf(EFamily::Finisher,.18f,.18f).LungeScale>CrossRelease.LungeScale);
    // S1: the slam crouches squashed through its load, springs up stretched to the release, lands squashed and settles.
    {
        const float I=.4f;
        const LDActionMotion::FShape Load=LDActionMotion::ShapeOf(EFamily::HeavySlam,.5f*I,I),Spring=LDActionMotion::ShapeOf(EFamily::HeavySlam,I,I),
            Land=LDActionMotion::ShapeOf(EFamily::HeavySlam,I+.1f,I),Rest=LDActionMotion::ShapeOf(EFamily::HeavySlam,I+LDActionMotion::SettleSeconds+.01f,I);
        TestTrue(TEXT("The slam loads low and squashed"),Load.ZCm<0.f&&Load.ScaleZ<1.f&&Load.ScaleXY>1.f);
        TestTrue(TEXT("and is up and stretched at the release"),FMath::IsNearlyEqual(Spring.ZCm,16.f)&&Spring.ScaleZ>1.f&&Spring.ScaleXY<1.f);
        TestTrue(TEXT("It lands squashed wide"),Land.ScaleXY>1.f&&Land.ScaleZ<1.f&&FMath::IsNearlyZero(Land.ZCm,1.f));
        TestTrue(TEXT("and rests after its settle"),Rest.ZCm==0.f&&Rest.ScaleXY==1.f&&Rest.ScaleZ==1.f);
        TestTrue(TEXT("Other families never squash"),LDActionMotion::ShapeOf(EFamily::Jab,.18f,.18f).ScaleZ==1.f);
    }
    // An instant cast still shows its gesture: the release lands on the impact and the follow-through plays at FollowRate;
    // a basic's windup (warp under MaxWarp) keeps its own scale.
    {
        FLDBasketballActionClip Clip;Clip.Start=0.f;Clip.Release=.7f;Clip.End=2.3f;
        TestTrue(TEXT("An instant cast releases at once and follows through at the follow rate"),
            FMath::IsNearlyEqual(LDBasketballMotion::SampleTime(Clip,.001f,.001f),Clip.Release,1e-4f)
            &&FMath::IsNearlyEqual(LDBasketballMotion::SampleTime(Clip,.501f,.001f),Clip.Release+LDBasketballMotion::FollowRate*.5f,1e-3f)
            &&FMath::IsNearlyEqual(LDBasketballMotion::Duration(Clip,.001f),.001f+(Clip.End-Clip.Release)/LDBasketballMotion::FollowRate,1e-4f));
        TestTrue(TEXT("A basic windup keeps its warp after the release"),
            FMath::IsNearlyEqual(LDBasketballMotion::SampleTime(Clip,.28f,.18f),Clip.Release+.1f*(.7f/.18f),1e-3f));
    }
    TestTrue(TEXT("The finisher shifts the whole body, the jab only the upper body"),
        LDActionMotion::BlendOf(EFamily::Finisher,false).Full==1.f&&LDActionMotion::BlendOf(EFamily::Jab,false).Full==0.f
        &&LDActionMotion::BlendOf(EFamily::Cross,false).Upper>LDActionMotion::BlendOf(EFamily::Jab,false).Upper);
    // Delivery motions of their own: a landing keeps its family motion; every own clip releases inside its window.
    TestNull(TEXT("A landing keeps its family motion"),LDActionMotion::OwnMotionOf(DeliveryOf(ELDDemoTargetMode::GroundPoint)));
    TestNull(TEXT("No cast, no own motion"),LDActionMotion::OwnMotionOf(0));
    int32 Own=0;
    for(int32 Delivery=0;Delivery<256;++Delivery)
    {
        if(const LDActionMotion::FOwnMotion* Motion=LDActionMotion::OwnMotionOf(uint8(Delivery)))
        {
            ++Own;
            TestTrue(FString::Printf(TEXT("Own motion %s releases between its start and end"),Motion->Clip),
                Motion->Start>=0.f&&Motion->Start<Motion->Release&&Motion->Release<Motion->End);
        }
    }
    TestEqual(TEXT("The targeted, flight and self deliveries have a motion of their own"),Own,3);
    TestTrue(TEXT("An own motion drives the whole body standing and keeps a moving body's legs running"),
        LDActionMotion::OwnBlendOf(false).Full==1.f&&LDActionMotion::OwnBlendOf(true).Full==0.f&&LDActionMotion::OwnBlendOf(true).Upper==1.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAudioCueMatchEventsTest,"Lockdown.Rules.AudioCueMatchEvents",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDAudioCueMatchEventsTest::RunTest(const FString& Parameters)
{
    FLDAudioCueTracker Tracker;
    const FGuid Self=FGuid::NewGuid(),Other=FGuid::NewGuid();
    FLDPublicMatchView Public;Public.Generation=3;Public.Phase=ELDMatchPhase::Rest;
    Public.Timeline.Stage=ELDMatchStage::Rest;Public.Timeline.RestIndex=0;Public.Timeline.Step=ELDRestStep::Build;
    FLDAudioFrame Frame;Frame.Public=&Public;Frame.Self=Self;Frame.bClock=true;Frame.NowMs=10000;Frame.LocalSeconds=1;
    const auto Is=[&](std::initializer_list<ELDAudioCue> Expected){return AudioIs(AudioSample(Tracker,Frame),Expected);};
    const auto Silent=[&](){return AudioSample(Tracker,Frame).IsEmpty();};
    TestTrue(TEXT("The first sample of a match only primes"),Silent());

    // The return countdown ticks on each of its last whole seconds; a paused countdown stays silent.
    Public.Timeline.Step=ELDRestStep::Return;Public.Timeline.StepEndsAtMs=15000;Frame.NowMs=11000;
    TestTrue(TEXT("The return step itself has no cue"),Silent());
    Frame.NowMs=12000;TestTrue(TEXT("Three seconds left ticks"),Is({ELDAudioCue::CountdownTick}));
    Frame.NowMs=12500;TestTrue(TEXT("Between ticks is silent"),Silent());
    Public.Timeline.bCountdownPaused=true;Frame.NowMs=13200;TestTrue(TEXT("A paused countdown does not tick"),Silent());
    Public.Timeline.bCountdownPaused=false;Frame.NowMs=14000;TestTrue(TEXT("The last second ticks"),Is({ELDAudioCue::CountdownTick}));

    // The first field segment is the match start; a segment warns before it ends.
    Public.Phase=ELDMatchPhase::Development;Public.Timeline.Stage=ELDMatchStage::Field;Public.Timeline.FieldSegment=0;
    Public.Timeline.Step=ELDRestStep::None;Public.Timeline.StepEndsAtMs=200000;Frame.NowMs=15000;
    TestTrue(TEXT("The first segment starting is the match start"),Is({ELDAudioCue::MatchStart}));
    Frame.NowMs=189999;TestTrue(TEXT("The middle of a segment is silent"),Silent());
    Frame.NowMs=190000;TestTrue(TEXT("A segment warns before it ends with its first countdown tick"),Is({ELDAudioCue::FieldEnding,ELDAudioCue::CountdownTick}));
    Frame.NowMs=190500;TestTrue(TEXT("Between field countdown ticks is silent"),Silent());
    Frame.NowMs=191000;TestTrue(TEXT("The field countdown ticks each second"),Is({ELDAudioCue::CountdownTick}));
    Frame.NowMs=193500;TestTrue(TEXT("Seconds crossed between two samples tick once"),Is({ELDAudioCue::CountdownTick}));

    // Field events, each once.
    Public.Airdrop.Serial=1;Public.Airdrop.Phase=ELDAirdropPhase::Announced;
    FLDFieldMarkerView Marker;Marker.Segment=1;Marker.CampId=TEXT("camp_a");Marker.Phase=ELDFieldMarkerPhase::Revealed;Public.Markers={Marker};
    TestTrue(TEXT("An announced drop and a revealed marker sound together"),Is({ELDAudioCue::AirdropAnnounce,ELDAudioCue::CampMarked}));
    TestTrue(TEXT("Field events do not repeat"),Silent());
    Public.Airdrop.Phase=ELDAirdropPhase::Landed;TestTrue(TEXT("The drop landing sounds"),Is({ELDAudioCue::AirdropLand}));
    Public.Airdrop.Phase=ELDAirdropPhase::Claimed;Public.Markers[0].Phase=ELDFieldMarkerPhase::Claimed;
    TestTrue(TEXT("A claimed drop and a first clear sound"),Is({ELDAudioCue::AirdropClaim,ELDAudioCue::CampFirstClear}));
    Public.Markers[0].Phase=ELDFieldMarkerPhase::Expired;Public.Airdrop.Phase=ELDAirdropPhase::Expired;
    TestTrue(TEXT("Expiry is silent"),Silent());
    FLDLockerView Locker;Locker.AnchorId=TEXT("locker_a");Public.Lockers={Locker};
    TestTrue(TEXT("A locker appearing has no cue"),Silent());
    Public.Lockers.Empty();TestTrue(TEXT("An unheld locker leaving simply expired"),Silent());
    Public.Lockers={Locker};AudioSample(Tracker,Frame);
    Public.Lockers[0].bChanneling=true;TestTrue(TEXT("Holding a locker has no cue"),Silent());
    Public.Lockers.Empty();TestTrue(TEXT("A held locker that is gone was opened"),Is({ELDAudioCue::LockerOpen}));
    // Phase 2B 冷区肥柜: the F2 cold-zone locker coming out sounds the camp marker's reveal sting once.
    FLDLockerView Cold;Cold.AnchorId=TEXT("locker_cold");Cold.bCold=true;Public.Lockers={Cold};
    TestTrue(TEXT("The cold-zone locker appearing sounds"),Is({ELDAudioCue::CampMarked}));
    TestTrue(TEXT("The cold-zone locker standing is silent"),Silent());
    Public.Lockers.Empty();TestTrue(TEXT("An unheld cold-zone locker leaving is silent"),Silent());
    Public.Leader.Leader=Other;TestTrue(TEXT("Another contender named on hot search"),Is({ELDAudioCue::HotSearchNew}));
    TestTrue(TEXT("The same leader refreshed is silent"),Silent());
    Public.Leader.Leader=Self;TestTrue(TEXT("The own naming on hot search has its own cue"),Is({ELDAudioCue::HotSearchSelf}));
    Public.Boss.Phase=ELDBossPhase::Pending;TestTrue(TEXT("A pending boss is silent"),Silent());
    Public.Boss.Phase=ELDBossPhase::Alive;TestTrue(TEXT("The boss appearing sounds"),Is({ELDAudioCue::BossAppear}));
    Public.Boss.Phase=ELDBossPhase::Down;TestTrue(TEXT("The boss killed sounds"),Is({ELDAudioCue::BossDown}));

    // A rest and the next segment.
    Public.Phase=ELDMatchPhase::Rest;Public.Timeline.Stage=ELDMatchStage::Rest;Public.Timeline.RestIndex=1;Public.Timeline.Step=ELDRestStep::Build;
    TestTrue(TEXT("A rest starting sounds"),Is({ELDAudioCue::RestStart}));
    Public.Phase=ELDMatchPhase::Development;Public.Timeline.Stage=ELDMatchStage::Field;Public.Timeline.FieldSegment=1;Public.Timeline.Step=ELDRestStep::None;
    TestTrue(TEXT("A later segment has its own start"),Is({ELDAudioCue::FieldStart}));

    // Turf Rush.
    Public.Phase=ELDMatchPhase::CaptureOpen;Public.Timeline.Stage=ELDMatchStage::FinalField;Public.Timeline.FieldSegment=3;
    Public.Showdown.bStarted=true;Public.Showdown.WinScore=3;Public.Showdown.EndsAtMs=900000;
    Public.CircleState=ELDCircleState::NotOpen;
    FLDTurfScoreView Mine;Mine.Contender=Self;Mine.Score=1;FLDTurfScoreView Theirs;Theirs.Contender=Other;Theirs.Score=2;Public.Scores={Mine,Theirs};
    TestTrue(TEXT("Entering the final field sounds its start"),Is({ELDAudioCue::FieldStart}));
    Public.CircleState=ELDCircleState::Empty;
    TestTrue(TEXT("The turf opening sounds once"),Is({ELDAudioCue::TurfUnlock}));
    FLDSprayView OwnSpray;OwnSpray.Contender=Self;OwnSpray.bRunning=true;OwnSpray.SinceMs=95000;
    FLDSprayView OtherSpray;OtherSpray.Contender=Other;OtherSpray.bRunning=true;OtherSpray.SinceMs=96000;
    Frame.LocalSeconds=30;Public.CircleState=ELDCircleState::Spraying;Public.Sprays={OwnSpray};
    TestTrue(TEXT("A first running spray sounds the spray start"),Is({ELDAudioCue::CaptureStarted}));
    Frame.LocalSeconds=32;Public.Sprays={OwnSpray,OtherSpray};
    TestTrue(TEXT("A second running spray sounds a contest"),Is({ELDAudioCue::CaptureContested}));
    Frame.LocalSeconds=34;Public.Sprays[1].bRunning=false;Public.Sprays[1].KeptMs=1200;
    TestTrue(TEXT("A spray held by a zone has no cue"),Silent());
    FLDEmblemView Emblem;Emblem.Serial=1;Emblem.Carrier=Self;Public.Emblems={Emblem};
    Public.CircleState=ELDCircleState::Closed;Public.Sprays.Reset();
    TestTrue(TEXT("A full spray sounds the turf taken and the emblem in the sprayer's hand"),Is({ELDAudioCue::TurfCaptured,ELDAudioCue::BadgeProduced}));
    Public.Emblems[0].DeliverDueAtMs=500000;TestTrue(TEXT("A delivery read starting sounds"),Is({ELDAudioCue::DeliverStart}));
    Public.Emblems[0].DeliverDueAtMs=0;Public.Emblems[0].bDeliverHeld=true;
    TestTrue(TEXT("Holding delivery brakes with ice, never a break (Phase 2F)"),Is({ELDAudioCue::GroundIceStart}));
    Public.Emblems[0].bDeliverHeld=false;Public.Emblems[0].DeliverDueAtMs=501000;
    TestTrue(TEXT("Resuming delivery is not a new start"),Silent());
    Public.Emblems[0].DeliverDueAtMs=0;TestTrue(TEXT("A broken delivery read shatters (Phase 2F)"),Is({ELDAudioCue::ReactionShatter}));
    Public.Emblems[0].Carrier.Invalidate();TestTrue(TEXT("A dropped emblem sounds"),Is({ELDAudioCue::BadgeDrop}));
    Public.Emblems[0].Carrier=Self;TestTrue(TEXT("An ordinary pickup sounds"),Is({ELDAudioCue::BadgePickup}));
    Public.Emblems[0].Carrier.Invalidate();AudioSample(Tracker,Frame);
    Public.Emblems[0].Carrier=Other;TestTrue(TEXT("A pickup one delivery from the win is the match point"),Is({ELDAudioCue::MatchPoint}));
    Public.Emblems.Empty();Public.Scores[1].Score=3;
    TestTrue(TEXT("A delivered point sounds"),Is({ELDAudioCue::Delivered}));
    Public.CircleState=ELDCircleState::Empty;
    TestTrue(TEXT("The turf reopening for the next wave sounds"),Is({ELDAudioCue::TurfUnlock}));

    // Phase 2F 声呐脉冲: the carrier ping sounds each published pulse (the pickup's own pulse sounds the pickup), never a live
    // marker's refresh, and never on a clock of its own.
    Emblem.Serial=2;Emblem.Ping=FLDCarrierPingView();Emblem.Ping.PulseAtMs=200000;Emblem.Ping.NextPulseAtMs=203500;Public.Emblems={Emblem};
    Public.CircleState=ELDCircleState::Closed;Frame.NowMs=200000;
    TestTrue(TEXT("A carried emblem does not ping on its mint"),Is({ELDAudioCue::TurfCaptured,ELDAudioCue::BadgeProduced}));
    Frame.NowMs=203499;TestTrue(TEXT("No pulse, no ping"),Silent());
    Public.Emblems[0].Ping.PulseAtMs=203500;Public.Emblems[0].Ping.NextPulseAtMs=207000;Frame.NowMs=203500;
    TestTrue(TEXT("A sonar pulse pings"),Is({ELDAudioCue::CarrierPing}));
    Frame.NowMs=260000;TestTrue(TEXT("Time alone never pings"),Silent());
    Public.Emblems[0].Ping.PulseAtMs=207000;Public.Emblems[0].Ping.bLive=true;
    TestTrue(TEXT("A live marker has no pulse to tell"),Silent());
    Public.Emblems[0].Ping.bLive=false;
    Public.Emblems[0].Carrier.Invalidate();Frame.NowMs=301000;TestTrue(TEXT("Dropping the emblem sounds the drop"),Is({ELDAudioCue::BadgeDrop}));
    Frame.NowMs=320000;TestTrue(TEXT("An emblem on the ground does not ping"),Silent());
    Frame.NowMs=890000;TestTrue(TEXT("The final field warns before it ends with its first countdown tick"),Is({ELDAudioCue::FieldEnding,ELDAudioCue::CountdownTick}));
    Frame.NowMs=899000;TestTrue(TEXT("The final field ticks its last second"),Is({ELDAudioCue::CountdownTick}));
    Public.Emblems.Empty();

    // A new match primes again: its first sample never replays the old one's events.
    Public.Generation=4;Public.Scores.Empty();Public.CircleState=ELDCircleState::NotOpen;
    TestTrue(TEXT("A new match primes again"),Silent());

    // The applied build commands and the milestone changes.
    TestTrue(TEXT("A shop buy sounds after its receipt"),LDHUD::BuildAppliedCue(ELDBuildCommandKind::ShopBuy)==ELDAudioCue::UIBuy);
    TestTrue(TEXT("Allocation and reroll leave their sound to the ring and the new offer"),
        LDHUD::BuildAppliedCue(ELDBuildCommandKind::AllocatePoints)==ELDAudioCue::None&&LDHUD::BuildAppliedCue(ELDBuildCommandKind::RerollCards)==ELDAudioCue::None);
    for(const ELDBuildCommandKind Kind:{ELDBuildCommandKind::PickCard,ELDBuildCommandKind::InstallCard,ELDBuildCommandKind::UninstallCard,
        ELDBuildCommandKind::SellCard,ELDBuildCommandKind::TradeCards,ELDBuildCommandKind::ShopRefresh,ELDBuildCommandKind::Undo,
        ELDBuildCommandKind::Respec,ELDBuildCommandKind::SetDelivery,ELDBuildCommandKind::SetNonAttack})
    {
        TestTrue(TEXT("Every applied card, shop and rest command has an interface cue"),
            LDHUD::BuildAppliedCue(Kind)!=ELDAudioCue::None&&ULDAudioCatalog::BusOf(LDHUD::BuildAppliedCue(Kind))==ELDAudioBus::UI);
    }
    FLDMilestoneTiers NoTier,Gained;Gained.Tiers[0]=1;Gained.Tiers[2]=2;
    TestTrue(TEXT("The highest newly opened tier sounds"),LDHUD::MilestoneCue(NoTier,Gained)==ELDAudioCue::MilestoneTier2);
    TestTrue(TEXT("A closed tier sounds the loss"),LDHUD::MilestoneCue(Gained,NoTier)==ELDAudioCue::MilestoneLost);
    FLDMilestoneTiers Mixed=Gained;Mixed.Tiers[0]=0;Mixed.Tiers[1]=3;
    TestTrue(TEXT("A tier gained outranks one lost in the same change"),LDHUD::MilestoneCue(Gained,Mixed)==ELDAudioCue::MilestoneTier3);
    TestTrue(TEXT("No tier change, no cue"),LDHUD::MilestoneCue(Gained,Gained)==ELDAudioCue::None);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAudioCueWorldMomentsTest,"Lockdown.Rules.AudioCueWorldMoments",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDAudioCueWorldMomentsTest::RunTest(const FString& Parameters)
{
    // A magic hit names chill and rot by its matched cast's element; an element look or an outcome keeps its own cue.
    TestTrue(TEXT("A chill cast's magic hit is the chill hit"),
        LDAudioFeel::ImpactCue(ELDObservedHitLook::Magic,0,false,ELDSkillVoice::Chill)==ELDAudioCue::HitChill);
    TestTrue(TEXT("A rot cast's magic hit is the rot hit"),
        LDAudioFeel::ImpactCue(ELDObservedHitLook::Magic,0,false,ELDSkillVoice::Rot)==ELDAudioCue::HitRot);
    TestTrue(TEXT("A magic hit without a matched element stays magic"),
        LDAudioFeel::ImpactCue(ELDObservedHitLook::Magic,0,false,ELDSkillVoice::None)==ELDAudioCue::HitMagic);
    TestTrue(TEXT("An outcome outranks the element"),
        LDAudioFeel::ImpactCue(ELDObservedHitLook::Magic,LDObservation::Parried,false,ELDSkillVoice::Chill)==ELDAudioCue::SelfParry);
    TestTrue(TEXT("A plain finisher keeps its cue"),LDAudioFeel::ImpactCue(ELDObservedHitLook::None,0,true,ELDSkillVoice::Chill)==ELDAudioCue::HitFinisher);

    // Ground states: each kind has its own start and end, other kinds none.
    for(uint8 Kind=1;Kind<=5;++Kind)
    {
        TestTrue(TEXT("Every ground kind has a playable start and end"),
            LDAudio::IsPlayableCue(LDAudio::GroundEdgeCue(Kind,true))&&LDAudio::IsPlayableCue(LDAudio::GroundEdgeCue(Kind,false))
            &&LDAudio::GroundEdgeCue(Kind,true)!=LDAudio::GroundEdgeCue(Kind,false));
    }
    TestTrue(TEXT("Fire starts and stops as fire"),LDAudio::GroundEdgeCue(3,true)==ELDAudioCue::GroundFireStart&&LDAudio::GroundEdgeCue(3,false)==ELDAudioCue::GroundFireStop);
    TestTrue(TEXT("No ground kind, no edge"),LDAudio::GroundEdgeCue(0,true)==ELDAudioCue::None&&LDAudio::GroundEdgeCue(6,false)==ELDAudioCue::None);

    // Feedback numbers: heals (own or a visible unit's) and the own shield gained; damage has its own hit sounds.
    using EKind=LDWorldFeedback::EKind;
    TestTrue(TEXT("An own heal and a unit heal sound the heal"),
        LDWorldFeedback::CueOf(EKind::Heal)==ELDAudioCue::HealBurst&&LDWorldFeedback::CueOf(EKind::UnitHeal)==ELDAudioCue::HealBurst);
    TestTrue(TEXT("An own shield gained sounds"),LDWorldFeedback::CueOf(EKind::ShieldGain)==ELDAudioCue::ShieldGain);
    TestTrue(TEXT("Damage numbers add no sound"),LDWorldFeedback::CueOf(EKind::DamageTaken)==ELDAudioCue::None&&LDWorldFeedback::CueOf(EKind::UnitDamage)==ELDAudioCue::None);

    // The Turf Rush notices: a takeover and a knock the player made sound; the player's own emblem knocked off is the public drop.
    LDHUD::FMilestoneNoticeCounts Before,After;
    After.Takeovers=1;
    TestTrue(TEXT("A takeover sounds"),LDHUD::MilestoneNoticeCue(Before,After)==ELDAudioCue::MilestoneTakeover);
    After=Before;After.Knocked=1;
    TestTrue(TEXT("Knocking an emblem off sounds"),LDHUD::MilestoneNoticeCue(Before,After)==ELDAudioCue::MilestonePickKnock);
    After=Before;After.KnockedOff=1;After.LeashHeld=1;
    TestTrue(TEXT("Other notices add no cue"),LDHUD::MilestoneNoticeCue(Before,After)==ELDAudioCue::None);

    // Own moments from the owner projection: the pickup kind, the protection ending, a slot opening and a peddler deal.
    FLDAudioCueTracker Tracker;
    FLDCombatStatusView Protection;Protection.StatusId=uint8(ELDDemoStatusId::RespawnProtection);Protection.ExpiresAtMs=3000;
    FLDCombatOwnerView Combat;Combat.Generation=4;Combat.Life=1;Combat.bHasBody=true;Combat.Revision=1;Combat.HPP2=Combat.MaxHPP2=50000;
    Combat.Statuses={Protection};Combat.AsOfMs=1000;
    FLDProgressionView Growth;Growth.bValid=true;Growth.Generation=4;Growth.Life=1;Growth.Level=1;
    FLDActiveSlotView Slot;Slot.Slot=0;Growth.Actives={Slot};
    FLDAudioFrame Frame;Frame.Self=FGuid::NewGuid();Frame.OwnMatch=4;Frame.OwnLife=1;Frame.OwnLifePhase=ELDLifePhase::Alive;
    Frame.OwnCombat=&Combat;Frame.OwnProgression=&Growth;Frame.LocalSeconds=1;
    TestTrue(TEXT("The first sample primes, protection and the open slot included"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=2;Combat.Statuses.Reset();Combat.AsOfMs=3000;
    TestTrue(TEXT("The protection ending sounds"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::ProtectionEnd}));
    Combat.Revision=3;Combat.AsOfMs=3100;
    TestTrue(TEXT("An unprotected body stays silent"),AudioSample(Tracker,Frame).IsEmpty());
    Combat.Revision=4;Combat.AsOfMs=4000;Combat.Cues.LastPickupAtMs=4000;Combat.Cues.LastRecoveryPackAtMs=4000;
    TestTrue(TEXT("A health pack has its own pickup"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::PickupPack}));
    Combat.Revision=5;Combat.AsOfMs=5000;Combat.Cues.LastPickupAtMs=5000;
    TestTrue(TEXT("Any other pickup is the orb pickup"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::SelfPickup}));
    FLDActiveSlotView Second;Second.Slot=1;Growth.Actives.Add(Second);
    TestTrue(TEXT("A slot opening sounds"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::UISlotUnlock}));
    Growth.Actives.RemoveAt(1);AudioSample(Tracker,Frame);Growth.Actives.Add(Second);
    TestTrue(TEXT("A slot listed again is not a new one"),AudioSample(Tracker,Frame).IsEmpty());
    FLDFieldRewardView Airdrop;Airdrop.Event=FName(TEXT("airdrop"));Growth.FieldRewards.Add(Airdrop);
    TestTrue(TEXT("Other field rewards have their event's own sound"),AudioSample(Tracker,Frame).IsEmpty());
    FLDFieldRewardView Peddler;Peddler.Event=FName(TEXT("peddler"));Growth.FieldRewards.Add(Peddler);
    TestTrue(TEXT("A peddler deal sounds"),AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::VendorUse}));
    TestTrue(TEXT("A seen deal does not repeat"),AudioSample(Tracker,Frame).IsEmpty());

    // The hot-search bounty is claimed from the public kill feed, for every viewer.
    FLDAudioCueTracker Public;
    FLDPublicMatchView View;View.Generation=8;View.Phase=ELDMatchPhase::Development;
    FLDKillFeedView Feed;Feed.Generation=8;
    FLDAudioFrame Room;Room.Public=&View;Room.KillFeed=&Feed;Room.Self=FGuid::NewGuid();Room.bClock=true;Room.NowMs=50000;Room.LocalSeconds=1;
    AudioSample(Public,Room);
    FLDKillNotice Bounty;Bounty.Serial=1;Bounty.Victim=FGuid::NewGuid();Bounty.Killer=FGuid::NewGuid();Bounty.Cause=ELDKillCause::Contender;
    Bounty.CreatureName=TEXT("leader_bounty");Bounty.OccurredAtMs=49800;Feed.Notices.Add(Bounty);
    TestTrue(TEXT("A claimed bounty sounds over the kill"),AudioIs(AudioSample(Public,Room),{ELDAudioCue::KillNotice,ELDAudioCue::BountyClaim}));
    FLDKillNotice Plain=Bounty;Plain.Serial=2;Plain.CreatureName.Reset();Feed.Notices.Add(Plain);
    TestTrue(TEXT("An ordinary kill is no bounty"),AudioIs(AudioSample(Public,Room),{ELDAudioCue::KillNotice}));
    return true;
}

// P3-C: the sonar pulse is told apart from the delivery read's chain (a read starting or breaking on a pulse's frame sounds
// both, the start and the break stay one or the other), and the four-tier mix: an alarm plays undimmed and ducks the combat
// and ambient noise -4 dB once (a second alarm only restarts the release), a crowd of three within 8 m lowers others' basic
// attacks and the ground loops, never the own body's sounds.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAudioMixTiersTest,"Lockdown.Rules.AudioMixTiers",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDAudioMixTiersTest::RunTest(const FString& Parameters)
{
    FLDAudioCueTracker Tracker;
    const FGuid Self=FGuid::NewGuid();
    FLDPublicMatchView Public;Public.Generation=9;Public.Phase=ELDMatchPhase::CaptureOpen;
    Public.Timeline.Stage=ELDMatchStage::FinalField;Public.Timeline.FieldSegment=3;Public.Showdown.bStarted=true;Public.Showdown.WinScore=3;
    Public.CircleState=ELDCircleState::Closed;
    FLDEmblemView Emblem;Emblem.Serial=1;Emblem.Carrier=Self;Emblem.Ping.PulseAtMs=100000;Emblem.Ping.NextPulseAtMs=103500;Public.Emblems={Emblem};
    FLDAudioFrame Frame;Frame.Public=&Public;Frame.Self=Self;Frame.bClock=true;Frame.NowMs=100000;Frame.LocalSeconds=1;
    TestTrue(TEXT("The first sample of a match only primes"),AudioSample(Tracker,Frame).IsEmpty());
    Public.Emblems[0].DeliverDueAtMs=106000;Public.Emblems[0].Ping.PulseAtMs=103500;Public.Emblems[0].Ping.NextPulseAtMs=107000;Frame.NowMs=103500;
    TestTrue(TEXT("A read starting on a pulse's frame sounds the start and the ping"),
        AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::DeliverStart,ELDAudioCue::CarrierPing}));
    Public.Emblems[0].DeliverDueAtMs=0;Public.Emblems[0].Ping.PulseAtMs=107000;Public.Emblems[0].Ping.NextPulseAtMs=110500;Frame.NowMs=107000;
    TestTrue(TEXT("A read breaking on a pulse's frame sounds the break and the ping, never the start"),
        AudioIs(AudioSample(Tracker,Frame),{ELDAudioCue::ReactionShatter,ELDAudioCue::CarrierPing}));

    // The tiers.
    using LDAudioFeel::EMixTier;
    TestTrue(TEXT("The final's and the own life's moments are alarms"),
        LDAudioFeel::MixTierOf(ELDAudioCue::TurfPaused,false)==EMixTier::Alarm&&LDAudioFeel::MixTierOf(ELDAudioCue::DeliverStart,false)==EMixTier::Alarm
        &&LDAudioFeel::MixTierOf(ELDAudioCue::CarrierPing,false)==EMixTier::Alarm&&LDAudioFeel::MixTierOf(ELDAudioCue::ReactionShatter,false)==EMixTier::Alarm
        &&LDAudioFeel::MixTierOf(ELDAudioCue::SelfShieldBreak,false)==EMixTier::Alarm&&LDAudioFeel::MixTierOf(ELDAudioCue::ControlApplied,false)==EMixTier::Alarm);
    TestTrue(TEXT("Another body's reaction, hit or ground loop is not"),
        LDAudioFeel::MixTierOf(ELDAudioCue::ReactionShatter,true)==EMixTier::Event&&LDAudioFeel::MixTierOf(ELDAudioCue::HitBasic,true)==EMixTier::Combat
        &&LDAudioFeel::MixTierOf(ELDAudioCue::GroundFire,true)==EMixTier::Ambient&&LDAudioFeel::MixTierOf(ELDAudioCue::HitBasic,false)==EMixTier::Event);

    // The duck: once, never deeper, released AlarmDuckSeconds after the last alarm.
    const float Duck=LDAudioFeel::DbGain(LDAudioFeel::AlarmDuckDb);
    TestTrue(TEXT("-4 dB is about 0.63"),FMath::IsNearlyEqual(Duck,.631f,.001f));
    LDAudioFeel::FAlarmDuck Alarm;
    TestTrue(TEXT("Nothing is ducked before an alarm"),Alarm.GainAt(10.)==1.f);
    TestTrue(TEXT("An alarm starts the duck"),Alarm.Trigger(10.)&&FMath::IsNearlyEqual(Alarm.GainAt(10.1),Duck));
    TestFalse(TEXT("A second alarm inside the window starts no second duck"),Alarm.Trigger(10.2));
    TestTrue(TEXT("Two alarms duck -4 dB, not -8"),FMath::IsNearlyEqual(Alarm.GainAt(10.3),Duck));
    TestTrue(TEXT("The release waits 0.35 s after the last alarm"),Alarm.IsDucking(10.54)&&!Alarm.IsDucking(10.56)&&Alarm.GainAt(10.56)==1.f);
    TestTrue(TEXT("An alarm after the release ducks again"),Alarm.Trigger(11.));
    TestTrue(TEXT("An alarm and the own sounds are never ducked"),
        LDAudioFeel::MixGain(EMixTier::Alarm,false,false,true,true)==1.f&&LDAudioFeel::MixGain(EMixTier::Event,true,false,true,true)==1.f);
    TestTrue(TEXT("Combat and ambient noise take the duck"),
        FMath::IsNearlyEqual(LDAudioFeel::MixGain(EMixTier::Combat,false,false,true,false),Duck)
        &&FMath::IsNearlyEqual(LDAudioFeel::MixGain(EMixTier::Ambient,false,true,true,false),Duck));

    // The crowd: three bodies fighting within 8 m of one another, lately.
    LDAudioFeel::FCrowdMeter Crowd;
    Crowd.Note(1,FVector(0.,0.,0.),20.);Crowd.Note(2,FVector(500.,0.,0.),20.1);
    TestFalse(TEXT("Two fighters are no crowd"),Crowd.IsCrowded(20.2));
    Crowd.Note(2,FVector(600.,0.,0.),20.2);
    TestFalse(TEXT("The same body again is no third fighter"),Crowd.IsCrowded(20.2));
    Crowd.Note(3,FVector(300.,700.,0.),20.3);
    TestTrue(TEXT("A third within 8 m makes a crowd"),Crowd.IsCrowded(20.3));
    TestFalse(TEXT("A crowd that stopped fighting is gone"),Crowd.IsCrowded(22.));
    LDAudioFeel::FCrowdMeter Spread;
    Spread.Note(1,FVector(0.,0.,0.),5.);Spread.Note(2,FVector(900.,0.,0.),5.);Spread.Note(3,FVector(1800.,0.,0.),5.);
    TestFalse(TEXT("Three fights 9 m apart are no crowd"),Spread.IsCrowded(5.));
    const float Basic=LDAudioFeel::DbGain(LDAudioFeel::CrowdBasicDb);
    TestTrue(TEXT("In a crowd others' basic attacks and the ground loops are lowered"),
        FMath::IsNearlyEqual(LDAudioFeel::MixGain(EMixTier::Combat,true,false,false,true),Basic)
        &&FMath::IsNearlyEqual(LDAudioFeel::MixGain(EMixTier::Ambient,false,true,false,true),LDAudioFeel::DbGain(LDAudioFeel::CrowdGroundDb)));
    TestTrue(TEXT("Not their skill hits, nor the own body's"),
        LDAudioFeel::MixGain(EMixTier::Combat,false,false,false,true)==1.f&&LDAudioFeel::MixGain(EMixTier::Event,true,false,false,true)==1.f
        &&LDAudioFeel::IsBasicNoise(ELDAudioCue::HitBasic)&&!LDAudioFeel::IsBasicNoise(ELDAudioCue::HitMagic));

    // P4 A6: sounds already playing follow the duck at its start and its release, not only new plays and the ground loops.
    LDAudioFeel::FLiveMix Live;
    Live.Add(1,EMixTier::Combat,false,.9f,1.f);
    Live.Add(2,EMixTier::Combat,true,.7f,1.f);
    Live.Add(3,EMixTier::Ambient,false,.55f,1.f);
    Live.Add(4,EMixTier::Alarm,false,1.f,1.f);
    Live.Add(5,EMixTier::Event,false,1.f,1.f);
    TestTrue(TEXT("Only combat and ambient sounds are live-mixed; an alarm and the own sounds never are"),
        Live.Num()==3&&Live.GainOf(4)<0.f&&Live.GainOf(5)<0.f);
    TArray<LDAudioFeel::FLiveMix::FRetune> Retuned;
    Live.Retune(true,false,Retuned);
    const auto VolumeOf=[&Retuned](uint64 Key){const auto* Found=Retuned.FindByPredicate([Key](const auto& Each){return Each.Key==Key;});return Found?Found->Volume:-1.f;};
    TestTrue(TEXT("The duck's start re-gains every playing combat and ambient sound -4 dB from its own volume"),
        Retuned.Num()==3&&FMath::IsNearlyEqual(VolumeOf(1),.9f*Duck)&&FMath::IsNearlyEqual(VolumeOf(2),.7f*Duck)&&FMath::IsNearlyEqual(VolumeOf(3),.55f*Duck));
    Live.Retune(true,false,Retuned);
    TestTrue(TEXT("A further alarm inside the window changes nothing (no deeper duck)"),Retuned.IsEmpty());
    Live.Add(6,EMixTier::Combat,false,.8f,Duck);
    Live.Retune(false,false,Retuned);
    TestTrue(TEXT("The release restores every live sound, one started inside the duck too"),
        Retuned.Num()==4&&FMath::IsNearlyEqual(VolumeOf(1),.9f)&&FMath::IsNearlyEqual(VolumeOf(3),.55f)&&FMath::IsNearlyEqual(VolumeOf(6),.8f));
    Live.Retune(false,true,Retuned);
    TestTrue(TEXT("A crowd lowers only a live basic attack's noise"),Retuned.Num()==1&&FMath::IsNearlyEqual(VolumeOf(2),.7f*Basic));
    Live.Remove(2);
    Live.Retune(true,true,Retuned);
    TestTrue(TEXT("A sound that stopped leaves the live mix"),Live.Num()==3&&VolumeOf(2)<0.f&&Retuned.Num()==3);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAudioCatalogTest,"Lockdown.Rules.AudioCatalog",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDAudioCatalogTest::RunTest(const FString& Parameters)
{
    TestEqual(TEXT("Existing cue numbering stays stable"),uint8(ELDAudioCue::SelfShieldHit),uint8(16));
    TestEqual(TEXT("The body sound cues are appended"),uint8(ELDAudioCue::SwingLight),uint8(40));
    TestEqual(TEXT("The level-up cue keeps its number past the retired shop trade cues"),uint8(ELDAudioCue::LevelUp),uint8(12));
    TestEqual(TEXT("The #86 cues are appended after the ground loops"),uint8(ELDAudioCue::FieldStart),uint8(74));
    TestEqual(TEXT("The #86 body and world cues follow the build page cues"),uint8(ELDAudioCue::HitChill),uint8(121));
    TestEqual(TEXT("The #86 effect cues are appended after the seat departure"),uint8(ELDAudioCue::WoundSplat),uint8(ELDAudioCue::UINetDrop)+1);
    TestTrue(TEXT("The reconnect cue is an interface cue; the world cues are effects"),ULDAudioCatalog::BusOf(ELDAudioCue::UINetBack)==ELDAudioBus::UI
        &&ULDAudioCatalog::BusOf(ELDAudioCue::Footstep)==ELDAudioBus::Sfx&&ULDAudioCatalog::BusOf(ELDAudioCue::PropBlast)==ELDAudioBus::Sfx);
    TestEqual(TEXT("The rune cues are appended after the reconnect"),uint8(ELDAudioCue::RuneSpeed),uint8(ELDAudioCue::UINetBack)+1);
    TestTrue(TEXT("Each rune kind maps to its own cue; a recovery pickup has none"),LDAudio::RuneCue(1)==ELDAudioCue::RuneSpeed
        &&LDAudio::RuneCue(2)==ELDAudioCue::RuneArcane&&LDAudio::RuneCue(3)==ELDAudioCue::RuneStealth&&LDAudio::RuneCue(4)==ELDAudioCue::RuneShield
        &&LDAudio::RuneCue(5)==ELDAudioCue::RuneDamage&&LDAudio::RuneCue(0)==ELDAudioCue::None&&LDAudio::RuneCue(6)==ELDAudioCue::None);
    TestTrue(TEXT("Each ambience maps to its bed on the ambience bus; the recipe cue is an interface cue"),
        LDAudio::AmbienceCue(ELDAmbience::Street)==ELDAudioCue::AmbienceStreet&&LDAudio::AmbienceCue(ELDAmbience::Coast)==ELDAudioCue::AmbienceCoast
        &&LDAudio::AmbienceCue(ELDAmbience::Mountain)==ELDAudioCue::AmbienceMountain&&LDAudio::AmbienceCue(ELDAmbience::School)==ELDAudioCue::AmbienceSchool
        &&LDAudio::AmbienceCue(ELDAmbience::Count)==ELDAudioCue::None&&ULDAudioCatalog::BusOf(ELDAudioCue::AmbienceCoast)==ELDAudioBus::Ambience
        &&ULDAudioCatalog::BusOf(ELDAudioCue::BossTell)==ELDAudioBus::Sfx&&ULDAudioCatalog::BusOf(ELDAudioCue::UIRecipe)==ELDAudioBus::UI
        &&uint8(ELDAudioBus::Ambience)==4&&LDAudio::BusId(ELDAudioBus::Ambience)==TEXT("Ambience"));
    TestFalse(TEXT("The retired hold-to-confirm number is not playable"),LDAudio::IsPlayableCue(ELDAudioCue(32)));
    TestTrue(TEXT("Only the quick interface cues jitter their pitch"),LDAudio::CuePitchJitters(ELDAudioCue::UIHover)&&LDAudio::CuePitchJitters(ELDAudioCue::UITab)
        &&!LDAudio::CuePitchJitters(ELDAudioCue::UIReject)&&!LDAudio::CuePitchJitters(ELDAudioCue::KillNotice)&&!LDAudio::CuePitchJitters(ELDAudioCue::MatchPoint));
    TestTrue(TEXT("Retired cue numbers are not playable"),!LDAudio::IsPlayableCue(ELDAudioCue(10))&&!LDAudio::IsPlayableCue(ELDAudioCue(11))
        &&!LDAudio::IsPlayableCue(ELDAudioCue(18))&&!LDAudio::IsPlayableCue(ELDAudioCue(19))
        &&!LDAudio::IsPlayableCue(ELDAudioCue(9))&&!LDAudio::IsPlayableCue(ELDAudioCue(17)));
    for(int32 Index=0;Index<LDAudio::CueCount;++Index)
    {
        const ELDAudioCue Cue=LDAudio::PlayableCue(Index);
        ELDAudioCue Parsed=ELDAudioCue::None;
        TestTrue(TEXT("Every cue id round-trips"),LDAudio::IsPlayableCue(Cue)&&LDAudio::ParseCueId(LDAudio::CueId(Cue),Parsed)&&Parsed==Cue);
    }
    TestTrue(TEXT("The playable cues end before Count"),LDAudio::PlayableCue(LDAudio::CueCount)==ELDAudioCue::None&&LDAudio::PlayableCue(-1)==ELDAudioCue::None);
    // Ground-state loops: one per ELDGroundStateKind 1..5 (Puddle, Ice, Fire, Miasma, Field), and only they loop.
    TestTrue(TEXT("Each ground state kind maps to its own loop and None has none"),LDAudio::GroundLoopCue(1)==ELDAudioCue::GroundPuddle
        &&LDAudio::GroundLoopCue(2)==ELDAudioCue::GroundIce&&LDAudio::GroundLoopCue(3)==ELDAudioCue::GroundFire
        &&LDAudio::GroundLoopCue(4)==ELDAudioCue::GroundMiasma&&LDAudio::GroundLoopCue(5)==ELDAudioCue::GroundField
        &&LDAudio::GroundLoopCue(0)==ELDAudioCue::None&&LDAudio::GroundLoopCue(6)==ELDAudioCue::None);
    int32 Loops=0;
    for(int32 Index=0;Index<LDAudio::CueCount;++Index) { Loops+=LDAudio::CueLoops(LDAudio::PlayableCue(Index))?1:0; }
    TestEqual(TEXT("Only the five ground cues, the own spray, the shield, the four area beds and the four weather beds loop"),Loops,15);
    TestTrue(TEXT("The spray and the beds loop"),LDAudio::CueLoops(ELDAudioCue::TurfSprayLoop)&&LDAudio::CueLoops(ELDAudioCue::AmbienceSchool)
        &&LDAudio::CueLoops(ELDAudioCue::WeatherHeat)&&LDAudio::CueLoops(ELDAudioCue::ShieldLoop)&&!LDAudio::CueLoops(ELDAudioCue::FrostTick)
        &&!LDAudio::CueLoops(ELDAudioCue::TurfPaused)&&!LDAudio::CueLoops(ELDAudioCue::CarrierPing));
    TestTrue(TEXT("The effects' former sounds are effect cues"),ULDAudioCatalog::BusOf(ELDAudioCue::ShieldLoop)==ELDAudioBus::Sfx
        &&ULDAudioCatalog::BusOf(ELDAudioCue::FrostTick)==ELDAudioBus::Sfx&&uint8(ELDAudioCue::ShieldLoop)==uint8(ELDAudioCue::WeatherHeat)+1);
    TestTrue(TEXT("Each weather hotspot maps to its bed on the ambience bus; the other hotspots have none"),
        LDAudio::WeatherCue(ELDDailyModifier::Ice)==ELDAudioCue::WeatherCold
        &&LDAudio::WeatherCue(ELDDailyModifier::Typhoon)==ELDAudioCue::WeatherTyphoon
        &&LDAudio::WeatherCue(ELDDailyModifier::HideAndSeek)==ELDAudioCue::None&&LDAudio::WeatherCue(ELDDailyModifier::Swap)==ELDAudioCue::None
        &&LDAudio::WeatherCue(ELDDailyModifier::None)==ELDAudioCue::None&&ULDAudioCatalog::BusOf(ELDAudioCue::WeatherTyphoon)==ELDAudioBus::Ambience
        &&LDAudio::IsBedCue(ELDAudioCue::WeatherRain)&&LDAudio::IsBedCue(ELDAudioCue::AmbienceStreet)&&!LDAudio::IsBedCue(ELDAudioCue::CarrierPing)
        &&ULDAudioCatalog::BusOf(ELDAudioCue::CarrierPing)==ELDAudioBus::Sfx);
    ELDAudioCue Parsed=ELDAudioCue::None;
    TestFalse(TEXT("Cue ids are case-sensitive and None is not a cue"),LDAudio::ParseCueId(TEXT("killnotice"),Parsed)||LDAudio::ParseCueId(TEXT("None"),Parsed));
    TestTrue(TEXT("Music track numbering is stable"),uint8(ELDMusicTrack::Menu)==1&&uint8(ELDMusicTrack::Farm)==2&&uint8(ELDMusicTrack::Escalation)==3
        &&uint8(ELDMusicTrack::Rest)==4&&uint8(ELDMusicTrack::Final)==5&&uint8(ELDMusicTrack::Farm3)==8&&LDAudio::MusicTrackCount==9);
    TestTrue(TEXT("The own death and the own kill accent are retired; a kill sounds only KillNotice"),
        !LDAudio::IsPlayableCue(ELDAudioCue(13))&&!LDAudio::IsPlayableCue(ELDAudioCue(51))&&uint8(ELDAudioCue::SelfRespawn)==14&&uint8(ELDAudioCue::ReactionFog)==52);
    for(int32 Index=1;Index<int32(ELDMusicTrack::Count);++Index)
    {
        ELDMusicTrack Track=ELDMusicTrack::None;
        TestTrue(TEXT("Every music track id round-trips"),LDAudio::ParseMusicTrackId(LDAudio::MusicTrackId(ELDMusicTrack(Index)),Track)&&Track==ELDMusicTrack(Index));
    }
    ELDMusicTrack ParsedTrack=ELDMusicTrack::None;
    TestFalse(TEXT("Music ids are case-sensitive and None is not a track"),LDAudio::ParseMusicTrackId(TEXT("menu"),ParsedTrack)||LDAudio::ParseMusicTrackId(TEXT("None"),ParsedTrack));
    bool bAllLoop=!LDAudio::MusicTrackLoops(ELDMusicTrack::None);
    for(int32 Index=1;Index<int32(ELDMusicTrack::Count);++Index) { bAllLoop&=LDAudio::MusicTrackLoops(ELDMusicTrack(Index)); }
    TestTrue(TEXT("Every music track loops"),bAllLoop);
    auto* Master=NewObject<USoundClass>();auto* MusicClass=NewObject<USoundClass>();auto* Mix=NewObject<USoundMix>();auto* Catalog=NewObject<ULDAudioCatalog>();
    auto* SfxClass=NewObject<USoundClass>();auto* UIClass=NewObject<USoundClass>();auto* AmbienceClass=NewObject<USoundClass>();
    auto Fill=[&]()
    {
        MusicClass->ParentClass=Master;SfxClass->ParentClass=Master;UIClass->ParentClass=Master;AmbienceClass->ParentClass=Master;
        Master->ChildClasses={MusicClass,SfxClass,UIClass,AmbienceClass};
        Catalog->MasterClass=Master;Catalog->MusicClass=MusicClass;Catalog->SfxClass=SfxClass;Catalog->UIClass=UIClass;
        Catalog->AmbienceClass=AmbienceClass;Catalog->UserMix=Mix;
        Catalog->Cues.Reset();Catalog->Music.Reset();Catalog->SkillReleases.Reset();Catalog->SkillHits.Reset();
        for(int32 Index=0;Index<LDAudio::CueCount;++Index)
        {
            const ELDAudioCue Cue=LDAudio::PlayableCue(Index);
            const ELDAudioBus Bus=ULDAudioCatalog::BusOf(Cue);
            auto* Wave=NewObject<USoundWave>();Wave->SoundClassObject=Bus==ELDAudioBus::UI?UIClass:Bus==ELDAudioBus::Ambience?AmbienceClass:SfxClass;
            Wave->Duration=Bus==ELDAudioBus::Ambience?64.f:.5f;Wave->bLooping=LDAudio::CueLoops(Cue);
            FLDAudioCueEntry& Entry=Catalog->Cues.AddDefaulted_GetRef();Entry.Cue=Cue;Entry.Sound=Wave;
        }
        for(int32 Index=1;Index<int32(ELDMusicTrack::Count);++Index)
        {
            auto* Wave=NewObject<USoundWave>();Wave->SoundClassObject=MusicClass;Wave->Duration=180.f;Wave->bLooping=LDAudio::MusicTrackLoops(ELDMusicTrack(Index));
            FLDMusicTrackEntry& Entry=Catalog->Music.AddDefaulted_GetRef();Entry.Track=ELDMusicTrack(Index);Entry.Sound=Wave;
        }
    };
    ULDAudioCatalog::FResolved Out;FString Error;
    Fill();
    TestTrue(TEXT("A complete catalog resolves every cue"),Catalog->Resolve(Out,Error)&&Out.Cues.Num()==int32(ELDAudioCue::Count)
        &&Out.Cues[int32(ELDAudioCue::Count)-1]==TArray<USoundWave*>({Catalog->Cues.Last().Sound.Get()})&&Out.Cues[0].IsEmpty());
    TestTrue(TEXT("A complete catalog resolves every music track by track value"),Out.Music.Num()==int32(ELDMusicTrack::Count)&&!Out.Music[0]
        &&Out.Music[int32(ELDMusicTrack::Count)-1]==Catalog->Music.Last().Sound);
    TestTrue(TEXT("Each bus resolves to its class"),Out.Buses[0]==Master&&Out.Buses[1]==MusicClass&&Out.Buses[2]==SfxClass&&Out.Buses[3]==UIClass
        &&Out.Buses[4]==AmbienceClass);
    {
        // A ground loop must loop and a one-shot must not (the importer sets it per cue).
        FLDAudioCueEntry* Ground=Catalog->Cues.FindByPredicate([](const FLDAudioCueEntry& E){return E.Cue==ELDAudioCue::GroundFire;});
        Ground->Sound->bLooping=false;
        TestFalse(TEXT("A one-shot ground loop is refused"),Catalog->Resolve(Out,Error));
        Ground->Sound->bLooping=true;Catalog->Cues[0].Sound->bLooping=true;
        TestFalse(TEXT("A looping one-shot cue is refused"),Catalog->Resolve(Out,Error));
        Catalog->Cues[0].Sound->bLooping=false;
        TestTrue(TEXT("The catalog resolves again once each cue loops as it should"),Catalog->Resolve(Out,Error));
    }
    {
        auto* Take=NewObject<USoundWave>();Take->SoundClassObject=SfxClass;Take->Duration=.3f;
        Catalog->Cues[0].Variants.Add(Take);
        // Two keyed takes by skill voice (LDAudioFeel::VoiceOf): the electric release and the targeted strike's hit.
        constexpr uint8 ZapTake=uint8(ELDSkillVoice::Electric),ElbowTake=uint8(ELDSkillVoice::Unit);
        FLDAudioKeyedEntry& Skill=Catalog->SkillReleases.AddDefaulted_GetRef();Skill.Key=ZapTake;Skill.Sounds.Add(Take);
        TestTrue(TEXT("Takes and skill releases resolve"),Catalog->Resolve(Out,Error)&&Out.Cues[int32(Catalog->Cues[0].Cue)].Num()==2
            &&Out.Skills[ZapTake].Num()==1&&Out.Skills[ElbowTake].IsEmpty());
        FLDAudioKeyedEntry& Hit=Catalog->SkillHits.AddDefaulted_GetRef();Hit.Key=ElbowTake;Hit.Sounds.Add(Take);
        TestTrue(TEXT("Skill hits resolve by key"),Catalog->Resolve(Out,Error)&&Out.SkillHits[ElbowTake].Num()==1
            &&Out.SkillHits[ZapTake].IsEmpty());
        FLDAudioKeyedEntry Again=Catalog->SkillReleases[0];Catalog->SkillReleases.Add(Again);
        TestFalse(TEXT("A repeated skill release is an error"),Catalog->Resolve(Out,Error));
        Fill();auto* Wrong=NewObject<USoundWave>();Wrong->SoundClassObject=UIClass;Wrong->Duration=.3f;Catalog->Cues[0].Variants.Add(Wrong);
        TestFalse(TEXT("A take on another bus is an error"),Catalog->Resolve(Out,Error));
    }
    Catalog->Cues.Pop();TestFalse(TEXT("A missing cue is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Cues.Swap(0,1);TestFalse(TEXT("Entries out of cue order are an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Cues[9].Cue=ELDAudioCue(10);TestFalse(TEXT("A retired cue number is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Cues[3].Sound=nullptr;TestFalse(TEXT("A cue without sound is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Cues[0].Sound->SoundClassObject=NewObject<USoundClass>();TestFalse(TEXT("A sound outside its bus class is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Cues[0].Sound->SoundClassObject=Master;TestFalse(TEXT("A cue routed straight to the master class is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->SfxClass=UIClass;TestFalse(TEXT("Two buses sharing a class is an error"),Catalog->Resolve(Out,Error));
    Fill();SfxClass->ParentClass=MusicClass;TestFalse(TEXT("A bus outside the master class is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Cues[0].Sound->SoundClassObject=MusicClass;TestFalse(TEXT("A cue routed to the music class is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Cues[1].Sound->bLooping=true;TestFalse(TEXT("A looping cue is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Cues[2].Sound->Duration=0.f;TestFalse(TEXT("A cue without audio is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->UserMix=nullptr;TestFalse(TEXT("A catalog without the user mix is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->MusicClass=nullptr;TestFalse(TEXT("A catalog without the music class is an error"),Catalog->Resolve(Out,Error));
    Fill();MusicClass->ParentClass=nullptr;TestFalse(TEXT("A music class outside the master class is an error"),Catalog->Resolve(Out,Error));
    Fill();Master->ChildClasses.Reset();TestFalse(TEXT("A master class that does not list the music class is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Music.Pop();TestFalse(TEXT("A missing music track is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Music.Swap(0,1);TestFalse(TEXT("Music out of track order is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Music[1].Sound=nullptr;TestFalse(TEXT("A music track without sound is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Music[0].Sound->SoundClassObject=Master;TestFalse(TEXT("Music routed straight to the master class is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Music[0].Sound->bLooping=false;TestFalse(TEXT("A menu track that does not loop is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Music[1].Sound->bLooping=false;TestFalse(TEXT("A farm track that does not loop is an error"),Catalog->Resolve(Out,Error));
    Fill();Catalog->Music[2].Sound->Duration=0.f;TestFalse(TEXT("A music track without audio is an error"),Catalog->Resolve(Out,Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAudioMusicSelectionTest,"Lockdown.Rules.AudioMusicSelection",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDAudioMusicSelectionTest::RunTest(const FString& Parameters)
{
    FLDPublicMatchView Public;Public.Generation=7;Public.StartedAtMs=50000;Public.OpenAtMs=280000;Public.Timeline.FieldStartedAtMs=100000;
    auto Select=[&](ELDMatchPhase Phase,bool bClock=true,int64 NowMs=100000)
    {
        Public.Phase=Phase;FLDMusicInput Input;Input.Public=&Public;Input.bClock=bClock;Input.NowMs=NowMs;
        return LDAudio::SelectMusic(Input);
    };
    auto Is=[](const FLDMusicRequest& Request,ELDMusicTrack Track,float StartSec=0.f)
    {return Request.bDecided&&Request.Track==Track&&FMath::IsNearlyEqual(Request.StartSec,StartSec,1e-3f);};
    FLDMusicInput Frontend;Frontend.bFrontend=true;
    TestTrue(TEXT("The main menu plays the menu loop"),Is(LDAudio::SelectMusic(Frontend),ELDMusicTrack::Menu));
    Frontend.Public=&Public;Public.Phase=ELDMatchPhase::CaptureOpen;
    TestTrue(TEXT("The frontend world ignores any public match view"),Is(LDAudio::SelectMusic(Frontend),ELDMusicTrack::Menu));
    TestFalse(TEXT("No room state yet keeps whatever plays"),LDAudio::SelectMusic(FLDMusicInput()).bDecided);
    FLDPublicMatchView Unsynced;FLDMusicInput Pending;Pending.Public=&Unsynced;
    TestFalse(TEXT("A generation-0 view keeps whatever plays (the menu carries on into the lobby)"),LDAudio::SelectMusic(Pending).bDecided);
    for(const ELDMatchPhase Phase:{ELDMatchPhase::Lobby,ELDMatchPhase::Starting,ELDMatchPhase::Resetting})
    {TestTrue(FString::Printf(TEXT("Phase %d shares the menu loop with the main menu"),int32(Phase)),Is(Select(Phase),ELDMusicTrack::Menu));}

    // A timed field segment: its farm loop from the segment start, silent from the fade before the segment's end.
    const ELDMusicTrack Farm=LDAudio::FarmTrack(Public.Generation,Public.Timeline.FieldSegment);
    Public.Timeline.Stage=ELDMatchStage::Field;Public.Timeline.StepEndsAtMs=280000;
    TestTrue(TEXT("A field segment starts its farm loop at its start"),Is(Select(ELDMatchPhase::Development,true,100000),Farm,0.f));
    TestTrue(TEXT("A late start joins the farm loop at the time since the segment started"),Is(Select(ELDMatchPhase::Development,true,172500),Farm,72.5f));
    TestTrue(TEXT("A clock behind the segment start starts the farm loop at its beginning"),Is(Select(ELDMatchPhase::Development,true,99000),Farm,0.f));
    const int64 FadeMs=int64(LDAudio::MusicFadeOutSec*1000.f);
    TestTrue(TEXT("The farm loop plays up to the fade"),Is(Select(ELDMatchPhase::Development,true,280000-FadeMs-1),Farm,float(180000-FadeMs-1)/1000.f));
    TestTrue(TEXT("The farm loop fades out before the segment ends"),Is(Select(ELDMatchPhase::Development,true,280000-FadeMs),ELDMusicTrack::None));
    TestTrue(TEXT("The field running past its end stays silent until the rest"),Is(Select(ELDMatchPhase::Development,true,281000),ELDMusicTrack::None));
    TestFalse(TEXT("Without the authority clock the farm offset is unknown, so nothing changes"),Select(ELDMatchPhase::Development,false).bDecided);
    Public.Timeline.FieldStartedAtMs=0;
    TestFalse(TEXT("Without a segment start the farm offset is unknown, so nothing changes"),Select(ELDMatchPhase::Development).bDecided);
    Public.Timeline.FieldStartedAtMs=100000;

    // The farm loops: one of the five per segment, the same for every client of a match, never repeated within it.
    const TSet<ELDMusicTrack> Farms={ELDMusicTrack::Farm,ELDMusicTrack::Escalation,ELDMusicTrack::Farm1,ELDMusicTrack::Farm2,ELDMusicTrack::Farm3};
    TSet<ELDMusicTrack> Seen;
    for(uint32 Generation=1;Generation<=200;++Generation)
    {
        const ELDMusicTrack A=LDAudio::FarmTrack(Generation,0),B=LDAudio::FarmTrack(Generation,1),C=LDAudio::FarmTrack(Generation,2);
        if(!Farms.Contains(A)||!Farms.Contains(B)||!Farms.Contains(C)||A==B||B==C||A==C)
        {AddError(FString::Printf(TEXT("Generation %u repeats a farm loop or picks another track"),Generation));break;}
        Seen.Add(A);Seen.Add(B);Seen.Add(C);
    }
    TestEqual(TEXT("Every farm loop gets picked across matches"),Seen.Num(),5);

    // A rest: the rest loop from the build step's start, fading out before the return countdown ends unless it is paused.
    Public.Timeline.Stage=ELDMatchStage::Rest;Public.Timeline.Step=ELDRestStep::Build;Public.Timeline.StepStartedAtMs=300000;Public.Timeline.StepEndsAtMs=330000;
    TestTrue(TEXT("A rest plays the rest loop from its start"),Is(Select(ELDMatchPhase::Rest,true,310000),ELDMusicTrack::Rest,10.f));
    TestTrue(TEXT("The end of the build step (it can end early) does not fade the rest"),Is(Select(ELDMatchPhase::Rest,true,329500),ELDMusicTrack::Rest,29.5f));
    Public.Timeline.Step=ELDRestStep::Return;Public.Timeline.StepStartedAtMs=330000;Public.Timeline.StepEndsAtMs=340000;
    TestTrue(TEXT("The return countdown keeps the rest loop"),Is(Select(ELDMatchPhase::Rest,true,335000),ELDMusicTrack::Rest));
    TestTrue(TEXT("The rest loop fades out before the return countdown ends"),Is(Select(ELDMatchPhase::Rest,true,340000-FadeMs),ELDMusicTrack::None));
    Public.Timeline.bCountdownPaused=true;
    TestTrue(TEXT("A paused countdown keeps the rest loop"),Is(Select(ELDMatchPhase::Rest,true,340000-FadeMs),ELDMusicTrack::Rest));
    Public.Timeline.bCountdownPaused=false;

    // The final field: the final loop from its start until the fade before it runs out.
    Public.Timeline.Stage=ELDMatchStage::FinalField;Public.Showdown.bStarted=true;Public.Showdown.StartedAtMs=400000;Public.Showdown.EndsAtMs=700000;
    TestTrue(TEXT("The final field plays the final loop from its start"),Is(Select(ELDMatchPhase::CaptureOpen,true,430000),ELDMusicTrack::Final,30.f));
    TestTrue(TEXT("The final loop does not need the clock"),Is(Select(ELDMatchPhase::CaptureOpen,false),ELDMusicTrack::Final));
    TestTrue(TEXT("The final loop fades out before the final field ends"),Is(Select(ELDMatchPhase::CaptureOpen,true,700000-FadeMs),ELDMusicTrack::None));
    for(const ELDMatchPhase Phase:{ELDMatchPhase::Results,ELDMatchPhase::Closing,ELDMatchPhase::Faulted})
    {TestTrue(FString::Printf(TEXT("Phase %d stops the music so the result jingle stands alone"),int32(Phase)),Is(Select(Phase),ELDMusicTrack::None));}

    // The Boss loop is independent of fog and camera zoom; only the listener position and public acoustic facts matter.
    Public.Phase=ELDMatchPhase::Development;Public.Timeline.Stage=ELDMatchStage::Field;Public.Boss.Phase=ELDBossPhase::Alive;
    FLDBossMusicView BossMusic;BossMusic.Generation=Public.Generation;
    BossMusic.StartedAtMs=100000;BossMusic.LastHitAtMs=102000;BossMusic.PositionCm=FVector(100,200,300);
    FLDMusicInput BossInput;BossInput.Public=&Public;BossInput.BossMusic=&BossMusic;BossInput.bClock=true;BossInput.NowMs=106999;
    auto BossAt=[&](double Distance) { return LDAudio::SelectBossMusic(BossInput,BossMusic.PositionCm+FVector(Distance,0,0)); };
    TestEqual(TEXT("At the Boss the loop is full volume"),BossAt(0).Gain,1.f);
    TestEqual(TEXT("Ten metres is still full volume"),BossAt(1000).Gain,1.f);
    TestEqual(TEXT("Twenty metres is half volume"),BossAt(2000).Gain,.5f);
    TestTrue(TEXT("Just inside thirty metres remains audible"),BossAt(2999).Gain>0.f);
    TestEqual(TEXT("Thirty metres is silent"),BossAt(3000).Gain,0.f);
    TestEqual(TEXT("Beyond thirty metres is silent"),BossAt(4000).Gain,0.f);
    TestTrue(TEXT("Entering hearing range joins the same loop instead of starting it again"),
        BossAt(2000).Generation==Public.Generation&&BossAt(2000).StartedAtMs==100000&&FMath::IsNearlyEqual(BossAt(2000).StartSec,6.999f));
    BossInput.NowMs=107000;
    TestEqual(TEXT("Exactly five seconds after the last hit the loop stops"),BossAt(0).Gain,0.f);
    BossMusic.LastHitAtMs=107000;
    TestEqual(TEXT("Another hit renews the audible window"),BossAt(0).Gain,1.f);
    TestEqual(TEXT("Renewing the window does not restart the music"),BossAt(0).StartedAtMs,int64(100000));
    BossInput.NowMs=106999;
    TestEqual(TEXT("A hit renewal ahead of the sampled clock keeps the loop audible"),BossAt(0).Gain,1.f);
    TestTrue(TEXT("An ahead-of-clock renewal preserves the engagement and playback offset"),
        BossAt(0).StartedAtMs==100000&&FMath::IsNearlyEqual(BossAt(0).StartSec,6.999f));
    BossMusic.StartedAtMs=107000;
    TestEqual(TEXT("A future engagement cannot start music"),BossAt(0).Gain,0.f);
    BossInput.NowMs=107000;
    TestEqual(TEXT("An engagement starts when the sampled clock reaches its start"),BossAt(0).Gain,1.f);
    BossMusic.StartedAtMs=100000;
    BossInput.NowMs=107000;BossInput.bClock=false;
    TestEqual(TEXT("No shared clock means no Boss music"),BossAt(0).Gain,0.f);
    BossInput.bClock=true;BossInput.bFrontend=true;
    TestEqual(TEXT("The frontend never plays Boss music"),BossAt(0).Gain,0.f);
    BossInput.bFrontend=false;BossMusic.Generation++;
    TestEqual(TEXT("An acoustic projection from another match is silent"),BossAt(0).Gain,0.f);
    BossMusic.Generation=Public.Generation;
    for (const ELDBossPhase Phase:{ELDBossPhase::Pending,ELDBossPhase::Down,ELDBossPhase::Left})
    {Public.Boss.Phase=Phase;TestEqual(TEXT("An absent or dead Boss is silent"),BossAt(0).Gain,0.f);}
    Public.Boss.Phase=ELDBossPhase::Alive;
    for (const ELDMatchPhase Phase:{ELDMatchPhase::Rest,ELDMatchPhase::Results,ELDMatchPhase::Resetting})
    {Public.Phase=Phase;TestEqual(TEXT("Leaving the field stops Boss music"),BossAt(0).Gain,0.f);}
    Public.Phase=ELDMatchPhase::Development;Public.Timeline.Stage=ELDMatchStage::FinalField;
    TestEqual(TEXT("The final field cannot play an old Boss loop"),BossAt(0).Gain,0.f);

    // Ambience: the nearest marker's bed in a rest or a field, Street without markers, none outside the match's stages.
    const TArray<FLDAmbienceMarker> Markers={{FVector2D(0,0),ELDAmbience::Street},{FVector2D(5000,0),ELDAmbience::Coast},
        {FVector2D(0,5000),ELDAmbience::Mountain},{FVector2D(-5000,0),ELDAmbience::School}};
    auto Bed=[&](ELDMatchPhase Phase,const FVector2D& At,TConstArrayView<FLDAmbienceMarker> Points,bool bFrontend=false)
    {
        Public.Phase=Phase;FLDMusicInput Input;Input.Public=&Public;Input.bFrontend=bFrontend;
        return LDAudio::SelectAmbience(Input,At,Points);
    };
    TestTrue(TEXT("The listener hears the nearest marker's bed"),Bed(ELDMatchPhase::Development,FVector2D(4000,500),Markers)==ELDAmbience::Coast
        &&Bed(ELDMatchPhase::Development,FVector2D(-3000,0),Markers)==ELDAmbience::School
        &&Bed(ELDMatchPhase::Rest,FVector2D(300,4200),Markers)==ELDAmbience::Mountain
        &&Bed(ELDMatchPhase::CaptureOpen,FVector2D(1000,1000),Markers)==ELDAmbience::Street);
    TestTrue(TEXT("A level without markers plays the street"),Bed(ELDMatchPhase::Development,FVector2D(4000,0),{})==ELDAmbience::Street);
    for(const ELDMatchPhase Phase:{ELDMatchPhase::Lobby,ELDMatchPhase::Starting,ELDMatchPhase::Results,ELDMatchPhase::Closing,ELDMatchPhase::Faulted,ELDMatchPhase::Resetting})
    {TestTrue(FString::Printf(TEXT("Phase %d plays no ambience"),int32(Phase)),Bed(Phase,FVector2D(5000,0),Markers)==ELDAmbience::Count);}
    TestTrue(TEXT("The frontend plays no ambience"),Bed(ELDMatchPhase::Development,FVector2D(5000,0),Markers,true)==ELDAmbience::Count);
    // Weather: the live hotspot's bed, layered over the area bed whenever an area bed plays.
    auto Weather=[&](ELDMatchPhase Phase,bool bFrontend=false)
    {
        Public.Phase=Phase;FLDMusicInput Input;Input.Public=&Public;Input.bFrontend=bFrontend;
        TArray<ELDAudioCue> Out={ELDAudioCue::HitBasic};LDAudio::SelectWeather(Input,Out);return Out;
    };
    Public.Daily.Active=ELDDailyModifier::HideAndSeek;
    TestTrue(TEXT("A hotspot without weather plays no weather"),Weather(ELDMatchPhase::Development).IsEmpty());
    Public.Daily.Active=ELDDailyModifier::None;
    TestTrue(TEXT("No live hotspot plays no weather"),Weather(ELDMatchPhase::Development).IsEmpty());
    Public.Daily.Active=ELDDailyModifier::Typhoon;
    TestTrue(TEXT("The live weather hotspot plays its bed"),Weather(ELDMatchPhase::Development)==TArray<ELDAudioCue>({ELDAudioCue::WeatherTyphoon})
        &&Weather(ELDMatchPhase::CaptureOpen).Num()==1);
    Public.Daily.Active=ELDDailyModifier::Ice;
    TestTrue(TEXT("Ice plays the cold bed"),Weather(ELDMatchPhase::Development)==TArray<ELDAudioCue>({ELDAudioCue::WeatherCold}));
    TestTrue(TEXT("Weather plays only where an area bed plays"),Weather(ELDMatchPhase::Results).IsEmpty()&&Weather(ELDMatchPhase::Lobby).IsEmpty()
        &&Weather(ELDMatchPhase::Development,true).IsEmpty());
    Public.Generation=0;
    TestTrue(TEXT("An unknown room state plays no ambience"),Bed(ELDMatchPhase::Development,FVector2D(5000,0),Markers)==ELDAmbience::Count);
    TestTrue(TEXT("An unknown room state plays no weather"),Weather(ELDMatchPhase::Development).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDAudioCatalogAssetTest,"Lockdown.Rules.AudioCatalogAsset",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDAudioCatalogAssetTest::RunTest(const FString& Parameters)
{
    // The shipped catalog: every cue resolves to an imported one-shot routed through the single master chain.
    const auto* Catalog=LoadObject<ULDAudioCatalog>(nullptr,ULDAudioCatalog::AssetPath);
    if(!TestNotNull(TEXT("The Demo audio catalog asset exists"),Catalog)){return false;}
    ULDAudioCatalog::FResolved Out;FString Error;
    const bool bResolved=Catalog->Resolve(Out,Error);
    TestTrue(FString(TEXT("The Demo audio catalog resolves: "))+Error,bResolved);
    TestTrue(TEXT("The catalog uses SC_DemoMaster, SC_DemoMusic and SMix_DemoUser"),Catalog->MasterClass&&Catalog->UserMix&&Catalog->MusicClass
        &&Catalog->MasterClass->GetPathName()==ULDAudioCatalog::MasterClassPath&&Catalog->UserMix->GetPathName()==ULDAudioCatalog::UserMixPath
        &&Catalog->MusicClass->GetPathName()==ULDAudioCatalog::MusicClassPath&&Catalog->SfxClass&&Catalog->UIClass
        &&Catalog->SfxClass->GetPathName()==ULDAudioCatalog::SfxClassPath&&Catalog->UIClass->GetPathName()==ULDAudioCatalog::UIClassPath
        &&Catalog->AmbienceClass&&Catalog->AmbienceClass->GetPathName()==ULDAudioCatalog::AmbienceClassPath);
    if(!bResolved){return false;}
    bool bBedsLoop=true;
    for(int32 Kind=0;Kind<int32(ELDAmbience::Count);++Kind)
    {
        for(const USoundWave* Bed:Out.Cues[int32(LDAudio::AmbienceCue(ELDAmbience(Kind)))]) { bBedsLoop&=Bed&&Bed->bLooping&&Bed->Duration>=30.f; }
    }
    for(const ELDAudioCue Cue:{ELDAudioCue::WeatherRain,ELDAudioCue::WeatherCold,ELDAudioCue::WeatherTyphoon,ELDAudioCue::WeatherHeat})
    {
        for(const USoundWave* Bed:Out.Cues[int32(Cue)]) { bBedsLoop&=Bed&&Bed->bLooping&&Bed->Duration>=30.f; }
    }
    TestTrue(TEXT("Every imported area and weather bed is a long loop"),bBedsLoop);
    // Every stage loops its one track until the fade before the stage's end.
    bool bAllLoop=true;
    for(int32 Index=1;Index<int32(ELDMusicTrack::Count);++Index) { bAllLoop&=Out.Music[Index]&&Out.Music[Index]->bLooping; }
    TestTrue(TEXT("Every imported music track loops"),bAllLoop);
    return true;
}
#endif
