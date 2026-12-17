#include "World/LDFieldPacing.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDProgressionRules.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDPacingTypes.h"
#include "Misc/AutomationTest.h"
#include "World/LDLeaderNotice.h"
#include "LDTestApprovedFixture.h"

// Issue #287 spec §10-§11 (P6): the pure pacing rules on the approved content: mid-field objectives, the death screen's
// spawn choice, the 上热搜 bounty, daily modifiers, camp affixes, lockers and the second-hand dealer.
// Named (not anonymous) so unity builds cannot collide with another test file's helpers.
namespace LDPacingRulesTesting
{
LDFieldPacing::FPresence At(uint32 Id, const FVector& Foot, bool bControlled = false, bool bDamaged = false)
{
    LDFieldPacing::FPresence Out;
    Out.Contender = FGuid(0x293, 0, 0, Id);
    Out.FootCm = Foot;
    Out.bControlled = bControlled;
    Out.bDamaged = bDamaged;
    return Out;
}

TArray<LDFieldPacing::FPoint> Points(const TCHAR* Prefix, int32 Count)
{
    TArray<LDFieldPacing::FPoint> Out;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        Out.Add({FName(*FString::Printf(TEXT("%s_%d"), Prefix, Index)), FVector(1000.0 * Index, -500.0 * Index, 0)});
    }
    return Out;
}

