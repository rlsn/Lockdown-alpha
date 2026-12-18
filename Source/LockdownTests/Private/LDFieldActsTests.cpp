#include "World/LDFieldEscort.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/LDOpponentPolicy.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDPacingTypes.h"
#include "Misc/AutomationTest.h"
#include "World/LDFieldPacing.h"
#include "World/LDRestDummy.h"
#include "LDTestApprovedFixture.h"

// Phase 2B (三幕心流): F1's two flags, F2's 擂台战意 and cold-zone locker, F3's black-box escort, the AI's hotspot card
// weights and the rest spring dummy, as pure rules on the approved content.
// Named (not anonymous) so unity builds cannot collide with another test file's helpers.
namespace LDFieldActsTesting
{
double Cm(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; }

LDFieldPacing::FPresence At(uint32 Id, const FVector& Foot, bool bControlled = false)
{
    LDFieldPacing::FPresence Out;
    Out.Contender = FGuid(0x2B, 0, 0, Id);
    Out.FootCm = Foot;
    Out.bControlled = bControlled;
    return Out;
}

FLDTurfBodySample Body(uint32 Id, const FVector& Foot, int32 Seat, bool bProtected = false)
{
    FLDTurfBodySample Row;
    Row.Contender = FGuid(0x2B, 0, 0, Id);
    Row.Life = 1;
    Row.FootCm = Foot;
    Row.bAlive = true;
    Row.bProtected = bProtected;
    Row.Seat = Seat;
    return Row;
}

bool Approved(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& Catalog)
{
    return LDTestApprovedFixture::Read(Test, Catalog) && Catalog.IsValid();
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldActsFlagPairTest, "Lockdown.Rules.DemoRest.Acts.FlagPair",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldActsFlagPairTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldActsTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    // Four flags on a line; 0-3 has no walk, so the longest walk is 1-3 (the straight 0-3 would be longer).
    const TArray<LDFieldPacing::FPoint> Flags = {{TEXT("mini_flag_a"), FVector(0, 0, 0)}, {TEXT("mini_flag_b"), FVector(1000, 0, 0)},
        {TEXT("mini_flag_c"), FVector(4000, 0, 0)}, {TEXT("mini_flag_d"), FVector(6000, 0, 0)}};
    const auto Walk = [&Flags](int32 A, int32 B) { return (A == 0 && B == 3) ? -1. : FVector::Dist(Flags[A].PositionCm, Flags[B].PositionCm); };
    int32 A = INDEX_NONE, B = INDEX_NONE;
    bool bGood = TestTrue(TEXT("The pair is the longest walk among the flags that walk to each other"),
        LDFieldPacing::FarthestPair(Flags.Num(), Walk, A, B) && A == 1 && B == 3);
    bGood &= TestTrue(TEXT("Equal walks keep the lower indices"),
        LDFieldPacing::FarthestPair(3, [](int32, int32) { return 500.; }, A, B) && A == 0 && B == 1);
    bGood &= TestFalse(TEXT("No two flags that walk to each other: no pair (the single-flag fallback)"),
        LDFieldPacing::FarthestPair(3, [](int32, int32) { return -1.; }, A, B) || A != INDEX_NONE);
    bGood &= TestFalse(TEXT("One flag makes no pair"), LDFieldPacing::FarthestPair(1, Walk, A, B));

    FLDObjectiveState::FPlan Plan;
    Plan.FlagSlots = {1, 3};
    FLDObjectiveState Pair;
    FString Error;
    if (!TestTrue(TEXT("Two planned flags begin"), Pair.Begin(P, Flags, FVector(3000, 3000, 0), 11, Error, &Plan))) { AddError(Error); return false; }
    TArray<FVector> Hotspots;
    Pair.SegmentHotspots(0, Hotspots);
    bGood &= TestTrue(TEXT("F1's hotspots are its two flags"), Hotspots.Num() == 2 && Hotspots[0].Equals(Flags[1].PositionCm)
        && Hotspots[1].Equals(Flags[3].PositionCm));
    bGood &= TestTrue(TEXT("The announcement opens two rows, one per planned flag, in slot order"), Pair.Advance(P.Objective.StartMs - P.Objective.AnnounceLeadMs)
        && Pair.Views.Num() == 2 && Pair.Views[0].Slot == 0 && Pair.Views[1].Slot == 1
        && Pair.Views[0].AnchorId == Flags[1].Id && Pair.Views[1].AnchorId == Flags[3].Id
        && Pair.Views[0].Kind == ELDObjectiveKind::MiniFlag && Pair.Views[1].Kind == ELDObjectiveKind::MiniFlag
        && Pair.Views[0].Serial == 1 && Pair.Views[1].Serial == 1);
    const int64 Open = P.Objective.StartMs;
    Pair.Advance(Open);
    bGood &= TestTrue(TEXT("Both open together"), Pair.Views[0].IsOpenFlag() && Pair.Views[1].IsOpenFlag());
    const FVector First = Flags[1].PositionCm, Second = Flags[3].PositionCm;
    bool bChanged = false;
    TArray<int32> Won;
    Pair.StepFlag(Open, {At(1, First), At(2, Second), At(3, Second)}, bChanged, &Won);
    bGood &= TestTrue(TEXT("Each flag counts its own circle: the first sprayed alone, the second contested"),
        Pair.Views[0].Sprayer == At(1, First).Contender && !Pair.Views[0].bContested && Pair.Views[1].bContested
        && !Pair.Views[1].Sprayer.IsValid());
    Pair.StepFlag(Open + 2000, {At(1, First), At(2, Second), At(3, First + FVector(5000, 5000, 0))}, bChanged, &Won);
    bGood &= TestTrue(TEXT("The second flag's sprayer starts once its rival left, the first runs on"), Pair.Views[0].SprayMs == 2000
        && Pair.Views[1].Sprayer == At(2, Second).Contender && Pair.Views[1].SprayMs == 0);
    Won.Reset();
    bGood &= TestTrue(TEXT("The first flag is won by its own sprayer, the second still runs"),
        Pair.StepFlag(Open + 3000, {At(1, First), At(2, Second)}, bChanged, &Won) && Won.Num() == 1 && Won[0] == 0
        && Pair.Views[0].Phase == ELDObjectivePhase::Won && Pair.Views[0].Winner == At(1, First).Contender
        && Pair.Views[1].IsOpenFlag() && Pair.Views[1].SprayMs == 1000);
    Won.Reset();
    bGood &= TestTrue(TEXT("The second flag is won separately"), Pair.StepFlag(Open + 5000, {At(1, First), At(2, Second)}, bChanged, &Won)
        && Won.Num() == 1 && Won[0] == 1 && Pair.Views[1].Winner == At(2, Second).Contender);
    const FLDObjectiveView* Near = LDFieldPacing::NearestLive(Pair.Views, First);
    bGood &= TestTrue(TEXT("Settled rows are no longer pointed at"), Near == nullptr);

    FLDObjectiveState Fallback;
    FLDObjectiveState::FPlan Single;
    Single.FlagSlots = {2};
    Fallback.Begin(P, Flags, FVector(3000, 3000, 0), 11, Error, &Single);
    Fallback.Advance(Open);
    bGood &= TestTrue(TEXT("The fallback plan opens one flag"), Fallback.Views.Num() == 1 && Fallback.Views[0].AnchorId == Flags[2].Id);
    bGood &= TestTrue(TEXT("The nearest live row is the HUD's pointer"),
        LDFieldPacing::NearestLive(Fallback.Views, FVector::ZeroVector) == &Fallback.Views[0]);
    FLDObjectiveState Bad;
    FLDObjectiveState::FPlan Twice;
    Twice.FlagSlots = {1, 1};
    bGood &= TestFalse(TEXT("A plan naming one flag twice is refused"), Bad.Begin(P, Flags, FVector::ZeroVector, 1, Error, &Twice));
    Twice.FlagSlots = {7};
    bGood &= TestFalse(TEXT("A plan naming no flag is refused"), Bad.Begin(P, Flags, FVector::ZeroVector, 1, Error, &Twice));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldActsArenaFervorTest, "Lockdown.Rules.DemoRest.Acts.ArenaFervor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldActsArenaFervorTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldActsTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDDemoContentParameters& P = Content.Parameters;
    const int64 Haste = P.Objective.ArenaCooldownHasteBp;
    bool bGood = TestEqual(TEXT("Approved: 擂台战意 is 20% cooldown haste"), Haste, int64(2000));
    bGood &= TestEqual(TEXT("A 4 s cooldown runs 4 / 1.2 s, rounded up"), LDPacing::HasteCooldownMs(4000, Haste), int64(3334));
    bGood &= TestEqual(TEXT("A 6 s cooldown runs 5 s"), LDPacing::HasteCooldownMs(6000, Haste), int64(5000));
    bGood &= TestEqual(TEXT("No haste outside the arena"), LDPacing::HasteCooldownMs(4000, 0), int64(4000));
    // The slot's shortest reuse (Phase 2A) still holds over the hastened cooldown.
    const int64 QReuse = LDCombatSourceRules::MinReuseMs(Content, FName(TEXT("craft_q_targeted")));
    bGood &= TestTrue(TEXT("A short Q hastened below its shortest reuse is held at the reuse"), QReuse > 0
        && LDPacing::HasteCooldownMs(QReuse, Haste) < QReuse
        && FMath::Max(LDPacing::HasteCooldownMs(QReuse, Haste), QReuse) == QReuse);

    // 参与保底: every entrant besides the winner whose damage inside reached the approved floor.
    bGood &= TestTrue(TEXT("Approved: 2 floor points for at least 180 HP dealt inside (Review1-C)"),
        P.Objective.ArenaFloorPoints == 2 && P.Objective.ArenaFloorDamageP2 == 18000);
    FLDObjectiveState State;
    const FGuid Winner = At(1, FVector::ZeroVector).Contender, Fought = At(2, FVector::ZeroVector).Contender,
        Grazed = At(3, FVector::ZeroVector).Contender, Idle = At(4, FVector::ZeroVector).Contender;
    State.ArenaDamageP2.Add(Fought, 18000);
    State.ArenaDamageP2.Add(Winner, 50000);
    State.ArenaDamageP2.Add(Grazed, 17999);
    State.ArenaDamageP2.Add(Idle, 0);
    TArray<FGuid> Earners;
    State.ArenaFloorEarners(Winner, P.Objective.ArenaFloorDamageP2, Earners);
    bGood &= TestTrue(TEXT("The winner and those short of the floor keep no floor share"), Earners.Num() == 1 && Earners[0] == Fought);
    State.ArenaFloorEarners(FGuid(), 0, Earners);
    bGood &= TestTrue(TEXT("Without a floor any damage counts, none never does; sorted by id"), Earners.Num() == 3
        && Earners[0] < Earners[1] && Earners[1] < Earners[2] && !Earners.Contains(Idle));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldActsColdLockerTest, "Lockdown.Rules.DemoRest.Acts.ColdLocker",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldActsColdLockerTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldActsTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Approved: the cold locker pays 550 XP and 2 points"),
        P.Explore.ColdLockerRewardXP == 550 && P.Explore.ColdLockerPoints == 2);
    const FVector Centre(1000, 1000, 0);
    bGood &= TestTrue(TEXT("Quadrants run counter-clockwise from +X+Y"), LDFieldPacing::Quadrant(Centre, Centre + FVector(5, 5, 0)) == 0
        && LDFieldPacing::Quadrant(Centre, Centre + FVector(-5, 5, 0)) == 1 && LDFieldPacing::Quadrant(Centre, Centre + FVector(-5, -5, 0)) == 2
        && LDFieldPacing::Quadrant(Centre, Centre + FVector(5, -5, 0)) == 3);
    const TArray<LDFieldPacing::FPoint> Lockers = {{TEXT("locker_ne"), Centre + FVector(3000, 3000, 0)},
        {TEXT("locker_sw_near"), Centre + FVector(-1000, -1000, 0)}, {TEXT("locker_sw_far"), Centre + FVector(-4000, -2000, 0)},
        {TEXT("locker_nw"), Centre + FVector(-6000, 6000, 0)}};
    // The camps gathered for the arena sit north-east: the cold zone is the south-west.
    const TArray<FVector> Busy = {Centre + FVector(800, 500, 0), Centre + FVector(1500, 200, 0), Centre + FVector(-300, 900, 0)};
    bool bDiagonal = false;
    bGood &= TestTrue(TEXT("The farthest free locker in the quadrant diagonal to the busiest one"),
        LDFieldPacing::PickColdLocker(Lockers, Centre, Busy, [](int32) { return true; }, &bDiagonal) == 2 && bDiagonal);
    bGood &= TestTrue(TEXT("A stocked locker there is skipped"),
        LDFieldPacing::PickColdLocker(Lockers, Centre, Busy, [](int32 Index) { return Index != 2; }, &bDiagonal) == 1 && bDiagonal);
    bGood &= TestTrue(TEXT("Nothing free in the diagonal: the farthest free locker anywhere"),
        LDFieldPacing::PickColdLocker(Lockers, Centre, Busy, [](int32 Index) { return Index == 0 || Index == 3; }, &bDiagonal) == 3
        && !bDiagonal);
    bGood &= TestEqual(TEXT("None free: none"), LDFieldPacing::PickColdLocker(Lockers, Centre, Busy, [](int32) { return false; }),
        int32(INDEX_NONE));

