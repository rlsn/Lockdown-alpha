#include "Combat/LDCombatSourceRules.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Combat/LDCombatControlRules.h"
#include "Combat/LDControlRules.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDAttributeProjection.h"
#include "Navigation/LDOrderRules.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

namespace LDCombatSourceRulesTestDetail
{
    const FName Bolt(TEXT("craft_q_directional"));
    constexpr int64 NowMs = 60000;

    bool Plan(const FLDCombatEntityRecord& Record, const FLDBuildProjectionInput& Input, const FLDDemoContentSnapshot& Content,
        TArray<FLDCombatBindingPlan>& Out, ELDCombatPrepareError& Code)
    {
        FString Error;
        return LDCombatSourceRules::PlanTrackBindings(Record, Input, NowMs, Content, Out, Code, Error);
    }

    FLDObservedUnitView Unit(const FGuid& Handle, const FVector& Feet, ELDObservedUnitKind Kind, const FGuid& Contender)
    {
        FLDObservedUnitView View;
        View.Handle = Handle;
        View.FeetCm = Feet;
        View.Kind = Kind;
        View.ContenderId = Contender;
        return View;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatSourceTracksTest, "Lockdown.Rules.DemoCombatSources.CooldownTracks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatSourceTracksTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatSourceRulesTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    TArray<FLDCombatBindingPlan> Out;
    ELDCombatPrepareError Code = ELDCombatPrepareError::None;

    FLDCombatEntityRecord Empty;
    FLDCombatTrack Learned;
    Learned.IssuedCooldownId = FGuid::NewGuid();
    Learned.Kind = ELDCombatSourceKind::Learned;
    Learned.DefinitionId = Bolt;
    Learned.ReadyAtMs = NowMs + 4000;
    FLDCombatEntityRecord Relearn;
    Relearn.Tracks.Add(Learned);
    FLDBuildProjectionInput Active;
    FLDLearnedActiveValue Skill;
    Skill.AbilityId = Bolt;
    Skill.Entry = ELDCombatEntry::W;
    Active.Actives.Add(Skill);
    TestTrue(TEXT("A learned definition returns to its single track and end time in any slot"),
        Plan(Relearn, Active, *Content, Out, Code) && Out.Num() == 1 && Out[0].Entry == ELDCombatEntry::W
        && Out[0].IssuedCooldownId == Learned.IssuedCooldownId && Out[0].ReadyAtMs == NowMs + 4000);

    TestTrue(TEXT("A first learn issues a ready new track"),
        Plan(Empty, Active, *Content, Out, Code) && Out.Num() == 1 && Out[0].bNewTrack && Out[0].ReadyAtMs == 0
        && Out[0].Entry == ELDCombatEntry::W && Out[0].Source.Kind == ELDCombatSourceKind::Learned && Out[0].IssuedCooldownId.IsValid());

    FLDBuildProjectionInput Duplicate = Active;
    Skill.Entry = ELDCombatEntry::Q;
    Duplicate.Actives.Add(Skill);
    TestTrue(TEXT("One definition learned in two entries is refused"),
        !Plan(Relearn, Duplicate, *Content, Out, Code) && Code == ELDCombatPrepareError::InvalidInput);
    return true;
}

// Skill crafting: the crafted rows of one slot share their cooldown family's track, so changing the slot's delivery keeps
// the track and its ReadyAtMs; another slot holding the same delivery has a track of its own.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatSourceCraftedTracksTest, "Lockdown.Rules.DemoCombatSources.CraftedSlotTracks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatSourceCraftedTracksTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatSourceRulesTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FName QTargeted(TEXT("craft_q_targeted")), QGround(TEXT("craft_q_ground")), WGround(TEXT("craft_w_ground"));
    TArray<FLDCombatBindingPlan> Out;
    ELDCombatPrepareError Code = ELDCombatPrepareError::None;

    FLDCombatTrack Q;
    Q.IssuedCooldownId = FGuid::NewGuid();
    Q.Kind = ELDCombatSourceKind::Learned;
    Q.DefinitionId = QTargeted;
    Q.ReadyAtMs = NowMs + 5000;
    FLDCombatEntityRecord Record;
    Record.Tracks.Add(Q);
    const auto Input = [](std::initializer_list<TPair<FName, ELDCombatEntry>> Rows)
    {
        FLDBuildProjectionInput Value;
        for (const TPair<FName, ELDCombatEntry>& Row : Rows)
        {
            FLDLearnedActiveValue Skill;
            Skill.AbilityId = Row.Key;
            Skill.Entry = Row.Value;
            Value.Actives.Add(Skill);
        }
        return Value;
    };
    TestTrue(TEXT("Q changing its delivery rebinds Q's track and keeps its ReadyAtMs"),
        Plan(Record, Input({{QGround, ELDCombatEntry::Q}}), *Content, Out, Code) && Out.Num() == 1 && Out[0].bRebind
        && !Out[0].bNewTrack && Out[0].IssuedCooldownId == Q.IssuedCooldownId && Out[0].ReadyAtMs == NowMs + 5000
        && Out[0].Source.DefinitionId == QGround);
    TestTrue(TEXT("The row already on its track binds it without a rebind"),
        Plan(Record, Input({{QTargeted, ELDCombatEntry::Q}}), *Content, Out, Code) && Out.Num() == 1 && !Out[0].bRebind
        && Out[0].IssuedCooldownId == Q.IssuedCooldownId);
    TestTrue(TEXT("The same delivery in W is another slot's skill with a ready track of its own"),
        Plan(Record, Input({{QGround, ELDCombatEntry::Q}, {WGround, ELDCombatEntry::W}}), *Content, Out, Code) && Out.Num() == 2
        && Out[0].IssuedCooldownId == Q.IssuedCooldownId && Out[0].bRebind
        && Out[1].bNewTrack && !Out[1].bRebind && Out[1].ReadyAtMs == 0 && Out[1].IssuedCooldownId != Q.IssuedCooldownId);
    return true;
}

