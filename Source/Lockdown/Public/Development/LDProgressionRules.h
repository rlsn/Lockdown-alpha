#pragma once

#include "CoreMinimal.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDMatchTimeline.h"

class FLDDemoContentSnapshot;
struct FLDBuildProjectionInput;
struct FLDDemoProgressionDefinition;
struct FLDDemoContentParameters;
struct FLDDemoContentDefinitions;

// #198 persistent contender build owned by ALDDevelopmentDirector (PEE §3). Level is stored once here; points are
// derived from the level and XP (LDProgression::EarnedPoints), only their allocation is stored.
struct FLDLearnedActive
{
    FName Id;
    // 0 = Q, 1 = W, 2 = E.
    uint8 Slot = 0;
    // The branch path chosen by RankUpSkill; its rank follows from it (None = rank 1). Forgetting or replacing the active
    // drops the entry, so its spent skill points come back (LDProgression::SkillPoints).
    ELDSkillBranch Branch = ELDSkillBranch::None;
};

// Spec §6.1: where an installed card sits (Kind None = in the library): one learned skill (by id), the D dash or the body
// (which carries the basic attack); a medal sits in the element slot of a skill or the body. Element is the chosen element of
// a card that offers element choices (Y25).
struct FLDCardTarget
{
    ELDCardTargetKind Kind = ELDCardTargetKind::None;
    FName Active;
    ELDDemoElement Element = ELDDemoElement::None;

    bool operator==(const FLDCardTarget& Other) const
    {
        return Kind == Other.Kind && Active == Other.Active && Element == Other.Element;
    }
    bool IsEmpty() const { return *this == FLDCardTarget(); }
};

// One owned card; copies of one definition are separate cards (each its own serial and capacity slot).
struct FLDCardInstance
{
    uint16 Serial = 0;
    FName Id;
    // The offer ordinal that gave it; 0 for a DEV fixture card.
    uint16 OfferOrdinal = 0;
    FLDCardTarget Target;
    // Same-element medal fusion tier (1..3 when installed as a medal; always 1 in the library and on ordinary cards).
    uint8 Tier = 1;

    bool IsInstalled() const { return Target.Kind != ELDCardTargetKind::None; }
};

struct LOCKDOWN_API FLDGrowthBuild
{
    uint8 Level = 1;
    // Allocated points, one count per stat in the stats' design order (StatsInDesignOrder; LDProgression::StartBuild sizes it).
    TArray<int32> StatPoints;
    // Learned Q/W/E actives sorted by slot; one per slot and per id.
    TArray<FLDLearnedActive> Actives;
    // Chosen actives waiting to be learned (待学图纸), sorted by id; never a learned id.
    TArray<FName> PendingBlueprints;
    // #198 session D: points paid by PK settlements (participation, winner share, betting pool) and for skipping an active
    // or card offer. Unspent until allocated.
    int64 AwardedPoints = 0;
    // Spec §3.13: stat points paid in the rest shop. They leave the unspent points for good; a respec never returns them.
    int64 ShopSpentPoints = 0;
    // Owned cards sorted by serial; NextCardSerial is the serial of the next card received (never reused in a match).
    TArray<FLDCardInstance> Cards;
    uint16 NextCardSerial = 1;
    // Independent of the ordinary workshop capacity, actives and pending blueprints.
    FLDFinalModSelection FinalMod;
    // DEV only (breakout presets and the DEV test grant): extra skill points beyond the level's; 0 in play.
    int32 DevSkillPoints = 0;
    // Spec §3.13: skill points bought in the rest shop (at most SHOP.SkillPointMaxPerMatch per match).
    int32 BoughtSkillPoints = 0;
    // Random element medals bought in the rest shop (at most SHOP.MedalMaxPerMatch per match).
    int32 BoughtMedals = 0;
    // Spec §11.2: skill points from clearing an audit-affix camp (at most AFFIX.AuditSkillPointsMax per match).
    int32 AffixSkillPoints = 0;
    uint64 Revision = 1;

    const FLDLearnedActive* FindActive(FName Id) const;
    // Index into Actives of the active in Slot, or INDEX_NONE.
    int32 ActiveInSlot(uint8 Slot) const;
    bool HasBlueprint(FName Id) const;
    const FLDCardInstance* FindCard(uint16 Serial) const;
    FLDCardInstance* FindCard(uint16 Serial);
    // Sum of StatPoints; false on a negative count or an overflow.
    bool SpentPoints(int64& Out) const;
};

// The one current offer of the active opportunity queue: up to three distinct actives drawn for opportunity Ordinal.
struct FLDActiveOfferState
{
    FGuid OfferId;
    uint8 Ordinal = 0;
    TArray<FName> Options;
    uint64 Revision = 0;
    uint64 GeneratedBuildRevision = 0;
};

// One consumed active opportunity, kept for the whole match (dedupe of a consumed offer and telemetry).
struct FLDActiveOpportunityRecord
{
    uint8 Ordinal = 0;
    FGuid OfferId;
    FName Chosen;
    uint64 RequestId = 0;
};

