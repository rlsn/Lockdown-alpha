#include "Combat/LDSkillCraft.h"
#include "Combat/LDAttributeProjection.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDProgressionRules.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

// Composer invariants over the approved catalog: every build card against every crafted delivery, no ids hard-coded.
namespace LDSkillCraftInvariantDetail
{
    struct FCatalogSet
    {
        TArray<const FLDDemoAbilityDefinition*> Blanks;
        TArray<const FLDDemoCardDefinition*> Cards;
    };

    bool ReadSet(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& Content, FCatalogSet& Out)
    {
        if (!LDTestApprovedFixture::Read(Test, Content)) { return false; }
        for (const FLDDemoAbilityDefinition& Ability : Content->Get().Abilities) { Out.Blanks.Add(&Ability); }
        for (const FLDDemoCardDefinition& Card : Content->Get().Cards) { if (Card.Form == ELDCardForm::Build) { Out.Cards.Add(&Card); } }
        return Test.TestTrue(TEXT("The approved catalog has crafted blanks and build cards"), !Out.Blanks.IsEmpty() && !Out.Cards.IsEmpty());
    }

    struct FComposed
    {
        FLDDemoAbilityValues Values;
        int64 WindupMs = 0;
    };

    // The blank at Level with Cards (copies repeat) installed on it, folded by the composer.
    bool Compose(const FLDDemoContentSnapshot& Content, const FLDDemoAbilityDefinition& Blank, TConstArrayView<const FLDDemoCardDefinition*> Cards,
        uint8 Level, FComposed& Out, FString& Error)
    {
        const FLDDemoAbilityValues* Base = Content.FindValues(Blank, Level);
        if (!Base)
        {
            Error = FString::Printf(TEXT("%s has no values for level %u"), *Blank.Id, uint32(Level));
            return false;
        }
        const FName Host(*Blank.Id);
        FLDAttributeProjection Projection;
        uint16 Serial = 1;
        for (const FLDDemoCardDefinition* Card : Cards)
        {
            FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
            Term.CardId = FName(*Card->Id);
            Term.Serial = Serial++;
            Term.TargetKind = ELDCardTargetKind::Skill;
            Term.Active = Host;
            Term.Level = Level;
        }
        Out.Values = *Base;
        Out.WindupMs = Blank.WindupMs;
        return LDSkillCraft::Compose(Projection, Host, Content, Blank.Target.Mode, Out.Values, Out.WindupMs, Error);
    }

