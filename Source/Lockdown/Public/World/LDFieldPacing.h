#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Framework/LDPacingTypes.h"
#include "LDFieldPacing.generated.h"

struct FLDDemoContentParameters;

// APP_SPEC §2.1 mid-field objectives (Phase 2B three acts). Timed field segment 0 holds F1: the two mini_flag_* points
// farthest apart by walk, both sprayable at once (one when fewer than two walk to each other); segment 1 holds F2, the arena
// around the flagpole; segment 2 holds F3, the black-box escort from the capture point to a locker_* dock (World/
// LDFieldEscort.h), or a single seeded mini flag when no dock was planned. Each opens OBJECTIVE.StartSec into its segment
// (field progress T), announced OBJECTIVE.AnnounceLeadSec earlier, and closes after its window. Every instant is field
// progress T, so a rest pauses it like every other field timer.
UENUM()
enum class ELDObjectiveKind : uint8 { None = 0, MiniFlag = 1, Arena = 2, Escort = 3 };

UENUM()
enum class ELDObjectivePhase : uint8 { None = 0, Announced = 1, Open = 2, Won = 3, Expired = 4 };

// Phase 2F 声呐脉冲 (APP_SPEC §2.2), public to every connection with the marker it times: a carried emblem's (or black box's)
// last sonar pulse and the next one (authority ms; the 3.5 s ring under the marker counts down between them), whether the
// marker shows his live foot now (bLive: reading at a gate or overheated), whether he overheated (8 s without progress: 掏兜
// knocks it at one stack, its life burns faster) and whether a rival's 画地为牢 zone (not a rival in the gate) holds his read.
// Never a body: the marker stays a public place, it does not make the carrier visible or targetable.
USTRUCT()
struct FLDCarrierPingView
{
    GENERATED_BODY()
    UPROPERTY() int64 PulseAtMs = 0;
    UPROPERTY() int64 NextPulseAtMs = 0;
    UPROPERTY() bool bLive = false;
    UPROPERTY() bool bOverheated = false;
    UPROPERTY() bool bZoneHeld = false;
    bool operator==(const FLDCarrierPingView& Other) const
    {
        return PulseAtMs == Other.PulseAtMs && NextPulseAtMs == Other.NextPulseAtMs && bLive == Other.bLive
            && bOverheated == Other.bOverheated && bZoneHeld == Other.bZoneHeld;
    }
    bool operator!=(const FLDCarrierPingView& Other) const { return !(*this == Other); }
};

// Public read model (FLDPublicMatchView::Objectives, one row per objective of the current segment). Serial is the segment
// + 1 (0: none this segment yet); Slot tells the rows of one segment apart (F1's two flags are slots 0 and 1).
USTRUCT()
struct LOCKDOWN_API FLDObjectiveView
{
    GENERATED_BODY()
    UPROPERTY() uint8 Serial = 0;
    UPROPERTY() uint8 Slot = 0;
    UPROPERTY() ELDObjectiveKind Kind = ELDObjectiveKind::None;
    UPROPERTY() ELDObjectivePhase Phase = ELDObjectivePhase::None;
    UPROPERTY() FName AnchorId;
    UPROPERTY() FVector CentreCm = FVector::ZeroVector;
    UPROPERTY() float RadiusCm = 0;
    // Field progress T of the opening and of the close.
    UPROPERTY() int64 OpensAtT = 0;
    UPROPERTY() int64 ClosesAtT = 0;
    // Mini flag: the sole sprayer and its accumulated spray (public like the flagpole's spray); bContested while two or
    // more stand inside. Escort: SprayNeedMs is the dock's delivery read.
    UPROPERTY() FGuid Sprayer;
    UPROPERTY() int64 SprayMs = 0;
    UPROPERTY() int64 SprayNeedMs = 0;
    UPROPERTY() bool bContested = false;
    UPROPERTY() FGuid Winner;
    // Escort (F3): AnchorId/CentreCm/RadiusCm are the green-lit dock. The black box starts at OriginCm (the capture point);
    // BoxCm is where it lies, or its carrier's public marker; it leaves at BoxExpireAtMs (authority ms). The dock read runs
    // like the final gate: DeliverDueAtMs while it runs, bDeliverHeld with DeliverKeptMs while another contender in the dock
    // holds it. A carrier's marker never makes his body visible or targetable.
    UPROPERTY() FVector OriginCm = FVector::ZeroVector;
    UPROPERTY() FVector BoxCm = FVector::ZeroVector;
    UPROPERTY() FGuid Carrier;
    UPROPERTY() int64 BoxExpireAtMs = 0;
    UPROPERTY() int64 DeliverDueAtMs = 0;
    UPROPERTY() int64 DeliverKeptMs = 0;
    UPROPERTY() bool bDeliverHeld = false;
    // Phase 2F: the box carrier's sonar pulse, live exposure and overheat (the same rule as the final's emblem).
    UPROPERTY() FLDCarrierPingView Ping;

