#pragma once

#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"

// The quantities of a release that modifier cards grow (docs/systems/SKILL_ARCHITECTURE.md). One table says which fields of
// a release carry which quantity; a modifier names the quantity and never lists effects itself. The caller keeps its own
// arithmetic and order (rounding is part of the rules).
enum class ELDQty : uint8
{
    // How far the release gets: the cast range, or the caster's own dash and recoil.
    Reach,
    // How wide it is: flight radius, line width, cone length, area, ring and creation sizes.
    Area,
};

namespace LDQuantity
{
    using FCmField = FLDDemoRational FLDDemoEffectDefinition::*;

    // The distance fields of Op that carry Qty; empty when it carries none.
    LOCKDOWN_API TConstArrayView<FCmField> EffectFields(ELDDemoEffectOp Op, ELDQty Qty);

    // Whether a release of Mode counts its caster's own moves as Reach, and whether it counts its cast range.
    LOCKDOWN_API bool MovesTakeReach(ELDDemoTargetMode Mode);
    LOCKDOWN_API bool CastRangeTakesReach(ELDDemoTargetMode Mode);

    // Visits the target fields carrying Qty for this target's mode.
    LOCKDOWN_API void ForEachTarget(ELDQty Qty, FLDDemoTargetDefinition& Target, TFunctionRef<void(FLDDemoRational&)> Visit);

    // Visits every effect field carrying Qty, in effect order then field order.
    LOCKDOWN_API void ForEachEffect(ELDQty Qty, FLDDemoAbilityValues& Values,
        TFunctionRef<void(FLDDemoEffectDefinition&, FLDDemoRational&)> Visit);
}
