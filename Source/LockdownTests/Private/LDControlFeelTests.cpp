#include "Navigation/LDOrderRules.h"
#include "Navigation/LDPathSteering.h"
#include "Navigation/LDNavigationComponent.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDCombatControlRules.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatPreInput.h"
#include "Combat/LDSkillCraft.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDGameState.h"
#include "Framework/LDMatchProviders.h"
#include "Framework/LDPlayerController.h"
#include "Region/LDMapDefinition.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UI/LDControlSettings.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "LDTestWorld.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include <limits>

bool LDTestRunDashOrderRetention(FAutomationTestBase& Test);

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelHeldMoveTest, "Lockdown.Rules.DemoControlFeel.HeldMove",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDControlFeelHeldMoveTest::RunTest(const FString& Parameters)
{
    using namespace LDOrderRules;
    const FVector Sent(100, 200, 0);
    const FVector Far = Sent + FVector(HeldMoveShiftCm, 0, 0);
    TestTrue(TEXT("A held button repeats once the interval passed and the pointer's ground moved"),
        ShouldRepeatHeldMove(10.0 + HeldMoveRepeatSeconds, 10.0, Sent, Far));
    TestFalse(TEXT("Never more than eight orders a second"),
        ShouldRepeatHeldMove(10.0 + HeldMoveRepeatSeconds - .001, 10.0, Sent, Far));
    TestTrue(TEXT("The interval caps the rate at eight a second"), FMath::IsNearlyEqual(1.0 / HeldMoveRepeatSeconds, 8.0));
    TestFalse(TEXT("A still pointer sends nothing more"),
        ShouldRepeatHeldMove(20.0, 10.0, Sent, Sent + FVector(HeldMoveShiftCm - 1.0, 0, 0)));
    TestFalse(TEXT("Height alone is no new ground point"),
        ShouldRepeatHeldMove(20.0, 10.0, Sent, Sent + FVector(0, 0, 500)));
    const double NaN = std::numeric_limits<double>::quiet_NaN();
    TestFalse(TEXT("A non-finite clock or point repeats nothing"),
        ShouldRepeatHeldMove(NaN, 10.0, Sent, Far) || ShouldRepeatHeldMove(20.0, NaN, Sent, Far)
        || ShouldRepeatHeldMove(20.0, 10.0, Sent, FVector(NaN, 0, 0)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelKnockbackOrderHoldTest, "Lockdown.Rules.DemoControlFeel.KnockbackOrderHold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelBlinkPressTest, "Lockdown.Rules.DemoControlFeel.BlinkPress",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// S0 x blink_back: inside the window a cooling key recasts at once whatever its skill aims with; outside it a self skill and
// a QuickCast aimed skill hold for the preview.
bool FLDControlFeelBlinkPressTest::RunTest(const FString& Parameters)
{
    using namespace LDOrderRules;
    const int64 Now = 10000;
    TestTrue(TEXT("A cooling key inside its window with no charge ready recasts"), BlinkRecastReady(Now + 3000, Now + 5000, 1, 8000, Now));
    TestFalse(TEXT("A closed window does not"), BlinkRecastReady(Now, Now + 5000, 1, 8000, Now));
    TestFalse(TEXT("A ready key casts anew instead"), BlinkRecastReady(Now + 3000, Now, 1, 8000, Now));
    TestFalse(TEXT("A spare charge casts anew instead"), BlinkRecastReady(Now + 3000, Now + 1000, 2, 8000, Now));
    TestTrue(TEXT("A ground skill under QuickCast in the window blinks, never holding a slam preview"),
        SkillPressStep(true, false, true, false, true, true, false) == ESkillPress::Blink);
    TestTrue(TEXT("An aimed skill without QuickCast in the window blinks too, never arming"),
        SkillPressStep(true, false, true, false, false, true, false) == ESkillPress::Blink);
    TestTrue(TEXT("A self skill in the window blinks"), SkillPressStep(true, true, false, false, false, true, false) == ESkillPress::Blink);
    TestTrue(TEXT("A self skill in the window blinks under the hold switch too"),
        SkillPressStep(true, true, false, false, false, true, true) == ESkillPress::Blink);
    TestTrue(TEXT("Outside it a QuickCast aimed skill holds"), SkillPressStep(true, false, true, false, true, false, false) == ESkillPress::Hold);
    TestTrue(TEXT("Outside it a self skill under 自施技能长按预览 holds"),
        SkillPressStep(true, true, false, false, false, false, true) == ESkillPress::Hold);
    TestTrue(TEXT("Outside it a self skill fires on its press by default"),
        SkillPressStep(true, true, false, false, true, false, false) == ESkillPress::Activate);
    TestTrue(TEXT("Without QuickCast an aimed skill arms"), SkillPressStep(true, false, true, false, false, false, true) == ESkillPress::Activate);
    TestTrue(TEXT("The D still fires on its press"), SkillPressStep(true, false, true, true, true, true, true) == ESkillPress::Activate);
    TestTrue(TEXT("An empty slot goes to the server as before"), SkillPressStep(false, false, false, false, true, true, true) == ESkillPress::Activate);
    return true;
}

// P1-A: a spatial order a push left unplannable waits mid-air, then is tried in the first pass after the landing; an intent
// older than the fresh window is dropped instead of executed late, even when the body lands on that same step.
bool FLDControlFeelKnockbackOrderHoldTest::RunTest(const FString& Parameters)
{
    using namespace LDOrderRules;
    const int64 Since = 10000;
    TestTrue(TEXT("Still off its feet within the window: the order waits, never steering the body"),
        AirborneOrderStep(true, Since, Since) == EAirborneOrder::Hold
        && AirborneOrderStep(true, Since, Since + KnockbackOrderFreshMs) == EAirborneOrder::Hold);
    TestTrue(TEXT("Landed: the newest held order is tried in that same pass"), AirborneOrderStep(false, Since, Since + 1) == EAirborneOrder::Retry);
    TestTrue(TEXT("Still in the air past the window: it expires instead of waiting on"),
        AirborneOrderStep(true, Since, Since + KnockbackOrderFreshMs + 1) == EAirborneOrder::Expired);
    TestTrue(TEXT("Held 349 ms, landing on that step: admitted"), AirborneOrderStep(false, Since, Since + 349) == EAirborneOrder::Retry);
    TestTrue(TEXT("Held 351 ms, landing on that step: expired, never admitted late"),
        AirborneOrderStep(false, Since, Since + 351) == EAirborneOrder::Expired);
    TestTrue(TEXT("A clock behind the hold is no fresh window"), AirborneOrderStep(false, Since, Since - 1) == EAirborneOrder::Expired);
    TestTrue(TEXT("Only an order at most the window old is fresh"), AirborneOrderFresh(Since, Since + KnockbackOrderFreshMs)
        && !AirborneOrderFresh(Since, Since + KnockbackOrderFreshMs + 1) && !AirborneOrderFresh(Since, Since - 1));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelGroundOverreachTest, "Lockdown.Rules.DemoControlFeel.GroundOverreach",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// P1-B 地面投掷超射程规则 (拍板项 1): the one rule the server's CastPoint admission and the owner's aim preview share, the
// precise-placement judgement by effect op, and the overreach byte the order carries.
bool FLDControlFeelGroundOverreachTest::RunTest(const FString& Parameters)
{
    using namespace LDOrderRules;
    const FVector Foot(100., 200., 50.);
    const double Range = 650.;
    const FVector Near = Foot + FVector(300., 400., 30.);   // 500 cm away
    const FVector Far = Foot + FVector(600., 800., -20.);   // 1000 cm away
    FVector Out;
    TestTrue(TEXT("Within range every rule lands on the clicked point"),
        GroundCastPlan(Foot, Near, Range, ELDGroundOverreach::Smart, false, Out) == EGroundCast::InReach && Out.Equals(Near)
        && GroundCastPlan(Foot, Near, Range, ELDGroundOverreach::ClampAll, true, Out) == EGroundCast::InReach && Out.Equals(Near)
        && GroundCastPlan(Foot, Near, Range, ELDGroundOverreach::ApproachAll, false, Out) == EGroundCast::InReach && Out.Equals(Near));
    TestTrue(TEXT("Smart: a bombardment beyond range casts at once on the rim toward the click"),
        GroundCastPlan(Foot, Far, Range, ELDGroundOverreach::Smart, false, Out) == EGroundCast::ClampToRange
        && FMath::IsNearlyEqual(FVector::Dist2D(Foot, Out), Range, 1e-6)
        && FVector(Out - Foot).GetSafeNormal2D().Equals(FVector(Far - Foot).GetSafeNormal2D(), 1e-9)
        && FMath::IsNearlyEqual(Out.Z, Foot.Z));
    TestTrue(TEXT("Smart: a wall, mine, tape or stake beyond range walks in and keeps the clicked point"),
        GroundCastPlan(Foot, Far, Range, ELDGroundOverreach::Smart, true, Out) == EGroundCast::Approach && Out.Equals(Far));
    TestTrue(TEXT("ClampAll casts even a precise placement on the rim"),
        GroundCastPlan(Foot, Far, Range, ELDGroundOverreach::ClampAll, true, Out) == EGroundCast::ClampToRange
        && FMath::IsNearlyEqual(FVector::Dist2D(Foot, Out), Range, 1e-6));
    TestTrue(TEXT("ApproachAll walks every ground skill in"),
        GroundCastPlan(Foot, Far, Range, ELDGroundOverreach::ApproachAll, false, Out) == EGroundCast::Approach && Out.Equals(Far));
    TestTrue(TEXT("The walk-in rule follows the setting and the placement alone"),
        !GroundOverreachApproaches(ELDGroundOverreach::Smart, false) && GroundOverreachApproaches(ELDGroundOverreach::Smart, true)
        && !GroundOverreachApproaches(ELDGroundOverreach::ClampAll, true) && GroundOverreachApproaches(ELDGroundOverreach::ApproachAll, false));

    ELDGroundOverreach Read = ELDGroundOverreach::ClampAll;
    TestTrue(TEXT("Every known overreach byte reads back"), ReadGroundOverreach(0, Read) && Read == ELDGroundOverreach::Smart
        && ReadGroundOverreach(2, Read) && Read == ELDGroundOverreach::ApproachAll);
    TestTrue(TEXT("An unknown overreach byte is refused and read as Smart"),
        !ReadGroundOverreach(uint8(ELDGroundOverreach::Count), Read) && Read == ELDGroundOverreach::Smart && !ReadGroundOverreach(200, Read));
    FLDSpatialOrderRequest Cast;
    Cast.Identity.Order = 1;
    Cast.Kind = ELDSpatialOrderKind::CastPoint;
    Cast.GroundOverreach = uint8(ELDGroundOverreach::ApproachAll);
    TestTrue(TEXT("A ground cast order carries a known overreach rule"), Cast.HasValidShape());
    Cast.GroundOverreach = uint8(ELDGroundOverreach::Count);
    TestFalse(TEXT("A ground cast order with an unknown overreach rule is malformed"), Cast.HasValidShape());
    FLDSpatialOrderRequest Move;
    Move.Identity.Order = 1;
    Move.Kind = ELDSpatialOrderKind::MoveGround;
    Move.GroundOverreach = uint8(ELDGroundOverreach::ClampAll);
    TestFalse(TEXT("Only a ground cast order may carry an overreach rule"), Move.HasValidShape());
    FLDSpatialOrderRequest Other = Cast;
    Other.GroundOverreach = uint8(ELDGroundOverreach::ClampAll);
    Cast.GroundOverreach = uint8(ELDGroundOverreach::Smart);
    TestFalse(TEXT("A replayed order with another overreach rule is not the same terms"), Other.SameTerms(Cast));

    const auto Effects = [](std::initializer_list<ELDDemoEffectOp> Ops)
    {
        TArray<FLDDemoEffectDefinition> Rows;
        for (const ELDDemoEffectOp Op : Ops) { Rows.AddDefaulted_GetRef().Opcode = uint16(Op); }
        return Rows;
    };
    TestTrue(TEXT("A wall, a mine, a tape and a link stake are precise placements"),
        LDSkillCraft::PrecisePlacement(Effects({ELDDemoEffectOp::GroundImpact, ELDDemoEffectOp::Damage, ELDDemoEffectOp::Bag}))
        && LDSkillCraft::PrecisePlacement(Effects({ELDDemoEffectOp::ContactTrap}))
        && LDSkillCraft::PrecisePlacement(Effects({ELDDemoEffectOp::Tape}))
        && LDSkillCraft::PrecisePlacement(Effects({ELDDemoEffectOp::LinkLine})));
    TestFalse(TEXT("An impact, a lasting zone or a ground mark casts at the rim"),
        LDSkillCraft::PrecisePlacement(Effects({ELDDemoEffectOp::GroundImpact, ELDDemoEffectOp::Damage, ELDDemoEffectOp::Zone,
            ELDDemoEffectOp::ZoneDamage, ELDDemoEffectOp::ZoneSlow, ELDDemoEffectOp::GroundMark, ELDDemoEffectOp::Knockback})));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelPreInputTest, "Lockdown.Rules.DemoControlFeel.PreInput",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDControlFeelPreInputTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatPreInput;
    FLDCombatOwnerView View;
    View.bHasBody = true;
    View.ActionEntry = ELDCombatEntry::Q;
    View.ActionPhase = ELDCombatPhase::Accepted;
    View.ActionReleaseAtMs = 1200;
    TestTrue(TEXT("An own ability still winding up holds the next press"), IsWindingUp(View, 1000));
    TestFalse(TEXT("At its release the held press goes out"), IsWindingUp(View, 1200));
    TestTrue(TEXT("Without a clock the accepted phase alone holds it"), IsWindingUp(View, 0));
    View.ActionPhase = ELDCombatPhase::Finished;
    TestFalse(TEXT("A finished action holds nothing"), IsWindingUp(View, 1000));
    View.ActionPhase = ELDCombatPhase::Accepted;
    View.ActionEntry = ELDCombatEntry::Basic;
    TestFalse(TEXT("A basic swing is interrupted by an ability, so it holds nothing"), IsWindingUp(View, 1000));
    View.ActionEntry = ELDCombatEntry::W;
    View.bHasBody = false;
    TestFalse(TEXT("No body holds nothing"), IsWindingUp(View, 1000));
    TestTrue(TEXT("The server holds a press that met the own ability windup within 450 ms, through its release moment"),
        ServerHolds(ELDCombatEntry::W, true, 1200, 1000) && ServerHolds(ELDCombatEntry::Dash, true, 1200, 1200)
        && ServerHolds(ELDCombatEntry::E, true, 1450, 1000));
    TestFalse(TEXT("The server holds nothing without an own ability windup, for a basic, or past the 450 ms hold"),
        ServerHolds(ELDCombatEntry::W, false, 0, 1000) || ServerHolds(ELDCombatEntry::Basic, true, 1200, 1000)
        || ServerHolds(ELDCombatEntry::E, true, 1451, 1000));
    TestTrue(TEXT("Q, W, E and the innate D dash are Direct entries"),
        IsDirectEntry(ELDCombatEntry::Q) && IsDirectEntry(ELDCombatEntry::W)
        && IsDirectEntry(ELDCombatEntry::E) && IsDirectEntry(ELDCombatEntry::Dash)
        && !IsDirectEntry(ELDCombatEntry::Basic) && !IsDirectEntry(ELDCombatEntry::None));
    TestTrue(TEXT("The D dash fires toward the pointer on the press; Q/W/E still arm"),
        FiresOnPress(ELDCombatEntry::Dash) && !FiresOnPress(ELDCombatEntry::Q) && !FiresOnPress(ELDCombatEntry::W)
        && !FiresOnPress(ELDCombatEntry::E)
        && !FiresOnPress(ELDCombatEntry::Basic));
    TestTrue(TEXT("A held press lives inside the 450 ms 2-step FIFO window"),
        HoldWindowMs == 450 && FMath::IsNearlyEqual(HoldSeconds, 0.45) && MaxBufferedSteps == 2);

    // 2-step FIFO covering Direct, GroundPoint and Unit casts: 3rd buffered press evicts the oldest and keeps newest 2 in order.
    TArray<FPendingCombatIntent> Queue;
    TOptional<FPendingCombatIntent> Evicted;
    FPendingCombatIntent Step1{ELDCombatEntry::W, ELDCombatPreInputMode::GroundPoint};
    FPendingCombatIntent Step2{ELDCombatEntry::E, ELDCombatPreInputMode::Unit};
    FPendingCombatIntent Step3{ELDCombatEntry::Dash, ELDCombatPreInputMode::Direct};
    EnqueueFIFO(Queue, MoveTemp(Step1), Evicted);
    TestTrue(TEXT("First buffered step enters without eviction"), !Evicted.IsSet() && Queue.Num() == 1);
    EnqueueFIFO(Queue, MoveTemp(Step2), Evicted);
    TestTrue(TEXT("GroundPoint -> Unit both fit in the 2-step FIFO behind an active Direct windup"),
        !Evicted.IsSet() && Queue.Num() == 2
        && Queue[0].CastMode == ELDCombatPreInputMode::GroundPoint && Queue[1].CastMode == ELDCombatPreInputMode::Unit);
    EnqueueFIFO(Queue, MoveTemp(Step3), Evicted);
    TestTrue(TEXT("A third buffered key evicts the oldest and retains the latest 2 steps in FIFO order"),
        Evicted.IsSet() && Evicted->Entry == ELDCombatEntry::W && Queue.Num() == 2
        && Queue[0].Entry == ELDCombatEntry::E && Queue[1].Entry == ELDCombatEntry::Dash);
    // Out-of-order RPC arrival with DirectSequence preserves true press order (N before N+1).
    Queue.Reset();
    FPendingCombatIntent Later{ELDCombatEntry::W, ELDCombatPreInputMode::GroundPoint};
    Later.Action.DirectSequence = 11;
    FPendingCombatIntent Earlier{ELDCombatEntry::Q, ELDCombatPreInputMode::Direct};
    Earlier.Action.DirectSequence = 10;
    EnqueueFIFO(Queue, MoveTemp(Later), Evicted);
    EnqueueFIFO(Queue, MoveTemp(Earlier), Evicted);
    TestTrue(TEXT("DirectSequence ordering keeps press 10 ahead of press 11 across Direct and GroundPoint paths"),
        Queue.Num() == 2 && Queue[0].Action.DirectSequence == 10 && Queue[1].Action.DirectSequence == 11);
    TestTrue(TEXT("Hard CC outlasting the remaining windup by > 450ms clears the buffer"),
        !ShouldClearForHardControl(1650, 1200) && ShouldClearForHardControl(1651, 1200));

    // D 丝滑档: the innate D no longer stops short of an engaged enemy (LDBuildPrimitivesTests DashEngagedStop); a dash that
    // did not move at all (no legal ground ahead) still completes at its end.
    FLDCombatVoluntaryDash ClampedZeroDash;
    ClampedZeroDash.StartFootCm = FVector::ZeroVector;
    ClampedZeroDash.EndMs = 1001;
    ClampedZeroDash.bClampedStop = true;
    TestTrue(TEXT("A zero-displacement clamped stop dash still completes naturally at EndMs"),
        LDCombatControl::DashCompleted(ClampedZeroDash, 1001, FVector::ZeroVector));
    // D 冲刺取消: D pressed in the own unreleased Q/W/E windup cancels it and dashes now.
    TestTrue(TEXT("D pressed while the own Q/W/E windup has not released cancels it"),
        DashCancelsWindup(ELDCombatEntry::Dash, true, ELDCombatEntry::Q, 1200, 1000)
        && DashCancelsWindup(ELDCombatEntry::Dash, true, ELDCombatEntry::E, 1001, 1000));
    TestFalse(TEXT("Nothing cancels a released windup, a basic swing (interrupted anyway), the D itself, or for another key"),
        DashCancelsWindup(ELDCombatEntry::Dash, true, ELDCombatEntry::W, 1200, 1200)
        || DashCancelsWindup(ELDCombatEntry::Dash, false, ELDCombatEntry::Basic, 1200, 1000)
        || DashCancelsWindup(ELDCombatEntry::Dash, true, ELDCombatEntry::Dash, 1200, 1000)
        || DashCancelsWindup(ELDCombatEntry::Q, true, ELDCombatEntry::W, 1200, 1000));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelSourceBufferTest, "Lockdown.Rules.DemoControlFeel.SourceBuffer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDControlFeelSourceBufferTest::RunTest(const FString& Parameters)
{
    FLDTestWorld Fixture(false);UWorld* World=Fixture.World;
    if (!TestNotNull(TEXT("Source buffer fixture world"),World)) { return false; }
    auto* PC=World->SpawnActor<ALDPlayerController>();
    if (!TestNotNull(TEXT("Source buffer controller"),PC)) { return false; }
    PC->OwnerState.Match=1;
    PC->OwnerState.Life=1;
    PC->LatestCombatView.Generation=PC->CombatView.Generation=1;
    PC->LatestCombatView.Life=PC->CombatView.Life=1;
    PC->LatestCombatView.SourceRevision=PC->CombatView.SourceRevision=5;
    PC->LatestCombatView.Revision=1;
    PC->CombatView.Revision=2;
    PC->QueuedCombat.Entry=ELDCombatEntry::Q;
    PC->QueuedCombat.SourceRevision=5;
    PC->OnRep_CombatView();
    TestEqual(TEXT("An ordinary action update preserves the held intent"),PC->QueuedCombat.Entry,ELDCombatEntry::Q);
    PC->CombatView.Revision=3;
    PC->CombatView.SourceRevision=6;
    PC->OnRep_CombatView();
    TestEqual(TEXT("Changing skills drops the old source's buffered aim"),PC->QueuedCombat.Entry,ELDCombatEntry::None);
    PC->QueuedCombat.Entry=ELDCombatEntry::W;
    PC->CombatView.Generation=2;
    PC->CombatView.Revision=1;
    PC->OnRep_CombatView();
    TestEqual(TEXT("A new match cannot inherit a buffered action"),PC->QueuedCombat.Entry,ELDCombatEntry::None);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelShiftQueueTest, "Lockdown.Rules.DemoControlFeel.ShiftQueue",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDControlFeelShiftQueueTest::RunTest(const FString& Parameters)
{
    using namespace LDOrderRules;
    TestEqual(TEXT("At most eight steps wait in the shift queue (2026-11-06 decision)"), MaxQueuedSteps, 8);
    TestTrue(TEXT("The head starts once nothing holds the body"), QueueHeadDue(false, false, false));
    TestFalse(TEXT("A pending request goes first"), QueueHeadDue(true, false, false));
    TestFalse(TEXT("The current order runs to its end first"), QueueHeadDue(false, true, false));
    TestFalse(TEXT("A queued action still in Combat holds the queue"), QueueHeadDue(false, false, true));

    for (const ELDOrderFailure Next : {ELDOrderFailure::None, ELDOrderFailure::TargetDied, ELDOrderFailure::TargetUnavailable,
        ELDOrderFailure::NoCompletePath, ELDOrderFailure::InvalidGround, ELDOrderFailure::PathBlocked,
        ELDOrderFailure::KnockedBack, ELDOrderFailure::Superseded})
    {
        TestTrue(FString::Printf(TEXT("Failure %u of one step moves on to the next step"), uint32(Next)),
            QueueAfter(Next) == EQueueAfter::Next);
    }
    for (const ELDOrderFailure Clear : {ELDOrderFailure::Stopped, ELDOrderFailure::Dead, ELDOrderFailure::MatchEnded,
        ELDOrderFailure::StaleMatch, ELDOrderFailure::StaleLife, ELDOrderFailure::NotOwner, ELDOrderFailure::Expired,
        ELDOrderFailure::Taunted})
    {
        TestTrue(FString::Printf(TEXT("Failure %u drops the whole queue"), uint32(Clear)), QueueAfter(Clear) == EQueueAfter::Clear);
    }

    TestFalse(TEXT("A queued action Combat holds is not settled"), QueuedActionSettled(ELDCombatPhase::Queued));
    TestFalse(TEXT("A winding-up queued action is not settled"), QueuedActionSettled(ELDCombatPhase::Accepted));
    TestTrue(TEXT("A released, finished or refused queued action settles"), QueuedActionSettled(ELDCombatPhase::Released)
        && QueuedActionSettled(ELDCombatPhase::Finished) && QueuedActionSettled(ELDCombatPhase::Rejected));

    FVector Direction;
    TestTrue(TEXT("A queued direction re-aims from the body's new feet"),
        QueuedAimDirection(FVector(100, 100, 0), FVector(100, 400, 90), Direction) && Direction.Equals(FVector(0, 1, 0), 1.e-6));
    TestFalse(TEXT("A point under the body keeps the sent direction"),
        QueuedAimDirection(FVector(100, 100, 0), FVector(100.5, 100, 300), Direction));
    const double NaN = std::numeric_limits<double>::quiet_NaN();
    TestFalse(TEXT("A non-finite point aims nothing"), QueuedAimDirection(FVector(NaN, 0, 0), FVector(1, 2, 3), Direction)
        || QueuedAimDirection(FVector::ZeroVector, FVector(0, NaN, 0), Direction));

    FLDSpatialOrderRequest Plain;
    Plain.Identity = {1, 1, 3, 1};
    FLDSpatialOrderRequest Queued = Plain;
    Queued.bQueue = true;
    TestTrue(TEXT("A queued order keeps a valid shape"), Queued.HasValidShape());
    TestFalse(TEXT("The same identity with and without Shift is a conflict, not a replay"), Plain.SameTerms(Queued));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelAttackClickTest, "Lockdown.Rules.DemoControlFeel.AttackClick",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDControlFeelAttackClickTest::RunTest(const FString& Parameters)
{
    using namespace LDOrderRules;
    // 2026-11-07 decision: A then a left click on an attackable visible unit is the right-click attack on that unit.
    TestTrue(TEXT("A-click on a visible unit attacks that unit, never the nearest one"),
        AttackConfirmKind(true) == ELDSpatialOrderKind::AttackUnit);
    TestTrue(TEXT("A-click on the ground stays an attack-move"), AttackConfirmKind(false) == ELDSpatialOrderKind::AttackMove);
    FLDSpatialOrderRequest Click;
    Click.Identity = {1, 1, 4, 1};
    Click.Kind = AttackConfirmKind(true);
    TestTrue(TEXT("The unit attack from an A-click is an aggressive intent like a right click"), Click.IsAggressive());
    Click.Kind = AttackConfirmKind(false);
    TestTrue(TEXT("So is the ground attack-move"), Click.IsAggressive());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelRefusedSkillKeepsOrderTest, "Lockdown.Rules.DemoControlFeel.RefusedSkillKeepsOrder",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDControlFeelRefusedSkillKeepsOrderTest::RunTest(const FString& Parameters)
{
    using namespace LDOrderRules;
    // 2026-11-07 decision: a skill or D request that cannot start is refused at once and leaves the current move or
    // attack order, the pending request and the shift queue as they were; only a ready one goes on to replace them.
    TestTrue(TEXT("A ready entry goes on"), SkillRequestReady(ELDCombatReject::None));
    TestTrue(TEXT("The own ability windup only delays the request"), SkillRequestReady(ELDCombatReject::Busy));
    for (const ELDCombatReject Refused : {ELDCombatReject::Cooldown, ELDCombatReject::MomentumShort,
        ELDCombatReject::ControlBlocked, ELDCombatReject::SourceUnavailable,
        ELDCombatReject::Dead, ELDCombatReject::MatchClosed, ELDCombatReject::AuthorityDataUnavailable})
    {
        TestFalse(FString::Printf(TEXT("Unavailability %u is refused without touching the current order"), uint32(Refused)),
            SkillRequestReady(Refused));
    }
    TestTrue(TEXT("A refused cast step moves on to the next queued step instead of dropping the queue"),
        QueueAfter(ELDOrderFailure::CastRefused) == EQueueAfter::Next);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelAutoAttackAfterCastTest, "Lockdown.Rules.DemoControlFeel.AutoAttackAfterCast",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDControlFeelAutoAttackAfterCastTest::RunTest(const FString& Parameters)
{
    using namespace LDOrderRules;
    // #167 user decisions: a unit skill continues with an attack on its target; a ground/direction skill resumes the unit
    // the body was attacking before the cast while it is still visible, otherwise the body stands; the setting is on by
    // default and off restores the plain stand-after-cast behaviour.
    const FGuid SkillTarget = FGuid::NewGuid(), Prior = FGuid::NewGuid();
    auto Input = [&](ELDSpatialOrderKind Kind, bool bEnabled, bool bQueued, bool bPriorCurrent)
    {
        FCastFollowUpInput In;
        In.bEnabled = bEnabled;
        In.bQueued = bQueued;
        In.CastKind = Kind;
        In.CastTarget = Kind == ELDSpatialOrderKind::CastUnit ? SkillTarget : FGuid();
        In.CastEpoch = Kind == ELDSpatialOrderKind::CastUnit ? 7 : 0;
        In.bPriorAttackCurrent = bPriorCurrent;
        In.PriorTarget = Prior;
        In.PriorEpoch = 3;
        return In;
    };
    FGuid Target;
    uint32 Epoch = 0;
    TestTrue(TEXT("On: a unit skill continues with an attack on its own target"),
        CastFollowUpTarget(Input(ELDSpatialOrderKind::CastUnit, true, false, true), Target, Epoch) && Target == SkillTarget && Epoch == 7);
    TestTrue(TEXT("On: a ground/direction skill resumes the unit attacked before the cast"),
        CastFollowUpTarget(Input(ELDSpatialOrderKind::CastPoint, true, false, true), Target, Epoch) && Target == Prior && Epoch == 3);
    TestFalse(TEXT("On: a ground/direction skill without a current attack stands"),
        CastFollowUpTarget(Input(ELDSpatialOrderKind::CastPoint, true, false, false), Target, Epoch));
    TestTrue(TEXT("No follow-up leaves no target"), !Target.IsValid() && Epoch == 0);
    for (const ELDSpatialOrderKind Kind : {ELDSpatialOrderKind::CastUnit, ELDSpatialOrderKind::CastPoint})
    {
        TestFalse(TEXT("Off: no cast continues with an attack"), CastFollowUpTarget(Input(Kind, false, false, true), Target, Epoch));
        TestFalse(TEXT("A Shift-queued cast never continues with an attack: the queue defines what follows"),
            CastFollowUpTarget(Input(Kind, true, true, true), Target, Epoch));
    }
    FCastFollowUpInput Missing = Input(ELDSpatialOrderKind::CastUnit, true, false, true);
    Missing.CastTarget.Invalidate();
    TestFalse(TEXT("A unit skill without a resolved target has nothing to attack"), CastFollowUpTarget(Missing, Target, Epoch));
    TestFalse(TEXT("Only cast orders carry a follow-up"),
        CastFollowUpTarget(Input(ELDSpatialOrderKind::AttackMove, true, false, true), Target, Epoch));

    for (const ELDOrderStatus Running : {ELDOrderStatus::Queued, ELDOrderStatus::Activated, ELDOrderStatus::Progress})
    {
        TestTrue(TEXT("The follow-up waits while the cast order is queued or running"),
            CastFollowUpStep(Running, ELDOrderFailure::None, true, true) == ECastFollowUp::Wait);
    }
    TestTrue(TEXT("A completed cast with a visible target attacks"),
        CastFollowUpStep(ELDOrderStatus::Completed, ELDOrderFailure::None, true, true) == ECastFollowUp::Attack);
    TestTrue(TEXT("A target no longer visible is not attacked: the body stands"),
        CastFollowUpStep(ELDOrderStatus::Completed, ELDOrderFailure::None, true, false) == ECastFollowUp::Drop);
    TestTrue(TEXT("A newer own order or Stop replaces the follow-up"),
        CastFollowUpStep(ELDOrderStatus::Completed, ELDOrderFailure::None, false, true) == ECastFollowUp::Drop);
    TestTrue(TEXT("A refused cast never continues with an attack"),
        CastFollowUpStep(ELDOrderStatus::Rejected, ELDOrderFailure::CastRefused, true, true) == ECastFollowUp::Drop);
    for (const ELDOrderFailure Failure : {ELDOrderFailure::CastRefused, ELDOrderFailure::Superseded, ELDOrderFailure::Stopped,
        ELDOrderFailure::TargetDied})
    {
        TestTrue(FString::Printf(TEXT("A cast order cancelled by failure %u drops its follow-up"), uint32(Failure)),
            CastFollowUpStep(ELDOrderStatus::Cancelled, Failure, true, true) == ECastFollowUp::Drop);
        TestTrue(TEXT("A completion carrying a failure is no successful cast"),
            CastFollowUpStep(ELDOrderStatus::Completed, Failure, true, true) == ECastFollowUp::Drop);
    }

    FLDTestWorld Fixture(false);UWorld* World=Fixture.World;
    if (!TestNotNull(TEXT("Follow-up receipt fixture world"),World)) { return false; }
    auto* PC=World->SpawnActor<ALDPlayerController>();
    if (!TestNotNull(TEXT("Follow-up receipt controller"),PC)) { return false; }
    PC->Player=NewObject<ULocalPlayer>(GEngine);
    PC->Controls=NewObject<ULDControlSettings>(PC);
    PC->OwnerState.Match=1;
    PC->OwnerState.Life=1;
    if (!TestTrue(TEXT("Receipts are applied on the owning controller"),PC->IsLocalController() && PC->GetLocalPlayer())) { return false; }
    ULDNavigationComponent& Nav=*PC->Navigation;
    uint64 ReceiptSerial=0;
    const auto Receive=[&](const FLDSpatialOrderRequest& Request, ELDOrderStatus Status, ELDOrderFailure Failure)
    {
        FLDOrderReceipt Receipt;
        Receipt.Identity=Request.Identity;
        Receipt.Kind=Request.Kind;
        Receipt.Status=Status;
        Receipt.Failure=Failure;
        Receipt.ReceiptSerial=++ReceiptSerial;
        Nav.ClientOrderReceipt_Implementation(Receipt);
    };
    const auto Remember=[&](const FLDSpatialOrderRequest& Request, const FGuid& FollowUp=FGuid(), uint32 FollowUpEpoch=0,
        bool bAutomatic=false)
    {
        Nav.Local=Request.Identity;
        Nav.RememberSentOrder(Request,FollowUp,FollowUpEpoch,bAutomatic);
    };
    FLDSpatialOrderRequest AttackA;
    AttackA.Identity={1,1,1,1};
    AttackA.Kind=ELDSpatialOrderKind::AttackUnit;
    AttackA.Observed=SkillTarget;
    AttackA.ObservationEpoch=7;
    Remember(AttackA);
    FLDCombatActionRequest PointCast;
    const auto PreparePoint=[&]()
    { Nav.PrepareCastFollowUp(ELDSpatialOrderKind::CastPoint,PointCast,false,Target,Epoch); };
    PreparePoint();
    TestFalse(TEXT("An attack without an activation receipt is not yet the current attack"),Target.IsValid());
    Receive(AttackA,ELDOrderStatus::Activated,ELDOrderFailure::None);

    FLDSpatialOrderRequest AttackB=AttackA;
    AttackB.Identity.Order=2;
    AttackB.Observed=Prior;
    AttackB.ObservationEpoch=3;
    AttackB.bQueue=true;
    Remember(AttackB);
    Receive(AttackB,ELDOrderStatus::Queued,ELDOrderFailure::None);
    PreparePoint();
    TestTrue(TEXT("A queued attack on B does not replace the accepted attack on A"),
        Target==SkillTarget && Epoch==7);

    FLDSpatialOrderRequest RefusedCast;
    RefusedCast.Identity={1,1,3,1};
    RefusedCast.Kind=ELDSpatialOrderKind::CastUnit;
    Remember(RefusedCast,Prior,3);
    Receive(RefusedCast,ELDOrderStatus::Rejected,ELDOrderFailure::CastRefused);
    PreparePoint();
    TestTrue(TEXT("A synchronous or remote cast refusal clears only that cast and retains the accepted attack on A"),
        !Nav.CastFollowUp.Identity.Order && Nav.ClientActive==AttackA.Identity && Target==SkillTarget && Epoch==7);
    Receive(AttackB,ELDOrderStatus::Rejected,ELDOrderFailure::QueueFull);
    PreparePoint();
    TestTrue(TEXT("A rejected queued attack cannot erase the accepted target"),Target==SkillTarget && Epoch==7);

    AttackB.Identity.Order=4;
    Remember(AttackB);
    Receive(AttackB,ELDOrderStatus::Queued,ELDOrderFailure::None);
    Receive(AttackA,ELDOrderStatus::Completed,ELDOrderFailure::TargetDied);
    Receive(AttackB,ELDOrderStatus::Activated,ELDOrderFailure::None);
    PreparePoint();
    TestTrue(TEXT("Once the queued attack activates, B becomes the accepted target"),Target==Prior && Epoch==3);
    Nav.Local={1,1,5,2};
    Nav.bLocalStop=true;
    PreparePoint();
    TestFalse(TEXT("A newer Stop epoch cannot revive the previous accepted attack"),Target.IsValid());
    Nav.ResetLife();
    TestTrue(TEXT("A new life discards every remembered target and follow-up"),
        Nav.SentAttackTargets.IsEmpty() && !Nav.CastFollowUp.Identity.Order && !Nav.AutoAttackIdentity.Order);

    FLDSpatialOrderRequest AutoAttack=AttackA;
    AutoAttack.Identity={1,1,6,2};
    const uint32 NoticeBefore=PC->FeedbackSerial();
    Remember(AutoAttack,FGuid(),0,true);
    Receive(AutoAttack,ELDOrderStatus::Rejected,ELDOrderFailure::TargetUnavailable);
    TestEqual(TEXT("An immediate automatic-attack refusal does not post an extra notice"),PC->FeedbackSerial(),NoticeBefore);
    AutoAttack.Identity.Order=7;
    Remember(AutoAttack);
    Receive(AutoAttack,ELDOrderStatus::Rejected,ELDOrderFailure::TargetUnavailable);
    TestEqual(TEXT("An ordinary attack refusal still posts its notice"),PC->FeedbackSerial(),NoticeBefore+1);

    RefusedCast.Identity={1,1,8,2};
    Remember(RefusedCast);
    Receive(RefusedCast,ELDOrderStatus::Activated,ELDOrderFailure::None);
    Nav.Local={1,1,9,2};
    Nav.bLocalPending=true;
    const uint32 BeforeInterrupt=PC->FeedbackSerial();
    Receive(RefusedCast,ELDOrderStatus::Cancelled,ELDOrderFailure::Superseded);
    TestTrue(TEXT("A new order interrupting an approach explains the missing cast even while pending"),
        PC->FeedbackSerial()==BeforeInterrupt+1&&PC->IntentFeedback.Contains(TEXT("施法")));
    Nav.ResetLife();

    // 2026-12-15 decision: a unit skill cast with no unit near the pointer falls back to the latest own attack's unit, which
    // kiting moves keep and an attack-move's receipt names.
    {
        const auto Recent=[&Nav](const FGuid& Unit,uint32 UnitEpoch)
        { return Nav.RecentAttack.Observed==Unit&&Nav.RecentAttack.ObservationEpoch==UnitEpoch; };
        const auto Activate=[&](const FLDSpatialOrderRequest& Request,const FGuid& Unit,uint32 UnitEpoch)
        {
            FLDOrderReceipt Receipt;
            Receipt.Identity=Request.Identity;
            Receipt.Kind=Request.Kind;
            Receipt.Status=ELDOrderStatus::Progress;
            Receipt.Failure=ELDOrderFailure::None;
            Receipt.ReceiptSerial=++ReceiptSerial;
            Receipt.Target=Unit;
            Receipt.TargetEpoch=UnitEpoch;
            Nav.ClientOrderReceipt_Implementation(Receipt);
        };
        FLDSpatialOrderRequest Attack=AttackA;
        Attack.Identity={1,1,20,3};
        Remember(Attack);
        TestTrue(TEXT("A sent right-click attack is the recent attack target at once"),Recent(SkillTarget,7));
        FLDSpatialOrderRequest Walk;
        Walk.Identity={1,1,21,3};
        Walk.Kind=ELDSpatialOrderKind::MoveGround;
        Remember(Walk);
        Activate(Walk,FGuid(),0);
        TestTrue(TEXT("A ground move after the attack keeps it"),Recent(SkillTarget,7));
        FLDSpatialOrderRequest Sweep;
        Sweep.Identity={1,1,22,3};
        Sweep.Kind=ELDSpatialOrderKind::AttackMove;
        Remember(Sweep);
        Activate(Sweep,FGuid(),0);
        TestTrue(TEXT("An attack-move that has found nobody yet keeps it"),Recent(SkillTarget,7));
        Activate(Sweep,Prior,3);
        TestTrue(TEXT("The unit an attack-move engages, named by its receipt, becomes the recent attack target"),Recent(Prior,3));
        Activate(Attack,SkillTarget,7);
        TestTrue(TEXT("An older order's late receipt does not take it back"),Recent(Prior,3));
        FGuid Fallback;
        uint32 FallbackEpoch=0;
        TestFalse(TEXT("Without a unit this owner still sees there is nothing to fall back to"),
            Nav.ReadRecentAttackTarget(Fallback,FallbackEpoch)||Fallback.IsValid());
        Nav.ResetLife();
        TestFalse(TEXT("A new life forgets it"),Nav.RecentAttack.Observed.IsValid());
    }

    // CB-01 review: a press that replaces a walk into cast range also drops the Shift steps behind that walk, as a newer
    // non-Shift order does; none of them may start while the press winds up.
    {
        ULDNavigationComponent::FActiveOrder Walk;
        Walk.Request.Kind=ELDSpatialOrderKind::CastPoint;
        Walk.Request.Identity={1,1,8,1};
        Nav.ActiveOrder=MoveTemp(Walk);
        ULDNavigationComponent::FQueuedStep Behind;
        Behind.Order.Kind=ELDSpatialOrderKind::MoveGround;
        Behind.Order.Identity={1,1,9,1};
        Behind.Serial=++Nav.QueueStepSerial;
        Nav.Queue.Add(MoveTemp(Behind));
        TestTrue(TEXT("The fixture walks into cast range with a Shift step behind it"),Nav.IsActiveCastOrderInFlight()&&Nav.QueuedSteps()==1);
        Nav.SupersedeCastOrder();
        TestTrue(TEXT("A superseded walk takes its Shift-queued steps with it"),!Nav.IsActiveCastOrderInFlight()&&Nav.QueuedSteps()==0);
        // A Shift step sent after the press (before Combat admits it) was meant to follow the press: it stays.
        ULDNavigationComponent::FActiveOrder Again;
        Again.Request.Kind=ELDSpatialOrderKind::CastPoint;
        Again.Request.Identity={1,1,10,1};
        Nav.ActiveOrder=MoveTemp(Again);
        const auto Step=[&Nav](uint32 Order)
        {
            ULDNavigationComponent::FQueuedStep Each;Each.Order.Kind=ELDSpatialOrderKind::MoveGround;Each.Order.Identity={1,1,Order,1};
            Each.Serial=++Nav.QueueStepSerial;Nav.Queue.Add(MoveTemp(Each));
        };
        Step(11);
        Nav.AwaitDirectVerdict(77);
        Step(12);
        Nav.SupersedeCastOrder(77);
        TestTrue(TEXT("Only the step sent before the press goes"),!Nav.IsActiveCastOrderInFlight()&&Nav.QueuedSteps()==1
            &&Nav.Queue[0].Order.Identity.Order==12);
    }
    // CB-01 review: a buffered step waits only behind a walk an earlier buffered step started; otherwise it goes.
    TestTrue(TEXT("A step pressed before a walk its flush started waits behind that walk"),LDCombatPreInput::FlushWaitsForWalk(true,true));
    TestTrue(TEXT("A step not behind such a walk, or a walk that already ended, does not wait"),
        !LDCombatPreInput::FlushWaitsForWalk(false,true)&&!LDCombatPreInput::FlushWaitsForWalk(true,false));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDControlFeelElevationAimAndClipTest, "Lockdown.Rules.DemoControlFeel.ElevationAimAndClip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDControlFeelElevationAimAndClipTest::RunTest(const FString& Parameters)
{
    // #335 §1: Camera ray aimed toward (1000, 300, 0) from top-down camera (0, -900, 1200) passes right through a 600cm
    // wall top along the way; IntersectElevationPlane(Z=0) recovers the exact planar direction with 0.0 deg deflection.
    const FVector CasterFeet(200., 100., 0.);
    const FVector DesiredGround(1000., 300., 0.);
    const FVector CamOrigin(200., -800., 1200.);
    const FVector RayDir = (DesiredGround - CamOrigin).GetSafeNormal();
    // Simulate a 600cm tall wall intercepting the ray halfway at Z=600 (which used to deflect GroundUnderPointer):
    const double WallT = (600. - CamOrigin.Z) / RayDir.Z;
    const FVector WallTopHit = CamOrigin + RayDir * WallT;
    const FVector DeflectedDir = FVector(WallTopHit.X - CasterFeet.X, WallTopHit.Y - CasterFeet.Y, 0.).GetSafeNormal();
    const FVector ExpectedDir = FVector(DesiredGround.X - CasterFeet.X, DesiredGround.Y - CasterFeet.Y, 0.).GetSafeNormal();
    TestTrue(TEXT("Wall-top hit would have severely deflected direction"), FVector::DotProduct(DeflectedDir, ExpectedDir) < .85);

    FVector PlaneHit = FVector::ZeroVector;
    TestTrue(TEXT("IntersectElevationPlane resolves exact caster foot plane"),
        LDOrderRules::IntersectElevationPlane(CamOrigin, RayDir, CasterFeet.Z, FVector(1., 0., 0.), CasterFeet, PlaneHit));
    TestNearlyEqual(TEXT("Plane Z matches caster foot elevation"), PlaneHit.Z, CasterFeet.Z, 1e-4);
    const FVector ResolvedDir = LDOrderRules::ResolveElevationAimDirection(CasterFeet, PlaneHit, FVector(0., 1., 0.));
    const double AngleDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ResolvedDir, ExpectedDir), -1., 1.)));
    TestNearlyEqual(TEXT("Zero-degree angular error despite 600cm wall along camera ray (#335)"), AngleDeg, 0., 1e-4);

    // Deadzone < 8cm falls back to CasterForward instead of dropping the cast.
    const FVector NearFoot = CasterFeet + FVector(3., -4., 0.);
    const FVector FallbackFwd = FVector(0., 1., 0.);
    TestTrue(TEXT("Aim within 8cm deadzone falls back to CasterForward"),
        LDOrderRules::ResolveElevationAimDirection(CasterFeet, NearFoot, FallbackFwd).Equals(FallbackFwd, 1e-4));

    // #335 §2: Off-screen corridor segment clips cleanly to viewport instead of disappearing.
    FVector2D SegA(960., 540.), SegB(960., 2400.);
    TestTrue(TEXT("Half off-screen corridor segment remains visible"),
        LDOrderRules::ClipViewportSegment(SegA, SegB, FVector2D(0., 0.), FVector2D(1920., 1080.)));
    TestNearlyEqual(TEXT("Start inside viewport unchanged"), SegA.Y, 540., 1e-3);
    TestNearlyEqual(TEXT("Far endpoint clipped cleanly to bottom edge"), SegB.Y, 1080., 1e-3);

    FVector2D OutsideA(-200., -100.), OutsideB(-50., -20.);
    TestFalse(TEXT("Wholly off-screen segment is culled"),
        LDOrderRules::ClipViewportSegment(OutsideA, OutsideB, FVector2D(0., 0.), FVector2D(1920., 1080.)));

    // #337 §3.2: 50ms / <15cm ClickMove coalescing bound to move identity and zero queued steps.
    const FLDMoveIdentity MoveId{1, 1, 5, 0}, NextOrderId{1, 1, 6, 0}, StoppedId{1, 1, 6, 1};
    TestTrue(TEXT("Rapid click within 50ms and <15cm on the same active move identity coalesces"),
        LDOrderRules::ShouldCoalesceClickMove(10.03, 10.00, FVector(100., 200., 0.), FVector(108., 205., 0.), MoveId, MoveId, 0));
    TestFalse(TEXT("Intervening unit cast / order advancing Local.Order prevents coalescing"),
        LDOrderRules::ShouldCoalesceClickMove(10.03, 10.00, FVector(100., 200., 0.), FVector(108., 205., 0.), NextOrderId, MoveId, 0));
    TestFalse(TEXT("Intervening Stop epoch prevents coalescing"),
        LDOrderRules::ShouldCoalesceClickMove(10.03, 10.00, FVector(100., 200., 0.), FVector(108., 205., 0.), StoppedId, MoveId, 0));
    TestFalse(TEXT("Queued Shift steps prevent plain right-click from coalescing instead of clearing queue"),
        LDOrderRules::ShouldCoalesceClickMove(10.03, 10.00, FVector(100., 200., 0.), FVector(108., 205., 0.), MoveId, MoveId, 1));
    TestFalse(TEXT("Invalidated / zero cached move identity never coalesces"),
        LDOrderRules::ShouldCoalesceClickMove(10.03, 10.00, FVector(100., 200., 0.), FVector(108., 205., 0.), MoveId, FLDMoveIdentity{}, 0));
    TestFalse(TEXT("Click >=15cm away sends immediately even within 50ms"),
        LDOrderRules::ShouldCoalesceClickMove(10.02, 10.00, FVector(100., 200., 0.), FVector(120., 200., 0.), MoveId, MoveId, 0));
    TestFalse(TEXT("Click after 50ms window sends"),
        LDOrderRules::ShouldCoalesceClickMove(10.06, 10.00, FVector(100., 200., 0.), FVector(102., 200., 0.), MoveId, MoveId, 0));

    // MAP-02: Ramp/elevation corner advancement requires <=28cm horizontal AND <=35cm vertical without pure 2D plane skipping.
    const TArray<FVector> FlatPath{FVector(0., 0., 0.), FVector(200., 0., 0.), FVector(200., 200., 0.)};
    TestTrue(TEXT("Flat corner still advances via 2D normal plane crossing past corner"),
        LDPathSteering::ShouldAdvanceCorner(FlatPath, 1, FVector(205., 25., 0.), false));
    const TArray<FVector> RampPath{FVector(0., 0., 0.), FVector(200., 0., 0.), FVector(400., 0., 120.)};
    TestFalse(TEXT("Elevation-approach corner never skips via 2D plane crossing at 32cm lateral offset (>28cm)"),
        LDPathSteering::ShouldAdvanceCorner(RampPath, 1, FVector(205., 32., 0.), false));
    const TArray<FVector> HighRampPath{FVector(0., 0., 60.), FVector(200., 0., 60.), FVector(400., 0., 180.)};
    TestFalse(TEXT("Elevation corner never advances while the body is more than 35cm below it"),
        LDPathSteering::ShouldAdvanceCorner(HighRampPath, 1, FVector(200., 10., 15.), false));
    TestTrue(TEXT("A body standing on a ledge above the corner (pushed off the navmesh) is past it"),
        LDPathSteering::ShouldAdvanceCorner(RampPath, 1, FVector(200., 10., 48.), false));
    TestTrue(TEXT("Elevation corner advances once within 28cm horizontally and 35cm vertically"),
        LDPathSteering::ShouldAdvanceCorner(RampPath, 1, FVector(204., 20., 18.), false));
    TestFalse(TEXT("Sloped floor (<0.999 normal Z) also blocks pure 2D plane skipping outside 28cm"),
        LDPathSteering::ShouldAdvanceCorner(FlatPath, 1, FVector(205., 32., 0.), true));

    // DASH-03: Deterministic EaseOutCubic (1 - (1 - t)^3) bursts faster in early half than late half and hits exact 1.0 endpoint.
    const double EarlyDelta = LDDashCurve::EaseOutCubic(0.5) - LDDashCurve::EaseOutCubic(0.0);
    const double LateDelta = LDDashCurve::EaseOutCubic(1.0) - LDDashCurve::EaseOutCubic(0.5);
    TestNearlyEqual(TEXT("EaseOutCubic starts at 0"), LDDashCurve::EaseOutCubic(0.0), 0.0, 1e-9);
    TestNearlyEqual(TEXT("EaseOutCubic reaches 87.5% at midpoint"), EarlyDelta, 0.875, 1e-9);
    TestNearlyEqual(TEXT("EaseOutCubic decelerates smoothly over remaining 12.5% to exact 1.0"), LateDelta, 0.125, 1e-9);
    TestTrue(TEXT("Early-half displacement exceeds late-half displacement"), EarlyDelta > LateDelta);
    TestNearlyEqual(TEXT("Total normalized displacement equals 1.0"), EarlyDelta + LateDelta, 1.0, 1e-9);
    // A push's blended cubic: a full start ratio is EaseOutCubic; any ratio in [0, 1] runs 0 -> 1 without going back.
    bool bBlendForward = true, bFullIsEaseOut = true;
    for (const double BlendRatio : {0., .3, 1.})
    {
        double BlendPrevious = 0.;
        for (int32 BlendStep = 0; BlendStep <= 100; ++BlendStep)
        {
            const double BlendAt = BlendStep / 100.;
            const double BlendNow = LDDashCurve::BlendedProgress(BlendAt, BlendRatio);
            bBlendForward &= BlendNow >= BlendPrevious - 1e-12;
            if (BlendRatio == 1.) { bFullIsEaseOut &= FMath::IsNearlyEqual(BlendNow, LDDashCurve::EaseOutCubic(BlendAt), 1e-9); }
            BlendPrevious = BlendNow;
        }
        bBlendForward &= FMath::IsNearlyEqual(LDDashCurve::BlendedProgress(1., BlendRatio), 1., 1e-9);
    }
    TestTrue(TEXT("The blended push curve always reaches 1 without going back"), bBlendForward);
    TestTrue(TEXT("and a full start ratio is EaseOutCubic"), bFullIsEaseOut);
    TestNearlyEqual(TEXT("A start ratio sets the start speed (in mean speeds)"),
        LDDashCurve::BlendedProgress(1e-6, .3) / 1e-6, .9, 1e-3);
    // D 丝滑档: a 450 cm / 0.18 s dash hands over to a 240 cm/s walk where its speed falls to it, at 82.1% of its time; a
    // landing cut short (the same speed) hands over at the same share; without a walk, or a dash no faster than walking, it runs
    // whole; a slow dash only loses its tail.
    const double Release = LDDashCurve::ReleaseFraction(450., .18, 240.);
    TestNearlyEqual(TEXT("The dash releases at 1 - sqrt(v T / 3 D)"), Release, 1. - FMath::Sqrt(240. * .18 / (3. * 450.)), 1e-9);
    TestNearlyEqual(TEXT("where its EaseOutCubic speed is the walking speed"), 3. * 450. / .18 * FMath::Square(1. - Release), 240., 1e-6);
    TestTrue(TEXT("The release share holds for a shortened landing and runs whole without a walk or a fast dash"),
        FMath::IsNearlyEqual(LDDashCurve::ReleaseFraction(225., .09, 240.), Release, 1e-9)
        && LDDashCurve::ReleaseFraction(450., .18, 0.) == 1. && LDDashCurve::ReleaseFraction(30., 1., 240.) == 1.
        && LDDashCurve::ReleaseFraction(150., 1., 240.) == LDDashCurve::MinReleaseFraction);
    // D2 (mechanics phase 0): a push planned into a wall ends its curve where the progress reaches the wall, so the body
    // arrives still moving; TimeAtProgress inverts BlendedProgress for every start ratio.
    {
        bool bInverts = true, bMoving = true;
        for (const double Ratio : {0., .3, 1.})
        {
            for (const double Share : {.05, .34, .7, .95})
            {
                const double At = LDDashCurve::TimeAtProgress(Share, Ratio);
                bInverts &= At > 0. && At < 1. && FMath::IsNearlyEqual(LDDashCurve::BlendedProgress(At, Ratio), Share, 1e-6);
                // The speed at the stop (the curve's slope there) is well above zero: it meets the wall moving.
                const double Slope = (LDDashCurve::BlendedProgress(At + 1e-5, Ratio) - LDDashCurve::BlendedProgress(At - 1e-5, Ratio)) / 2e-5;
                bMoving &= Slope > .1;
            }
        }
        TestTrue(TEXT("TimeAtProgress inverts the push curve"), bInverts);
        TestTrue(TEXT("A push stopped by a wall still moves when it reaches it"), bMoving);
        TestTrue(TEXT("TimeAtProgress keeps its ends"), LDDashCurve::TimeAtProgress(0., 1.) == 0. && LDDashCurve::TimeAtProgress(1., 1.) == 1.);
    }

    // UX-01 / INPUT-02 (#329 §3.1): Default bQuickCast == true + 0.10s (S0, was 0.18s) tap/hold release-cast & right-click kiting vs cancel.
    {
        TestTrue(TEXT("bQuickCast defaults to true on fresh ULDControlSettings"), GetDefault<ULDControlSettings>()->bQuickCast);
        FLDTestWorld QCFixture(false); UWorld* QCWorld = QCFixture.World;
        if (!TestNotNull(TEXT("QuickCast feel fixture world"), QCWorld)) { return false; }
        auto* Public = QCWorld->SpawnActor<ALDGameState>();
        auto* PC = QCWorld->SpawnActor<ALDPlayerController>();
        auto* Body = QCWorld->SpawnActor<ALDCharacter>();
        if (!TestNotNull(TEXT("QuickCast feel actors"), Public) || !TestNotNull(TEXT("QuickCast PC"), PC)
            || !TestNotNull(TEXT("QuickCast pawn"), Body)) { return false; }
        QCWorld->SetGameState(Public);
        PC->Player = NewObject<ULocalPlayer>(GEngine);
        PC->Controls = ULDControlSettings::CreateSessionSettings(FLDLocalSettingsStorage());
        TestTrue(TEXT("Session settings start with QuickCast on"), PC->Controls->GetQuickCast());
        PC->SetPawn(Body);
        Body->SetActorLocation(FVector(0., 0., 90.));
        Public->PublicMatch.Generation = 1;
        Public->PublicMatch.Phase = ELDMatchPhase::Development;
        PC->OwnerState.Match = 1;
        PC->OwnerState.Life = 1;
        PC->OwnerState.LifePhase = ELDLifePhase::Alive;
        PC->OwnerState.BodyRef = {{ELDVictimKind::Contender, FGuid::NewGuid(), 1}, FGuid::NewGuid()};
        PC->CombatView.Generation = 1;
        PC->CombatView.Life = 1;
        PC->CombatView.SourceRevision = 1;
        FLDCombatEntryView& EntryQ = PC->CombatView.Entries.AddDefaulted_GetRef();
        EntryQ.Entry = ELDCombatEntry::Q;
        EntryQ.SourceKind = ELDCombatSourceKind::Learned;
        EntryQ.DefinitionId = TEXT("craft_q_targeted");
        EntryQ.TargetMode = uint8(ELDDemoTargetMode::DirectionDash);
        EntryQ.RangeCm = 600;
        PC->Navigation->DevSetAimRay(TPair<FVector, FVector>(FVector(0., -800., 1200.), FVector(0.3, 0.8, -0.5).GetSafeNormal()));

        // Direct ActivateCombatEntry (HUD button click / probe path) still arms Q without firing even when QuickCast is on.
        ELDCombatEntry Armed = ELDCombatEntry::None;
        PC->ActivateCombatEntry(ELDCombatEntry::Q);
        TestTrue(TEXT("Direct ActivateCombatEntry arms Q for explicit confirmation and shows preview immediately"),
            PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::Q && PC->ShouldShowArmedPreview()
            && PC->NextDirectSequence == 0);
        PC->CancelArmedCombat();
        const uint32 CancelBase = PC->GetArmedCancelSerial();

        // (b) As League's quick cast with indicator (PO 2026-12-18 "参考lol"): a right click before the aim shows (here 60 ms, under
        // QuickCastHoldPreviewSeconds) is a walk click: the hold stays and its release casts. S and Esc still cancel any hold.
        PC->QuickCastTestClockSec = 10.00;
        PC->PressSkill(ELDCombatEntry::Q);
        TestTrue(TEXT("PressSkill arms QuickCast hold while suppressing < 0.18s preview"),
            PC->IsQuickCastHolding(ELDCombatEntry::Q) && PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::Q
            && !PC->ShouldShowArmedPreview());
        PC->QuickCastTestClockSec = 10.06; // 60 ms: the aim does not show yet
        PC->V05Pressed(TEXT("Navigate"));
        TestTrue(TEXT("A right click before the aim shows keeps the tap"),
            PC->IsQuickCastHolding(ELDCombatEntry::Q) && PC->GetArmedCancelSerial() == CancelBase);
        PC->QuickCastTestClockSec = 10.09;
        PC->ReleaseSkill(ELDCombatEntry::Q);
        TestTrue(TEXT("Releasing the tap after the walk click fires the skill request"),
            !PC->HasAnyQuickCastHold() && !PC->ReadArmedCombatEntry(Armed) && PC->NextDirectSequence == 1);

        // (c) >= 0.18s hold reveals aim indicator, right-click cancels cleanly, and releasing afterwards does NOT fire.
        PC->QuickCastTestClockSec = 20.00;
        PC->PressSkill(ELDCombatEntry::Q);
        PC->QuickCastTestClockSec = 20.22; // 220ms >= 180ms
        TestTrue(TEXT("Holding >= 0.18s reveals the world aim indicator"), PC->ShouldShowArmedPreview());
        PC->V05Pressed(TEXT("Navigate"));
        TestTrue(TEXT("Right-click during >= 0.18s hold explicitly cancels QuickCast and increments ArmedCancelSerial"),
            !PC->HasAnyQuickCastHold() && !PC->ReadArmedCombatEntry(Armed) && PC->GetArmedCancelSerial() == CancelBase + 1);
        PC->QuickCastTestClockSec = 20.30;
        PC->ReleaseSkill(ELDCombatEntry::Q);
        TestEqual(TEXT("Releasing key after >= 0.18s right-click cancel sends nothing"), PC->NextDirectSequence, uint64(1));

        // (d) Overlapping aimed (Q + W), Dash, and Self inputs preserve every pending QuickCast release without leaving stale aims.
        FLDCombatEntryView& EntryW = PC->CombatView.Entries.AddDefaulted_GetRef();
        EntryW.Entry = ELDCombatEntry::W;
        EntryW.SourceKind = ELDCombatSourceKind::Learned;
        EntryW.DefinitionId = TEXT("craft_w_directional");
        EntryW.TargetMode = uint8(ELDDemoTargetMode::DirectionProjectile);
        EntryW.RangeCm = 700;
        FLDCombatEntryView& EntryE = PC->CombatView.Entries.AddDefaulted_GetRef();
        EntryE.Entry = ELDCombatEntry::E;
        EntryE.SourceKind = ELDCombatSourceKind::Learned;
        EntryE.DefinitionId = TEXT("craft_e_self");
        EntryE.TargetMode = uint8(ELDDemoTargetMode::Self);
        FLDCombatEntryView& EntryDash = PC->CombatView.Entries.AddDefaulted_GetRef();
        EntryDash.Entry = ELDCombatEntry::Dash;
        EntryDash.SourceKind = ELDCombatSourceKind::Innate;
        EntryDash.DefinitionId = TEXT("innate_dash");
        EntryDash.TargetMode = uint8(ELDDemoTargetMode::DirectionDash);

        // Overlapping Q -> W -> release Q -> release W sends both in release order (sequences 2 and 3).
        PC->QuickCastTestClockSec = 30.00;
        PC->PressSkill(ELDCombatEntry::Q);
        PC->QuickCastTestClockSec = 30.03;
        PC->PressSkill(ELDCombatEntry::W);
        TestTrue(TEXT("Overlapping Q and W holds keep both slots pending"),
            PC->IsQuickCastHolding(ELDCombatEntry::Q) && PC->IsQuickCastHolding(ELDCombatEntry::W));
        PC->QuickCastTestClockSec = 30.06;
        PC->ReleaseSkill(ELDCombatEntry::Q);
        TestTrue(TEXT("Releasing Q sends Q and shifts ArmedEntry back to still-held W"),
            PC->NextDirectSequence == 2 && !PC->IsQuickCastHolding(ELDCombatEntry::Q) && PC->IsQuickCastHolding(ELDCombatEntry::W)
            && PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::W);
        PC->QuickCastTestClockSec = 30.09;
        PC->ReleaseSkill(ELDCombatEntry::W);
        TestTrue(TEXT("Releasing W sends W and leaves nothing armed"),
            PC->NextDirectSequence == 3 && !PC->HasAnyQuickCastHold() && !PC->ReadArmedCombatEntry(Armed));

        // S0 (user-approved 2026-12-18 "长按技能键不松开的时候展示范围") under 自施技能长按预览: a self key holds like an aimed one. Overlapping
        // PressSkill(Q) -> Dash -> PressSkill(E) fires Dash (4) at once, holds E, then each release fires its own: Q (5), E (6).
        TestFalse(TEXT("自施技能长按预览 is off by default"), PC->Controls->GetSelfCastHold() || GetDefault<ULDControlSettings>()->bSelfCastHold);
        PC->Controls->bSelfCastHold = true;
        PC->QuickCastTestClockSec = 40.00;
        PC->PressSkill(ELDCombatEntry::Q);
        PC->QuickCastTestClockSec = 40.02;
        PC->ActivateCombatEntry(ELDCombatEntry::Dash);
        TestTrue(TEXT("Innate Dash fires immediately without clearing unreleased Q tap"),
            PC->NextDirectSequence == 4 && PC->IsQuickCastHolding(ELDCombatEntry::Q)
            && PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::Q);
        PC->QuickCastTestClockSec = 40.04;
        PC->PressSkill(ELDCombatEntry::E);
        TestTrue(TEXT("Self skill E holds on its press without firing or clearing the unreleased Q tap"),
            PC->NextDirectSequence == 4 && PC->IsQuickCastHolding(ELDCombatEntry::Q) && PC->IsQuickCastHolding(ELDCombatEntry::E)
            && PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::E);
        PC->QuickCastTestClockSec = 40.07;
        PC->ReleaseSkill(ELDCombatEntry::Q);
        TestTrue(TEXT("Releasing Q after overlapping Dash and held Self E fires Q and leaves E armed"),
            PC->NextDirectSequence == 5 && PC->IsQuickCastHolding(ELDCombatEntry::E)
            && PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::E);
        PC->QuickCastTestClockSec = 40.09;
        PC->ReleaseSkill(ELDCombatEntry::E);
        TestTrue(TEXT("Releasing Self E fires it and leaves nothing armed"),
            PC->NextDirectSequence == 6 && !PC->HasAnyQuickCastHold() && !PC->ReadArmedCombatEntry(Armed));

        // Unheld manual aim (HUD click) followed by a Self E tap clears the stale unheld aim cleanly.
        PC->ActivateCombatEntry(ELDCombatEntry::Q);
        TestTrue(TEXT("Manual HUD click arms Q without a QuickCast hold"),
            PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::Q && !PC->HasAnyQuickCastHold());
        PC->QuickCastTestClockSec = 45.00;
        PC->PressSkill(ELDCombatEntry::E);
        PC->QuickCastTestClockSec = 45.04;
        PC->ReleaseSkill(ELDCombatEntry::E);
        TestTrue(TEXT("A Self tap fires on release and clears the stale unheld ArmedEntry instead of leaving it armed"),
            PC->NextDirectSequence == 7 && !PC->ReadArmedCombatEntry(Armed));

        // (e) As (b): mixed-duration overlap: hold Q 230 ms (its aim shows), press W, right-click 30 ms later -> cancels the shown
        // Q only; the W tap (no aim yet) stays and casts on its release.
        PC->QuickCastTestClockSec = 50.00;
        PC->PressSkill(ELDCombatEntry::Q);
        PC->QuickCastTestClockSec = 50.23; // Q held 230 ms: its aim shows
        PC->PressSkill(ELDCombatEntry::W);
        PC->QuickCastTestClockSec = 50.26; // Q at 260 ms, W at 30 ms (no aim yet)
        PC->V05Pressed(TEXT("Navigate"));
        TestTrue(TEXT("Mixed-duration right-click cancels the shown Q hold and keeps the W tap"),
            !PC->IsQuickCastHolding(ELDCombatEntry::Q) && PC->IsQuickCastHolding(ELDCombatEntry::W)
            && PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::W);
        PC->QuickCastTestClockSec = 50.29;
        PC->ReleaseSkill(ELDCombatEntry::Q);
        TestEqual(TEXT("Releasing the cancelled Q sends nothing"), PC->NextDirectSequence, uint64(7));
        PC->ReleaseSkill(ELDCombatEntry::W);
        TestTrue(TEXT("Releasing the kept W tap fires W"),
            PC->NextDirectSequence == 8 && !PC->HasAnyQuickCastHold() && !PC->ReadArmedCombatEntry(Armed));

        // (f) Unresolvable elevation aim (e.g. pointer off-viewport) on release sends Missing through confirmation path,
        // clears ArmedEntry instead of leaving it stuck for a later left-click, and restores any other pending key's preview.
        PC->Navigation->DevSetAimRay(TOptional<TPair<FVector, FVector>>());
        PC->QuickCastTestClockSec = 60.00;
        PC->PressSkill(ELDCombatEntry::W);
        PC->QuickCastTestClockSec = 60.20;
        PC->PressSkill(ELDCombatEntry::Q);
        PC->QuickCastTestClockSec = 60.24;
        PC->ReleaseSkill(ELDCombatEntry::Q);
        TestTrue(TEXT("Off-viewport QuickCast release dispatches confirmation without leaving Q stuck and restores held W preview"),
            PC->NextDirectSequence == 9 && !PC->IsQuickCastHolding(ELDCombatEntry::Q) && PC->IsQuickCastHolding(ELDCombatEntry::W)
            && PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::W && PC->ShouldShowArmedPreview());
        PC->CancelArmedCombat();
        PC->Navigation->DevSetAimRay(TPair<FVector, FVector>(FVector(0., -800., 1200.), FVector(0.3, 0.8, -0.5).GetSafeNormal()));

        // (g) The bar never changes the input; S0: a full-momentum self skill holds on its press (its area showing once held
        // QuickCastHoldPreviewSeconds) and is sent once, on its release.
        PC->CombatView.MomentumP2 = 10000;
        PC->CombatView.Entries[2].MomentumCostP2 = 2500;
        PC->CombatView.Entries[2].ReadyAtMs = 0;
        PC->LatestCombatView = PC->CombatView;
        const uint64 SeqBeforeSelf = PC->NextDirectSequence;
        PC->QuickCastTestClockSec = 90.00;
        PC->PressSkill(ELDCombatEntry::E);
        TestTrue(TEXT("A self skill's press sends nothing and hides its area under 0.10s"),
            PC->NextDirectSequence == SeqBeforeSelf && PC->IsQuickCastHolding(ELDCombatEntry::E) && !PC->ShouldShowArmedPreview());
        PC->QuickCastTestClockSec = 90.12;
        TestTrue(TEXT("Held 0.10s the self skill shows its area"),
            PC->ShouldShowArmedPreview() && PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::E);
        PC->QuickCastTestClockSec = 90.50;
        PC->ReleaseSkill(ELDCombatEntry::E);
        TestTrue(TEXT("Its release sends it once and leaves nothing armed"),
            PC->NextDirectSequence == SeqBeforeSelf + 1 && !PC->ReadArmedCombatEntry(Armed));
        PC->ReleaseSkill(ELDCombatEntry::E);
        TestEqual(TEXT("A second release sends nothing more"), PC->NextDirectSequence, SeqBeforeSelf + 1);

        // S0: a left click while a self key is held casts it at once; the key's later release sends nothing more.
        PC->QuickCastTestClockSec = 91.00;
        PC->PressSkill(ELDCombatEntry::E);
        PC->QuickCastTestClockSec = 91.15;
        PC->V05Pressed(TEXT("Select"));
        TestTrue(TEXT("A left click during a self hold casts it at once and ends the hold"),
            PC->NextDirectSequence == SeqBeforeSelf + 2 && !PC->HasAnyQuickCastHold() && !PC->ReadArmedCombatEntry(Armed));
        PC->QuickCastTestClockSec = 91.30;
        PC->ReleaseSkill(ELDCombatEntry::E);
        TestEqual(TEXT("Releasing the key after the left-click cast sends nothing"), PC->NextDirectSequence, SeqBeforeSelf + 2);

        // S0: a right click or S while a self key is held cancels it; its release casts nothing.
        const uint32 SelfCancelBase = PC->GetArmedCancelSerial();
        PC->QuickCastTestClockSec = 92.00;
        PC->PressSkill(ELDCombatEntry::E);
        PC->QuickCastTestClockSec = 92.20;
        PC->V05Pressed(TEXT("Navigate"));
        PC->QuickCastTestClockSec = 92.30;
        PC->ReleaseSkill(ELDCombatEntry::E);
        TestTrue(TEXT("A right click cancels a held self skill and its release sends nothing"),
            PC->NextDirectSequence == SeqBeforeSelf + 2 && PC->GetArmedCancelSerial() == SelfCancelBase + 1
            && PC->GetArmedCancelEntry() == ELDCombatEntry::E && !PC->HasAnyQuickCastHold());
        PC->QuickCastTestClockSec = 93.00;
        PC->PressSkill(ELDCombatEntry::E);
        PC->QuickCastTestClockSec = 93.20;
        PC->V05Pressed(TEXT("Stop"));
        PC->QuickCastTestClockSec = 93.30;
        PC->ReleaseSkill(ELDCombatEntry::E);
        TestTrue(TEXT("S cancels a held self skill and its release sends nothing"),
            PC->NextDirectSequence == SeqBeforeSelf + 2 && PC->GetArmedCancelSerial() == SelfCancelBase + 2 && !PC->HasAnyQuickCastHold());

        // The default (自施技能长按预览 off, the 2026-12-18 smoothness decision): a self key fires on its press, with no hold to
        // wait on; a walk click right after it cancels nothing and the key's release sends nothing more.
        PC->Controls->bSelfCastHold = false;
        PC->QuickCastTestClockSec = 94.00;
        PC->PressSkill(ELDCombatEntry::E);
        TestTrue(TEXT("By default a self skill is sent on its press, holding nothing"),
            PC->NextDirectSequence == SeqBeforeSelf + 3 && !PC->HasAnyQuickCastHold() && !PC->ReadArmedCombatEntry(Armed));
        PC->QuickCastTestClockSec = 94.20;
        PC->V05Pressed(TEXT("Navigate"));
        PC->QuickCastTestClockSec = 94.30;
        PC->ReleaseSkill(ELDCombatEntry::E);
        TestTrue(TEXT("A walk click after it cancels nothing and the release sends nothing more"),
            PC->NextDirectSequence == SeqBeforeSelf + 3 && PC->GetArmedCancelSerial() == SelfCancelBase + 2);

        // (h) Overlapping dragged ground skills (a tape, a wall) keep their own pins: Q pinned at one point, W at another;
        // releasing W leaves Q armed on its own pin, and Q's release lays its line from there.
        for (FLDCombatEntryView& Each : PC->CombatView.Entries)
        {
            if (Each.Entry == ELDCombatEntry::Q || Each.Entry == ELDCombatEntry::W)
            {
                Each.TargetMode = uint8(ELDDemoTargetMode::GroundPoint);
                Each.WallLengthCm = 500;
            }
        }
        FVector PinQ, PinW, Pin;
        PC->QuickCastTestClockSec = 100.00;
        PC->PressSkill(ELDCombatEntry::Q);
        const bool bPinnedQ = PC->ReadLineAnchor(PinQ);
        PC->Navigation->DevSetAimRay(TPair<FVector, FVector>(FVector(0., -800., 1200.), FVector(-0.4, 0.8, -0.5).GetSafeNormal()));
        PC->QuickCastTestClockSec = 100.05;
        PC->PressSkill(ELDCombatEntry::W);
        const bool bPinnedW = PC->ReadLineAnchor(PinW);
        TestTrue(TEXT("Each dragged hold pins where its own key went down"), bPinnedQ && bPinnedW && !PinQ.Equals(PinW, 10.));
        PC->QuickCastTestClockSec = 100.08;
        PC->ReleaseSkill(ELDCombatEntry::W);
        TestTrue(TEXT("Releasing W leaves Q armed on its own pin"), PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::Q
            && PC->ReadLineAnchor(Pin) && Pin.Equals(PinQ, .01));
        PC->ReleaseSkill(ELDCombatEntry::Q);
        TestFalse(TEXT("Q's release lays its line and leaves no pin"), PC->ReadLineAnchor(Pin));

        // (i) A QuickCast locked wall keeps the body its press pinned and its drag: the release sends on that body instead of
        // re-picking one near the pointer (none here, which would refuse it).
        PC->CombatView.Entries[0].TargetMode = uint8(ELDDemoTargetMode::Unit);
        const uint64 SeqBeforeLocked = PC->NextDirectSequence;
        const auto NoTargetBefore = PC->NoTargetSerial;
        PC->QuickCastTestClockSec = 110.00;
        PC->PressSkill(ELDCombatEntry::Q);
        // The fixture observes no body: pin one as a press over it does.
        PC->LineAnchors[0] = FVector(100., 100., 0.);
        PC->LineUnits[0] = ALDPlayerController::FLineUnit{FGuid::NewGuid(), 1};
        PC->QuickCastTestClockSec = 110.10;
        PC->ReleaseSkill(ELDCombatEntry::Q);
        TestTrue(TEXT("A QuickCast locked wall sends on its pinned body and leaves no pin"),
            PC->NextDirectSequence == SeqBeforeLocked + 1 && PC->NoTargetSerial == NoTargetBefore && !PC->LineUnits[0].IsSet()
            && !PC->ReadArmedCombatEntry(Armed));
    }

    // DASH-02: Issuing MoveGround or AttackUnit while IsDashing() retains the order across the dash and pursues/attacks upon completion.
    return LDTestRunDashOrderRetention(*this);
}

// Mechanics phase 2 "快出、硬停" (PO-approved 2026-12-20): a push covers the same distance in the same time, leaves at its start
// ratio's speed, never runs backwards, and still runs at KnockEndSpeedRatio of its mean speed at its end (a hard stop, no crawl).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDKnockHardStopCurveTest, "Lockdown.Rules.ControlFeel.KnockHardStopCurve",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDKnockHardStopCurveTest::RunTest(const FString& Parameters)
{
    bool bGood = true;
    for (const double Ratio : {0., .25, .5, .8, 1.})
    {
        bool bMonotonic = true;
        double Last = 0.;
        for (int32 Step = 1; Step <= 200; ++Step)
        {
            const double Now = LDDashCurve::KnockProgress(Step / 200., Ratio);
            bMonotonic &= Now >= Last - 1e-12;
            Last = Now;
        }
        const double H = 1e-4;
        const double EndSpeed = (LDDashCurve::KnockProgress(1., Ratio) - LDDashCurve::KnockProgress(1. - H, Ratio)) / H;
        bGood &= TestTrue(FString::Printf(TEXT("ratio %.2f: whole distance in whole time"), Ratio),
            LDDashCurve::KnockProgress(0., Ratio) == 0. && FMath::IsNearlyEqual(LDDashCurve::KnockProgress(1., Ratio), 1., 1e-9));
        bGood &= TestTrue(FString::Printf(TEXT("ratio %.2f: never backwards"), Ratio), bMonotonic);
        bGood &= TestTrue(FString::Printf(TEXT("ratio %.2f: still moving at its end (%.3f x mean)"), Ratio, EndSpeed),
            FMath::IsNearlyEqual(EndSpeed, LDDashCurve::KnockEndSpeedRatio(), 1e-2));
        bool bInverts = true;
        for (const double Share : {.1, .35, .6, .9})
        {
            bInverts &= FMath::IsNearlyEqual(LDDashCurve::KnockProgress(LDDashCurve::TimeAtProgress(Share, Ratio, true), Ratio), Share, 1e-4);
        }
        bGood &= TestTrue(FString::Printf(TEXT("ratio %.2f: TimeAtProgress inverts the hard-stop curve"), Ratio), bInverts);
    }
    // The plain (voluntary) dash curve is not the push's: its end crawls.
    bGood &= TestTrue(TEXT("A voluntary dash keeps its own curve"),
        !FMath::IsNearlyEqual(LDDashCurve::TimeAtProgress(.9, .5, false), LDDashCurve::TimeAtProgress(.9, .5, true), 1e-3));
    return bGood;
}

#endif