#include "Combat/LDSkillCraft.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDProgressionRules.h"
#include "Development/LDSkillGrowth.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

namespace LDSkillCraftTestDetail
{
    FLDDemoEffectDefinition Row(ELDDemoEffectOp Op)
    {
        FLDDemoEffectDefinition Out;
        Out.Opcode = static_cast<uint16>(Op);
        return Out;
    }

    const FLDDemoEffectDefinition* Find(const FLDDemoAbilityValues& Values, ELDDemoEffectOp Op)
    {
        return Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Op; });
    }

    // A fire card: burn, magic damage and a longer windup.
    TArray<FLDDemoEffectDefinition> Blaze()
    {
        FLDDemoEffectDefinition Burn = Row(ELDDemoEffectOp::Burn);
        Burn.Count = 2;
        FLDDemoEffectDefinition Damage = Row(ELDDemoEffectOp::Damage);
        Damage.BaseP2 = 3000;
        Damage.APRatioBp = 3000;
        Damage.DamageType = ELDDemoDamageType::Magical;
        FLDDemoEffectDefinition Cost = Row(ELDDemoEffectOp::CraftCost);
        Cost.DelayMs = 150;
        return {Burn, Damage, Cost};
    }

    // A frost card: chill, a slow and a longer cooldown.
    TArray<FLDDemoEffectDefinition> Frost()
    {
        FLDDemoEffectDefinition Slow = Row(ELDDemoEffectOp::Slow);
        Slow.RatioBp = 3000;
        Slow.DurationMs = 1500;
        FLDDemoEffectDefinition Cost = Row(ELDDemoEffectOp::CraftCost);
        Cost.AmountMs = 1000;
        Cost.BaseP2 = 500;
        return {Row(ELDDemoEffectOp::Chill), Slow, Cost};
    }

    // A push card: physical damage and a knockback.
    TArray<FLDDemoEffectDefinition> Heavy()
    {
        FLDDemoEffectDefinition Damage = Row(ELDDemoEffectOp::Damage);
        Damage.BaseP2 = 4000;
        Damage.ADRatioBp = 5000;
        FLDDemoEffectDefinition Push = Row(ELDDemoEffectOp::Knockback);
        Push.DistanceCm = {200, 1};
        Push.DurationMs = 200;
        return {Damage, Push};
    }

    // A ground blank: an impact with an adaptive package, 30 momentum, 6 s, 250 ms windup.
    FLDDemoAbilityValues Blank()
    {
        FLDDemoAbilityValues Values;
        Values.MomentumCostP2 = 3000;
        Values.CooldownMs = 6000;
        Values.Effects.Add(Row(ELDDemoEffectOp::GroundImpact));
        FLDDemoEffectDefinition Damage = Row(ELDDemoEffectOp::Damage);
        Damage.BaseP2 = 4500;
        Damage.AdaptiveRatioBp = 5000;
        Values.Effects.Add(Damage);
        return Values;
    }

    bool Same(const FLDDemoAbilityValues& A, const FLDDemoAbilityValues& B)
    {
        if (A.MomentumCostP2 != B.MomentumCostP2 || A.CooldownMs != B.CooldownMs || A.Effects.Num() != B.Effects.Num()) { return false; }
        for (const FLDDemoEffectDefinition& Left : A.Effects)
        {
            const FLDDemoEffectDefinition* Right = Find(B, Left.GetOp());
            if (!Right || Left.BaseP2 != Right->BaseP2 || Left.ADRatioBp != Right->ADRatioBp || Left.APRatioBp != Right->APRatioBp
                || Left.AdaptiveRatioBp != Right->AdaptiveRatioBp || Left.Count != Right->Count || Left.RatioBp != Right->RatioBp
                || Left.DurationMs != Right->DurationMs || Left.DamageType != Right->DamageType
                || Left.DistanceCm.Numerator * Right->DistanceCm.Denominator != Right->DistanceCm.Numerator * Left.DistanceCm.Denominator)
            { return false; }
        }
        return true;
    }
}