    FLDLockerState State;
    FString Error;
    TArray<LDFieldPacing::FPoint> Points;
    for (int32 Index = 0; Index < 6; ++Index) { Points.Add({FName(*FString::Printf(TEXT("locker_%d"), Index)), FVector(900. * Index, 0, 0)}); }
    if (!TestTrue(TEXT("The lockers begin"), State.Begin(P, Points, 5, Error))) { AddError(Error); return false; }
    const FLDLockerState::FLocker Stocked = State.Lockers[0];
    bGood &= TestTrue(TEXT("A stocked locker overlaps its own stay only"), State.StockedOverlaps(Stocked.Point.Id, Stocked.AppearT, Stocked.AppearT + 1)
        && !State.StockedOverlaps(Stocked.Point.Id, Stocked.LeaveT, Stocked.LeaveT + 1000));
    const LDFieldPacing::FPoint Cold = {TEXT("locker_cold"), FVector(-5000, 0, 0)};
    State.AddCold(Cold, 300000, 340000);
    TArray<FLDLockerView> Out;
    State.View(320000, Out);
    const FLDLockerView* Shown = Out.FindByPredicate([](const FLDLockerView& View) { return View.AnchorId == FName(TEXT("locker_cold")); });
    bGood &= TestTrue(TEXT("The cold locker is out in its window, marked cold"), Shown && Shown->bCold);
    State.View(340000, Out);
    bGood &= TestFalse(TEXT("It leaves at its end"), Out.ContainsByPredicate([](const FLDLockerView& View) { return View.bCold; }));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldActsEscortDockTest, "Lockdown.Rules.DemoRest.Acts.EscortDock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldActsEscortDockTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldActsTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    const double Min = Cm(P.Objective.EscortDockMinCm), Max = Cm(P.Objective.EscortDockMaxCm), Sep = Cm(P.Objective.EscortRouteSeparationCm);
    bool bGood = TestTrue(TEXT("Approved: a 55 s box, a dock 40-55 m walk away, routes 4 m apart, 680 XP, 2 orbs when it breaks"),
        P.Objective.EscortMs == 55000 && Min == 4000. && Max == 5500. && Sep == 400. && P.Objective.EscortPoints == 4 && P.Objective.EscortRewardXP == 680
        && P.Objective.EscortOrbs == 3 && P.Objective.EscortExpireOrbs == 2);
    const double PushMin = Cm(P.Objective.EscortDockPushMinCm), PushMax = Cm(P.Objective.EscortDockPushMaxCm);
    const double PushStep = Cm(P.Objective.EscortDockPushStepCm), Core = Cm(P.Objective.EscortDockCoreClearCm), Radius = Cm(P.TurfDeliveryRadiusCm);
    bGood &= TestTrue(TEXT("Approved push: 80-200 cm in 40 cm steps to a clear 140 cm core"), PushMin == 80. && PushMax == 200. && PushStep == 40.
        && Core == 140. && Radius == 250.);
    // Review1-B 卸货口外推: a locker against a wall (a building north of y = 10, the street south of it) moves its dock into the
    // street to the first clear core; the locker point stays inside the 250 cm dock circle.
    const auto Street = [](double WallY)
    {
        return [WallY](const FVector2D& At, double ClearCm, FVector& Foot) { Foot = FVector(At, 500.); return At.Y + ClearCm <= WallY; };
    };
    FVector Centre;
    double Push = -1.;
    const FVector Locker(1000, -20, 500);
    bGood &= TestTrue(FString::Printf(TEXT("A wall 30 cm behind the locker: pushed into the street (%.0f cm to %s)"), Push, *Centre.ToString()),
        LDFieldEscort::PushDockCentre(Locker, Radius, Core, PushMin, PushMax, PushStep, Street(10.), Centre, Push)
        && Push == 120. && FMath::IsNearlyEqual(Centre.X, 1000., 1.) && FMath::IsNearlyEqual(Centre.Y, -140., 1.)
        && FVector::Dist2D(Centre, Locker) <= Radius);
    bGood &= TestTrue(TEXT("A locker clear of the wall keeps its own centre"),
        LDFieldEscort::PushDockCentre(FVector(1000, -400, 500), Radius, Core, PushMin, PushMax, PushStep, Street(10.), Centre, Push)
        && Push == 0. && FMath::IsNearlyEqual(Centre.Y, -400., 1.));
    const auto Alley = [](const FVector2D& At, double ClearCm, FVector& Foot) { Foot = FVector(At, 0.); return FMath::Abs(At.Y) + ClearCm <= 100.; };
    bGood &= TestFalse(TEXT("An alley narrower than the core has no dock centre"),
        LDFieldEscort::PushDockCentre(FVector(0, 0, 0), Radius, Core, PushMin, PushMax, PushStep, Alley, Centre, Push));
    using LDFieldEscort::FDock;
    const auto Dock = [](const TCHAR* Id, double Path, bool bClear, bool bTwo) { FDock Out; Out.Id = Id; Out.PathCm = Path; Out.bClear = bClear; Out.bTwoRoutes = bTwo; return Out; };
    bGood &= TestTrue(TEXT("A dock needs its walk in the band, clear ground and two routes"), LDFieldEscort::Qualifies(Dock(TEXT("a"), 4000., true, true), Min, Max)
        && LDFieldEscort::Qualifies(Dock(TEXT("a"), 5500., true, true), Min, Max) && !LDFieldEscort::Qualifies(Dock(TEXT("a"), 3999., true, true), Min, Max)
        && !LDFieldEscort::Qualifies(Dock(TEXT("a"), 5501., true, true), Min, Max) && !LDFieldEscort::Qualifies(Dock(TEXT("a"), 4500., false, true), Min, Max)
        && !LDFieldEscort::Qualifies(Dock(TEXT("a"), 4500., true, false), Min, Max));
    const TArray<FDock> Docks = {Dock(TEXT("locker_near"), 2000., true, true), Dock(TEXT("locker_b"), 4800., true, true),
        Dock(TEXT("locker_wall"), 5000., false, true), Dock(TEXT("locker_a"), 5200., true, true), Dock(TEXT("locker_none"), -1., true, true)};
    bool bFallback = true;
    TSet<int32> Drawn;
    for (uint64 Seed = 1; Seed <= 32; ++Seed)
    {
        const int32 Index = LDFieldEscort::PickDock(Docks, Min, Max, Seed, bFallback);
        bGood &= TestTrue(TEXT("Only a qualified dock is drawn"), (Index == 1 || Index == 3) && !bFallback);
        Drawn.Add(Index);
    }
    bGood &= TestEqual(TEXT("Every qualified dock can be drawn"), Drawn.Num(), 2);
    const TArray<FDock> Reversed = {Docks[4], Docks[3], Docks[2], Docks[1], Docks[0]};
    bGood &= TestTrue(TEXT("The candidates' order never changes the draw"),
        Docks[LDFieldEscort::PickDock(Docks, Min, Max, 9, bFallback)].Id == Reversed[LDFieldEscort::PickDock(Reversed, Min, Max, 9, bFallback)].Id);
    const TArray<FDock> NoneQualify = {Dock(TEXT("locker_near"), 2000., true, true), Dock(TEXT("locker_far"), 6000., true, true),
        Dock(TEXT("locker_wall"), 4500., false, false)};
    bGood &= TestTrue(TEXT("Without a qualified dock: the reachable one nearest the band, flagged a fallback"),
        LDFieldEscort::PickDock(NoneQualify, Min, Max, 3, bFallback) == 2 && bFallback);
    bGood &= TestTrue(TEXT("No walk anywhere: no dock"),
        LDFieldEscort::PickDock({Dock(TEXT("locker_x"), -1., true, true)}, Min, Max, 3, bFallback) == INDEX_NONE && !bFallback);

