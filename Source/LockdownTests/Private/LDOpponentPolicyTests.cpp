#include "AI/LDOpponentPolicy.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/LDOpponentFrame.h"
#include "AI/LDOpponentRequests.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDSkillCraft.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDBreakoutPresets.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDProgressionRules.h"
#include "Algo/Accumulate.h"
#include "Algo/Reverse.h"
#include "Misc/AutomationTest.h"
#include "Navigation/LDOrderTypes.h"
#include "Region/LDMapGeometry.h"
#include "LDTestApprovedFixture.h"
#include "Vision/LDViewTypes.h"

namespace LDOpponentPolicyTests
{
namespace
{
// Reads the producer-exported approved_base only; there is no live-data fallback.
bool ReadApprovedFixture(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& Out)
{
    if (!LDTestApprovedFixture::Read(Test, Out))
    {
        return false;
    }
    const auto& AI = Out->Get().Parameters.AI;
    return Test.TestTrue(TEXT("Fixture carries the approved first-play AI parameters"),
        AI.RetreatHPBp == 2500 && AI.ResumeFarmHPBp == 4500 && AI.HighCampEntryHPBp == 8000
        && AI.HighCampReserveHPBp == 3500 && AI.LowCampReserveHPBp == 1500 && AI.CaptureReactionBudgetMs == 2000
        && AI.DecisionIntervalMs == 250 && AI.RetryMaxAttempts == 3 && AI.RetryInitialBackoffMs == 250
        && AI.RetryMaxBackoffMs == 500 && AI.ExploreRevisitIntervalMs == 20000 && AI.EngagementBudgetMs == 40000);
}

bool ProjectLevel(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Catalog, uint8 Level, FLDProjectedAttributes& Out)
{
    const auto Result = LDAttributeProjection::Project(FLDAttributeBuildValues(Level, {}), Catalog);
    if (!Test.TestTrue(FString::Printf(TEXT("Level %u bare projection succeeds"), Level), Result.IsSuccess())) { return false; }
    Out = Result.Value->Final;
    return true;
}

const FLDDemoMonsterDefinition* Monster(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Catalog, const TCHAR* Id)
{
    const FLDDemoMonsterDefinition* Out = nullptr;
    FString Error;
    if (!Catalog.FindMonster(Id, Out, Error) || !Out) { Test.AddError(Error); }
    return Out;
}

bool CheckCamp(FAutomationTestBase& Test, const FString& Label, const FLDCampCostEstimate& Actual,
    ELDCampCostStatus Status, int64 ClearMs, int64 PlayerHits, int64 Retaliations, int64 TakenP2, int64 RemainingP2)
{
    return Test.TestTrue(Label + FString::Printf(TEXT(" (status %u clear %lld hits %lld/%lld taken %lld remaining %lld: %s)"),
        uint8(Actual.Status), Actual.ClearMs, Actual.PlayerHits, Actual.RetaliationHits, Actual.DamageTakenP2,
        Actual.RemainingHpP2, *Actual.Error),
        Actual.Status == Status && Actual.ClearMs == ClearMs && Actual.PlayerHits == PlayerHits
        && Actual.RetaliationHits == Retaliations && Actual.DamageTakenP2 == TakenP2 && Actual.RemainingHpP2 == RemainingP2);
}

bool RunCampCost(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    FLDProjectedAttributes L1, L10;
    const auto* Low = Monster(Test, *Catalog, TEXT("monster_scavenger"));
    const auto* High = Monster(Test, *Catalog, TEXT("monster_guardian"));
    if (!ProjectLevel(Test, *Catalog, 1, L1) || !ProjectLevel(Test, *Catalog, 10, L10) || !Low || !High) { return false; }
    const int64 Budget = Catalog->Get().Parameters.AI.EngagementBudgetMs;
    FLDCampCostInput Input;
    Input.CurrentHpP2 = Input.MaxHpP2 = L1.MaxHPP2;
    Input.Attributes = L1;
    Input.EngagementBudgetMs = Budget;
    bool bGood = Test.TestEqual(TEXT("Level 1 bare MaxHP is the approved 860"), L1.MaxHPP2, int64(86000));
    // Approved basic-only baseline: small 3 x 2 hits, middle 2 x 6 hits at L1.
    // Clear time is the first windup plus the remaining basic intervals; each living member retaliates independently.
    // L1 retaliation sums are (1+3+6) x 11.86 and (5+10) x 42.37 (camp attack x 1.4); no regen is credited.
    bGood &= CheckCamp(Test, TEXT("L1 small camp: 6 player hits, 9 member retaliations"),
        LDOpponentPolicy::EstimateCampCost(Input, *Low, *Catalog), ELDCampCostStatus::Ok, 6065, 6, 9, 10674, 75326);
    bGood &= CheckCamp(Test, TEXT("L1 middle camp: 12 player hits, 13 member retaliations"),
        LDOpponentPolicy::EstimateCampCost(Input, *High, *Catalog), ELDCampCostStatus::Ok, 13127, 12, 13, 55081, 30919);
    FLDCampCostInput Ten = Input;
    Ten.CurrentHpP2 = Ten.MaxHpP2 = L10.MaxHPP2;
    Ten.Attributes = L10;
    bGood &= CheckCamp(Test, TEXT("L10 low camp uses projected attack speed and windup"),
        LDOpponentPolicy::EstimateCampCost(Ten, *Low, *Catalog), ELDCampCostStatus::Ok, 2149, 3, 3, 3087, L10.MaxHPP2 - 3087);
    bGood &= CheckCamp(Test, TEXT("L10 high camp"),
        LDOpponentPolicy::EstimateCampCost(Ten, *High, *Catalog), ELDCampCostStatus::Ok, 7139, 8, 7, 25732, L10.MaxHPP2 - 25732);

    bGood &= Test.TestEqual(TEXT("A retaliation landing exactly at the death time counts"),
        LDOpponentPolicy::RetaliationHits(0, 350, 1250, 350), int64(1));
    bGood &= Test.TestEqual(TEXT("One millisecond earlier it does not land"), LDOpponentPolicy::RetaliationHits(0, 349, 1250, 350), int64(0));
    bGood &= Test.TestEqual(TEXT("Retaliation cadence"), LDOpponentPolicy::RetaliationHits(0, 1600, 1250, 350), int64(2));
    bGood &= Test.TestEqual(TEXT("A member dead before retaliation starts never strikes"),
        LDOpponentPolicy::RetaliationHits(100, 99, 1250, 350), int64(0));

    FLDCampCostInput Exhausted = Input;
    Exhausted.CurrentHpP2 = 10674;
    bGood &= CheckCamp(Test, TEXT("Predicted HP exhaustion is NotFeasible, never a win"),
        LDOpponentPolicy::EstimateCampCost(Exhausted, *Low, *Catalog), ELDCampCostStatus::NotFeasible, 6065, 6, 9, 10674, 0);
    Exhausted.CurrentHpP2 = 10675;
    bGood &= CheckCamp(Test, TEXT("One P2 more survives with one P2"),
        LDOpponentPolicy::EstimateCampCost(Exhausted, *Low, *Catalog), ELDCampCostStatus::Ok, 6065, 6, 9, 10674, 1);
    FLDCampCostInput Zero = Input;
    Zero.Attributes.ADP2 = 0;
    bGood &= Test.TestTrue(TEXT("No effective damage is NotFeasible; no minimum damage is invented"),
        LDOpponentPolicy::EstimateCampCost(Zero, *Low, *Catalog).Status == ELDCampCostStatus::NotFeasible);
    FLDCampCostInput Slow = Input;
    Slow.Attributes.ADP2 = 100;
    bGood &= Test.TestTrue(TEXT("Clearing beyond the engagement budget is NotFeasible"),
        LDOpponentPolicy::EstimateCampCost(Slow, *Low, *Catalog).Status == ELDCampCostStatus::NotFeasible);
    FLDCampCostInput Waiting = Input;
    Waiting.BasicReadyInMs = 1000;
    bGood &= Test.TestEqual(TEXT("A pending basic readiness delays the whole schedule"),
        LDOpponentPolicy::EstimateCampCost(Waiting, *Low, *Catalog).ClearMs, int64(7065));
    FLDCampCostInput Domain = Input;
    Domain.Attributes.AttackSpeed.Numerator = 1;
    Domain.Attributes.AttackSpeed.Denominator = 10;
    bGood &= Test.TestTrue(TEXT("Attack speed outside the catalog domain is EstimateUnavailable"),
        LDOpponentPolicy::EstimateCampCost(Domain, *Low, *Catalog).Status == ELDCampCostStatus::EstimateUnavailable);
    FLDCampCostInput Overfull = Input;
    Overfull.CurrentHpP2 = Overfull.MaxHpP2 + 1;
    bGood &= Test.TestTrue(TEXT("An impossible HP pool is EstimateUnavailable"),
        LDOpponentPolicy::EstimateCampCost(Overfull, *Low, *Catalog).Status == ELDCampCostStatus::EstimateUnavailable);
    return bGood;
}

bool BaseFrame(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Catalog, FLDOpponentDecisionFrame& Out);

FLDOpponentActive Active(const TCHAR* Definition, uint8 Slot)
{
    FLDOpponentActive Out;
    Out.DefinitionId = Definition;
    Out.Slot = Slot;
    return Out;
}

FLDOpponentOffer ActiveOffer(TArray<FString> Options, uint32 Id = 1, uint64 Revision = 1)
{
    FLDOpponentOffer Out;
    Out.OfferId = FGuid(0xB0, 0, 0, Id);
    Out.OfferRevision = Revision;
    Out.Ordinal = 1;
    Out.Options = MoveTemp(Options);
    return Out;
}

bool Pick(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Catalog, const FString& Label,
    TArray<FLDOpponentActive> Actives, TArray<FString> Blueprints, TArray<FString> Options, const TCHAR* Expected)
{
    FLDOpponentSelf Self;
    Self.Actives = MoveTemp(Actives);
    Self.Blueprints = MoveTemp(Blueprints);
    Self.Offer = ActiveOffer(MoveTemp(Options));
    FString Out, Error;
    const bool bSelected = LDOpponentPolicy::SelectActive(Self, Catalog, Out, Error);
    return Test.TestTrue(Label + TEXT(": ") + Out + TEXT(" ") + Error, bSelected && Out == Expected);
}

// One stat row per stat in the stats' design order, with the given allocated points by stat id.
TArray<FLDOpponentStatPoints> StatRows(const FLDDemoContentSnapshot& Catalog, const TMap<FString, int32>& Points)
{
    TArray<FLDOpponentStatPoints> Out;
    for (const FLDDemoStatDefinition* Stat : Catalog.Get().StatsInDesignOrder())
    {
        FLDOpponentStatPoints Row;
        Row.StatId = Stat->Id;
        Row.Points = Points.FindRef(Stat->Id);
        Out.Add(Row);
    }
    return Out;
}

// An allocation (one count per stat in design order) by stat id.
TMap<FString, int32> ById(const FLDDemoContentSnapshot& Catalog, const TArray<uint8>& Counts)
{
    TMap<FString, int32> Out;
    const TArray<const FLDDemoStatDefinition*> Stats = Catalog.Get().StatsInDesignOrder();
    for (int32 Index = 0; Index < Stats.Num() && Index < Counts.Num(); ++Index)
    {
        if (Counts[Index] > 0) { Out.Add(Stats[Index]->Id, Counts[Index]); }
    }
    return Out;
}

bool SameCounts(const TMap<FString, int32>& Actual, const TMap<FString, int32>& Expected)
{
    if (Actual.Num() != Expected.Num()) { return false; }
    for (const auto& Pair : Expected) { if (Actual.FindRef(Pair.Key) != Pair.Value) { return false; } }
    return true;
}

bool RunChoiceOrder(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    // §6.4: a missing role first, then the target mode Unit > GroundPoint > DirectionCone > DirectionProjectile > Self >
    // DirectionDash, then catalog order.
    bool bGood = Pick(Test, C, TEXT("No actives: an engaging active beats roleless ones"), {}, {},
        {TEXT("active_bail_out"), TEXT("active_seethe"), TEXT("active_snark_bolt")}, TEXT("active_snark_bolt"));
    bGood &= Pick(Test, C, TEXT("Both roles missing: the target mode decides between engage and self-protection"), {}, {},
        {TEXT("active_not_mad"), TEXT("active_elbow")}, TEXT("active_elbow"));
    bGood &= Pick(Test, C, TEXT("Engagement covered by a learned active: self-protection fills the missing role"),
        {Active(TEXT("active_snark_bolt"), 0)}, {}, {TEXT("active_elbow"), TEXT("active_not_mad")}, TEXT("active_not_mad"));
    bGood &= Pick(Test, C, TEXT("A pending blueprint covers its role like a learned active"),
        {}, {TEXT("active_pants_down")}, {TEXT("active_elbow"), TEXT("active_not_mad")}, TEXT("active_not_mad"));
    bGood &= Pick(Test, C, TEXT("Roles covered: GroundPoint beats DirectionCone and DirectionProjectile"),
        {Active(TEXT("active_not_mad"), 0), Active(TEXT("active_snark_bolt"), 1)}, {},
        {TEXT("active_snark_bolt"), TEXT("active_open_mic"), TEXT("active_quick_meeting")}, TEXT("active_quick_meeting"));
    bGood &= Pick(Test, C, TEXT("Roles covered: DirectionCone beats Self and DirectionDash"),
        {Active(TEXT("active_not_mad"), 0), Active(TEXT("active_elbow"), 1)}, {},
        {TEXT("active_bail_out"), TEXT("active_triple_combo"), TEXT("active_seethe")}, TEXT("active_seethe"));
    bGood &= Pick(Test, C, TEXT("Roles covered: Self beats DirectionDash"),
        {Active(TEXT("active_not_mad"), 0), Active(TEXT("active_elbow"), 1)}, {},
        {TEXT("active_bail_out"), TEXT("active_triple_combo")}, TEXT("active_triple_combo"));
    bGood &= Pick(Test, C, TEXT("The same target mode ties on catalog order"),
        {Active(TEXT("active_not_mad"), 0), Active(TEXT("active_snark_bolt"), 1)}, {},
        {TEXT("active_zap"), TEXT("active_elbow")}, TEXT("active_elbow"));
    FLDOpponentSelf Unknown;
    Unknown.Offer = ActiveOffer({TEXT("active_unknown")});
    FString Ignored, Error;
    bGood &= Test.TestFalse(TEXT("An unknown definition is refused, never defaulted"),
        LDOpponentPolicy::SelectActive(Unknown, C, Ignored, Error));
    FLDOpponentSelf NoOffer;
    bGood &= Test.TestFalse(TEXT("Without an offer nothing is chosen"), LDOpponentPolicy::SelectActive(NoOffer, C, Ignored, Error));

    // Blueprints: the preferred one into the lowest empty slot; none while Q/W/E are full.
    FLDOpponentSelf Learner;
    Learner.Actives = {Active(TEXT("active_not_mad"), 0), Active(TEXT("active_snark_bolt"), 1)};
    Learner.Blueprints = {TEXT("active_elbow"), TEXT("active_seethe")};
    FString Blueprint;
    uint8 Slot = 0xFF;
    bGood &= Test.TestTrue(TEXT("The preferred blueprint goes to the empty E"),
        LDOpponentPolicy::SelectBlueprint(Learner, C, Blueprint, Slot, Error) && Blueprint == TEXT("active_elbow") && Slot == 2);
    Learner.Actives = {Active(TEXT("active_not_mad"), 1)};
    bGood &= Test.TestTrue(TEXT("The lowest empty slot is taken first"),
        LDOpponentPolicy::SelectBlueprint(Learner, C, Blueprint, Slot, Error) && Slot == 0);
    Learner.Actives = {Active(TEXT("active_not_mad"), 0), Active(TEXT("active_snark_bolt"), 1), Active(TEXT("active_unplug"), 2)};
    bGood &= Test.TestFalse(TEXT("Full Q/W/E: the blueprint waits for the rest-only replacement"),
        LDOpponentPolicy::SelectBlueprint(Learner, C, Blueprint, Slot, Error));
    Learner.Actives.Reset();
    Learner.Blueprints.Reset();
    bGood &= Test.TestFalse(TEXT("No blueprint: nothing to learn"), LDOpponentPolicy::SelectBlueprint(Learner, C, Blueprint, Slot, Error));

    // Points: first pursue the keystone matching the larger learned AD/AP damage coefficient, then balance relevant stats.
    const auto& Stats = C.Get().Stats;
    if (!Test.TestTrue(TEXT("The approved catalog has the five #198 stats"), Stats.Num() == 5)) { return false; }
    const FString Physique(TEXT("stat_physique")), Skin(TEXT("stat_thick_skin")), Strength(TEXT("stat_strength")),
        Brains(TEXT("stat_brains")), Agility(TEXT("stat_agility"));
    FLDOpponentSelf Spender;
    Spender.StatPoints = StatRows(C, {});
    Spender.UnspentPoints = 3;
    TArray<uint8> Counts;
    bGood &= Test.TestTrue(TEXT("Without an AP active, pursue the basic-attack strength keystone"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error) && Counts.Num() == Stats.Num()
        && SameCounts(ById(C, Counts), {{Strength, 3}}));
    Spender.UnspentPoints = 1;
    bGood &= Test.TestTrue(TEXT("The preferred keystone receives the next point"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error) && Counts == TArray<uint8>({0, 0, 1, 0, 0}));
    Spender.StatPoints = StatRows(C, {{Strength, 17}});
    Spender.UnspentPoints = 2;
    bGood &= Test.TestTrue(TEXT("Reach the keystone threshold before balancing the remaining point"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error)
        && SameCounts(ById(C, Counts), {{Physique, 1}, {Strength, 1}}));
    Spender.Actives = {Active(TEXT("active_zap"), 0)};
    Spender.StatPoints = StatRows(C, {{Physique, 4}, {Skin, 3}, {Strength, 1}, {Agility, 7}});
    Spender.UnspentPoints = 4;
    bGood &= Test.TestTrue(TEXT("An AP-heavy active pursues the brains keystone first"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error) && ById(C, Counts).FindRef(Agility) == 0
        && ById(C, Counts).FindRef(Physique) == 0 && ById(C, Counts).FindRef(Skin) == 0
        && ById(C, Counts).FindRef(Strength) == 0 && ById(C, Counts).FindRef(Brains) == 4);
    // Agility is unblocked: WantsRespec never mistakenly refunds Agility points, and basic/speed/crit cards + dual-keystone focus
    // drive Agility + Strength all the way to both 18-point keystones instead of spreading evenly across four stats.
    {
        FLDOpponentSelf AgilityHolder;
        AgilityHolder.Actives = {Active(TEXT("active_elbow"), 0)};
        AgilityHolder.StatPoints = StatRows(C, {{Agility, 7}, {Strength, 4}});
        FString RespecErr;
        bGood &= Test.TestFalse(TEXT("WantsRespec does not mistakenly refund StatAgility"),
            LDOpponentPolicy::WantsRespec(AgilityHolder, C, RespecErr));

        FLDOpponentSelf BasicArchetype;
        BasicArchetype.Actives = {Active(TEXT("active_elbow"), 0)};
        FLDOpponentCard Berserk;
        Berserk.Serial = 1;
        Berserk.DefinitionId = TEXT("card_berserk");
        Berserk.TargetKind = ELDCardTargetKind::Body;
        FLDOpponentCard PunchHeal;
        PunchHeal.Serial = 2;
        PunchHeal.DefinitionId = TEXT("card_punch_heal");
        PunchHeal.TargetKind = ELDCardTargetKind::Body;
        BasicArchetype.Cards = {Berserk, PunchHeal};
        // An element medal takes no capacity slot: it goes into an empty element slot of a full workshop, fuses onto its own
        // kind, and never swaps one out.
        if (const FLDDemoCardDefinition* MedalDef = C.Get().Cards.FindByPredicate([](const FLDDemoCardDefinition& Row) { return Row.Form == ELDCardForm::Medal; }))
        {
            FLDOpponentSelf MedalHolder = BasicArchetype;
            MedalHolder.CardCapacity = 2;
            FLDOpponentCard Held;
            Held.Serial = 3;
            Held.DefinitionId = MedalDef->Id;
            Held.TargetKind = ELDCardTargetKind::Skill;
            Held.TargetActive = TEXT("active_elbow");
            FLDOpponentCard Stored;
            Stored.Serial = 4;
            Stored.DefinitionId = MedalDef->Id;
            MedalHolder.Cards.Append({Held, Stored});
            uint16 Serial = 0;
            FLDCardTarget Target;
            bGood &= Test.TestTrue(TEXT("Installed medals stay out of the AI's capacity count"),
                LDOpponentPolicy::InstalledCards(MedalHolder, C) == 2);
            bGood &= Test.TestTrue(TEXT("A stored medal fuses onto its own kind on a full workshop"),
                LDOpponentPolicy::SelectCardInstall(MedalHolder, C, Serial, Target) && Serial == 4
                && Target.Kind == ELDCardTargetKind::Skill && Target.Active == FName(TEXT("active_elbow")));
            MedalHolder.Cards[2].Tier = uint8(FMath::Clamp(C.Get().Parameters.Medal.MaxTier, 1, 3));
            bGood &= Test.TestTrue(TEXT("A stored medal takes the empty body slot past the top tier"),
                LDOpponentPolicy::SelectCardInstall(MedalHolder, C, Serial, Target) && Target.Kind == ELDCardTargetKind::Body);
            MedalHolder.Cards[2].TargetKind = ELDCardTargetKind::Body;
            MedalHolder.Cards[2].TargetActive.Reset();
            FLDOpponentCard OnSkill = Held;
            OnSkill.Serial = 5;
            OnSkill.Tier = MedalHolder.Cards[2].Tier;
            MedalHolder.Cards.Add(OnSkill);
            bGood &= Test.TestFalse(TEXT("A stored medal never swaps one out"),
                LDOpponentPolicy::SelectCardInstall(MedalHolder, C, Serial, Target));
        }
        // B01 T04-04: a full workshop swaps its least fitting card for a stored card that shares the skills' vocabulary,
        // and never the other way round.
        {
            const FLDDemoAbilityDefinition* Elbow = nullptr;
            FString Why;
            const uint32 SkillVocab = C.FindAbility(TEXT("active_elbow"), Elbow, Why) && Elbow ? Elbow->VocabMask : 0u;
            FLDOpponentSelf Probe;
            Probe.Actives = {Active(TEXT("active_elbow"), 0)};
            const FLDDemoCardDefinition* Fits = nullptr;
            const FLDDemoCardDefinition* Misfit = nullptr;
            for (const FLDDemoCardDefinition& Row : C.Get().Cards)
            {
                FLDCardTarget Place;
                if (Row.Form == ELDCardForm::Medal || !LDOpponentPolicy::CardTarget(Probe, C, Row.Id, Place)) { continue; }
                if (!Fits && (Row.VocabMask & SkillVocab) != 0) { Fits = &Row; }
                if (!Misfit && (Row.VocabMask & SkillVocab) == 0) { Misfit = &Row; }
            }
            if (Test.TestTrue(TEXT("The catalog has a fitting and a misfit card for the swap"), Fits && Misfit))
            {
                FLDOpponentSelf Full = Probe;
                Full.CardCapacity = 1;
                FLDOpponentCard Installed;
                Installed.Serial = 1;
                Installed.DefinitionId = Misfit->Id;
                FLDCardTarget Place;
                LDOpponentPolicy::CardTarget(Probe, C, Misfit->Id, Place);
                Installed.TargetKind = Place.Kind;
                Installed.TargetActive = Place.Active.IsNone() ? FString() : Place.Active.ToString();
                FLDOpponentCard Stored;
                Stored.Serial = 2;
                Stored.DefinitionId = Fits->Id;
                Full.Cards = {Installed, Stored};
                uint16 Off = 0;
                bGood &= Test.TestTrue(TEXT("The misfit card comes off for the fitting one"),
                    LDOpponentPolicy::SelectCardSwap(Full, C, NAME_None, Off) && Off == 1);
                FLDOpponentSelf Freed = Full;
                Freed.Cards[0].TargetKind = ELDCardTargetKind::None;
                Freed.Cards[0].TargetActive.Reset();
                uint16 In = 0;
                FLDCardTarget InPlace;
                bGood &= Test.TestTrue(TEXT("and the fitting card takes the freed slot, not the one taken off"),
                    LDOpponentPolicy::SelectCardInstall(Freed, C, In, InPlace) && In == 2);
                Swap(Full.Cards[0].DefinitionId, Full.Cards[1].DefinitionId);
                bGood &= Test.TestFalse(TEXT("A fitting card is never swapped for a misfit"),
                    LDOpponentPolicy::SelectCardSwap(Full, C, NAME_None, Off));
            }
        }
        BasicArchetype.StatPoints = StatRows(C, {{Agility, 18}});
        BasicArchetype.UnspentPoints = 10;
        TArray<uint8> DualCounts;
        bGood &= Test.TestTrue(TEXT("After first 18-pt Agility keystone, basic/AS archetype focuses all 10 points into 2nd keystone (Strength)"),
            LDOpponentPolicy::AllocatePoints(BasicArchetype, C, DualCounts, Error)
            && SameCounts(ById(C, DualCounts), {{Strength, 10}}));
        BasicArchetype.StatPoints = StatRows(C, {{Strength, 18}});
        BasicArchetype.UnspentPoints = 10;
        bGood &= Test.TestTrue(TEXT("After first 18-pt Strength keystone, basic/AS archetype focuses all 10 points into 2nd keystone (Agility)"),
            LDOpponentPolicy::AllocatePoints(BasicArchetype, C, DualCounts, Error)
            && SameCounts(ById(C, DualCounts), {{Agility, 10}}));

        // AdaptiveRatioBp + Lv2/3 branch recognition: an AdaptiveRatioBp active with AP preference pursues Brains keystone.
        const FLDDemoAbilityDefinition* AdaptiveAb = C.Get().Abilities.FindByPredicate([](const FLDDemoAbilityDefinition& A)
        {
            return A.Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& E) { return E.AdaptiveRatioBp > 0 && E.APRatioBp == 0; });
        });
        if (AdaptiveAb)
        {
            FLDOpponentSelf AdaptiveSpender;
            AdaptiveSpender.Actives = {Active(*AdaptiveAb->Id, 0)};
            AdaptiveSpender.StatPoints = StatRows(C, {{Brains, 2}});
            AdaptiveSpender.UnspentPoints = 5;
            TArray<uint8> AdaptiveCounts;
            bGood &= Test.TestTrue(TEXT("AdaptiveRatioBp active recognizes existing Brains investment and focuses Brains keystone"),
                LDOpponentPolicy::AllocatePoints(AdaptiveSpender, C, AdaptiveCounts, Error)
                && SameCounts(ById(C, AdaptiveCounts), {{Brains, 5}}));
        }
    }
    Spender.UnspentPoints = 0;
    bGood &= Test.TestFalse(TEXT("No unspent points: nothing to allocate"), LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error));
    Spender.UnspentPoints = 1;
    Swap(Spender.StatPoints[0], Spender.StatPoints[1]);
    bGood &= Test.TestFalse(TEXT("Stat rows out of design order are refused"), LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error));
    Spender.StatPoints.Pop();
    bGood &= Test.TestFalse(TEXT("Missing stat rows are refused"), LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error));

    // The learn/allocate step follows the growth domain's gates (#222: the same for people and AI): learning and allocating
    // at any time of a running match, in combat and while dead alike.
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(Test, C, Frame)) { return false; }
    Frame.Self.StatPoints = StatRows(C, {});
    Frame.Self.UnspentPoints = 2;
    Frame.Self.Blueprints = {TEXT("active_elbow")};
    FLDOpponentPolicyState State;
    FLDOpponentBuildIntent Intent;
    bGood &= Test.TestTrue(TEXT("Alive on the field, in combat or not: the blueprint is learned first"),
        LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent) && Intent.Kind == ELDOpponentBuildKind::LearnBlueprint
        && Intent.Blueprint == TEXT("active_elbow") && Intent.Slot == 0);
    Frame.Self.Phase = ELDLifePhase::Dead;
    bGood &= Test.TestTrue(TEXT("Dead: the blueprint is learned too"),
        LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent) && Intent.Kind == ELDOpponentBuildKind::LearnBlueprint
        && Intent.Blueprint == TEXT("active_elbow"));
    Frame.Self.Blueprints.Reset();
    bGood &= Test.TestTrue(TEXT("Dead without a blueprint: points are allocated"),
        LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent) && Intent.Kind == ELDOpponentBuildKind::AllocatePoints
        && ById(C, Intent.PointCounts).FindRef(Agility) == 0 && ById(C, Intent.PointCounts).FindRef(Brains) == 0
        && Algo::Accumulate(Intent.PointCounts, 0) == 2);
    Frame.Self.Blueprints = {TEXT("active_elbow")};
    Frame.Self.Phase = ELDLifePhase::Alive;
    Frame.Public.Phase = ELDMatchPhase::Rest;
    Frame.Public.Timeline.Stage = ELDMatchStage::Rest;
    Frame.Public.Timeline.Step = ELDRestStep::Build;
    bGood &= Test.TestTrue(TEXT("The rest build window learns as well"),
        LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent) && Intent.Kind == ELDOpponentBuildKind::LearnBlueprint);
    Frame.bBuildChangeInFlight = true;
    bGood &= Test.TestFalse(TEXT("One build request at a time"), LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent));
    Frame.bBuildChangeInFlight = false;
    Frame.Public.Phase = ELDMatchPhase::Results;
    bGood &= Test.TestFalse(TEXT("Closed phase: nothing"), LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent));
    return bGood;
}

