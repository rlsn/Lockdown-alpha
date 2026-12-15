#include "Framework/LDTurfRush.h"
#include "Combat/LDMilestones.h"
#include "Development/LDDemoContentCatalog.h"
#include "Region/LDMapGeometry.h"
#include "World/LDFieldEscort.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
// Phase 2F 终局双路猫鼠 (APP_SPEC §2.2): the sonar pulse, the stall overheat, 画地为牢 on the gate, the two routes and the
// 加速带 pads, as pure rules over the approved CHASE.* / MILESTONE.* numbers.
namespace LDChaseRulesTests
{
const FLDDemoContentParameters* Approved(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& Catalog)
{
    return LDTestApprovedFixture::Read(Test, Catalog) && Catalog.IsValid() ? &Catalog->Get().Parameters : nullptr;
}

FLDTurfBodySample Sample(const FGuid& Id, const FVector& Foot, int32 Seat, bool bZoneHeld = false)
{
    FLDTurfBodySample Row;
    Row.Contender = Id;
    Row.Life = 1;
    Row.FootCm = Foot;
    Row.bAlive = true;
    Row.Seat = Seat;
    Row.bZoneHeld = bZoneHeld;
    return Row;
}
}

// 3.5 s pulses from the pickup at D 0 s (the live foot of the pulse) or 6 s (跑没影: where he stood 6 s before it); between
// pulses the marker stays put; reading at a gate turns it live at once.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseSonarPulseTest, "Lockdown.Rules.TurfRush.SonarPulse",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseSonarPulseTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    const FLDDemoContentParameters* P = LDChaseRulesTests::Approved(*this, Catalog);
    if (!P) { return false; }
    bool bGood = TestTrue(TEXT("The approved pulse: P 3.5 s, D 0 s, 跑没影 D 6 s"), P->Chase.SonarPulseMs == 3500
        && P->Chase.SonarDelayMs == 0 && P->Milestone.GhostDelayMs == 6000);
    const FLDCarrierLocator Sonar = FLDCarrierLocator::Sonar(P->Chase.SonarPulseMs, P->Chase.SonarDelayMs, P->Milestone.GhostDelayMs);
    bGood &= TestEqual(TEXT("The trail reaches back to the longest delay"), Sonar.TrailMs(), int64(6000));
    const FGuid A = FGuid::NewGuid();
    // The carrier runs 1 cm per ms along X from his pickup at t = 0.
    const auto FootAt = [](int64 AtMs) { return FVector(double(AtMs), 0., 0.); };
    for (const bool bGhost : {false, true})
    {
        const FString Who = bGhost ? TEXT("跑没影: ") : TEXT("Ordinary: ");
        FLDCarrierPing Ping;
        LDTurfRush::FCarrierTrail Trail;
        bool bPulsed = false;
        TArray<int64> Pulses;
        bool bStill = true;
        for (int64 AtMs = 0; AtMs <= 14000; AtMs += 50)
        {
            LDTurfRush::RecordTrail(Trail, AtMs, FootAt(AtMs), Sonar.TrailMs());
            const FVector Before = Ping.MarkerCm;
            Ping.Advance(Sonar, A, AtMs, false, &Trail, FootAt(AtMs), bGhost, bPulsed);
            if (bPulsed) { Pulses.Add(AtMs); }
            else if (!Ping.MarkerCm.Equals(Before)) { bStill = false; }
        }
        bGood &= TestTrue(Who + TEXT("the pickup pulses at once, then every 3.5 s"),
            Pulses == TArray<int64>{0, 3500, 7000, 10500, 14000});
        bGood &= TestTrue(Who + TEXT("between pulses the public marker never moves"), bStill);
        // At 14 s: the live foot (D 0), or where he stood at 8 s (D 6 s).
        bGood &= TestTrue(Who + TEXT("the last pulse shows the delayed place"), Ping.MarkerCm.Equals(FootAt(bGhost ? 8000 : 14000)));
        bGood &= TestEqual(Who + TEXT("the next pulse is due 3.5 s later"), Ping.NextPulseAtMs, int64(17500));
        // Within 6 s of the pickup 跑没影 still shows the pickup place.
        FLDCarrierPing Early;
        LDTurfRush::FCarrierTrail EarlyTrail;
        for (int64 AtMs = 0; AtMs <= 3500; AtMs += 50) { LDTurfRush::RecordTrail(EarlyTrail, AtMs, FootAt(AtMs), Sonar.TrailMs()); Early.Advance(Sonar, A, AtMs, false, &EarlyTrail, FootAt(AtMs), bGhost, bPulsed); }
        bGood &= TestTrue(Who + TEXT("a carry younger than the delay shows its pickup"), Early.MarkerCm.Equals(FootAt(bGhost ? 0 : 3500)));
        // Reading at a gate: live at once (whatever the tier), refreshed at the real-time cadence, no pulse needed.
        bGood &= TestTrue(Who + TEXT("turning live publishes the live foot now"), Ping.Advance(Sonar, A, 14010, true, &Trail, FootAt(14010), bGhost, bPulsed)
            && !bPulsed && Ping.bLive && Ping.MarkerCm.Equals(FootAt(14010)));
        Ping.Advance(Sonar, A, 14400, true, &Trail, FootAt(14400), bGhost, bPulsed);
        bGood &= TestTrue(Who + TEXT("live, it follows at the 0.5 s real-time cadence"), Ping.MarkerCm.Equals(FootAt(14010)));
        Ping.Advance(Sonar, A, 14510, true, &Trail, FootAt(14510), bGhost, bPulsed);
        bGood &= TestTrue(Who + TEXT("and moves on its next beat"), Ping.MarkerCm.Equals(FootAt(14510)));
    }
    // A new carrier pulses at once; nobody carrying stops the pulses.
    FLDCarrierPing Ping;
    bool bPulsed = false;
    Ping.Advance(Sonar, A, 1000, false, nullptr, FootAt(1000), false, bPulsed);
    const FGuid B = FGuid::NewGuid();
    Ping.Advance(Sonar, B, 1200, false, nullptr, FootAt(5000), false, bPulsed);
    bGood &= TestTrue(TEXT("A pickup by another carrier pulses at his foot"), bPulsed && Ping.MarkerCm.Equals(FootAt(5000)) && Ping.NextPulseAtMs == 4700);
    Ping.Advance(Sonar, FGuid(), 1300, false, nullptr, FVector::ZeroVector, false, bPulsed);
    bGood &= TestTrue(TEXT("A dropped emblem has no pulse"), !bPulsed && Ping.PulseAtMs == 0 && Ping.NextPulseAtMs == 0);
    return bGood;
}

