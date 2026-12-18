#include "Audio/LDAudioCueTracker.h"
#include "Audio/LDAudioTypes.h"
#include "Combat/LDCombatDirector.h"
#include "Framework/LDCombatReceiptLog.h"
#include "Misc/AutomationTest.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUD.h"
#include "UI/LDTerms.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace
{
FLDCombatActionReceipt BurstReceipt(uint64 Sequence,ELDCombatEntry Entry,ELDCombatPhase Phase,ELDCombatReject Reject)
{
    FLDCombatActionReceipt Receipt;Receipt.Generation=4;Receipt.Life=1;Receipt.Origin=ELDCombatRequestOrigin::Direct;
    Receipt.DirectSequence=Sequence;Receipt.Entry=Entry;Receipt.Phase=Phase;Receipt.Reject=Reject;
    return Receipt;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatReceiptBurstTest,"Lockdown.Rules.CombatReceiptBurst",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDCombatReceiptBurstTest::RunTest(const FString& Parameters)
{
    // Issue #14: two receipts arriving in one frame. Q's release is followed by W's windup before the HUD samples.
    FLDCombatReceiptLog Log;
    uint32 Seen=Log.Serial();
    TestTrue(TEXT("An empty log has no receipt"),Seen==0&&!Log.Latest());
    Log.Push(BurstReceipt(10,ELDCombatEntry::Dash,ELDCombatPhase::Finished,ELDCombatReject::None));
    Log.Push(BurstReceipt(11,ELDCombatEntry::W,ELDCombatPhase::Accepted,ELDCombatReject::None));
    TArray<ELDAudioCue> Out;
    {
        FLDAudioCueTracker NewestOnly;
        NewestOnly.ObserveCombatReceipt(*Log.Latest(),4,1,Out);
        TestTrue(TEXT("Reading only the newest receipt misses the earlier release"),Out.IsEmpty());
    }
    FLDAudioCueTracker Tracker;
    TArray<FLDCombatActionReceipt> Arrived;
    TestEqual(TEXT("Nothing left the window"),Log.ReadSince(Seen,Arrived),0u);
    TestTrue(TEXT("Both receipts arrive oldest first and the cursor reaches the newest"),Seen==2&&Arrived.Num()==2
        &&Arrived[0].DirectSequence==10&&Arrived[1].DirectSequence==11);
    for(const FLDCombatActionReceipt& Receipt:Arrived){Tracker.ObserveCombatReceipt(Receipt,4,1,Out);}
    TestTrue(TEXT("The earlier request's release sounds"),Out==TArray<ELDAudioCue>({ELDAudioCue::SelfDash}));
    Arrived.Reset();Out.Reset();
    Log.ReadSince(Seen,Arrived);
    TestTrue(TEXT("A read cursor never replays a receipt"),Arrived.IsEmpty()&&Seen==2);

    // A second presenter keeps its own cursor and still reads everything after it.
    uint32 Late=1;
    Log.ReadSince(Late,Arrived);
    TestTrue(TEXT("Each presenter reads from its own cursor"),Late==2&&Arrived.Num()==1&&Arrived[0].DirectSequence==11);
    Arrived.Reset();

    Log.Push(BurstReceipt(11,ELDCombatEntry::W,ELDCombatPhase::Finished,ELDCombatReject::None));
    Log.Push(BurstReceipt(12,ELDCombatEntry::Dash,ELDCombatPhase::Released,ELDCombatReject::None));
    Log.ReadSince(Seen,Arrived);
    for(const FLDCombatActionReceipt& Receipt:Arrived){Tracker.ObserveCombatReceipt(Receipt,4,1,Out);}
    TestTrue(TEXT("A skill and a dash released in one frame sound only the dash (skills sound at their presented release)"),
        Out==TArray<ELDAudioCue>({ELDAudioCue::SelfDash}));
    Out.Reset();
    for(const FLDCombatActionReceipt& Receipt:Arrived){Tracker.ObserveCombatReceipt(Receipt,4,1,Out);}
    TestTrue(TEXT("A release already sounded never sounds again"),Out.IsEmpty());

    const uint32 Mark=Log.Serial();
    TestNull(TEXT("Nothing after the mark matches"),Log.FindLatestSince(Mark,[](const FLDCombatActionReceipt&){return true;}));
    FLDCombatActionReceipt Refused=BurstReceipt(13,ELDCombatEntry::Q,ELDCombatPhase::Rejected,ELDCombatReject::Cooldown);
    Log.Push(Refused);
    Log.Push(BurstReceipt(14,ELDCombatEntry::W,ELDCombatPhase::Accepted,ELDCombatReject::None));
    const FLDCombatActionReceipt* Found=Log.FindLatestSince(Mark,[](const FLDCombatActionReceipt& Receipt){return Receipt.Phase==ELDCombatPhase::Rejected;});
    TestTrue(TEXT("A refusal followed by another receipt is still found after its mark"),Found&&Found->DirectSequence==13);

    // The toast line: every arrived receipt tells its notice once, in order; the lost protection once per life revision.
    TArray<FLDCombatActionReceipt> Frame;
    FLDCombatActionReceipt Broke=BurstReceipt(20,ELDCombatEntry::Q,ELDCombatPhase::Rejected,ELDCombatReject::Cooldown);
    Broke.bProtectionRemoved=true;Broke.LifeRevision=5;
    FLDCombatActionReceipt Again=Broke;Again.DirectSequence=22;
    FLDCombatActionReceipt Range=BurstReceipt(21,ELDCombatEntry::W,ELDCombatPhase::Rejected,ELDCombatReject::OutOfRange);
    FLDCombatActionReceipt Foreign=Range;Foreign.Generation=3;Foreign.Reject=ELDCombatReject::Dead;
    Frame={Broke,Again,Foreign,Range};
    uint64 Told=0;
    TestEqualSensitive(TEXT("Each distinct notice of the frame is told once in arrival order"),LDHUD::CombatReceiptsNotice(Frame,4,1,Told),
        TEXT("Q：")+LDHUD::CombatRejectText(ELDCombatReject::Cooldown)+TEXT(" · ")+LDTerms::ProtectionRemoved()+TEXT(" · W：")
        +LDHUD::CombatRejectText(ELDCombatReject::OutOfRange));
    TestEqual(TEXT("The told protection is remembered"),Told,uint64(5));
    Frame={Broke};
    TestEqualSensitive(TEXT("The same lost protection is not told twice"),LDHUD::CombatReceiptsNotice(Frame,4,1,Told),
        TEXT("Q：")+LDHUD::CombatRejectText(ELDCombatReject::Cooldown));
    Frame={Foreign};
    TestTrue(TEXT("Another match's receipt tells nothing"),LDHUD::CombatReceiptsNotice(Frame,4,1,Told).IsEmpty());

    // A cursor that fell more than the capacity behind learns how many receipts it missed; Clear keeps every cursor valid.
    FLDCombatReceiptLog Full;
    uint32 Behind=0;
    for(int32 Index=0;Index<FLDCombatReceiptLog::Capacity+3;++Index){Full.Push(BurstReceipt(100+Index,ELDCombatEntry::Q,ELDCombatPhase::Accepted,ELDCombatReject::None));}
    Arrived.Reset();
    TestEqual(TEXT("Receipts pushed out of the window are counted"),Full.ReadSince(Behind,Arrived),3u);
    TestTrue(TEXT("The kept window starts after the evicted receipts"),Arrived.Num()==FLDCombatReceiptLog::Capacity
        &&Arrived[0].DirectSequence==103&&Behind==Full.Serial());
    Full.Clear();
    Arrived.Reset();
    TestTrue(TEXT("Clear forgets the receipts but keeps the serial"),Full.Serial()==uint32(FLDCombatReceiptLog::Capacity+3)&&!Full.Latest()
        &&Full.ReadSince(Behind,Arrived)==0&&Arrived.IsEmpty());
    Full.Push(BurstReceipt(200,ELDCombatEntry::Q,ELDCombatPhase::Accepted,ELDCombatReject::None));
    Full.ReadSince(Behind,Arrived);
    TestTrue(TEXT("A receipt after Clear continues the serial"),Arrived.Num()==1&&Arrived[0].DirectSequence==200&&Behind==Full.Serial());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatRefusalFeedbackTest,"Lockdown.Rules.CombatRefusalFeedback",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDCombatRefusalFeedbackTest::RunTest(const FString& Parameters)
{
    auto* HUD=NewObject<ULDHUD>();
    HUD->ActionSlots.SetNum(4);
    HUD->bLaneInCombat=true;
    HUD->ShowSkillRefusal(BurstReceipt(41,ELDCombatEntry::W,ELDCombatPhase::Rejected,ELDCombatReject::Cooldown),1,TEXT("R"),{},10.);
    TestTrue(TEXT("A rejected skill explains the cooldown immediately on the rebound key"),
        HUD->PersonalNotices.Num()==1&&HUD->PersonalNotices[0].Lead==TEXT("R")&&HUD->PersonalNotices[0].Text.Contains(TEXT("冷却")));
    HUD->ShowSkillRefusal(BurstReceipt(42,ELDCombatEntry::W,ELDCombatPhase::Rejected,ELDCombatReject::Cancelled),1,TEXT("R"),{},11.);
    TestEqual(TEXT("Cancelling does not add a refusal"),HUD->PersonalNotices.Num(),1);
    // FB-05: a server refusal of a slot press sounds the reject cue, throttled so a held key cannot spam it.
    FLDAudioCueTracker Tracker;
    TArray<ELDAudioCue> Out;
    Tracker.ObserveCombatRefusal(BurstReceipt(1,ELDCombatEntry::Q,ELDCombatPhase::Rejected,ELDCombatReject::Cooldown),4,1,10.,Out);
    TestTrue(TEXT("A refused Q sounds the reject cue"),Out==TArray<ELDAudioCue>({ELDAudioCue::UIReject}));
    Out.Reset();
    Tracker.ObserveCombatRefusal(BurstReceipt(2,ELDCombatEntry::Q,ELDCombatPhase::Rejected,ELDCombatReject::Cooldown),4,1,10.1,Out);
    TestTrue(TEXT("A held key's next refusal inside the repeat window stays quiet"),Out.IsEmpty());
    Tracker.ObserveCombatRefusal(BurstReceipt(3,ELDCombatEntry::W,ELDCombatPhase::Rejected,ELDCombatReject::MomentumShort),4,1,
        10.+FLDAudioCueTracker::RejectRepeatSeconds,Out);
    TestTrue(TEXT("After the window a refusal sounds again"),Out==TArray<ELDAudioCue>({ELDAudioCue::UIReject}));
    Out.Reset();
    Tracker.ObserveCombatRefusal(BurstReceipt(4,ELDCombatEntry::Basic,ELDCombatPhase::Rejected,ELDCombatReject::OutOfRange),4,1,20.,Out);
    TestTrue(TEXT("A refused basic attack the player pressed sounds the reject cue"),Out==TArray<ELDAudioCue>({ELDAudioCue::UIReject}));
    Out.Reset();
    Tracker.ObserveCombatRefusal(BurstReceipt(5,ELDCombatEntry::E,ELDCombatPhase::Rejected,ELDCombatReject::Cancelled),4,1,21.,Out);
    Tracker.ObserveCombatRefusal(BurstReceipt(6,ELDCombatEntry::E,ELDCombatPhase::Accepted,ELDCombatReject::None),4,1,22.,Out);
    Tracker.ObserveCombatRefusal(BurstReceipt(7,ELDCombatEntry::E,ELDCombatPhase::Rejected,ELDCombatReject::Cooldown),3,1,23.,Out);
    FLDCombatActionReceipt NavBasic=BurstReceipt(9,ELDCombatEntry::Basic,ELDCombatPhase::Rejected,ELDCombatReject::OutOfRange);
    NavBasic.Origin=ELDCombatRequestOrigin::Nav;
    Tracker.ObserveCombatRefusal(NavBasic,4,1,24.,Out);
    TestTrue(TEXT("A cancel, an acceptance, another match's refusal and an order's basic attack stay quiet"),Out.IsEmpty());

    // CB-04: a locked release that whiffed says so and what it cost, from the director's miss terms.
    const FLDCombatActionReceipt Whiff=BurstReceipt(8,ELDCombatEntry::Q,ELDCombatPhase::Rejected,ELDCombatReject::LockMissOutOfRange);
    const FString Notice=LDHUD::CombatReceiptNotice(Whiff);
    const FString Seconds=FString::Printf(TEXT("冷却 %lld 秒"),ALDCombatDirector::LockMissCooldownMs/1000);
    TestTrue(TEXT("The whiff notice names the whiff, the momentum paid and the cooldown"),Notice.Contains(TEXT("打空"))
        &&Notice.Contains(TEXT("劲"))&&Notice.Contains(Seconds)&&!Notice.Contains(TEXT("未执行")));
    TestTrue(TEXT("Each whiff cause reads differently from a plain range refusal"),
        LDHUD::CombatRejectText(ELDCombatReject::LockMissOutOfRange)!=LDHUD::CombatRejectText(ELDCombatReject::OutOfRange)
        &&LDHUD::CombatRejectText(ELDCombatReject::LockMissBlocked)!=LDHUD::CombatRejectText(ELDCombatReject::LockMissBroken)
        &&!LDHUD::CombatRejectText(ELDCombatReject::LockMissBroken).StartsWith(TEXT("未知")));
    // A new lock refused inside the target's lock_break window names it, not a plain unavailable target, and is no whiff.
    const FLDCombatActionReceipt Unlockable=BurstReceipt(9,ELDCombatEntry::Q,ELDCombatPhase::Rejected,ELDCombatReject::TargetUnlockable);
    TestTrue(TEXT("A lock refused by lock_break says the target broke the lock"),
        LDHUD::CombatRejectText(ELDCombatReject::TargetUnlockable).Contains(TEXT("甩开了锁定"))
        &&LDHUD::CombatRejectText(ELDCombatReject::TargetUnlockable)!=LDHUD::CombatRejectText(ELDCombatReject::TargetUnavailable)
        &&!LDHUD::CombatReceiptNotice(Unlockable).Contains(TEXT("打空")));
    TestTrue(TEXT("The slot flash of a whiff says it whiffed"),
        LDHUD::CombatReceiptSlotNotice(Whiff,{},0).Contains(TEXT("打空")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatPrimeAndRefusalFlashTest,"Lockdown.Rules.CombatPrimeAndRefusalFlash",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDCombatPrimeAndRefusalFlashTest::RunTest(const FString& Parameters)
{
    // P1-B 拒收有声快闪: a refusal flashes two characters over its slot top for RefusalFlashSeconds; the three named reasons read
    // 冷却 / 被控 / 缺劲, and a cancel flashes nothing.
    auto* HUD=NewObject<ULDHUD>();
    HUD->ActionSlots.SetNum(4);
    HUD->bLaneInCombat=true;
    HUD->ShowSkillRefusal(BurstReceipt(51,ELDCombatEntry::Q,ELDCombatPhase::Rejected,ELDCombatReject::Cooldown),0,TEXT("Q"),{},30.);
    TestTrue(TEXT("A cooldown refusal flashes 冷却 on its slot from the refusal on"),
        HUD->ActionSlots[0].RefusalFlash==TEXT("冷却")&&HUD->ActionSlots[0].RefusalFlashAt==30.);
    HUD->ShowSkillRefusal(BurstReceipt(52,ELDCombatEntry::W,ELDCombatPhase::Rejected,ELDCombatReject::Cancelled),1,TEXT("W"),{},31.);
    TestTrue(TEXT("A cancel flashes nothing"),HUD->ActionSlots[1].RefusalFlash.IsEmpty()&&HUD->ActionSlots[1].RefusalFlashAt<0.);
    TestTrue(TEXT("Control and momentum refusals read 被控 and 缺劲"),
        LDHUD::RefusalFlashLabel(ELDCombatReject::ControlBlocked)==TEXT("被控")&&LDHUD::RefusalFlashLabel(ELDCombatReject::MomentumShort)==TEXT("缺劲"));
    bool bTwo=true;
    for(const ELDCombatReject Reject:{ELDCombatReject::HealthShort,ELDCombatReject::Busy,ELDCombatReject::OutOfRange,ELDCombatReject::Blocked,
        ELDCombatReject::TargetUnavailable,ELDCombatReject::LockMissOutOfRange,ELDCombatReject::Dead})
    {bTwo&=LDHUD::RefusalFlashLabel(Reject).Len()==2;}
    TestTrue(TEXT("Every other final refusal a slot can meet flashes two characters"),bTwo);
    TestTrue(TEXT("A protocol refusal flashes nothing (its lane line explains it)"),
        LDHUD::RefusalFlashLabel(ELDCombatReject::StaleRequest).IsEmpty()&&LDHUD::RefusalFlashLabel(ELDCombatReject::None).IsEmpty());
    TestTrue(TEXT("An empty slot's refusal flashes no word (the slot already looks empty)"),
        LDHUD::RefusalFlashLabel(ELDCombatReject::SourceUnavailable).IsEmpty()&&LDHUD::RefusalFlashLabel(ELDCombatReject::StaleSource).IsEmpty());
    // The muffled thud repeats at most every 120 ms (user-approved P1-B), so a deliberate re-press is heard.
    FLDAudioCueTracker Tracker;
    TArray<ELDAudioCue> Out;
    Tracker.ObserveCombatRefusal(BurstReceipt(61,ELDCombatEntry::Q,ELDCombatPhase::Rejected,ELDCombatReject::Cooldown),4,1,40.,Out);
    TestEqual(TEXT("The first refusal sounds"),Out.Num(),1);
    Out.Reset();
    Tracker.ObserveCombatRefusal(BurstReceipt(62,ELDCombatEntry::Q,ELDCombatPhase::Rejected,ELDCombatReject::Cooldown),4,1,40.13,Out);
    TestEqual(TEXT("A refusal 130 ms later sounds again"),Out.Num(),1);

    // P1-B 预输入上膛: the chambered Queued receipt turns the slot's ring once; the same request's later answer ends it.
    LDHUD::FSlotPrime Prime;
    FLDCombatActionReceipt Chambered=BurstReceipt(70,ELDCombatEntry::E,ELDCombatPhase::Queued,ELDCombatReject::None);
    Chambered.bBuffered=true;
    const FLDCombatActionReceipt PlainQueued=BurstReceipt(71,ELDCombatEntry::E,ELDCombatPhase::Queued,ELDCombatReject::None);
    TestFalse(TEXT("An ordinary Queued receipt chambers nothing"),LDHUD::StepSlotPrime(Prime,PlainQueued,50.)||LDHUD::SlotPrimed(Prime,50.));
    TestTrue(TEXT("A buffered receipt chambers the press and sounds once"),LDHUD::StepSlotPrime(Prime,Chambered,50.)&&LDHUD::SlotPrimed(Prime,50.1));
    TestFalse(TEXT("Its repeat (the stored Queued copy) sounds no second time"),LDHUD::StepSlotPrime(Prime,Chambered,50.05));
    LDHUD::StepSlotPrime(Prime,BurstReceipt(69,ELDCombatEntry::E,ELDCombatPhase::Finished,ELDCombatReject::None),50.1);
    TestTrue(TEXT("Another request's answer leaves it chambered"),LDHUD::SlotPrimed(Prime,50.15));
    LDHUD::StepSlotPrime(Prime,BurstReceipt(70,ELDCombatEntry::E,ELDCombatPhase::Accepted,ELDCombatReject::None),50.2);
    TestFalse(TEXT("Its own acceptance ends the chamber"),LDHUD::SlotPrimed(Prime,50.25));
    LDHUD::FSlotPrime Lost;
    LDHUD::StepSlotPrime(Lost,Chambered,60.);
    TestTrue(TEXT("A chamber whose answer never comes stops turning after PrimedSeconds"),
        LDHUD::SlotPrimed(Lost,60.+LDHUD::PrimedSeconds-.01)&&!LDHUD::SlotPrimed(Lost,60.+LDHUD::PrimedSeconds));
    return true;
}
#endif
