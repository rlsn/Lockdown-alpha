#pragma once
#include "CoreMinimal.h"
#include "Combat/LDCombatTypes.h"

struct FLDDemoContentParameters;

// #147 build v7 keywords (docs/systems/COMBAT_AND_GROWTH.md, "构筑 v7 战斗原语"): the shared breach and burn records of
// one target life. Pure rules over primitive values; the director applies them to its body records.

// The approved keyword terms (COMBAT.Breach*, COMBAT.Burn*).
struct LOCKDOWN_API FLDKeywordTerms
{
    int64 BreachPerStackP2 = 0;
    // A stack takes max(BreachPerStackP2, this share of the target's resistance) (COMBAT.BreachResistRatio).
    int64 BreachResistRatioBp = 0;
    int32 BreachMaxStacks = 0;
    int64 BreachMs = 0;
    int64 BurnPerSecP2 = 0;
    int64 BurnAPRatioBp = 0;
    int64 BurnTickMs = 0;
    int64 BurnMs = 0;
    int32 BurnMaxStacks = 0;
    // A learned skill's burn: each of the first BurnSkillStacks layers (COMBAT.BurnMaxStacks, before any card raises the
    // cap) ticks at max(the flat rate, BurnSkillRatioPerSec x the skill's damage row) per second (COMBAT.BurnSkillRatioPerSec).
    int64 BurnSkillRatioPerSecBp = 0;
    int32 BurnSkillStacks = 0;
    // The burn's fixed part uses the same segmented skill growth as learned abilities.
    int64 SkillGrowthPerLevelBp = 0;

    static FLDKeywordTerms From(const FLDDemoContentParameters& Parameters);
};

// The one breach of a target life (D12): every source adds stacks to it, each stack takes BreachPerStack off resistance,
// and a new stack restarts the whole group. Breach layers stay when their source leaves (they are no damage).
struct FLDCombatSharedBreach
{
    int32 Stacks = 0;
    int64 ExpiresAtMs = 0;
};

// One burn layer (#198, CONTENT_AND_BALANCE §4.4): who applied it (damage, kill and assist credit) and the applier's level
// and AP snapshotted when applied; its damage per second is BurnLayerPerSecondP2(Level, SourceAPP2) (3 x G(L) + 3% AP).
// Every layer keeps its own timer: it ticks every BurnTickMs from its application, the last tick at ExpiresAtMs.
struct FLDCombatBurnLayer
{
    FGuid SourceEntity;
    FLDCombatBodyRef SourceBody;
    FGuid CreditOwner;
    FLDCombatSourceRef Source;
    int32 Level = 1;
    int64 SourceAPP2 = 0;
    // The damage row of the learned skill that applied this layer (FLDElementApplier::SkillRowP2); 0 for any other applier.
    int64 SkillRowP2 = 0;
    int64 ExpiresAtMs = 0;
    int64 NextTickAtMs = 0;
};

// The fire of a target life: up to BurnMaxStacks independent layers; at the cap a new layer replaces the one that ends first.
struct FLDCombatBurn
{
    TArray<FLDCombatBurnLayer> Layers;   // application order
};


// One tick's (or one early settle's) damage of every layer of one applier and source.
struct FLDBurnTickShare
{
    FGuid SourceEntity;
    FLDCombatBodyRef SourceBody;
    FGuid CreditOwner;
    FLDCombatSourceRef Source;
    int64 DamageP2 = 0;
};

namespace LDCombatKeywords
{
    LOCKDOWN_API int32 BreachStacks(const FLDCombatSharedBreach& Breach, int64 AtMs);
    // Adds Stacks up to the cap and restarts the whole group (a full group only restarts); a lapsed group starts over.
    // False for a non-positive count or unusable terms (nothing changes then).
    LOCKDOWN_API bool ApplyBreach(FLDCombatSharedBreach& Breach, int32 Stacks, int64 AtMs, const FLDKeywordTerms& Terms);
    // The resistance the active stacks take away at their flat floor (BreachPerStackP2 each).
    LOCKDOWN_API int64 BreachFlatP2(const FLDCombatSharedBreach& Breach, int64 AtMs, const FLDKeywordTerms& Terms);
    // What one stack takes off ResistanceP2: max(BreachPerStackP2, BreachResistRatioBp of it).
    LOCKDOWN_API int64 BreachPerStackP2(int64 ResistanceP2, const FLDKeywordTerms& Terms);
    // The resistance a hit meets: ResistanceP2 less every active stack's cut, never below zero.
    LOCKDOWN_API int64 BreachedResistanceP2(int64 ResistanceP2, const FLDCombatSharedBreach& Breach, int64 AtMs,
        const FLDKeywordTerms& Terms);
    // Clears a lapsed group (half-open at ExpiresAtMs); true when it ended.
    LOCKDOWN_API bool ExpireBreach(FLDCombatSharedBreach& Breach, int64 AtMs);