// Spec §6.4: the current card offer. Options are fixed until the offer is taken, skipped or rerolled (a reroll keeps the
// whole offer); Rerolls counts this ordinal's rerolls (its seed index).
struct FLDCardOfferState
{
    FGuid OfferId;
    uint16 Ordinal = 0;
    ELDCardOfferSource Source = ELDCardOfferSource::None;
    TArray<FName> Options;
    uint64 Revision = 0;
    uint32 Rerolls = 0;
};

// Spec §3.13: one rest shop slot of the current stock.
struct FLDShopSlot
{
    ELDShopItemKind Kind = ELDShopItemKind::None;
    FName Definition;
    bool bSold = false;
};

// The contender's rest shop: the current stock (SHOP.SkillSlots skills, then SHOP.CardSlots cards), drawn at every mid-match rest
// start and by each refresh; Refreshes counts this rest's refreshes (the price rises with them), Stocks every stock of the
// match (its seed index). Revision advances with every restock and purchase.
struct FLDShopState
{
    bool bStocked = false;
    // Spec §11.1 sale day: every price of this shop is DAILY.SalePriceScale (rounded up).
    bool bSale = false;
    uint64 Revision = 0;
    TArray<FLDShopSlot> Slots;
    int32 Refreshes = 0;
    uint32 Stocks = 0;
};

// One immutable final-rest offer; the selected rule and its binding live in FLDGrowthBuild.
struct FLDFinalModState
{
    FGuid OfferId;
    TArray<FName> Options;
    bool bLocked = false;

    bool IsPending() const { return OfferId.IsValid() && !bLocked; }
};

struct FLDProgressionState
{
    int64 CumulativeXP = 0;
    uint64 Revision = 1;
    // Active opportunities are the ordinals 1..ActiveEarned in the order they were earned; the queue head is
    // ActiveConsumed + 1. Ordinal 1 is the opening one granted by BeginMatch; each level of
    // progression.active_offer_levels reached adds one more, so ActiveEarned == LDProgression::ActiveOpportunitiesAt(level).
    uint8 ActiveEarned = 0;
    uint8 ActiveConsumed = 0;
    // The head's offer; unset while the queue is empty or no active is eligible for the head.
    TOptional<FLDActiveOfferState> Offer;
    uint64 LastOfferRevision = 0;
    TArray<FLDActiveOpportunityRecord> Records;
    // Spec §6.4 card offer queue: the sources of the earned and unresolved offers, head first; CardOffersEarned numbers them
    // (the head's ordinal is CardOffersEarned - CardQueue.Num() + 1). The head's offer is drawn once the opening opportunity is
    // resolved.
    TArray<ELDCardOfferSource> CardQueue;
    uint16 CardOffersEarned = 0;
    TOptional<FLDCardOfferState> CardOffer;
    uint64 LastCardOfferRevision = 0;
    // CARDS.FreeRerolls at match start plus CARDS.RerollsPerRest at each mid-match rest, and the ones used.
    int32 CardRerollsGranted = 0;
    int32 CardRerollsUsed = 0;
    // #198 G: high-tier camp blueprints held because no active was eligible, and how many were ever held (seed index).
    uint8 HeldBlueprints = 0;
    uint32 HeldBlueprintsEver = 0;
    // #198 G: every field reward received, oldest first.
    TArray<FLDFieldRewardView> FieldRewards;
    // The final mod offer and the build lock it ends in.
    FLDFinalModState FinalMod;
    bool bExtraFinalModCard = false;
    // Spec §3.13 the rest shop.
    FLDShopState Shop;
    // Issue #330 §6.1: PvP kill card offers granted per field segment (cap 2 per segment; overflow grants +2 stat points).
    // Contender kills rewarded in each field segment: the first PvPKillOffers pay a card offer, the next
    // PvPKillPoints pay one stat point each, later ones pay neither.
    uint8 PvPKillsInSegment[4] = {};

    uint8 QueuedActiveOpportunities() const { return ActiveEarned - ActiveConsumed; }
};

namespace LDProgression
{
    // App Spec §4.1: per field segment, the first two contender kills each pay a card offer and the next three one stat
    // point each.
    inline constexpr uint8 PvPKillOffers = 2;
    inline constexpr uint8 PvPKillPoints = 3;

    struct FRewardAmounts
    {
        int64 XP = 0;
    };

    struct FExperienceChange
    {
        int64 NewXP = 0;
        uint8 LevelBefore = 0;
        uint8 LevelAfter = 0;
        uint8 ActiveEarnedAfter = 0;
    };

    // Where the match is for a build command (ALDGameMode::ReadBuildStage): Live on the field segments; Rest in a rest
    // build window (the build/training windows and the payout); RestLocked in the other rest steps (draw, betting, PK,
    // settlement, return countdown), which close only the NPC services (#222); Closed otherwise (results and every other
    // phase).
    enum class EMatchStage : uint8 { Live, Rest, RestLocked, Closed };