bool RunCaptureUrgency(FAutomationTestBase& Test)
{
    FLDCaptureUrgencyInput Input;
    Input.NowMs = 100000;
    Input.DueAtMs = 110000;
    Input.PathCm = 3000.;
    Input.MoveSpeedCmPerSec.Numerator = 600;
    Input.MoveSpeedCmPerSec.Denominator = 1;
    Input.ReactionBudgetMs = 2000;
    bool bGood = Test.TestFalse(TEXT("5 s walk + 2 s budget leaves slack against 10 s"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.DueAtMs = 107000;
    bGood &= Test.TestTrue(TEXT("Exactly the walk plus budget is urgent"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.DueAtMs = 110000;
    Input.MoveBlockedUntilMs = 104000;
    bGood &= Test.TestTrue(TEXT("Remaining control time is part of the estimate"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.MoveBlockedUntilMs = 0;
    Input.MoveSpeedCmPerSec.Numerator = 0;
    bGood &= Test.TestTrue(TEXT("Zero speed is urgent without dividing by zero"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.MoveSpeedCmPerSec.Numerator = 600;
    Input.PathCm.Reset();
    bGood &= Test.TestTrue(TEXT("An unanswered path is conservatively urgent"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.bInside = true;
    Input.DueAtMs = 103000;
    bGood &= Test.TestFalse(TEXT("Inside the circle only the reaction budget counts"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.DueAtMs = Input.NowMs;
    bGood &= Test.TestTrue(TEXT("A reached deadline is urgent"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    return bGood;
}

bool RunRetryBounds(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& AI = Catalog->Get().Parameters.AI;
    FLDOpponentRetryLedger Ledger;
    FLDOpponentRetryKey Key;
    Key.Category = ELDOpponentFailure::Path;
    Key.POI = TEXT("l1");
    bool bGood = Test.TestTrue(TEXT("A fresh key may be attempted"), Ledger.CanAttempt(Key, 1, 0));
    Ledger.RecordFailure(Key, 1, 0, AI);
    bGood &= Test.TestFalse(TEXT("First failure waits the initial backoff"), Ledger.CanAttempt(Key, 1, 249));
    bGood &= Test.TestTrue(TEXT("Initial backoff elapses"), Ledger.CanAttempt(Key, 1, 250));
    Ledger.RecordFailure(Key, 1, 250, AI);
    bGood &= Test.TestFalse(TEXT("Second failure doubles to the cap"), Ledger.CanAttempt(Key, 1, 749));
    bGood &= Test.TestTrue(TEXT("Capped backoff elapses"), Ledger.CanAttempt(Key, 1, 750));
    Ledger.RecordFailure(Key, 1, 750, AI);
    bGood &= Test.TestTrue(TEXT("The third attempt, counting the first, exhausts the key"),
        Ledger.IsSuppressed(Key, 1) && !Ledger.CanAttempt(Key, 1, MAX_int64));
    bGood &= Test.TestTrue(TEXT("A changed condition fingerprint lifts the suppression"), Ledger.CanAttempt(Key, 2, 750));
    FLDOpponentRetryKey Other = Key;
    Other.POI = TEXT("l2");
    Ledger.RecordFailure(Other, 1, 0, AI);
    Ledger.RecordSuccess(Other);
    bGood &= Test.TestTrue(TEXT("A final success clears the key"), Ledger.CanAttempt(Other, 1, 0));
    for (int32 Index = 0; Index < 4 * FLDOpponentRetryLedger::Capacity; ++Index)
    {
        FLDOpponentRetryKey Many;
        Many.Category = ELDOpponentFailure::Activation;
        Many.Target = FGuid(0xC0, 0, 0, uint32(Index + 1));
        Ledger.RecordFailure(Many, 1, Index, AI);
    }
    bGood &= Test.TestTrue(TEXT("Failure memory stays bounded in a long match"), Ledger.Num() <= FLDOpponentRetryLedger::Capacity);
    return bGood;
}

FLDOpponentPOI POI(const TCHAR* Id, ELDOpponentPOIKind Kind, double X, double Y, const TCHAR* MonsterId = TEXT(""),
    ELDDemoCampTier Tier = ELDDemoCampTier::Low)
{
    FLDOpponentPOI Out;
    Out.Id = Id;
    Out.Kind = Kind;
    Out.SurfaceId = TEXT("ground");
    Out.FootCm = FVector(X, Y, 0);
    Out.MonsterId = MonsterId;
    Out.Tier = Tier;
    return Out;
}

FLDOpponentUnit Unit(uint32 Handle, ELDOpponentUnitKind Kind, double X, double Y, const TCHAR* MonsterId = TEXT(""))
{
    FLDOpponentUnit Out;
    Out.Handle = FGuid(0xD0, 0, 0, Handle);
    Out.Epoch = 1;
    Out.Kind = Kind;
    Out.ContenderId = Kind == ELDOpponentUnitKind::Contender ? FGuid(0xE0, 0, 0, Handle) : FGuid();
    Out.MonsterId = MonsterId;
    Out.FootCm = FVector(X, Y, 0);
    Out.HpP2 = 50000;
    Out.MaxHpP2 = 62000;
    return Out;
}

bool BaseFrame(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Catalog, FLDOpponentDecisionFrame& Out)
{
    Out = {};
    Out.Generation = 7;
    Out.ViewRevision = 1;
    auto& Self = Out.Self;
    Self.ContenderId = FGuid(0xE0, 0, 0, 999);
    Self.Phase = ELDLifePhase::Alive;
    Self.Life = 1;
    if (!ProjectLevel(Test, Catalog, 1, Self.Attributes)) { return false; }
    Self.HpP2 = Self.MaxHpP2 = Self.Attributes.MaxHPP2;
    Self.MaxMomentumP2 = 10000;
    Self.MomentumP2 = 10000;
    Self.BuildRevision = 1;
    Out.Public.Phase = ELDMatchPhase::Development;
    Out.Public.NowMs = 10000;
    Out.POIs = {
        POI(TEXT("capture"), ELDOpponentPOIKind::Capture, 0, 3000),
        POI(TEXT("l1"), ELDOpponentPOIKind::Camp, 2000, 0, TEXT("monster_scavenger")),
        POI(TEXT("l2"), ELDOpponentPOIKind::Camp, 0, -2500, TEXT("monster_scavenger")),
        POI(TEXT("l3"), ELDOpponentPOIKind::Camp, -2000, -2000, TEXT("monster_scavenger")),
        POI(TEXT("h1"), ELDOpponentPOIKind::Camp, 1500, 1500, TEXT("monster_guardian"), ELDDemoCampTier::High),
        POI(TEXT("h2"), ELDOpponentPOIKind::Camp, -2500, 2500, TEXT("monster_guardian"), ELDDemoCampTier::High),
        POI(TEXT("s00"), ELDOpponentPOIKind::Spawn, 4000, 4000)};
    return true;
}

bool Expect(FAutomationTestBase& Test, const FString& Label, const FLDOpponentDecision& Decision, ELDOpponentMode Mode,
    ELDOpponentBodyKind Body, FName POIId = NAME_None)
{
    return Test.TestTrue(Label + FString::Printf(TEXT(" (mode %u reason %u body %u poi %s)"), uint8(Decision.Mode),
        uint8(Decision.Reason), uint8(Decision.Body.Kind), *Decision.Body.POI.ToString()),
        Decision.Mode == Mode && Decision.Body.Kind == Body && (POIId.IsNone() || Decision.Body.POI == POIId));
}

bool RunPriorities(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    const auto Decide = [&C](const FLDOpponentDecisionFrame& Frame)
    {
        FLDOpponentPolicyState State;
        return LDOpponentPolicy::Decide(Frame, C, State);
    };

    auto Frame = Base;
    Frame.Public.Phase = ELDMatchPhase::Lobby;
    auto Decision = Decide(Frame);
    bool bGood = Expect(Test, TEXT("Outside a running match nothing is proposed"), Decision, EMode::Stopped, EBody::None)
        && Test.TestTrue(TEXT("No build change outside a running match"), Decision.Build.Kind == ELDOpponentBuildKind::None);
    // #198: in a rest, build steps only, from the adapter's drawn time, while the rest build window is open.
    Frame = Base;
    Frame.Public.Phase = ELDMatchPhase::Rest;
    Frame.Public.Timeline.Stage = ELDMatchStage::Rest;
    Frame.Public.Timeline.Step = ELDRestStep::Build;
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A rest proposes no body intent"), Decision, EMode::Stopped, EBody::None)
        && Test.TestTrue(TEXT("Nor a build change without an offer"), Decision.Build.Kind == ELDOpponentBuildKind::None);
    const FLDOpponentOffer Opening = ActiveOffer({TEXT("active_seethe"), TEXT("active_snark_bolt"), TEXT("active_bail_out")}, 0x153);
    Frame.Self.Offer = Opening;
    Frame.Self.OpeningPickAtMs = Frame.Public.NowMs + 1;
    Decision = Decide(Frame);
    bGood &= Test.TestTrue(TEXT("Before the drawn time no choice is proposed"), Decision.Build.Kind == ELDOpponentBuildKind::None);
    Frame.Public.NowMs += 1;
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("The opening pick never moves"), Decision, EMode::Choose, EBody::None)
        && Test.TestTrue(TEXT("With crafted deliveries the opening offer is skipped for the default delivery"),
            Decision.Build.Kind == ELDOpponentBuildKind::SkipActive && Decision.Build.OfferId == Opening.OfferId);
    Frame.bBuildChangeInFlight = true;
    bGood &= Test.TestTrue(TEXT("An in-flight opening choice is not resubmitted"),
        Decide(Frame).Build.Kind == ELDOpponentBuildKind::None);

    Frame = Base;
    Frame.Self.Phase = ELDLifePhase::Dead;
    const FLDOpponentOffer Offer = ActiveOffer({TEXT("active_bail_out"), TEXT("active_snark_bolt")}, 2, 3);
    Frame.Self.Offer = Offer;
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("Dead: no body intent"), Decision, EMode::DeadWaiting, EBody::None)
        && Test.TestTrue(TEXT("Dead: the persistent offer is still resolved"), Decision.Build.Kind == ELDOpponentBuildKind::SkipActive
            && Decision.Build.OfferId == Offer.OfferId && Decision.Build.OfferRevision == 3);
    Frame.bBuildChangeInFlight = true;
    bGood &= Test.TestTrue(TEXT("A choice awaiting its receipt is not proposed again"),
        Decide(Frame).Build.Kind == ELDOpponentBuildKind::None);

    Decision = Decide(Base);
    bGood &= Expect(Test, TEXT("A bare start farms the nearest feasible low camp, not a high camp"), Decision,
        EMode::Farm, EBody::MoveGround, TEXT("l1"));
    auto Shuffled = Base;
    Algo::Reverse(Shuffled.POIs);
    bGood &= Expect(Test, TEXT("Public POI order does not change the decision"), Decide(Shuffled), EMode::Farm, EBody::MoveGround,
        TEXT("l1"));

    // D10: the offer is confirmed on the first living decision and does not count as growth for high camps.
    Frame = Base;
    Frame.Self.Offer = Offer;
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("The offer is resolved alongside the first body intent"), Decision, EMode::Farm,
        EBody::MoveGround, TEXT("l1")) && Test.TestTrue(TEXT("The offer is resolved at once"),
        Decision.Build.Kind == ELDOpponentBuildKind::SkipActive && Decision.Build.OfferId == Offer.OfferId);
    Frame = Base;
    Frame.Self.OffersConsumed = 1;
    bGood &= Expect(Test, TEXT("A level-one start with its opening pick still farms a low camp"), Decide(Frame), EMode::Farm,
        EBody::MoveGround, TEXT("l1"));

    Frame = Base;
    Frame.Units = {Unit(1, ELDOpponentUnitKind::CampMember, 2000, 100, TEXT("monster_scavenger"))};
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A visible member of the chosen camp is attacked"), Decision, EMode::Farm, EBody::AttackUnit)
        && Test.TestTrue(TEXT("Attack uses the observer-local handle"), Decision.Body.Handle == Frame.Units[0].Handle);

    Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A rival inside the approved acquisition radius is engaged first"), Decision, EMode::Engage,
        EBody::AttackUnit);
    Frame.Units[0].FootCm = FVector(1000, 0, 0);
    bGood &= Expect(Test, TEXT("A rival beyond the acquisition radius does not divert farming"), Decide(Frame), EMode::Farm,
        EBody::MoveGround, TEXT("l1"));
    Frame.Units[0].FootCm = FVector(300, 0, 0);
    Frame.Units[0].bProtected = true;
    bGood &= Expect(Test, TEXT("A protected rival is not targeted"), Decide(Frame), EMode::Farm, EBody::MoveGround, TEXT("l1"));

    Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    Decision = Decide(Frame);
    const FLDOpponentPOI* Retreat = Frame.POIs.FindByPredicate([&](const FLDOpponentPOI& P) { return P.Id == Decision.Body.POI; });
    bGood &= Expect(Test, TEXT("Below the retreat line with a visible threat the AI disengages"), Decision, EMode::Disengage,
        EBody::MoveGround) && Test.TestTrue(TEXT("The retreat leads away from the threat"), Retreat && Retreat->FootCm.X < 0)
        && Test.TestTrue(TEXT("The retreat never targets the circle as ground"), Retreat && Retreat->Kind != ELDOpponentPOIKind::Capture);
    Frame.Units.Reset();
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = TEXT("l1");
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("Recovering without threats stops investing and waits on regeneration"), Decision,
        EMode::Disengage, EBody::Stop) && Test.TestTrue(TEXT("Recovery reason"), Decision.Reason == ELDOpponentReason::Recover);

    {
        // A committed escape keeps its place while that still leads away, finishes its walk once the pursuer drops
        // out of sight, waits on arrival and moves on only when seen again.
        FLDOpponentPolicyState Escape;
        Frame = Base;
        Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
        const auto First = LDOpponentPolicy::Decide(Frame, C, Escape);
        Frame.Units[0].FootCm = FVector(300, -100, 0);
        Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
        Frame.Order.Status = ELDOpponentOrderStatus::Active;
        Frame.Order.POI = First.Body.POI;
        const auto Fresh = Decide(Frame);
        const auto Kept = LDOpponentPolicy::Decide(Frame, C, Escape);
        Frame.Units.Reset();
        const auto Unseen = LDOpponentPolicy::Decide(Frame, C, Escape);
        Frame.Order.Status = ELDOpponentOrderStatus::Completed;
        const auto Arrived = LDOpponentPolicy::Decide(Frame, C, Escape);
        Frame.Self.FootCm = FVector(-2000, -2000, 0);
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, -1700, -2000)};
        const auto Again = LDOpponentPolicy::Decide(Frame, C, Escape);
        bGood &= Expect(Test, TEXT("The escape takes the widest lead beyond the pursuer's sight"), First, EMode::Disengage,
            EBody::MoveGround, TEXT("l3"));
        bGood &= Expect(Test, TEXT("A fresh ranking after the pursuer moved would prefer another place"), Fresh,
            EMode::Disengage, EBody::MoveGround, TEXT("h2"));
        bGood &= Expect(Test, TEXT("The committed escape keeps walking instead of re-ranking every decision"), Kept,
            EMode::Disengage, EBody::Keep, TEXT("l3"));
        bGood &= Expect(Test, TEXT("A pursuer dropping out of sight does not stop the escape"), Unseen, EMode::Disengage,
            EBody::Keep, TEXT("l3"));
        bGood &= Expect(Test, TEXT("Arrived and unseen, the body waits on regeneration"), Arrived, EMode::Disengage,
            EBody::None);
        bGood &= Expect(Test, TEXT("Seen again at the reached place, the escape moves on"), Again, EMode::Disengage,
            EBody::MoveGround, TEXT("h2"));
    }
    {
        // §6.2: recovering above the stop-loss line still answers an urgent public defence; below it only a ready
        // shield lets the body walk back in, otherwise it escapes instead of charging the holder.
        FLDOpponentPolicyState Defence;
        Frame = Base;
        Frame.Public.Phase = ELDMatchPhase::CaptureOpen;
        Frame.Public.Circle = ELDOpponentCircle::Solo;
        Frame.Public.Occupier = FGuid(0xE0, 0, 0, 5);
        Frame.Public.DueAtMs = Frame.Public.NowMs + 5000;
        Frame.CapturePathCm = 3000.;
        Frame.Units = {Unit(5, ELDOpponentUnitKind::Contender, 0, 2900)};
        Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
        const auto Low = LDOpponentPolicy::Decide(Frame, C, Defence);
        Frame.Self.Actives = {Active(TEXT("active_not_mad"), 0)};
        FLDOpponentSource Guard;
        Guard.Slot = ELDOpponentSourceSlot::Q;
        Guard.DefinitionId = TEXT("active_not_mad");
        Guard.bReady = true;
        Frame.Self.Sources = {Guard};
        const auto Shielded = LDOpponentPolicy::Decide(Frame, C, Defence);
        Frame.Self.Actives.Reset();
        Frame.Self.Sources.Reset();
        Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 2;
        const auto Band = LDOpponentPolicy::Decide(Frame, C, Defence);
        // Arrived: the hold is broken and the body, still recovering, is one of the contestants inside the circle.
        Frame.Public.Circle = ELDOpponentCircle::Contested;
        Frame.Public.Occupier.Invalidate();
        Frame.Public.DueAtMs = 0;
        Frame.Self.FootCm = FVector(0, 2700, 0);
        const auto Inside = LDOpponentPolicy::Decide(Frame, C, Defence);
        Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
        const auto Spent = LDOpponentPolicy::Decide(Frame, C, Defence);
        bGood &= Expect(Test, TEXT("Below the stop-loss line without a ready shield the AI escapes instead of charging"), Low,
            EMode::Disengage, EBody::MoveGround);
        bGood &= Expect(Test, TEXT("A ready shield lets a low body answer the urgent defence, shielding first"), Shielded,
            EMode::DefendOrHold, EBody::Activate) && Test.TestTrue(TEXT("The shield is the activated source"),
                Shielded.Body.Source == ELDOpponentSourceSlot::Q);
        bGood &= Expect(Test, TEXT("Recovering above the stop-loss line still answers an urgent public defence"), Band,
            EMode::DefendOrHold, EBody::MoveGround, TEXT("capture"));
        bGood &= Expect(Test, TEXT("Contesting inside the circle, a recovering body fights the rival there instead of fleeing"),
            Inside, EMode::Contest, EBody::AttackUnit) && Test.TestTrue(TEXT("The rival inside the circle is the target"),
                Inside.Body.Handle == Frame.Units[0].Handle);
        bGood &= Expect(Test, TEXT("Below the stop-loss line without a ready shield it leaves the contest"), Spent,
            EMode::Disengage, EBody::MoveGround);
    }
    {
        // §6.5: each contest that ends in a stop-loss exit is one failed attempt on the capture under this build; after
        // RetryPolicy.MaxAttempts the body stops answering the circle until its build changes.
        FLDOpponentPolicyState Bounded;
        Frame = Base;
        Frame.Public.Phase = ELDMatchPhase::CaptureOpen;
        Frame.Public.Circle = ELDOpponentCircle::Solo;
        Frame.Public.Occupier = FGuid(0xE0, 0, 0, 5);
        Frame.CapturePathCm = 3000.;
        Frame.Units = {Unit(5, ELDOpponentUnitKind::Contender, 0, 2900)};
        bool bAnswered = Catalog->Get().Parameters.AI.RetryMaxAttempts > 0;
        for (int64 Attempt = 0; Attempt < Catalog->Get().Parameters.AI.RetryMaxAttempts; ++Attempt)
        {
            Frame.Public.NowMs += 10000;
            Frame.Public.DueAtMs = Frame.Public.NowMs + 5000;
            Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 2;
            bAnswered &= LDOpponentPolicy::Decide(Frame, C, Bounded).Mode == EMode::DefendOrHold;
            Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
            bAnswered &= LDOpponentPolicy::Decide(Frame, C, Bounded).Mode == EMode::Disengage;
        }
        Frame.Public.NowMs += 10000;
        Frame.Public.DueAtMs = Frame.Public.NowMs + 5000;
        // Below AI.ResumeFarmHPRatio, so the body is still recovering rather than farming.
        Frame.Self.HpP2 = Frame.Self.MaxHpP2 * 2 / 5;
        const auto Exhausted = LDOpponentPolicy::Decide(Frame, C, Bounded);
        auto Paused = Frame;
        Paused.Public.Circle = ELDOpponentCircle::Contested;
        Paused.Public.Occupier = Paused.Self.ContenderId;
        Paused.Public.DueAtMs = 0;
        Paused.Self.FootCm = FVector(0, 2700, 0);
        auto PausedState = Bounded;
        const auto HeldAfterSpent = LDOpponentPolicy::Decide(Paused, C, PausedState);
        Frame.Self.BuildRevision += 1;
        const auto Grown = LDOpponentPolicy::Decide(Frame, C, Bounded);
        bGood &= Test.TestTrue(TEXT("Each allowed contest is answered and ends in a stop-loss exit"), bAnswered);
        bGood &= Expect(Test, TEXT("After the allowed attempts the body stops answering the circle under this build"),
            Exhausted, EMode::Disengage, EBody::MoveGround);
        bGood &= Expect(Test, TEXT("D12: spent contest attempts never make a paused holder give up its progress"),
            HeldAfterSpent, EMode::DefendOrHold, EBody::AttackUnit);
        bGood &= Expect(Test, TEXT("A changed build may contest the circle again"), Grown, EMode::DefendOrHold,
            EBody::MoveGround, TEXT("capture"));
    }
    {
        // D12 contest pause: a contest only pauses the holder's progress; leaving or dying clears it.
        FLDOpponentPolicyState Pause;
        auto Held = Base;
        Held.Public.Phase = ELDMatchPhase::CaptureOpen;
        Held.Public.Circle = ELDOpponentCircle::Contested;
        Held.Public.Occupier = Held.Self.ContenderId;
        Held.Public.DueAtMs = 0;
        Held.Self.FootCm = FVector(0, 2700, 0);
        Held.Units = {Unit(4, ELDOpponentUnitKind::Contender, 0, 3200)};
        const auto Hold = LDOpponentPolicy::Decide(Held, C, Pause);
        Held.Units = {Unit(4, ELDOpponentUnitKind::Contender, 0, 2350)};
        const auto NoChase = LDOpponentPolicy::Decide(Held, C, Pause);
        Held.Units = {Unit(4, ELDOpponentUnitKind::Contender, 0, 3200)};
        Held.Self.HpP2 = Held.Self.MaxHpP2 / 5;
        const auto HolderSpent = LDOpponentPolicy::Decide(Held, C, Pause);
        bGood &= Expect(Test, TEXT("D12: a paused holder stays and fights the challenger inside the circle"), Hold,
            EMode::DefendOrHold, EBody::AttackUnit) && Test.TestTrue(TEXT("D12: hold reason and the in-circle challenger"),
                Hold.Reason == ELDOpponentReason::HoldCapture && Hold.Body.Handle == Held.Units[0].Handle);
        bGood &= Expect(Test, TEXT("D12: a paused holder does not chase a rival outside the circle"), NoChase,
            EMode::DefendOrHold, EBody::None);
        bGood &= Expect(Test, TEXT("D12: only below the stop-loss line without a ready shield does a paused holder leave"),
            HolderSpent, EMode::Disengage, EBody::MoveGround);

        // A challenger inside fights the public holder first, matched through the authorized ContenderId of a visible
        // unit, even over a nearer rival it already attacks.
        FLDOpponentPolicyState Challenge;
        auto Contest = Base;
        Contest.Public.Phase = ELDMatchPhase::CaptureOpen;
        Contest.Public.Circle = ELDOpponentCircle::Contested;
        Contest.Self.FootCm = FVector(0, 2700, 0);
        Contest.Units = {Unit(3, ELDOpponentUnitKind::Contender, 0, 2900), Unit(5, ELDOpponentUnitKind::Contender, 0, 3250)};
        const auto Nearer = LDOpponentPolicy::Decide(Contest, C, Challenge);
        Contest.Public.Occupier = FGuid(0xE0, 0, 0, 5);
        const auto Holder = LDOpponentPolicy::Decide(Contest, C, Challenge);
        Contest.Units = {Unit(3, ELDOpponentUnitKind::Contender, 0, 2900)};
        const auto HolderUnseen = LDOpponentPolicy::Decide(Contest, C, Challenge);
        bGood &= Expect(Test, TEXT("D12: without a held progress the nearer in-circle rival is fought"), Nearer, EMode::Contest,
            EBody::AttackUnit) && Test.TestTrue(TEXT("D12: nearer rival"), Nearer.Body.Handle == Contest.Units[0].Handle);
        bGood &= Expect(Test, TEXT("D12: a challenger switches to the visible paused holder"), Holder, EMode::Contest,
            EBody::AttackUnit) && Test.TestTrue(TEXT("D12: the holder is the target"), Holder.Body.Handle == FGuid(0xD0, 0, 0, 5));
        bGood &= Expect(Test, TEXT("D12: a holder out of sight is never targeted from its public id"), HolderUnseen,
            EMode::Contest, EBody::AttackUnit) && Test.TestTrue(TEXT("D12: the visible rival remains the target"),
                HolderUnseen.Body.Handle == Contest.Units[0].Handle);

        // A rival's paused progress has no deadline; the circle is joined as a contest, never as an urgent defence.
        auto Outside = Contest;
        Outside.Self.FootCm = FVector::ZeroVector;
        Outside.Units.Reset();
        const auto Join = Decide(Outside);
        bGood &= Expect(Test, TEXT("D12: a paused rival hold is contested from outside without urgency"), Join, EMode::Contest,
            EBody::MoveGround, TEXT("capture"));
    }
    {
        // Spray and guard (APP_SPEC 2.2): the owner guards the zone but never dies for it; every other body besieges the
        // visible owner or walks in to repaint; a hard control interrupts the public sole sprayer.
        FLDOpponentPolicyState Guard;
        auto Owned = Base;
        Owned.Public.Phase = ELDMatchPhase::CaptureOpen;
        Owned.Public.Circle = ELDOpponentCircle::Empty;
        Owned.Public.Owner = Owned.Self.ContenderId;
        // 2026-11-07: the owner away from an empty zone pauses his guard; it has no win instant until he is back alone.
        Owned.Public.GuardDueAtMs = 0;
        const auto Guarding = LDOpponentPolicy::Decide(Owned, C, Guard);
        bGood &= Expect(Test, TEXT("The graffiti owner returns to guard the zone"), Guarding, EMode::DefendOrHold,
            EBody::MoveGround, TEXT("capture")) && Test.TestTrue(TEXT("Guard reason"), Guarding.Reason == ELDOpponentReason::GuardGraffiti);
        {
            // A recovering owner above the stop-loss line goes back to the empty zone too: away, his guard stays paused.
            FLDOpponentPolicyState Weary;
            auto Away = Owned;
            Away.Self.HpP2 = Away.Self.MaxHpP2 / 2;
            Weary.bRecovering = true;
            const auto Back = LDOpponentPolicy::Decide(Away, C, Weary);
            bGood &= Expect(Test, TEXT("A recovering owner above the stop-loss line returns to his paused guard"), Back,
                EMode::DefendOrHold, EBody::MoveGround, TEXT("capture"))
                && Test.TestTrue(TEXT("Paused guard reason"), Back.Reason == ELDOpponentReason::GuardGraffiti);
        }
        Owned.Self.HpP2 = Owned.Self.MaxHpP2 / 5;
        Owned.Units = {Unit(5, ELDOpponentUnitKind::Contender, 0, 600)};
        const auto Survive = LDOpponentPolicy::Decide(Owned, C, Guard);
        bGood &= Expect(Test, TEXT("A low owner escapes instead of dying, since his death clears the graffiti"), Survive,
            EMode::Disengage, EBody::MoveGround);
        {
            // 2026-11-07: walking out under a challenger resets the frozen guard and walking out of an empty zone pauses it,
            // so a recovering owner above the stop-loss line keeps fighting in the zone; below it he still escapes.
            FLDOpponentPolicyState Held;
            auto Frozen = Owned;
            Frozen.Public.Circle = ELDOpponentCircle::Contested;
            Frozen.Public.GuardDueAtMs = 0;
            Frozen.Self.FootCm = FVector(0, 3000, 0);
            Frozen.Units = {Unit(5, ELDOpponentUnitKind::Contender, 0, 2900)};
            const auto Escape = LDOpponentPolicy::Decide(Frozen, C, Held);
            bGood &= Test.TestTrue(TEXT("Below the stop-loss line the owner leaves even a contested zone"), Escape.Mode == EMode::Disengage);
            Frozen.Self.HpP2 = Frozen.Self.MaxHpP2 / 2;
            const auto Stay = LDOpponentPolicy::Decide(Frozen, C, Held);
            bGood &= Test.TestTrue(TEXT("A recovering owner above the stop-loss line stays in the contested zone"),
                Stay.Mode == EMode::DefendOrHold && Stay.Reason == ELDOpponentReason::GuardGraffiti);
            Frozen.Public.Circle = ELDOpponentCircle::Guarded;
            Frozen.Public.GuardDueAtMs = Frozen.Public.NowMs + 15000;
            Frozen.Units = {Unit(5, ELDOpponentUnitKind::Contender, 0, 600)};
            const auto Rest = LDOpponentPolicy::Decide(Frozen, C, Held);
            bGood &= Test.TestTrue(TEXT("A recovering owner alone in the zone stays in it, since leaving would pause his guard"),
                Rest.Mode == EMode::DefendOrHold && Rest.Reason == ELDOpponentReason::GuardGraffiti);
            Frozen.Self.HpP2 = Frozen.Self.MaxHpP2 / 5;
            const auto Spent = LDOpponentPolicy::Decide(Frozen, C, Held);
            bGood &= Test.TestTrue(TEXT("Below the stop-loss line the owner leaves even a running guard"), Spent.Mode == EMode::Disengage);
        }

        FLDOpponentPolicyState Siege;
        auto Rival = Base;
        Rival.Public.Phase = ELDMatchPhase::CaptureOpen;
        Rival.Public.Circle = ELDOpponentCircle::Empty;
        Rival.Public.Owner = FGuid(0xE0, 0, 0, 5);
        Rival.Public.GuardDueAtMs = 0;
        Rival.CapturePathCm = 3000.;
        Rival.Units = {Unit(5, ELDOpponentUnitKind::Contender, 0, 300)};
        const auto Besiege = LDOpponentPolicy::Decide(Rival, C, Siege);
        bGood &= Expect(Test, TEXT("A visible rival owner within reach is besieged on the way"), Besiege, EMode::Contest,
            EBody::AttackUnit) && Test.TestTrue(TEXT("The owner is the target"), Besiege.Body.Handle == FGuid(0xD0, 0, 0, 5)
                && Besiege.Reason == ELDOpponentReason::BesiegeOwner);
        Rival.Units.Reset();
        const auto Unhurried = LDOpponentPolicy::Decide(Rival, C, Siege);
        bGood &= Expect(Test, TEXT("2026-11-07: a paused guard has no win instant, so it is answered without urgency"), Unhurried,
            EMode::Contest, EBody::MoveGround, TEXT("capture")) && Test.TestTrue(TEXT("Paused siege reason"),
                Unhurried.Reason == ELDOpponentReason::BesiegeOwner);
        Rival.Public.Circle = ELDOpponentCircle::Guarded;
        Rival.Public.GuardDueAtMs = Rival.Public.NowMs + 15000;
        const auto Repaint = LDOpponentPolicy::Decide(Rival, C, Siege);
        bGood &= Expect(Test, TEXT("An unseen owner's graffiti is answered by walking in to repaint"), Repaint, EMode::Contest,
            EBody::MoveGround, TEXT("capture")) && Test.TestTrue(TEXT("Siege reason"), Repaint.Reason == ELDOpponentReason::BesiegeOwner);
        Rival.Public.GuardDueAtMs = Rival.Public.NowMs + 3000;
        const auto Late = LDOpponentPolicy::Decide(Rival, C, Siege);
        bGood &= Expect(Test, TEXT("A guard about to win makes the answer urgent"), Late, EMode::DefendOrHold, EBody::MoveGround,
            TEXT("capture"));

        FLDOpponentPolicyState Stop;
        auto Spray = Base;
        Spray.Public.Phase = ELDMatchPhase::CaptureOpen;
        Spray.Public.Circle = ELDOpponentCircle::Solo;
        Spray.Public.Occupier = FGuid(0xE0, 0, 0, 5);
        Spray.Public.DueAtMs = Spray.Public.NowMs + 2000;
        Spray.Self.FootCm = FVector(0, 2750, 0);
        Spray.Units = {Unit(5, ELDOpponentUnitKind::Contender, 0, 2900)};
        Spray.Self.Actives = {Active(TEXT("active_stare_down"), 0)};
        FLDOpponentSource Taunt;
        Taunt.Slot = ELDOpponentSourceSlot::Q;
        Taunt.DefinitionId = TEXT("active_stare_down");
        Taunt.bReady = true;
        Spray.Self.Sources = {Taunt};
        const auto Interrupt = LDOpponentPolicy::Decide(Spray, C, Stop);
        bGood &= Expect(Test, TEXT("A ready taunt interrupts the public sole sprayer within its radius"), Interrupt,
            EMode::DefendOrHold, EBody::Activate) && Test.TestTrue(TEXT("The taunt is the activated source"),
                Interrupt.Body.Source == ELDOpponentSourceSlot::Q);
        Spray.Public.Circle = ELDOpponentCircle::Contested;
        Spray.Public.DueAtMs = 0;
        FLDOpponentPolicyState Paused;
        const auto NoInterrupt = LDOpponentPolicy::Decide(Spray, C, Paused);
        // B01 T04-01: the taunt is no longer kept for spray interrupts only; a rival inside its radius is taunted in a
        // fight like any other control.
        bGood &= Expect(Test, TEXT("A paused holder inside the taunt radius is fought with the taunt"), NoInterrupt, EMode::Contest,
            EBody::Activate);
    }

    Frame = Base;
    Frame.Public.Phase = ELDMatchPhase::CaptureOpen;
    Frame.Public.Circle = ELDOpponentCircle::Solo;
    Frame.Public.Occupier = FGuid(0xE0, 0, 0, 5);
    Frame.Public.DueAtMs = Frame.Public.NowMs + 5000;
    Frame.CapturePathCm = 3000.;
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("An urgent public solo deadline outranks farming"), Decision, EMode::DefendOrHold,
        EBody::MoveGround, TEXT("capture"))
        && Test.TestTrue(TEXT("Defence reason"), Decision.Reason == ELDOpponentReason::PublicCaptureUrgent);
    Frame.Public.Circle = ELDOpponentCircle::Empty;
    bGood &= Expect(Test, TEXT("An open, empty circle is contested"), Decide(Frame), EMode::Contest, EBody::MoveGround,
        TEXT("capture"));
    // Both feet inside the 450 cm zone yet farther apart than the 500 cm acquisition radius, so only the zone draws the fight.
    Frame.Self.FootCm = FVector(0, 2600, 0);
    Frame.Units = {Unit(3, ELDOpponentUnitKind::Contender, 0, 3400), Unit(4, ELDOpponentUnitKind::Contender, 5000, 5000)};
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("Inside the circle only rivals inside it are fought"), Decision, EMode::Contest, EBody::AttackUnit)
        && Test.TestTrue(TEXT("The in-circle rival"), Decision.Body.Handle == Frame.Units[0].Handle);
    Frame.Public.Circle = ELDOpponentCircle::Solo;
    Frame.Public.Occupier = Frame.Self.ContenderId;
    // Just outside the 450 cm zone edge yet inside the acquisition radius of the holder.
    Frame.Units = {Unit(4, ELDOpponentUnitKind::Contender, 0, 2540)};
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A solo holder does not chase a rival outside the circle"), Decision, EMode::DefendOrHold,
        EBody::None) && Test.TestTrue(TEXT("Hold reason"), Decision.Reason == ELDOpponentReason::HoldCapture);

    Frame = Base;
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = TEXT("l1");
    bGood &= Expect(Test, TEXT("A still-valid order is kept, not re-sent"), Decide(Frame), EMode::Farm, EBody::Keep, TEXT("l1"));
    auto Explore = Base;
    Explore.POIs = {POI(TEXT("capture"), ELDOpponentPOIKind::Capture, 0, 3000), POI(TEXT("s00"), ELDOpponentPOIKind::Spawn, 4000, 4000)};
    bGood &= Expect(Test, TEXT("Exploring never walks onto the capture anchor, even when it is the nearest place"), Decide(Explore),
        EMode::Explore, EBody::MoveGround, TEXT("s00"));
    Frame.Order.Kind = ELDOpponentOrderKind::Action;
    bGood &= Expect(Test, TEXT("A live accepted action is never cancelled by a new body intent"), Decide(Frame), EMode::Farm,
        EBody::Keep);
    Frame.Order.Kind = ELDOpponentOrderKind::AttackUnit;
    Frame.Order.Handle = FGuid(0xD0, 0, 0, 77);
    Frame.Order.Epoch = 1;
    Frame.Order.POI = NAME_None;
    bGood &= Expect(Test, TEXT("A target missing from the authorized frame is never re-attacked"), Decide(Frame), EMode::Farm,
        EBody::MoveGround, TEXT("l1"));

    Frame = Base;
    Frame.Self.Actives = {Active(TEXT("active_snark_bolt"), 0)};
    FLDOpponentSource Bolt;
    Bolt.Slot = ELDOpponentSourceSlot::Q;
    Bolt.DefinitionId = TEXT("active_snark_bolt");
    Bolt.bReady = true;
    Frame.Self.Sources = {Bolt};
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A ready damage active is released at a visible target in range"), Decision, EMode::Engage,
        EBody::Activate) && Test.TestTrue(TEXT("Direction toward the visible target"),
            Decision.Body.Source == ELDOpponentSourceSlot::Q && Decision.Body.TargetMode == ELDDemoTargetMode::DirectionProjectile
            && Decision.Body.Direction.Equals(FVector(1, 0, 0), 1.e-6));
    Frame.Self.Sources[0].bReady = false;
    bGood &= Expect(Test, TEXT("Without authority readiness the basic attack order continues"), Decide(Frame), EMode::Engage,
        EBody::AttackUnit);

    FLDOpponentPolicyState State;
    Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    LDOpponentPolicy::Decide(Frame, C, State);
    Frame.Public.NowMs += Catalog->Get().Parameters.AI.EngagementBudgetMs + 1;
    bGood &= Expect(Test, TEXT("An engagement past its budget is abandoned, not reset by new frames"),
        LDOpponentPolicy::Decide(Frame, C, State), EMode::Farm, EBody::MoveGround, TEXT("l1"));
    Frame.Generation = 8;
    bGood &= Expect(Test, TEXT("A new match starts from clean strategy state"), LDOpponentPolicy::Decide(Frame, C, State),
        EMode::Engage, EBody::AttackUnit);
    return bGood;
}

FLDDemoWorldAnchor Anchor(const TCHAR* Id, ELDDemoWorldAnchorKind Kind, int64 X, int64 Y, int32 Members = 0)
{
    FLDDemoWorldAnchor Out;
    Out.Id = Id;
    Out.Kind = Kind;
    Out.SurfaceId = TEXT("ground");
    Out.PositionCm.X.Numerator = X;
    Out.PositionCm.Y.Numerator = Y;
    for (int32 Index = 0; Index < Members; ++Index)
    {
        FLDDemoWorldMemberHome Home;
        Home.Id = FString::Printf(TEXT("%s_m%d"), Id, Index);
        Home.PositionCm.X.Numerator = X + 100 * Index;
        Home.PositionCm.Y.Numerator = Y;
        Out.Members.Add(MoveTemp(Home));
    }
    return Out;
}

FLDObservedUnitView ObservedContender(uint32 Handle, double X, uint8 Status)
{
    FLDObservedUnitView Out;
    Out.Handle = FGuid(0xF0, 0, 0, Handle);
    Out.ObservationEpoch = 1;
    Out.StateRevision = 1;
    Out.AuthorizedFieldMask = LDObservation::ContenderFields;
    Out.Kind = ELDObservedUnitKind::Contender;
    Out.FeetCm = FVector(X, 0, 0);
    Out.ContenderId = FGuid(0xF1, 0, 0, Handle);
    Out.Level = 3;
    Out.Health.CurrentP2 = 50000;
    Out.Health.MaxP2 = 62000;
    Out.MomentumBar = 90;
    if (Status)
    {
        FLDObservedStatus Protection;
        Protection.StatusId = Status;
        Protection.ExpiresAtServerMs = 5000;
        Out.Statuses.Add(Protection);
    }
    return Out;
}

FLDObservedUnitView ObservedMember(uint32 Handle, uint8 Creature, bool bReturning)
{
    FLDObservedUnitView Out;
    Out.Handle = FGuid(0xF0, 0, 0, Handle);
    Out.ObservationEpoch = 2;
    Out.StateRevision = 1;
    Out.AuthorizedFieldMask = LDObservation::CampFields;
    Out.Kind = ELDObservedUnitKind::CampMember;
    Out.FeetCm = FVector(2000, 0, 0);
    Out.CreatureId = Creature;
    Out.Health.CurrentP2 = Out.Health.MaxP2 = 42000;
    if (bReturning)
    {
        FLDObservedStatus Returning;
        Returning.StatusId = uint8(ELDDemoStatusId::CampReturning);
        Out.Statuses.Add(Returning);
    }
    return Out;
}

bool RunProjections(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    FString Error;

    // The approved ids, at synthetic positions: every camp of the catalog, one spawn, three airdrops, two dorms.
    const auto& Refs = C.Get().World;
    FLDDemoWorldGeometry World;
    World.Anchors = {Anchor(*Refs.CaptureId, ELDDemoWorldAnchorKind::Capture, 0, 3000),
        Anchor(*Refs.SpawnIds[0], ELDDemoWorldAnchorKind::Spawn, 10, 20),
        Anchor(TEXT("airdrop_ne"), ELDDemoWorldAnchorKind::Airdrop, 1940, 2670),
        Anchor(TEXT("airdrop_nw"), ELDDemoWorldAnchorKind::Airdrop, -1940, 2670),
        Anchor(TEXT("airdrop_s"), ELDDemoWorldAnchorKind::Airdrop, 0, -3300),
        // D26: Boss patrol points are not places a body goes; the projection leaves them out.
        Anchor(TEXT("boss_patrol_1"), ELDDemoWorldAnchorKind::BossWaypoint, 2400, 2400),
        Anchor(TEXT("rest_spawn_0"), ELDDemoWorldAnchorKind::RestSpawn, 6500, -500),
        Anchor(TEXT("rest_service_1"), ELDDemoWorldAnchorKind::RestService, 6700, 700),
        Anchor(TEXT("dorm_nw"), ELDDemoWorldAnchorKind::Dorm, -4400, 4400), Anchor(TEXT("dorm_se"), ELDDemoWorldAnchorKind::Dorm, 4400, -4400)};
    FString HighId, LowId, EliteId, AncientId;
    for (int32 Index = 0; Index < C.Get().Camps.Num(); ++Index)
    {
        const FLDDemoCampPlacement& Camp = C.Get().Camps[Index];
        const auto* Definition=Monster(Test,C,*Camp.MonsterId);
        if(!Definition){return false;}
        FString& Seen = Definition->Tier==ELDDemoCampTier::Low ? LowId : Definition->Tier==ELDDemoCampTier::Elite ? EliteId
            : Definition->Tier==ELDDemoCampTier::Ancient ? AncientId : HighId;
        if (Seen.IsEmpty()) { Seen = Camp.AnchorId; }
        World.Anchors.Add(Anchor(*Camp.AnchorId, ELDDemoWorldAnchorKind::Camp, 300 * Index, -2000, int32(Definition->CountPerCamp)));
    }
    const int32 Places = World.Anchors.Num() - 3;
    TArray<FLDOpponentPOI> POIs;
    bool bGood = Test.TestTrue(TEXT("Approved anchors and the camp roster form the public places: ") + Error,
        LDOpponentFrame::ReadPublicPOIs(World, C, POIs, Error) && POIs.Num() == Places);
    bGood &= Test.TestFalse(TEXT("Rest-only anchors never become field destinations"), POIs.ContainsByPredicate(
        [](const FLDOpponentPOI& P) { return P.Id == TEXT("rest_spawn_0") || P.Id == TEXT("rest_service_1"); }));
    const auto* DropPOI = POIs.FindByPredicate([](const FLDOpponentPOI& P) { return P.Id == TEXT("airdrop_s"); });
    bGood &= Test.TestTrue(TEXT("D26: each airdrop point is a public place"),
        DropPOI && DropPOI->Kind == ELDOpponentPOIKind::Airdrop && DropPOI->FootCm.Equals(FVector(0, -3300, 0)));
    const auto* DormPOI = POIs.FindByPredicate([](const FLDOpponentPOI& P) { return P.Id == TEXT("dorm_se"); });
    bGood &= Test.TestTrue(TEXT("D21: each dorm is public recovery ground"),
        DormPOI && DormPOI->Kind == ELDOpponentPOIKind::Dorm && DormPOI->FootCm.Equals(FVector(4400, -4400, 0)));
    const auto* High = POIs.FindByPredicate([&HighId](const FLDOpponentPOI& P) { return P.Id == FName(*HighId); });
    const auto* Low = POIs.FindByPredicate([&LowId](const FLDOpponentPOI& P) { return P.Id == FName(*LowId); });
    const auto* Elite = POIs.FindByPredicate([&EliteId](const FLDOpponentPOI& P) { return P.Id == FName(*EliteId); });
    const auto* Ancient=POIs.FindByPredicate([&AncientId](const FLDOpponentPOI& P){return P.Id==FName(*AncientId);});
    const auto* Spawn = POIs.FindByPredicate([&Refs](const FLDOpponentPOI& P) { return P.Id == FName(*Refs.SpawnIds[0]); });
    bGood &= Test.TestTrue(TEXT("Camp tier and creature come from the public catalog"),
        High && High->Kind == ELDOpponentPOIKind::Camp && High->Tier == ELDDemoCampTier::High && High->MonsterId == TEXT("monster_guardian")
        && Low && Low->Tier == ELDDemoCampTier::Low && Low->MonsterId == TEXT("monster_scavenger")
        && Elite && Elite->Tier == ELDDemoCampTier::Elite && Elite->MonsterId == TEXT("monster_advisor")
        && Ancient && Ancient->Tier==ELDDemoCampTier::Ancient && Ancient->MonsterId==TEXT("monster_director")
        && Spawn && Spawn->Kind == ELDOpponentPOIKind::Spawn && Spawn->FootCm.Equals(FVector(10, 20, 0)) && Spawn->SurfaceId == TEXT("ground"));
    const auto Without = [&World](ELDDemoWorldAnchorKind Kind, int32 Count)
    {
        auto Out = World;
        for (int32 Index = Out.Anchors.Num() - 1; Index >= 0 && Count > 0; --Index)
        {
            if (Out.Anchors[Index].Kind == Kind) { Out.Anchors.RemoveAt(Index); --Count; }
        }
        return Out;
    };
    bGood &= Test.TestFalse(TEXT("A world without any dorm is refused"),
        LDOpponentFrame::ReadPublicPOIs(Without(ELDDemoWorldAnchorKind::Dorm, 2), C, POIs, Error));
    bGood &= Test.TestTrue(TEXT("A world without fallback airdrop anchors still resolves"),
        LDOpponentFrame::ReadPublicPOIs(Without(ELDDemoWorldAnchorKind::Airdrop, 3), C, POIs, Error));
    auto Unplaced = World;
    Unplaced.Anchors.Add(Anchor(TEXT("x9"), ELDDemoWorldAnchorKind::Camp, 0, 0, 2));
    bGood &= Test.TestFalse(TEXT("A camp anchor outside the approved roster is refused"), LDOpponentFrame::ReadPublicPOIs(Unplaced, C, POIs, Error));
    bGood &= Test.TestFalse(TEXT("A world missing an approved camp is refused"),
        LDOpponentFrame::ReadPublicPOIs(Without(ELDDemoWorldAnchorKind::Camp, 1), C, POIs, Error));
    bGood &= Test.TestFalse(TEXT("A world without its capture place is refused"),
        LDOpponentFrame::ReadPublicPOIs(Without(ELDDemoWorldAnchorKind::Capture, 1), C, POIs, Error));
    auto Unknown = World;
    Unknown.Anchors.Add(Anchor(TEXT("s99"), ELDDemoWorldAnchorKind::Spawn, 0, 0));
    bGood &= Test.TestFalse(TEXT("An unapproved public anchor is refused"), LDOpponentFrame::ReadPublicPOIs(Unknown, C, POIs, Error));
    auto Duplicate = World;
    Duplicate.Anchors.Add(Anchor(*Refs.SpawnIds[0], ELDDemoWorldAnchorKind::Spawn, 0, 0));
    bGood &= Test.TestFalse(TEXT("Duplicate public ids are refused"), LDOpponentFrame::ReadPublicPOIs(Duplicate, C, POIs, Error));

    FLDWorldView View;
    View.Schema = LDObservation::Schema;
    View.MatchGeneration = 7;
    View.Generation = 1;
    View.Revision = 1;
    View.WorldMapId = TEXT("demo_world");
    View.WorldLayoutRevision = 1;
    View.WorldGeometryRevision = 1;
    View.SampledAtServerSec = 1.;
    View.Footprint.SourceStatus = ELDObservationSource::ActiveBody;
    View.Footprint.RadiusCm = 1400;
    View.Footprint.CurrentBits.SetNumZeroed(LDObservation::CoverageBytes);
    View.Units = {ObservedContender(1, 100, uint8(ELDDemoStatusId::RespawnProtection)),
        ObservedMember(2, uint8(ELDDemoMonsterId::MonsterGuardian), true)};
    TArray<FLDOpponentUnit> Units;
    bGood &= Test.TestTrue(TEXT("A valid authorized frame maps: ") + Error,
        LDOpponentFrame::ReadObservedUnits(View, 7, C, Units, Error) && Units.Num() == 2);
    if (Units.Num() == 2)
    {
        bGood &= Test.TestTrue(TEXT("Contender identity, health and protection"),
            Units[0].Kind == ELDOpponentUnitKind::Contender && Units[0].ContenderId == View.Units[0].ContenderId
            && Units[0].Handle == View.Units[0].Handle && Units[0].HpP2.Get(0) == 50000 && Units[0].bProtected && !Units[0].bReturning);
        bGood &= Test.TestTrue(TEXT("Camp member creature and the public Returning cue"),
            Units[1].Kind == ELDOpponentUnitKind::CampMember && Units[1].MonsterId == TEXT("monster_guardian")
            && Units[1].Epoch == 2 && Units[1].bReturning && !Units[1].bProtected && Units[1].MaxHpP2.Get(0) == 42000);
    }
    bGood &= Test.TestFalse(TEXT("A frame of another match is refused"), LDOpponentFrame::ReadObservedUnits(View, 8, C, Units, Error));
    auto Malformed = View;
    Malformed.Schema = 0;
    bGood &= Test.TestFalse(TEXT("A malformed frame is refused, never read as empty"),
        LDOpponentFrame::ReadObservedUnits(Malformed, 7, C, Units, Error) || Units.Num() != 0);

    FLDProgressionView Progression;
    Progression.bValid = true;
    Progression.Generation = 7;
    Progression.Level = 3;
    Progression.BuildRevision = 9;
    Progression.UnspentPoints = 4;
    Progression.ActiveOpportunitiesConsumed = 2;
    FLDActiveSlotView Bolt;
    Bolt.DefinitionId = TEXT("active_snark_bolt");
    Bolt.Slot = 0;
    Progression.Actives = {Bolt};
    Progression.PendingBlueprints = {TEXT("active_elbow")};
    for (const auto& Stat : C.Get().Stats)
    {
        FLDStatPointsView Row;
        Row.StatId = FName(*Stat.Id);
        Row.Points = Stat.Id == TEXT("stat_strength") ? 2 : 0;
        Progression.StatPoints.Add(Row);
    }
    Progression.bHasActiveOffer = true;
    Progression.ActiveOffer.OfferId = FGuid(0xF2, 0, 0, 1);
    Progression.ActiveOffer.OfferRevision = 4;
    Progression.ActiveOffer.OpportunityOrdinal = 3;
    Progression.ActiveOffer.Options = {TEXT("active_not_mad")};
    FLDOpponentSelf Self;
    const auto Expected = LDAttributeProjection::Project(FLDAttributeBuildValues(3,
        {FLDStatPointsValue(TEXT("stat_strength"), 2)}), C);
    bGood &= Test.TestTrue(TEXT("Own build maps through the shared attribute projection: ") + Error,
        Expected.IsSuccess() && LDOpponentFrame::ReadOwnBuild(Progression, TArray<FLDDemoStatBonus>(), C, Self, Error)
        && Self.Attributes.ADP2 == Expected.Value->Final.ADP2 && Self.Attributes.ArmorP2 == Expected.Value->Final.ArmorP2
        && Self.Attributes.AttackSpeed.Numerator * Expected.Value->Final.AttackSpeed.Denominator
            == Expected.Value->Final.AttackSpeed.Numerator * Self.Attributes.AttackSpeed.Denominator
        && Self.BuildRevision == 9 && Self.Level == 3 && Self.OffersConsumed == 2 && Self.UnspentPoints == 4
        && Self.Actives.Num() == 1 && Self.Actives[0].Slot == 0
        && Self.Blueprints == TArray<FString>({TEXT("active_elbow")}) && Self.StatPoints.Num() == C.Get().Stats.Num()
        && Self.Offer.IsSet() && Self.Offer->Ordinal == 3 && Self.Offer->Options == TArray<FString>({TEXT("active_not_mad")}));
    Progression.bHasActiveOffer = false;
    bGood &= Test.TestTrue(TEXT("Without a current offer none is proposed"),
        LDOpponentFrame::ReadOwnBuild(Progression, TArray<FLDDemoStatBonus>(), C, Self, Error) && !Self.Offer.IsSet());
    auto Optionless = Progression;
    Optionless.bHasActiveOffer = true;
    Optionless.ActiveOffer.Options.Reset();
    bGood &= Test.TestFalse(TEXT("An offer without an option is refused"), LDOpponentFrame::ReadOwnBuild(Optionless, TArray<FLDDemoStatBonus>(), C, Self, Error));
    auto Unpublished = Progression;
    Unpublished.bValid = false;
    bGood &= Test.TestFalse(TEXT("An unpublished progression view is refused"), LDOpponentFrame::ReadOwnBuild(Unpublished, TArray<FLDDemoStatBonus>(), C, Self, Error));
    auto Levelless = Progression;
    Levelless.Level = 0;
    bGood &= Test.TestFalse(TEXT("A progression view without a level is refused"), LDOpponentFrame::ReadOwnBuild(Levelless, TArray<FLDDemoStatBonus>(), C, Self, Error));
    {
        // A game build prints each id with whichever spelling registered first; the editor keeps these spellings, so
        // this exercises the mapping back to the lowercase content ids that the policy compares as text.
        auto Cased = Progression;
        Cased.bHasActiveOffer = true;
        Cased.Actives[0].DefinitionId = TEXT("Active_Snark_Bolt");
        Cased.PendingBlueprints[0] = TEXT("ACTIVE_ELBOW");
        for (auto& Row : Cased.StatPoints) { if (Row.StatId == TEXT("stat_strength")) { Row.StatId = TEXT("Stat_Strength"); } }
        Cased.ActiveOffer.Options[0] = TEXT("Active_Not_Mad");
        FLDOpponentSelf CasedSelf;
        bGood &= Test.TestTrue(TEXT("Ids printed in another casing map to the lowercase content ids and the same build: ") + Error,
            Expected.IsSuccess() && LDOpponentFrame::ReadOwnBuild(Cased, TArray<FLDDemoStatBonus>(), C, CasedSelf, Error)
            && CasedSelf.Actives.Num() == 1 && CasedSelf.Actives[0].DefinitionId == TEXT("active_snark_bolt")
            && CasedSelf.Blueprints[0] == TEXT("active_elbow")
            && CasedSelf.Offer.IsSet() && CasedSelf.Offer->Options[0] == TEXT("active_not_mad")
            && CasedSelf.Attributes.ADP2 == Expected.Value->Final.ADP2 && CasedSelf.Attributes.ArmorP2 == Expected.Value->Final.ArmorP2);
    }
    {
        // Packaged-casing variants: canonical ids reach the same catalog entries and make exactly the canonical decisions.
        bGood &= Test.TestTrue(TEXT("Canonical ids are the lowercase content ids; an absent id is empty"),
            LDOpponentFrame::CanonicalId(FName(TEXT("Attr_Protein"))) == TEXT("attr_protein")
            && LDOpponentFrame::CanonicalId(FName(TEXT("Monster_Scavenger"))) == TEXT("monster_scavenger")
            && LDOpponentFrame::CanonicalId(NAME_None).IsEmpty());
        FLDOpponentDecisionFrame CaseBase;
        if (!BaseFrame(Test, C, CaseBase)) { return false; }
        auto CaseCanonFrame = CaseBase;
        CaseCanonFrame.Units = {Unit(1, ELDOpponentUnitKind::CampMember, 2000, 100, TEXT("monster_scavenger"))};
        auto CaseMappedFrame = CaseCanonFrame;
        for (auto& Place : CaseMappedFrame.POIs)
        {
            if (Place.MonsterId == TEXT("monster_scavenger"))
            {
                Place.MonsterId = LDOpponentFrame::CanonicalId(FName(TEXT("Monster_Scavenger")));
            }
        }
        FLDOpponentPolicyState CaseCanonState, CaseMappedState;
        const auto CaseCanonDecision = LDOpponentPolicy::Decide(CaseCanonFrame, C, CaseCanonState);
        const auto CaseMappedDecision = LDOpponentPolicy::Decide(CaseMappedFrame, C, CaseMappedState);
        bGood &= Test.TestTrue(TEXT("A camp monster printed as Monster_Scavenger still owns its visible member, which is attacked as for the content id"),
            CaseCanonDecision.Mode == ELDOpponentMode::Farm && CaseCanonDecision.Body.Kind == ELDOpponentBodyKind::AttackUnit
            && CaseCanonDecision.Body.Handle == CaseCanonFrame.Units[0].Handle
            && CaseMappedDecision.Mode == CaseCanonDecision.Mode && CaseMappedDecision.Body.Kind == CaseCanonDecision.Body.Kind
            && CaseMappedDecision.Body.Handle == CaseCanonDecision.Body.Handle && CaseMappedDecision.Body.POI == CaseCanonDecision.Body.POI);
    }

    FLDCombatOwnerView Combat;
    Combat.bHasBody = true;
    Combat.HPP2 = 30000;
    Combat.MaxHPP2 = 62000;
    Combat.MomentumP2 = 10000;
    Combat.MaxMomentumP2 = 28000;
    Combat.NextAttackAtMs = 12345;
    Combat.bRooted = true;
    FLDCombatStatusView Root;
    Root.StatusId = uint8(ELDDemoStatusId::Root);
    Root.ExpiresAtMs = 10700;
    Combat.Statuses = {Root};
    const auto Entry = [](ELDCombatEntry Slot, ELDCombatSourceKind Kind, const TCHAR* Id, int64 ReadyAt, ELDCombatReject Why)
    {
        FLDCombatEntryView Out;
        Out.Entry = Slot;
        Out.SourceKind = Kind;
        Out.DefinitionId = Id;
        Out.ReadyAtMs = ReadyAt;
        Out.Unavailable = Why;
        return Out;
    };
    Combat.Entries = {Entry(ELDCombatEntry::Q, ELDCombatSourceKind::Learned, TEXT("active_snark_bolt"), 9000, ELDCombatReject::None),
        Entry(ELDCombatEntry::W, ELDCombatSourceKind::Learned, TEXT("active_not_mad"), 15000, ELDCombatReject::Cooldown),
        Entry(ELDCombatEntry::E, ELDCombatSourceKind::Learned, TEXT("active_elbow"), 9000, ELDCombatReject::None),
        Entry(ELDCombatEntry::Dash, ELDCombatSourceKind::Innate, TEXT("innate_dash"), 0, ELDCombatReject::ControlBlocked)};
    Combat.Entries.Last().RangeCm = 450;
    bGood &= Test.TestTrue(TEXT("Own combat view maps resources, readiness, the innate dash reach and Root: ") + Error,
        LDOpponentFrame::ReadOwnCombat(Combat, 10000, Self, Error) && Self.HpP2 == 30000 && Self.MaxMomentumP2 == 28000
        && Self.BasicReadyAtMs == 12345 && Self.MoveBlockedUntilMs == 10700 && Self.Sources.Num() == 4
        && Self.Sources[0].Slot == ELDOpponentSourceSlot::Q && Self.Sources[0].bReady
        && Self.Sources[1].Slot == ELDOpponentSourceSlot::W && !Self.Sources[1].bReady
        && Self.Sources[2].Slot == ELDOpponentSourceSlot::E && Self.Sources[2].bReady
        && Self.Sources[3].Slot == ELDOpponentSourceSlot::Dash && !Self.Sources[3].bReady && Self.Sources[3].RangeCm == 450);
    {
        auto Cased = Combat;
        Cased.Entries[0].DefinitionId = TEXT("Active_Snark_Bolt");
        FLDOpponentSelf CasedSelf;
        bGood &= Test.TestTrue(TEXT("A source id printed in another casing maps to its lowercase content id"),
            LDOpponentFrame::ReadOwnCombat(Cased, 10000, CasedSelf, Error) && CasedSelf.Sources.Num() == 4
            && CasedSelf.Sources[0].DefinitionId == TEXT("active_snark_bolt"));
    }
    Combat.Statuses.Reset();
    bGood &= Test.TestTrue(TEXT("Rooted without a timed status still blocks movement now"),
        LDOpponentFrame::ReadOwnCombat(Combat, 10000, Self, Error) && Self.MoveBlockedUntilMs > 10000);
    Combat.bHasBody = false;
    bGood &= Test.TestFalse(TEXT("No living body is an explicit failure"), LDOpponentFrame::ReadOwnCombat(Combat, 10000, Self, Error));

    bGood &= Test.TestTrue(TEXT("Order receipts map to the policy's order states"),
        LDOpponentFrame::OrderStatus(ELDOrderStatus::Queued) == ELDOpponentOrderStatus::Pending
        && LDOpponentFrame::OrderStatus(ELDOrderStatus::Activated) == ELDOpponentOrderStatus::Active
        && LDOpponentFrame::OrderStatus(ELDOrderStatus::Progress) == ELDOpponentOrderStatus::Active
        && LDOpponentFrame::OrderStatus(ELDOrderStatus::Completed) == ELDOpponentOrderStatus::Completed
        && LDOpponentFrame::OrderStatus(ELDOrderStatus::Cancelled) == ELDOpponentOrderStatus::Cancelled
        && LDOpponentFrame::OrderStatus(ELDOrderStatus::Rejected) == ELDOpponentOrderStatus::Failed);
    return bGood;
}

bool KeyIs(const FLDOpponentRetryKey& Key, ELDOpponentFailure Category, FName Place, const FGuid& Target, uint8 Slot = 0)
{
    return Key.Category == Category && Key.POI == Place && Key.Target == Target && Key.Slot == Slot;
}

bool RunOutcomes(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    const auto& AI = C.Get().Parameters.AI;
    using EBody = ELDOpponentBodyKind;
    using EFailure = ELDOpponentFailure;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }

    FLDOpponentPolicyState State;
    auto Decision = LDOpponentPolicy::Decide(Base, C, State);
    bool bGood = Test.TestTrue(TEXT("A camp move carries its public path key"),
        Decision.Body.Kind == EBody::MoveGround && KeyIs(Decision.Body.Key, EFailure::Path, TEXT("l1"), FGuid()));

    auto Frame = Base;
    Frame.Units = {Unit(1, ELDOpponentUnitKind::CampMember, 2000, 100, TEXT("monster_scavenger")),
        Unit(2, ELDOpponentUnitKind::CampMember, 2100, 0, TEXT("monster_scavenger"))};
    Frame.Units[1].HpP2 = 60000;
    const FGuid First = Frame.Units[0].Handle, Second = Frame.Units[1].Handle;
    State = FLDOpponentPolicyState();
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("An attack carries the handle's engagement key"), Decision.Body.Kind == EBody::AttackUnit
        && Decision.Body.Handle == First && KeyIs(Decision.Body.Key, EFailure::Engagement, NAME_None, First));
    LDOpponentPolicy::RecordOutcome(State, Decision.Body.Key, ELDOpponentOutcome::Failed, Frame.Self, Frame.Public.NowMs, AI);
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("A refused attack waits out its backoff instead of re-sending each decision"),
        Decision.Body.Kind == EBody::None);
    auto Moving = Frame;
    Moving.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Moving.Order.Status = ELDOpponentOrderStatus::Active;
    Moving.Order.POI = TEXT("l1");
    FLDOpponentPolicyState MovingState = State;
    bGood &= Test.TestTrue(TEXT("During that backoff a live approach keeps moving instead of being stopped"),
        LDOpponentPolicy::Decide(Moving, C, MovingState).Body.Kind == EBody::Keep);
    Frame.Public.NowMs += AI.RetryInitialBackoffMs;
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("After the backoff the same visible target is attacked again"),
        Decision.Body.Kind == EBody::AttackUnit && Decision.Body.Handle == First);
    LDOpponentPolicy::RecordOutcome(State, Decision.Body.Key, ELDOpponentOutcome::TargetLost, Frame.Self, Frame.Public.NowMs, AI);
    bGood &= Test.TestTrue(TEXT("A lost target is released at once"), !State.TargetHandle.IsValid());
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("A lost handle is not re-picked; another visible member is attacked"),
        Decision.Body.Kind == EBody::AttackUnit && Decision.Body.Handle == Second && State.TargetHandle == Second);

    Frame = Base;
    Frame.Self.Actives = {Active(TEXT("active_snark_bolt"), 0)};
    FLDOpponentSource Bolt;
    Bolt.Slot = ELDOpponentSourceSlot::Q;
    Bolt.DefinitionId = TEXT("active_snark_bolt");
    Bolt.bReady = true;
    Frame.Self.Sources = {Bolt};
    Frame.Units = {Unit(3, ELDOpponentUnitKind::Contender, 300, 0)};
    State = FLDOpponentPolicyState();
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("An activation carries its source slot and visible target"), Decision.Body.Kind == EBody::Activate
        && KeyIs(Decision.Body.Key, EFailure::Activation, NAME_None, Frame.Units[0].Handle, uint8(ELDOpponentSourceSlot::Q)));
    LDOpponentPolicy::RecordOutcome(State, Decision.Body.Key, ELDOpponentOutcome::TargetLost, Frame.Self, Frame.Public.NowMs, AI);
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("A unit lost to an activation is not chased by a basic attack order either"),
        Decision.Body.Kind == EBody::MoveGround && Decision.Body.POI == TEXT("l1"));

    Frame = Base;
    const FLDOpponentOffer Offer = ActiveOffer({TEXT("active_elbow")}, 5, 2);
    Frame.Self.Offer = Offer;
    State = FLDOpponentPolicyState();
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("A skip carries its offer key"), Decision.Build.Kind == ELDOpponentBuildKind::SkipActive
        && KeyIs(Decision.Build.Key, EFailure::Build, NAME_None, Offer.OfferId, uint8(ELDOpponentBuildKind::SkipActive)));
    bGood &= Test.TestTrue(TEXT("The body keeps farming alongside the choice"), Decision.Body.Kind == EBody::MoveGround
        && Decision.Body.POI == TEXT("l1"));
    const FLDOpponentRetryKey ChoiceKey = Decision.Build.Key;
    for (int64 Attempt = 0; Attempt < AI.RetryMaxAttempts; ++Attempt)
    {
        LDOpponentPolicy::RecordOutcome(State, ChoiceKey, ELDOpponentOutcome::Failed, Frame.Self, Frame.Public.NowMs, AI);
    }
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("An exhausted choice is not proposed again for this offer revision; farming goes on"),
        Decision.Build.Kind == ELDOpponentBuildKind::None && Decision.Body.Kind == EBody::MoveGround && Decision.Body.POI == TEXT("l1"));
    auto Revised = Frame;
    Revised.Self.Offer->OfferRevision += 1;
    FLDOpponentPolicyState RevisedState = State;
    bGood &= Test.TestTrue(TEXT("A new offer revision gives the choice a fresh budget"),
        LDOpponentPolicy::Decide(Revised, C, RevisedState).Build.Kind == ELDOpponentBuildKind::SkipActive);
    LDOpponentPolicy::RecordOutcome(State, ChoiceKey, ELDOpponentOutcome::Succeeded, Frame.Self, Frame.Public.NowMs, AI);
    bGood &= Test.TestTrue(TEXT("A final success clears the choice key"),
        LDOpponentPolicy::Decide(Frame, C, State).Build.Kind == ELDOpponentBuildKind::SkipActive);
    return bGood;
}

