#include "Development/LDSkillGrowth.h"

#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDProgressionRules.h"

namespace LDSkillGrowthDetail
{
    // Momentum grants keep their authored amount in BaseP2 under level growth (momentum_gain, momentum_steal, flop).
    // Amounts that are rules rather than power: momentum grants and the card conversion steps (Y13 HP per resistance, Y16 haste
    // per momentum) keep their authored value at every level, as do a build card's flat craft costs.
    bool IsFixedBase(ELDDemoEffectOp Op)
    {
        return Op == ELDDemoEffectOp::MomentumGain || Op == ELDDemoEffectOp::MomentumSteal
            || Op == ELDDemoEffectOp::Flop || Op == ELDDemoEffectOp::ArmorToHp || Op == ELDDemoEffectOp::HasteMomentum
            || Op == ELDDemoEffectOp::MartialScholar || Op == ELDDemoEffectOp::BrainSpeed || Op == ELDDemoEffectOp::CraftCost;
    }

    bool ScaleBp(int64 Value, int64 Bp, int64& Out)
    {
        Out = 0;
        if (Value < 0 || Bp < 0 || (Value > 0 && Bp > MAX_int64 / Value)) { return false; }
        Out = Value * Bp / 10000;
        return true;
    }

    bool GrowSet(const FLDDemoAbilityValues& Authored, int64 Factor, int64 DamageFactor, FLDDemoAbilityValues& Out)
    {
        Out = Authored;
        if (Factor <= 0 || DamageFactor <= 0) { return false; }
        for (int32 Index = 0; Index < Authored.Effects.Num(); ++Index)
        {
            const auto& Effect = Authored.Effects[Index];
            const int64 RowFactor = Effect.GetOp() == ELDDemoEffectOp::Damage ? DamageFactor : Factor;
            if (!LDSkillGrowth::GrowEffect(Effect, RowFactor, Out.Effects[Index])) { return false; }
        }
        return true;
    }
}

int64 LDSkillGrowth::FactorBp(int64 PerLevelBp, uint8 Level)
{
    if (Level < 1 || PerLevelBp < 0 || PerLevelBp > MAX_int32)
    {
        return 0;
    }
    return 10000 + PerLevelBp * (int64(Level) - 1);
}

bool LDSkillGrowth::GrowP2(int64 AmountP2, int64 Factor, int64& Out)
{
    Out = 0;
    if (AmountP2 < 0 || Factor <= 0 || (AmountP2 > 0 && Factor > MAX_int64 / AmountP2))
    {
        return false;
    }
    Out = AmountP2 * Factor / 10000;
    return true;
}

bool LDSkillGrowth::GrowEffect(const FLDDemoEffectDefinition& Authored, int64 Factor, FLDDemoEffectDefinition& Out)
{
    Out = Authored;
    if (!LDSkillGrowthDetail::IsFixedBase(Authored.GetOp()) && !GrowP2(Authored.BaseP2, Factor, Out.BaseP2))
    {
        return false;
    }
    return true;
}

bool LDSkillGrowth::ScaleRatios(FLDDemoEffectDefinition& InOut, int64 RatioBp)
{
    using LDSkillGrowthDetail::ScaleBp;
    return ScaleBp(InOut.ADRatioBp, RatioBp, InOut.ADRatioBp) && ScaleBp(InOut.APRatioBp, RatioBp, InOut.APRatioBp)
        && ScaleBp(InOut.MaxHPRatioBp, RatioBp, InOut.MaxHPRatioBp)
        && ScaleBp(InOut.ResistRatioBp, RatioBp, InOut.ResistRatioBp);
}

bool LDSkillGrowth::ScaleValues(FLDDemoAbilityValues& InOut, int64 BaseBp, int64 RatioBp)
{
    if (BaseBp <= 0 || RatioBp <= 0)
    {
        return false;
    }
    for (FLDDemoEffectDefinition& Effect : InOut.Effects)
    {
        FLDDemoEffectDefinition Scaled;
        if (!GrowEffect(Effect, BaseBp, Scaled) || !ScaleRatios(Scaled, RatioBp))
        {
            return false;
        }
        Effect = MoveTemp(Scaled);
    }
    return true;
}

bool LDSkillGrowth::GrowValues(const FLDDemoAbilityValues& Authored, int64 PerLevelBp, uint8 Level, FLDDemoAbilityValues& Out)
{
    const int64 Factor = FactorBp(PerLevelBp, Level);
    return LDSkillGrowthDetail::GrowSet(Authored, Factor, Factor, Out);
}

bool LDSkillGrowth::GrowDelivery(const FLDDemoAbilityDefinition& Ability, const FLDDemoContentParameters& Parameters,
    uint8 Level, FLDDemoAbilityValues& Out)
{
    const int64 Factor = FactorBp(Parameters.SkillGrowthPerLevelBp, Level);
    const int64 DamageFactor = LDProgression::CraftedSlot(Ability) == INDEX_NONE
        ? Factor : FactorBp(Parameters.BlankDamageGrowthPerLevelBp, Level);
    return LDSkillGrowthDetail::GrowSet(Ability.Values, Factor, DamageFactor, Out);
}
