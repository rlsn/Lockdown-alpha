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
    None = 0, Ice = 1, Fog = 2, Typhoon = 3, Bumper = 4, Pinball = 5, Swap = 6, Livestream = 7, Contagion = 8, Littering = 9,
    Overtime = 10, Patrol = 11
};

// Answer to a hotspot ballot (ALDPlayerController::ServerDailyVote -> ClientDailyVote).
UENUM()
enum class ELDDailyVoteResult : uint8 { None = 0, Accepted = 1, NotContender = 2, StaleMatch = 3, StaleVote = 4, NotOpen = 5, BadChoice = 6 };

// Spec §11.2 (P6) camp affixes: a High, Elite or Ancient camp spawn carries at most one (AFFIX.*).
UENUM()
enum class ELDCampAffix : uint8 { None = 0, Overtime = 1, Teambuild = 2, Fridge = 3, Bonus = 4, Layoff = 5, Audit = 6 };

// Owner-sent result of a spawn choice (ALDPlayerController::ServerChooseSpawn -> ClientChooseSpawn).
UENUM()
enum class ELDSpawnChoiceResult : uint8 { None = 0, Chosen = 1, NotContender = 2, StaleMatch = 3, StaleLife = 4, NoChoice = 5, OutOfRange = 6 };

namespace LDPacing
{
    constexpr int32 DailyModifiers = 11;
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

    // APP_SPEC §2.1: which hotspots may be offered for Segment (0..2 timed, 3 final). The final never offers one that moves
    // a carrier (typhoon, swap), repeats a public rule (livestream) or needs the field world (camps, Boss).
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
}
