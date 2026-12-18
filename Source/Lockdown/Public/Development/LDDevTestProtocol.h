#pragma once

#include "CoreMinimal.h"
#include "Framework/LDPacingTypes.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDResearchWorkbench.h"
#include "LDDevTestProtocol.generated.h"

// An owning connection sends test commands to the authority. In the VFX test field every build admits only
// IsPracticeOp and IsPracticeRoomOnly commands. Opted-in development rooms also support the full developer command set.
// The server derives the contender and room host from the connection.
//
// Admission reuses the growth request stream (TLDGrowthRequestStream: monotonic RequestId, one pending request,
// 64-receipt replay window). The pending command commits in the Transactions phase in server arrival order together
// with build commands; XP goes through the reward composite like a reward without a death. Retired op numbers (2 GrantGold,
// 6 BuyItem, 7 SellItem, removed with equipment and gold in #144; 5 LearnOption, removed with the three-card offer in #198;
// 13 GrantBlueprint, 14 LearnActive and 24 GrantSkillPoint, removed with the fixed actives) are never reused.

UENUM()
enum class ELDDevTestOp : uint8
{
    None = 0,
    // Amount > 0: cumulative XP with its levels and opportunities, like a reward without a death.
    GrantExperience = 1,
    // Amount == 0: the current Alive body's HP to its committed maximum and a full momentum bar; the shield is untouched.
    RefillResources = 3,
    // Amount == 0: every cooldown track of the caller (Q/W/E and the dash, bound or debt) ready at the commit boundary.
    ResetCooldowns = 4,
    // Stat = an ELDDemoBonusStat other than ADBonusRatio, Amount >= 0 in that stat's unit (P2 points, basis points,
    // whole cm for range): the caller's DEV attribute term for that stat; 0 removes it. Alive, Dead or Unspawned.
    SetAttribute = 8,
    // Amount == 0, Stat 0: removes every DEV attribute term; base, growth and allocated points stay.
    ClearAttributes = 9,
    // Nothing named: the caller back to the match start. Level 1 with Q's default delivery, zero XP, no cards, allocated
    // points or DEV attribute terms, a fresh opening card offer, every cooldown ready and a living body full. Alive or Dead.
    ResetToMatchStart = 10,
    // Match-wide, Listen Host connection only, nothing named: every cleared camp waiting for its refresh respawns at the
    // next boundary through the ordinary whole-group refresh; living camps are untouched.
    RefreshCamps = 11,
    // Match-wide, Listen Host connection only, nothing named, Development only: the capture circle opens at this
    // boundary instead of after the full development time; the hold and every capture rule stay.
    OpenCapture = 12,
    // #198, Definition = a stat id, Amount > 0: that many unspent points allocated to it, without the build safe window.
    AllocatePoints = 15,
    SkipPreparation = 16,
    SetPeaceful = 17,
    TeleportToCamera = 18,
    // Definition = a breakout preset id (LDBreakoutPresets): the caller back to the match start, then that sample's max-level
    // build (crafted deliveries, attribute points, installed cards) and its DEV cooldown haste; a living body full.
    ApplyBreakoutPreset = 19,
    // Spec §12 DEV ground states: Amount = an ELDGroundStateKind (1..5): one ownerless state of that kind at the caller's
    // living foot (it acts on every body, the caller included, so its standing effects and conversions can be tried).
    SpawnGroundState = 20,
    // P6 spec §11.1, match-wide, Listen Host connection only: Amount = first + 16 * second daily modifier id (1..12 each,
    // different), or 0 for the ordinary draw. Applies from the next match start; the running match keeps its day.
    SetDailyPreset = 21,
    // 22 (the DEV vouchers) is retired.
    // Spec §12 DEV momentum: Amount = whole momentum points, 0..MOMENTUM.Max, on the current Alive body.
    SetMomentum = 23,
    SetInvulnerable = 25,
    SetCountdownPaused = 26,
    // Match-wide, Listen Host connection only: Amount > 0 = seconds of the running stage's countdown to skip. The phase
    // clock jumps ahead by that much but always keeps the stage's last second, so the stage still ends through its
    // ordinary boundary; combat, cooldowns and physics keep the authority clock. Refused while the countdown is paused.
    AdvanceCountdown = 27,
    // Match-wide, Listen Host connection only, nothing named, in a field: the caller is decided champion at this
    // boundary. The capture phase proposes a guard win for it and the ordinary Close locks the result, so the results
    // are a real frozen result (with no guard time or sprays behind it) without playing the final field.
    DecideMatch = 28,
    // Definition = a build or passive card id, Amount 1..20: that many copies into the caller's library (uninstalled).
    GrantCard = 29,
    // DEV test rooms. Amount > 0 awards the owner that many points, < 0 spends them; dummy health is a host setting.
    GrantTestPoints = 30,
    SetDummyInfiniteHealth = 31,
    SetNoCooldown = 32,
    // Free building (practice: the VFX test field too). These skip the field build lock and the rest-only window but keep
    // every legality rule of the build (the slot's own deliveries, card targets, terms and the workshop capacity).
    // Definition = a crafted delivery of slot Slot (0..2): that delivery into the slot, which opens first when locked;
    // Amount 0 keeps the slot's 攻击/非攻击 toggle, 1 sets 攻击, 2 sets 非攻击.
    SetSkill = 33,
    // Definition = a card id; Slot 0..2 = the skill in that slot, 3 = the dash, 4 = the body; Amount = the chosen element
    // (ELDDemoElement) for a card that offers a choice, 0 for its first, plus 8 x the skill a dash or body card picks
    // (0 its default pick, 1..3 Q/W/E): one new copy installed there.
    InstallCard = 34,
    // Amount 1..3: the open Q/W/E slots raised to that many (never lowered), each new slot with its default delivery.
    UnlockSlots = 35,
    // Nothing named: every owned card (library and installed) leaves the build.
    ClearCards = 36,
    // Self state (development rooms). Nothing named: the caller's living body dies now, credited to nobody.
    KillSelf = 37,
    // Nothing named, in a field segment: the caller's dead life respawns at the next boundary.
    Revive = 38,
    // Amount 1..100: the living body's HP to that percent of its maximum (at least 1 P2).
    SetHealthPercent = 39,
    // Amount = an ELDCombatElement (1..5) on the caller's living body from nobody. Refused when it would react with the
    // element the body holds: reaction damage only settles in the Effects phase.
    ApplyElement = 40,
    // Match-wide, Listen Host connection only, nothing named: every ground state of the match ends now.
    ClearGroundStates = 41,
    ApplyResearchBuild = 42,
    ReadResearch = 43,
    SetResearchAIPaused = 44,
    SetResearchSpeed = 45,
    BringResearchAI = 46,
    // P4-C 后街练功场 (LDPracticeRoom.h), the practice field only: every other room refuses them at admission and at the commit,
    // a development room included (LDDevTest::IsPracticeRoomOnly).
    // Amount 0 = 无限连招 (zero cooldown, no momentum price), 8 or 16 = 实战校验 at exactly that level (real cooldowns and
    // momentum; the reward path's XP raises the caller to it, and a caller above it is first rebuilt from the match start).
    // The caller only.
    SetPracticeBudget = 47,
    // Room host: Amount = ELDPracticeSparring (0 木桩, 1 野怪反击, 2 模拟持章冲圈 AI).
    SetPracticeSparring = 48,
    // Room host, nothing named: 一键复原街区 (every breakable prop whole again, every human's cooldowns ready).
    ResetPracticeBlock = 49,
    // Room host: Amount 1 好友斗牛 PK on (the humans may hurt one another, a death stands again in place), 0 off.
    SetPracticeDuel = 50,
};

