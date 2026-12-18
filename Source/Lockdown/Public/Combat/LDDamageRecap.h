#pragma once
#include "CoreMinimal.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDChainRules.h"
#include "LDDamageRecap.generated.h"

struct FLDDemoContentDefinitions;

// Owner-only recap of one field death: what the dead life took from other bodies within WindowMs before the fatal hit
// (REWARD.AssistWindowSec, the assist window), grouped by attacker and source and rule chain. Lines keep
// LDDamageRecap::Summarize's order. Killer (a contender) or KillerMonsterId (a camp member) names who landed the fatal hit; Assisters are the contenders credited with the assist, as frozen in the death fact.
USTRUCT()
struct FLDDeathRecapView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Match = 0;
    UPROPERTY() uint32 Life = 0;
    UPROPERTY() int64 WindowMs = 0;
    UPROPERTY() FGuid Killer;
    UPROPERTY() FName KillerMonsterId;
    UPROPERTY() TArray<FGuid> Assisters;
    UPROPERTY() TArray<FLDDamageLine> Lines;
    // The fatal hit's crafted skill and its build cards (FLDCommittedDeath::FatalCards); empty for any other fatal hit.
    UPROPERTY() FLDCombatSourceRef FatalSource;
    UPROPERTY() TArray<FName> FatalCards;
    // The recipe the fatal skill's cards completed (FLDCommittedDeath::FatalRecipe); none without one.
    UPROPERTY() FName FatalRecipe;
    // B4: each contender attacker's main crafted skill of the window with its cards and recipe (FLDCommittedDeath::RecapBuilds).
    UPROPERTY() TArray<FLDRecapBuild> Builds;
    // ST-03 timeline of the same window (LDDamageRecap::Timeline), oldest first: at most MaxHits hits and MaxControls
    // controls received. MaxHealthP2 is the dead life's max health at the fatal hit (the chart's scale).
    UPROPERTY() int64 MaxHealthP2 = 0;
    UPROPERTY() TArray<FLDRecapHit> Hits;
    UPROPERTY() TArray<FLDRecapControl> Controls;
};

// Owner-only reaction assist prompt: a reaction consumed an element this contender had applied (Consumed,
// ELDCombatElement) on a body it saw, as Reaction (ELDCombatReaction), at authority AtMs, during its life Life. Trigger is
// the contender that caused it, sent only when the setter also saw the trigger's body (otherwise unset: an unnamed trigger).
// Serial is client-local: the order of arrival on the owning connection, never sent.
USTRUCT()
struct FLDReactionAssistView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Match = 0;
    UPROPERTY() uint32 Life = 0;
    UPROPERTY() FGuid Trigger;
    UPROPERTY() uint8 Consumed = 0;
    UPROPERTY() uint8 Reaction = 0;
    UPROPERTY() int64 AtMs = 0;
    uint64 Serial = 0;
};

// One contender's match damage per source, as every human's result page lists it: the largest SeatLines sources
// (LDDamageRecap::SortTotals order) and the rest summed into RestP2. bAvailable is false when Combat had no record of it.
USTRUCT()
struct FLDSeatDamageView
{
    GENERATED_BODY()
    UPROPERTY() FGuid Contender;
    UPROPERTY() bool bAvailable = false;
    UPROPERTY() TArray<FLDDamageLine> Lines;
    UPROPERTY() int64 RestP2 = 0;
    // 终局技能输出: the seat's effective damage to other contenders (health lost plus shield drained) by the slot it came from,
    // LDDamageRecap::SkillSlots entries in the order Q, W, E, other (LDDamageRecap::SkillSlotOf): on the final field and over
    // the whole match. Both empty when Combat had no record.
    UPROPERTY() TArray<int64> SlotFinalP2;
    UPROPERTY() TArray<int64> SlotMatchP2;
};

