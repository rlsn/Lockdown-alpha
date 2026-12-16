#include "Framework/LDPracticeRoom.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDevTestProtocol.h"
#include "Development/LDGrowthDirector.h"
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

    // ① 连招: the real check raises the level to its threshold through the reward path and never lowers it.
    FLDDemoProgressionDefinition Progression;
    Progression.MaxLevel = 16;
    for (int32 Level = 1; Level <= 16; ++Level) { Progression.XPThresholds.Add(int64(Level - 1) * 100); }
    int64 Grant = -1;
    TestTrue(TEXT("L8 from level one grants the XP up to its threshold"),
        LDPracticeRoom::BudgetGrantXP(Progression, 30, 1, 8, Grant) && Grant == 670);
    TestTrue(TEXT("A player already past the level gains nothing"), LDPracticeRoom::BudgetGrantXP(Progression, 1600, 16, 8, Grant) && Grant == 0);
    TestFalse(TEXT("A level past the table's top is refused"), LDPracticeRoom::BudgetGrantXP(Progression, 0, 1, 17, Grant));
    TestEqual(TEXT("Unlimited lights the first segment"), LDDevPanel::BudgetSegment(true, 16), 0);
    TestEqual(TEXT("A real check at L8 lights L8"), LDDevPanel::BudgetSegment(false, 9), 1);
    TestEqual(TEXT("A real check at L16 lights L16"), LDDevPanel::BudgetSegment(false, 16), 2);
    TestEqual(TEXT("A real check below L8 lights nothing"), LDDevPanel::BudgetSegment(false, 3), int32(INDEX_NONE));

    // ② 陪练: 木桩 stills the monster dummies; the default fights back; the emblem runner waits for its map content.
    TestTrue(TEXT("木桩 stands the monsters still"), LDPracticeRoom::MonstersStandStill(ELDPracticeSparring::Dummies));
    TestFalse(TEXT("野怪反击 keeps the camp rules"), LDPracticeRoom::MonstersStandStill(ELDPracticeSparring::MonstersFightBack));
    TestTrue(TEXT("The two dummy modes are available"), LDPracticeRoom::IsSparringAvailable(ELDPracticeSparring::Dummies)
        && LDPracticeRoom::IsSparringAvailable(ELDPracticeSparring::MonstersFightBack));
    TestFalse(TEXT("The emblem runner is refused on a field without bridge and ring"),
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
#endif
