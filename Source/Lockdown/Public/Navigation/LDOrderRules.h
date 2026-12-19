#pragma once

#include "CoreMinimal.h"
#include "Navigation/LDOrderTypes.h"
#include "Combat/LDCombatTypes.h"
#include "Vision/LDViewTypes.h"

// Authority order book of one controller, bound to one match and life. Its request watermark and activation
// throttle only mean something against that match's clock (which restarts at 0 in every match) and that life's
// identities, while the controller outlives both: a new binding or a match reset starts all of it over together.
struct FLDOrderBook
{
    uint32 Match=0;
    uint32 Life=0;
    // Newest identity received for this binding; a later order must exceed it.
    FLDMoveIdentity Received;
    // Earliest authority second of this match at which the next non-Stop order may activate.
    double NextActivationSeconds=0;

    bool IsBoundTo(uint32 InMatch, uint32 InLife) const { return Match==InMatch && Life==InLife; }
    void Bind(const FLDMoveIdentity& Identity)
    {
        Reset();
        Match=Received.Match=Identity.Match;
        Life=Received.Life=Identity.Life;
    }
    void Reset() { *this=FLDOrderBook(); }
    bool ActivationDue(double NowSeconds) const { return NowSeconds>=NextActivationSeconds; }
    void ArmActivation(double NowSeconds, double IntervalSeconds) { NextActivationSeconds=NowSeconds+IntervalSeconds; }
};

namespace LDOrderRules
{
    // D03 attack-move acquisition among the currently visible units: the planar-nearest unit within RadiusCm
    // of FootCm, never the attacker itself; equal distances take the smaller observer handle.
    // Returns the unit index, or INDEX_NONE when no candidate qualifies.
    LOCKDOWN_API int32 NearestCandidate(const TArray<FLDObservedUnitView>& Units, const FVector& FootCm,
        double RadiusCm, const FGuid& Self);

    // Holding the move button repeats the ground order toward the pointer: at most once per HeldMoveRepeatSeconds
    // (8 per second) and only once the pointer's ground point moved HeldMoveShiftCm from the last order's, so a still
    // pointer sends nothing more. The server's activation throttle and newest-pending replacement stay the only
    // admission path.
    // The identity the owning client tags its saved moves with, so a correction replays only moves of the order the body
    // walks: the ground order walked from its send frame (Early, even under a newer Shift step), else the accepted order
    // still predicted under a pending replacement; neither across a Stop or its newer cancellation epoch. Otherwise Local,
    // whose order is 0 when Revoked names it (an early walk that ended unrun: its moves must not replay), keeping the
    // match, life and epoch the server checks.
    LOCKDOWN_API FLDMoveIdentity PredictedMoveIdentity(const FLDMoveIdentity& Local, const FLDMoveIdentity& Active,
        const FLDMoveIdentity& Early, bool bLocalStop, const FLDMoveIdentity& Revoked);