bool RunRequests(FAutomationTestBase& Test)
{
    using EBody = ELDOpponentBodyKind;
    using ESettle = ELDOpponentSettle;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    FString Error;
    FLDMoveIdentity Last, Next;
    bool bGood = Test.TestTrue(TEXT("The first order of a life is Order 1 at Epoch 0"),
        LDOpponentRequests::NextMoveIdentity(Last, 7, 1, false, Next) && Next.Match == 7 && Next.Life == 1 && Next.Order == 1
        && Next.Epoch == 0);
    Last = Next;
    bGood &= Test.TestTrue(TEXT("A Stop advances both Order and Epoch"),
        LDOpponentRequests::NextMoveIdentity(Last, 7, 1, true, Next) && Next.Order == 2 && Next.Epoch == 1);
    Last = Next;
    bGood &= Test.TestTrue(TEXT("A later order keeps the Stop epoch"),
        LDOpponentRequests::NextMoveIdentity(Last, 7, 1, false, Next) && Next.Order == 3 && Next.Epoch == 1);
    Last = Next;
    bGood &= Test.TestTrue(TEXT("A new life restarts the per-life sequence"),
        LDOpponentRequests::NextMoveIdentity(Last, 7, 2, false, Next) && Next.Life == 2 && Next.Order == 1 && Next.Epoch == 0);
    Last.Order = MAX_uint32;
    bGood &= Test.TestFalse(TEXT("An exhausted order space is refused, never wrapped"),
        LDOpponentRequests::NextMoveIdentity(Last, 7, 1, false, Next));
    bGood &= Test.TestFalse(TEXT("No identity without a match and a life"),
        LDOpponentRequests::NextMoveIdentity(FLDMoveIdentity(), 0, 1, false, Next));

    const TArray<FLDOpponentPOI> Places = {POI(TEXT("l1"), ELDOpponentPOIKind::Camp, 2000, 0, TEXT("monster_scavenger"))};
    FLDMoveIdentity Identity;
    Identity.Match = 7;
    Identity.Life = 1;
    Identity.Order = 4;
    FLDSpatialOrderRequest Order;
    FLDOpponentBodyIntent Move;
    Move.Kind = EBody::MoveGround;
    Move.POI = TEXT("l1");
    bGood &= Test.TestTrue(TEXT("MoveGround targets the public anchor on its registered surface: ") + Error,
        LDOpponentRequests::BuildOrder(Move, Places, Identity, Order, Error) && Order.Kind == ELDSpatialOrderKind::MoveGround
        && Order.Identity == Identity && FVector(Order.GroundCm) == FVector(2000, 0, 0) && Order.SurfaceHint == FName(TEXT("ground")));
    FLDOpponentBodyIntent Attack;
    Attack.Kind = EBody::AttackUnit;
    Attack.Handle = FGuid(0xD0, 0, 0, 1);
    Attack.Epoch = 3;
    bGood &= Test.TestTrue(TEXT("AttackUnit carries only the observer-local handle"),
        LDOpponentRequests::BuildOrder(Attack, Places, Identity, Order, Error) && Order.Kind == ELDSpatialOrderKind::AttackUnit
        && Order.Observed == Attack.Handle && Order.ObservationEpoch == 3 && FVector(Order.GroundCm).IsZero() && Order.SurfaceHint.IsNone());
    Attack.Epoch = 0;
    bGood &= Test.TestFalse(TEXT("A handle without its observation epoch is refused"),
        LDOpponentRequests::BuildOrder(Attack, Places, Identity, Order, Error));
    Move.POI = TEXT("nowhere");
    bGood &= Test.TestFalse(TEXT("An unknown place is refused"), LDOpponentRequests::BuildOrder(Move, Places, Identity, Order, Error));
    Move.POI = TEXT("l1");
    bGood &= Test.TestFalse(TEXT("Order 0 is never a valid identity"),
        LDOpponentRequests::BuildOrder(Move, Places, FLDMoveIdentity(), Order, Error));
    FLDOpponentBodyIntent Stop;
    Stop.Kind = EBody::Stop;
    bGood &= Test.TestFalse(TEXT("Stop is a cancel, not an order"), LDOpponentRequests::BuildOrder(Stop, Places, Identity, Order, Error));
    FLDOpponentBodyIntent Activation;
    Activation.Kind = EBody::Activate;
    Activation.POI = TEXT("l1");
    bGood &= Test.TestFalse(TEXT("An activation is a combat action, not a spatial order"),
        LDOpponentRequests::BuildOrder(Activation, Places, Identity, Order, Error));

    FLDCombatActionRequest Action;
    FLDOpponentBodyIntent Cast;
    Cast.Kind = EBody::Activate;
    Cast.Source = ELDOpponentSourceSlot::W;
    Cast.TargetMode = ELDDemoTargetMode::Self;
    bGood &= Test.TestTrue(TEXT("A self activation of the W slot: ") + Error,
        LDOpponentRequests::BuildAction(Cast, 7, 1, 5, 11, Action, Error) && Action.Entry == ELDCombatEntry::W
        && Action.Target.Kind == ELDCombatTargetKind::Self && Action.Generation == 7 && Action.Life == 1
        && Action.DirectSequence == 5 && Action.ExpectedSourceRevision == 11);
    Cast.Source = ELDOpponentSourceSlot::Q;
    Cast.TargetMode = ELDDemoTargetMode::Unit;
    Cast.Handle = FGuid(0xD0, 0, 0, 2);
    Cast.Epoch = 4;
    bGood &= Test.TestTrue(TEXT("A unit activation names the observer-local handle"),
        LDOpponentRequests::BuildAction(Cast, 7, 1, 6, 11, Action, Error) && Action.Entry == ELDCombatEntry::Q
        && Action.Target.Kind == ELDCombatTargetKind::Unit && Action.Target.Observed == Cast.Handle
        && Action.Target.ObservationEpoch == 4);
    Cast.Epoch = 0;
    bGood &= Test.TestFalse(TEXT("A unit activation without its observation epoch is refused"),
        LDOpponentRequests::BuildAction(Cast, 7, 1, 6, 11, Action, Error));
    Cast.Source = ELDOpponentSourceSlot::Dash;
    Cast.TargetMode = ELDDemoTargetMode::DirectionDash;
    Cast.Direction = FVector(0, 3, 4);
    bGood &= Test.TestTrue(TEXT("The innate dash goes out on the D entry with a planar normalized direction"),
        LDOpponentRequests::BuildAction(Cast, 7, 1, 7, 11, Action, Error) && Action.Entry == ELDCombatEntry::Dash
        && Action.Target.Kind == ELDCombatTargetKind::Direction && FVector(Action.Target.Direction).Equals(FVector(0, 1, 0), 1.e-4));
    Cast.Direction = FVector(0, 0, 1);
    bGood &= Test.TestFalse(TEXT("A vertical-only direction is refused"), LDOpponentRequests::BuildAction(Cast, 7, 1, 8, 11, Action, Error));
    Cast.Direction = FVector(1, 0, 0);
    bGood &= Test.TestFalse(TEXT("A direct sequence is required"), LDOpponentRequests::BuildAction(Cast, 7, 1, 0, 11, Action, Error));
    // #147 active_quick_meeting: a ground zone names its requested point.
    Cast.Source = ELDOpponentSourceSlot::Q;
    Cast.TargetMode = ELDDemoTargetMode::GroundPoint;
    Cast.Point = FVector(120, -340, 0);
    bGood &= Test.TestTrue(TEXT("A ground activation sends the requested point: ") + Error,
        LDOpponentRequests::BuildAction(Cast, 7, 1, 9, 11, Action, Error) && Action.Entry == ELDCombatEntry::Q
        && Action.Target.Kind == ELDCombatTargetKind::Point && FVector(Action.Target.Point).Equals(Cast.Point, 1.)
        && !Action.Target.Observed.IsValid());

    FLDProgressionView Progression;
    Progression.bValid = true;
    Progression.Generation = 7;
    Progression.Life = 1;
    Progression.LifePhase = ELDLifePhase::Dead;
    Progression.BuildRevision = 9;
    Progression.CatalogDigest.Bytes[0] = 0xAB;
    Progression.bHasActiveOffer = true;
    Progression.ActiveOffer.OfferId = FGuid(0xF2, 0, 0, 1);
    Progression.ActiveOffer.OfferRevision = 4;
    Progression.ActiveOffer.Options = {TEXT("active_not_mad"), TEXT("active_elbow")};
    FLDActiveSlotView Bolt;
    Bolt.DefinitionId = TEXT("active_snark_bolt");
    Bolt.Slot = 1;
    Progression.Actives = {Bolt};
    Progression.PendingBlueprints = {TEXT("active_seethe")};
    Progression.UnspentPoints = 3;
    for (int32 Index = 0; Index < 5; ++Index)
    {
        FLDStatPointsView Row;
        Row.StatId = FName(*FString::Printf(TEXT("stat_%d"), Index));
        Progression.StatPoints.Add(Row);
    }
    FLDOpponentBuildIntent Choose;
    Choose.Kind = ELDOpponentBuildKind::ChooseActive;
    Choose.OfferId = Progression.ActiveOffer.OfferId;
    Choose.OfferRevision = 4;
    Choose.Option = TEXT("active_elbow");
    FLDBuildCommand Command;
    FName Decoded;
    bGood &= Test.TestTrue(TEXT("A choice echoes the offer, the current life phase and revisions and asks to learn now: ") + Error,
        LDOpponentRequests::BuildCommand(Choose, Progression, C, 3, Command, Error) && Command.Kind == ELDBuildCommandKind::ActiveChoice
        && Command.Generation == 7 && Command.Life == 1 && Command.ExpectedLifePhase == ELDLifePhase::Dead && Command.RequestId == 3
        && Command.OfferId == Choose.OfferId && Command.OfferRevision == 4 && Command.Option.Decode(Decoded)
        && Decoded == FName(TEXT("active_elbow")) && Command.ExpectedBuildRevision == 9 && Command.CatalogDigest == Progression.CatalogDigest
        && Command.bLearnIfPossible && Command.Slot == FLDBuildCommand::AnySlot && Command.PointCounts.IsEmpty());
    Choose.OfferRevision = 5;
    bGood &= Test.TestFalse(TEXT("A stale offer revision is refused"), LDOpponentRequests::BuildCommand(Choose, Progression, C, 3, Command, Error));
    Choose.OfferRevision = 4;
    Choose.Option = TEXT("active_pants_down");
    bGood &= Test.TestFalse(TEXT("An active outside the offer is refused"),
        LDOpponentRequests::BuildCommand(Choose, Progression, C, 3, Command, Error));
    Choose.Option = TEXT("active_elbow");
    bGood &= Test.TestFalse(TEXT("Request id 0 is never sent"), LDOpponentRequests::BuildCommand(Choose, Progression, C, 0, Command, Error));
    auto Offerless = Progression;
    Offerless.bHasActiveOffer = false;
    bGood &= Test.TestFalse(TEXT("A choice without a current offer is refused"),
        LDOpponentRequests::BuildCommand(Choose, Offerless, C, 3, Command, Error));

    FLDOpponentBuildIntent Learn;
    Learn.Kind = ELDOpponentBuildKind::LearnBlueprint;
    Learn.Blueprint = TEXT("active_seethe");
    Learn.Slot = 0;
    bGood &= Test.TestTrue(TEXT("A blueprint learn names the blueprint and its empty slot: ") + Error,
        LDOpponentRequests::BuildCommand(Learn, Progression, C, 4, Command, Error) && Command.Kind == ELDBuildCommandKind::LearnBlueprint
        && Command.Blueprint.Decode(Decoded) && Decoded == FName(TEXT("active_seethe")) && Command.Slot == 0
        && Command.ExpectedBuildRevision == 9);
    Learn.Slot = 1;
    bGood &= Test.TestFalse(TEXT("An occupied slot is refused"), LDOpponentRequests::BuildCommand(Learn, Progression, C, 4, Command, Error));
    Learn.Slot = 3;
    bGood &= Test.TestFalse(TEXT("A slot beyond E is refused"), LDOpponentRequests::BuildCommand(Learn, Progression, C, 4, Command, Error));
    Learn.Slot = 2;
    Learn.Blueprint = TEXT("active_elbow");
    bGood &= Test.TestFalse(TEXT("A blueprint no longer pending is refused"),
        LDOpponentRequests::BuildCommand(Learn, Progression, C, 4, Command, Error));

    FLDOpponentBuildIntent Allocate;
    Allocate.Kind = ELDOpponentBuildKind::AllocatePoints;
    Allocate.PointCounts = {1, 1, 1, 0, 0};
    bGood &= Test.TestTrue(TEXT("An allocation carries one count per stat: ") + Error,
        LDOpponentRequests::BuildCommand(Allocate, Progression, C, 5, Command, Error) && Command.Kind == ELDBuildCommandKind::AllocatePoints
        && Command.PointCounts == Allocate.PointCounts);
    Allocate.PointCounts = {2, 1, 1, 0, 0};
    bGood &= Test.TestFalse(TEXT("More than the unspent points is refused"),
        LDOpponentRequests::BuildCommand(Allocate, Progression, C, 5, Command, Error));
    Allocate.PointCounts = {0, 0, 0, 0, 0};
    bGood &= Test.TestFalse(TEXT("An empty allocation is refused"), LDOpponentRequests::BuildCommand(Allocate, Progression, C, 5, Command, Error));
    Allocate.PointCounts = {1, 1};
    bGood &= Test.TestFalse(TEXT("An allocation missing stats is refused"),
        LDOpponentRequests::BuildCommand(Allocate, Progression, C, 5, Command, Error));

    // Spec §6: card moves and the current card offer, each built from the own latest view with its current guards; a stale
    // subject is refused.
    FLDCardInstanceView Hide;
    Hide.Serial = 1;
    Hide.DefinitionId = TEXT("card_spiky_hide");
    Hide.Target.Kind = ELDCardTargetKind::Body;
    FLDCardInstanceView Stored;
    Stored.Serial = 2;
    Stored.DefinitionId = TEXT("card_hard_skin");
    Progression.Cards = {Hide, Stored};
    FLDOpponentBuildIntent Uninstall;
    Uninstall.Kind = ELDOpponentBuildKind::UninstallCard;
    Uninstall.CardSerial = 1;
    bGood &= Test.TestTrue(TEXT("An uninstall names the installed copy with the current guards: ") + Error,
        LDOpponentRequests::BuildCommand(Uninstall, Progression, C, 6, Command, Error)
        && Command.Kind == ELDBuildCommandKind::UninstallCard && Command.CardSerial == 1
        && Command.ExpectedBuildRevision == 9 && Command.RequestId == 6);
    Uninstall.CardSerial = 2;
    bGood &= Test.TestFalse(TEXT("A stored copy is not uninstalled"), LDOpponentRequests::BuildCommand(Uninstall, Progression, C, 6, Command, Error));
    Uninstall.CardSerial = 9;
    bGood &= Test.TestFalse(TEXT("An unowned copy is not uninstalled"), LDOpponentRequests::BuildCommand(Uninstall, Progression, C, 6, Command, Error));
    FLDOpponentBuildIntent Install;
    Install.Kind = ELDOpponentBuildKind::InstallCard;
    Install.CardSerial = 2;
    Install.CardTarget = ELDCardTargetKind::Body;
    bGood &= Test.TestTrue(TEXT("A stored copy goes on its place (growth judges the gate): ") + Error,
        LDOpponentRequests::BuildCommand(Install, Progression, C, 7, Command, Error) && Command.Kind == ELDBuildCommandKind::InstallCard
        && Command.CardSerial == 2 && Command.CardTarget == ELDCardTargetKind::Body && Command.TargetDefinition == FLDDefinitionWire());
    Install.CardTarget = ELDCardTargetKind::Skill;
    Install.TargetId = TEXT("active_not_learned");
    bGood &= Test.TestFalse(TEXT("A skill place names a learned skill"), LDOpponentRequests::BuildCommand(Install, Progression, C, 7, Command, Error));
    Install.CardSerial = 1;
    Install.CardTarget = ELDCardTargetKind::Body;
    Install.TargetId.Reset();
    bGood &= Test.TestFalse(TEXT("An installed copy is not installed again"), LDOpponentRequests::BuildCommand(Install, Progression, C, 7, Command, Error));
    Progression.bHasCardOffer = true;
    Progression.CardOffer.OfferId = FGuid(0x289, 1, 2, 3);
    Progression.CardOffer.OfferRevision = 4;
    Progression.CardOffer.Options = {TEXT("card_spiky_hide"), TEXT("card_hard_skin"), TEXT("card_kill_streak")};
    FLDOpponentBuildIntent Pick;
    Pick.Kind = ELDOpponentBuildKind::PickCard;
    Pick.OfferId = Progression.CardOffer.OfferId;
    Pick.OfferRevision = 4;
    Pick.Option = TEXT("card_kill_streak");
    Pick.CardTarget = ELDCardTargetKind::Body;
    bGood &= Test.TestTrue(TEXT("A pick with a place asks to install in the same commit: ") + Error,
        LDOpponentRequests::BuildCommand(Pick, Progression, C, 7, Command, Error) && Command.Kind == ELDBuildCommandKind::PickCard
        && Command.bInstallIfPossible && Command.OfferRevision == 4 && Command.Option.Decode(Decoded) && Decoded == FName(TEXT("card_kill_streak")));
    Pick.OfferRevision = 3;
    bGood &= Test.TestFalse(TEXT("A pick against an older offer revision is refused"),
        LDOpponentRequests::BuildCommand(Pick, Progression, C, 7, Command, Error));
    Pick.OfferRevision = 4;
    Pick.Option = TEXT("card_not_offered");
    bGood &= Test.TestFalse(TEXT("A card outside the offer is refused"), LDOpponentRequests::BuildCommand(Pick, Progression, C, 7, Command, Error));
    FLDOpponentBuildIntent Shop;
    Shop.Kind = ELDOpponentBuildKind::ShopBuy;
    Shop.Slot = FLDBuildCommand::ShopSkillPointSlot;
    Shop.OfferRevision = 6;
    bGood &= Test.TestFalse(TEXT("A shop purchase without a stocked shelf is refused"),
        LDOpponentRequests::BuildCommand(Shop, Progression, C, 8, Command, Error));
    FLDProgressionView Stocked = Progression;
    Stocked.Shop.bStocked = true;
    Stocked.Shop.Revision = 6;
    bGood &= Test.TestTrue(TEXT("A shop purchase names the shelf revision and slot: ") + Error,
        LDOpponentRequests::BuildCommand(Shop, Stocked, C, 8, Command, Error) && Command.Kind == ELDBuildCommandKind::ShopBuy
        && Command.OfferRevision == 6 && Command.Slot == FLDBuildCommand::ShopSkillPointSlot && !Command.OfferId.IsValid()
        && Command.ExpectedBuildRevision == 9 && Command.Life == 1 && Command.CardSerial == 0 && Command.PointCounts.IsEmpty());
    Stocked.Shop.Revision = 7;
    bGood &= Test.TestFalse(TEXT("A purchase against a restocked shelf is refused"),
        LDOpponentRequests::BuildCommand(Shop, Stocked, C, 8, Command, Error));
    FLDOpponentBuildIntent Respec;
    Respec.Kind = ELDOpponentBuildKind::Respec;
    bGood &= Test.TestTrue(TEXT("A respec carries only the guards: ") + Error,
        LDOpponentRequests::BuildCommand(Respec, Progression, C, 9, Command, Error) && Command.Kind == ELDBuildCommandKind::Respec
        && Command.ExpectedBuildRevision == 9 && Command.PointCounts.IsEmpty() && Command.CardSerial == 0);
    bGood &= Test.TestFalse(TEXT("Request id 0 is never sent for a rest service either"),
        LDOpponentRequests::BuildCommand(Respec, Progression, C, 0, Command, Error));
    FLDOpponentBuildIntent Replace;
    Replace.Kind = ELDOpponentBuildKind::ReplaceActive;
    Replace.Blueprint = TEXT("active_seethe");
    Replace.Slot = 1;
    bGood &= Test.TestTrue(TEXT("A replacement names the pending blueprint and the learned slot: ") + Error,
        LDOpponentRequests::BuildCommand(Replace, Progression, C, 10, Command, Error) && Command.Kind == ELDBuildCommandKind::ReplaceActive
        && Command.Slot == 1 && Command.Blueprint.Decode(Decoded) && Decoded == FName(TEXT("active_seethe")));
    Replace.Slot = 0;
    bGood &= Test.TestFalse(TEXT("An empty slot is learned into, never replaced"),
        LDOpponentRequests::BuildCommand(Replace, Progression, C, 10, Command, Error));
    Replace.Slot = 3;
    bGood &= Test.TestFalse(TEXT("A replacement beyond E is refused"), LDOpponentRequests::BuildCommand(Replace, Progression, C, 10, Command, Error));
    Replace.Slot = 1;
    Replace.Blueprint = TEXT("active_elbow");
    bGood &= Test.TestFalse(TEXT("A blueprint no longer pending replaces nothing"),
        LDOpponentRequests::BuildCommand(Replace, Progression, C, 10, Command, Error));
    FLDOpponentBuildIntent Sell;
    Sell.Kind = ELDOpponentBuildKind::SellBlueprint;
    Sell.Blueprint = TEXT("active_seethe");
    bGood &= Test.TestTrue(TEXT("A sale names the pending blueprint and no slot: ") + Error,
        LDOpponentRequests::BuildCommand(Sell, Progression, C, 11, Command, Error) && Command.Kind == ELDBuildCommandKind::SellBlueprint
        && Command.Slot == FLDBuildCommand::AnySlot && Command.Blueprint.Decode(Decoded) && Decoded == FName(TEXT("active_seethe")));
    Sell.Blueprint = TEXT("active_elbow");
    bGood &= Test.TestFalse(TEXT("A blueprint no longer pending is not sold"), LDOpponentRequests::BuildCommand(Sell, Progression, C, 11, Command, Error));

    const auto OrderAt = [](ELDOrderStatus Status, ELDOrderFailure Failure)
    {
        FLDOrderReceipt Out;
        Out.Status = Status;
        Out.Failure = Failure;
        return LDOpponentRequests::SettleOrder(Out);
    };
    bGood &= Test.TestTrue(TEXT("Order receipts settle by the recovery table"),
        OrderAt(ELDOrderStatus::Queued, ELDOrderFailure::None) == ESettle::InFlight
        && OrderAt(ELDOrderStatus::Progress, ELDOrderFailure::None) == ESettle::InFlight
        && OrderAt(ELDOrderStatus::Completed, ELDOrderFailure::None) == ESettle::Succeeded
        && OrderAt(ELDOrderStatus::Completed, ELDOrderFailure::TargetDied) == ESettle::TargetLost
        && OrderAt(ELDOrderStatus::Cancelled, ELDOrderFailure::TargetUnavailable) == ESettle::TargetLost
        && OrderAt(ELDOrderStatus::Cancelled, ELDOrderFailure::TargetDied) == ESettle::TargetLost
        && OrderAt(ELDOrderStatus::Rejected, ELDOrderFailure::NoCompletePath) == ESettle::Failed
        && OrderAt(ELDOrderStatus::Cancelled, ELDOrderFailure::PathBlocked) == ESettle::Failed
        && OrderAt(ELDOrderStatus::Rejected, ELDOrderFailure::StaleOrder) == ESettle::Failed
        && OrderAt(ELDOrderStatus::Cancelled, ELDOrderFailure::Superseded) == ESettle::Dropped
        && OrderAt(ELDOrderStatus::Cancelled, ELDOrderFailure::Stopped) == ESettle::Dropped
        && OrderAt(ELDOrderStatus::Rejected, ELDOrderFailure::Dead) == ESettle::Dropped
        && OrderAt(ELDOrderStatus::Rejected, ELDOrderFailure::MatchEnded) == ESettle::Dropped);
    const auto ActionAt = [](ELDCombatPhase Phase, ELDCombatReject Reject)
    {
        FLDCombatActionReceipt Out;
        Out.Phase = Phase;
        Out.Reject = Reject;
        return LDOpponentRequests::SettleAction(Out);
    };
    bGood &= Test.TestTrue(TEXT("Action receipts settle by the recovery table"),
        ActionAt(ELDCombatPhase::Queued, ELDCombatReject::None) == ESettle::InFlight
        && ActionAt(ELDCombatPhase::Accepted, ELDCombatReject::None) == ESettle::InFlight
        && ActionAt(ELDCombatPhase::Finished, ELDCombatReject::None) == ESettle::Succeeded
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::TargetUnavailable) == ESettle::TargetLost
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::Cooldown) == ESettle::Failed
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::MomentumShort) == ESettle::Failed
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::StaleSource) == ESettle::Failed
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::Cancelled) == ESettle::Dropped
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::Dead) == ESettle::Dropped
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::MatchClosed) == ESettle::Dropped);

    FLDSubmitResult Submit;
    Submit.Family = ELDGrowthFamily::Build;
    Submit.Status = ELDAdmissionStatus::AcceptedPending;
    bGood &= Test.TestTrue(TEXT("An accepted pending submit stays in flight"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::InFlight);
    Submit.Status = ELDAdmissionStatus::AdmissionRejected;
    Submit.Reason = LDGrowthWire::Raw(ELDGrowthReason::OutOfOrder);
    bGood &= Test.TestTrue(TEXT("An admission refusal is a bounded failure"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Failed);
    Submit.Reason = LDGrowthWire::Raw(ELDGrowthReason::OldLife);
    bGood &= Test.TestTrue(TEXT("A request of an older life is dropped"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Dropped);
    Submit.Reason = LDGrowthWire::Raw(ELDGrowthReason::PhaseClosed);
    bGood &= Test.TestTrue(TEXT("A closed build phase is re-read, not retried"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Dropped);
    Submit.Status = ELDAdmissionStatus::Final;
    bGood &= Test.TestTrue(TEXT("A final answer without its receipt is a failure"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Failed);
    Submit.bHasBuildReceipt = true;
    Submit.BuildReceipt.Header.Outcome = ELDReceiptOutcome::Applied;
    bGood &= Test.TestTrue(TEXT("A replayed applied build command succeeded"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Succeeded);
    Submit.BuildReceipt.Header.Outcome = ELDReceiptOutcome::Rejected;
    Submit.BuildReceipt.Header.Reason = LDGrowthWire::Raw(ELDGrowthReason::BuildStale);
    bGood &= Test.TestTrue(TEXT("A stale guard is a bounded failure"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Failed);
    Submit.BuildReceipt.Header.Reason = LDGrowthWire::Raw(ELDGrowthReason::OfferAlreadyCommitted);
    bGood &= Test.TestTrue(TEXT("An already consumed offer is re-read, not retried"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Dropped);
    FLDBuildReceiptQueryResult BuildQuery;
    BuildQuery.Lookup = ELDReceiptLookup::Pending;
    bGood &= Test.TestTrue(TEXT("A pending lookup stays in flight"), LDOpponentRequests::SettleBuildQuery(BuildQuery) == ESettle::InFlight);
    BuildQuery.Lookup = ELDReceiptLookup::Final;
    BuildQuery.bHasReceipt = true;
    BuildQuery.Receipt.Header.Outcome = ELDReceiptOutcome::Applied;
    bGood &= Test.TestTrue(TEXT("A final applied lookup succeeded"), LDOpponentRequests::SettleBuildQuery(BuildQuery) == ESettle::Succeeded);
    BuildQuery.Lookup = ELDReceiptLookup::ReceiptExpired;
    bGood &= Test.TestTrue(TEXT("An expired record is never read as success"), LDOpponentRequests::SettleBuildQuery(BuildQuery) == ESettle::Dropped);
    ELDOpponentOutcome Outcome = ELDOpponentOutcome::Failed;
    bGood &= Test.TestTrue(TEXT("Final settlements teach the failure memory; in-flight and dropped ones do not"),
        LDOpponentRequests::ToOutcome(ESettle::Succeeded, Outcome) && Outcome == ELDOpponentOutcome::Succeeded
        && LDOpponentRequests::ToOutcome(ESettle::TargetLost, Outcome) && Outcome == ELDOpponentOutcome::TargetLost
        && LDOpponentRequests::ToOutcome(ESettle::Failed, Outcome) && Outcome == ELDOpponentOutcome::Failed
        && !LDOpponentRequests::ToOutcome(ESettle::InFlight, Outcome) && !LDOpponentRequests::ToOutcome(ESettle::Dropped, Outcome));
    return bGood;
}

// D19: the AI uses the innate D dash to close on a fleeing rival, to escape and to reach an urgent capture defence; never
// on a camp member, while it cools, or when walking suffices. Reach comes from the authority's read of the D entry.
bool RunInnateDash(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    const auto& DashValues = C.Get().Character.Dash.Values;
    if (!Test.TestTrue(TEXT("The approved character has one dash effect"), DashValues.Effects.Num() == 1)) { return false; }
    const auto& Distance = DashValues.Effects[0].DistanceCm;
    const double Reach = double(Distance.Numerator) / double(Distance.Denominator);
    const double Attack = double(Base.Self.Attributes.AttackRangeCm.Numerator) / double(Base.Self.Attributes.AttackRangeCm.Denominator);
    FLDOpponentSource Dash;
    Dash.Slot = ELDOpponentSourceSlot::Dash;
    Dash.DefinitionId = TEXT("innate_dash");
    Dash.bReady = true;
    Dash.RangeCm = FMath::RoundToInt32(Reach);
    Base.Self.Sources = {Dash};
    const auto IsDash = [](const FLDOpponentDecision& Decision)
    { return Decision.Body.Kind == ELDOpponentBodyKind::Activate && Decision.Body.Source == ELDOpponentSourceSlot::Dash
        && Decision.Body.TargetMode == ELDDemoTargetMode::DirectionDash; };

    // Chase: the engaged rival first stands within reach, then keeps beyond half a dash past attack range.
    FLDOpponentPolicyState Chase;
    auto Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Attack + 10, 0)};
    const auto Near = LDOpponentPolicy::Decide(Frame, C, Chase);
    bool bGood = Expect(Test, TEXT("A rival within half a dash of attack range is attacked, not dashed at"), Near, EMode::Engage,
        EBody::AttackUnit);
    Frame.Units[0].FootCm = FVector(Attack + .75 * Reach, 0, 0);
    const auto Fleeing = LDOpponentPolicy::Decide(Frame, C, Chase);
    bGood &= Test.TestTrue(TEXT("A fleeing engaged rival one dash away is closed with the dash toward it"),
        Fleeing.Mode == EMode::Engage && IsDash(Fleeing) && Fleeing.Body.Direction.Equals(FVector(1, 0, 0), 1.e-4));
    auto Cooling = Frame;
    Cooling.Self.Sources[0].bReady = false;
    FLDOpponentPolicyState CoolingState = Chase;
    bGood &= Test.TestFalse(TEXT("A cooling dash is never proposed"), IsDash(LDOpponentPolicy::Decide(Cooling, C, CoolingState)));
    auto Far = Frame;
    Far.Units[0].FootCm = FVector(Attack + Reach + 50, 0, 0);
    FLDOpponentPolicyState FarState = Chase;
    bGood &= Test.TestFalse(TEXT("A rival beyond one dash past attack range is walked after"),
        IsDash(LDOpponentPolicy::Decide(Far, C, FarState)));

    // Camp members are farmed on foot even when the dash is ready and would reach.
    Frame = Base;
    Frame.Self.FootCm = FVector(2000 - Attack - .75 * Reach, 100, 0);
    Frame.Units = {Unit(1, ELDOpponentUnitKind::CampMember, 2000, 100, TEXT("monster_scavenger"))};
    FLDOpponentPolicyState Farm;
    const auto Farming = LDOpponentPolicy::Decide(Frame, C, Farm);
    bGood &= Test.TestFalse(TEXT("A camp member is never chased with the dash"), IsDash(Farming));

    // Retreat: a low body seen by a threat dashes toward its escape place, away from the threat.
    Frame = Base;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    FLDOpponentPolicyState Escape;
    const auto Escaping = LDOpponentPolicy::Decide(Frame, C, Escape);
    bGood &= Test.TestTrue(TEXT("A low body escaping a visible threat dashes away from it"),
        Escaping.Mode == EMode::Disengage && IsDash(Escaping) && Escaping.Body.Direction.X < 0);

    // Capture: an urgent public deadline spends the dash toward the circle.
    Frame = Base;
    Frame.Public.Phase = ELDMatchPhase::CaptureOpen;
    Frame.Public.Circle = ELDOpponentCircle::Solo;
    Frame.Public.Occupier = FGuid(0xE0, 0, 0, 5);
    Frame.Public.DueAtMs = Frame.Public.NowMs + 5000;
    Frame.CapturePathCm = 3000.;
    FLDOpponentPolicyState Defence;
    const auto Urgent = LDOpponentPolicy::Decide(Frame, C, Defence);
    bGood &= Test.TestTrue(TEXT("An urgent capture defence dashes toward the circle"),
        IsDash(Urgent) && Urgent.Body.Direction.Equals(FVector(0, 1, 0), 1.e-4));
    Frame.Public.DueAtMs = Frame.Public.NowMs + 60000;
    FLDOpponentPolicyState Calm;
    bGood &= Test.TestFalse(TEXT("A capture trip that walking still makes keeps the dash"),
        IsDash(LDOpponentPolicy::Decide(Frame, C, Calm)));
    return bGood;
}

// #147: the v7 actives the cast order did not cover yet. A self area (active_seethe) is cast with the target inside its
// radius, a ground zone (active_quick_meeting) on the target's foot within range, an empowered basic without movement
// (active_triple_combo) with the target inside attack range, and a learned dash (active_bail_out) chases with its own
// reach. A source reads only its learned rank: active_not_mad cleanses a root only at its advanced rank.
bool RunV7Activations(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    const double Attack = double(Base.Self.Attributes.AttackRangeCm.Numerator) / double(Base.Self.Attributes.AttackRangeCm.Denominator);
    const auto Read = [&C](const TCHAR* Id, ELDDemoEffectOp Op, double& Out)
    {
        const FLDDemoAbilityDefinition* Ability = nullptr;
        FString Error;
        if (!C.FindAbility(Id, Ability, Error) || !Ability) { return false; }
        if (Op == ELDDemoEffectOp(0))
        {
            Out = double(Ability->Target.RangeCm.Numerator) / double(Ability->Target.RangeCm.Denominator);
            return Out > 0;
        }
        const auto* Effect = Ability->Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& E) { return E.GetOp() == Op; });
        if (!Effect) { return false; }
        const FLDDemoRational& Value = Op == ELDDemoEffectOp::Dash ? Effect->DistanceCm : Effect->RadiusCm;
        Out = double(Value.Numerator) / double(Value.Denominator);
        return Out > 0;
    };
    double Area = 0, ZoneRange = 0, BailReach = 0;
    if (!Test.TestTrue(TEXT("The v7 actives are approved"), Read(TEXT("active_seethe"), ELDDemoEffectOp::SelfArea, Area)
        && Read(TEXT("active_quick_meeting"), ELDDemoEffectOp(0), ZoneRange) && Read(TEXT("active_bail_out"), ELDDemoEffectOp::Dash, BailReach)))
    { return false; }
    const auto With = [&Base](const TCHAR* Id)
    {
        auto Frame = Base;
        Frame.Self.Actives = {Active(Id, 0)};
        FLDOpponentSource Source;
        Source.Slot = ELDOpponentSourceSlot::Q;
        Source.DefinitionId = Id;
        Source.bReady = true;
        Frame.Self.Sources = {Source};
        return Frame;
    };
    const auto IsCast = [](const FLDOpponentDecision& Decision, ELDDemoTargetMode Mode)
    { return Decision.Body.Kind == ELDOpponentBodyKind::Activate && Decision.Body.Source == ELDOpponentSourceSlot::Q
        && Decision.Body.TargetMode == Mode; };
    bool bGood = true;

    auto Frame = With(TEXT("active_seethe"));
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, FMath::Min(Area, Attack) - 10, 0)};
    FLDOpponentPolicyState Seethe;
    bGood &= Test.TestTrue(TEXT("A rival inside the self area is burned with a self cast"),
        IsCast(LDOpponentPolicy::Decide(Frame, C, Seethe), ELDDemoTargetMode::Self));
    Frame.Units[0].FootCm = FVector(Area + 50, 0, 0);
    bGood &= Test.TestFalse(TEXT("The engaged rival outside the self area is not"),
        IsCast(LDOpponentPolicy::Decide(Frame, C, Seethe), ELDDemoTargetMode::Self));

    Frame = With(TEXT("active_quick_meeting"));
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Attack - 10, 120)};
    FLDOpponentPolicyState Meeting;
    const auto Zone = LDOpponentPolicy::Decide(Frame, C, Meeting);
    bGood &= Test.TestTrue(TEXT("An engaged rival within range gets the zone on its foot"), IsCast(Zone, ELDDemoTargetMode::GroundPoint)
        && Zone.Body.Point.Equals(Frame.Units[0].FootCm, 1.e-3));
    Frame.Units[0].FootCm = FVector(ZoneRange + 50, 0, 0);
    bGood &= Test.TestFalse(TEXT("and beyond the cast range it does not"),
        IsCast(LDOpponentPolicy::Decide(Frame, C, Meeting), ELDDemoTargetMode::GroundPoint));

    Frame = With(TEXT("active_triple_combo"));
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Attack - 10, 0)};
    FLDOpponentPolicyState Combo;
    bGood &= Test.TestTrue(TEXT("A rival inside attack range triggers the empowered basics"),
        IsCast(LDOpponentPolicy::Decide(Frame, C, Combo), ELDDemoTargetMode::Self));
    Frame.Units[0].FootCm = FVector(Attack + 60, 0, 0);
    bGood &= Test.TestFalse(TEXT("Out of attack range the empowerment waits"),
        IsCast(LDOpponentPolicy::Decide(Frame, C, Combo), ELDDemoTargetMode::Self));

    Frame = With(TEXT("active_bail_out"));
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Attack + 10, 0)};
    FLDOpponentPolicyState Bail;
    bGood &= Expect(Test, TEXT("A rival within half a dash of attack range is attacked"), LDOpponentPolicy::Decide(Frame, C, Bail),
        EMode::Engage, EBody::AttackUnit);
    Frame.Units[0].FootCm = FVector(Attack + .75 * BailReach, 0, 0);
    const auto Chase = LDOpponentPolicy::Decide(Frame, C, Bail);
    bGood &= Test.TestTrue(TEXT("A learned dash chases with its own reach"), Chase.Mode == EMode::Engage
        && IsCast(Chase, ELDDemoTargetMode::DirectionDash) && Chase.Body.Direction.Equals(FVector(1, 0, 0), 1.e-4));
    Frame.Units[0].FootCm = FVector(Attack + BailReach + 50, 0, 0);
    FLDOpponentPolicyState BailFar = Bail;
    bGood &= Test.TestFalse(TEXT("but not beyond it"), IsCast(LDOpponentPolicy::Decide(Frame, C, BailFar), ELDDemoTargetMode::DirectionDash));

    for (const auto& Case : {
        TPair<const TCHAR*,ELDDemoTargetMode>(TEXT("active_cola_shake"),ELDDemoTargetMode::DirectionCone),
        TPair<const TCHAR*,ELDDemoTargetMode>(TEXT("active_snark_bolt"),ELDDemoTargetMode::DirectionProjectile),
        TPair<const TCHAR*,ELDDemoTargetMode>(TEXT("active_stale_takeout"),ELDDemoTargetMode::DirectionProjectile),
        TPair<const TCHAR*,ELDDemoTargetMode>(TEXT("active_hose_down"),ELDDemoTargetMode::DirectionLine),
        TPair<const TCHAR*,ELDDemoTargetMode>(TEXT("active_calculus_drop"),ELDDemoTargetMode::GroundPoint),
        TPair<const TCHAR*,ELDDemoTargetMode>(TEXT("active_flyer_trap"),ELDDemoTargetMode::GroundPoint),
        TPair<const TCHAR*,ELDDemoTargetMode>(TEXT("active_cordon_tape"),ELDDemoTargetMode::GroundPoint)})
    {
        Frame=With(Case.Key);
        Frame.Units={Unit(2,ELDOpponentUnitKind::Contender,Attack-10,80)};
        FLDOpponentPolicyState Expanded;
        const auto Cast=LDOpponentPolicy::Decide(Frame,C,Expanded);
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s uses its approved target form"),Case.Key),
            IsCast(Cast,Case.Value)
            && (Case.Value!=ELDDemoTargetMode::DirectionCone && Case.Value!=ELDDemoTargetMode::DirectionProjectile
                && Case.Value!=ELDDemoTargetMode::DirectionLine
                || Cast.Body.Direction.Equals(Frame.Units[0].FootCm.GetSafeNormal2D(),1.e-4))
            && (Case.Value!=ELDDemoTargetMode::GroundPoint || Cast.Body.Point.Equals(Frame.Units[0].FootCm,1.e-3)));
    }

    Frame=With(TEXT("active_charged_ram"));
    Frame.Units={Unit(2,ELDOpponentUnitKind::Contender,Attack+20,0)};
    FLDOpponentPolicyState Slide;
    const auto Sliding=LDOpponentPolicy::Decide(Frame,C,Slide);
    bGood &= Test.TestTrue(TEXT("The mixed dash hits a rival just beyond basic range through its contact path"),
        IsCast(Sliding,ELDDemoTargetMode::DirectionDash) && Sliding.Body.Direction.Equals(FVector(1,0,0),1.e-4));

    // Rooted on an urgent capture defence at full health: the single-level not_mad's root cleanse is worth casting.
    Frame = With(TEXT("active_not_mad"));
    Frame.Public.Phase = ELDMatchPhase::CaptureOpen;
    Frame.Public.Circle = ELDOpponentCircle::Solo;
    Frame.Public.Occupier = FGuid(0xE0, 0, 0, 5);
    Frame.Public.DueAtMs = Frame.Public.NowMs + 5000;
    Frame.CapturePathCm = 3000.;
    Frame.Self.MoveBlockedUntilMs = Frame.Public.NowMs + 1000;
    FLDOpponentPolicyState Rooted;
    bGood &= Test.TestTrue(TEXT("not_mad cleanses the root of an urgent defender"),
        IsCast(LDOpponentPolicy::Decide(Frame, C, Rooted), ELDDemoTargetMode::Self));

    // B01 T04-01: a learned branch is read as its own variant. S11 3B1 (2B/3B1) adds contact damage to bail_out's dash,
    // so a rival already in reach is dashed through; the level-1 bail_out has no damage of its own and only chases.
    Frame = With(TEXT("active_bail_out"));
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Attack - 10, 0)};
    FLDOpponentPolicyState Plain;
    bGood &= Test.TestFalse(TEXT("The level-1 bail_out does not dash at a rival already in reach"),
        IsCast(LDOpponentPolicy::Decide(Frame, C, Plain), ELDDemoTargetMode::DirectionDash));
    Frame.Self.Actives[0].Branch = ELDSkillBranch::B1;
    FLDOpponentPolicyState Ghost;
    const auto Through = LDOpponentPolicy::Decide(Frame, C, Ghost);
    bGood &= Test.TestTrue(TEXT("bail_out 3B1 dashes through a rival in reach with its contact damage"),
        IsCast(Through, ELDDemoTargetMode::DirectionDash) && Through.Body.Direction.Equals(FVector(1, 0, 0), 1.e-4));

    // B01 T04-01: a self taunt is cast in an ordinary fight with a rival inside its radius, not only to interrupt a spray.
    double TauntRadius = 0;
    {
        const FLDDemoAbilityDefinition* Ability = nullptr;
        FString Error;
        const FLDDemoEffectDefinition* Taunt = C.FindAbility(TEXT("active_stare_down"), Ability, Error) && Ability
            ? Ability->Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& E) { return E.GetOp() == ELDDemoEffectOp::Taunt; })
            : nullptr;
        if (!Test.TestNotNull(TEXT("stare_down taunts"), Taunt)) { return false; }
        TauntRadius = double(Taunt->RadiusCm.Numerator) / double(Taunt->RadiusCm.Denominator);
    }
    Frame = With(TEXT("active_stare_down"));
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, FMath::Min(TauntRadius, Attack) - 10, 0)};
    FLDOpponentPolicyState Stare;
    bGood &= Test.TestTrue(TEXT("A rival inside the taunt radius is taunted"),
        IsCast(LDOpponentPolicy::Decide(Frame, C, Stare), ELDDemoTargetMode::Self));
    Frame.Units[0].FootCm = FVector(TauntRadius + 50, 0, 0);
    FLDOpponentPolicyState StareFar;
    bGood &= Test.TestFalse(TEXT("A rival outside it is not"), IsCast(LDOpponentPolicy::Decide(Frame, C, StareFar), ELDDemoTargetMode::Self));

    // B01 T04-01: a healthy body puts its brace up when a rival trades with it inside attack range.
    Frame = With(TEXT("active_brace"));
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Attack - 10, 0)};
    FLDOpponentPolicyState Brace;
    bGood &= Test.TestTrue(TEXT("A healthy body braces against a rival in attack range"),
        IsCast(LDOpponentPolicy::Decide(Frame, C, Brace), ELDDemoTargetMode::Self));
    Frame.Units[0].FootCm = FVector(Attack + 200, 0, 0);
    FLDOpponentPolicyState BraceFar;
    bGood &= Test.TestFalse(TEXT("and keeps it while the rival is beyond attack range"),
        IsCast(LDOpponentPolicy::Decide(Frame, C, BraceFar), ELDDemoTargetMode::Self));
    return bGood;
}

