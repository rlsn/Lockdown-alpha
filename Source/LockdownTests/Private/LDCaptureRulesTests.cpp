#include "Framework/LDCaptureReducer.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDMatchProviders.h"
#include "Framework/LDPlayerController.h"
#include "World/LDCaptureCircle.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    FLDCombatBodyRef CaptureTestBody(const FGuid& Id, uint32 Life)
    {
        return {{ELDVictimKind::Contender, Id, Life}, FGuid::NewGuid()};
    }

    FLDCaptureEventTime CaptureMs(int64 Value)
    {
        FLDCaptureEventTime Time;
        FString Error;
        verify(FLDCaptureEventTime::FromMs(Value, Time, Error));
        return Time;
    }

    FLDCaptureEventTime CaptureSeconds(double Value)
    {
        FLDCaptureEventTime Time;
        FString Error;
        verify(FLDCaptureEventTime::FromSeconds(Value, Time, Error));
        return Time;
    }

    FLDCaptureEvent CaptureFact(ELDCaptureEventKind Kind, const FLDCombatBodyRef& Body, const FLDCaptureEventTime& Time,
        ELDCommitPhase Phase, bool Inside = false, int64 ProtectedUntilMs = 0)
    {
        FLDCaptureEvent Event;
        Event.Kind = Kind;
        Event.Body = Body;
        Event.Time = Time;
        Event.Phase = Phase;
        Event.bInside = Inside;
        Event.ProtectedUntilMs = ProtectedUntilMs;
        return Event;
    }

    FLDCaptureEvent CapturePresence(const FLDCombatBodyRef& Body, const FLDCaptureEventTime& Time, bool Inside)
    { return CaptureFact(ELDCaptureEventKind::Presence, Body, Time, ELDCommitPhase::Motion, Inside); }

    FLDCaptureEvent CaptureJoined(const FLDCombatBodyRef& Body, bool Inside)
    { return CaptureFact(ELDCaptureEventKind::Joined, Body, CaptureMs(0), ELDCommitPhase::RespawnsAndWorld, Inside); }

    // A root, stun, taunt or knockback committed by Combat's control path at an Effects boundary.
    FLDCaptureEvent CaptureInterrupt(const FLDCombatBodyRef& Body, int64 Ms)
    { return CaptureFact(ELDCaptureEventKind::Interrupted, Body, CaptureMs(Ms), ELDCommitPhase::Effects); }

    FLDCaptureEvent CaptureHeld(const FLDCombatBodyRef& Body, int64 Ms, bool bHeld)
    { return CaptureFact(ELDCaptureEventKind::ZoneHeld, Body, CaptureMs(Ms), ELDCommitPhase::Capture, bHeld); }

    struct FCaptureReducerProbe
    {
        FAutomationTestBase& Test;
        FLDCaptureReducer Reducer;
        FString Error;

        bool Add(const FLDCaptureEvent& Event, const TCHAR* What)
        { return Test.TestTrue(What, Reducer.Enqueue(Event, Error)); }

        // Closes AtMs; Mints receives what it minted, which must be nonempty exactly when ExpectMint.
        bool Close(int64 AtMs, bool ExpectMint, const TCHAR* What)
        {
            if (!Reducer.CloseBoundary(AtMs, Error)) { Test.AddError(FString::Printf(TEXT("%s: %s"), What, *Error)); return false; }
            Mints = Reducer.TakeMints();
            return Test.TestEqual(What, !Mints.IsEmpty(), ExpectMint);
        }

        bool MintedOnce(const FGuid& Owner, int64 AtMs) const { return Mints.Num() == 1 && Mints[0].Owner == Owner && Mints[0].AtMs == AtMs; }
        TArray<FLDCaptureMint> Mints;

        // The contender's spray: running since SinceMs, or frozen at KeptMs.
        bool Spray(const FGuid& Id, bool bRunning, int64 SinceOrKeptMs) const
        {
            TArray<FLDSprayProgress> Rows;
            Reducer.ReadSprays(Rows);
            const FLDSprayProgress* Row = Rows.FindByPredicate([&Id](const FLDSprayProgress& Each) { return Each.Contender == Id; });
            return Row && Row->bRunning == bRunning && (bRunning ? Row->SinceMs == SinceOrKeptMs && Row->KeptMs == 0
                : Row->SinceMs == 0 && Row->KeptMs == SinceOrKeptMs);
        }
        bool NoSpray(const FGuid& Id) const
        {
            TArray<FLDSprayProgress> Rows;
            Reducer.ReadSprays(Rows);
            return !Rows.ContainsByPredicate([&Id](const FLDSprayProgress& Each) { return Each.Contender == Id; });
        }
    };
}

// The final turf (APP_SPEC §2.2): everyone inside sprays at once, the first full spray mints and closes the turf, and the
// turf reopens empty when the authority schedules it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCaptureParallelSprayTest, "Lockdown.Rules.DemoCapture.ParallelSpray",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCaptureParallelSprayTest::RunTest(const FString& Parameters)
{
    FCaptureReducerProbe Probe{*this};
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid(), C = FGuid::NewGuid();
    const FLDCombatBodyRef BodyA = CaptureTestBody(A, 1), BodyB = CaptureTestBody(B, 1), BodyC = CaptureTestBody(C, 1);
    TestTrue(TEXT("An approved opening and spray start the reducer"), Probe.Reducer.Begin(1000, 1000, Probe.Error));
    Probe.Add(CaptureJoined(BodyA, true), TEXT("A joins inside"));
    Probe.Add(CaptureJoined(BodyB, true), TEXT("B joins inside"));
    Probe.Add(CaptureJoined(BodyC, false), TEXT("C joins outside"));
    Probe.Close(999, false, TEXT("Before the opening nothing sprays"));
    TestTrue(TEXT("The unopened turf waits for its exact opening boundary"),
        Probe.Reducer.GetState() == ELDCircleState::NotOpen && Probe.Reducer.NextDueMs() == 1000);
    Probe.Close(1000, false, TEXT("The opening"));
    TestTrue(TEXT("Two contenders inside both spray from the opening; presence before it is not credited"),
        Probe.Reducer.GetState() == ELDCircleState::Spraying && Probe.Spray(A, true, 1000) && Probe.Spray(B, true, 1000)
        && Probe.NoSpray(C));
    Probe.Add(CapturePresence(BodyC, CaptureMs(1200), true), TEXT("C walks in"));
    Probe.Close(1200, false, TEXT("Three inside"));
    TestTrue(TEXT("A third contender adds his own spray and pauses nobody"),
        Probe.Spray(C, true, 1200) && Probe.Spray(A, true, 1000) && Probe.Spray(B, true, 1000) && Probe.Reducer.NextDueMs() == 2000);
    TestEqual(TEXT("Progress reads from the running spray"), Probe.Reducer.GetProgressMs(C, 1500), int64(300));

    FCaptureReducerProbe Tie = Probe;
    Tie.Close(2001, true, TEXT("A boundary past two full sprays"));
    TestTrue(TEXT("Entering together, the earlier joiner's spray wins at its own instant"), Tie.MintedOnce(A, 2000));
    {
        // Roster order against entry order: A joined first but re-entered later on his floor; both sprays land at once.
        FCaptureReducerProbe Order{*this};
        TestTrue(TEXT("A 1 s spray with a 500 ms floor"), Order.Reducer.Begin(0, 1000, Order.Error));
        Order.Reducer.SetRatchets({500, 800});
        Order.Add(CaptureJoined(BodyA, true), TEXT("A joins inside"));
        Order.Add(CaptureJoined(BodyB, false), TEXT("B joins outside"));
        Order.Close(0, false, TEXT("Opening"));
        Order.Add(CapturePresence(BodyA, CaptureMs(600), false), TEXT("A leaves past his floor"));
        Order.Add(CapturePresence(BodyB, CaptureMs(700), true), TEXT("B enters"));
        Order.Add(CapturePresence(BodyA, CaptureMs(1200), true), TEXT("A re-enters on his floor"));
        Order.Close(1200, false, TEXT("Both inside"));
        TestTrue(TEXT("Both sprays are due at the same instant"), Order.Spray(A, true, 700) && Order.Spray(B, true, 700));
        Order.Close(1700, true, TEXT("Same-instant full sprays"));
        TestTrue(TEXT("At the same instant the one who entered the ring first wins, not the earlier joiner"), Order.MintedOnce(B, 1700));
    }

    Probe.Add(CapturePresence(BodyA, CaptureMs(1500), false), TEXT("A leaves"));
    Probe.Close(1500, false, TEXT("A out"));
    Probe.Close(1999, false, TEXT("Quiet boundary"));
    Probe.Close(2000, true, TEXT("B's full spray"));
    TestTrue(TEXT("The first full spray mints for its sprayer and closes the turf, clearing every spray"),
        Probe.MintedOnce(B, 2000) && Probe.Reducer.GetState() == ELDCircleState::Closed && Probe.NoSpray(C)
        && Probe.Reducer.GetCompletedSprays(B) == 1 && Probe.Reducer.NextDueMs() == MAX_int64 && Probe.Reducer.GetReopenAtMs() == 0);
    Probe.Add(CapturePresence(BodyA, CaptureMs(2100), true), TEXT("A comes back"));
    Probe.Close(2100, false, TEXT("A closed turf"));
    TestTrue(TEXT("Nobody sprays a closed turf"), Probe.NoSpray(A) && Probe.Reducer.GetState() == ELDCircleState::Closed);
    TestFalse(TEXT("A reopening must be after the closed boundary"), Probe.Reducer.ScheduleReopen(2100, Probe.Error));
    TestTrue(TEXT("The authority schedules the reopening"), Probe.Reducer.ScheduleReopen(2500, Probe.Error)
        && Probe.Reducer.GetReopenAtMs() == 2500 && Probe.Reducer.NextDueMs() == 2500);
    TestFalse(TEXT("A wave reopens once"), Probe.Reducer.ScheduleReopen(2600, Probe.Error));
    Probe.Close(2600, false, TEXT("A boundary past the reopening"));
    TestTrue(TEXT("The turf reopens at its own instant and everyone inside sprays from zero"),
        Probe.Reducer.GetState() == ELDCircleState::Spraying && Probe.Spray(A, true, 2500) && Probe.Spray(B, true, 2500)
        && Probe.Spray(C, true, 2500) && Probe.Reducer.GetReopenAtMs() == 0);
    TestFalse(TEXT("An open turf cannot be scheduled to reopen"), Probe.Reducer.ScheduleReopen(3000, Probe.Error));
    {
        const FLDCaptureDevTally& Tally = Probe.Reducer.DevTally();
        const FLDCaptureDevTally::FHolder* HolderA = Tally.Holders.Find(A);
        TestTrue(TEXT("The telemetry tally counts the spray, the attempts and the loss"), Tally.Sprays == 1
            && HolderA && HolderA->Attempts == 2 && HolderA->Lost == 1 && HolderA->Sprays == 0);
    }
    return true;
}