    // Per-second damage of one layer: G(L) x BurnPerSec + BurnAPRatio x AP, floored to P2 (G(L) of LDSkillGrowth with
    // SKILL.GrowthPerLevel; skill amounts already arrive grown through FLDDemoContentSnapshot::FindValues).
    LOCKDOWN_API int64 BurnLayerPerSecondP2(int32 Level, int64 SourceAPP2, const FLDKeywordTerms& Terms);
    // A layer's per-second damage at Index in FLDCombatBurn::Layers (application order): the flat rate, or for one of the
    // first BurnSkillStacks layers max(flat, BurnSkillRatioPerSec x its SkillRowP2).
    LOCKDOWN_API int64 BurnLayerRateP2(const FLDCombatBurnLayer& Layer, int32 Index, const FLDKeywordTerms& Terms);
    // One tick of one layer: floor(BurnLayerRateP2 x BurnTickMs / 1000).
    LOCKDOWN_API int64 BurnLayerTickP2(const FLDCombatBurnLayer& Layer, int32 Index, const FLDKeywordTerms& Terms);
    // Ticks a layer still owes (its next tick through its last one).
    LOCKDOWN_API int32 BurnLayerTicksLeft(const FLDCombatBurnLayer& Layer, const FLDKeywordTerms& Terms);
    LOCKDOWN_API bool BurnActive(const FLDCombatBurn& Burn, int64 AtMs);
    // The latest layer end (the observed status expiry); 0 without layers.
    LOCKDOWN_API int64 BurnExpiresAtMs(const FLDCombatBurn& Burn);
    // The earliest due tick of any layer; MAX_int64 without layers.
    LOCKDOWN_API int64 NextBurnTickAtMs(const FLDCombatBurn& Burn);
    // Adds Count layers of Layer's applier, each with its own BurnMs timer from AtMs (first tick one BurnTickMs later);
    // at the cap each replaces the layer that ends first. False for bad input (nothing changes then).
    LOCKDOWN_API bool ApplyBurn(FLDCombatBurn& Burn, const FLDCombatBurnLayer& Layer, int32 Count, int64 AtMs,
        const FLDKeywordTerms& Terms);
    // The earliest tick due at or before AtMs: every layer ticking at that instant, merged per applier and source (first
    // layer order) into Out, advanced, and finished layers removed. False when no tick is due (Out empty).
    LOCKDOWN_API bool PopBurnTick(FLDCombatBurn& Burn, int64 AtMs, const FLDKeywordTerms& Terms, int64& OutTickAtMs,
        TArray<FLDBurnTickShare>& Out);
    // Every tick the layers still owe, merged per applier and source: the early settle of a consumed fire.
    LOCKDOWN_API void BurnRemainingShares(const FLDCombatBurn& Burn, const FLDKeywordTerms& Terms, TArray<FLDBurnTickShare>& Out);
    // Removes layers whose last tick has passed; true when any ended.
    LOCKDOWN_API bool ExpireBurn(FLDCombatBurn& Burn, int64 AtMs);
    // A leaving applier's layers end with it (POLICY.SourceLeave); returns the removed count.
    LOCKDOWN_API int32 RemoveBurnSource(FLDCombatBurn& Burn, const FGuid& Source);

    // Earliest fraction (0..1) of From->To at which a moving point comes within Reach of Centre (planar); false when never.
    LOCKDOWN_API bool SegmentEntry(const FVector& From, const FVector& To, const FVector& Centre, double Reach, double& OutFraction);
}
