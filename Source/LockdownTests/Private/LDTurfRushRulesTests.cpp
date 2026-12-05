#include "Combat/LDProtoFlags.h"
#include "Framework/LDCaptureReducer.h"
#include "Framework/LDTurfRush.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    FLDCombatBodyRef TurfBody(const FGuid& Id, uint32 Life) { return {{ELDVictimKind::Contender, Id, Life}, FGuid::NewGuid()}; }

    FLDCaptureEvent TurfFact(ELDCaptureEventKind Kind, const FLDCombatBodyRef& Body, int64 Ms, ELDCommitPhase Phase, bool bFlag = false)
    {
        FLDCaptureEvent Event;
        Event.Kind = Kind;
        Event.Body = Body;
        Event.Phase = Phase;
        Event.bInside = bFlag;
        FString Error;
        verify(FLDCaptureEventTime::FromMs(Ms, Event.Time, Error));
        return Event;
    }

    struct FTurfProbe
    {
        FAutomationTestBase& Test;
        FLDCaptureReducer Reducer;
        FString Error;

        // Spray 2 s with a 1 s floor, guard 6 s with a 3 s floor, 12 s cooldown: the approved Turf Rush terms.
        bool Begin(int64 OpenAtMs)
        {
            if (!Reducer.Begin(OpenAtMs, 2000, 6000, 12000, Error)) { return false; }
            Reducer.SetShowdownRatchets({1000}, {3000});
            return true;
        }
        void Join(const FLDCombatBodyRef& Body, bool bInside)
        { Test.TestTrue(TEXT("Join"), Reducer.Enqueue(TurfFact(ELDCaptureEventKind::Joined, Body, 0, ELDCommitPhase::RespawnsAndWorld, bInside), Error)); }
        void Move(const FLDCombatBodyRef& Body, int64 Ms, bool bInside)
        { Test.TestTrue(TEXT("Presence"), Reducer.Enqueue(TurfFact(ELDCaptureEventKind::Presence, Body, Ms, ELDCommitPhase::Motion, bInside), Error)); }
        void Control(const FLDCombatBodyRef& Body, int64 Ms)
        { Test.TestTrue(TEXT("Interrupt"), Reducer.Enqueue(TurfFact(ELDCaptureEventKind::Interrupted, Body, Ms, ELDCommitPhase::Effects), Error)); }
        void Carry(const FLDCombatBodyRef& Body, int64 Ms, bool bCarrying)
        { Test.TestTrue(TEXT("Carrying"), Reducer.Enqueue(TurfFact(ELDCaptureEventKind::Carrying, Body, Ms, ELDCommitPhase::Capture, bCarrying), Error)); }
        void Die(const FLDCombatBodyRef& Body, int64 Ms)
        { Test.TestTrue(TEXT("Died"), Reducer.Enqueue(TurfFact(ELDCaptureEventKind::Died, Body, Ms, ELDCommitPhase::DeathsAndRewards), Error)); }
        TArray<FLDCaptureMint> Close(int64 AtMs, const TCHAR* What)
        {
            if (!Reducer.CloseBoundary(AtMs, Error)) { Test.AddError(FString::Printf(TEXT("%s: %s"), What, *Error)); }
            return Reducer.TakeMints();
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfMintCycleTest, "Lockdown.Rules.TurfRush.MintCycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfMintCycleTest::RunTest(const FString& Parameters)
{
    FTurfProbe Probe{*this};
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    const FLDCombatBodyRef BodyA = TurfBody(A, 1), BodyB = TurfBody(B, 1);
    TestTrue(TEXT("The turf starts before the opening"), Probe.Begin(1000));
    Probe.Join(BodyA, true);
    Probe.Join(BodyB, false);
    Probe.Close(1000, TEXT("Open"));
    TestTrue(TEXT("A sole contender sprays the neutral turf"), Probe.Reducer.GetState() == ELDCircleState::Solo
        && Probe.Reducer.GetDueAtMs() == 3000);
    Probe.Close(3000, TEXT("Spray"));
    TestTrue(TEXT("The spray makes A the owner and starts his guard"), Probe.Reducer.GetGraffitiOwner() == A
        && Probe.Reducer.GetGuardDueAtMs() == 9000 && Probe.Reducer.NextDueMs() == 9000);
    TArray<FLDCaptureMint> Mints = Probe.Close(9000, TEXT("Full guard"));
    TestTrue(TEXT("The full guard mints one emblem for the owner at its instant"), Mints.Num() == 1 && Mints[0].Owner == A && Mints[0].AtMs == 9000);
    TestTrue(TEXT("The turf cools, keeps its owner and marks him a carrier"), Probe.Reducer.GetState() == ELDCircleState::Cooling
        && Probe.Reducer.GetGraffitiOwner() == A && Probe.Reducer.GetCoolUntilMs() == 21000 && Probe.Reducer.IsCarrying(A)
        && Probe.Reducer.NextDueMs() == 21000);
    Probe.Move(BodyB, 10000, true);
    Probe.Close(10000, TEXT("B walks in while cooling"));
    TestTrue(TEXT("Nothing progresses while cooling"), Probe.Reducer.GetState() == ELDCircleState::Cooling && !Probe.Reducer.GetOccupier().IsValid());
    Probe.Move(BodyB, 11000, false);
    Probe.Close(21000, TEXT("Reopen"));
    TestTrue(TEXT("A carrier alone in his reopened turf holds nothing"), Probe.Reducer.GetState() == ELDCircleState::Empty
        && Probe.Reducer.GetGuardKeptMs() == 0 && Probe.Reducer.GetGraffitiOwner() == A);
    Probe.Carry(BodyA, 22000, false);
    Probe.Close(22000, TEXT("Delivered elsewhere"));
    TestTrue(TEXT("The owner of a reopened turf only guards again, without a new spray"),
        Probe.Reducer.GetState() == ELDCircleState::Guarded && Probe.Reducer.GetGuardDueAtMs() == 28000);
    Mints = Probe.Close(28000, TEXT("Second mint"));
    TestTrue(TEXT("The held turf mints again"), Mints.Num() == 1 && Mints[0].Owner == A && Mints[0].AtMs == 28000);
    TestTrue(TEXT("Banked guard counts both full guards"), Probe.Reducer.GetBankedGuardMs(A) == 12000);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfAntiStalemateTest, "Lockdown.Rules.TurfRush.ProgressFloors",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfAntiStalemateTest::RunTest(const FString& Parameters)
{
    FTurfProbe Probe{*this};
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    const FLDCombatBodyRef BodyA = TurfBody(A, 1), BodyB = TurfBody(B, 1);
    TestTrue(TEXT("Begin"), Probe.Begin(0));
    Probe.Join(BodyA, true);
    Probe.Join(BodyB, false);
    Probe.Close(0, TEXT("Open"));
    Probe.Control(BodyA, 1500);
    Probe.Close(1500, TEXT("Hard control past the spray floor"));
    TestTrue(TEXT("A hard control sends the spray back to its 1 s floor, not to zero"), Probe.Reducer.GetState() == ELDCircleState::Solo
        && Probe.Reducer.GetOccupier() == A && Probe.Reducer.GetDueAtMs() == 2500);
    Probe.Move(BodyA, 1800, false);
    Probe.Close(1800, TEXT("A steps out"));
    Probe.Move(BodyA, 2500, true);
    Probe.Close(2500, TEXT("A steps back"));
    TestTrue(TEXT("A short exit keeps the floor too"), Probe.Reducer.GetState() == ELDCircleState::Solo && Probe.Reducer.GetDueAtMs() == 3500);
    Probe.Close(3500, TEXT("Spray"));
    Probe.Control(BodyA, 5000);
    Probe.Close(5000, TEXT("Control on the guarding owner"));
    TestTrue(TEXT("A hard control never clears the guard"), Probe.Reducer.GetState() == ELDCircleState::Guarded
        && Probe.Reducer.GetGuardDueAtMs() == 9500);
    Probe.Move(BodyA, 7500, false);
    Probe.Move(BodyB, 7500, true);
    Probe.Close(7500, TEXT("B takes over the empty turf"));
    TestTrue(TEXT("The owner away keeps his guard paused"), Probe.Reducer.GetState() == ELDCircleState::Solo
        && Probe.Reducer.GetOccupier() == B && Probe.Reducer.GetGuardKeptMs() == 4000);
    Probe.Close(9500, TEXT("B repaints"));
    TestTrue(TEXT("Only a completed repaint changes the owner"), Probe.Reducer.GetGraffitiOwner() == B);
    Probe.Move(BodyB, 10000, false);
    Probe.Move(BodyA, 10000, true);
    Probe.Close(10000, TEXT("A returns"));
    Probe.Close(12000, TEXT("A repaints"));
    TestTrue(TEXT("The painted-over owner who passed the 3 s floor guards from 3 s"), Probe.Reducer.GetGraffitiOwner() == A
        && Probe.Reducer.GetGuardDueAtMs() == 15000);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfCarrierContestsTest, "Lockdown.Rules.TurfRush.CarrierContests",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfCarrierContestsTest::RunTest(const FString& Parameters)
{
    FTurfProbe Probe{*this};
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    const FLDCombatBodyRef BodyA = TurfBody(A, 1), BodyB = TurfBody(B, 1);
    TestTrue(TEXT("Begin"), Probe.Begin(0));
    Probe.Join(BodyA, true);
    Probe.Join(BodyB, false);
    Probe.Carry(BodyB, 100, true);
    Probe.Close(0, TEXT("Open"));
    Probe.Close(100, TEXT("B carries"));
    Probe.Move(BodyB, 500, true);
    Probe.Close(500, TEXT("The carrier walks in"));
    TestTrue(TEXT("A carrier contests and pauses the sprayer"), Probe.Reducer.GetState() == ELDCircleState::Contested
        && Probe.Reducer.GetOccupier() == A && Probe.Reducer.GetPausedProgressMs() == 500);
    Probe.Move(BodyA, 600, false);
    Probe.Close(600, TEXT("Only the carrier stays"));
    TestTrue(TEXT("A carrier alone never sprays"), Probe.Reducer.GetState() == ELDCircleState::Empty && !Probe.Reducer.GetOccupier().IsValid());
    Probe.Die(BodyB, 700);
    Probe.Close(700, TEXT("The carrier dies"));
    TestFalse(TEXT("Death clears the carrier mark"), Probe.Reducer.IsCarrying(B));
    return true;
}

namespace
{
    FLDTurfRush TurfRules(FAutomationTestBase& Test)
    {
        FLDTurfRush Rules;
        FString Error;
        FLDTurfRushParams Params;
        Params.WinScore = 3;
        Params.DeliverMs = 1500;
        Params.DropKeepMs = 15000;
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
    Rules.Mint(A, 0, FVector(2000, 0, 0), 1000, Events);
    TestTrue(TEXT("The owner carries his minted emblem"), Rules.IsCarrying(A));
    TestTrue(TEXT("Outside a gate nothing starts"), Rules.Step(1100, {TurfSample(A, FVector(2000, 0, 0), 0)}, Events, Reached, Error)
        && Rules.GetDeliveries().IsEmpty());
    Rules.Step(2000, {TurfSample(A, FVector(100, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("Entering a gate starts the 1.5 s channel"), Rules.GetDeliveries().Contains(A) && Rules.GetDeliveries()[A].DueAtMs == 3500);
    Rules.Interrupt(A, 2500, Events);
    TestFalse(TEXT("A hard control breaks the channel"), Rules.GetDeliveries().Contains(A));
    Rules.Step(2600, {TurfSample(A, FVector(100, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("Still inside, the channel starts again from zero"), Rules.GetDeliveries()[A].DueAtMs == 4100);
    Rules.Step(3000, {TurfSample(A, FVector(400, 0, 0), 0)}, Events, Reached, Error);
    TestFalse(TEXT("Leaving the gate breaks it"), Rules.GetDeliveries().Contains(A));
    Rules.Step(3100, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error);
    Rules.Step(4600, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error);
    TestTrue(TEXT("Staying through the channel scores one point and spends the emblem"), Rules.GetScore(A) == 1
        && !Rules.IsCarrying(A) && Rules.GetEmblems().IsEmpty() && Rules.GetScores()[A].ReachedAtMs == 4600 && Reached.IsEmpty());
    for (int32 Round = 0; Round < 2; ++Round)
    {
        const int64 At = 10000 + Round * 5000;
        Rules.Mint(A, 1, FVector(0, 0, 0), At, Events);
        Rules.Step(At, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error);
        Rules.Step(At + 1500, {TurfSample(A, FVector(0, 0, 0), 0)}, Events, Reached, Error);
    }
    TestTrue(TEXT("The third delivery reaches the winning score"), Rules.GetScore(A) == 3 && Reached.Num() == 1 && Reached[0] == A);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTurfPrototypesTest, "Lockdown.Rules.TurfRush.Prototypes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDTurfPrototypesTest::RunTest(const FString& Parameters)
{
    FLDProtoSettings Proto;
    FString ProtoError;
    TestTrue(TEXT("The showdown switches parse"), LDProto::Parse(TEXT("-LDProtoMintReset -LDProtoTurfDormancy=30 -LDProtoDeliveryContest"),
        Proto, ProtoError) && Proto.bMintReset && Proto.TurfDormantMs == 30000 && Proto.bDeliveryContest && Proto.Any());
    TestTrue(TEXT("Without a switch no showdown prototype runs"), LDProto::Parse(TEXT(""), Proto, ProtoError) && !Proto.Any());
    // -LDProtoMintReset and -LDProtoTurfDormancy: the minted turf forgets its owner and stays dormant for the prototype span.
    FTurfProbe Probe{*this};
    const FGuid A = FGuid::NewGuid();
    const FLDCombatBodyRef BodyA = TurfBody(A, 1);
    TestTrue(TEXT("Begin"), Probe.Begin(0));
    Probe.Reducer.SetMintPrototype(true, 30000);
    Probe.Join(BodyA, true);
    Probe.Close(0, TEXT("Open"));
    Probe.Close(2000, TEXT("Spray"));
    TArray<FLDCaptureMint> Mints = Probe.Close(8000, TEXT("Full guard"));
    TestTrue(TEXT("The mint still pays the owner"), Mints.Num() == 1 && Mints[0].Owner == A);
    TestTrue(TEXT("The minted turf has no owner and cools for the dormant span"), !Probe.Reducer.GetGraffitiOwner().IsValid()
        && Probe.Reducer.GetCoolUntilMs() == 38000);
    Probe.Carry(BodyA, 9000, false);
    Probe.Close(38000, TEXT("Reopen"));
    TestTrue(TEXT("The reopened turf must be sprayed again"), Probe.Reducer.GetState() == ELDCircleState::Solo
        && Probe.Reducer.GetDueAtMs() == 40000);
    // -LDProtoDeliveryContest: a rival inside the gate holds the channel still.
    FLDTurfRush Rules;
    FString Error;
    FLDTurfRushParams Params;
    Params.WinScore = 3;
    Params.DeliverMs = 1500;
    Params.DropKeepMs = 15000;
    Params.PickupRadiusCm = 150;
    Params.bContestPauses = true;
    TestTrue(TEXT("Turf Rush begins"), Rules.Begin(Params, {{TEXT("delivery_0"), FVector2D(0, 0), 250}}, Error));
    const FGuid C = FGuid::NewGuid(), R = FGuid::NewGuid();
    TArray<FLDTurfEvent> Events;
    TArray<FGuid> Reached;
    Rules.Mint(C, 0, FVector(0, 0, 0), 1000, Events);
    Rules.Step(1000, {TurfSample(C, FVector(0, 0, 0), 0), TurfSample(R, FVector(2000, 0, 0), 1)}, Events, Reached, Error);
    TestTrue(TEXT("The channel starts"), Rules.GetDeliveries().Contains(C) && Rules.GetDeliveries()[C].DueAtMs == 2500);
    Rules.Step(2000, {TurfSample(C, FVector(0, 0, 0), 0), TurfSample(R, FVector(100, 0, 0), 1)}, Events, Reached, Error);
    TestTrue(TEXT("A rival in the gate pauses it"), Rules.GetDeliveries()[C].DueAtMs == 3500 && Rules.GetScore(C) == 0);
    Rules.Step(2500, {TurfSample(C, FVector(0, 0, 0), 0), TurfSample(R, FVector(2000, 0, 0), 1)}, Events, Reached, Error);
    Rules.Step(3500, {TurfSample(C, FVector(0, 0, 0), 0), TurfSample(R, FVector(2000, 0, 0), 1)}, Events, Reached, Error);
    TestTrue(TEXT("Uncontested, it lands at the paused due instant"), Rules.GetScore(C) == 1);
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
    Rules.Mint(A, 2, Spot, 1000, Events);
    Rules.Mint(A, 1, Spot, 1000, Events);
    TestTrue(TEXT("A second full guard while carrying falls at his feet"), Rules.GetEmblems().Num() == 2 && Rules.IsCarrying(A)
        && Rules.GetEmblems()[1].ExpireAtMs == 16000 && !Rules.GetEmblems()[1].IsCarried());
    Rules.Drop(A, Spot, 2000, Events);
    TestTrue(TEXT("Death drops the carried emblem where he fell"), !Rules.IsCarrying(A) && Rules.GetEmblems()[0].ExpireAtMs == 17000);
    Rules.Step(2100, {TurfSample(B, Spot + FVector(120, 0, 0), 3), TurfSample(C, Spot + FVector(0, 120, 0), 1),
        TurfSample(D, Spot + FVector(10, 0, 0), 0, true)}, Events, Reached, Error);
    TestFalse(TEXT("A protected body never picks up"), Rules.IsCarrying(D));
    TestTrue(TEXT("Equal distance: the lower seat takes the older drop, the other takes the next"), Rules.IsCarrying(C) && Rules.IsCarrying(B)
        && Rules.FindCarried(C)->Serial == 1);
    Rules.Drop(C, Spot, 3000, Events);
    Rules.Step(18000, {}, Events, Reached, Error);
    TestTrue(TEXT("An untouched drop expires after its keep time"), Rules.GetEmblems().Num() == 1 && Rules.IsCarrying(B));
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
    Rules.Mint(A, 1, Spot, 1000, Events);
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
    Handoff.Mint(A, 1, Spot, 1000, Events);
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
    TestTrue(TEXT("Same instant: more turfs owned wins"), FLDTurfRush::ResolveSameInstant({{A, 3, 9, 1, 100}, {B, 3, 9, 2, 0}}) == B);
    TestTrue(TEXT("Same instant: then banked guard"), FLDTurfRush::ResolveSameInstant({{A, 3, 9, 1, 100}, {B, 3, 9, 1, 50}}) == A);
    TestFalse(TEXT("Same instant: a full tie has no winner"), FLDTurfRush::ResolveSameInstant({{A, 3, 9, 1, 5}, {B, 3, 9, 1, 5}}).IsValid());
    TestTrue(TEXT("Timeout: score first"), FLDTurfRush::ResolveTimeout({{A, 2, 900, 3, 9}, {B, 1, 100, 0, 0}}) == A);
    TestTrue(TEXT("Timeout: then the earlier arrival at that score"), FLDTurfRush::ResolveTimeout({{A, 2, 900, 3, 9}, {B, 2, 800, 0, 0}}) == B);
    TestTrue(TEXT("Timeout: then turfs owned"), FLDTurfRush::ResolveTimeout({{A, 2, 800, 1, 0}, {C, 2, 800, 2, 0}}) == C);
    TestFalse(TEXT("Timeout: nobody scored, no champion"), FLDTurfRush::ResolveTimeout({{A, 0, 0, 3, 900}, {B, 0, 0, 0, 0}}).IsValid());
    // The winner moment names the criterion the closest rival reached before falling behind.
    TestEqual(TEXT("Timeout decided by score"), FLDTurfRush::TimeoutDecidingCriterion({{A, 2, 900, 3, 9}, {B, 1, 100, 0, 0}}, A), 0);
    TestEqual(TEXT("Timeout decided by the earlier arrival"),
        FLDTurfRush::TimeoutDecidingCriterion({{A, 2, 900, 3, 9}, {B, 2, 800, 0, 0}, {C, 1, 10, 3, 9}}, B), 1);
    TestEqual(TEXT("Timeout decided by turfs owned"), FLDTurfRush::TimeoutDecidingCriterion({{A, 2, 800, 1, 0}, {C, 2, 800, 2, 0}}, C), 2);
    TestEqual(TEXT("Timeout decided by banked guard"), FLDTurfRush::TimeoutDecidingCriterion({{A, 2, 800, 1, 5}, {C, 2, 800, 1, 9}}, C), 3);
    TestEqual(TEXT("A lone scorer is decided by score"), FLDTurfRush::TimeoutDecidingCriterion({{A, 1, 800, 0, 0}}, A), 0);
    TestEqual(TEXT("A winner without a row has no criterion"), FLDTurfRush::TimeoutDecidingCriterion({{A, 1, 800, 0, 0}}, B), -1);
    return true;
}
#endif