    bool IsLive() const { return Phase == ELDObjectivePhase::Announced || Phase == ELDObjectivePhase::Open; }
    bool IsOpenArena() const { return Kind == ELDObjectiveKind::Arena && Phase == ELDObjectivePhase::Open; }
    bool IsOpenFlag() const { return Kind == ELDObjectiveKind::MiniFlag && Phase == ELDObjectivePhase::Open; }
    bool ContainsFoot(const FVector& Foot) const;
    // Applied to continuous contender motion only. A discontinuous relocation has no path between its two feet.
    FVector FenceTravel(const FVector& From, const FVector& To) const;
    bool BlocksTeleport(const FVector& From, const FVector& To) const
    { return IsOpenArena() && ContainsFoot(From) && !ContainsFoot(To); }
    // Where the objective is played: the box for an escort that has not been delivered, the circle's centre otherwise.
    FVector GoalCm() const { return Kind == ELDObjectiveKind::Escort && Phase == ELDObjectivePhase::Open ? BoxCm : CentreCm; }
};

// Public view of one delivery locker that is out now (inside FLDPublicMatchView): where it stands, the field progress T at
// which it leaves unopened, and whether someone is holding it and since which field T (who is never named; the opener
// learns it is him from FLDOwnerPacingView::bLockerOpening).
USTRUCT()
struct LOCKDOWN_API FLDLockerView
{
    GENERATED_BODY()
    UPROPERTY() FName AnchorId;
    UPROPERTY() FVector PositionCm = FVector::ZeroVector;
    UPROPERTY() int64 ClosesAtT = 0;
    UPROPERTY() bool bChanneling = false;
    // While channelling: the field T the channel started (0 otherwise).
    UPROPERTY() int64 ChannelSinceT = 0;
    // Phase 2B 冷区肥柜: the bulletproof high-value locker the F2 cold zone holds while the arena is open.
    UPROPERTY() bool bCold = false;
};

// 摸底 (brains milestone, owner-only): one camp's living members' remaining HP share and whether any of them is fighting.
// Never a contender's position.
USTRUCT()
struct LOCKDOWN_API FLDScoutCampView
{
    GENERATED_BODY()
    UPROPERTY() FName CampId;
    UPROPERTY() uint8 HealthPercent = 0;
    UPROPERTY() bool bFighting = false;
};

// D3 personal commissions (World/LDFieldCommissions.h): owner-only, never in any public view.
UENUM()
enum class ELDCommissionPhase : uint8 { None = 0, Open = 1, Completed = 2, Expired = 3 };

UENUM()
enum class ELDCommissionRoute : uint8 { None = 0, Elite = 1, Mid = 2 };

