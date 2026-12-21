#include "Character/LDBodyOutline.h"
#include "Character/LDCameraMotion.h"
#include "Combat/LDCombatTypes.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDMatchTimeline.h"
#include "Framework/LDPracticeRoom.h"
#include "UI/LDBigMap.h"
#include "UI/LDControlSettings.h"
#include "UI/LDMinimap.h"
#include "UI/LDPracticeSteps.h"
#include "UI/LDTerms.h"
#include "Vision/LDSightMemory.h"
#include "Vision/LDViewTypes.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldNextCameraTest, "Lockdown.Rules.WorldNext.Camera",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDWorldNextCameraTest::RunTest(const FString&)
{
    using namespace LDCameraMotion;
    TestEqual(TEXT("No push before the kill"), KillArmFactor(-1.f, .04f), 1.f);
    TestEqual(TEXT("No push after it"), KillArmFactor(KillSeconds, .04f), 1.f);
    TestTrue(TEXT("The picture is 4% larger at the peak"), FMath::IsNearlyEqual(1.f / KillArmFactor(KillSeconds * KillPeakAt, .04f), 1.04f, .001f));
    // A2 定局: the seal's push leans 12% closer at its peak and is gone when the seal has landed.
    TestEqual(TEXT("No seal push before the seal"), SealArmFactor(0.f, .45f), 1.f);
    TestEqual(TEXT("No seal push once it landed"), SealArmFactor(.45f, .45f), 1.f);
    TestTrue(TEXT("The picture is 12% larger at the seal's peak"), FMath::IsNearlyEqual(1.f / SealArmFactor(.45f * KillPeakAt, .45f), 1.f + SealShare, .001f));
    TestFalse(TEXT("A light hit does not move the camera"), IsHeavyHit(0, 999, 10000));
    TestTrue(TEXT("A tenth of the health does"), IsHeavyHit(0, 1000, 10000));
    TestTrue(TEXT("A broken shield does"), IsHeavyHit(uint8(LDObservation::ShieldBroken), 0, 10000));
    TestEqual(TEXT("The nudge is over"), Nudge(NudgeSeconds), 0.f);
    TestTrue(TEXT("The nudge goes along the blow"), BlowDirection(FVector(-100, 0, 0), FVector(0, 0, 50)).Equals(FVector(1, 0, 0), .001));
    TestTrue(TEXT("No direction from inside the body"), BlowDirection(FVector::ZeroVector, FVector::ZeroVector).IsZero());

    float Step = 0.f;
    TestEqual(TEXT("At rest the arm is untouched"), DeliveryFactor(Step), 1.f);
    for (int32 Frame = 0; Frame < 60; ++Frame) { Step = AdvanceDelivery(Step, true, 1.f / 60.f); }
    TestTrue(TEXT("Reading pulls out one step"), FMath::IsNearlyEqual(DeliveryFactor(Step), DeliveryArmFactor, .0001f));
    for (int32 Frame = 0; Frame < 60; ++Frame) { Step = AdvanceDelivery(Step, false, 1.f / 60.f); }
    TestEqual(TEXT("And comes back exactly"), DeliveryFactor(Step), 1.f);

    // 追镜: walking (even at the speed cap) is followed exactly; a blink is caught up with, not jumped to; a respawn snaps.
    FFollow Follow;
    FVector Body(0, 0, 100);
    TestTrue(TEXT("The first frame stands on the body"), Follow.Step(Body, 1.f / 60.f).Equals(Body));
    bool bWalkExact = true;
    for (int32 Frame = 0; Frame < 60; ++Frame)
    {
        Body.X += 540. / 60.;
        bWalkExact &= Follow.Step(Body, 1.f / 60.f).Equals(Body, .01);
    }
    TestTrue(TEXT("Walking at the speed cap is followed without lag"), bWalkExact);
    const FVector Before = Body;
    Body.Y += 600.;
    const FVector Caught = Follow.Step(Body, 1.f / 60.f);
    TestTrue(TEXT("A blink leaves the camera most of the way behind on its frame"), FVector::Dist2D(Caught, Before) < 120.);
    float Seconds = 1.f / 60.f;
    double Gap = FVector::Dist2D(Caught, Body);
    bool bCloser = true;
    while (Seconds < .3f)
    {
        const double Next = FVector::Dist2D(Follow.Step(Body, 1.f / 60.f), Body);
        bCloser &= Next < Gap || Next == 0.;
        Gap = Next;
        Seconds += 1.f / 60.f;
    }
    TestTrue(TEXT("The camera closes in every frame"), bCloser);
    TestTrue(TEXT("Most of the gap is gone after .3 s"), Gap < 600. * .2);
    for (int32 Frame = 0; Frame < 60; ++Frame) { Follow.Step(Body, 1.f / 60.f); }
    TestTrue(TEXT("And it arrives"), Follow.Step(Body, 1.f / 60.f).Equals(Body, .01));
    Body.X += FollowSnapCm + 1.;
    TestTrue(TEXT("A respawn across the map snaps"), Follow.Step(Body, 1.f / 60.f).Equals(Body, .01));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldNextDeathGlideTest, "Lockdown.Rules.WorldNext.DeathGlide",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDWorldNextDeathGlideTest::RunTest(const FString&)
{
    using namespace LDCameraMotion;
    TestEqual(TEXT("The fall settles first"), GlideAt(GlideWaitSeconds).Share, 0.f);
    const FGlide Held = GlideAt(GlideWaitSeconds + GlideOutSeconds + GlideHoldSeconds * .5);
    TestTrue(TEXT("It holds on the killer with the mark up"), Held.Share == 1.f && Held.Mark == 1.f && !Held.bDone);
    const FGlide Over = GlideAt(GlideSeconds + .01);
    TestTrue(TEXT("It is home at the end"), Over.Share == 0.f && Over.Mark == 0.f && Over.bDone);
    FDeathGlide Glide;
    TestTrue(TEXT("A death glides"), Glide.Begin(7, 2, FVector(100, 0, 0), 3, 10.));
    Glide.Stop();
    TestFalse(TEXT("A stopped glide never starts again in that life"), Glide.Begin(7, 2, FVector(200, 0, 0), 3, 11.));
    TestTrue(TEXT("The next life may"), Glide.Begin(7, 3, FVector(200, 0, 0), 3, 12.));
    FDeathGlide Unseen;
    Unseen.Decline(7, 2);
    TestTrue(TEXT("An unseen killer is answered without a glide"), !Unseen.IsRunning() && Unseen.Answered(7, 2)
        && !Unseen.Begin(7, 2, FVector::ZeroVector, 0, 1.));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldNextSightMemoryTest, "Lockdown.Rules.WorldNext.SightMemory",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDWorldNextSightMemoryTest::RunTest(const FString&)
{
    LDSight::FMemory Memory;
    LDSight::FSample One, Two;
    One.Contender = FGuid(1, 0, 0, 1);
    One.Handle = FGuid(1, 0, 0, 2);
    One.AtCm = FVector(100, 200, 0);
    Two.Contender = FGuid(2, 0, 0, 1);
    Two.Handle = FGuid(2, 0, 0, 2);
    TArray<LDSight::FSeen> Ghosts;
    Memory.Observe(5, 1, 10., {One, Two}, {});
    Memory.Ghosts(10., Ghosts);
    TestTrue(TEXT("A contender in view leaves no ghost"), Ghosts.IsEmpty());
    TestNotNull(TEXT("One in view at the end is known"), Memory.VisibleAtEnd(5, 1, One.Contender, 10.2, 1.));
    TestNull(TEXT("A stale frame proves nothing"), Memory.VisibleAtEnd(5, 1, One.Contender, 12., 1.));
    // One walks off, Two dies in view.
    Memory.Observe(5, 1, 10.1, {}, {Two.Handle});
    Memory.Ghosts(11., Ghosts);
    TestTrue(TEXT("Only the one that walked off leaves a ghost, where it was seen"),
        Ghosts.Num() == 1 && Ghosts[0].Contender == One.Contender && Ghosts[0].AtCm == One.AtCm);
    TestNull(TEXT("One out of view at the end is not shown"), Memory.VisibleAtEnd(5, 1, One.Contender, 10.2, 1.));
    Memory.Ghosts(10. + LDSight::GhostSeconds + .2, Ghosts);
    TestTrue(TEXT("The ghost is gone after three seconds"), Ghosts.IsEmpty());
    TestTrue(TEXT("It fades evenly"), FMath::IsNearlyEqual(LDSight::GhostAlpha(1.5), .5f, .001f));
    Memory.Observe(5, 2, 10.3, {}, {});
    TestNull(TEXT("A new life starts with nothing seen"), Memory.Find(One.Contender));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldNextOutlineTest, "Lockdown.Rules.WorldNext.BodyOutline",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDWorldNextOutlineTest::RunTest(const FString&)
{
    using namespace LDBodyOutline;
    FTrack Track;
    TestFalse(TEXT("Nothing shows untouched"), Track.IsShown());
    Track.Step(true, false, 1., .1f);
    TestTrue(TEXT("A hover draws the line alone"), Track.Line == 1.f && Track.Fill == 0.f && Track.Blink(1.) == 0.f);
    Track.Step(true, true, 2., .016f);
    TestEqual(TEXT("Becoming the target blinks white"), Track.Blink(2.), 1.f);
    Track.Step(false, true, 2. + BlinkSeconds + .01, .016f);
    TestTrue(TEXT("The target keeps the line and a faint red off the pointer"), Track.Line == 1.f
        && FMath::IsNearlyEqual(Track.Fill, SettledFill, .001f) && Track.Blink(2. + BlinkSeconds + .01) == 0.f);
    TestTrue(TEXT("The fill is faint"), LookOf(Track, 3.).Fill < .2f);
    Track.Step(false, false, 3., float(LeaveSeconds));
    TestFalse(TEXT("Let go, it fades out"), Track.IsShown());
    TestTrue(TEXT("The line grows with the distance and has a limit"), WidthCm(2000., 60., 1920) > WidthCm(1000., 60., 1920)
        && WidthCm(1e7, 60., 1920) == MaxLineCm && WidthCm(1000., 60., 0) == 0.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldNextBigMapTest, "Lockdown.Rules.WorldNext.BigMap",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDWorldNextBigMapTest::RunTest(const FString&)
{
    const ULDControlSettings* Settings = GetDefault<ULDControlSettings>();
    TestTrue(TEXT("The field guide shows by default"), Settings->FieldGuideShown());
    TestEqual(TEXT("Seconds round up"), LDMinimapLabels::Clock(41001), FString(TEXT("0:42")));
    TestEqual(TEXT("Minutes"), LDMinimapLabels::Clock(125000), FString(TEXT("2:05")));

    FLDPublicMatchView Match;
    Match.Timeline.Stage = ELDMatchStage::Field;
    Match.Timeline.FieldStartedAtMs = 1000;
    Match.Timeline.FieldBaseMs = 50000;
    Match.Timeline.FieldEndT = -1;
    FLDObjectiveView Arena;
    Arena.Kind = ELDObjectiveKind::Arena;
    Arena.Phase = ELDObjectivePhase::Announced;
    Arena.OpensAtT = 80000;
    Arena.ClosesAtT = 120000;
    Match.Objectives.Add(Arena);
    TArray<LDMinimapLabels::FContest> Labels = LDMinimapLabels::Contests(Match, 11000);
    if (TestEqual(TEXT("The announced arena is named"), Labels.Num(), 1))
    {
        TestEqual(TEXT("It counts to the opening"), Labels[0].Name, FString(LDTerms::Arena) + TEXT(" · ") + LDTerms::MapOpensIn);
        TestEqual(TEXT("On the field clock"), Labels[0].Clock, FString(TEXT("0:20")));
    }
    Match.Objectives[0].Phase = ELDObjectivePhase::Open;
    Labels = LDMinimapLabels::Contests(Match, 41000);
    if (TestEqual(TEXT("The open arena is named"), Labels.Num(), 1))
    {
        TestEqual(TEXT("It counts to the close"), Labels[0].Clock, FString(TEXT("0:30")));
    }
    TestTrue(TEXT("A quiet map has no contest labels"), LDMinimapLabels::Contests(FLDPublicMatchView(), 0).IsEmpty());

    const FBox2D Box(FVector2D(10, 10), FVector2D(60, 30));
    const FBox2D Moved = LDMinimapLabels::Settle(Box, MakeArrayView(&Box, 1), FVector2D(200, 200));
    TestTrue(TEXT("A label steps out of the way inside the map"), !Moved.Intersect(Box) && Moved.Min.Y >= 0. && Moved.Max.Y <= 200.);
    TestTrue(TEXT("A free label stays"), LDMinimapLabels::Settle(Box, {}, FVector2D(200, 200)) == Box);

    const FVector2D Corner(-800, 400);
    TestTrue(TEXT("It starts at the minimap"), LDBigMapMotion::PoseAt(0.f, Corner).Offset.Equals(Corner));
    const LDBigMapMotion::FPose Open = LDBigMapMotion::PoseAt(1.f, Corner);
    TestTrue(TEXT("And stands at the centre in full size"), Open.Offset.IsNearlyZero() && Open.Scale == 1.f);
    TestEqual(TEXT("It opens in its time"), LDBigMapMotion::Advance(0.f, true, float(LDBigMapMotion::OpenSeconds)), 1.f);
    TestEqual(TEXT("And closes"), LDBigMapMotion::Advance(1.f, false, float(LDBigMapMotion::CloseSeconds)), 0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldNextPracticeCourseTest, "Lockdown.Rules.WorldNext.PracticeCourse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDWorldNextPracticeCourseTest::RunTest(const FString&)
{
    FLDPracticeCourse::FTerms Terms;
    Terms.SprayMs = 8000;
    Terms.SprayFloorsMs = {2000, 5000};
    Terms.DeliverMs = 2500;
    Terms.TurfRadiusCm = 600.;
    Terms.DeliveryRadiusCm = 250.;
    const FVector Turf(0, 0, 0), Delivery(2000, 0, 0), Away(0, 5000, 0);
    FString Error;
    FLDPracticeCourse Course;
    TestFalse(TEXT("Touching rings are refused"), Course.Begin(Terms, Turf, FVector(800, 0, 0), 0, Error));
    if (!TestTrue(TEXT("The course is laid"), Course.Begin(Terms, Turf, Delivery, 0, Error))) { return false; }
    FLDPracticeCourseSample Player;
    Player.Contender = FGuid(1, 0, 0, 1);
    Player.bAlive = true;
    Player.Life = 1;
    const auto StepTo = [&](const FVector& Foot, int64 AtMs)
    {
        Player.FootCm = Foot;
        Course.Step(AtMs, MakeArrayView(&Player, 1));
        return Course.GetRows()[0];
    };
    StepTo(Turf, 0);
    TestEqual(TEXT("Standing there sprays"), StepTo(Turf, 4000).ProgressBp, 5000);
    TestEqual(TEXT("Leaving falls to the floor reached"), StepTo(Away, 4100).ProgressBp, 2500);
    StepTo(Turf, 5000);
    FLDPracticeCourseRow Row = StepTo(Turf, 11000);
    TestTrue(TEXT("A full spray is a badge in hand"), Row.bHoldsBadge && Row.Sprays == 1 && Row.ProgressBp == 0);
    StepTo(Delivery, 12000);
    TestEqual(TEXT("The delivery reads"), StepTo(Delivery, 13000).ProgressBp, 4000);
    TestEqual(TEXT("And keeps its reading outside"), StepTo(Away, 13100).ProgressBp, 4000);
    StepTo(Delivery, 14000);
    Row = StepTo(Delivery, 16000);
    TestTrue(TEXT("The badge is handed in"), !Row.bHoldsBadge && Row.Deliveries == 1);
    StepTo(Turf, 17000);
    Row = StepTo(Turf, 25000);
    TestTrue(TEXT("It can be done again"), Row.bHoldsBadge && Row.Sprays == 2);
    Player.bAlive = false;
    Row = StepTo(Turf, 26000);
    TestTrue(TEXT("A death loses the badge and nothing else"), !Row.bHoldsBadge && Row.Sprays == 2 && Row.Deliveries == 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldNextPracticeStepsTest, "Lockdown.Rules.WorldNext.PracticeSteps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDWorldNextPracticeStepsTest::RunTest(const FString&)
{
    LDPracticeSteps::FTracker Steps;
    TestEqual(TEXT("The first step is open"), Steps.Next(), 0);
    TestFalse(TEXT("Nothing known ticks nothing"), Steps.Observe(LDPracticeSteps::Read(nullptr, nullptr, nullptr, nullptr), 1.));
    FLDCombatOwnerView Combat;
    Combat.Cues.ReleasedAtMs = 500;
    Combat.Cues.bReleasedBasic = true;
    TestFalse(TEXT("A basic attack is no skill"), Steps.Observe(LDPracticeSteps::Read(&Combat, nullptr, nullptr, nullptr), 2.));
    Combat.Cues.bReleasedBasic = false;
    Combat.Cues.CastDefinitionId = TEXT("active_throw");
    TestTrue(TEXT("A released skill ticks"), Steps.Observe(LDPracticeSteps::Read(&Combat, nullptr, nullptr, nullptr), 3.));
    Combat.Cues.bReleasedBasic = true;
    TestFalse(TEXT("And stays ticked"), Steps.Observe(LDPracticeSteps::Read(&Combat, nullptr, nullptr, nullptr), 4.));
    TestTrue(TEXT("The card is next"), Steps.IsDone(0) && Steps.Next() == 1);
    FLDPracticeCourseRow Course;
    Course.Sprays = 1;
    Course.Deliveries = 1;
    Steps.Observe(LDPracticeSteps::Read(nullptr, nullptr, nullptr, &Course), 5.);
    TestTrue(TEXT("Later steps tick out of order"), Steps.IsDone(3) && Steps.IsDone(4) && Steps.Next() == 1);
    return true;
}
#endif