    // Two routes from (0,0) to (5000,0): one straight, one round the block 15 m north; one hugging the first is not apart.
    const TArray<FVector> Straight = {FVector(0, 0, 0), FVector(5000, 0, 0)};
    const TArray<FVector> Detour = {FVector(0, 0, 0), FVector(0, 1500, 0), FVector(5000, 1500, 0), FVector(5000, 0, 0)};
    const TArray<FVector> Hugging = {FVector(0, 0, 0), FVector(2500, 300, 0), FVector(5000, 0, 0)};
    const double Exempt = LDFieldEscort::EndExemptCm(Sep, Cm(P.TurfDeliveryRadiusCm));
    bGood &= TestTrue(TEXT("A detour that leaves the first street beyond the ends is a second route"),
        LDFieldEscort::RoutesSeparated(Straight, Detour, Sep, Exempt));
    bGood &= TestFalse(TEXT("A route within 4 m of the first is the same street"), LDFieldEscort::RoutesSeparated(Straight, Hugging, Sep, Exempt));
    bGood &= TestFalse(TEXT("The same route is no second route"), LDFieldEscort::RoutesSeparated(Straight, Straight, Sep, Exempt));
    TArray<FVector> Aims;
    LDFieldEscort::DetourAims(Straight, Sep, Aims);
    bGood &= TestTrue(TEXT("Six detour aims, nearest first, either side of the midpoint"), Aims.Num() == 6
        && FMath::IsNearlyEqual(FVector::Dist2D(Aims[0], FVector(2500, 0, 0)), 2. * Sep, 1.)
        && FMath::IsNearlyEqual(FVector::Dist2D(Aims[5], FVector(2500, 0, 0)), 5. * Sep, 1.) && Aims[0].Y * Aims[1].Y < 0.);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldActsDockEvictsStockTest, "Lockdown.Rules.DemoRest.Acts.DockEvictsStock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldActsDockEvictsStockTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldActsTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    FLDLockerState State;
    FString Error;
    TArray<LDFieldPacing::FPoint> Points;
    for (int32 Index = 0; Index < 6; ++Index) { Points.Add({FName(*FString::Printf(TEXT("locker_%d"), Index)), FVector(900. * Index, 0, 0)}); }
    if (!TestTrue(TEXT("The lockers begin"), State.Begin(P, Points, 5, Error) && State.Lockers.Num() >= 2)) { AddError(Error); return false; }
    const FLDLockerState::FLocker Stocked = State.Lockers[0];
    const FName DockId = Stocked.Point.Id;
    // The F3 window (announce to close) meets the stock: from just before it comes out to the middle of its stay.
    const int64 FromT = Stocked.AppearT - 1000, ToT = Stocked.AppearT + (Stocked.LeaveT - Stocked.AppearT) / 2;
    bool bGood = TestTrue(TEXT("The dock point is stocked during the F3 window"), State.StockedOverlaps(DockId, FromT, ToT));

