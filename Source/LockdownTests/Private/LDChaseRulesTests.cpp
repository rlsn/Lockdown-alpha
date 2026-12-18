#include "Framework/LDTurfRush.h"
#include "Combat/LDMilestones.h"
#include "Development/LDDemoContentCatalog.h"
#include "Region/LDMapGeometry.h"
#include "World/LDFieldEscort.h"
#include "World/LDAirdropMarker.h"
#include "World/LDCampDecorMarker.h"
#include "World/LDFieldPacing.h"
#include "Framework/LDCaptureTypes.h"
#include "UI/LDHUDModel.h"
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
    // Review1-B 切北坡: turning onto the side route lengthens his walk to the gate, but 5 m farther along the side route than
    // his best there is progress; entering its corridor is no progress by itself, and off the corridor the clock runs on.
    FLDCarrierHeat Slope;
    Slope.Track(A, 2, 0);
    Slope.Step(Params, 0, 3000., false, 9000.);
    double Left = 9000.;
    for (int64 AtMs = 2000; AtMs <= 30000; AtMs += 2000)
    {
        Left -= 500.;
        Change = Slope.Step(Params, AtMs, 3000. + double(AtMs) / 20., false, Left);
        if (Change == EChange::Overheated) { break; }
    }
    bGood &= TestTrue(TEXT("30 s up the north slope, 5 m along it every 2 s while the gate walk grows: never overheated"),
        Change != EChange::Overheated && !Slope.bOverheated && Slope.StallMs == 0 && Slope.SideBestCm == Left);
    bGood &= TestTrue(TEXT("4.9 m along the side route is not progress"), Slope.Step(Params, 32000, 4600., false, Left - 490.) == EChange::None
        && Slope.StallMs == 2000);
    for (int64 AtMs = 32100; AtMs <= 38000; AtMs += 100) { Change = Slope.Step(Params, AtMs, AtMs % 500 == 0 ? 4600. : -1., false, AtMs % 500 == 0 ? Left - 490. : -1.); }
    bGood &= TestTrue(TEXT("Standing still on the side route still overheats after 8 s"), Change == EChange::Overheated || Slope.bOverheated);
    bGood &= TestTrue(TEXT("5 m along the side route cools an overheated carrier"), Slope.Step(Params, 38100, 4700., false, Left - 500.) == EChange::Cooled
        && !Slope.bOverheated && Slope.StallMs == 0);
    Slope.Step(Params, 38200, 4700., false, -1.);
    bGood &= TestTrue(TEXT("Leaving the side corridor forgets its best"), Slope.SideBestCm < 0.);
    Slope.Step(Params, 40000, 4700., false, 2000.);
    bGood &= TestTrue(TEXT("Entering the side corridor is no progress by itself"), Slope.SideBestCm == 2000. && Slope.StallMs == 1900);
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
    const auto Cm = [](const FLDDemoRational& V) { return V.Denominator > 0 ? double(V.Numerator) / double(V.Denominator) : -1.; };
    bool bGood = TestTrue(TEXT("The approved pad (Review1-B): the carrier 4.0 s +35% and one slow ward, the chaser 2.5 s +10%"),
        P->Chase.BoostCarrierMs == 4000 && P->Chase.BoostCarrierSpeedBp == 3500 && P->Chase.BoostMs == 2500
        && P->Chase.BoostChaserSpeedBp == 1000 && P->Chase.BoostSlowWards == 1);
    bGood &= TestTrue(TEXT("The approved routes: a 32 m throat, a second pad past 35 m of detour, an 8 m point of no return"),
        Cm(P->Chase.RouteThroatCm) == 3200. && Cm(P->Chase.BoostTwinDetourCm) == 3500. && Cm(P->AI.RouteSwitchBacktrackCm) == 800.);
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
// where it leaves the main route and at least LDFieldEscort::PadMainClearCm off it (Review2: a fight on the main road never
// treads on it); authored pads always win; a route pair without a side route places none.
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
    // (world -Y, LDMinimap.h) up the slope, runs east along it and comes back down to the gate.
    LDFieldEscort::FRoutePair Routes;
    Routes.Main = {FVector(0, 0, 0), FVector(10000, 0, 0)};
    Routes.Side = {FVector(0, 0, 0), FVector(3000, 0, 0), FVector(3000, -2000, 0), FVector(10000, -2000, 0), FVector(10000, 0, 0)};
    Routes.MainCm = LDFieldEscort::PolylineCm(Routes.Main);
    Routes.SideCm = LDFieldEscort::PolylineCm(Routes.Side);
    const auto Ground = [](const FVector& Aim, FVector& Out) { Out = Aim; return true; };
    double Fork = -1.;
    bGood &= TestTrue(TEXT("The side route leaves the main route at the bridge's east mouth"),
        LDFieldEscort::ForkAlongCm(Routes.Side, Routes.Main, Radius, Fork) && FMath::IsNearlyEqual(Fork, 3000., Radius / 4. + 1.));
    TArray<FVector> Pads;
    bGood &= TestTrue(TEXT("Without an authored pad the pads are derived"), LDFieldEscort::PlanBoostPads({}, {Routes}, Radius, Ground, Pads));
    const double Clear = LDFieldEscort::PadMainClearCm;
    bGood &= TestTrue(FString::Printf(TEXT("One pad on the side route's entry, the main-road clearance off it (%s)"), Pads.IsEmpty() ? TEXT("-") : *Pads[0].ToString()),
        Pads.Num() == 1 && FMath::IsNearlyEqual(Pads[0].X, 3000., 1.) && Pads[0].Y <= -Clear && Pads[0].Y >= -(Clear + Radius / 4. + 1.)
        && LDFieldEscort::DistanceToPolylineCm(Pads[0], Routes.Side) < 1.
        && LDFieldEscort::ProjectAlongCm(Routes.Side, Pads[0]) >= Fork + Radius - 1.);
    // No walkable ground at the first spots: the next legal ground along the side route.
    const auto Ledge = [Radius, Clear](const FVector& Aim, FVector& Out) { Out = Aim; return Aim.Y < -(Clear + 2. * Radius); };
    FVector Pad;
    bGood &= TestTrue(TEXT("The pad goes to the first legal ground past the fork"), LDFieldEscort::DeriveBoostPad(Routes, Radius, Ledge, Pad)
        && Pad.Y < -(Clear + 2. * Radius) && Pad.Y >= -(Clear + 2. * Radius + Radius / 4. + 1.));
    // A side route that leaves the main one inside the turf: its pad waits outside the turf's circle.
    LDFieldEscort::FRoutePair Square;
    Square.Main = {FVector(0, 0, 0), FVector(10000, 0, 0)};
    Square.Side = {FVector(0, 0, 0), FVector(0, -2000, 0), FVector(10000, -2000, 0), FVector(10000, 0, 0)};
    Square.MainCm = LDFieldEscort::PolylineCm(Square.Main);
    Square.SideCm = LDFieldEscort::PolylineCm(Square.Side);
    bGood &= TestTrue(TEXT("Never inside the turf: the pad stands past its edge"), LDFieldEscort::DeriveBoostPad(Square, Radius, Ground, Pad, 1000., 400.)
        && FMath::IsNearlyZero(Pad.X, 1.) && Pad.Y < -1000. && Pad.Y >= -(1000. + Radius / 4. + 1.));
    // An authored pad wins.
    const TArray<FVector> Authored{FVector(5000, 800, 0)};
    bGood &= TestTrue(TEXT("An authored final_boost_* is kept as placed"), !LDFieldEscort::PlanBoostPads(Authored, {Routes}, Radius, Ground, Pads)
        && Pads.Num() == 1 && Pads[0].Equals(Authored[0]));
    // A single bridge: no side route, no pad.
    LDFieldEscort::FRoutePair Bridge = Routes;
    Bridge.Side.Reset();
    Bridge.SideCm = -1.;
    bGood &= TestTrue(TEXT("Without a side route no pad is placed"), LDFieldEscort::PlanBoostPads({}, {Bridge}, Radius, Ground, Pads) && Pads.IsEmpty());
    // Two gates whose side routes share the entry count it once.
    bGood &= TestTrue(TEXT("A shared entry is one pad"), LDFieldEscort::PlanBoostPads({}, {Routes, Routes}, Radius, Ground, Pads) && Pads.Num() == 1);
    // Review1-B: a side route 40 m longer than the main one (more than CHASE.BoostTwinDetourCm) gets a second pad on the middle
    // of its straight along the slope; 30 m longer keeps one pad.
    const double Twin = P->Chase.BoostTwinDetourCm.Denominator > 0 ? double(P->Chase.BoostTwinDetourCm.Numerator) / double(P->Chase.BoostTwinDetourCm.Denominator) : 0.;
    TArray<uint8> Kinds;
    bGood &= TestTrue(FString::Printf(TEXT("A 40 m detour: the entry and the slope's middle straight (%s)"), Pads.Num() > 1 ? *Pads[1].ToString() : TEXT("-")),
        LDFieldEscort::PlanBoostPads({}, {Routes}, Radius, Ground, Pads, 0., 0., Twin, &Kinds) && Pads.Num() == 2 && Kinds.Num() == 2
        && Kinds[0] == 0 && Kinds[1] == 1 && FMath::IsNearlyEqual(Pads[0].X, 3000., 1.) && FMath::IsNearlyEqual(Pads[1].Y, -2000., 1.)
        && FMath::Abs(Pads[1].X - 6500.) <= 2. * Radius);
    LDFieldEscort::FRoutePair Short = Routes;
    Short.Side = {FVector(0, 0, 0), FVector(3000, 0, 0), FVector(3000, -1500, 0), FVector(10000, -1500, 0), FVector(10000, 0, 0)};
    Short.SideCm = LDFieldEscort::PolylineCm(Short.Side);
    bGood &= TestTrue(TEXT("A 30 m detour (not over 35 m): one pad"), Short.SideCm - Short.MainCm <= Twin
        && LDFieldEscort::PlanBoostPads({}, {Short}, Radius, Ground, Pads, 0., 0., Twin, &Kinds) && Pads.Num() == 1 && Kinds.Num() == 1);
    // A slope that only zigzags (beyond the main-road clearance, its way down to the gate inside the gate's clearance) has no
    // straight to put the second pad on.
    LDFieldEscort::FRoutePair Zigzag = Routes;
    Zigzag.Side = {FVector(0, 0, 0), FVector(3000, 0, 0), FVector(3000, -1000, 0)};
    for (int32 Step = 1; Step <= 35; ++Step) { Zigzag.Side.Add(FVector(3000. + Step * 200., Step % 2 ? -1300. : -1000., 0.)); }
    Zigzag.Side.Add(FVector(10000, 0, 0));
    Zigzag.SideCm = LDFieldEscort::PolylineCm(Zigzag.Side);
    bGood &= TestTrue(TEXT("No straight, no second pad"), Zigzag.SideCm - Zigzag.MainCm > Twin
        && LDFieldEscort::PlanBoostPads({}, {Zigzag}, Radius, Ground, Pads, 0., 1500., Twin) && Pads.Num() == 1);
    return bGood;
}