// 8 秒不推进过热: farther than 12 m of walk and not under hard control, 8 s without getting 5 m closer than the best walk
// overheats; 5 m of progress (or the door) cools; hard control pauses the clock; an overheated carrier's emblem burns twice
// as fast and 掏兜 knocks it at one stack.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseOverheatTest, "Lockdown.Rules.TurfRush.Overheat",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseOverheatTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    const FLDDemoContentParameters* P = LDChaseRulesTests::Approved(*this, Catalog);
    if (!P) { return false; }
    const auto Cm = [](const FLDDemoRational& V) { return V.Denominator > 0 ? double(V.Numerator) / double(V.Denominator) : -1.; };
    FLDCarrierHeatParams Params;
    Params.StallMs = P->Chase.OverheatStallMs;
    Params.ProgressCm = Cm(P->Chase.OverheatProgressCm);
    Params.GateDistanceCm = Cm(P->Chase.OverheatGateDistanceCm);
    bool bGood = TestTrue(TEXT("The approved overheat: 8 s, 5 m, 12 m, 2x life, one stack"), Params.StallMs == 8000 && Params.ProgressCm == 500.
        && Params.GateDistanceCm == 1200. && P->Chase.OverheatLifeBurnBp == 20000 && P->Milestone.PickpocketOverheatStacks == 1);
    const FGuid A = FGuid::NewGuid();
    FLDCarrierHeat Heat;
    Heat.Track(A, 1, 0);
    using EChange = FLDCarrierHeat::EChange;
    // He stands 30 m away: at 8 s he overheats, not a moment before.
    EChange Change = EChange::None;
    for (int64 AtMs = 0; AtMs < 8000; AtMs += 100) { Change = Heat.Step(Params, AtMs, 3000., false); }
    bGood &= TestTrue(TEXT("7.9 s of standing still is not yet overheated"), Change == EChange::None && !Heat.bOverheated);
    bGood &= TestTrue(TEXT("8 s without progress overheats"), Heat.Step(Params, 8000, 3000., false) == EChange::Overheated && Heat.bOverheated);
    // 4.9 m closer is not progress; 5 m closer than the best cools him.
    bGood &= TestTrue(TEXT("4.9 m closer keeps the overheat"), Heat.Step(Params, 8100, 2510., false) == EChange::None && Heat.bOverheated);
    bGood &= TestTrue(TEXT("5 m closer than the best cools"), Heat.Step(Params, 8200, 2500., false) == EChange::Cooled && !Heat.bOverheated
        && Heat.BestCm == 2500. && Heat.StallMs == 0);
    // Running away and coming back does not count as progress until he beats his best by 5 m again.
    Heat.Step(Params, 9000, 4000., false);
    bGood &= TestTrue(TEXT("Back to the best is not progress"), Heat.Step(Params, 12000, 2600., false) == EChange::None && Heat.StallMs == 3800);
    // Hard control pauses the clock without resetting it.
    for (int64 AtMs = 12100; AtMs <= 20000; AtMs += 100) { Heat.Step(Params, AtMs, 2600., true); }
    bGood &= TestTrue(TEXT("Hard control pauses the stall clock"), !Heat.bOverheated && Heat.StallMs == 3800);
    // A walk that could not be measured this boundary still counts time; 4.2 s more overheats him.
    for (int64 AtMs = 20100; AtMs <= 24200; AtMs += 100) { Change = Heat.Step(Params, AtMs, -1., false); }
    bGood &= TestTrue(TEXT("The clock picks up where hard control left it"), Change == EChange::Overheated);
    // Within 12 m of the gate he never overheats, and reaching it cools him.
    bGood &= TestTrue(TEXT("Reaching 12 m of the gate cools"), Heat.Step(Params, 24300, 1200., false) == EChange::Cooled);
    for (int64 AtMs = 24400; AtMs <= 40000; AtMs += 100) { Change = Heat.Step(Params, AtMs, 1100., false); }
    bGood &= TestTrue(TEXT("At the door no stall counts"), !Heat.bOverheated && Heat.StallMs == 0);
    // A new carry starts the watch over.
    Heat.Track(FGuid::NewGuid(), 1, 40000);
    bGood &= TestTrue(TEXT("A new carrier starts a fresh watch"), Heat.BestCm < 0. && Heat.StallMs == 0 && !Heat.bOverheated);
    // 2x life: the authority burns as much again as the time that passed while overheated.
    FLDTurfRush Rush;
    FString Error;
    TArray<FLDTurfEvent> Events;
    bGood &= TestTrue(TEXT("Rush begins"), Rush.Begin({2, 2500, 75000, 150}, {{TEXT("gate"), FVector2D::ZeroVector, 250}}, Error));
    Rush.Mint(A, FVector(5000, 0, 0), 0, Events);
    const int64 Burn = P->Chase.OverheatLifeBurnBp;
    for (int64 AtMs = 100; AtMs <= 10000; AtMs += 100) { Rush.BurnLife(A, 100 * (Burn - 10000) / 10000, AtMs); }
    bGood &= TestEqual(TEXT("10 s overheated costs 20 s of the emblem's life"), Rush.GetEmblems()[0].ExpireAtMs, int64(75000 - 10000));
    bGood &= TestTrue(TEXT("A cool carrier needs two 掏兜 stacks, an overheated one one"),
        LDMilestones::PickpocketStacksToKnock(P->Milestone, false) == 2 && LDMilestones::PickpocketStacksToKnock(P->Milestone, true) == 1);
    return bGood;
}

