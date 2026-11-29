#include "Combat/LDCombatDirector.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Character/LDCharacter.h"
#include "Combat/LDTacticalRules.h"
#include "Development/LDDemoContentCatalog.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "LDTestApprovedFixture.h"

namespace LDCombatRecoveryTestDetail
{
constexpr int64 MicroPerP2 = 1000000;

FLDBodyCombatState Body(ELDVictimKind Kind, int64 MaxHpP2, int64 AtMs)
{
    FLDBodyCombatState State;
    State.Identity = FGuid::NewGuid();
    State.Victim = {Kind, FGuid::NewGuid(), 1};
    State.Resources.MaxHpP2 = MaxHpP2;
    State.Resources.HpP2 = MaxHpP2 / 2;
    State.Resources.Revision = 1;
    // Zero always-on rates isolate the out-of-combat terms.
    State.AttributeProjection.Final.HPRegenPerSec = FLDDemoRational();
    // A life starts out of combat at its spawn moment, exactly as LDCombatLife installs it.
    State.LastCombatAtMs = State.RegenThroughMs = AtMs;
    return State;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatRecoveryTest, "Lockdown.Rules.DemoCombatStatus.OutOfCombatRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// D21: after REGEN.OutOfCombatDelaySec without a combat event every contender recovers a per-second share of its
// current maximum HP; combat stops it at once, and dead or camp bodies do not get it.
bool FLDCombatRecoveryTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatRecoveryTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDDemoContentParameters& P = Content.Parameters;
    bool bGood = TestTrue(TEXT("The approved D21 recovery is 1.5% of maximum HP per second after 5 s"),
        P.OutOfCombatRegenDelayMs == 5000 && P.OutOfCombatMaxHPRegenBp == 150);
    LDTactical::FOutOfCombatRecovery Recovery;
    Recovery.DelayMs = P.OutOfCombatRegenDelayMs;
    Recovery.MaxHPBpPerSec = P.OutOfCombatMaxHPRegenBp;
    const int64 Delay = Recovery.DelayMs;
    const int64 MaxHp = P.MaxHP.BaseP2;
    const int64 HpMicro = MaxHp * Recovery.MaxHPBpPerSec / 10;
    if (!TestTrue(TEXT("Recovery rates are exact per millisecond"), HpMicro * 10 == MaxHp * Recovery.MaxHPBpPerSec))
    {
        return false;
    }

    const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
    if (!TestNotNull(TEXT("An isolated recovery world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };
    ALDCombatDirector* Driver = World->SpawnActor<ALDCombatDirector>();
    ALDCharacter* Plain = World->SpawnActor<ALDCharacter>();
    ALDCharacter* Dead = World->SpawnActor<ALDCharacter>();
    ALDCharacter* Camp = World->SpawnActor<ALDCharacter>();
    ALDCharacter* Respawned = World->SpawnActor<ALDCharacter>();
    if (!Driver || !Plain || !Dead || !Camp || !Respawned)
    {
        AddError(TEXT("Recovery fixture actors failed to spawn"));
        return false;
    }
    Driver->Bodies.Add(Plain, Body(ELDVictimKind::Contender, MaxHp, 0));
    FLDBodyCombatState DeadState = Body(ELDVictimKind::Contender, MaxHp, 0);
    DeadState.bPendingDeath = true;
    Driver->Bodies.Add(Dead, MoveTemp(DeadState));
    Driver->Bodies.Add(Camp, Body(ELDVictimKind::CampMember, MaxHp, 0));
    FLDBodyCombatState& A = Driver->Bodies.FindChecked(Plain);
    FLDBodyCombatState& D = Driver->Bodies.FindChecked(Dead);
    FLDBodyCombatState& C = Driver->Bodies.FindChecked(Camp);
    const int64 Hp0 = A.Resources.HpP2;
    FString Error;

    // 1. Nothing before the delay has passed.
    bGood &= TestTrue(FString::Printf(TEXT("Regeneration through %lld ms (%s)"), Delay - 1, *Error),
        Driver->RegenerateBodies(Recovery, Delay - 1, Error));
    bGood &= TestTrue(TEXT("No recovery one millisecond before the delay"), A.Resources.HpP2 == Hp0 && A.HpRegenMicroP2 == 0);

    // 2. It starts exactly at LastCombat + Delay and restores the share of the maximum.
    const int64 T1 = Delay + 1000;
    const int64 Run = T1 - Delay;
    bGood &= TestTrue(TEXT("Regeneration past the delay"), Driver->RegenerateBodies(Recovery, T1, Error));
    bGood &= TestTrue(TEXT("Recovery restores the HP share of the maximum from the delay on"),
        A.Resources.HpP2 == Hp0 + HpMicro * Run / MicroPerP2 && A.HpRegenMicroP2 == HpMicro * Run % MicroPerP2);

    // 3. Dead and camp bodies never receive it.
    bGood &= TestTrue(TEXT("A dead body does not recover"),
        D.Resources.HpP2 == Hp0 && D.RegenThroughMs == 0);
    bGood &= TestTrue(TEXT("A camp member has no contender recovery"), C.Resources.HpP2 == Hp0);

    // 4. A combat event stops it immediately; it resumes only a full delay later.
    A.LastCombatAtMs = T1;
    const int64 HpCombat = A.Resources.HpP2;
    const int64 HpRemainder = A.HpRegenMicroP2;
    Driver->Bodies.Add(Respawned, Body(ELDVictimKind::Contender, MaxHp, T1));
    // Adding a body may move the map's storage: read every body again.
    FLDBodyCombatState& R = Driver->Bodies.FindChecked(Respawned);
    FLDBodyCombatState& AA = Driver->Bodies.FindChecked(Plain);
    bGood &= TestTrue(TEXT("Regeneration through the combat delay"), Driver->RegenerateBodies(Recovery, T1 + Delay - 1, Error));
    bGood &= TestTrue(TEXT("Recovery stops at the combat event"), AA.Resources.HpP2 == HpCombat && AA.HpRegenMicroP2 == HpRemainder);
    bGood &= TestTrue(TEXT("A new life's clock starts at its respawn moment"), R.Resources.HpP2 == Hp0);
    const int64 T2 = T1 + Delay + 2000;
    bGood &= TestTrue(TEXT("Regeneration after the combat delay"), Driver->RegenerateBodies(Recovery, T2, Error));
    bGood &= TestTrue(TEXT("Recovery resumes a full delay after the combat event"),
        AA.Resources.HpP2 == HpCombat + (HpRemainder + HpMicro * 2000) / MicroPerP2);
    bGood &= TestTrue(TEXT("The respawned life recovers from its own delay"),
        R.Resources.HpP2 == Hp0 + HpMicro * 2000 / MicroPerP2);

    // 5. The share follows the current maximum.
    const int64 HpBefore = AA.Resources.HpP2, RemainderBefore = AA.HpRegenMicroP2;
    AA.Resources.MaxHpP2 = MaxHp + 10000;
    const int64 RaisedMicro = AA.Resources.MaxHpP2 * Recovery.MaxHPBpPerSec / 10;
    bGood &= TestTrue(TEXT("Regeneration under a raised maximum"), Driver->RegenerateBodies(Recovery, T2 + 1000, Error));
    bGood &= TestTrue(TEXT("Recovery uses the current maximum"),
        AA.Resources.HpP2 == HpBefore + (RemainderBefore + RaisedMicro * 1000) / MicroPerP2);

    // 6. A full pool stays full; an inexact share is refused explicitly.
    AA.Resources.HpP2 = AA.Resources.MaxHpP2;
    bGood &= TestTrue(TEXT("Regeneration of a full pool"), Driver->RegenerateBodies(Recovery, T2 + 3000, Error));
    bGood &= TestTrue(TEXT("A full pool discards recovery"), AA.Resources.HpP2 == AA.Resources.MaxHpP2 && AA.HpRegenMicroP2 == 0);
    LDTactical::FOutOfCombatRecovery Inexact = Recovery;
    Inexact.MaxHPBpPerSec = 155;
    LDTactical::FRegenPools Pools;
    Pools.MaxHpP2 = 62001;
    Pools.HpP2 = 1;
    bGood &= TestFalse(TEXT("A share without an exact per-millisecond step is refused"),
        LDTactical::SettleRegen(FLDAttributeProjection(), &Inexact, 0, 0, Delay + 1, Pools, Error));
    bGood &= TestTrue(TEXT("The refusal is explicit"), !Error.IsEmpty());
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatRegenRatesTest,"Lockdown.Rules.DemoCombat.RegenRates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatRegenRatesTest::RunTest(const FString& Parameters)
{
    FLDAttributeProjection Attributes;
    Attributes.Final.HPRegenPerSec={8,5};
    const LDTactical::FOutOfCombatRecovery Recovery{5000,150};
    const auto Before=LDTactical::RegenRates(Attributes,&Recovery,62000,1000,5999);
    TestTrue(TEXT("Before the boundary only always-on rates are displayed"),FMath::IsNearlyEqual(Before.HP,1.6));
    const auto Boundary=LDTactical::RegenRates(Attributes,&Recovery,62000,1000,6000);
    TestTrue(TEXT("Recovery appears exactly at its own delay"),FMath::IsNearlyEqual(Boundary.HP,10.9));
    // Compare the displayed instantaneous rates to the existing integrator's actual one-second gain, including remainders.
    for(const int64 At:{int64(5999),int64(6000),int64(7000)})
    {
        const auto Rates=LDTactical::RegenRates(Attributes,&Recovery,62000,1000,At);
        LDTactical::FRegenPools Pools;Pools.MaxHpP2=62000;
        FString Error;
        // At=5999 would cross a boundary; sample that case wholly before it.
        const int64 Start=At==5999?4999:At;
        if(!TestTrue(TEXT("The existing integrator accepts the same rate inputs"),LDTactical::SettleRegen(Attributes,&Recovery,1000,Start,Start+1000,Pools,Error))){return false;}
        TestTrue(TEXT("Displayed HP rate matches settled points plus fractional remainder"),
            FMath::IsNearlyEqual(Rates.HP,(double(Pools.HpP2)+double(Pools.HpMicroP2)/1000000.)/100.));
    }
    const auto ChangedMax=LDTactical::RegenRates(Attributes,&Recovery,124000,1000,7000);
    TestTrue(TEXT("The current maximum sets the effective rate"),FMath::IsNearlyEqual(ChangedMax.HP,20.2));
    const auto Combat=LDTactical::RegenRates(Attributes,&Recovery,124000,7000,7000);
    TestTrue(TEXT("A combat event removes conditional terms immediately"),FMath::IsNearlyEqual(Combat.HP,1.6));
    return true;
}

#endif