// Review1-B 咽喉倒推法: a turf square, a 3 m main street west to a 2 m bridge and the gate square, and a north slope road that
// leaves the main street before the bridge's east mouth and runs along the coast to the gate. Closing only the main route's
// last 32 m (its narrow throat) the side route follows the main street to the slope's entry and forks there, never at the turf
// (closing the whole corridor, the old extraction, forked it at once); its derived pads are the slope's entry and its straight.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseThroatRouteTest, "Lockdown.Rules.TurfRush.ChaseThroatRoute",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseThroatRouteTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    const FLDDemoContentParameters* P = LDChaseRulesTests::Approved(*this, Catalog);
    if (!P) { return false; }
    const auto Cm = [](const FLDDemoRational& V) { return V.Denominator > 0 ? double(V.Numerator) / double(V.Denominator) : -1.; };
    const double ThroatCm = Cm(P->Chase.RouteThroatCm), SeparationCm = Cm(P->Chase.RouteSeparationCm), Radius = Cm(P->TurfPickupRadiusCm);
    const double ExemptCm = LDFieldEscort::EndExemptCm(SeparationCm, 250.);
    const auto Rect = [](double X0, double Y0, double X1, double Y1)
    { return TArray<FVector>{FVector(X0, Y0, 0), FVector(X1, Y0, 0), FVector(X1, Y1, 0), FVector(X0, Y1, 0)}; };
    // West is negative X; north is negative Y (LDMinimap: world -Y is north).
    // A long back street also leaves the turf north and meets the slope's top.
    const TArray<TArray<FVector>> Streets = {Rect(-300, -300, 300, 300), Rect(-6000, -150, -300, 150), Rect(-9000, -100, -6000, 100),
        Rect(-9600, -300, -9000, 300), Rect(-5800, -3500, -5400, -150), Rect(-9600, -2500, -5400, -2100), Rect(-9600, -2500, -9200, -300),
        Rect(-200, -3500, 200, -300), Rect(-5800, -3500, 200, -3100)};
    LDFieldEscort::FRouteGrid Grid;
    for (const TArray<FVector>& Street : Streets) { Grid.Add(Street); }
    const auto OnStreet = [&Streets](const FVector& Aim, FVector& Out)
    {
        Out = FVector(Aim.X, Aim.Y, 0.);
        return Streets.ContainsByPredicate([&Aim](const TArray<FVector>& R) { return Aim.X >= R[0].X && Aim.X <= R[2].X && Aim.Y >= R[0].Y && Aim.Y <= R[2].Y; });
    };
    LDFieldEscort::FRoutePair Routes;
    Routes.Main = {FVector(0, 0, 0), FVector(-9300, 0, 0)};
    Routes.MainCm = LDFieldEscort::PolylineCm(Routes.Main);
    double ForkCm = -1.;
    bool bGood = TestTrue(TEXT("The throat side route exists"), Grid.ThroatSide(Routes.Main, ThroatCm, SeparationCm, ExemptCm, Routes.Side, ForkCm));
    LDFieldEscort::SimplifyPolyline(Routes.Side, LDFieldEscort::FRouteGrid::CellCm * .5);
    Routes.SideCm = LDFieldEscort::PolylineCm(Routes.Side);
    bGood &= TestTrue(FString::Printf(TEXT("It forks at the slope's entry by the bridge's east mouth (%.0f cm along the main route)"), ForkCm),
        ForkCm >= 5000. && ForkCm <= Routes.MainCm - ThroatCm + 1.);
    double SideFork = -1.;
    bGood &= TestTrue(TEXT("It shares the main street up to there"), LDFieldEscort::ForkAlongCm(Routes.Side, Routes.Main, Radius, SideFork)
        && SideFork >= 5000. && LDFieldEscort::DistanceToPolylineCm(FVector(-3000, 0, 0), Routes.Side) < 100.);
    bGood &= TestTrue(TEXT("It runs along the north coast, off the bridge"), LDFieldEscort::DistanceToPolylineCm(FVector(-7500, -2300, 0), Routes.Side) < 250.
        && LDFieldEscort::DistanceToPolylineCm(FVector(-7500, 0, 0), Routes.Side) > SeparationCm);
    TArray<TArray<FVector>> Whole;
    Grid.Routes(Routes.Main[0], Routes.Main.Last(), 2, SeparationCm, ExemptCm, Whole);
    double WholeFork = -1.;
    bGood &= TestTrue(FString::Printf(TEXT("Closing the whole corridor forks at the turf instead (%.0f cm)"), WholeFork),
        Whole.Num() == 2 && LDFieldEscort::ForkAlongCm(Whole[1], Routes.Main, Radius, WholeFork) && WholeFork < 1000.);
    TArray<FVector> Pads;
    TArray<uint8> Kinds;
    bGood &= TestTrue(TEXT("The detour is over 35 m"), Routes.SideCm - Routes.MainCm > Cm(P->Chase.BoostTwinDetourCm));
    bGood &= TestTrue(FString::Printf(TEXT("Two pads: the slope's entry and its coast straight (%s / %s)"), Pads.Num() > 0 ? *Pads[0].ToString() : TEXT("-"),
            Pads.Num() > 1 ? *Pads[1].ToString() : TEXT("-")),
        LDFieldEscort::PlanBoostPads({}, {Routes}, Radius, OnStreet, Pads, 300. + Radius, 550., Cm(P->Chase.BoostTwinDetourCm), &Kinds) && Pads.Num() == 2
        && Pads[0].X <= -5300. && Pads[0].X >= -5900. && Pads[0].Y < -Radius && Pads[0].Y > -1000.
        && Pads[1].Y <= -2100. && Pads[1].Y >= -2500. && Pads[1].X < -6500. && Pads[1].X > -8600.);
    // P3-C: seated on the field navigation (the route grid) each pad lies along its street, centred across it, its whole
    // runway footprint on walkable ground and clear of the main street: the slope street runs north (world -Y), the coast
    // street west towards the gate.
    TArray<LDFieldEscort::FPadSeat> Seats;
    LDFieldEscort::SeatBoostPads(Pads, Kinds, {Routes}, Radius,
        [&Grid](const FVector2D& At, double NearZ, double ToleranceCm, double& OutZ) { return Grid.HeightAt(At, NearZ, ToleranceCm, OutZ); },
        true, 300. + Radius, 550., Seats);
    const double HalfLength = LDFieldEscort::PadHalfLengthOfRadius * Radius, HalfWidth = LDFieldEscort::PadHalfWidthOfRadius * Radius;
    const double FewDegrees = FMath::Cos(FMath::DegreesToRadians(3.));
    const auto OnStreets = [&OnStreet, HalfLength, HalfWidth](const LDFieldEscort::FPadSeat& Seat)
    {
        const FVector2D F = FVector2D(Seat.Forward).GetSafeNormal(), S(-F.Y, F.X);
        FVector Foot;
        for (const double A : {-1., 1.})
        {
            for (const double B : {-1., 1.})
            {
                if (!OnStreet(FVector(FVector2D(Seat.CentreCm) + F * (A * HalfLength) + S * (B * HalfWidth), 0.), Foot)) { return false; }
            }
        }
        return true;
    };
    bGood &= TestTrue(TEXT("Both pads are seated"), Seats.Num() == 2 && Seats[0].bFits && Seats[1].bFits);
    if (Seats.Num() == 2)
    {
        bGood &= TestTrue(FString::Printf(TEXT("The slope pad runs north along its street, centred across it (%s fwd %s)"), *Seats[0].CentreCm.ToString(),
                *Seats[0].Forward.ToString()),
            FVector::DotProduct(Seats[0].Forward, FVector(0., -1., 0.)) >= FewDegrees && FMath::Abs(Seats[0].CentreCm.X + 5600.) <= 15.
            && Seats[0].CentreCm.Y < -(Radius + HalfLength) && Seats[0].CentreCm.Y > -1000.);
        bGood &= TestTrue(FString::Printf(TEXT("The coast pad runs west along its street, centred across it (%s fwd %s)"), *Seats[1].CentreCm.ToString(),
                *Seats[1].Forward.ToString()),
            FVector::DotProduct(Seats[1].Forward, FVector(-1., 0., 0.)) >= FewDegrees && FMath::Abs(Seats[1].CentreCm.Y + 2300.) <= 15.);
        const double Along = LDFieldEscort::ProjectAlongCm(Routes.Side, Seats[1].CentreCm);
        const FVector2D Tangent = (FVector2D(LDFieldEscort::PointAlong(Routes.Side, Along + HalfLength))
            - FVector2D(LDFieldEscort::PointAlong(Routes.Side, Along - HalfLength))).GetSafeNormal();
        bGood &= TestTrue(TEXT("On the straight coast the pad's forward is the side route's tangent"),
            FVector2D::DotProduct(FVector2D(Seats[1].Forward).GetSafeNormal(), Tangent) >= FewDegrees);
        for (const LDFieldEscort::FPadSeat& Seat : Seats)
        {
            bGood &= TestTrue(TEXT("Every footprint corner stands on a street"), OnStreets(Seat));
            bGood &= TestTrue(TEXT("The runway never reaches the main street"), [&]()
            {
                const FVector2D F = FVector2D(Seat.Forward).GetSafeNormal(), S(-F.Y, F.X);
                for (const double A : {-1., 1.})
                {
                    for (const double B : {-1., 1.})
                    {
                        const FVector Corner(FVector2D(Seat.CentreCm) + F * (A * HalfLength) + S * (B * HalfWidth), 0.);
                        if (LDFieldEscort::DistanceToPolylineCm(Corner, Routes.Main) <= Radius) { return false; }
                    }
                }
                return true;
            }());
            bGood &= TestTrue(TEXT("A flat street seats a flat pad"), FMath::IsNearlyZero(Seat.Forward.Z, 1e-6) && Seat.Normal.Equals(FVector::UpVector, 1e-6));
        }
    }
    // An authored pad is only oriented, never moved.
    TArray<LDFieldEscort::FPadSeat> Kept;
    const TArray<FVector> Placed{Seats.Num() == 2 ? Seats[1].CentreCm + FVector(0., 40., 0.) : FVector(-7500., -2260., 0.)};
    LDFieldEscort::SeatBoostPads(Placed, {}, {Routes}, Radius,
        [&Grid](const FVector2D& At, double NearZ, double ToleranceCm, double& OutZ) { return Grid.HeightAt(At, NearZ, ToleranceCm, OutZ); },
        false, 300. + Radius, 550., Kept);
    bGood &= TestTrue(TEXT("An authored pad keeps its place and takes its street's direction"), Kept.Num() == 1 && Kept[0].CentreCm.Equals(Placed[0])
        && FVector::DotProduct(Kept[0].Forward, FVector(-1., 0., 0.)) >= FewDegrees);
    // A ramp: the pad lies along the slope, pitched with it, its normal tilted back up the hill.
    LDFieldEscort::FRouteGrid Ramp;
    Ramp.Add({FVector(0, -200, 0), FVector(2000, -200, -400), FVector(2000, 200, -400), FVector(0, 200, 0)});
    LDFieldEscort::FRoutePair Down;
    Down.Main = {FVector(0, 3000, 0), FVector(2000, 3000, -400)};
    Down.Side = {FVector(0, 0, 0), FVector(2000, 0, -400)};
    Down.MainCm = LDFieldEscort::PolylineCm(Down.Main);
    Down.SideCm = LDFieldEscort::PolylineCm(Down.Side);
    TArray<LDFieldEscort::FPadSeat> Sloped;
    LDFieldEscort::SeatBoostPads({FVector(1000, 0, -200)}, {uint8(1)}, {Down}, Radius,
        [&Ramp](const FVector2D& At, double NearZ, double ToleranceCm, double& OutZ) { return Ramp.HeightAt(At, NearZ, ToleranceCm, OutZ); },
        true, 0., 0., Sloped);
    const FVector Fall = FVector(2000., 0., -400.).GetSafeNormal();
    bGood &= TestTrue(FString::Printf(TEXT("A ramp pad lies down its slope (fwd %s normal %s)"), Sloped.Num() ? *Sloped[0].Forward.ToString() : TEXT("-"),
            Sloped.Num() ? *Sloped[0].Normal.ToString() : TEXT("-")),
        Sloped.Num() == 1 && Sloped[0].bFits && FVector::DotProduct(Sloped[0].Forward, Fall) >= FewDegrees
        && FMath::Abs(FVector::DotProduct(Sloped[0].Normal, Sloped[0].Forward)) < 1e-6 && Sloped[0].Normal.Z > .9 && Sloped[0].Normal.X > .1);
    // Without the slope there is no side route around the throat.
    LDFieldEscort::FRouteGrid Bridge;
    for (int32 Index = 0; Index < 4; ++Index) { Bridge.Add(Streets[Index]); }
    TArray<FVector> None;
    bGood &= TestFalse(TEXT("A single bridge: no throat side route"), Bridge.ThroatSide(Routes.Main, ThroatCm, SeparationCm, ExemptCm, None, ForkCm));
    return bGood;
}