    // 方案 A (the telemetry case): the only in-band locker is stocked during F3. The dock screening keeps it, so it is drawn
    // instead of the out-of-band fallback.
    const auto DockOf = [](FName Id, double Path) { LDFieldEscort::FDock Out; Out.Id = Id; Out.PathCm = Path; Out.bClear = true; Out.bTwoRoutes = true; return Out; };
    const double Min = Cm(P.Objective.EscortDockMinCm), Max = Cm(P.Objective.EscortDockMaxCm);
    const TArray<LDFieldEscort::FDock> Docks = {DockOf(TEXT("locker_near"), Min - 400.), DockOf(DockId, (Min + Max) / 2.),
        DockOf(TEXT("locker_far"), Max + 2700.)};
    bool bFallback = true;
    bGood &= TestTrue(TEXT("The stocked in-band locker is the dock, no fallback"),
        LDFieldEscort::PickDock(Docks, Min, Max, 7, bFallback) == 1 && !bFallback);

    // The dock evicts that stock; the other stocks, an opened one and the cold locker stay.
    const LDFieldPacing::FPoint ColdAtDock = {DockId, Stocked.Point.PositionCm};
    State.AddCold(ColdAtDock, ToT + 1000, ToT + 41000);
    State.Lockers[1].bOpened = true;
    const FName OpenedId = State.Lockers[1].Point.Id;
    const int32 Before = State.Lockers.Num();
    TArray<FLDLockerState::FLocker> Evicted;
    bGood &= TestEqual(TEXT("The dock evicts its one stock"), State.EvictStockedFor(DockId, FromT, ToT, Evicted), 1);
    bGood &= TestTrue(TEXT("The evicted stock is the dock's"), Evicted.Num() == 1 && Evicted[0].Point.Id == DockId
        && Evicted[0].AppearT == Stocked.AppearT && Evicted[0].LeaveT == Stocked.LeaveT);
    bGood &= TestEqual(TEXT("Only that stock left the state"), State.Lockers.Num(), Before - 1);
    bGood &= TestFalse(TEXT("No stock stands at the dock in the F3 window"), State.StockedOverlaps(DockId, FromT, ToT));
    bGood &= TestTrue(TEXT("The cold locker at the same point stays"),
        State.Lockers.ContainsByPredicate([&DockId](const FLDLockerState::FLocker& Each) { return Each.bCold && Each.Point.Id == DockId; }));
    TArray<FLDLockerState::FLocker> Again;
    bGood &= TestEqual(TEXT("A second eviction finds nothing"), State.EvictStockedFor(DockId, FromT, ToT, Again), 0);
    bGood &= TestEqual(TEXT("An opened stock is never evicted"), State.EvictStockedFor(OpenedId, MIN_int64 / 2, MAX_int64 / 2, Again), 0);