USTRUCT()
struct LOCKDOWN_API FLDDevTestCommand
{
    GENERATED_BODY()

    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint32 Life = 0;
    UPROPERTY() uint64 RequestId = 0;
    UPROPERTY() ELDDevTestOp Op = ELDDevTestOp::None;
    UPROPERTY() int64 Amount = 0;
    UPROPERTY() FLDDefinitionWire Definition;
    UPROPERTY() uint8 Slot = 0;
    // SetAttribute only: the ELDDemoBonusStat value; every other op 0.
    UPROPERTY() uint8 Stat = 0;
    // TeleportToCamera only: requested camera position; authority resolves native support and capsule clearance.
    UPROPERTY() FVector CameraPosition = FVector::ZeroVector;
    // Research operations only: an empty ID targets the owner; an AI's stable public contender ID requires the host.
    UPROPERTY() FGuid ResearchTarget;
    UPROPERTY() FLDResearchBuild ResearchBuild;

    bool SameTerms(const FLDDevTestCommand& Other) const;
};

USTRUCT()
struct LOCKDOWN_API FLDDevTestReceiptHeader
{
    GENERATED_BODY()

    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint64 RequestId = 0;
    UPROPERTY() uint32 OriginalLife = 0;
    UPROPERTY() ELDReceiptOutcome Outcome = ELDReceiptOutcome::None;
    UPROPERTY() uint16 Reason = 0;
    // Authority boundary batch that committed or rejected the command.
    UPROPERTY() uint64 CommitBatch = 0;
};

