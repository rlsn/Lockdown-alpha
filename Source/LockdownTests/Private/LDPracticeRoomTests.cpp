#include "Framework/LDPracticeRoom.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDevTestProtocol.h"
#include "Development/LDGrowthDirector.h"
#include "Development/LDProgressionRules.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "UI/LDDevTestPanel.h"

namespace
{
FLDDevTestCommand PracticeCommand(ELDDevTestOp Op, int64 Amount)
{
    FLDDevTestCommand Command;
    Command.Generation = 1;
    Command.Life = 1;
    Command.RequestId = 1;
    Command.Op = Op;
    Command.Amount = Amount;
    return Command;
}
}

// P4-C 后街练功场: the three toggles are practice-field commands only (an ordinary or development room refuses each at
// admission), their shapes, who may send them, and the rules each toggle switches.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPracticeRoomRulesTest, "Lockdown.Rules.PracticeRoomToggles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPracticeRoomRulesTest::RunTest(const FString& Parameters)
{
    const ELDDevTestOp Toggles[] = {ELDDevTestOp::SetPracticeBudget, ELDDevTestOp::SetPracticeSparring, ELDDevTestOp::ResetPracticeBlock,
        ELDDevTestOp::SetPracticeDuel};
    for (uint16 Raw = 0; Raw <= MAX_uint8; ++Raw)
    {
        const ELDDevTestOp Op = static_cast<ELDDevTestOp>(Raw);
        const bool bToggle = Op == ELDDevTestOp::SetPracticeBudget || Op == ELDDevTestOp::SetPracticeSparring
            || Op == ELDDevTestOp::ResetPracticeBlock || Op == ELDDevTestOp::SetPracticeDuel;
        TestEqual(FString::Printf(TEXT("Practice-field-only opcode %u"), uint32(Raw)), LDDevTest::IsPracticeRoomOnly(Op), bToggle);
    }
    for (const ELDDevTestOp Op : Toggles)
    {
        TestTrue(TEXT("A toggle is a known op"), LDDevTest::IsKnownOp(Op));
        TestFalse(TEXT("A toggle is never one of the development rooms' practice ops"), LDDevTest::IsPracticeOp(Op));
        TestEqual(TEXT("Only the 连招 budget belongs to the caller; the room toggles are the host's"),
            LDDevTest::IsMatchWide(Op), Op != ELDDevTestOp::SetPracticeBudget);
    }
    // Shapes: the budget's three amounts, the three sparring modes, the duel's on/off and a bare reset.
    for (const int64 Amount : {int64(0), int64(8), int64(16)})
    { TestTrue(TEXT("A budget amount is admitted"), LDDevTest::ValidateShape(PracticeCommand(ELDDevTestOp::SetPracticeBudget, Amount)) == ELDGrowthReason::None); }
    for (const int64 Amount : {int64(-1), int64(1), int64(7), int64(9), int64(17)})
    { TestTrue(TEXT("Any other budget is refused"), LDDevTest::ValidateShape(PracticeCommand(ELDDevTestOp::SetPracticeBudget, Amount)) == ELDGrowthReason::NumericDomain); }
    for (const int64 Mode : {int64(0), int64(1), int64(2)})
    { TestTrue(TEXT("A sparring mode is admitted"), LDDevTest::ValidateShape(PracticeCommand(ELDDevTestOp::SetPracticeSparring, Mode)) == ELDGrowthReason::None); }
    TestTrue(TEXT("An unknown sparring mode is refused"),
        LDDevTest::ValidateShape(PracticeCommand(ELDDevTestOp::SetPracticeSparring, 3)) == ELDGrowthReason::NumericDomain);
    TestTrue(TEXT("The duel takes on or off"), LDDevTest::ValidateShape(PracticeCommand(ELDDevTestOp::SetPracticeDuel, 1)) == ELDGrowthReason::None
        && LDDevTest::ValidateShape(PracticeCommand(ELDDevTestOp::SetPracticeDuel, 2)) == ELDGrowthReason::NumericDomain);
    TestTrue(TEXT("The reset names nothing"), LDDevTest::ValidateShape(PracticeCommand(ELDDevTestOp::ResetPracticeBlock, 0)) == ELDGrowthReason::None
        && LDDevTest::ValidateShape(PracticeCommand(ELDDevTestOp::ResetPracticeBlock, 1)) == ELDGrowthReason::NumericDomain);

    // An ordinary room (no practice game mode) refuses every toggle at admission, before any request stream or growth domain.
    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("The admission fixture has a world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    ALDGrowthDirector* Growth = World->SpawnActor<ALDGrowthDirector>();
    if (!TestNotNull(TEXT("The admission fixture has a growth director"), Growth)) { return false; }
    for (const ELDDevTestOp Op : Toggles)
    {
        for (const bool bHost : {false, true})
        {
            const FLDDevTestResult Result = Growth->QueueDevTest(FGuid(1, 2, 3, 4), PracticeCommand(Op, 0), bHost);
            TestTrue(FString::Printf(TEXT("An ordinary room refuses %s"), LDDevTest::OpName(Op)),
                Result.Status == ELDAdmissionStatus::AdmissionRejected && Result.Reason == LDGrowthWire::Raw(ELDGrowthReason::NotAuthority)
                && Result.Detail.Contains(TEXT("练功场")) && !Result.bSequenceReserved);
        }
    }

    // ① 连招: the real check sets exactly the level: up through the reward path's grant to its threshold, down (Phase 4R) by a
    // rebuild from the match start and the target's whole threshold granted again.
    FLDDemoProgressionDefinition Progression;
    Progression.MaxLevel = 16;
    for (int32 Level = 1; Level <= 16; ++Level) { Progression.XPThresholds.Add(int64(Level - 1) * 100); }
    int64 Grant = -1;
    bool bRebuild = true;
    TestTrue(TEXT("L8 from level one grants the XP up to its threshold"),
        LDPracticeRoom::BudgetGrantXP(Progression, 30, 1, 8, Grant, bRebuild) && Grant == 670 && !bRebuild);
    TestTrue(TEXT("A player above the level is rebuilt and granted the whole threshold"),
        LDPracticeRoom::BudgetGrantXP(Progression, 1600, 16, 8, Grant, bRebuild) && Grant == 700 && bRebuild);
    TestTrue(TEXT("A player at the level changes nothing"),
        LDPracticeRoom::BudgetGrantXP(Progression, 750, 8, 8, Grant, bRebuild) && Grant == 0 && !bRebuild);
    TestFalse(TEXT("A level past the table's top is refused"), LDPracticeRoom::BudgetGrantXP(Progression, 0, 1, 17, Grant, bRebuild));
    TestEqual(TEXT("Unlimited lights the first segment"), LDDevPanel::BudgetSegment(true, 16), 0);
    TestEqual(TEXT("A real check at L8 lights L8"), LDDevPanel::BudgetSegment(false, 9), 1);
    TestEqual(TEXT("A real check at L16 lights L16"), LDDevPanel::BudgetSegment(false, 16), 2);
    TestEqual(TEXT("A real check below L8 lights nothing"), LDDevPanel::BudgetSegment(false, 3), int32(INDEX_NONE));

    // ② 陪练: 木桩 stills the monster dummies; the default fights back; 模拟持章冲圈 AI lays its own route (Phase 4R).
    TestTrue(TEXT("木桩 stands the monsters still"), LDPracticeRoom::MonstersStandStill(ELDPracticeSparring::Dummies));
    TestFalse(TEXT("野怪反击 keeps the camp rules"), LDPracticeRoom::MonstersStandStill(ELDPracticeSparring::MonstersFightBack));
    TestTrue(TEXT("The two dummy modes are available"), LDPracticeRoom::IsSparringAvailable(ELDPracticeSparring::Dummies)
        && LDPracticeRoom::IsSparringAvailable(ELDPracticeSparring::MonstersFightBack));
    TestTrue(TEXT("The emblem runner is available in the practice field"),
        LDPracticeRoom::IsSparringAvailable(ELDPracticeSparring::EmblemRunner));

    // ③ 好友斗牛: off, a human never reaches another human (himself and every non-human stay reachable); on, nothing is
    // isolated, and a human's death stands again after 1.5 s while every other wait is kept.
    TestTrue(TEXT("Duel off isolates two humans"), LDPracticeRoom::IsolatesHit(false, true, true, false));
    TestFalse(TEXT("Duel off keeps a human's own body"), LDPracticeRoom::IsolatesHit(false, true, true, true));
    TestFalse(TEXT("Duel off keeps a human against a dummy"), LDPracticeRoom::IsolatesHit(false, true, false, false));
    TestFalse(TEXT("Duel off keeps a monster against a human"), LDPracticeRoom::IsolatesHit(false, false, true, false));
    TestFalse(TEXT("Duel on lifts the isolation"), LDPracticeRoom::IsolatesHit(true, true, true, false));
    TestEqual(TEXT("A duel death waits one and a half seconds"), LDPracticeRoom::RespawnWaitMs(true, true, 6000), int64(1500));
    TestEqual(TEXT("A death outside the duel keeps its wait"), LDPracticeRoom::RespawnWaitMs(false, true, 6000), int64(6000));
    TestEqual(TEXT("A dummy keeps its wait in the duel"), LDPracticeRoom::RespawnWaitMs(true, false, 3000), int64(3000));

    // The strip shows in the practice field only and never over the build page, the stat ring or the open drawer.
    TestTrue(TEXT("The strip shows in the practice field"), LDDevPanel::StripShown(true, false, false));
    TestFalse(TEXT("No strip outside the practice field"), LDDevPanel::StripShown(false, false, false));
    TestFalse(TEXT("No strip over the frozen build pages"), LDDevPanel::StripShown(true, true, false));
    TestFalse(TEXT("No strip over the open drawer"), LDDevPanel::StripShown(true, false, true));

    // 一键复原街区 reaches the props of its own world only.
    UWorld* Other = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("A second world"), Other)) { return false; }
    ON_SCOPE_EXIT { Other->DestroyWorld(false); };
    int32 Heard = 0;
    const FDelegateHandle Listener = LDPracticeRoom::OnBlockReset().AddLambda([&Heard, World](UWorld* ResetWorld) { Heard += ResetWorld == World ? 1 : 0; });
    LDPracticeRoom::OnBlockReset().Broadcast(Other);
    LDPracticeRoom::OnBlockReset().Broadcast(World);
    LDPracticeRoom::OnBlockReset().Remove(Listener);
    TestEqual(TEXT("A reset names its world"), Heard, 1);
    return true;
}

