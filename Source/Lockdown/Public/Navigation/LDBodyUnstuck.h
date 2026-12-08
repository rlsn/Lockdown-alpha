#pragma once

#include "CoreMinimal.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "World/LDWorldQueryTypes.h"

// Server unstuck fallback (2026-12-08 user decision): a living contender body (human or AI, same rule) in a running field
// or final field that has had no legal route at all for NoRouteRelocateMs continuous milliseconds is moved to the nearest
// legal standing ground on the main connected navmesh. No protection, no penalty: only the position changes.
// "No legal route" means the body's own grounded pose cannot start any complete route to the main navmesh reference (the
// field capture every field and final spawn is validated against), planned exactly like a move order. It is never judged
// from a clicked destination.
namespace LDBodyUnstuck
{
    // 2026-12-08 user-approved value. A named constant rather than a content parameter: see docs MOVEMENT_INPUT_AND_CAMERA.md.
    inline constexpr int64 NoRouteRelocateMs = 5000;
    // Cadence of the route probe per body (one complete-route query each); bounds the per-step cost.
    inline constexpr int64 ProbeIntervalMs = 1000;
    // At most this many destination searches (each up to a few hundred path queries) run per authority step; other due
    // bodies keep their expired timer and are probed and relocated on a later step.
    inline constexpr int32 MaxRelocationsPerStep = 1;
    // Destination search: rings around the stuck foot, nearest first.
    inline constexpr double RingStepCm = 150.;
    inline constexpr double MaxRingRadiusCm = 3000.;
    inline constexpr int32 RingDirections = 12;
    // A destination with another living body (camp member or contender) this close is used only when no clear one exists.
    inline constexpr double CrowdRadiusCm = 600.;
    // A destination never overlaps another living body's standing space.
    inline constexpr double BodyClearanceCm = 100.;

    // What one probe saw. Unknown (no reliable judgement: root motion, dash, missing world or navigation) resets the timer
    // like a route does, so only a continuous run of None observations relocates.
    enum class ERoute : uint8 { Unknown, Connected, None };

    struct FTracker
    {
        FLDCombatBodyRef Body;
        int64 NoRouteSinceMs = -1;
        int64 NextProbeAtMs = MIN_int64;
    };

    // A failed route probe from the body's own pose: the failures that belong to the body's standing (no native support,
    // off the registered surface, embedded, on a disconnected island) are None; world/navigation availability is Unknown.
    LOCKDOWN_API ERoute ClassifyProbe(bool bPlanned, ELDWorldQueryFailure Failure);
    LOCKDOWN_API const TCHAR* FailureName(ELDWorldQueryFailure Failure);
    LOCKDOWN_API bool ProbeDue(const FTracker& Tracker, const FLDCombatBodyRef& Body, int64 NowMs);
    // Records one probe of Body at NowMs and schedules the next. A different body (a new life) starts over. True when the
    // body has had no route for NoRouteRelocateMs continuously and must be relocated now.
    LOCKDOWN_API bool Observe(FTracker& Tracker, const FLDCombatBodyRef& Body, ERoute Route, int64 NowMs);
    // After a relocation (or a fresh body) the run starts over.
    LOCKDOWN_API void Reset(FTracker& Tracker);

    // Legal standing ground on the main connected navmesh near Hint (a ring sample or a fallback anchor); false when none.
    using FMainGround = TFunctionRef<bool(const FVector& Hint, FLDLegalGround& Out)>;
    // The nearest legal main-mesh ground around FromFoot: ring samples nearest first, then Fallbacks (e.g. field spawn
    // anchors) nearest first. A candidate within BodyClearanceCm of another body is never chosen; one within CrowdRadiusCm
    // is chosen only when no clear candidate exists.
    LOCKDOWN_API bool ChooseDestination(const FVector& FromFoot, TConstArrayView<FVector> OtherBodies,
        TConstArrayView<FVector> Fallbacks, FMainGround MainGround, FLDLegalGround& Out);
}
