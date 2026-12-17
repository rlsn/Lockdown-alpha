#pragma once

#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"

// #147/#198 card text: an active's description_text is authored with placeholders [op.field], e.g. "定身目标 [root.duration]
// 秒，造成 [damage.amount] 物理伤害。". A placeholder names one effect op of the active's single value set (snake_case, as in
// content.json) and one typed field, so every number on a card comes from the value set the owner actually uses. A stat's
// description_text reads its per-point bonuses as [per_point.<Stat>]. The importer refuses a template whose placeholder
// names no effect of its active or no per-point bonus of its stat. A card's description_text reads its effects
// the same way.
namespace LDDemoCardText
{
    // Basic rot inherits its duration and cut from combat unless the effect supplies its own.
    inline FLDDemoAbilityValues FaceValues(const FLDDemoCardDefinition& Card, const FLDDemoContentParameters& Tuning)
    {
        FLDDemoAbilityValues Values;
        Values.Effects = Card.Effects;
        for (FLDDemoEffectDefinition& Effect : Values.Effects)
        {
            // 拳里带招 and 熟能生巧 keep their shares in CARDS.*: [combo_cast.ratio] is the free cast's effect share,
            // [hit_growth.ratio] the share of the layers a death takes.
            if (Effect.GetOp() == ELDDemoEffectOp::ComboCast && Effect.RatioBp == 0) { Effect.RatioBp = Tuning.Cards.FistSkillShareBp; }
            if (Effect.GetOp() == ELDDemoEffectOp::HitGrowth && Effect.RatioBp == 0) { Effect.RatioBp = Tuning.Cards.GrowthDeathLossBp; }
            if (Effect.GetOp() != ELDDemoEffectOp::Rot) { continue; }
            if (Effect.DurationMs == 0) { Effect.DurationMs = Tuning.Elements.RotMs; }
            if (Effect.RatioBp == 0) { Effect.RatioBp = Tuning.Elements.RotHealCutBp; }
            // 馊掉: [rot.secondary_ratio] reads the new-shield cut (never less than the heal cut).
            if (Effect.SecondaryRatioBp == 0) { Effect.SecondaryRatioBp = FMath::Max(Tuning.Elements.RotShieldCutBp, Effect.RatioBp); }
        }
        return Values;
    }

    enum class EField : uint8
    {
        // BaseP2 plus the coefficients times the owner's AD, AP, max HP and resistance, grown for the owner's level.
        Amount,
        Duration, Ratio, Count, Radius, Distance, Interval, Delay, SecondaryRatio, SecondaryDuration,
        // BasicCount (stacks per primary basic hit); a cooldown refund's seconds (AmountMs); Amount x SecondaryRatioBp (a
        // shield's burst).
        BasicCount, Refund, Burst,
        // One stat of the effect's Stats, or of a stat's PerPoint.
        Stat, Limit,
        // #198 F: MultiplierBp and CostRatioBp as percents, AngleDegrees in degrees.
        Multiplier, Angle, CostRatio,
        // A skill branch's third duration (ExtraDuration, StepMs) in seconds.
        ExtraDuration,
        // A card's attack-speed step (StepRate) in attacks per second.
        Step,
        // A05's flight speed and A10's attack-speed threshold (ExtraDistanceCm) as a plain number.
        Threshold,
        // What a whole multiplier (reshape's area, x1.25) adds, in percent: MultiplierBp less 100%.
        Growth
    };

    struct FToken
    {
        // Literal text when !bValue.
        FString Literal;
        bool bValue = false;
        // [per_point.<Stat>]: Field is Stat and Op is unused.
        bool bPerPoint = false;
        ELDDemoEffectOp Op = ELDDemoEffectOp::Damage;
        EField Field = EField::Amount;
        ELDDemoBonusStat Stat = ELDDemoBonusStat::ADFlat;
    };

    // Splits Template into literals and placeholders; false with Error on an unknown op, field or stat, or a stray bracket.
    LOCKDOWN_API bool Parse(const FString& Template, TArray<FToken>& Out, FString& Error);
    // The effect of Values an effect token reads, or null (also for a per-point token).
    LOCKDOWN_API const FLDDemoEffectDefinition* FindEffect(const FLDDemoAbilityValues& Values, const FToken& Token);
    // #198 B: the same over a component's effects.
    LOCKDOWN_API const FLDDemoEffectDefinition* FindEffect(const TArray<FLDDemoEffectDefinition>& Effects, const FToken& Token);
    // The per-point bonus of Stat a per-point token reads, or null.
    LOCKDOWN_API const FLDDemoStatBonus* FindPerPoint(const FLDDemoStatDefinition& Stat, const FToken& Token);
}