// 画地为牢 终局联动: a rival's zone over the gate holds the carrier's read like a rival in the gate (D0: progress kept, never a
// break); one zone holds one carrier at most 2.5 s; a holder starts a hold at most once per 6 s in a wave; a new wave forgets.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseZoneHoldTest, "Lockdown.Rules.TurfRush.ZoneChannelHold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseZoneHoldTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    const FLDDemoContentParameters* P = LDChaseRulesTests::Approved(*this, Catalog);
    if (!P) { return false; }
    const int64 HoldMs = P->Milestone.ZoneChannelHoldMs, CooldownMs = P->Milestone.ZoneChannelCooldownMs;
    bool bGood = TestTrue(TEXT("The approved hold: 2.5 s, cooldown 6 s"), HoldMs == 2500 && CooldownMs == 6000);
    const FGuid Carrier = FGuid::NewGuid(), Holder = FGuid::NewGuid();
    const FGuid ZoneA = FGuid::NewGuid(), ZoneB = FGuid::NewGuid();
    FLDTurfRush Rush;
    FString Error;
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    bGood &= TestTrue(TEXT("Rush begins"), Rush.Begin({2, P->TurfDeliverMs, 75000, 150}, {{TEXT("gate"), FVector2D::ZeroVector, 250}}, Error));
    Rush.Mint(Carrier, FVector::ZeroVector, 0, Events);
    FLDZoneChannelHolds Holds;
    TArray<FLDZoneChannelHolds::FEdge> Edges;
    const auto Step = [&](int64 AtMs, TArray<FLDZoneChannelHolds::FClaim> Claims)
    {
        const bool bHeld = Holds.Step(1, Carrier, Claims, AtMs, HoldMs, CooldownMs, Edges);
        Rush.Step(AtMs, {LDChaseRulesTests::Sample(Carrier, FVector::ZeroVector, 0, bHeld)}, Events, Reached, Error);
        return bHeld;
    };
    Step(1000, {});
    // 0.5 s into the read the zone lands over the gate.
    bGood &= TestTrue(TEXT("A zone over the gate holds the read"), Step(1500, {{Holder, ZoneA}}));
    const FLDTurfDelivery* Read = Rush.GetDeliveries().Find(Carrier);
    bGood &= TestTrue(TEXT("Held like a rival in the gate: progress kept, flagged as the zone's"), Read && Read->bHeld && Read->bZoneHeld
        && Read->KeptMs == 500 && Events.Last().Kind == ELDTurfEventKind::DeliveryHeld);
    Step(3999, {{Holder, ZoneA}});
    bGood &= TestTrue(TEXT("Still held at 2.499 s"), Rush.GetDeliveries().FindRef(Carrier).bHeld);
    bGood &= TestFalse(TEXT("At 2.5 s the zone lets go"), Step(4000, {{Holder, ZoneA}}));
    Read = Rush.GetDeliveries().Find(Carrier);
    bGood &= TestTrue(TEXT("The read resumes from its kept 0.5 s (D0: never a break)"), Read && !Read->bHeld && Read->DueAtMs == 4000 + P->TurfDeliverMs - 500
        && !Events.ContainsByPredicate([](const FLDTurfEvent& Event) { return Event.Kind == ELDTurfEventKind::DeliveryBroken; }));
    bGood &= TestFalse(TEXT("The same zone never holds him again this wave"), Step(4100, {{Holder, ZoneA}}));
    bGood &= TestFalse(TEXT("Another zone of the same holder waits out the 6 s cooldown"), Step(7400, {{Holder, ZoneB}}));
    bGood &= TestTrue(TEXT("From 6 s after the first hold it may hold again"), Step(7500, {{Holder, ZoneB}}));
    // A zone that leaves early keeps the rest of its time for later.
    bGood &= TestFalse(TEXT("The zone leaving ends the hold"), Step(8000, {}));
    const int64* Used = Holds.UsedMs.Find({ZoneB, Carrier});
    bGood &= TestTrue(TEXT("A zone's time on him adds up"), Used && *Used == 500);
    // A new wave forgets the cooldowns and the zones' time.
    bGood &= TestTrue(TEXT("A new wave starts clean"), Holds.Step(2, Carrier, {{Holder, ZoneA}}, 8100, HoldMs, CooldownMs, Edges));
    // The holder himself carrying is never held by his own zone.
    FLDZoneChannelHolds Own;
    bGood &= TestFalse(TEXT("A carrier's own zone does not hold him"), Own.Step(1, Holder, {{Holder, ZoneA}}, 0, HoldMs, CooldownMs, Edges));
    return bGood;
}