// A skill's terms are read at cast start and at release: a build change that swaps the entry's active or changes the cards on
// the winding skill touches it; changes elsewhere do not.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatSourceWindupGuardTest, "Lockdown.Rules.DemoCombatSources.WindupBuildGuard",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatSourceWindupGuardTest::RunTest(const FString& Parameters)
{
    const FName QGround(TEXT("craft_q_ground")), QTargeted(TEXT("craft_q_targeted")), WGround(TEXT("craft_w_ground"));
    FLDBuildProjectionInput Before;
    for (const TPair<FName, ELDCombatEntry>& Row : {TPair<FName, ELDCombatEntry>(QGround, ELDCombatEntry::Q),
        TPair<FName, ELDCombatEntry>(WGround, ELDCombatEntry::W)})
    {
        FLDLearnedActiveValue Skill;
        Skill.AbilityId = Row.Key;
        Skill.Entry = Row.Value;
        Before.Actives.Add(Skill);
    }
    const auto Card = [](uint16 Serial, ELDCardTargetKind Kind, FName Active)
    {
        FLDInstalledCardValue Value;
        Value.CardId = FName(TEXT("build_heavy"));
        Value.Serial = Serial;
        Value.TargetKind = Kind;
        Value.Active = Active;
        return Value;
    };
    Before.Cards.Add(Card(1, ELDCardTargetKind::Skill, QGround));
    const auto Touches = [&Before, &QGround](const FLDBuildProjectionInput& After)
    { return LDCombatSourceRules::TouchesSkill(Before, After, ELDCombatEntry::Q, QGround); };

    FLDBuildProjectionInput Same = Before;
    Same.Level = 4;
    TestFalse(TEXT("A change that leaves Q's active and its cards alone does not touch Q"), Touches(Same));
    FLDBuildProjectionInput OnW = Before;
    OnW.Cards.Add(Card(2, ELDCardTargetKind::Skill, WGround));
    OnW.Cards.Add(Card(3, ELDCardTargetKind::Body, NAME_None));
    TestFalse(TEXT("Cards installed on W or the body do not touch Q"), Touches(OnW));
    FLDBuildProjectionInput Installed = Before;
    Installed.Cards.Add(Card(4, ELDCardTargetKind::Skill, QGround));
    TestTrue(TEXT("Installing a card on the winding skill touches it"), Touches(Installed));
    FLDBuildProjectionInput Uninstalled = Before;
    Uninstalled.Cards.Reset();
    TestTrue(TEXT("Uninstalling a card from the winding skill touches it"), Touches(Uninstalled));
    FLDBuildProjectionInput Swapped = Before;
    Swapped.Actives[0].AbilityId = QTargeted;
    Swapped.Cards[0].Active = QTargeted;
    TestTrue(TEXT("Changing the winding slot's delivery touches it"), Touches(Swapped));
    FLDBuildProjectionInput Forgotten = Before;
    Forgotten.Actives.RemoveAt(0);
    Forgotten.Cards.Reset();
    TestTrue(TEXT("Forgetting the winding skill touches it"), Touches(Forgotten));
    return true;
}