// One camp of the own commission: its anchor, whether it is the Elite route's camp (else one of the two High camps), whether
// the owner already cleared it and whether its route is void.
USTRUCT()
struct LOCKDOWN_API FLDCommissionCampView
{
    GENERATED_BODY()
    UPROPERTY() FName CampId;
    UPROPERTY() FVector PositionCm = FVector::ZeroVector;
    UPROPERTY() bool bElite = false;
    UPROPERTY() bool bDone = false;
    UPROPERTY() bool bVoid = false;
    // The contender whose clear voided this camp's route (owner-only like the rest; invalid when unknown).
    UPROPERTY() FGuid VoidedBy;
};

// The own commission of the current (or last) timed field segment; Segment 0 when none was ever given.
USTRUCT()
struct LOCKDOWN_API FLDCommissionView
{
    GENERATED_BODY()
    UPROPERTY() uint8 Segment = 0;
    UPROPERTY() ELDCommissionPhase Phase = ELDCommissionPhase::None;
    UPROPERTY() ELDCommissionRoute Completed = ELDCommissionRoute::None;
    UPROPERTY() TArray<FLDCommissionCampView> Camps;
    UPROPERTY() int64 EliteRewardXP = 0;
    UPROPERTY() int64 MidRewardXP = 0;
    // Field progress T at which an unfinished commission expires (its segment's end).
    UPROPERTY() int64 EndsAtT = 0;
    bool IsOpen() const { return Phase == ELDCommissionPhase::Open; }
};

// Phase 2B 弹簧假人 (owner-only): a rest life's own graffiti sandbag. Standing: it waits at HomeCm. Ring: a hit of the own
// skill landed and the delivery-gate ring (RingRadiusCm around HomeCm) shows while it flies. PushedOut: the push carried it
// out of the ring (green, 叮). Short: it stopped DistanceCm from home, inside the ring; it springs back at ResetAtMs
// (authority ms). Serial counts the judged pushes.
UENUM()
enum class ELDRestDummyPhase : uint8 { None = 0, Standing = 1, Ring = 2, PushedOut = 3, Short = 4 };

USTRUCT()
struct LOCKDOWN_API FLDRestDummyView
{
    GENERATED_BODY()
    UPROPERTY() ELDRestDummyPhase Phase = ELDRestDummyPhase::None;
    UPROPERTY() uint32 Serial = 0;
    UPROPERTY() FVector HomeCm = FVector::ZeroVector;
    UPROPERTY() float RingRadiusCm = 0;
    UPROPERTY() float DistanceCm = 0;
    UPROPERTY() int64 ResetAtMs = 0;
    bool operator==(const FLDRestDummyView& Other) const
    {
        return Phase == Other.Phase && Serial == Other.Serial && HomeCm.Equals(Other.HomeCm) && RingRadiusCm == Other.RingRadiusCm
            && DistanceCm == Other.DistanceCm && ResetAtMs == Other.ResetAtMs;
    }
};

