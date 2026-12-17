#include "Combat/LDSkillCraft.h"
#include "Character/LDCastLook.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDMilestones.h"
#include "Development/LDProgressionRules.h"
#include "Development/LDSkillGrowth.h"
#include "UI/LDHUDModel.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Algo/Count.h"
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

    // The row of Like's operation (a skill's damage is one package).
    const FLDDemoEffectDefinition* FindLike(const FLDDemoAbilityValues& Values, const FLDDemoEffectDefinition& Like)
    {
        return Find(Values, Like.GetOp());
    }

    // A fire card: burn, damage and a longer windup.
    TArray<FLDDemoEffectDefinition> Blaze()
    {
        FLDDemoEffectDefinition Burn = Row(ELDDemoEffectOp::Burn);
        Burn.Count = 2;
        FLDDemoEffectDefinition Damage = Row(ELDDemoEffectOp::Damage);
        Damage.BaseP2 = 3000;
        Damage.APRatioBp = 3000;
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

    // A push card: damage and a knockback.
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

    // A ground blank: an impact with a skill-power package, 30 momentum, 6 s, 250 ms windup.
    FLDDemoAbilityValues Blank()
    {
        FLDDemoAbilityValues Values;
        Values.MomentumCostP2 = 3000;
        Values.CooldownMs = 6000;
        Values.Effects.Add(Row(ELDDemoEffectOp::GroundImpact));
        FLDDemoEffectDefinition Damage = Row(ELDDemoEffectOp::Damage);
        Damage.BaseP2 = 4500;
        Damage.APRatioBp = 5000;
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
                || Left.Count != Right->Count || Left.RatioBp != Right->RatioBp || Left.DurationMs != Right->DurationMs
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
    TestEqual(TEXT("A card's damage base joins the blank's one package"), Find(One, ELDDemoEffectOp::Damage)->BaseP2, int64(7500));
    TestEqual(TEXT("A card's skill-power ratio joins the blank's"), Find(One, ELDDemoEffectOp::Damage)->APRatioBp, int64(8000));
    TestEqual(TEXT("The burn is new on the skill"), Find(One, ELDDemoEffectOp::Burn) ? Find(One, ELDDemoEffectOp::Burn)->Count : 0, 2);
    TestEqual(TEXT("The windup cost is paid"), OneWindup, int64(400));
    TestEqual(TEXT("A cost the card does not name is untouched"), One.CooldownMs, int64(6000));

    // The same card twice: both the benefit and the cost count twice.
    FLDDemoAbilityValues Two = Blank();
    int64 TwoWindup = 250;
    TestTrue(TEXT("A repeated card composes"), LDSkillCraft::AddCopy(Ground, Blaze(), Two, TwoWindup, Error)
        && LDSkillCraft::AddCopy(Ground, Blaze(), Two, TwoWindup, Error));
    TestEqual(TEXT("Two copies add into the one package"), Find(Two, ELDDemoEffectOp::Damage)->BaseP2, int64(10500));
    TestEqual(TEXT("One damage row however many cards add damage"),
        Two.Effects.FilterByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == ELDDemoEffectOp::Damage; }).Num(), 1);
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
    TestTrue(TEXT("The install order never changes the skill"), Same(Forward, Backward) && ForwardWindup == BackwardWindup
        && Find(Forward, ELDDemoEffectOp::Damage)->BaseP2 == 11500 && Find(Forward, ELDDemoEffectOp::Damage)->ADRatioBp == 5000);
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
    FLDDemoEffectDefinition Reshape = Row(ELDDemoEffectOp::Reshape);
    Reshape.MultiplierBp = 12000;  // a larger area acts on a ground impact (ReshapeActs)
    FLDDemoAbilityValues Reshaped = Blank();
    TestTrue(TEXT("An operation outside the payload set is not composed"),
        LDSkillCraft::AddCopy(Ground, {Reshape}, Reshaped, RefusedWindup, Error) && !Find(Reshaped, ELDDemoEffectOp::Reshape));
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
        Snare(TEXT("build_snare"));
    const FLDDemoAbilityDefinition* Host = nullptr;
    const FLDDemoCardDefinition* BlazeCard = nullptr;
    const FLDDemoCardDefinition* FrostCard = nullptr;
    FString Error;
    if (!TestTrue(TEXT("The catalog holds the ground blank and its cards"), Content->FindAbilityByName(Ground, Host, Error) && Host
        && Content->FindCardByName(Blaze, BlazeCard, Error) && BlazeCard
        && BlazeCard->Form == ELDCardForm::Build && Content->FindCardByName(Frost, FrostCard, Error) && FrostCard))
    { return false; }
    const uint8 Level = 1;
    const FLDDemoAbilityValues* Base = Content->FindValues(*Host, Level);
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
    // The blaze's damage joins the face's one package.
    const FLDDemoEffectDefinition* BuiltBlaze = FindLike(Built.Values, BlazeDamage);
    const FLDDemoEffectDefinition* BaseBlaze = FindLike(Base[0], BlazeDamage);
    // Phase 2E 同名双卡: the second blaze adds 65% of its damage (CARDS.DuplicateCopyShare); its burn stacks are counts and add whole.
    const int64 SecondBlazeP2 = BlazeDamage.BaseP2 / 10000 * 6500 + BlazeDamage.BaseP2 % 10000 * 6500 / 10000;
    TestEqual(TEXT("Two blazes add their damage once and 65% again"), BuiltBlaze ? BuiltBlaze->BaseP2 : 0,
        (BaseBlaze ? BaseBlaze->BaseP2 : 0) + BlazeDamage.BaseP2 + SecondBlazeP2);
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
    Build.Actives = {{Ground, 0}, {Bolt, 1}};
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
    FLDCardTarget Default;
    TestTrue(TEXT("A build card's default host is a learned crafted skill"),
        LDProgression::DefaultCardTarget(Definitions, Build, Snare, Default) && (Default.Active == Ground || Default.Active == Bolt));

    // An equal fit spreads the cards: the skill holding fewer build cards takes the next one, so W is not left empty while
    // Q fills up. Any build card that fits both blanks equally and any other card sharing none of its words show it.
    const FLDDemoAbilityDefinition* BoltHost = nullptr;
    if (!TestTrue(TEXT("The catalog holds the projectile blank"), Content->FindAbilityByName(Bolt, BoltHost, Error) && BoltHost)) { return false; }
    const auto Words = [](uint32 Mask) { return FMath::CountBits64(uint64(Mask)); };
    const FLDDemoCardDefinition* Even = nullptr;
    for (const FLDDemoCardDefinition& Card : Definitions.Cards)
    {
        if (Card.Form == ELDCardForm::Build && Reason(FName(*Card.Id), Ground) == 0 && Reason(FName(*Card.Id), Bolt) == 0
            && Words(Host->VocabMask & Card.VocabMask) == Words(BoltHost->VocabMask & Card.VocabMask)) { Even = &Card; break; }
    }
    const FLDDemoCardDefinition* Plain = nullptr;
    for (const FLDDemoCardDefinition& Card : Definitions.Cards)
    {
        if (Even && &Card != Even && Card.Form == ELDCardForm::Build && Reason(FName(*Card.Id), Ground) == 0
            && (Card.VocabMask & Even->VocabMask) == 0) { Plain = &Card; break; }
    }
    if (!TestTrue(TEXT("The catalog has a build card fitting both blanks equally and one sharing none of its words"), Even && Plain)) { return false; }
    FLDCardTarget Spread;
    TestTrue(TEXT("On an equal fit with nothing installed the first learned skill takes the card"),
        LDProgression::DefaultCardTarget(Definitions, Build, FName(*Even->Id), Spread) && Spread.Active == Ground);
    FLDGrowthBuild Loaded = Build;
    FLDCardInstance& Held = Loaded.Cards.AddDefaulted_GetRef();
    Held.Serial = 1; Held.Id = FName(*Plain->Id); Held.Target.Kind = ELDCardTargetKind::Skill; Held.Target.Active = Ground;
    TestTrue(TEXT("With a card already on the first skill an equal fit goes to the emptier one"),
        LDProgression::DefaultCardTarget(Definitions, Loaded, FName(*Even->Id), Spread) && Spread.Active == Bolt);
    return true;
}

// 蓄力 (build_charge): a timed windup that grows the release. Its craft_cost adds the charge time and the cooldown; the
// compiled host reaches, spreads and pushes RatioBp further; the card fits all four blanks and holds one copy per skill.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftChargeTest, "Lockdown.Rules.SkillCraft.Charge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftChargeTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FName ChargeId(TEXT("build_charge")), Heavy(TEXT("build_heavy"));
    const FLDDemoCardDefinition* Card = nullptr;
    FString Error;
    if (!TestTrue(TEXT("The catalog holds the charge build card"), Content->FindCardByName(ChargeId, Card, Error) && Card
        && Card->Form == ELDCardForm::Build))
    { return false; }
    const FLDDemoEffectDefinition* Charge = Card->Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp() == ELDDemoEffectOp::Charge; });
    const FLDDemoEffectDefinition* Cost = Card->Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp() == ELDDemoEffectOp::CraftCost; });
    if (!TestTrue(TEXT("The card carries a charge and its cost"), Charge && Cost)) { return false; }
    TestTrue(TEXT("The charge grows the release and slows its caster"), Charge->RatioBp > 0 && Charge->SecondaryRatioBp > 0
        && Charge->SecondaryRatioBp < 10000);
    TestTrue(TEXT("The charge time is the card's windup"), Cost->DelayMs > 0 && Cost->AmountMs > 0);
    for (const ELDDemoTargetMode Mode : {ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::DirectionProjectile,
        ELDDemoTargetMode::Unit, ELDDemoTargetMode::Self})
    { TestTrue(FString::Printf(TEXT("The charge fits delivery %u"), uint32(Mode)), LDSkillCraft::Fits(Mode, *Card)); }

    const uint8 Level = 1;
    const auto Compile = [&](FName Active, std::initializer_list<FName> Cards, FLDCombatActiveTerms& Terms)
    {
        const FLDDemoAbilityDefinition* Host = nullptr;
        if (!Content->FindAbilityByName(Active, Host, Error) || !Host) { return false; }
        const FLDDemoAbilityValues* Base = Content->FindValues(*Host, Level);
        if (!Base) { return false; }
        FLDAttributeProjection Projection;
        uint16 Serial = 1;
        for (const FName Id : Cards)
        {
            FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = Id;
            Term.Serial = Serial++;
            Term.TargetKind = ELDCardTargetKind::Skill;
            Term.Active = Active;
            Term.Level = Level;
        }
        Terms = FLDCombatActiveTerms();
        Terms.Target = Host->Target;
        Terms.WindupMs = Host->WindupMs;
        Terms.Values = *Base;
        FLDCombatSourceRef Source;
        Source.Kind = ELDCombatSourceKind::Learned;
        Source.DefinitionId = Active;
        return LDCombatSourceRules::CompileCardActive(Projection, Source, Content.Get(), Terms, Error);
    };
    const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / Value.Denominator : 0.; };
    const double Grow = 1. + Charge->RatioBp / 10000.;

    // A ground blank: the windup and cooldown grow by the card's cost, the cast range and the impact area by the charge.
    const FName Ground(TEXT("craft_q_ground")), Bolt(TEXT("craft_w_directional"));
    FLDCombatActiveTerms Bare, Charged;
    if (!TestTrue(TEXT("The bare and charged ground skills compile"), Compile(Ground, {}, Bare) && Compile(Ground, {ChargeId}, Charged)))
    { AddError(Error); return false; }
    TestTrue(TEXT("The charge is at least the card's windup"), Charged.WindupMs >= Bare.WindupMs + Cost->DelayMs);
    TestTrue(TEXT("The charge pays its cooldown"), Charged.Values.CooldownMs >= Bare.Values.CooldownMs + Cost->AmountMs);
    TestNotNull(TEXT("The charge row reaches the release"), Find(Charged.Values, ELDDemoEffectOp::Charge));
    TestTrue(TEXT("A charged ground skill reaches further"), FMath::IsNearlyEqual(Cm(Charged.Target.RangeCm), Cm(Bare.Target.RangeCm) * Grow, 0.01));
    const FLDDemoEffectDefinition* BareImpact = Find(Bare.Values, ELDDemoEffectOp::GroundImpact);
    const FLDDemoEffectDefinition* ChargedImpact = Find(Charged.Values, ELDDemoEffectOp::GroundImpact);
    TestTrue(TEXT("A charged ground impact is wider"), BareImpact && ChargedImpact
        && FMath::IsNearlyEqual(Cm(ChargedImpact->RadiusCm), Cm(BareImpact->RadiusCm) * Grow, 0.01));

    // A flight: its reach grows; with a knockback card the push grows by the same share.
    FLDCombatActiveTerms Pushed, ChargedPush;
    if (!TestTrue(TEXT("The pushing flights compile"), Compile(Bolt, {Heavy}, Pushed) && Compile(Bolt, {Heavy, ChargeId}, ChargedPush)))
    { AddError(Error); return false; }
    TestTrue(TEXT("A charged flight reaches further"), FMath::IsNearlyEqual(Cm(ChargedPush.Target.RangeCm), Cm(Pushed.Target.RangeCm) * Grow, 0.01));
    const FLDDemoEffectDefinition* Push = Find(Pushed.Values, ELDDemoEffectOp::Knockback);
    const FLDDemoEffectDefinition* ChargedKnock = Find(ChargedPush.Values, ELDDemoEffectOp::Knockback);
    TestTrue(TEXT("A charged knockback pushes further"), Push && ChargedKnock
        && FMath::IsNearlyEqual(Cm(ChargedKnock->DistanceCm), Cm(Push->DistanceCm) * Grow, 0.01));

    // Product decision 2026-12: copies stack, a second charge on the same skill is legal.
    const FLDDemoAbilityDefinition* GroundHost = nullptr;
    if (Content->FindAbilityByName(Ground, GroundHost, Error) && GroundHost)
    {
        int32 Offending = INDEX_NONE;
        const FLDDemoAbilityValues* Base = Content->FindValues(*GroundHost, Level);
        TestTrue(TEXT("One charge is legal"), Base && LDSkillCraft::Legal(GroundHost->Target.Mode, *Base, {Card}, Offending));
        TestTrue(TEXT("A second charge is legal too"), Base && LDSkillCraft::Legal(GroundHost->Target.Mode, *Base, {Card, Card}, Offending)
            && Offending == INDEX_NONE);
    }
    return true;
}

namespace LDSkillCraftLibraryTestDetail
{
    using LDSkillCraftTestDetail::Row;
    using LDSkillCraftTestDetail::Find;
    using LDSkillCraftTestDetail::FindLike;

    FLDDemoEffectDefinition Zone(int64 RadiusCm, int64 DurationMs, int32 Count)
    {
        FLDDemoEffectDefinition Out = Row(ELDDemoEffectOp::Zone);
        Out.RadiusCm = {RadiusCm, 1};
        Out.DurationMs = DurationMs;
        Out.IntervalMs = 500;
        Out.Count = Count;
        return Out;
    }

    // A fire area: a zone, its damage and its burn.
    TArray<FLDDemoEffectDefinition> FireArea()
    {
        FLDDemoEffectDefinition Damage = Row(ELDDemoEffectOp::ZoneDamage);
        Damage.BaseP2 = 800;
        Damage.APRatioBp = 600;
        FLDDemoEffectDefinition Burn = Row(ELDDemoEffectOp::ZoneBurn);
        Burn.Count = 1;
        Burn.IntervalMs = 500;
        return {Zone(180, 3000, 6), Damage, Burn};
    }

    // A cutting area: a wider, shorter zone with damage and a slow.
    TArray<FLDDemoEffectDefinition> CutArea()
    {
        FLDDemoEffectDefinition Damage = Row(ELDDemoEffectOp::ZoneDamage);
        Damage.BaseP2 = 500;
        Damage.ADRatioBp = 1000;
        FLDDemoEffectDefinition Slow = Row(ELDDemoEffectOp::ZoneSlow);
        Slow.RatioBp = 2000;
        Slow.IntervalMs = 500;
        Slow.DurationMs = 600;
        return {Zone(240, 1000, 2), Damage, Slow};
    }

    // A centre pull: a knockback turned toward the impact or area, and its momentum cost.
    TArray<FLDDemoEffectDefinition> Gravity()
    {
        FLDDemoEffectDefinition Push = Row(ELDDemoEffectOp::Knockback);
        Push.DistanceCm = {180, 1};
        Push.DurationMs = 250;
        FLDDemoEffectDefinition Pull = Row(ELDDemoEffectOp::Pull);
        Pull.DistanceCm = {180, 1};
        Pull.DurationMs = 250;
        Pull.RadiusCm = {60, 1};
        Pull.bCenterOnly = true;
        FLDDemoEffectDefinition Cost = Row(ELDDemoEffectOp::CraftCost);
        Cost.BaseP2 = 1200;
        return {Push, Pull, Cost};
    }

    // Self effects: a shield, a heal and a cleanse.
    TArray<FLDDemoEffectDefinition> Guard()
    {
        FLDDemoEffectDefinition Shield = Row(ELDDemoEffectOp::Shield);
        Shield.BaseP2 = 7000;
        Shield.APRatioBp = 2500;
        Shield.DurationMs = 3000;
        FLDDemoEffectDefinition Heal = Row(ELDDemoEffectOp::Heal);
        Heal.BaseP2 = 5000;
        Heal.MaxHPRatioBp = 300;
        return {Shield, Heal, Row(ELDDemoEffectOp::DispelSlow)};
    }

    // Momentum riders on a damaging hit.
    TArray<FLDDemoEffectDefinition> Drain()
    {
        FLDDemoEffectDefinition Damage = Row(ELDDemoEffectOp::Damage);
        Damage.BaseP2 = 1000;
        Damage.ADRatioBp = 1000;
        FLDDemoEffectDefinition Gain = Row(ELDDemoEffectOp::MomentumGain);
        Gain.BaseP2 = 600;
        FLDDemoEffectDefinition Steal = Row(ELDDemoEffectOp::MomentumSteal);
        Steal.BaseP2 = 800;
        Steal.MultiplierBp = 10000;
        return {Damage, Gain, Steal};
    }

    TArray<FLDDemoEffectDefinition> Bag()
    {
        FLDDemoEffectDefinition Out = Row(ELDDemoEffectOp::Bag);
        Out.DurationMs = 5000;
        Out.Count = 1;
        Out.BaseP2 = 20000;
        Out.LimitP2 = 2000;
        Out.RadiusCm = {160, 1};
        Out.DistanceCm = {60, 1};
        return {Out};
    }

    TArray<FLDDemoEffectDefinition> Trap()
    {
        FLDDemoEffectDefinition Out = Row(ELDDemoEffectOp::ContactTrap);
        Out.RadiusCm = {180, 1};
        Out.DistanceCm = {100, 1};
        Out.DelayMs = 400;
        Out.DurationMs = 8000;
        Out.SecondaryRatioBp = 6000;
        return {Out};
    }

    // A blank: its carrier (an impact, a self area, or none for a unit or flight) and an adaptive package.
    FLDDemoAbilityValues Blank(ELDDemoEffectOp Carrier)
    {
        FLDDemoAbilityValues Values;
        Values.MomentumCostP2 = 3000;
        Values.CooldownMs = 6000;
        if (Carrier != ELDDemoEffectOp::Damage)
        {
            FLDDemoEffectDefinition Shape = Row(Carrier);
            Shape.RadiusCm = {200, 1};
            Values.Effects.Add(Shape);
        }
        FLDDemoEffectDefinition Damage = Row(ELDDemoEffectOp::Damage);
        Damage.BaseP2 = 4500;
        Damage.APRatioBp = 5000;
        Values.Effects.Add(Damage);
        return Values;
    }

    bool SameCm(const FLDDemoRational& A, const FLDDemoRational& B)
    {
        const int64 AD = A.Denominator > 0 ? A.Denominator : 1, BD = B.Denominator > 0 ? B.Denominator : 1;
        return A.Numerator * BD == B.Numerator * AD;
    }

    // Every field a library merge writes, compared op by op.
    bool Same(const FLDDemoAbilityValues& A, const FLDDemoAbilityValues& B)
    {
        if (A.MomentumCostP2 != B.MomentumCostP2 || A.CooldownMs != B.CooldownMs || A.Effects.Num() != B.Effects.Num()) { return false; }
        for (const FLDDemoEffectDefinition& L : A.Effects)
        {
            const FLDDemoEffectDefinition* R = FindLike(B, L);
            if (!R || L.BaseP2 != R->BaseP2 || L.ADRatioBp != R->ADRatioBp || L.APRatioBp != R->APRatioBp
                || L.MaxHPRatioBp != R->MaxHPRatioBp || L.LimitP2 != R->LimitP2
                || L.Count != R->Count || L.RatioBp != R->RatioBp || L.MultiplierBp != R->MultiplierBp || L.DurationMs != R->DurationMs
                || L.IntervalMs != R->IntervalMs || L.DelayMs != R->DelayMs
                || L.bCenterOnly != R->bCenterOnly || !SameCm(L.DistanceCm, R->DistanceCm) || !SameCm(L.RadiusCm, R->RadiusCm)
                || !SameCm(L.ExtraDistanceCm, R->ExtraDistanceCm))
            { return false; }
        }
        return true;
    }

    // Folds the cards in order into a fresh blank; false when any is refused.
    bool Build(ELDDemoTargetMode Mode, ELDDemoEffectOp Carrier, std::initializer_list<TArray<FLDDemoEffectDefinition>> Cards,
        FLDDemoAbilityValues& Out, int64& WindupMs, FString& Error)
    {
        Out = Blank(Carrier);
        WindupMs = 250;
        for (const TArray<FLDDemoEffectDefinition>& Card : Cards)
        {
            if (!LDSkillCraft::AddCopy(Mode, Card, Out, WindupMs, Error)) { return false; }
        }
        return true;
    }
}

