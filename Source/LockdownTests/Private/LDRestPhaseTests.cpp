#include "Framework/LDMatchTimeline.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Character/LDCharacter.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDTacticalRules.h"
#include "Development/LDDemoContentCatalog.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/LDGameMode.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "LDTestApprovedFixture.h"

// Rest phases (APP_SPEC §2.1): the pure timeline reducer and the Combat side of the phase-boundary resource policy and the
// combat-free rest on the city map.
namespace
{
bool RestTimelineParameters(FAutomationTestBase& Test, FLDTimelineParameters& Out)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    FString Error;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    return Test.TestTrue(TEXT("The approved content yields the timeline: ") + Error,
        FLDTimelineParameters::FromContent(Catalog->Get().Parameters, Out, Error));
}

const FLDTimelineEvent* FindEvent(const TArray<FLDTimelineEvent>& Events, ELDTimelineEventKind Kind)
{
    return Events.FindByPredicate([Kind](const FLDTimelineEvent& Event) { return Event.Kind == Kind; });
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRestTimelineTest, "Lockdown.Rules.DemoRest.Timeline",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDRestTimelineTest::RunTest(const FString& Parameters)
{
    FLDTimelineParameters P;
    if (!RestTimelineParameters(*this, P)) { return false; }
    bool bGood = TestTrue(TEXT("The approved durations (s): fields 180/240/300, R0 build 57, rest build 117, return 3"),
        P.FieldSegmentMs[0] == 180000 && P.FieldSegmentMs[1] == 240000 && P.FieldSegmentMs[2] == 300000
        && P.OpeningBuildMs == 57000 && P.BuildMs == 117000 && P.ReturnMs == 3000);
    bGood &= TestTrue(TEXT("Segment ends are cumulative"), P.SegmentEndT(0) == 180000 && P.SegmentEndT(1) == 420000
        && P.SegmentEndT(2) == 720000 && P.SegmentEndT(3) == 0);
    FString Error;
    {
        FLDMatchTimeline Paused;
        TArray<FLDTimelineEvent> Events;
        bGood &= TestTrue(TEXT("Pause fixture begins"), Paused.Begin(P, 0, Error));
        bGood &= TestTrue(TEXT("Opening rest can freeze its own countdown"), Paused.DevSetCountdownPaused(true, 1000, Error));
        bGood &= TestEqual(TEXT("A paused deadline is not scheduled on the advancing authority clock"), Paused.NextDueMs(), int64(MAX_int64));
        bGood &= TestTrue(TEXT("The world can advance far beyond a paused deadline without transitioning"),
            Paused.Advance(500000, true, true, Events, Error) && Events.IsEmpty() && Paused.IsRest());
        bGood &= TestTrue(TEXT("The published pause carries its exact clock anchor"),
            Paused.MakeView(1, 1).bCountdownPaused && Paused.MakeView(1, 1).CountdownPausedAtMs == 1000);
        bGood &= TestTrue(TEXT("Resume keeps the remaining time rather than catching up"),
            Paused.DevSetCountdownPaused(false, 501000, Error) && Paused.GetStepEndsAtMs() == P.OpeningBuildMs + 500000);
        bGood &= TestTrue(TEXT("Return after resumed rest"), Paused.Advance(P.OpeningBuildMs + 500000, true, true, Events, Error));
        const int64 FieldStart = P.OpeningBuildMs + 500000 + P.ReturnMs;
        Events.Reset();
        bGood &= TestTrue(TEXT("Field begins through real timeline transitions"), Paused.Advance(FieldStart, true, true, Events, Error) && Paused.IsFieldRunning());
        bGood &= TestTrue(TEXT("Field countdown pauses"), Paused.DevSetCountdownPaused(true, FieldStart + 5000, Error));
        bGood &= TestEqual(TEXT("Authority field progress stays fixed while world time advances"), Paused.FieldMsAt(FieldStart + 900000), int64(5000));
        bGood &= TestEqual(TEXT("Client field countdown agrees with the authority"), LDMatchTimeline::FieldNowFromView(Paused.MakeView(1, 2), FieldStart + 900000), int64(5000));
        bGood &= TestTrue(TEXT("Resume is idempotent and keeps the elapsed field progress"),
            Paused.DevSetCountdownPaused(false, FieldStart + 105000, Error)
            && Paused.DevSetCountdownPaused(false, FieldStart + 105000, Error)
            && Paused.FieldMsAt(FieldStart + 110000) == 10000);
        const int64 Due = Paused.NextDueMs();
        bGood &= TestTrue(TEXT("Advancing the countdown brings the segment end and the field progress forward together"),
            Paused.DevAdvanceCountdown(60000, Error) && Paused.NextDueMs() == Due - 60000
            && Paused.FieldMsAt(FieldStart + 110000) == 70000);
        bGood &= TestFalse(TEXT("A paused countdown does not advance"),
            Paused.DevSetCountdownPaused(true, FieldStart + 111000, Error) && Paused.DevAdvanceCountdown(1000, Error));
    }
    {
        FLDMatchTimeline Skip;
        TArray<FLDTimelineEvent> SkipEvents;
        bGood &= TestTrue(TEXT("DEV preparation fixture begins"), Skip.Begin(P, 0, Error));
        bGood &= TestTrue(TEXT("Skip locks the build and requests a real field return immediately"),
            Skip.DevFinishPreparation(1000, SkipEvents, Error) && Skip.GetStep() == ELDRestStep::Return
            && Skip.IsEntryDue(1000) && FindEvent(SkipEvents, ELDTimelineEventKind::LockBuild)
            && !FindEvent(SkipEvents, ELDTimelineEventKind::EnterField));
        SkipEvents.Reset();
        bGood &= TestTrue(TEXT("An unready skipped entry waits; T stays frozen"),
            Skip.Advance(1000, false, false, SkipEvents, Error) && SkipEvents.IsEmpty() && Skip.IsRest());
        bGood &= TestTrue(TEXT("The ready entry starts T at its actual commit"),
            Skip.Advance(1050, false, true, SkipEvents, Error) && Skip.IsFieldRunning()
            && Skip.FieldMsAt(1050) == 0 && FindEvent(SkipEvents, ELDTimelineEventKind::EnterField));
        SkipEvents.Reset();
        bGood &= TestFalse(TEXT("A repeated skip cannot advance a running field"), Skip.DevFinishPreparation(1051, SkipEvents, Error));
        bGood &= TestTrue(TEXT("Rejected skip leaves the stage and T unchanged"), Skip.IsFieldRunning() && Skip.FieldMsAt(1051) == 1);
    }
    {
        FLDTimelineParameters Bad = P;
        Bad.ReturnMs = 0;
        bGood &= TestFalse(TEXT("A zero step is refused"), Bad.Validate(Error));
        Bad = P;
        Bad.FieldSegmentMs[1] = 0;
        bGood &= TestFalse(TEXT("A zero field segment is refused"), Bad.Validate(Error));
    }

    // Every instant below follows from the approved durations checked above.
    const int64 Seg1 = P.FieldSegmentMs[0], Seg2 = P.FieldSegmentMs[1], Seg3 = P.FieldSegmentMs[2];
    FLDMatchTimeline Line;
    const int64 Start = 1000;
    TArray<FLDTimelineEvent> Events;
    if (!TestTrue(TEXT("The match begins in R0 build"), Line.Begin(P, Start, Error))) { AddError(Error); return false; }
    bGood &= TestTrue(TEXT("R0: rest 0, build step, T frozen at 0, build open"),
        Line.IsRest() && Line.GetRestIndex() == 0 && Line.GetStep() == ELDRestStep::Build && Line.FieldMsAt(Start + 20000) == 0
        && Line.IsRestBuildOpen() && !Line.IsFieldRunning() && Line.NextDueMs() == Start + P.OpeningBuildMs);
    bGood &= TestTrue(TEXT("Without the lock permission the due build lock waits"),
        Line.Advance(Start + P.OpeningBuildMs, false, true, Events, Error) && Events.IsEmpty() && Line.IsBuildLockDue(Start + P.OpeningBuildMs));
    bGood &= TestTrue(TEXT("The build lock goes straight to the return countdown"),
        Line.Advance(Start + P.OpeningBuildMs, true, true, Events, Error)
        && FindEvent(Events, ELDTimelineEventKind::LockBuild) && Line.GetStep() == ELDRestStep::Return && !Line.IsRestBuildOpen()
        && Line.NextDueMs() == Start + P.OpeningBuildMs + P.ReturnMs);
    Events.Reset();
    const int64 Field1 = Start + P.OpeningBuildMs + P.ReturnMs;
    bGood &= TestTrue(TEXT("The return countdown ends in field 1 at T=0"), Line.Advance(Field1, true, true, Events, Error)
        && FindEvent(Events, ELDTimelineEventKind::EnterField) && Line.GetStage() == ELDMatchStage::Field
        && Line.GetFieldSegment() == 0 && Line.FieldMsAt(Field1) == 0 && Line.IsFieldRunning());
    bGood &= TestTrue(TEXT("T runs with the authority clock in the field"), Line.FieldMsAt(Field1 + 12345) == 12345);
    bGood &= TestTrue(TEXT("Field timers are converted to authority ms inside the segment only"),
        Line.FieldDueAuthorityMs(Field1, 45000) == Field1 + 45000 && Line.FieldDueAuthorityMs(Field1, Seg1 + 1) == MAX_int64
        && Line.FieldDueAuthorityMs(Field1 + 50000, 45000) == MAX_int64);
    bGood &= TestTrue(TEXT("Field 1 ends after its own length"), Line.NextDueMs() == Field1 + Seg1
        && Line.MakeView(1, 1).FieldEndT == Seg1);
    Events.Reset();
    const int64 Rest1 = Field1 + Seg1;
    bGood &= TestTrue(TEXT("The segment end enters R1 with T frozen"), Line.Advance(Rest1, false, true, Events, Error)
        && FindEvent(Events, ELDTimelineEventKind::EnterRest) && Line.GetRestIndex() == 1 && Line.FieldMsAt(Rest1 + 99999) == Seg1
        && Line.NextDueMs() == Rest1 + P.BuildMs && Line.FieldDueAuthorityMs(Rest1, Seg1 + 20000) == MAX_int64);
    bGood &= TestTrue(TEXT("A mid rest is its build window and the return, without any PK step"),
        Line.Advance(Rest1 + P.BuildMs, true, true, Events, Error) && Line.GetStep() == ELDRestStep::Return
        && Line.NextDueMs() == Rest1 + P.BuildMs + P.ReturnMs
        && !Events.ContainsByPredicate([](const FLDTimelineEvent& Event) { return uint8(Event.Step) > uint8(ELDRestStep::Build) && Event.Step != ELDRestStep::Return; }));
    while (Line.GetStage() == ELDMatchStage::Rest) { Line.Advance(Line.NextDueMs(), true, true, Events, Error); }
    const int64 Field2 = Rest1 + P.BuildMs + P.ReturnMs;
    bGood &= TestTrue(TEXT("Field 2 resumes at the T where segment 1 ended and lasts its own length"), Line.GetFieldSegment() == 1
        && Line.FieldMsAt(Field2) == Seg1 && Line.NextDueMs() == Field2 + Seg2 && Line.MakeView(1, 2).FieldEndT == Seg1 + Seg2);
    while (Line.GetStage() != ELDMatchStage::Field || Line.GetFieldSegment() != 2) { Line.Advance(Line.NextDueMs(), true, true, Events, Error); }
    const int64 Field3 = Line.GetStepEndsAtMs() - Seg3;
    bGood &= TestTrue(TEXT("Field 3 runs from the end of segment 2"), Line.FieldMsAt(Field3) == Seg1 + Seg2);
    Line.Advance(Line.NextDueMs(), false, true, Events, Error);
    bGood &= TestTrue(TEXT("R3 at the end of segment 3"), Line.GetRestIndex() == 3 && Line.FieldMsAt(Line.NextDueMs()) == Seg1 + Seg2 + Seg3);
    Line.Advance(Line.NextDueMs(), true, true, Events, Error);
    bGood &= TestTrue(TEXT("The final build deadline returns everyone to the final field"), Line.GetStep() == ELDRestStep::Return);
    Events.Reset();
    const int64 Final = Line.NextDueMs();
    const int64 TimedT = Seg1 + Seg2 + Seg3;
    bGood &= TestTrue(TEXT("R3 returns to final field; the showdown owner, not the growth timeline, schedules its end"),
        Line.Advance(Final, true, true, Events, Error) && Line.GetStage() == ELDMatchStage::FinalField
        && FindEvent(Events, ELDTimelineEventKind::EnterField)->FieldSegment == 3 && Line.NextDueMs() == MAX_int64
        && Line.FieldMsAt(Final + 60000) == TimedT + 60000);
    const FLDTimelineView View = Line.MakeView(3, 7);
    bGood &= TestTrue(TEXT("Clients derive the same T from the public view"),
        LDMatchTimeline::FieldNowFromView(View, Final + 60000) == TimedT + 60000 && View.FieldEndT == -1);
    // R0 60 s, three fields 180/240/300 s and three 120 s rests: the final field starts 1140 s after match start.
    bGood &= TestEqual(TEXT("The final field starts 1140 s after match start"), Final - Start, int64(1140000));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRestReadyEarlyTest, "Lockdown.Rules.DemoRest.ReadyEarly",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDRestReadyEarlyTest::RunTest(const FString& Parameters)
{
    FLDTimelineParameters P;
    if (!RestTimelineParameters(*this, P)) { return false; }
    FLDMatchTimeline Line;
    FString Error;
    bool bChanged = false;
    bool bGood = TestTrue(TEXT("Begin the approved opening rest"), Line.Begin(P, 1000, Error));
    TArray<FLDTimelineEvent> Events;
    while (Line.GetRestIndex() != 1 || !Line.IsRest()) { Line.Advance(Line.NextDueMs(), true, true, Events, Error); }
    const int64 Ready = Line.GetStepEndsAtMs() - P.BuildMs + 4000;
    bGood &= TestTrue(TEXT("R1 opens on its build window with T frozen at segment 1 end"),
        Line.GetStep() == ELDRestStep::Build && Line.FieldMsAt(Ready) == P.FieldSegmentMs[0]);
    bGood &= TestTrue(TEXT("All ready ends a mid rest build step at once"),
        Line.FinishBuildEarly(Ready, bChanged, Error) && bChanged && Line.GetStepEndsAtMs() == Ready && Line.IsBuildLockDue(Ready));
    Events.Reset();
    bGood &= TestTrue(TEXT("The lock then runs the whole return countdown"),
        Line.Advance(Ready, true, true, Events, Error) && Line.GetStep() == ELDRestStep::Return
        && Line.GetStepEndsAtMs() == Ready + P.ReturnMs);
    bGood &= TestFalse(TEXT("Ready cannot skip the return countdown"), Line.FinishBuildEarly(Ready + 1, bChanged, Error));
    FLDMatchTimeline Opening;
    bGood &= TestTrue(TEXT("All ready ends the opening rest at once"), Opening.Begin(P, 1000, Error)
        && Opening.FinishBuildEarly(3000, bChanged, Error) && bChanged && Opening.GetStepEndsAtMs() == 3000 && Opening.IsBuildLockDue(3000));
    bGood &= TestTrue(TEXT("A new match restores the full opening window"), Line.Begin(P, 20000, Error)
        && Line.GetStepEndsAtMs() == 20000 + P.OpeningBuildMs);
    return bGood;
}

// The Combat side of the phase boundary (approved §8) and of the shared rest space: a frozen world body takes nothing and
// regenerates nothing, rest groups never touch each other or the field, the phase refill readies every track (a forgotten
// active's too) and the phase cleanup ends every control, mark, shield and in-flight effect without inventing a hit.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRestPhaseTest, "Lockdown.Rules.DemoRest.PhasePolicy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDRestPhaseTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("An isolated rest world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Driver = World->SpawnActor<ALDCombatDirector>();
    ALDCharacter* OwnerA = World->SpawnActor<ALDCharacter>();
    ALDCharacter* OwnerB = World->SpawnActor<ALDCharacter>();
    ALDCharacter* Monster = World->SpawnActor<ALDCharacter>();
    if (!Mode || !Public || !Driver || !OwnerA || !OwnerB || !Monster) { AddError(TEXT("Fixture actors failed to spawn")); return false; }
    Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
    Mode->GameState = Public;
    World->CopyGameState(Mode, Public);
    Mode->MatchContext = {9, FGuid::NewGuid()};
    Mode->MatchPhase = ELDMatchPhase::Rest;
    Mode->Combat = Driver;
    Mode->DemoContent = Catalog;
    Mode->AuthorityStep = {Mode->MatchContext, 1, 0, 0};
    const FGuid A(0x198C, 1, 0, 1), B(0x198C, 1, 0, 3), Camp(0x198C, 1, 0, 4);
    const auto State = [](ELDVictimKind Kind, const FGuid& Id, const FGuid& Group)
    {
        FLDBodyCombatState S;
        S.Identity = FGuid::NewGuid();
        S.Victim = {Kind, Id, 1};
        S.Resources.HpP2 = 50000;
        S.Resources.MaxHpP2 = 100000;
        S.Resources.Revision = 1;
        S.IsolationGroup = Group;
        return S;
    };
    Driver->Bodies.Add(OwnerA, State(ELDVictimKind::Contender, A, ALDGameMode::RestIsolationGroup()));
    Driver->Bodies.Add(OwnerB, State(ELDVictimKind::Contender, B, ALDGameMode::RestIsolationGroup()));
    Driver->Bodies.Add(Monster, State(ELDVictimKind::CampMember, Camp, FGuid()));
    FLDBodyCombatState& SA = Driver->Bodies.FindChecked(OwnerA);
    FLDBodyCombatState& SB = Driver->Bodies.FindChecked(OwnerB);
    FLDBodyCombatState& SM = Driver->Bodies.FindChecked(Monster);
    {
        SA.IsolationGroup = SB.IsolationGroup = FGuid();
        TestFalse(TEXT("Field contenders can normally attack each other"), Driver->IsIsolated(B, SA));
        Mode->DevPeaceful.Add(A);
        TestTrue(TEXT("Peaceful mode blocks hostile contender and monster targeting"),
            Driver->IsIsolated(B, SA) && Driver->IsIsolated(Camp, SA));
        for (const FGuid& Source : {B, Camp})
        {
            FLDCombatHit Hit;
            Hit.HitId = FGuid::NewGuid();
            Hit.SourceEntity = Source;
            Hit.Target = {SA.Victim, SA.Identity};
            const int64 Hp = SA.Resources.HpP2;
            FString HitError;
            TestTrue(TEXT("An incoming hit is discarded without changing resources"),
                Driver->ApplyHit(Hit, HitError) && SA.Resources.HpP2 == Hp);
        }
        TestFalse(TEXT("Peaceful mode preserves visibility"), Driver->IsHiddenFrom(B, {SA.Victim, SA.Identity}));
        FLDControlApplication Stun;
        Stun.Kind = ELDControlKind::Stun;
        Stun.SourceEntity = B;
        Stun.DurationMs = 1000;
        Stun.EffectId = FGuid::NewGuid();
        bool Applied = true;
        FString Error;
        TestTrue(TEXT("Peaceful mode blocks direct hostile control"),
            Driver->CommitControl(SA, Stun, 0, Applied, Error) && !Applied && SA.Stuns.IsEmpty());
        TestFalse(TEXT("Peaceful mode leaves other contenders attackable"), Driver->IsIsolated(A, SB));
        Mode->DevPeaceful.Reset();
        TestFalse(TEXT("Turning peaceful mode off restores hostile targeting"), Driver->IsIsolated(B, SA));
        SA.IsolationGroup = SB.IsolationGroup = ALDGameMode::RestIsolationGroup();
    }
    bool bGood = TestTrue(TEXT("Rest players are visible, but cannot damage or control one another"),
        Driver->IsIsolated(A, SB) && Driver->IsIsolated(B, SA)
        && !Driver->IsHiddenFrom(A, {SB.Victim, SB.Identity}) && !Driver->IsHiddenFrom(B, {SA.Victim, SA.Identity}));
    {
        FLDControlApplication Control;
        Control.Kind = ELDControlKind::Stun;
        Control.SourceEntity = A;
        Control.DurationMs = 1000;
        Control.EffectId = FGuid::NewGuid();
        bool bApplied = true;
        FString Error;
        bGood &= TestTrue(TEXT("Direct control paths also reject a rest player without advancing control state"),
            Driver->CommitControl(SB, Control, 0, bApplied, Error) && !bApplied && SB.Stuns.IsEmpty());
    }
    bGood &= TestTrue(TEXT("The field is out of reach of a rest group and back"), Driver->IsIsolated(A, SM) && Driver->IsIsolated(Camp, SA));
    SM.bSuspended = true;
    bGood &= TestTrue(TEXT("A frozen world body stays in sight of a rest body on the city map"),
        !Driver->IsHiddenFrom(A, {SM.Victim, SM.Identity}) && Driver->IsIsolated(A, SM));
    SA.IsolationGroup = FGuid();
    bGood &= TestTrue(TEXT("A frozen world body is out of reach even from the field, and reaches nobody"),
        Driver->IsIsolated(A, SM) && Driver->IsIsolated(Camp, SA));
    // Frozen bodies consume their interval without recovery.
    {
        LDTactical::FOutOfCombatRecovery Recovery;
        Recovery.DelayMs = 1;
        Recovery.MaxHPBpPerSec = 10000;
        FString Error;
        const int64 HpBefore = SM.Resources.HpP2;
        bGood &= TestTrue(TEXT("Regeneration settles"), Driver->RegenerateBodies(Recovery, 5000, Error));
        bGood &= TestTrue(TEXT("A frozen body keeps its HP and its regeneration clock moves on"),
            SM.Resources.HpP2 == HpBefore && SM.RegenThroughMs == 5000);
    }
    {
        const FLDDemoMomentumParameters& Momentum = Catalog->Get().Parameters.Momentum;
        FLDBodyCombatState Field = SA, Rest = SB;
        Field.AttributeProjection.Final.MomentumRegenPerSec = Rest.AttributeProjection.Final.MomentumRegenPerSec = Momentum.CombatPerSec;
        FString Error;
        for (const bool bEngaged : {false, true})
        {
            Field.MomentumEngagedAtMs = Rest.MomentumEngagedAtMs = bEngaged ? TOptional<int64>(5000) : TOptional<int64>();
            Field.MomentumMicroP2 = Rest.MomentumMicroP2 = 0;
            int64 FieldP2 = 0, RestP2 = 0;
            bGood &= TestTrue(TEXT("Passive momentum settles in the field and in rest: ") + Error,
                Driver->SettleMomentum(Field, Momentum, 5000, 5100, FieldP2, Error)
                && Driver->SettleMomentum(Rest, Momentum, 5000, 5100, RestP2, Error));
            bGood &= TestTrue(bEngaged ? TEXT("Engaged recovery triples in rest") : TEXT("Idle recovery triples in rest"),
                FieldP2 > 0 && RestP2 == FieldP2 * 3);
        }
        Field.MomentumEngagedAtMs.Reset();
        Rest.MomentumEngagedAtMs.Reset();
        Field.MomentumMicroP2 = Rest.MomentumMicroP2 = 0;
        int64 FieldP2 = Momentum.StartP2 + 2000, RestP2 = FieldP2;
        bGood &= TestTrue(TEXT("Rest leaves the downward idle drift at its normal speed"),
            Driver->SettleMomentum(Field, Momentum, 5000, 5100, FieldP2, Error)
            && Driver->SettleMomentum(Rest, Momentum, 5000, 5100, RestP2, Error)
            && RestP2 == FieldP2 && RestP2 < Momentum.StartP2 + 2000);
    }
    // Phase cleanup and refill under a RespawnsAndWorld permit.
    FLDCombatEntityRecord& Record = Driver->Records.Add(A);
    Record.Kind = ELDVictimKind::Contender;
    Record.Entity = A;
    FLDCombatTrack& Bound = Record.Tracks.AddDefaulted_GetRef();
    Bound.IssuedCooldownId = FGuid::NewGuid();
    Bound.DefinitionId = TEXT("craft_q_targeted");
    Bound.ReadyAtMs = 90000;
    FLDCombatTrack& Forgotten = Record.Tracks.AddDefaulted_GetRef();
    Forgotten.IssuedCooldownId = FGuid::NewGuid();
    Forgotten.DefinitionId = TEXT("craft_w_self");
    Forgotten.ReadyAtMs = 120000;
    Record.NextAttackAtMs = 70000;
    SA.Roots.AddDefaulted();
    SA.Roots[0].ExpiresAtMs = 99999;
    const FGuid PhaseShieldId = FGuid::NewGuid();
    SA.Shield = FLDCombatShield{PhaseShieldId, FGuid::NewGuid(), 99999};
    SA.Resources.ShieldP2 = 3000;
    SA.Burn.Layers.AddDefaulted();
    Driver->PendingHits.AddDefaulted();
    Driver->Projectiles.AddDefaulted();
    for (int32 Tick = 0; Tick < 100; ++Tick) { World->Tick(LEVELTICK_TimeOnly, .1f); }
    const int64 HpBeforePhase = SA.Resources.HpP2;
    FString Error;
    int32 Cancelled = INDEX_NONE;
    bool bReady = false;
    int64 HpAfterCleanup = -1;
    const bool bRan = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, 6000) == ELDCommitReject::None
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::RespawnsAndWorld, [&](const FLDGameplayWritePermit& Permit)
        {
            Cancelled = Driver->CancelAllForPhase(Permit);
            bReady = Driver->ReadyAllForPhase(A, Permit, Error);
            HpAfterCleanup = SA.Resources.HpP2;
            return Cancelled != INDEX_NONE && bReady;
        }, Error)
        && Mode->FinishAuthorityStep(*Driver, Error);
    if (!TestTrue(TEXT("The phase boundary step runs: ") + Error, bRan)) { return false; }
    bGood &= TestEqual(TEXT("Both in-flight effects are cancelled by the phase"), Cancelled, 2);
    bGood &= TestTrue(TEXT("Nothing in flight survives and no hit was invented"), Driver->PendingHits.IsEmpty() && Driver->Projectiles.IsEmpty());
    bGood &= TestTrue(TEXT("Controls, shields and burns end on every body"),
        SA.Roots.IsEmpty() && !SA.Shield.IsSet() && SA.Resources.ShieldP2 == 0 && SA.Burn.Layers.IsEmpty());
    bGood &= TestTrue(TEXT("The phase leaves HP alone (new lives start full by construction)"), HpAfterCleanup == HpBeforePhase);
    bGood &= TestTrue(TEXT("Every cooldown, the forgotten active's held track included, and the basic cadence are ready"),
        Record.Tracks[0].ReadyAtMs == 6000 && Record.Tracks[1].ReadyAtMs == 6000 && Record.NextAttackAtMs == 6000
        && Record.Tracks[1].IssuedCooldownId == Forgotten.IssuedCooldownId);
    return bGood;
}