// Modular skill crafting: how the copies of build cards fold into one skill (benefits and bound costs, repeated cards,
// different cards, an order-free result, a refusal instead of a card that does nothing).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftMergeTest, "Lockdown.Rules.SkillCraft.Merge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftMergeTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    const ELDDemoTargetMode Ground = ELDDemoTargetMode::GroundPoint;
    FString Error;

    // One card: its payload joins the blank's hit and its cost joins the blank's.
    FLDDemoAbilityValues One = Blank();
    int64 OneWindup = 250;
    TestTrue(TEXT("A fitting card composes"), LDSkillCraft::AddCopy(Ground, Blaze(), One, OneWindup, Error));
    TestEqual(TEXT("The damage joins the blank's one package"), Find(One, ELDDemoEffectOp::Damage)->BaseP2, int64(7500));
    TestEqual(TEXT("Its ratio joins too"), Find(One, ELDDemoEffectOp::Damage)->APRatioBp, int64(3000));
    TestEqual(TEXT("The blank's adaptive ratio stays"), Find(One, ELDDemoEffectOp::Damage)->AdaptiveRatioBp, int64(5000));
    TestEqual(TEXT("The burn is new on the skill"), Find(One, ELDDemoEffectOp::Burn) ? Find(One, ELDDemoEffectOp::Burn)->Count : 0, 2);
    TestEqual(TEXT("The windup cost is paid"), OneWindup, int64(400));
    TestEqual(TEXT("A cost the card does not name is untouched"), One.CooldownMs, int64(6000));

    // The same card twice: both the benefit and the cost count twice.
    FLDDemoAbilityValues Two = Blank();
    int64 TwoWindup = 250;
    TestTrue(TEXT("A repeated card composes"), LDSkillCraft::AddCopy(Ground, Blaze(), Two, TwoWindup, Error)
        && LDSkillCraft::AddCopy(Ground, Blaze(), Two, TwoWindup, Error));
    TestEqual(TEXT("Two copies add their damage twice"), Find(Two, ELDDemoEffectOp::Damage)->BaseP2, int64(10500));
    TestEqual(TEXT("Two copies add their burn twice"), Find(Two, ELDDemoEffectOp::Burn)->Count, 4);
    TestEqual(TEXT("Two copies pay their windup twice"), TwoWindup, int64(550));

    // Different cards on one skill, in either order, make the same skill.
    FLDDemoAbilityValues Forward = Blank(), Backward = Blank();
    int64 ForwardWindup = 250, BackwardWindup = 250;
    TestTrue(TEXT("Three cards compose"), LDSkillCraft::AddCopy(Ground, Blaze(), Forward, ForwardWindup, Error)
        && LDSkillCraft::AddCopy(Ground, Frost(), Forward, ForwardWindup, Error)
        && LDSkillCraft::AddCopy(Ground, Heavy(), Forward, ForwardWindup, Error)
        && LDSkillCraft::AddCopy(Ground, Frost(), Forward, ForwardWindup, Error));
    TestTrue(TEXT("The same cards compose in another order"), LDSkillCraft::AddCopy(Ground, Frost(), Backward, BackwardWindup, Error)
        && LDSkillCraft::AddCopy(Ground, Heavy(), Backward, BackwardWindup, Error)
        && LDSkillCraft::AddCopy(Ground, Frost(), Backward, BackwardWindup, Error)
        && LDSkillCraft::AddCopy(Ground, Blaze(), Backward, BackwardWindup, Error));
    TestTrue(TEXT("The install order never changes the skill"), Same(Forward, Backward) && ForwardWindup == BackwardWindup);
    TestEqual(TEXT("Elements coexist: the burn"), Find(Forward, ELDDemoEffectOp::Burn) ? Find(Forward, ELDDemoEffectOp::Burn)->Count : 0, 2);
    TestNotNull(TEXT("Elements coexist: the chill"), Find(Forward, ELDDemoEffectOp::Chill));
    TestEqual(TEXT("A second slow keeps the strongest ratio"), Find(Forward, ELDDemoEffectOp::Slow)->RatioBp, int64(3000));
    TestEqual(TEXT("A second slow adds its duration"), Find(Forward, ELDDemoEffectOp::Slow)->DurationMs, int64(3000));
    TestEqual(TEXT("Both frost copies pay their cooldown"), Forward.CooldownMs, int64(8000));
    TestEqual(TEXT("Both frost copies pay their momentum"), Forward.MomentumCostP2, int64(4000));
    TestEqual(TEXT("The push distance"), Find(Forward, ELDDemoEffectOp::Knockback)->DistanceCm.Numerator, int64(200));
    TestEqual(TEXT("One chill however many copies name it"),
        Forward.Effects.FilterByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == ELDDemoEffectOp::Chill; }).Num(), 1);

    // A payload the delivery cannot carry is refused, never silently dropped.
    FLDDemoAbilityValues Refused = Blank();
    int64 RefusedWindup = 250;
    FLDDemoEffectDefinition Stun = Row(ELDDemoEffectOp::Stun);
    Stun.DurationMs = 500;
    TestFalse(TEXT("A target form that is no delivery carries nothing"),
        LDSkillCraft::AddCopy(ELDDemoTargetMode::DirectionCone, {Stun}, Refused, RefusedWindup, Error));
    TestEqual(TEXT("A refused card leaves the skill alone"), Refused.Effects.Num(), Blank().Effects.Num());
    FLDDemoCardDefinition StunCard;
    StunCard.Form = ELDCardForm::Build;
    StunCard.Effects.Add(Stun);
    for (const ELDDemoTargetMode Delivery : {ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::DirectionProjectile,
        ELDDemoTargetMode::Unit, ELDDemoTargetMode::Self})
    {
        TestTrue(TEXT("Every delivery carries a stun card"), LDSkillCraft::Fits(Delivery, StunCard));
    }
    TestFalse(TEXT("A cone is no delivery of a crafted skill"), LDSkillCraft::Fits(ELDDemoTargetMode::DirectionCone, StunCard));
    FLDDemoEffectDefinition Root = Row(ELDDemoEffectOp::Root);
    Root.DurationMs = 500;
    FLDDemoAbilityValues Rooted = Blank();
    TestTrue(TEXT("An operation outside the payload set is not composed"),
        LDSkillCraft::AddCopy(Ground, {Root}, Rooted, RefusedWindup, Error) && !Find(Rooted, ELDDemoEffectOp::Root));
    StunCard.Form = ELDCardForm::Skill;
    TestFalse(TEXT("Only a build card composes"), LDSkillCraft::Fits(Ground, StunCard));
    return true;
}