    const FLDDemoEffectDefinition* Find(const FLDDemoAbilityValues& Values, ELDDemoEffectOp Op)
    {
        return Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Op; });
    }

    // The row of Like's operation; a composed zone row is one per card layer (an authored row has no layer yet).
    const FLDDemoEffectDefinition* FindLike(const FLDDemoAbilityValues& Values, const FLDDemoEffectDefinition& Like)
    {
        return Values.Effects.FindByPredicate([&Like](const FLDDemoEffectDefinition& Effect)
            { return Effect.GetOp() == Like.GetOp() && (Like.Layer == 0 || Effect.Layer == Like.Layer); });
    }

    bool SameCm(const FLDDemoRational& A, const FLDDemoRational& B)
    {
        if (A.Denominator <= 0 || B.Denominator <= 0) { return A.Denominator == B.Denominator && A.Numerator == B.Numerator; }
        return A.Numerator * B.Denominator == B.Numerator * A.Denominator;
    }

    // Timed stats of a self buff, one row per stat in any order.
    bool SameStats(const TArray<FLDDemoStatBonus>& A, const TArray<FLDDemoStatBonus>& B)
    {
        if (A.Num() != B.Num()) { return false; }
        for (const FLDDemoStatBonus& Left : A)
        {
            const FLDDemoStatBonus* Right = B.FindByPredicate([&Left](const FLDDemoStatBonus& Row) { return Row.Stat == Left.Stat; });
            if (!Right || Right->Amount != Left.Amount || !SameCm(Right->Cm, Left.Cm)) { return false; }
        }
        return true;
    }

    // Every field of the row: AddCopy merges most of them per op, and the first copy of a card-row op (impact_magic ... charge)
    // takes the whole authored row, so any field can carry an order dependence.
    bool SameRow(const FLDDemoEffectDefinition& A, const FLDDemoEffectDefinition& B)
    {
        return A.GetOp() == B.GetOp() && A.BaseP2 == B.BaseP2 && A.ADRatioBp == B.ADRatioBp && A.APRatioBp == B.APRatioBp
            && A.MaxHPRatioBp == B.MaxHPRatioBp && A.ResistRatioBp == B.ResistRatioBp
            && A.DurationMs == B.DurationMs && A.DelayMs == B.DelayMs && A.RatioBp == B.RatioBp
            && SameCm(A.DistanceCm, B.DistanceCm) && SameCm(A.RadiusCm, B.RadiusCm) && SameStats(A.Stats, B.Stats)
            && A.ArmorRatioBp == B.ArmorRatioBp && A.IntervalMs == B.IntervalMs && A.CriticalMultiplierBp == B.CriticalMultiplierBp
            && A.Trigger == B.Trigger && A.AmountMs == B.AmountMs && A.MultiplierBp == B.MultiplierBp && A.Count == B.Count
            && A.BasicCount == B.BasicCount && A.SecondaryRatioBp == B.SecondaryRatioBp && A.SecondaryDurationMs == B.SecondaryDurationMs
            && A.LimitP2 == B.LimitP2 && SameCm(A.StepRate, B.StepRate) && A.Element == B.Element && SameCm(A.AngleDegrees, B.AngleDegrees)
            && A.CostRatioBp == B.CostRatioBp && A.ExtraDurationMs == B.ExtraDurationMs && SameCm(A.ExtraDistanceCm, B.ExtraDistanceCm)
            && A.bCenterOnly == B.bCenterOnly && A.bReverse == B.bReverse && A.bAsDash == B.bAsDash && A.bAlwaysCrit == B.bAlwaysCrit
            && A.DeliveryMask == B.DeliveryMask && A.ScaleStat == B.ScaleStat && A.ScaleTerm == B.ScaleTerm && A.Layer == B.Layer;
    }

    // Identical terms regardless of row order (the composer keeps one row per payload operation, one per damage component).
    bool Same(const FComposed& A, const FComposed& B)
    {
        if (A.WindupMs != B.WindupMs || A.Values.MomentumCostP2 != B.Values.MomentumCostP2 || A.Values.CooldownMs != B.Values.CooldownMs
            || A.Values.Effects.Num() != B.Values.Effects.Num())
        { return false; }
        for (const FLDDemoEffectDefinition& Left : A.Values.Effects)
        {
            // Both sides are composed: rows pair by their whole content, since one op can hold several rows on one layer
            // (a card's ground_mark and a recipe's ground_mark of another element).
            if (!B.Values.Effects.ContainsByPredicate([&Left](const FLDDemoEffectDefinition& Effect) { return SameRow(Left, Effect); }))
            { return false; }
        }
        return true;
    }

    // The card's authored rows of Op summed (level 1 grows nothing; craft costs never grow).
    struct FCardSums
    {
        int64 MomentumP2 = 0, CooldownMs = 0, WindupMs = 0;
    };

    FCardSums CraftCosts(const FLDDemoCardDefinition& Card)
    {
        FCardSums Out;
        for (const FLDDemoEffectDefinition& Effect : Card.Effects)
        {
            if (Effect.GetOp() != ELDDemoEffectOp::CraftCost) { continue; }
            Out.MomentumP2 += Effect.BaseP2;
            Out.CooldownMs += Effect.AmountMs;
            Out.WindupMs += Effect.DelayMs;
        }
        return Out;
    }

    TArray<const FLDDemoCardDefinition*> Fitting(const FCatalogSet& Set, const FLDDemoAbilityDefinition& Blank)
    {
        return Set.Cards.FilterByPredicate([&Blank](const FLDDemoCardDefinition* Card) { return LDSkillCraft::Fits(Blank.Target.Mode, *Card); });
    }

    // 配方 1C 成方免代价: how many of Copies copies of Card on a skill of Mode are component copies of the recipes they complete
    // (LDSkillCraft::MatchRecipes, RecipeWaivers): the composer charges their craft_cost no momentum and no windup.
    int32 WaivedCopies(const FLDDemoContentDefinitions& Content, ELDDemoTargetMode Mode, const FLDDemoCardDefinition& Card, int32 Copies)
    {
        TArray<FName> Ids;
        Ids.Init(FName(*Card.Id), Copies);
        TArray<const FLDDemoRecipeDefinition*> Completed;
        LDSkillCraft::MatchRecipes(Content.Recipes, Mode, Ids, {}, Completed);
        TArray<bool> Waived;
        LDSkillCraft::RecipeWaivers(Completed, Ids, {}, Waived);
        int32 Out = 0;
        for (const bool bWaived : Waived) { Out += bWaived ? 1 : 0; }
        return Out;
    }

    // A payment card rewrites the bound cost instead of adding to it (梭哈 pays the whole bar), so the cost sums and floors
    // below leave it out.
    bool RewritesCost(const FLDDemoCardDefinition& Card)
    {
        return Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
            { return Effect.GetOp() == ELDDemoEffectOp::AllIn; });
    }

    // No composed cost or time falls below the blank's, and none leaves the nonnegative int64 domain.
    bool Floors(const FComposed& Composed, const FLDDemoAbilityValues& Base, int64 BaseWindupMs)
    {
        return Composed.Values.MomentumCostP2 >= Base.MomentumCostP2 && Composed.Values.CooldownMs >= Base.CooldownMs
            && Composed.WindupMs >= BaseWindupMs;
    }

    bool InDomain(const FComposed& Composed)
    {
        if (Composed.Values.MomentumCostP2 < 0 || Composed.Values.CooldownMs < 0 || Composed.WindupMs < 0) { return false; }
        for (const FLDDemoEffectDefinition& Effect : Composed.Values.Effects)
        {
            if (Effect.BaseP2 < 0 || Effect.ADRatioBp < 0 || Effect.APRatioBp < 0 || Effect.MaxHPRatioBp < 0
                || Effect.Count < 0 || Effect.RatioBp < 0 || Effect.DurationMs < 0 || Effect.DistanceCm.Numerator < 0)
            { return false; }
        }
        return true;
    }
}

