#pragma once

#include "CoreMinimal.h"
#include "Vision/LDViewTypes.h"
#include "Development/LDDemoContentDefinitions.h"

// The public look of one cast, layered like the crafted skill (docs/systems/VFX.md, AUDIO_AND_FEEL.md): its delivery picks
// the cast motion and the carrier, its elements tint it (the main element colours, the others accent), its payload adds the
// effect modules and its tier the weight of its warning and impact. Combat fills it from the composed release terms for every
// observer (FLDObservedCastView); the own client composes the same from its own build. Presentation keys on it, never on an
// ability id.
namespace LDCastLook
{
    // The payload modules of a release (FLDObservedCastView::Ops).
    enum EOp : uint8 { Knockback = 1, Pull = 2, Stun = 4, Slow = 8, Zone = 16, Obstacle = 32, Trap = 64, Guard = 128 };
    // The weight of a release: no damage, a damaging strike, or a heavy one (it stuns, knocks back or pulls).
    enum class ETier : uint8 { None, Strike, Heavy };

    // The element an effect operation applies (None for every other operation).
    LOCKDOWN_API ELDDemoElement ElementOf(ELDDemoEffectOp Op);
    // The main build card among a crafted skill's cards (one entry per copy): the most copies, ties to the lowest native id;
    // null without a build card.
    LOCKDOWN_API const FLDDemoCardDefinition* MainCard(TConstArrayView<const FLDDemoCardDefinition*> Cards);
    // The public elements of a crafted skill (LDObservation::MainElementOf packing): every element its build cards apply;
    // the main one is the main card's lowest element, else the lowest of them all.
    LOCKDOWN_API uint8 ElementsOf(TConstArrayView<const FLDDemoCardDefinition*> Cards);
    // Whether a packed elements byte carries Element (as main or accent).
    LOCKDOWN_API bool Carries(uint8 Packed, ELDDemoElement Element);
    // The accent elements of a packed byte, in element order.
    LOCKDOWN_API TArray<ELDDemoElement, TInlineAllocator<5>> Accents(uint8 Packed);
    inline ELDDemoElement MainElement(uint8 Packed) { return static_cast<ELDDemoElement>(LDObservation::MainElementOf(Packed)); }

    // The look of one release from its composed terms (AreaBp: the reshapes' area multiplier) and the build cards on it.
    LOCKDOWN_API FLDObservedCastView Compose(const FLDDemoTargetDefinition& Target, const FLDDemoAbilityValues& Values, int64 AreaBp,
        TConstArrayView<const FLDDemoCardDefinition*> Cards);

    inline bool IsCast(const FLDObservedCastView& Cast) { return Cast.Delivery != 0; }
    inline ELDDemoTargetMode Delivery(const FLDObservedCastView& Cast) { return static_cast<ELDDemoTargetMode>(Cast.Delivery - 1); }
    inline ETier TierOf(const FLDObservedCastView& Cast) { return static_cast<ETier>(Cast.Tier); }
    inline bool Has(const FLDObservedCastView& Cast, EOp Op) { return (Cast.Ops & Op) != 0; }
}
