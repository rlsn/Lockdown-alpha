#include "Framework/LDTurfRush.h"
#include "Framework/LDCaptureTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "UI/LDResultReport.h"
#include "UI/LDTerms.h"
#include "LDTestApprovedFixture.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfDeliveryKeepTest, "Lockdown.Rules.TurfRush.DeliveryKeep",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfDeliveryKeepTest::RunTest(const FString& Parameters)
{
    // 交章防穿圈: a read starts only inside the gate, then holds while the foot slides up to GateKeepCm past the rim.
    FLDTurfRush Rules = TurfRules(*this);
    const FGuid A = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    FString Error;
    const double Rim = 250.;
    Rules.Mint(A, FVector(2000, 0, 0), 1000, Events);
    Rules.Step(1100, {TurfSample(A, FVector(Rim + 10, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("Just outside the rim no read starts"), Rules.GetDeliveries().IsEmpty());
    Rules.Step(1200, {TurfSample(A, FVector(Rim - 10, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("Inside the rim the read starts"), Rules.GetDeliveries().Contains(A));
    Rules.NoteFoot(A, FVector(-(Rim + 1), 0, 0), 0);
    Rules.Step(1500, {TurfSample(A, FVector(Rim + LDTurfRush::GateKeepCm - 1, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("A slide 1 cm past the rim (the playtest's 306 ms overshoot) keeps the read"), Rules.GetDeliveries().Contains(A)
        && Rules.GetDeliveries()[A].DueAtMs == 2700);
    Rules.Step(2700, {TurfSample(A, FVector(Rim + 20, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("Finishing within the keep tolerance delivers"), Rules.GetScore(A) == 1);
    Rules.Mint(A, FVector::ZeroVector, 5000, Events);
    Rules.Step(5000, {TurfSample(A, FVector::ZeroVector, 0)}, Events, Reached, Error);
    Rules.Step(5200, {TurfSample(A, FVector(Rim + LDTurfRush::GateKeepCm + 1, 0, 0), 0)}, Events, Reached, Error);
    TestFalse(TEXT("Beyond the keep tolerance the read breaks"), Rules.GetDeliveries().Contains(A));
    // The tolerance forgives only his own momentum: a knockback or pull that lands during the read (PushSerial moves on)
    // breaks it at the true rim.
    Rules.Step(5300, {TurfSample(A, FVector::ZeroVector, 0)}, Events, Reached, Error);
    FLDTurfBodySample Pushed = TurfSample(A, FVector(Rim + 1, 0, 0), 0);
    Pushed.PushSerial = 1;
    Rules.NoteFoot(A, Pushed.FootCm, Pushed.PushSerial);
    Rules.Step(5400, {Pushed}, Events, Reached, Error);
    TestFalse(TEXT("A push 1 cm past the rim breaks the read"), Rules.GetDeliveries().Contains(A));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfPickupFloorTest, "Lockdown.Rules.TurfRush.PickupFloor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfPickupFloorTest::RunTest(const FString& Parameters)
{
    // SHOWDOWN.EmblemPickupFloorSec: a new hand on a nearly spent dropped emblem gets the floor, once per contender per emblem.
    FLDTurfRush Rules;
    FString Error;
    FLDTurfRushParams Params;
    Params.WinScore = 2;
    Params.DeliverMs = 1500;
    Params.LifeMs = 60000;
    Params.PickupRadiusCm = 150;
    Params.PickupFloorMs = 15000;
    TestTrue(TEXT("Turf Rush begins"), Rules.Begin(Params, {{TEXT("delivery_0"), FVector2D(0, 0), 250}}, Error));
    const FGuid A = FGuid::NewGuid();
    const FGuid B = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    const FVector Far(5000, 0, 0);
    Rules.Mint(A, Far, 0, Events);
    Rules.Drop(A, Far, 55000, Events);
    Rules.Step(55000, {TurfSample(B, Far, 1)}, Events, Reached, Error);
    TestTrue(TEXT("Picking it up with 5 s left tops it up to 15 s"), Rules.IsCarrying(B) && Rules.GetEmblems()[0].ExpireAtMs == 70000);
    Rules.Drop(B, Far, 60000, Events);
    Rules.Step(60000, {TurfSample(A, Far, 0)}, Events, Reached, Error);
    TestTrue(TEXT("The first hand picking it back up gets his own floor"), Rules.IsCarrying(A) && Rules.GetEmblems()[0].ExpireAtMs == 75000);
    Rules.Drop(A, Far, 66000, Events);
    Rules.Step(66000, {TurfSample(B, Far, 1)}, Events, Reached, Error);
    TestTrue(TEXT("Each contender takes it once per emblem: no endless trading"), Rules.IsCarrying(B) && Rules.GetEmblems()[0].ExpireAtMs == 75000);
    Rules.Drop(B, Far, 70000, Events);
    Rules.Step(70000, {TurfSample(A, Far, 0)}, Events, Reached, Error);
    TestTrue(TEXT("Nor for the other one"), Rules.IsCarrying(A) && Rules.GetEmblems()[0].ExpireAtMs == 75000);
    Rules.Mint(B, Far + FVector(0, 3000, 0), 71000, Events);
    Rules.Drop(B, Far + FVector(0, 3000, 0), 72000, Events);
    Rules.Step(72000, {TurfSample(A, Far, 0), TurfSample(B, Far + FVector(0, 3000, 0), 1)}, Events, Reached, Error);
    TestTrue(TEXT("Plenty of life left keeps the expiry as it was"), Rules.IsCarrying(B) && Rules.FindCarried(B)->ExpireAtMs == 131000);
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
    Rules.NoteFoot(A, FVector(250 + LDTurfRush::GateKeepCm + 1, 0, 0), 0);
    Rules.NoteFoot(A, FVector::ZeroVector, 0);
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

// The emblem's life runs while carried too: at its expiry it vanishes from the carrier's hands, even as he steps into a gate at
// that instant (the expiry comes first, no read starts). Only a read already running holds the life still (交章读条停表): a
// channel due after the old expiry lands.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfExpiryTest, "Lockdown.Rules.TurfRush.CarriedExpiry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfExpiryTest::RunTest(const FString& Parameters)
{
    FLDTurfRush Rules = TurfRules(*this);
    const FGuid A = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    FString Error;
    const FVector Street(2000, 0, 0);
    Rules.Mint(A, Street, 0, Events);
    Rules.Step(59000, {TurfSample(A, Street, 0)}, Events, Reached, Error);
    TestTrue(TEXT("Carried outside a gate the life runs"), Rules.GetDeliveries().IsEmpty() && Rules.GetEmblems()[0].ExpireAtMs == 60000);
    Events.Reset();
    TestTrue(TEXT("Step"), Rules.Step(60000, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error));
    TestTrue(TEXT("The carried emblem expires as he steps into the gate: no read starts"), !Rules.HasEmblem() && !Rules.IsCarrying(A)
        && Rules.GetDeliveries().IsEmpty() && Rules.GetScore(A) == 0 && !Events.ContainsByPredicate([](const FLDTurfEvent& Event)
        { return Event.Kind == ELDTurfEventKind::DeliveryStarted; }));
    TestTrue(TEXT("The expiry is announced for its carrier"), Events.ContainsByPredicate([&A](const FLDTurfEvent& Event)
        { return Event.Kind == ELDTurfEventKind::Expired && Event.Contender == A; }));
    Rules.Mint(A, FVector::ZeroVector, 61000, Events);
    Rules.Step(119500, {TurfSample(A, FVector::ZeroVector, 0)}, Events, Reached, Error);
    TestTrue(TEXT("The channel would land after the old expiry"), Rules.GetDeliveries().FindRef(A).DueAtMs == 121000
        && Rules.GetEmblems()[0].ExpireAtMs == 121000);
    Events.Reset();
    Rules.Step(121000, {TurfSample(A, FVector::ZeroVector, 0)}, Events, Reached, Error);
    TestTrue(TEXT("A read running at the expiry instant held the life still: it lands at its deadline"), Events.Num() == 1
        && Events[0].Kind == ELDTurfEventKind::Delivered && Rules.GetScore(A) == 1 && !Rules.HasEmblem());
    return true;
}

// 交章读条停表 (APP_SPEC §2.2): while the carrier reads at a gate, held by a rival or not, his emblem's life stands still (each
// boundary moves its expiry on by the time since the last, so the public countdown holds); once the read ends the rest runs
// on. Overheat burns nothing during the read.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfReadFreezesLifeTest, "Lockdown.Rules.TurfRush.ReadFreezesLife",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfReadFreezesLifeTest::RunTest(const FString& Parameters)
{
    const auto Begin = [this]()
    {
        FLDTurfRush Rules;
        FString Why;
        FLDTurfRushParams Params;
        Params.WinScore = 2;
        Params.DeliverMs = 2500;
        Params.LifeMs = 60000;
        Params.PickupRadiusCm = 150;
        TestTrue(TEXT("Turf Rush begins with a 2.5 s read"), Rules.Begin(Params, {{TEXT("delivery_0"), FVector2D(0, 0), 250}}, Why));
        return Rules;
    };
    const auto Expired = [](const TArray<FLDTurfEvent>& Events)
    { return Events.ContainsByPredicate([](const FLDTurfEvent& Event) { return Event.Kind == ELDTurfEventKind::Expired; }); };
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    const FVector Street(2000, 0, 0), Gate(0, 0, 0), Out(400, 0, 0);
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    FString Error;

    // 0.5 s of life left as he enters the gate, a 2.5 s read: it lands, the countdown holding at 0.5 s all the way.
    FLDTurfRush Rules = Begin();
    Rules.Mint(A, Street, 0, Events);
    Rules.Step(59000, {TurfSample(A, Street, 0)}, Events, Reached, Error);
    Rules.Step(59500, {TurfSample(A, Gate, 0)}, Events, Reached, Error);
    TestTrue(TEXT("The read starts with 0.5 s of life left"), Rules.GetDeliveries().FindRef(A).DueAtMs == 62000
        && Rules.GetEmblems()[0].ExpireAtMs == 60000);
    Events.Reset();
    bool bSteady = true, bUnburnt = true;
    for (int64 AtMs = 59600; AtMs < 62000; AtMs += 100)
    {
        Rules.Step(AtMs, {TurfSample(A, Gate, 0)}, Events, Reached, Error);
        bSteady &= Rules.HasEmblem() && Rules.GetEmblems()[0].ExpireAtMs - AtMs == 500 && Rules.GetFrozenMs() == 100;
        // Overheated at the gate: the burn after the boundary takes nothing of a life the read holds still.
        bUnburnt &= Rules.BurnLife(A, 1000, AtMs) && Rules.HasEmblem() && Rules.GetEmblems()[0].ExpireAtMs - AtMs == 500;
    }
    TestTrue(TEXT("Through the read the life left holds at 0.5 s"), bSteady);
    TestTrue(TEXT("Overheat burns nothing during the read"), bUnburnt);
    Rules.Step(62000, {TurfSample(A, Gate, 0)}, Events, Reached, Error);
    TestTrue(TEXT("0.5 s left + a 2.5 s read: delivered, never expired"), Rules.GetScore(A) == 1 && !Rules.HasEmblem() && !Expired(Events)
        && Rules.GetWaves().Last().End == ELDTurfWaveEnd::Delivered);

    // Leaving the gate mid-read: the rest of the life runs on from where it stood, and runs out.
    FLDTurfRush Gone = Begin();
    Gone.Mint(A, Street, 0, Events);
    Gone.Step(59000, {TurfSample(A, Street, 0)}, Events, Reached, Error);
    Gone.Step(59500, {TurfSample(A, Gate, 0)}, Events, Reached, Error);
    Gone.Step(60500, {TurfSample(A, Gate, 0)}, Events, Reached, Error);
    TestTrue(TEXT("A second into the read 0.5 s is still left"), Gone.GetEmblems()[0].ExpireAtMs == 61000);
    Events.Reset();
    Gone.Step(60600, {TurfSample(A, Out, 0)}, Events, Reached, Error);
    TestTrue(TEXT("Out of the gate the read breaks and the life runs again: 0.4 s left"), !Gone.GetDeliveries().Contains(A)
        && Gone.GetEmblems()[0].ExpireAtMs == 61000 && Gone.GetFrozenMs() == 0 && Events.ContainsByPredicate([](const FLDTurfEvent& Event)
        { return Event.Kind == ELDTurfEventKind::DeliveryBroken; }));
    Gone.Step(60999, {TurfSample(A, Out, 0)}, Events, Reached, Error);
    TestTrue(TEXT("Still carried a millisecond before"), Gone.IsCarrying(A) && !Expired(Events));
    Gone.Step(61000, {TurfSample(A, Out, 0)}, Events, Reached, Error);
    TestTrue(TEXT("It expires when the rest runs out"), !Gone.HasEmblem() && Expired(Events) && Gone.GetScore(A) == 0
        && Gone.GetWaves().Last().End == ELDTurfWaveEnd::Expired);
    // A stun break between boundaries: that time runs, and the read he starts again holds the life still once more.
    FLDTurfRush Stunned = Begin();
    Stunned.Mint(A, Street, 0, Events);
    Stunned.Step(59000, {TurfSample(A, Street, 0)}, Events, Reached, Error);
    Stunned.Step(59500, {TurfSample(A, Gate, 0)}, Events, Reached, Error);
    Stunned.Interrupt(A, 59550, Events);
    Stunned.Step(59600, {TurfSample(A, Gate, 0)}, Events, Reached, Error);
    TestTrue(TEXT("Broken by a stun, the time up to the next boundary runs (0.4 s left) and a new read starts"),
        Stunned.GetEmblems()[0].ExpireAtMs == 60000 && Stunned.GetDeliveries().FindRef(A).StartedAtMs == 59600);
    Stunned.Step(60600, {TurfSample(A, Gate, 0)}, Events, Reached, Error);
    TestTrue(TEXT("The new read holds the 0.4 s still"), Stunned.GetEmblems()[0].ExpireAtMs - 60600 == 400);

    // Held by a rival in the gate: no expiry however long he stands there; once clear the read resumes and lands.
    FLDTurfRush Held = Begin();
    Held.Mint(A, Street, 0, Events);
    Held.Step(59000, {TurfSample(A, Street, 0)}, Events, Reached, Error);
    Held.Step(59500, {TurfSample(A, Gate, 0)}, Events, Reached, Error);
    Events.Reset();
    Held.Step(59600, {TurfSample(A, Gate, 0), TurfSample(B, FVector(100, 0, 0), 1)}, Events, Reached, Error);
    TestTrue(TEXT("The rival holds the read"), Held.GetDeliveries().FindRef(A).bHeld && Held.GetDeliveries().FindRef(A).KeptMs == 100);
    bool bHeldSteady = true;
    for (int64 AtMs = 60600; AtMs <= 89600; AtMs += 1000)
    {
        Held.Step(AtMs, {TurfSample(A, Gate, 0), TurfSample(B, FVector(100, 0, 0), 1)}, Events, Reached, Error);
        bHeldSteady &= Held.IsCarrying(A) && Held.GetEmblems()[0].ExpireAtMs - AtMs == 500;
    }
    TestTrue(TEXT("Held for 30 s, the emblem never expires and keeps its 0.5 s"), bHeldSteady && !Expired(Events));
    Held.Step(90000, {TurfSample(A, Gate, 0), TurfSample(B, Out, 1)}, Events, Reached, Error);
    TestTrue(TEXT("Once clear the read resumes from its kept 0.1 s"), Held.GetDeliveries().FindRef(A).DueAtMs == 92400);
    Held.Step(92400, {TurfSample(A, Gate, 0), TurfSample(B, Out, 1)}, Events, Reached, Error);
    TestTrue(TEXT("The held read lands"), Held.GetScore(A) == 1 && !Held.HasEmblem() && !Expired(Events));
    return true;
}

// TURF.DeliverKillAdvanceSec: a reading carrier who kills a rival standing in his gate, or knocks one out of it, gains part of
// his read at once: a held read keeps that much more (at most the whole read), a running one lands that much earlier, and a
// whole read delivers at the next boundary once nobody holds the gate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfDeliveryAdvanceTest, "Lockdown.Rules.TurfRush.DeliveryAdvance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfDeliveryAdvanceTest::RunTest(const FString& Parameters)
{
    constexpr int64 AdvanceMs = 800;
    FLDTurfRush Rules = TurfRules(*this);
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    FString Error;
    const FLDTurfBodySample Carrier = TurfSample(A, FVector::ZeroVector, 0);
    const FLDTurfBodySample Blocker = TurfSample(B, FVector(100, 0, 0), 1);
    const FLDTurfBodySample Outside = TurfSample(B, FVector(400, 0, 0), 1);
    TestFalse(TEXT("Without a read nothing advances"), Rules.AdvanceDelivery(A, AdvanceMs, 0));

    // Held: the kill of the blocker in the gate adds 0.8 s to the kept read.
    Rules.Mint(A, FVector::ZeroVector, 1000, Events);
    Rules.Step(2000, {Carrier}, Events, Reached, Error);
    Rules.Step(2100, {Carrier, Blocker}, Events, Reached, Error);
    TestTrue(TEXT("The blocker holds the read at its kept 0.1 s"), Rules.GetDeliveries().FindRef(A).bHeld
        && Rules.GetDeliveries().FindRef(A).KeptMs == 100);
    TestTrue(TEXT("Killing the blocker adds 0.8 s to the held read"), Rules.AdvanceDelivery(A, AdvanceMs, 2200)
        && Rules.GetDeliveries().FindRef(A).bHeld && Rules.GetDeliveries().FindRef(A).KeptMs == 900
        && Rules.GetDeliveries().FindRef(A).DueAtMs == 0);
    Rules.Step(2200, {Carrier}, Events, Reached, Error);
    TestTrue(TEXT("With the blocker gone the read resumes from 0.9 s"), !Rules.GetDeliveries().FindRef(A).bHeld
        && Rules.GetDeliveries().FindRef(A).DueAtMs == 2800 && Rules.GetScore(A) == 0);
    Rules.Step(2300, {Carrier, Blocker}, Events, Reached, Error);
    TestTrue(TEXT("Another blocker holds it at 1.0 s; an advance fills it to the whole read, never past it"),
        Rules.GetDeliveries().FindRef(A).KeptMs == 1000 && Rules.AdvanceDelivery(A, AdvanceMs, 2400)
        && Rules.GetDeliveries().FindRef(A).KeptMs == 1500);
    Rules.Step(2400, {Carrier, Blocker}, Events, Reached, Error);
    TestTrue(TEXT("A whole read still waits while a blocker stands in the gate"), Rules.GetScore(A) == 0 && Rules.IsCarrying(A));
    Events.Reset();
    Rules.Step(2500, {Carrier, Outside}, Events, Reached, Error);
    TestTrue(TEXT("Once the gate is clear the whole read delivers at once"), Rules.GetScore(A) == 1 && !Rules.HasEmblem()
        && Events.ContainsByPredicate([](const FLDTurfEvent& Event) { return Event.Kind == ELDTurfEventKind::Delivered; }));

    // Running: knocking a rival out of the gate lands the read 0.8 s earlier.
    Rules.Mint(A, FVector::ZeroVector, 10000, Events);
    Rules.Step(10000, {Carrier}, Events, Reached, Error);
    TestTrue(TEXT("The knockout lands the running read 0.8 s earlier"), Rules.AdvanceDelivery(A, AdvanceMs, 10100)
        && !Rules.GetDeliveries().FindRef(A).bHeld && Rules.GetDeliveries().FindRef(A).DueAtMs == 10700);
    Rules.Step(10700, {Carrier, Outside}, Events, Reached, Error);
    TestTrue(TEXT("It delivers at its earlier deadline"), Rules.GetScore(A) == 2 && Reached.Num() == 1 && Reached[0] == A);
    Rules.Mint(A, FVector::ZeroVector, 20000, Events);
    Rules.Step(20000, {Carrier}, Events, Reached, Error);
    TestTrue(TEXT("An advance past the whole read lands it now, never earlier"), Rules.AdvanceDelivery(A, AdvanceMs, 21000)
        && Rules.GetDeliveries().FindRef(A).DueAtMs == 21000);
    Rules.Step(21000, {Carrier, Outside}, Events, Reached, Error);
    TestTrue(TEXT("With nobody in the gate it delivers at that boundary"), Rules.GetScore(A) == 3 && !Rules.HasEmblem());

    Rules.Mint(A, FVector::ZeroVector, 30000, Events);
    Rules.Step(30000, {Carrier}, Events, Reached, Error);
    Rules.NoteFoot(A, FVector(400, 0, 0), 0);
    TestFalse(TEXT("A read whose carrier left the gate does not advance"), Rules.AdvanceDelivery(A, AdvanceMs, 30100));
    return true;
}

// SHOWDOWN.RespawnGate*: while an emblem lies within the threat distance of a gate, or a carrier reads at it, the final
// respawns horizontally nearer the gate than the guard distance are not offered; at least the keep count, the farthest, always
// are.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfRespawnGateGuardTest, "Lockdown.Rules.TurfRush.RespawnGateGuard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfRespawnGateGuardTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    const auto GateCm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
    const double ThreatCm = GateCm(P.ShowdownRespawnGateThreatCm), GuardCm = GateCm(P.ShowdownRespawnGateGuardCm);
    const int32 KeepCount = int32(P.ShowdownRespawnGateKeepCount);
    if (!TestTrue(TEXT("The approved threat reaches past the guard, which keeps at least two respawns"),
        ThreatCm > GuardCm && GuardCm > 0 && KeepCount >= 2 && KeepCount < 5)) { return false; }
    const TArray<FLDTurfGate> Gates = {{TEXT("final_delivery_0"), FVector2D(0, 0), 250}};
    // The route runs from the turf in the north (world -Y) down to the gate; the last two respawns stand inside the guard,
    // the fourth high above the street (only the horizontal distance counts).
    const TArray<FVector> Respawns = {FVector(0, -(ThreatCm + 2000), 0), FVector(0, -(GuardCm + 2400), 0),
        FVector(300, -(GuardCm + 100), 0), FVector(0, -GuardCm * .68, 2 * GuardCm), FVector(0, -GuardCm * .43, 0)};
    const auto Offered = [&](const TArray<FVector>& EmblemsCm, const TArray<FName>& Reading)
    {
        TArray<FVector2D> Threatened;
        LDTurfRush::ThreatenedGates(Gates, EmblemsCm, Reading, ThreatCm, Threatened);
        TArray<int32> Kept;
        LDTurfRush::GuardRespawns(Respawns, Threatened, GuardCm, KeepCount, Kept);
        return Kept;
    };
    const TArray<int32> Everyone = {0, 1, 2, 3, 4}, Clear = {0, 1, 2};
    TestTrue(TEXT("No emblem: every respawn is offered"), Offered({}, {}) == Everyone);
    TestTrue(TEXT("An emblem just inside the threat distance drops the respawns inside the guard"),
        Offered({FVector(0, -(ThreatCm - 100), 0)}, {}) == Clear);
    TestTrue(TEXT("An emblem just beyond the threat distance guards nothing"), Offered({FVector(0, -(ThreatCm + 100), 0)}, {}) == Everyone);
    TestTrue(TEXT("A carrier reading at the gate guards it wherever the emblem is reported"),
        Offered({FVector(0, -(ThreatCm + 100), 0)}, {FName(TEXT("final_delivery_0"))}) == Clear);
    TestTrue(TEXT("Another gate's read guards nothing here"), Offered({}, {FName(TEXT("final_delivery_9"))}) == Everyone);

    // Only one respawn clear of the guard: the keep count's farthest stay offered, in route order.
    const TArray<FVector> Crowded = {FVector(0, -(GuardCm + 500), 0), FVector(0, -GuardCm * .9, 0), FVector(0, -GuardCm * .5, 0),
        FVector(0, -GuardCm * .3, 0), FVector(0, -GuardCm * .8, 0)};
    const TArray<FVector2D> GateUnderThreat = {FVector2D(0, 0)};
    TArray<int32> Kept;
    LDTurfRush::GuardRespawns(Crowded, GateUnderThreat, GuardCm, KeepCount, Kept);
    TestTrue(TEXT("Too few clear: the farthest keep-count respawns stay"), Kept.Num() == KeepCount && Kept[0] == 0 && Kept[1] == 1);
    LDTurfRush::GuardRespawns(Crowded, GateUnderThreat, GuardCm, 3, Kept);
    TestTrue(TEXT("A larger keep count adds the next farthest, listed in route order"), Kept == TArray<int32>({0, 1, 4}));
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

// P3-E: the authority records every wave's story (who sprayed it, how it changed hands, how it ended) and freezes it once with
// the result; contenders become their roster seats.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfWaveRecordTest, "Lockdown.Rules.TurfRush.WaveRecord",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfWaveRecordTest::RunTest(const FString& Parameters)
{
    FLDTurfRush Rules = TurfRules(*this);
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid(), C = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    FString Error;
    const FVector Spot(5000, 0, 0), Gate(0, 0, 0);
    // Wave 1: A sprays and is shot down; B picks it up and delivers it.
    Rules.Mint(A, Spot, 1000, Events);
    Rules.Drop(A, Spot, 2000, Events);
    Rules.Step(2100, {TurfSample(B, Spot, 1)}, Events, Reached, Error);
    Rules.Step(3000, {TurfSample(B, Gate, 1)}, Events, Reached, Error);
    Rules.Step(4500, {TurfSample(B, Gate, 1)}, Events, Reached, Error);
    const FLDTurfWave* Shot = Rules.GetWaves().IsValidIndex(0) ? &Rules.GetWaves()[0] : nullptr;
    TestTrue(TEXT("A wave shot from its sprayer and delivered by another records one hand change by 击落"), Shot
        && Shot->Sprayer == A && Shot->HandChanges == 1 && Shot->FirstLoss == ELDTurfLoss::Shot && Shot->FirstLoser == A
        && Shot->LastLoss == ELDTurfLoss::Shot && Shot->End == ELDTurfWaveEnd::Delivered && Shot->Finisher == B
        && Shot->EndedAtMs == 4500 && Shot->ShortMs == INDEX_NONE);
    // Wave 2: 掏兜 knocks it off A, C picks it up and leaves the room, A takes it back and, reading at the gate, steps out of it
    // at the instant it expires 0.5 s short of the read (a read still running would have held its life still).
    Rules.Mint(A, Spot, 10000, Events);
    TestTrue(TEXT("The pickpocket knocks the carried emblem down"), Rules.Knock(A, Spot, 11000, 3000, Events));
    Rules.Step(11100, {TurfSample(A, Spot, 0), TurfSample(C, Spot + FVector(50, 0, 0), 2)}, Events, Reached, Error);
    TestTrue(TEXT("The pickpocketed carrier waits out his lock while another takes it"), Rules.IsCarrying(C) && !Rules.IsCarrying(A));
    Rules.Drop(C, Spot, 12000, Events, ELDTurfLoss::Left);
    Rules.Step(14100, {TurfSample(A, Spot, 0)}, Events, Reached, Error);
    Rules.Step(69000, {TurfSample(A, Gate, 0)}, Events, Reached, Error);
    Rules.Step(70000, {TurfSample(A, Gate + FVector(300, 0, 0), 0)}, Events, Reached, Error);
    const FLDTurfWave* Knocked = Rules.GetWaves().IsValidIndex(1) ? &Rules.GetWaves()[1] : nullptr;
    TestTrue(TEXT("掏兜 first, a leave last, two hand changes and an expiry that names what the read still lacked"), Knocked
        && Knocked->Sprayer == A && Knocked->HandChanges == 2 && Knocked->FirstLoss == ELDTurfLoss::Pickpocket
        && Knocked->FirstLoser == A && Knocked->LastLoss == ELDTurfLoss::Left && Knocked->LastLoser == C
        && Knocked->End == ELDTurfWaveEnd::Expired && Knocked->Finisher == A && Knocked->EndedAtMs == 70000 && Knocked->ShortMs == 500);
    // Wave 3: still out when the result freezes, B reading at the gate.
    Rules.Mint(B, Spot, 71000, Events);
    Rules.Step(72000, {TurfSample(B, Gate, 1)}, Events, Reached, Error);
    const TArray<FGuid> Roster{A, B, C};
    TArray<FLDResultWaveSummary> Frozen;
    Rules.FreezeWaves(72600, Roster, LDCapture::MaxResultWaves, Frozen);
    TestTrue(TEXT("The frozen waves keep their order and numbers"), Frozen.Num() == 3 && Frozen[0].Wave == 1 && Frozen[2].Wave == 3);
    TestTrue(TEXT("A delivered wave names its seats and instant"), Frozen.Num() == 3 && Frozen[0].SprayerSeat == 0
        && Frozen[0].FirstLoss == ELDResultWaveLoss::Shot && Frozen[0].FirstLoserSeat == 0 && Frozen[0].HandChanges == 1
        && Frozen[0].Outcome == ELDResultWaveOutcome::Delivered && Frozen[0].OutcomeSeat == 1 && Frozen[0].OutcomeAtMs == 4500
        && Frozen[0].ShortMs == INDEX_NONE && Frozen[0].MintedAtMs == 1000);
    TestTrue(TEXT("An expired wave keeps its loss causes and the read it lacked"), Frozen.Num() == 3
        && Frozen[1].FirstLoss == ELDResultWaveLoss::Pickpocket && Frozen[1].LastLoss == ELDResultWaveLoss::Left
        && Frozen[1].LastLoserSeat == 2 && Frozen[1].Outcome == ELDResultWaveOutcome::Expired && Frozen[1].OutcomeSeat == 0
        && Frozen[1].OutcomeAtMs == 70000 && Frozen[1].ShortMs == 500);
    TestTrue(TEXT("An unfinished wave names its carrier and his remaining read, no instant"), Frozen.Num() == 3
        && Frozen[2].Outcome == ELDResultWaveOutcome::Unfinished && Frozen[2].OutcomeSeat == 1 && Frozen[2].OutcomeAtMs == 0
        && Frozen[2].ShortMs == 900 && Frozen[2].FirstLoss == ELDResultWaveLoss::None && Frozen[2].FirstLoserSeat == INDEX_NONE);
    TArray<FLDResultWaveSummary> Latest;
    Rules.FreezeWaves(72600, Roster, 2, Latest);
    TestTrue(TEXT("A short strip keeps the latest waves"), Latest.Num() == 2 && Latest[0].Wave == 2 && Latest[1].Wave == 3);
    TArray<FLDResultWaveSummary> Partial;
    const TArray<FGuid> OnlyB{B};
    Rules.FreezeWaves(72600, OnlyB, LDCapture::MaxResultWaves, Partial);
    TestTrue(TEXT("A contender outside the roster is nobody's seat"), Partial.Num() == 3 && Partial[0].SprayerSeat == INDEX_NONE
        && Partial[0].OutcomeSeat == 0);

    // The frozen result validates its waves and turf standings.
    FLDResultView View;
    View.Generation = 1;
    View.ResultId = FGuid::NewGuid();
    View.ResultSerial = 1;
    View.Reason = ELDMatchEndReason::HostEnded;
    View.EndedAtMs = View.DurationMs = 72600;
    for (int32 Seat = 0; Seat < Roster.Num(); ++Seat)
    {
        FLDResultRow& Row = View.Rows.AddDefaulted_GetRef();
        Row.ContenderId = Roster[Seat];
        Row.Name = FString::Printf(TEXT("Seat%d"), Seat);
        Row.FinalLevel = 1;
    }
    View.Rows[1].TurfScore = 1;
    View.Rows[1].TurfReachedAtMs = 4500;
    View.Waves = Frozen;
    TestTrue(TEXT("The frozen waves validate"), LDCapture::ValidateResultView(View, Error));
    const auto Refused = [&](const TCHAR* What, TFunctionRef<void(FLDResultView&)> Break)
    {
        FLDResultView Bad = View;
        Break(Bad);
        FString Why;
        TestFalse(What, LDCapture::ValidateResultView(Bad, Why));
    };
    Refused(TEXT("An unfinished wave has no instant"), [](FLDResultView& Bad) { Bad.Waves[2].OutcomeAtMs = 72000; });
    Refused(TEXT("A delivered wave names its deliverer"), [](FLDResultView& Bad) { Bad.Waves[0].OutcomeSeat = INDEX_NONE; });
    Refused(TEXT("A seat outside the rows"), [](FLDResultView& Bad) { Bad.Waves[1].LastLoserSeat = 3; });
    Refused(TEXT("Waves run oldest first"), [](FLDResultView& Bad) { Bad.Waves.Swap(0, 1); });
    Refused(TEXT("A loser without a loss"), [](FLDResultView& Bad) { Bad.Waves[2].FirstLoserSeat = 1; });
    Refused(TEXT("A wave cannot end before its mint"), [](FLDResultView& Bad) { Bad.Waves[1].OutcomeAtMs = 500; });
    Refused(TEXT("A wave cannot be minted before the match"), [](FLDResultView& Bad) { Bad.StartedAtMs = 2000; Bad.DurationMs = Bad.EndedAtMs - 2000; });
    Refused(TEXT("At most MaxResultWaves waves"), [](FLDResultView& Bad)
    {
        Bad.Waves.Reset();
        for (int32 Wave = 1; Wave <= LDCapture::MaxResultWaves + 1; ++Wave) { Bad.Waves.AddDefaulted_GetRef().Wave = Wave; }
    });
    Refused(TEXT("No reach instant without a score"), [](FLDResultView& Bad) { Bad.Rows[0].TurfReachedAtMs = 100; });
    Refused(TEXT("A style title is a short tag"), [](FLDResultView& Bad) { Bad.Rows[0].StyleTitle = TEXT("一二三四五六七八九"); });
    return true;
}

namespace
{
    FLDResultView WaveStripResult(const FGuid& Self, FGuid& OutA, FGuid& OutC)
    {
        FLDResultView View;
        OutA = FGuid(0xE3, 0, 0, 1);
        OutC = FGuid(0xE3, 0, 0, 3);
        const FGuid Ids[3] = {OutA, Self, OutC};
        const TCHAR* const Names[3] = {TEXT("阿强"), TEXT("小六"), TEXT("老王")};
        for (int32 Seat = 0; Seat < 3; ++Seat)
        {
            FLDResultRow& Row = View.Rows.AddDefaulted_GetRef();
            Row.ContenderId = Ids[Seat];
            Row.Name = Names[Seat];
            Row.Kills = 27;
        }
        View.EndedAtMs = View.DurationMs = 720000;
        return View;
    }

    FLDResultWaveSummary WaveRow(int32 Wave, int8 Sprayer, ELDResultWaveOutcome Outcome, int8 OutcomeSeat, int64 AtMs)
    {
        FLDResultWaveSummary Row;
        Row.Wave = Wave;
        Row.SprayerSeat = Sprayer;
        Row.Outcome = Outcome;
        Row.OutcomeSeat = OutcomeSeat;
        Row.OutcomeAtMs = AtMs;
        Row.MintedAtMs = FMath::Max<int64>(0, AtMs - 30000);
        return Row;
    }
}

// P3-E: the result's 44 px final-wave strip reads each of the five authoritative endings in its own words, and the table
// shrinks to 51 px rows to make room without touching the two lower panels.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfResultStripTest, "Lockdown.Rules.TurfRush.ResultStrip",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfResultStripTest::RunTest(const FString& Parameters)
{
    using EEnding = ULDResultReport::EStripEnding;
    const FGuid Self(0xE3, 0, 0, 2);
    FGuid A, C;
    const FLDResultView Base = WaveStripResult(Self, A, C);

    // (1) The winning delivery: the hand-change chain, the winning wave starred, the own lost emblem outlined.
    {
        FLDResultView View = Base;
        View.Reason = ELDMatchEndReason::ScoreReached;
        View.Winner = A;
        View.Decider = ELDResultDecider::Delivery;
        View.DecidingEmblem = 2;
        View.Rows[0].TurfScore = 2;
        View.Waves.Add(WaveRow(1, 0, ELDResultWaveOutcome::Delivered, 0, 582000));
        FLDResultWaveSummary Snipe = WaveRow(2, 1, ELDResultWaveOutcome::Delivered, 0, 678000);
        Snipe.FirstLoss = Snipe.LastLoss = ELDResultWaveLoss::Pickpocket;
        Snipe.FirstLoserSeat = Snipe.LastLoserSeat = 1;
        Snipe.HandChanges = 1;
        View.Waves.Add(Snipe);
        const ULDResultReport::FWaveStrip Strip = ULDResultReport::WaveStrip(View, Self);
        TestTrue(TEXT("Decisive: every wave as a chip, no lead line"), Strip.Ending == EEnding::Decisive && Strip.Lead.IsEmpty()
            && Strip.Chips.Num() == 2);
        TestTrue(TEXT("Decisive: a solo wave reads as one spray and one delivery"), Strip.Chips.Num() == 2
            && Strip.Chips[0].Text == TEXT("① 阿强独喷 ▸ 交成 09:42") && !Strip.Chips[0].bDecisive && !Strip.Chips[0].bOwnLost);
        TestTrue(TEXT("Decisive: the own emblem pickpocketed and sniped is the starred, orange-outlined chip"), Strip.Chips.Num() == 2
            && Strip.Chips[1].Text == TEXT("② 你喷成 ▸ 被掏兜 ▸ ★阿强截胡绝杀 11:18") && Strip.Chips[1].bDecisive && Strip.Chips[1].bOwnLost);
    }
    // (2) Time out on emblem count: the lead and the closing wave with the read it still lacked.
    {
        FLDResultView View = Base;
        View.Reason = ELDMatchEndReason::ScoreTimeout;
        View.Winner = A;
        View.Decider = ELDResultDecider::Score;
        View.Rows[0].TurfScore = 1;
        View.Rows[0].TurfReachedAtMs = 400000;
        View.Waves.Add(WaveRow(1, 0, ELDResultWaveOutcome::Delivered, 0, 400000));
        FLDResultWaveSummary Closing = WaveRow(2, 2, ELDResultWaveOutcome::Unfinished, 2, 0);
        Closing.MintedAtMs = 690000;
        Closing.ShortMs = 1200;
        View.Waves.Add(Closing);
        const ULDResultReport::FWaveStrip Strip = ULDResultReport::WaveStrip(View, Self);
        TestTrue(TEXT("Count timeout: most emblems leads"), Strip.Ending == EEnding::TimeoutCount && Strip.Lead == TEXT("时间到 · 阿强 1 枚最多"));
        TestTrue(TEXT("Count timeout: the closing wave says how far its carrier was from delivering"), Strip.Chips.Num() == 2
            && Strip.Chips[1].Text == TEXT("② 老王喷成 ▸ 收场未完 · 老王持章（差 1.2 秒交成）") && !Strip.Chips[1].bDecisive);
    }
    // (3) Time out on equal emblems: the exact earlier delivery, or the sprays at the same instant.
    {
        FLDResultView View = Base;
        View.Reason = ELDMatchEndReason::ScoreTimeout;
        View.Winner = C;
        View.Decider = ELDResultDecider::EarlierScore;
        View.Rows[0].TurfScore = View.Rows[2].TurfScore = 1;
        View.Rows[0].TurfReachedAtMs = 300000;
        View.Rows[2].TurfReachedAtMs = 287650;
        TestTrue(TEXT("Tie: the champion's exact lead on the same score"),
            ULDResultReport::WaveStrip(View, Self).Ending == EEnding::TimeoutTie
            && ULDResultReport::WaveStrip(View, Self).Lead == TEXT("同为 1 枚 · 老王 早 12.35 秒交到"));
        View.Decider = ELDResultDecider::Sprays;
        View.Rows[0].TurfReachedAtMs = 287650;
        View.Rows[0].CompletedSprays = 2;
        View.Rows[2].CompletedSprays = 3;
        TestEqual(TEXT("Tie at the same instant: the sprays decide"), ULDResultReport::WaveStrip(View, Self).Lead,
            FString(TEXT("同为 1 枚、同刻交到 · 老王 多喷满 1 次")));
    }
    // (4) Nobody delivered: the sprays compared and each wave's end with its cause.
    {
        FLDResultView View = Base;
        View.Reason = ELDMatchEndReason::NoChampion;
        View.Rows[0].CompletedSprays = 2;
        View.Rows[1].CompletedSprays = 3;
        FLDResultWaveSummary Downed = WaveRow(1, 1, ELDResultWaveOutcome::Expired, INDEX_NONE, 300000);
        Downed.FirstLoss = Downed.LastLoss = ELDResultWaveLoss::Shot;
        Downed.FirstLoserSeat = Downed.LastLoserSeat = 1;
        View.Waves.Add(Downed);
        FLDResultWaveSummary Short = WaveRow(2, 0, ELDResultWaveOutcome::Expired, 0, 500000);
        Short.ShortMs = 400;
        View.Waves.Add(Short);
        const ULDResultReport::FWaveStrip Strip = ULDResultReport::WaveStrip(View, Self);
        TestTrue(TEXT("Zero emblems: the sprays compared, most first"), Strip.Ending == EEnding::ZeroEmblems
            && Strip.Lead == TEXT("无人交章 · 喷满 你 ×3 · 阿强 ×2"));
        TestTrue(TEXT("Zero emblems: each wave's cause of death"), Strip.Chips.Num() == 2
            && Strip.Chips[0].Text == TEXT("① 你喷成 ▸ 被击落 ▸ 超时消散") && Strip.Chips[0].bOwnLost
            && Strip.Chips[1].Text == TEXT("② 阿强喷成 ▸ 超时消散（差 0.4 秒交成）") && !Strip.Chips[1].bOwnLost);
        // Phase 4R: a name ending in a digit never runs into its count or its verb.
        View.Rows[0].Name = TEXT("AI 对手 1");
        const ULDResultReport::FWaveStrip Ascii = ULDResultReport::WaveStrip(View, Self);
        TestEqual(TEXT("Zero emblems: an AI name keeps its count apart"), Ascii.Lead, FString(TEXT("无人交章 · 喷满 你 ×3 · AI 对手 1 ×2")));
        TestTrue(TEXT("An AI name keeps a space before its verb"), Ascii.Chips.Num() == 2
            && Ascii.Chips[1].Text == TEXT("② AI 对手 1 喷成 ▸ 超时消散（差 0.4 秒交成）"));
    }
    // (5) A host stop or no champion: one factual line, never a fight statistic.
    {
        FLDResultView View = Base;
        View.Reason = ELDMatchEndReason::HostEnded;
        View.Waves.Add(WaveRow(1, 0, ELDResultWaveOutcome::Expired, INDEX_NONE, 300000));
        View.Waves.Add(WaveRow(2, 2, ELDResultWaveOutcome::Unfinished, INDEX_NONE, 0));
        ULDResultReport::FWaveStrip Strip = ULDResultReport::WaveStrip(View, Self);
        TestTrue(TEXT("Host stop: a single factual line"), Strip.Ending == EEnding::Factual && Strip.Chips.IsEmpty()
            && Strip.Lead == TEXT("房主提前结束 · 已出 2 波徽章 · 交成 0 枚") && !Strip.Lead.Contains(TEXT("击杀")));
        View.Reason = ELDMatchEndReason::NoChampion;
        View.Rows[0].TurfScore = View.Rows[2].TurfScore = 1;
        Strip = ULDResultReport::WaveStrip(View, Self);
        TestTrue(TEXT("A full tie: no champion, stated as a fact"), Strip.Ending == EEnding::Factual && Strip.Chips.IsEmpty()
            && Strip.Lead == TEXT("时间到 · 最高 1 枚打平，先后与喷满也分不开 · 无人封王"));
    }
    // The page keeps 1920 x 1080 without scrolling: the strip fits between the top bar and the heading, eight rows of 51 px
    // fill the table to where the two lower panels have always started.
    TestEqual(TEXT("The strip is 44 px"), ULDResultReport::StripHeight, 44.f);
    TestTrue(TEXT("The strip starts under the top bar and ends above the heading"), ULDResultReport::StripTop >= ULDResultReport::TopBarBottom
        && ULDResultReport::StripTop + ULDResultReport::StripHeight + 10.f <= ULDResultReport::HeadY - 10.f);
    TestTrue(TEXT("The heading rule sits above the first row"), ULDResultReport::HeadY < ULDResultReport::RuleTop
        && ULDResultReport::RuleTop + 2.f <= ULDResultReport::TableTop);
    TestEqual(TEXT("Eight seats get 51 px rows"), ULDResultReport::TableRowHeight(8), 51.f);
    TestTrue(TEXT("Eight rows end exactly at the table's bottom, above the unchanged lower panels"),
        FMath::IsNearlyEqual(ULDResultReport::TableTop + 8.f * ULDResultReport::TableRowHeight(8), ULDResultReport::TableBottom)
        && ULDResultReport::TableBottom < ULDResultReport::LowerTop && ULDResultReport::LowerTop == 640.f);
    TestEqual(TEXT("Few seats keep their 76 px cap"), ULDResultReport::TableRowHeight(2), 76.f);
    return true;
}

// Phase 4 A7: three 16-character names never push the closing wave off the 44 px strip: its names (and every chip's) are cut
// to six characters and "…" so the last wave is always drawn; short names keep their full chips.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfResultStripLongNamesTest, "Lockdown.Rules.TurfRush.ResultStripLongNames",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfResultStripLongNamesTest::RunTest(const FString& Parameters)
{
    const FGuid Self(0xE3, 0, 0, 9);
    FGuid A, C;
    FLDResultView View = WaveStripResult(FGuid(0xE3, 0, 0, 2), A, C);
    View.Rows[0].Name = TEXT("一二三四五六七八九十甲乙丙丁戊己");
    View.Rows[1].Name = TEXT("子丑寅卯辰巳午未申酉戌亥东南西北");
    View.Rows[2].Name = TEXT("金木水火土日月星辰风云雷电山川海");
    View.Reason = ELDMatchEndReason::ScoreTimeout;
    View.Winner = A;
    View.Decider = ELDResultDecider::Score;
    View.Rows[0].TurfScore = 1;
    View.Rows[0].TurfReachedAtMs = 400000;
    View.Waves.Add(WaveRow(1, 0, ELDResultWaveOutcome::Delivered, 0, 400000));
    FLDResultWaveSummary Closing = WaveRow(2, 0, ELDResultWaveOutcome::Unfinished, 2, 0);
    Closing.FirstLoss = Closing.LastLoss = ELDResultWaveLoss::Pickpocket;
    Closing.FirstLoserSeat = 1;
    Closing.LastLoserSeat = 1;
    Closing.HandChanges = 2;
    Closing.MintedAtMs = 690000;
    Closing.ShortMs = 1200;
    View.Waves.Add(Closing);
    const ULDResultReport::FWaveStrip Strip = ULDResultReport::WaveStrip(View, Self);
    if (!TestEqual(TEXT("Both waves are chips"), Strip.Chips.Num(), 2)) { return false; }
    TestTrue(TEXT("The full chip keeps every name whole"), Strip.Chips[1].Text.Contains(View.Rows[0].Name)
        && Strip.Chips[1].Text.Contains(View.Rows[1].Name) && Strip.Chips[1].Text.Contains(View.Rows[2].Name));
    TestEqualSensitive(TEXT("The short chip cuts each name to six characters and an ellipsis"), Strip.Chips[1].ShortText,
        FString(TEXT("② 一二三四五六…喷成 ▸ 子丑寅卯辰巳…被掏兜 ▸ 易手 2 次 ▸ 收场未完 · 金木水火土日…持章（差 1.2 秒交成）")));
    TestTrue(TEXT("The lead keeps the champion's full name"), Strip.Lead.Contains(View.Rows[0].Name));

    // The page's strip: chips in an 18 px face (CJK a full step, other characters half), the lead in a 20 px face after the tag.
    const auto Glyphs = [](const FString& Value, float Px)
    {
        float Width = 0.f;
        for (const TCHAR Each : Value) { Width += Each >= 0x2000 ? Px : Px * .5f; }
        return Width;
    };
    const auto ChipW = [&Glyphs](const FString& Value) { return Glyphs(Value, 18.f) + 24.f; };
    constexpr float Right = 1840.f, Gap = 10.f;
    const float X = 184.f + Glyphs(Strip.Lead, 20.f) + 20.f;
    TestTrue(TEXT("With the full names the closing wave would not fit"), X + ChipW(Strip.Chips[1].Text) + Gap > Right);
    const ULDResultReport::FStripFit Fit = ULDResultReport::FitStrip(Strip, X, Right, Gap, ChipW);
    TestTrue(TEXT("The closing wave is drawn, its names cut, the earlier wave counted"), Fit.bShort && Fit.First == 1);
    TestTrue(TEXT("The cut closing wave and the count fit the strip"),
        X + ChipW(FString(TEXT("前 1 波"))) + Gap + ChipW(Strip.Chips[1].ShortText) + Gap <= Right);

    // Short names: nothing is cut and both waves stand.
    FGuid ShortA, ShortC;
    FLDResultView Plain = WaveStripResult(FGuid(0xE3, 0, 0, 2), ShortA, ShortC);
    Plain.Reason = View.Reason;
    Plain.Winner = ShortA;
    Plain.Decider = View.Decider;
    Plain.Rows[0].TurfScore = 1;
    Plain.Rows[0].TurfReachedAtMs = 400000;
    Plain.Waves = View.Waves;
    const ULDResultReport::FWaveStrip PlainStrip = ULDResultReport::WaveStrip(Plain, Self);
    const ULDResultReport::FStripFit PlainFit = ULDResultReport::FitStrip(PlainStrip, 184.f + Glyphs(PlainStrip.Lead, 20.f) + 20.f, Right, Gap, ChipW);
    TestTrue(TEXT("Short names keep the full chips, every wave drawn"), !PlainFit.bShort && PlainFit.First == 0
        && PlainStrip.Chips.Num() == 2 && PlainStrip.Chips[1].ShortText == PlainStrip.Chips[1].Text);
    return true;
}

// P3-E: a seat's style title at the result: a completed recipe first, else a top-tier milestone.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfStyleTitleTest, "Lockdown.Rules.TurfRush.StyleTitle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfStyleTitleTest::RunTest(const FString& Parameters)
{
    FLDDemoContentDefinitions Content;
    FLDDemoAbilityDefinition& Active = Content.Abilities.AddDefaulted_GetRef();
    Active.Id = TEXT("craft_q_directional");
    Active.Target.Mode = ELDDemoTargetMode::DirectionProjectile;
    FLDDemoRecipeDefinition& Recipe = Content.Recipes.AddDefaulted_GetRef();
    Recipe.Id = TEXT("recipe_style_test");
    Recipe.bAnyDelivery = true;
    Recipe.Cards = {FLDDemoRecipeCard(TEXT("build_gravity"), 1), FLDDemoRecipeCard(TEXT("build_wall"), 1)};
    FLDDemoDisplayDefinition& Named = Content.Display.AddDefaulted_GetRef();
    Named.Id = Recipe.Id;
    Named.NameText = TEXT("黑洞");
    const TCHAR* const StatIds[5] = {TEXT("stat_physique"), TEXT("stat_thick_skin"), TEXT("stat_strength"), TEXT("stat_brains"), TEXT("stat_agility")};
    for (int32 Index = 0; Index < 5; ++Index)
    {
        FLDDemoStatDefinition& Stat = Content.Stats.AddDefaulted_GetRef();
        Stat.Id = StatIds[Index];
        Stat.NativeId = uint8(Index + 1);
    }
    Content.Parameters.Milestone.Tier1Points = 4;
    Content.Parameters.Milestone.Tier2Points = 8;
    Content.Parameters.Milestone.Tier3Points = 12;
    FLDResultBuild Build;
    Build.bAvailable = true;
    FLDResultBuildActive& Slot = Build.Actives.AddDefaulted_GetRef();
    Slot.DefinitionId = TEXT("craft_q_directional");
    const TCHAR* const RecipeCards[] = {TEXT("build_gravity"), TEXT("build_wall")};
    for (const TCHAR* Card : RecipeCards)
    {
        FLDResultBuildCard& Row = Build.Cards.AddDefaulted_GetRef();
        Row.DefinitionId = Card;
        Row.Target = ELDResultBuildTarget::Active;
        Row.TargetId = Slot.DefinitionId;
    }
    Build.StatPoints = {0, 0, 12, 0, 0};
    TestEqual(TEXT("A completed recipe names the seat"), LDCapture::StyleTitle(Build, Content), FString(TEXT("黑洞")));
    Build.Cards.RemoveAt(Build.Cards.Num() - 1);
    TestEqual(TEXT("Without a recipe, the top-tier milestone"), LDCapture::StyleTitle(Build, Content), FString(LDTerms::MilestoneName(2, 3)));
    Build.StatPoints = {0, 0, 11, 0, 0};
    TestTrue(TEXT("Neither: no title"), LDCapture::StyleTitle(Build, Content).IsEmpty());
    FLDResultBuild Unknown;
    TestTrue(TEXT("An unavailable build has no title"), LDCapture::StyleTitle(Unknown, Content).IsEmpty());
    return true;
}
#endif