// Owner-only P6 projection: the death screen's spawn candidates and choice (spec §10.4) and, for a holder of the brains
// milestone's first tier, the camp layer refreshed every MILESTONE.ScoutRefreshSec.
USTRUCT()
struct LOCKDOWN_API FLDOwnerPacingView
{
    GENERATED_BODY()
    UPROPERTY() TArray<FLDScoutCampView> ScoutCamps;
    // 接盘: how many times this match a killed contender's progress (turf spray, mini flag spray or arena damage) passed to
    // this contender. 画地: the circles a zone of this contender's own contests now (bit n = turf n, ZoneObjectiveBitOf(Slot)
    // = the mid-field flag of that slot; ZoneObjectiveBit is slot 0's).
    UPROPERTY() uint32 TakeoverCount = 0;
    UPROPERTY() uint8 ZoneContestMask = 0;
    static constexpr uint8 ZoneObjectiveBit = 1u << 7;
    static constexpr uint8 ZoneObjectiveBitOf(uint8 Slot) { return uint8(1u << (7 - (Slot < 5 ? Slot : 5))); }
    static constexpr uint8 ZoneObjectiveBits = (1u << 7) | (1u << 6);
    UPROPERTY() uint32 SpawnLife = 0;
    UPROPERTY() TArray<FName> SpawnCandidates;
    UPROPERTY() TArray<FVector> SpawnCandidateCm;
    UPROPERTY() int8 SpawnChosen = INDEX_NONE;
    // Final field (SHOWDOWN.RespawnGate*): bit n = SpawnCandidates[n] is sealed now (a threatened gate stands beside it). It
    // stays listed under its number but cannot be chosen.
    UPROPERTY() uint8 SpawnSealedMask = 0;
    UPROPERTY() int64 SpawnChoiceEndsAtMs = 0;
    // Arena, while it is open: whether the own foot stands in the circle, whether another living contender stands in it too
    // (alone nothing scores), the own damage dealt inside and its place among the living inside who dealt any, as the close
    // would judge them now (1 = winning; 0 = none dealt). Only the own figures; never another contender's.
    UPROPERTY() bool bArenaInside = false;
    UPROPERTY() bool bArenaRival = false;
    UPROPERTY() int64 ArenaDamageP2 = 0;
    UPROPERTY() uint8 ArenaRank = 0;
    // D3: the own personal commission (only this contender's).
    UPROPERTY() FLDCommissionView Commission;
    // Whether this contender is the one channelling a delivery locker now (the public locker view never names its opener).
    UPROPERTY() bool bLockerOpening = false;
    // Phase 2B 弹簧假人: the own rest dummy (only this contender's).
    UPROPERTY() FLDRestDummyView RestDummy;
};

namespace LDFieldPacing
{
    struct FPoint
    {
        FName Id;
        FVector PositionCm = FVector::ZeroVector;
    };

    // A living contender as the field rules see it at a boundary: its committed foot, whether it is protected, whether a
    // hard control (root, stun, taunt, knockback) landed on it and whether it took damage since the last boundary.
    // bSprayHeld: 盾在人在 kept the mini flag spray through that control (a locker channel still breaks). bZoneContest: 画地,
    // a zone of the contender's own overlaps every open mini flag, which contests them like standing inside;
    // ZoneContestSlots names the flags (bit n: slot n) one of its zones overlaps.
    struct FPresence
    {
        FGuid Contender;
        FVector FootCm = FVector::ZeroVector;
        bool bProtected = false;
        bool bControlled = false;
        bool bSprayHeld = false;
        bool bDamaged = false;
        bool bZoneContest = false;
        uint8 ZoneContestSlots = 0;
    };

    // The objective kind of timed segment Segment (0..2) as planned with every act (F3 falls back to a mini flag without a dock).
    LOCKDOWN_API ELDObjectiveKind KindOfSegment(int32 Segment);
    // splitmix-style index draw in [0, Count) from a seed and a salt; INDEX_NONE when Count is not positive.
    LOCKDOWN_API int32 Draw(uint64 Seed, uint64 Salt, int32 Count);
    // F1: the two of Count mini flags whose walk between them (PathCm, negative: no walk) is longest, ties by the lower
    // indices. False when no two of them walk to each other.
    LOCKDOWN_API bool FarthestPair(int32 Count, TFunctionRef<double(int32, int32)> PathCm, int32& OutA, int32& OutB);
    // The public rows read: the live arena (announced or open), the open arena, and the live row nearest Foot (by its goal:
    // the box of an open escort, else the circle's centre); nullptr when none.
    LOCKDOWN_API const FLDObjectiveView* FindArena(TConstArrayView<FLDObjectiveView> Views, bool bOpenOnly = false);
    LOCKDOWN_API const FLDObjectiveView* NearestLive(TConstArrayView<FLDObjectiveView> Views, const FVector& FootCm);
    LOCKDOWN_API const FLDObjectiveView* FindKind(TConstArrayView<FLDObjectiveView> Views, ELDObjectiveKind Kind);