    // The server's view of one contender when a build command commits.
    struct FBuildContext
    {
        EMatchStage Stage = EMatchStage::Closed;
        ELDLifePhase LifePhase = ELDLifePhase::Unspawned;
        // On the field, resting in a dorm out of combat: a held blueprint may replace a learned skill there.
        bool bDormRested = false;
    };

    enum class ELDCardRarity : uint8 { Common = 0, Rare = 1, Legendary = 2 };
    LOCKDOWN_API ELDCardRarity CardRarityOf(int32 DropWeight);
    LOCKDOWN_API ELDCardRarity CardRarity(const FLDDemoContentDefinitions& Content, FName Id);
    // True unless Id is a skill card and none of Build's currently learned skills can host it.
    LOCKDOWN_API bool HasValidSkillHost(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id);

    // Context is inside a rest build window, where the rest-only services and rebuilds are allowed.
    LOCKDOWN_API bool IsRestWindow(const FBuildContext& Context);
    // The stage a client or the AI reads from the public match view: the same rule as ALDGameMode::ReadBuildStage.
    LOCKDOWN_API EMatchStage StageForPublic(ELDMatchPhase Phase, const FLDTimelineView& Timeline);

    // What an ActiveChoice did with its active.
    struct FChoiceOutcome
    {
        ELDBuildChoiceResult Result = ELDBuildChoiceResult::None;
        uint8 Slot = 0;
        // StoredAsBlueprint after asking to learn: NoEmptySlot; None when not asked.
        ELDGrowthReason StoredReason = ELDGrowthReason::None;
    };

    // Highest level whose cumulative threshold XP has reached; thresholds are strictly increasing from 0.
    LOCKDOWN_API ELDGrowthReason LevelForXP(const FLDDemoProgressionDefinition& Progression, int64 XP, uint8& OutLevel);
    // The opening opportunity plus one per progression.active_offer_levels entry at or below Level.
    LOCKDOWN_API uint8 ActiveOpportunitiesAt(const FLDDemoProgressionDefinition& Progression, uint8 Level);
    // XP is cumulative int64 and keeps accumulating past the top level. LevelActiveEarned is the earned opportunities and
    // must follow CurrentLevel (ActiveOpportunitiesAt); the change reports them at the new level.
    LOCKDOWN_API ELDGrowthReason PlanExperience(const FLDDemoProgressionDefinition& Progression, int64 CurrentXP,
        uint8 CurrentLevel, uint8 LevelActiveEarned, int64 Grant, FExperienceChange& Out);
    // REWARD.LevelGapXP: BaseXP scaled by the clamped level-gap factor, rounded down.
    LOCKDOWN_API ELDGrowthReason LevelGapXP(const FLDDemoContentParameters& Parameters, int64 BaseXP, uint8 KillerLevel,
        uint8 VictimLevel, int64& Out);
    // REWARD.PlayerXP at the frozen victim level.
    LOCKDOWN_API ELDGrowthReason ContenderKillReward(const FLDDemoContentParameters& Parameters, uint8 MaxLevel,
        uint8 VictimLevel, FRewardAmounts& Out);
    // CAMP.<tier>.RewardXP of the monster definition, once per member life. #97: the XP grows with the stage that life
    // spawned with (Development/LDCampGrowth.h). The Boss only takes stage 0.
    LOCKDOWN_API ELDGrowthReason MonsterKillReward(const FLDDemoContentSnapshot& Catalog, FName MonsterId, uint8 Stage,
        FRewardAmounts& Out);

    // Points earned by a contender at Level with cumulative XP: GROWTH.OpeningPoints, GROWTH.PointsPerLevel for every level
    // crossed, at the top level GROWTH.MaxLevelPoints for every full GROWTH.MaxLevelPointsXP past its threshold.
    LOCKDOWN_API ELDGrowthReason EarnedPoints(const FLDDemoContentDefinitions& Content, uint8 Level, int64 XP, int64& Out);
    // Earned (with the awarded points) minus allocated and minus what the shop took; AuthorityFault when they exceed what was
    // earned.
    LOCKDOWN_API ELDGrowthReason UnspentPoints(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int64 XP,
        int64& Out);
    // The level-1 build of a match start: no actives, blueprints, cards or allocated points.
    LOCKDOWN_API FLDGrowthBuild StartBuild(const FLDDemoContentDefinitions& Content);
    // Actives by slot, blueprints by id and cards by serial, the order ValidateBuild requires.
    LOCKDOWN_API void NormalizeBuild(FLDGrowthBuild& Build);
    // Build has the shape this catalog allows: one point count per stat, at most three distinct
    // known actives in distinct slots 0..2, distinct known blueprints sorted by id that are not learned, and known cards with
    // distinct serials below NextCardSerial, sorted, each installed on a target of its form (CardTargetReason), no more installed
    // than CardCapacity of its level.
    LOCKDOWN_API ELDGrowthReason ValidateBuild(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // The actives opportunity Ordinal may draw for Build, in catalog order: the opening pool (abilities flagged opening)
    // for ordinal 1, every active afterwards; learned actives and pending blueprints
    // never. A forgotten active is eligible again.
    LOCKDOWN_API ELDGrowthReason EligibleActives(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        uint8 Ordinal, TArray<FName>& Out);
    // Up to three distinct eligible actives, uniformly without replacement and deterministic in Seed (fewer when fewer
    // are eligible, none when none is).
    LOCKDOWN_API ELDGrowthReason DrawActiveOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        uint8 Ordinal, uint64 Seed, TArray<FName>& Out);
    // Private per-opportunity random material; a redraw of the same ordinal reuses it.
    LOCKDOWN_API uint64 OfferSeed(const FGuid& MatchSecret, const FGuid& Contender, uint8 Ordinal);

