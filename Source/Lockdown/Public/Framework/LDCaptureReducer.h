#pragma once

#include "CoreMinimal.h"
#include "Framework/LDCaptureTypes.h"

// Carrying (Turf Rush): bInside says whether the body now carries an emblem; a carrier contests but never sprays or guards.
// ZoneContest (画地): bInside says whether a zone of the contender's own now overlaps the turf; it contests like a carrier.
enum class ELDCaptureEventKind : uint8 { Open, Joined, Respawned, ProtectionEnded, Presence, Died, Left, Interrupted, Carrying, ZoneContest };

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
    // inside this turf that becomes the killer's progress floor here (接盘; 0 when the killer lacks the milestone).
    FGuid Killer;
    int64 TakeoverBp = 0;
    uint64 Ordinal = 0;
    bool bUnprotectedTestRespawn = false;
};

#if WITH_DEV_AUTOMATION_TESTS
// DEV telemetry only, never read by a rule: every reduced change, including the ones inside one boundary that no
// public view shows. An attempt starts a holder's spray progress from zero, a resume continues his paused progress,
// a pause is a contest that froze it, an interruption is a root, stun, taunt or knockback that cleared it and a loss
// ends it without a graffiti (exit, death, departure or interruption).
struct FLDCaptureDevTally
{
    struct FHolder
    {
        uint32 Attempts = 0;
        uint32 Resumes = 0;
        uint32 Paused = 0;
        uint32 Lost = 0;
        uint32 Interrupted = 0;
        uint32 Sprays = 0;
    };
    // Entries into Contested, with or without a paused holder.
    uint32 Contests = 0;
    // Completed sprays; a repaint is a spray that covered another contender's graffiti.
    uint32 Sprays = 0;
    uint32 Repaints = 0;
    // Why graffiti left the flagpole without a win other than a repaint: its owner died or left the match.
    uint32 ClearedByDeath = 0;
    uint32 ClearedByLeave = 0;
    // Frozen guards reset to zero because their owner left the zone while a challenger was inside.
    uint32 GuardResets = 0;
    // Spray instant of the graffiti currently shown, -1 while the flagpole is bare.
    int64 GraffitiSinceMs = -1;
    TMap<FGuid, FHolder> Holders;
};
#endif

// A full guard on a turf mints one emblem for its owner at AtMs.
struct FLDCaptureMint
{
    FGuid Owner;
    int64 AtMs = 0;
};

// One Turf Rush turf (App Spec §2.2). Real-time facts settle before completions at the same instant. Only an uncontested
// living owner guards; a full guard mints an emblem (TakeMints) and the turf cools for the cooldown, keeping its owner,
// who then only guards again. A turf never decides the match.
// Leaving, control and death pause that guard; only a completed repaint resets its current progress.
// Historical guard contribution survives repaints and lives, but never confers eligibility on a dead contender.
class LOCKDOWN_API FLDCaptureReducer
{
public:
    bool Begin(int64 OpenAtMs, int64 SprayMs, int64 GuardMs, int64 CooldownMs, FString& Error);
    void Reset();
    // The progress floors: a spray or guard past a floor never falls back below it (App Spec §2.2).
    void SetShowdownRatchets(const TArray<int64>& InSprayCheckpointsMs, const TArray<int64>& InGuardCheckpointsMs);
    // Showdown prototypes (LDProto): a mint clears the owner (bResetOwner), and a positive DormantMs replaces the cooldown.
    void SetMintPrototype(bool bResetOwner, int64 DormantMs)
    {
        bMintResetsOwner = bResetOwner;
        if (DormantMs > 0) { MintCooldown = DormantMs; }
    }
    // Before the opening: a turf beside Main with the same roster, ratchets and cooldown (anyone sprays).
    bool BeginSibling(const FLDCaptureReducer& Main, FString& Error);
    // Mints reduced since the last call, in instant order.
    TArray<FLDCaptureMint> TakeMints() { TArray<FLDCaptureMint> Out = MoveTemp(Mints); Mints.Reset(); return Out; }
    // Cooling only: the instant the turf reopens; 0 otherwise.
    int64 GetCoolUntilMs() const { return CoolUntil; }
    bool IsCarrying(const FGuid& ContenderId) const { const FMember* Member = Reduced.Find(ContenderId); return Member && Member->bCarrying; }
    // 画地 in commit order: the contender's zone contest the queued facts end with.
    bool IsCommittedZoneContest(const FGuid& ContenderId) const { const FMember* Member = Committed.Find(ContenderId); return Member && Member->bZone; }
    // The contender's spray progress floor on this turf (the latched checkpoint or a takeover credit).
    int64 GetSprayFloorMs(const FGuid& ContenderId) const { return SprayLatchedMs.FindRef(ContenderId); }
    // 接盘: how many times a killed sprayer's progress on this turf passed to the contender.
    uint32 GetTakeovers(const FGuid& ContenderId) const { return Takeovers.FindRef(ContenderId); }
    bool IsActive() const { return bActive; }
    bool Enqueue(const FLDCaptureEvent& Event, FString& Error);
    // Reduces every fact up to AtMs; sprays, mints and reopenings due inside land at their own instants.
    bool CloseBoundary(int64 AtMs, FString& Error);