// #79: §6.1 P2. A recovering body finishes its escape however often the pursuer slips in and out of sight, then waits
// on regeneration; a threat seen again starts a new escape.
bool RunRecoveryEscapeKept(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(Test, C, Frame)) { return false; }
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    const FLDOpponentUnit Pursuer = Unit(2, ELDOpponentUnitKind::Contender, 300, 0);
    FLDOpponentPolicyState State;
    Frame.Units = {Pursuer};
    const auto Fled = LDOpponentPolicy::Decide(Frame, C, State);
    bool bGood = Expect(Test, TEXT("Below the retreat line a visible threat comes first"),
        Fled, EMode::Disengage, EBody::MoveGround, TEXT("l3"));
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = Fled.Body.POI;
    bool bKept = true;
    for (int32 Glimpse = 0; Glimpse < 6; ++Glimpse)
    {
        Frame.Units.Reset();
        if (Glimpse % 2) { Frame.Units.Add(Pursuer); }
        const auto Step = LDOpponentPolicy::Decide(Frame, C, State);
        bKept &= Expect(Test, FString::Printf(TEXT("Glimpse %d: the escape under way keeps walking instead of re-ranking or turning to an errand"),
            Glimpse), Step, EMode::Disengage, EBody::Keep, TEXT("l3"));
    }
    bGood &= bKept;
    Frame.Units.Reset();
    Frame.Order.Status = ELDOpponentOrderStatus::Completed;
    const auto Arrived = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Expect(Test, TEXT("Arrived and unseen, the recovering body waits on regeneration"), Arrived, EMode::Disengage,
        EBody::None) && Test.TestTrue(TEXT("Waiting is a recovery decision"), Arrived.Reason == ELDOpponentReason::Recover);
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = TEXT("l1");
    Frame.Units = {Pursuer};
    bGood &= Expect(Test, TEXT("A threat seen on a later walk starts a new escape"),
        LDOpponentPolicy::Decide(Frame, C, State), EMode::Disengage, EBody::MoveGround);
    return bGood;
}