// Match totals of the damage credited to contenders, per source, frozen with the result. Lines is the owner's own full
// list; Seats holds every contender of the result (the owner too) cut to its largest sources, so the results page can
// show any seat's breakdown once the match is over.
USTRUCT()
struct FLDDamageSummaryView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Match = 0;
    UPROPERTY() FGuid ResultId;
    UPROPERTY() TArray<FLDDamageLine> Lines;
    UPROPERTY() TArray<FLDSeatDamageView> Seats;
    // Spec §6.5 结算“本局最离谱”: every contender's longest chain and strongest hit, by contender id.
    UPROPERTY() TArray<FLDResultHighlight> Highlights;
};

// How often one card of the build triggered (a card definition id or an installed card's key).
USTRUCT()
struct FLDCardTriggerRow
{
    GENERATED_BODY()
    UPROPERTY() FName Card;
    UPROPERTY() int32 Count = 0;
};

// Owner-only build statistics of the running match, sent when a rest begins (ALDGameMode::SendBuildStats): the own
// committed damage per source and the trigger count of each card, both without training. Serial grows with every send.
USTRUCT()
struct FLDBuildStatsView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Match = 0;
    UPROPERTY() uint32 Serial = 0;
    UPROPERTY() TArray<FLDDamageLine> Lines;
    UPROPERTY() TArray<FLDCardTriggerRow> Triggers;
};

// One committed hit on a victim life, kept only while it can still fall inside the recap window.
struct FLDDamageSample
{
    int64 AtMs = 0;
    FLDDamageLine Line;
    // The part of Line.DamageP2 the shield absorbed, and the victim's pools right after the hit (the ST-03 timeline).
    int64 ShieldP2 = 0;
    int64 HealthAfterP2 = 0;
    int64 ShieldAfterP2 = 0;
    // Health the hit actually took (overkill excluded); negative when unknown, then DamageP2 - ShieldP2 stands in.
    int64 HealthLostP2 = -1;
    // What the hit drained from the shield pool (unmitigated, a shield takes the hit before resistance); negative when
    // unknown, then ShieldP2 stands in.
    int64 ShieldDrainedP2 = -1;
};

// One hard control or knockback another body landed on a contender life, kept while any of it can fall inside the window.
struct FLDControlSample
{
    int64 AtMs = 0;
    int64 DurationMs = 0;
    uint8 Kind = 0;
    FGuid Contender;
    FName MonsterId;
};

// Pure rules of the death recap and the per-source damage totals; ALDCombatDirector feeds them from committed hits.
namespace LDDamageRecap
{
    // Transport bound of one view; a list that would exceed it is not sent.
    inline constexpr int32 MaxLines = 96;
    // The sources kept per seat in a result summary (FLDSeatDamageView); the rest are summed.
    inline constexpr int32 SeatLines = 8;
    // One seat's view from its sorted match totals: the largest SeatLines lines, the rest summed into RestP2.
    LOCKDOWN_API FLDSeatDamageView SeatDamage(const FGuid& Contender, const TArray<FLDDamageLine>& SortedTotals);