    // Whether Context may learn an active into a slot now (#222): in every stage of a running match (Live, Rest and
    // RestLocked), alive or dead. PhaseClosed or LifePhaseChanged otherwise.
    LOCKDOWN_API ELDGrowthReason LearnGate(const FBuildContext& Context);
    // The legality matrix of one command kind (GROWTH_TRANSACTIONS). #222: the own build commands (ActiveChoice,
    // LearnBlueprint, AllocatePoints, RankUpSkill and the card commands) are open in Live, Rest and RestLocked,
    // alive or dead. The rest shop and the rest rebuilds keep the rest window: the shop commands and Respec are NotRestWindow on the
    // field and ReplaceActive/ForgetActive ReplacementNotAllowed, all BuildLocked in RestLocked and Dead for a dead contender.
    // Closed: PhaseClosed.
    LOCKDOWN_API ELDGrowthReason CommandGate(ELDBuildCommandKind Kind, const FBuildContext& Context);
    // The slot a learn takes: Preferred when it is an empty slot 0..2, otherwise the lowest empty one; false when full.
    LOCKDOWN_API bool PickLearnSlot(const FLDGrowthBuild& Build, uint8 Preferred, uint8& OutSlot);

    // ---- Crafted deliveries (COMBAT_AND_GROWTH 白板技能合成) ----
    // A crafted delivery row craft_<q|w|e>_<delivery> belongs to one slot; the slot, not the delivery, is the skill. The rows
    // of a slot share its cooldown family, so changing the slot's delivery keeps its cooldown.

    // The slot 0..2 a crafted row belongs to; INDEX_NONE for a fixed active (or an unknown native id).
    LOCKDOWN_API int32 CraftedSlot(const FLDDemoAbilityDefinition& Ability);
    // The crafted row of Slot whose delivery is Mode (GroundPoint, DirectionProjectile, Unit or Self); None when there is none.
    LOCKDOWN_API FName CraftedRow(const FLDDemoContentDefinitions& Content, uint8 Slot, ELDDemoTargetMode Mode);
    // The delivery a slot holds by default: Q targeted, W ground, E directional.
    LOCKDOWN_API FName DefaultDelivery(const FLDDemoContentDefinitions& Content, uint8 Slot);
    // The slots a delivery may be put into: one per active opportunity the level has earned (the opening one, then one per
    // progression.active_offer_levels entry reached), at most the three slots. Fixed actives still learn into any empty slot.
    LOCKDOWN_API uint8 UnlockedSlots(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // SetDelivery: the crafted row Delivery (which must belong to Slot) into Slot, open whenever LearnBlueprint is. The slot is
    // empty and unlocked, or holds another crafted row: that row leaves (OutReplaced) and every card on it that the new
    // delivery can carry moves over, the rest back to the library (OutReclaimed). InvalidRequest for a slot outside 0..2,
    // InvalidOption for a fixed active, another slot's row or the row already there, SlotLocked for an empty locked slot,
    // SlotOccupied for a slot holding a fixed active.
    LOCKDOWN_API ELDGrowthReason ApplySetDelivery(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        uint8 Slot, FName Delivery, const FBuildContext& Context, FLDGrowthBuild& Out, FName& OutReplaced,
        TArray<uint16>& OutReclaimed);

    // An offered active becomes the contender's: learned in the same commit when bLearnIfPossible, LearnGate allows it and
    // a slot is empty, otherwise a pending blueprint. Option must be an active that is neither learned nor pending.
    // Revision is not changed here.
    LOCKDOWN_API ELDGrowthReason ApplyActiveChoice(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        FName Option, bool bLearnIfPossible, uint8 PreferredSlot, const FBuildContext& Context, FLDGrowthBuild& Out,
        FChoiceOutcome& Outcome, FName* OutForgotten = nullptr, TArray<uint16>* OutReclaimed = nullptr);
    // SkipActiveOffer: GROWTH.ActiveSkipPoints awarded stat points (OutPoints) replace the chosen active, and the lowest empty
    // unlocked slot takes its DefaultDelivery in the same commit (OutPlaced; Result None when no slot is empty), so a skipped
    // opening still leaves a castable skill.
    LOCKDOWN_API ELDGrowthReason ApplySkipActiveOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FBuildContext& Context, FLDGrowthBuild& Out, int64& OutPoints, FChoiceOutcome* OutPlaced = nullptr,
        FName* OutPlacedId = nullptr);
    // A pending blueprint learned into an empty slot: NoBlueprint, SlotOccupied (a full slot is replaced by
    // ApplyReplaceActive) or a LearnGate reason when refused.
    LOCKDOWN_API ELDGrowthReason ApplyLearnBlueprint(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        FName Blueprint, uint8 Slot, const FBuildContext& Context, FLDGrowthBuild& Out);
    // Unspent points allocated across the stats in one step: one count per stat (design order) summing to at least one and at
    // most the unspent points (NotEnoughPoints), gated by CommandGate.
    LOCKDOWN_API ELDGrowthReason ApplyAllocation(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        int64 XP, const TArray<uint8>& PointCounts, const FBuildContext& Context, FLDGrowthBuild& Out);