// 运行时双路线提取: the main route is the complete walk; the side route is a walk through a detour waypoint kept at least
// CHASE.RouteSeparationCm (400 cm) from it between the ends; a street that forces every walk through one choke has none.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseRoutesTest, "Lockdown.Rules.TurfRush.ChaseRoutes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseRoutesTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    const FLDDemoContentParameters* P = LDChaseRulesTests::Approved(*this, Catalog);
    if (!P) { return false; }
    const FLDDemoRational& Sep = P->Chase.RouteSeparationCm;
    const double SeparationCm = Sep.Denominator > 0 ? double(Sep.Numerator) / double(Sep.Denominator) : 0.;
    bool bGood = TestEqual(TEXT("The approved separation is 400 cm"), SeparationCm, 400.);
    const FVector From(0, 0, 0), To(2400, 0, 0);
    const double Exempt = LDFieldEscort::EndExemptCm(SeparationCm, 250.);
    // An open square: every walk is straight.
    const auto Open = [](const FVector& A, const FVector& B, TArray<FVector>& Out) { Out = {A, B}; return true; };
    const auto Ground = [](const FVector& Aim, FVector& Out) { Out = Aim; return true; };
    LDFieldEscort::FRoutePair Routes;
    bGood &= TestTrue(TEXT("The main route is the walk"), LDFieldEscort::ExtractRoutes(Open, Ground, From, To, SeparationCm, Exempt, Routes)
        && Routes.HasMain() && FMath::IsNearlyEqual(Routes.MainCm, 2400.));
    bGood &= TestTrue(TEXT("An open square has a side route 400 cm apart"), Routes.HasSide()
        && LDFieldEscort::RoutesSeparated(Routes.Main, Routes.Side, SeparationCm, Exempt) && Routes.SideCm > Routes.MainCm);
    // Its widest point stands at least 400 cm off the main route.
    double Widest = 0.;
    for (const FVector& Point : Routes.Side) { Widest = FMath::Max(Widest, FMath::Abs(Point.Y)); }
    bGood &= TestTrue(TEXT("The side route bends at least 400 cm away"), Widest >= SeparationCm);
    // One bridge: every walk crosses (1200, 0).
    const FVector Choke(1200, 0, 0);
    const auto Bridge = [&Choke](const FVector& A, const FVector& B, TArray<FVector>& Out)
    {
        Out = {A};
        if ((A.X < Choke.X) != (B.X < Choke.X)) { Out.Add(Choke); }
        Out.Add(B);
        return true;
    };
    bGood &= TestTrue(TEXT("A single bridge has a main route but no side route"),
        LDFieldEscort::ExtractRoutes(Bridge, Ground, From, To, SeparationCm, Exempt, Routes) && Routes.HasMain() && !Routes.HasSide());
    const auto Nowhere = [](const FVector&, const FVector&, TArray<FVector>&) { return false; };
    bGood &= TestFalse(TEXT("No walk, no routes"), LDFieldEscort::ExtractRoutes(Nowhere, Ground, From, To, SeparationCm, Exempt, Routes));
    return bGood;
}