    constexpr double HeldMoveRepeatSeconds = .125;
    constexpr double HeldMoveShiftCm = 40.;
    LOCKDOWN_API bool ShouldRepeatHeldMove(double NowSeconds, double LastSentSeconds, const FVector& LastGroundCm,
        const FVector& GroundCm);
    // #337 §3.2: rapid right-click move spam coalesces within 50 ms (20 Hz) when the target ground point shifted < 15 cm,
    // bound strictly to the cached move identity with zero queued steps or intervening commands.
    constexpr double ClickMoveCoalesceSeconds = .05;
    constexpr double ClickMoveCoalesceCm = 15.;
    LOCKDOWN_API bool ShouldCoalesceClickMove(double NowSeconds, double LastSentSeconds, const FVector& LastGroundCm,
        const FVector& GroundCm, const FLDMoveIdentity& CurrentLocal, const FLDMoveIdentity& CachedMoveIdentity,
        int32 QueuedStepCount = 0);
    // P1-A knockback hold: a spatial order its body cannot plan while a push carries it through the air (the knockback's root
    // motion, or the fall it leaves the body in) is neither refused nor steered mid-air: it waits as the pending request,
    // tried again in the first Actions phase after the body stands again, unless it waited longer than KnockbackOrderFreshMs
    // since it first could not plan. A newer order replaces it (newest pending).
    // The window is judged first: past it the held order Expired (dropped with a KnockedBack refusal, even on the very step
    // the body lands, so an intent older than the window never runs late); within it Retry once landed, else Hold.
    constexpr int64 KnockbackOrderFreshMs = 350;
    enum class EAirborneOrder : uint8 { Hold, Retry, Expired };
    LOCKDOWN_API bool AirborneOrderFresh(int64 HeldSinceMs, int64 NowMs);
    LOCKDOWN_API EAirborneOrder AirborneOrderStep(bool bAirborne, int64 HeldSinceMs, int64 NowMs);
    // P1-B 地面投掷超射程规则 (拍板项 1): what a ground-point skill aimed at PointCm from FootCm does, the one rule the server's
    // CastPoint admission and the owner's aim preview both follow. Within RangeCm (planar) it lands on the point (InReach).
    // Beyond it, under ApproachAll, or under Smart for a precise placement (FLDCombatEntryView::bPrecisePlacement), the body
    // walks into range and lands it on the point (Approach, OutPoint the point); otherwise it casts at once from where it
    // stands on the range's rim toward the point (ClampToRange, OutPoint there, at the foot's height). A point already
    // clamped to the castable ground (the shore or a wall's foot along the cast, LDGroundLanding) is what this rule sees.
    enum class EGroundCast : uint8 { InReach, ClampToRange, Approach };
    LOCKDOWN_API bool GroundOverreachApproaches(ELDGroundOverreach Policy, bool bPrecisePlacement);
    LOCKDOWN_API EGroundCast GroundCastPlan(const FVector& FootCm, const FVector& PointCm, double RangeCm, ELDGroundOverreach Policy,
        bool bPrecisePlacement, FVector& OutPoint);
    // A received overreach byte: a known ELDGroundOverreach value (Out), or false for anything else.
    LOCKDOWN_API bool ReadGroundOverreach(uint8 Wire, ELDGroundOverreach& Out);
    // The hold preview of a rim cast (ClampToRange): the arc of the range ring drawn heavier, centred on the aim, this wide.
    constexpr double OverreachArcDegrees = 30.;
    // A quick tap's (under the hold preview time) landing mark flashes this long where the cast lands.
    constexpr double TapImprintSeconds = .15;
    // blink_back: inside its window a cooling key with no ready charge dashes back to what its release left.
    LOCKDOWN_API bool BlinkRecastReady(int64 BlinkUntilMs, int64 ReadyAtMs, int32 Charges, int64 CooldownMs, int64 NowMs);
    // S0: what a bound Q/W/E key does when it goes down. Blink: a blink_back recast is sent at once whatever the skill aims
    // with (no hold, no preview); Hold: a self skill under 自施技能长按预览 (bSelfCastHold), or an aimed one under QuickCast,
    // waits for its release, a left click or a cancel; Activate: the ordinary press (the D, an empty slot, a self skill without
    // the hold switch fires at once, an aimed skill without QuickCast arms).
    enum class ESkillPress : uint8 { Activate, Hold, Blink };
    LOCKDOWN_API ESkillPress SkillPressStep(bool bHeld, bool bSelf, bool bAimed, bool bFiresOnPress, bool bQuickCast, bool bBlinkReady,
        bool bSelfCastHold);
    // #335 §1.2: intersects a pointer ray with horizontal plane Z = PlaneZ (ignoring walls/roofs) and resolves the
    // planar aim direction from CasterFeet; within AimDeadzoneCm (8 cm) of CasterFeet it falls back to CasterForward.
    constexpr double AimDeadzoneCm = 8.;
    LOCKDOWN_API bool IntersectElevationPlane(const FVector& RayOrigin, const FVector& RayDirection, double PlaneZ,
        const FVector& FallbackForward, const FVector& FallbackFeet, FVector& OutWorldPoint);
    LOCKDOWN_API FVector ResolveElevationAimDirection(const FVector& CasterFeet, const FVector& AimWorldPoint,
        const FVector& CasterForward);
    // #335 §2.2: clips a 2D screen segment [InOutA, InOutB] against [Min, Max] (Liang-Barsky); false if wholly outside.
    LOCKDOWN_API bool ClipViewportSegment(FVector2D& InOutA, FVector2D& InOutB, const FVector2D& Min, const FVector2D& Max);


    // Shift queue (2026-11-06 user decision): Shift + right click / A-click / Q W 1 2 D appends a step behind the current
    // order instead of replacing it. At most MaxQueuedSteps steps wait; a further Shift command is refused (QueueFull).
    constexpr int32 MaxQueuedSteps = 8;
    // The queue's head starts only when nothing else holds the body: no pending request, no current order and no queued
    // action still in Combat (queued, winding up or releasing).
    LOCKDOWN_API bool QueueHeadDue(bool bPending, bool bActive, bool bActionRunning);
    // How the end of the current step (or a refused step) treats the steps behind it: an arrival, a refusal or an early
    // end of that one step (no path, blocked, target lost or dead, knocked back) moves on to the next step; a Stop,
    // death, a lost life, match or lease, or a taunt/lure takeover drops the whole queue.
    enum class EQueueAfter : uint8 { Next, Clear };
    LOCKDOWN_API EQueueAfter QueueAfter(ELDOrderFailure Failure);
    // A queued action step is settled once Combat finished or refused it (an expired receipt also counts).
    LOCKDOWN_API bool QueuedActionSettled(ELDCombatPhase Phase);
    // A queued direction skill keeps the ground point it was aimed at and is re-aimed from where the body stands when its
    // turn comes: the planar unit direction from FootCm to AimCm. False when the point is under the body (or not finite).
    LOCKDOWN_API bool QueuedAimDirection(const FVector& FootCm, const FVector& AimCm, FVector& OutDirection);