// D21 (#79): a recovering body uses the public dorms. Outside one it walks to the nearest; inside it waits for the fast
// recovery and stays until full; the dorm is not a safe zone, so a threat still sends it off.
bool RunDormRecovery(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.POIs.Add(POI(TEXT("dorm_nw"), ELDOpponentPOIKind::Dorm, -4000, 4000));
    Base.POIs.Add(POI(TEXT("dorm_se"), ELDOpponentPOIKind::Dorm, 4000, -4000));
    Base.Self.FootCm = FVector(500, -500, 0);
    Base.Self.HpP2 = Base.Self.MaxHpP2 / 5;
    const FVector InDorm(4100, -4000, 0);

    auto Frame = Base;
    FLDOpponentPolicyState Walk;
    bool bGood = Expect(Test, TEXT("Recovering, the body walks to the nearest dorm"),
        LDOpponentPolicy::Decide(Frame, C, Walk), EMode::Disengage, EBody::MoveGround, TEXT("dorm_se"));
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = TEXT("dorm_se");
    bGood &= Expect(Test, TEXT("The walk to the dorm keeps its order"), LDOpponentPolicy::Decide(Frame, C, Walk),
        EMode::Disengage, EBody::Keep, TEXT("dorm_se"));

    Frame = Base;
    Frame.Self.FootCm = InDorm;
    FLDOpponentPolicyState Rester;
    const auto Resting = LDOpponentPolicy::Decide(Frame, C, Rester);
    bGood &= Expect(Test, TEXT("Inside a dorm the recovering body rests for the fast recovery"), Resting, EMode::Disengage, EBody::None)
        && Test.TestTrue(TEXT("Resting is a recovery decision"), Resting.Reason == ELDOpponentReason::Recover);

    // Past the resume line a body in a dorm stays until full; elsewhere it resumes at once.
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 * 7 / 10;
    bGood &= Expect(Test, TEXT("Above the resume line a recovering body in a dorm stays"),
        LDOpponentPolicy::Decide(Frame, C, Rester), EMode::Disengage, EBody::None);
    auto Away = Frame;
    Away.Self.FootCm = Base.Self.FootCm;
    FLDOpponentPolicyState Resumed = Rester;
    bGood &= Expect(Test, TEXT("Above the resume line outside a dorm the body farms again"),
        LDOpponentPolicy::Decide(Away, C, Resumed), EMode::Farm, EBody::MoveGround);
    Frame.Self.HpP2 = Frame.Self.MaxHpP2;
    bGood &= Test.TestTrue(TEXT("Full in a dorm, recovery ends and the body moves on"),
        LDOpponentPolicy::Decide(Frame, C, Rester).Mode != EMode::Disengage && !Rester.bRecovering);

    // While a rival holds the circle alone, a recovering body does not walk off to a corner dorm.
    Frame = Base;
    Frame.Public.Phase = ELDMatchPhase::CaptureOpen;
    Frame.Public.Circle = ELDOpponentCircle::Solo;
    Frame.Public.Occupier = FGuid(0xE0, 0, 0, 5);
    Frame.Public.DueAtMs = Frame.Public.NowMs + 60000;
    Frame.CapturePathCm = 600.;
    FLDOpponentPolicyState Held;
    const auto Waiting = LDOpponentPolicy::Decide(Frame, C, Held);
    bGood &= Test.TestTrue(FString::Printf(TEXT("A rival's solo hold keeps the recovering body from a corner dorm (mode %u body %u poi %s)"),
        uint8(Waiting.Mode), uint8(Waiting.Body.Kind), *Waiting.Body.POI.ToString()),
        Waiting.Body.POI != TEXT("dorm_se") && Waiting.Body.POI != TEXT("dorm_nw"));
    // The same holds while a rival guards its graffiti: its public guard is just as urgent to answer.
    Frame.Public.Circle = ELDOpponentCircle::Guarded;
    Frame.Public.Occupier = FGuid();
    Frame.Public.DueAtMs = 0;
    Frame.Public.Owner = FGuid(0xE0, 0, 0, 5);
    Frame.Public.GuardDueAtMs = Frame.Public.NowMs + 60000;
    FLDOpponentPolicyState Guarded;
    const auto Guarding = LDOpponentPolicy::Decide(Frame, C, Guarded);
    bGood &= Test.TestTrue(FString::Printf(TEXT("A rival's guard keeps the recovering body from a corner dorm (mode %u body %u poi %s)"),
        uint8(Guarding.Mode), uint8(Guarding.Body.Kind), *Guarding.Body.POI.ToString()),
        Guarding.Body.POI != TEXT("dorm_se") && Guarding.Body.POI != TEXT("dorm_nw"));

    Frame = Base;
    Frame.Self.FootCm = InDorm;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 4400, -4000)};
    FLDOpponentPolicyState Threatened;
    bGood &= Expect(Test, TEXT("A visible threat in the dorm sends the body away: it is not a safe zone"),
        LDOpponentPolicy::Decide(Frame, C, Threatened), EMode::Disengage, EBody::MoveGround);
    return bGood;
}

bool RunAirdrop(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.POIs.Add(POI(TEXT("airdrop_s"), ELDOpponentPOIKind::Airdrop, 0, -3300));
    Base.Self.FootCm = FVector(500, -500, 0);

    auto Frame = Base;
    FLDOpponentPolicyState Farmer;
    bool bGood = Expect(Test, TEXT("Without a public drop the healthy body farms"),
        LDOpponentPolicy::Decide(Frame, C, Farmer), EMode::Farm, EBody::MoveGround);
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    FLDOpponentPolicyState Runner;
    const auto Run = LDOpponentPolicy::Decide(Frame, C, Runner);
    bGood &= Expect(Test, TEXT("D26: an announced drop draws a healthy body to its public point"), Run, EMode::Airdrop,
        EBody::MoveGround, TEXT("airdrop_s"))
        && Test.TestTrue(TEXT("Going for the drop is its own reason"), Run.Reason == ELDOpponentReason::ContestAirdrop);
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = TEXT("airdrop_s");
    bGood &= Expect(Test, TEXT("The walk to the drop keeps its order"), LDOpponentPolicy::Decide(Frame, C, Runner),
        EMode::Airdrop, EBody::Keep, TEXT("airdrop_s"));
    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    Frame.Self.FootCm = FVector(20, -3300, 0);
    FLDOpponentPolicyState Waiter;
    bGood &= Expect(Test, TEXT("On the point the body waits for the landing instead of re-ordering the walk"),
        LDOpponentPolicy::Decide(Frame, C, Waiter), EMode::Airdrop, EBody::None);
    Frame.Public.bAirdropLanded = true;
    bGood &= Expect(Test, TEXT("A landed drop under the body is held the same way until the authority grants it"),
        LDOpponentPolicy::Decide(Frame, C, Waiter), EMode::Airdrop, EBody::None);
    {
        // A crowded or kept-clear point ends the walk short of the middle: inside the pickup radius the body never
        // re-orders it, while a live walk there still finishes and a body outside the radius still walks in.
        const double Radius = C.Get().Parameters.AirdropPickupRadiusCm.Numerator / double(C.Get().Parameters.AirdropPickupRadiusCm.Denominator);
        auto Short = Base;
        Short.Public.AirdropPOI = TEXT("airdrop_s");
        Short.Self.FootCm = FVector(Radius * .7, -3300, 0);
        FLDOpponentPolicyState Stopped;
        bGood &= Expect(Test, TEXT("A walk that ended inside the pickup radius is not ordered again"),
            LDOpponentPolicy::Decide(Short, C, Stopped), EMode::Airdrop, EBody::None);
        Short.Order.Kind = ELDOpponentOrderKind::MoveGround;
        Short.Order.Status = ELDOpponentOrderStatus::Active;
        Short.Order.POI = TEXT("airdrop_s");
        bGood &= Expect(Test, TEXT("A live walk inside the pickup radius keeps going to the middle"),
            LDOpponentPolicy::Decide(Short, C, Stopped), EMode::Airdrop, EBody::Keep, TEXT("airdrop_s"));
        Short.Order.POI = TEXT("elsewhere");
        bGood &= Expect(Test, TEXT("A live walk elsewhere stops inside the pickup radius"),
            LDOpponentPolicy::Decide(Short, C, Stopped), EMode::Airdrop, EBody::Stop);
        FLDOpponentPolicyState Held;
        LDOpponentPolicy::RecordWalkAdmission(Held, FLDOpponentRetryKey(), true, Short.Self, Short.Public.NowMs, C.Get().Parameters.AI);
        bGood &= Expect(Test, TEXT("Held walking does not keep a walk elsewhere inside the pickup radius"),
            LDOpponentPolicy::Decide(Short, C, Held), EMode::Airdrop, EBody::Stop);
        Short = Base;
        Short.Public.AirdropPOI = TEXT("airdrop_s");
        Short.Self.FootCm = FVector(Radius * 1.3, -3300, 0);
        FLDOpponentPolicyState Outside;
        bGood &= Expect(Test, TEXT("Outside the pickup radius the body walks in"),
            LDOpponentPolicy::Decide(Short, C, Outside), EMode::Airdrop, EBody::MoveGround, TEXT("airdrop_s"));
    }

    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    FLDOpponentPolicyState Hurt;
    bGood &= Test.TestTrue(TEXT("An injured body uses the airdrop as a recovery opportunity"),
        LDOpponentPolicy::Decide(Frame, C, Hurt).Reason == ELDOpponentReason::ContestAirdrop);
    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    Frame.Public.Phase = ELDMatchPhase::CaptureOpen;
    Frame.Public.Circle = ELDOpponentCircle::Solo;
    Frame.Public.Occupier = Frame.Self.ContenderId;
    Frame.Public.DueAtMs = Frame.Public.NowMs + 60000;
    Frame.Self.FootCm = FVector(0, 3000, 0);
    FLDOpponentPolicyState Holder;
    bGood &= Expect(Test, TEXT("Holding the circle alone outranks the drop"),
        LDOpponentPolicy::Decide(Frame, C, Holder), EMode::DefendOrHold, EBody::None);
    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("unknown_point");
    FLDOpponentPolicyState Stray;
    bGood &= Test.TestTrue(TEXT("A drop that names no public airdrop point is ignored"),
        LDOpponentPolicy::Decide(Frame, C, Stray).Reason != ELDOpponentReason::ContestAirdrop);

    // #198 outer §5: an open camp marker makes its camp the first farm choice, under the ordinary camp entry rules.
    Frame = Base;
    FLDOpponentPolicyState Plain;
    bGood &= Expect(Test, TEXT("Without a marker the nearest camp is farmed"), LDOpponentPolicy::Decide(Frame, C, Plain),
        EMode::Farm, EBody::MoveGround, TEXT("l1"));
    Frame.Public.MarkedCamps = {TEXT("l3")};
    FLDOpponentPolicyState Marked;
    bGood &= Expect(Test, TEXT("An open camp marker draws the farm to its camp"), LDOpponentPolicy::Decide(Frame, C, Marked),
        EMode::Farm, EBody::MoveGround, TEXT("l3"));
    Frame.Public.MarkedCamps = {TEXT("h2")};
    FLDOpponentPolicyState Weak;
    bGood &= Expect(Test, TEXT("A body below the high-camp entry does not enter a marked High camp"),
        LDOpponentPolicy::Decide(Frame, C, Weak), EMode::Farm, EBody::MoveGround, TEXT("l1"));
    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    Frame.Public.MarkedCamps = {TEXT("l3")};
    FLDOpponentPolicyState Both;
    bGood &= Test.TestTrue(TEXT("A live airdrop outranks a camp marker"),
        LDOpponentPolicy::Decide(Frame, C, Both).Reason == ELDOpponentReason::ContestAirdrop);

    // A stop-loss exit from the drop is not a failed contest of the circle: after more such exits than the retry policy
    // allows, an urgent public defence is still answered. The same exits from a contest of the circle do suppress it.
    const auto ExitsThenDefends = [&](EMode Prior)
    {
        FLDOpponentPolicyState S;
        auto Hurt = Base;
        Hurt.Self.HpP2 = 1;
        for (int32 Exit = 0; Exit < 5; ++Exit)
        {
            S.Mode = Prior;
            LDOpponentPolicy::Decide(Hurt, C, S);
        }
        auto Urgent = Base;
        Urgent.Public.Phase = ELDMatchPhase::CaptureOpen;
        Urgent.Public.Circle = ELDOpponentCircle::Solo;
        Urgent.Public.Occupier = FGuid(0xE0, 0, 0, 5);
        Urgent.Public.DueAtMs = Urgent.Public.NowMs + 5000;
        Urgent.CapturePathCm = 3000.;
        return LDOpponentPolicy::Decide(Urgent, C, S).Reason == ELDOpponentReason::PublicCaptureUrgent;
    };
    bGood &= Test.TestTrue(TEXT("Stop-loss exits from a drop never cost the circle: an urgent defence is still answered"),
        ExitsThenDefends(EMode::Airdrop));
    bGood &= Test.TestFalse(TEXT("Control: the same exits from a contest of the circle do stop urgent defences"),
        ExitsThenDefends(EMode::Contest));
    return bGood;
}

bool RunHuntLeader(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.POIs.Add(POI(TEXT("airdrop_s"), ELDOpponentPOIKind::Airdrop, 0, -3300));
    Base.Self.FootCm = FVector(500, -500, 0);
    Base.Self.Level = uint8(C.Get().Parameters.LeaderMinLevel);
    Base.Public.Leader = FGuid(0xE0, 0, 0, 7);
    Base.Public.LeaderCircleCentreCm = FVector(1400, 1400, 0);
    auto IsHunt = [](const FLDOpponentDecision& D) { return D.Reason == ELDOpponentReason::HuntLeader; };

    auto Frame = Base;
    FLDOpponentPolicyState Hunter;
    const auto Hunt = LDOpponentPolicy::Decide(Frame, C, Hunter);
    bool bGood = Expect(Test, TEXT("D27: a strong healthy body walks to the public place nearest the leader's circle"), Hunt,
        EMode::Explore, EBody::MoveGround, TEXT("h1"))
        && Test.TestTrue(TEXT("Hunting the leader is its own reason"), IsHunt(Hunt));
    Frame = Base;
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Completed;
    Frame.Order.POI = TEXT("h1");
    FLDOpponentPolicyState Arrived;
    const auto Again = LDOpponentPolicy::Decide(Frame, C, Arrived);
    bGood &= Test.TestFalse(TEXT("D27: a hunt place just reached is not ordered again at every decision"),
        Again.Body.Kind == EBody::MoveGround && Again.Body.POI == FName(TEXT("h1")));
    // A second public place inside the circle: after h1 the hunt walks on to it, and while that walk is pending or under
    // way the place just reached is not ordered again (no turnback).
    auto Wider = Base;
    Wider.POIs.Add(POI(TEXT("s01"), ELDOpponentPOIKind::Spawn, 1400, 600));
    Frame = Wider;
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Completed;
    Frame.Order.POI = TEXT("h1");
    FLDOpponentPolicyState Onward;
    const auto Next = LDOpponentPolicy::Decide(Frame, C, Onward);
    bGood &= Expect(Test, TEXT("D27: after the nearest place the hunt walks on to the next one in the circle"), Next,
        EMode::Explore, EBody::MoveGround, TEXT("s01"));
    for (const ELDOpponentOrderStatus Walking : {ELDOpponentOrderStatus::Pending, ELDOpponentOrderStatus::Active})
    {
        Frame = Wider;
        Frame.Public.NowMs += 250;
        Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
        Frame.Order.Status = Walking;
        Frame.Order.POI = TEXT("s01");
        const auto During = LDOpponentPolicy::Decide(Frame, C, Onward);
        bGood &= Test.TestFalse(FString::Printf(TEXT("D27: the walk to the next place (status %u) is not turned back to the place just reached"),
            uint8(Walking)), During.Body.Kind == EBody::MoveGround && During.Body.POI == FName(TEXT("h1")));
    }
    Frame = Base;
    Frame.Self.Level = uint8(C.Get().Parameters.LeaderMinLevel - 1);
    FLDOpponentPolicyState Weak;
    bGood &= Test.TestFalse(TEXT("A body below the notice's minimum level does not hunt"), IsHunt(LDOpponentPolicy::Decide(Frame, C, Weak)));
    Frame = Base;
    Frame.Public.Leader = Frame.Self.ContenderId;
    FLDOpponentPolicyState Named;
    bGood &= Test.TestFalse(TEXT("The named leader does not hunt itself"), IsHunt(LDOpponentPolicy::Decide(Frame, C, Named)));
    Frame = Base;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    FLDOpponentPolicyState Hurt;
    bGood &= Test.TestFalse(TEXT("A hurt body does not hunt"), IsHunt(LDOpponentPolicy::Decide(Frame, C, Hurt)));
    Frame = Base;
    Frame.Public.LeaderCircleCentreCm = FVector(-3000, 0, 0);
    FLDOpponentPolicyState Empty;
    bGood &= Test.TestFalse(TEXT("A circle with no public place inside gives no place to hunt"),
        IsHunt(LDOpponentPolicy::Decide(Frame, C, Empty)));
    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    FLDOpponentPolicyState Both;
    bGood &= Test.TestTrue(TEXT("A public airdrop outranks the hunt"),
        LDOpponentPolicy::Decide(Frame, C, Both).Reason == ELDOpponentReason::ContestAirdrop);
    Frame = Base;
    Frame.Public.Leader.Invalidate();
    FLDOpponentPolicyState Nobody;
    bGood &= Expect(Test, TEXT("Without a named leader the body farms"), LDOpponentPolicy::Decide(Frame, C, Nobody),
        EMode::Farm, EBody::MoveGround);
    return bGood;
}

bool RunAvoidBoss(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.Self.FootCm = FVector(500, -500, 0);
    // Below AI.HighCampEntryHPRatio (a healthy body contests the Boss instead) but above the recovery threshold.
    Base.Self.HpP2 = Base.Self.MaxHpP2 * 6 / 10;
    const TCHAR* Dean = *C.Get().Boss.Id;
    auto IsAvoid = [](const FLDOpponentDecision& D) { return D.Reason == ELDOpponentReason::AvoidBoss; };

    auto Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, Dean)};
    FLDOpponentPolicyState Near;
    const auto Step = LDOpponentPolicy::Decide(Frame, C, Near);
    bool bGood = Expect(Test, TEXT("D26: a worn body inside the Boss's acquire band steps away from it"), Step,
        EMode::Disengage, EBody::MoveGround)
        && Test.TestTrue(TEXT("Stepping away from the Boss is its own reason"), IsAvoid(Step))
        && Test.TestTrue(TEXT("It walks away from the Boss, not past it"),
            FVector::DotProduct((Frame.POIs.FindByPredicate([&Step](const FLDOpponentPOI& P) { return P.Id == Step.Body.POI; })->FootCm
                - Frame.Self.FootCm).GetSafeNormal2D(), (Frame.Self.FootCm - FVector(700, -400, 0)).GetSafeNormal2D()) >= 0);
    Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 2500, -500, Dean)};
    FLDOpponentPolicyState Far;
    bGood &= Test.TestFalse(TEXT("Out of the band a worn body carries on"), IsAvoid(LDOpponentPolicy::Decide(Frame, C, Far)));
    Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, Dean)};
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    FLDOpponentPolicyState Hurt;
    bGood &= Expect(Test, TEXT("A hurt body near the Boss escapes as recovery"), LDOpponentPolicy::Decide(Frame, C, Hurt),
        EMode::Disengage, EBody::MoveGround);
    Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 200, 3100, Dean)};
    Frame.Public.Phase = ELDMatchPhase::CaptureOpen;
    Frame.Public.Circle = ELDOpponentCircle::Solo;
    Frame.Public.Occupier = Frame.Self.ContenderId;
    Frame.Public.DueAtMs = Frame.Public.NowMs + 60000;
    Frame.Self.FootCm = FVector(0, 3000, 0);
    FLDOpponentPolicyState Holder;
    bGood &= Expect(Test, TEXT("Holding the circle alone outranks stepping away"), LDOpponentPolicy::Decide(Frame, C, Holder),
        EMode::DefendOrHold, EBody::None);
    Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, TEXT("monster_scavenger"))};
    FLDOpponentPolicyState Camp;
    bGood &= Test.TestFalse(TEXT("A camp member is not the Boss"), IsAvoid(LDOpponentPolicy::Decide(Frame, C, Camp)));
    // A healthy body (at least AI.HighCampEntryHPRatio) contests a seen Boss.
    Frame = Base;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, Dean)};
    FLDOpponentPolicyState Healthy;
    const auto Fight = LDOpponentPolicy::Decide(Frame, C, Healthy);
    bGood &= Test.TestTrue(TEXT("A healthy body fights the Boss instead of stepping away"),
        Fight.Mode == EMode::Engage && Fight.Reason == ELDOpponentReason::EngageTarget && !IsAvoid(Fight));
    return bGood;
}

// #160: the Opponent scenario saw a body flip every decision between stepping away from the Boss and the errand that led
// back to it (Farm against AvoidBoss), a new order each time.
bool RunBossEscapeKept(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.Self.FootCm = FVector(500, -500, 0);
    // Below AI.HighCampEntryHPRatio (a healthy body contests the Boss instead) but above the recovery threshold.
    Base.Self.HpP2 = Base.Self.MaxHpP2 * 6 / 10;
    const TCHAR* Dean = *C.Get().Boss.Id;
    auto IsAvoid = [](const FLDOpponentDecision& D) { return D.Reason == ELDOpponentReason::AvoidBoss; };

    auto Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, Dean)};
    FLDOpponentPolicyState State;
    const auto Step = LDOpponentPolicy::Decide(Frame, C, State);
    bool bGood = Expect(Test, TEXT("Inside the band the body walks away from the Boss"), Step, EMode::Disengage, EBody::MoveGround)
        && Test.TestTrue(TEXT("The walk away is an escape from the Boss"), State.bEscapingBoss);
    const FName Retreat = Step.Body.POI;
    // The walk is under way, the body has left the band and the Boss is still in sight: without the escape this frame
    // turns back to farming (the Far case of AvoidBoss).
    auto Away = Base;
    Away.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 2500, -500, Dean)};
    Away.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Away.Order.POI = Retreat;
    for (const ELDOpponentOrderStatus Walking : {ELDOpponentOrderStatus::Pending, ELDOpponentOrderStatus::Active})
    {
        Frame = Away;
        Frame.Public.NowMs += 250;
        Frame.Order.Status = Walking;
        const auto During = LDOpponentPolicy::Decide(Frame, C, State);
        bGood &= Expect(Test, FString::Printf(TEXT("Out of the band the escape (status %u) walks on to its place"), uint8(Walking)),
            During, EMode::Disengage, EBody::Keep, Retreat) && Test.TestTrue(TEXT("Still an escape from the Boss"), IsAvoid(During));
    }
    FLDOpponentPolicyState Fresh;
    Frame = Away;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    bGood &= Test.TestFalse(TEXT("A body that was not escaping carries on out of the band"), IsAvoid(LDOpponentPolicy::Decide(Frame, C, Fresh)));
    // The walk arrived: the escape is over even with the Boss in sight.
    FLDOpponentPolicyState Arrived = State;
    Frame = Away;
    Frame.Order.Status = ELDOpponentOrderStatus::Completed;
    bGood &= Test.TestFalse(TEXT("An escape ends when its walk has arrived"), IsAvoid(LDOpponentPolicy::Decide(Frame, C, Arrived)))
        && Test.TestFalse(TEXT("The arrived escape is forgotten"), Arrived.bEscapingBoss);
    // The Boss went out of sight: the errand resumes.
    FLDOpponentPolicyState Unseen = State;
    Frame = Away;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Units.Reset();
    bGood &= Test.TestFalse(TEXT("An escape ends once the Boss is out of sight"), IsAvoid(LDOpponentPolicy::Decide(Frame, C, Unseen)))
        && Test.TestFalse(TEXT("The unseen Boss's escape is forgotten"), Unseen.bEscapingBoss);
    // Back inside the band the body steps away again and keeps its place while that still leads away.
    FLDOpponentPolicyState Again = State;
    Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, Dean)};
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = Retreat;
    bGood &= Expect(Test, TEXT("Inside the band a live escape is kept, not re-ordered"), LDOpponentPolicy::Decide(Frame, C, Again),
        EMode::Disengage, EBody::Keep, Retreat);
    return bGood;
}

