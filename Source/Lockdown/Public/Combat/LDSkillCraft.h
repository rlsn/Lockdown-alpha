#pragma once

#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"

struct FLDAttributeProjection;
class FLDDemoContentSnapshot;

// Modular skill crafting: a crafted Q/W/E skill is one delivery blank (FLDDemoAbilityDefinition::bCrafted) plus the build
// cards (ELDCardForm::Build) installed on it. Compose folds the cards' payload and bound costs into the blank's release
// terms; the release, hit, element and area code then runs the result like any other active.
//
// The result never depends on the order the cards were installed or received in: every merge rule is commutative.
// Copies of one card are separate cards, so a second copy adds its payload and its costs again.
namespace LDSkillCraft
{
    // The payload operations a build card adds to every hit of its host (the rest of a build card is a workshop modifier
    // such as reshape or cooldown_cost, handled by the existing card handlers, or its craft_cost).
    LOCKDOWN_API bool IsPayloadOp(ELDDemoEffectOp Op);

    // Whether a host of this delivery can deliver Op to the bodies it hits.
    LOCKDOWN_API bool Delivers(ELDDemoTargetMode Mode, ELDDemoEffectOp Op);

    // Whether every payload operation of Card can be delivered by a host of this delivery. A card that does not fit is
    // refused before it is installed; it is never installed to do nothing.
    LOCKDOWN_API bool Fits(ELDDemoTargetMode Mode, const FLDDemoCardDefinition& Card);

    // The flat momentum the copy's craft_cost adds to its host (0 without one).
    LOCKDOWN_API int64 MomentumCostP2(const FLDDemoCardDefinition& Card);

    // Folds one installed copy's level-grown effects into the host's terms:
    //   damage      base and every ratio add into the one package of the hit;
    //   burn/breach stacks add;
    //   slow        the strongest ratio, durations add;
    //   stun        durations add (the shared control diminishing still applies when it lands);
    //   knockback   distances add, the longest travel time;
    //   wet/electrify/chill/rot  the element is present once however many copies name it (rot keeps its longest terms);
    //   craft_cost  momentum, cooldown and windup add.
    // False (with Error) when a payload operation cannot be delivered by Mode or an amount overflows.
    LOCKDOWN_API bool AddCopy(ELDDemoTargetMode Mode, TConstArrayView<FLDDemoEffectDefinition> Effects,
        FLDDemoAbilityValues& Values, int64& WindupMs, FString& Error);

    // Folds every build card installed on Active (FLDAttributeProjection::InstalledCards) into the host's terms.
    LOCKDOWN_API bool Compose(const FLDAttributeProjection& Projection, FName Active, const FLDDemoContentSnapshot& Content,
        ELDDemoTargetMode Mode, FLDDemoAbilityValues& Values, int64& WindupMs, FString& Error);
}