// 加速带 (final_boost_*): optional semantic pads (without one the pads are derived from the routes, DerivedBoostPads). An empty
// pad list boosts nobody; a pad boosts a body once per step onto it, never while it keeps standing there, and again after it left.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseBoostPadsTest, "Lockdown.Rules.TurfRush.BoostPads",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseBoostPadsTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    const FLDDemoContentParameters* P = LDChaseRulesTests::Approved(*this, Catalog);
    if (!P) { return false; }
    bool bGood = TestTrue(TEXT("The approved pad: 2.5 s, carrier +25% and one slow ward, chaser +10%"), P->Chase.BoostMs == 2500
        && P->Chase.BoostCarrierSpeedBp == 2500 && P->Chase.BoostChaserSpeedBp == 1000 && P->Chase.BoostSlowWards == 1);
    ELDDemoWorldAnchorKind Kind;
    bGood &= TestTrue(TEXT("final_boost_* is an optional, copyable layout point"), LDDemoWorld::OptionalKindOf(TEXT("final_boost_east"), Kind)
        && Kind == ELDDemoWorldAnchorKind::FinalBoost && FCString::Strcmp(LDDemoWorld::OptionalPrefix(Kind), TEXT("final_boost_")) == 0
        && LDDemoWorld::MinFinalBoosts == 0);
    bGood &= TestFalse(TEXT("The bare prefix names no pad"), LDDemoWorld::OptionalKindOf(TEXT("final_boost_"), Kind));
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    TMap<FGuid, int32> OnPad;
    TArray<TPair<FGuid, int32>> Entered;
    const TArray<TPair<FGuid, FVector>> OnTheSpot{{A, FVector(100, 0, 0)}, {B, FVector(5000, 0, 0)}};
    LDTurfRush::StepPads(TArray<FVector>(), 150., OnTheSpot, OnPad, Entered);
    bGood &= TestTrue(TEXT("Without a final_boost_* point the pads are off"), Entered.IsEmpty() && OnPad.IsEmpty());
    // A test layout with one pad at the origin (the fixture's semantic point).
    const TArray<FVector> Pads{FVector::ZeroVector};
    LDTurfRush::StepPads(Pads, 150., OnTheSpot, OnPad, Entered);
    bGood &= TestTrue(TEXT("Stepping onto the pad boosts once"), Entered.Num() == 1 && Entered[0].Key == A && Entered[0].Value == 0);
    LDTurfRush::StepPads(Pads, 150., OnTheSpot, OnPad, Entered);
    bGood &= TestTrue(TEXT("Standing on it does not boost again"), Entered.IsEmpty());
    LDTurfRush::StepPads(Pads, 150., {{A, FVector(400, 0, 0)}}, OnPad, Entered);
    LDTurfRush::StepPads(Pads, 150., {{A, FVector(0, 100, 0)}}, OnPad, Entered);
    bGood &= TestTrue(TEXT("Leaving and stepping back on boosts again"), Entered.Num() == 1 && Entered[0].Key == A);
    return bGood;
}

