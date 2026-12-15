#pragma once
#include "CoreMinimal.h"
#include "Combat/LDCombatTypes.h"
#include "Navigation/LDOrderTypes.h"

enum class ELDCombatPreInputMode : uint8
{
    Direct,
    Unit,
    GroundPoint
};

struct LOCKDOWN_API FPendingCombatIntent
{
    ELDCombatEntry Entry = ELDCombatEntry::None;
    ELDCombatPreInputMode CastMode = ELDCombatPreInputMode::Direct;
    FGuid TargetHandle;
    uint32 ObservationEpoch = 0;
    FVector GroundPointCm = FVector::ZeroVector;
    FName SurfaceHint;
    FVector AimDirection = FVector::ZeroVector;
    int64 ExpiresAtMs = 0;
    FLDCombatActionRequest Action;
    FLDSpatialOrderRequest SpatialOrder;
    // Pressed before a walk into cast range that a pre-input flush started for an earlier step: it waits behind that walk
    // rather than replacing it unseen (CB-01 review); presses made during a walk the player sees are never queued here.
    bool bBehindWalk = false;
};

namespace LDCombatPreInput
{
    constexpr int64 HoldWindowMs = 450;
    constexpr double HoldSeconds = 0.45;
    constexpr int32 MaxBufferedSteps = 2;
    constexpr double CloseDashConeCm = 220.0;
    constexpr double CloseDashStopCm = 135.0;
    constexpr double CloseDashCosHalfAngle = 0.8660254037844386; // cos(30 deg)

    // The server keeps a queued Q/W/E/D request while the caller's own ability windup releases within HoldWindowMs.
    LOCKDOWN_API bool ServerHolds(ELDCombatEntry Entry, bool bOwnAbilityWindup, int64 ReleaseAtMs, int64 NowMs);
    LOCKDOWN_API bool IsDirectEntry(ELDCombatEntry Entry);
    LOCKDOWN_API bool FiresOnPress(ELDCombatEntry Entry);
    LOCKDOWN_API bool IsWindingUp(const FLDCombatOwnerView& View, int64 NowMs);
    // Bounded 2-step FIFO buffer: a 3rd buffered intent evicts the oldest buffered intent and retains the newest 2 steps.
    LOCKDOWN_API void EnqueueFIFO(TArray<FPendingCombatIntent>& Queue, FPendingCombatIntent&& Intent,
        TOptional<FPendingCombatIntent>& OutEvicted);
    // Hard CC (stun/silence) clears buffered pre-inputs when it outlasts the remaining windup by more than HoldWindowMs.
    LOCKDOWN_API bool ShouldClearForHardControl(int64 ControlExpiresAtMs, int64 WindupReleaseAtMs);
    // Clamps an innate dash without card_pass_through to stop at 135cm from an engaged/hovered enemy within a 220cm, +-30 deg cone.
    LOCKDOWN_API double ClampInnateDashDistance(double PlannedDistanceCm, const FVector& StartFootCm,
        const FVector& Direction, const FVector& EnemyCenterCm, bool bHasPassThroughCard);
    // CB-02: the body's last basic target still pins its dash only while that swing started within the combat window
    // (MOMENTUM.IdleDelayMs, the same "still fighting" span momentum uses); an abandoned target never zeroes a dash.
    LOCKDOWN_API bool AttackTargetStillEngaged(int64 AttackedAtMs, int64 NowMs, int64 CombatWindowMs);
    // The buffered head waits only behind a walk into cast range that a flush started for an earlier buffered step and that
    // is still walking; otherwise the next step goes (and an accepted one replaces a walk) (CB-01).
    LOCKDOWN_API bool FlushWaitsForWalk(bool bHeadBehindWalk, bool bWalkInFlight);
    // Phase 2E pre-input tails: a press its slot's cooldown (CooldownLeftMs until a charge is back) or its caster's hard control
    // (ControlLeftMs) still stops is held, and fires the moment both are over, when each is within its tail
    // (COMBAT.PreInputCooldownTailSec / PreInputControlTailSec). Nothing left to wait for, or more than a tail, holds nothing.
    LOCKDOWN_API bool HoldsForTail(int64 CooldownLeftMs, int64 ControlLeftMs, int64 CooldownTailMs, int64 ControlTailMs);
    // The time until a charge of a track is back (0 when one is ready now): ReadyAtMs is when the last charge is back and every
    // charge recovers ChargeMs (LDCombatSourceRules::ChargesReady).
    LOCKDOWN_API int64 ChargeLeftMs(int64 ReadyAtMs, int64 NowMs, int32 Charges, int64 ChargeMs);
}