// Phase 4R: L16 -> L8 rebuilds the contender to exactly L8. The growth director replays this plan: the reset composite puts
// him at the match start (zero XP, level one, no allocated points), then the reward path grants the planned XP.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPracticeBudgetDowngradeTest, "Lockdown.Rules.PracticeRoom.BudgetDowngrade",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPracticeBudgetDowngradeTest::RunTest(const FString& Parameters)
{
    FLDDemoContentDefinitions Content;
    Content.Progression.MaxLevel = 16;
    Content.Progression.XPStart = 0;
    for (int32 Level = 1; Level <= 16; ++Level) { Content.Progression.XPThresholds.Add(int64(Level - 1) * 150); }
    Content.Parameters.OpeningPoints = 3;
    Content.Parameters.PointsPerLevel = 2;
    Content.Parameters.MaxLevelPoints = 1;
    Content.Parameters.MaxLevelPointsXP = 1500;
    Content.Parameters.MaxLevelPointsXPStep = 1500;
    const FLDDemoProgressionDefinition& Table = Content.Progression;
    int64 XP = 0;
    uint8 Level = 1;
    int64 Grant = 0;
    bool bRebuild = false;
    // L16 from the match start.
    if (!TestTrue(TEXT("L16 is a grant from level one"), LDPracticeRoom::BudgetGrantXP(Table, XP, Level, 16, Grant, bRebuild) && !bRebuild))
    { return false; }
    XP += Grant;
    TestTrue(TEXT("The grant reaches L16"), LDProgression::LevelForXP(Table, XP, Level) == ELDGrowthReason::None && Level == 16);
    int64 PointsAtTop = 0;
    TestTrue(TEXT("L16 earns its points"), LDProgression::EarnedPoints(Content, Level, XP, PointsAtTop) == ELDGrowthReason::None);
    // L8 from L16: a rebuild, then the whole L8 threshold.
    if (!TestTrue(TEXT("L8 from L16 rebuilds"), LDPracticeRoom::BudgetGrantXP(Table, XP, Level, 8, Grant, bRebuild) && bRebuild))
    { return false; }
    XP = Grant;
    TestTrue(TEXT("The rebuilt contender stands at exactly L8"), LDProgression::LevelForXP(Table, XP, Level) == ELDGrowthReason::None
        && Level == 8);
    TestEqual(TEXT("His XP is exactly the L8 threshold"), XP, Table.XPThresholds[7]);
    int64 L8Points = 0;
    TestTrue(TEXT("L8 earns its points"), LDProgression::EarnedPoints(Content, Level, XP, L8Points) == ELDGrowthReason::None);
    TestEqual(TEXT("His point budget is exactly L8's (opening points and seven levels)"), L8Points,
        Content.Parameters.OpeningPoints + 7 * Content.Parameters.PointsPerLevel);
    TestTrue(TEXT("L8's budget is below L16's"), L8Points < PointsAtTop);
    TestTrue(TEXT("L8 again changes nothing"), LDPracticeRoom::BudgetGrantXP(Table, XP, Level, 8, Grant, bRebuild) && Grant == 0
        && !bRebuild);
    return true;
}