    // 终局技能输出 (Q / W / E): the slots the results page tells a contender's damage by, Q, W and E (0..2) and SlotOther.
    inline constexpr int32 SlotOther = 3;
    inline constexpr int32 SkillSlots = 4;
    // One contender's effective damage to other contenders by slot, on the final field and over the whole match.
    struct FSlotDamage
    {
        int64 FinalP2[SkillSlots] = {};
        int64 MatchP2[SkillSlots] = {};
    };
    // The slot a committed source of a contender holding Build counts for. A learned skill: its Q/W/E entry in Build, else
    // its crafted row's slot (LDCombatSourceRules::SlotOf), so a delivery swap or a skill replaced since keeps its slot. A
    // card: the slot of the skills it sits on when every installed copy sits on skills of one slot (its proc, burn or element
    // rides that skill). Reaction, burn and splash damage carry the source that set them off and count for its slot.
    // Anything else (basic attacks, the dash, body and dash cards, no source) is SlotOther.
    LOCKDOWN_API int32 SkillSlotOf(const FLDCombatSourceRef& Source, const FLDBuildProjectionInput& Build, const FLDDemoContentDefinitions& Content);
    // Adds one committed hit to Into: only another contender's loss counts (health lost plus shield drained, overkill
    // excluded), to the whole match and, while bFinalField, to the final field. Returns true when anything was added.
    LOCKDOWN_API bool AddSlotDamage(FSlotDamage& Into, int32 Slot, bool bContenderVictim, bool bFinalField, int64 HealthLostP2,
        int64 ShieldDrainedP2);
    // Damage as Seat's SlotFinalP2 and SlotMatchP2.
    LOCKDOWN_API void WriteSlotDamage(const FSlotDamage& Damage, FLDSeatDamageView& Seat);
    // Receiver-side shape check of a seat's slot damage: none on a seat without a statistic, otherwise both lists empty or
    // SkillSlots non-negative entries each, no slot's final field above its whole match.
    LOCKDOWN_API bool ValidateSlotDamage(const FLDSeatDamageView& Seat, FString& Error);
    // The transport bound of a recap's fatal composition (FLDDeathRecapView::FatalCards).
    inline constexpr int32 MaxFatalCards = 16;
    // The transport bound of a recap's attacker compositions (FLDDeathRecapView::Builds), each within MaxFatalCards cards.
    inline constexpr int32 MaxBuilds = 6;
    // B4: the learned source each contender attacker of Lines (never Victim) dealt the most with, in the lines' attacker
    // order, at most MaxBuilds; ties keep the earlier line.
    LOCKDOWN_API TArray<TPair<FGuid,FLDCombatSourceRef>> MainSkills(const TArray<FLDDamageLine>& Lines, const FGuid& Victim);
    // ST-03 timeline bounds. The chart is ~440 px for 15 s (~29 px per second): 48 ticks still average ~9 px apart, and
    // one hit costs ~80 bytes, so a full timeline is ~4 KB once per death on the owner's reliable
    // channel. Hits of one attacker and source within HitMergeMs (~7 px) share one tick; past MaxHits the merge widens
    // (see Timeline; amounts always add up). Controls: the newest MaxControls (a 15 s window holds a few at most
    // under diminishing returns and the hard-control budget).
    inline constexpr int32 MaxHits = 48;
    inline constexpr int32 MaxControls = 12;
    inline constexpr int64 HitMergeMs = 250;

    // Appends one hit taken at NowMs and drops samples older than WindowMs before it. A non-positive amount or window
    // records nothing. Returns true when the sample was added. ShieldP2 is the absorbed part of Hit.DamageP2 (clamped to
    // it); HealthAfterP2/ShieldAfterP2 the victim's pools right after the hit; ShieldDrainedP2 what left the shield pool.
    LOCKDOWN_API bool Record(TArray<FLDDamageSample>& Log, const FLDDamageLine& Hit, int64 NowMs, int64 WindowMs,
        int64 ShieldP2 = 0, int64 HealthAfterP2 = 0, int64 ShieldAfterP2 = 0, int64 HealthLostP2 = -1, int64 ShieldDrainedP2 = -1);

    // Appends one control received at Control.AtMs (a positive duration and window only) and drops controls that ended more
    // than WindowMs before it; beyond MaxControls the oldest go. Returns true when it was added.
    LOCKDOWN_API bool RecordControl(TArray<FLDControlSample>& Log, const FLDControlSample& Control, int64 WindowMs);

    // A control of Kind that ended early at NowMs (a taunt dropped, a root cleansed): every sample of it still running is
    // cut to end there. Returns the number cut.
    LOCKDOWN_API int32 EndControls(TArray<FLDControlSample>& Log, uint8 Kind, int64 NowMs);