// 加速带零地编: without an authored final_boost_* the pad stands at the side route's entry, one pickup radius or more past
// where it leaves the main route and off the main route's reach; authored pads always win; a route pair without a side route
// places none.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseDerivedBoostPadsTest, "Lockdown.Rules.TurfRush.DerivedBoostPads",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseDerivedBoostPadsTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    const FLDDemoContentParameters* P = LDChaseRulesTests::Approved(*this, Catalog);
    if (!P) { return false; }
    const FLDDemoRational& Pick = P->TurfPickupRadiusCm;
    const double Radius = Pick.Denominator > 0 ? double(Pick.Numerator) / double(Pick.Denominator) : 0.;
    bool bGood = TestTrue(TEXT("The pad radius is the pickup radius"), Radius > 0.);
    // The main route runs east over a bridge; the side route shares it to x = 3000 (the bridge's east mouth), then turns north
    // up the slope, runs east and comes back down to the gate.
    LDFieldEscort::FRoutePair Routes;
    Routes.Main = {FVector(0, 0, 0), FVector(10000, 0, 0)};
    Routes.Side = {FVector(0, 0, 0), FVector(3000, 0, 0), FVector(3000, 2000, 0), FVector(10000, 2000, 0), FVector(10000, 0, 0)};
    Routes.MainCm = LDFieldEscort::PolylineCm(Routes.Main);
    Routes.SideCm = LDFieldEscort::PolylineCm(Routes.Side);
    const auto Ground = [](const FVector& Aim, FVector& Out) { Out = Aim; return true; };
    double Fork = -1.;
    bGood &= TestTrue(TEXT("The side route leaves the main route at the bridge's east mouth"),
        LDFieldEscort::ForkAlongCm(Routes.Side, Routes.Main, Radius, Fork) && FMath::IsNearlyEqual(Fork, 3000., Radius / 4. + 1.));
    TArray<FVector> Pads;
    bGood &= TestTrue(TEXT("Without an authored pad the pads are derived"), LDFieldEscort::PlanBoostPads({}, {Routes}, Radius, Ground, Pads));
    bGood &= TestTrue(FString::Printf(TEXT("One pad on the side route's entry (%s)"), Pads.IsEmpty() ? TEXT("-") : *Pads[0].ToString()),
        Pads.Num() == 1 && FMath::IsNearlyEqual(Pads[0].X, 3000., 1.) && Pads[0].Y > Radius && Pads[0].Y <= Radius + Radius / 4. + 1.
        && LDFieldEscort::DistanceToPolylineCm(Pads[0], Routes.Side) < 1.
        && LDFieldEscort::ProjectAlongCm(Routes.Side, Pads[0]) >= Fork + Radius - 1.);
    // No walkable ground at the first spots: the next legal ground along the side route.
    const auto Ledge = [Radius](const FVector& Aim, FVector& Out) { Out = Aim; return Aim.Y > 3. * Radius; };
    FVector Pad;
    bGood &= TestTrue(TEXT("The pad goes to the first legal ground past the fork"), LDFieldEscort::DeriveBoostPad(Routes, Radius, Ledge, Pad)
        && Pad.Y > 3. * Radius && Pad.Y <= 3. * Radius + Radius / 4. + 1.);
    // A side route that leaves the main one inside the turf: its pad waits outside the turf's circle.
    LDFieldEscort::FRoutePair Square;
    Square.Main = {FVector(0, 0, 0), FVector(10000, 0, 0)};
    Square.Side = {FVector(0, 0, 0), FVector(0, 2000, 0), FVector(10000, 2000, 0), FVector(10000, 0, 0)};
    Square.MainCm = LDFieldEscort::PolylineCm(Square.Main);
    Square.SideCm = LDFieldEscort::PolylineCm(Square.Side);
    bGood &= TestTrue(TEXT("Never inside the turf: the pad stands past its edge"), LDFieldEscort::DeriveBoostPad(Square, Radius, Ground, Pad, 600., 400.)
        && FMath::IsNearlyZero(Pad.X, 1.) && Pad.Y > 600. && Pad.Y <= 600. + Radius / 4. + 1.);
    // An authored pad wins.
    const TArray<FVector> Authored{FVector(5000, -800, 0)};
    bGood &= TestTrue(TEXT("An authored final_boost_* is kept as placed"), !LDFieldEscort::PlanBoostPads(Authored, {Routes}, Radius, Ground, Pads)
        && Pads.Num() == 1 && Pads[0].Equals(Authored[0]));
    // A single bridge: no side route, no pad.
    LDFieldEscort::FRoutePair Bridge = Routes;
    Bridge.Side.Reset();
    Bridge.SideCm = -1.;
    bGood &= TestTrue(TEXT("Without a side route no pad is placed"), LDFieldEscort::PlanBoostPads({}, {Bridge}, Radius, Ground, Pads) && Pads.IsEmpty());
    // Two gates whose side routes share the entry count it once.
    bGood &= TestTrue(TEXT("A shared entry is one pad"), LDFieldEscort::PlanBoostPads({}, {Routes, Routes}, Radius, Ground, Pads) && Pads.Num() == 1);
    return bGood;
}

