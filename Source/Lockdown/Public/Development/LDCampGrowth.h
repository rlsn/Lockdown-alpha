#pragma once

#include "CoreMinimal.h"
#include "Framework/LDPacingTypes.h"

struct FLDDemoContentParameters;
struct FLDDemoMonsterDefinition;
enum class ELDDemoCampTier : uint8;

// #97 camp growth (CONTENT_AND_BALANCE §6.2): a camp life takes stage
// min(CAMP.GrowthMaxStage, field segment index * CAMP.GrowthStagesPerSegment) when it spawns and keeps it for that whole life,
// through return resets, until it dies. Each stage adds a fixed share of the base HP, attack and XP reward
// (floor in their stored units) and a flat resist bonus. The Boss is not a camp and stays at stage 0.
// App Spec §5 tier opening: Elite camps first stand in timed field segment CAMP.EliteOpenSegment and Ancient camps in
// CAMP.AncientOpenSegment (1-based); before that their anchors stand as High camps (World/LDCampLifecycle.h lineups).
namespace LDCampGrowth
{
    // The field segment index of a camp spawned at this field progress: the timed segments it has ended (0..2), the final
    // field 3. A rest belongs to the segment that follows it.
    LOCKDOWN_API uint8 FieldSegment(const FLDDemoContentParameters& Parameters, int64 SinceMatchStartMs);
    // Stage of a camp spawned at this field progress. Progress within the same segment leaves it unchanged.
    LOCKDOWN_API uint8 Stage(const FLDDemoContentParameters& Parameters, int64 SinceMatchStartMs);
    // Whether camps of Tier stand as themselves in field segment Segment (0-based); Low and High always do.
    LOCKDOWN_API bool TierOpen(const FLDDemoContentParameters& Parameters, ELDDemoCampTier Tier, uint8 Segment);
    // The approved opening (1-based segment) of every gated tier names a timed field segment.
    LOCKDOWN_API bool ValidOpenings(const FLDDemoContentParameters& Parameters);

    // Base monster combat values at Stage. False (Error set) for a stage past the cap or an arithmetic overflow.
    LOCKDOWN_API bool ScaleBody(const FLDDemoContentParameters& Parameters, const FLDDemoMonsterDefinition& Base, uint8 Stage,
        FLDDemoMonsterDefinition& Out, FString& Error);
    // Spec §11.2/§11.3 (P6): a spawn's own terms on top of its growth stage: the bonus affix's HP, the overtime affix's attack
    // speed, and the second-hand dealer's approved HP and move speed (it never attacks). False on an overflow.
    LOCKDOWN_API bool ApplySpawnTerms(const FLDDemoContentParameters& Parameters, ELDCampAffix Affix, bool bPeddler,
        FLDDemoMonsterDefinition& InOut, FString& Error);

    // Per-life XP reward of Base at Stage.
    LOCKDOWN_API bool RewardXP(const FLDDemoContentParameters& Parameters, const FLDDemoMonsterDefinition& Base, uint8 Stage,
        int64& Out);
}