// #406 rest training: in a mid rest the camps are the training targets. A rest life hits a camp and the camp hits back,
// PvP stays off, nobody in the rest group drops below 1 HP (no death, so no XP, drop or offer, and no match fact), and
// the next field stands the camp's new life at full HP outside the rest group.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRestCampTrainingTest, "Lockdown.Rules.DemoRest.CampTraining",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDRestCampTrainingTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoMonsterDefinition* Monster = Catalog->Get().Monsters.FindByPredicate(
        [](const FLDDemoMonsterDefinition& Row) { return Row.Tier != ELDDemoCampTier::Boss; });
    if (!TestNotNull(TEXT("The catalog has a camp monster"), Monster)) { return false; }
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("An isolated rest world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    auto* Mode = World->SpawnActor<ALDGameMode>();
    auto* Public = World->SpawnActor<ALDGameState>();
    auto* Driver = World->SpawnActor<ALDCombatDirector>();
    ALDCharacter* PlayerA = World->SpawnActor<ALDCharacter>();
    ALDCharacter* PlayerB = World->SpawnActor<ALDCharacter>();
    ALDCharacter* CampActor = World->SpawnActor<ALDCharacter>();
    ALDCharacter* NextCampActor = World->SpawnActor<ALDCharacter>();
    if (!Mode || !Public || !Driver || !PlayerA || !PlayerB || !CampActor || !NextCampActor) { AddError(TEXT("Fixture actors failed to spawn")); return false; }
    Mode->bDemoWorld = Mode->bEntryAccepted = Mode->bAuthorityInitialized = true;
    Mode->GameState = Public;
    World->CopyGameState(Mode, Public);
    Mode->MatchContext = {11, FGuid::NewGuid()};
    Mode->MatchPhase = ELDMatchPhase::Rest;
    Mode->Combat = Driver;
    Mode->DemoContent = Catalog;
    Mode->AuthorityStep = {Mode->MatchContext, 1, 0, 0};
    const FGuid A(0x406C, 1, 0, 1), B(0x406C, 1, 0, 2), Camp(0x406C, 1, 0, 3);
    for (const TPair<ALDCharacter*, FGuid>& Player : {TPair<ALDCharacter*, FGuid>(PlayerA, A), TPair<ALDCharacter*, FGuid>(PlayerB, B)})
    {
        FLDBodyCombatState S;
        S.Identity = FGuid::NewGuid();
        S.Victim = {ELDVictimKind::Contender, Player.Value, 1};
        S.Resources.HpP2 = S.Resources.MaxHpP2 = 100000;
        S.Resources.Revision = 1;
        S.IsolationGroup = ALDGameMode::RestIsolationGroup();
        Driver->Bodies.Add(Player.Key, MoveTemp(S));
        FLDCombatEntityRecord& Record = Driver->Records.Add(Player.Value);
        Record.Kind = ELDVictimKind::Contender;
        Record.Entity = Player.Value;
    }
    FLDCombatEntityRecord& CampRecord = Driver->Records.Add(Camp);
    CampRecord.Kind = ELDVictimKind::CampMember;
    CampRecord.Entity = Camp;
    const FName MonsterId(*Monster->Id);
    FString Error;
    // A camp member's real body, then its training: it joins the rest group like a rest life.
    FLDCombatBodyRef CampRef;
    // The authority clock runs on the world's time, like the phase policy test's.
    for (int32 Tick = 0; Tick < 30; ++Tick) { World->Tick(LEVELTICK_TimeOnly, .1f); }
    const ELDCommitReject Began = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, 1000);
    if (!TestTrue(FString::Printf(TEXT("The first authority step begins (%d)"), int32(Began)), Began == ELDCommitReject::None)) { return false; }
    bool bPrepared = Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::RespawnsAndWorld, [&](const FLDGameplayWritePermit& Permit)
        {
            FLDBodyCombatState S;
            if (!Driver->PrepareCampMemberBody(*CampActor, {ELDVictimKind::CampMember, Camp, 1}, MonsterId, 0, ELDCampAffix::None,
                false, {}, Permit, S, Error)) { return false; }
            CampRef = {S.Victim, S.Identity};
            Driver->Bodies.Add(CampActor, MoveTemp(S));
            return Driver->SetRestIsolation(CampRef, true, Permit, Error);
        }, Error)
        && Mode->FinishAuthorityStep(*Driver, Error);
    if (!TestTrue(TEXT("The camp member stands and joins the rest group: ") + Error, bPrepared)) { return false; }
    FLDBodyCombatState& SA = Driver->Bodies.FindChecked(PlayerA);
    FLDBodyCombatState& SC = Driver->Bodies.FindChecked(CampActor);
    const FLDCombatBodyRef ARef{SA.Victim, SA.Identity};

    bool bGood = TestTrue(TEXT("A rest life reaches a training camp and the camp reaches it back"),
        !Driver->IsIsolated(A, SC) && !Driver->IsIsolated(Camp, SA));
    bGood &= TestTrue(TEXT("PvP stays off: one rest life never reaches another"), Driver->IsIsolated(B, SA));

    const auto Strike = [&](const FGuid& Source, const FLDCombatBodyRef& SourceBody, const FLDCombatBodyRef& Target)
    {
        FLDCombatHit Hit;
        Hit.HitId = Hit.EffectId = FGuid::NewGuid();
        Hit.Target = Target;
        Hit.SourceBody = SourceBody;
        Hit.SourceEntity = Hit.CreditOwner = Source;
        Hit.HitClass = ELDCombatHitClass::Ability;
        Hit.BaseP2 = 100000000;
        FString HitError;
        const bool bApplied = Driver->ApplyHit(Hit, HitError);
        if (!bApplied) { AddError(TEXT("The hit failed: ") + HitError); }
        return bApplied;
    };
    bGood &= TestTrue(TEXT("A lethal hit on a training camp leaves it at 1 HP and locks no death"),
        Strike(A, ARef, CampRef) && SC.Resources.HpP2 == ALDCombatDirector::RestHPFloorP2 && !SC.bPendingDeath
        && Driver->PendingDeaths.IsEmpty());
    bGood &= TestTrue(TEXT("Hitting a camp at the floor keeps it there"),
        Strike(A, ARef, CampRef) && SC.Resources.HpP2 == ALDCombatDirector::RestHPFloorP2 && !SC.bPendingDeath);
    bGood &= TestTrue(TEXT("A camp's lethal hit leaves the rest life at 1 HP and locks no death"),
        Strike(Camp, CampRef, ARef) && SA.Resources.HpP2 == ALDCombatDirector::RestHPFloorP2 && !SA.bPendingDeath
        && Driver->PendingDeaths.IsEmpty());
    const FLDCombatBodyRef BRef{Driver->Bodies.FindChecked(PlayerB).Victim, Driver->Bodies.FindChecked(PlayerB).Identity};
    SA.Resources.HpP2 = 50000;
    bGood &= TestTrue(TEXT("Another rest life's hit changes nothing"), Strike(B, BRef, ARef) && SA.Resources.HpP2 == 50000);
    // No death means no kill reward, drop or offer; the hits are no match facts of the build either.
    TArray<FLDDamageLine> Totals;
    bGood &= TestTrue(TEXT("Rest training records no damage facts and grows no card"),
        Driver->DamageTotalsOf(A, Totals) && Totals.IsEmpty() && Driver->Records.FindChecked(A).CardGrowth.BasicHits == 0);

    // The next field: the trained life leaves and the member's next life stands at full HP outside the rest group.
    FLDBodyCombatState Fresh;
    bool bReset = Mode->BeginAuthorityStep(*Driver, Mode->MatchContext, 2000) == ELDCommitReject::None
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::Motion, [](const auto&) { return true; }, Error)
        && Mode->ExecuteAuthorityPhase(*Driver, ELDCommitPhase::RespawnsAndWorld, [&](const FLDGameplayWritePermit& Permit)
        {
            Driver->RetireBodyForPhase(CampRef);
            return Driver->PrepareCampMemberBody(*NextCampActor, {ELDVictimKind::CampMember, Camp, 2}, MonsterId, 0,
                ELDCampAffix::None, false, {}, Permit, Fresh, Error);
        }, Error)
        && Mode->FinishAuthorityStep(*Driver, Error);
    bGood &= TestTrue(TEXT("The field reset stands the camp's next life full and out of the rest group: ") + Error,
        bReset && Fresh.Resources.HpP2 == Fresh.Resources.MaxHpP2 && Fresh.Resources.HpP2 > ALDCombatDirector::RestHPFloorP2
        && !Fresh.IsolationGroup.IsValid() && !Fresh.bSuspended);
    return bGood;
}

#endif