// #160: a body standing where navigation refuses every walk (NotGrounded) sent a new walk to another place on every
// decision, 80 body requests in 30 s, and spent every place's retry budget.
bool RunWalkRefusals(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    const auto& AI = C.Get().Parameters.AI;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    auto Goal = [](const TCHAR* POI)
    {
        FLDOpponentRetryKey Key;
        Key.Category = ELDOpponentFailure::Path;
        Key.POI = POI;
        return Key;
    };
    auto Walks = [](const FLDOpponentDecision& D)
    {
        return D.Body.Kind == EBody::MoveGround || D.Body.Kind == EBody::AttackUnit;
    };
    auto Frame = Base;
    FLDOpponentPolicyState State;
    const auto First = LDOpponentPolicy::Decide(Frame, C, State);
    bool bGood = Expect(Test, TEXT("The healthy body walks to farm"), First, EMode::Farm, EBody::MoveGround);
    LDOpponentPolicy::RecordWalkAdmission(State, First.Body.Key, true, Frame.Self, Frame.Public.NowMs, AI);
    Frame.Public.NowMs += 1;
    bGood &= Test.TestFalse(TEXT("Right after a refused walk no other walk is sent"), Walks(LDOpponentPolicy::Decide(Frame, C, State)));
    // Refusals of different places from the same standing point spend the body's walking budget.
    int64 Now = Frame.Public.NowMs;
    for (const TCHAR* Place : {TEXT("l2"), TEXT("l3"), TEXT("h1"), TEXT("s00")})
    {
        Now += AI.RetryMaxBackoffMs + 1;
        LDOpponentPolicy::RecordWalkAdmission(State, Goal(Place), true, Frame.Self, Now, AI);
    }
    Frame.Public.NowMs = Now + 60000;
    bGood &= Test.TestFalse(TEXT("After the retry budget no walk is sent from where the body stands"), Walks(LDOpponentPolicy::Decide(Frame, C, State)));
    const double Reach = double(Frame.Self.Attributes.AttackRangeCm.Numerator) / double(Frame.Self.Attributes.AttackRangeCm.Denominator);
    bGood &= Test.TestFalse(TEXT("No attack chase either"), [&]
    {
        auto Fight = Frame;
        Fight.Units = {Unit(4, ELDOpponentUnitKind::Contender, Reach * 1.5, 0)};
        FLDOpponentPolicyState Copy = State;
        return Walks(LDOpponentPolicy::Decide(Fight, C, Copy));
    }());
    bGood &= Test.TestTrue(TEXT("A target already in reach is still attacked where the body stands"), [&]
    {
        auto Fight = Frame;
        Fight.Units = {Unit(4, ELDOpponentUnitKind::Contender, Reach * .5, 0)};
        FLDOpponentPolicyState Copy = State;
        const auto Decision = LDOpponentPolicy::Decide(Fight, C, Copy);
        return Decision.Body.Kind == EBody::AttackUnit || Decision.Body.Kind == EBody::Activate;
    }());
    FLDOpponentPolicyState Moved = State;
    auto Elsewhere = Frame;
    Elsewhere.Self.FootCm += FVector(40, 0, 0);
    bGood &= Test.TestTrue(TEXT("Once the body has moved it walks again"), Walks(LDOpponentPolicy::Decide(Elsewhere, C, Moved)));
    FLDOpponentPolicyState Respawned = State;
    auto NextLife = Frame;
    NextLife.Self.Life += 1;
    bGood &= Test.TestTrue(TEXT("A new life walks again"), Walks(LDOpponentPolicy::Decide(NextLife, C, Respawned)));
    // The same place refused again is that place's own failure, not the body's.
    FLDOpponentPolicyState Same;
    Frame = Base;
    for (int32 Attempt = 0; Attempt < 4; ++Attempt)
    {
        LDOpponentPolicy::RecordWalkAdmission(Same, Goal(TEXT("l2")), true, Frame.Self, Frame.Public.NowMs, AI);
        Frame.Public.NowMs += AI.RetryMaxBackoffMs + 1;
    }
    bGood &= Test.TestTrue(TEXT("One place refused repeatedly does not stop the body walking elsewhere"), Walks(LDOpponentPolicy::Decide(Frame, C, Same)));
    // An admitted walk clears the count at once.
    FLDOpponentPolicyState Cleared;
    Frame = Base;
    LDOpponentPolicy::RecordWalkAdmission(Cleared, Goal(TEXT("l2")), true, Frame.Self, Frame.Public.NowMs, AI);
    LDOpponentPolicy::RecordWalkAdmission(Cleared, Goal(TEXT("l3")), true, Frame.Self, Frame.Public.NowMs, AI);
    LDOpponentPolicy::RecordWalkAdmission(Cleared, Goal(TEXT("l1")), false, Frame.Self, Frame.Public.NowMs, AI);
    bGood &= Test.TestTrue(TEXT("An admitted walk lets the next walk go at once"), Walks(LDOpponentPolicy::Decide(Frame, C, Cleared)));
    return bGood;
}

// P6 spec §10.3: a healthy body within the approved reach goes for a live mini flag or the arena (the flagpole), from the
// public objective only; announced counts as live, a won or expired objective draws nobody.
bool RunObjective(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.POIs.Add(POI(TEXT("mini_flag_0"), ELDOpponentPOIKind::MiniFlag, 1000, -1500));
    Base.Self.FootCm = FVector(500, -500, 0);
    bool bGood = Test.TestEqual(TEXT("The approved reach is 2500 cm"), double(C.Get().Parameters.AI.ObjectiveReachCm.Numerator)
        / double(FMath::Max<int64>(1, C.Get().Parameters.AI.ObjectiveReachCm.Denominator)), 2500.)
        && Test.TestEqual(TEXT("The approved entry health is 60 %"), C.Get().Parameters.AI.ObjectiveEntryHPBp, int64(6000));

    auto Frame = Base;
    Frame.Public.Objective.Serial = 1;
    Frame.Public.Objective.Kind = ELDObjectiveKind::MiniFlag;
    Frame.Public.Objective.Phase = ELDObjectivePhase::Open;
    Frame.Public.Objective.AnchorId = TEXT("mini_flag_0");
    Frame.Public.Objective.CentreCm = FVector(1000, -1500, 0);
    Frame.Public.Objective.RadiusCm = 200.f;
    FLDOpponentPolicyState Runner;
    const auto Run = LDOpponentPolicy::Decide(Frame, C, Runner);
    bGood &= Expect(Test, TEXT("An open mini flag in reach draws a healthy body to its point"), Run, EMode::Objective,
        EBody::MoveGround, TEXT("mini_flag_0"))
        && Test.TestTrue(TEXT("Going for the objective is its own reason"), Run.Reason == ELDOpponentReason::ContestObjective);
    Frame.Public.Objective.Phase = ELDObjectivePhase::Announced;
    FLDOpponentPolicyState Early;
    bGood &= Test.TestTrue(TEXT("An announced objective draws the body ahead of its opening"),
        LDOpponentPolicy::Decide(Frame, C, Early).Reason == ELDOpponentReason::ContestObjective);
    Frame.Public.Objective.Phase = ELDObjectivePhase::Open;
    Frame.Self.FootCm = FVector(1020, -1490, 0);
    FLDOpponentPolicyState Holder;
    bGood &= Expect(Test, TEXT("On the point the body holds inside the circle instead of re-ordering the walk"),
        LDOpponentPolicy::Decide(Frame, C, Holder), EMode::Objective, EBody::None);

    Frame.Self.FootCm = FVector(-2500, 2500, 0);
    FLDOpponentPolicyState Far;
    bGood &= Test.TestTrue(TEXT("Beyond the reach the objective is ignored"),
        LDOpponentPolicy::Decide(Frame, C, Far).Reason != ELDOpponentReason::ContestObjective);
    Frame.Self.FootCm = Base.Self.FootCm;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 2;
    FLDOpponentPolicyState Hurt;
    bGood &= Test.TestTrue(TEXT("Below the entry health the objective is ignored"),
        LDOpponentPolicy::Decide(Frame, C, Hurt).Reason != ELDOpponentReason::ContestObjective);
    Frame.Self.HpP2 = Frame.Self.MaxHpP2;
    for (const ELDObjectivePhase Over : {ELDObjectivePhase::Won, ELDObjectivePhase::Expired})
    {
        Frame.Public.Objective.Phase = Over;
        FLDOpponentPolicyState Done;
        bGood &= Test.TestTrue(TEXT("A won or expired objective draws nobody"),
            LDOpponentPolicy::Decide(Frame, C, Done).Reason != ELDOpponentReason::ContestObjective);
    }
    Frame.Public.Objective.Phase = ELDObjectivePhase::Open;
    Frame.Public.Objective.AnchorId = TEXT("l1");
    FLDOpponentPolicyState Stray;
    bGood &= Test.TestTrue(TEXT("A mini flag that names no public mini flag point is ignored"),
        LDOpponentPolicy::Decide(Frame, C, Stray).Reason != ELDOpponentReason::ContestObjective);

    // The arena surrounds the flagpole: its place is the capture point.
    Frame = Base;
    Frame.Self.FootCm = FVector(0, 1500, 0);
    Frame.Public.Objective.Serial = 2;
    Frame.Public.Objective.Kind = ELDObjectiveKind::Arena;
    Frame.Public.Objective.Phase = ELDObjectivePhase::Open;
    Frame.Public.Objective.CentreCm = FVector(0, 3000, 0);
    Frame.Public.Objective.RadiusCm = 900.f;
    FLDOpponentPolicyState Arena;
    bGood &= Expect(Test, TEXT("An open arena in reach draws the body to the flagpole"), LDOpponentPolicy::Decide(Frame, C, Arena),
        EMode::Objective, EBody::MoveGround, TEXT("capture"));
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    Frame.POIs.Add(POI(TEXT("airdrop_s"), ELDOpponentPOIKind::Airdrop, 0, 1000));
    FLDOpponentPolicyState Drop;
    bGood &= Test.TestTrue(TEXT("A public airdrop outranks the objective"),
        LDOpponentPolicy::Decide(Frame, C, Drop).Reason == ELDOpponentReason::ContestAirdrop);
    return bGood;
}

