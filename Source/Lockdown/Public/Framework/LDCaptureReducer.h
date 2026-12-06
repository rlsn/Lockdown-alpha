#pragma once

#include "CoreMinimal.h"
#include "Framework/LDCaptureTypes.h"

// ZoneHeld (画地): bInside says whether another contender's zone over the turf now covers the body's feet; it freezes
// his spray without regressing it.
enum class ELDCaptureEventKind : uint8 { Open, Joined, Respawned, ProtectionEnded, Presence, Died, Left, Interrupted, ZoneHeld };

struct FLDCaptureEvent
{
    ELDCaptureEventKind Kind = ELDCaptureEventKind::Presence;
    FLDCombatBodyRef Body;
    FLDCaptureEventTime Time;
    // Commit phase that produced the fact; it orders only exactly simultaneous instants.
    ELDCommitPhase Phase = ELDCommitPhase::Session;
    // Presence result, or the initial presence of a Joined/Respawned body.
    bool bInside = false;
    int64 ProtectedUntilMs = 0;
    // Died only: the contender credited with the kill, invalid otherwise, and the share of the victim's unfinished spray
    // that becomes the killer's progress floor (接盘; 0 when the killer lacks the milestone).
    FGuid Killer;
    int64 TakeoverBp = 0;
    uint64 Ordinal = 0;
    bool bUnprotectedTestRespawn = false;
};

#if WITH_DEV_AUTOMATION_TESTS
// DEV telemetry only, never read by a rule: every reduced change, including the ones inside one boundary that no public
// view shows. An attempt starts a contender's spray (from zero or his floor), a loss drops it back to his floor (exit,
// death, departure, protection or interruption), an interruption is a hard control that did so, a hold is a zone that
// froze it.
struct FLDCaptureDevTally
{
    struct FHolder
    {
        uint32 Attempts = 0;
        uint32 Lost = 0;
        uint32 Interrupted = 0;
        uint32 Held = 0;
        uint32 Sprays = 0;
    };
    uint32 Sprays = 0;
    TMap<FGuid, FHolder> Holders;
};
#endif

// A completed spray mints the wave's emblem for its sprayer at AtMs.
struct FLDCaptureMint
{
    FGuid Owner;
    int64 AtMs = 0;
};

// One contender's spray: running since SinceMs, or frozen at KeptMs by a zone hold.
struct FLDSprayProgress
{
    FGuid Contender;
    bool bRunning = false;
    int64 SinceMs = 0;
    int64 KeptMs = 0;
};

// The final turf (App Spec §2.2). Real-time facts settle before completions at the same instant. Every living,
// unprotected contender inside sprays his own progress at once; ordinary hits never touch it. Leaving, death, departure,
// protection or a hard control drops it back to his floor (the highest ratchet checkpoint it passed, or a takeover
// credit); a zone hold freezes it. The first full spray mints the emblem and closes the turf, clearing every spray and
// floor; the authority reopens it once the emblem is gone. A turf never decides the match.
class LOCKDOWN_API FLDCaptureReducer
{
public:
    bool Begin(int64 OpenAtMs, int64 SprayMs, FString& Error);
    void Reset();
    // The progress floors: a spray past a checkpoint never falls back below it within the wave (App Spec §2.2).
    void SetRatchets(const TArray<int64>& InSprayCheckpointsMs);
    // Mints reduced since the last call, in instant order.
    TArray<FLDCaptureMint> TakeMints() { TArray<FLDCaptureMint> Out = MoveTemp(Mints); Mints.Reset(); return Out; }
    // Closed with a scheduled reopening: that instant; 0 otherwise.
    int64 GetReopenAtMs() const { return State == ELDCircleState::Closed && ReopenAt < MAX_int64 ? ReopenAt : 0; }
    // The contender's spray progress floor (the latched checkpoint or a takeover credit) in this wave.
    int64 GetSprayFloorMs(const FGuid& ContenderId) const { return SprayLatchedMs.FindRef(ContenderId); }
    // 接盘: how many times a killed sprayer's progress passed to the contender.
    uint32 GetTakeovers(const FGuid& ContenderId) const { return Takeovers.FindRef(ContenderId); }
    // 画地 in commit order: whether a zone holds the contender's spray at the end of the queued facts.
    bool IsCommittedZoneHeld(const FGuid& ContenderId) const { const FMember* Member = Committed.Find(ContenderId); return Member && Member->bHeld; }
    bool IsActive() const { return bActive; }
    bool Enqueue(const FLDCaptureEvent& Event, FString& Error);
    // Reduces every fact up to AtMs; sprays due inside land at their own instants.
    bool CloseBoundary(int64 AtMs, FString& Error);