// Modular skill crafting, the effect library: the ground area, survival, creation, displacement and momentum payloads merge
// by commutative rules, and a delivery that cannot carry one refuses the whole card.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftLibraryMergeTest, "Lockdown.Rules.SkillCraft.LibraryMerge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftLibraryMergeTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftLibraryTestDetail;
    const ELDDemoTargetMode Ground = ELDDemoTargetMode::GroundPoint, Self = ELDDemoTargetMode::Self;
    FString Error;
    FLDDemoAbilityValues A, B;
    int64 AWindup = 0, BWindup = 0;

    // Ground areas: one zone per release, the largest radius, the pulses of every copy back to back.
    if (!TestTrue(TEXT("Two areas compose on the ground blank"),
        Build(Ground, ELDDemoEffectOp::GroundImpact, {FireArea(), CutArea(), FireArea()}, A, AWindup, Error)
        && Build(Ground, ELDDemoEffectOp::GroundImpact, {CutArea(), FireArea(), FireArea()}, B, BWindup, Error)))
    { AddError(Error); return false; }
    TestTrue(TEXT("The install order never changes the area skill"), Same(A, B));
    const FLDDemoEffectDefinition* Area = Find(A, ELDDemoEffectOp::Zone);
    if (!TestNotNull(TEXT("One zone rides the release"), Area)) { return false; }
    TestTrue(TEXT("The zone takes the largest radius"), SameCm(Area->RadiusCm, FLDDemoRational{240, 1}));
    TestEqual(TEXT("The zone's lives add"), Area->DurationMs, int64(7000));
    TestEqual(TEXT("The zone's pulses add"), int32(Area->Count), 14);
    TestEqual(TEXT("Pulses still span the zone's life"), int64(Area->Count) * Area->IntervalMs, Area->DurationMs);
    TestEqual(TEXT("Burn stacks add"), int32(Find(A, ELDDemoEffectOp::ZoneBurn)->Count), 2);
    TestEqual(TEXT("Area damage adds"), Find(A, ELDDemoEffectOp::ZoneDamage)->BaseP2, int64(2100));
    TestNotNull(TEXT("The impact still lands beside its area"), Find(A, ELDDemoEffectOp::GroundImpact));
    TestTrue(TEXT("A self blank leaves the area around its caster"),
        Build(Self, ELDDemoEffectOp::SelfArea, {FireArea()}, A, AWindup, Error));
    FLDDemoAbilityValues Odd = Blank(ELDDemoEffectOp::GroundImpact);
    int64 OddWindup = 0;
    TArray<FLDDemoEffectDefinition> OtherRhythm = FireArea();
    OtherRhythm[0].IntervalMs = 1000;
    OtherRhythm[0].Count = 3;
    OtherRhythm[2].IntervalMs = 1000;
    TestTrue(TEXT("One area composes"), LDSkillCraft::AddCopy(Ground, FireArea(), Odd, OddWindup, Error));
    // Product decision 2026-12: an area of another rhythm composes; the merged area beats at the faster interval.
    TestTrue(TEXT("An area of another rhythm composes"), LDSkillCraft::AddCopy(Ground, OtherRhythm, Odd, OddWindup, Error));
    const FLDDemoEffectDefinition* OddZone = Find(Odd, ELDDemoEffectOp::Zone);
    const FLDDemoEffectDefinition* OddBurn = Find(Odd, ELDDemoEffectOp::ZoneBurn);
    TestTrue(TEXT("and beats at the faster interval"), OddZone && OddBurn && OddZone->IntervalMs == FireArea()[0].IntervalMs
        && OddZone->IntervalMs < 1000 && OddBurn->IntervalMs == 500);

    // Survival: shields and heals add, the shield keeps its longest life; a cleanse is present once.
    TArray<FLDDemoEffectDefinition> LongGuard = Guard();
    LongGuard[0].DurationMs = 5000;
    TestTrue(TEXT("Guards compose"), Build(ELDDemoTargetMode::Unit, ELDDemoEffectOp::Damage, {Guard(), LongGuard}, A, AWindup, Error)
        && Build(ELDDemoTargetMode::Unit, ELDDemoEffectOp::Damage, {LongGuard, Guard()}, B, BWindup, Error));
    TestTrue(TEXT("The install order never changes the guard"), Same(A, B));
    TestEqual(TEXT("Shields add"), Find(A, ELDDemoEffectOp::Shield)->BaseP2, int64(14000));
    TestEqual(TEXT("The shield keeps its longest life"), Find(A, ELDDemoEffectOp::Shield)->DurationMs, int64(5000));
    TestEqual(TEXT("Heals add their max-HP share"), Find(A, ELDDemoEffectOp::Heal)->MaxHPRatioBp, int64(600));
    TestEqual(TEXT("One cleanse"), A.Effects.FilterByPredicate([](const FLDDemoEffectDefinition& E)
        { return E.GetOp() == ELDDemoEffectOp::DispelSlow; }).Num(), 1);

    // Displacement: a centre pull gathers on the impact; the push distances add.
    TestTrue(TEXT("Two centre pulls compose on the ground blank"),
        Build(Ground, ELDDemoEffectOp::GroundImpact, {Gravity(), Gravity()}, A, AWindup, Error));
    TestTrue(TEXT("The pull gathers toward the centre"), Find(A, ELDDemoEffectOp::Pull) && Find(A, ELDDemoEffectOp::Pull)->bCenterOnly);
    TestTrue(TEXT("The push distances add"), SameCm(Find(A, ELDDemoEffectOp::Knockback)->DistanceCm, FLDDemoRational{360, 1}));
    TestEqual(TEXT("Both copies pay their momentum"), A.MomentumCostP2, int64(5400));
    FLDDemoAbilityValues Unit = Blank(ELDDemoEffectOp::Damage);
    int64 UnitWindup = 0;
    // Rule A: a locked hit gathers on its target's feet.
    TestTrue(TEXT("A unit hit pulls toward its target"),
        LDSkillCraft::AddCopy(ELDDemoTargetMode::Unit, Gravity(), Unit, UnitWindup, Error));
    TestTrue(TEXT("and keeps its centre pull"), Find(Unit, ELDDemoEffectOp::Pull) && Find(Unit, ELDDemoEffectOp::Pull)->bCenterOnly);
    Unit = Blank(ELDDemoEffectOp::Damage);
    TArray<FLDDemoEffectDefinition> Hook = Gravity();
    Hook[1].bCenterOnly = false;
    TestTrue(TEXT("A pull toward the caster rides a unit hit"),
        LDSkillCraft::AddCopy(ELDDemoTargetMode::Unit, Hook, Unit, UnitWindup, Error));
    TestTrue(TEXT("Toward the centre wins whichever pull came first"),
        Build(Ground, ELDDemoEffectOp::GroundImpact, {Hook, Gravity()}, A, AWindup, Error)
        && Build(Ground, ELDDemoEffectOp::GroundImpact, {Gravity(), Hook}, B, BWindup, Error) && Same(A, B)
        && Find(A, ELDDemoEffectOp::Pull)->bCenterOnly);

    // Momentum riders add.
    TestTrue(TEXT("Drains compose"), Build(ELDDemoTargetMode::DirectionProjectile, ELDDemoEffectOp::Damage, {Drain(), Drain()}, A, AWindup, Error));
    TestEqual(TEXT("Momentum gains add"), Find(A, ELDDemoEffectOp::MomentumGain)->BaseP2, int64(1200));
    TestEqual(TEXT("Momentum steals add"), Find(A, ELDDemoEffectOp::MomentumSteal)->BaseP2, int64(1600));

    // Creations: a bag or trap lands beside the throw's own impact; with both, the bag and the trap stand on the point.
    TestTrue(TEXT("A bag and a trap compose in either order"),
        Build(Ground, ELDDemoEffectOp::GroundImpact, {Bag(), Trap(), Bag()}, A, AWindup, Error)
        && Build(Ground, ELDDemoEffectOp::GroundImpact, {Trap(), Bag(), Bag()}, B, BWindup, Error));
    TestTrue(TEXT("The install order never changes the creations"), Same(A, B));
    TestNotNull(TEXT("The throw keeps its own impact beside the creations"), Find(A, ELDDemoEffectOp::GroundImpact));
    TestNotNull(TEXT("The blank's package rides the creations"), Find(A, ELDDemoEffectOp::Damage));
    TestEqual(TEXT("Bag lives add"), Find(A, ELDDemoEffectOp::Bag)->BaseP2, int64(40000));
    TestEqual(TEXT("Bag durations add"), Find(A, ELDDemoEffectOp::Bag)->DurationMs, int64(10000));
    TestEqual(TEXT("One live bag"), int32(Find(A, ELDDemoEffectOp::Bag)->Count), 1);
    TestEqual(TEXT("The compiled trap retains its damage share"),Find(A,ELDDemoEffectOp::ContactTrap)->SecondaryRatioBp,int64(6000));
    TestTrue(TEXT("Two traps compose"),
        Build(Ground,ELDDemoEffectOp::GroundImpact,{Trap(),Trap()},A,AWindup,Error));
    TestEqual(TEXT("Two traps keep one damage share"),Find(A,ELDDemoEffectOp::ContactTrap)->SecondaryRatioBp,int64(6000));
    TestTrue(TEXT("Two traps are two mines, each with one copy's life"),
        Find(A,ELDDemoEffectOp::ContactTrap)->Count==2&&Find(A,ELDDemoEffectOp::ContactTrap)->DurationMs==8000);
    FLDDemoAbilityValues Bolt = Blank(ELDDemoEffectOp::Damage);
    int64 BoltWindup = 0;
    TestTrue(TEXT("A locked release builds at its target's feet"), LDSkillCraft::AddCopy(ELDDemoTargetMode::Unit, Bag(), Bolt, BoltWindup, Error));
    TestTrue(TEXT("A flight builds where it stops"), LDSkillCraft::AddCopy(ELDDemoTargetMode::DirectionProjectile, Bag(), Bolt, BoltWindup, Error));
    TestTrue(TEXT("A self blank traps at its caster"), LDSkillCraft::AddCopy(Self, Trap(), Bolt, BoltWindup, Error));
    return true;
}

// The per-delivery table of every library payload (LDSkillCraft::Delivers), read against what the release code carries.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftLibraryFitsTest, "Lockdown.Rules.SkillCraft.LibraryFits",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftLibraryFitsTest::RunTest(const FString& Parameters)
{
    using EOp = ELDDemoEffectOp;
    using EMode = ELDDemoTargetMode;
    // Ground, projectile, unit, self.
    struct FRow { EOp Op; bool bGround, bFlight, bUnit, bSelf; };
    const FRow Rows[] = {
        {EOp::Pull, true, true, true, true}, {EOp::MomentumGain, true, true, true, true}, {EOp::MomentumSteal, true, true, true, true},
        {EOp::DashBack, true, true, true, true}, {EOp::Shield, true, true, true, true}, {EOp::Heal, true, true, true, true},
        {EOp::DispelSlow, true, true, true, true},
        {EOp::Zone, true, true, true, true}, {EOp::ZoneDamage, true, true, true, true}, {EOp::ZoneSlow, true, true, true, true},
        {EOp::ZoneBurn, true, true, true, true}, {EOp::ZoneWet, true, true, true, true},
        {EOp::Bag, true, true, true, true}, {EOp::ContactTrap, true, true, true, true},
        {EOp::ChainBounce, false, true, true, false}, {EOp::Demolish, true, true, false, true}};
    for (const FRow& Row : Rows)
    {
        const FString Name = FString::Printf(TEXT("op %d"), int32(Row.Op));
        TestTrue(Name + TEXT(" on the ground blank"), LDSkillCraft::Delivers(EMode::GroundPoint, Row.Op) == Row.bGround);
        TestTrue(Name + TEXT(" on the projectile blank"), LDSkillCraft::Delivers(EMode::DirectionProjectile, Row.Op) == Row.bFlight);
        TestTrue(Name + TEXT(" on the unit blank"), LDSkillCraft::Delivers(EMode::Unit, Row.Op) == Row.bUnit);
        TestTrue(Name + TEXT(" on the self blank"), LDSkillCraft::Delivers(EMode::Self, Row.Op) == Row.bSelf);
        TestFalse(Name + TEXT(" on a form that is no delivery"), LDSkillCraft::Delivers(EMode::DirectionCone, Row.Op));
    }
    FLDDemoEffectDefinition Centre = LDSkillCraftTestDetail::Row(EOp::Pull);
    Centre.bCenterOnly = true;
    TestTrue(TEXT("A centre pull lands with a ground impact"), LDSkillCraft::DeliversEffect(EMode::GroundPoint, Centre));
    TestTrue(TEXT("A centre pull lands with a self area"), LDSkillCraft::DeliversEffect(EMode::Self, Centre));
    TestTrue(TEXT("A flight gathers on what it strikes"), LDSkillCraft::DeliversEffect(EMode::DirectionProjectile, Centre));
    TestTrue(TEXT("A unit hit gathers on its target"), LDSkillCraft::DeliversEffect(EMode::Unit, Centre));
    return true;
}

// Every build_ card of the library: each fits exactly the deliveries its payloads can reach, and each binds a cost (梭哈 pays the
// whole bar).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftLibraryCatalogTest, "Lockdown.Rules.SkillCraft.LibraryCatalog",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftLibraryCatalogTest::RunTest(const FString& Parameters)
{
    using EMode = ELDDemoTargetMode;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    // Ground, projectile, unit, self.
    struct FRow { const TCHAR* Id; bool bGround, bFlight, bUnit, bSelf; };
    const FRow Rows[] = {
        {TEXT("build_blaze"), true, true, true, true}, {TEXT("build_frost"), true, true, true, true},
        {TEXT("build_heavy"), true, true, true, true}, {TEXT("build_soak"), true, true, true, true},
        {TEXT("build_snare"), true, true, true, true}, {TEXT("build_spark"), true, true, true, true},
        {TEXT("build_gravity"), true, true, true, true}, {TEXT("build_wall"), true, true, true, true},
        {TEXT("build_ice"), true, true, true, true},
        {TEXT("build_guard"), true, true, true, true}, {TEXT("build_mend"), true, true, true, true},
        {TEXT("build_leech"), true, true, true, true}, {TEXT("build_mine"), true, true, true, true},
        {TEXT("build_hook"), true, true, true, true}, {TEXT("build_drain"), true, true, true, true},
        {TEXT("build_blood_pact"), true, true, true, true}, {TEXT("build_recoil"), true, true, true, true},
        {TEXT("build_rot"), true, true, true, true},
        {TEXT("build_tonnage"), true, true, true, true},
        {TEXT("build_bulk"), true, true, true, true}, {TEXT("build_iron_head"), true, true, true, true},
        {TEXT("build_run_hit"), true, true, true, true}, {TEXT("build_hot_hand"), true, true, true, true},
        {TEXT("build_quick_brain"), true, true, true, true}, {TEXT("build_rapid_fire"), true, true, true, true},
        {TEXT("build_swap"), false, true, true, false}, {TEXT("build_skewer"), true, true, true, true},
        {TEXT("build_contagion"), false, true, true, false}, {TEXT("card_long_reach"), true, true, true, true},
        {TEXT("build_bolt"), true, true, true, true},
        {TEXT("build_shake"), true, true, true, true},
        {TEXT("build_pump"), true, true, true, true},
        {TEXT("build_refresh"), true, true, true, true},
        {TEXT("build_long_soak"), true, true, true, true}, {TEXT("build_louder_blast"), true, true, true, true},
        {TEXT("build_reaction_refund"), true, true, true, true},
        {TEXT("build_skid"), true, true, true, true},
        {TEXT("build_turf"), true, true, true, true}, {TEXT("build_stance"), true, true, true, true},
        {TEXT("build_boomerang"), true, true, true, true}, {TEXT("build_bulldozer"), false, true, false, false},
        {TEXT("build_bouncy"), true, true, true, true}, {TEXT("build_let_fly"), true, true, true, true},
        {TEXT("build_double_stall"), true, true, true, true}, {TEXT("build_demolish"), true, true, false, true},
        {TEXT("build_hit_back"), true, true, true, true}, {TEXT("build_all_in"), true, true, true, true},
        {TEXT("build_pass_it_on"), true, true, true, true},
        {TEXT("build_juggle"), true, true, true, true}, {TEXT("build_no_loitering"), true, true, true, true},
        {TEXT("build_shove_through"), true, true, true, true}, {TEXT("build_blood_money"), true, true, true, true}};
    for (const FRow& Row : Rows)
    {
        const FString Id(Row.Id);
        const FLDDemoCardDefinition* Card = nullptr;
        FString Error;
        if (!TestTrue(Id + TEXT(" is an approved build card"), Content->FindCardByName(FName(Row.Id), Card, Error) && Card
            && Card->Form == ELDCardForm::Build))
        { continue; }
        TestTrue(Id + TEXT(" on the ground blank"), LDSkillCraft::Fits(EMode::GroundPoint, *Card) == Row.bGround);
        TestTrue(Id + TEXT(" on the projectile blank"), LDSkillCraft::Fits(EMode::DirectionProjectile, *Card) == Row.bFlight);
        TestTrue(Id + TEXT(" on the unit blank"), LDSkillCraft::Fits(EMode::Unit, *Card) == Row.bUnit);
        TestTrue(Id + TEXT(" on the self blank"), LDSkillCraft::Fits(EMode::Self, *Card) == Row.bSelf);
        TestTrue(Id + TEXT(" binds a cost"), Card->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
            { return Effect.GetOp() == ELDDemoEffectOp::CraftCost || Effect.GetOp() == ELDDemoEffectOp::HpCost
                || Effect.GetOp() == ELDDemoEffectOp::AllIn; }));
    }
    return true;
}

// The install rule's cost answer: the compiled momentum cost of a crafted skill (blank + craft_cost), what the release pays
// of it from the bar (the rest folds into cooldown), the health cap of an hp_cost skill and the per-cast flight cap.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftCastableTest, "Lockdown.Rules.SkillCraft.Castable",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftCastableTest::RunTest(const FString& Parameters)
{
    using LDSkillCraftTestDetail::Row;
    const auto Card = [](const TCHAR* Id, ELDCardForm Form, const FLDDemoEffectDefinition& Effect)
    {
        FLDDemoCardDefinition Out;
        Out.Id = Id;
        Out.Form = Form;
        Out.Effects.Add(Effect);
        return Out;
    };
    FLDDemoEffectDefinition Craft = Row(ELDDemoEffectOp::CraftCost);
    Craft.BaseP2 = 1000;
    FLDDemoEffectDefinition Health = Row(ELDDemoEffectOp::HpCost);
    Health.RatioBp = 40;
    FLDDemoEffectDefinition Negative = Row(ELDDemoEffectOp::CraftCost);
    Negative.BaseP2 = -500;
    const FLDDemoCardDefinition Build = Card(TEXT("build_test"), ELDCardForm::Build, Craft);
    const FLDDemoCardDefinition Blood = Card(TEXT("card_test_blood"), ELDCardForm::Skill, Health);
    const FLDDemoCardDefinition Refund = Card(TEXT("build_test_refund"), ELDCardForm::Build, Negative);
    FLDDemoAbilityValues Blank;
    Blank.MomentumCostP2 = 3000;
    int64 Cost = 0;

    TestTrue(TEXT("The bare blank is castable"), LDSkillCraft::Castable(Blank, {}, 10000, Cost) && Cost == 3000);
    TestTrue(TEXT("Every build copy adds its craft cost"), LDSkillCraft::Castable(Blank, {&Build, &Build}, 10000, Cost) && Cost == 5000);
    const TArray<const FLDDemoCardDefinition*> Seven{&Build, &Build, &Build, &Build, &Build, &Build, &Build};
    TestTrue(TEXT("A cost equal to the bar is castable"), LDSkillCraft::Castable(Blank, Seven, 10000, Cost) && Cost == 10000);
    // Product decision 2026-12: past the bar the skill still installs; the release pays the bar and the rest is cooldown.
    int64 Paid = 0;
    TestTrue(TEXT("A cost over the bar is castable from a full bar"), LDSkillCraft::Castable(Blank, Seven, 9999, Cost, 10000, &Paid)
        && Cost == 10000 && Paid == 9999);
    TArray<const FLDDemoCardDefinition*> Bled = Seven;
    Bled.Append({&Build, &Build, &Build, &Blood});
    TestTrue(TEXT("A skill paid in health is castable over the bar"), LDSkillCraft::Castable(Blank, Bled, 10000, Cost) && Cost == 13000);
    FLDDemoAbilityValues Dear;
    Dear.MomentumCostP2 = 30000;
    TestTrue(TEXT("A health cost past the whole max HP still installs (the release holds it, CastHealthCostP2)"),
        LDSkillCraft::Castable(Dear, {&Blood}, 100000, Cost));
    TestFalse(TEXT("A negative craft cost is refused"), LDSkillCraft::Castable(Blank, {&Refund}, 10000, Cost));
    TestFalse(TEXT("A missing card is refused"), LDSkillCraft::Castable(Blank, {nullptr}, 10000, Cost));

    // The one over-bar formula: the part past the bar becomes cooldown at the 分期 rate (LDMilestones::InstallmentMs).
    FLDDemoMilestoneParameters Milestone;
    Milestone.InstallmentMsPerMomentum = 150;
    TestEqual(TEXT("At the bar nothing folds"), LDSkillCraft::OverBarMs(10000, 10000, Milestone), int64(0));
    TestEqual(TEXT("30 momentum past the bar is 4.5 s"), LDSkillCraft::OverBarMs(13000, 10000, Milestone), int64(4500));
    FLDDemoAbilityValues Over;
    Over.MomentumCostP2 = 13000;
    Over.CooldownMs = 2000;
    LDSkillCraft::FoldOverBar(Over, 10000, Milestone);
    TestTrue(TEXT("The fold pays the bar and adds the excess as cooldown"), Over.MomentumCostP2 == 10000 && Over.CooldownMs == 6500);
    FLDDemoAbilityValues Under;
    Under.MomentumCostP2 = 9000;
    Under.CooldownMs = 2000;
    LDSkillCraft::FoldOverBar(Under, 10000, Milestone);
    TestTrue(TEXT("Under the bar the fold changes nothing"), Under.MomentumCostP2 == 9000 && Under.CooldownMs == 2000);

    // 血契: the health one release pays, held at 90% of max health (with the craft_cost health it binds).
    TestEqual(TEXT("One copy pays 0.4% of max HP per momentum"), LDSkillCraft::CastHealthCostP2(100000, 40, 3000, 0), int64(12000));
    TestEqual(TEXT("Stacked copies hold at 90% of max HP"), LDSkillCraft::CastHealthCostP2(100000, 400, 10000, 0),
        int64(100000 * LDSkillCraft::MaxCastHealthBp / 10000));
    TestEqual(TEXT("Bound health shares the 90%"), LDSkillCraft::CastHealthCostP2(100000, 400, 10000, 2000), int64(70000));
    // Never refused for health: the cost is held to the health past one whole point the body has left.
    TestEqual(TEXT("At 30% health the cast pays all but 1 HP"), LDSkillCraft::CastHealthCostP2(100000, 400, 10000, 0, 30000),
        int64(30000 - LDSkillCraft::MinCastHealthLeftP2));
    TestEqual(TEXT("A cost below what is left is paid whole"), LDSkillCraft::CastHealthCostP2(100000, 40, 3000, 0, 30000), int64(12000));
    TestEqual(TEXT("At 1 HP it casts for free"), LDSkillCraft::CastHealthCostP2(100000, 40, 3000, 0, LDSkillCraft::MinCastHealthLeftP2),
        int64(0));

    // The anti-crash cap: repeats x barrage shots x fanned flights of one cast stay within MaxProjectilesPerCast.
    TestEqual(TEXT("Repeats beside a 4-shot barrage keep (1 + repeats) x 4 within the cap"), LDSkillCraft::CastRepeats(20, 4),
        LDSkillCraft::MaxProjectilesPerCast / 4 - 1);
    TestEqual(TEXT("A plain repeat count stays"), LDSkillCraft::CastRepeats(2, 4), 2);
    const int32 Cap = LDSkillCraft::CastFlightCap(2, 4);
    TestTrue(TEXT("Each release of a 3 x 4 cast fans at most 4 flights"), Cap == LDSkillCraft::MaxProjectilesPerCast / 12
        && 3 * 4 * Cap <= LDSkillCraft::MaxProjectilesPerCast);
    FLDDemoAbilityValues Fanned;
    FLDDemoEffectDefinition& Fan = Fanned.Effects.Add_GetRef(Row(ELDDemoEffectOp::ProjectileFan));
    Fan.Count = 9;
    LDSkillCraft::CapFan(Fanned, Cap);
    TestEqual(TEXT("The fan narrows to the cap"), Fanned.Effects[0].Count, Cap);
    return true;
}