// #305 spec §11.3: a healthy body chases a visible second-hand dealer and opens a public locker (holding on it to channel).
bool RunExplore(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.Self.FootCm = FVector(500, -500, 0);
    bool bGood = true;

    auto Frame = Base;
    Frame.POIs.Add(POI(TEXT("locker_3"), ELDOpponentPOIKind::Locker, 1500, -500));
    FLDOpponentPolicyState Walker;
    const auto Walk = LDOpponentPolicy::Decide(Frame, C, Walker);
    bGood &= Expect(Test, TEXT("A public locker in reach draws a healthy body"), Walk, EMode::Objective, EBody::MoveGround, TEXT("locker_3"))
        && Test.TestTrue(TEXT("Opening a locker is its own reason"), Walk.Reason == ELDOpponentReason::OpenLocker);
    Frame.Self.FootCm = FVector(1510, -500, 0);
    FLDOpponentPolicyState Stander;
    bGood &= Expect(Test, TEXT("On the locker the body holds still to channel the pickup"), LDOpponentPolicy::Decide(Frame, C, Stander),
        EMode::Objective, EBody::None);
    {
        // A walk that ended short of the middle, still inside the locker's radius, is not ordered again.
        const auto& Radius = C.Get().Parameters.Explore.LockerRadiusCm;
        Frame.Self.FootCm = FVector(1500 + Radius.Numerator / double(Radius.Denominator) * .7, -500, 0);
        FLDOpponentPolicyState Short;
        bGood &= Expect(Test, TEXT("Inside the locker radius a walk that ended short is not ordered again"),
            LDOpponentPolicy::Decide(Frame, C, Short), EMode::Objective, EBody::None);
        // A live walk to the locker that leads out of the straight-line reach (round a ramp) keeps the locker.
        auto Round = Base;
        Round.POIs.Add(POI(TEXT("locker_3"), ELDOpponentPOIKind::Locker, 1500, -500));
        const auto& Reach = C.Get().Parameters.AI.ObjectiveReachCm;
        Round.Self.FootCm = FVector(1500 - Reach.Numerator / double(Reach.Denominator) - 200, -500, 0);
        Round.Order.Kind = ELDOpponentOrderKind::MoveGround;
        Round.Order.Status = ELDOpponentOrderStatus::Active;
        Round.Order.POI = TEXT("locker_3");
        FLDOpponentPolicyState Rounding;
        bGood &= Expect(Test, TEXT("A live walk to the locker beyond the straight-line reach keeps going"),
            LDOpponentPolicy::Decide(Round, C, Rounding), EMode::Objective, EBody::Keep, TEXT("locker_3"));
    }
    Frame.Self.FootCm = Base.Self.FootCm;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 2;
    FLDOpponentPolicyState Hurt;
    bGood &= Test.TestTrue(TEXT("Below the entry health a locker waits"),
        LDOpponentPolicy::Decide(Frame, C, Hurt).Reason != ELDOpponentReason::OpenLocker);

    Frame = Base;
    FLDOpponentUnit Dealer = Unit(77, ELDOpponentUnitKind::CampMember, 1200, -300);
    Dealer.bPeddler = true;
    Frame.Units.Add(Dealer);
    Frame.POIs.Add(POI(TEXT("locker_3"), ELDOpponentPOIKind::Locker, 1500, -500));
    FLDOpponentPolicyState Hunter;
    const auto Chase = LDOpponentPolicy::Decide(Frame, C, Hunter);
    bGood &= Test.TestTrue(TEXT("The visible dealer is chased ahead of a locker"), Chase.Reason == ELDOpponentReason::ChaseDealer
        && Chase.Body.Handle == Dealer.Handle);
    return bGood;
}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentExploreTest, "Lockdown.Rules.DemoOpponentPolicy.Explore",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentExploreTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunExplore(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentObjectiveTest, "Lockdown.Rules.DemoOpponentPolicy.Objective",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentObjectiveTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunObjective(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentAirdropTest, "Lockdown.Rules.DemoOpponentPolicy.Airdrop",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentAirdropTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunAirdrop(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentHuntLeaderTest, "Lockdown.Rules.DemoOpponentPolicy.HuntLeader",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentHuntLeaderTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunHuntLeader(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentAvoidBossTest, "Lockdown.Rules.DemoOpponentPolicy.AvoidBoss",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentAvoidBossTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunAvoidBoss(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentBossEscapeKeptTest, "Lockdown.Rules.DemoOpponentPolicy.BossEscapeKept",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentBossEscapeKeptTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunBossEscapeKept(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentWalkRefusalsTest, "Lockdown.Rules.DemoOpponentPolicy.WalkRefusals",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentWalkRefusalsTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunWalkRefusals(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentDormRecoveryTest, "Lockdown.Rules.DemoOpponentPolicy.DormRecovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentDormRecoveryTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunDormRecovery(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRecoveryEscapeKeptTest, "Lockdown.Rules.DemoOpponentPolicy.RecoveryEscapeKept",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRecoveryEscapeKeptTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunRecoveryEscapeKept(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentInnateDashTest, "Lockdown.Rules.DemoOpponentPolicy.InnateDash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentInnateDashTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunInnateDash(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentV7ActivationsTest, "Lockdown.Rules.DemoOpponentPolicy.V7Activations",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoOpponentV7ActivationsTest::RunTest(const FString& Parameters) { return LDOpponentPolicyTests::RunV7Activations(*this); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCampCostTest, "Lockdown.Rules.DemoOpponentPolicy.CampCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCampCostTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunCampCost(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentChoiceOrderTest, "Lockdown.Rules.DemoOpponentPolicy.ChoiceOrder",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentChoiceOrderTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunChoiceOrder(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCaptureUrgencyTest, "Lockdown.Rules.DemoOpponentPolicy.CaptureUrgency",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCaptureUrgencyTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunCaptureUrgency(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRetryBoundsTest, "Lockdown.Rules.DemoOpponentPolicy.RetryBounds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRetryBoundsTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunRetryBounds(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentPrioritiesTest, "Lockdown.Rules.DemoOpponentPolicy.Priorities",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentPrioritiesTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunPriorities(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentProjectionsTest, "Lockdown.Rules.DemoOpponentPolicy.Projections",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentProjectionsTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunProjections(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentOutcomesTest, "Lockdown.Rules.DemoOpponentPolicy.Outcomes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentOutcomesTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunOutcomes(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRequestsTest, "Lockdown.Rules.DemoOpponentPolicy.Requests",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRequestsTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunRequests(*this);
}

namespace LDOpponentComponentTests
{
namespace
{
// A rest build window frame of the shared base frame, with one zero stat row per stat.
bool RestFrame(FAutomationTestBase& Test, const FLDDemoContentSnapshot& C, FLDOpponentDecisionFrame& Out)
{
    if (!LDOpponentPolicyTests::BaseFrame(Test, C, Out)) { return false; }
    Out.Public.Phase = ELDMatchPhase::Rest;
    Out.Public.Timeline.Stage = ELDMatchStage::Rest;
    Out.Public.Timeline.Step = ELDRestStep::Build;
    // A mid rest (R1).
    Out.Public.Timeline.RestIndex = 1;
    Out.Self.StatPoints = LDOpponentPolicyTests::StatRows(C, {});
    return true;
}
// Spec §13 rest shop: the skill point first (while affordable and not bought out; the AI saves for it), then the
// best-scoring affordable card; never a skill, never a sale.
bool RunShopBuy(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoShopParameters& Terms = C.Get().Parameters.Shop;
    FLDOpponentDecisionFrame Mid;
    if (!RestFrame(Test, C, Mid)) { return false; }
    Mid.Self.Actives = {{TEXT("active_elbow"), 0}};
    FLDShopView& Shop = Mid.Self.Shop;
    Shop.bStocked = true;
    Shop.Revision = 3;
    Shop.SkillPointPrice = Terms.SkillPointPrice;
    Shop.SkillPointsMax = Terms.SkillPointMaxPerMatch;
    Shop.Slots = {{ELDShopItemKind::Skill, TEXT("active_not_mad"), Terms.SkillPrice, false},
        {ELDShopItemKind::Card, TEXT("card_spiky_hide"), Terms.CardPrice, false},
        {ELDShopItemKind::Card, TEXT("card_third_breath"), Terms.CardPrice, false}};
    Mid.Self.UnspentPoints = Terms.SkillPointPrice;
    uint8 Slot = 0;
    bool bGood = Test.TestTrue(TEXT("With the skill point's price the AI buys the skill point"),
        LDOpponentPolicy::SelectShopBuy(Mid.Self, C, NAME_None, Slot) && Slot == FLDBuildCommand::ShopSkillPointSlot);
    FLDOpponentPolicyState Fresh;
    const FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Mid, C, Fresh);
    bGood &= Test.TestTrue(TEXT("The rest decision sends that purchase with the shelf revision"),
        Decision.Build.Kind == ELDOpponentBuildKind::ShopBuy && Decision.Build.Slot == FLDBuildCommand::ShopSkillPointSlot
        && Decision.Build.OfferRevision == 3);
    auto Saving = Mid;
    Saving.Self.UnspentPoints = Terms.SkillPointPrice - 1;
    bGood &= Test.TestTrue(TEXT("Short of the skill point the AI buys an affordable card instead"),
        LDOpponentPolicy::SelectShopBuy(Saving.Self, C, NAME_None, Slot) && Slot >= 1 && Slot <= 2);
    Saving.Self.UnspentPoints = Terms.CardPrice - 1;
    bGood &= Test.TestFalse(TEXT("Short of every price the AI buys nothing"), LDOpponentPolicy::SelectShopBuy(Saving.Self, C, NAME_None, Slot));
    auto Cards = Mid;
    Cards.Self.Shop.SkillPointsBought = Terms.SkillPointMaxPerMatch;
    Cards.Self.UnspentPoints = Terms.CardPrice;
    bGood &= Test.TestTrue(TEXT("Once the skill points are bought out the AI buys a card, never the skill"),
        LDOpponentPolicy::SelectShopBuy(Cards.Self, C, NAME_None, Slot) && Slot >= 1 && Slot <= 2);
    // card_third_breath shares combo3/momentum with nothing here; card_spiky_hide shares nothing either: the jitter decides,
    // but a sold slot is never chosen.
    Cards.Self.Shop.Slots[1].bSold = true;
    bGood &= Test.TestTrue(TEXT("A sold slot is skipped"), LDOpponentPolicy::SelectShopBuy(Cards.Self, C, NAME_None, Slot) && Slot == 2);
    Cards.Self.Shop.Slots[2].bSold = true;
    bGood &= Test.TestFalse(TEXT("Nothing affordable left: no purchase"), LDOpponentPolicy::SelectShopBuy(Cards.Self, C, NAME_None, Slot));
    // The random medal after the skill point, while affordable and not bought.
    auto Medal = Cards;
    Medal.Self.Shop.MedalPrice = Terms.MedalPrice;
    Medal.Self.Shop.MedalsMax = Terms.MedalMaxPerMatch;
    Medal.Self.UnspentPoints = Terms.MedalPrice;
    bGood &= Test.TestTrue(TEXT("With the medal's price the AI buys the random medal"),
        LDOpponentPolicy::SelectShopBuy(Medal.Self, C, NAME_None, Slot) && Slot == FLDBuildCommand::ShopMedalSlot);
    Medal.Self.Shop.MedalsBought = Terms.MedalMaxPerMatch;
    bGood &= Test.TestFalse(TEXT("A bought medal is not bought again"), LDOpponentPolicy::SelectShopBuy(Medal.Self, C, NAME_None, Slot));
    // B02 A13: short of the skill point with nothing else affordable, the AI takes spare points back to buy it (the shop
    // step then buys), never a keystone's points.
    const FString Strength(TEXT("stat_strength"));
    auto Funded = Mid;
    Funded.Self.UnspentPoints = Terms.SkillPointPrice - 2;
    Funded.Self.StatPoints = LDOpponentPolicyTests::StatRows(C, {{Strength, int32(C.Get().Parameters.KeystoneThresholdPoints) + 3}});
    TArray<uint8> Counts;
    FString Why;
    const int32 StrengthIndex = C.Get().StatsInDesignOrder().IndexOfByPredicate(
        [&Strength](const FLDDemoStatDefinition* Stat) { return Stat->Id == Strength; });
    bGood &= Test.TestTrue(TEXT("Spare points past the strength keystone fund the skill point: ") + Why,
        LDOpponentPolicy::ShopRespecPoints(Funded.Self, C, NAME_None, Counts, Why) && Counts.IsValidIndex(StrengthIndex)
        && Counts[StrengthIndex] == 2 && Algo::Accumulate(Counts, 0) == 2);
    FLDOpponentPolicyState FundedState;
    const FLDOpponentDecision Funding = LDOpponentPolicy::Decide(Funded, C, FundedState);
    bGood &= Test.TestTrue(TEXT("The rest decision sends those single points back"),
        Funding.Build.Kind == ELDOpponentBuildKind::Respec && Funding.Build.PointCounts == Counts);
    auto Keystone = Funded;
    Keystone.Self.StatPoints = LDOpponentPolicyTests::StatRows(C, {{Strength, int32(C.Get().Parameters.KeystoneThresholdPoints)}});
    bGood &= Test.TestFalse(TEXT("A keystone's points never fund a purchase"),
        LDOpponentPolicy::ShopRespecPoints(Keystone.Self, C, NAME_None, Counts, Why));
    // Spare points short of the skill point still fund a wanted card further down the shop order.
    auto CardOnly = Mid;
    CardOnly.Self.UnspentPoints = 0;
    CardOnly.Self.StatPoints = LDOpponentPolicyTests::StatRows(C,
        {{Strength, int32(C.Get().Parameters.KeystoneThresholdPoints) + int32(Terms.CardPrice)}});
    FLDOpponentCard Breath;
    Breath.Serial = 1;
    Breath.DefinitionId = TEXT("card_third_breath");
    Breath.TargetKind = ELDCardTargetKind::Body;
    CardOnly.Self.Cards = {Breath};
    bGood &= Test.TestTrue(TEXT("Spare points short of the skill point fund a wanted card: ") + Why,
        Terms.CardPrice < Terms.SkillPointPrice
        && LDOpponentPolicy::ShopRespecPoints(CardOnly.Self, C, NAME_None, Counts, Why) && Counts.IsValidIndex(StrengthIndex)
        && Counts[StrengthIndex] == Terms.CardPrice && Algo::Accumulate(Counts, 0) == int32(Terms.CardPrice));
    auto Affordable = Funded;
    Affordable.Self.UnspentPoints = Terms.CardPrice;
    bGood &= Test.TestFalse(TEXT("With an affordable purchase there is no respec"),
        LDOpponentPolicy::ShopRespecPoints(Affordable.Self, C, NAME_None, Counts, Why));
    auto Field = Mid;
    Field.Public.Phase = ELDMatchPhase::Development;
    Field.Public.Timeline.Stage = ELDMatchStage::Field;
    FLDOpponentPolicyState FieldState;
    bGood &= Test.TestTrue(TEXT("The field never shops"),
        LDOpponentPolicy::Decide(Field, C, FieldState).Build.Kind != ELDOpponentBuildKind::ShopBuy);
    return bGood;
}

bool RunRestRebuilds(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    using EBuild = ELDOpponentBuildKind;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Frame;
    if (!RestFrame(Test, C, Frame)) { return false; }
    // An elbow (AD) build with points in brains wants a respec; the workshop sends it wherever the body stands.
    Frame.Self.Actives = {{TEXT("active_elbow"), 0}};
    Frame.Self.StatPoints = LDOpponentPolicyTests::StatRows(C, {{TEXT("stat_brains"), 2}});
    const auto Decide = [&C](const FLDOpponentDecisionFrame& Input)
    {
        FLDOpponentPolicyState State;
        return LDOpponentPolicy::Decide(Input, C, State);
    };
    FLDOpponentDecision Decision = Decide(Frame);
    bool bGood = Test.TestTrue(TEXT("In the rest build window the respec is sent at once, without a walk"),
        Decision.Build.Kind == EBuild::Respec && Decision.Body.Kind != EBody::MoveGround);
    // R3 may close as soon as the humans ready up: the one-time final rule goes before any other rebuild.
    auto Final = Frame;
    Final.Public.Timeline.RestIndex = 3;
    Final.Self.FinalModOfferId = FGuid(0xF1, 0, 0, 1);
    Final.Self.FinalModOptions = {TEXT("final_cage"), TEXT("final_usurp"), TEXT("final_clear_out")};
    Decision = Decide(Final);
    bGood &= Test.TestTrue(TEXT("The pending final choice precedes a respec and takes one of its options"),
        Decision.Build.Kind == EBuild::FinalMod && Decision.Body.Kind == EBody::None
        && Decision.Build.OfferId == Final.Self.FinalModOfferId && Final.Self.FinalModOptions.Contains(Decision.Build.Option)
        && Decision.Build.TargetId.IsEmpty());
    // The pick is uniform over the offer: different server-random offers land on every option.
    TSet<FString> Picked;
    for (uint32 Offer = 1; Offer <= 64; ++Offer)
    {
        auto Draw = Final;
        Draw.Self.FinalModOfferId = FGuid(0xF1, Offer, 0, 1);
        Picked.Add(Decide(Draw).Build.Option);
    }
    bGood &= Test.TestEqual(TEXT("Random offers reach every final option"), Picked.Num(), Final.Self.FinalModOptions.Num());
    auto FinalInFlight = Final;
    FinalInFlight.bBuildChangeInFlight = true;
    bGood &= Test.TestTrue(TEXT("An outstanding build still prevents a duplicate final choice"),
        Decide(FinalInFlight).Build.Kind == EBuild::None);
    auto FinalLocked = Final;
    FinalLocked.Public.Timeline.Step = ELDRestStep::Return;
    bGood &= Test.TestTrue(TEXT("The final choice is never submitted after the rest build window closes"),
        Decide(FinalLocked).Build.Kind != EBuild::FinalMod);
    return bGood;
}
// In the rest build window, once nothing is left to build, the body tries its build on its private target (a
// visible contender outside the public roster) with the production engagement; never on anything else, never elsewhere.
bool RunTraining(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EReason = ELDOpponentReason;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!RestFrame(Test, C, Base)) { return false; }
    const FLDOpponentUnit Rival = LDOpponentPolicyTests::Unit(7, ELDOpponentUnitKind::Contender, 60, 0);
    const FLDOpponentUnit Dummy = LDOpponentPolicyTests::Unit(50, ELDOpponentUnitKind::Contender, 100, 0);
    Base.Public.Roster = {Base.Self.ContenderId, Rival.ContenderId};
    Base.Units = {Rival, Dummy};
    const auto Decide = [&C](const FLDOpponentDecisionFrame& Frame)
    {
        FLDOpponentPolicyState State;
        return LDOpponentPolicy::Decide(Frame, C, State);
    };
    const auto Trains = [&Dummy](const FLDOpponentDecision& Decision, EBody Kind)
    { return Decision.Body.Kind == Kind && Decision.Body.Handle == Dummy.Handle; };
    const FLDOpponentUnit* Found = LDOpponentPolicy::TrainingDummy(Base);
    bool bGood = Test.TestTrue(TEXT("The visible contender outside the public roster is its training target"), Found && Found->Handle == Dummy.Handle);
    FLDOpponentDecision Decision = Decide(Base);
    bGood &= Test.TestTrue(TEXT("Nothing to build: the body attacks its dummy, never the roster member in sight"),
        Decision.Mode == EMode::Engage && Decision.Reason == EReason::Train && Trains(Decision, EBody::AttackUnit)
        && Decision.Build.Kind == ELDOpponentBuildKind::None);
    auto Ready = Base;
    FLDOpponentSource Elbow;
    Elbow.Slot = ELDOpponentSourceSlot::Q;
    Elbow.DefinitionId = TEXT("active_elbow");
    Elbow.bReady = true;
    Ready.Self.Actives = {{TEXT("active_elbow"), 0}};
    Ready.Self.Sources = {Elbow};
    Decision = Decide(Ready);
    bGood &= Test.TestTrue(TEXT("A ready active goes first, at the dummy (§6.3 order)"), Decision.Reason == EReason::Train
        && Trains(Decision, EBody::Activate) && Decision.Body.Source == ELDOpponentSourceSlot::Q);
    auto Live = Base;
    Live.Order.Kind = ELDOpponentOrderKind::AttackUnit;
    Live.Order.Status = ELDOpponentOrderStatus::Active;
    Live.Order.Handle = Dummy.Handle;
    Live.Order.Epoch = Dummy.Epoch;
    bGood &= Test.TestTrue(TEXT("A live attack on the dummy is kept, not re-sent"), Trains(Decide(Live), EBody::Keep));
    auto Channel = Base;
    Channel.Self.bChanneling = true;
    bGood &= Test.TestTrue(TEXT("A channel is never cut"), Decide(Channel).Body.Kind == EBody::Keep);

    // Never before or while something is built, never outside the rest build window, never on anything but the dummy.
    auto Building = Base;
    Building.Self.UnspentPoints = 2;
    Decision = Decide(Building);
    bGood &= Test.TestTrue(TEXT("Something to build comes first, without a body intent"),
        Decision.Mode == EMode::Choose && Decision.Build.Kind == ELDOpponentBuildKind::AllocatePoints && Decision.Body.Kind == EBody::None);
    auto InFlight = Base;
    InFlight.bBuildChangeInFlight = true;
    auto Early = Base;
    Early.Self.OpeningPickAtMs = Early.Public.NowMs + 1;
    auto Locked = Base;
    Locked.Public.Timeline.Step = ELDRestStep::Return;
    auto RosterOnly = Base;
    RosterOnly.Units = {Rival};
    auto Unread = Base;
    Unread.Public.Roster.Reset();
    auto Protected = Base;
    Protected.Units[1].bProtected = true;
    auto DeadBody = Base;
    DeadBody.Self.Phase = ELDLifePhase::Dead;
    bGood &= Test.TestTrue(TEXT("A build in flight holds the training"), Decide(InFlight).Body.Kind == EBody::None)
        && Test.TestTrue(TEXT("Before the drawn moment nothing"), Decide(Early).Body.Kind == EBody::None)
        && Test.TestTrue(TEXT("A locked rest step never trains"), Decide(Locked).Body.Kind == EBody::None)
        && Test.TestTrue(TEXT("Only roster members in sight: nothing to train on"), Decide(RosterOnly).Body.Kind == EBody::None)
        && Test.TestNull(TEXT("An unread roster names no dummy"), LDOpponentPolicy::TrainingDummy(Unread))
        && Test.TestTrue(TEXT("Nor is anything engaged then"), Decide(Unread).Body.Kind == EBody::None)
        && Test.TestTrue(TEXT("A protected unit is not engaged"), Decide(Protected).Body.Kind == EBody::None)
        && Test.TestTrue(TEXT("A dead body never trains"), Decide(DeadBody).Body.Kind == EBody::None);
    Locked.Order = Live.Order;
    bGood &= Test.TestTrue(TEXT("A training order still running when the window closes stops"), Decide(Locked).Body.Kind == EBody::Stop);
    auto Field = Base;
    Field.Public.Phase = ELDMatchPhase::Development;
    Field.Public.Timeline = FLDTimelineView();
    bGood &= Test.TestNull(TEXT("Outside a rest no unit is a dummy"), LDOpponentPolicy::TrainingDummy(Field));
    return bGood;
}

// #198 D: a PK entrant fights only what its own orders can reach. An enemy shown through a teammate's sight or an exposure
// is walked at, never attacked into a refusal; and an enemy its orders reach again is fought even after an earlier
// unavailable answer, since in the arena its handle never renews.
bool RunPKFight(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!RestFrame(Test, C, Base)) { return false; }
    Base.Public.Timeline.Step = ELDRestStep::PK;
    Base.Self.FootCm = FVector(0, 3000, 0);
    const FLDOpponentUnit Rival = LDOpponentPolicyTests::Unit(7, ELDOpponentUnitKind::Contender, 900, 3000);
    FLDPKView& PK = Base.Public.PK;
    PK.Serial = 1;
    PK.Format = ELDPKFormat::Duel;
    PK.Outcome = ELDPKOutcome::Running;
    PK.ArenaCentreCm = FVector(0, 3000, 0);
    PK.FightStartedAtMs = Base.Public.NowMs;
    FLDPKEntrantView Me, Them;
    Me.Contender = Base.Self.ContenderId;
    Me.Side = 1;
    Me.bAlive = true;
    Them.Contender = Rival.ContenderId;
    Them.Side = 2;
    Them.bAlive = true;
    PK.Entrants = {Me, Them};
    Base.Units = {Rival};
    const auto Fights = [&Rival](const FLDOpponentDecision& Decision)
    { return Decision.Mode == ELDOpponentMode::PK && Decision.Body.Kind == EBody::AttackUnit && Decision.Body.Handle == Rival.Handle; };

    FLDOpponentPolicyState State;
    bool bGood = Test.TestTrue(TEXT("A rival in the entrant's own sight is attacked"), Fights(LDOpponentPolicy::Decide(Base, C, State)));

    auto Shown = Base;
    Shown.Units[0].bTargetable = false;
    FLDOpponentPolicyState ShownState;
    const FLDOpponentDecision Approach = LDOpponentPolicy::Decide(Shown, C, ShownState);
    bGood &= Test.TestTrue(TEXT("A rival seen only through a teammate or an exposure is walked at, not attacked"),
        Approach.Mode == ELDOpponentMode::PK && Approach.Body.Kind == EBody::MoveGround
        && Approach.Body.Point.Equals(Rival.FootCm) && !Approach.Body.Surface.IsNone());

    // The rival slipped out of the own sight between a decision and its attack: the order came back unavailable while the
    // arena kept the rival in view under the same handle.
    FLDOpponentPolicyState Lost;
    FLDOpponentRetryKey Engagement;
    Engagement.Category = ELDOpponentFailure::Engagement;
    Engagement.Target = Rival.Handle;
    LDOpponentPolicy::RecordOutcome(Lost, Engagement, ELDOpponentOutcome::TargetLost, Base.Self, Base.Public.NowMs, C.Get().Parameters.AI);
    bGood &= Test.TestTrue(TEXT("Once its orders reach the rival again it fights on instead of standing in the ring"),
        Fights(LDOpponentPolicy::Decide(Base, C, Lost)));
    return bGood;
}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentShopBuyTest, "Lockdown.Rules.DemoOpponentPolicy.ShopBuy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentShopBuyTest::RunTest(const FString& Parameters)
{
    return LDOpponentComponentTests::RunShopBuy(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRestRebuildsTest, "Lockdown.Rules.DemoOpponentPolicy.RestRebuilds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRestRebuildsTest::RunTest(const FString& Parameters)
{
    return LDOpponentComponentTests::RunRestRebuilds(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentTrainingTest, "Lockdown.Rules.DemoOpponentPolicy.Training",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentTrainingTest::RunTest(const FString& Parameters)
{
    return LDOpponentComponentTests::RunTraining(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentPKFightTest, "Lockdown.Rules.DemoOpponentPolicy.PKFight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentPKFightTest::RunTest(const FString& Parameters)
{
    return LDOpponentComponentTests::RunPKFight(*this);
}

// Issue #287 spec §13: a walk weighs its length inside a visible enemy ground state ×3; detours are offered only around
// enemy footprints in the way, and an own ground state costs nothing extra.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentGroundPathCostTest, "Lockdown.Rules.DemoOpponentPolicy.GroundPathCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentGroundPathCostTest::RunTest(const FString& Parameters)
{
    FLDOpponentGround Enemy;
    Enemy.Kind = 3;
    Enemy.bEnemy = true;
    Enemy.View.Kind = 3;
    Enemy.View.Shape = ELDObservedGroundShape::Circle;
    Enemy.View.CentreCm = FVector(500, 0, 0);
    Enemy.View.RadiusCm = 200;
    FLDOpponentGround Own = Enemy;
    Own.bEnemy = false;
    const TArray<FVector> Straight = {FVector(0, 0, 0), FVector(1000, 0, 0)};
    const double Clean = LDOpponentPolicy::GroundWeightedCm(Straight, {}, 30000);
    const double Through = LDOpponentPolicy::GroundWeightedCm(Straight, {Enemy}, 30000);
    const double ThroughOwn = LDOpponentPolicy::GroundWeightedCm(Straight, {Own}, 30000);
    TestTrue(TEXT("A clean walk costs its length"), FMath::IsNearlyEqual(Clean, 1000., 1.));
    // 400 cm inside the circle weigh 1200: 600 outside + 1200 = 1800.
    TestTrue(FString::Printf(TEXT("The 400 cm inside an enemy fire field weigh three times (%.1f)"), Through),
        FMath::IsNearlyEqual(Through, 1800., 26.));
    TestTrue(TEXT("An own ground state adds nothing"), FMath::IsNearlyEqual(ThroughOwn, 1000., 1.));
    TArray<FVector> Detours;
    LDOpponentPolicy::GroundDetours(Straight[0], Straight[1], {Enemy}, Detours);
    TestTrue(TEXT("One detour on either side, just outside the footprint"), Detours.Num() == 2
        && FMath::IsNearlyEqual(FMath::Abs(Detours[0].Y), 200. + LDOpponentPolicy::GroundDetourMarginCm, 1.)
        && Detours[0].Y * Detours[1].Y < 0 && FMath::IsNearlyEqual(Detours[0].X, 500., 1.));
    const double Around = LDOpponentPolicy::GroundWeightedCm({Straight[0], Detours[0], Straight[1]}, {Enemy}, 30000);
    TestTrue(FString::Printf(TEXT("Going around (%.1f) is cheaper than through (%.1f)"), Around, Through), Around < Through);
    LDOpponentPolicy::GroundDetours(Straight[0], Straight[1], {Own}, Detours);
    TestTrue(TEXT("No detour around an own ground state"), Detours.IsEmpty());
    FLDOpponentGround Aside = Enemy;
    Aside.View.CentreCm = FVector(500, 600, 0);
    LDOpponentPolicy::GroundDetours(Straight[0], Straight[1], {Aside}, Detours);
    TestTrue(TEXT("No detour around a ground state off the way"), Detours.IsEmpty());
    return true;
}

// B01 T03-02 (seed c001): a walk whose route runs into a camp member standing at its home goes round it; a body at the
// walk's end or off the route is not in the way.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentBodyDetoursTest, "Lockdown.Rules.DemoOpponentPolicy.BodyDetours",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentBodyDetoursTest::RunTest(const FString& Parameters)
{
    using FBody = LDOpponentPolicy::FBodyDisc;
    const double Walker = 40;
    const TArray<FVector> Route = {FVector(0, 0, 0), FVector(600, 0, 0), FVector(600, 2000, 0)};
    FVector Along;
    const TArray<FBody> InWay = {{FVector(900, 0, 0), 50}, {FVector(300, 60, 0), 50}};
    TestEqual(TEXT("The nearest body on the route blocks it"),
        LDOpponentPolicy::BlockingBody(Route, InWay, Walker, LDOpponentPolicy::BodyLookaheadCm, Along), 1);
    TestTrue(TEXT("along its segment"), Along.Equals(FVector(1, 0, 0), 1.e-6));
    TestEqual(TEXT("A body beside the route by more than both radii is not in the way"),
        LDOpponentPolicy::BlockingBody(Route, {FBody{FVector(300, 95, 0), 50}}, Walker, LDOpponentPolicy::BodyLookaheadCm, Along),
        int32(INDEX_NONE));
    TestEqual(TEXT("A body on the second segment blocks it"),
        LDOpponentPolicy::BlockingBody(Route, {FBody{FVector(620, 500, 0), 50}}, Walker, LDOpponentPolicy::BodyLookaheadCm, Along), 0);
    TestTrue(TEXT("along that segment"), Along.Equals(FVector(0, 1, 0), 1.e-6));
    TestEqual(TEXT("A body beyond the lookahead is left for a later walk"),
        LDOpponentPolicy::BlockingBody(Route, {FBody{FVector(600, 1500, 0), 50}}, Walker, 1000., Along), int32(INDEX_NONE));
    TestEqual(TEXT("A body at the walk's end is its destination"),
        LDOpponentPolicy::BlockingBody(Route, {FBody{FVector(600, 1950, 0), 50}}, Walker, 5000., Along), int32(INDEX_NONE));
    TArray<FVector> Detours;
    LDOpponentPolicy::BodyDetours(InWay[1], FVector(1, 0, 0), Walker, Detours);
    TestTrue(TEXT("Three widening steps on either side, beside the body"), Detours.Num() == 6
        && FMath::IsNearlyEqual(Detours[0].Y, 60. + 90. + LDOpponentPolicy::GroundDetourMarginCm, 1.e-6)
        && FMath::IsNearlyEqual(Detours[1].Y, 60. - 90. - LDOpponentPolicy::GroundDetourMarginCm, 1.e-6)
        && FMath::IsNearlyEqual(Detours[5].Y, 60. - 90. - 3 * LDOpponentPolicy::GroundDetourMarginCm, 1.e-6)
        && FMath::IsNearlyEqual(Detours[0].X, 300., 1.e-6));
    for (const FVector& Waypoint : Detours)
    {
        TestEqual(TEXT("A detour leg clears the body it goes round"), LDOpponentPolicy::BlockingBody(
            {FVector(0, 0, 0), Waypoint, FVector(600, 0, 0)}, {InWay[1]}, Walker, LDOpponentPolicy::BodyLookaheadCm, Along),
            int32(INDEX_NONE));
    }
    // A walker pressed against a body (inside both radii) is blocked by a leg into it, not by one sliding past it.
    const FBody Touching{FVector(80, 0, 0), 50};
    TestEqual(TEXT("Pressed against a body, a leg into it is blocked"), LDOpponentPolicy::BlockingBody(
        {FVector(0, 0, 0), FVector(600, 0, 0)}, {Touching}, Walker, LDOpponentPolicy::BodyLookaheadCm, Along), 0);
    TestEqual(TEXT("and a leg sliding past it to the side is not"), LDOpponentPolicy::BlockingBody(
        {FVector(0, 0, 0), FVector(80, 260, 0)}, {Touching}, Walker, LDOpponentPolicy::BodyLookaheadCm, Along), int32(INDEX_NONE));

    // With no way round, the walk's walling camp member is fought through.
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, *Catalog, Frame)) { return false; }
    Frame.Units = {Unit(4, ELDOpponentUnitKind::CampMember, 120, 0, TEXT("monster_scavenger"))};
    Frame.WallingHandle = Frame.Units[0].Handle;
    Frame.WallingEpoch = Frame.Units[0].Epoch;
    FLDOpponentPolicyState Walled;
    const auto Through = LDOpponentPolicy::Decide(Frame, *Catalog, Walled);
    TestTrue(TEXT("The walling member is engaged"), Through.Mode == ELDOpponentMode::Engage
        && (Through.Body.Kind == ELDOpponentBodyKind::AttackUnit || Through.Body.Kind == ELDOpponentBodyKind::Activate)
        && (Through.Body.Kind != ELDOpponentBodyKind::AttackUnit || Through.Body.Handle == Frame.Units[0].Handle));
    Frame.WallingEpoch = Frame.Units[0].Epoch + 1;
    TestNull(TEXT("A walling report of another visibility interval names nobody"), LDOpponentPolicy::WallingUnit(Frame));
    return true;
}

// B01 T04-02: a rival's visible line or cone windup reaches the AI as a warning of that active's outline along the caster's
// facing until its release; the own cast, a finished cue and other target modes add none.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCastWarningsTest, "Lockdown.Rules.DemoOpponentPolicy.CastWarnings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCastWarningsTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const auto& C = *Catalog;
    const auto Find = [&C](const TCHAR* Id) { return C.Get().Abilities.FindByPredicate([Id](const FLDDemoAbilityDefinition& Row) { return Row.Id == Id; }); };
    const FLDDemoAbilityDefinition* Line = Find(TEXT("active_pants_down"));
    const FLDDemoAbilityDefinition* Cone = Find(TEXT("active_cola_shake"));
    const FLDDemoAbilityDefinition* Targeted = Find(TEXT("active_elbow"));
    if (!TestTrue(TEXT("The line, cone and unit actives are approved"), Line && Cone && Targeted
        && Line->Target.Mode == ELDDemoTargetMode::DirectionLine && Cone->Target.Mode == ELDDemoTargetMode::DirectionCone)) { return false; }
    const auto Cm = [](const FLDDemoRational& Value) { return double(Value.Numerator) / double(Value.Denominator); };
    const auto Casting = [](uint32 Handle, const FLDDemoAbilityDefinition& Ability, double X, uint16 Facing, uint16 Age, uint16 Delay)
    {
        FLDObservedUnitView Out;
        Out.Handle = FGuid(0xF2, 0, 0, Handle);
        Out.Kind = ELDObservedUnitKind::Contender;
        Out.ContenderId = FGuid(0xF3, 0, 0, Handle);
        Out.FeetCm = FVector(X, 0, 0);
        Out.Facing = Facing;
        Out.ActionCue = ELDObservedActionCue::Cast;
        Out.ActionAbility = Ability.NativeId;
        Out.ActionCueAgeMs = Age;
        Out.ActionCueImpactDelayMs = Delay;
        return Out;
    };
    FLDWorldView View;
    View.Units = {Casting(1, *Line, 100, 0, 100, 400), Casting(2, *Cone, 500, 16384, 50, 300),
        Casting(3, *Line, 900, 0, 400, 400), Casting(4, *Targeted, 1200, 0, 0, 300), Casting(5, *Line, 1500, 0, 0, 300)};
    TArray<FLDOpponentWarning> Warnings;
    View.SampledAtAuthorityMs = 10000;
    LDOpponentFrame::ReadCastWarnings(View, FGuid(0xF3, 0, 0, 5), C, Warnings);
    if (!TestEqual(TEXT("Only the rivals' pending line and cone windups warn"), Warnings.Num(), 2)) { return false; }
    TestTrue(TEXT("The line runs from the caster's foot along its facing for its reach and half width, until release"),
        Warnings[0].CentreCm.Equals(FVector(100, 0, 0), 1.e-3)
        && Warnings[0].Heading.Equals(FVector(1, 0, 0), 1.e-3) && FMath::IsNearlyEqual(Warnings[0].LengthCm, Cm(Line->Target.RangeCm), 1.e-3)
        && FMath::IsNearlyEqual(Warnings[0].RadiusCm, Cm(Line->Target.LineHalfWidthCm), 1.e-3) && Warnings[0].RemainingMs == 300);
    TestTrue(TEXT("The cone carries its angle and reach along the caster's facing"),
        Warnings[1].Heading.Equals(FVector(0, 1, 0), 1.e-3) && FMath::IsNearlyEqual(Warnings[1].AngleDegrees, Cm(Cone->Target.AngleDegrees), 1.e-3)
        && FMath::IsNearlyEqual(Warnings[1].LengthCm, Cm(Cone->Target.RangeCm), 1.e-3) && Warnings[1].RemainingMs == 250);
    // A rival in sight keeps one unit handle across casts; each cast is its own warning, stable while it winds up.
    const FGuid FirstCast = Warnings[0].Handle;
    TArray<FLDOpponentWarning> Later;
    LDOpponentFrame::ReadCastWarnings(View, FGuid(0xF3, 0, 0, 5), C, Later);
    TestTrue(TEXT("Rereading the same snapshot keeps every warning identity"), Later.Num() == 2
        && Later[0].Handle == FirstCast && Later[1].Handle == Warnings[1].Handle);
    View.Units = {Casting(1, *Line, 100, 0, 250, 400)};
    View.SampledAtAuthorityMs = 10150;
    Later.Reset();
    LDOpponentFrame::ReadCastWarnings(View, FGuid(0xF3, 0, 0, 5), C, Later);
    TestTrue(TEXT("A later sample of the same windup keeps its warning identity"), Later.Num() == 1 && Later[0].Handle == FirstCast);
    View.Units = {Casting(1, *Line, 100, 0, 100, 400)};
    View.SampledAtAuthorityMs = 12000;
    Later.Reset();
    LDOpponentFrame::ReadCastWarnings(View, FGuid(0xF3, 0, 0, 5), C, Later);
    TestTrue(TEXT("The caster's next cast is a new warning"), Later.Num() == 1 && Later[0].Handle != FirstCast
        && Later[0].Handle != View.Units[0].Handle);
    return true;
}

// B01 M-12: with auto-empower on, a Q/W/E host is kept below the threshold and cast at it; the switch off (or another host)
// leaves the casts as they were. A ready cast shorter than basic-attack reach is stepped into (both switch states).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentEmpowerHostTest, "Lockdown.Rules.DemoOpponentPolicy.EmpowerHost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentEmpowerHostTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, *Catalog, Base)) { return false; }
    FLDOpponentSource Elbow;
    Elbow.Slot = ELDOpponentSourceSlot::Q;
    Elbow.DefinitionId = TEXT("active_elbow");
    Elbow.bReady = true;
    Elbow.RangeCm = 220;
    Base.Self.Actives = {Active(TEXT("active_elbow"), 0)};
    Base.Self.Sources = {Elbow};
    const double Attack = double(Base.Self.Attributes.AttackRangeCm.Numerator) / double(Base.Self.Attributes.AttackRangeCm.Denominator);
    const auto Engage = [&](int64 ThresholdP2, ELDCombatEntry Host, int64 MomentumP2, double Gap)
    {
        auto Frame = Base;
        Frame.Self.EmpowerThresholdP2 = ThresholdP2;
        Frame.Self.EmpowerHost = Host;
        Frame.Self.MomentumP2 = MomentumP2;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Gap, 0)};
        FLDOpponentPolicyState State;
        return LDOpponentPolicy::EngageUnit(Frame, *Catalog, State, Frame.Units[0]);
    };
    const auto CastsQ = [](const FLDOpponentBodyIntent& Body) { return Body.Kind == EBody::Activate && Body.Source == ELDOpponentSourceSlot::Q; };
    bool bGood = TestTrue(TEXT("Off: a ready Q in reach is cast at any bar"), CastsQ(Engage(0, ELDCombatEntry::None, 3000, 150)));
    bGood &= TestFalse(TEXT("On, Q hosts: below the threshold the Q is kept"), CastsQ(Engage(6000, ELDCombatEntry::Q, 3000, 150)));
    bGood &= TestTrue(TEXT("On, Q hosts: at the threshold the Q is cast (empowered)"), CastsQ(Engage(6000, ELDCombatEntry::Q, 6000, 150)));
    bGood &= TestTrue(TEXT("On, the basic hosts: the Q is cast at any bar"), CastsQ(Engage(6000, ELDCombatEntry::Basic, 3000, 150)));
    {
        // A lull settles the bar below the threshold: the kept host goes unempowered after EmpowerHoldMaxMs.
        auto Lull = Base;
        Lull.Self.EmpowerThresholdP2 = 6000;
        Lull.Self.EmpowerHost = ELDCombatEntry::Q;
        Lull.Self.MomentumP2 = 5000;
        Lull.Units = {Unit(2, ELDOpponentUnitKind::Contender, 150, 0)};
        FLDOpponentPolicyState Kept;
        bGood &= TestFalse(TEXT("A ready host is kept at first"), CastsQ(LDOpponentPolicy::EngageUnit(Lull, *Catalog, Kept, Lull.Units[0])));
        Lull.Public.NowMs += LDOpponentPolicy::EmpowerHoldMaxMs;
        bGood &= TestTrue(TEXT("and cast once the hold has lasted EmpowerHoldMaxMs"),
            CastsQ(LDOpponentPolicy::EngageUnit(Lull, *Catalog, Kept, Lull.Units[0])));
    }
    // Fighting at basic reach just beyond the elbow's 220 cm.
    const double Gap = FMath::Min(Attack + 20., 220. + LDOpponentPolicy::CloseInSlackCm);
    if (!TestTrue(TEXT("The level-1 basic reach stands beyond the elbow"), Gap > 220.)) { return false; }
    const FLDOpponentBodyIntent Step = Engage(0, ELDCombatEntry::None, 3000, Gap);
    bGood &= TestTrue(TEXT("A ready cast just out of reach is stepped into on the ground, to inside its reach"),
        Step.Kind == EBody::MoveGround && Step.Surface == TEXT("ground")
        && FMath::IsNearlyEqual(FVector::Dist2D(Step.Point, FVector(Gap, 0, 0)), 220. - LDOpponentPolicy::CloseInMarginCm, 1.));
    bGood &= TestTrue(TEXT("A kept host is not stepped in for"), Engage(6000, ELDCombatEntry::Q, 3000, Gap).Kind != EBody::MoveGround);
    {
        // A D host: armed, it dashes through the rival within reach before any other cast; below the threshold the Q goes.
        FLDOpponentSource Dash;
        Dash.Slot = ELDOpponentSourceSlot::Dash;
        Dash.DefinitionId = TEXT("innate_dash");
        Dash.bReady = true;
        Dash.RangeCm = 450;
        Base.Self.Sources.Add(Dash);
        const FLDOpponentBodyIntent Through = Engage(6000, ELDCombatEntry::Dash, 6000, 150);
        bGood &= TestTrue(TEXT("An armed D host dashes through the rival in reach"), Through.Kind == EBody::Activate
            && Through.Source == ELDOpponentSourceSlot::Dash && Through.Direction.Equals(FVector(1, 0, 0), 1.e-4));
        bGood &= TestTrue(TEXT("Below the threshold the D host waits and the Q is cast"), CastsQ(Engage(6000, ELDCombatEntry::Dash, 3000, 150)));
        bGood &= TestTrue(TEXT("Off, the dash is not spent on a rival in reach"), CastsQ(Engage(0, ELDCombatEntry::None, 6000, 150)));
    }
    return bGood;
}

// B01 X1: a dodge leaves the warning's outline by a way no visible body stands on; the plain way out (outward from a disc)
// can run into the rival who cast it at the edge, where the dash stops still inside.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentDodgeWayTest, "Lockdown.Rules.DemoOpponentPolicy.DodgeWay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentDodgeWayTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, *Catalog, Frame)) { return false; }
    FLDOpponentSource Dash;
    Dash.Slot = ELDOpponentSourceSlot::Dash;
    Dash.DefinitionId = TEXT("innate_dash");
    Dash.bReady = true;
    Dash.RangeCm = 450;
    Frame.Self.Sources = {Dash};
    FLDOpponentWarning Disc;
    Disc.Handle = FGuid(0xF4, 0, 0, 1);
    Disc.CentreCm = FVector(-50, 0, 0);
    Disc.RadiusCm = 200;
    Disc.RemainingMs = 300;
    Frame.Warnings = {Disc};
    const auto Way = [&](const FLDOpponentDecisionFrame& At)
    {
        FLDOpponentPolicyState State;
        const TOptional<FLDOpponentBodyIntent> Dodge = LDOpponentPolicy::DodgeWarning(At, *Catalog, State);
        return Dodge.IsSet() && Dodge->Source == ELDOpponentSourceSlot::Dash ? Dodge->Direction : FVector::ZeroVector;
    };
    const FVector Open = Way(Frame);
    bool bGood = TestTrue(TEXT("Nobody in the way: straight out of the disc"), Open.Equals(FVector(1, 0, 0), 1.e-4));
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 150, 0)};
    const FVector Round = Way(Frame);
    bGood &= TestTrue(TEXT("The rival on the way out: another way that leaves the disc within the dash and passes clear of it"),
        !Round.IsNearlyZero() && FVector::DotProduct(Round, FVector(1, 0, 0)) < .75
        && FVector::Dist2D(Round * 450., Disc.CentreCm) > Disc.RadiusCm + LDOpponentPolicy::DodgeClearanceCm
        && FMath::PointDistToSegment(Frame.Units[0].FootCm, FVector::ZeroVector, Round * 450.) >= LDOpponentPolicy::DodgeClearanceCm);
    return bGood;
}

// B01 T04-03: once the final street closure runs, a body outside the current ring walks back inside it before anything else.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentStreetRingTest, "Lockdown.Rules.DemoOpponentPolicy.StreetRing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentStreetRingTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, *Catalog, Frame)) { return false; }
    Frame.Public.Phase = ELDMatchPhase::CaptureOpen;
    Frame.Public.Timeline.Stage = ELDMatchStage::FinalField;
    Frame.Public.ArenaCentreCm = FVector(0, 0, 0);
    Frame.Public.StreetRadiusCm = 2000;
    Frame.Public.ClosureAtMs = Frame.Public.NowMs - 1;
    Frame.Self.FootCm = FVector(4000, 0, 0);
    const FVector Inside(2000. - 2. * LDOpponentPolicy::StreetRingMarginCm, 0, 0);
    const auto WalksIn = [&Inside](const FLDOpponentDecision& Decision)
    { return Decision.Body.Kind == ELDOpponentBodyKind::MoveGround && Decision.Body.Point.Equals(Inside, 1.e-3); };
    FLDOpponentPolicyState Outside;
    TestTrue(TEXT("A body outside the running closure walks back inside the ring"), WalksIn(LDOpponentPolicy::Decide(Frame, *Catalog, Outside)));
    Frame.Self.FootCm = FVector(2000. - .5 * LDOpponentPolicy::StreetRingMarginCm, 0, 0);
    FLDOpponentPolicyState Edge;
    TestTrue(TEXT("and so does one the shrinking ring is about to pass"), WalksIn(LDOpponentPolicy::Decide(Frame, *Catalog, Edge)));
    Frame.Self.FootCm = FVector(4000, 0, 0);
    Frame.Public.ClosureAtMs = Frame.Public.NowMs + 1000;
    FLDOpponentPolicyState Early;
    TestFalse(TEXT("Before the closure starts the ring costs nothing"), WalksIn(LDOpponentPolicy::Decide(Frame, *Catalog, Early)));
    return true;
}

// B01 T04-03: a camp-clear recovery orb in sight is a place the AI walks onto when it misses health or momentum.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRecoveryOrbTest, "Lockdown.Rules.DemoOpponentPolicy.RecoveryOrb",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRecoveryOrbTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, *Catalog, Frame)) { return false; }
    FLDWorldView View;
    FLDObservedRecoveryOrb Orb;
    Orb.Serial = 7;
    Orb.PositionCm = FVector(800, 0, 0);
    View.RecoveryOrbs = {Orb};
    const int32 Before = Frame.POIs.Num();
    LDOpponentFrame::ReadRecoveryOrbs(View, TEXT("demo_ground"), Frame.POIs);
    if (!TestEqual(TEXT("The orb in sight is one more place"), Frame.POIs.Num(), Before + 1)) { return false; }
    const FLDOpponentPOI& Place = Frame.POIs.Last();
    TestTrue(TEXT("on the given surface where the orb lies"), Place.Kind == ELDOpponentPOIKind::RecoveryOrb
        && Place.SurfaceId == FName(TEXT("demo_ground")) && Place.FootCm.Equals(Orb.PositionCm, 1.e-3));
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 * 9 / 10;
    FLDOpponentPolicyState Hurt;
    const auto Walk = LDOpponentPolicy::Decide(Frame, *Catalog, Hurt);
    TestTrue(TEXT("A body missing health walks onto the orb"), Walk.Body.Kind == ELDOpponentBodyKind::MoveGround && Walk.Body.POI == Place.Id);
    Frame.Self.HpP2 = Frame.Self.MaxHpP2;
    FLDOpponentPolicyState Whole;
    TestTrue(TEXT("A whole body leaves it"), LDOpponentPolicy::Decide(Frame, *Catalog, Whole).Body.POI != Place.Id);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentBreakoutGoalTest, "Lockdown.Rules.DemoOpponentPolicy.BreakoutGoal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentBreakoutGoalTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const auto& C = *Catalog;
    FLDDemoAIParameters Always = C.Get().Parameters.AI;
    Always.BreakoutChanceBp = 10000;

    // A full room of eight seats takes eight different goals, and another match deals them out differently.
    TArray<FGuid> Roster;
    for (uint32 Seat = 0; Seat < 8; ++Seat) { Roster.Add(FGuid(0xA1, Seat, 0, 1)); }
    TSet<FName> Goals;
    for (const FGuid& Seat : Roster)
    {
        const FName Goal = LDOpponentPolicy::DrawBreakoutGoal(Seat, 3, Roster, Always);
        TestTrue(TEXT("Every AI draws a goal at the full chance"), !Goal.IsNone() && LDBreakoutPresets::Find(Goal) != nullptr);
        TestTrue(TEXT("No AI takes the DEV-only minefield"), Goal != FName(TEXT("breakout_minefield")));
        Goals.Add(Goal);
    }
    TestEqual(TEXT("The room's seats take different goals"), Goals.Num(), Roster.Num());
    TestTrue(TEXT("The draw is fixed for a match"),
        LDOpponentPolicy::DrawBreakoutGoal(Roster[0], 3, Roster, Always) == LDOpponentPolicy::DrawBreakoutGoal(Roster[0], 3, Roster, Always));
    bool bRotates = false;
    for (uint32 Generation = 4; Generation < 12 && !bRotates; ++Generation)
    { bRotates = LDOpponentPolicy::DrawBreakoutGoal(Roster[0], Generation, Roster, Always) != LDOpponentPolicy::DrawBreakoutGoal(Roster[0], 3, Roster, Always); }
    TestTrue(TEXT("Another match can give a seat another goal"), bRotates);
    TestTrue(TEXT("A zero chance draws no goal"), LDOpponentPolicy::DrawBreakoutGoal(Roster[0], 3, Roster, FLDDemoAIParameters()).IsNone());

    // 刺猬肉山: active_not_mad 3A1, active_stare_down 3A1, active_brace; thick skin 18.
    const FName Hedgehog(TEXT("breakout_hedgehog"));
    FLDOpponentSelf Self;
    Self.Offer = ActiveOffer({TEXT("active_snark_bolt"), TEXT("active_stare_down"), TEXT("active_elbow")});
    FString Out, Error;
    TestTrue(TEXT("A goal skill in the offer is taken before every other preference"),
        LDOpponentPolicy::SelectActive(Self, C, Out, Error, Hedgehog) && Out == TEXT("active_stare_down"));

    const FString Skin(TEXT("stat_thick_skin")), Strength(TEXT("stat_strength"));
    FLDOpponentSelf Spender;
    Spender.Actives = {Active(TEXT("active_elbow"), 0)};
    Spender.StatPoints = StatRows(C, {});
    Spender.UnspentPoints = 3;
    TArray<uint8> Counts;
    TestTrue(TEXT("The goal stat is the primary keystone"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error, Hedgehog) && ById(C, Counts).FindRef(Skin) == 3);
    Spender.StatPoints = StatRows(C, {{Skin, 6}});
    TestFalse(TEXT("Points in the goal stat are never refunded"), LDOpponentPolicy::WantsRespec(Spender, C, Error, Hedgehog));

    int32 Skills = 0, SkillsTotal = 0, Cards = 0, CardsTotal = 0;
    FLDOpponentSelf Built;
    Built.Actives = {Active(TEXT("active_not_mad"), 0), Active(TEXT("active_brace"), 2)};
    Built.Actives[0].Branch = ELDSkillBranch::A1;
    LDOpponentPolicy::BreakoutProgress(Built, Hedgehog, Skills, SkillsTotal, Cards, CardsTotal);
    TestTrue(TEXT("Progress counts goal skills at their goal branch"), Skills == 2 && SkillsTotal == 3 && Cards == 0 && CardsTotal == 4);

    // B01 T04-05: every sample spends exactly its level's attribute points, so no evaluation leaves them to the AI.
    for (const FLDBreakoutPreset& Preset : LDBreakoutPresets::All())
    {
        FLDGrowthBuild Sample;
        int64 XP = 0, Unspent = -1;
        FString Why;
        TestTrue(FString::Printf(TEXT("%s spends every attribute point (%s)"), Preset.Id, *Why),
            LDBreakoutPresets::Build(C.Get(), Preset, Sample, XP, Why)
            && LDProgression::UnspentPoints(C.Get(), Sample, XP, Unspent) == ELDGrowthReason::None && Unspent == 0);
    }
    return true;
}

namespace LDOpponentPolicyTests
{
namespace
{
// The first crafted row of Slot (LDProgression::CraftedSlot) whose delivery is one of Modes (Modes order), or null.
const FLDDemoAbilityDefinition* CraftedHost(const FLDDemoContentSnapshot& Catalog, std::initializer_list<ELDDemoTargetMode> Modes, int32 Slot)
{
    for (const ELDDemoTargetMode Mode : Modes)
    {
        const FLDDemoAbilityDefinition* Found = Catalog.Get().Abilities.FindByPredicate([Mode, Slot](const FLDDemoAbilityDefinition& Row)
            { return Row.bCrafted && Row.Target.Mode == Mode && LDProgression::CraftedSlot(Row) == Slot; });
        if (Found) { return Found; }
    }
    return nullptr;
}

// The first fixed (not crafted) active of the catalog, or null.
const FLDDemoAbilityDefinition* FixedActive(const FLDDemoContentSnapshot& Catalog)
{
    return Catalog.Get().Abilities.FindByPredicate([](const FLDDemoAbilityDefinition& Row) { return !Row.bCrafted && !Row.Branches.IsEmpty(); });
}

// The first build card Host's delivery carries that satisfies Wanted (catalog order), or null.
const FLDDemoCardDefinition* FittingBuildCard(const FLDDemoContentSnapshot& Catalog, const FLDDemoAbilityDefinition& Host,
    TFunctionRef<bool(const FLDDemoCardDefinition&)> Wanted)
{
    return Catalog.Get().Cards.FindByPredicate([&Host, &Wanted](const FLDDemoCardDefinition& Row)
        { return Row.Form == ELDCardForm::Build && LDSkillCraft::Fits(Host.Target.Mode, Row) && Wanted(Row); });
}

// Only payload operations and craft costs: no workshop modifier the composer leaves to the card handlers.
bool PureBuild(const FLDDemoCardDefinition& Card)
{
    return !Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return !LDSkillCraft::IsPayloadOp(Effect.GetOp()) && Effect.GetOp() != ELDDemoEffectOp::CraftCost; });
}

bool HasPayload(const FLDDemoCardDefinition& Card)
{
    return Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect) { return LDSkillCraft::IsPayloadOp(Effect.GetOp()); });
}

FLDOpponentCard InstalledOn(uint16 Serial, const FString& Card, const FString& Host)
{
    FLDOpponentCard Out;
    Out.Serial = Serial;
    Out.DefinitionId = Card;
    Out.TargetKind = ELDCardTargetKind::Skill;
    Out.TargetActive = Host;
    return Out;
}

FLDOpponentCard Stored(uint16 Serial, const FString& Card)
{
    FLDOpponentCard Out;
    Out.Serial = Serial;
    Out.DefinitionId = Card;
    return Out;
}
}
}

// Modular skill crafting: the AI reads a crafted slot by its composed terms (the blank plus its own installed build cards,
// exactly as LDSkillCraft folds them), so installing a card changes what the AI thinks the skill does and costs.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCraftedTermsTest, "Lockdown.Rules.DemoOpponentPolicy.CraftedTerms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCraftedTermsTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    bool bGood = true;
    int32 Checked = 0;
    for (const FLDDemoAbilityDefinition& Host : C.Get().Abilities)
    {
        if (!Host.bCrafted) { continue; }
        const FLDDemoCardDefinition* Card = FittingBuildCard(C, Host, [](const FLDDemoCardDefinition& Row)
            { return HasPayload(Row) && PureBuild(Row) && !Row.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
                { return Effect.GetOp() == ELDDemoEffectOp::Pull; }); });
        if (!Card) { continue; }
        ++Checked;
        FLDOpponentSelf Self;
        Self.Level = 1;
        Self.Actives = {Active(*Host.Id, uint8(FMath::Max(LDProgression::CraftedSlot(Host), 0)))};
        FLDOpponentActiveTerms Bare, Built;
        FString Error;
        if (!TestTrue(Host.Id + TEXT(": the bare blank resolves ") + Error, LDOpponentPolicy::EffectiveActive(Self, Self.Actives[0], C, Bare, Error)))
        { bGood = false; continue; }
        const FLDDemoAbilityValues* Base = C.FindValues(Host, 1, ELDSkillBranch::None);
        bGood &= TestTrue(Host.Id + TEXT(": a bare crafted slot is its blank"), Bare.bCrafted && Base && Bare.Values.Effects.Num() == Base->Effects.Num()
            && Bare.Values.MomentumCostP2 == Base->MomentumCostP2 && Bare.WindupMs == Host.WindupMs && Bare.Target.Mode == Host.Target.Mode);
        Self.Cards = {InstalledOn(1, Card->Id, Host.Id)};
        if (!TestTrue(Host.Id + TEXT(" + ") + Card->Id + TEXT(" resolves ") + Error,
            LDOpponentPolicy::EffectiveActive(Self, Self.Actives[0], C, Built, Error)))
        { bGood = false; continue; }
        // The composer itself on the same blank (level 1 grows nothing): the AI's terms are exactly these.
        FLDDemoAbilityValues Expected = Base ? *Base : FLDDemoAbilityValues();
        int64 ExpectedWindup = Host.WindupMs;
        bGood &= TestTrue(Host.Id + TEXT(": the composer folds the card"),
            LDSkillCraft::AddCopy(Host.Target.Mode, Card->Effects, Expected, ExpectedWindup, Error));
        bool bSame = Built.Values.MomentumCostP2 == Expected.MomentumCostP2 && Built.Values.CooldownMs == Expected.CooldownMs
            && Built.WindupMs == ExpectedWindup && Built.Values.Effects.Num() == Expected.Effects.Num();
        for (const FLDDemoEffectDefinition& Want : Expected.Effects)
        {
            const FLDDemoEffectDefinition* Got = Built.Values.Effects.FindByPredicate([&Want](const FLDDemoEffectDefinition& Row)
                { return Row.GetOp() == Want.GetOp(); });
            bSame &= Got && Got->BaseP2 == Want.BaseP2 && Got->Count == Want.Count && Got->DurationMs == Want.DurationMs
                && Got->RatioBp == Want.RatioBp && Got->ADRatioBp == Want.ADRatioBp && Got->APRatioBp == Want.APRatioBp;
        }
        bGood &= TestTrue(Host.Id + TEXT(" + ") + Card->Id + TEXT(": the AI's terms are the composed terms"), bSame);
        bool bChanged = Built.Values.Effects.Num() != Bare.Values.Effects.Num() || Built.WindupMs != Bare.WindupMs
            || Built.Values.CooldownMs != Bare.Values.CooldownMs || Built.Values.MomentumCostP2 != Bare.Values.MomentumCostP2;
        for (const FLDDemoEffectDefinition& After : Built.Values.Effects)
        {
            const FLDDemoEffectDefinition* Before = Bare.Values.Effects.FindByPredicate([&After](const FLDDemoEffectDefinition& Row)
                { return Row.GetOp() == After.GetOp(); });
            bChanged |= Before && (Before->BaseP2 != After.BaseP2 || Before->Count != After.Count || Before->DurationMs != After.DurationMs
                || Before->ADRatioBp != After.ADRatioBp || Before->APRatioBp != After.APRatioBp);
        }
        bGood &= TestTrue(Host.Id + TEXT(" + ") + Card->Id + TEXT(": installing the card changes the AI's terms"), bChanged);
        // A card installed on another skill, or only stored, leaves this slot alone.
        Self.Cards = {Stored(1, Card->Id), InstalledOn(2, Card->Id, TEXT("active_somewhere_else"))};
        FLDOpponentActiveTerms Elsewhere;
        bGood &= TestTrue(Host.Id + TEXT(": a stored or elsewhere card is no part of the slot"),
            LDOpponentPolicy::EffectiveActive(Self, Self.Actives[0], C, Elsewhere, Error)
            && Elsewhere.Values.Effects.Num() == Bare.Values.Effects.Num() && Elsewhere.WindupMs == Bare.WindupMs
            && Elsewhere.Values.MomentumCostP2 == Bare.Values.MomentumCostP2);
    }
    bGood &= TestTrue(TEXT("The approved catalog has a crafted blank with a fitting build card"), Checked > 0);
    // A fixed skill keeps its learned branch's authored terms.
    if (const FLDDemoAbilityDefinition* Fixed = FixedActive(C))
    {
        FLDOpponentSelf Self;
        Self.Actives = {Active(*Fixed->Id, 0)};
        FLDOpponentActiveTerms Terms;
        FString Error;
        bGood &= TestTrue(TEXT("A fixed skill reads its authored terms"), LDOpponentPolicy::EffectiveActive(Self, Self.Actives[0], C, Terms, Error)
            && !Terms.bCrafted && Terms.Target.Mode == Fixed->Target.Mode && Terms.WindupMs == Fixed->WindupMs);
    }
    return bGood;
}