    // 摸底: one camp member as the camp layer reads it (no position).
    struct FScoutMember
    {
        bool bAlive = false;
        int64 HpP2 = 0;
        int64 MaxHpP2 = 0;
        bool bEngaged = false;
    };
    // A camp's row: its living members' remaining HP share (whole percent, floored) and whether any of them is fighting.
    LOCKDOWN_API FLDScoutCampView ScoutCamp(FName CampId, TConstArrayView<FScoutMember> Members);
    // Whether the layer refreshes at NowMs (LastAtMs < 0: never refreshed this match).
    LOCKDOWN_API bool ScoutRefreshDue(int64 LastAtMs, int64 NowMs, int64 RefreshMs);
    // The layer one contender receives: the last refresh for a holder of the brains first tier on the open field (never
    // the final field), nothing for anyone else.
    LOCKDOWN_API void ScoutLayerFor(int32 BrainsTier, bool bOpenField, TConstArrayView<FLDScoutCampView> Layer,
        TArray<FLDScoutCampView>& Out);
}

// The match's mid-field objectives (the rows of one segment at a time).
struct LOCKDOWN_API FLDObjectiveState
{
    // What the match start planned from the map (零硬编码坐标: semantic anchors and walks only). FlagSlots: the indices into
    // the mini flags F1 opens (two: the farthest pair; one: the fallback; none: a seeded single flag). bEscort: F3 runs the
    // black-box escort from OriginCm to the dock (DockId at DockCm, DockRadiusCm, its read DeliverMs); without it F3 is a
    // seeded single mini flag.
    struct FPlan
    {
        TArray<int32> FlagSlots;
        bool bEscort = false;
        FName DockId;
        FVector DockCm = FVector::ZeroVector;
        double DockRadiusCm = 0;
        int64 DeliverMs = 0;
        FVector OriginCm = FVector::ZeroVector;
    };

    // Field progress T at which each timed segment starts (MATCH.FieldSegmentSec).
    TArray<int64> SegmentStartsMs;
    int64 StartMs = 0, AnnounceLeadMs = 0, FlagWindowMs = 0, FlagSprayMs = 0, ArenaMs = 0, EscortMs = 0;
    // Review1-C: how long the open arena admits entrants before its last survivor may settle it (OBJECTIVE.ArenaMinOpenSec).
    int64 ArenaMinOpenMs = 0;
    double FlagRadiusCm = 0, ArenaRadiusCm = 0;
    TArray<LDFieldPacing::FPoint> MiniFlags;
    FVector ArenaCentreCm = FVector::ZeroVector;
    FPlan Plan;
    uint64 Seed = 0;
    // The current segment's rows (empty before the first announcement).
    TArray<FLDObjectiveView> Views;
    // Field progress T of the last spray accounting.
    int64 LastStepT = 0;
    // Arena: damage each contender dealt to contenders while both stood in the circle, and its last such hit (field T).
    TMap<FGuid, int64> ArenaDamageP2;
    TMap<FGuid, int64> ArenaLastHitT;
    // Distinct contenders who entered this opening. A new life is free to enter from outside, not trapped at its spawn.
    TSet<FGuid> ArenaEntrants;
    // 接盘: per flag row, the spray a killer took from a sprayer he killed in its circle, where his own next spray starts.
    TArray<TMap<FGuid, int64>> TakeoverSprayMs;