// Leaving, death, protection or a hard control drops a spray to its floor (the highest ratchet checkpoint it passed this
// wave); ordinary presence changes never touch the others.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCaptureSprayFloorTest, "Lockdown.Rules.DemoCapture.SprayFloor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCaptureSprayFloorTest::RunTest(const FString& Parameters)
{
    FCaptureReducerProbe Probe{*this};
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid();
    const FLDCombatBodyRef BodyA = CaptureTestBody(A, 1), SecondA = CaptureTestBody(A, 2), BodyB = CaptureTestBody(B, 1);
    TestTrue(TEXT("An 8 s spray starts the reducer"), Probe.Reducer.Begin(0, 8000, Probe.Error));
    Probe.Reducer.SetRatchets({3000, 6000});
    Probe.Add(CaptureJoined(BodyA, true), TEXT("A joins inside"));
    Probe.Add(CaptureJoined(BodyB, true), TEXT("B joins inside"));
    Probe.Close(0, false, TEXT("The opening"));
    Probe.Add(CaptureInterrupt(BodyA, 2000), TEXT("A is stunned before the first floor"));
    Probe.Close(2000, false, TEXT("Control"));
    TestTrue(TEXT("A control before any floor restarts the spray from zero; B keeps running"),
        Probe.Spray(A, true, 2000) && Probe.Spray(B, true, 0) && Probe.Reducer.GetSprayFloorMs(A) == 0);
    Probe.Add(CaptureInterrupt(BodyA, 5500), TEXT("A is stunned past the first floor"));
    Probe.Close(5500, false, TEXT("Second control"));
    TestTrue(TEXT("A control past a floor drops to it"), Probe.Spray(A, true, 2500) && Probe.Reducer.GetSprayFloorMs(A) == 3000);
    Probe.Add(CapturePresence(BodyA, CaptureMs(6000), false), TEXT("A steps out"));
    Probe.Close(6000, false, TEXT("A out"));
    TestTrue(TEXT("Leaving ends the spray but keeps the floor"), Probe.NoSpray(A) && Probe.Reducer.GetSprayFloorMs(A) == 3000);
    Probe.Add(CaptureFact(ELDCaptureEventKind::Died, BodyA, CaptureMs(6100), ELDCommitPhase::DeathsAndRewards), TEXT("A dies"));
    Probe.Add(CaptureFact(ELDCaptureEventKind::Respawned, SecondA, CaptureMs(6200), ELDCommitPhase::RespawnsAndWorld, true, 6400),
        TEXT("A respawns protected inside"));
    Probe.Close(6200, false, TEXT("Protected respawn"));
    TestTrue(TEXT("A protected body does not spray"), Probe.NoSpray(A));
    Probe.Add(CaptureFact(ELDCaptureEventKind::ProtectionEnded, SecondA, CaptureMs(6400), ELDCommitPhase::Session), TEXT("Protection ends"));
    Probe.Close(6400, false, TEXT("Unprotected"));
    TestTrue(TEXT("The new life resumes from the floor the wave kept"), Probe.Spray(A, true, 3400));
    Probe.Add(CaptureInterrupt(BodyB, 8000), TEXT("B is stunned at his full spray instant"));
    Probe.Close(8000, false, TEXT("A control at the completion instant is reduced first"));
    TestTrue(TEXT("The control wins the instant and B drops to his highest floor"), Probe.Spray(B, true, 2000)
        && Probe.Reducer.GetSprayFloorMs(B) == 6000);
    Probe.Close(9999, false, TEXT("Quiet boundary"));
    Probe.Close(10000, true, TEXT("B's spray"));
    TestTrue(TEXT("B mints; the floors clear with the wave"), Probe.MintedOnce(B, 10000)
        && Probe.Reducer.GetSprayFloorMs(A) == 0 && Probe.Reducer.GetSprayFloorMs(B) == 0);

    FCaptureReducerProbe Missing{*this};
    TestTrue(TEXT("Reducer begins"), Missing.Reducer.Begin(0, 500, Missing.Error));
    Missing.Add(CaptureJoined(BodyA, true), TEXT("A joins"));
    Missing.Add(CaptureFact(ELDCaptureEventKind::Died, BodyA, CaptureMs(10), ELDCommitPhase::DeathsAndRewards), TEXT("A dies"));
    Missing.Add(CaptureFact(ELDCaptureEventKind::Respawned, SecondA, CaptureMs(20), ELDCommitPhase::RespawnsAndWorld, true, 300),
        TEXT("A respawns protected"));
    Missing.Close(20, false, TEXT("Respawn"));
    TestFalse(TEXT("A protection deadline without its life fact is an explicit contract failure"),
        Missing.Reducer.CloseBoundary(300, Missing.Error));

    FCaptureReducerProbe Range{*this};
    TestTrue(TEXT("Range capture starts"), Range.Reducer.Begin(0, 500, Range.Error));
    Range.Add(CaptureJoined(BodyB, false), TEXT("Dummy joins outside"));
    Range.Add(CaptureFact(ELDCaptureEventKind::Died, BodyB, CaptureMs(10), ELDCommitPhase::DeathsAndRewards), TEXT("Dummy dies"));
    Range.Close(10, false, TEXT("Dummy death committed"));
    FLDCaptureEvent Returned = CaptureFact(ELDCaptureEventKind::Respawned, CaptureTestBody(B, 2), CaptureMs(3010),
        ELDCommitPhase::RespawnsAndWorld, true);
    TestFalse(TEXT("A competitive respawn still requires protection"), Range.Reducer.Enqueue(Returned, Range.Error));
    Returned.bUnprotectedTestRespawn = true;
    Range.Add(Returned, TEXT("A range dummy can respawn without a protection window"));
    Range.Close(3010, false, TEXT("Unprotected respawn committed"));
    TestTrue(TEXT("The live dummy sprays immediately on respawn"), Range.Spray(B, true, 3010));

    FCaptureReducerProbe Refuse{*this};
    TestFalse(TEXT("A spray without a positive duration is refused"), Refuse.Reducer.Begin(1000, 0, Refuse.Error));
    TestTrue(TEXT("Reducer begins"), Refuse.Reducer.Begin(1000, 500, Refuse.Error));
    Refuse.Add(CaptureJoined(BodyA, false), TEXT("A joins"));
    TestFalse(TEXT("A contender cannot join twice"), Refuse.Reducer.Enqueue(CaptureJoined(BodyA, false), Refuse.Error));
    TestFalse(TEXT("Presence must name the current body"),
        Refuse.Reducer.Enqueue(CapturePresence(CaptureTestBody(A, 3), CaptureMs(10), true), Refuse.Error));
    TestFalse(TEXT("Unknown contenders cannot publish presence"),
        Refuse.Reducer.Enqueue(CapturePresence(BodyB, CaptureMs(10), true), Refuse.Error));
    TestFalse(TEXT("Unknown contenders cannot be interrupted"), Refuse.Reducer.Enqueue(CaptureInterrupt(BodyB, 10), Refuse.Error));
    TestFalse(TEXT("Unknown contenders cannot be zone-held"), Refuse.Reducer.Enqueue(CaptureHeld(BodyB, 10, true), Refuse.Error));
    Refuse.Add(CaptureFact(ELDCaptureEventKind::Died, BodyA, CaptureMs(10), ELDCommitPhase::DeathsAndRewards), TEXT("A dies"));
    TestFalse(TEXT("One life dies once"), Refuse.Reducer.Enqueue(
        CaptureFact(ELDCaptureEventKind::Died, BodyA, CaptureMs(11), ELDCommitPhase::DeathsAndRewards), Refuse.Error));
    TestFalse(TEXT("A dead body cannot be interrupted"), Refuse.Reducer.Enqueue(CaptureInterrupt(BodyA, 11), Refuse.Error));
    Refuse.Close(20, false, TEXT("Close"));
    TestFalse(TEXT("Closed boundaries cannot be backfilled"), Refuse.Reducer.Enqueue(CaptureFact(ELDCaptureEventKind::Respawned,
        SecondA, CaptureMs(20), ELDCommitPhase::RespawnsAndWorld, false, 100), Refuse.Error));
    return true;
}