    // A then left click (2026-11-07 user decision): a click on an attackable visible unit (the same pointer pick as a right
    // click) attacks that unit exactly like a right click (AttackUnit); a click anywhere else is an attack-move toward the
    // ground point (AttackMove).
    LOCKDOWN_API ELDSpatialOrderKind AttackConfirmKind(bool bUnitUnderPointer);
    // A non-Shift Q/W/D request (2026-11-07 user decision): an entry whose current availability is a refusal
    // (cooldown, momentum, control, empty slot, no active, ...) is refused at once and leaves the current move or attack
    // order, the pending request and the shift queue as they were. Only a ready entry goes on (the own ability windup,
    // Busy, only delays it); an admitted request then replaces the order or drops the queue as before.
    LOCKDOWN_API bool SkillRequestReady(ELDCombatReject Unavailable);

    // A taunt forces the one current order of a body (CONTENT_AND_BALANCE 15.5): Begin replaces any other order (or a
    // forced chase of an earlier taunter), Keep advances the forced chase, End returns control when the taunt is gone
    // (the replaced order is not resumed), None leaves ordinary orders alone. While taunted every own order is refused.
    enum class EForcedOrder : uint8 { None, Begin, Keep, End };
    LOCKDOWN_API EForcedOrder ForcedOrderStep(bool bTaunted, bool bActiveForced, bool bSameTaunter);

    // A forced chase that ended by itself is re-created only after RetryAt, on the match-relative authority clock. That
    // clock restarts at 0 every match while the order component persists, so a new match must clear it.
    struct FForcedRetry
    {
        double RetryAtSeconds = 0;
        void Hold(double NowSeconds, double IntervalSeconds) { RetryAtSeconds = NowSeconds + IntervalSeconds; }
        bool IsDue(double NowSeconds) const { return NowSeconds >= RetryAtSeconds; }
        void ResetMatch() { RetryAtSeconds = 0; }
    };

    // Basic-attack pursuit without idle gaps (2026-11-07 user decision: a started windup lands at any distance while the
    // target stays seen, so a chase at a similar speed runs approach -> windup in range -> hit -> keep chasing -> next windup).
    // Only an action still winding up holds the attack order in place. A basic due at NowMs releases later in this same
    // Actions phase (ReleaseDue runs after Navigation) and lands wherever the seen target is, so it no longer holds the body.
    LOCKDOWN_API bool ActionHoldsChase(bool bActionInProgress, ELDCombatEntry Entry, int64 ReleaseAtMs, int64 NowMs);
    // Press: in range while the next beat is not ready yet, a target that walked away since the order's previous sample
    // (by at least PressShiftCm along the attacker-to-target line) is followed instead of waited for at the range edge;
    // one that walked closer ends the press and a still sample keeps the current choice. Out of range, an action in
    // progress, a blocked or ready attack, or closing in after a refused start never press, and neither does a sample
    // jump beyond PressSampleLimitCm (another target or a displacement, not a walk).
    constexpr double PressShiftCm = 1.;
    constexpr double PressSampleLimitCm = 200.;
    struct FChasePressInput
    {
        bool bWasPressing = false;
        bool bInRange = false;
        bool bActing = false;
        bool bAttackAllowed = false;
        bool bBeatReady = false;
        bool bCloseIn = false;
        FVector AttackerFootCm = FVector::ZeroVector;
        FVector PreviousTargetFootCm = FVector::ZeroVector;
        FVector TargetFootCm = FVector::ZeroVector;
    };
    LOCKDOWN_API bool ChasePress(const FChasePressInput& Input);

    // #167 auto attack after cast (local setting, on by default; user decision: "主要是为了修复手感, 让战斗持续,而不是放完技能后傻站着挨打").
    // Client intent only: the follow-up is an ordinary non-Shift AttackUnit order the server validates like a right click.
    struct FCastFollowUpInput
    {
        bool bEnabled = false;
        bool bQueued = false;
        ELDSpatialOrderKind CastKind = ELDSpatialOrderKind::CastUnit;
        // The unit-target skill's own target.
        FGuid CastTarget;
        uint32 CastEpoch = 0;
        // The target of the currently accepted AttackUnit, never a queued or refused request.
        bool bPriorAttackCurrent = false;
        FGuid PriorTarget;
        uint32 PriorEpoch = 0;
    };
    // Chosen when the cast order is sent: off or Shift-queued (the queue defines what follows) -> none; a unit skill ->
    // its own target; a ground/direction skill -> the unit the accepted attack names, otherwise none (stand).
    LOCKDOWN_API bool CastFollowUpTarget(const FCastFollowUpInput& Input, FGuid& OutTarget, uint32& OutEpoch);
    // What a receipt of the cast order does to its pending follow-up: Wait while it is queued or running, Attack once
    // the server completed it without failure while it is still the newest own order and the target is still visible,
    // Drop on anything else (refused, cancelled, superseded by a newer own order or Stop, target gone).
    enum class ECastFollowUp : uint8 { Wait, Attack, Drop };
    LOCKDOWN_API ECastFollowUp CastFollowUpStep(ELDOrderStatus Status, ELDOrderFailure Failure, bool bNewestOwnOrder,
        bool bTargetVisible);
}