    bool IsActive() const { return !SegmentStartsMs.IsEmpty() && Seed != 0; }
    bool Begin(const FLDDemoContentParameters& Parameters, TConstArrayView<LDFieldPacing::FPoint> Flags, const FVector& Arena,
        uint64 InSeed, FString& Error, const FPlan* InPlan = nullptr);
    // The kind segment Segment actually holds with this plan (F3 without a dock: a mini flag).
    ELDObjectiveKind SegmentKind(int32 Segment) const;
    // The mini flags segment Segment opens (indices into MiniFlags): F1's planned slots, else one seeded draw.
    void SegmentFlags(int32 Segment, TArray<int32>& Out) const;
    // Phase 2D: the hotspot centres of timed segment Segment (its mid-field objectives: F1's flags, the flagpole for the
    // arena, F3's capture point and dock), known from the match start, and the field T its objective opens. The camp rotation
    // gathers camps there (World/LDCampActivation.h).
    void SegmentHotspots(int32 Segment, TArray<FVector>& Out) const;
    int64 SegmentOpensT(int32 Segment) const;
    int64 SegmentClosesT(int32 Segment) const;
    // Field progress T of the next announce, open or close of a timed segment's objective, MAX_int64 when none is left.
    int64 NextDueT(int64 NowT) const;
    // Moves to the objectives NowT falls in: announces, opens and expires flags at inclusive boundaries (the arena and the
    // escort settle through their owners). True when a row's phase or the segment changed.
    bool Advance(int64 NowT);
    // Mini flag spray between the last step and NowT on every open flag (APP_SPEC §2.1: alone in the circle accumulates; two
    // or more pause it; leaving or a hard control clears it). True when a sprayer won at this step; OutWon lists the rows.
    bool StepFlag(int64 NowT, TConstArrayView<LDFieldPacing::FPresence> Living, bool& bChanged, TArray<int32>* OutWon = nullptr);
    // 接盘: a contender killed inside an open mini flag or arena hands TakeoverBp of his progress (his unfinished spray, or
    // his arena damage) to his killer. True when progress moved.
    bool NoteTakeover(const FGuid& Victim, const FGuid& Killer, const FVector& VictimFootCm, int64 TakeoverBp);
    // Arena: one committed contender-on-contender hit (both feet inside the open circle).
    void NoteArenaDamage(const FGuid& Attacker, int64 DamageP2, int64 NowT);
    // Arena close: among the contenders alive inside the circle, the most damage dealt inside, ties by the earlier last hit
    // (then the smaller id); invalid when nobody qualifies.
    FGuid ArenaWinner(TConstArrayView<LDFieldPacing::FPresence> Living) const;
    void NoteArenaEntry(const FGuid& Contender, const FVector& Foot);
    // Judge once, after all deaths/leaves at the boundary. An untouched arena waits; an emptied one opens without pay.
    // The deadline takes precedence over last-survivor settlement at the same instant.
    bool SettleArena(int64 NowT, TConstArrayView<LDFieldPacing::FPresence> Living);
    // The open arena as Self reads it now (FLDOwnerPacingView's arena fields); all false/zero outside an open arena or when
    // Self is not among Living.
    struct FOwnArena
    {
        bool bInside = false;
        bool bRival = false;
        int64 DamageP2 = 0;
        uint8 Rank = 0;
        bool operator==(const FOwnArena& Other) const
        { return bInside == Other.bInside && bRival == Other.bRival && DamageP2 == Other.DamageP2 && Rank == Other.Rank; }
    };
    FOwnArena OwnArena(const FGuid& Self, TConstArrayView<LDFieldPacing::FPresence> Living) const;
    // The arena's 参与保底: every contender other than Winner whose damage dealt inside the open circle (contender on
    // contender, both feet inside) reached MinDamageP2 (OBJECTIVE.ArenaFloorDamage), sorted by id.
    void ArenaFloorEarners(const FGuid& Winner, int64 MinDamageP2, TArray<FGuid>& Out) const;
    // Inside the circle of an open mini flag or arena row.
    bool IsInside(const FVector& FootCm) const;
    // The arena row (live or settled this segment) and the escort row; nullptr when the segment holds none.
    FLDObjectiveView* ArenaView();
    const FLDObjectiveView* ArenaView() const;
    FLDObjectiveView* EscortView();
    const FLDObjectiveView* EscortView() const;
};