    bool IsOpen() const { return bOpen; }
    ELDCircleState GetState() const { return State; }
    // The spray progress holder: the sole sprayer while Solo, or the paused holder while Contested.
    const FGuid& GetOccupier() const { return Occupier; }
    uint64 GetEpoch() const { return Epoch; }
    // Solo only. A resumed spray starts at the resume instant minus the paused progress.
    int64 GetSoloSinceMs() const { return State == ELDCircleState::Solo ? SoloSince : 0; }
    int64 GetDueAtMs() const { return State == ELDCircleState::Solo ? DueAt : 0; }
    // Contested with a holder only: spray progress frozen at the contest, in (0, spray].
    int64 GetPausedProgressMs() const { return State == ELDCircleState::Contested ? Paused : 0; }
    const FGuid& GetGraffitiOwner() const { return Owner; }
    ELDGraffitiCause GetGraffitiCause() const { return Owner.IsValid() ? Cause : ELDGraffitiCause::None; }
    // The guard needs its owner alone in the zone: Empty pauses it, Solo and Contested freeze it.
    static bool GuardRunsIn(ELDCircleState Circle) { return Circle == ELDCircleState::Guarded; }
    bool IsGuardRunning() const { return Owner.IsValid() && GuardRunsIn(State); }
    int64 GetGuardDueAtMs() const { return IsGuardRunning() ? GuardDue : 0; }
    // The owner's absence paused, or a challenger in the zone froze, his guard at this progress, in [0, guard].
    int64 GetGuardKeptMs() const { return Owner.IsValid() && !GuardRunsIn(State) ? GuardKept : 0; }
    int64 GetGuardMs() const { return Guard; }
    // The member's current life phase in reduced order (Unspawned for a stranger).
    ELDLifePhase GetReducedPhase(const FGuid& ContenderId) const;
    int64 GetOpenAtMs() const { return OpenAt; }
    int64 GetClosedThroughMs() const { return ClosedThrough; }
    // Next integer boundary the authority driver stops at: the opening while closed, the spray while a sole sprayer
    // accumulates, the mint while the guard runs and the reopening while cooling. Otherwise MAX_int64: a paused contest
    // or a paused or frozen guard adds no stop; a resume inside a step completes at its own instant in CloseBoundary.
    int64 NextDueMs() const;
    // Commit-order view used to validate motion evidence before its boundary closes.
    bool IsCommittedAliveBody(const FLDCombatBodyRef& Body) const;
    bool IsCommittedInside(const FLDCombatBodyRef& Body) const;
    // A contender that joined the capture roster and has not left it.
    bool IsCommittedMember(const FGuid& ContenderId) const;
    int64 GetBankedGuardMs(const FGuid& ContenderId) const { return BankedGuard.FindRef(ContenderId); }
    int64 GetEffectiveGuardMs(const FGuid& ContenderId, int64 AtMs) const;
    // Every guard the contender held through AtMs (BankedGuard plus the running guard not yet accounted).
    int64 GetHistoricalGuardMs(const FGuid& ContenderId, int64 AtMs) const;
    // SHOWDOWN.GuardRatchetSec: the highest checkpoint a contender's own guard passed, the start of his next graffiti's guard.
    int64 GetGuardFloorMs(const FGuid& ContenderId) const { return GuardFloors.FindRef(ContenderId); }
    uint32 GetCompletedSprays(const FGuid& ContenderId) const { return CompletedSprays.FindRef(ContenderId); }
    // #198: the zone opens when the final field begins, an instant only the timeline knows. Begin with OpenAtMs =
    // MAX_int64 ("not scheduled") and move the opening forward to AtMs, a boundary that is not closed yet, so the next
    // CloseBoundary opens it. Refused when inactive, already open, or not earlier than the current schedule.
    bool ScheduleOpen(int64 AtMs, FString& Error);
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
        bool bCarrying = false;
        bool bZone = false;
    };
    static bool Transition(TMap<FGuid, FMember>& Members, const FLDCaptureEvent& Event, bool bTimeOrdered, FString& Error);
    bool Evaluate(const FLDCaptureEventTime& At, const FGuid& Interrupted, FString& Error);
    // 接盘: before a death inside the turf is reduced, its share of the victim's unfinished spray becomes the killer's floor.
    void TakeOver(const FLDCaptureEvent& Event);
    // Applies the sprays, mints and reopenings due before Limit (at it too when bInclusive).
    bool Advance(int64 Limit, bool bInclusive, FString& Error);
    bool CompleteSpray(FString& Error);
    bool CompleteMint(FString& Error);
    bool Reopen(FString& Error);
    bool AccountGuard(int64 ThroughMs, FString& Error);


    TMap<FGuid, FMember> Committed;
    TMap<FGuid, FMember> Reduced;
    TArray<FLDCaptureEvent> Pending;
    bool bActive = false;
    bool bOpen = false;
    int64 OpenAt = 0;
    int64 Spray = 0;
    int64 Guard = 0;
    int64 ClosedThrough = -1;
    int64 SoloSince = 0;
    int64 DueAt = 0;
    int64 Paused = 0;
    int64 GuardDue = 0;
    int64 GuardKept = 0;
    uint64 NextOrdinal = 0;
    uint64 Epoch = 0;
    double LastReducedSeconds = 0;
    ELDCircleState State = ELDCircleState::NotOpen;
    FGuid Occupier;
    FGuid Owner;
    TMap<FGuid, int64> BankedGuard;
    TMap<FGuid, uint32> CompletedSprays;
    int64 GuardAccountedThroughMs = 0;
    ELDGraffitiCause Cause = ELDGraffitiCause::None;
    TArray<int64> SprayCheckpointsMs;
    TArray<int64> GuardCheckpointsMs;
    TMap<FGuid, int64> SprayLatchedMs;
    TMap<FGuid, uint32> Takeovers;
    int64 GuardLatchedMs = 0;
    void UpdateSprayLatch(const FGuid& ContenderId, int64 ProgressMs);
    void UpdateGuardLatch(int64 ProgressMs);
    TMap<FGuid, int64> GuardFloors;
    void KeepGuardFloor(const FGuid& ContenderId, int64 ProgressMs);
    int64 MintCooldown = 0;
    bool bMintResetsOwner = false;
    int64 CoolUntil = 0;
    TArray<FLDCaptureMint> Mints;
#if WITH_DEV_AUTOMATION_TESTS
    FLDCaptureDevTally DevCounts;
#endif
};
