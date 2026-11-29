#include "Combat/LDCombatControlRules.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDTacticalRules.h"
#include "Combat/LDAttributeProjection.h"
#include "UI/LDHUDModel.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include <limits>
#include "LDTestApprovedFixture.h"

namespace LDCombatControlTestDetail
{
    FLDDemoRational Rational(int64 Numerator, int64 Denominator = 1)
    {
        FLDDemoRational Value;
        Value.Numerator = Numerator;
        Value.Denominator = Denominator;
        return Value;
    }

    FLDCombatRoot Instance(int64 ExpiresAtMs, const FGuid& Source = FGuid::NewGuid())
    {
        FLDCombatRoot Control;
        Control.EffectId = FGuid::NewGuid();
        Control.SourceEntity = Source;
        Control.ExpiresAtMs = ExpiresAtMs;
        return Control;
    }

    FLDDemoPolicies RootPolicies()
    {
        FLDDemoPolicies Policies;
        Policies.RootBlocks = {ELDDemoRootBlock::Move, ELDDemoRootBlock::Dash};
        return Policies;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatControlMatrixTest, "Lockdown.Rules.DemoControl.ActionMatrix",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatControlMatrixTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatControlTestDetail;
    using EAction = ELDCombatControlAction;
    const FLDDemoPolicies Policies = RootPolicies();
    const TArray<FLDCombatRoot> None;
    const TArray<FLDCombatRoot> Active = {Instance(2000)};
    const EAction Actions[] = {EAction::Move, EAction::Displacement, EAction::Basic, EAction::Cast};
    // Expected matrix rows: Root, Disarm, Stun; columns follow Actions.
    const bool RootRow[] = {true, true, false, false};
    const bool DisarmRow[] = {false, false, true, false};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Actions); ++Index)
    {
        TestEqual(FString::Printf(TEXT("Root column %d"), Index), LDCombatControl::Blocks(Active, None, None, 1000, Policies, Actions[Index]), RootRow[Index]);
        TestEqual(FString::Printf(TEXT("Disarm column %d"), Index), LDCombatControl::Blocks(None, Active, None, 1000, Policies, Actions[Index]), DisarmRow[Index]);
        TestTrue(FString::Printf(TEXT("Stun blocks column %d"), Index), LDCombatControl::Blocks(None, None, Active, 1000, Policies, Actions[Index]));
        TestFalse(FString::Printf(TEXT("Nothing blocks column %d"), Index), LDCombatControl::Blocks(None, None, None, 1000, Policies, Actions[Index]));
        TestFalse(FString::Printf(TEXT("Expiry is half-open, column %d"), Index), LDCombatControl::Blocks(Active, Active, Active, 2000, Policies, Actions[Index]));
    }
    TestTrue(TEXT("Disarm displays only the basic block"), LDCombatControl::DisarmBlockBits() == uint8(ELDCombatControlBlock::Basic));
    const uint8 All = uint8(uint8(ELDCombatControlBlock::Move) | uint8(ELDCombatControlBlock::Basic) | uint8(ELDCombatControlBlock::Cast)
        | uint8(ELDCombatControlBlock::Displacement));
    TestTrue(TEXT("Stun displays every block"), LDCombatControl::StunBlockBits() == All);

    TArray<FLDCombatRoot> Disarms, Stuns;
    const FLDCombatRoot Same = Instance(1500);
    TestTrue(TEXT("A new instance is added"), LDCombatControl::Apply(Stuns, Same, 1000));
    FLDCombatRoot Renewed = Same;
    Renewed.ExpiresAtMs = 9000;
    TestFalse(TEXT("The same effect never renews itself"), LDCombatControl::Apply(Stuns, Renewed, 1100));
    TestFalse(TEXT("An already expired instance is not added"), LDCombatControl::Apply(Disarms, Instance(1000), 1000));
    Disarms.Add(Instance(3000));
    TestFalse(TEXT("Nothing ends before its deadline"), LDCombatControl::ExpireDisarmsAndStuns(Disarms, Stuns, 1499));
    TestTrue(TEXT("The stun ends at its deadline"), LDCombatControl::ExpireDisarmsAndStuns(Disarms, Stuns, 1500) && Stuns.IsEmpty() && Disarms.Num() == 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatEmpowerTest, "Lockdown.Rules.DemoControl.EmpowerOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatEmpowerTest::RunTest(const FString& Parameters)
{
    TArray<FLDCombatEmpower> Armed;
    TArray<FLDCombatEmpower> Taken;
    int64 SumP2 = -1;
    TestTrue(TEXT("Nothing armed, nothing taken"), LDCombatControl::ConsumeEmpowers(Armed, 100, Taken, SumP2) && Taken.IsEmpty() && SumP2 == 0);
    FLDCombatEmpower Value;
    Value.EffectId = FGuid::NewGuid();
    Value.Source.Kind = ELDCombatSourceKind::Learned;
    Value.Source.DefinitionId = TEXT("craft_q_self");
    Value.AmountP2 = 5000;
    Value.ExpiresAtMs = 3100;
    LDCombatControl::ArmEmpower(Armed, Value);
    TestTrue(TEXT("The first landed basic takes the armed bonus"), LDCombatControl::ConsumeEmpowers(Armed, 3099, Taken, SumP2)
        && Taken.Num() == 1 && Taken[0].EffectId == Value.EffectId && SumP2 == 5000);
    TestTrue(TEXT("It is consumed exactly once"), Armed.IsEmpty() && LDCombatControl::ConsumeEmpowers(Armed, 3099, Taken, SumP2)
        && Taken.IsEmpty());
    LDCombatControl::ArmEmpower(Armed, Value);
    TestTrue(TEXT("At its deadline it has expired and gives nothing"), LDCombatControl::ConsumeEmpowers(Armed, 3100, Taken, SumP2)
        && Taken.IsEmpty() && SumP2 == 0);
    TestTrue(TEXT("An expired bonus is dropped, not kept for later"), Armed.IsEmpty());
    return true;
}

#endif