// (a) Every build card on every crafted delivery either fits or is refused by Fits; the install rule agrees, a fitting card
// composes, and a refused one is refused by the composer too (never installed to do nothing).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftInvariantFitTest, "Lockdown.Rules.SkillCraft.InvariantFit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftInvariantFitTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftInvariantDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FCatalogSet Set;
    if (!ReadSet(*this, Content, Set)) { return false; }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    bool bGood = true;
    for (const FLDDemoAbilityDefinition* Blank : Set.Blanks)
    {
        FLDGrowthBuild Build = LDProgression::StartBuild(Definitions);
        // A crafted row lives in its own slot (LDProgression::CraftedSlot).
        Build.Actives = {{FName(*Blank->Id), uint8(FMath::Max(LDProgression::CraftedSlot(*Blank), 0))}};
        for (const FLDDemoCardDefinition* Card : Set.Cards)
        {
            const FString Pair = Card->Id + TEXT(" on ") + Blank->Id;
            const bool bFits = LDSkillCraft::Fits(Blank->Target.Mode, *Card);
            FLDCardTarget Target;
            Target.Kind = ELDCardTargetKind::Skill;
            Target.Active = FName(*Blank->Id);
            // A card that offers elements goes in with one of them.
            Target.Element = Card->ChooseElements.IsEmpty() ? ELDDemoElement::None : Card->ChooseElements[0];
            const ELDGrowthReason Reason = LDProgression::CardTargetReason(Definitions, Build, FName(*Card->Id), Target);
            bGood &= TestTrue(Pair + TEXT(": the install rule agrees with Fits"), (Reason == ELDGrowthReason::None) == bFits);
            FComposed Composed;
            FString Error;
            const bool bComposed = Compose(*Content, *Blank, {Card}, 1, Composed, Error);
            bGood &= TestTrue(Pair + TEXT(": composes exactly when it fits ") + Error, bComposed == bFits);
        }
    }
    return bGood;
}