// Product decision 2026-12: a cost past the bar folds into cooldown, so a build card stays on offer however many copies its
// skill already holds (the offer reads CheckInstall, the capacity aside).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftOfferCastableTest, "Lockdown.Rules.SkillCraft.OfferCastable",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftOfferCastableTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Snapshot;
    if (!LDTestApprovedFixture::Read(*this, Snapshot)) { return false; }
    const FLDDemoContentDefinitions& Content = Snapshot->Get();
    const FName Ground = LDProgression::CraftedRow(Content, 0, ELDDemoTargetMode::GroundPoint);
    // The ground-fitting build card with the largest bound momentum cost.
    const FLDDemoCardDefinition* Costly = nullptr;
    for (const FLDDemoCardDefinition& Card : Content.Cards)
    {
        if (Card.Form == ELDCardForm::Build && LDSkillCraft::Fits(ELDDemoTargetMode::GroundPoint, Card)
            && LDSkillCraft::MomentumCostP2(Card) > (Costly ? LDSkillCraft::MomentumCostP2(*Costly) : 0))
        { Costly = &Card; }
    }
    if (!TestTrue(TEXT("The catalog has a ground row and a costed ground build card"), !Ground.IsNone() && Costly != nullptr)) { return false; }
    const FName Id(*Costly->Id);
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Actives = {{Ground, 0}};
    TestTrue(TEXT("With room on the bar the card can be offered"), LDProgression::HasValidSkillHost(Content, Build, Id));
    // Copies until the skill costs well past a full bar.
    int64 CostP2 = 0;
    const FLDDemoAbilityDefinition* Host = Content.Abilities.FindByPredicate([Ground](const FLDDemoAbilityDefinition& Row) { return FName(*Row.Id) == Ground; });
    TArray<const FLDDemoCardDefinition*> Held;
    for (int32 Copies = 0; Copies < 64 && Host && CostP2 <= 2 * Content.Parameters.Momentum.MaxP2; ++Copies)
    {
        FLDCardInstance& Copy = Build.Cards.AddDefaulted_GetRef();
        Copy.Serial = uint16(Copies + 1);
        Copy.Id = Id;
        Copy.Target.Kind = ELDCardTargetKind::Skill;
        Copy.Target.Active = Ground;
        Held.Add(Costly);
        LDSkillCraft::Castable(Host->Values, Held, Content.Parameters.Momentum.MaxP2, CostP2);
    }
    TestTrue(TEXT("The stacked skill costs past the bar"), CostP2 > Content.Parameters.Momentum.MaxP2);
    TestTrue(TEXT("and the card is still offered (a further copy folds into cooldown)"), LDProgression::HasValidSkillHost(Content, Build, Id));
    return true;
}

// Recipes: the most specific matching row names the skill (most copies, then a named delivery, then the earlier row).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftRecipeTest, "Lockdown.Rules.SkillCraft.Recipe",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftRecipeTest::RunTest(const FString& Parameters)
{
    const auto Recipe = [](const TCHAR* Id, bool bAny, ELDDemoTargetMode Delivery, TArray<FLDDemoRecipeCard> Cards)
    {
        FLDDemoRecipeDefinition Out;
        Out.Id = Id;
        Out.bAnyDelivery = bAny;
        Out.Delivery = Delivery;
        Out.Cards = MoveTemp(Cards);
        return Out;
    };
    const FName Gravity(TEXT("build_gravity")), Fire(TEXT("build_blaze")), Wall(TEXT("build_wall"));
    const TArray<FLDDemoRecipeDefinition> Rows{
        Recipe(TEXT("recipe_black_hole"), true, ELDDemoTargetMode::Self, {{Gravity, 1}, {Fire, 1}}),
        Recipe(TEXT("recipe_hole_too"), true, ELDDemoTargetMode::Self, {{Gravity, 1}, {Fire, 1}}),
        Recipe(TEXT("recipe_firewall"), false, ELDDemoTargetMode::GroundPoint, {{Wall, 1}, {Fire, 1}}),
        Recipe(TEXT("recipe_ground_hole"), false, ELDDemoTargetMode::GroundPoint, {{Gravity, 1}, {Fire, 1}}),
        Recipe(TEXT("recipe_singularity"), true, ELDDemoTargetMode::Self, {{Gravity, 2}, {Fire, 1}}),
    };
    const auto Name = [&Rows](ELDDemoTargetMode Mode, TArray<FName> Installed)
    {
        const FLDDemoRecipeDefinition* Match = LDSkillCraft::MatchRecipe(Rows, Mode, Installed);
        return Match ? Match->Id : FString();
    };
    TestEqual(TEXT("No row matches a lone card"), Name(ELDDemoTargetMode::Self, {Gravity}), FString());
    TestEqual(TEXT("An any row matches every delivery; the earlier of two equal rows wins"),
        Name(ELDDemoTargetMode::Self, {Fire, Gravity}), FString(TEXT("recipe_black_hole")));
    TestEqual(TEXT("A named delivery beats an any row asking as many copies"),
        Name(ELDDemoTargetMode::GroundPoint, {Gravity, Fire}), FString(TEXT("recipe_ground_hole")));
    TestEqual(TEXT("A named row never matches another delivery"),
        Name(ELDDemoTargetMode::Self, {Wall, Fire}), FString());
    TestEqual(TEXT("The row asking more copies wins, whatever its delivery"),
        Name(ELDDemoTargetMode::GroundPoint, {Gravity, Fire, Gravity}), FString(TEXT("recipe_singularity")));
    TestEqual(TEXT("Extra cards do not stop a match"),
        Name(ELDDemoTargetMode::GroundPoint, {Wall, Fire, Gravity, Wall}), FString(TEXT("recipe_firewall")));
    // A row naming an element counts only the copies installed with it (留痕: fire and water are two different cards here).
    const FName Mark(TEXT("build_ice"));
    const TArray<FLDDemoRecipeDefinition> Marks{
        Recipe(TEXT("recipe_fire_and_water"), true, ELDDemoTargetMode::GroundPoint,
            {{Mark, 1, ELDDemoElement::Fire}, {Mark, 1, ELDDemoElement::Water}}),
        Recipe(TEXT("recipe_black_hole"), true, ELDDemoTargetMode::GroundPoint, {{Gravity, 1}, {Mark, 1, ELDDemoElement::Fire}}),
    };
    const auto Marked = [&Marks](TArray<FName> Installed, TArray<ELDDemoElement> Elements)
    {
        const FLDDemoRecipeDefinition* Match = LDSkillCraft::MatchRecipe(Marks, ELDDemoTargetMode::GroundPoint, Installed, Elements);
        return Match ? Match->Id : FString();
    };
    TestEqual(TEXT("A fire copy completes the fire row"), Marked({Gravity, Mark}, {ELDDemoElement::None, ELDDemoElement::Fire}),
        FString(TEXT("recipe_black_hole")));
    TestEqual(TEXT("A water copy does not"), Marked({Gravity, Mark}, {ELDDemoElement::None, ELDDemoElement::Water}), FString());
    TestEqual(TEXT("Two fire copies are not fire and water"), Marked({Mark, Mark}, {ELDDemoElement::Fire, ELDDemoElement::Fire}), FString());
    TestEqual(TEXT("A fire and a water copy complete the two-element row"),
        Marked({Mark, Mark}, {ELDDemoElement::Water, ELDDemoElement::Fire}), FString(TEXT("recipe_fire_and_water")));
    TestEqual(TEXT("Without elements an element row never matches"), Marked({Gravity, Mark}, {}), FString());
    return true;
}

// The generic passive reads a release's composed delivery: delivery_amp only on its delivery; copies and cards add their
// deltas, so the result does not depend on their order.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftPassivesTest, "Lockdown.Rules.SkillCraft.Passives",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftPassivesTest::RunTest(const FString& Parameters)
{
    using LDSkillCraftTestDetail::Row;
    using LDSkillCraftTestDetail::Find;
    using LDSkillCraftTestDetail::FindLike;
    FLDDemoEffectDefinition Ground = Row(ELDDemoEffectOp::DeliveryAmp);
    Ground.DeliveryMask = uint8(1u << uint8(ELDDemoTargetMode::GroundPoint));
    Ground.SecondaryRatioBp = 2000;
    Ground.CostRatioBp = 5000;
    FLDDemoEffectDefinition Flight = Row(ELDDemoEffectOp::DeliveryAmp);
    Flight.DeliveryMask = uint8(1u << uint8(ELDDemoTargetMode::DirectionProjectile));
    Flight.MultiplierBp = 2500;
    FLDDemoEffectDefinition Any = Row(ELDDemoEffectOp::DeliveryAmp);
    Any.DeliveryMask = MAX_uint8;
    Any.RatioBp = 1000;

    FLDSkillPassiveTerms Terms;
    TestFalse(TEXT("A flight passive does not reach a ground skill"), LDSkillCraft::AddPassive(ELDDemoTargetMode::GroundPoint, Flight, Terms));
    TestFalse(TEXT("Another operation is no passive"), LDSkillCraft::AddPassive(ELDDemoTargetMode::GroundPoint, Row(ELDDemoEffectOp::Reshape), Terms));
    for (const FLDDemoEffectDefinition* Effect : {&Ground, &Any, &Ground})
    {
        TestTrue(TEXT("The ground skill takes its passives"), LDSkillCraft::AddPassive(ELDDemoTargetMode::GroundPoint, *Effect, Terms));
    }
    FLDSkillPassiveTerms Reversed;
    for (const FLDDemoEffectDefinition* Effect : {&Any, &Ground, &Ground})
    {
        LDSkillCraft::AddPassive(ELDDemoTargetMode::GroundPoint, *Effect, Reversed);
    }
    TestTrue(TEXT("Copies add and the order does not matter"), Terms.AreaBp == 1000 && Terms.ReachBp == 4000 && Terms.LifeBp == 10000
        && Reversed.AreaBp == Terms.AreaBp && Reversed.ReachBp == Terms.ReachBp && Reversed.LifeBp == Terms.LifeBp);

    FLDDemoTargetDefinition Target;
    Target.Mode = ELDDemoTargetMode::GroundPoint;
    Target.RangeCm = {600, 1};
    FLDDemoAbilityValues Values;
    FLDDemoEffectDefinition Zone = Row(ELDDemoEffectOp::Zone);
    Zone.DurationMs = 2000;
    Zone.IntervalMs = 500;
    Zone.Count = 4;
    FLDDemoEffectDefinition Push = Row(ELDDemoEffectOp::Knockback);
    Push.DistanceCm = {180, 1};
    FLDDemoEffectDefinition Stun = Row(ELDDemoEffectOp::Stun);
    Stun.DurationMs = 600;
    FLDDemoEffectDefinition Shield = Row(ELDDemoEffectOp::Shield);
    Shield.BaseP2 = 7000;
    Shield.APRatioBp = 2500;
    Values.Effects = {Zone, Push, Stun, Shield};
    TOptional<FLDDemoEffectDefinition> Pull = Row(ELDDemoEffectOp::Pull);
    Pull->DistanceCm = {220, 1};
    LDSkillCraft::ApplyPassives(Terms, Target, Values, Pull);
    const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
    TestEqual(TEXT("A ground skill casts farther"), Cm(Target.RangeCm), 840.);
    const FLDDemoEffectDefinition* Lived = Find(Values, ELDDemoEffectOp::Zone);
    TestTrue(TEXT("The zone lives longer and pulses at its own interval"),
        Lived && Lived->DurationMs == 4000 && Lived->Count == 8 && Lived->IntervalMs == 500);
    TestTrue(TEXT("A delivery passive leaves knockback, pull, stun and shield alone"),
        Cm(Find(Values, ELDDemoEffectOp::Knockback)->DistanceCm) == 180. && Cm(Pull->DistanceCm) == 220.
        && Find(Values, ELDDemoEffectOp::Stun)->DurationMs == 600 && Find(Values, ELDDemoEffectOp::Shield)->BaseP2 == 7000);

    FLDSkillPassiveTerms Bolt;
    TestTrue(TEXT("A flight passive reaches a flight"), LDSkillCraft::AddPassive(ELDDemoTargetMode::DirectionProjectile, Flight, Bolt));
    FLDDemoTargetDefinition Flying;
    Flying.Mode = ELDDemoTargetMode::DirectionProjectile;
    Flying.ProjectileSpeedCmPerSec = {1600, 1};
    FLDDemoAbilityValues None;
    TOptional<FLDDemoEffectDefinition> NoPull;
    LDSkillCraft::ApplyPassives(Bolt, Flying, None, NoPull);
    TestEqual(TEXT("The flight is faster"), Cm(Flying.ProjectileSpeedCmPerSec), 2000.);
    FLDDemoTargetDefinition Self;
    Self.Mode = ELDDemoTargetMode::Self;
    Self.RangeCm = {0, 1};
    LDSkillCraft::ApplyPassives(Terms, Self, None, NoPull);
    TestEqual(TEXT("A self skill has no cast range to grow"), Self.RangeCm.Numerator, int64(0));
    return true;
}

// Event safety: the momentum a release's cards and payload return (momentum_gain and momentum_steal riders, skill hit
// momentum, reaction momentum, haste momentum) adds up to at most its compiled cost, so a skill and passive set holding every
// refund card nets no momentum from its own paid release, however many bodies, hits and reactions it reaches.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftRefundBoundTest, "Lockdown.Rules.SkillCraft.RefundBound",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftRefundBoundTest::RunTest(const FString& Parameters)
{
    const int64 CostP2 = 3000;
    // Per hit: momentum_gain 6, skill_hit_momentum 5, haste_momentum 3; per body: a steal of 8; per reaction: 4.
    const int64 PerHit[] = {600, 500, 300};
    for (const bool bPaid : {true, false})
    {
        int64 Refunded = 0;
        for (int32 Body = 0; Body < 5; ++Body)
        {
            for (int32 Hit = 0; Hit < 6; ++Hit)
            {
                for (const int64 Grant : PerHit) { Refunded += LDSkillCraft::RefundRoom(CostP2, Refunded, Grant); }
                Refunded += LDSkillCraft::RefundRoom(CostP2, Refunded, 400);
            }
            Refunded += LDSkillCraft::RefundRoom(CostP2, Refunded, 800);
        }
        const int64 Paid = bPaid ? CostP2 : 0;
        TestTrue(TEXT("The refunds of one release stop at its cost"), Refunded == CostP2);
        TestTrue(TEXT("A paid release nets no momentum; one paid in health at most its cost"), Refunded - Paid <= CostP2 - Paid);
    }
    TestEqual(TEXT("A spent cap grants nothing"), LDSkillCraft::RefundRoom(3000, 3000, 500), int64(0));
    TestEqual(TEXT("No room is never negative"), LDSkillCraft::RefundRoom(3000, 3500, 500), int64(0));
    TestEqual(TEXT("A negative grant is no refund"), LDSkillCraft::RefundRoom(3000, 0, -500), int64(0));
    return true;
}

// The build card atoms: each fits only the deliveries that can carry it, copies merge order-free, and the bound health and
// self slow fold into one craft_cost row of the host.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftAtomsTest, "Lockdown.Rules.SkillCraft.Atoms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftAtomsTest::RunTest(const FString& Parameters)
{
    using LDSkillCraftTestDetail::Row;
    using LDSkillCraftTestDetail::Find;
    using LDSkillCraftTestDetail::FindLike;
    const auto Card = [](TArray<FLDDemoEffectDefinition> Effects)
    {
        FLDDemoCardDefinition Out;
        Out.Form = ELDCardForm::Build;
        Out.Effects = MoveTemp(Effects);
        return Out;
    };
    const ELDDemoTargetMode Ground = ELDDemoTargetMode::GroundPoint, Flight = ELDDemoTargetMode::DirectionProjectile,
        Unit = ELDDemoTargetMode::Unit, Self = ELDDemoTargetMode::Self;
    FLDDemoEffectDefinition Damage = Row(ELDDemoEffectOp::Damage);
    Damage.BaseP2 = 1000;
    const FLDDemoCardDefinition Swap = Card({Damage, Row(ELDDemoEffectOp::Swap)});
    TestTrue(TEXT("A unit or a flight swaps with the body it strikes"), LDSkillCraft::Fits(Unit, Swap) && LDSkillCraft::Fits(Flight, Swap));
    TestFalse(TEXT("An area has no single body to swap with"), LDSkillCraft::Fits(Ground, Swap) || LDSkillCraft::Fits(Self, Swap));
    FLDDemoEffectDefinition Chain = Row(ELDDemoEffectOp::ChainBounce);
    Chain.Count = 2;
    Chain.RadiusCm = {350, 1};
    Chain.RatioBp = 7000;
    Chain.IntervalMs = 150;
    TestTrue(TEXT("A unit or a flight starts a chain"), LDSkillCraft::Fits(Unit, Card({Chain})) && LDSkillCraft::Fits(Flight, Card({Chain}))
        && !LDSkillCraft::Fits(Ground, Card({Chain})));
    FLDDemoEffectDefinition Pierce = Row(ELDDemoEffectOp::ProjectilePierce);
    Pierce.Count = 1;
    Pierce.MultiplierBp = 6000;
    // Rule 1: a body the skill knocks pierces too, so the pierce fits every delivery (the card requires the flies term).
    TestTrue(TEXT("A flight or a knocked body pierces"), LDSkillCraft::Fits(Flight, Card({Pierce})) && LDSkillCraft::Fits(Unit, Card({Pierce})));
    FLDDemoEffectDefinition Dash = Row(ELDDemoEffectOp::Dash);
    Dash.DistanceCm = {300, 1};
    Dash.DurationMs = 200;
    FLDDemoEffectDefinition Guard = Row(ELDDemoEffectOp::SelfBuff);
    Guard.RatioBp = 3000;
    Guard.DurationMs = 2000;
    FLDDemoEffectDefinition Share = Row(ELDDemoEffectOp::HpDamage);
    Share.MaxHPRatioBp = 500;
    Share.LimitP2 = 10000;
    for (const ELDDemoTargetMode Mode : {Ground, Flight, Unit, Self})
    {
        TestTrue(TEXT("A forward dash, a cleanse, a damage cut and a health share ride every delivery"),
            LDSkillCraft::Fits(Mode, Card({Dash, Row(ELDDemoEffectOp::Cleanse), Guard, Share})));
    }
    FLDDemoEffectDefinition Amp = Row(ELDDemoEffectOp::DeliveryAmp);
    Amp.DeliveryMask = uint8(1u << uint8(Flight));
    Amp.MultiplierBp = 5000;
    TestTrue(TEXT("A build card's delivery_amp fits only the delivery it names"),
        LDSkillCraft::Fits(Flight, Card({Amp})) && !LDSkillCraft::Fits(Ground, Card({Amp})));

    // Copies merge order-free.
    FLDDemoEffectDefinition Guard2 = Guard;
    Guard2.RatioBp = 5000;
    Guard2.DurationMs = 1000;
    FLDDemoEffectDefinition Chain2 = Chain;
    Chain2.Count = 1;
    Chain2.RadiusCm = {400, 1};
    Chain2.IntervalMs = 100;
    FLDDemoEffectDefinition Bound = Row(ELDDemoEffectOp::CraftCost);
    Bound.RatioBp = 500;
    Bound.SecondaryRatioBp = 2000;
    Bound.SecondaryDurationMs = 1000;
    FLDDemoEffectDefinition Bound2 = Bound;
    Bound2.RatioBp = 300;
    Bound2.SecondaryRatioBp = 4000;
    Bound2.BaseP2 = 500;
    FString Error;
    FLDDemoAbilityValues Forward, Backward;
    int64 ForwardWindup = 0, BackwardWindup = 0;
    const TArray<TArray<FLDDemoEffectDefinition>> Copies = {{Dash, Guard, Chain, Share, Bound}, {Dash, Guard2, Chain2, Share, Bound2}};
    TestTrue(TEXT("The atoms compose"), LDSkillCraft::AddCopy(Unit, Copies[0], Forward, ForwardWindup, Error)
        && LDSkillCraft::AddCopy(Unit, Copies[1], Forward, ForwardWindup, Error)
        && LDSkillCraft::AddCopy(Unit, Copies[1], Backward, BackwardWindup, Error)
        && LDSkillCraft::AddCopy(Unit, Copies[0], Backward, BackwardWindup, Error));
    for (const FLDDemoAbilityValues* Values : {&Forward, &Backward})
    {
        const FLDDemoEffectDefinition* D = Find(*Values, ELDDemoEffectOp::Dash);
        const FLDDemoEffectDefinition* G = Find(*Values, ELDDemoEffectOp::SelfBuff);
        const FLDDemoEffectDefinition* C = Find(*Values, ELDDemoEffectOp::ChainBounce);
        const FLDDemoEffectDefinition* S = Find(*Values, ELDDemoEffectOp::HpDamage);
        const FLDDemoEffectDefinition* B = Find(*Values, ELDDemoEffectOp::CraftCost);
        TestTrue(TEXT("Dash distances add"), D && D->DistanceCm.Numerator == 600 * D->DistanceCm.Denominator && D->DurationMs == 200);
        TestTrue(TEXT("The strongest damage cut, durations add"), G && G->RatioBp == 5000 && G->DurationMs == 3000);
        TestTrue(TEXT("Bounces add at the largest radius and the shortest interval"), C && C->Count == 3
            && C->RadiusCm.Numerator == 400 * C->RadiusCm.Denominator && C->IntervalMs == 100 && C->RatioBp == 7000);
        TestTrue(TEXT("Health shares and their monster cap add"), S && S->MaxHPRatioBp == 1000 && S->LimitP2 == 20000);
        TestTrue(TEXT("Bound health adds, the strongest self slow, slow durations add"), B && B->RatioBp == 800
            && B->SecondaryRatioBp == 4000 && B->SecondaryDurationMs == 2000);
        TestEqual(TEXT("The bound momentum still joins the host's cost"), Values->MomentumCostP2, int64(500));
    }
    // 上头 twice: every stat's package adds, the received share too.
    FLDDemoEffectDefinition Top = Row(ELDDemoEffectOp::SelfBuff);
    Top.DurationMs = 4000;
    Top.ByStat.SetNum(5);
    Top.ByStat[0].ReceiveBp = 3000;
    FLDDemoStatBonus& Strength = Top.ByStat[2].Stats.AddDefaulted_GetRef();
    Strength.Stat = ELDDemoBonusStat::ADBonusRatio;
    Strength.Amount = 3000;
    FLDDemoAbilityValues Twice;
    int64 TwiceWindup = 0;
    const FLDDemoEffectDefinition* T = nullptr;
    TestTrue(TEXT("Two 上头 compose"), LDSkillCraft::AddCopy(Self, {Top}, Twice, TwiceWindup, Error)
        && LDSkillCraft::AddCopy(Self, {Top}, Twice, TwiceWindup, Error) && (T = Find(Twice, ELDDemoEffectOp::SelfBuff)) != nullptr);
    TestTrue(TEXT("Their packages add per stat"), T && T->ByStat.Num() == 5 && T->ByStat[0].ReceiveBp == 6000
        && T->ByStat[2].Stats.Num() == 1 && T->ByStat[2].Stats[0].Amount == 6000 && T->DurationMs == 4000);
    FLDDemoAbilityValues Whole;
    int64 WholeWindup = 0;
    FLDDemoEffectDefinition Ruin = Bound;
    Ruin.RatioBp = 6000;
    const FLDDemoEffectDefinition* R = nullptr;
    TestTrue(TEXT("Stacked bound health is held at 90% of max health instead of refusing the copy"),
        LDSkillCraft::AddCopy(Self, {Top, Ruin}, Whole, WholeWindup, Error) && LDSkillCraft::AddCopy(Self, {Top, Ruin}, Whole, WholeWindup, Error)
        && (R = Find(Whole, ELDDemoEffectOp::CraftCost)) != nullptr && R->RatioBp == LDSkillCraft::MaxCastHealthBp);

    const FLDDemoCardDefinition Pact = Card({Ruin});
    const TArray<const FLDDemoCardDefinition*> OnePact = {&Pact}, TwoPacts = {&Pact, &Pact};
    FLDDemoAbilityValues Blank;
    int64 BlankCost = 0;
    TestTrue(TEXT("One copy of bound health installs"), LDSkillCraft::Castable(Blank, OnePact, 10000, BlankCost));
    TestTrue(TEXT("Two copies install too (the release holds the health)"), LDSkillCraft::Castable(Blank, TwoPacts, 10000, BlankCost));

    // hp_damage: 5% of 2000 max HP and 10% of 800 current HP; a monster takes at most the cap.
    TestEqual(TEXT("A contender takes both shares"), LDSkillCraft::PercentHealthP2(200000, 80000, 500, 1000, true, 5000), int64(18000));
    TestEqual(TEXT("A monster takes at most the cap"), LDSkillCraft::PercentHealthP2(200000, 80000, 500, 1000, false, 5000), int64(5000));
    TestEqual(TEXT("No share is no damage"), LDSkillCraft::PercentHealthP2(200000, 80000, 0, 0, true, 5000), int64(0));

    // stat_scale reads the caster's projected stat in points x 100.
    FLDProjectedAttributes Final;
    Final.APP2 = 30000;
    Final.MaxHPP2 = 200000;
    Final.CritChanceBp = 2500;
    Final.MoveSpeedCmPerSec = {700, 2};
    TestEqual(TEXT("Move speed counts 1 cm/s as a point"), LDSkillCraft::ScaleStatP2(Final, ELDSkillScaleStat::MoveSpeed), int64(35000));
    TestEqual(TEXT("Crit chance counts 1% as a point"), LDSkillCraft::ScaleStatP2(Final, ELDSkillScaleStat::CritChance), int64(2500));
    TestEqual(TEXT("A flat term adds stat x ratio"), LDSkillCraft::ShareP2(LDSkillCraft::ScaleStatP2(Final, ELDSkillScaleStat::AP), 5000),
        int64(15000));
    TestEqual(TEXT("300 AP at 0.001 grows an area 30%"), LDSkillCraft::ScaleDeltaBp(30000, 10), int64(3000));
    TestEqual(TEXT("A ratio term stops at +100% per copy"), LDSkillCraft::ScaleDeltaBp(200000, 100), int64(10000));
    TestEqual(TEXT("No stat grows nothing"), LDSkillCraft::ScaleDeltaBp(0, 100), int64(0));
    return true;
}