// Stat milestones on the final turf (APP_SPEC §2.2): 接盘 hands a share of a killed sprayer's spray to the killer as his floor,
// and 画地 freezes the spray of a contender standing inside another's zone without dropping it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCaptureMilestoneTest, "Lockdown.Rules.DemoCapture.MilestoneTakeoverAndZoneHold",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCaptureMilestoneTest::RunTest(const FString& Parameters)
{
    FCaptureReducerProbe Probe{*this};
    const FGuid A = FGuid::NewGuid(), B = FGuid::NewGuid(), C = FGuid::NewGuid();
    const FLDCombatBodyRef BodyA = CaptureTestBody(A, 1), BodyB = CaptureTestBody(B, 1), BodyC = CaptureTestBody(C, 1);
    TestTrue(TEXT("A 1 s spray starts the reducer"), Probe.Reducer.Begin(1000, 1000, Probe.Error));
    Probe.Add(CaptureJoined(BodyA, true), TEXT("A joins inside"));
    Probe.Add(CaptureJoined(BodyB, true), TEXT("B joins inside"));
    Probe.Add(CaptureJoined(BodyC, false), TEXT("C joins outside"));
    Probe.Close(1000, false, TEXT("The opening"));
    Probe.Add(CapturePresence(BodyB, CaptureMs(1100), false), TEXT("B steps out"));
    Probe.Close(1100, false, TEXT("B out"));

    FLDCaptureEvent Kill = CaptureFact(ELDCaptureEventKind::Died, BodyA, CaptureMs(1600), ELDCommitPhase::DeathsAndRewards);
    Kill.Killer = B;
    Kill.TakeoverBp = 7500;
    Probe.Add(Kill, TEXT("B kills A mid-spray"));
    Probe.Close(1600, false, TEXT("The death"));
    TestEqual(TEXT("接盘: three quarters of A's 600 ms become B's floor"), Probe.Reducer.GetSprayFloorMs(B), int64(450));
    TestEqual(TEXT("A takeover is counted for the killer"), Probe.Reducer.GetTakeovers(B), uint32(1));
    Probe.Add(CapturePresence(BodyB, CaptureMs(1700), true), TEXT("B walks in"));
    Probe.Close(1700, false, TEXT("B in"));
    TestTrue(TEXT("B's spray starts from the taken-over 450 ms"), Probe.Spray(B, true, 1250));

    Probe.Add(CaptureHeld(BodyB, 1800, true), TEXT("C's zone covers B"));
    Probe.Close(1800, false, TEXT("Zone hold"));
    TestTrue(TEXT("A zone hold freezes B's spray at its progress and adds no driver stop"),
        Probe.Spray(B, false, 550) && Probe.Reducer.NextDueMs() == MAX_int64 && Probe.Reducer.IsCommittedZoneHeld(B));
    Probe.Add(CaptureHeld(BodyB, 2500, false), TEXT("The zone ends"));
    Probe.Close(2500, false, TEXT("Released"));
    TestTrue(TEXT("Released, B resumes from the frozen progress"), Probe.Spray(B, true, 1950));
    Probe.Add(CaptureHeld(BodyB, 2600, true), TEXT("Held again"));
    Probe.Add(CaptureInterrupt(BodyB, 2700), TEXT("B is stunned while held"));
    Probe.Close(2700, false, TEXT("Held and stunned"));
    TestTrue(TEXT("A control on a held spray still drops it to the floor"), Probe.Spray(B, false, 450));
    Probe.Close(4000, false, TEXT("Still held"));
    TestTrue(TEXT("A held spray never completes"), Probe.Mints.IsEmpty() && Probe.Reducer.GetState() == ELDCircleState::Spraying);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCaptureGeometryTest, "Lockdown.Rules.DemoCapture.Geometry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCaptureGeometryTest::RunTest(const FString& Parameters)
{
    UBoxComponent* Ground = NewObject<UBoxComponent>(GetTransientPackage());
    UBoxComponent* Other = NewObject<UBoxComponent>(GetTransientPackage());
    FLDCaptureCircle Circle;
    Circle.CaptureId = TEXT("capture_fixture");
    Circle.RadiusCm = 600;
    Circle.Ground = Ground;
    const FLDNativeSupportSample OnGround{true, Ground};
    const FLDNativeSupportSample Airborne{false, nullptr};
    const FLDNativeSupportSample OnOther{true, Other};
    TestTrue(TEXT("The disk edge is inside"), Circle.Contains(FVector(600, 0, 0), OnGround));
    TestFalse(TEXT("Outside the closed disk"), Circle.Contains(FVector(600.0001, 0, 0), OnGround));
    TestFalse(TEXT("Airborne feet never occupy"), Circle.Contains(FVector::ZeroVector, Airborne));
    TestFalse(TEXT("Other support never occupies"), Circle.Contains(FVector::ZeroVector, OnOther));

    auto Batch = [&](const FVector& Start, const FLDNativeSupportSample& Support)
    {
        FLDNativeMotionBatch Result;
        Result.StartFootCm = Result.EndFootCm = Start;
        Result.InitialSupport = Result.FinalSupport = Support;
        return Result;
    };
    auto Append = [](FLDNativeMotionBatch& Into, ELDNativeMotionRecordKind Kind, const FVector& To, double Start,
        double End, const FLDNativeSupportSample& Support = {})
    {
        FLDNativeMotionRecord& Record = Into.Records.AddDefaulted_GetRef();
        Record.Sequence = uint64(Into.Records.Num());
        Record.Kind = Kind;
        Record.FromFootCm = Into.EndFootCm;
        Record.ToFootCm = To;
        Record.StartServerSeconds = Start;
        Record.EndServerSeconds = End;
        Record.Support = Support;
        Into.EndFootCm = To;
        if (Kind == ELDNativeMotionRecordKind::Support) { Into.FinalSupport = Support; }
    };
    FString Error;
    TArray<FLDCaptureCrossing> Crossings;

    FLDNativeMotionBatch Chord = Batch(FVector(-1000, 0, 0), OnGround);
    Append(Chord, ELDNativeMotionRecordKind::Movement, FVector(1000, 0, 0), 1., 2.);
    bool Inside = false;
    TestTrue(TEXT("A chord through the disk is extracted"), LDCaptureCircle::Extract(Circle, Chord, Inside, Crossings, Error));
    TestTrue(TEXT("Start and end outside still report the enter and the exit at their real times"),
        Crossings.Num() == 2 && Crossings[0].bInside && !Crossings[1].bInside
        && FMath::IsNearlyEqual(Crossings[0].Seconds, 1.2, 1e-9) && FMath::IsNearlyEqual(Crossings[1].Seconds, 1.8, 1e-9)
        && !Inside);

    FLDNativeMotionBatch Tangent = Batch(FVector(-100, 600, 0), OnGround);
    Append(Tangent, ELDNativeMotionRecordKind::Movement, FVector(100, 600, 0), 3., 4.);
    Inside = false;
    TestTrue(TEXT("A tangent touch is extracted"), LDCaptureCircle::Extract(Circle, Tangent, Inside, Crossings, Error));
    TestTrue(TEXT("A tangent keeps both simultaneous transitions"), Crossings.Num() == 2 && Crossings[0].bInside
        && !Crossings[1].bInside && Crossings[0].Seconds == Crossings[1].Seconds);

    FLDNativeMotionBatch Jump = Batch(FVector(-1000, 0, 0), OnGround);
    Append(Jump, ELDNativeMotionRecordKind::Adjustment, FVector(1000, 0, 0), 5., 5.);
    Inside = false;
    TestTrue(TEXT("Discontinuous placement is extracted"), LDCaptureCircle::Extract(Circle, Jump, Inside, Crossings, Error));
    TestEqual(TEXT("A discontinuous placement does not invent a path through the circle"), Crossings.Num(), 0);

    FLDNativeMotionBatch Flight = Batch(FVector(-1000, 0, 0), Airborne);
    Append(Flight, ELDNativeMotionRecordKind::Movement, FVector(0, 0, 0), 6., 7.);
    Append(Flight, ELDNativeMotionRecordKind::Support, FVector(0, 0, 0), 7., 7., OnGround);
    Inside = false;
    TestTrue(TEXT("Airborne travel then landing is extracted"), LDCaptureCircle::Extract(Circle, Flight, Inside, Crossings, Error));
    TestTrue(TEXT("Only the landing on registered ground occupies"),
        Crossings.Num() == 1 && Crossings[0].bInside && Crossings[0].Seconds == 7. && Inside);

    FLDNativeMotionBatch Lift = Batch(FVector(10, 10, 0), OnGround);
    Append(Lift, ELDNativeMotionRecordKind::Support, FVector(10, 10, 0), 8., 8., Airborne);
    Append(Lift, ELDNativeMotionRecordKind::Support, FVector(10, 10, 0), 8.5, 8.5, OnGround);
    Inside = true;
    TestTrue(TEXT("Support changes at a fixed XY are extracted"), LDCaptureCircle::Extract(Circle, Lift, Inside, Crossings, Error));
    TestTrue(TEXT("Losing and regaining support at the same XY are both reported"),
        Crossings.Num() == 2 && !Crossings[0].bInside && Crossings[1].bInside && Inside);

    FLDNativeMotionBatch Mismatch = Batch(FVector(0, 0, 0), OnGround);
    Inside = false;
    TestFalse(TEXT("Evidence that does not continue the published presence is refused"),
        LDCaptureCircle::Extract(Circle, Mismatch, Inside, Crossings, Error));
    FLDNativeMotionBatch Broken = Batch(FVector(-1000, 0, 0), OnGround);
    Append(Broken, ELDNativeMotionRecordKind::Movement, FVector(-900, 0, 0), 9., 9.5);
    Broken.Records[0].FromFootCm = FVector(-950, 0, 0);
    Inside = false;
    TestFalse(TEXT("Discontinuous records are refused"), LDCaptureCircle::Extract(Circle, Broken, Inside, Crossings, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCaptureViewsTest, "Lockdown.Rules.DemoCapture.PublicViews",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCaptureViewsTest::RunTest(const FString& Parameters)
{
    FString Error;
    FLDCaptureEventTime Time;
    TestTrue(TEXT("Integer instants stay exact"), FLDCaptureEventTime::FromMs(1001, Time, Error)
        && Time.BucketMs == 1001 && Time.Seconds == double(1001) / 1000.);
    TestTrue(TEXT("Sub-millisecond instants use the ceiling bucket"), FLDCaptureEventTime::FromSeconds(1.0002, Time, Error)
        && Time.BucketMs == 1001);
    TestFalse(TEXT("Negative instants are refused"), FLDCaptureEventTime::FromMs(-1, Time, Error));

    FLDPublicMatchView Latest;
    FLDPublicMatchView Open;
    Open.Generation = 2;
    Open.PublicRevision = 5;
    Open.Phase = ELDMatchPhase::CaptureOpen;
    Open.StartedAtMs = 0;
    Open.ServerNowMs = 130000;
    Open.OpenAtMs = 120000;
    Open.CircleState = ELDCircleState::Spraying;
    Open.CaptureEpoch = 3;
    Open.Timeline.Generation = Open.Generation;
    Open.Timeline.Stage = ELDMatchStage::FinalField;
    Open.Showdown.bStarted = true;
    Open.Showdown.StartedAtMs = 110000;
    Open.Showdown.EndsAtMs = 410000;
    Open.Showdown.SprayMs = 8000;
    Open.Showdown.SprayFloorsMs = {3000, 6000};
    Open.Showdown.DeliverMs = 1500;
    Open.Showdown.EmblemLifeMs = 60000;
    Open.Showdown.WinScore = 2;
    Open.TurfCentreCm = FVector(-659, 1600, 500);
    Open.TurfRadiusCm = 400;
    FLDDeliveryGateView& Gate = Open.Gates.AddDefaulted_GetRef();
    Gate.CentreCm = FVector(-9750, 1500, 500);
    Gate.RadiusCm = 250;
    const FGuid Sprayer = FGuid::NewGuid();
    FLDSprayView& Running = Open.Sprays.AddDefaulted_GetRef();
    Running.Contender = Sprayer;
    Running.Presentation = 1;
    Running.bRunning = true;
    Running.SinceMs = 125000;
    FLDSprayView& Frozen = Open.Sprays.AddDefaulted_GetRef();
    Frozen.Contender = FGuid::NewGuid();
    Frozen.KeptMs = 3000;
    TestEqual(TEXT("A coherent open turf with a running and a frozen spray is accepted"),
        LDCapture::AcceptPublicMatchView(Open, Latest, Error), ELDLobbyProjectionResult::Accepted);
    TestEqual(TEXT("Repeated public revisions are stale"),
        LDCapture::AcceptPublicMatchView(Open, Latest, Error), ELDLobbyProjectionResult::Stale);
    auto Malformed = [&](TFunctionRef<void(FLDPublicMatchView&)> Mutate, const TCHAR* What)
    {
        FLDPublicMatchView Candidate = Open;
        ++Candidate.PublicRevision;
        Mutate(Candidate);
        FLDPublicMatchView Scratch = Latest;
        TestEqual(What, LDCapture::AcceptPublicMatchView(Candidate, Scratch, Error), ELDLobbyProjectionResult::Malformed);
    };
    Malformed([](FLDPublicMatchView& View) { View.Sprays.Reset(); }, TEXT("A spraying turf lists its sprays"));
    Malformed([](FLDPublicMatchView& View) { View.CircleState = ELDCircleState::Empty; }, TEXT("An empty turf lists no spray"));
    Malformed([](FLDPublicMatchView& View) { View.CircleState = ELDCircleState::Closed; }, TEXT("A closed turf lists no spray"));
    Malformed([](FLDPublicMatchView& View) { View.Sprays[1].KeptMs = 8000; }, TEXT("A frozen spray is short of the full spray"));
    Malformed([](FLDPublicMatchView& View) { View.Sprays[0].KeptMs = 10; }, TEXT("A running spray keeps no frozen progress"));
    Malformed([](FLDPublicMatchView& View) { View.Sprays[1].Contender = View.Sprays[0].Contender; }, TEXT("A contender sprays once"));
    Malformed([](FLDPublicMatchView& View) { View.Sprays[0].Presentation = uint8(LDMatchLifecycle::MaxContenders); },
        TEXT("A sprayer's tint is a roster slot"));
    Malformed([](FLDPublicMatchView& View) { View.ReopenAtMs = 140000; }, TEXT("Only a closed turf names its reopening"));
    Malformed([](FLDPublicMatchView& View) { View.TurfRadiusCm = 0; }, TEXT("The final publishes its turf circle"));
    Malformed([](FLDPublicMatchView& View) { View.Showdown.EmblemLifeMs = 1000; }, TEXT("An emblem outlives its delivery channel"));
    {
        FLDPublicMatchView Closed = Open;
        Closed.CircleState = ELDCircleState::Closed;
        Closed.Sprays.Reset();
        FLDEmblemView& Emblem = Closed.Emblems.AddDefaulted_GetRef();
        Emblem.Serial = 1;
        Emblem.Carrier = Sprayer;
        Emblem.PositionCm = Open.TurfCentreCm;
        Emblem.ExpireAtMs = 190000;
        TestTrue(TEXT("A closed turf with its carried emblem is public"), LDCapture::ValidatePublicMatchView(Closed, Error));
        FLDPublicMatchView Bad = Closed;
        Bad.ReopenAtMs = 140000;
        TestFalse(TEXT("The turf reopens only after its emblem is gone"), LDCapture::ValidatePublicMatchView(Bad, Error));
        Bad = Closed;
        Bad.Emblems[0].ExpireAtMs = 0;
        TestFalse(TEXT("A carried emblem still publishes when it expires"), LDCapture::ValidatePublicMatchView(Bad, Error));
        Bad = Closed;
        Bad.Emblems[0].Carrier.Invalidate();
        Bad.Emblems[0].DeliverDueAtMs = 135000;
        TestFalse(TEXT("A dropped emblem has no delivery channel"), LDCapture::ValidatePublicMatchView(Bad, Error));
        Bad = Closed;
        Bad.Emblems.Add(Closed.Emblems[0]);
        TestFalse(TEXT("One emblem is out at a time"), LDCapture::ValidatePublicMatchView(Bad, Error));
        Bad = Closed;
        FLDTurfScoreView& Score = Bad.Scores.AddDefaulted_GetRef();
        Score.Contender = Sprayer;
        Score.Score = 3;
        TestFalse(TEXT("A delivered score never passes the winning score"), LDCapture::ValidatePublicMatchView(Bad, Error));
        FLDPublicMatchView Waiting = Closed;
        Waiting.Emblems.Reset();
        Waiting.ReopenAtMs = 135000;
        TestTrue(TEXT("After the emblem left, a closed turf names its reopening"), LDCapture::ValidatePublicMatchView(Waiting, Error));
    }
    {
        FLDPublicMatchView Field = Open;
        Field.Showdown = FLDShowdownView();
        Field.Timeline.Stage = ELDMatchStage::Field;
        Field.Phase = ELDMatchPhase::Development;
        Field.CircleState = ELDCircleState::NotOpen;
        Field.ServerNowMs = 100000;
        Field.Sprays.Reset();
        TestFalse(TEXT("Only the final field publishes the turf and gates"), LDCapture::ValidatePublicMatchView(Field, Error));
        Field.Gates.Reset();
        Field.TurfCentreCm = FVector::ZeroVector;
        Field.TurfRadiusCm = 0;
        TestTrue(TEXT("The field publishes no final turf"), LDCapture::ValidatePublicMatchView(Field, Error));
    }
    Malformed([](FLDPublicMatchView& View) { View.Showdown.WinScore = 0; }, TEXT("The final field publishes its winning score"));
    Malformed([](FLDPublicMatchView& View) { View.Phase = ELDMatchPhase::Development; },
        TEXT("Development cannot publish an open circle"));
    Malformed([](FLDPublicMatchView& View) { View.Phase = ELDMatchPhase::Lobby; }, TEXT("Lobby publishes no capture state"));
    Malformed([](FLDPublicMatchView& View) { View.Phase = ELDMatchPhase::Results; }, TEXT("Results need a result identity"));

    FLDResultView Result;
    Result.Generation = 2;
    Result.ResultId = FGuid::NewGuid();
    Result.ResultSerial = 1;
    Result.Reason = ELDMatchEndReason::ScoreReached;
    Result.Winner = Sprayer;
    Result.StartedAtMs = 0;
    Result.EndedAtMs = 150000;
    Result.DurationMs = 150000;
    Result.Rows.Add({Sprayer, TEXT("Host"), ELDContenderKind::Human, false, 2, 1, 6});
    Result.Rows.Add({FGuid::NewGuid(), TEXT("Guest"), ELDContenderKind::Human, true, 0, 3, 3});
    Result.Rows.Add({FGuid::NewGuid(), TEXT("AI 对手 1"), ELDContenderKind::OpponentAI, false, 1, 0, 5});
    FLDResultView LatestResult;
    TestEqual(TEXT("A frozen result with a listed winner is accepted"),
        LDCapture::AcceptResultView(Result, LatestResult, Error), ELDLobbyProjectionResult::Accepted);
    TestEqual(TEXT("The result is published once"),
        LDCapture::AcceptResultView(Result, LatestResult, Error), ELDLobbyProjectionResult::Stale);
    auto BadResult = [&](TFunctionRef<void(FLDResultView&)> Mutate, const TCHAR* What)
    {
        FLDResultView Candidate = Result;
        Candidate.Generation = 3;
        Mutate(Candidate);
        FLDResultView Scratch = LatestResult;
        TestEqual(What, LDCapture::AcceptResultView(Candidate, Scratch, Error), ELDLobbyProjectionResult::Malformed);
    };
    BadResult([](FLDResultView& View) { View.Reason = ELDMatchEndReason::HostEnded; }, TEXT("Host end has no winner"));
    BadResult([](FLDResultView& View) { View.Reason = ELDMatchEndReason::NoChampion; }, TEXT("No-champion results never name a winner"));
    FLDResultView Timeout=Result;
    Timeout.Reason=ELDMatchEndReason::ScoreTimeout;Timeout.Rows[0].TurfScore=2;
    TestTrue(TEXT("A score timeout crowns a listed leader"),LDCapture::ValidateResultView(Timeout,Error));
    Timeout.Winner.Invalidate();
    TestFalse(TEXT("A score timeout always names its leader; a tie ends as no champion"),LDCapture::ValidateResultView(Timeout,Error));
    FLDResultView SixHumans=Result;
    SixHumans.Rows[2].Kind=ELDContenderKind::Human;
    for (int32 Index=3; Index<6; ++Index)
    { SixHumans.Rows.Add({FGuid::NewGuid(),TEXT("Guest"),ELDContenderKind::Human,false,0,0,1}); }
    for(int32 Index=0;Index<SixHumans.Rows.Num();++Index)
    {
        FLDResultRow& Row=SixHumans.Rows[Index];
        Row.Build.bAvailable=true;Row.Build.CatalogRoot=FString::ChrN(64,TCHAR('a'));
        Row.Build.StatPoints={18,0,0,0,Index};
        Row.Growth.SetNum(5);
        Row.Growth[0].Allocated=18;
        Row.Growth[2].AcquiredCards={TEXT("card_one")};
        Row.Combat.bAvailable=true;
        Row.Combat.HitToPlayersP2=200*(Index+1)+300;Row.Combat.ReactionToPlayersP2=100;
        Row.Combat.DamageTakenP2=100;Row.Combat.ShieldAbsorbedP2=50;
        Row.Combat.Reactions=1;Row.Combat.PeakReactionP2=100;
        Row.Combat.Cards.Add({TEXT("card_one"),25,10,1});
    }
    FLDResultView SixReceived;
    TestEqual(TEXT("Result projection accepts the detailed report for six human contenders"),
        LDCapture::AcceptResultView(SixHumans,SixReceived,Error),ELDLobbyProjectionResult::Accepted);
    TestTrue(TEXT("Each contender's growth, contribution and combat facts survive result publication"),
        SixReceived.Rows.Num()==6&&!SixReceived.Rows.ContainsByPredicate([](const FLDResultRow& Row)
        {
            return Row.Growth.Num()!=5||Row.Build.StatPoints.Num()!=5||Row.Combat.Cards.Num()!=1
                ||Row.Combat.Cards[0].Triggers!=1||Row.Combat.ReactionToPlayersP2!=100||Row.Combat.ShieldAbsorbedP2!=50;
        }));
    SixHumans.Rows[1].Combat.ShieldAbsorbedP2=101;
    TestFalse(TEXT("A report cannot absorb more damage than was taken"),LDCapture::ValidateResultView(SixHumans,Error));
    BadResult([](FLDResultView& View) { View.Winner = FGuid::NewGuid(); }, TEXT("The winner must be a listed contender"));
    BadResult([](FLDResultView& View) { View.Rows[0].bLeft = true; }, TEXT("A contender who left cannot win"));
    BadResult([](FLDResultView& View) { View.DurationMs = 1; }, TEXT("Duration comes from the real boundaries"));
    BadResult([](FLDResultView& View) { View.Rows[2].FinalLevel = uint8(LDDemoProgression::MaxLevel + 1); },
        TEXT("Final level stays within the approved range"));
    BadResult([](FLDResultView& View) { View.Rows[2].FinalLevel = 0; }, TEXT("A final level is at least 1"));
    BadResult([](FLDResultView& View) { View.Rows[0].Build.Actives.Add({TEXT("active_one"), 0}); },
        TEXT("An unavailable summary cannot carry partial build data"));
    {
        FLDResultView WithBuild = Result;
        FLDResultBuild& Build = WithBuild.Rows[0].Build;
        Build.bAvailable = true;
        Build.CatalogRoot = FString::ChrN(64, TEXT('a'));
        Build.Actives.Add({TEXT("active_one"), 0});
        Build.Cards.Add({TEXT("card_one"), ELDResultBuildTarget::Body, NAME_None, ELDDemoElement::Fire});
        Build.Cards.Add({TEXT("card_one"), ELDResultBuildTarget::Body, NAME_None, ELDDemoElement::None});
        Build.Cards.Add({TEXT("card_two"), ELDResultBuildTarget::Active, TEXT("active_one"), ELDDemoElement::None});
        Build.Cards.Add({TEXT("card_fist_skill"), ELDResultBuildTarget::BodySkill, TEXT("active_one"), ELDDemoElement::None});
        TestTrue(TEXT("A bounded installed rule-board projection is valid"), LDCapture::ValidateResultView(WithBuild, Error));
        FLDResultView Invalid = WithBuild;
        Invalid.Rows[0].Build.Actives.Add({TEXT("active_two"), 0});
        TestFalse(TEXT("Two active definitions cannot occupy the same result slot"), LDCapture::ValidateResultView(Invalid, Error));
        Invalid = WithBuild;
        Invalid.Rows[0].Build.Cards[0].TargetId = TEXT("active_one");
        TestFalse(TEXT("An unbound body card cannot claim a skill"), LDCapture::ValidateResultView(Invalid, Error));
        Invalid = WithBuild;
        Invalid.Rows[0].Build.Cards[3].TargetId = TEXT("active_missing");
        TestFalse(TEXT("A skill-selecting body card must name a recorded active"), LDCapture::ValidateResultView(Invalid, Error));
        Invalid = WithBuild;
        Invalid.Rows[0].Build.Cards[3].TargetId = NAME_None;
        TestFalse(TEXT("A skill-selecting body card cannot omit its skill"), LDCapture::ValidateResultView(Invalid, Error));
        Invalid = WithBuild;
        Invalid.Rows[0].Build.Cards[2].TargetId = TEXT("active_missing");
        TestFalse(TEXT("A skill card sits on a recorded active"), LDCapture::ValidateResultView(Invalid, Error));
        Invalid = WithBuild;
        Invalid.Rows[0].Build.Cards[1].Target = static_cast<ELDResultBuildTarget>(2);
        TestFalse(TEXT("A retired target is refused"), LDCapture::ValidateResultView(Invalid, Error));
        Invalid = WithBuild;
        Invalid.Rows[0].Build.CatalogRoot = TEXT("bad");
        TestFalse(TEXT("A result build needs its pinned catalog identity"), LDCapture::ValidateResultView(Invalid, Error));
    }
    {
        FLDLobbyView Lobby;
        Lobby.Generation = 3;
        Lobby.Phase = ELDMatchPhase::Lobby;
        Lobby.PreviousResultId = Result.ResultId;
        FLDLobbyMember Human;
        Human.ContenderId = Result.Rows[0].ContenderId;
        TestNotNull(TEXT("A continuing human can display their own previous public result"),
            LDCapture::PreviousLobbyResult(Result, Lobby, Human));
        FLDLobbyMember AI;
        AI.Kind = ELDContenderKind::OpponentAI;
        AI.ContenderId = FGuid::NewGuid();
        AI.PreviousAIContender = Result.Rows[2].ContenderId;
        TestNotNull(TEXT("A regenerated AI slot resolves only its explicit previous identity"),
            LDCapture::PreviousLobbyResult(Result, Lobby, AI));
        AI.PreviousAIContender.Invalidate();
        TestNull(TEXT("A newly added AI cannot inherit another seat's build"),
            LDCapture::PreviousLobbyResult(Result, Lobby, AI));
        Lobby.PreviousResultId = FGuid::NewGuid();
        TestNull(TEXT("An older replicated result cannot fill a newer lobby"),
            LDCapture::PreviousLobbyResult(Result, Lobby, Human));
        Lobby.PreviousResultId = Result.ResultId;
        Lobby.Phase = ELDMatchPhase::Development;
        TestNull(TEXT("The previous-board presentation is limited to the Lobby"),
            LDCapture::PreviousLobbyResult(Result, Lobby, Human));
    }
    {
        // #184: a guard win with contenders above the old level 10 locked a result its own validation refused.
        FLDResultView Top = Result;
        Top.Generation = 3;
        Top.Rows[0].FinalLevel = uint8(LDDemoProgression::MaxLevel);
        Top.Rows[2].FinalLevel = 11;
        FLDResultView Scratch = LatestResult;
        TestEqual(TEXT("A result with a winner at the approved level cap is accepted"),
            LDCapture::AcceptResultView(Top, Scratch, Error), ELDLobbyProjectionResult::Accepted);
    }
    FLDResultView HostEnded = Result;
    HostEnded.Generation = 3;
    HostEnded.Reason = ELDMatchEndReason::HostEnded;
    HostEnded.Winner.Invalidate();
    TestEqual(TEXT("Host-ended match has no winner and still lists every contender"),
        LDCapture::AcceptResultView(HostEnded, LatestResult, Error), ELDLobbyProjectionResult::Accepted);

    FLDKillFeedView Feed;
    Feed.Generation = 2;
    Feed.Notices.Add({1, Result.Rows[1].ContenderId, Sprayer, ELDKillCause::Contender, 1000});
    Feed.Notices.Add({2, Sprayer, FGuid(), ELDKillCause::CampHigh, 2000});
    Feed.Notices.Add({3, Sprayer, FGuid(), ELDKillCause::CampElite, 3000});
    FLDKillFeedView LatestFeed;
    TestEqual(TEXT("Public kill notices are accepted"), LDCapture::AcceptKillFeed(Feed, LatestFeed, Error),
        ELDLobbyProjectionResult::Accepted);
    TestEqual(TEXT("A repeated feed is stale"), LDCapture::AcceptKillFeed(Feed, LatestFeed, Error),
        ELDLobbyProjectionResult::Stale);
    auto BadFeed = [&](TFunctionRef<void(FLDKillFeedView&)> Mutate, const TCHAR* What)
    {
        FLDKillFeedView Candidate = Feed;
        Candidate.Generation = 3;
        Mutate(Candidate);
        FLDKillFeedView Scratch = LatestFeed;
        TestEqual(What, LDCapture::AcceptKillFeed(Candidate, Scratch, Error), ELDLobbyProjectionResult::Malformed);
    };
    BadFeed([](FLDKillFeedView& View) { View.Notices[1].Killer = FGuid::NewGuid(); }, TEXT("Only contender kills name a killer"));
    BadFeed([](FLDKillFeedView& View) { View.Notices[0].Killer.Invalidate(); }, TEXT("A contender kill names its killer"));
    BadFeed([](FLDKillFeedView& View) { View.Notices[1].Serial = 1; }, TEXT("Notice serials strictly increase"));
    BadFeed([](FLDKillFeedView& View) { View.Notices[0].Killer = View.Notices[0].Victim; }, TEXT("A suicide names no killer"));
    BadFeed([](FLDKillFeedView& View) { View.Notices[1].Cause = ELDKillCause(uint8(LDCapture::LastKillCause) + 1); },
        TEXT("A kill cause past the last wire value is rejected"));
    TestTrue(TEXT("Each camp tier and the Boss name their own public kill cause"),
        LDCapture::CampKillCause(ELDDemoCampTier::Low) == ELDKillCause::CampLow && LDCapture::CampKillCause(ELDDemoCampTier::Mid) == ELDKillCause::CampMid
        && LDCapture::CampKillCause(ELDDemoCampTier::High) == ELDKillCause::CampHigh && LDCapture::CampKillCause(ELDDemoCampTier::Upper) == ELDKillCause::CampUpper
        && LDCapture::CampKillCause(ELDDemoCampTier::Elite) == ELDKillCause::CampElite
        && LDCapture::CampKillCause(ELDDemoCampTier::Ancient) == ELDKillCause::CampAncient
        && LDCapture::CampKillCause(ELDDemoCampTier::Boss) == ELDKillCause::Boss);
    {
        FLDKillFeedView Tiers = Feed;
        Tiers.Generation = 5;
        Tiers.Notices.Add({4, Sprayer, FGuid(), ELDKillCause::CampMid, 4000});
        Tiers.Notices.Add({5, Sprayer, FGuid(), ELDKillCause::CampUpper, 5000});
        FLDKillFeedView Scratch = LatestFeed;
        TestEqual(TEXT("Mid and Upper camp kill notices are valid wire values"), LDCapture::AcceptKillFeed(Tiers, Scratch, Error),
            ELDLobbyProjectionResult::Accepted);
    }
    FLDKillFeedView Scored = Feed;
    Scored.Generation = 4;
    Scored.Scores = {{Sprayer, 1, 1, 0}, {Result.Rows[1].ContenderId, 0, 1, 0}};
    TestEqual(TEXT("A feed with one score row per contender is accepted"), LDCapture::AcceptKillFeed(Scored, LatestFeed, Error),
        ELDLobbyProjectionResult::Accepted);
    BadFeed([](FLDKillFeedView& View) { View.Scores = {{FGuid(), 0, 0, 0}}; }, TEXT("A score row names a contender"));
    BadFeed([&Sprayer](FLDKillFeedView& View) { View.Scores = {{Sprayer, 1, 0, 0}, {Sprayer, 0, 1, 0}}; },
        TEXT("A contender has one score row"));
    BadFeed([](FLDKillFeedView& View) { View.Scores.SetNum(LDCapture::MaxScoreRows + 1); for (FLDScoreRow& Row : View.Scores) { Row.ContenderId = FGuid::NewGuid(); } },
        TEXT("The scoreboard has at most one row per seat"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCaptureProviderGateTest, "Lockdown.Rules.DemoCapture.ProviderGate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCaptureProviderGateTest::RunTest(const FString& Parameters)
{
    {
        LDMatchProviders::FScopedTestTable Empty({});
        TestEqual(TEXT("Normal start names every missing core provider"),
            LDMatchProviders::MissingForStart(false), FString(TEXT("Combat, Progression, Camps")));
    }
    FLDMatchProviderHooks Plain;
    FLDMatchProviderHooks Levels;
    Levels.ReadFinalLevel = [](const ALDGameMode&, const FGuid&, uint8& Level, FString&) { Level = 1; return true; };
    FLDMatchProviderHooks AI;
    AI.Prepare = [](ALDGameMode&, const FLDMatchStartContext&, FString&) { return true; };
    {
        LDMatchProviders::FScopedTestTable Partial({{ELDMatchProvider::Combat, Plain}, {ELDMatchProvider::Progression, Plain},
            {ELDMatchProvider::Camps, Plain}});
        TestEqual(TEXT("Progression must provide committed final levels"),
            LDMatchProviders::MissingForStart(false), FString(TEXT("Progression")));
    }
    {
        LDMatchProviders::FScopedTestTable Wired({{ELDMatchProvider::Combat, Plain}, {ELDMatchProvider::Progression, Levels},
            {ELDMatchProvider::Camps, Plain}});
        TestTrue(TEXT("Wired core providers open a human-only start"), LDMatchProviders::MissingForStart(false).IsEmpty());
        TestEqual(TEXT("AI slots require the opponent AI provider"),
            LDMatchProviders::MissingForStart(true), FString(TEXT("OpponentAI")));
    }
    {
        LDMatchProviders::FScopedTestTable WithAI({{ELDMatchProvider::Combat, Plain}, {ELDMatchProvider::Progression, Levels},
            {ELDMatchProvider::Camps, Plain}, {ELDMatchProvider::OpponentAI, AI}});
        TestTrue(TEXT("An AI provider that binds slots satisfies the AI gate"), LDMatchProviders::MissingForStart(true).IsEmpty());
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCaptureSessionTest, "Lockdown.Rules.DemoCapture.SessionEndgame",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCaptureSessionTest::RunTest(const FString& Parameters)
{
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("Isolated endgame fixture world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    auto* Instance = NewObject<ULDGameInstance>(GEngine);
    World->SetGameInstance(Instance);
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Host = World->SpawnActor<ALDPlayerController>();
    auto* Guest = World->SpawnActor<ALDPlayerController>();
    if (!Mode || !Public || !Host || !Guest) { AddError(TEXT("Fixture actors failed to spawn")); return false; }
    Host->SetAsLocalPlayerController();
    FString Error;
    uint32 Generation = 0;
    if (!TestTrue(TEXT("The room allocates its first match generation"), Instance->AllocateMatchGeneration(Generation, Error)))
    { return false; }
    Mode->GameState = Public;
    Mode->MatchContext = {Generation, FGuid::NewGuid()};
    Mode->MatchPhase = ELDMatchPhase::Lobby;
    Mode->RosterRevision = 1;
    Mode->bDemoWorld = Mode->bEntryAccepted = true;
    // The chosen name travels as ?LDName=; the engine's ?Name= (online subsystem nickname) never names a contender.
    FString Name;
    TestTrue(TEXT("An absent chosen name takes the explicit default"),
        LDMatchLifecycle::ResolveContenderName(TEXT("?listen?Name=Fak-B33A66484D3FB6B1"), Name, Error)
        && Name.Equals(LDMatchLifecycle::DefaultContenderName, ESearchCase::CaseSensitive));
    TestTrue(TEXT("The chosen name wins over the engine nickname and keeps its inner space"),
        LDMatchLifecycle::ResolveContenderName(TEXT("?Name=Fak-1?LDName=同学 乙?LDWire=4"), Name, Error)
        && Name.Equals(TEXT("同学 乙"), ESearchCase::CaseSensitive));
    for (const TCHAR* Bad : {TEXT("?LDName="), TEXT("?LDName= 同学"), TEXT("?LDName=a/b"), TEXT("?LDName=12345678901234567")})
    {
        TestTrue(TEXT("An empty, padded, reserved-character or overlong chosen name is refused explicitly"),
            !LDMatchLifecycle::ResolveContenderName(Bad, Name, Error) && Error.StartsWith(TEXT("InvalidName: ")) && Name.IsEmpty());
    }
    if (!TestTrue(TEXT("The Listen Host joins the room"), Mode->AdmitRoomMember(Host, Error))) { AddError(Error); return false; }
    auto* GuestName = World->SpawnActor<ALDPlayerState>();
    if (!TestNotNull(TEXT("Fixture player state"), GuestName)) { return false; }
    Guest->PlayerState = GuestName;
    GuestName->SetPlayerName(TEXT("Fak-B33A66484D3FB6B1D501039CE5B3D81C"));
    const uint64 RosterBefore = Mode->RosterRevision;
    TestTrue(TEXT("An online subsystem nickname is refused at admission, not shown, and the roster is unchanged"),
        !Mode->AdmitRoomMember(Guest, Error) && Error.StartsWith(TEXT("InvalidName: ")) && Mode->RosterRevision == RosterBefore
        && !Mode->Contenders.Contains(Guest));
    GuestName->SetPlayerName(TEXT("同学 乙"));
    if (!TestTrue(TEXT("The second human joins with the chosen name"), Mode->AdmitRoomMember(Guest, Error)))
    { AddError(Error); return false; }
    TestTrue(TEXT("Admission keeps the chosen name; a nameless fixture takes the explicit default"),
        Mode->Contenders.Find(Guest) && Mode->Contenders.Find(Guest)->Name.Equals(TEXT("同学 乙"), ESearchCase::CaseSensitive)
        && Mode->Contenders.Find(Host) && (Host->PlayerState
            ? Mode->Contenders.Find(Host)->Name.Equals(Host->PlayerState->GetPlayerName(), ESearchCase::CaseSensitive)
            : Mode->Contenders.Find(Host)->Name.Equals(LDMatchLifecycle::DefaultContenderName, ESearchCase::CaseSensitive)));
    const FGuid GuestId = Mode->ContenderId(Guest);

    int32 Closed = 0, Resets = 0, BuildsRead = 0;
    bool bBuildReadsAfterClose = true;
    FLDMatchReset LastReset;
    FLDMatchProviderHooks Progression;
    // #184: every contender at the approved level cap, past the old level-10 bound that faulted the result lock.
    Progression.ReadFinalLevel = [](const ALDGameMode&, const FGuid&, uint8& Level, FString&) { Level = uint8(LDDemoProgression::MaxLevel); return true; };
    Progression.ReadResultBuild = [&BuildsRead, &bBuildReadsAfterClose, GuestId](const ALDGameMode& Game, const FGuid& Contender,
        FLDResultBuild& Build, FString& Detail)
    {
        ++BuildsRead;
        bBuildReadsAfterClose &= !Game.IsGameplayWriteOpen(Game.GetMatchContext())
            && Game.ReadPublicMatch().Phase == ELDMatchPhase::Results;
        if (Contender == GuestId) { Detail = TEXT("fixture projection unavailable"); return false; }
        Build.bAvailable = true;
        Build.CatalogRoot = FString::ChrN(64, TEXT('a'));
        Build.Actives.Add({TEXT("active_one"), 0});
        return true;
    };
    Progression.MatchClosed = [&Closed](ALDGameMode&, const FLDMatchClosed& Info)
    { Closed += Info.Reason == ELDMatchEndReason::HostEnded && !Info.Winner.IsValid() ? 1 : 100; };
    Progression.MatchReset = [&Resets, &LastReset](ALDGameMode&, const FLDMatchReset& Reset, FString&)
    { ++Resets; LastReset = Reset; return true; };
    LDMatchProviders::FScopedTestTable Providers({{ELDMatchProvider::Progression, Progression}});

    // A running match without native bodies: only the core gate, clock and reducer matter here.
    auto* Opponent = World->SpawnActor<ALDPlayerController>();
    if (!TestNotNull(TEXT("A server AI controller"), Opponent)) { return false; }
    Mode->LobbyAISlots.Add(FGuid::NewGuid());
    const FGuid OldAI = Mode->LobbyAISlots[0];
    Mode->LockedAISlots = Mode->LobbyAISlots;
    Mode->MatchPhase = ELDMatchPhase::Starting;
    Mode->bAuthorityInitialized = true;
    if (!TestTrue(TEXT("The AI binds the frozen room slot"), Mode->RegisterAIContender(*Opponent, 0, Mode->MatchContext).Binding.IsValid()))
    { return false; }
    Mode->MatchPhase = ELDMatchPhase::Development;
    TestEqual(TEXT("No other build summary is read while the match is open"), BuildsRead, 0);
    TestTrue(TEXT("The approved timing starts the reducer"), Mode->CaptureReducer.Begin(120000, 3500, Error));
    FLDSessionRequest Request;
    Request.Key = {Generation, 1};
    Request.Command = ELDSessionCommand::EndMatch;
    Request.ExpectedRosterRevision = Mode->RosterRevision;
    TestTrue(TEXT("Only the Host can end the match"), Mode->ProcessSessionCommand(Guest, Request).Reason == ELDSessionReject::NotHost);
    const auto Ended = Mode->ProcessSessionCommand(Host, Request);
    TestTrue(TEXT("The Host ends the running match"), Ended.Outcome == ELDSessionOutcome::Committed && Mode->MatchPhase == ELDMatchPhase::Results);
    TestFalse(TEXT("Ending closes every gameplay write"), Mode->IsGameplayWriteOpen(Mode->MatchContext));
    TestEqual(TEXT("Cleanup runs once after the gate closed"), Closed, 1);
    const FLDResultView& Result = Public->MatchResult;
    TestTrue(TEXT("A host-ended result has no winner and lists every contender"),
        Result.Generation == Generation && Result.Reason == ELDMatchEndReason::HostEnded && !Result.Winner.IsValid()
        && Result.Rows.Num() == 3 && Result.Rows[0].FinalLevel == LDDemoProgression::MaxLevel && Result.DurationMs == Result.EndedAtMs - Result.StartedAtMs);
    TestTrue(TEXT("Public summaries are read only after the write gate closes"), BuildsRead == 3 && bBuildReadsAfterClose);
    TestTrue(TEXT("A missing presentation does not block the result or masquerade as an empty build"),
        Result.Rows[0].Build.bAvailable && !Result.Rows[1].Build.bAvailable && Result.Rows[2].Build.bAvailable);
    TestTrue(TEXT("The public circle names the locked result"),
        Public->PublicMatch.Phase == ELDMatchPhase::Results && Public->PublicMatch.ResultId == Result.ResultId);
    Request.Key.RequestSequence = 2;
    TestTrue(TEXT("A second end cannot replace the locked result"),
        Mode->ProcessSessionCommand(Host, Request).Reason == ELDSessionReject::MatchClosed && Closed == 1);

    // 再来一局 (App Spec §7): every present human may vote and withdraw; the room returns once they all agree.
    {
        const FGuid HostId = Mode->ContenderId(Host);
        FLDSessionRequest Vote;
        Vote.Command = ELDSessionCommand::VoteRematch;
        Vote.ExpectedRosterRevision = Mode->RosterRevision;
        Vote.Ready = true;
        Vote.Key = {Generation, 10};
        Vote.ExpectedResult = FGuid::NewGuid();
        TestTrue(TEXT("A vote on another result is stale"),
            Mode->ProcessSessionCommand(Guest, Vote).Reason == ELDSessionReject::StaleMatch && Mode->RematchVotes.IsEmpty());
        Vote.Key.RequestSequence = 11;
        Vote.ExpectedResult = Result.ResultId;
        TestTrue(TEXT("A guest votes without being the Host"), Mode->ProcessSessionCommand(Guest, Vote).Outcome == ELDSessionOutcome::Committed);
        TestTrue(TEXT("The public room lists the vote of the present humans"),
            Public->DemoLobby.RematchVotes == TArray<FGuid>{GuestId} && Public->DemoLobby.RematchHumans == 2
            && Public->DemoLobby.Phase == ELDMatchPhase::Results);
        TestFalse(TEXT("One of two votes does not return the room"), Mode->RematchAgreed());
        Vote.Key.RequestSequence = 12;
        Vote.Ready = false;
        TestTrue(TEXT("The guest withdraws the vote"),
            Mode->ProcessSessionCommand(Guest, Vote).Outcome == ELDSessionOutcome::Committed && Public->DemoLobby.RematchVotes.IsEmpty());
        Vote.Key = {Generation, 3};
        Vote.Ready = true;
        TestTrue(TEXT("The Host votes too"), Mode->ProcessSessionCommand(Host, Vote).Outcome == ELDSessionOutcome::Committed);
        Vote.Key = {Generation, 13};
        TestTrue(TEXT("With every present human in, the room agrees"),
            Mode->ProcessSessionCommand(Guest, Vote).Outcome == ELDSessionOutcome::Committed && Mode->RematchAgreed()
            && Mode->RematchVotes.Contains(HostId));
        Mode->ReturnForRematch(FGuid::NewGuid(), false);
        TestTrue(TEXT("A return for another result does nothing"), Mode->MatchPhase == ELDMatchPhase::Results);
        Vote.Key = {Generation, 14};
        Vote.Ready = false;
        TestTrue(TEXT("Withdrawing again before the return keeps the page open"),
            Mode->ProcessSessionCommand(Guest, Vote).Outcome == ELDSessionOutcome::Committed && !Mode->RematchAgreed());
        Mode->ReturnForRematch(Result.ResultId, true);
        TestTrue(TEXT("A vote withdrawn before the next tick keeps the page open"), Mode->MatchPhase == ELDMatchPhase::Results);
    }

    // A guest still disconnected at the return cannot resume into the Lobby, so it must not hold a seat there.
    Mode->FindContender(GuestId)->bDisconnected = true;
    // FL-09: a disconnected human holds neither the rest's early end nor the hotspot vote's.
    {
        int32 RestHumans = 0, VoteHumans = 0, Voted = 0;
        Mode->RestReady.Reset();
        Mode->RestReady.Add(Mode->ContenderId(Host));
        Mode->CountDailyVoters(VoteHumans, Voted);
        TestTrue(TEXT("A disconnected guest does not hold the rest's early end"), Mode->RestReadyAgreed(RestHumans) && RestHumans == 1);
        TestEqual(TEXT("A disconnected guest is not counted as a voter"), VoteHumans, 1);
        Mode->FindContender(GuestId)->bDisconnected = false;
        TestFalse(TEXT("A connected guest still has to ready"), Mode->RestReadyAgreed(RestHumans));
        Mode->FindContender(GuestId)->bDisconnected = true;
        Mode->RestReady.Reset();
    }
    Request.Key.RequestSequence = 6;
    Request.Command = ELDSessionCommand::ReturnToLobby;
    Request.ExpectedResult = FGuid::NewGuid();
    TestTrue(TEXT("Returning names the exact locked result"),
        Mode->ProcessSessionCommand(Host, Request).Reason == ELDSessionReject::StaleMatch && Mode->MatchPhase == ELDMatchPhase::Results);
    Request.Key.RequestSequence = 7;
    Request.ExpectedResult = Result.ResultId;
    const FGuid OldLedger = Mode->MatchContext.LedgerMatch;
    const auto Returned = Mode->ProcessSessionCommand(Host, Request);
    TestTrue(TEXT("The Host takes the room back to the Lobby"),
        Returned.Outcome == ELDSessionOutcome::Committed && Mode->MatchPhase == ELDMatchPhase::Lobby);
    TestTrue(TEXT("The next match has a new network and ledger identity"),
        Mode->MatchContext.Generation > Generation && Mode->MatchContext.LedgerMatch != OldLedger);
    TestTrue(TEXT("Every provider retired the old match once"), Resets == 1 && LastReset.Old.Generation == Generation
        && LastReset.New == Mode->MatchContext && !LastReset.bAbortedStart);
    TestTrue(TEXT("Returning to the Lobby clears the old result's votes"),
        Mode->RematchVotes.IsEmpty() && Public->DemoLobby.RematchVotes.IsEmpty() && Public->DemoLobby.RematchHumans == 0);
    TestTrue(TEXT("A disconnected guest is dropped and connected humans stay unready"),
        !Mode->FindContender(GuestId) && Mode->Contenders.Num() == 1 && !Mode->StateFor(Host)->bReady);
    TestTrue(TEXT("The result and reducer belong to the old match only"),
        !Mode->bResultLocked && !Mode->CaptureReducer.IsActive() && Public->PublicMatch.Generation == Mode->MatchContext.Generation
        && Public->PublicMatch.Phase == ELDMatchPhase::Lobby);
    const FLDLobbyView& ReturnedLobby = Public->DemoLobby;
    const FLDLobbyMember* NewAI = ReturnedLobby.Members.FindByPredicate([](const FLDLobbyMember& Member)
        { return Member.Kind == ELDContenderKind::OpponentAI; });
    TestTrue(TEXT("A returned AI slot explicitly names its old result rather than reusing its identity"),
        ReturnedLobby.PreviousResultId == Result.ResultId && NewAI && NewAI->ContenderId != OldAI
        && NewAI->PreviousAIContender == OldAI && LDCapture::PreviousLobbyResult(Result, ReturnedLobby, *NewAI));
    Request.Key.RequestSequence = 5;
    Request.Command = ELDSessionCommand::SetReady;
    Request.ExpectedResult.Invalidate();
    Request.Ready = true;
    Request.ExpectedRosterRevision = Mode->RosterRevision;
    TestTrue(TEXT("Old-generation commands cannot touch the new Lobby"),
        Mode->ProcessSessionCommand(Host, Request).Reason == ELDSessionReject::StaleMatch);
    Request.Key = {Mode->MatchContext.Generation, 1};
    TestTrue(TEXT("The new generation starts a fresh request window"),
        Mode->ProcessSessionCommand(Host, Request).Outcome == ELDSessionOutcome::Committed && Mode->StateFor(Host)->bReady);
    Mode->MatchPhase = ELDMatchPhase::Starting;
    TestTrue(TEXT("An aborted start can return to the Lobby"), Mode->RetireMatch(true, Error));
    const FLDLobbyMember* AbortedAI = Public->DemoLobby.Members.FindByPredicate([](const FLDLobbyMember& Member)
        { return Member.Kind == ELDContenderKind::OpponentAI; });
    TestTrue(TEXT("An aborted start retains the prior completed AI summary under the next fresh slot"),
        AbortedAI && AbortedAI->PreviousAIContender == OldAI
        && LDCapture::PreviousLobbyResult(Public->MatchResult, Public->DemoLobby, *AbortedAI));
    Request.Key = {Mode->MatchContext.Generation, 1};
    Request.Command = ELDSessionCommand::SetAICount;
    Request.Ready = false;
    Request.AICount = 0;
    Request.ExpectedRosterRevision = Mode->RosterRevision;
    TestTrue(TEXT("The previous AI slot can be removed"), Mode->ProcessSessionCommand(Host, Request).Outcome == ELDSessionOutcome::Committed);
    Request.Key.RequestSequence = 2;
    Request.AICount = 1;
    Request.ExpectedRosterRevision = Mode->RosterRevision;
    TestTrue(TEXT("A fresh AI slot can be added"), Mode->ProcessSessionCommand(Host, Request).Outcome == ELDSessionOutcome::Committed);
    const FLDLobbyMember* AddedAI = Public->DemoLobby.Members.FindByPredicate([](const FLDLobbyMember& Member)
        { return Member.Kind == ELDContenderKind::OpponentAI; });
    TestTrue(TEXT("A removed and re-added AI never inherits the removed slot's previous build"),
        AddedAI && !AddedAI->PreviousAIContender.IsValid()
        && !LDCapture::PreviousLobbyResult(Public->MatchResult, Public->DemoLobby, *AddedAI));
    return true;
}

#endif
