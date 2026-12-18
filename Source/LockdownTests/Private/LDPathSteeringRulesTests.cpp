#include "Navigation/LDPathSteering.h"
#include "Combat/LDCombatBagBlocker.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPathSteeringCreationExitTest, "Lockdown.Rules.DemoPathSteering.CreationExit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// P1-A: a route end a wall now covers moves out to the wall's nearest face, a body radius and the arrival tolerance past it;
// of the two long faces, as near as each other from the wall's middle, the one on the walker's side.
bool FLDPathSteeringCreationExitTest::RunTest(const FString& Parameters)
{
    using namespace LDPathSteering;
    FLDCreationFootprint Wall;
    Wall.Centre = FVector(1000, 2000, 50);
    Wall.Along = FVector2D(1, 0);
    Wall.HalfLengthCm = 150;
    Wall.HalfWidthCm = 15;
    const double R = 35, Out = Wall.HalfWidthCm + R + WaypointToleranceCm;
    TArray<FVector2D> Exits;
    CreationExits(Wall, Wall.Centre, Wall.Centre - FVector(0, 300, 0), R, WaypointToleranceCm, Exits);
    TestTrue(TEXT("An end in the wall's middle leaves by the long face on the walker's side"),
        Exits.Num() == 4 && Exits[0].Equals(FVector2D(1000, 2000 - Out), .01) && Exits[1].Equals(FVector2D(1000, 2000 + Out), .01));
    CreationExits(Wall, Wall.Centre, Wall.Centre + FVector(0, 300, 0), R, WaypointToleranceCm, Exits);
    TestTrue(TEXT("and by the other long face for a walker on the other side"), Exits.Num() == 4 && Exits[0].Equals(FVector2D(1000, 2000 + Out), .01));
    CreationExits(Wall, Wall.Centre + FVector(100, 5, 0), Wall.Centre - FVector(0, 300, 0), R, WaypointToleranceCm, Exits);
    TestTrue(TEXT("An end off the middle leaves by its nearest face whichever side the walker is on"),
        Exits.Num() == 4 && Exits[0].Equals(FVector2D(1100, 2000 + Out), .01));
    CreationExits(Wall, Wall.Centre + FVector(130, 0, 0), Wall.Centre - FVector(0, 300, 0), R, WaypointToleranceCm, Exits);
    TestTrue(TEXT("Short of the wall's end the long face is still nearer than the short one"), Exits.Num() == 4
        && Exits[0].Equals(FVector2D(1130, 2000 - Out), .01) && Exits.Last().Equals(FVector2D(1000 - (Wall.HalfLengthCm + R + WaypointToleranceCm), 2000), .01));
    CreationExits(Wall, Wall.Centre + FVector(140, 0, 0), Wall.Centre - FVector(0, 300, 0), R, WaypointToleranceCm, Exits);
    TestTrue(TEXT("By its end the short face is nearer"), Exits.Num() == 4
        && Exits[0].Equals(FVector2D(1000 + Wall.HalfLengthCm + R + WaypointToleranceCm, 2000), .01));
    Wall.Along = FVector2D(0, 1);
    CreationExits(Wall, Wall.Centre, Wall.Centre - FVector(300, 0, 0), R, WaypointToleranceCm, Exits);
    TestTrue(TEXT("A wall turned square leaves square to its own faces"), Exits.Num() == 4 && Exits[0].Equals(FVector2D(1000 - Out, 2000), .01));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPathSteeringHeldGoalTest, "Lockdown.Rules.DemoPathSteering.HeldGoal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// #97: a ground walk whose clicked spot another body already stands on stops beside it instead of pushing.
bool FLDPathSteeringHeldGoalTest::RunTest(const FString& Parameters)
{
    using namespace LDPathSteering;
    const double R = 40;
    const FVector2D Goal(0, 0);
    const double Contact = 2 * R + WaypointToleranceCm;
    const FBodyDisc OnSpot{FVector2D(0, 0), R};
    TestTrue(TEXT("Touching the body that stands on the spot is an arrival"),
        BlockedAtHeldGoal(FVector2D(-Contact, 0), R, Goal, {OnSpot}));
    TestFalse(TEXT("Short of contact with that body the walk goes on"),
        BlockedAtHeldGoal(FVector2D(-Contact - 1, 0), R, Goal, {OnSpot}));
    TestFalse(TEXT("Nobody near the spot: no early arrival"), BlockedAtHeldGoal(FVector2D(-Contact, 0), R, Goal, {}));

    const FBodyDisc Beside{FVector2D(0, 2 * R + 1), R};
    TestFalse(TEXT("A body the walker can still stand next to on the spot does not hold it"),
        BlockedAtHeldGoal(FVector2D(0, 2 * R + 1 + Contact), R, Goal, {Beside}));

    const FBodyDisc Crowd{FVector2D(-2 * R, 0), R};
    TestTrue(TEXT("Touching a body that touches the holder is an arrival (a crowd at the spot)"),
        BlockedAtHeldGoal(FVector2D(-2 * R - Contact, 0), R, Goal, {Crowd, OnSpot}));
    const FBodyDisc Stray{FVector2D(-600, 0), R};
    TestFalse(TEXT("Touching a body away from the holding group is not an arrival"),
        BlockedAtHeldGoal(FVector2D(-600 - Contact, 0), R, Goal, {Stray, OnSpot}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPathSteeringSeparationTest, "Lockdown.Rules.DemoPathSteering.Separation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// PO 2026-12-11 soft body collision: overlapping bodies are pushed apart along the line between their centres.
bool FLDPathSteeringSeparationTest::RunTest(const FString& Parameters)
{
    using namespace LDPathSteering;
    const double R = 40, Cap = 120;
    TestTrue(TEXT("Apart bodies do not push"), SeparationVelocity({0, 0}, R, 1, {{{81, 0}, R, false, 2}}, Cap).IsZero());
    const FVector2D Half = SeparationVelocity({0, 0}, R, 1, {{{40, 0}, R, false, 2}}, Cap);
    TestTrue(TEXT("Half overlap: half the cap, half of it to each body, away from the other"),
        Half.Equals(FVector2D(-Cap * .5 * .5, 0), .001));
    TestTrue(TEXT("Against an anchored body this one takes the whole share"),
        SeparationVelocity({0, 0}, R, 1, {{{40, 0}, R, true, 2}}, Cap).Equals(FVector2D(-Cap * .5, 0), .001));
    const FVector2D A = SeparationVelocity({0, 0}, R, 1, {{{0, 0}, R, false, 2}}, Cap);
    const FVector2D B = SeparationVelocity({0, 0}, R, 2, {{{0, 0}, R, false, 1}}, Cap);
    TestTrue(TEXT("Bodies on the same spot split in opposite directions"), A.X * B.X < 0 && (A + B).IsNearlyZero());
    TestTrue(TEXT("A crowd never pushes faster than the cap"),
        SeparationVelocity({0, 0}, R, 1, {{{-1, 0}, R, true, 2}, {{0, -1}, R, true, 3}, {{1, 1}, R, true, 4}}, Cap).Size() <= Cap + .001);
    TestTrue(TEXT("No cap, no push"), SeparationVelocity({0, 0}, R, 1, {{{10, 0}, R, false, 2}}, 0).IsZero());

    // Two bodies ordered to the same point: each walks there until it arrives (within 12 cm, or touching a body that holds the
    // point, BlockedAtHeldGoal) and is separated every step. Started stacked on it (a dash, a spawn) they separate too.
    const double Speed = 240, Dt = .05;
    const auto Run = [&](FVector2D P0, FVector2D P1, bool bWalk)
    {
        FVector2D P[2] = {P0, P1};
        bool Arrived[2] = {!bWalk, !bWalk};
        for (int32 Step = 0; Step < 200; ++Step)
        {
            FVector2D Next[2];
            for (int32 I = 0; I < 2; ++I)
            {
                Arrived[I] |= P[I].Size() <= WaypointToleranceCm || BlockedAtHeldGoal(P[I], R, FVector2D::ZeroVector, {{P[1 - I], R}});
                const FVector2D Walk = Arrived[I] ? FVector2D::ZeroVector : -P[I].GetSafeNormal() * Speed;
                Next[I] = P[I] + (Walk + SeparationVelocity(P[I], R, uint32(I), {{P[1 - I], R, false, uint32(1 - I)}}, Speed * .5)) * Dt;
            }
            P[0] = Next[0];
            P[1] = Next[1];
        }
        return FVector2D::Distance(P[0], P[1]);
    };
    const double Walked = Run({-300, 0}, {500, 10}, true);
    TestTrue(FString::Printf(TEXT("Two bodies sent to one point end separated (%.1f cm apart)"), Walked), Walked >= 2 * R - 1);
    const double Stacked = Run({0, 0}, {0, 0}, false);
    TestTrue(FString::Printf(TEXT("Two stacked bodies are pushed apart (%.1f cm apart)"), Stacked), Stacked >= 2 * R - 1);
    return true;
}
#endif
