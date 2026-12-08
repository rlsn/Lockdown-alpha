#include "Navigation/LDBodyUnstuck.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

namespace
{
    FLDCombatBodyRef UnstuckTestBody()
    {
        FLDCombatBodyRef Body;
        Body.Victim.EntityId = FGuid::NewGuid();
        Body.Victim.Life = 1;
        Body.BodyIdentity = FGuid::NewGuid();
        return Body;
    }

    // Runs probes every ProbeIntervalMs from StartMs; returns the first instant Observe asked for a relocation, or -1.
    int64 FirstRelocation(LDBodyUnstuck::FTracker& Tracker, const FLDCombatBodyRef& Body, int64 StartMs, int64 EndMs,
        TFunctionRef<LDBodyUnstuck::ERoute(int64)> RouteAt)
    {
        for (int64 Now = StartMs; Now <= EndMs; Now += LDBodyUnstuck::ProbeIntervalMs)
        {
            if (LDBodyUnstuck::Observe(Tracker, Body, RouteAt(Now), Now)) { return Now; }
        }
        return -1;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBodyUnstuckTimerTest, "Lockdown.Rules.DemoBodyUnstuck.Timer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 2026-12-08: only a continuous NoRouteRelocateMs (5 s) run without any legal route relocates a body.
bool FLDBodyUnstuckTimerTest::RunTest(const FString& Parameters)
{
    using namespace LDBodyUnstuck;
    TestEqual(TEXT("The approved no-route wait is five seconds"), NoRouteRelocateMs, int64(5000));
    const FLDCombatBodyRef Body = UnstuckTestBody();
    {
        FTracker Tracker;
        TestEqual(TEXT("Five seconds without any route relocates, not earlier"),
            FirstRelocation(Tracker, Body, 1000, 20000, [](int64) { return ERoute::None; }), int64(6000));
    }
    {
        FTracker Tracker;
        TestEqual(TEXT("A body with a route is never relocated"),
            FirstRelocation(Tracker, Body, 0, 60000, [](int64) { return ERoute::Connected; }), int64(-1));
    }
    {
        FTracker Tracker;
        TestEqual(TEXT("A route found at 4 s restarts the five seconds"),
            FirstRelocation(Tracker, Body, 0, 30000, [](int64 Now) { return Now == 4000 ? ERoute::Connected : ERoute::None; }),
            int64(10000));
    }
    {
        FTracker Tracker;
        TestEqual(TEXT("An unjudgeable probe (root motion, dash, missing world) restarts the five seconds"),
            FirstRelocation(Tracker, Body, 0, 30000, [](int64 Now) { return Now == 3000 ? ERoute::Unknown : ERoute::None; }),
            int64(9000));
    }
    {
        FTracker Tracker;
        FirstRelocation(Tracker, Body, 0, 4000, [](int64) { return ERoute::None; });
        const FLDCombatBodyRef Next = UnstuckTestBody();
        TestFalse(TEXT("A new body (a new life) does not inherit the old body's run"), Observe(Tracker, Next, ERoute::None, 5000));
        TestEqual(TEXT("The new body's run starts at its own first failure"),
            FirstRelocation(Tracker, Next, 6000, 30000, [](int64) { return ERoute::None; }), int64(10000));
        Reset(Tracker);
        TestFalse(TEXT("After a relocation the run starts over"), Observe(Tracker, Next, ERoute::None, 11000));
    }
    {
        FTracker Tracker;
        Observe(Tracker, Body, ERoute::Connected, 0);
        TestFalse(TEXT("Probes keep their cadence"), ProbeDue(Tracker, Body, ProbeIntervalMs - 1));
        TestTrue(TEXT("The next probe is due one interval later"), ProbeDue(Tracker, Body, ProbeIntervalMs));
        TestTrue(TEXT("Another body is always due"), ProbeDue(Tracker, UnstuckTestBody(), 1));
    }
    TestTrue(TEXT("A disconnected island is no route"), ClassifyProbe(false, ELDWorldQueryFailure::IncompletePath) == ERoute::None);
    TestTrue(TEXT("Standing off the navmesh is no route"), ClassifyProbe(false, ELDWorldQueryFailure::Unreachable) == ERoute::None);
    TestTrue(TEXT("An embedded capsule is no route"), ClassifyProbe(false, ELDWorldQueryFailure::Blocked) == ERoute::None);
    TestTrue(TEXT("No native support is no route"), ClassifyProbe(false, ELDWorldQueryFailure::NotGrounded) == ERoute::None);
    TestTrue(TEXT("Missing navigation is not the body's fault"), ClassifyProbe(false, ELDWorldQueryFailure::MissingNavigation) == ERoute::Unknown);
    TestTrue(TEXT("A stale world is not the body's fault"), ClassifyProbe(false, ELDWorldQueryFailure::StaleWorld) == ERoute::Unknown);
    TestTrue(TEXT("A search stopped at its node limit proves nothing"), ClassifyProbe(false, ELDWorldQueryFailure::SearchLimit) == ERoute::Unknown);
    TestTrue(TEXT("A planned route is connected"), ClassifyProbe(true, ELDWorldQueryFailure::None) == ERoute::Connected);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBodyUnstuckDestinationTest, "Lockdown.Rules.DemoBodyUnstuck.Destination",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The destination is the nearest legal ground on the main navmesh, off other bodies' crowds when that is possible.
bool FLDBodyUnstuckDestinationTest::RunTest(const FString& Parameters)
{
    using namespace LDBodyUnstuck;
    // A 500 cm pit at the origin (floor Z=100) in main ground at Z=500; only the main ground routes to the reference.
    const double PitRadius = 500;
    const auto World = [&](const FVector& Hint, FLDLegalGround& Out)
    {
        if (FVector2D(Hint).Size() < PitRadius) { return false; }
        Out.FootCm = FVector(Hint.X, Hint.Y, 500);
        Out.SurfaceCm = Out.FootCm;
        return true;
    };
    const FVector Stuck(0, 0, 100);
    FLDLegalGround To;
    TestTrue(TEXT("A body in a pit finds main ground"), ChooseDestination(Stuck, {}, {}, World, To));
    const double Nearest = FMath::CeilToDouble(PitRadius / RingStepCm) * RingStepCm;
    TestTrue(TEXT("It is outside the pit"), FVector2D(To.FootCm).Size() >= PitRadius);
    TestTrue(TEXT("It is the nearest ring with main ground"), FVector2D(To.FootCm).Size() <= Nearest + 1);
    TestEqual(TEXT("It stands on the main ground"), To.FootCm.Z, 500.);

    // A camp crowd on the whole nearest ring: the body is moved clear of it when clear ground is close by.
    TArray<FVector> Crowd;
    for (int32 Direction = 0; Direction < RingDirections; ++Direction)
    {
        const double Angle = 2. * PI * Direction / RingDirections;
        Crowd.Add(FVector(FMath::Cos(Angle) * Nearest, FMath::Sin(Angle) * Nearest, 500));
    }
    TestTrue(TEXT("A crowded rim still has a destination"), ChooseDestination(Stuck, Crowd, {}, World, To));
    double Gap = TNumericLimits<double>::Max();
    for (const FVector& Body : Crowd) { Gap = FMath::Min(Gap, FVector::Dist2D(Body, To.FootCm)); }
    TestTrue(TEXT("The destination avoids the crowd"), Gap >= CrowdRadiusCm);

    // Nothing but crowded ground nearby: the nearest crowded spot that does not overlap a body is used.
    const auto Narrow = [&](const FVector& Hint, FLDLegalGround& Out)
    { return FVector2D(Hint).Size() <= Nearest + 1 && World(Hint, Out); };
    TArray<FVector> Between;
    for (int32 Direction = 0; Direction < RingDirections; ++Direction)
    {
        const double Angle = PI * (2. * Direction + 1.) / RingDirections;
        Between.Add(FVector(FMath::Cos(Angle) * Nearest, FMath::Sin(Angle) * Nearest, 500));
    }
    TestTrue(TEXT("Crowded ground is used when it is the only ground"), ChooseDestination(Stuck, Between, {}, Narrow, To));
    Gap = TNumericLimits<double>::Max();
    for (const FVector& Body : Between) { Gap = FMath::Min(Gap, FVector::Dist2D(Body, To.FootCm)); }
    TestTrue(TEXT("It is crowded but never on top of another body"), Gap >= BodyClearanceCm && Gap < CrowdRadiusCm);

    // No ground near the body: the nearest valid fallback anchor.
    const TArray<FVector> Anchors{FVector(90000, 0, 500), FVector(50000, 0, 500), FVector(40000, 0, 500)};
    const auto Far = [&](const FVector& Hint, FLDLegalGround& Out)
    { return FVector2D(Hint).Size() > 45000 && World(Hint, Out); };
    TestTrue(TEXT("A fallback anchor is used when no ring reaches main ground"), ChooseDestination(Stuck, {}, Anchors, Far, To));
    TestEqual(TEXT("The nearest valid anchor is chosen"), To.FootCm.X, 50000.);
    const auto Nowhere = [](const FVector&, FLDLegalGround&) { return false; };
    TestFalse(TEXT("Without any main ground the body is left in place"), ChooseDestination(Stuck, {}, Anchors, Nowhere, To));
    return true;
}
#endif