// D19: the innate dash terms come from the approved character; the shared gate refuses a cooling, unaffordable or rooted
// dash; build changes never plan or rebind the innate track.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatInnateDashTest, "Lockdown.Rules.DemoCombatSources.InnateDash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatInnateDashTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatSourceRulesTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoDashDefinition& Dash = Content->Get().Character.Dash;
    if (!TestTrue(TEXT("The approved character projects one executable dash"),
        Dash.Target.Mode == ELDDemoTargetMode::DirectionDash && Dash.WindupMs == 0 && Dash.Values.Effects.Num() == 1
        && Dash.Values.Effects[0].GetOp() == ELDDemoEffectOp::Dash && Dash.Values.CooldownMs > Dash.Values.Effects[0].DurationMs))
    { return false; }
    const FLDDemoEffectDefinition& Move = Dash.Values.Effects[0];
    FString Error;
    FLDInnateDashTerms Base;
    TestTrue(TEXT("The terms are the approved character dash"),
        LDCombatSourceRules::InnateDashTerms(*Content, Base, Error)
        && Base.CooldownMs == Dash.Values.CooldownMs && Base.DurationMs == Move.DurationMs && Dash.Values.MomentumCostP2 == 0
        && Base.DistanceCm.Numerator * Move.DistanceCm.Denominator == Move.DistanceCm.Numerator * Base.DistanceCm.Denominator);
    AddInfo(Error);
    const int64 ArcaneCut = Content->Get().Parameters.RuneArcaneCutBp;
    const int64 Keep = 10000 - ArcaneCut;
    FLDCombatActiveTerms DashTerms;
    DashTerms.CooldownScaleBp = 12500;
    LDCombatSourceRules::ApplyArcaneDiscount(ELDCombatSourceKind::Innate, ArcaneCut, DashTerms);
    FLDInnateDashTerms Reduced = Base;
    LDCombatSourceRules::ScaleInnateDash(Reduced, DashTerms);
    TestEqual(TEXT("Arcane combines with the dash card's cooldown scale"), Reduced.CooldownMs,
        Base.CooldownMs * (12500 * Keep / 10000) / 10000);
    TestEqual(TEXT("Arcane leaves dash duration intact"), Reduced.DurationMs, Base.DurationMs);
    const FLDDemoAbilityDefinition* BoltSkill = nullptr;
    FLDDemoAbilityValues Lunge;
    Lunge.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::Dash);
    if (TestTrue(TEXT("The directional delivery is approved"), Content->FindAbility(Bolt.ToString(), BoltSkill, Error) && BoltSkill))
    {
        TestTrue(TEXT("A dash displaces its caster; a bolt does not"),
            LDCombatSourceRules::DisplacesCaster(Lunge) && !LDCombatSourceRules::DisplacesCaster(BoltSkill->Values));
    }

    const FLDDemoPolicies& Policies = Content->Get().Policies;
    TArray<FLDCombatRoot> Roots;
    FLDActiveGateInput Gate;
    Gate.NowMs = NowMs;
    Gate.ReadyAtMs = NowMs;
    Gate.MomentumCostP2 = 0;
    Gate.MomentumP2 = 0;
    Gate.bDash = true;
    Gate.Roots = &Roots;
    TestTrue(TEXT("A dash whose track ends now is usable"), LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::None);
    Gate.ReadyAtMs = NowMs + 1;
    TestTrue(TEXT("A cooling dash is refused"), LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::Cooldown);
    Gate.ReadyAtMs = NowMs;
    Roots.Add({FGuid::NewGuid(), FGuid::NewGuid(), NowMs + 500});
    TestTrue(TEXT("A rooted body cannot dash (POLICY.RootBlocks Dash)"),
        LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::ControlBlocked);
    Gate.bDash = false;
    TestTrue(TEXT("Root does not block a non-moving active"), LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::None);
    Gate.bDash = true;
    Gate.NowMs = NowMs + 500;
    Gate.ReadyAtMs = NowMs + 500;
    TestTrue(TEXT("The Root ends exactly at its deadline and the dash is free again"),
        LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::None);
    Gate.MomentumCostP2 = 100;
    Gate.MomentumP2 = 99;
    TestTrue(TEXT("An unaffordable cost is refused before the Root check"),
        LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::MomentumShort);
    Gate.MomentumCostP2 = Gate.MomentumP2 = 0;
    Gate.bCheckBusy = Gate.bAbilityInProgress = true;
    TestTrue(TEXT("Admission refuses a dash during another ability windup"),
        LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::Busy);
    Gate.bCheckBusy = Gate.bAbilityInProgress = false;
    Gate.bControlBlocked = true;
    TestTrue(TEXT("A stunned or taunted body cannot dash"), LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::ControlBlocked);
    Gate.bDash = false;
    TestTrue(TEXT("A blocked entry refuses any other active too"),
        LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::ControlBlocked);
    Gate.bControlBlocked = false;
    Gate.bDisplacementBlocked = true;
    TestTrue(TEXT("A displacement block (Root/Stun/taunt) leaves a non-moving active usable"),
        LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::None);
    Gate.bDash = true;
    TestTrue(TEXT("A displacement block refuses the dash"), LDCombatSourceRules::ActiveGate(Gate, Policies) == ELDCombatReject::ControlBlocked);
    Gate.bDisplacementBlocked = false;
    // The matrix entries the gate reads: a taunt blocks Cast/Displacement, never Move (forced chase) or Basic
    // (checked against the taunter); a disarm alone leaves the dash usable.
    TOptional<FLDCombatTaunt> Taunt;
    Taunt.Emplace();
    Taunt->ExpiresAtMs = NowMs + 1000;
    TestTrue(TEXT("A taunt blocks the D dash (Cast and Displacement)"),
        LDControl::TauntBlocks(Taunt, NowMs, ELDCombatControlAction::Cast) && LDControl::TauntBlocks(Taunt, NowMs, ELDCombatControlAction::Displacement));
    TestFalse(TEXT("A taunt leaves movement and basic attacks to the forced chase"),
        LDControl::TauntBlocks(Taunt, NowMs, ELDCombatControlAction::Move) || LDControl::TauntBlocks(Taunt, NowMs, ELDCombatControlAction::Basic));
    TestFalse(TEXT("An ended taunt blocks nothing"), LDControl::TauntBlocks(Taunt, NowMs + 1000, ELDCombatControlAction::Cast));
    TArray<FLDCombatRoot> NoControl, Disarms;
    Disarms.Add({FGuid::NewGuid(), FGuid::NewGuid(), NowMs + 500});
    TestFalse(TEXT("A disarm leaves the dash usable"),
        LDCombatControl::Blocks(NoControl, Disarms, NoControl, NowMs, Policies, ELDCombatControlAction::Cast)
        || LDCombatControl::Blocks(NoControl, Disarms, NoControl, NowMs, Policies, ELDCombatControlAction::Displacement));
    TestTrue(TEXT("A stun blocks the dash"),
        LDCombatControl::Blocks(NoControl, NoControl, Disarms, NowMs, Policies, ELDCombatControlAction::Displacement));

    // A build change plans only learned tracks; the innate track keeps the absolute end fixed at its release.
    FLDCombatEntityRecord Record;
    FLDCombatTrack Innate;
    Innate.IssuedCooldownId = FGuid::NewGuid();
    Innate.Kind = ELDCombatSourceKind::Innate;
    Innate.DefinitionId = LDCombatSourceRules::InnateDashId();
    Innate.ReadyAtMs = NowMs + Base.CooldownMs;
    Record.Tracks.Add(Innate);
    FLDBuildProjectionInput Change;
    TArray<FLDCombatBindingPlan> Out;
    ELDCombatPrepareError Code = ELDCombatPrepareError::None;
    TestTrue(TEXT("A build change without actives plans no binding and never touches the innate track"),
        Plan(Record, Change, *Content, Out, Code) && Out.IsEmpty() && Record.Tracks[0].ReadyAtMs == NowMs + Base.CooldownMs);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOrderAttackMoveCandidateTest, "Lockdown.Rules.DemoOrders.AttackMoveCandidate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDOrderAttackMoveCandidateTest::RunTest(const FString& Parameters)
{
    using LDCombatSourceRulesTestDetail::Unit;
    const FGuid Self = FGuid::NewGuid(), Other = FGuid::NewGuid();
    const FGuid Low(1, 0, 0, 0), High(2, 0, 0, 0);
    TArray<FLDObservedUnitView> Units;
    Units.Add(Unit(FGuid(9, 0, 0, 0), FVector(0, 0, 0), ELDObservedUnitKind::Contender, Self));
    Units.Add(Unit(High, FVector(100, 0, 0), ELDObservedUnitKind::Contender, Other));
    Units.Add(Unit(Low, FVector(0, 100, 0), ELDObservedUnitKind::CampMember, FGuid()));
    Units.Add(Unit(FGuid(3, 0, 0, 0), FVector(500, 0, 0), ELDObservedUnitKind::Contender, FGuid::NewGuid()));
    TestEqual(TEXT("Equal planar distance takes the smaller observer handle, never the attacker"),
        LDOrderRules::NearestCandidate(Units, FVector(0, 0, 50), 440., Self), 2);
    Units.Add(Unit(FGuid(4, 0, 0, 0), FVector(60, 0, 0), ELDObservedUnitKind::Contender, Other));
    TestEqual(TEXT("The nearest visible unit wins"), LDOrderRules::NearestCandidate(Units, FVector::ZeroVector, 440., Self), 4);
    TestEqual(TEXT("Units beyond the acquisition radius are not candidates"),
        LDOrderRules::NearestCandidate(Units, FVector(1000, 0, 0), 440., Self), INDEX_NONE);
    TestEqual(TEXT("A nonpositive radius has no candidate"), LDOrderRules::NearestCandidate(Units, FVector::ZeroVector, 0., Self), INDEX_NONE);
    TestEqual(TEXT("No visible unit, no candidate"),
        LDOrderRules::NearestCandidate(TArray<FLDObservedUnitView>(), FVector::ZeroVector, 440., Self), INDEX_NONE);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOrderBookIsolationTest, "Lockdown.Rules.DemoOrders.BookIsolation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// The controller and its book outlive a match while the authority clock restarts at 0, so a throttle armed late
// in one match must never hold the next match's orders in Queued.
bool FLDOrderBookIsolationTest::RunTest(const FString& Parameters)
{
    const FLDMoveIdentity Old{1, 2, 40, 7};
    FLDOrderBook Played;
    Played.Bind(Old);
    Played.Received = Old;
    Played.ArmActivation(410.0, 0.1);
    TestTrue(TEXT("Within one binding the throttle holds the next activation for its interval only"),
        !Played.ActivationDue(410.05) && Played.ActivationDue(410.1));

    FLDOrderBook Reset = Played;
    Reset.Reset();
    TestTrue(TEXT("A match reset drops the throttle: the next match may activate at clock 0"), Reset.ActivationDue(0.0));
    TestTrue(TEXT("A match reset drops the binding and the request watermark"),
        !Reset.IsBoundTo(Old.Match, Old.Life) && Reset.Received == FLDMoveIdentity());

    const FLDMoveIdentity Next{2, 1, 41, 7};
    FLDOrderBook Rebound = Played;
    TestFalse(TEXT("A new match's identity is not the old book's"), Rebound.IsBoundTo(Next.Match, Next.Life));
    Rebound.Bind(Next);
    const FLDMoveIdentity Fresh{2, 1, 0, 0};
    TestTrue(TEXT("Binding a new match starts the throttle and the watermark over"),
        Rebound.IsBoundTo(Next.Match, Next.Life) && Rebound.ActivationDue(0.0) && Rebound.Received == Fresh);

    FLDOrderBook Respawned = Played;
    Respawned.Bind({1, 3, 41, 8});
    TestTrue(TEXT("A new life of the same match starts its own book"),
        Respawned.IsBoundTo(1, 3) && Respawned.Received.Order == 0 && Respawned.ActivationDue(410.05));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatCommittedBasicReleaseTest, "Lockdown.Rules.DemoCombatSources.CommittedBasicRelease",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// 2026-11-07 user decisions: once a basic windup legally started, its release lands on the committed target life however
// far it ran, as long as that life is still observed and in clear sight; the target life ending, losing it from sight or
// the attacker's own control ends the swing.
bool FLDCombatCommittedBasicReleaseTest::RunTest(const FString& Parameters)
{
    FLDCombatBodyRef Target;
    Target.Victim.Kind = ELDVictimKind::Contender;
    Target.Victim.EntityId = FGuid::NewGuid();
    Target.Victim.Life = 3;
    Target.BodyIdentity = FGuid::NewGuid();
    FLDBasicReleaseInput Gate;
    Gate.Committed = Target;
    Gate.Current = Target;
    Gate.bTargetPresent = true;
    Gate.bObserved = true;
    Gate.bClearSight = true;
    // The gate has no distance input: a target that ran out of attack range during the windup is the same standing life,
    // and the swing lands on it while it is still seen.
    TestTrue(TEXT("A started windup hits a seen target that ran out of range"),
        LDCombatSourceRules::BasicReleaseGate(Gate) == ELDCombatReject::None);
    FLDBasicReleaseInput Unseen = Gate;
    Unseen.bObserved = false;
    TestTrue(TEXT("A target lost from sight during the windup ends the swing"),
        LDCombatSourceRules::BasicReleaseGate(Unseen) == ELDCombatReject::TargetUnavailable);
    FLDBasicReleaseInput Walled = Gate;
    Walled.bClearSight = false;
    TestTrue(TEXT("A target behind a wall at the release ends the swing"),
        LDCombatSourceRules::BasicReleaseGate(Walled) == ELDCombatReject::Blocked);
    // CB-05: losing sight of a standing target is a miss the attacker is told; a gone target or own control is not.
    TestTrue(TEXT("A swing that lost sight of or was walled from a standing target missed"),
        LDCombatSourceRules::BasicReleaseMissed(Unseen) && LDCombatSourceRules::BasicReleaseMissed(Walled)
        && !LDCombatSourceRules::BasicReleaseMissed(Gate));
    {
        FLDBasicReleaseInput DeadUnseen = Unseen;
        DeadUnseen.bCurrentPendingDeath = true;
        FLDBasicReleaseInput BlockedUnseen = Unseen;
        BlockedUnseen.bAttackBlocked = true;
        TestTrue(TEXT("A target that died or an attacker under control is no miss"),
            !LDCombatSourceRules::BasicReleaseMissed(DeadUnseen) && !LDCombatSourceRules::BasicReleaseMissed(BlockedUnseen));
    }
    FLDBasicReleaseInput Camp = Gate;
    Camp.Committed.Victim.Kind = Camp.Current.Victim.Kind = ELDVictimKind::CampMember;
    TestTrue(TEXT("A camp member target lands the same way"), LDCombatSourceRules::BasicReleaseGate(Camp) == ELDCombatReject::None);

    FLDBasicReleaseInput Dead = Gate;
    Dead.bCurrentPendingDeath = true;
    TestTrue(TEXT("A target that died during the windup cancels the swing"),
        LDCombatSourceRules::BasicReleaseGate(Dead) == ELDCombatReject::TargetUnavailable);
    FLDBasicReleaseInput Gone = Gate;
    Gone.Current = FLDCombatBodyRef();
    TestTrue(TEXT("A retired target body (dead and removed) cancels the swing"),
        LDCombatSourceRules::BasicReleaseGate(Gone) == ELDCombatReject::TargetUnavailable);
    FLDBasicReleaseInput Respawned = Gate;
    Respawned.Current.Victim.Life = 4;
    Respawned.Current.BodyIdentity = FGuid::NewGuid();
    TestTrue(TEXT("A new life of the target cancels the swing"),
        LDCombatSourceRules::BasicReleaseGate(Respawned) == ELDCombatReject::TargetUnavailable);
    FLDBasicReleaseInput Rebodied = Gate;
    Rebodied.Current.BodyIdentity = FGuid::NewGuid();
    TestTrue(TEXT("Another body identity of the same life number cancels the swing"),
        LDCombatSourceRules::BasicReleaseGate(Rebodied) == ELDCombatReject::TargetUnavailable);
    FLDBasicReleaseInput Left = Gate;
    Left.bTargetPresent = false;
    TestTrue(TEXT("A target that left the match cancels the swing"),
        LDCombatSourceRules::BasicReleaseGate(Left) == ELDCombatReject::TargetUnavailable);
    FLDBasicReleaseInput Self = Gate;
    Self.bSelf = true;
    TestTrue(TEXT("The attacker itself is never a release target"),
        LDCombatSourceRules::BasicReleaseGate(Self) == ELDCombatReject::TargetUnavailable);
    FLDBasicReleaseInput Unbound = Gate;
    Unbound.Committed = Unbound.Current = FLDCombatBodyRef();
    TestTrue(TEXT("A swing without a committed life lands on nobody"),
        LDCombatSourceRules::BasicReleaseGate(Unbound) == ELDCombatReject::TargetUnavailable);

    FLDBasicReleaseInput Disarmed = Gate;
    Disarmed.bAttackBlocked = true;
    TestTrue(TEXT("The attacker's own Disarm/Stun/knockback during the windup still ends it"),
        LDCombatSourceRules::BasicReleaseGate(Disarmed) == ELDCombatReject::ControlBlocked);
    Disarmed.bCurrentPendingDeath = true;
    TestTrue(TEXT("The attacker's control is judged before the target"),
        LDCombatSourceRules::BasicReleaseGate(Disarmed) == ELDCombatReject::ControlBlocked);
    FLDBasicReleaseInput Taunted = Gate;
    Taunted.bTauntAllows = false;
    TestTrue(TEXT("A taunt toward another body during the windup still ends it"),
        LDCombatSourceRules::BasicReleaseGate(Taunted) == ELDCombatReject::ControlBlocked);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDOrderChasePressTest, "Lockdown.Rules.DemoOrders.ChasePress",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A basic-attack chase at a similar speed must not idle: approach, windup in range, certain hit, keep chasing.
bool FLDOrderChasePressTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("A basic still winding up holds the chase"),
        LDOrderRules::ActionHoldsChase(true, ELDCombatEntry::Basic, 1250, 1249));
    TestFalse(TEXT("A basic due now releases in this phase and frees the chase at once"),
        LDOrderRules::ActionHoldsChase(true, ELDCombatEntry::Basic, 1250, 1250));
    TestTrue(TEXT("An ability windup due now still holds the body"),
        LDOrderRules::ActionHoldsChase(true, ELDCombatEntry::Q, 1250, 1250));
    TestFalse(TEXT("No action holds nothing"), LDOrderRules::ActionHoldsChase(false, ELDCombatEntry::None, 0, 1250));

    LDOrderRules::FChasePressInput Press;
    Press.bInRange = true;
    Press.bAttackAllowed = true;
    Press.AttackerFootCm = FVector(0, 0, 0);
    Press.PreviousTargetFootCm = FVector(200, 0, 0);
    Press.TargetFootCm = FVector(210, 0, 0);
    TestTrue(TEXT("Waiting for the beat in range, a target walking away is followed"), LDOrderRules::ChasePress(Press));
    LDOrderRules::FChasePressInput Still = Press;
    Still.PreviousTargetFootCm = Still.TargetFootCm;
    Still.bWasPressing = true;
    TestTrue(TEXT("A still sample keeps pressing"), LDOrderRules::ChasePress(Still));
    Still.bWasPressing = false;
    TestFalse(TEXT("A still sample keeps holding"), LDOrderRules::ChasePress(Still));
    LDOrderRules::FChasePressInput Closer = Press;
    Closer.bWasPressing = true;
    Closer.TargetFootCm = FVector(190, 0, 0);
    TestFalse(TEXT("A target walking closer is waited for"), LDOrderRules::ChasePress(Closer));
    LDOrderRules::FChasePressInput Sideways = Press;
    Sideways.TargetFootCm = FVector(200, 10, 0);
    TestFalse(TEXT("A sideways step does not start a press"), LDOrderRules::ChasePress(Sideways));
    LDOrderRules::FChasePressInput Jump = Press;
    Jump.bWasPressing = true;
    Jump.PreviousTargetFootCm = FVector(-500, 0, 0);
    TestFalse(TEXT("A sample jump (another target, a displacement) is no walk"), LDOrderRules::ChasePress(Jump));
    LDOrderRules::FChasePressInput Acting = Press;
    Acting.bWasPressing = Acting.bActing = true;
    TestFalse(TEXT("An action in progress never presses"), LDOrderRules::ChasePress(Acting));
    LDOrderRules::FChasePressInput Ready = Press;
    Ready.bWasPressing = Ready.bBeatReady = true;
    TestFalse(TEXT("A ready beat never presses (the windup starts instead)"), LDOrderRules::ChasePress(Ready));
    LDOrderRules::FChasePressInput CloseIn = Press;
    CloseIn.bWasPressing = CloseIn.bCloseIn = true;
    TestFalse(TEXT("Closing in after a refused start never presses"), LDOrderRules::ChasePress(CloseIn));
    LDOrderRules::FChasePressInput Out = Press;
    Out.bWasPressing = true;
    Out.bInRange = false;
    TestFalse(TEXT("Out of range is the ordinary chase, not a press"), LDOrderRules::ChasePress(Out));
    LDOrderRules::FChasePressInput Disarmed = Press;
    Disarmed.bWasPressing = true;
    Disarmed.bAttackAllowed = false;
    TestFalse(TEXT("A body that cannot attack holds in range"), LDOrderRules::ChasePress(Disarmed));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatDirectSequenceWindowTest, "Lockdown.Rules.DemoCombatSources.DirectSequenceWindow",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatDirectSequenceWindowTest::RunTest(const FString& Parameters)
{
    using LDCombatSourceRules::DirectSequenceVerdict;
    // Queued Q/W at 5 and 6, then a non-Shift D at 7 refused for cooldown before Combat judged it: the refusal is
    // recorded above the high-water mark (4), which does not move.
    TestTrue(TEXT("A replay of the refused request answers the recorded refusal, never runs after the cooldown"),
        DirectSequenceVerdict(true, true, 7, 4, false) == ELDDirectSequenceVerdict::Replay);
    TestTrue(TEXT("The refused sequence with changed terms conflicts"),
        DirectSequenceVerdict(true, false, 7, 4, false) == ELDDirectSequenceVerdict::Conflict);
    TestTrue(TEXT("The queued steps below it stay fresh"), DirectSequenceVerdict(false, false, 5, 4, true) == ELDDirectSequenceVerdict::Fresh);
    // A D at 8 pressed during the own windup went to Combat (the high-water mark is now 8) and was refused as Busy.
    TestTrue(TEXT("A queued step older than a newer judged request still runs once from the queue"),
        DirectSequenceVerdict(false, false, 6, 8, true) == ELDDirectSequenceVerdict::Fresh);
    TestTrue(TEXT("The same old sequence sent as a plain Direct request has expired"),
        DirectSequenceVerdict(false, false, 6, 8, false) == ELDDirectSequenceVerdict::Expired);
    TestTrue(TEXT("A queued step already judged replays instead of running twice"),
        DirectSequenceVerdict(true, true, 6, 8, true) == ELDDirectSequenceVerdict::Replay);
    TestTrue(TEXT("A new sequence above the mark is fresh"), DirectSequenceVerdict(false, false, 9, 8, false) == ELDDirectSequenceVerdict::Fresh);
    return true;
}

// Skill charges: a skill that keeps N live placed objects (N4 bags, N2 fans; Y12 one more each) holds N charges on one
// cooldown timeline, so its objects can be placed back to back; every other skill keeps a single charge.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatSkillChargesTest, "Lockdown.Rules.DemoCombatSources.SkillCharges",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDCombatSkillChargesTest::RunTest(const FString& Parameters)
{
    using namespace LDCombatSourceRulesTestDetail;
    using namespace LDCombatSourceRules;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    FString Error;
    const FLDDemoAbilityDefinition* BoltSkill = nullptr;
    if (!TestTrue(TEXT("The bolt is approved"), Content->FindAbility(Bolt.ToString(), BoltSkill, Error) && BoltSkill)) { return false; }
    // A skill carrying one bag (a build card's bag on a ground delivery).
    FLDDemoAbilityValues OneBag;
    FLDDemoEffectDefinition& Placed = OneBag.Effects.AddDefaulted_GetRef();
    Placed.Opcode = uint16(ELDDemoEffectOp::Bag);
    Placed.Count = 1;
    TestEqual(TEXT("One bag: one charge"), SkillCharges(OneBag, 0), 1);
    TestEqual(TEXT("Y12 adds a charge to the bag"), SkillCharges(OneBag, 1), 2);
    FLDDemoAbilityValues TwoBags = OneBag;
    FLDDemoEffectDefinition* Bag = TwoBags.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp() == ELDDemoEffectOp::Bag; });
    if (!TestNotNull(TEXT("The bag skill places a bag"), Bag)) { return false; }
    Bag->Count = 2;
    TestEqual(TEXT("Two bags: two charges"), SkillCharges(TwoBags, 0), 2);
    TestEqual(TEXT("Two bags with a Y12 copy: three charges"), SkillCharges(TwoBags, 1), 3);
    TestEqual(TEXT("A bolt holds one charge whatever Y12 says"), SkillCharges(BoltSkill->Values, 3), 1);
    // A crafted skill keeps one charge whatever its build cards (a bag's count) and passives add: an install during the
    // cooldown never opens an extra release.
    TestEqual(TEXT("A crafted skill with two bags and a Y12 copy holds one charge"), SkillCharges(TwoBags, 1, true), 1);

    // The timeline: full at ReadyAt, one charge recovering per ChargeMs.
    constexpr int64 Cd = 7700;
    TestEqual(TEXT("A ready track has every charge"), ChargesReady(NowMs, NowMs, 2, Cd), 2);
    TestEqual(TEXT("One charge recovering leaves one"), ChargesReady(NowMs + 5000, NowMs, 2, Cd), 1);
    TestEqual(TEXT("Exactly one recovery left leaves one"), ChargesReady(NowMs + Cd, NowMs, 2, Cd), 1);
    TestEqual(TEXT("Both recovering leaves none"), ChargesReady(NowMs + Cd + 1, NowMs, 2, Cd), 0);
    TestEqual(TEXT("A single-charge track cooling has none"), ChargesReady(NowMs + 1, NowMs, 1, Cd), 0);
    TestEqual(TEXT("A charged track never issued (no duration) cooling has none"), ChargesReady(NowMs + 1, NowMs, 2, 0), 0);

    int64 Ready = 0;
    TestTrue(TEXT("The first bag spends a charge from now"), SpendCharge(NowMs - 1, NowMs, Cd, Ready) && Ready == NowMs + Cd);
    TestEqual(TEXT("and one charge is left"), ChargesReady(Ready, NowMs, 2, Cd), 1);
    int64 Second = 0;
    TestTrue(TEXT("The second bag right after queues its recovery after the first"),
        SpendCharge(Ready, NowMs + 200, Cd, Second) && Second == NowMs + 2 * Cd);
    TestEqual(TEXT("and none is left"), ChargesReady(Second, NowMs + 200, 2, Cd), 0);
    TestEqual(TEXT("The first charge is back one cooldown after the first bag"), ChargesReady(Second, NowMs + Cd, 2, Cd), 1);
    TestFalse(TEXT("An overflowing end is refused"), SpendCharge(MAX_int64 - 10, NowMs, Cd, Ready));

    // The shared gate reads the charges.
    FLDActiveGateInput Gate;
    Gate.NowMs = NowMs;
    Gate.ReadyAtMs = NowMs + Cd;
    Gate.Charges = 2;
    Gate.ChargeMs = Cd;
    TestTrue(TEXT("With a charge left the bag casts while its track cools"),
        ActiveGate(Gate, Content->Get().Policies) == ELDCombatReject::None);
    Gate.ReadyAtMs = NowMs + 2 * Cd;
    TestTrue(TEXT("With none left it is cooling"), ActiveGate(Gate, Content->Get().Policies) == ELDCombatReject::Cooldown);
    Gate.Charges = 1;
    Gate.ReadyAtMs = NowMs + 1;
    TestTrue(TEXT("A single-charge skill cools as before"), ActiveGate(Gate, Content->Get().Policies) == ELDCombatReject::Cooldown);
    return true;
}