// Crowd protection rules: forced displacement diminishes in a shared window and ends in a steady window; hard control has a
// rolling budget whose overflow is cut and followed by immunity.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftCrowdProtectionTest, "Lockdown.Rules.SkillCraft.CrowdProtection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftCrowdProtectionTest::RunTest(const FString& Parameters)
{
    FLDDisplacementChain Chain;
    TestEqual(TEXT("The first push keeps all of it"), LDCombatControl::DiminishDisplacement(Chain, 0, 200), int64(10000));
    TestEqual(TEXT("The second in the window keeps 65%"), LDCombatControl::DiminishDisplacement(Chain, 300, 500), int64(6500));
    TestEqual(TEXT("The third keeps 35%"), LDCombatControl::DiminishDisplacement(Chain, 600, 800), int64(3500));
    TestEqual(TEXT("After the third the body stands steady for 1 s"), Chain.SteadyUntilMs, int64(1800));
    TestEqual(TEXT("A steady body is not moved"), LDCombatControl::DiminishDisplacement(Chain, 1000, 1200), int64(0));
    TestEqual(TEXT("After the steady window a new window starts at full"), LDCombatControl::DiminishDisplacement(Chain, 1900, 2000), int64(10000));
    TestEqual(TEXT("A push after the window closes is full again"), LDCombatControl::DiminishDisplacement(Chain, 4100, 4200), int64(10000));

    // One release is one link: its extra projectiles, rebounds and transfers keep the first push's share.
    FLDDisplacementChain Cast;
    const TSharedPtr<FLDCombatCastLedger> ReleaseA = MakeShared<FLDCombatCastLedger>(), ReleaseB = MakeShared<FLDCombatCastLedger>();
    for (int64 At : {0, 100, 200, 300, 400})
    {
        TestEqual(TEXT("Every push of one release keeps the full share"),
            LDCombatControl::DiminishDisplacement(Cast, At, At + 200, ReleaseA), int64(10000));
    }
    TestEqual(TEXT("One release never steadies its own target"), Cast.SteadyUntilMs, int64(0));
    TestEqual(TEXT("A second release is the second link"), LDCombatControl::DiminishDisplacement(Cast, 700, 900, ReleaseB), int64(6500));
    // Interleaved releases: A, B, then A again is still two links.
    FLDDisplacementChain Mixed;
    TestEqual(TEXT("A's first push is the first link"), LDCombatControl::DiminishDisplacement(Mixed, 0, 200, ReleaseA), int64(10000));
    TestEqual(TEXT("B's push is the second link"), LDCombatControl::DiminishDisplacement(Mixed, 100, 300, ReleaseB), int64(6500));
    TestEqual(TEXT("A's next projectile keeps A's share"), LDCombatControl::DiminishDisplacement(Mixed, 200, 400, ReleaseA), int64(10000));
    TestEqual(TEXT("Two releases never steady the target"), Mixed.SteadyUntilMs, int64(0));
    // A, B and C steady the target; A's next projectile inside the steady window moves it no more.
    FLDDisplacementChain Steadied;
    const TSharedPtr<FLDCombatCastLedger> ReleaseC = MakeShared<FLDCombatCastLedger>();
    LDCombatControl::DiminishDisplacement(Steadied, 0, 200, ReleaseA);
    LDCombatControl::DiminishDisplacement(Steadied, 300, 500, ReleaseB);
    LDCombatControl::DiminishDisplacement(Steadied, 600, 800, ReleaseC);
    TestEqual(TEXT("Three releases steady the target"), Steadied.SteadyUntilMs, int64(1800));
    TestEqual(TEXT("A remembered release does not move a steady body"),
        LDCombatControl::DiminishDisplacement(Steadied, 1000, 1200, ReleaseA), int64(0));
    // A freed ledger never matches a later release.
    FLDDisplacementChain Freed;
    {
        const TSharedPtr<FLDCombatCastLedger> Gone = MakeShared<FLDCombatCastLedger>();
        LDCombatControl::DiminishDisplacement(Freed, 0, 200, Gone);
    }
    TestTrue(TEXT("A freed release is forgotten"), Freed.Releases.Num() == 1 && !Freed.Releases[0].Ledger.IsValid());

    FLDHardControlBudget Budget;
    TestEqual(TEXT("A control inside the budget lands whole"), LDCombatControl::BudgetHardControl(Budget, 0, 2000), int64(2000));
    TestEqual(TEXT("The one crossing the budget is cut to what is left"), LDCombatControl::BudgetHardControl(Budget, 100, 1200), int64(500));
    TestEqual(TEXT("then the body is immune for 1.5 s after it"), Budget.ImmuneUntilMs, int64(2100));
    TestEqual(TEXT("An immune body takes no hard control"), LDCombatControl::BudgetHardControl(Budget, 2000, 1000), int64(0));
    TestEqual(TEXT("Past the window the budget is free again"), LDCombatControl::BudgetHardControl(Budget, 8000, 1000), int64(1000));
    return true;
}

// Build card host terms: a card's requirements come from its blank or any card on the skill (itself included); copies and
// cards of one kind stack (product decision 2026-12: no exclusive key).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftRequiresTest, "Lockdown.Rules.SkillCraft.Requires",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftRequiresTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    const ELDDemoTargetMode Ground = ELDDemoTargetMode::GroundPoint;
    const auto Bit = [](ELDSkillClause Clause) { return uint16(1u << uint8(Clause)); };
    const auto MakeCard = [](TArray<FLDDemoEffectDefinition> Effects, uint16 Requires)
    {
        FLDDemoCardDefinition Out;
        Out.Form = ELDCardForm::Build;
        Out.Effects = MoveTemp(Effects);
        Out.RequiresMask = Requires;
        return Out;
    };
    const FLDDemoAbilityValues Face = Blank();
    TestEqual(TEXT("A blank provides damage"), LDSkillCraft::Clauses(Ground, Face.Effects), Bit(ELDSkillClause::Damage));
    TestTrue(TEXT("A flight provides the projectile term"),
        (LDSkillCraft::Clauses(ELDDemoTargetMode::DirectionProjectile, {}) & Bit(ELDSkillClause::Projectile)) != 0);
    const FLDDemoCardDefinition Amp = MakeCard({Row(ELDDemoEffectOp::Wet)}, Bit(ELDSkillClause::Displace));
    const FLDDemoCardDefinition Push = MakeCard(Heavy(), 0);
    const FLDDemoCardDefinition Hybrid = MakeCard(Heavy(), Bit(ELDSkillClause::Displace));
    const FLDDemoCardDefinition OnDamage = MakeCard({Row(ELDDemoEffectOp::Wet)}, Bit(ELDSkillClause::Damage));
    int32 Offending = INDEX_NONE;
    TestFalse(TEXT("A modifier without its term is refused"), LDSkillCraft::Legal(Ground, Face, {&Amp}, Offending));
    TestEqual(TEXT("and named"), Offending, 0);
    TestTrue(TEXT("Another card provides the term"), LDSkillCraft::Legal(Ground, Face, {&Push, &Amp}, Offending));
    TestTrue(TEXT("A hybrid card provides its own term"), LDSkillCraft::Legal(Ground, Face, {&Hybrid}, Offending));
    TestTrue(TEXT("The blank's terms count"), LDSkillCraft::Legal(Ground, Face, {&OnDamage}, Offending));
    const FLDDemoCardDefinition Pay = MakeCard(Frost(), 0), Other = MakeCard(Blaze(), 0);
    TestTrue(TEXT("Two cards of one kind share a skill"), LDSkillCraft::Legal(Ground, Face, {&Pay, &Other}, Offending));
    TestTrue(TEXT("Copies of one card stack"), LDSkillCraft::Legal(Ground, Face, {&Pay, &Pay, &Pay}, Offending)
        && Offending == INDEX_NONE);
    // double_stall keeps one more of whatever the skill leaves on the field: a ground mark counts as well as a creation.
    const FLDDemoCardDefinition Stall = MakeCard({Row(ELDDemoEffectOp::DoubleStall)}, Bit(ELDSkillClause::Zone));
    const FLDDemoCardDefinition Mark = MakeCard({Row(ELDDemoEffectOp::GroundMark)}, 0);
    const FLDDemoCardDefinition Sack = MakeCard({Row(ELDDemoEffectOp::Bag)}, 0);
    TestFalse(TEXT("A field keeper needs something left on the field"), LDSkillCraft::Legal(Ground, Face, {&Stall}, Offending));
    TestTrue(TEXT("A ground mark is left on the field"), LDSkillCraft::Legal(Ground, Face, {&Mark, &Stall}, Offending));
    TestTrue(TEXT("A creation is left on the field"), LDSkillCraft::Legal(Ground, Face, {&Sack, &Stall}, Offending));
    // A leap is its caster's own move as a dash is (a shove rides it), and a ground mark gives the element term.
    const FLDDemoCardDefinition Leap = MakeCard({Row(ELDDemoEffectOp::Leap)}, 0);
    const FLDDemoCardDefinition Shove = MakeCard({Row(ELDDemoEffectOp::BulkShove)}, Bit(ELDSkillClause::SelfMove));
    TestFalse(TEXT("A shove needs its caster's own move"), LDSkillCraft::Legal(Ground, Face, {&Shove}, Offending));
    TestTrue(TEXT("A leap is its caster's own move"), LDSkillCraft::Legal(Ground, Face, {&Leap, &Shove}, Offending));
    TestTrue(TEXT("A ground mark gives the element term"), (LDSkillCraft::Clauses(Ground, Mark.Effects) & Bit(ELDSkillClause::Element)) != 0);
    return true;
}

// 战术专精 (a slot's toggle, the former 非攻击) through the real release-terms compiler: it replaces the slot's table. Every direct
// damage (damage, zone_damage, hp_damage, bleed) is zeroed while burn, rot, the elements and the other payloads stay; the momentum
// pays SKILL.NonAttackCostRatio and the cooldown SKILL.NonAttackCooldownRatio; shields and heals, areas, push and pull distances
// and the creations' health grow by SKILL.NonAttackGainRatio on every delivery, and no cast range, flight speed or self_buff
// changes. The install rules read the slot: a card requiring damage is not legal there, and its cost share is what Castable checks.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftNonAttackTest, "Lockdown.Rules.SkillCraft.NonAttack",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftNonAttackTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoNonAttackParameters& P = Content->Get().Parameters.NonAttack;
    if (!TestTrue(TEXT("The approved table halves the cost, cuts the cooldown and grows the gains"), P.CostBp == 5000
        && P.CooldownBp == 7000 && P.GainBp == 4500))
    { return false; }
    const uint8 Level = 3;
    FString Error;
    const auto Compile = [&](FName Active, std::initializer_list<FName> Cards, bool bNonAttack, FLDCombatActiveTerms& Terms)
    {
        const FLDDemoAbilityDefinition* Host = nullptr;
        if (!Content->FindAbilityByName(Active, Host, Error) || !Host) { return false; }
        const FLDDemoAbilityValues* Base = Content->FindValues(*Host, Level);
        if (!Base) { return false; }
        FLDAttributeProjection Projection;
        uint16 Serial = 1;
        for (const FName Id : Cards)
        {
            FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = Id;
            Term.Serial = Serial++;
            Term.TargetKind = ELDCardTargetKind::Skill;
            Term.Active = Active;
            Term.Level = Level;
        }
        if (bNonAttack) { Projection.NonAttackActives.Add(Active); }
        Terms = FLDCombatActiveTerms();
        Terms.Target = Host->Target;
        Terms.WindupMs = Host->WindupMs;
        Terms.Values = *Base;
        FLDCombatSourceRef Source;
        Source.Kind = ELDCombatSourceKind::Learned;
        Source.DefinitionId = Active;
        return LDCombatSourceRules::CompileCardActive(Projection, Source, Content.Get(), Terms, Error);
    };
    const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / Value.Denominator : 0.; };
    const auto Grown = [](double Value, int64 Bp) { return Value * (10000 + Bp) / 10000.; };
    const auto Shared = [](int64 Cost, int64 Bp) { return Cost / 10000 * Bp + (Cost % 10000 * Bp + 9999) / 10000; };
    const auto NoDirectDamage = [](const FLDDemoAbilityValues& Values)
    {
        return !Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
        {
            const ELDDemoEffectOp Op = Effect.GetOp();
            const bool bDirect = Op == ELDDemoEffectOp::Damage || Op == ELDDemoEffectOp::ZoneDamage || Op == ELDDemoEffectOp::HpDamage
                || Op == ELDDemoEffectOp::Bleed;
            return bDirect && (Effect.BaseP2 != 0 || Effect.ADRatioBp != 0 || Effect.APRatioBp != 0 || Effect.MaxHPRatioBp != 0
                || Effect.ResistRatioBp != 0 || Effect.RatioBp != 0);
        });
    };
    const auto Count = [](const FLDDemoAbilityValues& Values, ELDDemoEffectOp Op)
    {
        const FLDDemoEffectDefinition* Row = Find(Values, Op);
        return Row ? Row->Count : -1;
    };

    // 投掷 with every kind of direct damage and the damage over time that stays.
    const FName QGround(TEXT("craft_q_ground")), QDirectional(TEXT("craft_q_directional")), QTargeted(TEXT("craft_q_targeted")),
        QSelf(TEXT("craft_q_self"));
    const std::initializer_list<FName> GroundCards = {FName(TEXT("build_blaze")), FName(TEXT("build_rot")), FName(TEXT("build_tonnage"))};
    FLDCombatActiveTerms Attack, Support;
    if (!TestTrue(TEXT("The ground skill compiles both ways"), Compile(QGround, GroundCards, false, Attack)
        && Compile(QGround, GroundCards, true, Support))) { AddError(Error); return false; }
    TestFalse(TEXT("The attacking skill deals direct damage"), NoDirectDamage(Attack.Values));
    TestTrue(TEXT("非攻击 zeroes damage, zone damage and max-HP damage"), NoDirectDamage(Support.Values));
    TestEqual(TEXT("The burn stays"), Count(Support.Values, ELDDemoEffectOp::Burn), Count(Attack.Values, ELDDemoEffectOp::Burn));
    TestNotNull(TEXT("The rot stays"), Find(Support.Values, ELDDemoEffectOp::Rot));
    TestNotNull(TEXT("The impact still lands"), Find(Support.Values, ELDDemoEffectOp::GroundImpact));
    TestEqual(TEXT("The cooldown keeps its share"), Support.Values.CooldownMs, Shared(Attack.Values.CooldownMs, P.CooldownBp));
    TestEqual(TEXT("The windup never changes"), Support.WindupMs, Attack.WindupMs);
    TestEqual(TEXT("The momentum pays its share"), Support.Values.MomentumCostP2, Shared(Attack.Values.MomentumCostP2, P.CostBp));
    const FLDDemoEffectDefinition* AttackImpact = Find(Attack.Values, ELDDemoEffectOp::GroundImpact);
    const FLDDemoEffectDefinition* SupportImpact = Find(Support.Values, ELDDemoEffectOp::GroundImpact);
    // Review1-A: 区域面积 +45% grows the covered ground, so a circle's radius grows by sqrt(1.45) (1.2042 at bp precision).
    const int64 RadiusBp = LDSkillCraft::RadiusDeltaBp(P.GainBp);
    TestEqual(TEXT("A +45% area is a x1.2042 radius"), RadiusBp, int64(2042));
    TestTrue(TEXT("投掷 grows its area by 45% (its radius by the root)"), AttackImpact && SupportImpact
        && FMath::IsNearlyEqual(Cm(SupportImpact->RadiusCm), Grown(Cm(AttackImpact->RadiusCm), RadiusBp), 0.01)
        && FMath::IsNearlyEqual(FMath::Square(Cm(SupportImpact->RadiusCm) / Cm(AttackImpact->RadiusCm)), 1. + P.GainBp / 10000., 0.001)
        && FMath::IsNearlyEqual(Cm(SupportImpact->DistanceCm), Grown(Cm(AttackImpact->DistanceCm), RadiusBp), 0.01));
    TestTrue(TEXT("投掷 keeps its cast range"), FMath::IsNearlyEqual(Cm(Support.Target.RangeCm), Cm(Attack.Target.RangeCm), 0.01));

    // 锁定 and 方向: neither the cast range nor a flight's speed changes; a push goes farther.
    const std::initializer_list<FName> BlazeOnly = {FName(TEXT("build_blaze"))};
    if (!TestTrue(TEXT("The unit skill compiles both ways"), Compile(QTargeted, BlazeOnly, false, Attack) && Compile(QTargeted, BlazeOnly, true, Support)))
    { AddError(Error); return false; }
    TestTrue(TEXT("锁定 keeps its reach"), FMath::IsNearlyEqual(Cm(Support.Target.RangeCm), Cm(Attack.Target.RangeCm), 0.01));
    TestEqual(TEXT("锁定 keeps its burn"), Count(Support.Values, ELDDemoEffectOp::Burn), Count(Attack.Values, ELDDemoEffectOp::Burn));
    if (!TestTrue(TEXT("The flight compiles both ways"), Compile(QDirectional, BlazeOnly, false, Attack) && Compile(QDirectional, BlazeOnly, true, Support)))
    { AddError(Error); return false; }
    TestTrue(TEXT("方向 keeps its reach"), FMath::IsNearlyEqual(Cm(Support.Target.RangeCm), Cm(Attack.Target.RangeCm), 0.01));
    TestTrue(TEXT("方向 keeps its flight speed"), FMath::IsNearlyEqual(Cm(Support.Target.ProjectileSpeedCmPerSec),
        Cm(Attack.Target.ProjectileSpeedCmPerSec), 0.01));
    // A flight's covered ground is a band along its reach: its width grows by the whole 45%.
    TestTrue(TEXT("方向 widens its band by 45%"), Cm(Attack.Target.ProjectileRadiusCm) > 0.
        && FMath::IsNearlyEqual(Cm(Support.Target.ProjectileRadiusCm), Grown(Cm(Attack.Target.ProjectileRadiusCm), P.GainBp), 0.01)
        && Support.BandAreaBp == 10000 + P.GainBp && Support.AreaBp == 10000 + RadiusBp);
    const std::initializer_list<FName> Heavy = {FName(TEXT("build_heavy"))};
    if (!TestTrue(TEXT("The push compiles both ways"), Compile(QDirectional, Heavy, false, Attack) && Compile(QDirectional, Heavy, true, Support)))
    { AddError(Error); return false; }
    const FLDDemoEffectDefinition* AttackPush = Find(Attack.Values, ELDDemoEffectOp::Knockback);
    const FLDDemoEffectDefinition* SupportPush = Find(Support.Values, ELDDemoEffectOp::Knockback);
    TestTrue(TEXT("战术专精 pushes farther"), AttackPush && SupportPush
        && FMath::IsNearlyEqual(Cm(SupportPush->DistanceCm), Grown(Cm(AttackPush->DistanceCm), P.GainBp), 0.01));
    const std::initializer_list<FName> Wall = {FName(TEXT("build_wall"))};
    if (!TestTrue(TEXT("The wall compiles both ways"), Compile(QGround, Wall, false, Attack) && Compile(QGround, Wall, true, Support)))
    { AddError(Error); return false; }
    const FLDDemoEffectDefinition* AttackBag = Find(Attack.Values, ELDDemoEffectOp::Bag);
    const FLDDemoEffectDefinition* SupportBag = Find(Support.Values, ELDDemoEffectOp::Bag);
    TestTrue(TEXT("战术专精 builds a sturdier wall"), AttackBag && SupportBag && AttackBag->BaseP2 > 0
        && SupportBag->BaseP2 == AttackBag->BaseP2 / 10000 * (10000 + P.GainBp) + AttackBag->BaseP2 % 10000 * (10000 + P.GainBp) / 10000);
    // A wall grows whole (its body and its length): each by the root, so its footprint grows by 45%.
    TestTrue(TEXT("战术专精 grows a wall's footprint by 45%"), AttackBag && SupportBag && Cm(AttackBag->RadiusCm) > 0.
        && FMath::IsNearlyEqual(Cm(SupportBag->RadiusCm), Grown(Cm(AttackBag->RadiusCm), RadiusBp), 0.01)
        && FMath::IsNearlyEqual(Cm(SupportBag->ExtraDistanceCm), Grown(Cm(AttackBag->ExtraDistanceCm), RadiusBp), 0.01));

    // 自身: the shield and the self_buff stats.
    const std::initializer_list<FName> Gains = {FName(TEXT("build_guard")), FName(TEXT("build_pump"))};
    if (!TestTrue(TEXT("The self skill compiles both ways"), Compile(QSelf, Gains, false, Attack) && Compile(QSelf, Gains, true, Support)))
    { AddError(Error); return false; }
    const FLDDemoEffectDefinition* AttackShield = Find(Attack.Values, ELDDemoEffectOp::Shield);
    const FLDDemoEffectDefinition* SupportShield = Find(Support.Values, ELDDemoEffectOp::Shield);
    TestTrue(TEXT("自身 shields more"), AttackShield && SupportShield && AttackShield->BaseP2 > 0
        && SupportShield->BaseP2 == AttackShield->BaseP2 / 10000 * (10000 + P.GainBp) + AttackShield->BaseP2 % 10000 * (10000 + P.GainBp) / 10000);
    const FLDDemoEffectDefinition* AttackBuff = Find(Attack.Values, ELDDemoEffectOp::SelfBuff);
    const FLDDemoEffectDefinition* SupportBuff = Find(Support.Values, ELDDemoEffectOp::SelfBuff);
    TestTrue(TEXT("自身 keeps its self_buff (no longer part of the table)"), AttackBuff && SupportBuff && AttackBuff->ByStat.Num() == 5
        && SupportBuff->ByStat.Num() == 5 && SupportBuff->DurationMs == AttackBuff->DurationMs
        && SupportBuff->ByStat[0].ReceiveBp == AttackBuff->ByStat[0].ReceiveBp
        && SupportBuff->ByStat[4].Stats.Num() == 2 && SupportBuff->ByStat[4].Stats[0].Amount == AttackBuff->ByStat[4].Stats[0].Amount);

    // The install rules read the slot.
    FLDDemoCardDefinition OnDamage;
    OnDamage.Form = ELDCardForm::Build;
    OnDamage.Effects = {Row(ELDDemoEffectOp::Wet)};
    OnDamage.RequiresMask = uint16(1u << uint8(ELDSkillClause::Damage));
    const ELDDemoTargetMode Ground = ELDDemoTargetMode::GroundPoint;
    int32 Offending = INDEX_NONE;
    TestTrue(TEXT("A damage modifier fits an attacking skill"), LDSkillCraft::Legal(Ground, Blank(), {&OnDamage}, Offending));
    TestFalse(TEXT("but not a 非攻击 one"), LDSkillCraft::Legal(Ground, Blank(), {&OnDamage}, Offending, true));
    TestEqual(TEXT("which names it"), Offending, 0);
    TestEqual(TEXT("A 非攻击 skill provides no damage term"),
        LDSkillCraft::Provided(Ground, Blank(), {}, true) & uint16(1u << uint8(ELDSkillClause::Damage)), uint16(0));
    int64 CostP2 = 0;
    TestTrue(TEXT("The install rule pays the same share"), LDSkillCraft::Castable(Blank(), {}, 10000, CostP2, P.CostBp)
        && CostP2 == Shared(Blank().MomentumCostP2, P.CostBp));
    return true;
}