// Phase 4R 模拟持章冲圈 AI: the sandbox round on the final's own pickup and read rules, and its own round ends.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDPracticeEmblemRunnerTest, "Lockdown.Rules.PracticeRoom.EmblemRunner",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDPracticeEmblemRunnerTest::RunTest(const FString& Parameters)
{
    FLDTurfRushParams RunnerTerms;
    RunnerTerms.WinScore = 2;
    RunnerTerms.DeliverMs = 2500;
    RunnerTerms.LifeMs = 75000;
    RunnerTerms.PickupRadiusCm = 150.;
    const double RingRadius = 250.;
    const int64 Pause = 3000;
    const FGuid Runner(1, 2, 3, 4);
    const FVector Start(0., 0., 0.), Ring(3250., 0., 0.), Far(-2000., 0., 0.);
    const auto Alive = [](const FVector& Foot, uint32 Life, bool bStunned, bool bKnocked = false)
    {
        FLDPracticeRunnerSample Made;
        Made.bAlive = true;
        Made.Life = Life;
        Made.FootCm = Foot;
        Made.bStunned = bStunned;
        Made.bKnocked = bKnocked;
        return Made;
    };
    const FLDPracticeRunnerSample Dead;
    const TArray<FLDTurfBodySample> NoRivals;
    FLDTurfBodySample Human;
    Human.Contender = FGuid(5, 6, 7, 8);
    Human.Life = 1;
    Human.bAlive = true;
    Human.FootCm = Ring;
    TArray<FLDTurfBodySample> InRing;
    InRing.Add(Human);
    FLDPracticeRunnerLoop Loop;
    FString Error;
    const auto StepLoop = [&](int64 AtMs, const FLDPracticeRunnerSample& Runs, const TArray<FLDTurfBodySample>& Rivals)
    { return Loop.Step(AtMs, Runs, Rivals, Error); };
    const auto Is = [&Loop](ELDPracticeRunnerPhase Wanted) { return Loop.GetPhase() == Wanted; };

    TestFalse(TEXT("A loop needs its runner"), Loop.Begin(RunnerTerms, RingRadius, FGuid(), Start, Ring, Pause, 0, Error));
    TestFalse(TEXT("A ring overlapping the start point is refused"),
        Loop.Begin(RunnerTerms, RingRadius, Runner, Start, FVector(300., 0., 0.), Pause, 0, Error));
    if (!TestTrue(TEXT("The loop begins waiting for its first round"), Loop.Begin(RunnerTerms, RingRadius, Runner, Start, Ring, Pause, 0, Error)
        && Is(ELDPracticeRunnerPhase::Reset))) { return false; }
    TestEqual(TEXT("The ring takes the final's delivery radius"), Loop.GetRingRadiusCm(), RingRadius);

    // Round one: the badge at the start point, picked up inside the pickup radius, carried into the ring, delivered after
    // DeliverMs of reading; a stun while running (no read yet) changes nothing.
    TestTrue(TEXT("The first round lays the badge at the start point"), StepLoop(0, Alive(Start, 1, false), NoRivals)
        && Is(ELDPracticeRunnerPhase::Pickup) && Loop.GetRounds() == 1 && Loop.IsBadgeOnGround() && Loop.GetBadge().Equals(Start)
        && Loop.Goal().Equals(Start));
    TestTrue(TEXT("The runner picks it up inside the pickup radius"), StepLoop(100, Alive(FVector(100., 0., 0.), 1, false), NoRivals)
        && Is(ELDPracticeRunnerPhase::Run) && !Loop.IsBadgeOnGround() && Loop.Goal().Equals(Ring) && Loop.GoalReachCm() == RingRadius);
    TestTrue(TEXT("A stun while running keeps the badge carried"), StepLoop(1000, Alive(FVector(1600., 0., 0.), 1, true), NoRivals)
        && Is(ELDPracticeRunnerPhase::Run) && !Loop.IsBadgeOnGround());
    TestTrue(TEXT("In the ring he reads"), StepLoop(5000, Alive(Ring, 1, false), NoRivals) && Is(ELDPracticeRunnerPhase::Read));
    TestTrue(TEXT("The read is not done before DeliverMs"), StepLoop(7400, Alive(Ring, 1, false), NoRivals) && Is(ELDPracticeRunnerPhase::Read));
    TestTrue(TEXT("The read delivers at DeliverMs"), StepLoop(7500, Alive(Ring, 1, false), NoRivals) && Is(ELDPracticeRunnerPhase::Reset)
        && Loop.GetLastOutcome() == ELDPracticeRunnerOutcome::Delivered && Loop.GetDeliveries() == 1 && Loop.GetFinished() == 1
        && !Loop.IsBadgeOnGround() && Loop.Goal().Equals(Start));
    TestTrue(TEXT("The next round waits its pause"), StepLoop(10400, Alive(Ring, 1, false), NoRivals) && Is(ELDPracticeRunnerPhase::Reset));
    TestTrue(TEXT("The next round starts at the start point after the pause"), StepLoop(10500, Alive(Ring, 1, false), NoRivals)
        && Is(ELDPracticeRunnerPhase::Pickup) && Loop.GetRounds() == 2 && Loop.GetBadge().Equals(Start));

    // Round two, the final's D0 rules: damage never breaks the read (no sample flag exists for it); an unheld stun on the
    // reading runner clears the read, he keeps the badge and reads again from the start; a full 掏兜 stack knocks the badge
    // down where he stands and it lies through the pause.
    const FVector Struck = Ring + FVector(50., 0., 0.);
    TestTrue(TEXT("Round two is carried"), StepLoop(10600, Alive(Start, 1, false), NoRivals) && Is(ELDPracticeRunnerPhase::Run));
    TestTrue(TEXT("Round two reads"), StepLoop(15000, Alive(Ring, 1, false), NoRivals) && Is(ELDPracticeRunnerPhase::Read));
    TestTrue(TEXT("An unheld stun clears the read but keeps the badge carried"), StepLoop(15100, Alive(Ring, 1, true), NoRivals)
        && Is(ELDPracticeRunnerPhase::Read) && !Loop.IsBadgeOnGround() && Loop.GetFinished() == 1);
    TestTrue(TEXT("The stunned read starts over: no delivery DeliverMs after its first start"),
        StepLoop(17500, Alive(Ring, 1, false), NoRivals) && Is(ELDPracticeRunnerPhase::Read) && Loop.GetDeliveries() == 1);
    TestTrue(TEXT("A full 掏兜 stack knocks the badge down where he stands"), StepLoop(17550, Alive(Struck, 1, false, true), NoRivals)
        && Is(ELDPracticeRunnerPhase::Reset) && Loop.GetLastOutcome() == ELDPracticeRunnerOutcome::Interrupted
        && Loop.IsBadgeOnGround() && Loop.GetBadge().Equals(Struck) && Loop.GetDeliveries() == 1);
    TestTrue(TEXT("The knocked badge lies through the pause"), StepLoop(20500, Alive(Struck, 1, false), NoRivals) && Loop.IsBadgeOnGround());

    // Round three: a human in the ring holds the read (the final's rule) past DeliverMs; leaving the ring breaks it; the
    // runner's death loses the badge.
    TestTrue(TEXT("Round three starts"), StepLoop(20600, Alive(Start, 1, false), NoRivals) && Is(ELDPracticeRunnerPhase::Pickup)
        && Loop.GetRounds() == 3);
    TestTrue(TEXT("Round three is carried"), StepLoop(20700, Alive(Start, 1, false), InRing) && Is(ELDPracticeRunnerPhase::Run));
    TestTrue(TEXT("A human in the ring holds the read"), StepLoop(22500, Alive(Ring, 1, false), InRing) && Is(ELDPracticeRunnerPhase::Read)
        && Loop.IsReadHeld());
    TestTrue(TEXT("A held read does not deliver"), StepLoop(25500, Alive(Ring, 1, false), InRing) && Is(ELDPracticeRunnerPhase::Read)
        && Loop.GetDeliveries() == 1);
    TestTrue(TEXT("Leaving the ring breaks the read"), StepLoop(25600, Alive(Ring + FVector(600., 0., 0.), 1, false), NoRivals)
        && Is(ELDPracticeRunnerPhase::Run));
    TestTrue(TEXT("A killed runner loses the badge"), StepLoop(25700, Dead, NoRivals) && Is(ELDPracticeRunnerPhase::Reset)
        && Loop.GetLastOutcome() == ELDPracticeRunnerOutcome::Killed && !Loop.IsBadgeOnGround());
    TestTrue(TEXT("A dead runner waits for his next life"), StepLoop(28700, Dead, NoRivals) && Is(ELDPracticeRunnerPhase::Reset));
    TestTrue(TEXT("His next life starts the next round"), StepLoop(28800, Alive(Start, 2, false), NoRivals)
        && Is(ELDPracticeRunnerPhase::Pickup) && Loop.GetRounds() == 4);
    TestTrue(TEXT("Round four is carried"), StepLoop(28900, Alive(Start, 2, false), NoRivals) && Is(ELDPracticeRunnerPhase::Run));
    TestTrue(TEXT("A new life seen without its death loses the badge too"), StepLoop(29000, Alive(Start, 3, false), NoRivals)
        && Loop.GetLastOutcome() == ELDPracticeRunnerOutcome::Killed && Loop.GetFinished() == 4);

    // Round five: a badge nobody picks up runs out of its life; round six: a human standing on the badge never takes it.
    const int64 Five = 32000;
    TestTrue(TEXT("Round five starts"), StepLoop(Five, Alive(Far, 3, false), NoRivals) && Is(ELDPracticeRunnerPhase::Pickup));
    TestTrue(TEXT("A 掏兜 knock without the badge changes nothing"), StepLoop(Five + 50, Alive(Far, 3, false, true), NoRivals)
        && Is(ELDPracticeRunnerPhase::Pickup) && Loop.IsBadgeOnGround());
    TestTrue(TEXT("An unpicked badge expires with its life"), StepLoop(Five + RunnerTerms.LifeMs, Alive(Far, 3, false), NoRivals)
        && Is(ELDPracticeRunnerPhase::Reset) && Loop.GetLastOutcome() == ELDPracticeRunnerOutcome::Expired);
    TestTrue(TEXT("Round six starts"), StepLoop(Five + RunnerTerms.LifeMs + Pause, Alive(Far, 3, false), NoRivals)
        && Is(ELDPracticeRunnerPhase::Pickup) && Loop.GetRounds() == 6);
    Human.FootCm = Start;
    TArray<FLDTurfBodySample> OnBadge;
    OnBadge.Add(Human);
    TestTrue(TEXT("A human on the badge never takes it"), StepLoop(Five + 100 + RunnerTerms.LifeMs + Pause, Alive(Far, 3, false), OnBadge)
        && Is(ELDPracticeRunnerPhase::Pickup) && Loop.IsBadgeOnGround());
    TestFalse(TEXT("The loop never steps back in time"), StepLoop(0, Alive(Far, 3, false), NoRivals));

    Loop.End();
    TestTrue(TEXT("Ending the loop turns it off"), !Loop.IsActive() && Is(ELDPracticeRunnerPhase::Off) && Loop.GetRounds() == 0);
    TestFalse(TEXT("An ended loop takes no step"), StepLoop(0, Alive(Start, 1, false), NoRivals));

    // The route: every candidate ring stands 30-35 m from the start point, in a fixed order.
    TArray<FVector> Candidates, Again;
    LDPracticeRoom::RunnerRingCandidates(Start, Candidates);
    LDPracticeRoom::RunnerRingCandidates(Start, Again);
    TestTrue(TEXT("The route has candidates"), !Candidates.IsEmpty());
    TestTrue(TEXT("Every candidate lies in the route band"), !Candidates.ContainsByPredicate([&Start](const FVector& Candidate)
        { return !LDPracticeRoom::IsRunnerSpan(Start, Candidate); }));
    TestTrue(TEXT("The candidates come in a fixed order"), Candidates == Again);
    TestFalse(TEXT("A ring too near is outside the band"), LDPracticeRoom::IsRunnerSpan(Start, FVector(2900., 0., 0.)));
    TestFalse(TEXT("A ring too far is outside the band"), LDPracticeRoom::IsRunnerSpan(Start, FVector(3600., 0., 0.)));
    return true;
}
#endif