    // The ST-03 timeline of a death at DeathAtMs over WindowMs, from the same samples as Summarize (the same inclusive
    // window): hits oldest first, merged per attacker and source within HitMergeMs; while above MaxHits, per attacker at
    // that window, then both again at twice the window (up to the whole window, then the oldest go). Amounts always add
    // up. Controls are clipped to the window and cut at the death, the newest MaxControls kept.
    // A control's contender stays named only when the victim may read it: the victim, an attacker inside the window or a
    // frozen assister (as HideUnreadableSetters).
    LOCKDOWN_API void Timeline(const TArray<FLDDamageSample>& Log, const TArray<FLDControlSample>& Controls, int64 DeathAtMs,
        int64 WindowMs, const FGuid& Victim, const TArray<FGuid>& Assisters, TArray<FLDRecapHit>& OutHits,
        TArray<FLDRecapControl>& OutControls);

    // Receiver-side shape check of a recap's timeline: within its bounds and the window, oldest first, non-negative pools,
    // positive damage per hit, a known hard control or knockback with a positive duration.
    LOCKDOWN_API bool ValidateTimeline(const FLDDeathRecapView& Recap, FString& Error);

    // The samples at most WindowMs before DeathAtMs (inclusive, as LDAssist::SelectAssisters), summed per attacker, source
    // and rule chain (setter, consumed element, reaction). Each line also carries its ledger (P1-E): HealthLostP2, the health
    // its hits really took (overkill excluded), and ShieldBrokenP2, what they drained from the shield pool; summed over the
    // lines of one death they are the health and shield the dead life lost in the window.
    // Attackers come by their total, largest first; within one attacker its lines come largest first; ties keep a fixed
    // order (contender id, monster id, source kind, source id, reaction, consumed element, setter).
    LOCKDOWN_API void Summarize(const TArray<FLDDamageSample>& Log, int64 DeathAtMs, int64 WindowMs, TArray<FLDDamageLine>& Out);

    // Before Summarize: clears every setter the victim may not read, so its chain shows the element unnamed. A setter stays
    // named when it is the victim itself, a contender attacker of a sample inside the window, or one of the frozen Assisters.
    LOCKDOWN_API void HideUnreadableSetters(TArray<FLDDamageSample>& Log, int64 DeathAtMs, int64 WindowMs, const FGuid& Victim,
        const TArray<FGuid>& Assisters);

    // Adds DamageP2 to Source's row of one contender's match totals. Non-positive amounts add nothing.
    LOCKDOWN_API bool AddTotal(TArray<FLDDamageLine>& Totals, const FLDCombatSourceRef& Source, int64 DamageP2);

    // Largest total first; ties by source kind, then source id.
    LOCKDOWN_API void SortTotals(TArray<FLDDamageLine>& Totals);

    // Receiver-side shape check: bounded, every amount positive, a known element and reaction, a consumed
    // element only on reaction damage (an Overload splash names none), a setter only with a consumed element, no repeated
    // attacker-source-chain key, a ledger that is unknown (-1) or non-negative with no more health lost than damage.
    LOCKDOWN_API bool ValidateLines(const TArray<FLDDamageLine>& Lines, FString& Error);

    // Receiver-side shape check of a reaction assist prompt: a match and life, a known element and reaction (the trigger is
    // optional).
    LOCKDOWN_API bool ValidateReactionAssist(const FLDReactionAssistView& View, FString& Error);

    enum class EAssistKeep : uint8 { Kept, Stale, Invalid };
    // Owner-side keep rule of a received assist prompt. Invalid shapes are refused; a prompt of an older (match, life) than
    // the known own state (OwnMatch/OwnLife; 0 when not yet known) or than any kept prompt is stale and changes nothing, so a
    // late older prompt never wipes newer ones. A kept prompt replaces those of older (match, life), takes the next local
    // serial and the oldest beyond Cap are dropped.
    LOCKDOWN_API EAssistKeep KeepReactionAssist(TArray<FLDReactionAssistView>& Kept, uint64& Serial, const FLDReactionAssistView& View,
        uint32 OwnMatch, uint32 OwnLife, int32 Cap, FString& Error);
}