// A passive rule on a build card (element_keep, burn_cap, reaction_factor, reaction_momentum, projectile_flight_amp,
// double_stall) acts for its own skill only; the passive (body) copy acts for every source of its holder.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftHostedPassiveTest, "Lockdown.Rules.SkillCraft.HostedPassive",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftHostedPassiveTest::RunTest(const FString& Parameters)
{
    FLDPassiveEffectRef OnSkill, OnBody;
    OnSkill.TargetKind = ELDCardTargetKind::Skill;
    OnSkill.Active = FName(TEXT("craft_q_ground"));
    OnBody.TargetKind = ELDCardTargetKind::Body;
    const FLDCombatSourceRef Host{ELDCombatSourceKind::Learned, FName(TEXT("craft_q_ground"))};
    const FLDCombatSourceRef Other{ELDCombatSourceKind::Learned, FName(TEXT("craft_w_ground"))};
    const FLDCombatSourceRef Basic{ELDCombatSourceKind::Basic, NAME_None};
    TestTrue(TEXT("A build card's rule acts for its skill"), OnSkill.ActsFor(Host));
    TestFalse(TEXT("not for another skill"), OnSkill.ActsFor(Other));
    TestFalse(TEXT("nor for the basic attack"), OnSkill.ActsFor(Basic));
    TestTrue(TEXT("A passive copy acts for every source"), OnBody.ActsFor(Host) && OnBody.ActsFor(Other) && OnBody.ActsFor(Basic));
    return true;
}

// Several ground layers in one release: each distinct zone card keeps its own zone row (radius, pulses, life, payload);
// copies of one card merge into its layer (radius the largest, life added).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftGroundLayersTest, "Lockdown.Rules.SkillCraft.GroundLayers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftGroundLayersTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    const auto ZoneCard = [](int64 RadiusCm, ELDDemoEffectOp Payload)
    {
        FLDDemoEffectDefinition Zone = Row(ELDDemoEffectOp::Zone);
        Zone.RadiusCm = {RadiusCm, 1};
        Zone.DurationMs = 3000;
        Zone.IntervalMs = 500;
        Zone.Count = 6;
        return TArray<FLDDemoEffectDefinition>{Zone, Row(Payload)};
    };
    FLDDemoAbilityValues Values = Blank();
    int64 WindupMs = 0;
    FString Error;
    const bool bComposed = LDSkillCraft::AddCopy(ELDDemoTargetMode::GroundPoint, ZoneCard(220, ELDDemoEffectOp::ZoneWet), Values, WindupMs, Error, 7)
        && LDSkillCraft::AddCopy(ELDDemoTargetMode::GroundPoint, ZoneCard(180, ELDDemoEffectOp::ZoneWet), Values, WindupMs, Error, 7)
        && LDSkillCraft::AddCopy(ELDDemoTargetMode::GroundPoint, ZoneCard(200, ELDDemoEffectOp::ZoneSlow), Values, WindupMs, Error, 9);
    if (!TestTrue(TEXT("Two zone cards compose: ") + Error, bComposed)) { return false; }
    const auto InLayer = [&Values](ELDDemoEffectOp Op, uint16 Layer)
    {
        return Values.Effects.FindByPredicate([Op, Layer](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Op && Effect.Layer == Layer; });
    };
    const int32 Zones = Algo::CountIf(Values.Effects, [](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == ELDDemoEffectOp::Zone; });
    TestEqual(TEXT("One zone per distinct card"), Zones, 2);
    const FLDDemoEffectDefinition* Puddle = InLayer(ELDDemoEffectOp::Zone, 7);
    TestTrue(TEXT("Copies of one card merge: the largest radius, lives added"), Puddle && Puddle->RadiusCm.Numerator == 220
        && Puddle->RadiusCm.Denominator == 1 && Puddle->DurationMs == 6000 && Puddle->Count == 12);
    const FLDDemoEffectDefinition* Gravity = InLayer(ELDDemoEffectOp::Zone, 9);
    TestTrue(TEXT("The other card keeps its own radius and life"), Gravity && Gravity->RadiusCm.Numerator == 200 && Gravity->DurationMs == 3000);
    TestTrue(TEXT("Each payload stays in its own layer"), InLayer(ELDDemoEffectOp::ZoneWet, 7) && !InLayer(ELDDemoEffectOp::ZoneWet, 9)
        && InLayer(ELDDemoEffectOp::ZoneSlow, 9) && !InLayer(ELDDemoEffectOp::ZoneSlow, 7));
    return true;
}

// Flight shape, path and resistance terms: only a flight carries a shape, a return or wall bounces; a reflecting bag stands
// where a bag does; copies multiply shape factors and steadying zones, add bounces and windows, keep the strongest resistance.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftFlightTermsTest, "Lockdown.Rules.SkillCraft.FlightTerms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftFlightTermsTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    const ELDDemoTargetMode Flight = ELDDemoTargetMode::DirectionProjectile;
    TestTrue(TEXT("A flight's shape rides a flight"), LDSkillCraft::Delivers(Flight, ELDDemoEffectOp::Flight));
    TestFalse(TEXT("and nothing else"), LDSkillCraft::Delivers(ELDDemoTargetMode::GroundPoint, ELDDemoEffectOp::Flight)
        || LDSkillCraft::Delivers(ELDDemoTargetMode::Unit, ELDDemoEffectOp::Flight));
    // Rule 1: a return or a wall bounce also carries a body the skill knocks, so it rides every face (the card requires flies).
    for (const ELDDemoEffectOp Op : {ELDDemoEffectOp::ProjectileReturn, ELDDemoEffectOp::WallBounce})
    {
        TestTrue(TEXT("A return or a wall bounce rides every face"), LDSkillCraft::Delivers(Flight, Op)
            && LDSkillCraft::Delivers(ELDDemoTargetMode::GroundPoint, Op) && LDSkillCraft::Delivers(ELDDemoTargetMode::Unit, Op)
            && LDSkillCraft::Delivers(ELDDemoTargetMode::Self, Op));
    }
    TestTrue(TEXT("Resistance rides every face"), LDSkillCraft::Delivers(ELDDemoTargetMode::Unit, ELDDemoEffectOp::DisplaceResist)
        && LDSkillCraft::Delivers(ELDDemoTargetMode::Self, ELDDemoEffectOp::HomeTurf));
    FLDDemoEffectDefinition Dozer = Row(ELDDemoEffectOp::Flight);
    Dozer.MultiplierBp = 3500;
    Dozer.RatioBp = 22000;
    FLDDemoEffectDefinition Express = Row(ELDDemoEffectOp::Flight);
    Express.MultiplierBp = 16000;
    Express.SecondaryRatioBp = 12500;
    FLDDemoEffectDefinition Walls = Row(ELDDemoEffectOp::WallBounce);
    Walls.Count = 2;
    FLDDemoEffectDefinition Resist = Row(ELDDemoEffectOp::DisplaceResist);
    Resist.DurationMs = 3000;
    FLDDemoEffectDefinition Steady = Row(ELDDemoEffectOp::HomeTurf);
    Steady.RatioBp = 5000;
    FLDDemoAbilityValues Values;
    int64 WindupMs = 0;
    FString Error;
    for (const FLDDemoEffectDefinition& Effect : {Dozer, Express, Walls, Walls, Resist, Resist, Steady, Steady})
    {
        if (!TestTrue(TEXT("The flight terms compose: ") + Error, LDSkillCraft::AddCopy(Flight, {Effect}, Values, WindupMs, Error))) { return false; }
    }
    const FLDDemoEffectDefinition* Shape = Find(Values, ELDDemoEffectOp::Flight);
    TestTrue(TEXT("Shape factors multiply (x0.35 x1.6 speed, x2.2 radius, x1.25 reach)"), Shape && Shape->MultiplierBp == 5600
        && Shape->RatioBp == 22000 && Shape->SecondaryRatioBp == 12500);
    const FLDDemoEffectDefinition* Bounces = Find(Values, ELDDemoEffectOp::WallBounce);
    TestTrue(TEXT("Wall bounces add"), Bounces && Bounces->Count == 4);
    const FLDDemoEffectDefinition* Window = Find(Values, ELDDemoEffectOp::DisplaceResist);
    TestTrue(TEXT("Unmovable windows add"), Window && Window->DurationMs == 6000);
    const FLDDemoEffectDefinition* Turf = Find(Values, ELDDemoEffectOp::HomeTurf);
    TestTrue(TEXT("Home-turf copies add their growth"), Turf && Turf->RatioBp == 10000);
    return true;
}

// Guard, all-in, slide and lock-break terms: copies keep the strongest guard and add its windows and counts, keep the
// highest all-in cap and the longest unlockable window, and add slides.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftGuardTermsTest, "Lockdown.Rules.SkillCraft.GuardTerms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftGuardTermsTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    FLDDemoEffectDefinition Light = Row(ELDDemoEffectOp::ControlGuard);
    Light.RatioBp = 6000;
    Light.DurationMs = 2000;
    Light.Count = 1;
    FLDDemoEffectDefinition Hard = Row(ELDDemoEffectOp::ControlGuard);
    Hard.RatioBp = 5000;
    Hard.DurationMs = 1000;
    Hard.Count = 2;
    FLDDemoEffectDefinition Small = Row(ELDDemoEffectOp::AllIn);
    Small.MultiplierBp = 15000;
    FLDDemoEffectDefinition Big = Row(ELDDemoEffectOp::AllIn);
    Big.MultiplierBp = 20000;
    FLDDemoEffectDefinition Slide = Row(ELDDemoEffectOp::SlideOn);
    Slide.DistanceCm = {150, 1};
    FLDDemoEffectDefinition Short = Row(ELDDemoEffectOp::LockBreak);
    Short.DurationMs = 500;
    FLDDemoEffectDefinition Long = Row(ELDDemoEffectOp::LockBreak);
    Long.DurationMs = 1500;
    FLDDemoAbilityValues Values;
    int64 WindupMs = 0;
    FString Error;
    for (const FLDDemoEffectDefinition& Effect : {Light, Hard, Small, Big, Slide, Slide, Short, Long})
    {
        if (!TestTrue(TEXT("The terms compose: ") + Error, LDSkillCraft::AddCopy(ELDDemoTargetMode::Self, {Effect}, Values, WindupMs, Error))) { return false; }
    }
    const FLDDemoEffectDefinition* Guard = Find(Values, ELDDemoEffectOp::ControlGuard);
    TestTrue(TEXT("The strongest guard, windows and counts add"), Guard && Guard->RatioBp == 5000 && Guard->DurationMs == 3000 && Guard->Count == 3);
    const FLDDemoEffectDefinition* AllIn = Find(Values, ELDDemoEffectOp::AllIn);
    TestTrue(TEXT("The highest all-in cap"), AllIn && AllIn->MultiplierBp == 20000);
    const FLDDemoEffectDefinition* Slides = Find(Values, ELDDemoEffectOp::SlideOn);
    TestTrue(TEXT("Slides add"), Slides && Slides->DistanceCm.Numerator == 300 * Slides->DistanceCm.Denominator);
    const FLDDemoEffectDefinition* Break = Find(Values, ELDDemoEffectOp::LockBreak);
    TestTrue(TEXT("The longest unlockable window"), Break && Break->DurationMs == 1500);
    return true;
}

// The r2 library's terms: where each delivers and how copies stack.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftLibraryTermsTest, "Lockdown.Rules.SkillCraft.LibraryTerms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftLibraryTermsTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    const ELDDemoTargetMode Flight = ELDDemoTargetMode::DirectionProjectile;
    bool bGood = TestTrue(TEXT("A tape lies on a ground point, a locked target or a flight's aim"),
        LDSkillCraft::Delivers(ELDDemoTargetMode::GroundPoint, ELDDemoEffectOp::Tape)
        && LDSkillCraft::Delivers(ELDDemoTargetMode::Unit, ELDDemoEffectOp::Tape) && !LDSkillCraft::Delivers(ELDDemoTargetMode::Self, ELDDemoEffectOp::Tape));
    bGood &= TestTrue(TEXT("A fan splits a flight or a ground impact"), LDSkillCraft::Delivers(Flight, ELDDemoEffectOp::ProjectileFan)
        && LDSkillCraft::Delivers(ELDDemoTargetMode::GroundPoint, ELDDemoEffectOp::ProjectileFan)
        && !LDSkillCraft::Delivers(ELDDemoTargetMode::Unit, ELDDemoEffectOp::ProjectileFan));
    FLDDemoEffectDefinition Fan = Row(ELDDemoEffectOp::ProjectileFan);
    Fan.Count = 3;
    Fan.BasicCount = 2;
    FLDDemoEffectDefinition Tally = Row(ELDDemoEffectOp::TallyDouble);
    Tally.Count = 6;
    FLDDemoEffectDefinition Demolish = Row(ELDDemoEffectOp::Demolish);
    FLDDemoEffectDefinition Transfer = Row(ELDDemoEffectOp::PushTransfer);
    Transfer.RatioBp = 7000;
    FLDDemoEffectDefinition Rebound = Row(ELDDemoEffectOp::PushRebound);
    Rebound.RatioBp = 6000;
    Rebound.Count = 1;
    FLDDemoEffectDefinition Escort = Row(ELDDemoEffectOp::EscortBag);
    Escort.DurationMs = 4000;
    FLDDemoAbilityValues Values;
    int64 WindupMs = 0;
    FString Error;
    for (const FLDDemoEffectDefinition& Effect : {Fan, Fan, Tally, Tally, Demolish, Demolish, Transfer, Transfer, Rebound, Rebound, Escort, Escort})
    {
        if (!TestTrue(TEXT("The terms compose: ") + Error, LDSkillCraft::AddCopy(Flight, {Effect}, Values, WindupMs, Error))) { return false; }
    }
    const FLDDemoEffectDefinition* Fans = Find(Values, ELDDemoEffectOp::ProjectileFan);
    bGood &= TestTrue(TEXT("Each further fan adds its extra flights"), Fans && Fans->Count == 5);
    const FLDDemoEffectDefinition* Tallies = Find(Values, ELDDemoEffectOp::TallyDouble);
    bGood &= TestTrue(TEXT("Each further tally lowers the threshold by one"), Tallies && Tallies->Count == 5);
    const FLDDemoEffectDefinition* Demolishes = Find(Values, ELDDemoEffectOp::Demolish);
    bGood &= TestTrue(TEXT("Demolition is a route toggle and does not scale with copies"), Demolishes && Demolishes->MultiplierBp == 0);
    const FLDDemoEffectDefinition* Transfers = Find(Values, ELDDemoEffectOp::PushTransfer);
    bGood &= TestTrue(TEXT("Transfers add up to the whole push"), Transfers && Transfers->RatioBp == 10000);
    const FLDDemoEffectDefinition* Rebounds = Find(Values, ELDDemoEffectOp::PushRebound);
    bGood &= TestTrue(TEXT("Rebounds keep the best share and add bounces"), Rebounds && Rebounds->RatioBp == 6000 && Rebounds->Count == 2);
    const FLDDemoEffectDefinition* Escorts = Find(Values, ELDDemoEffectOp::EscortBag);
    bGood &= TestTrue(TEXT("Each escort copy brings its own bag and adds its time"), Escorts && Escorts->Count == 2 && Escorts->DurationMs == 8000);

    return bGood;
}