// The approved catalog's blanks and build cards through the real release-terms compiler and the install rules.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftCatalogTest, "Lockdown.Rules.SkillCraft.Catalog",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftCatalogTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FName Ground(TEXT("craft_q_ground")), Bolt(TEXT("craft_w_directional")), Blaze(TEXT("build_blaze")), Frost(TEXT("build_frost")),
        Snare(TEXT("build_snare")), Elbow(TEXT("active_elbow"));
    const FLDDemoAbilityDefinition* Host = nullptr;
    const FLDDemoCardDefinition* BlazeCard = nullptr;
    const FLDDemoCardDefinition* FrostCard = nullptr;
    FString Error;
    if (!TestTrue(TEXT("The catalog holds the ground blank and its cards"), Content->FindAbilityByName(Ground, Host, Error) && Host
        && Host->bCrafted && Host->Branches.IsEmpty() && Content->FindCardByName(Blaze, BlazeCard, Error) && BlazeCard
        && BlazeCard->Form == ELDCardForm::Build && Content->FindCardByName(Frost, FrostCard, Error) && FrostCard))
    { return false; }
    const uint8 Level = 1;
    const FLDDemoAbilityValues* Base = Content->FindValues(*Host, Level, ELDSkillBranch::None);
    if (!TestNotNull(TEXT("The blank has level-1 values"), Base)) { return false; }

    const auto Compile = [&](std::initializer_list<FName> Cards, FLDCombatActiveTerms& Terms)
    {
        FLDAttributeProjection Projection;
        uint16 Serial = 1;
        for (const FName Card : Cards)
        {
            FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = Card;
            Term.Serial = Serial++;
            Term.TargetKind = ELDCardTargetKind::Skill;
            Term.Active = Ground;
            Term.Level = Level;
        }
        Terms = FLDCombatActiveTerms();
        Terms.Target = Host->Target;
        Terms.WindupMs = Host->WindupMs;
        Terms.Values = *Base;
        FLDCombatSourceRef Source;
        Source.Kind = ELDCombatSourceKind::Learned;
        Source.DefinitionId = Ground;
        return LDCombatSourceRules::CompileCardActive(Projection, Source, Content.Get(), Terms, Error);
    };
    const auto Grown = [&](const FLDDemoCardDefinition& Card, ELDDemoEffectOp Op)
    {
        FLDDemoEffectDefinition Out;
        const FLDDemoEffectDefinition* Authored = Card.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Op; });
        if (Authored) { LDSkillGrowth::GrowEffect(*Authored, LDSkillGrowth::FactorBp(Content->Get().Parameters.SkillGrowthPerLevelBp, Level), Out); }
        return Out;
    };

    // The bare blank is a usable skill of its own.
    FLDCombatActiveTerms Bare;
    TestTrue(TEXT("The bare blank compiles"), Compile({}, Bare));
    TestTrue(TEXT("The bare blank deals damage"), Find(Bare.Values, ELDDemoEffectOp::Damage) && Find(Bare.Values, ELDDemoEffectOp::GroundImpact));
    TestEqual(TEXT("The bare blank keeps its own windup"), Bare.WindupMs, Host->WindupMs);

    // Blaze, blaze and frost on the ground blank.
    FLDCombatActiveTerms Built;
    if (!TestTrue(TEXT("A crafted skill compiles"), Compile({Blaze, Frost, Blaze}, Built))) { AddError(Error); return false; }
    const FLDDemoEffectDefinition BlazeDamage = Grown(*BlazeCard, ELDDemoEffectOp::Damage), BlazeBurn = Grown(*BlazeCard, ELDDemoEffectOp::Burn),
        BlazeCost = Grown(*BlazeCard, ELDDemoEffectOp::CraftCost), FrostCost = Grown(*FrostCard, ELDDemoEffectOp::CraftCost);
    TestTrue(TEXT("The blaze card carries damage, burn and a cost"), BlazeDamage.BaseP2 > 0 && BlazeBurn.Count > 0 && BlazeCost.DelayMs > 0);
    TestEqual(TEXT("Two blazes add their damage twice"), Find(Built.Values, ELDDemoEffectOp::Damage)->BaseP2,
        Find(Base[0], ELDDemoEffectOp::Damage)->BaseP2 + 2 * BlazeDamage.BaseP2);
    TestEqual(TEXT("Two blazes add their burn twice"), Find(Built.Values, ELDDemoEffectOp::Burn) ? Find(Built.Values, ELDDemoEffectOp::Burn)->Count : 0,
        2 * BlazeBurn.Count);
    TestNotNull(TEXT("The frost's chill rides the same hit"), Find(Built.Values, ELDDemoEffectOp::Chill));
    TestNotNull(TEXT("The frost's slow rides the same hit"), Find(Built.Values, ELDDemoEffectOp::Slow));
    TestEqual(TEXT("Every copy pays its windup"), Built.WindupMs, Host->WindupMs + 2 * BlazeCost.DelayMs + FrostCost.DelayMs);
    TestEqual(TEXT("Every copy pays its cooldown"), Built.Values.CooldownMs, Base->CooldownMs + 2 * BlazeCost.AmountMs + FrostCost.AmountMs);
    TestEqual(TEXT("Every copy pays its momentum"), Built.Values.MomentumCostP2, Base->MomentumCostP2 + 2 * BlazeCost.BaseP2 + FrostCost.BaseP2);
    FLDCombatActiveTerms Reordered;
    TestTrue(TEXT("Another install order compiles"), Compile({Frost, Blaze, Blaze}, Reordered));
    TestTrue(TEXT("The install order never changes the skill"), Same(Built.Values, Reordered.Values) && Built.WindupMs == Reordered.WindupMs);

    // Install rules: a build card needs a crafted host whose delivery carries it.
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    FLDGrowthBuild Build = LDProgression::StartBuild(Definitions);
    Build.Actives = {{Ground, 0}, {Bolt, 1}, {Elbow, 2}};
    const auto Reason = [&](FName Card, FName Active)
    {
        FLDCardTarget Target;
        Target.Kind = ELDCardTargetKind::Skill;
        Target.Active = Active;
        return int32(LDProgression::CardTargetReason(Definitions, Build, Card, Target));
    };
    TestEqual(TEXT("A blaze installs on the ground blank"), Reason(Blaze, Ground), int32(ELDGrowthReason::None));
    TestEqual(TEXT("A snare installs on the ground blank"), Reason(Snare, Ground), int32(ELDGrowthReason::None));
    TestEqual(TEXT("A snare installs on the projectile blank"), Reason(Snare, Bolt), int32(ELDGrowthReason::None));
    TestEqual(TEXT("A build card is refused by a fixed skill"), Reason(Blaze, Elbow), int32(ELDGrowthReason::InvalidTarget));
    FLDCardTarget Default;
    TestTrue(TEXT("A build card's default host is a crafted skill, never a fixed one"),
        LDProgression::DefaultCardTarget(Definitions, Build, Snare, Default) && Default.Active != Elbow);
    return true;
}

#endif
