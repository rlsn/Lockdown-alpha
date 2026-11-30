#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDMomentum.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentJson.h"
#include "LDTestApprovedFixture.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

// Issue #287 spec §16 P1 rules on the pure momentum and combo functions and the approved catalog.

namespace LDMomentumRulesTests
{
bool Approved(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& Out)
{
    return LDTestApprovedFixture::Read(Test, Out) && Out.IsValid();
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMomentumIncomeTest, "Lockdown.Rules.Combat.Momentum.Income",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDMomentumIncomeTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDMomentumRulesTests::Approved(*this, Catalog)) { return false; }
    const FLDDemoMomentumParameters& P = Catalog->Get().Parameters.Momentum;
    TestTrue(TEXT("The approved incomes: basic 10 per 1.334 s, skill hit 5, reaction 10, combat 5/s"),
        P.BasicPerRefP2 == 1000 && P.BasicRefIntervalMs == 1334 && P.SkillHitP2 == 500 && P.ReactionP2 == 1000
        && P.CombatPerSec.Numerator == 5 * P.CombatPerSec.Denominator);
    TestEqual(TEXT("A basic at the reference interval gains the reference amount"), LDMomentum::BasicGainP2(P, 1334), int64(1000));
    // Momentum per second from basics does not depend on attack speed: faster swings gain less each.
    const double Reference = double(LDMomentum::BasicGainP2(P, 1334)) * 1000. / 1334.;
    for (const int64 IntervalMs : {200, 435, 667, 1000, 2000, 2667})
    {
        const double PerSecond = double(LDMomentum::BasicGainP2(P, IntervalMs)) * 1000. / double(IntervalMs);
        TestTrue(FString::Printf(TEXT("Basics every %lld ms gain %.2f/s, the same as at the reference"), IntervalMs, PerSecond / 100.),
            FMath::Abs(PerSecond - Reference) <= 1000. / double(IntervalMs));
    }
    TestEqual(TEXT("A non-positive interval gains nothing"), LDMomentum::BasicGainP2(P, 0), int64(0));
    int64 Applied = 0;
    TestEqual(TEXT("Income stops at the maximum"), LDMomentum::Apply(P, 9800, 500, Applied), P.MaxP2);
    TestEqual(TEXT("and reports what it really added"), Applied, int64(200));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMomentumSpendTest, "Lockdown.Rules.Combat.Momentum.Spend",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDMomentumSpendTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDMomentumRulesTests::Approved(*this, Catalog)) { return false; }
    const FLDDemoMomentumParameters& P = Catalog->Get().Parameters.Momentum;
    FLDActiveGateInput Gate;
    Gate.NowMs = 1000;
    Gate.ReadyAtMs = 0;
    Gate.MomentumCostP2 = 3000;
    Gate.MomentumP2 = 2999;
    TestEqual(TEXT("Below the cost the release is refused as MomentumShort"),
        LDCombatSourceRules::ActiveGate(Gate, Catalog->Get().Policies), ELDCombatReject::MomentumShort);
    Gate.MomentumP2 = 3000;
    TestEqual(TEXT("At the cost it passes"), LDCombatSourceRules::ActiveGate(Gate, Catalog->Get().Policies), ELDCombatReject::None);
    int64 Applied = 0;
    TestEqual(TEXT("A payment never leaves the bar below zero"), LDMomentum::Apply(P, 2000, -3000, Applied), int64(0));
    TestEqual(TEXT("and pays only what was there"), Applied, int64(-2000));
    for (const FLDDemoAbilityDefinition& Ability : Catalog->Get().Abilities)
    {
        TestTrue(FString::Printf(TEXT("%s costs momentum and the costs never grow with level"), *Ability.Id),
            Ability.Values.MomentumCostP2 > 0 && Catalog->FindValues(Ability, 16)
            && Catalog->FindValues(Ability, 16)->MomentumCostP2 == Ability.Values.MomentumCostP2);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMomentumIdleTest, "Lockdown.Rules.Combat.Momentum.Idle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDMomentumIdleTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDMomentumRulesTests::Approved(*this, Catalog)) { return false; }
    const FLDDemoMomentumParameters& P = Catalog->Get().Parameters.Momentum;
    const FLDDemoRational Rate = P.CombatPerSec;
    FString Error;
    int64 Bar = 4000, Remainder = 0, Combat = 0, Idle = 0;
    TestTrue(TEXT("One second in combat gains 5"), LDMomentum::Settle(P, Rate, TOptional<int64>(0), 0, 1000, Bar, Remainder, Combat, Idle, Error)
        && Bar == 4500 && Combat == 500 && Idle == 0);
    TestTrue(TEXT("The combat window is half-open: idle from IdleDelaySec after the last combat event"),
        LDMomentum::InCombat(P, TOptional<int64>(0), P.IdleDelayMs - 1) && !LDMomentum::InCombat(P, TOptional<int64>(0), P.IdleDelayMs)
        && !LDMomentum::InCombat(P, TOptional<int64>(), 0));
    Bar = 8000; Remainder = 0;
    TestTrue(TEXT("Idle above the start drifts down 10/s"), LDMomentum::Settle(P, Rate, TOptional<int64>(0), 10000, 11000, Bar, Remainder,
        Combat, Idle, Error) && Bar == 7000 && Idle == -1000);
    Bar = 2000; Remainder = 0;
    TestTrue(TEXT("Idle below the start drifts up 10/s"), LDMomentum::Settle(P, Rate, TOptional<int64>(), 10000, 11000, Bar, Remainder,
        Combat, Idle, Error) && Bar == 3000 && Idle == 1000);
    Bar = 5500; Remainder = 0;
    TestTrue(TEXT("The drift stops at the start value"), LDMomentum::Settle(P, Rate, TOptional<int64>(), 10000, 12000, Bar, Remainder,
        Combat, Idle, Error) && Bar == P.StartP2);
    Bar = 9900; Remainder = 0;
    TestTrue(TEXT("Combat gain stops at the maximum"), LDMomentum::Settle(P, Rate, TOptional<int64>(0), 0, 2000, Bar, Remainder,
        Combat, Idle, Error) && Bar == P.MaxP2);
    TestFalse(TEXT("A reversed interval is refused"), LDMomentum::Settle(P, Rate, TOptional<int64>(0), 2000, 1000, Bar, Remainder,
        Combat, Idle, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDComboStepsTest, "Lockdown.Rules.Combat.Combo.Steps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDComboStepsTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDMomentumRulesTests::Approved(*this, Catalog)) { return false; }
    const FLDDemoComboParameters& P = Catalog->Get().Parameters.Combo;
    TestTrue(TEXT("The approved steps are 0.75, 0.75, 1.1 and the reset 2.5 s"),
        LDMomentum::ComboRatioBp(P, 1) == 7500 && LDMomentum::ComboRatioBp(P, 2) == 7500 && LDMomentum::ComboRatioBp(P, 3) == 11000
        && LDMomentum::ComboRatioBp(P, 0) == 10000 && P.ResetMs == 2500);
    uint8 Step = LDMomentum::NextComboStep(0, 0, 1000, P.ResetMs);
    TestEqual(TEXT("The first swing is step 1"), int32(Step), 1);
    Step = LDMomentum::NextComboStep(Step, 1000, 2000, P.ResetMs);
    TestEqual(TEXT("then 2"), int32(Step), 2);
    Step = LDMomentum::NextComboStep(Step, 2000, 3000, P.ResetMs);
    TestEqual(TEXT("then 3"), int32(Step), 3);
    Step = LDMomentum::NextComboStep(Step, 3000, 4000, P.ResetMs);
    TestEqual(TEXT("and around to 1"), int32(Step), 1);
    TestEqual(TEXT("At exactly the reset the combo goes on"), int32(LDMomentum::NextComboStep(2, 1000, 3500, P.ResetMs)), 3);
    TestEqual(TEXT("More than the reset after the previous start starts over"), int32(LDMomentum::NextComboStep(2, 1000, 3501, P.ResetMs)), 1);
    return true;
}

#endif