// (b) Every permutation of every 3-card multiset of fitting cards composes to identical terms.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftInvariantOrderTest, "Lockdown.Rules.SkillCraft.InvariantOrder",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftInvariantOrderTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftInvariantDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FCatalogSet Set;
    if (!ReadSet(*this, Content, Set)) { return false; }
    const uint8 Level = uint8(FMath::Clamp(Content->Get().Progression.MaxLevel, 1, int32(MAX_uint8)));
    static const int32 Orders[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
    bool bGood = true;
    int32 Checked = 0;
    for (const FLDDemoAbilityDefinition* Blank : Set.Blanks)
    {
        const TArray<const FLDDemoCardDefinition*> Cards = Fitting(Set, *Blank);
        for (int32 I = 0; I < Cards.Num(); ++I)
        for (int32 J = I; J < Cards.Num(); ++J)
        for (int32 K = J; K < Cards.Num(); ++K)
        {
            const FLDDemoCardDefinition* Multiset[3] = {Cards[I], Cards[J], Cards[K]};
            const FString Label = FString::Printf(TEXT("%s + %s + %s on %s"), *Cards[I]->Id, *Cards[J]->Id, *Cards[K]->Id, *Blank->Id);
            FComposed First;
            FString Error;
            if (!TestTrue(Label + TEXT(" composes ") + Error, Compose(*Content, *Blank, {Multiset[0], Multiset[1], Multiset[2]}, Level, First, Error)))
            { bGood = false; continue; }
            bool bSame = true;
            for (const auto& Order : Orders)
            {
                FComposed Other;
                bSame &= Compose(*Content, *Blank, {Multiset[Order[0]], Multiset[Order[1]], Multiset[Order[2]]}, Level, Other, Error)
                    && Same(First, Other);
            }
            bGood &= TestTrue(Label + TEXT(": every order composes the same skill"), bSame);
            ++Checked;
        }
    }
    return TestTrue(TEXT("Some multiset was checked"), Checked > 0) && bGood;
}

