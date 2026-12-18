#pragma once

#include "CoreMinimal.h"
#include "LDPacingTypes.generated.h"

struct FLDDemoContentParameters;

// APP_SPEC §2.1 hotspots (今日热点): each one rewrites a visible rule for one field segment. Every rest's planning window
// opens with a vote among DAILY.VoteCandidates of them for the next segment (R3 votes for the final). The numbers live in
// content (DAILY.*).
UENUM()
enum class ELDDailyModifier : uint8
{
    // 2, 7 and 9 were 大雾, 全城直播 and 环卫罢工 (retired 2026-12-11): their numbers and ids are never reused.
    None = 0, Ice = 1, Typhoon = 3, Bumper = 4, Pinball = 5, Swap = 6, Contagion = 8, Overtime = 10, Patrol = 11,
    HideAndSeek = 12, Bounty = 13, HotPotato = 14, Tether = 15, FreeSkills = 16, AirdropRain = 17, GrowOnKill = 18
};

// Answer to a hotspot ballot (ALDPlayerController::ServerDailyVote -> ClientDailyVote).
UENUM()
enum class ELDDailyVoteResult : uint8 { None = 0, Accepted = 1, NotContender = 2, StaleMatch = 3, StaleVote = 4, NotOpen = 5, BadChoice = 6 };

// Spec §11.2 (P6) camp affixes: a High, Elite or Ancient camp spawn carries at most one (AFFIX.*).
UENUM()
enum class ELDCampAffix : uint8 { None = 0, Overtime = 1, Teambuild = 2, Fridge = 3, Bonus = 4, Layoff = 5, Audit = 6 };

// Owner-sent result of a spawn choice (ALDPlayerController::ServerChooseSpawn -> ClientChooseSpawn).
UENUM()
enum class ELDSpawnChoiceResult : uint8 { None = 0, Chosen = 1, NotContender = 2, StaleMatch = 3, StaleLife = 4, NoChoice = 5, OutOfRange = 6, Sealed = 7 };

namespace LDPacing
{
    // The highest hotspot number; retired numbers in between have no id and are never offered.
    constexpr int32 DailyModifiers = 18;
    // The hotspots in the library (every number up to DailyModifiers that is not retired).
    constexpr int32 DailyLibrary = 15;
    // Hotspot segments: the three timed field segments and the final field (index 3).
    constexpr int32 DailySegments = 4;
    constexpr int32 MaxDailyCandidates = 4;
    constexpr int32 CampAffixes = 6;
    // The death screen shows at most this many spawn spots (the final offers all five route respawns).
    constexpr int32 MaxSpawnChoices = 5;
    // The choice row shows at most five cards (the arena, the dealer and the bonus affix use all five).
    constexpr int32 MaxCardOfferSize = 5;

    // Stable text ids (dm_ice..dm_patrol, ca_overtime..ca_audit) for logs, icons and the DEV panel.
    LOCKDOWN_API const TCHAR* DailyId(ELDDailyModifier Modifier);
    LOCKDOWN_API const TCHAR* AffixId(ELDCampAffix Affix);
    LOCKDOWN_API ELDDailyModifier DailyFromId(const FString& Id);
    // A hotspot in the library: not None and not a retired number.
    LOCKDOWN_API bool DailyLive(ELDDailyModifier Modifier);

    // APP_SPEC §2.1: which hotspots may be offered for Segment (0..2 timed, 3 final). The final never offers one that moves
    // a carrier (typhoon, swap, tether) or needs the field world (camps, Boss, airdrops); the bounty waits for a score lead.
    LOCKDOWN_API bool DailyAllowed(ELDDailyModifier Modifier, int32 Segment);
    // Up to Count distinct candidates for Segment drawn uniformly from Seed among the allowed ones not in Used, in draw order.
    LOCKDOWN_API void DrawDailyCandidates(uint64 Seed, int32 Segment, int32 Count, const TArray<ELDDailyModifier>& Used,
        TArray<ELDDailyModifier>& Out);

    // One cast ballot: the candidate index and the voter's level and roster order (for the tie break).
    struct FDailyBallot { int32 Choice = 0; int32 Level = 0; int32 Order = 0; };
    // The vote's result: most ballots wins; a tie goes to the choice of the lowest-level voter among the tied candidates
    // (then the earlier roster seat); with no valid ballot, a candidate picked from Seed. None only without candidates.
    LOCKDOWN_API ELDDailyModifier TallyDailyVote(const TArray<ELDDailyModifier>& Candidates, const TArray<FDailyBallot>& Ballots,
        uint64 Seed);

