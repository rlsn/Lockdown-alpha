#pragma once

#include "CoreMinimal.h"

struct FLDDemoEffectDefinition;
struct FLDDemoAbilityValues;
struct FLDDemoAbilityDefinition;
struct FLDDemoContentParameters;

// Linear level growth applies to fixed amounts, not coefficients, costs, momentum grants, durations, ranges or stacks.
namespace LDSkillGrowth
{
    // G(L) in basis points; 0 for a level below 1 or a negative step.
    LOCKDOWN_API int64 FactorBp(int64 PerLevelBp, uint8 Level);
    // Floor of AmountP2 x FactorBp / 10000; false on overflow or a negative amount.
    LOCKDOWN_API bool GrowP2(int64 AmountP2, int64 FactorBp, int64& Out);
    // The fixed amounts of a skill effect that grow: its base amount (damage, shield, heal, empowered or periodic damage),
    // except a momentum grant and a card's conversion steps.
    LOCKDOWN_API bool GrowEffect(const FLDDemoEffectDefinition& Authored, int64 FactorBp, FLDDemoEffectDefinition& Out);
    // The AD/AP/max-HP coefficients of an effect times RatioBp; false on overflow.
    LOCKDOWN_API bool ScaleRatios(FLDDemoEffectDefinition& InOut, int64 RatioBp);
    // Every effect of Values: its growing amounts times BaseBp and its ratios times RatioBp (a share of a release).
    LOCKDOWN_API bool ScaleValues(FLDDemoAbilityValues& InOut, int64 BaseBp, int64 RatioBp);
    // Generic growth for card effects.
    LOCKDOWN_API bool GrowValues(const FLDDemoAbilityValues& Authored, int64 PerLevelBp, uint8 Level, FLDDemoAbilityValues& Out);
    // Grow the delivery before composition: only a Q/W/E blank's own damage uses the dedicated step.
    LOCKDOWN_API bool GrowDelivery(const FLDDemoAbilityDefinition& Ability, const FLDDemoContentParameters& Parameters,
        uint8 Level, FLDDemoAbilityValues& Out);
}