// (c) N copies of one card cost exactly N x its bound cost and follow each payload's merge rule (COMBAT_AND_GROWTH 白板技能合成):
// damage, zone damage, shield and heal packages, stun/slow durations, knockback, pull and dash-back distances and momentum
// gains add once per copy (Phase 2E: the second and later copies at CARDS.DuplicateCopyShare unless their recipe asks for them);
// burn/breach/zone-burn stacks add N times; an area takes the largest radius with its duration and pulses N
// times; a bag adds its duration, a trap lays one mine per copy with one copy's life, both keep their largest radius and
// the throw's impact; a shield keeps its longest duration; elements and the other once-only payloads stay one row. (d) The composed cost
// and times never fall below the blank's.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftInvariantCopiesTest, "Lockdown.Rules.SkillCraft.InvariantCopies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftInvariantCopiesTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftInvariantDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FCatalogSet Set;
    if (!ReadSet(*this, Content, Set)) { return false; }
    // Level 1: the growth factor is 1, so a copy adds its authored amounts.
    const uint8 Level = 1;
    bool bGood = true;
    for (const FLDDemoAbilityDefinition* Blank : Set.Blanks)
    {
        const FLDDemoAbilityValues* Base = Content->FindValues(*Blank, Level);
        if (!TestNotNull(Blank->Id + TEXT(" has level-1 values"), Base)) { bGood = false; continue; }
        for (const FLDDemoCardDefinition* Card : Fitting(Set, *Blank))
        {
            if (RewritesCost(*Card)) { continue; }
            const FCardSums Cost = CraftCosts(*Card);
            for (int64 N = 1; N <= 3; ++N)
            {
                const FString Label = FString::Printf(TEXT("%lld x %s on %s"), N, *Card->Id, *Blank->Id);
                TArray<const FLDDemoCardDefinition*> Copies;
                Copies.Init(Card, int32(N));
                FComposed Composed;
                FString Error;
                if (!TestTrue(Label + TEXT(" composes ") + Error, Compose(*Content, *Blank, Copies, Level, Composed, Error))) { bGood = false; continue; }
                // Phase 2E 同名双卡: the second and later copies add CARDS.DuplicateCopyShare of their amounts, unless the recipe
                // these copies complete asks for them (LDSkillCraft::CopyShareBp); counts, radii and costs stay whole.
                TArray<FName> Ids;
                Ids.Init(FName(*Card->Id), int32(N));
                TArray<const FLDDemoRecipeDefinition*> Completed;
                LDSkillCraft::MatchRecipes(Content->Get().Recipes, Blank->Target.Mode, Ids, {}, Completed);
                const int32 RecipeCopies = LDSkillCraft::RecipesCopiesOf(Completed, FName(*Card->Id));
                TArray<int64> Shares;
                int64 ShareSumBp = 0;
                for (int32 Copy = 0; Copy < int32(N); ++Copy)
                {
                    Shares.Add(LDSkillCraft::CopyShareBp(Copy, RecipeCopies, Content->Get().Parameters.Cards.DuplicateCopyShareBp));
                    ShareSumBp += Shares.Last();
                }
                const auto Total = [&Shares](int64 Value, bool bTime = false)
                {
                    int64 Sum = 0;
                    for (const int64 Bp : Shares)
                    {
                        const int64 Part = Bp >= 10000 || Value <= 0 ? Value : Value / 10000 * Bp + Value % 10000 * Bp / 10000;
                        Sum += bTime && Value > 0 ? FMath::Max<int64>(1, Part) : Part;
                    }
                    return Sum;
                };
                // 配方 1C: the component copies of a completed recipe bind no craft_cost momentum or windup; their cooldown stays.
                const int64 Paying = N - WaivedCopies(Content->Get(), Blank->Target.Mode, *Card, int32(N));
                bGood &= TestEqual(Label + TEXT(": momentum"), Composed.Values.MomentumCostP2, Base->MomentumCostP2 + Paying * Cost.MomentumP2);
                bGood &= TestEqual(Label + TEXT(": cooldown"), Composed.Values.CooldownMs, Base->CooldownMs + N * Cost.CooldownMs);
                bGood &= TestEqual(Label + TEXT(": windup"), Composed.WindupMs, Blank->WindupMs + Paying * Cost.WindupMs);
                bGood &= TestTrue(Label + TEXT(": nothing falls below the blank"), Floors(Composed, *Base, Blank->WindupMs));
                for (const FLDDemoEffectDefinition& Authored : Card->Effects)
                {
                    const ELDDemoEffectOp Op = Authored.GetOp();
                    if (!LDSkillCraft::IsPayloadOp(Op)) { continue; }
                    const FLDDemoEffectDefinition* Had = FindLike(*Base, Authored);
                    const FLDDemoEffectDefinition* Got = FindLike(Composed.Values, Authored);
                    if (!TestNotNull(Label + TEXT(": the payload is on the skill"), Got)) { bGood = false; continue; }
                    const FString Row = FString::Printf(TEXT("%s: op %d "), *Label, int32(Op));
                    switch (Op)
                    {
                    case ELDDemoEffectOp::Shield:
                        bGood &= TestEqual(Row + TEXT("shield base"), Got->BaseP2, (Had ? Had->BaseP2 : 0) + Total(Authored.BaseP2));
                        bGood &= TestEqual(Row + TEXT("shield duration is the longest"), Got->DurationMs,
                            FMath::Max(Had ? Had->DurationMs : 0, Authored.DurationMs));
                        break;
                    case ELDDemoEffectOp::Heal:
                    case ELDDemoEffectOp::MomentumGain:
                    case ELDDemoEffectOp::MomentumSteal:
                        bGood &= TestEqual(Row + TEXT("amount"), Got->BaseP2, (Had ? Had->BaseP2 : 0) + Total(Authored.BaseP2));
                        break;
                    case ELDDemoEffectOp::Zone:
                        bGood &= TestTrue(Row + TEXT("zone radius is the largest"), SameCm(Got->RadiusCm,
                            Had && Had->RadiusCm.Denominator > 0 && Had->RadiusCm.Numerator * Authored.RadiusCm.Denominator
                                > Authored.RadiusCm.Numerator * Had->RadiusCm.Denominator ? Had->RadiusCm : Authored.RadiusCm));
                        bGood &= TestEqual(Row + TEXT("zone duration"), Got->DurationMs, (Had ? Had->DurationMs : 0) + N * Authored.DurationMs);
                        bGood &= TestEqual(Row + TEXT("zone pulses"), int64(Got->Count), int64(Had ? Had->Count : 0) + N * int64(Authored.Count));
                        break;
                    case ELDDemoEffectOp::Bag:
                    case ELDDemoEffectOp::ContactTrap:
                        if (Op == ELDDemoEffectOp::Bag)
                        {
                            bGood &= TestEqual(Row + TEXT("creation duration"), Got->DurationMs, (Had ? Had->DurationMs : 0) + N * Authored.DurationMs);
                        }
                        else
                        {
                            const int64 Mines = int64(FMath::Max(Authored.Count, 1));
                            bGood &= TestEqual(Row + TEXT("one mine per copy"), int64(Got->Count),
                                int64(Had ? Had->Count : 0) + N * Mines);
                            bGood &= TestEqual(Row + TEXT("each mine lives one copy's life"), Got->DurationMs,
                                FMath::Max(Had ? Had->DurationMs : 0, Authored.DurationMs));
                        }
                        bGood &= TestTrue(Row + TEXT("creation radius is the largest"), !Had ? SameCm(Got->RadiusCm, Authored.RadiusCm)
                            : Got->RadiusCm.Numerator * Authored.RadiusCm.Denominator >= Authored.RadiusCm.Numerator * Got->RadiusCm.Denominator);
                        bGood &= TestEqual(Row + TEXT("a creation keeps the throw's impact"),
                            Find(Composed.Values, ELDDemoEffectOp::GroundImpact) != nullptr,
                            Find(*Base, ELDDemoEffectOp::GroundImpact) != nullptr);
                        break;
                    case ELDDemoEffectOp::Pull:
                    case ELDDemoEffectOp::DashBack:
                    {
                        FLDDemoRational Want = Authored.DistanceCm;
                        Want.Numerator *= ShareSumBp;
                        Want.Denominator *= 10000;
                        if (Had && Had->DistanceCm.Denominator > 0)
                        {
                            Want.Numerator = Want.Numerator * Had->DistanceCm.Denominator + Had->DistanceCm.Numerator * Want.Denominator;
                            Want.Denominator *= Had->DistanceCm.Denominator;
                        }
                        bGood &= TestTrue(Row + TEXT("distance"), SameCm(Got->DistanceCm, Want));
                        break;
                    }
                    case ELDDemoEffectOp::ZoneBurn:
                        bGood &= TestEqual(Row + TEXT("stacks"), int64(Got->Count), int64(Had ? Had->Count : 0) + N * int64(Authored.Count));
                        break;
                    case ELDDemoEffectOp::Damage:
                    case ELDDemoEffectOp::ZoneDamage:
                        bGood &= TestEqual(Row + TEXT("base"), Got->BaseP2, (Had ? Had->BaseP2 : 0) + Total(Authored.BaseP2));
                        bGood &= TestEqual(Row + TEXT("AD"), Got->ADRatioBp, (Had ? Had->ADRatioBp : 0) + Total(Authored.ADRatioBp));
                        bGood &= TestEqual(Row + TEXT("AP"), Got->APRatioBp, (Had ? Had->APRatioBp : 0) + Total(Authored.APRatioBp));
                        bGood &= TestEqual(Row + TEXT("max HP"), Got->MaxHPRatioBp, (Had ? Had->MaxHPRatioBp : 0) + Total(Authored.MaxHPRatioBp));
                        break;
                    case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::Breach:
                        bGood &= TestEqual(Row + TEXT("stacks"), int64(Got->Count), int64(Had ? Had->Count : 0) + N * int64(Authored.Count));
                        break;
                    case ELDDemoEffectOp::Stun: case ELDDemoEffectOp::Slow:
                        bGood &= TestEqual(Row + TEXT("duration"), Got->DurationMs, (Had ? Had->DurationMs : 0) + Total(Authored.DurationMs, true));
                        break;
                    case ELDDemoEffectOp::Knockback:
                    {
                        // Distances add: N x the card's own (over its denominator) plus the blank's.
                        FLDDemoRational Want = Authored.DistanceCm;
                        Want.Numerator *= ShareSumBp;
                        Want.Denominator *= 10000;
                        if (Had && Had->DistanceCm.Denominator > 0)
                        {
                            Want.Numerator = Want.Numerator * Had->DistanceCm.Denominator + Had->DistanceCm.Numerator * Want.Denominator;
                            Want.Denominator *= Had->DistanceCm.Denominator;
                        }
                        bGood &= TestTrue(Row + TEXT("distance"), SameCm(Got->DistanceCm, Want));
                        break;
                    }
                    default:
                        // Elements are present once however many copies name them.
                        bGood &= TestEqual(Row + TEXT("one row"), Composed.Values.Effects.FilterByPredicate(
                            [Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Op; }).Num(), 1);
                        break;
                    }
                }
            }
        }
    }
    return bGood;
}