// The common-sense install rules (A-E): a card fits where its main effect acts (its inert terms only grey out), a locked skill
// carries creations, a dash, a leap or a kicked wall is something that travels, and each flight card needs something on the
// skill its effect can ride.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftCommonSenseTest, "Lockdown.Rules.SkillCraft.CommonSense",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftCommonSenseTest::RunTest(const FString& Parameters)
{
    using EMode = ELDDemoTargetMode;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    FString Error;
    TMap<FString, const FLDDemoCardDefinition*> Cards;
    for (const TCHAR* Id : {TEXT("build_soak"), TEXT("build_gravity"), TEXT("card_long_reach"), TEXT("card_crowd_hit"), TEXT("build_wall"),
        TEXT("build_mine"), TEXT("build_tape"), TEXT("build_gang"), TEXT("build_demolish"), TEXT("build_fan_shot"), TEXT("build_leap"),
        TEXT("build_ball_kick"), TEXT("build_skid"), TEXT("build_skewer"), TEXT("build_spark"), TEXT("build_bolt"), TEXT("build_boomerang"),
        TEXT("build_let_fly"), TEXT("build_on_my_way"), TEXT("build_run_hit"), TEXT("build_gift"), TEXT("build_blood_pact"), TEXT("build_recoil")})
    {
        const FLDDemoCardDefinition* Card = nullptr;
        if (!TestTrue(FString(Id) + TEXT(" is an approved card"), Content->FindCardByName(FName(Id), Card, Error) && Card)) { return false; }
        Cards.Add(Id, Card);
    }
    TMap<EMode, const FLDDemoAbilityDefinition*> Blanks;
    for (const TPair<EMode, const TCHAR*> Pair : {TPair<EMode, const TCHAR*>(EMode::GroundPoint, TEXT("craft_q_ground")),
        TPair<EMode, const TCHAR*>(EMode::DirectionProjectile, TEXT("craft_q_directional")), TPair<EMode, const TCHAR*>(EMode::Unit, TEXT("craft_q_targeted")),
        TPair<EMode, const TCHAR*>(EMode::Self, TEXT("craft_q_self"))})
    {
        const FLDDemoAbilityDefinition* Blank = nullptr;
        if (!TestTrue(FString(Pair.Value) + TEXT(" is a blank"), Content->FindAbilityByName(FName(Pair.Value), Blank, Error) && Blank)) { return false; }
        Blanks.Add(Pair.Key, Blank);
    }
    const auto Fits = [&](EMode Mode, const TCHAR* Id) { return LDSkillCraft::Fits(Mode, *Cards[Id]); };
    const auto Legal = [&](EMode Mode, std::initializer_list<const TCHAR*> Ids)
    {
        TArray<const FLDDemoCardDefinition*> Set;
        for (const TCHAR* Id : Ids) { Set.Add(Cards[Id]); }
        int32 Offending = INDEX_NONE;
        return LDSkillCraft::Legal(Mode, Blanks[Mode]->Values, Set, Offending);
    };
    bool bGood = true;
    // A: the main effect decides, the inert term greys out.
    bGood &= TestTrue(TEXT("泼水 wets a locked target"), Fits(EMode::Unit, TEXT("build_soak")));
    bGood &= TestTrue(TEXT("引力 gathers where a flight strikes and on a locked target"),
        Fits(EMode::DirectionProjectile, TEXT("build_gravity")) && Fits(EMode::Unit, TEXT("build_gravity")));
    bGood &= TestTrue(TEXT("站远点照样抽你 throws farther, and on a self skill moves its caster farther"),
        Fits(EMode::GroundPoint, TEXT("card_long_reach")) && Fits(EMode::Self, TEXT("card_long_reach")));
    bGood &= TestTrue(TEXT("一群人一起挨 grows what a locked skill leaves under its target"), Fits(EMode::Unit, TEXT("card_crowd_hit")));
    bGood &= TestTrue(TEXT("血契 pays any skill in health"), Fits(EMode::Unit, TEXT("build_blood_pact")) && Fits(EMode::Self, TEXT("build_blood_pact")));
    // C: a locked skill leaves its creations at its target's feet; a demolition still needs creations it strikes.
    bGood &= TestTrue(TEXT("A wall, a mine, a tape and a stake stand at a locked target"), Fits(EMode::Unit, TEXT("build_wall"))
        && Fits(EMode::Unit, TEXT("build_mine")) && Fits(EMode::Unit, TEXT("build_tape")) && Fits(EMode::Unit, TEXT("build_gang")));
    bGood &= TestFalse(TEXT("A tape has no line on a self area"), Fits(EMode::Self, TEXT("build_tape")));
    bGood &= TestFalse(TEXT("拆迁队 on a locked hit strikes no creation"), Fits(EMode::Unit, TEXT("build_demolish")));
    bGood &= TestTrue(TEXT("送你个礼物 rides a locked wall"), Legal(EMode::Unit, {TEXT("build_wall"), TEXT("build_gift")}));
    // D: a fan lands three times on the ground, a leap lands beside a locked target.
    bGood &= TestTrue(TEXT("天女散花 fans a throw"), Fits(EMode::GroundPoint, TEXT("build_fan_shot")) && !Fits(EMode::Unit, TEXT("build_fan_shot")));
    bGood &= TestTrue(TEXT("空降 leaps to a locked target"), Fits(EMode::Unit, TEXT("build_leap")) && !Fits(EMode::DirectionProjectile, TEXT("build_leap")));
    bGood &= TestTrue(TEXT("糖葫芦 pierces through a locked target"), Legal(EMode::Unit, {TEXT("build_skewer")}));
    // B: what travels flies, and each flight card needs something its effect can ride.
    bGood &= TestTrue(TEXT("A kicked wall answers 拿你当球踢 and 刹不住车 alone"),
        Legal(EMode::GroundPoint, {TEXT("build_wall"), TEXT("build_ball_kick"), TEXT("build_skid")}));
    bGood &= TestFalse(TEXT("A kicked wall already slides through bodies: 糖葫芦 has nothing to do on it"),
        Legal(EMode::GroundPoint, {TEXT("build_wall"), TEXT("build_skewer")}));
    bGood &= TestTrue(TEXT("A dash comes back with 回旋镖 and goes faster with 助跑"),
        Legal(EMode::Self, {TEXT("build_bolt"), TEXT("build_boomerang"), TEXT("build_run_hit")}));
    bGood &= TestTrue(TEXT("A dash crashes into the body it meets harder the farther it went"),
        Legal(EMode::Self, {TEXT("build_bolt"), TEXT("build_let_fly")}));
    bGood &= TestTrue(TEXT("A piercing dash strikes harder the farther it went"),
        Legal(EMode::Self, {TEXT("build_bolt"), TEXT("build_skewer"), TEXT("build_let_fly")}));
    bGood &= TestTrue(TEXT("A leap lands harder the farther it went"), Legal(EMode::GroundPoint, {TEXT("build_leap"), TEXT("build_let_fly")}));
    bGood &= TestFalse(TEXT("A dash leaves nothing to blink back to"), Legal(EMode::Self, {TEXT("build_bolt"), TEXT("build_on_my_way")}));
    TArray<const FLDDemoCardDefinition*> Missing{Cards[TEXT("build_recoil")], Cards[TEXT("build_let_fly")]};
    bGood &= TestEqual(TEXT("The refusal names the flight it misses"),
        LDSkillCraft::Missing(EMode::Self, Blanks[EMode::Self]->Values, Missing, *Cards[TEXT("build_let_fly")]),
        uint16(1u << uint8(ELDSkillClause::Flies)));
    // A recoil travels: it goes faster and comes back (it strikes nothing).
    bGood &= TestTrue(TEXT("后撤 goes faster with 助跑"), Legal(EMode::Self, {TEXT("build_recoil"), TEXT("build_run_hit")}));
    bGood &= TestTrue(TEXT("后撤 comes back with 回旋镖"), Legal(EMode::Self, {TEXT("build_recoil"), TEXT("build_boomerang")}));
    bGood &= TestFalse(TEXT("后撤 strikes nobody for 让子弹飞"), Legal(EMode::Self, {TEXT("build_recoil"), TEXT("build_let_fly")}));
    // A term that needs what the skill does not carry yet waits for it: a locked skill's area for a creation under its target,
    // a self skill's reach and speed for a move of its caster's own.
    const auto MissingOn = [&](EMode Mode, std::initializer_list<const TCHAR*> Ids)
    {
        TArray<const FLDDemoCardDefinition*> Set;
        for (const TCHAR* Id : Ids) { Set.Add(Cards[Id]); }
        return LDSkillCraft::Missing(Mode, Blanks[Mode]->Values, Set, *Set.Last());
    };
    bGood &= TestEqual(TEXT("一群人一起挨 on a bare locked skill waits for an area"), MissingOn(EMode::Unit, {TEXT("card_crowd_hit")}),
        uint16(1u << uint8(ELDSkillClause::Zone)));
    bGood &= TestTrue(TEXT("一群人一起挨 grows a locked wall"), Legal(EMode::Unit, {TEXT("build_wall"), TEXT("card_crowd_hit")}));
    bGood &= TestEqual(TEXT("站远点照样抽你 on a self skill without a move waits for one"), MissingOn(EMode::Self, {TEXT("card_long_reach")}),
        uint16(1u << uint8(ELDSkillClause::SelfMove)));
    bGood &= TestTrue(TEXT("站远点照样抽你 takes a self dash or a recoil farther"), Legal(EMode::Self, {TEXT("build_bolt"), TEXT("card_long_reach")})
        && Legal(EMode::Self, {TEXT("build_recoil"), TEXT("card_long_reach")}));
    {
        FLDDemoAbilityValues Moves;
        FLDDemoEffectDefinition& Dash = Moves.Effects.AddDefaulted_GetRef();
        Dash.Opcode = uint16(ELDDemoEffectOp::Dash);
        Dash.DistanceCm = {350, 1};
        Dash.DurationMs = 200;
        LDSkillCraft::StretchSelfMoves(Moves, 3000, 6000);
        const FLDDemoEffectDefinition& Out = Moves.Effects[0];
        bGood &= TestTrue(TEXT("+30% reach: the dash goes 30% farther at its speed, then +60% speed shortens its time"),
            Out.DistanceCm.Denominator > 0 && FMath::IsNearlyEqual(double(Out.DistanceCm.Numerator) / Out.DistanceCm.Denominator, 455., 1e-6)
            && Out.DurationMs == 260 * 10000 / 16000);
    }
    // E: the old 串串电 (糖葫芦 + 电弧) needed an operation that does not exist and stays unmatched; Phase 2E names 糖葫芦 + 传染 so.
    const TArray<FName> Skewer{FName(TEXT("build_skewer")), FName(TEXT("build_spark"))};
    bGood &= TestNull(TEXT("串串电 is gone"), LDSkillCraft::MatchRecipe(Content->Get().Recipes, EMode::Unit, Skewer));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftRecipeEffectsTest, "Lockdown.Rules.SkillCraft.RecipeEffects",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A completed recipe adds its rows once to its skill's compile, free (no cost, no card, no capacity); the HUD preview compiles
// the same; the recipes whose operations did not exist are gone; the AI weighs recipes.
bool FLDSkillCraftRecipeEffectsTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const uint8 Level = 3;
    FString Error;
    const auto Projection = [&](FName Active, std::initializer_list<FName> Cards)
    {
        FLDAttributeProjection Out;
        uint16 Serial = 1;
        for (const FName Id : Cards)
        {
            FLDInstalledCardTerm& Term = Out.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = Id;
            Term.Serial = Serial++;
            Term.TargetKind = ELDCardTargetKind::Skill;
            Term.Active = Active;
            Term.Level = Level;
        }
        return Out;
    };
    const auto Compile = [&](FName Active, const FLDAttributeProjection& Build, FLDCombatActiveTerms& Terms)
    {
        const FLDDemoAbilityDefinition* Host = nullptr;
        if (!Content->FindAbilityByName(Active, Host, Error) || !Host) { return false; }
        const FLDDemoAbilityValues* Base = Content->FindValues(*Host, Level);
        if (!Base) { return false; }
        Terms = FLDCombatActiveTerms();
        Terms.Target = Host->Target;
        Terms.WindupMs = Host->WindupMs;
        Terms.Values = *Base;
        FLDCombatSourceRef Source;
        Source.Kind = ELDCombatSourceKind::Learned;
        Source.DefinitionId = Active;
        return LDCombatSourceRules::CompileCardActive(Build, Source, Content.Get(), Terms, Error);
    };
    bool bGood = true;

    // 地雷阵: two mines on a ground skill throw a fan of them; one mine does not.
    const FName Ground(TEXT("craft_q_ground")), Self(TEXT("craft_q_self")), Mine(TEXT("build_mine")), Guard(TEXT("build_guard"));
    const FLDAttributeProjection Mines = Projection(Ground, {Mine, Mine}), OneMine = Projection(Ground, {Mine});
    FLDCombatActiveTerms Fan, Single;
    if (!TestTrue(TEXT("The mine skills compile"), Compile(Ground, Mines, Fan) && Compile(Ground, OneMine, Single))) { AddError(Error); return false; }
    const FLDDemoRecipeDefinition* Minefield = LDSkillCraft::SkillRecipe(Mines, Ground, Definitions, ELDDemoTargetMode::GroundPoint);
    bGood &= TestTrue(TEXT("Two mines complete 地雷阵"), Minefield && Minefield->Id == TEXT("recipe_minefield"));
    bGood &= TestNotNull(TEXT("地雷阵 adds its fan to the compile"), Find(Fan.Values, ELDDemoEffectOp::ProjectileFan));
    bGood &= TestNull(TEXT("One mine throws no fan"), Find(Single.Values, ELDDemoEffectOp::ProjectileFan));
    bGood &= TestEqual(TEXT("The recipe adds no installed card"), Mines.InstalledCards.Num(), 2);

    // The HUD preview compiles the same skill (LDHUD::CraftTerms runs the server's compile).
    const FLDDemoAbilityDefinition* GroundBlank = nullptr;
    if (Content->FindAbilityByName(Ground, GroundBlank, Error) && GroundBlank)
    {
        const TArray<FName> Cards{Mine, Mine};
        const LDHUD::FCraftTerms Preview = LDHUD::CraftTerms(Definitions, *GroundBlank, Level, Cards);
        const FLDDemoEffectDefinition* Shown = Preview.bValid ? Find(Preview.Values, ELDDemoEffectOp::ProjectileFan) : nullptr;
        const FLDDemoEffectDefinition* Runs = Find(Fan.Values, ELDDemoEffectOp::ProjectileFan);
        bGood &= TestTrue(TEXT("The preview shows the fan the release throws"), Shown && Runs && Shown->Count == Runs->Count
            && Preview.Values.MomentumCostP2 == Fan.Values.MomentumCostP2 && Preview.Values.CooldownMs == Fan.Values.CooldownMs);
    }
    else { bGood = false; AddError(Error); }

    // 铁壁: two guards on a self skill stand firm; the recipe costs nothing more than the cards.
    FLDCombatActiveTerms Firm;
    if (!TestTrue(TEXT("The guard skill compiles"), Compile(Self, Projection(Self, {Guard, Guard}), Firm))) { AddError(Error); return false; }
    bGood &= TestNotNull(TEXT("铁壁 adds its displacement guard"), Find(Firm.Values, ELDDemoEffectOp::DisplaceResist));

    // 吸血鬼: a modifier row reaches its handler as one more build card on the skill, keyed by the recipe.
    const FName Leech(TEXT("build_leech"));
    TArray<FLDPassiveEffectRef> Steals;
    if (!TestTrue(TEXT("The steal rows collect"), LDCombatSourceRules::CollectCardEffects(Projection(Ground, {Leech, Leech}),
        ELDDemoEffectOp::ChaseSteal, Content.Get(), Steals, Error))) { AddError(Error); return false; }
    const FLDPassiveEffectRef* Vampire = Steals.FindByPredicate([](const FLDPassiveEffectRef& Ref) { return Ref.Key == FName(TEXT("recipe_vampire")); });
    bGood &= TestTrue(TEXT("吸血鬼 steals on its own skill"), Vampire && Vampire->Active == Ground && Vampire->Serial == 0
        && Vampire->TargetKind == ELDCardTargetKind::Skill);
    TArray<FLDPassiveEffectRef> NoSteal;
    LDCombatSourceRules::CollectCardEffects(Projection(Ground, {Leech}), ELDDemoEffectOp::ChaseSteal, Content.Get(), NoSteal, Error);
    bGood &= TestFalse(TEXT("One leech completes nothing"), NoSteal.ContainsByPredicate([](const FLDPassiveEffectRef& Ref)
        { return Ref.Key == FName(TEXT("recipe_vampire")); }));

    // Every recipe adds something and never a cost; the ones without an operation are gone; the AI weighs recipes.
    for (const FLDDemoRecipeDefinition& Recipe : Definitions.Recipes)
    {
        bGood &= TestTrue(FString::Printf(TEXT("%s adds rows and no cost"), *Recipe.Id), !Recipe.Effects.IsEmpty()
            && !Recipe.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Row) { return Row.GetOp() == ELDDemoEffectOp::CraftCost; }));
    }
    // Phase 2E reuses the retired ids (and their icons) for two-card recipes built from existing operations
    // (SkillCraft.NewRecipes checks each one).
    for (const TCHAR* Reused : {TEXT("recipe_inferno"), TEXT("recipe_meteor"), TEXT("recipe_spring"), TEXT("recipe_steam"),
        TEXT("recipe_pickpocket"), TEXT("recipe_fire_and_water"), TEXT("recipe_switcheroo"), TEXT("recipe_live_skewer"), TEXT("recipe_blood_bull")})
    {
        const FLDDemoRecipeDefinition* Row = Definitions.Recipes.FindByPredicate([Reused](const FLDDemoRecipeDefinition& Recipe) { return Recipe.Id == Reused; });
        bGood &= TestTrue(FString::Printf(TEXT("%s names two cards"), Reused), Row && Row->Cards.Num() == 2);
    }
    bGood &= TestTrue(TEXT("The AI weighs a recipe"), Definitions.Parameters.AI.RecipeScore > 0);
    // 游击's blink_back needs somewhere to return to: it acts on a flight and nowhere else, in the hover and the composed skill.
    FLDDemoEffectDefinition Blink;
    Blink.Opcode = uint16(ELDDemoEffectOp::BlinkBack);
    bGood &= TestTrue(TEXT("A recipe blink_back acts on a flight"), LDSkillCraft::RecipeRowActs(ELDDemoTargetMode::DirectionProjectile, Blink));
    bGood &= TestFalse(TEXT("A recipe blink_back is inert on a self delivery"), LDSkillCraft::RecipeRowActs(ELDDemoTargetMode::Self, Blink));
    return bGood;
}

// CARDS.SkillScale* and CARDS.BasicScale*: every distinct card adds its stat's term once (copies count once); a build card to
// the skill it sits on, a body card to the extra hit of each landed basic.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftCardStatScaleTest, "Lockdown.Rules.SkillCraft.CardStatScale",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftCardStatScaleTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoContentParameters& P = Content->Get().Parameters;
    FLDAttributeProjection Projection;
    Projection.Final.ADP2 = 20000;
    Projection.Final.APP2 = 10000;
    Projection.Final.MaxHPP2 = 300000;
    Projection.Final.ResistP2 = 10000;
    // 1.7 attacks per second is +100% over the 0.85 base.
    Projection.Final.AttackSpeed = {17, 10};
    TestEqual(TEXT("Attack speed above the base rate"), LDCombatSourceRules::AttackSpeedBonusBp(Projection.Final, P), int64(10000));
    TestEqual(TEXT("An agility build card adds its whole per-100% term at +100%"),
        LDCombatSourceRules::CardStatTermP2(Projection.Final, P, ELDMilestoneStat::Agility, false), P.Cards.SkillScaleAgilityP2);
    TestEqual(TEXT("A thick-skin body card adds its share of resistance"),
        LDCombatSourceRules::CardStatTermP2(Projection.Final, P, ELDMilestoneStat::ThickSkin, true),
        int64(10000 / 10000 * P.Cards.BasicScaleThickSkinResistBp));
    const FName Host(TEXT("craft_q_targeted")), Other(TEXT("craft_w_targeted"));
    uint16 Serial = 1;
    const auto Install = [&](const TCHAR* Card, ELDCardTargetKind Kind, FName Active)
    {
        FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
        Term.CardId = FName(Card); Term.Serial = Serial++; Term.TargetKind = Kind; Term.Active = Active; Term.Level = 10;
    };
    Install(TEXT("build_heavy"), ELDCardTargetKind::Skill, Host);
    Install(TEXT("build_heavy"), ELDCardTargetKind::Skill, Host);
    Install(TEXT("card_next_up"), ELDCardTargetKind::Skill, Host);
    Install(TEXT("build_hook"), ELDCardTargetKind::Skill, Other);
    Install(TEXT("card_bump_reset"), ELDCardTargetKind::Body, NAME_None);
    Install(TEXT("card_bump_reset"), ELDCardTargetKind::Body, NAME_None);
    Install(TEXT("card_hang_on"), ELDCardTargetKind::Body, NAME_None);
    const FLDCompileContent Compile(*Content);
    int64 SkillP2 = 0, BodyP2 = 0;
    FString Error;
    if (!TestTrue(TEXT("The skill term reads the catalog: ") + Error,
        LDCombatSourceRules::CardScaleTermP2(Projection, Host, ELDCardTargetKind::Skill, Compile, SkillP2, Error))
        || !TestTrue(TEXT("The body term reads the catalog: ") + Error,
        LDCombatSourceRules::CardScaleTermP2(Projection, NAME_None, ELDCardTargetKind::Body, Compile, BodyP2, Error)))
    { return false; }
    const auto Share = [](int64 P2, int64 Bp) { return P2 / 10000 * Bp + P2 % 10000 * Bp / 10000; };
    TestEqual(TEXT("Two strength copies count once, the brains card adds its own, another skill's card none"), SkillP2,
        Share(20000, P.Cards.SkillScaleStrengthADBp) + Share(10000, P.Cards.SkillScaleBrainsAPBp));
    TestEqual(TEXT("Two agility body copies count once, the physique card adds its own"), BodyP2,
        P.Cards.BasicScaleAgilityP2 + Share(300000, P.Cards.BasicScalePhysiqueMaxHPBp));
    return true;
}

