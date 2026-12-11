#pragma once

#include "CoreMinimal.h"
#include "Framework/LDPacingTypes.h"

struct FLDDemoContentParameters;
struct FLDDemoContentDefinitions;
struct FLDDemoMonsterDefinition;
struct FLDInstalledCardTerm;
enum class ELDDemoCampTier : uint8;
enum class ELDDemoEffectOp : uint16;
enum class ELDDemoElement : uint8;

// One camp card a camp spawn carries: a body card from the camp cards and, for an element card, the element it holds.
struct FLDCampCard
{
    FName CardId;
    ELDDemoElement Element = ELDDemoElement(0);
    bool operator==(const FLDCampCard& Other) const { return CardId == Other.CardId && Element == Other.Element; }
};

// #97 camp growth (CONTENT_AND_BALANCE §6.2): a camp life takes stage
// min(CAMP.GrowthMaxStage, field segment index * CAMP.GrowthStagesPerSegment) when it spawns and keeps it for that whole life,
// through return resets, until it dies. Each stage adds a fixed share of the base HP, attack and XP reward
// (floor in their stored units) and a flat resist bonus. The Boss is not a camp and stays at stage 0.
// App Spec §5 tier opening: Upper camps first stand in timed field segment CAMP.UpperOpenSegment, Elite camps in
// CAMP.EliteOpenSegment and Ancient camps in CAMP.AncientOpenSegment (1-based); before that their anchors stand in as a lower
// tier (StandInTier: Upper as Low, Elite and Ancient as Mid; World/LDCampLifecycle.h lineups).
namespace LDCampGrowth
{
    // The field segment index of a camp spawned at this field progress: the timed segments it has ended (0..2), the final
    // field 3. A rest belongs to the segment that follows it.
    LOCKDOWN_API uint8 FieldSegment(const FLDDemoContentParameters& Parameters, int64 SinceMatchStartMs);
    // Stage of a camp spawned at this field progress. Progress within the same segment leaves it unchanged.
    LOCKDOWN_API uint8 Stage(const FLDDemoContentParameters& Parameters, int64 SinceMatchStartMs);
    // Stage of a camp spawned in field segment Segment (Stage is this of FieldSegment).
    LOCKDOWN_API uint8 SegmentStage(const FLDDemoContentParameters& Parameters, uint8 Segment);
    // Whether camps of Tier stand as themselves in field segment Segment (0-based); Low, Mid and High always do.
    LOCKDOWN_API bool TierOpen(const FLDDemoContentParameters& Parameters, ELDDemoCampTier Tier, uint8 Segment);
    // Whether Tier opens in a later segment (Upper, Elite, Ancient) and stands in as a lower tier before it (StandInTier).
    LOCKDOWN_API bool Gated(ELDDemoCampTier Tier);
    // Camp rebalance v2 (PO 2026-12-11): the tier an unopened camp of Tier stands as: Upper as Low, Elite and Ancient as Mid;
    // every other tier as itself.
    LOCKDOWN_API ELDDemoCampTier StandInTier(ELDDemoCampTier Tier);
    // Spec §11.2: whether a spawn of Tier may carry an affix and so reserves a teambuild slot (High and above; Low, Mid and
    // the Boss never).
    LOCKDOWN_API bool CarriesAffix(ELDDemoCampTier Tier);
    // The approved opening (1-based segment) of every gated tier names a timed field segment.
    LOCKDOWN_API bool ValidOpenings(const FLDDemoContentParameters& Parameters);
    // A camp tier's difficulty rank, Low 0 < Mid < High < Upper < Elite < Ancient 5 (the enum values are append-only, not
    // ordered); INDEX_NONE for the Boss.
    LOCKDOWN_API int32 TierRank(ELDDemoCampTier Tier);
    // The camp tier the content names (case-sensitive Low, Mid, High, Upper, Elite or Ancient); false for anything else.
    LOCKDOWN_API bool ParseTier(const FString& Text, ELDDemoCampTier& Out);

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

    // Camp cards. A camp spawn carries at most MaxCards; card levels stop at the top level.
    inline constexpr int64 MaxCards = 3;
    inline constexpr int64 MaxCardLevel = 16;
    // The body-card operations that run on a camp member: they read only the holder's hits, HP and final stats. Momentum,
    // combo, dash, skill, growth and milestone operations need contender state a camp member does not have.
    LOCKDOWN_API bool CampCardOp(ELDDemoEffectOp Op);
    // How many camp cards a spawn of Tier carries (Low camps and the Boss none).
    LOCKDOWN_API int32 CardCount(const FLDDemoContentParameters& Parameters, ELDDemoCampTier Tier);
    // The level a camp spawn's cards take at its growth stage.
    LOCKDOWN_API uint8 CardLevel(const FLDDemoContentParameters& Parameters, uint8 Stage);
    // Draws Tier's cards from the camp cards without repeats, each uniformly among the cards still undrawn, and an element
    // card's element uniformly among its choices. False (Error set) when the content has too few camp cards.
    LOCKDOWN_API bool RollCards(const FLDDemoContentDefinitions& Content, ELDDemoCampTier Tier, FRandomStream& Random,
        TArray<FLDCampCard>& Out, FString& Error);
    // The installed-card rows a camp member holds for Cards at Stage (body rows, serials from 1).
    LOCKDOWN_API TArray<FLDInstalledCardTerm> CardTerms(const FLDDemoContentParameters& Parameters, const TArray<FLDCampCard>& Cards,
        uint8 Stage);
}