// The AI takes a build card from an offer and installs it on a crafted slot it fits (duplicates included), never on a fixed
// skill, and never one that would leave the slot costing more than a full bar.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCraftedCardsTest, "Lockdown.Rules.DemoOpponentPolicy.CraftedCards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCraftedCardsTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoAbilityDefinition* Host = CraftedHost(C, {ELDDemoTargetMode::Unit, ELDDemoTargetMode::DirectionProjectile,
        ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::Self}, 1);
    const FLDDemoAbilityDefinition* Fixed = FixedActive(C);
    if (!TestTrue(TEXT("The catalog has a crafted blank and a fixed skill"), Host && Fixed)) { return false; }
    const FLDDemoCardDefinition* Card = FittingBuildCard(C, *Host, [](const FLDDemoCardDefinition& Row) { return HasPayload(Row); });
    if (!TestNotNull(TEXT("A build card fits the crafted blank"), Card)) { return false; }

    FLDOpponentSelf Self;
    Self.Level = 1;
    Self.CardCapacity = 4;
    Self.Actives = {Active(*Fixed->Id, 0), Active(*Host->Id, 1)};
    FLDOpponentCardOffer Offer;
    Offer.OfferId = FGuid(0xC4, 0, 0, 1);
    Offer.OfferRevision = 1;
    Offer.Options = {Card->Id};
    Self.CardOffer = Offer;
    FString Picked, Error;
    bool bGood = TestTrue(TEXT("A build card that adds to a crafted slot is picked"),
        LDOpponentPolicy::SelectCard(Self, C, NAME_None, Picked, Error) && Picked == Card->Id);
    bGood &= TestFalse(TEXT("An offer with a fitting build card is not skipped"), LDOpponentPolicy::WantsCardSkip(Self, C));
    FLDCardTarget Target;
    bGood &= TestTrue(TEXT("Its place is the crafted slot, never the fixed skill"), LDOpponentPolicy::CardTarget(Self, C, Card->Id, Target)
        && Target.Kind == ELDCardTargetKind::Skill && Target.Active == FName(*Host->Id));
    FLDCardTarget Host1;
    double Gain = 0;
    bGood &= TestTrue(TEXT("What it adds scores above nothing"), LDOpponentPolicy::BuildCardGain(Self, C, Card->Id, Host1, Gain) && Gain > 0);

    // Stored, it is installed there; a second copy goes on the same slot.
    Self.CardOffer.Reset();
    Self.Cards = {Stored(1, Card->Id)};
    uint16 Serial = 0;
    bGood &= TestTrue(TEXT("A stored build card is installed on the crafted slot"),
        LDOpponentPolicy::SelectCardInstall(Self, C, Serial, Target) && Serial == 1 && Target.Active == FName(*Host->Id));
    Self.Cards = {InstalledOn(1, Card->Id, Host->Id), Stored(2, Card->Id)};
    bGood &= TestTrue(TEXT("A second copy is installed on the slot too"),
        LDOpponentPolicy::SelectCardInstall(Self, C, Serial, Target) && Serial == 2 && Target.Active == FName(*Host->Id));

    // Without a crafted slot the build card has no place: it is never put on the fixed skill.
    FLDOpponentSelf FixedOnly = Self;
    FixedOnly.Actives = {Active(*Fixed->Id, 0)};
    FixedOnly.Cards = {Stored(1, Card->Id)};
    bGood &= TestFalse(TEXT("A fixed skill is no place for a build card"), LDOpponentPolicy::CardTarget(FixedOnly, C, Card->Id, Target));
    bGood &= TestFalse(TEXT("so it stays stored"), LDOpponentPolicy::SelectCardInstall(FixedOnly, C, Serial, Target));

    // A build card with a momentum cost stops at a full bar.
    const FLDDemoCardDefinition* Costly = FittingBuildCard(C, *Host, [](const FLDDemoCardDefinition& Row) { return LDSkillCraft::MomentumCostP2(Row) > 0; });
    const FLDDemoAbilityValues* Base = C.FindValues(*Host, 1, ELDSkillBranch::None);
    const int64 MaxP2 = C.Get().Parameters.Momentum.MaxP2;
    if (Costly && Base && Base->MomentumCostP2 <= MaxP2)
    {
        const int64 Each = LDSkillCraft::MomentumCostP2(*Costly);
        const int64 Copies = (MaxP2 - Base->MomentumCostP2) / Each;
        FLDOpponentSelf Full;
        Full.Level = 1;
        Full.CardCapacity = int32(Copies) + 2;
        Full.Actives = {Active(*Host->Id, 1)};
        for (int64 Index = 0; Index < Copies; ++Index) { Full.Cards.Add(InstalledOn(uint16(Index + 1), Costly->Id, Host->Id)); }
        Full.Cards.Add(Stored(uint16(Copies + 1), Costly->Id));
        bGood &= TestFalse(FString::Printf(TEXT("After %lld copies of %s one more would cost beyond a full bar"), Copies, *Costly->Id),
            LDOpponentPolicy::CardTarget(Full, C, Costly->Id, Target));
        bGood &= TestFalse(TEXT("so the stored copy is not installed"), LDOpponentPolicy::SelectCardInstall(Full, C, Serial, Target));
    }
    return bGood;
}

// A crafted skill whose composed cost the bar cannot pay is not cast; at the cost it is.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCraftedAffordTest, "Lockdown.Rules.DemoOpponentPolicy.CraftedAfford",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCraftedAffordTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoAbilityDefinition* Host = CraftedHost(C, {ELDDemoTargetMode::Unit, ELDDemoTargetMode::DirectionProjectile}, 0);
    if (!TestNotNull(TEXT("The catalog has a targeted or directional crafted blank"), Host)) { return false; }
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    Base.Self.Level = 1;
    Base.Self.Actives = {Active(*Host->Id, 0)};
    // With a costed build card when the catalog has one, so the cost is the composed one.
    if (const FLDDemoCardDefinition* Costly = FittingBuildCard(C, *Host, [](const FLDDemoCardDefinition& Row) { return LDSkillCraft::MomentumCostP2(Row) > 0; }))
    {
        Base.Self.Cards = {InstalledOn(1, Costly->Id, Host->Id)};
    }
    FLDOpponentActiveTerms Terms;
    FString Error;
    if (!TestTrue(TEXT("The crafted slot resolves ") + Error, LDOpponentPolicy::EffectiveActive(Base.Self, Base.Self.Actives[0], C, Terms, Error)))
    { return false; }
    const double RangeCm = double(Terms.Target.RangeCm.Numerator) / double(FMath::Max<int64>(Terms.Target.RangeCm.Denominator, 1));
    FLDOpponentSource Q;
    Q.Slot = ELDOpponentSourceSlot::Q;
    Q.DefinitionId = Host->Id;
    Q.bReady = true;
    Q.RangeCm = int32(RangeCm);
    Q.MomentumCostP2 = Terms.Values.MomentumCostP2;
    Base.Self.Sources = {Q};
    const auto Engage = [&](int64 MomentumP2)
    {
        auto Frame = Base;
        Frame.Self.MomentumP2 = MomentumP2;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, RangeCm * .5, 0)};
        FLDOpponentPolicyState State;
        return LDOpponentPolicy::EngageUnit(Frame, C, State, Frame.Units[0]);
    };
    const auto CastsQ = [](const FLDOpponentBodyIntent& Body) { return Body.Kind == EBody::Activate && Body.Source == ELDOpponentSourceSlot::Q; };
    bool bGood = TestTrue(TEXT("The composed cost is above the blank's when a costed card is on"),
        Base.Self.Cards.IsEmpty() || Terms.Values.MomentumCostP2 > Host->Values.MomentumCostP2);
    bGood &= TestTrue(TEXT("At its composed cost the crafted skill is cast"), CastsQ(Engage(Terms.Values.MomentumCostP2)));
    bGood &= TestFalse(TEXT("One momentum short of it, it is not"), CastsQ(Engage(Terms.Values.MomentumCostP2 - 1)));
    return bGood;
}

namespace LDOpponentPolicyTests
{
namespace
{
bool HasOp(const FLDDemoCardDefinition& Card, ELDDemoEffectOp Op, bool bCentre = false)
{
    return Card.Effects.ContainsByPredicate([Op, bCentre](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp() == Op && (!bCentre || Effect.bCenterOnly); });
}

// A ready source of a crafted row in Slot.
FLDOpponentSource ReadySource(ELDOpponentSourceSlot Slot, const FString& Row)
{
    FLDOpponentSource Out;
    Out.Slot = Slot;
    Out.DefinitionId = Row;
    Out.bReady = true;
    return Out;
}

double RangeOf(const FLDOpponentSelf& Self, const FLDOpponentActive& Active, const FLDDemoContentSnapshot& C)
{
    FLDOpponentActiveTerms Terms;
    FString Error;
    if (!LDOpponentPolicy::EffectiveActive(Self, Active, C, Terms, Error)) { return 0; }
    return Terms.Target.RangeCm.Denominator > 0 ? double(Terms.Target.RangeCm.Numerator) / double(Terms.Target.RangeCm.Denominator) : 0.;
}
}
}

// Modular skill crafting: the AI fills its unlocked slots with deliveries, picks the delivery its build cards fit, changes a
// held one only for a clear gain and at most once per rest window, and sends SetDelivery like a player.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCraftedDeliveriesTest, "Lockdown.Rules.DemoOpponentPolicy.CraftedDeliveries",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCraftedDeliveriesTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoContentDefinitions& Content = C.Get();
    if (!TestTrue(TEXT("The approved catalog has crafted deliveries for Q, W and E"), LDOpponentPolicy::HasCraftedDeliveries(C))) { return false; }
    const FName DefaultQ = LDProgression::DefaultDelivery(Content, 0);
    const FLDDemoAbilityDefinition* DefaultRow = nullptr;
    FString Error;
    if (!TestTrue(TEXT("Q has a default delivery row"), C.FindAbilityByName(DefaultQ, DefaultRow, Error) && DefaultRow)) { return false; }
    const auto ModeOf = [&C](const FString& Id)
    {
        const FLDDemoAbilityDefinition* Found = nullptr;
        FString Ignored;
        return C.FindAbility(Id, Found, Ignored) && Found ? Found->Target.Mode : ELDDemoTargetMode::DirectionCone;
    };
    // A build card the default Q delivery cannot carry but another Q delivery can.
    const FLDDemoCardDefinition* Picky = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Card)
    {
        if (Card.Form != ELDCardForm::Build || LDSkillCraft::Fits(DefaultRow->Target.Mode, Card)) { return false; }
        for (const ELDDemoTargetMode Mode : {ELDDemoTargetMode::Unit, ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::DirectionProjectile,
            ELDDemoTargetMode::Self})
        {
            if (!LDProgression::CraftedRow(Content, 0, Mode).IsNone() && LDSkillCraft::Fits(Mode, Card)) { return true; }
        }
        return false;
    });

    FLDOpponentSelf Self;
    Self.Level = 1;
    uint8 Slot = 0xFF;
    FString Row;
    bool bGood = TestTrue(TEXT("An empty unlocked Q takes its default delivery when no card says otherwise"),
        LDOpponentPolicy::SelectDelivery(Self, C, true, true, Slot, Row) && Slot == 0 && FName(*Row) == DefaultQ);
    bGood &= TestFalse(TEXT("Without a fill nothing is placed in an empty slot"), LDOpponentPolicy::SelectDelivery(Self, C, false, true, Slot, Row));
    Self.Actives = {Active(*DefaultQ.ToString(), 0)};
    bGood &= TestFalse(TEXT("A locked W is not filled at level 1"), LDOpponentPolicy::SelectDelivery(Self, C, true, false, Slot, Row));
    if (!Content.Progression.ActiveOfferLevels.IsEmpty())
    {
        FLDOpponentSelf Higher = Self;
        Higher.Level = uint8(Content.Progression.ActiveOfferLevels[0]);
        bGood &= TestTrue(TEXT("The level that unlocks W fills W with a crafted row"),
            LDOpponentPolicy::SelectDelivery(Higher, C, true, false, Slot, Row) && Slot == 1 && !Row.IsEmpty());
    }
    if (!Picky)
    {
        AddWarning(TEXT("No build card fits only some Q deliveries; the delivery-choice cases are skipped."));
        return bGood;
    }
    // Stored picky cards: an empty Q takes a delivery that carries them.
    FLDOpponentSelf Holder;
    Holder.Level = 1;
    Holder.Cards = {Stored(1, Picky->Id), Stored(2, Picky->Id)};
    bGood &= TestTrue(TEXT("An empty Q takes a delivery its stored build cards fit"),
        LDOpponentPolicy::SelectDelivery(Holder, C, true, false, Slot, Row) && Slot == 0 && LDSkillCraft::Fits(ModeOf(Row), *Picky));
    // Held on the default delivery: two stored copies are a clear gain, one is not (no flip on a near tie).
    Holder.Actives = {Active(*DefaultQ.ToString(), 0)};
    FString Better;
    bGood &= TestTrue(TEXT("Two stored copies the held delivery cannot carry change it"),
        LDOpponentPolicy::SelectDelivery(Holder, C, true, true, Slot, Better) && Slot == 0 && FName(*Better) != DefaultQ
        && LDSkillCraft::Fits(ModeOf(Better), *Picky));
    bGood &= TestFalse(TEXT("No change without a swap allowance"), LDOpponentPolicy::SelectDelivery(Holder, C, true, false, Slot, Row));
    // One stored copy no learned skill can take is stuck: it is reason enough. One that another skill hosts is not.
    FLDOpponentSelf One = Holder;
    One.Cards = {Stored(1, Picky->Id)};
    bGood &= TestTrue(TEXT("One stuck copy changes the delivery"), LDOpponentPolicy::SelectDelivery(One, C, true, true, Slot, Row)
        && Slot == 0 && LDSkillCraft::Fits(ModeOf(Row), *Picky));
    const FName OtherHost = LDProgression::CraftedRow(Content, 1, ModeOf(Better));
    if (!OtherHost.IsNone())
    {
        FLDOpponentSelf Hosted = One;
        Hosted.Actives.Add(Active(*OtherHost.ToString(), 1));
        bGood &= TestFalse(TEXT("One copy another skill can take is no clear gain"),
            LDOpponentPolicy::SelectDelivery(Hosted, C, false, true, Slot, Row));
    }
    // A library of ground-only cards (none of the other deliveries carries them) moves a non-ground slot to ground.
    TArray<const FLDDemoCardDefinition*> GroundOnly;
    for (const FLDDemoCardDefinition& Card : Content.Cards)
    {
        if (Card.Form == ELDCardForm::Build && LDSkillCraft::Fits(ELDDemoTargetMode::GroundPoint, Card)
            && !LDSkillCraft::Fits(ELDDemoTargetMode::Unit, Card) && !LDSkillCraft::Fits(ELDDemoTargetMode::DirectionProjectile, Card)
            && !LDSkillCraft::Fits(ELDDemoTargetMode::Self, Card))
        { GroundOnly.Add(&Card); }
    }
    const FName TargetedQ = LDProgression::CraftedRow(Content, 0, ELDDemoTargetMode::Unit);
    const FName DirectionalE = LDProgression::CraftedRow(Content, 2, ELDDemoTargetMode::DirectionProjectile);
    if (GroundOnly.Num() >= 2 && !TargetedQ.IsNone() && !DirectionalE.IsNone())
    {
        FLDOpponentSelf Library;
        Library.Level = 5;
        Library.CardCapacity = 6;
        Library.Actives = {Active(*TargetedQ.ToString(), 0), Active(*DirectionalE.ToString(), 2)};
        Library.Cards = {Stored(1, GroundOnly[0]->Id), Stored(2, GroundOnly[1]->Id)};
        bGood &= TestTrue(TEXT("Ground-only cards in the library move a non-ground slot to ground"),
            LDOpponentPolicy::SelectDelivery(Library, C, false, true, Slot, Row) && (Slot == 0 || Slot == 2)
            && ModeOf(Row) == ELDDemoTargetMode::GroundPoint);
        bGood &= TestTrue(TEXT("A ground-only card without a host is still worth picking: a change would host it"),
            LDOpponentPolicy::SwapHostGain(Library, C, GroundOnly[0]->Id) >= 0.);
        FLDOpponentSelf Moved = Library;
        // The change made and both cards installed on the ground slot.
        Moved.Actives[Slot == 0 ? 0 : 1].DefinitionId = Row;
        Moved.Cards = {InstalledOn(1, GroundOnly[0]->Id, Row), InstalledOn(2, GroundOnly[1]->Id, Row)};
        bGood &= TestFalse(TEXT("and once one slot is ground, nothing changes back"), LDOpponentPolicy::SelectDelivery(Moved, C, false, true, Slot, Row)
            && ModeOf(Row) != ELDDemoTargetMode::GroundPoint);
    }
    else { AddWarning(TEXT("The catalog has fewer than two ground-only build cards; the library case is skipped.")); }
    // Cards already on the held skill that the better delivery cannot carry keep it.
    if (const FLDDemoCardDefinition* Held = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Card)
        { return Card.Form == ELDCardForm::Build && LDSkillCraft::Fits(DefaultRow->Target.Mode, Card) && !LDSkillCraft::Fits(ModeOf(Better), Card); }))
    {
        FLDOpponentSelf Kept = Holder;
        Kept.Cards = {InstalledOn(3, Held->Id, DefaultQ.ToString()), InstalledOn(4, Held->Id, DefaultQ.ToString()), Stored(1, Picky->Id),
            Stored(2, Picky->Id)};
        bGood &= TestFalse(TEXT("Installed cards another delivery cannot carry keep the held one"),
            LDOpponentPolicy::SelectDelivery(Kept, C, true, true, Slot, Row) && FName(*Row) == FName(*Better));
    }

    // The production build step: one change per rest window.
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, C, Frame)) { return false; }
    Frame.Public.Phase = ELDMatchPhase::Rest;
    Frame.Public.Timeline.Stage = ELDMatchStage::Rest;
    Frame.Public.Timeline.Step = ELDRestStep::Build;
    Frame.Public.Timeline.RestIndex = 1;
    Frame.Self.Level = 1;
    Frame.Self.OffersConsumed = 1;
    Frame.Self.Actives = Holder.Actives;
    Frame.Self.Cards = Holder.Cards;
    FLDOpponentPolicyState State;
    FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= TestTrue(TEXT("A rest window changes the delivery once"), Decision.Build.Kind == ELDOpponentBuildKind::SetDelivery
        && Decision.Build.Slot == 0 && FName(*Decision.Build.Option) != DefaultQ && State.DeliverySwapRest == 2);
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= TestTrue(TEXT("and not twice in the same rest window"), Decision.Build.Kind != ELDOpponentBuildKind::SetDelivery);

    // The intent becomes the player's command.
    FLDProgressionView Progression;
    Progression.bValid = true;
    FLDOpponentBuildIntent Set;
    Set.Kind = ELDOpponentBuildKind::SetDelivery;
    Set.Slot = 0;
    Set.Option = DefaultQ.ToString();
    FLDBuildCommand Command;
    FName Decoded;
    bGood &= TestTrue(TEXT("SetDelivery carries its slot and crafted row"),
        LDOpponentRequests::BuildCommand(Set, Progression, C, 7, Command, Error) && Command.Kind == ELDBuildCommandKind::SetDelivery
        && Command.Slot == 0 && Command.Option.Decode(Decoded) && Decoded == DefaultQ);
    Set.Slot = 3;
    bGood &= TestFalse(TEXT("A slot outside Q/W/E is refused"), LDOpponentRequests::BuildCommand(Set, Progression, C, 8, Command, Error));
    return bGood;
}

// Modular skill crafting: casts of the new payloads, generic over the composed terms (no ids): an area lands where the
// bodies stand, a bag blocks a line instead of landing on a body, a trap goes on the approach path, a crafted shield is
// spent on defence only, and a centre pull goes before the own area skill.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCraftedCastsTest, "Lockdown.Rules.DemoOpponentPolicy.CraftedCasts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCraftedCastsTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    Base.Self.Level = 1;
    Base.Self.CardCapacity = 6;
    const FLDDemoAbilityDefinition* GroundQ = CraftedHost(C, {ELDDemoTargetMode::GroundPoint}, 0);
    const FLDDemoAbilityDefinition* GroundW = CraftedHost(C, {ELDDemoTargetMode::GroundPoint}, 1);
    const FLDDemoAbilityDefinition* SelfQ = CraftedHost(C, {ELDDemoTargetMode::Self}, 0);
    if (!TestTrue(TEXT("The catalog has ground and self deliveries"), GroundQ && GroundW && SelfQ)) { return false; }
    // One crafted skill on Q with Card installed, engaged against Units[0].
    const auto Cast = [&](const FLDDemoAbilityDefinition& Host, const FLDDemoCardDefinition* Card, TArray<FLDOpponentUnit> Units,
        int64 HpP2 = -1)
    {
        auto Frame = Base;
        Frame.Self.Actives = {Active(*Host.Id, 0)};
        if (Card) { Frame.Self.Cards = {InstalledOn(1, Card->Id, Host.Id)}; }
        Frame.Self.Sources = {ReadySource(ELDOpponentSourceSlot::Q, Host.Id)};
        if (HpP2 >= 0) { Frame.Self.HpP2 = HpP2; }
        Frame.Units = MoveTemp(Units);
        FLDOpponentPolicyState State;
        return LDOpponentPolicy::EngageUnit(Frame, C, State, Frame.Units[0]);
    };
    const auto FindCard = [&C](const FLDDemoAbilityDefinition& Host, ELDDemoEffectOp Op, bool bCentre)
    {
        return FittingBuildCard(C, Host, [Op, bCentre](const FLDDemoCardDefinition& Row) { return HasOp(Row, Op, bCentre); });
    };
    bool bGood = true;
    FLDOpponentSelf Probe = Base.Self;
    Probe.Actives = {Active(*GroundQ->Id, 0)};
    const double Range = RangeOf(Probe, Probe.Actives[0], C);
    const double Gap = .6 * Range;

    if (const FLDDemoCardDefinition* Zone = FindCard(*GroundQ, ELDDemoEffectOp::Zone, false))
    {
        // Two contenders side by side: the area lands between them, not on the first one's foot.
        const FLDOpponentBodyIntent Body = Cast(*GroundQ, Zone, {Unit(2, ELDOpponentUnitKind::Contender, Gap, 0),
            Unit(3, ELDOpponentUnitKind::Contender, Gap, 60)});
        bGood &= TestTrue(TEXT("An area lands where the bodies stand"), Body.Kind == EBody::Activate && Body.Source == ELDOpponentSourceSlot::Q
            && FMath::IsNearlyEqual(Body.Point.Y, 30., 1.) && FMath::IsNearlyEqual(Body.Point.X, Gap, 1.));
    }
    else { AddWarning(TEXT("No zone build card fits a ground delivery.")); }

    if (const FLDDemoCardDefinition* Bag = FindCard(*GroundQ, ELDDemoEffectOp::Bag, false))
    {
        const FLDOpponentBodyIntent Body = Cast(*GroundQ, Bag, {Unit(2, ELDOpponentUnitKind::Contender, .5 * Range, 0)});
        bGood &= TestTrue(TEXT("A bag goes on the target's escape line, beyond it"), Body.Kind == EBody::Activate
            && Body.Point.X > .5 * Range + 1. && FMath::IsNearlyEqual(Body.Point.Y, 0., 1.));
        const FLDOpponentBodyIntent Shelter = Cast(*GroundQ, Bag, {Unit(2, ELDOpponentUnitKind::Contender, .5 * Range, 0)},
            Base.Self.MaxHpP2 / 5);
        bGood &= TestTrue(TEXT("A protecting AI puts the bag between itself and the chaser"), Shelter.Kind == EBody::Activate
            && Shelter.Point.X > 1. && Shelter.Point.X < .5 * Range - 1.);
    }
    else { AddWarning(TEXT("No bag build card fits a ground delivery.")); }

    if (const FLDDemoCardDefinition* Trap = FindCard(*GroundQ, ELDDemoEffectOp::ContactTrap, false))
    {
        const FLDOpponentBodyIntent Body = Cast(*GroundQ, Trap, {Unit(2, ELDOpponentUnitKind::Contender, Gap, 0)});
        bGood &= TestTrue(TEXT("A trap goes on the approach path"), Body.Kind == EBody::Activate
            && FMath::IsNearlyEqual(Body.Point.X, .5 * Gap, 1.));
    }
    else { AddWarning(TEXT("No trap build card fits a ground delivery.")); }

    if (const FLDDemoCardDefinition* Shield = FindCard(*SelfQ, ELDDemoEffectOp::Shield, false))
    {
        // A contender beyond the self area: the shield waits at full health and goes up at low health under threat.
        FLDOpponentSelf Self = Base.Self;
        Self.Actives = {Active(*SelfQ->Id, 0)};
        Self.Cards = {InstalledOn(1, Shield->Id, SelfQ->Id)};
        FLDOpponentActiveTerms Terms;
        FString Error;
        double AreaCm = 0;
        if (LDOpponentPolicy::EffectiveActive(Self, Self.Actives[0], C, Terms, Error))
        {
            for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
            {
                if (Effect.GetOp() == ELDDemoEffectOp::SelfArea && Effect.RadiusCm.Denominator > 0)
                { AreaCm = FMath::Max(AreaCm, double(Effect.RadiusCm.Numerator) / double(Effect.RadiusCm.Denominator)); }
            }
        }
        const TArray<FLDOpponentUnit> Far = {Unit(2, ELDOpponentUnitKind::Contender, AreaCm + 150., 0)};
        const auto CastsQ = [](const FLDOpponentBodyIntent& Body) { return Body.Kind == EBody::Activate && Body.Source == ELDOpponentSourceSlot::Q; };
        bGood &= TestFalse(TEXT("A crafted shield is not spent at full health"), CastsQ(Cast(*SelfQ, Shield, Far)));
        bGood &= TestTrue(TEXT("A crafted shield goes up at low health under threat"), CastsQ(Cast(*SelfQ, Shield, Far, Base.Self.MaxHpP2 / 5)));
    }
    else { AddWarning(TEXT("No shield build card fits a self delivery.")); }

    const FLDDemoCardDefinition* Pull = FindCard(*GroundW, ELDDemoEffectOp::Pull, true);
    // The area card must not pull itself (a zone card may also carry a centre pull, which would make Q the puller).
    const FLDDemoCardDefinition* Area = FittingBuildCard(C, *GroundQ, [](const FLDDemoCardDefinition& Row)
        { return HasOp(Row, ELDDemoEffectOp::Zone) && !HasOp(Row, ELDDemoEffectOp::Pull); });
    if (Pull && Area)
    {
        // The area on Q (first in the fixed order), the centre pull on W: the pull goes first.
        auto Frame = Base;
        Frame.Self.Actives = {Active(*GroundQ->Id, 0), Active(*GroundW->Id, 1)};
        Frame.Self.Cards = {InstalledOn(1, Area->Id, GroundQ->Id), InstalledOn(2, Pull->Id, GroundW->Id)};
        Frame.Self.Sources = {ReadySource(ELDOpponentSourceSlot::Q, GroundQ->Id), ReadySource(ELDOpponentSourceSlot::W, GroundW->Id)};
        const double Both = .5 * FMath::Min(Range, RangeOf(Frame.Self, Frame.Self.Actives[1], C));
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Both, 0)};
        FLDOpponentPolicyState State;
        const FLDOpponentBodyIntent Body = LDOpponentPolicy::EngageUnit(Frame, C, State, Frame.Units[0]);
        bGood &= TestTrue(TEXT("A centre pull goes before the own area skill"), Body.Kind == EBody::Activate && Body.Source == ELDOpponentSourceSlot::W);
    }
    else { AddWarning(TEXT("No centre pull or zone build card fits a ground delivery.")); }
    return bGood;
}

#endif
