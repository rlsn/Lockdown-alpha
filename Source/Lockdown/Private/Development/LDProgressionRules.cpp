#include "Development/LDProgressionRules.h"
#include "Combat/LDSkillCraft.h"
#include "Framework/LDPacingTypes.h"

#include "Combat/LDCombatTypes.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Hash/CityHash.h"

namespace
{
bool ProgressionCheckedAdd(int64 A, int64 B, int64& Out)
{
    if ((B > 0 && A > MAX_int64 - B) || (B < 0 && A < MIN_int64 - B))
    {
        return false;
    }
    Out = A + B;
    return true;
}

bool ProgressionCheckedMul(int64 A, int64 B, int64& Out)
{
    if (A < 0 || B < 0 || (B != 0 && A > MAX_int64 / B))
    {
        return false;
    }
    Out = A * B;
    return true;
}

uint64 ProgressionSplitMix64(uint64& State)
{
    uint64 Z = (State += 0x9E3779B97F4A7C15ull);
    Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ull;
    Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBull;
    return Z ^ (Z >> 31);
}

bool ProgressionValidTable(const FLDDemoProgressionDefinition& P)
{
    if (P.MaxLevel < 2 || P.MaxLevel > MAX_uint8 || P.XPThresholds.Num() != P.MaxLevel || P.XPThresholds[0] != P.XPStart
        || P.XPStart != 0 || P.ActiveOfferLevels.Num() >= MAX_uint8)
    {
        return false;
    }
    for (int32 Index = 1; Index < P.XPThresholds.Num(); ++Index)
    {
        if (P.XPThresholds[Index] <= P.XPThresholds[Index - 1])
        {
            return false;
        }
    }
    // Every extra active opportunity is earned by reaching a later level, each level at most once.
    for (int32 Index = 0; Index < P.ActiveOfferLevels.Num(); ++Index)
    {
        const int32 Level = P.ActiveOfferLevels[Index];
        if (Level < 2 || Level > P.MaxLevel || (Index > 0 && Level <= P.ActiveOfferLevels[Index - 1]))
        {
            return false;
        }
    }
    return true;
}

bool ProgressionIdLess(FName A, FName B)
{
    return A.ToString().Compare(B.ToString(), ESearchCase::CaseSensitive) < 0;
}

const FLDDemoAbilityDefinition* ProgressionFindAbility(const FLDDemoContentDefinitions& Content, FName Id)
{
    return Content.Abilities.FindByPredicate([&](const FLDDemoAbilityDefinition& Row) { return FName(*Row.Id) == Id; });
}

const FLDDemoCardDefinition* ProgressionFindCard(const FLDDemoContentDefinitions& Content, FName Id)
{
    return Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Row) { return FName(*Row.Id) == Id; });
}

// Modular skill crafting: whether the crafted skill Active of Build can still be released from a full bar, from its
// compiled cost (LDSkillCraft::Castable over every card installed on it, copies repeated). The one gate of every install on
// a crafted host, every delivery swap and ValidateBuild. Not a crafted skill: true. An unknown card definition: false.
bool ProgressionCraftedCastable(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Active)
{
    const FLDDemoAbilityDefinition* Host = ProgressionFindAbility(Content, Active);
    if (!Host || !Host->bCrafted) { return true; }
    TArray<const FLDDemoCardDefinition*> Cards;
    for (const FLDCardInstance& Card : Build.Cards)
    {
        if (Card.Target.Kind != ELDCardTargetKind::Skill || Card.Target.Active != Active) { continue; }
        const FLDDemoCardDefinition* Held = ProgressionFindCard(Content, Card.Id);
        if (!Held) { return false; }
        Cards.Add(Held);
    }
    int64 CostP2 = 0;
    return LDSkillCraft::Castable(Host->Values, Cards, Content.Parameters.Momentum.MaxP2, CostP2);
}

void ProgressionSortBuild(FLDGrowthBuild& Build)
{
    Build.Actives.Sort([](const FLDLearnedActive& A, const FLDLearnedActive& B) { return A.Slot < B.Slot; });
    Build.PendingBlueprints.Sort([](FName A, FName B) { return ProgressionIdLess(A, B); });
    Build.Cards.Sort([](const FLDCardInstance& A, const FLDCardInstance& B) { return A.Serial < B.Serial; });
}

// The current offer, when OfferId names it.
const FLDCardOfferState* ProgressionCurrentCardOffer(const FLDProgressionState& Progression, const FGuid& OfferId)
{
    return Progression.CardOffer.IsSet() && Progression.CardOffer->OfferId == OfferId && OfferId.IsValid()
        ? &Progression.CardOffer.GetValue() : nullptr;
}

// The current offer resolves: the queue head is consumed.
void ProgressionResolveCardOffer(FLDProgressionState& Progression)
{
    Progression.CardOffer.Reset();
    Progression.CardQueue.RemoveAt(0);
}

}

const FLDLearnedActive* FLDGrowthBuild::FindActive(FName Id) const
{
    return Actives.FindByPredicate([&](const FLDLearnedActive& Active) { return Active.Id == Id; });
}

int32 FLDGrowthBuild::ActiveInSlot(uint8 Slot) const
{
    return Actives.IndexOfByPredicate([&](const FLDLearnedActive& Active) { return Active.Slot == Slot; });
}

bool FLDGrowthBuild::HasBlueprint(FName Id) const
{
    return PendingBlueprints.Contains(Id);
}

const FLDCardInstance* FLDGrowthBuild::FindCard(uint16 Serial) const
{
    return Cards.FindByPredicate([Serial](const FLDCardInstance& Card) { return Card.Serial == Serial; });
}

FLDCardInstance* FLDGrowthBuild::FindCard(uint16 Serial)
{
    return Cards.FindByPredicate([Serial](const FLDCardInstance& Card) { return Card.Serial == Serial; });
}

bool FLDGrowthBuild::SpentPoints(int64& Out) const
{
    Out = 0;
    for (const int32 Count : StatPoints)
    {
        if (Count < 0 || !ProgressionCheckedAdd(Out, Count, Out))
        {
            Out = 0;
            return false;
        }
    }
    return true;
}