// Review2 落位门槛: a derived pad stands well off the main road on a flat, smooth seat. The side street leaves the main street
// (Z 500) north (world -Y), runs 6 m flat, drops 2 m down eight 25 cm treads (stairs on the field navigation) onto a flat lower
// corridor (Z 300), turns west along the coast and climbs back to the gate. The entry pad slides past the treads onto the
// corridor, the straight pad stays on the coast: both at least 750 cm off the main road, flat across (under 4.5°) and running
// along their side route. A stair tilted across the way (L_Demo's derived_boost_0 sat on one at 31°) seats no pad.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseBoostPadSeatGatesTest, "Lockdown.Rules.TurfRush.BoostPadSeatGates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseBoostPadSeatGatesTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    const FLDDemoContentParameters* P = LDChaseRulesTests::Approved(*this, Catalog);
    if (!P) { return false; }
    const auto Cm = [](const FLDDemoRational& V) { return V.Denominator > 0 ? double(V.Numerator) / double(V.Denominator) : -1.; };
    const double Radius = Cm(P->TurfPickupRadiusCm);
    const double HalfLength = LDFieldEscort::PadHalfLengthOfRadius * Radius, HalfWidth = LDFieldEscort::PadHalfWidthOfRadius * Radius;
    const auto Rect = [](double X0, double Y0, double X1, double Y1, double Z)
    { return TArray<FVector>{FVector(X0, Y0, Z), FVector(X1, Y0, Z), FVector(X1, Y1, Z), FVector(X0, Y1, Z)}; };
    LDFieldEscort::FRouteGrid Slope;
    Slope.Add(Rect(-10300, 1300, 300, 1700, 500));
    Slope.Add(Rect(-5500, 700, -5100, 1300, 500));
    for (int32 Tread = 0; Tread < 8; ++Tread) { Slope.Add(Rect(-5500, 700 - 50 * (Tread + 1), -5100, 700 - 50 * Tread, 500 - 25 * (Tread + 1))); }
    Slope.Add(Rect(-5500, -1500, -5100, 300, 300));
    Slope.Add(Rect(-10300, -1500, -5500, -1100, 300));
    Slope.Add({FVector(-10300, -1100, 300), FVector(-9900, -1100, 300), FVector(-9900, 1300, 500), FVector(-10300, 1300, 500)});
    const auto OnSlope = [&Slope](const FVector2D& At, double NearZ, double ToleranceCm, double& OutZ) { return Slope.HeightAt(At, NearZ, ToleranceCm, OutZ); };
    const auto SlopeFoot = [&Slope](const FVector& Aim, FVector& Out)
    {
        double Z = 0.;
        if (!Slope.HeightAt(FVector2D(Aim), Aim.Z, LDFieldEscort::GroundToleranceCm, Z)) { return false; }
        Out = FVector(Aim.X, Aim.Y, Z);
        return true;
    };
    LDFieldEscort::FRoutePair Routes;
    Routes.Main = {FVector(0, 1500, 500), FVector(-10000, 1500, 500)};
    Routes.Side = {FVector(0, 1500, 500), FVector(-5300, 1500, 500), FVector(-5300, 700, 500), FVector(-5300, 300, 300), FVector(-5300, -1300, 300),
        FVector(-10100, -1300, 300), FVector(-10100, 1300, 500), FVector(-10000, 1500, 500)};
    Routes.MainCm = LDFieldEscort::PolylineCm(Routes.Main);
    Routes.SideCm = LDFieldEscort::PolylineCm(Routes.Side);
    const double StartClear = 300. + Radius, EndClear = 250. + Radius;
    TArray<FVector> Pads;
    TArray<uint8> Kinds;
    bool bGood = TestTrue(TEXT("Two derived pads: the slope's entry and its coast straight"), LDFieldEscort::PlanBoostPads({}, {Routes}, Radius, SlopeFoot, Pads,
        StartClear, EndClear, Cm(P->Chase.BoostTwinDetourCm), &Kinds) && Pads.Num() == 2 && Kinds.Num() == 2 && Kinds[0] == 0 && Kinds[1] == 1);
    TArray<LDFieldEscort::FPadSeat> Seats;
    LDFieldEscort::SeatBoostPads(Pads, Kinds, {Routes}, Radius, OnSlope, true, StartClear, EndClear, Seats);
    bGood &= TestTrue(TEXT("Both pads are seated"), Seats.Num() == 2 && Seats[0].bFits && Seats[1].bFits);
    const double FlatCross = FMath::Tan(FMath::DegreesToRadians(4.5)), FlatNormal = FMath::Cos(FMath::DegreesToRadians(4.5));
    const double AlongRoute = FMath::Cos(FMath::DegreesToRadians(12.));
    for (int32 Index = 0; Index < Seats.Num(); ++Index)
    {
        const LDFieldEscort::FPadSeat& Seat = Seats[Index];
        const FVector2D Forward = FVector2D(Seat.Forward).GetSafeNormal();
        const double MainOff = LDFieldEscort::DistanceToPolylineCm(Seat.CentreCm, Routes.Main);
        bGood &= TestTrue(FString::Printf(TEXT("Pad %d (%s) stands at least 750 cm off the main road (%.0f cm)"), Index, *Seat.CentreCm.ToString(), MainOff),
            MainOff >= 750.);
        double MaxCross = 1., MaxStep = 1000.;
        const bool bOn = LDFieldEscort::FootprintOnGround(Seat.CentreCm, Forward, HalfLength, HalfWidth, OnSlope, nullptr, nullptr, &MaxCross, &MaxStep);
        bGood &= TestTrue(FString::Printf(TEXT("Pad %d lies flat across its whole footprint (cross grade %.3f, step %.1f cm, normal %s)"), Index, MaxCross,
                MaxStep, *Seat.Normal.ToString()),
            bOn && MaxCross < FlatCross && MaxStep <= LDFieldEscort::PadSeatMaxStepCm && Seat.Normal.Z >= FlatNormal);
        const double Along = LDFieldEscort::ProjectAlongCm(Routes.Side, Seat.CentreCm);
        const FVector2D Tangent = (FVector2D(LDFieldEscort::PointAlong(Routes.Side, Along + HalfLength))
            - FVector2D(LDFieldEscort::PointAlong(Routes.Side, Along - HalfLength))).GetSafeNormal();
        bGood &= TestTrue(FString::Printf(TEXT("Pad %d runs along its side route (fwd %s)"), Index, *Seat.Forward.ToString()),
            FVector2D::DotProduct(Forward, Tangent) >= AlongRoute);
    }
    if (Seats.Num() == 2)
    {
        bGood &= TestTrue(FString::Printf(TEXT("The entry pad slid past the treads onto the lower corridor, centred across it (%s)"), *Seats[0].CentreCm.ToString()),
            Seats[0].CentreCm.Y + HalfLength < 350. && Seats[0].CentreCm.Y > -1100. && FMath::IsNearlyEqual(Seats[0].CentreCm.Z, 300., 1.)
            && FMath::Abs(Seats[0].CentreCm.X + 5300.) <= 15.);
        bGood &= TestTrue(FString::Printf(TEXT("The straight pad stays on the coast (%s)"), *Seats[1].CentreCm.ToString()),
            FMath::IsNearlyEqual(Seats[1].CentreCm.Z, 300., 1.) && FMath::Abs(Seats[1].CentreCm.Y + 1300.) <= 15. && Seats[1].CentreCm.X < -6000.
            && Seats[1].CentreCm.X > -9500.);
    }
    // The treads themselves: steep and stepped, never a seat.
    double TreadGrade = 0., TreadStep = 0.;
    const bool bTreads = LDFieldEscort::FootprintOnGround(FVector(-5300, 525, 412), FVector2D(0., -1.), HalfLength, HalfWidth, OnSlope, &TreadGrade, nullptr,
        nullptr, &TreadStep);
    bGood &= TestTrue(FString::Printf(TEXT("The treads fail the smooth seat (grade %.2f, step %.1f cm)"), TreadGrade, TreadStep),
        bTreads && FMath::Abs(TreadGrade) > LDFieldEscort::PadSeatMaxGrade && TreadStep > LDFieldEscort::PadSeatMaxStepCm);
    // A stair tilted 31° across the way the route runs (rising east while the route runs north).
    LDFieldEscort::FRouteGrid Tilted;
    Tilted.Add({FVector(-5500, -1000, 230), FVector(-5100, -1000, 470), FVector(-5100, 1000, 470), FVector(-5500, 1000, 230)});
    const auto OnTilt = [&Tilted](const FVector2D& At, double NearZ, double ToleranceCm, double& OutZ) { return Tilted.HeightAt(At, NearZ, ToleranceCm, OutZ); };
    double TiltCross = 0.;
    const bool bTilt = LDFieldEscort::FootprintOnGround(FVector(-5300, 0, 350), FVector2D(0., -1.), HalfLength, HalfWidth, OnTilt, nullptr, nullptr, &TiltCross);
    bGood &= TestTrue(FString::Printf(TEXT("A side-tilted stair fails the cross gate (cross grade %.2f)"), TiltCross),
        bTilt && TiltCross > LDFieldEscort::PadSeatMaxCrossGrade);
    LDFieldEscort::FPadSeat Tilt;
    bGood &= TestFalse(TEXT("A route only over the side-tilted stair seats no derived pad"), LDFieldEscort::SeatBoostPad(
        {FVector(-5300, 1000, 350), FVector(-5300, -1000, 350)}, {FVector(0, 5000, 0), FVector(1, 5000, 0)}, FVector(-5300, 0, 350), Radius, OnTilt,
        LDFieldEscort::PadSeatSlideOfRadius * Radius, true, {}, 0., 0., Tilt) || Tilt.bFits);
    return bGood;
}

