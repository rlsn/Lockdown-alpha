#include "Framework/LDTurfRush.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    FLDTurfRush TurfRules(FAutomationTestBase& Test)
    {
        FLDTurfRush Rules;
        FString Error;
        FLDTurfRushParams Params;
        Params.WinScore = 2;
        Params.DeliverMs = 1500;
        Params.LifeMs = 60000;
        Params.PickupRadiusCm = 150;
        Test.TestTrue(TEXT("Turf Rush begins"), Rules.Begin(Params, {{TEXT("delivery_0"), FVector2D(0, 0), 250}}, Error));
        return Rules;
    }

    FLDTurfBodySample TurfSample(const FGuid& Id, const FVector& Foot, int32 Seat, bool bProtected = false)
    {
        FLDTurfBodySample Row;
        Row.Contender = Id;
        Row.Life = 1;
        Row.FootCm = Foot;
        Row.bAlive = true;
        Row.bProtected = bProtected;
        Row.Seat = Seat;
        return Row;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfDeliveryTest, "Lockdown.Rules.TurfRush.Delivery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfDeliveryTest::RunTest(const FString& Parameters)
{
    FLDTurfRush Rules = TurfRules(*this);
    const FGuid A = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    FString Error;
    Rules.Mint(A, FVector(2000, 0, 0), 1000, Events);
    TestTrue(TEXT("The sprayer carries the emblem, which lives 60 s from its mint"), Rules.IsCarrying(A)
        && Rules.GetEmblems()[0].ExpireAtMs == 61000);
    TestTrue(TEXT("Outside a gate nothing starts"), Rules.Step(1100, {TurfSample(A, FVector(2000, 0, 0), 0)}, Events, Reached, Error)
        && Rules.GetDeliveries().IsEmpty());
    Rules.Step(2000, {TurfSample(A, FVector(100, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("Entering a gate starts the 1.5 s channel"), Rules.GetDeliveries().Contains(A) && Rules.GetDeliveries()[A].DueAtMs == 3500);
    Rules.Interrupt(A, 2500, Events);
    TestFalse(TEXT("A stun interrupt breaks the channel"), Rules.GetDeliveries().Contains(A));
    Rules.Step(2600, {TurfSample(A, FVector(100, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("Still inside, the channel starts again from zero"), Rules.GetDeliveries()[A].DueAtMs == 4100);
    Rules.Step(3000, {TurfSample(A, FVector(400, 0, 0), 0)}, Events, Reached, Error);
    TestFalse(TEXT("Leaving the gate breaks it"), Rules.GetDeliveries().Contains(A));
    Rules.Step(3100, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error);
    Rules.Step(4600, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("Staying through the channel scores one point and spends the emblem"), Rules.GetScore(A) == 1
        && !Rules.IsCarrying(A) && Rules.GetEmblems().IsEmpty() && Rules.GetScores()[A].ReachedAtMs == 4600 && Reached.IsEmpty());
    Rules.Mint(A, FVector(0, 0, 0), 10000, Events);
    Rules.Step(10000, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error);
    Rules.Step(11500, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("The second delivery reaches the winning score"), Rules.GetScore(A) == 2 && Reached.Num() == 1 && Reached[0] == A);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfDeliveryHeldTest, "Lockdown.Rules.TurfRush.DeliveryHeld",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfDeliveryHeldTest::RunTest(const FString& Parameters)
{
    FLDTurfRush Rules = TurfRules(*this);
    const FGuid A = FGuid::NewGuid();
    const FGuid B = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    FString Error;
    Rules.Mint(A, FVector(0, 0, 0), 1000, Events);
    const FLDTurfBodySample Carrier = TurfSample(A, FVector(0, 0, 0), 0);
    Rules.Step(2000, {Carrier}, Events, Reached, Error);
    Rules.Step(2600, {Carrier, TurfSample(B, FVector(100, 0, 0), 1)}, Events, Reached, Error);
    const FLDTurfDelivery* Channel = Rules.GetDeliveries().Find(A);
    TestTrue(TEXT("A rival entering the gate holds the channel at its kept 0.6 s"), Channel && Channel->bHeld && Channel->DueAtMs == 0
        && Channel->KeptMs == 600 && Events.Last().Kind == ELDTurfEventKind::DeliveryHeld);
    Rules.Step(9000, {Carrier, TurfSample(B, FVector(100, 0, 0), 1)}, Events, Reached, Error);
    TestTrue(TEXT("Nothing is delivered while he stays"), Rules.GetScore(A) == 0 && Rules.IsCarrying(A));
    Rules.Step(9100, {Carrier, TurfSample(B, FVector(100, 0, 0), 1, true)}, Events, Reached, Error);
    Channel = Rules.GetDeliveries().Find(A);
    TestTrue(TEXT("A protected rival does not hold it: the read runs on from where it stopped"), Channel && !Channel->bHeld
        && Channel->DueAtMs == 10000 && Events.Last().Kind == ELDTurfEventKind::DeliveryResumed);
    Rules.Step(9500, {Carrier, TurfSample(B, FVector(400, 0, 0), 1)}, Events, Reached, Error);
    Rules.Step(10000, {Carrier, TurfSample(B, FVector(400, 0, 0), 1)}, Events, Reached, Error);
    TestTrue(TEXT("A rival outside the gate does not hold it"), Rules.GetScore(A) == 1);

    Rules.Mint(A, FVector(0, 0, 0), 20000, Events);
    Rules.Step(20000, {Carrier, TurfSample(B, FVector(0, 100, 0), 1)}, Events, Reached, Error);
    Channel = Rules.GetDeliveries().Find(A);
    TestTrue(TEXT("Entering a gate someone already stands in starts a held channel"), Channel && Channel->bHeld && Channel->KeptMs == 0);
    Rules.Step(20500, {Carrier, TurfSample(B, FVector(0, 100, 0), 1)}, Events, Reached, Error);
    Rules.Interrupt(A, 20600, Events);
    TestFalse(TEXT("A stun interrupt still breaks a held channel"), Rules.GetDeliveries().Contains(A));
    Rules.Step(20700, {Carrier}, Events, Reached, Error);
    Rules.Step(22200, {Carrier}, Events, Reached, Error);
    TestTrue(TEXT("Once clear, a fresh channel needs the whole read"), Rules.GetScore(A) == 2 && Reached.Num() == 1);
    Rules.Mint(A, FVector::ZeroVector, 23000, Events);
    Rules.Step(23000, {Carrier}, Events, Reached, Error);
    const auto Other = TurfSample(B, FVector::ZeroVector, 1);
    Rules.Step(24500, {Carrier, Other}, Events, Reached, Error);
    TestTrue(TEXT("A rival arriving at the deadline holds the full read before scoring"),
        Reached.IsEmpty() && Rules.GetDeliveries().FindRef(A).KeptMs == 1500);
    Rules.NoteFoot(A, FVector(251, 0, 0));
    Rules.NoteFoot(A, FVector::ZeroVector);
    Events.Reset();
    Rules.Step(24600, {Carrier, Other}, Events, Reached, Error);
    TestTrue(TEXT("Exit and return while held breaks once, restarts held, never resumes"),
        Events.Num() == 3 && Events[0].Kind == ELDTurfEventKind::DeliveryBroken
        && Events[1].Kind == ELDTurfEventKind::DeliveryStarted && Events[2].Kind == ELDTurfEventKind::DeliveryHeld
        && Rules.GetDeliveries().FindRef(A).KeptMs == 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfDropTest, "Lockdown.Rules.TurfRush.DropAndPickup",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfDropTest::RunTest(const FString& Parameters)
{
    FLDTurfRush Rules = TurfRules(*this);
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid(), C = FGuid::NewGuid(), D = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    FString Error;
    const FVector Spot(5000, 0, 0);
    Rules.Mint(A, Spot, 1000, Events);
    Rules.Drop(A, Spot, 2000, Events);
    TestTrue(TEXT("Death drops the emblem where he fell and keeps its mint expiry"), !Rules.IsCarrying(A) && Rules.GetEmblems().Num() == 1
        && Rules.GetEmblems()[0].ExpireAtMs == 61000 && !Rules.GetEmblems()[0].IsCarried());
    Rules.Step(2100, {TurfSample(B, Spot + FVector(120, 0, 0), 3), TurfSample(C, Spot + FVector(0, 120, 0), 1),
        TurfSample(D, Spot + FVector(10, 0, 0), 0, true)}, Events, Reached, Error);
    TestFalse(TEXT("A protected body never picks up"), Rules.IsCarrying(D));
    TestTrue(TEXT("Equal distance: the lower seat picks it up"), Rules.IsCarrying(C) && !Rules.IsCarrying(B));
    Rules.Drop(C, Spot, 3000, Events);
    Rules.Step(61000, {TurfSample(B, Spot, 3)}, Events, Reached, Error);
    TestTrue(TEXT("Lying on the ground, it still vanishes at its mint expiry"), !Rules.HasEmblem() && !Rules.IsCarrying(B));
    return true;
}

// 掏兜 (strength milestone): a knocked-down emblem falls at the carrier's feet and he cannot take it back before the regrab
// lockout ends; anyone else can.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfKnockTest, "Lockdown.Rules.TurfRush.MilestoneKnock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfKnockTest::RunTest(const FString& Parameters)
{
    FLDTurfRush Rules = TurfRules(*this);
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    FString Error;
    const FVector Spot(5000, 0, 0);
    Rules.Mint(A, Spot, 1000, Events);
    TestFalse(TEXT("A knock on a body without an emblem does nothing"), Rules.Knock(B, Spot, 1500, 1500, Events));
    TestTrue(TEXT("A knock drops the carried emblem"), Rules.Knock(A, Spot, 2000, 1500, Events) && !Rules.IsCarrying(A)
        && Rules.GetEmblems().Num() == 1 && Rules.GetEmblems()[0].PositionCm.Equals(Spot));
    Rules.Step(2100, {TurfSample(A, Spot, 0)}, Events, Reached, Error);
    TestFalse(TEXT("The knocked carrier cannot take it back during the lockout"), Rules.IsCarrying(A));
    Rules.Step(3500, {TurfSample(A, Spot, 0)}, Events, Reached, Error);
    TestTrue(TEXT("After the lockout he can"), Rules.IsCarrying(A));
    Rules.Knock(A, Spot, 4000, 1500, Events);
    Rules.Step(4100, {TurfSample(A, Spot, 0), TurfSample(B, Spot + FVector(50, 0, 0), 1)}, Events, Reached, Error);
    TestTrue(TEXT("Another contender picks it up at once"), Rules.IsCarrying(B) && !Rules.IsCarrying(A));

    // The knocked carrier's lock outlasts a hand-off: B picks the emblem up and dies with it inside A's lockout, and A
    // still cannot take it before his own instant.
    FLDTurfRush Handoff = TurfRules(*this);
    Handoff.Mint(A, Spot, 1000, Events);
    Handoff.Knock(A, Spot, 2000, 1500, Events);
    Handoff.Step(2100, {TurfSample(B, Spot, 1)}, Events, Reached, Error);
    TestTrue(TEXT("B picks up the knocked emblem"), Handoff.IsCarrying(B));
    Handoff.Drop(B, Spot, 2200, Events);
    Handoff.Step(2300, {TurfSample(A, Spot, 0)}, Events, Reached, Error);
    TestFalse(TEXT("A is still locked out after the hand-off and drop"), Handoff.IsCarrying(A));
    Handoff.Step(3500, {TurfSample(A, Spot, 0)}, Events, Reached, Error);
    TestTrue(TEXT("A's lock ends at its own instant"), Handoff.IsCarrying(A));
    return true;
}

// The emblem's life runs while carried too: at its expiry it vanishes from the carrier's hands, and a delivery channel due
// after it never lands.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfExpiryTest, "Lockdown.Rules.TurfRush.CarriedExpiry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfExpiryTest::RunTest(const FString& Parameters)
{
    FLDTurfRush Rules = TurfRules(*this);
    const FGuid A = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    FString Error;
    Rules.Mint(A, FVector(0, 0, 0), 0, Events);
    Rules.Step(59000, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("The channel would land after the expiry"), Rules.GetDeliveries().Contains(A) && Rules.GetDeliveries()[A].DueAtMs == 60500);
    Events.Reset();
    TestTrue(TEXT("Step"), Rules.Step(60000, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error));
    TestTrue(TEXT("The carried emblem expires and takes the channel with it"), !Rules.HasEmblem() && !Rules.IsCarrying(A)
        && Rules.GetDeliveries().IsEmpty() && Rules.GetScore(A) == 0);
    TestTrue(TEXT("The expiry is announced for its carrier"), Events.ContainsByPredicate([&A](const FLDTurfEvent& Event)
        { return Event.Kind == ELDTurfEventKind::Expired && Event.Contender == A; }));
    Rules.Mint(A, FVector::ZeroVector, 61000, Events);
    Rules.Step(119500, {TurfSample(A, FVector::ZeroVector, 0)}, Events, Reached, Error);
    Events.Reset();
    Rules.Step(121000, {TurfSample(A, FVector::ZeroVector, 0)}, Events, Reached, Error);
    TestTrue(TEXT("Expiry wins at the exact delivery deadline"), Events.Num() == 1
        && Events[0].Kind == ELDTurfEventKind::Expired && Rules.GetScore(A) == 0 && !Rules.HasEmblem());
    return true;
}

// 跑没影 (agility top tier): the carrier's public marker shows where he stood the ghost delay ago, his pickup spot until he
// has carried that long; without the tier it is his live foot. The trail keeps only what the delay needs.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfGhostMarkerTest, "Lockdown.Rules.TurfRush.GhostMarker",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfGhostMarkerTest::RunTest(const FString& Parameters)
{
    constexpr int64 GhostMs = 4000, StepMs = 500;
    LDTurfRush::FCarrierTrail Trail;
    const auto FootAt = [](int64 AtMs) { return FVector(double(AtMs) / 5., 0., 0.); };
    for (int64 AtMs = 0; AtMs <= 2000; AtMs += StepMs) { LDTurfRush::RecordTrail(Trail, AtMs, FootAt(AtMs), GhostMs); }
    TestTrue(TEXT("Before the delay has passed the marker stays on the pickup spot"),
        LDTurfRush::MarkerFoot(&Trail, FootAt(2000), true).Equals(FootAt(0)));
    for (int64 AtMs = 2500; AtMs <= 10000; AtMs += StepMs) { LDTurfRush::RecordTrail(Trail, AtMs, FootAt(AtMs), GhostMs); }
    TestTrue(TEXT("The marker shows where he stood the delay ago"),
        LDTurfRush::MarkerFoot(&Trail, FootAt(10000), true).Equals(FootAt(10000 - GhostMs)));
    TestTrue(TEXT("Without the tier the marker is the live foot"), LDTurfRush::MarkerFoot(&Trail, FootAt(10000), false).Equals(FootAt(10000)));
    TestTrue(TEXT("A carrier without a trail shows his live foot"), LDTurfRush::MarkerFoot(nullptr, FootAt(10000), true).Equals(FootAt(10000)));
    TestEqual(TEXT("The trail keeps one sample at the delay and the ones after it"), Trail.Num(), int32(GhostMs / StepMs) + 1);

    // A carrier knocked off one emblem who picks up another in the same step starts that carry's trail at its pickup;
    // the same emblem changing hands starts over too.
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    int64 NowMs = 0;
    const auto FootOf = [&](const FGuid& Id) { return FootAt(NowMs) + (Id == B ? FVector(0., 1000., 0.) : FVector::ZeroVector); };
    FLDEmblem One, Two;
    One.Serial = 1;
    One.Carrier = A;
    Two.Serial = 2;
    LDTurfRush::FEmblemTrails Trails;
    for (NowMs = 0; NowMs <= 10000; NowMs += StepMs) { LDTurfRush::RecordTrails(Trails, TArray<FLDEmblem>{One, Two}, FootOf, NowMs, GhostMs); }
    One.Carrier.Invalidate();
    Two.Carrier = A;
    NowMs = 10500;
    LDTurfRush::RecordTrails(Trails, TArray<FLDEmblem>{One, Two}, FootOf, NowMs, GhostMs);
    const LDTurfRush::FEmblemTrail* Swapped = Trails.Find(2);
    TestTrue(TEXT("The new emblem's marker sits at its pickup, not on the lost emblem's trail"), Swapped
        && LDTurfRush::MarkerFoot(&Swapped->Feet, FootOf(A), true).Equals(FootAt(10500)));
    TestNull(TEXT("The emblem no one carries keeps no trail"), Trails.Find(1));
    Two.Carrier = B;
    NowMs = 11000;
    LDTurfRush::RecordTrails(Trails, TArray<FLDEmblem>{One, Two}, FootOf, NowMs, GhostMs);
    const LDTurfRush::FEmblemTrail* Handed = Trails.Find(2);
    TestTrue(TEXT("An emblem that changed hands starts over at its new carrier"), Handed && Handed->Carrier == B
        && LDTurfRush::MarkerFoot(&Handed->Feet, FootOf(B), true).Equals(FootOf(B)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfJudgementTest, "Lockdown.Rules.TurfRush.Judgement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfJudgementTest::RunTest(const FString& Parameters)
{
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid(), C = FGuid::NewGuid();
    TestTrue(TEXT("Timeout: score first"), FLDTurfRush::ResolveTimeout({{A, 2, 900, 0}, {B, 1, 100, 3}}) == A);
    TestTrue(TEXT("Timeout: then the earlier arrival at that score"), FLDTurfRush::ResolveTimeout({{A, 1, 900, 3}, {B, 1, 800, 0}}) == B);
    TestTrue(TEXT("Timeout: then completed sprays"), FLDTurfRush::ResolveTimeout({{A, 1, 800, 1}, {C, 1, 800, 2}}) == C);
    TestFalse(TEXT("Timeout: a full tie has no champion"), FLDTurfRush::ResolveTimeout({{A, 1, 800, 2}, {B, 1, 800, 2}}).IsValid());
    TestFalse(TEXT("Timeout: nobody delivered, no champion"), FLDTurfRush::ResolveTimeout({{A, 0, 0, 3}, {B, 0, 0, 0}}).IsValid());
    // The winner moment names the criterion the closest rival reached before falling behind.
    TestEqual(TEXT("Timeout decided by score"), FLDTurfRush::TimeoutDecidingCriterion({{A, 2, 900, 0}, {B, 1, 100, 3}}, A), 0);
    TestEqual(TEXT("Timeout decided by the earlier arrival"),
        FLDTurfRush::TimeoutDecidingCriterion({{A, 1, 900, 3}, {B, 1, 800, 0}, {C, 0, 0, 3}}, B), 1);
    TestEqual(TEXT("Timeout decided by completed sprays"), FLDTurfRush::TimeoutDecidingCriterion({{A, 1, 800, 1}, {C, 1, 800, 2}}, C), 2);
    TestEqual(TEXT("A lone scorer is decided by score"), FLDTurfRush::TimeoutDecidingCriterion({{A, 1, 800, 0}}, A), 0);
    TestEqual(TEXT("A winner without a row has no criterion"), FLDTurfRush::TimeoutDecidingCriterion({{A, 1, 800, 0}}, B), -1);
    return true;
}
#endif
