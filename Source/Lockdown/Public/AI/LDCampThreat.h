#pragma once

#include "CoreMinimal.h"
#include "AI/LDOpponentPolicy.h"

// The owner's read of a camp (APP_SPEC camp threat): the AI's camp cost model (LDOpponentPolicy::EstimateSpeciesCost) for
// the viewer's own level, attributes and build against one species' full camp at its stage, from full health.
// Can: feasible and the HP lost under CAMP.ThreatRiskyHPLoss of the max; Risky: feasible and under CAMP.ThreatCannotHPLoss;
// Cannot: not feasible or more.
enum class ELDCampThreat : uint8 { Unknown, Can, Risky, Cannot };

struct FLDProgressionView;
struct FLDCombatOwnerView;

// The owner's verdicts, kept until the own build revision, level or max HP changes (a level-up or build change), keyed by
// species and stage (a respawned camp at a new stage is a new key). Never per frame.
class LOCKDOWN_API FLDCampThreatCache
{
public:
    // Refreshes the viewer from its own views; false while they are unusable (every verdict then reads Unknown).
    bool Observe(const FLDProgressionView& Progression, const FLDCombatOwnerView& Combat, const FLDDemoContentSnapshot& Catalog);
    ELDCampThreat Verdict(const FLDDemoMonsterDefinition& Species, uint8 Stage);
    // The worst verdict over every species of Tier at Stage: a camp site whose species is not seen.
    ELDCampThreat TierVerdict(ELDDemoCampTier Tier, uint8 Stage);

private:
    const FLDDemoContentSnapshot* Catalog = nullptr;
    bool bSelf = false;
    uint64 BuildRevision = MAX_uint64;
    uint8 Level = 0;
    int64 MaxHpP2 = 0;
    FLDOpponentSelf Self;
    TMap<uint32, ELDCampThreat> Verdicts;
};

namespace LDCampThreat
{
    LOCKDOWN_API ELDCampThreat Classify(const FLDCampCostEstimate& Estimate, int64 MaxHpP2, const FLDDemoContentParameters& Parameters);
    LOCKDOWN_API ELDCampThreat Judge(const FLDOpponentSelf& Self, const FLDDemoMonsterDefinition& Species, uint8 Stage,
        const FLDDemoContentSnapshot& Catalog);
    // The bare reference build at Level: every point the level has earned spread evenly over the stats in design order
    // (the remainder to the first ones), no cards, no learned skills.
    LOCKDOWN_API bool ReferenceSelf(uint8 Level, const FLDDemoContentSnapshot& Catalog, FLDOpponentSelf& Out);
    // The lowest level 1..MaxLevel at which the reference build reads Can for this species at Stage; MaxLevel + 1 when none.
    LOCKDOWN_API int32 RecommendedLevel(const FLDDemoMonsterDefinition& Species, uint8 Stage, const FLDDemoContentSnapshot& Catalog);
    // RecommendedLevel, computed once per catalog, species and stage in this process.
    LOCKDOWN_API int32 CachedRecommendedLevel(const FLDDemoMonsterDefinition& Species, uint8 Stage, const FLDDemoContentSnapshot& Catalog);
    // The badge figure: the level, or "16+" past the top.
    LOCKDOWN_API FString LevelText(int32 Recommended, const FLDDemoContentSnapshot& Catalog);
    // Badge outline and figure colour of a verdict: can #5BD67A, risky #FFC53D, cannot #FF4D4F; Unknown is white.
    LOCKDOWN_API FLinearColor Ink(ELDCampThreat Threat);
}