// The runtime port of the traversal audit's route grid: on two streets between two squares (a short north one, a long
// south one) the first route takes the north street and the second, kept 400 cm off it past 650 cm of either end, the south
// one; with the south street gone there is no second route. The cell staircase simplifies to the street's corners.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseRouteGridTest, "Lockdown.Rules.TurfRush.ChaseRouteGrid",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseRouteGridTest::RunTest(const FString&)
{
    const auto Rect = [](double X0, double Y0, double X1, double Y1)
    { return TArray<FVector>{FVector(X0, Y0, 0), FVector(X1, Y0, 0), FVector(X1, Y1, 0), FVector(X0, Y1, 0)}; };
    const FVector A(0, 0, 0), B(6000, 0, 0);
    const auto Build = [&](bool bSouth)
    {
        LDFieldEscort::FRouteGrid Grid;
        Grid.Add(Rect(-200, -1000, 200, 1000));
        Grid.Add(Rect(5800, -1000, 6200, 1000));
        Grid.Add(Rect(200, 200, 5800, 600));
        if (bSouth) { Grid.Add(Rect(200, -1000, 5800, -600)); }
        return Grid;
    };
    TArray<TArray<FVector>> Routes;
    Build(true).Routes(A, B, 2, 400., 650., Routes);
    bool bGood = TestEqual(TEXT("Two streets, two routes"), Routes.Num(), 2);
    if (Routes.Num() == 2)
    {
        bGood &= TestTrue(TEXT("The first route is the north street"), LDFieldEscort::DistanceToPolylineCm(FVector(3000, 400, 0), Routes[0]) < 300.);
        bGood &= TestTrue(TEXT("The second route is the south street, 400 cm apart past the ends"),
            LDFieldEscort::DistanceToPolylineCm(FVector(3000, -800, 0), Routes[1]) < 300.
            && LDFieldEscort::RoutesSeparated(Routes[0], Routes[1], 400., 650.));
        TArray<FVector> Simple = Routes[1];
        LDFieldEscort::SimplifyPolyline(Simple, 25.);
        bGood &= TestTrue(FString::Printf(TEXT("The staircase simplifies to a few corners (%d of %d points)"), Simple.Num(), Routes[1].Num()),
            Simple.Num() >= 2 && Simple.Num() <= 12 && Simple[0].Equals(Routes[1][0]) && Simple.Last().Equals(Routes[1].Last())
            && FMath::IsNearlyEqual(LDFieldEscort::Length2DCm(Simple), LDFieldEscort::Length2DCm(Routes[1]), LDFieldEscort::Length2DCm(Routes[1]) * .1));
    }
    Build(false).Routes(A, B, 2, 400., 650., Routes);
    bGood &= TestEqual(TEXT("One street, one route"), Routes.Num(), 1);
    return bGood;
}
#endif