// (d) A craft_cost never lowers momentum cost, cooldown or windup below the blank's: every card carries nonnegative costs,
// and every pair of fitting cards composes at or above the blank.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftInvariantCostFloorTest, "Lockdown.Rules.SkillCraft.InvariantCostFloor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftInvariantCostFloorTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftInvariantDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FCatalogSet Set;
    if (!ReadSet(*this, Content, Set)) { return false; }
    bool bGood = true;
    for (const FLDDemoCardDefinition* Card : Set.Cards)
    {
        for (const FLDDemoEffectDefinition& Effect : Card->Effects)
        {
            if (Effect.GetOp() != ELDDemoEffectOp::CraftCost) { continue; }
            bGood &= TestTrue(Card->Id + TEXT(": a craft cost only adds"), Effect.BaseP2 >= 0 && Effect.AmountMs >= 0 && Effect.DelayMs >= 0);
            bGood &= TestEqual(Card->Id + TEXT(": the install rule reads the cost the composer adds"),
                LDSkillCraft::MomentumCostP2(*Card), CraftCosts(*Card).MomentumP2);
        }
    }
    const uint8 Level = uint8(FMath::Clamp(Content->Get().Progression.MaxLevel, 1, int32(MAX_uint8)));
    for (const FLDDemoAbilityDefinition* Blank : Set.Blanks)
    {
        const FLDDemoAbilityValues* Base = Content->FindValues(*Blank, Level);
        if (!TestNotNull(Blank->Id + TEXT(" has top-level values"), Base)) { bGood = false; continue; }
        const TArray<const FLDDemoCardDefinition*> Cards = Fitting(Set, *Blank).FilterByPredicate(
            [](const FLDDemoCardDefinition* Card) { return !RewritesCost(*Card); });
        for (int32 I = 0; I < Cards.Num(); ++I)
        for (int32 J = I; J < Cards.Num(); ++J)
        {
            FComposed Composed;
            FString Error;
            bGood &= TestTrue(Cards[I]->Id + TEXT(" + ") + Cards[J]->Id + TEXT(" on ") + Blank->Id + TEXT(" stays at or above the blank ") + Error,
                Compose(*Content, *Blank, {Cards[I], Cards[J]}, Level, Composed, Error) && Floors(Composed, *Base, Blank->WindupMs));
        }
    }
    return bGood;
}