    // 终局狂潮 (APP_SPEC §2.1, SHOWDOWN.OvertimeDailyRemainingSec): whether Modifier rules now, as the voted hotspot (Active)
    // or the final's second hotspot (Secondary). None never rules.
    LOCKDOWN_API bool DailyHas(ELDDailyModifier Active, ELDDailyModifier Secondary, ELDDailyModifier Modifier);
    // The final's second hotspot: one the final may offer (DailyAllowed for the final) other than Active, among those not in
    // Used (the hotspots this match already played) while any is left, else among all of them; picked from Seed in hotspot
    // number order. None only when no other final hotspot exists.
    LOCKDOWN_API ELDDailyModifier PickOvertimeDaily(uint64 Seed, ELDDailyModifier Active, const TArray<ELDDailyModifier>& Used);
    // Once the final has RemainingMs or less left before EndsAtMs (and has not ended at NowMs), an unset InOutSecondary takes
    // PickOvertimeDaily, once per match. True only on the call that set it.
    LOCKDOWN_API bool StepOvertimeDaily(int64 NowMs, int64 EndsAtMs, int64 RemainingMs, uint64 Seed, ELDDailyModifier Active,
        const TArray<ELDDailyModifier>& Used, ELDDailyModifier& InOutSecondary);

    // Spec §10.4: a field respawn waits LIFE.RespawnBaseSec + LIFE.RespawnPerLevelSec x level.
    // MATCH.FieldSegmentSec: the field progress T at which timed segment Segment (0-based) starts and ends, the whole timed
    // field and its shortest segment; 0 when the lengths are missing, nonpositive or Segment is outside the timed field.
    LOCKDOWN_API int64 FieldSegmentStartMs(const FLDDemoContentParameters& Parameters, int32 Segment);
    LOCKDOWN_API int64 FieldSegmentEndMs(const FLDDemoContentParameters& Parameters, int32 Segment);
    LOCKDOWN_API int64 TimedFieldMs(const FLDDemoContentParameters& Parameters);
    LOCKDOWN_API int64 ShortestFieldSegmentMs(const FLDDemoContentParameters& Parameters);

    LOCKDOWN_API int64 FieldRespawnWaitMs(const FLDDemoContentParameters& Parameters, int32 Level);

    // Spec §11.2: the affix of a camp spawn: none for a Low camp and, with probability AFFIX.Chance, one of the six
    // uniformly. Roll and Pick are independent uniform draws in [0, 10000) and [0, 6).
    LOCKDOWN_API ELDCampAffix RollAffix(const FLDDemoContentParameters& Parameters, bool bLowTier, int64 Roll, int32 Pick);

    // The hotspot rules (APP_SPEC §2.1), pure so they are tested on their own.
    // 捉迷藏: hidden at NowMs when the body stood still for StillMs and RevealMs passed since its last step, release and hit
    // (HitAtMs < 0: none).
    LOCKDOWN_API bool DailyHidden(int64 NowMs, int64 MovedAtMs, int64 ReleasedAtMs, int64 HitAtMs, int64 StillMs, int64 RevealMs);
    // 悬赏: the living contender with the most kills, then the higher level, then the earlier seat; invalid when none.
    struct FBountyCandidate { FGuid Contender; uint64 Kills = 0; int32 Level = 0; int32 Seat = MAX_int32; };
    LOCKDOWN_API FGuid PickBounty(TConstArrayView<FBountyCandidate> Candidates);
    // 悬赏: the kills a kill scores: ScaleBp rounded on the bounty target (at least one), one otherwise.
    LOCKDOWN_API uint64 KillScore(bool bBounty, int64 ScaleBp);
    // 烫手山芋: a basic punch of Attacker on Victim passes the bomb Holder carries, except straight back to the last passer
    // before PasserUntilMs.
    LOCKDOWN_API bool PotatoPasses(const FGuid& Holder, const FGuid& Attacker, const FGuid& Victim, const FGuid& Passer,
        int64 NowMs, int64 PasserUntilMs);
    // Bp of Amount, exact for any int64 Amount and Bp in [0, 10000].
    LOCKDOWN_API int64 ShareBp(int64 Amount, int64 Bp);
    // 技能不要钱: a cooldown cut by CutBp, at least 1 ms.
    LOCKDOWN_API int64 CutCooldownMs(int64 DurationMs, int64 CutBp);
    // Phase 2B 擂台战意: a cooldown that runs HasteBp faster, ceil(DurationMs x 10000 / (10000 + HasteBp)), at least 1 ms.
    LOCKDOWN_API int64 HasteCooldownMs(int64 DurationMs, int64 HasteBp);
    // 天降横财: the landing offsets from the segment start, one each IntervalMs strictly inside a SegmentMs segment.
    LOCKDOWN_API void RainLandOffsets(int64 SegmentMs, int64 IntervalMs, TArray<int64>& Out);
    // 越杀越大: the stacks after one more kill (capped at MaxStacks) and the growth they give in bp.
    LOCKDOWN_API int32 GrowStacksAfterKill(int32 Stacks, int32 MaxStacks);
    LOCKDOWN_API int64 GrowBp(int32 Stacks, int64 PerKillBp);
    // 台风: a flight's ground heading turned TurnBp of the way toward the wind (unit, 2D).
    LOCKDOWN_API FVector TyphoonBend(const FVector& Heading, const FVector2D& Wind, int64 TurnBp);
}