// Review1-B world cues: the carrier's own 3.5 s ring at his feet (only his, never while live), the F3 box's crate only while it
// lies on the ground, and the street-corner smoke only inside [SmokeFromT, SmokeUntilT) of a timed field segment.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseWorldCuesTest, "Lockdown.Rules.TurfRush.WorldCues",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseWorldCuesTest::RunTest(const FString&)
{
    FLDCarrierPingView Ping;
    Ping.PulseAtMs = 10000;
    Ping.NextPulseAtMs = 13500;
    bool bGood = TestTrue(TEXT("Right after a pulse his own ring is whole"), FMath::IsNearlyEqual(LDHUD::OwnSonarRing(Ping, true, 10000), 1.f));
    bGood &= TestTrue(TEXT("Half way it is half"), FMath::IsNearlyEqual(LDHUD::OwnSonarRing(Ping, true, 11750), .5f, .01f));
    bGood &= TestTrue(TEXT("Someone else gets no ring at his feet"), LDHUD::OwnSonarRing(Ping, false, 11750) < 0.f);
    FLDCarrierPingView Live = Ping;
    Live.bLive = true;
    FLDCarrierPingView Hot = Ping;
    Hot.bOverheated = true;
    bGood &= TestTrue(TEXT("No own ring while he shows live or overheats"), LDHUD::OwnSonarRing(Live, true, 11750) < 0.f && LDHUD::OwnSonarRing(Hot, true, 11750) < 0.f);
    bGood &= TestTrue(TEXT("No pulse yet, no ring"), LDHUD::OwnSonarRing(FLDCarrierPingView(), true, 11750) < 0.f);

    FLDObjectiveView Box;
    Box.Kind = ELDObjectiveKind::Escort;
    Box.Phase = ELDObjectivePhase::Open;
    bGood &= TestTrue(TEXT("The box on the ground stands as a crate"), ALDAirdropMarker::EscortCrateShown(Box));
    Box.Carrier = FGuid::NewGuid();
    bGood &= TestFalse(TEXT("Carried, the ground crate is hidden"), ALDAirdropMarker::EscortCrateShown(Box));
    Box.Carrier.Invalidate();
    Box.Phase = ELDObjectivePhase::Expired;
    bGood &= TestFalse(TEXT("A broken box shows no crate"), ALDAirdropMarker::EscortCrateShown(Box));

    FLDPublicMatchView Match;
    Match.Timeline.Stage = ELDMatchStage::Field;
    Match.Timeline.FieldStartedAtMs = 1000;
    Match.Timeline.FieldBaseMs = 0;
    Match.Timeline.FieldEndT = -1;
    Match.CampActivation.bPlanned = true;
    Match.CampActivation.Hotspots = {FVector(-3000, -750, 500)};
    Match.CampActivation.HotRadiusCm = 2100.f;
    Match.CampActivation.SmokeFromT = 85000;
    Match.CampActivation.SmokeUntilT = 100000;
    bGood &= TestFalse(TEXT("Before the 15 s lead no smoke"), LDCapture::HotspotSmokeLive(Match, 1000 + 84999));
    bGood &= TestTrue(TEXT("From the lead the street corner smokes"), LDCapture::HotspotSmokeLive(Match, 1000 + 85000)
        && LDCapture::HotspotSmokeLive(Match, 1000 + 99999));
    bGood &= TestFalse(TEXT("At the hotspot's opening it stops"), LDCapture::HotspotSmokeLive(Match, 1000 + 100000));
    FLDPublicMatchView Rest = Match;
    Rest.Timeline.Stage = ELDMatchStage::Rest;
    FLDPublicMatchView Final = Match;
    Final.Showdown.bStarted = true;
    FLDPublicMatchView NoSpot = Match;
    NoSpot.CampActivation.Hotspots.Reset();
    bGood &= TestFalse(TEXT("No smoke in a rest, in the final or without a hotspot"), LDCapture::HotspotSmokeLive(Rest, 1000 + 90000)
        || LDCapture::HotspotSmokeLive(Final, 1000 + 90000) || LDCapture::HotspotSmokeLive(NoSpot, 1000 + 90000));
    // 3E: the ground band outlives the column and marks the open hot zone for the rest of the field segment.
    bGood &= TestFalse(TEXT("No hot zone band before the lead"), LDCapture::HotspotRingLive(Match, 1000 + 84999));
    bGood &= TestTrue(TEXT("The hot zone band stays after the hotspot opens"), LDCapture::HotspotRingLive(Match, 1000 + 85000)
        && LDCapture::HotspotRingLive(Match, 1000 + 100000) && LDCapture::HotspotRingLive(Match, 1000 + 160000));
    bGood &= TestFalse(TEXT("No hot zone band in a rest, in the final or without a hotspot"), LDCapture::HotspotRingLive(Rest, 1000 + 120000)
        || LDCapture::HotspotRingLive(Final, 1000 + 120000) || LDCapture::HotspotRingLive(NoSpot, 1000 + 120000));

    // 3C camp props: a seen Fridge member stands a cold locker beside its nearest camp, a camp seen empty up close dims it,
    // a revealed bounty and an open commission camp raise tinted banners, a claimed bounty / done camp dims, a void one folds.
    LDCampDecor::FAffixMemory Memory;
    const TArray<TPair<FName, FVector>> Centres = {TPair<FName, FVector>(FName(TEXT("camp_a")), FVector(0, 0, 0)), TPair<FName, FVector>(FName(TEXT("camp_b")), FVector(5000, 0, 0))};
    const TArray<TPair<FVector, ELDCampAffix>> SeenFridge = {TPair<FVector, ELDCampAffix>(FVector(4800, 100, 0), ELDCampAffix::Fridge), TPair<FVector, ELDCampAffix>(FVector(100, 0, 0), ELDCampAffix::Overtime)};
    Memory.Observe(7, 1, Centres, SeenFridge, FVector(9000, 9000, 0));
    bGood &= TestTrue(TEXT("Only the Fridge member's nearest camp is remembered"), Memory.Camps.Num() == 1
        && Memory.Camps[0].CampId == FName(TEXT("camp_b")) && !Memory.Camps[0].bCleared);
    Memory.Observe(7, 1, Centres, TConstArrayView<TPair<FVector, ELDCampAffix>>(), FVector(5200, 0, 0));
    bGood &= TestTrue(TEXT("Seen empty from close by, the camp counts as cleared"), Memory.Camps.Num() == 1 && Memory.Camps[0].bCleared);
    TArray<FLDFieldMarkerView> Bounties;
    Bounties.AddDefaulted_GetRef().CampId = TEXT("camp_a");
    Bounties[0].Phase = ELDFieldMarkerPhase::Revealed;
    Bounties.AddDefaulted_GetRef().CampId = TEXT("camp_c");
    Bounties[1].Phase = ELDFieldMarkerPhase::Expired;
    FLDCommissionView Commission;
    Commission.Phase = ELDCommissionPhase::Open;
    Commission.Camps.AddDefaulted_GetRef().CampId = TEXT("camp_d");
    Commission.Camps[0].bDone = true;
    Commission.Camps.AddDefaulted_GetRef().CampId = TEXT("camp_e");
    Commission.Camps[1].bVoid = true;
    TArray<FLDCampDecorPiece> Pieces;
    LDCampDecor::Collect(Memory.Camps, Bounties, &Commission, FLinearColor::Red, FLinearColor::Blue, Pieces);
    bGood &= TestTrue(TEXT("Cold locker (dim), bounty banner (lit) and done commission banner (dim); no expired or void prop"),
        Pieces.Num() == 3 && Pieces[0].Kind == ELDCampDecorKind::ColdLocker && Pieces[0].bDim
        && Pieces[1].Kind == ELDCampDecorKind::Banner && !Pieces[1].bDim && Pieces[1].Tint.Equals(FLinearColor::Red)
        && Pieces[2].Kind == ELDCampDecorKind::Banner && Pieces[2].bDim && Pieces[2].Tint.Equals(FLinearColor::Blue));
    bGood &= TestTrue(TEXT("Each prop stands off its camp centre"), FVector::Dist2D(Pieces[0].AtCm, FVector(5000, 0, 0)) >= LDCampDecor::SideOffsetCm - 1.
        && FVector::Dist2D(Pieces[1].AtCm, FVector::ZeroVector) >= LDCampDecor::SideOffsetCm - 1.);
    Memory.Observe(7, 2, Centres, TConstArrayView<TPair<FVector, ELDCampAffix>>(), FVector(5200, 0, 0));
    bGood &= TestTrue(TEXT("A new segment forgets the affixes"), Memory.Camps.IsEmpty());
    return bGood;
}