ELDGrowthReason LDProgression::LevelForXP(const FLDDemoProgressionDefinition& Progression, int64 XP, uint8& OutLevel)
{
    OutLevel = 0;
    if (!ProgressionValidTable(Progression) || XP < 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    uint8 Level = 1;
    for (int32 Index = 1; Index < Progression.XPThresholds.Num(); ++Index)
    {
        if (XP < Progression.XPThresholds[Index])
        {
            break;
        }
        Level = uint8(Index + 1);
    }
    OutLevel = Level;
    return ELDGrowthReason::None;
}

uint8 LDProgression::ActiveOpportunitiesAt(const FLDDemoProgressionDefinition& Progression, uint8 Level)
{
    uint8 Earned = 1;
    for (const int32 OfferLevel : Progression.ActiveOfferLevels)
    {
        Earned += OfferLevel <= Level ? 1 : 0;
    }
    return Earned;
}

ELDGrowthReason LDProgression::PlanExperience(const FLDDemoProgressionDefinition& Progression, int64 CurrentXP,
    uint8 CurrentLevel, uint8 LevelActiveEarned, int64 Grant, FExperienceChange& Out)
{
    Out = FExperienceChange();
    if (Grant < 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    uint8 Before = 0;
    if (const ELDGrowthReason Reason = LevelForXP(Progression, CurrentXP, Before); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Before != CurrentLevel || LevelActiveEarned != ActiveOpportunitiesAt(Progression, Before))
    {
        return ELDGrowthReason::DataInvalid;
    }
    int64 NewXP = 0;
    if (!ProgressionCheckedAdd(CurrentXP, Grant, NewXP))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    uint8 After = 0;
    if (const ELDGrowthReason Reason = LevelForXP(Progression, NewXP, After); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    Out.NewXP = NewXP;
    Out.LevelBefore = Before;
    Out.LevelAfter = After;
    Out.ActiveEarnedAfter = ActiveOpportunitiesAt(Progression, After);
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ContenderKillReward(const FLDDemoContentParameters& Parameters, uint8 MaxLevel,
    uint8 VictimLevel, FRewardAmounts& Out)
{
    Out = FRewardAmounts();
    if (VictimLevel < 1 || VictimLevel > MaxLevel)
    {
        return ELDGrowthReason::DataInvalid;
    }
    const int64 Steps = VictimLevel - 1;
    int64 XPStep = 0;
    if (!ProgressionCheckedMul(Parameters.PlayerXPPerLevel, Steps, XPStep)
        || !ProgressionCheckedAdd(Parameters.PlayerXPBase, XPStep, Out.XP))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    return Out.XP >= 0 ? ELDGrowthReason::None : ELDGrowthReason::DataInvalid;
}

ELDGrowthReason LDProgression::LevelGapXP(const FLDDemoContentParameters& Parameters, int64 BaseXP, uint8 KillerLevel,
    uint8 VictimLevel, int64& Out)
{
    Out = 0;
    if (BaseXP < 0 || KillerLevel < 1 || VictimLevel < 1 || Parameters.LevelGapXPStepBp < 0 || Parameters.LevelGapXPStepBp > 10000
        || Parameters.LevelGapXPMinBp < 1 || Parameters.LevelGapXPMinBp > 10000 || Parameters.LevelGapXPMaxBp < 10000)
    {
        return ELDGrowthReason::DataInvalid;
    }
    const int64 Gap = int64(KillerLevel) - int64(VictimLevel);
    const int64 Bp = FMath::Clamp<int64>(10000 - Parameters.LevelGapXPStepBp * Gap, Parameters.LevelGapXPMinBp, Parameters.LevelGapXPMaxBp);
    int64 Scaled = 0;
    if (!ProgressionCheckedMul(BaseXP, Bp, Scaled))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    Out = Scaled / 10000;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::MonsterKillReward(const FLDDemoContentSnapshot& Catalog, FName MonsterId, uint8 Stage,
    FRewardAmounts& Out)
{
    Out = FRewardAmounts();
    const FLDDemoMonsterDefinition* Monster = Catalog.Get().Monsters.FindByPredicate(
        [&](const FLDDemoMonsterDefinition& Row) { return FName(*Row.Id) == MonsterId; });
    int64 XP = 0;
    if (!Monster || Monster->RewardXP < 0 || (Monster->Tier == ELDDemoCampTier::Boss && Stage != 0)
        || !LDCampGrowth::RewardXP(Catalog.Get().Parameters, *Monster, Stage, XP))
    {
        return ELDGrowthReason::DataInvalid;
    }
    Out.XP = XP;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::EarnedPoints(const FLDDemoContentDefinitions& Content, uint8 Level, int64 XP, int64& Out)
{
    Out = 0;
    const FLDDemoContentParameters& P = Content.Parameters;
    const FLDDemoProgressionDefinition& Progression = Content.Progression;
    uint8 XPLevel = 0;
    if (const ELDGrowthReason Reason = LevelForXP(Progression, XP, XPLevel); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (XPLevel != Level || P.OpeningPoints < 0 || P.PointsPerLevel < 0 || P.MaxLevelPoints < 0 || P.MaxLevelPointsXP <= 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    int64 Earned = 0, Grants = 0, Extra = 0;
    if (!ProgressionCheckedMul(P.PointsPerLevel, int64(Level) - 1, Earned) || !ProgressionCheckedAdd(Earned, P.OpeningPoints, Earned))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    if (int32(Level) == Progression.MaxLevel)
    {
        // Every full MaxLevelPointsXP past the top threshold grants MaxLevelPoints more; XP keeps accumulating.
        Grants = (XP - Progression.XPThresholds[Progression.MaxLevel - 1]) / P.MaxLevelPointsXP;
        if (!ProgressionCheckedMul(P.MaxLevelPoints, Grants, Extra) || !ProgressionCheckedAdd(Earned, Extra, Earned))
        {
            return ELDGrowthReason::ArithmeticOverflow;
        }
    }
    Out = Earned;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::UnspentPoints(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int64 XP,
    int64& Out)
{
    Out = 0;
    int64 Earned = 0, Spent = 0;
    if (const ELDGrowthReason Reason = EarnedPoints(Content, Build.Level, XP, Earned); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Build.StatPoints.Num() != Content.Stats.Num() || !Build.SpentPoints(Spent) || Build.AwardedPoints < 0
        || Build.ShopSpentPoints < 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    // Spec §3.13: what the shop took stays spent.
    if (!ProgressionCheckedAdd(Spent, Build.ShopSpentPoints, Spent))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    // #198 session D: PK participation, winner and betting points and the offer skips add to the earned ones.
    if (!ProgressionCheckedAdd(Earned, Build.AwardedPoints, Earned))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    // Points are only ever allocated out of the unspent ones, so a deficit is a broken authority record.
    if (Spent > Earned)
    {
        return ELDGrowthReason::AuthorityFault;
    }
    Out = Earned - Spent;
    return ELDGrowthReason::None;
}

FLDGrowthBuild LDProgression::StartBuild(const FLDDemoContentDefinitions& Content)
{
    FLDGrowthBuild Build;
    Build.Level = 1;
    Build.StatPoints.Init(0, Content.Stats.Num());
    Build.Revision = 1;
    return Build;
}

void LDProgression::NormalizeBuild(FLDGrowthBuild& Build)
{
    ProgressionSortBuild(Build);
}

ELDGrowthReason LDProgression::ValidateBuild(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build)
{
    int64 Spent = 0;
    if (Content.Progression.ActiveSlots != 3 || Build.StatPoints.Num() != Content.Stats.Num() || !Build.SpentPoints(Spent)
        || Build.BoughtBuildCards < 0 || Build.BoughtBuildCards > Content.Parameters.Shop.SkillPointMaxPerMatch
        || Build.BoughtMedals < 0 || Build.BoughtMedals > Content.Parameters.Shop.MedalMaxPerMatch
        || Build.AwardedPoints < 0 || Build.ShopSpentPoints < 0 || Build.DevSkillPoints < 0
        || Build.Actives.Num() > Content.Progression.ActiveSlots)
    {
        return ELDGrowthReason::DataInvalid;
    }
    for (int32 Index = 0; Index < Build.Actives.Num(); ++Index)
    {
        const FLDLearnedActive& Active = Build.Actives[Index];
        const FLDDemoAbilityDefinition* Ability = ProgressionFindAbility(Content, Active.Id);
        if (Active.Slot >= Content.Progression.ActiveSlots || !Ability
            || (Ability->bCrafted && CraftedSlot(*Ability) != int32(Active.Slot))
            || (Active.Branch != ELDSkillBranch::None && !Ability->FindBranch(Active.Branch))
            || (Index > 0 && Build.Actives[Index - 1].Slot >= Active.Slot)
            || Build.Actives.ContainsByPredicate([&Active](const FLDLearnedActive& Other) { return &Other != &Active && Other.Id == Active.Id; }))
        {
            return ELDGrowthReason::DataInvalid;
        }
    }
    if (SkillPoints(Content, Build) < 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    for (int32 Index = 0; Index < Build.PendingBlueprints.Num(); ++Index)
    {
        const FName Id = Build.PendingBlueprints[Index];
        const FLDDemoAbilityDefinition* Ability = ProgressionFindAbility(Content, Id);
        if (!Ability || Ability->bCrafted || Build.FindActive(Id)
            || (Index > 0 && !ProgressionIdLess(Build.PendingBlueprints[Index - 1], Id)))
        {
            return ELDGrowthReason::DataInvalid;
        }
    }
    // Spec §6.1: distinct serials below NextCardSerial in ascending order, known definitions, legal installs within capacity.
    const uint8 MaxMedalTier = uint8(FMath::Clamp(Content.Parameters.Medal.MaxTier, 1, 3));
    for (int32 Index = 0; Index < Build.Cards.Num(); ++Index)
    {
        const FLDCardInstance& Card = Build.Cards[Index];
        const bool bInstalledMedal = Card.IsInstalled() && IsMedal(Content, Card.Id);
        if (Card.Serial == 0 || Card.Serial >= Build.NextCardSerial || (Index > 0 && Build.Cards[Index - 1].Serial >= Card.Serial)
            || !ProgressionFindCard(Content, Card.Id)
            || Card.Tier < 1 || (bInstalledMedal ? Card.Tier > MaxMedalTier : Card.Tier != 1)
            || (Card.IsInstalled() && CardTargetReason(Content, Build, Card.Id, Card.Target) != ELDGrowthReason::None)
            || (!Card.IsInstalled() && !Card.Target.IsEmpty()))
        {
            return ELDGrowthReason::DataInvalid;
        }
    }
    if (InstalledCards(Content, Build) > CardCapacity(Content.Parameters, Build.Level))
    {
        return ELDGrowthReason::DataInvalid;
    }
    // One medal per element slot.
    for (const FLDCardInstance& Card : Build.Cards)
    {
        if (Card.IsInstalled() && IsMedal(Content, Card.Id) && MedalOn(Content, Build, Card.Target, Card.Serial))
        {
            return ELDGrowthReason::DataInvalid;
        }
    }
    // Every crafted skill stays castable.
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        if (!ProgressionCraftedCastable(Content, Build, Active.Id)) { return ELDGrowthReason::DataInvalid; }
    }
    if (!Build.FinalMod.IsEmpty() && !Content.FinalMods.ContainsByPredicate(
        [&Build](const FLDDemoFinalModDefinition& Row) { return FName(*Row.Id) == Build.FinalMod.DefinitionId; }))
    {
        return ELDGrowthReason::DataInvalid;
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::EligibleActives(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    uint8 Ordinal, TArray<FName>& Out)
{
    Out.Reset();
    if (Ordinal == 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Build); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    for (const FLDDemoAbilityDefinition& Ability : Content.Abilities)
    {
        const FName Id(*Ability.Id);
        // A crafted delivery is placed by SetDelivery, never offered.
        if (Ability.bCrafted || (Ordinal == 1 && !Ability.Opening) || Build.FindActive(Id) || Build.HasBlueprint(Id))
        {
            continue;
        }
        Out.Add(Id);
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::DrawActiveOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    uint8 Ordinal, uint64 Seed, TArray<FName>& Out)
{
    Out.Reset();
    TArray<FName> Remaining;
    if (const ELDGrowthReason Reason = EligibleActives(Content, Build, Ordinal, Remaining); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const auto Ability = [&Content](FName Id) { return ProgressionFindAbility(Content, Id); };
    const auto Scales = [](const FLDDemoAbilityDefinition& Row, bool bAD)
    {
        return Row.Values.Effects.ContainsByPredicate([bAD](const FLDDemoEffectDefinition& Effect)
            { return (bAD ? Effect.ADRatioBp : Effect.APRatioBp) > 0; });
    };
    // A later offer leans twice toward the side the build invests in (strength: attack damage; brains: ability power).
    const int32 Strength = Content.StatDesignIndex(TEXT("stat_strength")), Brains = Content.StatDesignIndex(TEXT("stat_brains"));
    const int32 StrengthPoints = Build.StatPoints.IsValidIndex(Strength) ? Build.StatPoints[Strength] : 0;
    const int32 BrainsPoints = Build.StatPoints.IsValidIndex(Brains) ? Build.StatPoints[Brains] : 0;
    const auto Weight = [&](FName Id) -> int64
    {
        const FLDDemoAbilityDefinition* Row = Ability(Id);
        if (!Row || Ordinal == 1 || StrengthPoints == BrainsPoints) { return 1; }
        return Scales(*Row, StrengthPoints > BrainsPoints) ? 2 : 1;
    };
    uint64 State = Seed;
    const auto PickFrom = [&](const TFunctionRef<bool(const FLDDemoAbilityDefinition&)>& Fits)
    {
        int64 Total = 0;
        for (FName Id : Remaining) { const FLDDemoAbilityDefinition* Row = Ability(Id); Total += Row && Fits(*Row) ? Weight(Id) : 0; }
        if (Total <= 0) { return; }
        int64 Roll = int64(ProgressionSplitMix64(State) % uint64(Total));
        for (int32 Index = 0; Index < Remaining.Num(); ++Index)
        {
            const FLDDemoAbilityDefinition* Row = Ability(Remaining[Index]);
            const int64 Here = Row && Fits(*Row) ? Weight(Remaining[Index]) : 0;
            if (Roll < Here) { Out.Add(Remaining[Index]); Remaining.RemoveAt(Index); return; }
            Roll -= Here;
        }
    };
    // The opening offer draws one melee brawl (a single-target or self attack-damage skill), one ranged, area or spell skill
    // and one mobility or control skill, so every opening fits some build; a bucket with nothing left is filled from the rest.
    if (Ordinal == 1)
    {
        const auto ScalesAD = [](const FLDDemoAbilityDefinition& Row)
            { return Row.Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.ADRatioBp > 0; }); };
        PickFrom([&ScalesAD](const FLDDemoAbilityDefinition& Row)
            { return (Row.HitType == ELDDemoHitType::Targeted || Row.HitType == ELDDemoHitType::Self) && ScalesAD(Row); });
        PickFrom([&ScalesAD](const FLDDemoAbilityDefinition& Row)
            { return Row.HitType == ELDDemoHitType::Projectile || Row.HitType == ELDDemoHitType::Area
                || (Row.HitType == ELDDemoHitType::Targeted && !ScalesAD(Row)); });
        PickFrom([](const FLDDemoAbilityDefinition& Row)
            { return Row.HitType == ELDDemoHitType::Dash
                || Row.Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.HasControl(); }); });
    }
    while (Out.Num() < 3 && !Remaining.IsEmpty())
    {
        const int32 Before = Out.Num();
        PickFrom([](const FLDDemoAbilityDefinition&) { return true; });
        if (Out.Num() == Before) { break; }
    }
    return ELDGrowthReason::None;
}

uint64 LDProgression::OfferSeed(const FGuid& MatchSecret, const FGuid& Contender, uint8 Ordinal)
{
    uint32 Words[9] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, Ordinal};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

bool LDProgression::IsRestWindow(const FBuildContext& Context)
{
    return Context.Stage == EMatchStage::Rest;
}

LDProgression::EMatchStage LDProgression::StageForPublic(ELDMatchPhase Phase, const FLDTimelineView& Timeline)
{
    switch (Phase)
    {
    case ELDMatchPhase::Rest: return LDMatchTimeline::IsRestBuildOpen(Timeline) ? EMatchStage::Rest : EMatchStage::RestLocked;
    case ELDMatchPhase::Development:
    case ELDMatchPhase::CaptureOpen: return EMatchStage::Live;
    default: return EMatchStage::Closed;
    }
}

ELDGrowthReason LDProgression::LearnGate(const FBuildContext& Context)
{
    if (!LDGrowthWire::IsBuildLifePhase(Context.LifePhase))
    {
        return ELDGrowthReason::LifePhaseChanged;
    }
    // #222 (2026-11-12, "all the time 可以学新技能和加点 all the time"): learning is open on the field, in every rest step
    // (PK included) and in the death wait alike; there is no build safe window and no build lock any more.
    return Context.Stage == EMatchStage::Closed ? ELDGrowthReason::PhaseClosed : ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::CommandGate(ELDBuildCommandKind Kind, const FBuildContext& Context)
{
    if (!LDGrowthWire::IsBuildLifePhase(Context.LifePhase))
    {
        return ELDGrowthReason::LifePhaseChanged;
    }
    switch (Kind)
    {
    case ELDBuildCommandKind::ActiveChoice:
    case ELDBuildCommandKind::SkipActiveOffer:
    case ELDBuildCommandKind::LearnBlueprint:
    case ELDBuildCommandKind::AllocatePoints:
    case ELDBuildCommandKind::Respec:
    case ELDBuildCommandKind::ReplaceActive:
    case ELDBuildCommandKind::ForgetActive:
    case ELDBuildCommandKind::FinalMod:
    case ELDBuildCommandKind::RankUpSkill:
    case ELDBuildCommandKind::PickCard:
    case ELDBuildCommandKind::SkipCards:
    case ELDBuildCommandKind::RerollCards:
    case ELDBuildCommandKind::InstallCard:
    case ELDBuildCommandKind::UninstallCard:
    case ELDBuildCommandKind::ShopBuy:
    case ELDBuildCommandKind::ShopRefresh:
    case ELDBuildCommandKind::SellBlueprint:
    case ELDBuildCommandKind::SetDelivery:
        break;
    default:
        return ELDGrowthReason::InvalidRequest;
    }
    if (Context.Stage == EMatchStage::Closed)
    {
        return ELDGrowthReason::PhaseClosed;
    }
    const bool bRest = IsRestWindow(Context);
    const bool bDead = Context.LifePhase == ELDLifePhase::Dead;
    switch (Kind)
    {
    // #222: the own build commands are open in every stage of a running match, alive or dead, in combat and in a PK; the
    // server still checks the resources, slots and structure of each one.
    case ELDBuildCommandKind::ActiveChoice:
    case ELDBuildCommandKind::SkipActiveOffer:
    case ELDBuildCommandKind::LearnBlueprint:
    case ELDBuildCommandKind::AllocatePoints:
    // A pending blueprint replaces a learned skill or is sold whenever it could be learned.
    case ELDBuildCommandKind::ReplaceActive:
    case ELDBuildCommandKind::SellBlueprint:
    // A slot's crafted delivery is put or changed whenever a blueprint could be learned.
    case ELDBuildCommandKind::SetDelivery:
    // Spec §6.1/§6.4: the card commands are open whenever the build is.
    case ELDBuildCommandKind::PickCard:
    case ELDBuildCommandKind::SkipCards:
    case ELDBuildCommandKind::RerollCards:
    case ELDBuildCommandKind::InstallCard:
    case ELDBuildCommandKind::UninstallCard:
        return ELDGrowthReason::None;
    // Skill points and rank-ups are retired.
    case ELDBuildCommandKind::RankUpSkill:
        return ELDGrowthReason::SkillRanksRetired;
    // The rest shop (spec §3.13) and the rest rebuilds (respec, replace, forget) keep the rest build window (the build and
    // payout steps) and a living body.
    case ELDBuildCommandKind::ShopBuy:
    case ELDBuildCommandKind::ShopRefresh:
    case ELDBuildCommandKind::Respec:
        return Context.Stage == EMatchStage::RestLocked ? ELDGrowthReason::BuildLocked
            : !bRest ? ELDGrowthReason::NotRestWindow : bDead ? ELDGrowthReason::Dead : ELDGrowthReason::None;
    case ELDBuildCommandKind::ForgetActive:
        return Context.Stage == EMatchStage::RestLocked ? ELDGrowthReason::BuildLocked
            : !bRest ? ELDGrowthReason::ReplacementNotAllowed : bDead ? ELDGrowthReason::Dead : ELDGrowthReason::None;
    // Phase 9: the final mod is taken in the final rest's build window (or its payout), with a living body.
    case ELDBuildCommandKind::FinalMod:
        return Context.Stage == EMatchStage::RestLocked ? ELDGrowthReason::BuildLocked
            : !bRest ? ELDGrowthReason::NotRestWindow : bDead ? ELDGrowthReason::Dead : ELDGrowthReason::None;
    default:
        return ELDGrowthReason::InvalidRequest;
    }
}

bool LDProgression::PickLearnSlot(const FLDGrowthBuild& Build, uint8 Preferred, uint8& OutSlot)
{
    OutSlot = 0;
    if (Preferred < 3 && Build.ActiveInSlot(Preferred) == INDEX_NONE)
    {
        OutSlot = Preferred;
        return true;
    }
    for (uint8 Slot = 0; Slot < 3; ++Slot)
    {
        if (Build.ActiveInSlot(Slot) == INDEX_NONE)
        {
            OutSlot = Slot;
            return true;
        }
    }
    return false;
}

namespace
{
ELDGrowthReason ProgressionUnpackFusedMedal(FLDGrowthBuild& Build, int32 CardIndex, TArray<uint16>* OutReturned)
{
    if (!Build.Cards.IsValidIndex(CardIndex) || Build.Cards[CardIndex].Tier <= 1)
    {
        return ELDGrowthReason::None;
    }
    const uint8 ExtraCopies = Build.Cards[CardIndex].Tier - 1;
    const FName MedalId = Build.Cards[CardIndex].Id;
    const uint16 OfferOrdinal = Build.Cards[CardIndex].OfferOrdinal;
    if (int32(Build.NextCardSerial) + int32(ExtraCopies) > MAX_uint16)
    {
        return ELDGrowthReason::CapacityExceeded;
    }
    Build.Cards[CardIndex].Tier = 1;
    for (uint8 Copy = 0; Copy < ExtraCopies; ++Copy)
    {
        FLDCardInstance& Restored = Build.Cards.AddDefaulted_GetRef();
        Restored.Serial = Build.NextCardSerial++;
        Restored.Id = MedalId;
        Restored.OfferOrdinal = OfferOrdinal;
        Restored.Tier = 1;
        if (OutReturned) { OutReturned->Add(Restored.Serial); }
    }
    return ELDGrowthReason::None;
}

void ProgressionTransferOrReclaimAttachments(const FLDDemoContentDefinitions& Content, FLDGrowthBuild& Build,
    FName OldActive, FName NewActive, TArray<uint16>& OutReclaimed)
{
    OutReclaimed.Reset();
    if (OldActive.IsNone() || NewActive.IsNone())
    {
        return;
    }
    const int32 InitialCount = Build.Cards.Num();
    for (int32 Index = 0; Index < InitialCount; ++Index)
    {
        FLDCardInstance& Card = Build.Cards[Index];
        if (Card.Target.Kind == ELDCardTargetKind::Skill && Card.Target.Active == OldActive)
        {
            FLDCardTarget Candidate = Card.Target;
            Candidate.Active = NewActive;
            if (LDProgression::CardTargetReason(Content, Build, Card.Id, Candidate) == ELDGrowthReason::None
                && (!LDProgression::IsMedal(Content, Card.Id) || !LDProgression::MedalOn(Content, Build, Candidate, Card.Serial)))
            {
                Card.Target = Candidate;
            }
            else
            {
                Card.Target = FLDCardTarget();
                OutReclaimed.Add(Card.Serial);
                ProgressionUnpackFusedMedal(Build, Index, &OutReclaimed);
            }
        }
    }
}
}

ELDGrowthReason LDProgression::ApplyActiveChoice(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    FName Option, bool bLearnIfPossible, uint8 PreferredSlot, const FBuildContext& Context, FLDGrowthBuild& Out,
    FChoiceOutcome& Outcome, FName* OutForgotten, TArray<uint16>* OutReclaimed)
{
    Out = Current;
    Outcome = FChoiceOutcome();
    if (OutForgotten) { *OutForgotten = NAME_None; }
    if (OutReclaimed) { OutReclaimed->Reset(); }
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (PreferredSlot != FLDBuildCommand::AnySlot && (PreferredSlot >= 3 || !bLearnIfPossible))
    {
        return ELDGrowthReason::InvalidRequest;
    }
    if (!ProgressionFindAbility(Content, Option) || Current.FindActive(Option) || Current.HasBlueprint(Option))
    {
        return ELDGrowthReason::InvalidOption;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::ActiveChoice, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (bLearnIfPossible)
    {
        uint8 Slot = 0;
        if (PickLearnSlot(Current, PreferredSlot, Slot))
        {
            Out.Actives.Add({Option, Slot});
            ProgressionSortBuild(Out);
            Outcome.Result = ELDBuildChoiceResult::Learned;
            Outcome.Slot = Slot;
            return ELDGrowthReason::None;
        }
        // Full 3-slot bar with an explicit target slot replaces that slot in-place (refunding its skill-rank points and
        // keeping compatible skill cards); AnySlot keeps storing as a pending blueprint.
        if (PreferredSlot < 3 && Context.LifePhase == ELDLifePhase::Alive)
        {
            const int32 ReplaceIdx = Current.ActiveInSlot(PreferredSlot);
            if (ReplaceIdx != INDEX_NONE)
            {
                const FName Forgotten = Current.Actives[ReplaceIdx].Id;
                Out.Actives.RemoveAt(ReplaceIdx);
                Out.Actives.Add({Option, PreferredSlot});
                ProgressionSortBuild(Out);
                TArray<uint16> LocalReclaimed;
                ProgressionTransferOrReclaimAttachments(Content, Out, Forgotten, Option, LocalReclaimed);
                if (OutForgotten) { *OutForgotten = Forgotten; }
                if (OutReclaimed) { *OutReclaimed = MoveTemp(LocalReclaimed); }
                Outcome.Result = ELDBuildChoiceResult::Learned;
                Outcome.Slot = PreferredSlot;
                return ELDGrowthReason::None;
            }
        }
        Outcome.StoredReason = ELDGrowthReason::NoEmptySlot;
    }
    Out.PendingBlueprints.Add(Option);
    ProgressionSortBuild(Out);
    Outcome.Result = ELDBuildChoiceResult::StoredAsBlueprint;
    return ELDGrowthReason::None;
}

namespace
{
// Spec §6.4: an offer skip pays stat points, awarded like the PK points.
ELDGrowthReason ProgressionAwardPoints(FLDGrowthBuild& Build, int64 Points)
{
    if (Points <= 0 || Build.AwardedPoints < 0) { return ELDGrowthReason::DataInvalid; }
    if (Build.AwardedPoints > MAX_int64 - Points) { return ELDGrowthReason::ArithmeticOverflow; }
    Build.AwardedPoints += Points;
    return ELDGrowthReason::None;
}
}

ELDGrowthReason LDProgression::ApplySkipActiveOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FBuildContext& Context, FLDGrowthBuild& Out, int64& OutPoints, FChoiceOutcome* OutPlaced, FName* OutPlacedId)
{
    Out = Current;
    OutPoints = 0;
    if (OutPlaced) { *OutPlaced = FChoiceOutcome(); }
    if (OutPlacedId) { *OutPlacedId = NAME_None; }
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None) { return Reason; }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::SkipActiveOffer, Context); Reason != ELDGrowthReason::None)
    { return Reason; }
    const int64 Points = Content.Parameters.ActiveSkipPoints;
    if (const ELDGrowthReason Reason = ProgressionAwardPoints(Out, Points); Reason != ELDGrowthReason::None)
    {
        Out = Current;
        return Reason;
    }
    OutPoints = Points;
    // The skipped opportunity's slot still gets a skill: the lowest empty unlocked slot takes its default delivery.
    for (uint8 Slot = 0; Slot < UnlockedSlots(Content, Current); ++Slot)
    {
        if (Current.ActiveInSlot(Slot) != INDEX_NONE) { continue; }
        const FName Default = DefaultDelivery(Content, Slot);
        if (Default.IsNone()) { Out = Current; OutPoints = 0; return ELDGrowthReason::DataInvalid; }
        Out.Actives.Add({Default, Slot});
        ProgressionSortBuild(Out);
        if (OutPlaced) { OutPlaced->Result = ELDBuildChoiceResult::Learned; OutPlaced->Slot = Slot; }
        if (OutPlacedId) { *OutPlacedId = Default; }
        break;
    }
    return ELDGrowthReason::None;
}

int32 LDProgression::CraftedSlot(const FLDDemoAbilityDefinition& Ability)
{
    if (!Ability.bCrafted) { return INDEX_NONE; }
    switch (Ability.GetNativeId())
    {
    case ELDDemoAbilityId::CraftQGround: case ELDDemoAbilityId::CraftQDirectional:
    case ELDDemoAbilityId::CraftQTargeted: case ELDDemoAbilityId::CraftQSelf: return 0;
    case ELDDemoAbilityId::CraftWGround: case ELDDemoAbilityId::CraftWDirectional:
    case ELDDemoAbilityId::CraftWTargeted: case ELDDemoAbilityId::CraftWSelf: return 1;
    case ELDDemoAbilityId::CraftEGround: case ELDDemoAbilityId::CraftEDirectional:
    case ELDDemoAbilityId::CraftETargeted: case ELDDemoAbilityId::CraftESelf: return 2;
    default: return INDEX_NONE;
    }
}

FName LDProgression::CraftedRow(const FLDDemoContentDefinitions& Content, uint8 Slot, ELDDemoTargetMode Mode)
{
    for (const FLDDemoAbilityDefinition& Ability : Content.Abilities)
    {
        if (Ability.bCrafted && CraftedSlot(Ability) == int32(Slot) && Ability.Target.Mode == Mode) { return FName(*Ability.Id); }
    }
    return NAME_None;
}

FName LDProgression::DefaultDelivery(const FLDDemoContentDefinitions& Content, uint8 Slot)
{
    static constexpr ELDDemoTargetMode Defaults[] = {ELDDemoTargetMode::Unit, ELDDemoTargetMode::GroundPoint,
        ELDDemoTargetMode::DirectionProjectile};
    return Slot < UE_ARRAY_COUNT(Defaults) ? CraftedRow(Content, Slot, Defaults[Slot]) : NAME_None;
}

uint8 LDProgression::UnlockedSlots(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build)
{
    return uint8(FMath::Min<int32>(ActiveOpportunitiesAt(Content.Progression, Build.Level), 3));
}

ELDGrowthReason LDProgression::ApplyLearnBlueprint(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    FName Blueprint, uint8 Slot, const FBuildContext& Context, FLDGrowthBuild& Out)
{
    Out = Current;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Slot >= 3)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    if (!Current.HasBlueprint(Blueprint))
    {
        return ELDGrowthReason::NoBlueprint;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::LearnBlueprint, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    // Replacing a learned active is ApplyReplaceActive.
    if (Current.ActiveInSlot(Slot) != INDEX_NONE)
    {
        return ELDGrowthReason::SlotOccupied;
    }
    Out.PendingBlueprints.Remove(Blueprint);
    Out.Actives.Add({Blueprint, Slot});
    ProgressionSortBuild(Out);
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplySellBlueprint(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    FName Blueprint, const FBuildContext& Context, FLDGrowthBuild& Out, int64& OutPoints)
{
    Out = Current;
    OutPoints = 0;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::SellBlueprint, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (!Current.HasBlueprint(Blueprint))
    {
        return ELDGrowthReason::NoBlueprint;
    }
    const int64 Points = Content.Parameters.BlueprintSellPoints;
    if (Points <= 0 || Current.AwardedPoints > MAX_int64 - Points)
    {
        return ELDGrowthReason::DataInvalid;
    }
    Out.PendingBlueprints.Remove(Blueprint);
    Out.AwardedPoints += Points;
    OutPoints = Points;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyAllocation(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    int64 XP, const TArray<uint8>& PointCounts, const FBuildContext& Context, FLDGrowthBuild& Out)
{
    Out = Current;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    int64 Total = 0;
    for (const uint8 Count : PointCounts)
    {
        Total += Count;
    }
    if (PointCounts.Num() != Content.Stats.Num() || Total < 1)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::AllocatePoints, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = UnspentPoints(Content, Current, XP, Unspent); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Total > Unspent)
    {
        return ELDGrowthReason::NotEnoughPoints;
    }
    for (int32 Index = 0; Index < PointCounts.Num(); ++Index)
    {
        if (Out.StatPoints[Index] > MAX_int32 - int32(PointCounts[Index]))
        {
            Out = Current;
            return ELDGrowthReason::ArithmeticOverflow;
        }
        Out.StatPoints[Index] += PointCounts[Index];
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyRespec(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current, int64 XP,
    const TArray<uint8>& PointCounts, const FBuildContext& Context, FLDGrowthBuild& Out, int64& OutRefunded)
{
    Out = Current;
    OutRefunded = 0;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = UnspentPoints(Content, Current, XP, Unspent); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::Respec, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    int64 Allocated = 0;
    if (!Current.SpentPoints(Allocated))
    {
        return ELDGrowthReason::DataInvalid;
    }
    if (Allocated == 0)
    {
        return ELDGrowthReason::NothingToRespec;
    }
    if (PointCounts.IsEmpty())
    {
        for (int32& Count : Out.StatPoints)
        {
            Count = 0;
        }
        OutRefunded = Allocated;
        return ELDGrowthReason::None;
    }
    // Single points back: one count per stat in design order, none above what that stat holds, at least one in all.
    if (PointCounts.Num() != Out.StatPoints.Num())
    {
        return ELDGrowthReason::InvalidRequest;
    }
    int64 Refunded = 0;
    for (int32 Index = 0; Index < PointCounts.Num(); ++Index)
    {
        if (int32(PointCounts[Index]) > Current.StatPoints[Index])
        {
            Out = Current;
            return ELDGrowthReason::NothingToRespec;
        }
        Out.StatPoints[Index] -= PointCounts[Index];
        Refunded += PointCounts[Index];
    }
    if (Refunded == 0)
    {
        Out = Current;
        return ELDGrowthReason::InvalidRequest;
    }
    OutRefunded = Refunded;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyReplaceActive(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDProgressionState& Progression, FName Blueprint, uint8 Slot, const FBuildContext& Context, FLDGrowthBuild& Out,
    FName& OutForgotten, TArray<uint16>& OutReclaimed)
{
    Out = Current;
    OutForgotten = NAME_None;
    OutReclaimed.Reset();
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Slot >= 3)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::ReplaceActive, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    // Another learn or forget never runs while the current offer is undecided.
    if (Progression.Offer.IsSet())
    {
        return ELDGrowthReason::OfferOutstanding;
    }
    const int32 Index = Current.ActiveInSlot(Slot);
    if (Index == INDEX_NONE)
    {
        return ELDGrowthReason::SlotEmpty;
    }
    if (!Current.HasBlueprint(Blueprint))
    {
        return ELDGrowthReason::NoBlueprint;
    }
    // The old active is forgotten (spent skill-rank points return automatically via SkillPoints); compatible skill cards stay
    // installed on the new active and incompatible ones return to storage.
    OutForgotten = Current.Actives[Index].Id;
    Out.Actives.RemoveAt(Index);
    Out.PendingBlueprints.Remove(Blueprint);
    Out.Actives.Add({Blueprint, Slot});
    ProgressionSortBuild(Out);
    ProgressionTransferOrReclaimAttachments(Content, Out, OutForgotten, Blueprint, OutReclaimed);
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplySetDelivery(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    uint8 Slot, FName Delivery, const FBuildContext& Context, FLDGrowthBuild& Out, FName& OutReplaced,
    TArray<uint16>& OutReclaimed)
{
    Out = Current;
    OutReplaced = NAME_None;
    OutReclaimed.Reset();
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Slot >= 3)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    const FLDDemoAbilityDefinition* Row = ProgressionFindAbility(Content, Delivery);
    if (!Row || CraftedSlot(*Row) != int32(Slot))
    {
        return ELDGrowthReason::InvalidOption;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::SetDelivery, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const int32 Index = Current.ActiveInSlot(Slot);
    if (Index == INDEX_NONE)
    {
        if (Slot >= UnlockedSlots(Content, Current)) { return ELDGrowthReason::SlotLocked; }
        Out.Actives.Add({Delivery, Slot});
        ProgressionSortBuild(Out);
        return ELDGrowthReason::None;
    }
    const FLDDemoAbilityDefinition* Held = ProgressionFindAbility(Content, Current.Actives[Index].Id);
    if (!Held || !Held->bCrafted)
    {
        return ELDGrowthReason::SlotOccupied;
    }
    if (Current.Actives[Index].Id == Delivery)
    {
        return ELDGrowthReason::InvalidOption;
    }
    // The slot keeps its skill (and, in Combat, its cooldown family track); only the delivery changes. The cards the new
    // delivery can carry move over; the others go back to the library.
    OutReplaced = Current.Actives[Index].Id;
    Out.Actives[Index].Id = Delivery;
    Out.Actives[Index].Branch = ELDSkillBranch::None;
    ProgressionTransferOrReclaimAttachments(Content, Out, OutReplaced, Delivery, OutReclaimed);
    // Like an install, a move never leaves a skill that cannot be released (ProgressionCraftedCastable): the newest moved
    // build cards go back to the library until it fits, then the newest other moved cards (a cost ratio).
    TArray<int32> Moved;
    for (const bool bBuildPass : {false, true})
    {
        for (int32 CardIndex = 0; CardIndex < Out.Cards.Num(); ++CardIndex)
        {
            const FLDCardInstance& Card = Out.Cards[CardIndex];
            const FLDDemoCardDefinition* Definition = Card.Target.Kind == ELDCardTargetKind::Skill && Card.Target.Active == Delivery
                ? ProgressionFindCard(Content, Card.Id) : nullptr;
            if (Definition && (Definition->Form == ELDCardForm::Build) == bBuildPass) { Moved.Add(CardIndex); }
        }
    }
    for (int32 Last = Moved.Num() - 1; Last >= 0 && !ProgressionCraftedCastable(Content, Out, Delivery); --Last)
    {
        FLDCardInstance& Card = Out.Cards[Moved[Last]];
        Card.Target = FLDCardTarget();
        OutReclaimed.Add(Card.Serial);
    }
    if (!ProgressionCraftedCastable(Content, Out, Delivery)) { return ELDGrowthReason::InvalidOption; }
    OutReclaimed.Sort();
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::DrawFinalModOptions(const FLDDemoContentDefinitions& Content, uint64 Seed, TArray<FName>& Out,
    int32 Count)
{
    Out.Reset();
    if (Count != 3 && Count != 4) { return ELDGrowthReason::DataInvalid; }
    TArray<FName> Pool;
    for (const FLDDemoFinalModDefinition& Card : Content.FinalMods) { Pool.AddUnique(FName(*Card.Id)); }
    if (Pool.Num() < Count) { return ELDGrowthReason::DataInvalid; }
    uint64 State = Seed;
    while (Out.Num() < Count)
    {
        Out.Add(Pool[int32(ProgressionSplitMix64(State) % uint64(Pool.Num()))]);
        Pool.Remove(Out.Last());
    }
    return ELDGrowthReason::None;
}

uint64 LDProgression::FinalModSeed(const FGuid& MatchSecret, const FGuid& Contender)
{
    // A tag no opportunity ordinal reaches keeps this draw apart from the offer seeds.
    uint32 Words[10] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, 0x46494eu, 1u};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

ELDGrowthReason LDProgression::ApplyFinalMod(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDProgressionState& Progression, const FGuid& OfferId, FName Option, const FBuildContext& Context,
    FLDGrowthBuild& Out, FLDProgressionState& OutProgression)
{
    Out = Current;
    OutProgression = Progression;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::FinalMod, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const FLDFinalModState& FinalMod = Progression.FinalMod;
    if (!FinalMod.IsPending() || FinalMod.OfferId != OfferId)
    {
        return FinalMod.bLocked ? ELDGrowthReason::FinalLocked : ELDGrowthReason::NoFinalMod;
    }
    if (!FinalMod.Options.Contains(Option) || !Content.FinalMods.ContainsByPredicate(
        [Option](const FLDDemoFinalModDefinition& Row) { return FName(*Row.Id) == Option; }))
    {
        return ELDGrowthReason::InvalidOption;
    }
    Out.FinalMod.DefinitionId = Option;
    OutProgression.FinalMod.bLocked = true;
    return ELDGrowthReason::None;
}

int32 LDProgression::SkillPoints(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build)
{
    int32 Points = Build.DevSkillPoints;
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        Points -= int32(LDSkillBranch::RankOf(Active.Branch)) - 1;
    }
    return Points;
}

ELDGrowthReason LDProgression::ApplyRankUpSkill(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    uint8 Slot, ELDSkillBranch Branch, const FBuildContext& Context, FLDGrowthBuild& Out)
{
    Out = Current;
    return ELDGrowthReason::SkillRanksRetired;
}

ELDGrowthReason LDProgression::ApplyForgetActive(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDProgressionState& Progression, uint8 Slot, const FBuildContext& Context, FLDGrowthBuild& Out, FName& OutForgotten,
    TArray<uint16>& OutReclaimed)
{
    Out = Current;
    OutForgotten = NAME_None;
    OutReclaimed.Reset();
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Slot >= 3)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::ForgetActive, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Progression.Offer.IsSet())
    {
        return ELDGrowthReason::OfferOutstanding;
    }
    const int32 Index = Current.ActiveInSlot(Slot);
    if (Index == INDEX_NONE)
    {
        return ELDGrowthReason::SlotEmpty;
    }
    OutForgotten = Current.Actives[Index].Id;
    Out.Actives.RemoveAt(Index);
    ReclaimAttachments(Out, OutForgotten, OutReclaimed);
    return ELDGrowthReason::None;
}

void LDProgression::ReclaimAttachments(FLDGrowthBuild& Build, FName Forgotten, TArray<uint16>& OutReclaimed)
{
    OutReclaimed.Reset();
    if (Forgotten.IsNone())
    {
        return;
    }
    const int32 InitialCount = Build.Cards.Num();
    for (int32 Index = 0; Index < InitialCount; ++Index)
    {
        FLDCardInstance& Card = Build.Cards[Index];
        if (Card.Target.Kind == ELDCardTargetKind::Skill && Card.Target.Active == Forgotten)
        {
            Card.Target = FLDCardTarget();
            OutReclaimed.Add(Card.Serial);
            ProgressionUnpackFusedMedal(Build, Index, &OutReclaimed);
        }
    }
}

ELDGrowthReason LDProgression::InstallGate(const FBuildContext& Context)
{
    // #222: installing, moving and uninstalling follow the same open matrix as a learn.
    return LearnGate(Context);
}

// ---- Cards (spec §6) ----

namespace
{
int32 ProgressionPick(uint64& State, int32 Count)
{
    return int32(ProgressionSplitMix64(State) % uint64(Count));
}

ELDCardTargetKind ProgressionFormTarget(ELDCardForm Form)
{
    switch (Form)
    {
    case ELDCardForm::Skill: case ELDCardForm::Build: return ELDCardTargetKind::Skill;
    case ELDCardForm::Dash: return ELDCardTargetKind::Dash;
    case ELDCardForm::Body: return ELDCardTargetKind::Body;
    default: return ELDCardTargetKind::None;
    }
}
}

int32 LDProgression::CardCapacity(const FLDDemoContentParameters& Parameters, uint8 Level)
{
    const FLDDemoCardParameters& Cards = Parameters.Cards;
    if (Cards.CapacityBase < 1 || Cards.LevelsPerSlot < 1 || Level < 1)
    {
        return 0;
    }
    return Cards.CapacityBase + (int32(Level) - 1) / Cards.LevelsPerSlot;
}

bool LDProgression::IsMedal(const FLDDemoContentDefinitions& Content, FName Id)
{
    const FLDDemoCardDefinition* Definition = ProgressionFindCard(Content, Id);
    return Definition && Definition->Form == ELDCardForm::Medal;
}

int32 LDProgression::InstalledCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build)
{
    int32 Count = 0;
    for (const FLDCardInstance& Card : Build.Cards)
    {
        Count += Card.IsInstalled() && !IsMedal(Content, Card.Id) ? 1 : 0;
    }
    return Count;
}

const FLDCardInstance* LDProgression::MedalOn(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    const FLDCardTarget& Host, uint16 Except)
{
    for (const FLDCardInstance& Card : Build.Cards)
    {
        if (Card.Serial != Except && Card.IsInstalled() && Card.Target.Kind == Host.Kind && Card.Target.Active == Host.Active
            && IsMedal(Content, Card.Id))
        {
            return &Card;
        }
    }
    return nullptr;
}

uint32 LDProgression::BuildVocab(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build)
{
    uint32 Vocab = 0;
    for (const FLDCardInstance& Card : Build.Cards)
    {
        const FLDDemoCardDefinition* Definition = Card.IsInstalled() ? ProgressionFindCard(Content, Card.Id) : nullptr;
        Vocab |= Definition ? Definition->VocabMask : 0u;
    }
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        if (const FLDDemoAbilityDefinition* Ability = ProgressionFindAbility(Content, Active.Id))
        {
            Vocab |= Ability->VocabMask;
            if (const FLDDemoAbilityBranch* Branch = Ability->FindBranch(Active.Branch))
            {
                Vocab |= Branch->VocabMask;
            }
        }
    }
    return Vocab;
}

ELDGrowthReason LDProgression::CardTargetReason(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id,
    const FLDCardTarget& Target)
{
    const FLDDemoCardDefinition* Definition = ProgressionFindCard(Content, Id);
    if (!Definition)
    {
        return ELDGrowthReason::DataInvalid;
    }
    const bool bSkill = Target.Kind == ELDCardTargetKind::Skill;
    const bool bElement = Definition->ChooseElements.IsEmpty() ? Target.Element == ELDDemoElement::None
        : Definition->ChooseElements.Contains(Target.Element);
    // A medal sits in the element slot of a learned skill or of the body.
    const bool bPlace = Definition->Form == ELDCardForm::Medal
        ? Target.Kind == ELDCardTargetKind::Skill || Target.Kind == ELDCardTargetKind::Body
        : Target.Kind == ProgressionFormTarget(Definition->Form);
    if (!bPlace || bSkill != !Target.Active.IsNone()
        || (bSkill && !Build.FindActive(Target.Active)) || !bElement)
    {
        return ELDGrowthReason::InvalidTarget;
    }
    // Modular skill crafting: a build card sits on a crafted skill whose delivery can carry its payload.
    if (Definition->Form == ELDCardForm::Build)
    {
        const FLDDemoAbilityDefinition* Host = ProgressionFindAbility(Content, Target.Active);
        if (!Host) { return ELDGrowthReason::DataInvalid; }
        if (!Host->bCrafted || !LDSkillCraft::Fits(Host->Target.Mode, *Definition)) { return ELDGrowthReason::InvalidTarget; }
    }
    // Spec §7.2: K07/K10 fit hosts of some deliveries, K05/K11 a host that controls.
    if (bSkill && (Definition->HostHitTypes != 0 || Definition->bHostControl))
    {
        const FLDDemoAbilityDefinition* Host = ProgressionFindAbility(Content, Target.Active);
        if (!Host) { return ELDGrowthReason::DataInvalid; }
        // The host as learned: a chosen branch brings its own delivery and effects (a rank-3 stun takes K05/K11).
        const FLDLearnedActive* Learned = Build.FindActive(Target.Active);
        const FLDDemoAbilityBranch* Path = Learned ? Host->FindBranch(Learned->Branch) : nullptr;
        if (Learned && Learned->Branch != ELDSkillBranch::None && !Path) { return ELDGrowthReason::DataInvalid; }
        const ELDDemoHitType HitType = Path ? Path->HitType : Host->HitType;
        const FLDDemoAbilityValues& Values = Path ? Path->Values : Host->Values;
        if (Definition->HostHitTypes != 0 && (Definition->HostHitTypes & (1u << uint8(HitType))) == 0)
        {
            return ELDGrowthReason::InvalidTarget;
        }
        // A control the skill applies itself or carries inside another delivery (a wall stun, a final-wave root ...).
        const bool bControls = Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.HasControl(); });
        if (Definition->bHostControl && !bControls) { return ELDGrowthReason::InvalidTarget; }
    }
    return ELDGrowthReason::None;
}

bool LDProgression::DefaultCardTarget(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id,
    FLDCardTarget& Out)
{
    Out = FLDCardTarget();
    const FLDDemoCardDefinition* Definition = ProgressionFindCard(Content, Id);
    if (!Definition)
    {
        return false;
    }
    Out.Kind = ProgressionFormTarget(Definition->Form);
    Out.Element = Definition->ChooseElements.IsEmpty() ? ELDDemoElement::None : Definition->ChooseElements[0];
    if (Definition->Form == ELDCardForm::Medal)
    {
        // A medal takes the first empty element slot: Q/W/E, then the body; with every slot taken, the body's (swapped).
        Out.Kind = ELDCardTargetKind::Body;
        for (const FLDLearnedActive& Active : Build.Actives)
        {
            FLDCardTarget Host;
            Host.Kind = ELDCardTargetKind::Skill;
            Host.Active = Active.Id;
            if (!MedalOn(Content, Build, Host, 0)) { Out = Host; break; }
        }
    }
    else if (Out.Kind == ELDCardTargetKind::Skill)
    {
        // The learned skill sharing the most vocabulary keys with the card; Q/W/E order on ties.
        int32 Best = -1;
        for (const FLDLearnedActive& Active : Build.Actives)
        {
            const FLDDemoAbilityDefinition* Ability = ProgressionFindAbility(Content, Active.Id);
            const FLDDemoAbilityBranch* Branch = Ability ? Ability->FindBranch(Active.Branch) : nullptr;
            const uint32 ActiveVocab = (Ability ? Ability->VocabMask : 0u) | (Branch ? Branch->VocabMask : 0u);
            const int32 Shared = FMath::CountBits64(uint64(ActiveVocab & Definition->VocabMask));
            // A build card only considers the crafted skills whose delivery carries it.
            FLDCardTarget Candidate = Out;
            Candidate.Active = Active.Id;
            if (Definition->Form == ELDCardForm::Build && CardTargetReason(Content, Build, Id, Candidate) != ELDGrowthReason::None) { continue; }
            if (Shared > Best)
            {
                Best = Shared;
                Out.Active = Active.Id;
            }
        }
    }
    if (CardTargetReason(Content, Build, Id, Out) != ELDGrowthReason::None)
    {
        Out = FLDCardTarget();
        return false;
    }
    return true;
}

int32 LDProgression::LevelUpCardOffers(const FLDDemoCardParameters& Cards, int32 Before, int32 After)
{
    const int32 Every = FMath::Max(1, Cards.OfferEveryLevels);
    return After > Before ? After / Every - Before / Every : 0;
}

TArray<ELDCardOfferSource> LDProgression::LevelUpOfferSources(const FLDDemoContentParameters& Parameters, int32 Before, int32 After)
{
    TArray<ELDCardOfferSource> Out;
    for (int32 Level = Before + 1; Level <= After; ++Level)
    {
        if (LevelUpCardOffers(Parameters.Cards, Level - 1, Level) > 0) { Out.Add(ELDCardOfferSource::LevelUp); }
        if (Parameters.SkillRanks.PointLevels.Contains(int64(Level))) { Out.Add(ELDCardOfferSource::BuildCard); }
    }
    return Out;
}

LDProgression::ELDCardRarity LDProgression::CardRarityOf(int32 DropWeight)
{
    return DropWeight <= 12 ? ELDCardRarity::Legendary : DropWeight <= 35 ? ELDCardRarity::Rare : ELDCardRarity::Common;
}

LDProgression::ELDCardRarity LDProgression::CardRarity(const FLDDemoContentDefinitions& Content, FName Id)
{
    const FLDDemoCardDefinition* Definition = ProgressionFindCard(Content, Id);
    return Definition ? CardRarityOf(Definition->DropWeight) : ELDCardRarity::Common;
}

bool LDProgression::HasValidSkillHost(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id)
{
    const FLDDemoCardDefinition* Definition = ProgressionFindCard(Content, Id);
    if (!Definition || (Definition->Form != ELDCardForm::Skill && Definition->Form != ELDCardForm::Build))
    {
        return true;
    }
    const ELDDemoElement Element = Definition->ChooseElements.IsEmpty() ? ELDDemoElement::None : Definition->ChooseElements[0];
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        FLDCardTarget Target;
        Target.Kind = ELDCardTargetKind::Skill;
        Target.Active = Active.Id;
        Target.Element = Element;
        if (CardTargetReason(Content, Build, Id, Target) != ELDGrowthReason::None)
        {
            continue;
        }
        // A build card must also leave its host castable once it is added (the install rule, ProgressionCraftedCastable).
        if (Definition->Form == ELDCardForm::Build)
        {
            FLDGrowthBuild With = Build;
            FLDCardInstance& Copy = With.Cards.AddDefaulted_GetRef();
            Copy.Id = Id;
            Copy.Target = Target;
            if (!ProgressionCraftedCastable(Content, With, Active.Id))
            {
                continue;
            }
        }
        return true;
    }
    return false;
}

int32 LDProgression::CardOfferSize(const FLDDemoContentParameters& Parameters, ELDCardOfferSource Source)
{
    switch (Source)
    {
    case ELDCardOfferSource::MiniFlag: return Parameters.Objective.FlagCardOffer;
    case ELDCardOfferSource::Arena: return Parameters.Objective.ArenaCardOffer;
    case ELDCardOfferSource::Locker: return Parameters.Explore.LockerCardOffer;
    case ELDCardOfferSource::Peddler: return Parameters.Explore.PeddlerCardOffer;
    case ELDCardOfferSource::CampFridge: return Parameters.Affix.FridgeCardOffer;
    case ELDCardOfferSource::CampBonus: return Parameters.Affix.BonusCardOffer;
    case ELDCardOfferSource::Bounty:
    case ELDCardOfferSource::LeaderBounty: return int32(Parameters.BountyCardOffer);
    case ELDCardOfferSource::BossMedal: return 5;
    default: return Parameters.Cards.OfferSize;
    }
}

int64 LDProgression::CardDrawWeight(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    const FLDDemoCardDefinition& Card, uint32 Vocab, int64 VocabWeightBp)
{
    if (!HasValidSkillHost(Content, Build, FName(*Card.Id)))
    {
        return 0;
    }
    const int64 EffectiveBp = VocabWeightBp >= 10000 ? VocabWeightBp : FMath::Max<int64>(1, VocabWeightBp) * 10000;
    const int32 Shared = FMath::CountBits(Card.VocabMask & Vocab);
    const int64 FactorBp = EffectiveBp <= 10000 ? 10000 : Shared >= 2 ? (EffectiveBp * 3) / 2 : Shared == 1 ? EffectiveBp : 10000;
    const int64 Base = FMath::Max<int64>(1, int64(FMath::Max(Card.DropWeight, 1)) * FMath::Max<int64>(Card.DrawWeightBp, 1) / 10000);
    return Base * FactorBp;
}

namespace
{
// bBuildOnly: only build-form cards (each with a host, as every draw requires).
ELDGrowthReason ProgressionDrawCardsWeighted(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int32 Size,
    uint64 Seed, LDProgression::ELDCardRarity MinRarity, TArray<FName>& Out, bool bBuildOnly = false)
{
    Out.Reset();
    const FLDDemoCardParameters& Parameters = Content.Parameters.Cards;
    if (Size < 1 || Parameters.VocabWeightBp < 10000)
    {
        return ELDGrowthReason::DataInvalid;
    }
    const uint32 Vocab = LDProgression::BuildVocab(Content, Build);
    auto BuildPool = [&](bool bEnforceHost)
    {
        TArray<TPair<FName, int64>> Result;
        for (const FLDDemoCardDefinition& Card : Content.Cards)
        {
            if (Card.Form == ELDCardForm::Medal || (bBuildOnly && Card.Form != ELDCardForm::Build)) { continue; }
            const FName Id(*Card.Id);
            if (uint8(LDProgression::CardRarityOf(Card.DropWeight)) < uint8(MinRarity)) { continue; }
            if (bEnforceHost && !LDProgression::HasValidSkillHost(Content, Build, Id)) { continue; }
            const int32 Shared = FMath::CountBits(Card.VocabMask & Vocab);
            const int64 FactorBp = Parameters.VocabWeightBp <= 10000 ? 10000
                : Shared >= 2 ? (Parameters.VocabWeightBp * 3) / 2 : Shared == 1 ? Parameters.VocabWeightBp : 10000;
            const int64 BaseWeight = FMath::Max<int64>(1, int64(FMath::Max(Card.DropWeight, 1)) * FMath::Max<int64>(Card.DrawWeightBp, 1) / 10000);
            Result.Emplace(Id, BaseWeight * FactorBp);
        }
        return Result;
    };
    TArray<TPair<FName, int64>> Pool = BuildPool(true);
    if (Pool.Num() < Size && MinRarity != LDProgression::ELDCardRarity::Common)
    {
        Pool = BuildPool(false);
    }
    uint64 State = Seed;
    while (Out.Num() < Size && !Pool.IsEmpty())
    {
        int64 Total = 0;
        for (const TPair<FName, int64>& Entry : Pool) { Total += Entry.Value; }
        int64 Roll = int64(ProgressionSplitMix64(State) % uint64(Total));
        int32 Index = 0;
        while (Roll >= Pool[Index].Value) { Roll -= Pool[Index].Value; ++Index; }
        Out.Add(Pool[Index].Key);
        Pool.RemoveAt(Index);
    }
    return ELDGrowthReason::None;
}
}

ELDGrowthReason LDProgression::DrawCardOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int32 Size,
    uint64 Seed, TArray<FName>& Out)
{
    return ProgressionDrawCardsWeighted(Content, Build, Size, Seed, ELDCardRarity::Common, Out);
}

ELDGrowthReason LDProgression::DrawCardOfferForSource(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    ELDCardOfferSource Source, uint64 Seed, TArray<FName>& Out)
{
    Out.Reset();
    if (Source == ELDCardOfferSource::BossMedal)
    {
        for (const FLDDemoCardDefinition& Card : Content.Cards)
        {
            if (Card.Form == ELDCardForm::Medal) { Out.Add(FName(*Card.Id)); }
        }
        return Out.IsEmpty() ? ELDGrowthReason::DataInvalid : ELDGrowthReason::None;
    }
    if (Source == ELDCardOfferSource::BuildCard)
    {
        // Fewer options when fewer build cards have a host; the ordinary draw when none has, so the offer is never empty.
        const int32 Size = CardOfferSize(Content.Parameters, Source);
        if (const ELDGrowthReason Reason = ProgressionDrawCardsWeighted(Content, Build, Size, Seed, ELDCardRarity::Common, Out, true);
            Reason != ELDGrowthReason::None || !Out.IsEmpty())
        {
            return Reason;
        }
        return ProgressionDrawCardsWeighted(Content, Build, Size, Seed, ELDCardRarity::Common, Out);
    }
    const ELDCardRarity MinRarity = Source == ELDCardOfferSource::BossLegendary ? ELDCardRarity::Legendary
        : (Source == ELDCardOfferSource::Bounty || Source == ELDCardOfferSource::LeaderBounty) ? ELDCardRarity::Rare
        : ELDCardRarity::Common;
    return ProgressionDrawCardsWeighted(Content, Build, CardOfferSize(Content.Parameters, Source), Seed, MinRarity, Out);
}

uint64 LDProgression::CardOfferSeed(const FGuid& MatchSecret, const FGuid& Contender, uint16 Ordinal, uint32 Reroll)
{
    // A tag no other draw uses keeps the card offers apart from the active offers of the same number.
    uint32 Words[11] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, uint32(Ordinal), Reroll, 0x43415244u};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

ELDGrowthReason LDProgression::QueueCardOffers(FLDProgressionState& Progression, ELDCardOfferSource Source, int32 Count,
    uint16& OutFirst, uint16& OutLast)
{
    OutFirst = 1;
    OutLast = 0;
    if (Count < 0 || Source == ELDCardOfferSource::None)
    {
        return ELDGrowthReason::DataInvalid;
    }
    if (int32(Progression.CardOffersEarned) + Count > int32(MAX_uint16))
    {
        return ELDGrowthReason::CapacityExceeded;
    }
    if (Count == 0)
    {
        return ELDGrowthReason::None;
    }
    OutFirst = Progression.CardOffersEarned + 1;
    Progression.CardOffersEarned += uint16(Count);
    OutLast = Progression.CardOffersEarned;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        Progression.CardQueue.Add(Source);
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::RefreshCardOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    FLDProgressionState& Progression, const FGuid& MatchSecret, const FGuid& Contender, bool& bOutDrawn)
{
    bOutDrawn = false;
    // The opening opportunity resolves first (chosen or skipped), so the opening card offer follows the opening active.
    const bool bOpeningResolved = Progression.Records.ContainsByPredicate(
        [](const FLDActiveOpportunityRecord& Row) { return Row.Ordinal == 1; });
    if (Progression.CardOffer.IsSet() || Progression.CardQueue.IsEmpty() || !bOpeningResolved)
    {
        return ELDGrowthReason::None;
    }
    FLDCardOfferState Offer;
    Offer.Ordinal = uint16(Progression.CardOffersEarned - Progression.CardQueue.Num() + 1);
    Offer.Source = Progression.CardQueue[0];
    if (const ELDGrowthReason Reason = DrawCardOfferForSource(Content, Build, Offer.Source,
        CardOfferSeed(MatchSecret, Contender, Offer.Ordinal, 0), Offer.Options); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    Offer.OfferId = FGuid::NewGuid();
    Offer.Revision = ++Progression.LastCardOfferRevision;
    Progression.CardOffer = MoveTemp(Offer);
    bOutDrawn = true;
    return ELDGrowthReason::None;
}

int32 LDProgression::CardRerollsLeft(const FLDProgressionState& Progression)
{
    return FMath::Max(0, Progression.CardRerollsGranted - Progression.CardRerollsUsed);
}

ELDGrowthReason LDProgression::ReceiveCard(const FLDDemoContentDefinitions& Content, FLDGrowthBuild& Build, FName Id,
    uint16 OfferOrdinal, uint16& OutSerial)
{
    OutSerial = 0;
    if (!ProgressionFindCard(Content, Id))
    {
        return ELDGrowthReason::DataInvalid;
    }
    if (Build.NextCardSerial == MAX_uint16)
    {
        return ELDGrowthReason::CapacityExceeded;
    }
    FLDCardInstance& Card = Build.Cards.AddDefaulted_GetRef();
    Card.Serial = Build.NextCardSerial++;
    Card.Id = Id;
    Card.OfferOrdinal = OfferOrdinal;
    OutSerial = Card.Serial;
    ProgressionSortBuild(Build);
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyPickCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDProgressionState& Progression, const FGuid& OfferId, FName Option, bool bInstallIfPossible, const FLDCardTarget& Target,
    const FBuildContext& Context, FLDGrowthBuild& Out, FLDProgressionState& OutProgression, FCardPickOutcome& Outcome)
{
    Out = Current;
    OutProgression = Progression;
    Outcome = FCardPickOutcome();
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::PickCard, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const FLDCardOfferState* Offer = ProgressionCurrentCardOffer(Progression, OfferId);
    if (!Offer)
    {
        return ELDGrowthReason::NoCardOffer;
    }
    if (!Offer->Options.Contains(Option))
    {
        return ELDGrowthReason::NotInOffer;
    }
    if (const ELDGrowthReason Reason = ReceiveCard(Content, Out, Option, Offer->Ordinal, Outcome.Serial); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    ProgressionResolveCardOffer(OutProgression);
    if (bInstallIfPossible)
    {
        FLDGrowthBuild Installed;
        Outcome.StoredReason = ApplyInstallCard(Content, Out, Outcome.Serial, Target, Context, Installed);
        if (Outcome.StoredReason == ELDGrowthReason::None)
        {
            Out = MoveTemp(Installed);
            Outcome.bInstalled = true;
        }
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplySkipCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    const FLDProgressionState& Progression, const FGuid& OfferId, const FBuildContext& Context, FLDGrowthBuild& OutBuild,
    FLDProgressionState& OutProgression)
{
    OutBuild = Build;
    OutProgression = Progression;
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::SkipCards, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (!ProgressionCurrentCardOffer(Progression, OfferId))
    {
        return ELDGrowthReason::NoCardOffer;
    }
    // Spec §6.4: a skipped offer pays CARDS.SkipPoints stat points.
    if (const ELDGrowthReason Reason = ProgressionAwardPoints(OutBuild, Content.Parameters.Cards.SkipPoints); Reason != ELDGrowthReason::None)
    {
        OutBuild = Build;
        return Reason;
    }
    ProgressionResolveCardOffer(OutProgression);
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyRerollCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    const FLDProgressionState& Progression, const FGuid& OfferId, const FGuid& MatchSecret, const FGuid& Contender,
    const FBuildContext& Context, FLDProgressionState& OutProgression)
{
    OutProgression = Progression;
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::RerollCards, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const FLDCardOfferState* Offer = ProgressionCurrentCardOffer(Progression, OfferId);
    if (!Offer)
    {
        return ELDGrowthReason::NoCardOffer;
    }
    if (CardRerollsLeft(Progression) < 1 || Offer->Source == ELDCardOfferSource::BossMedal)
    {
        return ELDGrowthReason::NoReroll;
    }
    FLDCardOfferState Redrawn = *Offer;
    ++Redrawn.Rerolls;
    if (const ELDGrowthReason Reason = DrawCardOfferForSource(Content, Build, Offer->Source,
        CardOfferSeed(MatchSecret, Contender, Offer->Ordinal, Redrawn.Rerolls), Redrawn.Options); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    Redrawn.OfferId = FGuid::NewGuid();
    Redrawn.Revision = ++OutProgression.LastCardOfferRevision;
    OutProgression.CardOffer = MoveTemp(Redrawn);
    ++OutProgression.CardRerollsUsed;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyInstallCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    uint16 Serial, const FLDCardTarget& Target, const FBuildContext& Context, FLDGrowthBuild& Out, uint16 Replacing,
    TArray<uint16>* OutUninstalled)
{
    Out = Current;
    if (OutUninstalled) { OutUninstalled->Reset(); }
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (const ELDGrowthReason Reason = InstallGate(Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const FLDCardInstance* Card = Current.FindCard(Serial);
    if (!Card)
    {
        return ELDGrowthReason::NotOwned;
    }
    if (Card->IsInstalled())
    {
        return ELDGrowthReason::AlreadyInstalled;
    }
    // Same-color element medal fusion (Lv1 -> Lv2 -> Lv3): installing an identical medal onto an occupied slot upgrades
    // the installed medal's tier in place and consumes the incoming library copy; a different-color medal swaps out the
    // existing one and returns all fused copies to the library.
    const bool bMedal = IsMedal(Content, Card->Id);
    const uint8 MaxMedalTier = uint8(FMath::Clamp(Content.Parameters.Medal.MaxTier, 1, 3));
    if (bMedal)
    {
        if (const FLDCardInstance* Held = MedalOn(Content, Out, Target, Serial))
        {
            if (Held->Id == Card->Id)
            {
                if (Replacing != 0 && Replacing != Held->Serial) { return ELDGrowthReason::InvalidTarget; }
                if (Held->Tier >= MaxMedalTier) { return ELDGrowthReason::InvalidTarget; }
                if (const ELDGrowthReason Reason = CardTargetReason(Content, Out, Card->Id, Target); Reason != ELDGrowthReason::None)
                {
                    return Reason;
                }
                const uint16 HeldSerial = Held->Serial;
                Out.FindCard(HeldSerial)->Tier = uint8(Held->Tier + 1);
                Out.Cards.RemoveAll([Serial](const FLDCardInstance& Owned) { return Owned.Serial == Serial; });
                return ELDGrowthReason::None;
            }
            if (Replacing == 0) { Replacing = Held->Serial; }
        }
    }
    if (Replacing != 0)
    {
        FLDCardInstance* Replaced = Out.FindCard(Replacing);
        if (!Replaced || Replacing == Serial)
        {
            return ELDGrowthReason::NotOwned;
        }
        if (!Replaced->IsInstalled())
        {
            return ELDGrowthReason::NotInstalled;
        }
        Replaced->Target = FLDCardTarget();
        if (OutUninstalled) { OutUninstalled->Add(Replacing); }
        const int32 ReplacedIndex = Out.Cards.IndexOfByPredicate([Replacing](const FLDCardInstance& Owned) { return Owned.Serial == Replacing; });
        if (const ELDGrowthReason UnpackReason = ProgressionUnpackFusedMedal(Out, ReplacedIndex, OutUninstalled);
            UnpackReason != ELDGrowthReason::None)
        {
            return UnpackReason;
        }
    }
    if (const ELDGrowthReason Reason = CardTargetReason(Content, Out, Card->Id, Target); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    // Modular skill crafting: any card installed on a crafted skill leaves it castable (ProgressionCraftedCastable), so a card
    // is never installed into a skill that can no longer be released.
    if (Target.Kind == ELDCardTargetKind::Skill && !bMedal)
    {
        FLDGrowthBuild Trial = Out;
        Trial.FindCard(Serial)->Target = Target;
        if (!ProgressionCraftedCastable(Content, Trial, Target.Active)) { return ELDGrowthReason::InvalidTarget; }
    }
    if (!bMedal && InstalledCards(Content, Out) >= CardCapacity(Content.Parameters, Out.Level))
    {
        return ELDGrowthReason::WorkshopFull;
    }
    if (bMedal && MedalOn(Content, Out, Target, Serial))
    {
        return ELDGrowthReason::InvalidTarget;
    }
    Out.FindCard(Serial)->Target = Target;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyUninstallCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    uint16 Serial, const FBuildContext& Context, FLDGrowthBuild& Out)
{
    Out = Current;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (const ELDGrowthReason Reason = InstallGate(Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    FLDCardInstance* Card = Out.FindCard(Serial);
    if (!Card)
    {
        return ELDGrowthReason::NotOwned;
    }
    if (!Card->IsInstalled())
    {
        return ELDGrowthReason::NotInstalled;
    }
    Card->Target = FLDCardTarget();
    const int32 CardIndex = Out.Cards.IndexOfByPredicate([Serial](const FLDCardInstance& Owned) { return Owned.Serial == Serial; });
    return ProgressionUnpackFusedMedal(Out, CardIndex, nullptr);
}

// ---------------------------------------------------------------- vouchers, the rest shop and pick tickets (spec §3.13, §11.3)

uint64 LDProgression::ShopSeed(const FGuid& MatchSecret, const FGuid& Contender, uint32 Stock)
{
    // A tag of its own keeps the shelves apart from the card and active offers.
    uint32 Words[10] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, Stock, 0x53484f50u};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

uint64 LDProgression::MedalSeed(const FGuid& MatchSecret, const FGuid& Contender, uint64 Key)
{
    // A tag of its own keeps the medal chances apart from the offers and shelves.
    uint32 Words[11] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, uint32(Key), uint32(Key >> 32), 0x4d45444cu};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

bool LDProgression::RollMedal(const FLDDemoContentDefinitions& Content, uint64 Seed, int64 ChanceBp, FName& OutMedal)
{
    OutMedal = NAME_None;
    if (ChanceBp <= 0) { return false; }
    uint64 State = Seed;
    if (int64(ProgressionSplitMix64(State) % 10000) >= ChanceBp) { return false; }
    TArray<FName> Medals;
    for (const FLDDemoCardDefinition& Card : Content.Cards)
    {
        if (Card.Form == ELDCardForm::Medal) { Medals.Add(FName(*Card.Id)); }
    }
    if (Medals.IsEmpty()) { return false; }
    OutMedal = Medals[int32(ProgressionSplitMix64(State) % uint64(Medals.Num()))];
    return true;
}

int64 LDProgression::CampMedalChanceBp(const FLDDemoMedalParameters& Medal, ELDDemoCampTier Tier)
{
    switch (Tier)
    {
    case ELDDemoCampTier::Low: return Medal.CampLowChanceBp;
    case ELDDemoCampTier::High: return Medal.CampHighChanceBp;
    case ELDDemoCampTier::Elite: return Medal.CampEliteChanceBp;
    case ELDDemoCampTier::Ancient: return Medal.CampAncientChanceBp;
    default: return 0;
    }
}

TArray<int32> LDProgression::MedalLevels(const FLDDemoCardParameters& Cards, int32 Before, int32 After)
{
    TArray<int32> Out;
    const int32 Every = FMath::Max(1, Cards.OfferEveryLevels);
    for (int32 Level = Before + 1; Level <= After; ++Level)
    {
        if (Level % Every != 0) { Out.Add(Level); }
    }
    return Out;
}

ELDGrowthReason LDProgression::DrawShop(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, uint64 Seed,
    TArray<FLDShopSlot>& Out)
{
    Out.Reset();
    const FLDDemoShopParameters& Shop = Content.Parameters.Shop;
    if (Shop.CardSlots < 0 || Shop.SkillSlots < 0 || Shop.VocabCardSlots < 0 || Shop.VocabCardSlots > Shop.CardSlots
        || Shop.VocabWeightBp < 10000 || Shop.CardSlots > Content.Cards.Num())
    {
        return ELDGrowthReason::DataInvalid;
    }
    uint64 State = Seed;
    // Skills: uniform over the actives neither learned nor kept as blueprints (no skill slot without one).
    TArray<FName> Skills;
    EligibleBlueprints(Content, Build, Skills);
    for (int32 Index = 0; Index < Shop.SkillSlots && !Skills.IsEmpty(); ++Index)
    {
        const int32 Pick = ProgressionPick(State, Skills.Num());
        Out.Add({ELDShopItemKind::Skill, Skills[Pick], false});
        Skills.RemoveAt(Pick);
    }
    // Cards: the first VocabCardSlots weighted by the build's vocabulary over drop_weight, the rest by drop_weight, all distinct.
    const uint32 Vocab = BuildVocab(Content, Build);
    struct FShopCardEntry { FName Id; int64 BaseWeight = 100; bool bSharesVocab = false; };
    TArray<FShopCardEntry> Pool;
    for (const FLDDemoCardDefinition& Card : Content.Cards)
    {
        // Element medals are never on a shelf; rest shop keeps skill cards available even before learning their host (#330 §5.1).
        if (Card.Form == ELDCardForm::Medal) { continue; }
        const int64 BaseWeight = FMath::Max<int64>(1, int64(FMath::Max(Card.DropWeight, 1)) * FMath::Max<int64>(Card.DrawWeightBp, 1) / 10000);
        Pool.Add({FName(*Card.Id), BaseWeight, (Card.VocabMask & Vocab) != 0});
    }
    for (int32 Index = 0; Index < Shop.CardSlots && !Pool.IsEmpty(); ++Index)
    {
        const bool bWeighted = Index < Shop.VocabCardSlots;
        const auto WeightOf = [&](const FShopCardEntry& Entry)
        {
            return Entry.BaseWeight * (bWeighted && Entry.bSharesVocab ? Shop.VocabWeightBp : 10000);
        };
        int64 Total = 0;
        for (const FShopCardEntry& Entry : Pool) { Total += WeightOf(Entry); }
        int64 Roll = int64(ProgressionSplitMix64(State) % uint64(Total));
        int32 Pick = 0;
        while (Roll >= WeightOf(Pool[Pick])) { Roll -= WeightOf(Pool[Pick]); ++Pick; }
        Out.Add({ELDShopItemKind::Card, Pool[Pick].Id, false});
        Pool.RemoveAt(Pick);
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::StockShop(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    FLDProgressionState& Progression, const FGuid& MatchSecret, const FGuid& Contender, bool bRestStart)
{
    FLDShopState& Shop = Progression.Shop;
    if (Shop.Stocks == MAX_uint32 || Shop.Revision == MAX_uint64) { return ELDGrowthReason::CapacityExceeded; }
    TArray<FLDShopSlot> Slots;
    if (const ELDGrowthReason Reason = DrawShop(Content, Build, ShopSeed(MatchSecret, Contender, Shop.Stocks + 1), Slots);
        Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    ++Shop.Stocks;
    ++Shop.Revision;
    Shop.bStocked = true;
    Shop.Slots = MoveTemp(Slots);
    if (bRestStart) { Shop.Refreshes = 0; }
    return ELDGrowthReason::None;
}

int32 LDProgression::ShopRefreshPrice(const FLDDemoContentParameters& Parameters, const FLDShopState& Shop)
{
    const int64 Price = int64(Parameters.Shop.RefreshPrice) + int64(Parameters.Shop.RefreshStep) * FMath::Max(Shop.Refreshes, 0);
    // A free refresh stays free on a sale day.
    if (Price <= 0) { return 0; }
    return LDPacing::SalePrice(Parameters, int32(FMath::Min<int64>(Price, MAX_int32)), Shop.bSale);
}

int32 LDProgression::ShopPrice(const FLDDemoContentParameters& Parameters, ELDShopItemKind Kind, const FLDShopState& Shop)
{
    const int32 Price = Kind == ELDShopItemKind::Skill ? Parameters.Shop.SkillPrice : Kind == ELDShopItemKind::Card ? Parameters.Shop.CardPrice : 0;
    return LDPacing::SalePrice(Parameters, Price, Shop.bSale);
}

int32 LDProgression::ShopCardPrice(const FLDDemoContentDefinitions& Content, FName CardId, const FLDShopState& Shop)
{
    const ELDCardRarity Rarity = CardRarity(Content, CardId);
    const int32 BasePrice = Rarity == ELDCardRarity::Legendary ? 4
        : Rarity == ELDCardRarity::Rare ? 3
        : Content.Parameters.Shop.CardPrice;
    return LDPacing::SalePrice(Content.Parameters, BasePrice, Shop.bSale);
}

int32 LDProgression::ShopSlotPrice(const FLDDemoContentDefinitions& Content, const FLDShopSlot& Slot, const FLDShopState& Shop)
{
    return Slot.Kind == ELDShopItemKind::Card ? ShopCardPrice(Content, Slot.Definition, Shop)
        : ShopPrice(Content.Parameters, Slot.Kind, Shop);
}

int32 LDProgression::ShopBuildCardPrice(const FLDDemoContentParameters& Parameters, const FLDShopState& Shop)
{
    return LDPacing::SalePrice(Parameters, Parameters.Shop.SkillPointPrice, Shop.bSale);
}

int32 LDProgression::ShopMedalPrice(const FLDDemoContentParameters& Parameters, const FLDShopState& Shop)
{
    return LDPacing::SalePrice(Parameters, Parameters.Shop.MedalPrice, Shop.bSale);
}

namespace
{
// A skill the shop gives: learned into the lowest empty slot (LearnGate permitting) or kept as a blueprint.
void ProgressionGiveActive(const LDProgression::FBuildContext& Context, FName Active, FLDGrowthBuild& Build,
    LDProgression::FChoiceOutcome& Outcome)
{
    uint8 Slot = 0;
    if (LDProgression::LearnGate(Context) == ELDGrowthReason::None && LDProgression::PickLearnSlot(Build, FLDBuildCommand::AnySlot, Slot))
    {
        Build.Actives.Add({Active, Slot});
        Outcome.Result = ELDBuildChoiceResult::Learned;
        Outcome.Slot = Slot;
    }
    else
    {
        Build.PendingBlueprints.Add(Active);
        Outcome.Result = ELDBuildChoiceResult::StoredAsBlueprint;
        Outcome.StoredReason = ELDGrowthReason::NoEmptySlot;
    }
    ProgressionSortBuild(Build);
}
}

ELDGrowthReason LDProgression::ApplyShopBuy(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDProgressionState& Progression, uint8 Slot, uint64 Revision, const FBuildContext& Context, FLDGrowthBuild& Out,
    FLDProgressionState& OutProgression, FShopOutcome& Outcome, uint64 MedalRollSeed)
{
    Out = Current;
    OutProgression = Progression;
    Outcome = FShopOutcome();
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None) { return Reason; }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::ShopBuy, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const FLDShopState& Shop = Progression.Shop;
    if (!Shop.bStocked) { return ELDGrowthReason::NoShop; }
    if (Revision != Shop.Revision) { return ELDGrowthReason::ShopStale; }
    const FLDDemoContentParameters& Parameters = Content.Parameters;
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = UnspentPoints(Content, Current, Progression.CumulativeXP, Unspent); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Slot == FLDBuildCommand::ShopSkillPointSlot)
    {
        if (Current.BoughtBuildCards >= Parameters.Shop.SkillPointMaxPerMatch) { return ELDGrowthReason::BuildCardLimit; }
        const int32 OfferPrice = ShopBuildCardPrice(Parameters, Shop);
        if (OfferPrice <= 0) { return ELDGrowthReason::DataInvalid; }
        if (Unspent < OfferPrice) { return ELDGrowthReason::NotEnoughPoints; }
        uint16 First = 0, Last = 0;
        if (const ELDGrowthReason Reason = QueueCardOffers(OutProgression, ELDCardOfferSource::BuildCard, 1, First, Last);
            Reason != ELDGrowthReason::None)
        {
            OutProgression = Progression;
            return Reason;
        }
        ++Out.BoughtBuildCards;
        Out.ShopSpentPoints += OfferPrice;
        ++OutProgression.Shop.Revision;
        Outcome.PointsPaid = OfferPrice;
        return ELDGrowthReason::None;
    }
    if (Slot == FLDBuildCommand::ShopMedalSlot)
    {
        if (Current.BoughtMedals >= Parameters.Shop.MedalMaxPerMatch) { return ELDGrowthReason::MedalLimit; }
        const int32 MedalPrice = ShopMedalPrice(Parameters, Shop);
        if (MedalPrice <= 0) { return ELDGrowthReason::DataInvalid; }
        if (Unspent < MedalPrice) { return ELDGrowthReason::NotEnoughPoints; }
        FName Medal;
        if (!RollMedal(Content, MedalRollSeed, 10000, Medal)) { return ELDGrowthReason::DataInvalid; }
        if (const ELDGrowthReason Reason = ReceiveCard(Content, Out, Medal, 0, Outcome.CardSerial); Reason != ELDGrowthReason::None)
        {
            Out = Current;
            return Reason;
        }
        ++Out.BoughtMedals;
        Out.ShopSpentPoints += MedalPrice;
        ++OutProgression.Shop.Revision;
        Outcome.PointsPaid = MedalPrice;
        Outcome.Kind = ELDShopItemKind::Card;
        Outcome.Definition = Medal;
        return ELDGrowthReason::None;
    }
    if (Slot >= Shop.Slots.Num()) { return ELDGrowthReason::InvalidRequest; }
    const FLDShopSlot& Item = Shop.Slots[Slot];
    if (Item.bSold || Item.Kind == ELDShopItemKind::None) { return ELDGrowthReason::ShopSoldOut; }
    const int32 Price = ShopSlotPrice(Content, Item, Shop);
    if (Price <= 0) { return ELDGrowthReason::DataInvalid; }
    if (Item.Kind == ELDShopItemKind::Skill
        && (!ProgressionFindAbility(Content, Item.Definition) || Current.FindActive(Item.Definition) || Current.HasBlueprint(Item.Definition)))
    {
        return ELDGrowthReason::InvalidOption;
    }
    if (Unspent < Price) { return ELDGrowthReason::NotEnoughPoints; }
    if (Item.Kind == ELDShopItemKind::Skill)
    {
        ProgressionGiveActive(Context, Item.Definition, Out, Outcome.Choice);
    }
    else if (const ELDGrowthReason Reason = ReceiveCard(Content, Out, Item.Definition, 0, Outcome.CardSerial); Reason != ELDGrowthReason::None)
    {
        Out = Current;
        return Reason;
    }
    Out.ShopSpentPoints += Price;
    OutProgression.Shop.Slots[Slot].bSold = true;
    ++OutProgression.Shop.Revision;
    Outcome.PointsPaid = Price;
    Outcome.Kind = Item.Kind;
    Outcome.Definition = Item.Definition;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyShopRefresh(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    const FLDProgressionState& Progression, uint64 Revision, const FGuid& MatchSecret, const FGuid& Contender,
    const FBuildContext& Context, FLDGrowthBuild& OutBuild, FLDProgressionState& OutProgression, int32& OutPaid)
{
    OutBuild = Build;
    OutProgression = Progression;
    OutPaid = 0;
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::ShopRefresh, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (!Progression.Shop.bStocked) { return ELDGrowthReason::NoShop; }
    if (Revision != Progression.Shop.Revision) { return ELDGrowthReason::ShopStale; }
    const int32 Price = ShopRefreshPrice(Content.Parameters, Progression.Shop);
    if (Price < 0) { return ELDGrowthReason::DataInvalid; }
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = UnspentPoints(Content, Build, Progression.CumulativeXP, Unspent); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Unspent < Price) { return ELDGrowthReason::NotEnoughPoints; }
    if (const ELDGrowthReason Reason = StockShop(Content, Build, OutProgression, MatchSecret, Contender, false); Reason != ELDGrowthReason::None)
    {
        OutProgression = Progression;
        return Reason;
    }
    OutBuild.ShopSpentPoints += Price;
    ++OutProgression.Shop.Refreshes;
    OutPaid = Price;
    return ELDGrowthReason::None;
}

FLDGrowthBuild LDProgression::BuildFromView(const FLDDemoContentDefinitions& Content, const FLDProgressionView& View)
{
    FLDGrowthBuild Build = StartBuild(Content);
    Build.Level = FMath::Max<uint8>(View.Level, 1);
    Build.Revision = View.BuildRevision;
    Build.BoughtBuildCards = View.Shop.SkillPointsBought;
    Build.BoughtMedals = View.Shop.MedalsBought;
    const TArray<const FLDDemoStatDefinition*> StatOrder = Content.StatsInDesignOrder();
    for (int32 Index = 0; Index < StatOrder.Num() && Index < Build.StatPoints.Num(); ++Index)
    {
        const FLDStatPointsView* Row = View.StatPoints.FindByPredicate(
            [&](const FLDStatPointsView& Stat) { return Stat.StatId == FName(*StatOrder[Index]->Id); });
        Build.StatPoints[Index] = Row ? Row->Points : 0;
    }
    for (const FLDActiveSlotView& Active : View.Actives)
    {
        Build.Actives.Add({Active.DefinitionId, Active.Slot, Active.Branch});
    }
    // The view's SkillPoints are the DEV points the branches leave over (DEV presets only).
    Build.DevSkillPoints = FMath::Max(0, View.SkillPoints - SkillPoints(Content, Build));
    Build.PendingBlueprints = View.PendingBlueprints;
    for (const FLDCardInstanceView& Row : View.Cards)
    {
        FLDCardInstance& Card = Build.Cards.AddDefaulted_GetRef();
        Card.Serial = Row.Serial;
        Card.Id = Row.DefinitionId;
        Card.OfferOrdinal = Row.OfferOrdinal;
        Card.Target.Kind = Row.Target.Kind;
        Card.Target.Active = Row.Target.Active;
        Card.Target.Element = Row.Target.Element;
        Card.Tier = Card.IsInstalled() && IsMedal(Content, Card.Id) ? FMath::Clamp<uint8>(Row.Tier, 1, 3) : 1;
        Build.NextCardSerial = FMath::Max<uint16>(Build.NextCardSerial, uint16(FMath::Min<int32>(int32(Row.Serial) + 1, MAX_uint16)));
    }
    ProgressionSortBuild(Build);
    return Build;
}

FLDBuildProjectionInput LDProgression::CombatProjectionInput(const FLDDemoContentDefinitions* Content, const FLDGrowthBuild& Build)
{
    FLDBuildProjectionInput Input;
    Input.Level = Build.Level;
    if (Content && Build.StatPoints.Num() == Content->Stats.Num())
    {
        const TArray<const FLDDemoStatDefinition*> StatOrder = Content->StatsInDesignOrder();
        for (int32 Index = 0; Index < Build.StatPoints.Num(); ++Index)
        {
            if (Build.StatPoints[Index] != 0)
            {
                Input.StatPoints.Emplace(StatOrder[Index]->Id, Build.StatPoints[Index]);
            }
        }
    }
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        FLDLearnedActiveValue& Value = Input.Actives.AddDefaulted_GetRef();
        Value.AbilityId = Active.Id;
        Value.Branch = Active.Branch;
        Value.Entry = Active.Slot == 0 ? ELDCombatEntry::Q
            : Active.Slot == 1 ? ELDCombatEntry::W
            : Active.Slot == 2 ? ELDCombatEntry::E
            : ELDCombatEntry::None;
    }
    for (const FLDCardInstance& Card : Build.Cards)
    {
        if (Card.IsInstalled())
        {
            FLDInstalledCardValue& Value = Input.Cards.AddDefaulted_GetRef();
            Value.CardId = Card.Id;
            Value.Serial = Card.Serial;
            Value.TargetKind = Card.Target.Kind;
            Value.Active = Card.Target.Active;
            Value.Element = Card.Target.Element;
            Value.Tier = FMath::Max<uint8>(Card.Tier, 1);
        }
    }
    Input.ResultBuildRevision = Build.Revision;
    Input.FinalMod = Build.FinalMod;
    return Input;
}

void LDProgression::EligibleBlueprints(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, TArray<FName>& Out)
{
    Out.Reset();
    for (const FLDDemoAbilityDefinition& Ability : Content.Abilities)
    {
        const FName Id(*Ability.Id);
        if (!Ability.bCrafted && !Build.FindActive(Id) && !Build.HasBlueprint(Id))
        {
            Out.Add(Id);
        }
    }
}

ELDGrowthReason LDProgression::DrawFieldReward(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    ELDFieldRewardKind Kind, uint64 Seed, FFieldGrant& Out)
{
    Out = FFieldGrant();
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Build); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    uint64 State = Seed;
    TArray<FName> Actives;
    EligibleBlueprints(Content, Build, Actives);
    switch (Kind)
    {
    case ELDFieldRewardKind::BuildDraw:
        // A fair roll first; without an eligible active the reward is the card offer.
        if (!Actives.IsEmpty() && (ProgressionSplitMix64(State) & 1ull) == 0)
        {
            Out.Result = ELDFieldRewardResult::Blueprint;
            Out.Definition = Actives[ProgressionPick(State, Actives.Num())];
            return ELDGrowthReason::None;
        }
        Out.Result = ELDFieldRewardResult::CardOffer;
        return ELDGrowthReason::None;
    case ELDFieldRewardKind::Blueprint:
        if (Actives.IsEmpty())
        {
            Out.Result = ELDFieldRewardResult::BlueprintHeld;
            return ELDGrowthReason::None;
        }
        Out.Result = ELDFieldRewardResult::Blueprint;
        Out.Definition = Actives[ProgressionPick(State, Actives.Num())];
        return ELDGrowthReason::None;
    case ELDFieldRewardKind::BossKill:
        Out.Result = ELDFieldRewardResult::CardOffer;
        Out.OfferSource = ELDCardOfferSource::BossLegendary;
        return ELDGrowthReason::None;
    case ELDFieldRewardKind::CardOffer:
        Out.Result = ELDFieldRewardResult::CardOffer;
        return ELDGrowthReason::None;
    case ELDFieldRewardKind::BuildCardOffer:
        Out.Result = ELDFieldRewardResult::CardOffer;
        Out.OfferSource = ELDCardOfferSource::BuildCard;
        return ELDGrowthReason::None;
    case ELDFieldRewardKind::MiniFlagOffer: case ELDFieldRewardKind::ArenaOffer: case ELDFieldRewardKind::LockerOffer:
    case ELDFieldRewardKind::PeddlerOffer: case ELDFieldRewardKind::FridgeOffer: case ELDFieldRewardKind::BonusOffer:
    case ELDFieldRewardKind::BountyOffer:
    {
        static const ELDCardOfferSource Sources[] = {ELDCardOfferSource::MiniFlag, ELDCardOfferSource::Arena, ELDCardOfferSource::Locker,
            ELDCardOfferSource::Peddler, ELDCardOfferSource::CampFridge, ELDCardOfferSource::CampBonus, ELDCardOfferSource::Bounty};
        Out.Result = ELDFieldRewardResult::CardOffer;
        Out.OfferSource = Sources[uint8(Kind) - uint8(ELDFieldRewardKind::MiniFlagOffer)];
        return ELDGrowthReason::None;
    }
    case ELDFieldRewardKind::None:
        break;
    }
    return ELDGrowthReason::DataInvalid;
}

uint64 LDProgression::FieldRewardSeed(const FGuid& MatchSecret, const FGuid& Contender, FName Event, uint64 Serial)
{
    const FString EventText = Event.ToString();
    const uint64 EventHash = CityHash64(reinterpret_cast<const char*>(*EventText), EventText.Len() * sizeof(TCHAR));
    uint32 Words[13] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, uint32(EventHash), uint32(EventHash >> 32),
        uint32(Serial), uint32(Serial >> 32), 0x4649454Cu};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

uint64 LDProgression::HeldBlueprintSeed(const FGuid& MatchSecret, const FGuid& Contender, uint32 Index)
{
    uint32 Words[10] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, Index, 0x48454C44u};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

ELDGrowthReason LDProgression::ApplyFieldGrant(const FLDDemoContentDefinitions& Content, const FFieldGrant& Grant, FName Event,
    uint64 Serial, int64 XP, FLDGrowthBuild& Build, FLDProgressionState& Progression)
{
    switch (Grant.Result)
    {
    case ELDFieldRewardResult::Blueprint:
        if (!ProgressionFindAbility(Content, Grant.Definition) || Build.FindActive(Grant.Definition) || Build.HasBlueprint(Grant.Definition))
        {
            return ELDGrowthReason::DataInvalid;
        }
        Build.PendingBlueprints.Add(Grant.Definition);
        ProgressionSortBuild(Build);
        break;
    case ELDFieldRewardResult::CardOffer:
    {
        uint16 First = 0, Last = 0;
        if (const ELDGrowthReason Reason = QueueCardOffers(Progression, Grant.OfferSource, 1, First, Last);
            Reason != ELDGrowthReason::None)
        {
            return Reason;
        }
        if (Grant.OfferSource == ELDCardOfferSource::BossLegendary)
        {
            if (const ELDGrowthReason MedalReason = QueueCardOffers(Progression, ELDCardOfferSource::BossMedal, 1, First, Last);
                MedalReason != ELDGrowthReason::None)
            {
                return MedalReason;
            }
            const int32 StatCount = Build.StatPoints.Num();
            if (Build.AwardedPoints > MAX_int64 - int64(StatCount) * 2) { return ELDGrowthReason::ArithmeticOverflow; }
            for (int32 StatIdx = 0; StatIdx < StatCount; ++StatIdx)
            {
                if (Build.StatPoints[StatIdx] > MAX_int32 - 2) { return ELDGrowthReason::ArithmeticOverflow; }
                Build.StatPoints[StatIdx] += 2;
            }
            Build.AwardedPoints += int64(StatCount) * 2;
        }
        break;
    }
    case ELDFieldRewardResult::BlueprintHeld:
        if (Progression.HeldBlueprints == MAX_uint8)
        {
            return ELDGrowthReason::CapacityExceeded;
        }
        ++Progression.HeldBlueprints;
        break;
    case ELDFieldRewardResult::None:
        return ELDGrowthReason::DataInvalid;
    }
    FLDFieldRewardView& Record = Progression.FieldRewards.AddDefaulted_GetRef();
    Record.Event = Event;
    Record.Serial = Serial;
    Record.XP = XP;
    Record.Result = Grant.Result;
    Record.Definition = Grant.Definition;
    return ELDGrowthReason::None;
}

bool LDProgression::ReleaseHeldBlueprints(const FLDDemoContentDefinitions& Content, const FGuid& MatchSecret, const FGuid& Contender,
    FLDGrowthBuild& Build, FLDProgressionState& Progression)
{
    bool bReleased = false;
    while (Progression.HeldBlueprints > 0)
    {
        TArray<FName> Actives;
        EligibleBlueprints(Content, Build, Actives);
        if (Actives.IsEmpty())
        {
            break;
        }
        uint64 State = HeldBlueprintSeed(MatchSecret, Contender, ++Progression.HeldBlueprintsEver);
        Build.PendingBlueprints.Add(Actives[ProgressionPick(State, Actives.Num())]);
        ProgressionSortBuild(Build);
        --Progression.HeldBlueprints;
        bReleased = true;
    }
    return bReleased;
}