// Spec §10.4 (P6): the dead contender's candidate spawns (drawn without replacement from the spawn anchors) and its choice.
struct LOCKDOWN_API FLDSpawnChoice
{
    uint32 Life = 0;
    TArray<FName> Candidates;
    int32 Chosen = INDEX_NONE;
    int64 DeadlineMs = 0;
    // Bit n: Candidates[n] is sealed now (SHOWDOWN.RespawnGate*): listed, never used.
    uint8 SealedMask = 0;
    bool IsSealed(int32 Index) const { return Index >= 0 && Index < 8 && (SealedMask & (1u << Index)) != 0; }
    bool IsOpen(int32 Index) const { return Candidates.IsValidIndex(Index) && !IsSealed(Index); }
    // The first candidate that is not sealed; INDEX_NONE without one.
    int32 FirstOpen() const
    {
        for (int32 Index = 0; Index < Candidates.Num(); ++Index) { if (!IsSealed(Index)) { return Index; } }
        return INDEX_NONE;
    }
    // Takes a new seal: a pick that is sealed now moves to the first open candidate. True when the seal changed.
    bool Seal(uint8 Mask)
    {
        if (Mask == SealedMask) { return false; }
        SealedMask = Mask;
        if (Candidates.IsValidIndex(Chosen) && IsSealed(Chosen)) { Chosen = FirstOpen(); }
        return true;
    }
    // The anchor the next life uses: the chosen one, else the first open one.
    FName Resolved() const
    {
        const int32 Open = FirstOpen();
        return IsOpen(Chosen) ? Candidates[Chosen] : Candidates.IsEmpty() ? NAME_None : Candidates[FMath::Max(Open, 0)];
    }
};

namespace LDFieldPacing
{
    // Count distinct anchors drawn uniformly without replacement (Fisher-Yates prefix of the seeded stream).
    LOCKDOWN_API void DrawCandidates(uint64 Seed, uint64 Salt, TConstArrayView<FName> Anchors, int32 Count, TArray<FName>& Out);
    // Spec §13: the AI chooses the candidate nearer the nearest public goal (an open/announced objective centre or the flagpole).
    LOCKDOWN_API int32 NearestCandidate(TConstArrayView<FVector> Candidates, TConstArrayView<FVector> Goals);
    // Phase 2B 冷区: the quadrant of At around Centre (0: +X+Y, 1: -X+Y, 2: -X-Y, 3: +X-Y; on an axis the lower index).
    LOCKDOWN_API int32 Quadrant(const FVector& Centre, const FVector& At);
    // The cold-zone locker: the busiest quadrant of Busy around Centre (most points, ties by the lower quadrant) and, in the
    // quadrant diagonal to it, the Free candidate farthest from Centre (ties by the lexically smaller id); without one there,
    // the Free candidate farthest from Centre anywhere. INDEX_NONE when none is free.
    LOCKDOWN_API int32 PickColdLocker(TConstArrayView<FPoint> Candidates, const FVector& Centre, TConstArrayView<FVector> Busy,
        TFunctionRef<bool(int32)> Free, bool* bOutDiagonal = nullptr);
}

// APP_SPEC §2.1 delivery lockers (快递柜): like the airdrop, a public random drop, but held rather than touched. EXPLORE.LockerCount of
// the locker_* points are drawn per match (server-only), each coming out at its own uniform field T in
// [EXPLORE.LockerEarliestSec, EXPLORE.LockerLatestSec] and leaving unopened EXPLORE.LockerStaySec later. While it is out it
// is public; standing within EXPLORE.LockerRadiusCm for EXPLORE.LockerChannelSec opens it; damage or a hard control
// interrupts. Each opens once per match.
struct LOCKDOWN_API FLDLockerState
{
    struct FLocker
    {
        LDFieldPacing::FPoint Point;
        int64 AppearT = 0;
        int64 LeaveT = 0;
        bool bOpened = false;
        // Whether the last Step saw it out (its public presence changes when this flips).
        bool bShown = false;
        // The contender channelling it and the field T the channel started (invalid: none).
        FGuid Opener;
        int64 ChannelSinceT = 0;
        // Phase 2B 冷区肥柜: the F2 cold zone's high-value locker (EXPLORE.ColdLocker*), not one of the stocked ones.
        bool bCold = false;