// Phase 4 P4-A five-stat pool: the 115 ids re-homed to 31:25:21:19:19; the thick-skin shields grow with resistance; 筑墙's
// wall life takes a share of its caster's max HP; 拴狗绳 gives its caster one layer of resistance shield; 沉肩闷撞 knocks back
// from the zone 炼狱 still burns; the three new physique / thick-skin recipes resolve and add their rows.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftPhase4PoolTest, "Lockdown.Rules.SkillCraft.Phase4Pool",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftPhase4PoolTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const uint8 Level = 3;
    FString Error;
    const auto Projection = [&](FName Active, std::initializer_list<FName> Cards)
    {
        FLDAttributeProjection Out;
        uint16 Serial = 1;
        for (const FName Id : Cards)
        {
            FLDInstalledCardTerm& Term = Out.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = Id;
            Term.Serial = Serial++;
            Term.TargetKind = ELDCardTargetKind::Skill;
            Term.Active = Active;
            Term.Level = Level;
        }
        return Out;
    };
    const auto Compile = [&](FName Active, const FLDAttributeProjection& Build, FLDCombatActiveTerms& Terms)
    {
        const FLDDemoAbilityDefinition* Host = nullptr;
        if (!Content->FindAbilityByName(Active, Host, Error) || !Host) { return false; }
        const FLDDemoAbilityValues* Base = Content->FindValues(*Host, Level);
        if (!Base) { return false; }
        Terms = FLDCombatActiveTerms();
        Terms.Target = Host->Target;
        Terms.WindupMs = Host->WindupMs;
        Terms.Values = *Base;
        FLDCombatSourceRef Source;
        Source.Kind = ELDCombatSourceKind::Learned;
        Source.DefinitionId = Active;
        return LDCombatSourceRules::CompileCardActive(Build, Source, Content.Get(), Terms, Error);
    };
    bool bGood = true;

    // The five-stat split (each installed copy adds a point to its card's stat and milestones).
    const auto Owned = [&Definitions](ELDDemoStatId Stat)
    { return int32(Algo::CountIf(Definitions.Cards, [Stat](const FLDDemoCardDefinition& Card) { return Card.GetStat() == Stat; })); };
    bGood &= TestTrue(TEXT("115 cards split 31 brains : 25 agility : 21 strength : 19 thick skin : 19 physique"),
        Definitions.Cards.Num() == 115 && Owned(ELDDemoStatId::StatBrains) == 31 && Owned(ELDDemoStatId::StatAgility) == 25
        && Owned(ELDDemoStatId::StatStrength) == 21 && Owned(ELDDemoStatId::StatThickSkin) == 19 && Owned(ELDDemoStatId::StatPhysique) == 19);
    bGood &= TestEqual(TEXT("The 34 recipes of Phase 4 plus the ten of 2026-12-18"), Definitions.Recipes.Num(), 44);

    const FName Ground(TEXT("craft_q_ground")), Targeted(TEXT("craft_q_targeted")), Self(TEXT("craft_q_self"));
    const FName Guard(TEXT("build_guard")), Strike(TEXT("build_shield_strike")), Leash(TEXT("build_leash")), Wall(TEXT("build_wall"));
    const FName Shove(TEXT("build_shove_through")), Leap(TEXT("build_leap")), Rot(TEXT("build_rot")), Tonnage(TEXT("build_tonnage"));
    const FName Shoulder(TEXT("build_no_loitering")), Blaze(TEXT("build_blaze"));

    // Thick-skin shields: a resistance share beside the AP share (twice it: a thick-skin point is 3 resistance, a brains one 6 AP).
    FLDCombatActiveTerms Guarded, Struck, Leashed, Shakedown;
    if (!TestTrue(TEXT("The shield skills compile"), Compile(Self, Projection(Self, {Guard}), Guarded)
        && Compile(Targeted, Projection(Targeted, {Strike}), Struck) && Compile(Targeted, Projection(Targeted, {Leash}), Leashed)
        && Compile(Targeted, Projection(Targeted, {Leash, Guard}), Shakedown))) { AddError(Error); return false; }
    const FLDDemoEffectDefinition* GuardShield = Find(Guarded.Values, ELDDemoEffectOp::Shield);
    bGood &= TestTrue(TEXT("护身's shield reads resistance at 50% beside its 25% AP"),
        GuardShield && GuardShield->ResistRatioBp == 5000 && GuardShield->APRatioBp == 2500);
    const FLDDemoEffectDefinition* StrikeShield = Find(Struck.Values, ELDDemoEffectOp::Shield);
    bGood &= TestTrue(TEXT("盾厚拳硬's shield reads resistance at 30% beside its 15% AP"),
        StrikeShield && StrikeShield->ResistRatioBp == 3000 && StrikeShield->APRatioBp == 1500);
    // 拴狗绳: the tether, and one resistance shield for the caster as long as the tether holds.
    const FLDDemoEffectDefinition* LeashShield = Find(Leashed.Values, ELDDemoEffectOp::Shield);
    bGood &= TestTrue(TEXT("拴狗绳 tethers and shields its caster from resistance alone"), Find(Leashed.Values, ELDDemoEffectOp::Tether)
        && LeashShield && LeashShield->ResistRatioBp == 6000 && LeashShield->BaseP2 == 0 && LeashShield->APRatioBp == 0
        && LeashShield->DurationMs == 2500);
    // 街头讹人: 拴狗绳 + 护身 stack into the one shield layer and stand firm.
    const FLDDemoEffectDefinition* Layer = Find(Shakedown.Values, ELDDemoEffectOp::Shield);
    bGood &= TestTrue(TEXT("拴狗绳 + 护身 hold one shield row with both resistance shares"), Layer && Layer->ResistRatioBp == 11000
        && Layer->DurationMs == 3000 && int32(Algo::CountIf(Shakedown.Values.Effects, [](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp() == ELDDemoEffectOp::Shield; })) == 1);
    const FLDAttributeProjection ShakedownBuild = Projection(Targeted, {Leash, Guard});
    const FLDDemoRecipeDefinition* Extortion = LDSkillCraft::SkillRecipe(ShakedownBuild, Targeted, Definitions, ELDDemoTargetMode::Unit);
    bGood &= TestTrue(TEXT("拴狗绳 + 护身 complete 街头讹人, which stands firm"), Extortion && Extortion->Id == TEXT("recipe_shakedown")
        && Find(Shakedown.Values, ELDDemoEffectOp::DisplaceResist));

    // 筑墙: the composed wall carries its max-HP share (a copy adds 65% of it), and its life reads it.
    FLDCombatActiveTerms OneWall, TwoWalls;
    if (!TestTrue(TEXT("The wall skills compile"), Compile(Ground, Projection(Ground, {Wall}), OneWall)
        && Compile(Ground, Projection(Ground, {Wall, Wall}), TwoWalls))) { AddError(Error); return false; }
    const FLDDemoEffectDefinition* Built = Find(OneWall.Values, ELDDemoEffectOp::Bag);
    const FLDDemoEffectDefinition* Doubled = Find(TwoWalls.Values, ELDDemoEffectOp::Bag);
    bGood &= TestTrue(TEXT("One wall takes 10% of its caster's max HP, two take 16.5%"),
        Built && Built->MaxHPRatioBp == 1000 && Doubled && Doubled->MaxHPRatioBp == 1650);
    FLDDemoEffectDefinition Life = Row(ELDDemoEffectOp::Bag);
    Life.BaseP2 = 20000;
    Life.LimitP2 = 2000;
    bGood &= TestEqual(TEXT("A wall without a share keeps base + per level"), LDSkillCraft::BagLifeP2(Life, 5, 300000), int64(28000));
    Life.MaxHPRatioBp = 1000;
    bGood &= TestEqual(TEXT("A level 5 wall of a 3000 HP caster: 200 + 4 x 20 + 300"), LDSkillCraft::BagLifeP2(Life, 5, 300000), int64(58000));
    bGood &= TestEqual(TEXT("Level 0 reads as level 1"), LDSkillCraft::BagLifeP2(Life, 0, 300000), int64(50000));
    Life.RatioBp = 5000;
    bGood &= TestEqual(TEXT("A dynamite bag keeps its share of the whole life"), LDSkillCraft::BagLifeP2(Life, 5, 300000), int64(29000));
    // 存着别浪费: with no live shield to store into, the fallback shield reads max HP and resistance.
    const FLDDemoCardDefinition* Store = nullptr;
    const FLDDemoEffectDefinition* StoreRow = Content->FindCardByName(FName(TEXT("build_shield_store")), Store, Error) && Store
        ? Store->Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == ELDDemoEffectOp::ShieldStore; })
        : nullptr;
    bGood &= TestTrue(TEXT("存着别浪费's fallback: 5% of max HP + 50% of resistance"), StoreRow && StoreRow->MaxHPRatioBp == 500
        && StoreRow->ResistRatioBp == 5000 && LDSkillCraft::ShieldStoreFallbackP2(*StoreRow, 300000, 7200) == 15000 + 3600);
    FLDDemoEffectDefinition NoResist = StoreRow ? *StoreRow : Row(ELDDemoEffectOp::ShieldStore);
    NoResist.ResistRatioBp = 0;
    bGood &= TestEqual(TEXT("Without resist_ratio the fallback stays the max-HP share"),
        LDSkillCraft::ShieldStoreFallbackP2(NoResist, 300000, 7200), NoResist.MaxHPRatioBp * 30);

    // 封街夜市: a physique ground skill (筑墙 + 挤开, which a leap carries) raises a crowded slow ring round its wall.
    const FLDAttributeProjection MarketBuild = Projection(Ground, {Wall, Shove, Leap});
    FLDCombatActiveTerms Market;
    if (!TestTrue(TEXT("The market skill compiles"), Compile(Ground, MarketBuild, Market))) { AddError(Error); return false; }
    const FLDDemoRecipeDefinition* NightMarket = LDSkillCraft::SkillRecipe(MarketBuild, Ground, Definitions, ELDDemoTargetMode::GroundPoint);
    bGood &= TestTrue(TEXT("筑墙 + 挤开 complete 封街夜市 with a slow ring"), NightMarket && NightMarket->Id == TEXT("recipe_night_market")
        && Find(Market.Values, ELDDemoEffectOp::Zone) && Find(Market.Values, ELDDemoEffectOp::ZoneSlow));
    TArray<const FLDDemoCardDefinition*> MarketCards;
    for (const FName Id : {Wall, Shove, Leap})
    {
        const FLDDemoCardDefinition* Card = nullptr;
        if (Content->FindCardByName(Id, Card, Error) && Card) { MarketCards.Add(Card); }
    }
    const FLDDemoAbilityDefinition* GroundBlank = nullptr;
    int32 Offending = INDEX_NONE;
    bGood &= TestTrue(TEXT("空降 carries 挤开's self move, so the market is a legal physique skill"), MarketCards.Num() == 3
        && Content->FindAbilityByName(Ground, GroundBlank, Error) && GroundBlank
        && LDSkillCraft::Legal(ELDDemoTargetMode::GroundPoint, GroundBlank->Values, MarketCards, Offending));

    // 腐骨重拳: 馊掉 + 吨位碾压 on a locked skill breaches and jumps on (2026-12-18: no stun).
    const FLDAttributeProjection FistBuild = Projection(Targeted, {Rot, Tonnage});
    FLDCombatActiveTerms Fist;
    if (!TestTrue(TEXT("The rotten fist compiles"), Compile(Targeted, FistBuild, Fist))) { AddError(Error); return false; }
    const FLDDemoRecipeDefinition* RottenFist = LDSkillCraft::SkillRecipe(FistBuild, Targeted, Definitions, ELDDemoTargetMode::Unit);
    bGood &= TestTrue(TEXT("馊掉 + 吨位碾压 complete 腐骨重拳, which jumps on and stuns nobody"), RottenFist && RottenFist->Id == TEXT("recipe_rotten_fist")
        && Find(Fist.Values, ELDDemoEffectOp::ChainBounce) && !Find(Fist.Values, ELDDemoEffectOp::Stun));

    // 沉肩闷撞 (build_no_loitering, upgraded in place): it knocks back and keeps the zone 炼狱 sets alight.
    FLDCombatActiveTerms Shouldered, Inferno;
    const FLDAttributeProjection InfernoBuild = Projection(Ground, {Blaze, Shoulder});
    if (!TestTrue(TEXT("The shoulder skills compile"), Compile(Ground, Projection(Ground, {Shoulder}), Shouldered)
        && Compile(Ground, InfernoBuild, Inferno))) { AddError(Error); return false; }
    const FLDDemoEffectDefinition* Push = Find(Shouldered.Values, ELDDemoEffectOp::Knockback);
    bGood &= TestTrue(TEXT("沉肩闷撞 knocks 2 m back and still lays its hurting zone"), Push
        && Push->DistanceCm.Numerator == 200 * Push->DistanceCm.Denominator && Find(Shouldered.Values, ELDDemoEffectOp::Zone)
        && Find(Shouldered.Values, ELDDemoEffectOp::ZoneDamage));
    const FLDDemoRecipeDefinition* Burning = LDSkillCraft::SkillRecipe(InfernoBuild, Ground, Definitions, ELDDemoTargetMode::GroundPoint);
    bGood &= TestTrue(TEXT("炼狱 still burns 沉肩闷撞's zone"), Burning && Burning->Id == TEXT("recipe_inferno")
        && Find(Inferno.Values, ELDDemoEffectOp::ZoneBurn));
    return bGood;
}

// Phase 4 P4-A body recipes: 滚刀刺猬 (浑身带刺 + 扎手 on the body) matches only on the body and adds its thorns as one more
// body card; no skill delivery matches a body row; several body recipes stand at once; every one of the 41 skill recipes
// still resolves from its own cards.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftBodyRecipeTest, "Lockdown.Rules.SkillCraft.BodyRecipe",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftBodyRecipeTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const FName Wire(TEXT("card_live_wire")), Spiky(TEXT("card_spiky_hide"));
    const TArray<FName> Both{Wire, Spiky}, OnlySpiky{Spiky};
    const TArray<ELDDemoElement> Fire{ELDDemoElement::Fire, ELDDemoElement::None};
    const FLDDemoRecipeDefinition* Thorn = LDSkillCraft::MatchBodyRecipe(Definitions.Recipes, Both, Fire);
    bool bGood = TestTrue(TEXT("浑身带刺 + 扎手 on the body complete 滚刀刺猬"), Thorn && Thorn->Id == TEXT("recipe_thorn_ball") && Thorn->bBody);
    bGood &= TestEqual(TEXT("Three body recipes in the catalog"), int32(Algo::CountIf(Definitions.Recipes,
        [](const FLDDemoRecipeDefinition& Recipe) { return Recipe.bBody; })), 3);
    bGood &= TestNull(TEXT("One of its cards completes nothing"), LDSkillCraft::MatchBodyRecipe(Definitions.Recipes, OnlySpiky));
    bGood &= TestTrue(TEXT("It is one copy short with one of its cards"), Thorn
        && LDSkillCraft::BodyRecipeMissing(*Thorn, OnlySpiky) == 1 && LDSkillCraft::BodyRecipeMissing(*Thorn, Both) == 0
        && LDSkillCraft::RecipeMissing(*Thorn, ELDDemoTargetMode::Self, Both) == INDEX_NONE);
    for (const ELDDemoTargetMode Mode : {ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::DirectionProjectile, ELDDemoTargetMode::Unit,
        ELDDemoTargetMode::Self})
    {
        bGood &= TestNull(TEXT("No skill delivery matches a body recipe"), LDSkillCraft::MatchRecipe(Definitions.Recipes, Mode, Both, Fire));
    }

    // The body's two cards (the body recipe's rows grow with their level; thorns has no fixed amount, so its ratio stands).
    const auto Body = [](std::initializer_list<FName> Cards, ELDCardTargetKind Kind)
    {
        FLDAttributeProjection Out;
        uint16 Serial = 1;
        for (const FName Id : Cards)
        {
            FLDInstalledCardTerm& Term = Out.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = Id;
            Term.Serial = Serial++;
            Term.TargetKind = Kind;
            Term.Active = Kind == ELDCardTargetKind::Skill ? FName(TEXT("craft_q_self")) : NAME_None;
            Term.Element = Id == TEXT("card_live_wire") ? ELDDemoElement::Fire : ELDDemoElement::None;
            Term.Level = 5;
        }
        return Out;
    };
    const FLDAttributeProjection Held = Body({Wire, Spiky}, ELDCardTargetKind::Body);
    TArray<const FLDDemoRecipeDefinition*> Completed;
    LDSkillCraft::BodyRecipes(Held, Definitions, Completed);
    bGood &= TestTrue(TEXT("The projection's body completes 滚刀刺猬 alone"), Completed.Num() == 1 && Completed[0] == Thorn);
    FString Error;
    // A second pair on the same body stands beside it: both rebounds collect.
    const FLDAttributeProjection TwoPairs = Body({Wire, Spiky, FName(TEXT("card_third_shove")), FName(TEXT("card_head_down"))}, ELDCardTargetKind::Body);
    LDSkillCraft::BodyRecipes(TwoPairs, Definitions, Completed);
    TArray<FLDPassiveEffectRef> Rebounds;
    bGood &= TestTrue(TEXT("Two body pairs complete two body recipes, each with its own row: ") + Error, Completed.Num() == 2
        && LDCombatSourceRules::CollectCardEffects(TwoPairs, ELDDemoEffectOp::BodyRebound, Content.Get(), Rebounds, Error) && Rebounds.Num() == 2
        && Rebounds.ContainsByPredicate([](const FLDPassiveEffectRef& Ref) { return Ref.Key == FName(TEXT("recipe_thorn_ball")); })
        && Rebounds.ContainsByPredicate([](const FLDPassiveEffectRef& Ref) { return Ref.Key == FName(TEXT("recipe_get_lost")); }));
    TArray<FLDPassiveEffectRef> Thorns, Alone;
    if (!TestTrue(TEXT("The thorn rows collect: ") + Error,
        LDCombatSourceRules::CollectCardEffects(Held, ELDDemoEffectOp::Thorns, Content.Get(), Thorns, Error)
        && LDCombatSourceRules::CollectCardEffects(Body({Spiky}, ELDCardTargetKind::Body), ELDDemoEffectOp::Thorns, Content.Get(),
            Alone, Error))) { return false; }
    const FLDPassiveEffectRef* Extra = Thorns.FindByPredicate([](const FLDPassiveEffectRef& Ref) { return Ref.Key == FName(TEXT("recipe_thorn_ball")); });
    bGood &= TestTrue(TEXT("滚刀刺猬 adds 30% thorns as one more body card"), Extra && Extra->TargetKind == ELDCardTargetKind::Body
        && Extra->Serial == 0 && Extra->Effect.RatioBp == 3000 && Thorns.Num() == Alone.Num() + 1);
    bGood &= TestFalse(TEXT("扎手 alone completes nothing"), Alone.ContainsByPredicate([](const FLDPassiveEffectRef& Ref)
        { return Ref.Key == FName(TEXT("recipe_thorn_ball")); }));

    // The skill recipes: each resolves from its own cards on a delivery it names that fits them all.
    int32 Skill = 0;
    for (const FLDDemoRecipeDefinition& Recipe : Definitions.Recipes)
    {
        if (Recipe.bBody) { continue; }
        ++Skill;
        TArray<FName> Cards;
        TArray<ELDDemoElement> Elements;
        TArray<const FLDDemoCardDefinition*> Rows;
        for (const FLDDemoRecipeCard& Card : Recipe.Cards)
        {
            const FLDDemoCardDefinition* Row = nullptr;
            if (!Content->FindCardByName(Card.Card, Row, Error) || !Row) { continue; }
            for (int32 Copy = 0; Copy < Card.Copies; ++Copy) { Cards.Add(Card.Card); Elements.Add(Card.Element); }
            Rows.Add(Row);
        }
        bool bResolved = false;
        for (const ELDDemoTargetMode Mode : {ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::DirectionProjectile, ELDDemoTargetMode::Unit,
            ELDDemoTargetMode::Self})
        {
            if ((!Recipe.bAnyDelivery && Recipe.Delivery != Mode)
                || Rows.ContainsByPredicate([Mode](const FLDDemoCardDefinition* Row) { return !LDSkillCraft::Fits(Mode, *Row); })) { continue; }
            bResolved = LDSkillCraft::MatchRecipe(Definitions.Recipes, Mode, Cards, Elements) == &Recipe;
            break;
        }
        bGood &= TestTrue(FString::Printf(TEXT("%s still resolves from its own cards"), *Recipe.Id), bResolved);
    }
    bGood &= TestEqual(TEXT("41 skill recipes"), Skill, 41);
    return bGood;
}

// Product decision 2026-12: 连珠炮 shares a skill with 再来一遍, 天女散花 and a fanning recipe (two 地雷), in any order: the
// server, the workshop reason and the pick's default place take them, a delivery change keeps them, and the compile fires the
// barrage beside them (every shot fans, 再来一遍 replays the whole barrage) within LDSkillCraft::MaxProjectilesPerCast.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftBarrageCombosTest, "Lockdown.Rules.SkillCraft.BarrageCombos",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftBarrageCombosTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    FString Error;
    const FName RapidId(TEXT("build_rapid_fire")), EncoreId(TEXT("card_encore")), FanId(TEXT("build_fan_shot"));
    const FName SelfQ(TEXT("craft_q_self")), FlightQ(TEXT("craft_q_directional")), FlightW(TEXT("craft_w_directional"));
    const FLDDemoCardDefinition *Rapid = nullptr, *Encore = nullptr, *Fan = nullptr;
    const FLDDemoAbilityDefinition *SelfHost = nullptr, *FlightHost = nullptr;
    if (!TestTrue(TEXT("The approved catalog holds 连珠炮, 再来一遍, 天女散花 and the Q blanks"),
        Content->FindCardByName(RapidId, Rapid, Error) && Content->FindCardByName(EncoreId, Encore, Error)
        && Content->FindCardByName(FanId, Fan, Error) && Content->FindAbilityByName(SelfQ, SelfHost, Error)
        && Content->FindAbilityByName(FlightQ, FlightHost, Error) && Rapid && Encore && Fan && SelfHost && FlightHost))
    { return false; }
    bool bGood = true;
    const auto LegalOn = [](const FLDDemoAbilityDefinition& Host, TArray<const FLDDemoCardDefinition*> Cards)
    {
        int32 Offending = INDEX_NONE;
        return LDSkillCraft::Legal(Host.Target.Mode, Host.Values, Cards, Offending) && Offending == INDEX_NONE;
    };
    bGood &= TestTrue(TEXT("连珠炮 beside 再来一遍 and 天女散花 is legal in any order"), LegalOn(*SelfHost, {Encore, Encore, Rapid})
        && LegalOn(*SelfHost, {Rapid, Encore}) && LegalOn(*FlightHost, {Fan, Rapid}) && LegalOn(*FlightHost, {Rapid, Fan})
        && LegalOn(*FlightHost, {Rapid, Encore, Fan}));

    FLDGrowthBuild Build = LDProgression::StartBuild(Definitions);
    Build.Actives = {{SelfQ, 0}};
    const auto Own = [](FLDGrowthBuild& Into, FName Id, FName Place)
    {
        FLDCardInstance& Card = Into.Cards.AddDefaulted_GetRef();
        Card.Serial = Into.NextCardSerial++;
        Card.Id = Id;
        if (!Place.IsNone()) { Card.Target.Kind = ELDCardTargetKind::Skill; Card.Target.Active = Place; }
        return Card.Serial;
    };
    const auto On = [](FName Active)
    {
        FLDCardTarget Target;
        Target.Kind = ELDCardTargetKind::Skill;
        Target.Active = Active;
        return Target;
    };
    const auto Takes = [](const LDProgression::FInstallCheck& Check)
    { return Check.Fit == LDProgression::EInstallFit::Fits && Check.Reason == ELDGrowthReason::None; };
    FLDGrowthBuild Encored = Build;
    Own(Encored, EncoreId, SelfQ);
    Own(Encored, EncoreId, SelfQ);
    const uint16 Stored = Own(Encored, RapidId, NAME_None);
    bGood &= TestTrue(TEXT("The server takes 连珠炮 on a skill holding two 再来一遍"),
        Takes(LDProgression::CheckInstall(Definitions, Encored, RapidId, On(SelfQ), Stored)));
    FLDGrowthBuild Installed;
    const LDProgression::FBuildContext Rest{LDProgression::EMatchStage::Rest, ELDLifePhase::Alive};
    bGood &= TestEqual(TEXT("The authoritative install takes it too"), int32(LDProgression::ApplyInstallCard(Definitions, Encored, Stored,
        On(SelfQ), Rest, Installed)), int32(ELDGrowthReason::None));
    FLDGrowthBuild Barraged = Build;
    Own(Barraged, RapidId, SelfQ);
    bGood &= TestTrue(TEXT("再来一遍 and a second 连珠炮 go on a skill holding 连珠炮"),
        Takes(LDProgression::CheckInstall(Definitions, Barraged, EncoreId, On(SelfQ)))
        && Takes(LDProgression::CheckInstall(Definitions, Barraged, RapidId, On(SelfQ))));
    FLDGrowthBuild Fanned = Build;
    Fanned.Actives = {{FlightQ, 0}};
    Own(Fanned, FanId, FlightQ);
    bGood &= TestTrue(TEXT("连珠炮 goes on a skill holding 天女散花"), Takes(LDProgression::CheckInstall(Definitions, Fanned, RapidId, On(FlightQ))));
    FLDCardTarget Default;
    bGood &= TestTrue(TEXT("The default place of 连珠炮 may be the skill holding 再来一遍"),
        LDProgression::DefaultCardTarget(Definitions, Encored, RapidId, Default) && Default.Active == SelfQ);

    // Two 地雷 complete recipe_minefield on a throw, whose row fans it: 连珠炮 goes on either way, and a delivery change onto
    // the throw keeps it.
    const FName GroundQ(TEXT("craft_q_ground")), MineId(TEXT("build_mine"));
    FLDGrowthBuild Mined = Build;
    Mined.Actives = {{GroundQ, 0}};
    Own(Mined, MineId, GroundQ);
    Own(Mined, MineId, GroundQ);
    bGood &= TestTrue(TEXT("连珠炮 goes on a minefield"), Takes(LDProgression::CheckInstall(Definitions, Mined, RapidId, On(GroundQ))));
    FLDGrowthBuild OneMine = Build;
    OneMine.Actives = {{GroundQ, 0}};
    Own(OneMine, MineId, GroundQ);
    Own(OneMine, RapidId, GroundQ);
    bGood &= TestTrue(TEXT("The 地雷 completing the minefield goes on beside 连珠炮"),
        Takes(LDProgression::CheckInstall(Definitions, OneMine, MineId, On(GroundQ))));
    FLDGrowthBuild Flying = Build;
    Flying.Actives = {{FlightQ, 0}};
    Own(Flying, MineId, FlightQ);
    Own(Flying, MineId, FlightQ);
    Own(Flying, RapidId, FlightQ);
    FLDGrowthBuild Thrown;
    FName Replaced;
    TArray<uint16> Reclaimed;
    bGood &= TestEqual(TEXT("The delivery change applies"), int32(LDProgression::ApplySetDelivery(Definitions, Flying, 0, GroundQ, Rest,
        Thrown, Replaced, Reclaimed)), int32(ELDGrowthReason::None));
    bGood &= TestTrue(TEXT("连珠炮 and both 地雷 move to the throw"), Reclaimed.IsEmpty()
        && Algo::CountIf(Thrown.Cards, [&GroundQ](const FLDCardInstance& Card) { return Card.Target.Active == GroundQ; }) == 3);

    // The compile fires the barrage beside a repeat and a fan; however many copies stack, the cast stays within the cap.
    const auto Compile = [&](FName Active, TArray<FName> Cards, FLDCombatActiveTerms& Terms)
    {
        const FLDDemoAbilityDefinition* Host = nullptr;
        if (!Content->FindAbilityByName(Active, Host, Error) || !Host) { return false; }
        const FLDDemoAbilityValues* Base = Content->FindValues(*Host, 1);
        if (!Base) { return false; }
        FLDAttributeProjection Projection;
        uint16 Serial = 1;
        for (const FName Id : Cards)
        {
            FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = Id;
            Term.Serial = Serial++;
            Term.TargetKind = ELDCardTargetKind::Skill;
            Term.Active = Active;
            Term.Level = 1;
        }
        Terms = FLDCombatActiveTerms();
        Terms.Target = Host->Target;
        Terms.WindupMs = Host->WindupMs;
        Terms.Values = *Base;
        FLDCombatSourceRef Source;
        Source.Kind = ELDCombatSourceKind::Learned;
        Source.DefinitionId = Active;
        return LDCombatSourceRules::CompileCardActive(Projection, Source, Content.Get(), Terms, Error);
    };
    const auto FanOf = [](const FLDCombatActiveTerms& Terms)
    {
        const FLDDemoEffectDefinition* Row = Terms.Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
            { return Effect.GetOp() == ELDDemoEffectOp::ProjectileFan; });
        return Row ? FMath::Max(Row->Count, 1) : 1;
    };
    const auto Spawned = [&FanOf](const FLDCombatActiveTerms& Terms)
    { return (1 + Terms.AutoRecasts) * FMath::Max(Terms.BarrageShots, 1) * FanOf(Terms); };
    FLDCombatActiveTerms Combo, Piled;
    if (!TestTrue(TEXT("连珠炮 + 再来一遍 + 天女散花 compiles: ") + Error, Compile(FlightQ, {RapidId, EncoreId, FanId}, Combo))) { return false; }
    bGood &= TestTrue(TEXT("It fires a barrage, repeats it and fans every shot"), Combo.BarrageShots > 1 && Combo.AutoRecasts == 1
        && FanOf(Combo) > 1 && Spawned(Combo) <= LDSkillCraft::MaxProjectilesPerCast);
    TArray<FName> Pile = {RapidId};
    for (int32 Copy = 0; Copy < 6; ++Copy) { Pile.Add(EncoreId); Pile.Add(FanId); }
    if (!TestTrue(TEXT("A pile of repeats and fans compiles: ") + Error, Compile(FlightQ, Pile, Piled))) { return false; }
    bGood &= TestTrue(FString::Printf(TEXT("The pile stays within the cap (%d releases x %d flights)"),
        (1 + Piled.AutoRecasts) * Piled.BarrageShots, FanOf(Piled)), Piled.BarrageShots > 1 && Piled.AutoRecasts >= 1
        && Spawned(Piled) <= LDSkillCraft::MaxProjectilesPerCast);
    return bGood;
}

