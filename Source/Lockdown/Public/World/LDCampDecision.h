#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Vision/LDVisionDirector.h"
#include "World/LDWorldQueryTypes.h"

class FLDDemoContentSnapshot;

enum class ELDCampBrainPhase : uint8 { Idle, Engaged, Returning };
enum class ELDCampIntent : uint8 { Hold, Chase, RequestBasicAttack, ReturnHome, ResetReady };

struct FLDCampBrain
{
    ELDCampBrainPhase Phase = ELDCampBrainPhase::Idle;
    TOptional<double> LostTargetSinceSeconds;
};

struct FLDCampHome
{
    FLDWorldRevision World;
    FVector PositionCm = FVector::ZeroVector;
    FName SurfaceId;
};

struct FLDCampDecisionInput
{
    FLDMatchContext Match;
    FLDWorldRevision World;
    FLDCombatBodyRef Self;
    double NowSeconds = 0;
    FVector FootCm = FVector::ZeroVector;
    // The support height sight measures this member at; unset falls back to FootCm.Z.
    TOptional<double> SightGroundZ;
    bool Grounded = false;
    FName SurfaceId;
    FVector CampAnchorFootCm = FVector::ZeroVector;
    FLDCampHome MemberHome;
    FLDCampBrain Brain;
    FName MonsterId;
    // The member's live attack reach in cm (ReadCombatBody, including camp body cards such as eagle_stance); unset falls back
    // to Monster->AttackRangeCm.
    TOptional<double> AttackRangeCm;
    bool bObservationComplete = false;
    bool MovementAllowed = false;
    bool AttackAllowed = false;
    bool BasicAttackReady = false;
    // #28: this life was reset where it stood because its way home was a dead end, and has not reached home since.
    // Beyond the leash it then holds its ground: it fights back from where it stands instead of returning or chasing,
    // and heads home again only once its target is lost and the grace has run out.
    bool bStrandedInPlace = false;
    // An engaged member's chase has made no path progress for CAMP.ReturnDeadEndSec (it was not attacking or held up at its
    // goal meanwhile): it gives the chase up and returns, as a leash would.
    bool bChaseStalled = false;
    // APP_SPEC §2.1 野怪加班: the nearest living contender the caller found eligible (out of the rest space, not respawn
    // protected), sampled now. An engaged member then hunts it wherever it is and never leashes home; unset keeps the
    // ordinary rules. It never engages an idle member.
    TOptional<FLDAuthorityTargetSample> OvertimeTarget;
    // The overtime target passed the camp's sight rule from this member now; out of sight it is chased, never swung at.
    bool bOvertimeTargetVisible = false;
};

// #28: bounds one Returning cycle that finds no legal way home. Pure bookkeeping; the camp director reports
// plans and motion and resets the member where it stands once bDeadEnd is set (CAMP.ReturnDeadEnd*).
struct LOCKDOWN_API FLDCampReturnWatch
{
    uint64 Epoch = 0;
    int32 RefusedPlans = 0;
    double LastProgressSeconds = 0;
    double LastTickSeconds = 0;
    double NextPlanSeconds = 0;
    bool bWarned = false;
    bool bDeadEnd = false;

    // A new ReturnEpoch starts fresh bookkeeping; the current epoch keeps it.
    void Observe(uint64 InEpoch, double NowSeconds);
    // Path progress restarts the no-progress clock.
    void Progressed(double NowSeconds) { LastProgressSeconds = NowSeconds; }
    // Once per decision: time since the previous tick in which the member was not free to move (control) pauses the
    // no-progress clock instead of restarting it, so alternating control never keeps a dead end from being found.
    void Tick(double NowSeconds, bool bFreeToMove);
    bool MayPlan(double NowSeconds) const { return !bDeadEnd && NowSeconds >= NextPlanSeconds; }
    void PlanAccepted() { RefusedPlans = 0; }
    // A refused plan waits RetrySeconds before the next one; the MaxRefused-th consecutive refusal ends the return.
    // Returns true when this call set bDeadEnd.
    bool PlanRefused(double NowSeconds, int32 MaxRefused, double RetrySeconds);
    // Free to move but without path progress for LimitSeconds ends the return. Returns true when this call set bDeadEnd.
    bool Stalled(double NowSeconds, double LimitSeconds);
};

// How far a camp walk has come along its path, counted from where the body stood when the path was planned or detoured.
// A fresh path from a body standing among its first corners already measures past them, so the baseline is the foot's
// own measure, never 0: otherwise every replan reads as progress and a member that never moves is never found stalled.
struct LOCKDOWN_API FLDCampPathProgress
{
    double Best = 0;
    double LastSeconds = 0;

    void Start(const TArray<FVector>& Path, const FVector& FootCm, double NowSeconds);
    // True when the foot has gone at least MinStepCm further along the path than ever before.
    bool Observe(const TArray<FVector>& Path, const FVector& FootCm, double NowSeconds, double MinStepCm = 10.);
};

struct FLDCampDecision
{
    FLDCampBrain NextBrain;
    ELDCampIntent Intent = ELDCampIntent::Hold;
    TOptional<FLDCombatBodyRef> Target;
    TOptional<FVector> GoalFootCm;
};

namespace LDCampDecision
{
    // HostileSources are the contender bodies whose committed hostile contact with this camp the
    // member has consumed since its last reset. Candidates are this authority phase's samples that the
    // caller proved Visible with TraceSight from the member foot at the current registry revision; sight
    // faults are reported before this call. TraceSight decides occlusion only: a target is eligible
    // only when it is a hostile source within PerceptionRadiusCm of the member's current foot. The
    // leash bounds the member itself, never its target. Both views are borrowed; nothing is stored
    // and no write permit is granted.
    LOCKDOWN_API bool Evaluate(const FLDDemoContentSnapshot& Catalog, FName CampId,
        const FLDCampDecisionInput& Input, TConstArrayView<FLDCombatBodyRef> HostileSources,
        TConstArrayView<FLDAuthorityTargetSample> Candidates, FLDCampDecision& Out, FString& Error);
}