    // ---- Rest rebuilds (#198 §4.4/§5), open in the workshop in a rest window; none changes Revision ----

    // Allocated stat points back to the unspent ones: every one with empty PointCounts, else PointCounts[i] of stat i (design
    // order, each at most what it holds, at least one in all; the workshop's single-point refund). NotRestWindow outside a
    // rest window (on the field points only go in), NothingToRespec when nothing (or less than asked) is allocated,
    // InvalidRequest for a malformed count list.
    LOCKDOWN_API ELDGrowthReason ApplyRespec(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current, int64 XP,
        const TArray<uint8>& PointCounts, const FBuildContext& Context, FLDGrowthBuild& Out, int64& OutRefunded);
    // A pending blueprint learned into the occupied Slot 0..2, the active there forgotten (neither refunded nor kept as a
    // blueprint) and its skill cards back in the library in the same step (ReclaimAttachments; OutReclaimed, by serial).
    // Open whenever learning is (CommandGate). OfferOutstanding while an active offer is outstanding, SlotEmpty for an empty
    // slot (LearnBlueprint learns into it), NoBlueprint.
    // SellBlueprint: a pending blueprint gone for GROWTH.BlueprintSellPoints awarded stat points (OutPoints), open whenever
    // learning is (CommandGate). NoBlueprint when it is not pending.
    LOCKDOWN_API ELDGrowthReason ApplySellBlueprint(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        FName Blueprint, const FBuildContext& Context, FLDGrowthBuild& Out, int64& OutPoints);
    LOCKDOWN_API ELDGrowthReason ApplyReplaceActive(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDProgressionState& Progression, FName Blueprint, uint8 Slot, const FBuildContext& Context, FLDGrowthBuild& Out,
        FName& OutForgotten, TArray<uint16>& OutReclaimed);
    // The active in Slot 0..2 forgotten and its attachments reclaimed in the same step (OutReclaimed); it is eligible for
    // later offers again. ReplacementNotAllowed outside a rest window, OfferOutstanding while an active offer is
    // outstanding, SlotEmpty.
    // Skill points (issue #287 spec §4.5): one per SKILL.PointLevels entry the build's level reached plus the ones bought in the
    // rest shop, minus one per rank above 1 of each learned skill. Forgetting or replacing a skill drops its ranks, so their points come back. Negative is a
    // corrupt build (ValidateBuild refuses it).
    LOCKDOWN_API int32 SkillPoints(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // The skill points the build could still turn into ranks: ranks 2 and 3 of every active slot, less every point it has
    // earned (levels, shop, affix, development). Once it is 0 the shop sells no more and the affix grants none.
    LOCKDOWN_API int32 SkillPointRoom(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // The match's shop skill points this build may buy: SHOP.SkillPointMaxPerMatch, no more than it can still use.
    LOCKDOWN_API int32 ShopSkillPointCap(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // RankUpSkill: the skill in Slot takes Branch, its next rank, for one skill point; open like AllocatePoints.
    LOCKDOWN_API ELDGrowthReason ApplyRankUpSkill(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        uint8 Slot, ELDSkillBranch Branch, const FBuildContext& Context, FLDGrowthBuild& Out);
    LOCKDOWN_API ELDGrowthReason ApplyForgetActive(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDProgressionState& Progression, uint8 Slot, const FBuildContext& Context, FLDGrowthBuild& Out, FName& OutForgotten,
        TArray<uint16>& OutReclaimed);
    // Three or four distinct final mods drawn uniformly without replacement from the whole universal pool, deterministic in Seed.
    LOCKDOWN_API ELDGrowthReason DrawFinalModOptions(const FLDDemoContentDefinitions& Content, uint64 Seed, TArray<FName>& Out,
        int32 Count = 3);
    LOCKDOWN_API uint64 FinalModSeed(const FGuid& MatchSecret, const FGuid& Contender);
    // Takes the final mod option Option; OutProgression records the choice and closes the final offer (the card is taken
    // once; the rest of the build stays adjustable). Refused with nothing changed: CommandGate(FinalMod) reasons, NoFinalMod
    // without an open final mod of OfferId, FinalLocked once it is taken or closed, InvalidOption for an option outside it.
    LOCKDOWN_API ELDGrowthReason ApplyFinalMod(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDProgressionState& Progression, const FGuid& OfferId, FName Option, const FBuildContext& Context,
        FLDGrowthBuild& Out, FLDProgressionState& OutProgression);
    // Spec §6.1: every card installed on the Forgotten skill goes back to the library (never dropped or moved); OutReclaimed
    // lists their serials ascending.
    LOCKDOWN_API void ReclaimAttachments(FLDGrowthBuild& Build, FName Forgotten, TArray<uint16>& OutReclaimed);

    // ---- Cards (spec §6) ----

    // Whether a card may be installed, uninstalled or rebound now: LearnGate (open in every stage of a running match).
    LOCKDOWN_API ELDGrowthReason InstallGate(const FBuildContext& Context);

    // Workshop capacity at Level: CARDS.CapacityBase + floor((Level - 1) / CARDS.LevelsPerSlot); 0 for a broken table.
    LOCKDOWN_API int32 CardCapacity(const FLDDemoContentParameters& Parameters, uint8 Level);
    // Installed cards that take workshop capacity (element medals do not).
    LOCKDOWN_API int32 InstalledCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // Whether the card definition Id is an element medal.
    LOCKDOWN_API bool IsMedal(const FLDDemoContentDefinitions& Content, FName Id);
    // The medal in Host's element slot (a learned skill or the body), other than the card Except; nullptr when the slot is empty.
    LOCKDOWN_API const FLDCardInstance* MedalOn(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        const FLDCardTarget& Host, uint16 Except);
    // The ELDCardVocab bits of the build: its installed cards and learned skills.
    LOCKDOWN_API uint32 BuildVocab(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // Whether Target is a legal install of the card Id on Build: its form's target kind, a learned skill for a skill card (of a
    // delivery the card names and one that controls when it asks for that), and one of its element choices exactly when it
    // offers them (InvalidTarget otherwise).
    LOCKDOWN_API ELDGrowthReason CardTargetReason(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id,
        const FLDCardTarget& Target);
    // The place a picked card goes when the picker names none: its form's only place, or for a skill card the learned skill
    // sharing the most vocabulary keys with it (Q/W/E order on ties); a Y25 card takes its first element. False when no legal
    // place exists now (a skill card without a learned skill).
    LOCKDOWN_API bool DefaultCardTarget(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id,
        FLDCardTarget& Out);
    // Up to CARDS.OfferSize distinct cards: a weighted draw without replacement over every
    // definition (CARDS.VocabWeight when it shares a vocabulary key with BuildVocab, else 1), deterministic in Seed.
    // Size distinct cards (CardOfferSize of the offer's source).
    // A card's weight in a draw for Build: 0 for a host-limited skill card no learned skill takes; else its DrawWeightBp in
    // hundredths times VocabWeight for one shared vocabulary key, twice that for two or more.
    LOCKDOWN_API int64 CardDrawWeight(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        const FLDDemoCardDefinition& Card, uint32 Vocab, int64 VocabWeightBp);
    LOCKDOWN_API ELDGrowthReason DrawCardOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int32 Size,
        uint64 Seed, TArray<FName>& Out);
    LOCKDOWN_API ELDGrowthReason DrawCardOfferForSource(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        ELDCardOfferSource Source, uint64 Seed, TArray<FName>& Out);
    // Private random material of one card offer ordinal and its Reroll-th reroll.
    LOCKDOWN_API uint64 CardOfferSeed(const FGuid& MatchSecret, const FGuid& Contender, uint16 Ordinal, uint32 Reroll);
    // Count more offers of Source join the queue; OutFirst..OutLast are their ordinals. CapacityExceeded past the uint16 range.
    LOCKDOWN_API ELDGrowthReason QueueCardOffers(FLDProgressionState& Progression, ELDCardOfferSource Source, int32 Count,
        uint16& OutFirst, uint16& OutLast);
    // Draws the head offer when none is current, one is queued and the opening opportunity is resolved (bOutDrawn); the revision is
    // the next card offer revision.
    LOCKDOWN_API ELDGrowthReason RefreshCardOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        FLDProgressionState& Progression, const FGuid& MatchSecret, const FGuid& Contender, bool& bOutDrawn);
    LOCKDOWN_API int32 CardRerollsLeft(const FLDProgressionState& Progression);
    // A new card of definition Id in the library (OfferOrdinal 0 for DEV); OutSerial is its serial.
    LOCKDOWN_API ELDGrowthReason ReceiveCard(const FLDDemoContentDefinitions& Content, FLDGrowthBuild& Build, FName Id,
        uint16 OfferOrdinal, uint16& OutSerial);

    struct FCardPickOutcome
    {
        uint16 Serial = 0;
        bool bInstalled = false;
        // Stored after bInstallIfPossible: why it was not installed; None when not asked.
        ELDGrowthReason StoredReason = ELDGrowthReason::None;
    };
    // PickCard: Option of the current offer OfferId goes to the library (installed on Target in the same commit when asked,
    // legal and a slot is free); the offer resolves. NoCardOffer, NotInOffer.
    LOCKDOWN_API ELDGrowthReason ApplyPickCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDProgressionState& Progression, const FGuid& OfferId, FName Option, bool bInstallIfPossible, const FLDCardTarget& Target,
        const FBuildContext& Context, FLDGrowthBuild& Out, FLDProgressionState& OutProgression, FCardPickOutcome& Outcome);
    // SkipCards: the current offer resolves without a card and awards CARDS.SkipPoints stat points. NoCardOffer.
    LOCKDOWN_API ELDGrowthReason ApplySkipCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        const FLDProgressionState& Progression, const FGuid& OfferId, const FBuildContext& Context, FLDGrowthBuild& OutBuild,
        FLDProgressionState& OutProgression);
    // RerollCards: one reroll spent and the whole offer redrawn (new OfferId and revision). NoCardOffer,
    // NoReroll.
    LOCKDOWN_API ELDGrowthReason ApplyRerollCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        const FLDProgressionState& Progression, const FGuid& OfferId, const FGuid& MatchSecret, const FGuid& Contender,
        const FBuildContext& Context, FLDProgressionState& OutProgression);
    // InstallCard: the owned card Serial onto Target. NotOwned, AlreadyInstalled, InvalidTarget, WorkshopFull. A non-zero
    // Replacing (another installed card) goes back to the library in the same commit and frees its slot (OutUninstalled). A
    // medal takes no capacity and swaps out the medal already in that element slot.
    LOCKDOWN_API ELDGrowthReason ApplyInstallCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        uint16 Serial, const FLDCardTarget& Target, const FBuildContext& Context, FLDGrowthBuild& Out, uint16 Replacing = 0,
        TArray<uint16>* OutUninstalled = nullptr);
    // UninstallCard: the installed card back to the library. NotOwned, NotInstalled.
    LOCKDOWN_API ELDGrowthReason ApplyUninstallCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        uint16 Serial, const FBuildContext& Context, FLDGrowthBuild& Out);

    // ---- The rest shop (spec §3.13): prices in stat points ----

    // A fresh shelf for Build: SHOP.SkillSlots distinct actives neither learned nor pending (uniform; fewer when fewer are
    // eligible), then SHOP.CardSlots distinct cards, the first SHOP.VocabCardSlots weighted SHOP.VocabWeight for a card sharing
    // the build's vocabulary, the rest uniform; deterministic in Seed.
    LOCKDOWN_API ELDGrowthReason DrawShop(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, uint64 Seed,
        TArray<FLDShopSlot>& Out);
    LOCKDOWN_API uint64 ShopSeed(const FGuid& MatchSecret, const FGuid& Contender, uint32 Stock);

    // ---- Element medals: their own drops and the shop's random medal, never a card offer ----

    // The seed of one medal chance: the match secret, the contender and the event's own key (a level, a death, a reward).
    LOCKDOWN_API uint64 MedalSeed(const FGuid& MatchSecret, const FGuid& Contender, uint64 Key);
    // Whether a ChanceBp (0..10000) chance hits for Seed, and if so which medal (uniform over the catalog's medals).
    LOCKDOWN_API bool RollMedal(const FLDDemoContentDefinitions& Content, uint64 Seed, int64 ChanceBp, FName& OutMedal);
    // MEDAL.Camp*Chance for a camp tier (0 for the Boss tier: the Boss uses MEDAL.BossChance).
    LOCKDOWN_API int64 CampMedalChanceBp(const FLDDemoMedalParameters& Medal, ELDDemoCampTier Tier);
    // The levels in (Before, After] that queue no card offer (CARDS.OfferEveryLevels does not divide them): each rolls
    // MEDAL.LevelChance.
    LOCKDOWN_API TArray<int32> MedalLevels(const FLDDemoCardParameters& Cards, int32 Before, int32 After);
    // Draws the next stock into Progression.Shop; bRestStart resets the rest's refresh count (every
    // mid-match rest start).
    LOCKDOWN_API ELDGrowthReason StockShop(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        FLDProgressionState& Progression, const FGuid& MatchSecret, const FGuid& Contender, bool bRestStart);
    // SHOP.RefreshPrice + SHOP.RefreshStep per refresh already made this rest (0 when free, also on a sale day).
    LOCKDOWN_API int32 ShopRefreshPrice(const FLDDemoContentParameters& Parameters, const FLDShopState& Shop);
    // The price of a shelf item of Kind (and the skill point, ShopSkillPointPrice) in Shop (sale day halves it, rounded up).
    LOCKDOWN_API int32 ShopPrice(const FLDDemoContentParameters& Parameters, ELDShopItemKind Kind, const FLDShopState& Shop);
    LOCKDOWN_API int32 ShopCardPrice(const FLDDemoContentDefinitions& Content, FName CardId, const FLDShopState& Shop);
    LOCKDOWN_API int32 ShopSlotPrice(const FLDDemoContentDefinitions& Content, const FLDShopSlot& Slot, const FLDShopState& Shop);
    LOCKDOWN_API int32 ShopSkillPointPrice(const FLDDemoContentParameters& Parameters, const FLDShopState& Shop);
    LOCKDOWN_API int32 ShopMedalPrice(const FLDDemoContentParameters& Parameters, const FLDShopState& Shop);

    // What a shop purchase gave.
    struct FShopOutcome
    {
        int32 PointsPaid = 0;
        ELDShopItemKind Kind = ELDShopItemKind::None;
        FName Definition;
        uint16 CardSerial = 0;
        FChoiceOutcome Choice;
    };
    // ShopBuy: Slot of the current stock (Revision), the skill point (FLDBuildCommand::ShopSkillPointSlot) or the random
    // element medal (ShopMedalSlot: RollMedal at a certain chance on MedalSeed, into the library). A skill learns
    // into the lowest empty Q/W/E slot or becomes a pending blueprint, a card goes to the library, a skill point adds one
    // bought skill point. CommandGate(ShopBuy) reasons; NoShop before the first stock, ShopStale, ShopSoldOut, SkillPointLimit, MedalLimit,
    // InvalidOption (an active learned or pending since the stock), NotEnoughPoints (the unspent stat points pay).
    LOCKDOWN_API ELDGrowthReason ApplyShopBuy(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDProgressionState& Progression, uint8 Slot, uint64 Revision, const FBuildContext& Context, FLDGrowthBuild& Out,
        FLDProgressionState& OutProgression, FShopOutcome& Outcome, uint64 MedalRollSeed = 0);
    // ShopRefresh: pays ShopRefreshPrice stat points and draws a new stock. NoShop, ShopStale, NotEnoughPoints.
    LOCKDOWN_API ELDGrowthReason ApplyShopRefresh(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        const FLDProgressionState& Progression, uint64 Revision, const FGuid& MatchSecret, const FGuid& Contender,
        const FBuildContext& Context, FLDGrowthBuild& OutBuild, FLDProgressionState& OutProgression, int32& OutPaid);

    // ---- Field rewards (spec §6.4, outer parameters §5) ----

    // The growth state an FLDProgressionView publishes, as a build (level, allocated stats, actives, blueprints and cards with
    // their install targets), so a client or the AI evaluates installs with the server's own rules. Revision and the bought
    // skill points are copied; nothing else is invented.
    LOCKDOWN_API FLDGrowthBuild BuildFromView(const FLDDemoContentDefinitions& Content, const FLDProgressionView& View);
    // The complete Combat input for a growth build, including whether the selected final rule still has its source.
    LOCKDOWN_API FLDBuildProjectionInput CombatProjectionInput(const FLDDemoContentDefinitions* Content, const FLDGrowthBuild& Build);
    // Actives a field blueprint may give, in catalog order: every active neither learned nor kept as a blueprint.
    LOCKDOWN_API void EligibleBlueprints(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, TArray<FName>& Out);
    // What one field reward's build part gives (decided before anything installs).
    struct FFieldGrant
    {
        ELDFieldRewardResult Result = ELDFieldRewardResult::None;
        FName Definition;
        // CardOffer: the source the queued offer carries (its size).
        ELDCardOfferSource OfferSource = ELDCardOfferSource::FieldReward;
    };
    // The number of cards an offer of Source shows: CARDS.OfferSize, or a P6 source's own size.
    // Card offers queued by levelling from Before to After: one per level crossed that CARDS.OfferEveryLevels divides.
    LOCKDOWN_API int32 LevelUpCardOffers(const FLDDemoCardParameters& Cards, int32 Before, int32 After);
    LOCKDOWN_API int32 CardOfferSize(const FLDDemoContentParameters& Parameters, ELDCardOfferSource Source);
    // Kind's build part for Build, deterministic in Seed. BuildDraw: a fair roll between a uniform eligible active blueprint
    // and one card offer (the card offer when no active is eligible). Blueprint: one uniform eligible active, BlueprintHeld
    // when none is. CardOffer: one card offer. DataInvalid for None.
    LOCKDOWN_API ELDGrowthReason DrawFieldReward(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        ELDFieldRewardKind Kind, uint64 Seed, FFieldGrant& Out);
    // Private per-event random material of one recipient's field reward.
    LOCKDOWN_API uint64 FieldRewardSeed(const FGuid& MatchSecret, const FGuid& Contender, FName Event, uint64 Serial);
    // Private random material of one held high-tier blueprint (the Index-th held grant of the match, 1-based).
    LOCKDOWN_API uint64 HeldBlueprintSeed(const FGuid& MatchSecret, const FGuid& Contender, uint32 Index);
    // Installs one drawn field grant on Build/Progression (Revision untouched) and records it in Progression.FieldRewards:
    // a blueprint as a pending blueprint, a card offer as one more queued offer, BlueprintHeld as one more held blueprint.
    // DataInvalid when the grant does not fit Build.
    LOCKDOWN_API ELDGrowthReason ApplyFieldGrant(const FLDDemoContentDefinitions& Content, const FFieldGrant& Grant, FName Event,
        uint64 Serial, int64 XP, FLDGrowthBuild& Build, FLDProgressionState& Progression);
    // Grants every held blueprint that an eligible active now exists for (each its own uniform draw); true when any was.
    LOCKDOWN_API bool ReleaseHeldBlueprints(const FLDDemoContentDefinitions& Content, const FGuid& MatchSecret, const FGuid& Contender,
        FLDGrowthBuild& Build, FLDProgressionState& Progression);
}