#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatCraftDashHeadingTest, "Lockdown.Rules.Combat.CraftDashHeading",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatCraftDashHeadingTest::RunTest(const FString& Parameters)
{
    using LDCombatSourceRules::CraftDashHeading;
    const FVector Foot(100, 100, 50), Facing(0, 1, 0);
    TestTrue(TEXT("A direction delivery dashes along its aim"),
        CraftDashHeading(FVector(1, 0, 0), ELDDemoTargetMode::DirectionProjectile, Foot, FVector::ZeroVector, FVector::ZeroVector, Facing)
            .Equals(FVector(1, 0, 0)));
    TestTrue(TEXT("A ground delivery carries no aim and dashes toward its ground point, on the plane"),
        CraftDashHeading(FVector::ZeroVector, ELDDemoTargetMode::GroundPoint, Foot, FVector(100, 400, 300), FVector::ZeroVector, Facing)
            .Equals(FVector(0, 1, 0)));
    TestTrue(TEXT("A locked delivery dashes toward its target"),
        CraftDashHeading(FVector::ZeroVector, ELDDemoTargetMode::Unit, Foot, FVector::ZeroVector, FVector(-200, 100, 50), Facing)
            .Equals(FVector(-1, 0, 0)));
    TestTrue(TEXT("A self delivery, or a ground point under the feet, dashes along the facing"),
        CraftDashHeading(FVector::ZeroVector, ELDDemoTargetMode::Self, Foot, FVector::ZeroVector, FVector::ZeroVector, Facing).Equals(Facing)
        && CraftDashHeading(FVector::ZeroVector, ELDDemoTargetMode::GroundPoint, Foot, Foot, FVector::ZeroVector, Facing).Equals(Facing));
    // A self release that moves its caster keeps the pointer heading it was pressed with, so its dash leaves the facing a walk
    // left behind; any other self release, or a missing or malformed heading, keeps none.
    FLDDemoAbilityValues Moving, Still;
    Moving.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::Dash);
    Still.Effects.AddDefaulted_GetRef().Opcode = uint16(ELDDemoEffectOp::Shield);
    using LDCombatSourceRules::SelfReleaseAim;
    const FVector Pointer(-1, 0, 0);
    TestTrue(TEXT("A self dash keeps its pointer heading"), SelfReleaseAim(Moving, Pointer).Equals(Pointer)
        && CraftDashHeading(SelfReleaseAim(Moving, Pointer), ELDDemoTargetMode::Self, Foot, FVector::ZeroVector, FVector::ZeroVector, Facing)
            .Equals(Pointer));
    TestTrue(TEXT("A self release that stays put keeps no heading"), SelfReleaseAim(Still, Pointer).IsZero());
    TestTrue(TEXT("No heading, an off-plane or unnormalized one is none"), SelfReleaseAim(Moving, FVector::ZeroVector).IsZero()
        && SelfReleaseAim(Moving, FVector(0, 0, 1)).IsZero() && SelfReleaseAim(Moving, FVector(3, 0, 0)).IsZero()
        && SelfReleaseAim(Moving, FVector(std::numeric_limits<double>::quiet_NaN(), 0, 0)).IsZero());
    return true;
}