namespace LDSkillCraftTestDetail
{
    // A level-1 crafted skill Active of the approved catalog with Cards (copies repeat; Elements in the same order) compiled the
    // way the server compiles a release (LDCombatSourceRules::CompileCardActive).
    bool CompileApproved(const TSharedPtr<const FLDDemoContentSnapshot>& Content, FName Active, TConstArrayView<FName> Cards,
        TConstArrayView<ELDDemoElement> Elements, FLDCombatActiveTerms& Terms, FString& Error)
    {
        const FLDDemoAbilityDefinition* Host = nullptr;
        if (!Content->FindAbilityByName(Active, Host, Error) || !Host) { return false; }
        const FLDDemoAbilityValues* Base = Content->FindValues(*Host, 1);
        if (!Base) { Error = TEXT("no level-1 values"); return false; }
        FLDAttributeProjection Projection;
        uint16 Serial = 1;
        for (int32 Index = 0; Index < Cards.Num(); ++Index)
        {
            FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = Cards[Index];
            Term.Serial = Serial++;
            Term.TargetKind = ELDCardTargetKind::Skill;
            Term.Active = Active;
            Term.Element = Elements.IsValidIndex(Index) ? Elements[Index] : ELDDemoElement::None;
            Term.Level = 1;
        }
        Terms = FLDCombatActiveTerms();
        Terms.Target = Host->Target;
        Terms.WindupMs = Host->WindupMs;
        Terms.Values = *Base;
        FLDCombatSourceRef Source;
        Source.Kind = ELDCombatSourceKind::Learned;
        Source.DefinitionId = Active;
        return LDCombatSourceRules::CompileCardActive(Projection, Source, Content.Get(), Terms, Error);
    }
}

// 配方 1C (PO 2026-12): every recipe a skill's cards complete acts (one card copy counts toward each); a wider completed recipe
// supersedes one it contains; the compiled skill carries the rows of each and the HUD names them all.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftRecipeStackingTest, "Lockdown.Rules.SkillCraft.RecipeStacking",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftRecipeStackingTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const auto RecipeOf = [&Definitions](const TCHAR* Id)
    { return Definitions.Recipes.FindByPredicate([Id](const FLDDemoRecipeDefinition& Recipe) { return Recipe.Id == Id; }); };
    const FLDDemoRecipeDefinition* BlackHole = RecipeOf(TEXT("recipe_black_hole"));
    const FLDDemoRecipeDefinition* Whirlpool = RecipeOf(TEXT("recipe_whirlpool"));
    const FLDDemoRecipeDefinition* Horizon = RecipeOf(TEXT("recipe_event_horizon"));
    if (!TestTrue(TEXT("The catalog holds 黑洞, 漩涡 and 奇点"), BlackHole && Whirlpool && Horizon)) { return false; }
    const FName Ground(TEXT("craft_q_ground")), Gravity(TEXT("build_gravity")), Ice(TEXT("build_ice"));
    const ELDDemoTargetMode Mode = ELDDemoTargetMode::GroundPoint;

    // Two independent recipes on one skill: 引力 + 冰(火) is 黑洞, 引力 + 冰(水) is 漩涡; the one 引力 counts toward both.
    const TArray<FName> Both{Gravity, Ice, Ice};
    const TArray<ELDDemoElement> BothElements{ELDDemoElement::None, ELDDemoElement::Fire, ELDDemoElement::Water};
    TArray<const FLDDemoRecipeDefinition*> Completed;
    LDSkillCraft::MatchRecipes(Definitions.Recipes, Mode, Both, BothElements, Completed);
    bool bGood = TestTrue(TEXT("Both independent recipes complete"), Completed.Num() == 2 && Completed.Contains(BlackHole)
        && Completed.Contains(Whirlpool));
    bGood &= TestFalse(TEXT("Neither contains the other"), LDSkillCraft::Supersedes(*BlackHole, *Whirlpool)
        || LDSkillCraft::Supersedes(*Whirlpool, *BlackHole));
    TArray<bool> Waived;
    LDSkillCraft::RecipeWaivers(Completed, Both, BothElements, Waived);
    bGood &= TestTrue(TEXT("Every card of both recipes is a component copy"), Waived == TArray<bool>{true, true, true});

    // A wider recipe supersedes the one it contains: 引力 x2 + 冰(火) completes 奇点 alone, not 黑洞 beside it.
    const TArray<FName> Wide{Gravity, Gravity, Ice};
    const TArray<ELDDemoElement> WideElements{ELDDemoElement::None, ELDDemoElement::None, ELDDemoElement::Fire};
    LDSkillCraft::MatchRecipes(Definitions.Recipes, Mode, Wide, WideElements, Completed);
    bGood &= TestTrue(TEXT("奇点 supersedes 黑洞"), Completed.Num() == 1 && Completed[0] == Horizon
        && LDSkillCraft::Supersedes(*Horizon, *BlackHole) && !LDSkillCraft::Supersedes(*BlackHole, *Horizon));
    bGood &= TestTrue(TEXT("The headline recipe is the widest"), LDSkillCraft::MatchRecipe(Definitions.Recipes, Mode, Wide, WideElements) == Horizon);

    // The compiled skill carries both recipes' rows: 黑洞's burning, crushing ground and 漩涡's soaking on the one 引力 zone.
    FLDCombatActiveTerms Terms;
    FString Error;
    if (!TestTrue(TEXT("Both recipes compile: ") + Error, CompileApproved(Content, Ground, Both, BothElements, Terms, Error))) { return false; }
    bGood &= TestTrue(TEXT("黑洞's and 漩涡's ground rows are both on the skill"), Find(Terms.Values, ELDDemoEffectOp::ZoneBurn)
        && Find(Terms.Values, ELDDemoEffectOp::ZoneDamage) && Find(Terms.Values, ELDDemoEffectOp::ZoneWet));
    const FLDDemoAbilityDefinition* Host = nullptr;
    if (!TestTrue(TEXT("The ground Q exists"), Content->FindAbilityByName(Ground, Host, Error) && Host)) { return false; }
    bGood &= TestEqual(TEXT("The crafted name joins both recipe names"), LDHUD::CraftedName(Definitions, *Host, Both, BothElements),
        LDHUD::ContentName(&Definitions, BlackHole->Id) + TEXT("·") + LDHUD::ContentName(&Definitions, Whirlpool->Id));
    return bGood;
}

// 配方 1C 成方免代价 (PO 2026-12): the component copies of a completed recipe pay no craft_cost momentum, bound health or windup
// on that skill (a further copy pays); 血契's hp_cost stays; the server's compile, the HUD preview and hover, the install check
// and the hover's saving read the one rule (LDSkillCraft::WaiveCraftCost).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftRecipeCostWaiverTest, "Lockdown.Rules.SkillCraft.RecipeCostWaiver",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftRecipeCostWaiverTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    // The rule on one row.
    FLDDemoEffectDefinition Cost = Row(ELDDemoEffectOp::CraftCost);
    Cost.BaseP2 = 600;
    Cost.RatioBp = 400;
    Cost.DelayMs = 150;
    Cost.AmountMs = 1000;
    Cost.SecondaryRatioBp = 3000;
    Cost.SecondaryDurationMs = 3000;
    Cost.MultiplierBp = 1500;
    bool bGood = TestTrue(TEXT("A craft_cost row binds no momentum, health or windup once waived"), LDSkillCraft::WaiveCraftCost(Cost)
        && Cost.BaseP2 == 0 && Cost.RatioBp == 0 && Cost.DelayMs == 0);
    bGood &= TestTrue(TEXT("Its cooldown, self slow and vulnerability stay"), Cost.AmountMs == 1000 && Cost.SecondaryRatioBp == 3000
        && Cost.SecondaryDurationMs == 3000 && Cost.MultiplierBp == 1500);
    FLDDemoEffectDefinition PactCost = Row(ELDDemoEffectOp::HpCost);
    PactCost.RatioBp = 30;
    bGood &= TestTrue(TEXT("血契's hp_cost is no craft cost"), !LDSkillCraft::WaiveCraftCost(PactCost) && PactCost.RatioBp == 30);
    // The component copies: an entry naming an element takes its copy first; a surplus copy pays.
    FLDDemoRecipeDefinition Named;
    const FName Y(TEXT("test_y"));
    Named.Cards = {FLDDemoRecipeCard(Y, 1), FLDDemoRecipeCard(Y, 1, ELDDemoElement::Fire)};
    const FLDDemoRecipeDefinition* NamedOnly[] = {&Named};
    TArray<bool> Waived;
    LDSkillCraft::RecipeWaivers(NamedOnly, {Y, Y, Y}, {ELDDemoElement::Water, ELDDemoElement::Fire, ELDDemoElement::None}, Waived);
    bGood &= TestTrue(TEXT("The fire entry takes the fire copy, the other entry the first left, the third copy pays"),
        Waived == TArray<bool>{true, true, false});

    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const FName Targeted(TEXT("craft_q_targeted")), Leech(TEXT("build_leech")), Pump(TEXT("build_pump")), Pact(TEXT("build_blood_pact"));
    const FLDDemoCardDefinition* LeechCard = nullptr;
    const FLDDemoAbilityDefinition* Host = nullptr;
    FString Error;
    if (!TestTrue(TEXT("The catalog holds 吸血 and the targeted Q"), Content->FindCardByName(Leech, LeechCard, Error) && LeechCard
        && Content->FindAbilityByName(Targeted, Host, Error) && Host)) { return false; }
    const int64 Each = LDSkillCraft::MomentumCostP2(*LeechCard);
    // 吸血 x2 completes 吸血鬼: both copies' momentum is waived; a third copy past the recipe pays its own.
    FLDCombatActiveTerms Bare, One, Two, Three;
    if (!TestTrue(TEXT("The leech skills compile: ") + Error, CompileApproved(Content, Targeted, {}, {}, Bare, Error)
        && CompileApproved(Content, Targeted, {Leech}, {}, One, Error) && CompileApproved(Content, Targeted, {Leech, Leech}, {}, Two, Error)
        && CompileApproved(Content, Targeted, {Leech, Leech, Leech}, {}, Three, Error))) { return false; }
    bGood &= TestTrue(TEXT("One 吸血 pays its momentum"), Each > 0 && One.Values.MomentumCostP2 == Bare.Values.MomentumCostP2 + Each);
    bGood &= TestEqual(TEXT("吸血鬼's two copies pay none"), Two.Values.MomentumCostP2, Bare.Values.MomentumCostP2);
    bGood &= TestEqual(TEXT("A third copy past the recipe pays its own"), Three.Values.MomentumCostP2, Bare.Values.MomentumCostP2 + Each);
    // 振奋 x2 completes 杀红眼: the health both copies bind is waived.
    FLDCombatActiveTerms OnePump, TwoPumps;
    if (!TestTrue(TEXT("The pump skills compile: ") + Error, CompileApproved(Content, Targeted, {Pump}, {}, OnePump, Error)
        && CompileApproved(Content, Targeted, {Pump, Pump}, {}, TwoPumps, Error))) { return false; }
    const auto BoundHealth = [](const FLDCombatActiveTerms& Terms)
    {
        const FLDDemoEffectDefinition* Bound = Find(Terms.Values, ELDDemoEffectOp::CraftCost);
        return Bound ? Bound->RatioBp : int64(0);
    };
    bGood &= TestTrue(TEXT("杀红眼 waives the health 振奋 binds"), BoundHealth(OnePump) > 0 && BoundHealth(TwoPumps) == 0);
    // 血契 + 吸血 complete 放血: the windup 血契 adds and 吸血's momentum are waived, 血契's health payment stays.
    FLDCombatActiveTerms PactOnly, Bloodletting;
    if (!TestTrue(TEXT("The pact skills compile: ") + Error, CompileApproved(Content, Targeted, {Pact}, {}, PactOnly, Error)
        && CompileApproved(Content, Targeted, {Pact, Leech}, {}, Bloodletting, Error))) { return false; }
    bGood &= TestTrue(TEXT("放血 keeps 血契's health payment"), PactOnly.HPCostBpPerMomentum > 0
        && Bloodletting.HPCostBpPerMomentum == PactOnly.HPCostBpPerMomentum);
    bGood &= TestTrue(TEXT("放血 pays no extra windup or momentum"), PactOnly.WindupMs > One.WindupMs && Bloodletting.WindupMs == One.WindupMs
        && Bloodletting.Values.MomentumCostP2 == Bare.Values.MomentumCostP2);

    // One formula: the HUD preview and hover charge what the server compiles, the install check quotes it, and the hover says
    // how much the recipe saved.
    const TArray<FName> Pair{Leech, Leech};
    const LDHUD::FCraftTerms Preview = LDHUD::CraftTerms(Definitions, *Host, 1, Pair);
    bGood &= TestTrue(TEXT("The HUD preview charges what the server compiles"), Preview.bValid
        && Preview.Values.MomentumCostP2 == Two.Values.MomentumCostP2 && Preview.WindupMs == Two.WindupMs);
    const LDHUD::FCraftDescription Hover = LDHUD::CraftDescription(Definitions, *Host, LDHUD::FCardStats(), Pair);
    bGood &= TestTrue(TEXT("The hover's cost is the compiled one and states the saving"), Hover.bKnown
        && Hover.Numbers.MomentumCostP2 == Two.Values.MomentumCostP2
        && Hover.Lines.ContainsByPredicate([](const FString& Line) { return Line.StartsWith(TEXT("成方免代价：省 ")); }));
    bGood &= TestEqual(TEXT("The saving is both copies' momentum"), LDHUD::RecipeSavedMomentumP2(Definitions, *Host, Pair), 2 * Each);
    FLDGrowthBuild Build = LDProgression::StartBuild(Definitions);
    Build.Actives = {{Targeted, 0}};
    FLDCardInstance& Held = Build.Cards.AddDefaulted_GetRef();
    Held.Serial = Build.NextCardSerial++;
    Held.Id = Leech;
    Held.Target.Kind = ELDCardTargetKind::Skill;
    Held.Target.Active = Targeted;
    FLDCardTarget OnQ;
    OnQ.Kind = ELDCardTargetKind::Skill;
    OnQ.Active = Targeted;
    const LDProgression::FInstallCheck Check = LDProgression::CheckInstall(Definitions, Build, Leech, OnQ);
    bGood &= TestTrue(TEXT("The install check quotes the compiled cost"), Check.Fit == LDProgression::EInstallFit::Fits
        && Check.CostP2 == Two.Values.MomentumCostP2);
    return bGood;
}

// 配方豁免 (PO 2026-12): only the delivery's own rows, the installed build cards and 王牌·E make a heavy move; a stun, push or
// any control a completed recipe adds never raises a quick Q/W to its carrier's commitment window nor marks its look. The
// server's windup, the Commit mark every observer reads and the build page preview share the one rule (LDCastLook::HeavyMoveOf
// over the composed rows, FLDDemoEffectDefinition::RecipeShareBp).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftRecipeHeavyExemptTest, "Lockdown.Rules.SkillCraft.RecipeHeavyExempt",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftRecipeHeavyExemptTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftTestDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDTestApprovedFixture::Read(*this, Content)) { return false; }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const LDCastLook::FThreatTerms Threat = LDCastLook::ThreatTermsOf(Definitions.Parameters, 1, 0, 0, 0);
    const int64 GroundWindowMs = LDCombatSourceRules::CommitWindowMs(Definitions.Parameters.Grammar, ELDDemoTargetMode::GroundPoint);
    const auto IsHeavy = [&Threat](const FLDCombatActiveTerms& Terms)
    { return LDCastLook::HeavyMoveOf(Terms.Values, Threat.CommitDisplaceCm, Terms.bAceEmpowered).bHeavy; };
    const auto Commits = [&Threat](const FLDDemoTargetDefinition& Target, const FLDDemoAbilityValues& Values, bool bAce)
    { return LDCastLook::Marks(LDCastLook::Compose(Target, Values, 10000, {}, Threat, {}, false, bAce), LDCastLook::Commit); };
    const FName QGround(TEXT("craft_q_ground")), WGround(TEXT("craft_w_ground")), EGround(TEXT("craft_e_ground"));
    const FName Mine(TEXT("build_mine")), Snare(TEXT("build_snare")), Leap(TEXT("build_leap")), Ice(TEXT("build_ice")),
        Shove(TEXT("build_heavy"));
    FString Error;
    bool bGood = TestTrue(TEXT("The ground window is the carrier's commitment"), GroundWindowMs > 0);

    // 地雷 x2 completes 地雷阵, whose stun lands: on a quick Q or W it keeps the light windup (both mines are its component
    // copies, so the blank's own), no Commit mark, and the preview and hover show the windup the server compiles.
    for (const FName Quick : {QGround, WGround})
    {
        const FLDDemoAbilityDefinition* QuickHost = nullptr;
        FLDCombatActiveTerms Minefield;
        if (!TestTrue(Quick.ToString() + TEXT(" with two mines compiles: ") + Error, Content->FindAbilityByName(Quick, QuickHost, Error)
            && QuickHost && CompileApproved(Content, Quick, {Mine, Mine}, {}, Minefield, Error))) { return false; }
        const FLDDemoEffectDefinition* Stun = Find(Minefield.Values, ELDDemoEffectOp::Stun);
        bGood &= TestTrue(Quick.ToString() + TEXT(": 地雷阵's stun lands"), Stun && Stun->DurationMs > 0);
        bGood &= TestTrue(Quick.ToString() + TEXT(": the recipe's stun keeps the light windup"),
            QuickHost->WindupMs < GroundWindowMs && Minefield.WindupMs == QuickHost->WindupMs);
        bGood &= TestTrue(Quick.ToString() + TEXT(": no heavy move, no Commit mark"), !Minefield.bAceEmpowered && !IsHeavy(Minefield)
            && !Commits(Minefield.Target, Minefield.Values, false));
        const TArray<FName> Cards{Mine, Mine};
        const LDHUD::FCraftTerms Preview = LDHUD::CraftTerms(Definitions, *QuickHost, 1, Cards);
        bGood &= TestTrue(Quick.ToString() + TEXT(": the build page preview winds up as the server and marks no heavy move"),
            Preview.bValid && Preview.WindupMs == Minefield.WindupMs && !Preview.bAce
            && !Commits(Preview.Target, Preview.Values, Preview.bAce));
        const LDHUD::FCraftDescription Hover = LDHUD::CraftDescription(Definitions, *QuickHost, LDHUD::FCardStats(), Cards);
        bGood &= TestTrue(Quick.ToString() + TEXT(": the hover winds up as the server"), Hover.bKnown
            && Hover.Numbers.WindupMs == Minefield.WindupMs);
    }

    // 陨石 lengthens a card's 200 cm push past COMBAT.CommitDisplaceCm and stuns: only the card's own part of the push counts, so
    // the skill winds up as the card alone does.
    FLDCombatActiveTerms Meteor, Pushed;
    if (!TestTrue(TEXT("The meteor skills compile: ") + Error, CompileApproved(Content, QGround, {Leap, Ice, Shove}, {}, Meteor, Error)
        && CompileApproved(Content, QGround, {Shove}, {}, Pushed, Error))) { return false; }
    const FLDDemoEffectDefinition* Push = Find(Meteor.Values, ELDDemoEffectOp::Knockback);
    const double PushCm = Push && Push->DistanceCm.Denominator > 0 ? double(Push->DistanceCm.Numerator) / double(Push->DistanceCm.Denominator) : 0.;
    bGood &= TestTrue(TEXT("陨石's push carries the card's past the heavy threshold, and stuns"), PushCm >= Threat.CommitDisplaceCm
        && Find(Meteor.Values, ELDDemoEffectOp::Stun) != nullptr);
    bGood &= TestTrue(TEXT("Only the card's push counts: as light as the card alone"), !IsHeavy(Meteor) && !IsHeavy(Pushed)
        && Meteor.WindupMs == Pushed.WindupMs && Meteor.WindupMs < GroundWindowMs && !Commits(Meteor.Target, Meteor.Values, false));

    // An installed heavy card stays heavy beside the recipe (绊索's own stun), and so does any 王牌·E release.
    FLDCombatActiveTerms Snared, Ace;
    if (!TestTrue(TEXT("The heavy skills compile: ") + Error, CompileApproved(Content, QGround, {Mine, Mine, Snare}, {}, Snared, Error)
        && CompileApproved(Content, EGround, {Mine, Mine}, {}, Ace, Error))) { return false; }
    bGood &= TestTrue(TEXT("A card's own stun still commits the ground window"), IsHeavy(Snared) && Snared.WindupMs >= GroundWindowMs
        && Commits(Snared.Target, Snared.Values, false));
    bGood &= TestTrue(TEXT("王牌·E's 地雷阵 still commits the ground window"), Ace.bAceEmpowered && IsHeavy(Ace)
        && Ace.WindupMs == GroundWindowMs && Commits(Ace.Target, Ace.Values, true));
    return bGood;
}

#endif