bool Approved(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& Catalog)
{
    return LDTestApprovedFixture::Read(Test, Catalog) && Catalog.IsValid();
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingFlagTest, "Lockdown.Rules.DemoRest.Objective.Flag",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingFlagTest::RunTest(const FString& Parameters)
{
    using namespace LDPacingRulesTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Approved: at 100 s, announced 10 s ahead, a 30 s window, 200 cm, 3 s of spray"),
        P.Objective.StartMs == 100000 && P.Objective.AnnounceLeadMs == 10000 && P.Objective.FlagWindowMs == 30000
        && P.Objective.FlagSprayMs == 3000 && P.Objective.FlagRadiusCm.Numerator == 200 * P.Objective.FlagRadiusCm.Denominator);
    FLDObjectiveState State;
    FString Error;
    const TArray<LDFieldPacing::FPoint> Flags = Points(TEXT("mini_flag"), 3);
    if (!TestTrue(TEXT("The objectives begin"), State.Begin(P, Flags, FVector(5000, 5000, 0), 77, Error))) { AddError(Error); return false; }
    bGood &= TestTrue(TEXT("Phase 2B: segment 0 holds the mini flags, segment 1 the arena, segment 2 the escort (a flag without a dock)"),
        LDFieldPacing::KindOfSegment(0) == ELDObjectiveKind::MiniFlag && LDFieldPacing::KindOfSegment(1) == ELDObjectiveKind::Arena
        && LDFieldPacing::KindOfSegment(2) == ELDObjectiveKind::Escort && State.SegmentKind(2) == ELDObjectiveKind::MiniFlag);
    bGood &= TestEqual(TEXT("The first boundary is the announcement"), State.NextDueT(0), int64(90000));
    bGood &= TestFalse(TEXT("Nothing before the announcement"), State.Advance(89999));
    bGood &= TestTrue(TEXT("The announcement draws one mini flag point"), State.Advance(90000)
        && State.Views[0].Phase == ELDObjectivePhase::Announced && State.Views[0].Kind == ELDObjectiveKind::MiniFlag && State.Views[0].Serial == 1
        && Flags.ContainsByPredicate([&State](const LDFieldPacing::FPoint& Point) { return Point.Id == State.Views[0].AnchorId; }));
    FLDObjectiveState Same;
    Same.Begin(P, Flags, FVector(5000, 5000, 0), 77, Error);
    Same.Advance(90000);
    bGood &= TestTrue(TEXT("The draw is fixed by the seed"), Same.Views[0].AnchorId == State.Views[0].AnchorId);
    bGood &= TestTrue(TEXT("It opens at 100 s, closing 30 s later"), State.Advance(100000) && State.Views[0].Phase == ELDObjectivePhase::Open
        && State.Views[0].ClosesAtT == 130000 && State.Views[0].SprayNeedMs == 3000);
    const FVector Centre = State.Views[0].CentreCm;
    const FVector Away = Centre + FVector(500, 0, 0);
    bool bChanged = false;
    bGood &= TestFalse(TEXT("Alone in the circle starts a spray"), State.StepFlag(100000, {At(1, Centre), At(2, Away)}, bChanged));
    bGood &= TestTrue(TEXT("The sole sprayer is public"), bChanged && State.Views[0].Sprayer == At(1, Centre).Contender && State.Views[0].SprayMs == 0);
    State.StepFlag(101000, {At(1, Centre), At(2, Centre)}, bChanged);
    bGood &= TestTrue(TEXT("A second contender inside contests and pauses it"), State.Views[0].bContested && State.Views[0].SprayMs == 0);
    State.StepFlag(102000, {At(1, Centre), At(2, Away)}, bChanged);
    bGood &= TestTrue(TEXT("Alone again it runs on"), !State.Views[0].bContested && State.Views[0].SprayMs == 1000);
    State.StepFlag(103000, {At(1, Centre, true), At(2, Away)}, bChanged);
    bGood &= TestTrue(TEXT("A hard control clears the spray"), !State.Views[0].Sprayer.IsValid() && State.Views[0].SprayMs == 0);
    State.StepFlag(104000, {At(1, Away), At(2, Centre)}, bChanged);
    bGood &= TestTrue(TEXT("Leaving hands the circle to the next sole sprayer from zero"),
        State.Views[0].Sprayer == At(2, Centre).Contender && State.Views[0].SprayMs == 0);
    bGood &= TestFalse(TEXT("2 s are not enough"), State.StepFlag(106000, {At(2, Centre)}, bChanged));
    bGood &= TestTrue(TEXT("3 s alone win the flag"), State.StepFlag(107000, {At(2, Centre)}, bChanged)
        && State.Views[0].Phase == ELDObjectivePhase::Won && State.Views[0].Winner == At(2, Centre).Contender);

    // An unsprayed flag expires with its window.
    FLDObjectiveState Idle;
    Idle.Begin(P, Flags, FVector(5000, 5000, 0), 9, Error);
    Idle.Advance(100000);
    bGood &= TestTrue(TEXT("A flag nobody sprayed expires at its close"), Idle.Advance(130000) && Idle.Views[0].Phase == ELDObjectivePhase::Expired);
    bGood &= TestTrue(TEXT("Segment 2 draws its own flag"), Idle.Advance(LDPacing::FieldSegmentStartMs(P, 2) + 90000) && Idle.Views[0].Serial == 3
        && Idle.Views[0].Kind == ELDObjectiveKind::MiniFlag);
    FLDObjectiveState Bad;
    bGood &= TestFalse(TEXT("No mini flag point refuses the objectives"), Bad.Begin(P, {}, FVector::ZeroVector, 1, Error) || Error.IsEmpty());
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingArenaTest, "Lockdown.Rules.DemoRest.Objective.Arena",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingArenaTest::RunTest(const FString& Parameters)
{
    using namespace LDPacingRulesTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Approved: a 40 s arena of 900 cm; base 3 plus one per pair (Phase 2D: held to 5-7), the mini flag 2"),
        P.Objective.ArenaMs == 40000 && P.Objective.ArenaRadiusCm.Numerator == 900 * P.Objective.ArenaRadiusCm.Denominator
        && P.Objective.ArenaPoints == 3 && P.Objective.ArenaEntrantsPerPoint == 2 && P.Objective.ArenaPointsMin == 5
        && P.Objective.ArenaPointsMax == 7 && P.Objective.FlagPoints == 2);
    FLDObjectiveState State;
    FString Error;
    const FVector Flagpole(4000, 2000, 0);
    if (!TestTrue(TEXT("The objectives begin"), State.Begin(P, Points(TEXT("mini_flag"), 3), Flagpole, 5, Error))) { return false; }
    const int64 Open = LDPacing::FieldSegmentStartMs(P, 1) + P.Objective.StartMs;
    State.Advance(Open);
    bGood &= TestTrue(TEXT("Segment 1 opens the arena around the flagpole"), State.Views[0].Kind == ELDObjectiveKind::Arena
        && State.Views[0].Phase == ELDObjectivePhase::Open && State.Views[0].CentreCm.Equals(Flagpole) && State.Views[0].ClosesAtT == Open + 40000);
    bGood &= TestTrue(TEXT("The circle is the approved radius"), State.IsInside(Flagpole + FVector(900, 0, 0))
        && !State.IsInside(Flagpole + FVector(901, 0, 0)));
    FLDObjectiveState Scoreless = State;
    const TArray<LDFieldPacing::FPresence> Pair = {At(1, Flagpole), At(2, Flagpole)};
    bGood &= TestTrue(TEXT("Two entrants still inside without scoring time out with no reward"),
        !Scoreless.SettleArena(Open, Pair) && Scoreless.SettleArena(Scoreless.Views[0].ClosesAtT, Pair)
        && Scoreless.Views[0].Phase == ELDObjectivePhase::Expired && !Scoreless.Views[0].Winner.IsValid());
    State.NoteArenaDamage(At(1, Flagpole).Contender, 500, Open + 1000);
    State.NoteArenaDamage(At(2, Flagpole).Contender, 300, Open + 2000);
    State.NoteArenaDamage(At(2, Flagpole).Contender, 200, Open + 3000);
    State.NoteArenaDamage(At(3, Flagpole).Contender, 900, Open + 4000);
    const FVector Inside = Flagpole + FVector(100, 0, 0), Outside = Flagpole + FVector(2000, 0, 0);
    FLDObjectiveState Crowd = State;
    Crowd.NoteArenaDamage(At(4, Inside).Contender, 100, Open + 5000);
    const TArray<LDFieldPacing::FPresence> Four = {At(1, Inside), At(2, Inside), At(3, Inside), At(4, Inside)};
    Crowd.NoteArenaEntry(At(5, Inside).Contender, Inside);
    Crowd.NoteArenaEntry(At(1, Inside).Contender, Inside);
    bGood &= TestTrue(TEXT("Five distinct entrants, four survivors and scorers; a repeat entry does not add a sixth"),
        !Crowd.SettleArena(Open + 6000, Four) && Crowd.SettleArena(Crowd.Views[0].ClosesAtT, Four)
        && Crowd.Views[0].Winner == At(3, Inside).Contender && Crowd.ArenaEntrants.Num() == 5
        && P.Objective.ArenaWinnerPoints(Crowd.ArenaEntrants.Num()) == 5);
    Crowd.NoteArenaEntry(At(6, Inside).Contender, Inside);
    bGood &= TestEqual(TEXT("The closed arena ignores late arrivals"), Crowd.ArenaEntrants.Num(), 5);
    bGood &= TestEqual(TEXT("The most damage inside wins"), State.ArenaWinner({At(1, Inside), At(2, Inside), At(3, Inside)}),
        At(3, Inside).Contender);
    bGood &= TestEqual(TEXT("A tie goes to the earlier last hit"), State.ArenaWinner({At(1, Inside), At(2, Inside), At(3, Outside)}),
        At(1, Inside).Contender);
    bGood &= TestFalse(TEXT("Nobody alive inside: no winner"), State.ArenaWinner({At(1, Outside)}).IsValid());
    bGood &= TestFalse(TEXT("Damage alone without being inside never wins"), State.ArenaWinner({At(4, Inside)}).IsValid());
    // The own line: standing in alone scores nothing; with a rival the own damage and its place as the close would judge now.
    using FOwn = FLDObjectiveState::FOwnArena;
    const FOwn Alone = State.OwnArena(At(1, Inside).Contender, {At(1, Inside), At(2, Outside)});
    bGood &= TestTrue(TEXT("Alone inside: inside, no rival"), Alone.bInside && !Alone.bRival && Alone.DamageP2 == 500 && Alone.Rank == 1);
    const FOwn Second = State.OwnArena(At(1, Inside).Contender, {At(1, Inside), At(2, Inside), At(3, Inside)});
    bGood &= TestTrue(TEXT("With rivals: the own damage and its place"), Second.bInside && Second.bRival && Second.DamageP2 == 500
        && Second.Rank == 2);
    bGood &= TestTrue(TEXT("The tie order is the winner's (earlier last hit first)"),
        State.OwnArena(At(2, Inside).Contender, {At(1, Inside), At(2, Inside)}).Rank == 2);
    bGood &= TestTrue(TEXT("No damage yet: no place"), State.OwnArena(At(4, Inside).Contender, {At(4, Inside), At(1, Inside)}).Rank == 0);
    bGood &= TestTrue(TEXT("Outside the circle: nothing"), State.OwnArena(At(1, Outside).Contender, {At(1, Outside), At(2, Inside)}) == FOwn());
    FLDObjectiveState Single = State;
    bGood &= TestFalse(TEXT("An unvisited arena stays available"), Single.SettleArena(Open, {At(2, Outside)}));
    bGood &= TestFalse(TEXT("A solo entrant waits even after repeated steps"), Single.SettleArena(Open + 1, {At(4, Inside)})
        || Single.SettleArena(Open + 2, {At(4, Inside), At(2, Outside)}));
    // Review1-C: the door stays open OBJECTIVE.ArenaMinOpenSec (12 s) before a last survivor or an emptied cage settles it.
    const int64 Door = Open + P.Objective.ArenaMinOpenMs;
    bGood &= TestEqual(TEXT("Approved: a 12 s 收人 window"), P.Objective.ArenaMinOpenMs, int64(12000));
    bGood &= TestTrue(TEXT("Inside the window the emptied cage still waits; at its end empty rails open without paying"),
        !Single.SettleArena(Open + 3, {At(2, Outside)}) && Single.Views[0].IsOpenArena()
        && Single.SettleArena(Door, {At(2, Outside)}) && Single.Views[0].Phase == ELDObjectivePhase::Expired);
    FLDObjectiveState Duel = State;
    bGood &= TestFalse(TEXT("Two present entrants fight on"), Duel.SettleArena(Open + 1, {At(1, Inside), At(4, Inside)}));
    FLDObjectiveState MutualKO = Duel, Deadline = Duel;
    bGood &= TestFalse(TEXT("4.6 s in, the last of two early entrants does not lock the door"),
        Duel.SettleArena(Open + 4600, {At(4, Inside), At(2, Outside)}) || !Duel.Views[0].IsOpenArena());
    bGood &= TestTrue(TEXT("Once the window closes a last survivor wins even without damage; an outside spectator cannot win"),
        Duel.SettleArena(Door, {At(4, Inside), At(2, Outside)}) && Duel.Views[0].Phase == ELDObjectivePhase::Won
        && Duel.Views[0].Winner == At(4, Inside).Contender && !Duel.SettleArena(Door + 1, {At(4, Inside)}));
    bGood &= TestTrue(TEXT("Both knocked out or left in one batch: nobody wins"), MutualKO.SettleArena(Door, {At(2, Outside)})
        && MutualKO.Views[0].Phase == ELDObjectivePhase::Expired && !MutualKO.Views[0].Winner.IsValid());
    bGood &= TestEqual(TEXT("The window's end is a pacing instant"), State.NextDueT(Open), Door);
    bGood &= TestTrue(TEXT("At the bell, no damage no award, even to the last entrant left"),
        Deadline.SettleArena(Deadline.Views[0].ClosesAtT, {At(4, Inside)}) && Deadline.Views[0].Phase == ELDObjectivePhase::Expired);
    FLDObjectiveState SameStep = State;
    SameStep.NoteArenaEntry(At(1, Inside).Contender, Inside);
    bGood &= TestTrue(TEXT("A new entrant killed before the world phase still participated"),
        SameStep.SettleArena(Door, {At(4, Inside)}) && SameStep.Views[0].Winner == At(4, Inside).Contender);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingArenaFenceTest, "Lockdown.Rules.DemoRest.Objective.ArenaFence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingArenaFenceTest::RunTest(const FString& Parameters)
{
    FLDObjectiveView V;
    V.Kind = ELDObjectiveKind::Arena;
    V.Phase = ELDObjectivePhase::Open;
    V.RadiusCm = 100;
    V.CentreCm = FVector(1000, -500, 60);
    const FVector Centre = V.CentreCm, Left = Centre - FVector(150,0,0), Right = Centre + FVector(150,0,70);
    bool bGood = TestTrue(TEXT("Entry including a teleport is free"), V.FenceTravel(Left, Centre) == Centre && !V.BlocksTeleport(Left, Centre));
    const FVector Rim = V.FenceTravel(Centre, Right), Slide = V.FenceTravel(Rim, Rim + FVector(25, 30, 0));
    bGood &= TestTrue(TEXT("An outward sweep stops at the near rim and preserves vertical motion"),
        V.ContainsFoot(Rim) && Rim.X > Centre.X + 99 && Rim.Z == Right.Z);
    bGood &= TestTrue(TEXT("An oblique sweep slides along the inside of the rail"), V.ContainsFoot(Slide) && Slide.Y > Rim.Y);
    const FVector Cross = V.FenceTravel(Left, Right);
    bGood &= TestTrue(TEXT("One fast sweep across the entire circle enters and stops on its far side"),
        V.ContainsFoot(Cross) && Cross.X > Centre.X + 99);
    const FVector Tangent(0,100,0);
    bGood &= TestTrue(TEXT("A tangent does not enroll a passerby; a discontinuous outside swap doesn't traverse the ring"),
        V.FenceTravel(Left + Tangent, Right + Tangent) == Right + Tangent && !V.BlocksTeleport(Left, Right));
    bGood &= TestTrue(TEXT("Outgoing swaps are refused before changing either foot"), V.BlocksTeleport(Rim, Right));
    for (const auto Phase : {ELDObjectivePhase::Announced, ELDObjectivePhase::Won, ELDObjectivePhase::Expired})
    {
        V.Phase = Phase;
        bGood &= TestTrue(TEXT("Preview and released rails never restrict a body"), V.FenceTravel(Centre, Right) == Right
            && !V.BlocksTeleport(Centre, Right));
    }
    return bGood;
}

// Every field step advances the objectives: a later step of the same segment keeps its objective (the arena's damage, the
// flag's spray) instead of replaying the earlier segments and drawing it anew.
// Stat milestones at the mid-field objectives: 盾在人在 keeps a mini flag spray through a control, 画地 contests the flag
// without spraying, and 接盘 hands a killed sprayer's spray (or arena damage) share to the killer.
// 摸底 (brains first tier): a camp's row is its living members' remaining HP share and whether any fights, never a position;
// only a holder on the open field receives the layer, which refreshes on its cadence.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingScoutLayerTest, "Lockdown.Rules.DemoRest.ScoutLayer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingScoutLayerTest::RunTest(const FString& Parameters)
{
    const FName Camp(TEXT("camp_scout"));
    const TArray<LDFieldPacing::FScoutMember> Members{{true, 30000, 100000, false}, {true, 50000, 100000, true}, {false, 0, 100000, true}};
    const FLDScoutCampView Row = LDFieldPacing::ScoutCamp(Camp, Members);
    bool bGood = TestTrue(TEXT("The row sums the living members' HP share and their fighting"),
        Row.CampId == Camp && Row.HealthPercent == 40 && Row.bFighting);
    const TArray<LDFieldPacing::FScoutMember> Gone{{false, 0, 100000, true}};
    const FLDScoutCampView Cleared = LDFieldPacing::ScoutCamp(Camp, Gone);
    bGood &= TestTrue(TEXT("A cleared camp reads empty and quiet"), Cleared.HealthPercent == 0 && !Cleared.bFighting);
    TArray<FName> Fields;
    for (TFieldIterator<FProperty> It(FLDScoutCampView::StaticStruct()); It; ++It) { Fields.Add(It->GetFName()); }
    bGood &= TestTrue(TEXT("The row names no contender and no position"),
        Fields == TArray<FName>({FName(TEXT("CampId")), FName(TEXT("HealthPercent")), FName(TEXT("bFighting"))}));

    const TArray<FLDScoutCampView> Layer{Row, Cleared};
    TArray<FLDScoutCampView> Received;
    LDFieldPacing::ScoutLayerFor(0, true, Layer, Received);
    bGood &= TestEqual(TEXT("Without the tier nothing arrives"), Received.Num(), 0);
    LDFieldPacing::ScoutLayerFor(1, true, Layer, Received);
    bGood &= TestTrue(TEXT("A holder on the field receives the whole layer"), Received.Num() == 2 && Received[0].CampId == Camp
        && Received[0].HealthPercent == 40);
    LDFieldPacing::ScoutLayerFor(3, false, Layer, Received);
    bGood &= TestEqual(TEXT("Off the open field (the final) nothing arrives"), Received.Num(), 0);

    bGood &= TestTrue(TEXT("The first refresh of a match is due at once"), LDFieldPacing::ScoutRefreshDue(-1, 0, 3000));
    bGood &= TestFalse(TEXT("Inside the cadence the layer holds"), LDFieldPacing::ScoutRefreshDue(1000, 3999, 3000));
    bGood &= TestTrue(TEXT("At the cadence it refreshes"), LDFieldPacing::ScoutRefreshDue(1000, 4000, 3000));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingMilestoneTest, "Lockdown.Rules.DemoRest.Objective.Milestones",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingMilestoneTest::RunTest(const FString& Parameters)
{
    using namespace LDPacingRulesTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    FLDObjectiveState State;
    FString Error;
    if (!TestTrue(TEXT("The objectives begin"), State.Begin(P, Points(TEXT("mini_flag"), 3), FVector(5000, 5000, 0), 77, Error))) { return false; }
    State.Advance(P.Objective.StartMs);
    const FVector Centre = State.Views[0].CentreCm, Away = Centre + FVector(5000, 0, 0);
    bool bChanged = false;
    State.StepFlag(P.Objective.StartMs, {At(1, Centre), At(2, Away)}, bChanged);
    State.StepFlag(P.Objective.StartMs + 1000, {At(1, Centre), At(2, Away)}, bChanged);
    LDFieldPacing::FPresence Held = At(1, Centre, true);
    Held.bSprayHeld = true;
    State.StepFlag(P.Objective.StartMs + 1200, {Held, At(2, Away)}, bChanged);
    bool bGood = TestTrue(TEXT("盾在人在 keeps the spray through a control"), State.Views[0].Sprayer == Held.Contender && State.Views[0].SprayMs == 1200);
    LDFieldPacing::FPresence Zone = At(2, Away);
    Zone.bZoneContest = true;
    State.StepFlag(P.Objective.StartMs + 1400, {At(1, Centre), Zone}, bChanged);
    bGood &= TestTrue(TEXT("画地 contests and pauses the spray"), State.Views[0].bContested && State.Views[0].SprayMs == 1200
        && State.Views[0].Sprayer == Held.Contender);
    State.StepFlag(P.Objective.StartMs + 1600, {At(1, Centre), At(2, Away)}, bChanged);
    bGood &= TestTrue(TEXT("Without the zone it runs on"), !State.Views[0].bContested && State.Views[0].SprayMs == 1400);
    // 接盘: 2 kills 1 in the circle and starts his own spray from three quarters of it.
    State.NoteTakeover(At(1, Centre).Contender, At(2, Away).Contender, Centre, 7500);
    State.StepFlag(P.Objective.StartMs + 1700, {At(2, Centre)}, bChanged);
    bGood &= TestTrue(TEXT("接盘 starts the killer's spray from the share taken over"), State.Views[0].Sprayer == At(2, Centre).Contender
        && State.Views[0].SprayMs == 1050);

    // Arena: the victim's damage share moves to the killer.
    FLDObjectiveState Arena;
    Arena.Begin(P, Points(TEXT("mini_flag"), 3), FVector(5000, 5000, 0), 5, Error);
    const int64 Open = LDPacing::FieldSegmentStartMs(P, 1) + P.Objective.StartMs;
    Arena.Advance(Open);
    Arena.NoteArenaDamage(At(1, Away).Contender, 800, Open + 100);
    Arena.NoteTakeover(At(1, Away).Contender, At(2, Away).Contender, FVector(5000, 5000, 0), 7500);
    bGood &= TestTrue(TEXT("接盘 moves three quarters of the victim's arena damage"), Arena.ArenaDamageP2.FindRef(At(2, Away).Contender) == 600
        && Arena.ArenaDamageP2.FindRef(At(1, Away).Contender) == 200);
    Arena.NoteTakeover(At(2, Away).Contender, At(3, Away).Contender, FVector(5000, 5000, 0) + FVector(5000, 0, 0), 7500);
    bGood &= TestEqual(TEXT("A kill outside the circle takes nothing"), Arena.ArenaDamageP2.FindRef(At(3, Away).Contender), int64(0));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingObjectiveKeptTest, "Lockdown.Rules.DemoRest.Objective.KeptAcrossSteps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingObjectiveKeptTest::RunTest(const FString& Parameters)
{
    using namespace LDPacingRulesTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    FLDObjectiveState State;
    FString Error;
    const FVector Flagpole(4000, 2000, 0);
    if (!TestTrue(TEXT("The objectives begin"), State.Begin(P, Points(TEXT("mini_flag"), 3), Flagpole, 5, Error))) { return false; }
    bool bGood = true;
    int32 Changes = 0;
    for (int64 T = 0; T <= LDPacing::FieldSegmentStartMs(P, 1) + P.Objective.StartMs + 1000; T += 50) { Changes += State.Advance(T) ? 1 : 0; }
    const int64 Open = LDPacing::FieldSegmentStartMs(P, 1) + P.Objective.StartMs;
    // Segment 0: announced, opened, expired; segment 1: announced, opened.
    bGood &= TestEqual(TEXT("Each objective boundary changes the view once"), Changes, 5);
    bGood &= TestTrue(TEXT("The arena is open"), State.Views[0].Serial == 2 && State.Views[0].Phase == ELDObjectivePhase::Open);
    State.NoteArenaDamage(At(1, Flagpole).Contender, 500, Open + 1000);
    for (int64 T = Open + 1050; T < Open + P.Objective.ArenaMs; T += 50)
    {
        bGood &= TestFalse(TEXT("A later step of the arena changes nothing"), State.Advance(T));
    }
    bGood &= TestEqual(TEXT("The arena's damage is kept to its close"), State.ArenaWinner({At(1, Flagpole)}), At(1, Flagpole).Contender);
    const int64 FlagOpen = LDPacing::FieldSegmentStartMs(P, 2) + P.Objective.StartMs;
    State.Advance(FlagOpen);
    const FVector Centre = State.Views[0].CentreCm;
    bool bChanged = false;
    bool bWon = false;
    for (int64 T = FlagOpen; T <= FlagOpen + P.Objective.FlagSprayMs && !bWon; T += 50)
    {
        bGood &= TestFalse(TEXT("A later step of the flag changes nothing"), T > FlagOpen && State.Advance(T));
        bWon = State.StepFlag(T, {At(2, Centre)}, bChanged);
    }
    bGood &= TestTrue(TEXT("A sole sprayer stepped every frame wins the flag"), bWon && State.Views[0].Phase == ELDObjectivePhase::Won
        && State.Views[0].Winner == At(2, Centre).Contender && State.Views[0].Serial == 3);
    // A won objective stays won through every later step: its reward (once per serial) is never owed again.
    for (int64 T = FlagOpen + P.Objective.FlagSprayMs + 50; T <= LDPacing::TimedFieldMs(P); T += 50)
    {
        bGood &= TestFalse(TEXT("A later step after the win changes nothing"), State.Advance(T)
            || State.StepFlag(T, {At(2, Centre)}, bChanged));
    }
    bGood &= TestTrue(TEXT("The flag is still won by its sprayer"), State.Views[0].Phase == ELDObjectivePhase::Won
        && State.Views[0].Winner == At(2, Centre).Contender && State.Views[0].Serial == 3);
    // The arena too: settled by its owner at the close, reported once, and later steps of its segment keep it.
    FLDObjectiveState Arena;
    Arena.Begin(P, Points(TEXT("mini_flag"), 3), Flagpole, 5, Error);
    Arena.Advance(Open);
    Arena.NoteArenaDamage(At(1, Flagpole).Contender, 500, Open + 1000);
    const int64 Close = Open + P.Objective.ArenaMs;
    bGood &= TestFalse(TEXT("The arena does not settle before its close"), Arena.SettleArena(Close - 1, {At(1, Flagpole)}));
    bGood &= TestTrue(TEXT("Its close settles it won, reported once"), Arena.SettleArena(Close, {At(1, Flagpole)})
        && Arena.Views[0].Phase == ELDObjectivePhase::Won && Arena.Views[0].Winner == At(1, Flagpole).Contender);
    for (int64 T = Close; T < LDPacing::FieldSegmentEndMs(P, 1); T += 50)
    {
        bGood &= TestFalse(TEXT("A later step after the arena's win changes nothing"), Arena.Advance(T)
            || Arena.SettleArena(T, {At(1, Flagpole)}));
    }
    bGood &= TestTrue(TEXT("The arena is still won"), Arena.Views[0].Phase == ELDObjectivePhase::Won && Arena.Views[0].Serial == 2
        && Arena.Views[0].Winner == At(1, Flagpole).Contender);
    // An arena nobody fought in ends too: expired at its close, once.
    FLDObjectiveState Empty;
    Empty.Begin(P, Points(TEXT("mini_flag"), 3), Flagpole, 5, Error);
    Empty.Advance(Open);
    bGood &= TestTrue(TEXT("An arena without damage expires at its close"), Empty.SettleArena(Close, {At(1, Flagpole)})
        && Empty.Views[0].Phase == ELDObjectivePhase::Expired && !Empty.Views[0].Winner.IsValid());
    bGood &= TestFalse(TEXT("An expired arena is not settled again"), Empty.SettleArena(Close + 50, {At(1, Flagpole)}));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingRespawnChoiceTest, "Lockdown.Rules.DemoRest.Respawn.Choice",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingRespawnChoiceTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDPacingRulesTesting::Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Approved: 6 s + 0.8 s per level, three candidates, 6 s to choose"),
        P.RespawnBaseMs == 6000 && P.RespawnPerLevelMs == 800 && P.SpawnChoiceCount == 3 && P.SpawnChoiceMs == 6000);
    bGood &= TestEqual(TEXT("Level 1 waits 6.8 s"), LDPacing::FieldRespawnWaitMs(P, 1), int64(6800));
    bGood &= TestEqual(TEXT("Level 10 waits 14 s"), LDPacing::FieldRespawnWaitMs(P, 10), int64(14000));
    const TArray<FName> Anchors = {TEXT("spawn_0"), TEXT("spawn_1"), TEXT("spawn_2"), TEXT("spawn_3"), TEXT("spawn_4"), TEXT("spawn_5")};
    TArray<FName> Drawn, Again;
    LDFieldPacing::DrawCandidates(42, 7, Anchors, P.SpawnChoiceCount, Drawn);
    LDFieldPacing::DrawCandidates(42, 7, Anchors, P.SpawnChoiceCount, Again);
    bGood &= TestTrue(TEXT("Three distinct spawn anchors, fixed by the seed"),
        Drawn.Num() == 3 && Drawn[0] != Drawn[1] && Drawn[0] != Drawn[2] && Drawn[1] != Drawn[2] && Drawn == Again
        && Anchors.Contains(Drawn[0]) && Anchors.Contains(Drawn[1]) && Anchors.Contains(Drawn[2]));
    TSet<FName> Seen;
    for (uint64 Seed = 1; Seed <= 200; ++Seed)
    {
        LDFieldPacing::DrawCandidates(Seed, 3, Anchors, 2, Drawn);
        Seen.Append(Drawn);
    }
    bGood &= TestEqual(TEXT("Every spawn anchor can be offered"), Seen.Num(), Anchors.Num());
    FLDSpawnChoice Choice;
    Choice.Candidates = {TEXT("spawn_2"), TEXT("spawn_4")};
    bGood &= TestEqual(TEXT("Without a choice the first candidate is used"), Choice.Resolved(), FName(TEXT("spawn_2")));
    Choice.Chosen = 1;
    bGood &= TestEqual(TEXT("The chosen candidate is used"), Choice.Resolved(), FName(TEXT("spawn_4")));
    bGood &= TestEqual(TEXT("The AI takes the candidate nearer a public goal"),
        LDFieldPacing::NearestCandidate({FVector(0, 0, 0), FVector(5000, 0, 0)}, {FVector(4000, 0, 0)}), 1);
    bGood &= TestEqual(TEXT("Without a goal the AI takes the first"), LDFieldPacing::NearestCandidate({FVector(0, 0, 0), FVector(5000, 0, 0)}, {}), 0);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingBountyTest, "Lockdown.Rules.DemoRest.Bounty",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingBountyTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDPacingRulesTesting::Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = true;
    using FCandidate = LDLeaderNotice::FCandidate;
    const auto Candidate = [](uint32 Id, uint8 Level, uint64 Kills)
    {
        FCandidate Out;
        Out.Contender = FGuid(0x293, 1, 0, Id);
        Out.Level = Level;
        Out.Kills = Kills;
        Out.bAlive = true;
        return Out;
    };
    const TArray<FCandidate> Room = {Candidate(1, 6, 0), Candidate(2, 8, 1), Candidate(3, 7, 4), Candidate(4, 7, 2), Candidate(5, 3, 9)};
    TArray<FGuid> Top;
    LDLeaderNotice::PickLeaders(5, 2, Room, Top);
    bGood &= TestTrue(TEXT("Two leaders by level, then kills"), Top.Num() == 2 && Top[0] == Room[1].Contender && Top[1] == Room[2].Contender);
    const TArray<FCandidate> Tied = {Candidate(1, 8, 1), Candidate(2, 7, 3), Candidate(3, 7, 3)};
    LDLeaderNotice::PickLeaders(5, 2, Tied, Top);
    bGood &= TestTrue(TEXT("A tie across the cut admits none of the tied group"), Top.Num() == 1 && Top[0] == Tied[0].Contender);
    LDLeaderNotice::PickLeaders(9, 2, Room, Top);
    bGood &= TestTrue(TEXT("Nobody at the minimum level names nobody"), Top.IsEmpty());

    FLDLeaderState Notice;
    Notice.Rules.StartedAtMs = 0;
    Notice.Rules.RefreshMs = P.LeaderRefreshMs;
    Notice.Rules.MinLevel = 5;
    Notice.Rules.CircleRadiusCm = 1200;
    Notice.Rules.CircleMaxOffsetCm = 800;
    Notice.Rules.Seed = 3;
    Notice.Rules.Leaders = 2;
    bGood &= TestTrue(TEXT("A two-leader notice is valid"), Notice.Rules.IsValid());
    Notice.Refresh(P.LeaderRefreshMs, Room);
    bGood &= TestTrue(TEXT("Both named contenders carry the bounty"), Notice.IsTrending(Room[1].Contender) && Notice.IsTrending(Room[2].Contender)
        && !Notice.IsTrending(Room[3].Contender) && !Notice.IsTrending(FGuid()));
    Notice.LeaderDied(Room[1].Contender, P.LeaderRefreshMs + 100);
    bGood &= TestFalse(TEXT("A trending contender's death ends its bounty until the next refresh"), Notice.IsTrending(Room[1].Contender));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingDailyTest, "Lockdown.Rules.DemoRest.Hotspots",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingDailyTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDPacingRulesTesting::Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Approved: three candidates, a 20 s ballot inside every planning window"),
        P.Daily.VoteCandidates == 3 && P.Daily.VoteMs == 20000 && P.Daily.VoteMs < FMath::Min(P.RestOpeningBuildMs, P.RestBuildMs));
    // Which segments offer which hotspot: the final never moves a carrier or needs the field world.
    bGood &= TestTrue(TEXT("Ice is offered everywhere"), LDPacing::DailyAllowed(ELDDailyModifier::Ice, 0) && LDPacing::DailyAllowed(ELDDailyModifier::Ice, 3));
    bGood &= TestTrue(TEXT("Typhoon, swap and overtime stay out of the final"), !LDPacing::DailyAllowed(ELDDailyModifier::Typhoon, 3)
        && !LDPacing::DailyAllowed(ELDDailyModifier::Swap, 3) && !LDPacing::DailyAllowed(ELDDailyModifier::Overtime, 3)
        && LDPacing::DailyAllowed(ELDDailyModifier::Swap, 0));
    bGood &= TestTrue(TEXT("Bounty only in the second and third fields"), !LDPacing::DailyAllowed(ELDDailyModifier::Bounty, 0)
        && LDPacing::DailyAllowed(ELDDailyModifier::Bounty, 1) && LDPacing::DailyAllowed(ELDDailyModifier::Bounty, 2)
        && !LDPacing::DailyAllowed(ELDDailyModifier::Bounty, 3));
    bGood &= TestTrue(TEXT("Tether, airdrop rain and hot potato stay out of the final"), !LDPacing::DailyAllowed(ELDDailyModifier::Tether, 3)
        && !LDPacing::DailyAllowed(ELDDailyModifier::AirdropRain, 3) && !LDPacing::DailyAllowed(ELDDailyModifier::HotPotato, 3)
        && LDPacing::DailyAllowed(ELDDailyModifier::HotPotato, 0) && LDPacing::DailyAllowed(ELDDailyModifier::GrowOnKill, 3));
    bGood &= TestTrue(TEXT("Retired numbers are never offered and have no id"), !LDPacing::DailyAllowed(ELDDailyModifier(2), 1)
        && !LDPacing::DailyLive(ELDDailyModifier(7)) && FString(LDPacing::DailyId(ELDDailyModifier(9))) == TEXT("none")
        && LDPacing::DailyFromId(TEXT("dm_fog")) == ELDDailyModifier::None);
    bGood &= TestTrue(TEXT("Patrol only in the second field"), LDPacing::DailyAllowed(ELDDailyModifier::Patrol, 1)
        && !LDPacing::DailyAllowed(ELDDailyModifier::Patrol, 0) && !LDPacing::DailyAllowed(ELDDailyModifier::Patrol, 2));
    bGood &= TestFalse(TEXT("None is never offered"), LDPacing::DailyAllowed(ELDDailyModifier::None, 0));
    TArray<ELDDailyModifier> Day, Again;
    LDPacing::DrawDailyCandidates(11, 0, P.Daily.VoteCandidates, {}, Day);
    LDPacing::DrawDailyCandidates(11, 0, P.Daily.VoteCandidates, {}, Again);
    bGood &= TestTrue(TEXT("Three distinct candidates, fixed by the seed"),
        Day.Num() == 3 && Day[0] != Day[1] && Day[0] != Day[2] && Day[1] != Day[2] && Day == Again);
    TSet<ELDDailyModifier> Seen;
    bool bFinalClean = true, bUsedSkipped = true;
    for (uint64 Seed = 1; Seed <= 400; ++Seed)
    {
        LDPacing::DrawDailyCandidates(Seed, 1, P.Daily.VoteCandidates, {}, Day);
        Seen.Append(Day);
        LDPacing::DrawDailyCandidates(Seed, 3, P.Daily.VoteCandidates, {}, Day);
        for (const ELDDailyModifier Modifier : Day) { bFinalClean &= LDPacing::DailyAllowed(Modifier, 3); }
        LDPacing::DrawDailyCandidates(Seed, 0, P.Daily.VoteCandidates, {ELDDailyModifier::Ice, ELDDailyModifier::HotPotato}, Day);
        bUsedSkipped &= !Day.Contains(ELDDailyModifier::Ice) && !Day.Contains(ELDDailyModifier::HotPotato);
    }
    bGood &= TestEqual(TEXT("Every hotspot can be offered for the second field"), Seen.Num(), LDPacing::DailyLibrary);
    bGood &= TestTrue(TEXT("The final only offers its allowed ones"), bFinalClean);
    bGood &= TestTrue(TEXT("A hotspot used earlier in the match is not offered again"), bUsedSkipped);
    // The tally: most ballots win; a tie goes to the lowest-level voter among the tied; no ballot picks from the seed.
    using FBallot = LDPacing::FDailyBallot;
    const TArray<ELDDailyModifier> Three = {ELDDailyModifier::Ice, ELDDailyModifier::Swap, ELDDailyModifier::Overtime};
    bGood &= TestEqual(TEXT("Most ballots win"), LDPacing::TallyDailyVote(Three, {FBallot{1, 9, 0}, FBallot{1, 2, 1}, FBallot{0, 1, 2}}, 7),
        ELDDailyModifier::Swap);
    bGood &= TestEqual(TEXT("A tie goes to the lowest-level voter"), LDPacing::TallyDailyVote(Three, {FBallot{0, 6, 0}, FBallot{2, 3, 1}}, 7),
        ELDDailyModifier::Overtime);
    bGood &= TestEqual(TEXT("Equal levels: the earlier seat"), LDPacing::TallyDailyVote(Three, {FBallot{2, 4, 3}, FBallot{0, 4, 1}}, 7),
        ELDDailyModifier::Ice);
    bGood &= TestEqual(TEXT("A ballot outside the candidates does not count"), LDPacing::TallyDailyVote(Three, {FBallot{5, 1, 0}, FBallot{2, 9, 1}}, 7),
        ELDDailyModifier::Overtime);
    bGood &= TestTrue(TEXT("No ballot picks a candidate"), Three.Contains(LDPacing::TallyDailyVote(Three, {}, 7)));
    bGood &= TestEqual(TEXT("No candidate is none"), LDPacing::TallyDailyVote({}, {}, 7), ELDDailyModifier::None);
    for (int32 Id = 1; Id <= LDPacing::DailyModifiers; ++Id)
    {
        const ELDDailyModifier Modifier = ELDDailyModifier(Id);
        if (!LDPacing::DailyLive(Modifier)) { continue; }
        bGood &= TestEqual(*FString::Printf(TEXT("Hotspot %d round-trips its id"), Id), LDPacing::DailyFromId(LDPacing::DailyId(Modifier)), Modifier);
    }
    bGood &= TestEqual(TEXT("An unknown id is none"), LDPacing::DailyFromId(TEXT("dm_unknown")), ELDDailyModifier::None);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingOvertimeDailyTest, "Lockdown.Rules.DemoRest.OvertimeHotspot",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingOvertimeDailyTest::RunTest(const FString& Parameters)
{
    // 终局狂潮: with SHOWDOWN.OvertimeDailyRemainingSec left in the final a second final hotspot joins the voted one, once.
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDPacingRulesTesting::Approved(*this, Catalog)) { return false; }
    const int64 RemainingMs = Catalog->Get().Parameters.ShowdownOvertimeDailyRemainingMs;
    bool bGood = TestEqual(TEXT("Approved: the second hotspot joins with 90 s left"), RemainingMs, int64(90000));
    const int64 EndsAtMs = 600000;
    const ELDDailyModifier Voted = ELDDailyModifier::Pinball;
    const TArray<ELDDailyModifier> Played = {ELDDailyModifier::Typhoon, ELDDailyModifier::Ice, ELDDailyModifier::Bounty, Voted};
    ELDDailyModifier Joined = ELDDailyModifier::None;
    bGood &= TestFalse(TEXT("Before the threshold no second hotspot joins"),
        LDPacing::StepOvertimeDaily(EndsAtMs - RemainingMs - 1, EndsAtMs, RemainingMs, 5, Voted, Played, Joined));
    bGood &= TestEqual(TEXT("and none is set"), Joined, ELDDailyModifier::None);
    bGood &= TestTrue(TEXT("At the threshold the second hotspot joins"),
        LDPacing::StepOvertimeDaily(EndsAtMs - RemainingMs, EndsAtMs, RemainingMs, 5, Voted, Played, Joined));
    bGood &= TestTrue(TEXT("It is a final hotspot, not the voted one and not one played earlier"), Joined != ELDDailyModifier::None
        && Joined != Voted && LDPacing::DailyAllowed(Joined, LDPacing::DailySegments - 1) && !Played.Contains(Joined));
    bGood &= TestEqual(TEXT("It is the seed's pick"), Joined, LDPacing::PickOvertimeDaily(5, Voted, Played));
    bGood &= TestTrue(TEXT("Both the voted and the second hotspot rule, nothing else"), LDPacing::DailyHas(Voted, Joined, Voted)
        && LDPacing::DailyHas(Voted, Joined, Joined) && !LDPacing::DailyHas(Voted, Joined, ELDDailyModifier::Ice)
        && !LDPacing::DailyHas(Voted, ELDDailyModifier::None, ELDDailyModifier::None));
    const ELDDailyModifier Kept = Joined;
    bGood &= TestFalse(TEXT("It is never picked again"), LDPacing::StepOvertimeDaily(EndsAtMs - 1000, EndsAtMs, RemainingMs, 99, Voted, Played, Joined));
    bGood &= TestEqual(TEXT("and keeps its pick"), Joined, Kept);
    ELDDailyModifier Late = ELDDailyModifier::None;
    bGood &= TestFalse(TEXT("An ended final picks none"), LDPacing::StepOvertimeDaily(EndsAtMs, EndsAtMs, RemainingMs, 5, Voted, Played, Late));
    bGood &= TestFalse(TEXT("No threshold, no second hotspot"), LDPacing::StepOvertimeDaily(EndsAtMs - 1, EndsAtMs, 0, 5, Voted, Played, Late));
    // Over many seeds: fixed by the seed, only unplayed final hotspots, and each of them drawn.
    TSet<ELDDailyModifier> Drawn;
    bool bSame = true, bFresh = true;
    for (uint64 Seed = 1; Seed <= 200; ++Seed)
    {
        const ELDDailyModifier Pick = LDPacing::PickOvertimeDaily(Seed, Voted, Played);
        bSame &= Pick == LDPacing::PickOvertimeDaily(Seed, Voted, Played);
        bFresh &= Pick != ELDDailyModifier::None && Pick != Voted && !Played.Contains(Pick) && LDPacing::DailyAllowed(Pick, LDPacing::DailySegments - 1);
        Drawn.Add(Pick);
    }
    bGood &= TestTrue(TEXT("The pick is fixed by the seed"), bSame);
    bGood &= TestTrue(TEXT("Unplayed final hotspots are preferred"), bFresh);
    bGood &= TestEqual(TEXT("Every unplayed final hotspot can join"), Drawn.Num(), 5);
    // Every final hotspot already played: any of them but the voted one, still fixed by the seed.
    TArray<ELDDailyModifier> AllPlayed;
    for (int32 Id = 1; Id <= LDPacing::DailyModifiers; ++Id)
    {
        if (LDPacing::DailyAllowed(ELDDailyModifier(Id), LDPacing::DailySegments - 1)) { AllPlayed.Add(ELDDailyModifier(Id)); }
    }
    const ELDDailyModifier Fallback = LDPacing::PickOvertimeDaily(7, Voted, AllPlayed);
    bGood &= TestTrue(TEXT("With all played, another final hotspot from the seed"), Fallback != ELDDailyModifier::None && Fallback != Voted
        && LDPacing::DailyAllowed(Fallback, LDPacing::DailySegments - 1) && Fallback == LDPacing::PickOvertimeDaily(7, Voted, AllPlayed));
    // The public view reads the same rule.
    FLDDailyView View;
    View.Active = Voted;
    View.SecondaryActive = Kept;
    bGood &= TestTrue(TEXT("The public view rules both"), View.Has(Voted) && View.Has(Kept) && !View.Has(ELDDailyModifier::None));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingAffixTest, "Lockdown.Rules.DemoRest.CampAffixes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingAffixTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDPacingRulesTesting::Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestEqual(TEXT("Approved: 30 % of eligible camp spawns carry an affix"), P.Affix.ChanceBp, int64(3000));
    bGood &= TestEqual(TEXT("A Low camp never carries one"), LDPacing::RollAffix(P, true, 0, 0), ELDCampAffix::None);
    bGood &= TestEqual(TEXT("A roll at the chance carries none"), LDPacing::RollAffix(P, false, P.Affix.ChanceBp, 0), ELDCampAffix::None);
    for (int32 Pick = 0; Pick < LDPacing::CampAffixes; ++Pick)
    {
        bGood &= TestEqual(*FString::Printf(TEXT("A roll under the chance takes affix %d"), Pick + 1),
            LDPacing::RollAffix(P, false, P.Affix.ChanceBp - 1, Pick), ELDCampAffix(Pick + 1));
    }
    bGood &= TestTrue(TEXT("Approved affix rewards: fridge 1 point, bonus 2, audit 1 point at most once"),
        P.Affix.FridgePoints == 1 && P.Affix.BonusPoints == 2 && P.Affix.AuditPoints == 1 && P.Affix.AuditSkillPointsMax == 1);
    // Overtime scales an exact attack speed; one with a huge denominator must not overflow when the reduced result fits.
    FLDDemoMonsterDefinition Fast;
    Fast.AttackSpeed.Numerator = 1000000000000001;
    Fast.AttackSpeed.Denominator = 1000000000000000;
    Fast.AttackIntervalMs = 1000;
    Fast.AttackWindupMs = 100;
    FString Error;
    const int64 Bp = 10000 + P.Affix.OvertimeAttackSpeedBp;
    bGood &= TestTrue(TEXT("Overtime on an exact huge-denominator speed applies: ") + Error,
        LDCampGrowth::ApplySpawnTerms(P, ELDCampAffix::Overtime, false, Fast, Error));
    int64 G = Bp;
    for (int64 B = 10000; B != 0;) { const int64 T = B; B = G % B; G = T; }
    bGood &= TestTrue(TEXT("Overtime speed is the exact reduced product"),
        Fast.AttackSpeed.Numerator == 1000000000000001 * (Bp / G)
        && Fast.AttackSpeed.Denominator == 1000000000000000 * (10000 / G));
    bGood &= TestEqual(TEXT("Overtime interval is the rounded-up quotient"), Fast.AttackIntervalMs, (int64(1000) * 10000 + Bp - 1) / Bp);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingLockerTest, "Lockdown.Rules.DemoRest.Explore.Locker",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingLockerTest::RunTest(const FString& Parameters)
{
    using namespace LDPacingRulesTesting;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Approved: four lockers, 150 cm, a 3 s channel, 1 point, out 45 s within 34..608 s"),
        P.Explore.LockerCount == 4 && P.Explore.LockerChannelMs == 3000 && P.Explore.LockerPoints == 1
        && P.Explore.LockerRadiusCm.Numerator == 150 * P.Explore.LockerRadiusCm.Denominator
        && P.Explore.LockerEarliestMs == 34000 && P.Explore.LockerLatestMs == 608000 && P.Explore.LockerStayMs == 45000);
    FLDLockerState State;
    FString Error;
    const TArray<LDFieldPacing::FPoint> All = Points(TEXT("locker"), 10);
    if (!TestTrue(TEXT("Lockers stock"), State.Begin(P, All, 21, Error))) { AddError(Error); return false; }
    bGood &= TestEqual(TEXT("Four of the ten points are stocked"), State.Lockers.Num(), 4);
    for (const FLDLockerState::FLocker& Locker : State.Lockers)
    {
        bGood &= TestTrue(TEXT("Each comes out inside the window and stays its time"), Locker.AppearT >= P.Explore.LockerEarliestMs
            && Locker.AppearT <= P.Explore.LockerLatestMs && Locker.LeaveT == Locker.AppearT + P.Explore.LockerStayMs);
    }
    FLDLockerState Few;
    bGood &= TestFalse(TEXT("Fewer points than stocked lockers is refused"), Few.Begin(P, Points(TEXT("locker"), 3), 21, Error));
    const FLDLockerState::FLocker& First = State.Lockers[0];
    const int64 Out = First.AppearT;
    const FVector Spot = First.Point.PositionCm;
    TArray<TPair<int32, FGuid>> Opened;
    bool bChanged = false;
    TArray<FLDLockerView> View;
    State.Step(Out - 1, {At(1, Spot)}, Opened, bChanged);
    State.View(Out - 1, View);
    bGood &= TestTrue(TEXT("Before it comes out nobody channels it and it is not public"), !State.Lockers[0].Opener.IsValid()
        && !View.ContainsByPredicate([&](const FLDLockerView& Row) { return Row.AnchorId == First.Point.Id; }));
    bGood &= TestTrue(TEXT("Its coming out is a due instant"), State.NextDueT(Out - 1) <= Out);
    State.Step(Out, {At(2, Spot), At(1, Spot)}, Opened, bChanged);
    State.View(Out, View);
    bGood &= TestTrue(TEXT("Out, it is public and the smallest id inside starts the channel"), bChanged
        && State.Lockers[0].Opener == At(1, Spot).Contender
        && View.ContainsByPredicate([&](const FLDLockerView& Row) { return Row.AnchorId == First.Point.Id && Row.bChanneling; })
        && State.NextDueT(Out) == Out + 3000);
    // FL-06 B-1: the public row carries the channel's start (a real bar for everyone) but never the opener; only the opener's
    // own projection says it is him.
    {
        const FLDLockerView* Row = View.FindByPredicate([&](const FLDLockerView& Each) { return Each.AnchorId == First.Point.Id; });
        bGood &= TestTrue(TEXT("The public row tells since when it is held"), Row && Row->ChannelSinceT == Out);
        bGood &= TestTrue(TEXT("Only the opener is told he is opening"), State.IsOpening(At(1, Spot).Contender)
            && !State.IsOpening(At(2, Spot).Contender) && !State.IsOpening(FGuid()));
    }
    State.Step(Out + 1000, {At(1, Spot, false, true), At(2, Spot)}, Opened, bChanged);
    bGood &= TestTrue(TEXT("Damage interrupts it and the next one inside starts over"), State.Lockers[0].Opener == At(2, Spot).Contender
        && State.Lockers[0].ChannelSinceT == Out + 1000);
    State.View(Out + 1000, View);
    bGood &= TestTrue(TEXT("The restarted channel is public from its new start and moves the owner flag"),
        View.ContainsByPredicate([&](const FLDLockerView& Row) { return Row.AnchorId == First.Point.Id && Row.ChannelSinceT == Out + 1000; })
        && State.IsOpening(At(2, Spot).Contender) && !State.IsOpening(At(1, Spot).Contender));
    State.Step(Out + 3999, {At(2, Spot)}, Opened, bChanged);
    bGood &= TestTrue(TEXT("Not yet open before 3 s"), Opened.IsEmpty() && !State.Lockers[0].bOpened);
    State.Step(Out + 4000, {At(2, Spot)}, Opened, bChanged);
    bGood &= TestTrue(TEXT("3 s of channel open it for its opener"), Opened.Num() == 1 && Opened[0].Key == 0
        && Opened[0].Value == At(2, Spot).Contender && State.Lockers[0].bOpened);
    bGood &= TestFalse(TEXT("An opened locker has no opener left"), State.IsOpening(At(2, Spot).Contender));
    State.Step(Out + 8000, {At(1, Spot)}, Opened, bChanged);
    bGood &= TestTrue(TEXT("An opened locker never opens again"), Opened.IsEmpty() && !State.Lockers[0].Opener.IsValid());

    FLDLockerState Late;
    Late.Begin(P, All, 21, Error);
    const int64 Leave = Late.Lockers[0].LeaveT;
    Late.Step(Leave - 1000, {At(1, Late.Lockers[0].Point.PositionCm)}, Opened, bChanged);
    Late.Step(Leave, {At(1, Late.Lockers[0].Point.PositionCm)}, Opened, bChanged);
    Late.View(Leave, View);
    bGood &= TestTrue(TEXT("A locker nobody finished leaves at its time and drops the channel"), bChanged && Opened.IsEmpty()
        && !Late.Lockers[0].Opener.IsValid() && !Late.Lockers[0].bOpened
        && !View.ContainsByPredicate([&](const FLDLockerView& Row) { return Row.AnchorId == Late.Lockers[0].Point.Id; }));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingPeddlerTest, "Lockdown.Rules.DemoRest.Explore.Peddler",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingPeddlerTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDPacingRulesTesting::Approved(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Approved: appears between 135 s and 570 s, stays 60 s, pays 2 points"),
        P.Explore.PeddlerEarliestMs == 135000 && P.Explore.PeddlerLatestMs == 570000 && P.Explore.PeddlerStayMs == 60000
        && P.Explore.PeddlerPoints == 2);
    const TArray<FName> Camps = {TEXT("camp_a"), TEXT("camp_b"), TEXT("camp_c")};
    FString Error;
    TSet<FName> Where;
    int64 Earliest = MAX_int64, Latest = 0;
    for (uint64 Seed = 1; Seed <= 300; ++Seed)
    {
        FLDPeddlerPlan Plan;
        if (!Plan.Plan(P, Camps, Seed, Error)) { AddError(Error); return false; }
        bGood &= Plan.AppearT >= P.Explore.PeddlerEarliestMs && Plan.AppearT <= P.Explore.PeddlerLatestMs
            && Plan.LeaveT == Plan.AppearT + P.Explore.PeddlerStayMs && Camps.Contains(Plan.CampAnchor) && !Plan.bSpawned && !Plan.bGone;
        Where.Add(Plan.CampAnchor);
        Earliest = FMath::Min(Earliest, Plan.AppearT);
        Latest = FMath::Max(Latest, Plan.AppearT);
    }
    bGood &= TestTrue(TEXT("Every plan lies in the window, stays its time and stands beside a camp"), bGood);
    bGood &= TestTrue(TEXT("The time and camp are spread"), Where.Num() == Camps.Num() && Latest - Earliest > 200000);
    FLDPeddlerPlan A, B;
    A.Plan(P, Camps, 8, Error);
    B.Plan(P, Camps, 8, Error);
    bGood &= TestTrue(TEXT("The plan is fixed by the seed"), A.AppearT == B.AppearT && A.CampAnchor == B.CampAnchor);
    FLDPeddlerPlan None;
    bGood &= TestFalse(TEXT("Without camps there is no dealer"), None.Plan(P, {}, 8, Error));
    // A blocked planned spot (a building, a member standing on the anchor) falls back to the anchor, then to the same
    // distance in every other eighth around it, nearest turn first.
    const FVector Anchor(1000, -2000, 300);
    TArray<FVector> Spots;
    FLDPeddlerPlan::Spots(Anchor, UE_DOUBLE_PI / 2., 600., Spots);
    const auto At = [&](double TurnDeg)
    {
        const double Rad = UE_DOUBLE_PI / 2. + FMath::DegreesToRadians(TurnDeg);
        return Anchor + FVector(FMath::Cos(Rad), FMath::Sin(Rad), 0.) * 600.;
    };
    const double Turns[] = {45., -45., 90., -90., 135., -135., 180.};
    bool bOrder = Spots.Num() == 9 && Spots[0].Equals(At(0.), .01) && Spots[1].Equals(Anchor, .01);
    for (int32 Index = 0; bOrder && Index < UE_ARRAY_COUNT(Turns); ++Index) { bOrder = Spots[Index + 2].Equals(At(Turns[Index]), .01); }
    bGood &= TestTrue(TEXT("The dealer's spots: planned, anchor, then the seven other eighths at the same distance"), bOrder);
    TSet<FIntVector> Distinct;
    for (const FVector& Spot : Spots) { Distinct.Add(FIntVector(FMath::RoundToInt(Spot.X), FMath::RoundToInt(Spot.Y), FMath::RoundToInt(Spot.Z))); }
    bGood &= TestTrue(TEXT("Every spot is its own and on the anchor's height"), Distinct.Num() == Spots.Num()
        && !Spots.ContainsByPredicate([&](const FVector& Spot) { return Spot.Z != Anchor.Z; }));
    return bGood;
}

// APP_SPEC §2.1: each hotspot's rule in isolation (PO 2026-12-11 library of fifteen).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPacingHotspotRulesTest, "Lockdown.Rules.DemoRest.HotspotRules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPacingHotspotRulesTest::RunTest(const FString& Parameters)
{
    const FGuid A(1, 0, 0, 0), B(2, 0, 0, 0), C(3, 0, 0, 0);
    // 捉迷藏: still 2 s hides; a step, a release or a hit shows the body 1.5 s.
    bool bGood = TestTrue(TEXT("Still for the hide time hides"), LDPacing::DailyHidden(2000, 0, -100000, -1, 2000, 1500)
        && !LDPacing::DailyHidden(1999, 0, -100000, -1, 2000, 1500));
    bGood &= TestTrue(TEXT("A release or a hit reveals for the reveal time"), !LDPacing::DailyHidden(5000, 0, 4000, -1, 2000, 1500)
        && LDPacing::DailyHidden(5500, 0, 4000, -1, 2000, 1500) && !LDPacing::DailyHidden(5000, 0, -100000, 3600, 2000, 1500));
    // 悬赏: most kills, then level, then the earlier seat; the target's kill scores the scale.
    bGood &= TestTrue(TEXT("The bounty is the kill leader"), LDPacing::PickBounty({{A, 2, 9, 0}, {B, 3, 1, 5}}) == B);
    bGood &= TestTrue(TEXT("Ties go to the level, then the seat"), LDPacing::PickBounty({{A, 2, 4, 3}, {B, 2, 5, 5}}) == B
        && LDPacing::PickBounty({{A, 2, 5, 3}, {B, 2, 5, 1}}) == B && !LDPacing::PickBounty({}).IsValid());
    bGood &= TestTrue(TEXT("The bounty kill scores double, others one"), LDPacing::KillScore(true, 20000) == 2
        && LDPacing::KillScore(false, 20000) == 1 && LDPacing::KillScore(true, 10000) == 1);
    // 烫手山芋: only the holder's punch passes it, never straight back inside the passer's immunity.
    bGood &= TestTrue(TEXT("The holder's punch passes the bomb"), LDPacing::PotatoPasses(A, A, B, FGuid(), 0, 0)
        && !LDPacing::PotatoPasses(A, B, C, FGuid(), 0, 0) && !LDPacing::PotatoPasses(FGuid(), A, B, FGuid(), 0, 0));
    bGood &= TestTrue(TEXT("The passer is immune for a moment"), !LDPacing::PotatoPasses(B, B, A, A, 400, 500)
        && LDPacing::PotatoPasses(B, B, A, A, 500, 500) && LDPacing::PotatoPasses(B, B, C, A, 400, 500));
    bGood &= TestEqual(TEXT("The blast takes 40% of max HP"), LDPacing::ShareBp(250000, 4000), int64(100000));
    // 技能不要钱: cooldowns -70%; 3% of max HP a cast.
    bGood &= TestTrue(TEXT("A 10 s cooldown becomes 3 s"), LDPacing::CutCooldownMs(10000, 7000) == 3000 && LDPacing::CutCooldownMs(1, 9999) == 1);
    bGood &= TestEqual(TEXT("A cast costs 3% of max HP"), LDPacing::ShareBp(200000, 300), int64(6000));
    // 天降横财: a drop every 20 s inside the segment.
    TArray<int64> Lands;
    LDPacing::RainLandOffsets(60000, 20000, Lands);
    bGood &= TestTrue(TEXT("Drops land every interval strictly inside the segment"), Lands == TArray<int64>({20000, 40000}));
    // 越杀越大: +8% a kill to ten stacks.
    int32 Stacks = 0;
    for (int32 Kill = 0; Kill < 12; ++Kill) { Stacks = LDPacing::GrowStacksAfterKill(Stacks, 10); }
    bGood &= TestTrue(TEXT("Growth stacks to the cap"), Stacks == 10 && LDPacing::GrowBp(Stacks, 800) == 8000 && LDPacing::GrowBp(0, 800) == 0);
    // 台风: a flight turns half way toward the wind.
    const FVector Bent = LDPacing::TyphoonBend(FVector(1, 0, 0), FVector2D(0, 1), 5000);
    bGood &= TestTrue(TEXT("A flight bends toward the wind"), Bent.Equals(FVector(1, 1, 0).GetSafeNormal(), 1e-6)
        && LDPacing::TyphoonBend(FVector(1, 0, 0), FVector2D(0, 1), 0).Equals(FVector(1, 0, 0)));
    return bGood;
}

#endif