    // Nothing restocks the dock during the window: a contender standing on it sees and opens no locker there.
    const TArray<LDFieldPacing::FPresence> Standing = {At(1, Stocked.Point.PositionCm)};
    TArray<TPair<int32, FGuid>> Opened;
    TArray<FLDLockerView> Shown;
    bool bChanged = false, bAtDock = false;
    for (int64 T = FromT; T < ToT; T += 500)
    {
        State.Step(T, Standing, Opened, bChanged);
        State.View(T, Shown);
        bAtDock |= Shown.ContainsByPredicate([&DockId](const FLDLockerView& View) { return View.AnchorId == DockId; })
            || Opened.ContainsByPredicate([&](const TPair<int32, FGuid>& Pair) { return State.Lockers[Pair.Key].Point.Id == DockId; });
    }
    bGood &= TestFalse(TEXT("No locker is out or opened at the dock in the F3 window"), bAtDock);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldActsEscortTest, "Lockdown.Rules.DemoRest.Acts.Escort",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldActsEscortTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldActsTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Approved: the final's 2.5 s read in a 250 cm gate"), P.TurfDeliverMs == 2500
        && Cm(P.TurfDeliveryRadiusCm) == 250.);
    FLDObjectiveState::FPlan Plan;
    Plan.FlagSlots = {0, 1};
    Plan.bEscort = true;
    Plan.DockId = TEXT("locker_dock");
    Plan.DockCm = FVector(4500, 0, 0);
    Plan.DockRadiusCm = Cm(P.TurfDeliveryRadiusCm);
    Plan.DeliverMs = P.TurfDeliverMs;
    Plan.OriginCm = FVector::ZeroVector;
    FLDObjectiveState Objective;
    FString Error;
    const TArray<LDFieldPacing::FPoint> Flags = {{TEXT("mini_flag_0"), FVector(-3000, 0, 0)}, {TEXT("mini_flag_1"), FVector(3000, 3000, 0)}};
    if (!TestTrue(TEXT("The plan with a dock begins"), Objective.Begin(P, Flags, FVector(0, 0, 0), 7, Error, &Plan))) { AddError(Error); return false; }
    const int64 Open = Objective.SegmentOpensT(2);
    Objective.Advance(Open);
    const FLDObjectiveView* Row = Objective.EscortView();
    bGood &= TestTrue(TEXT("F3 opens one escort row: the dock, its read, the box at the capture point, 55 s"),
        Objective.SegmentKind(2) == ELDObjectiveKind::Escort && Objective.Views.Num() == 1 && Row && Row->IsLive()
        && Row->Phase == ELDObjectivePhase::Open && Row->AnchorId == Plan.DockId && Row->CentreCm.Equals(Plan.DockCm)
        && Row->SprayNeedMs == 2500 && Row->BoxCm.Equals(FVector::ZeroVector) && Row->ClosesAtT == Open + 55000);
    Objective.Advance(Open + 55000);
    bGood &= TestTrue(TEXT("The escort row is settled by its box, not expired by the flag clock"), Objective.EscortView()->Phase == ELDObjectivePhase::Open);
    FLDObjectiveState::FPlan NoDeliver = Plan;
    NoDeliver.DeliverMs = 0;
    FLDObjectiveState Refused;
    bGood &= TestFalse(TEXT("An escort plan without a read is refused"), Refused.Begin(P, Flags, FVector::ZeroVector, 7, Error, &NoDeliver));

    // The second rush: the final's rules on one dock.
    FLDTurfRushParams Base;
    Base.WinScore = 1;
    Base.DeliverMs = P.TurfDeliverMs;
    Base.PickupRadiusCm = Cm(P.TurfPickupRadiusCm);
    const FLDTurfGate Gate{Plan.DockId, FVector2D(Plan.DockCm), Plan.DockRadiusCm};
    const FVector Dock = Plan.DockCm;
    const FVector Away = Dock + FVector(0, 600, 0);
    const auto NoFoot = [](const FGuid&) { return FVector::ZeroVector; };
    FLDEscortState Escort;
    TArray<FLDTurfEvent> Events;
    if (!TestTrue(TEXT("The box comes out at the capture point"), Escort.Open(Base, P.Objective.EscortMs, Gate, FVector::ZeroVector, 1000, Events, Error)
        && Escort.IsRunning() && Escort.Box() && !Escort.Box()->IsCarried() && Escort.Box()->ExpireAtMs == 56000)) { return false; }
    Escort.Step(1100, {Body(1, FVector(50, 0, 0), 0), Body(2, FVector(2000, 0, 0), 1)}, NoFoot, Events, Error);
    bGood &= TestTrue(TEXT("The nearest contender within reach picks it up"), Escort.IsCarrying(Body(1, FVector::ZeroVector, 0).Contender));
    Escort.Step(5000, {Body(1, Dock, 0)}, NoFoot, Events, Error);
    Escort.Step(6000, {Body(1, Dock, 0), Body(2, Dock + FVector(100, 0, 0), 1)}, NoFoot, Events, Error);
    const FLDTurfDelivery* Read = Escort.Rush.GetDeliveries().Find(Body(1, Dock, 0).Contender);
    bGood &= TestTrue(TEXT("D0: an eligible rival in the dock only holds the read, its 1 s kept"), Read && Read->bHeld && Read->KeptMs == 1000);
    FLDObjectiveView View = *Objective.EscortView();
    Escort.WriteView(View);
    bGood &= TestTrue(TEXT("The row shows the held read and its carrier"), View.bDeliverHeld && View.DeliverKeptMs == 1000
        && View.Carrier == Body(1, Dock, 0).Contender && View.Phase == ELDObjectivePhase::Open);
    Escort.Step(7000, {Body(1, Dock, 0), Body(2, Dock + FVector(100, 0, 0), 1, true)}, NoFoot, Events, Error);
    Read = Escort.Rush.GetDeliveries().Find(Body(1, Dock, 0).Contender);
    bGood &= TestTrue(TEXT("A protected rival does not hold it: the read runs on from its kept second"), Read && !Read->bHeld
        && Read->DueAtMs == 7000 + 1500);
    FLDEscortState Stunned = Escort;
    Stunned.Rush.Interrupt(Body(1, Dock, 0).Contender, 7500, Events);
    bGood &= TestFalse(TEXT("An effective stun clears the read"), Stunned.Rush.GetDeliveries().Contains(Body(1, Dock, 0).Contender));
    FLDEscortState Left = Escort;
    Left.Step(7600, {Body(1, Away, 0)}, NoFoot, Events, Error);
    bGood &= TestFalse(TEXT("Actually leaving the dock clears the read"), Left.Rush.GetDeliveries().Contains(Body(1, Dock, 0).Contender));
    FLDEscortState Dropped = Escort;
    Dropped.Step(7600, {Body(2, Away, 1)}, [&Dock](const FGuid&) { return Dock; }, Events, Error);
    bGood &= TestTrue(TEXT("A carrier who fell drops the box where he was"), Dropped.Box() && !Dropped.Box()->IsCarried()
        && Dropped.LastBoxCm.Equals(Dock) && Dropped.IsRunning());
    Escort.Step(8500, {Body(1, Dock, 0)}, NoFoot, Events, Error);
    bGood &= TestTrue(TEXT("The read completes: delivered, its deliverer the winner"), Escort.End == FLDEscortState::EEnd::Delivered
        && Escort.Winner == Body(1, Dock, 0).Contender && !Escort.IsRunning());
    Escort.WriteView(View);
    bGood &= TestTrue(TEXT("The row is won by the deliverer"), View.Phase == ELDObjectivePhase::Won && View.Winner == Escort.Winner
        && !View.Carrier.IsValid());

    FLDEscortState Late;
    Late.Open(Base, P.Objective.EscortMs, Gate, FVector::ZeroVector, 1000, Events, Error);
    Late.Step(1100, {Body(1, FVector::ZeroVector, 0)}, NoFoot, Events, Error);
    Late.Step(55999, {Body(1, Away, 0)}, NoFoot, Events, Error);
    bGood &= TestTrue(TEXT("At 54.9 s the box still runs"), Late.IsRunning());
    Late.Step(56000, {Body(1, Away + FVector(50, 0, 0), 0)}, NoFoot, Events, Error);
    FLDObjectiveView LateView = *Objective.EscortView();
    Late.WriteView(LateView);
    bGood &= TestTrue(TEXT("55 s without a delivery: the box is void, the row expired without a winner"),
        Late.End == FLDEscortState::EEnd::Expired && LateView.Phase == ELDObjectivePhase::Expired && !LateView.Winner.IsValid());
    bGood &= TestTrue(TEXT("It breaks where it is last: its carrier's feet (the 2 orbs burst there)"), Late.LastBoxCm.Equals(Away + FVector(50, 0, 0)));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldActsRestDummyTest, "Lockdown.Rules.DemoRest.Acts.RestDummy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldActsRestDummyTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldActsTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    const double Min = Cm(P.Explore.RestDummyMinCm), Max = Cm(P.Explore.RestDummyMaxCm), Ring = Cm(P.TurfDeliveryRadiusCm);
    bool bGood = TestTrue(TEXT("Approved: 3-12 m away, the 250 cm gate ring, back after 1.5 s"), Min == 300. && Max == 1200.
        && Ring == 250. && P.Explore.RestDummyResetMs == 1500);
    const FVector Foot(1000, 1000, 0), Aggro(0, 1000, 0);
    TArray<FVector> Aims;
    LDRestDummy::CandidateAims(Foot, Aggro, Min, Max, 300., 8, Aims);
    bool bInBand = !Aims.IsEmpty();
    for (const FVector& Aim : Aims) { bInBand &= FVector::Dist2D(Aim, Foot) >= Min - .5 && FVector::Dist2D(Aim, Foot) <= Max + .5; }
    bGood &= TestTrue(TEXT("Every spot lies 3-12 m from the rest life"), bInBand && Aims.Num() == 4 * 8);
    bGood &= TestTrue(TEXT("The first spot is the nearest, pointing away from the camp"), Aims[0].Equals(Foot + FVector(Min, 0, 0), .5));
    const LDRestDummy::FCircle Camp{Aggro, 600.};
    bGood &= TestTrue(TEXT("A spot whose ring touches a camp's aggro circle is refused"),
        !LDRestDummy::ClearOfAggro(Aggro + FVector(800, 0, 0), Ring, {Camp}) && LDRestDummy::ClearOfAggro(Aggro + FVector(900, 0, 0), Ring, {Camp}));
    double Distance = 0.;
    bGood &= TestTrue(TEXT("Out of the ring is pushed out; on its rim is short"),
        LDRestDummy::PushedOut(Foot, Foot + FVector(251, 0, 0), Ring, Distance) && FMath::IsNearlyEqual(Distance, 251.)
        && !LDRestDummy::PushedOut(Foot, Foot + FVector(0, 250, 0), Ring, Distance));

    FLDRestDummyState Dummy;
    Dummy.Reset(Foot, Ring);
    using EStep = FLDRestDummyState::EStep;
    bGood &= TestTrue(TEXT("Standing, nothing happens without a hit"), Dummy.Step(1000, Foot, false, Ring, 1500, 1000) == EStep::None
        && Dummy.View.Phase == ELDRestDummyPhase::Standing);
    bGood &= TestTrue(TEXT("A skill hit lights the ring"), Dummy.Step(1100, Foot, true, Ring, 1500, 1000) == EStep::Lit
        && Dummy.View.Phase == ELDRestDummyPhase::Ring);
    bGood &= TestTrue(TEXT("Still flying, it is not judged"), Dummy.Step(1200, Foot + FVector(150, 0, 0), false, Ring, 1500, 1000) == EStep::None);
    bGood &= TestTrue(TEXT("Stopped out of the ring: pushed out, the reset 1.5 s later"),
        Dummy.Step(1300, Foot + FVector(400, 0, 0), false, Ring, 1500, 1000) == EStep::None
        && Dummy.Step(1400, Foot + FVector(400, 0, 0), false, Ring, 1500, 1000) == EStep::Judged
        && Dummy.View.Phase == ELDRestDummyPhase::PushedOut && FMath::IsNearlyEqual(Dummy.View.DistanceCm, 400.f) && Dummy.View.ResetAtMs == 2900);
    bGood &= TestTrue(TEXT("It springs back at its reset"), Dummy.Step(2899, Foot + FVector(400, 0, 0), false, Ring, 1500, 1000) == EStep::None
        && Dummy.Step(2900, Foot + FVector(400, 0, 0), false, Ring, 1500, 1000) == EStep::ResetDue);
    const int32 Serial = Dummy.View.Serial;
    Dummy.Reset(Foot, Ring);
    bGood &= TestTrue(TEXT("Home again, standing, the judgement's serial kept"), Dummy.View.Phase == ELDRestDummyPhase::Standing
        && Dummy.View.HomeCm.Equals(Foot) && Dummy.View.Serial == Serial);
    Dummy.Step(3000, Foot, true, Ring, 1500, 1000);
    bGood &= TestTrue(TEXT("A push that stops inside the ring is short, its distance shown"),
        Dummy.Step(3100, Foot + FVector(120, 0, 0), false, Ring, 1500, 1000) == EStep::None
        && Dummy.Step(3200, Foot + FVector(120, 0, 0), false, Ring, 1500, 1000) == EStep::Judged
        && Dummy.View.Phase == ELDRestDummyPhase::Short && FMath::IsNearlyEqual(Dummy.View.DistanceCm, 120.f));
    FLDRestDummyState Unmoved;
    Unmoved.Reset(Foot, Ring);
    Unmoved.Step(5000, Foot, true, Ring, 1500, 1000);
    bGood &= TestTrue(TEXT("A hit that never moved it is judged short at the next still sample"),
        Unmoved.Step(5000 + 1000, Foot, false, Ring, 1500, 1000) == EStep::Judged && Unmoved.View.Phase == ELDRestDummyPhase::Short);
    FLDRestDummyState Combo;
    Combo.Reset(Foot, Ring);
    Combo.Step(8000, Foot, true, Ring, 1500, 1000);
    bGood &= TestTrue(TEXT("A push-less first tick waits out the lift-off grace instead of a 0 cm verdict"),
        Combo.Step(8004, Foot, false, Ring, 1500, 1000) == EStep::None
        && Combo.Step(8000 + LDRestDummy::LiftGraceMs - 1, Foot, false, Ring, 1500, 1000) == EStep::None);
    bGood &= TestTrue(TEXT("The combo's later knock-back is tracked until the dummy stops"),
        Combo.Step(8400, Foot + FVector(200, 0, 0), false, Ring, 1500, 1000) == EStep::None
        && Combo.Step(8450, Foot + FVector(400, 0, 0), false, Ring, 1500, 1000) == EStep::None
        && Combo.Step(8500, Foot + FVector(400, 0, 0), false, Ring, 1500, 1000) == EStep::Judged
        && Combo.View.Phase == ELDRestDummyPhase::PushedOut);
    FLDRestDummyState Dud;
    Dud.Reset(Foot, Ring);
    Dud.Step(9000, Foot, true, Ring, 1500, 1000);
    bGood &= TestTrue(TEXT("Still unmoved once the grace ends, it is judged short"),
        Dud.Step(9000 + LDRestDummy::LiftGraceMs, Foot, false, Ring, 1500, 1000) == EStep::Judged);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldActsHotspotCardsTest, "Lockdown.Rules.DemoOpponentPolicy.HotspotCards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldActsHotspotCardsTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldActsTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const auto Card = [&Content](const TCHAR* Id) { return Content.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; }); };
    const FLDDemoCardDefinition* Heavy = Card(TEXT("build_heavy"));
    const FLDDemoCardDefinition* Wall = Card(TEXT("build_wall"));
    const FLDDemoCardDefinition* Mend = Card(TEXT("build_mend"));
    const FLDDemoCardDefinition* Guard = Card(TEXT("build_guard"));
    if (!TestTrue(TEXT("The table's cards are catalog cards"), Heavy && Wall && Mend && Guard)) { return false; }
    bool bGood = TestTrue(TEXT("Approved: two hotspot rows, each worth 3"), Content.Parameters.AI.HotspotCards.Num() == 2
        && !Content.Parameters.AI.HotspotCards.ContainsByPredicate([](const FLDDemoHotspotCards& Row) { return Row.Score != 3; }));
    using LDOpponentPolicy::HotspotCardBonus;
    bGood &= TestTrue(TEXT("弹球机: 重击 and 筑墙 weigh more"), HotspotCardBonus(Content, ELDDailyModifier::Pinball, *Heavy) == 3.
        && HotspotCardBonus(Content, ELDDailyModifier::Pinball, *Wall) == 3.);
    bGood &= TestTrue(TEXT("技能不要钱: 回春 and 护盾 weigh more"), HotspotCardBonus(Content, ELDDailyModifier::FreeSkills, *Mend) == 3.
        && HotspotCardBonus(Content, ELDDailyModifier::FreeSkills, *Guard) == 3.);
    bGood &= TestTrue(TEXT("No hotspot, or a hotspot without a row, weighs nothing"), HotspotCardBonus(Content, ELDDailyModifier::None, *Heavy) == 0.
        && HotspotCardBonus(Content, ELDDailyModifier::Ice, *Heavy) == 0.);

    // SelectCard: some offer of a card without the bonus and 重击 flips to 重击 on a pinball day.
    FLDOpponentSelf Self;
    Self.ContenderId = FGuid(0x2B, 1, 0, 0);
    FLDOpponentCardOffer Offer;
    Offer.OfferId = FGuid(0x2B, 2, 0, 0);
    Offer.OfferRevision = 1;
    bool bFlips = false;
    FString Error;
    for (const FLDDemoCardDefinition& Other : Content.Cards)
    {
        if (bFlips || HotspotCardBonus(Content, ELDDailyModifier::Pinball, Other) > 0.) { continue; }
        Offer.Options = {Other.Id, Heavy->Id};
        Self.CardOffer = Offer;
        FString Plain, Pinball;
        if (LDOpponentPolicy::SelectCard(Self, *Catalog, NAME_None, Plain, Error, ELDDailyModifier::None)
            && LDOpponentPolicy::SelectCard(Self, *Catalog, NAME_None, Pinball, Error, ELDDailyModifier::Pinball))
        {
            bFlips = Plain == Other.Id && Pinball == Heavy->Id;
        }
    }
    bGood &= TestTrue(TEXT("The hotspot weight turns an offer the AI would pass on to 重击"), bFlips);
    return bGood;
}

#endif