// (e) As many copies as the top-level workshop holds, at the top level, still compose inside the nonnegative int64 domains
// with exact (unwrapped) bound costs; a momentum cost past the bar is a full bar plus its excess as cooldown.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDSkillCraftInvariantDomainsTest, "Lockdown.Rules.SkillCraft.InvariantDomains",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDSkillCraftInvariantDomainsTest::RunTest(const FString& Parameters)
{
    using namespace LDSkillCraftInvariantDetail;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FCatalogSet Set;
    if (!ReadSet(*this, Content, Set)) { return false; }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const uint8 Level = uint8(FMath::Clamp(Definitions.Progression.MaxLevel, 1, int32(MAX_uint8)));
    const int32 Capacity = LDProgression::CardCapacity(Definitions.Parameters, Level);
    if (!TestTrue(TEXT("The top-level workshop holds a card"), Capacity > 0)) { return false; }
    bool bGood = true;
    for (const FLDDemoAbilityDefinition* Blank : Set.Blanks)
    {
        const FLDDemoAbilityValues* Base = Content->FindValues(*Blank, Level);
        if (!TestNotNull(Blank->Id + TEXT(" has top-level values"), Base)) { bGood = false; continue; }
        for (const FLDDemoCardDefinition* Card : Fitting(Set, *Blank))
        {
            // A flight shape's copies multiply its factors, and the composer refuses a factor past its bounds; a payment card
            // rewrites the bound cost.
            if (RewritesCost(*Card) || Card->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
                { return Effect.GetOp() == ELDDemoEffectOp::Flight; }))
            { continue; }
            const FString Label = FString::Printf(TEXT("%d x %s on %s at level %u"), Capacity, *Card->Id, *Blank->Id, uint32(Level));
            TArray<const FLDDemoCardDefinition*> Copies;
            Copies.Init(Card, Capacity);
            FComposed Composed;
            FString Error;
            if (!TestTrue(Label + TEXT(" composes ") + Error, Compose(*Content, *Blank, Copies, Level, Composed, Error))) { bGood = false; continue; }
            bGood &= TestTrue(Label + TEXT(": every amount stays in its nonnegative domain"), InDomain(Composed));
            const FCardSums Cost = CraftCosts(*Card);
            // Product decision 2026-12: a composed cost past MOMENTUM.Max is paid as a full bar, and every whole momentum point
            // past it (and each part of one) adds MILESTONE.InstallmentSecPerMomentum of cooldown, rounded up to the millisecond.
            const int64 BarP2 = Definitions.Parameters.Momentum.MaxP2;
            const int64 MsPerPoint = Definitions.Parameters.Milestone.InstallmentMsPerMomentum;
            // 配方 1C: the component copies of the recipes the copies complete pay no craft_cost momentum or windup.
            const int64 Paying = Capacity - WaivedCopies(Definitions, Blank->Target.Mode, *Card, Capacity);
            const int64 Uncapped = Base->MomentumCostP2 + Paying * Cost.MomentumP2;
            const int64 ExcessP2 = FMath::Max<int64>(Uncapped - BarP2, 0);
            const int64 PartMs = ExcessP2 % 100 * MsPerPoint;
            const int64 OverMs = ExcessP2 / 100 * MsPerPoint + PartMs / 100 + (PartMs % 100 != 0 ? 1 : 0);
            bGood &= TestEqual(Label + TEXT(": the bound momentum is exact, at most a full bar"), Composed.Values.MomentumCostP2,
                FMath::Min(Uncapped, BarP2));
            bGood &= TestEqual(Label + TEXT(": the bound cooldown is exact, with the cost past the bar as cooldown"), Composed.Values.CooldownMs,
                Base->CooldownMs + Capacity * Cost.CooldownMs + OverMs);
            bGood &= TestEqual(Label + TEXT(": the bound windup is exact"), Composed.WindupMs, Blank->WindupMs + Paying * Cost.WindupMs);
        }
    }
    return bGood;
}

#endif