    bool IsOpen() const { return bOpen; }
    ELDCircleState GetState() const { return State; }
    uint64 GetEpoch() const { return Epoch; }
    int64 GetSprayMs() const { return Spray; }
    // Every running or frozen spray, in join order.
    void ReadSprays(TArray<FLDSprayProgress>& Out) const;
    // The contender's spray progress at AtMs (0 without one).
    int64 GetProgressMs(const FGuid& ContenderId, int64 AtMs) const;
    // The member's current life phase in reduced order (Unspawned for a stranger).
    ELDLifePhase GetReducedPhase(const FGuid& ContenderId) const;
    int64 GetOpenAtMs() const { return OpenAt; }
    int64 GetClosedThroughMs() const { return ClosedThrough; }
    // Next integer boundary the authority driver stops at: the opening while unopened, the earliest running spray while
    // open and the scheduled reopening while closed. Otherwise MAX_int64.
    int64 NextDueMs() const;
    // Commit-order view used to validate motion evidence before its boundary closes.
    bool IsCommittedAliveBody(const FLDCombatBodyRef& Body) const;
    bool IsCommittedInside(const FLDCombatBodyRef& Body) const;
    // A contender that joined the capture roster and has not left it.
    bool IsCommittedMember(const FGuid& ContenderId) const;
    uint32 GetCompletedSprays(const FGuid& ContenderId) const { return CompletedSprays.FindRef(ContenderId); }
    // #198: the turf opens when the final field begins, an instant only the timeline knows. Begin with OpenAtMs =
    // MAX_int64 ("not scheduled") and move the opening forward to AtMs, a boundary that is not closed yet, so the next
    // CloseBoundary opens it. Refused when inactive, already open, or not earlier than the current schedule.
    bool ScheduleOpen(int64 AtMs, FString& Error);
    // Closed only, once per wave: the turf reopens empty at AtMs, a boundary that is not closed yet.
    bool ScheduleReopen(int64 AtMs, FString& Error);
#if WITH_DEV_AUTOMATION_TESTS
    const FLDCaptureDevTally& DevTally() const { return DevCounts; }
#endif

private:
    struct FMember
    {
        FLDCombatBodyRef Body;
        ELDLifePhase Phase = ELDLifePhase::Unspawned;
        bool bProtected = false;
        int64 ProtectedUntilMs = 0;
        bool bInside = false;
        bool bHeld = false;
        // Join order: the last same-instant spray tiebreak, after entry into the ring.
        uint64 JoinOrdinal = 0;
    };
    struct FSpray
    {
        bool bRunning = false;
        int64 SinceMs = 0;
        int64 KeptMs = 0;
        // The instant this row began, i.e. the sprayer entered the ring (a hard control keeps it; leaving ends the row):
        // the same-instant spray tiebreak.
        int64 EnteredAtMs = 0;
    };
    static bool Transition(TMap<FGuid, FMember>& Members, const FLDCaptureEvent& Event, bool bTimeOrdered, FString& Error);
    bool Evaluate(int64 Now, const FGuid& Interrupted, FString& Error);
    // 接盘: before a death is reduced, its share of the victim's unfinished spray becomes the killer's floor.
    void TakeOver(const FLDCaptureEvent& Event);
    // Applies the sprays and the reopening due before Limit (at it too when bInclusive).
    bool Advance(int64 Limit, bool bInclusive, FString& Error);
    bool CompleteSpray(const FGuid& Sprayer, int64 At, FString& Error);
    bool Reopen(FString& Error);
    void UpdateSprayLatch(const FGuid& ContenderId, int64 ProgressMs);
    bool BumpEpoch(FString& Error);

    TMap<FGuid, FMember> Committed;
    TMap<FGuid, FMember> Reduced;
    TMap<FGuid, FSpray> Sprays;
    TArray<FLDCaptureEvent> Pending;
    bool bActive = false;
    bool bOpen = false;
    int64 OpenAt = 0;
    int64 Spray = 0;
    int64 ClosedThrough = -1;
    int64 ReopenAt = MAX_int64;
    uint64 NextOrdinal = 0;
    uint64 NextJoin = 0;
    uint64 Epoch = 0;
    double LastReducedSeconds = 0;
    ELDCircleState State = ELDCircleState::NotOpen;
    TMap<FGuid, uint32> CompletedSprays;
    TArray<int64> SprayCheckpointsMs;
    TMap<FGuid, int64> SprayLatchedMs;
    TMap<FGuid, uint32> Takeovers;
    TArray<FLDCaptureMint> Mints;
#if WITH_DEV_AUTOMATION_TESTS
    FLDCaptureDevTally DevCounts;
#endif
};