USTRUCT()
struct LOCKDOWN_API FLDDevTestReceipt
{
    GENERATED_BODY()

    UPROPERTY() FLDDevTestReceiptHeader Header;
    UPROPERTY() ELDDevTestOp Op = ELDDevTestOp::None;
    UPROPERTY() int64 Amount = 0;
    UPROPERTY() FName Definition;
    UPROPERTY() uint8 Slot = 0;
    UPROPERTY() uint8 Stat = 0;
    // Human-readable committed result or refusal, for the DEV console and log only.
    UPROPERTY() FString Detail;
    UPROPERTY() FLDResearchSample Research;
};

// The single owner answer: the admission (AcceptedPending / AdmissionRejected), a replayed final receipt, or the final
// receipt delivered by the publication after its Transactions phase (Status Final).
USTRUCT()
struct LOCKDOWN_API FLDDevTestResult
{
    GENERATED_BODY()

    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint64 RequestId = 0;
    UPROPERTY() ELDAdmissionStatus Status = ELDAdmissionStatus::None;
    UPROPERTY() uint16 Reason = 0;
    UPROPERTY() bool bSequenceReserved = false;
    UPROPERTY() bool bHasReceipt = false;
    UPROPERTY() FLDDevTestReceipt Receipt;
    // Refusal detail for an admission rejection.
    UPROPERTY() FString Detail;
};

DECLARE_MULTICAST_DELEGATE_OneParam(FLDOnDevTestResult, const FLDDevTestResult&);

namespace LDDevTest
{
    LOCKDOWN_API bool IsKnownOp(ELDDevTestOp Op);
    LOCKDOWN_API bool IsPracticeOp(ELDDevTestOp Op);
    // P4-C: the 后街练功场 toggles, admitted in the practice field only (never in an ordinary or development room).
    LOCKDOWN_API bool IsPracticeRoomOnly(ELDDevTestOp Op);
    // RefreshCamps, OpenCapture and SkipPreparation change the match; only the Listen Host may send them.
    LOCKDOWN_API bool IsMatchWide(ELDDevTestOp Op);
    LOCKDOWN_API bool IsResearchAI(const FLDLobbyView& Lobby, const FGuid& Target);
    // SetDailyPreset's Amount: 0 (vote as usual, Out None) or one hotspot id; false when malformed.
    LOCKDOWN_API bool DecodeDailyPreset(int64 Amount, ELDDailyModifier* Out);
    LOCKDOWN_API const TCHAR* OpName(ELDDevTestOp Op);
    // The player-facing name of the op in the test-mode notices and panel.
    LOCKDOWN_API const TCHAR* OpLabel(ELDDevTestOp Op);
    // Request shape only: a known op, a non-zero request id and the op's domain: grants an amount > 0 and nothing else;
    // AllocatePoints a definition and an amount > 0;
    // SetAttribute a permanent build stat and an amount >= 0; refill, reset and clear nothing.
    // Context (match, life, permit) is checked by admission and the commit.
    LOCKDOWN_API ELDGrowthReason ValidateShape(const FLDDevTestCommand& Command);
    // Admission answer for a command refused before it reached a request stream.
    LOCKDOWN_API FLDDevTestResult Refused(const FLDDevTestCommand& Command, ELDGrowthReason Reason, const FString& Detail);

    // One settable permanent build stat of SetAttribute, shared by the console and the in-game test panel. Decimals is the
    // exact entry scale (points and percents take two decimals and travel as P2 / basis points; range takes whole cm);
    // Attribute is the projected row the term shows up in.
    struct FStatField
    {
        const TCHAR* ConsoleName;
        uint8 Stat;       // ELDDemoBonusStat
        int32 Decimals;
        const TCHAR* Unit;
        uint8 Attribute;  // ELDProjectedAttribute
    };
    LOCKDOWN_API TConstArrayView<FStatField> StatFields();
    // A positive decimal integer of at most 18 digits; anything else is refused rather than truncated.
    LOCKDOWN_API bool ParseAmount(const FString& Text, int64& Out);
    // A nonnegative decimal with at most Decimals fraction digits, scaled exactly by 10^Decimals; nothing is rounded.
    LOCKDOWN_API bool ParseScaled(const FString& Text, int32 Decimals, int64& Out);
}