        bool IsOut(int64 NowT) const { return !bOpened && NowT >= AppearT && NowT < LeaveT; }
    };
    TArray<FLocker> Lockers;
    double RadiusCm = 0;
    int64 ChannelMs = 0;

    bool Begin(const FLDDemoContentParameters& Parameters, TConstArrayView<LDFieldPacing::FPoint> Points, uint64 Seed, FString& Error);
    // Phase 2B: the cold-zone locker at Point, out from AppearT to LeaveT.
    void AddCold(const LDFieldPacing::FPoint& Point, int64 AppearT, int64 LeaveT);
    // Whether the stocked locker at Id is out at any instant of [FromT, ToT).
    bool StockedOverlaps(FName Id, int64 FromT, int64 ToT) const;
    // F3 卸货口 (方案 A): the escort dock at Id holds [FromT, ToT). Every unopened ordinary stocked locker there that would be
    // out at any instant of it is removed (appended to OutEvicted) and nothing restocks it; the cold locker stays. Called at
    // the match start, before the first Step, so no channel, view or AI target has seen it. Returns how many were removed.
    int32 EvictStockedFor(FName Id, int64 FromT, int64 ToT, TArray<FLocker>& OutEvicted);
    // One boundary of channels: a locker that is out and has no channel starts one for the inside contender with the smallest
    // id; the channel breaks when its opener leaves the disk, takes damage or is hard-controlled, or the locker leaves, and
    // opens the locker once it ran ChannelMs. Opened lists the lockers opened at NowT and their openers; bChanged when any
    // channel or presence changed.
    void Step(int64 NowT, TConstArrayView<LDFieldPacing::FPresence> Living, TArray<TPair<int32, FGuid>>& Opened, bool& bChanged);
    // Earliest field T after NowT at which a locker comes out or leaves, or a running channel completes (MAX_int64 when none).
    int64 NextDueT(int64 NowT) const;
    // The lockers out at NowT.
    void View(int64 NowT, TArray<FLDLockerView>& Out) const;
    // Whether Contender channels a locker now (its owner's FLDOwnerPacingView::bLockerOpening).
    bool IsOpening(const FGuid& Contender) const;
};

// Phase 2D 属性回血球: the orbs one headline event burst (Event, Serial) and how many of them each contender picked; a contender
// may pick while under PickLimit (0: any number).
struct LOCKDOWN_API FLDPointOrbEvent
{
    FName Event;
    uint64 Serial = 0;
    int32 PickLimit = 0;
    TMap<FGuid, int32> Picks;
    bool CanPick(const FGuid& Contender) const { return Contender.IsValid() && (PickLimit <= 0 || Picks.FindRef(Contender) < PickLimit); }
    void NotePick(const FGuid& Contender) { ++Picks.FindOrAdd(Contender); }
};

// APP_SPEC §2.1 second-hand dealer (二手贩子): one per match at a uniform field T in [EXPLORE.PeddlerEarliestSec, PeddlerLatestSec], beside a
// uniform camp anchor, leaving EXPLORE.PeddlerStaySec later.
struct LOCKDOWN_API FLDPeddlerPlan
{
    int64 AppearT = 0;
    int64 LeaveT = 0;
    FName CampAnchor;
    double OffsetAngleRad = 0;
    bool bSpawned = false;
    bool bGone = false;
    // Field T before which a spawn whose placement was blocked is not attempted again.
    int64 RetryT = 0;

    bool Plan(const FLDDemoContentParameters& Parameters, TConstArrayView<FName> Camps, uint64 Seed, FString& Error);
    // Where the dealer may stand beside its camp anchor, in the order placement tries them: OffsetCm toward AngleRad (the
    // plan's spot), the anchor itself, then OffsetCm toward AngleRad turned 45, -45, 90, -90, 135, -135 and 180 degrees. The
    // first clear one is taken, so a building or a standing member on the first two does not keep the dealer away all window.
    static void Spots(const FVector& AnchorCm, double AngleRad, double OffsetCm, TArray<FVector>& Out);
};