// The runtime port of the traversal audit's route grid: on two streets between two squares (a short south one at +Y, a long
// north one at -Y: world -Y is north) the first route takes the south street and the second, kept 400 cm off it past 650 cm
// of either end, the north one; with the north street gone there is no second route. The cell staircase simplifies to the
// street's corners.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChaseRouteGridTest, "Lockdown.Rules.TurfRush.ChaseRouteGrid",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDChaseRouteGridTest::RunTest(const FString&)
{
    const auto Rect = [](double X0, double Y0, double X1, double Y1)
    { return TArray<FVector>{FVector(X0, Y0, 0), FVector(X1, Y0, 0), FVector(X1, Y1, 0), FVector(X0, Y1, 0)}; };
    const FVector A(0, 0, 0), B(6000, 0, 0);
    const auto Build = [&](bool bNorth)
    {
        LDFieldEscort::FRouteGrid Grid;
        Grid.Add(Rect(-200, -1000, 200, 1000));
        Grid.Add(Rect(5800, -1000, 6200, 1000));
        Grid.Add(Rect(200, 200, 5800, 600));
        if (bNorth) { Grid.Add(Rect(200, -1000, 5800, -600)); }
        return Grid;
    };
    TArray<TArray<FVector>> Routes;
    Build(true).Routes(A, B, 2, 400., 650., Routes);
    bool bGood = TestEqual(TEXT("Two streets, two routes"), Routes.Num(), 2);
    if (Routes.Num() == 2)
    {
        bGood &= TestTrue(TEXT("The first route is the short south street"), LDFieldEscort::DistanceToPolylineCm(FVector(3000, 400, 0), Routes[0]) < 300.);
        bGood &= TestTrue(TEXT("The second route is the north street, 400 cm apart past the ends"),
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

    // Walk nodes are whole (cell, layer) identities: sixteen separate low floors under cell (0,0) put the shared plane at its
    // layer 16, and the step from (0,0,16) to the neighbouring (0,1,0) is still a walk (a packed int64 key let them collide).
    LDFieldEscort::FRouteGrid Stacked;
    for (int32 Floor = 0; Floor < 16; ++Floor)
    {
        const double Z = -1000. - 100. * Floor;
        Stacked.Add(TArray<FVector>{FVector(10, 10, Z), FVector(40, 10, Z), FVector(40, 40, Z), FVector(10, 40, Z)});
    }
    Stacked.Add(Rect(10, 10, 40, 90));
    const FVector Low(25, 25, 0), High(25, 75, 0);
    Stacked.Routes(Low, High, 1, 400., 650., Routes);
    bGood &= TestEqual(TEXT("A walk links layer 16 of one cell to layer 0 of its neighbour"), Routes.Num(), 1);
    if (Routes.Num() == 1)
    {
        bGood &= TestTrue(TEXT("The walk goes straight from the stacked cell's plane to its neighbour's"),
            Routes[0].Num() == 2 && Routes[0][0].Equals(Low) && Routes[0].Last().Equals(High));
    }
    return bGood;
}
#endif
