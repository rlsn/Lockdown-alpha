#pragma once

#include "CoreMinimal.h"
#include "World/LDFieldPacing.h"

// Phase 2B 弹簧假人 (APP_SPEC §2.1 rests): each rest life gets its own non-fighting graffiti sandbag on open ground between
// REST.DummyMinCm and REST.DummyMaxCm from it, away from the training camps' aggro circles. A hit of the owner's skill lights
// the delivery-gate ring (TURF.DeliveryRadiusCm) around the dummy's home; once the pushed dummy stops, it is out of the ring
// (green, 叮) or short (its distance shown), and REST.DummyResetSec later it springs back home. Pure rules; the rest owner
// (Framework/LDGameModeRest.cpp) places, judges and resets the bodies.
namespace LDRestDummy
{
    struct FCircle
    {
        FVector CentreCm = FVector::ZeroVector;
        double RadiusCm = 0;
    };

    // The spots tried for a dummy, nearest ring first: rings every StepCm from MinCm to MaxCm around FootCm, Directions
    // points on each, the first pointing away from AwayFromCm (the nearest aggro circle, or +X).
    LOCKDOWN_API void CandidateAims(const FVector& FootCm, const FVector& AwayFromCm, double MinCm, double MaxCm, double StepCm,
        int32 Directions, TArray<FVector>& Out);
    // Whether a dummy standing at SpotCm keeps its whole RingCm ring outside every training camp's aggro circle.
    LOCKDOWN_API bool ClearOfAggro(const FVector& SpotCm, double RingCm, TConstArrayView<FCircle> Circles);
    // Whether a dummy that came to rest at RestCm left the RingCm ring around HomeCm, and how far from home it stopped.
    LOCKDOWN_API bool PushedOut(const FVector& HomeCm, const FVector& RestCm, double RingCm, double& OutDistanceCm);
    // A lit dummy that has not moved yet is not judged before this lift-off grace: a combo's first tick (or a status
    // opener) carries no push, the knock-back lands on a later hit.
    inline constexpr int64 LiftGraceMs = 350;
}

// One rest life's dummy as its owner reads it (FLDOwnerPacingView::RestDummy) and the judge's clock.
struct LOCKDOWN_API FLDRestDummyState
{
    FLDRestDummyView View;
    // The authority ms of the hit that lit the ring, of the last foot sample, and that sample.
    int64 HitAtMs = 0;
    int64 SampledAtMs = 0;
    FVector LastFootCm = FVector::ZeroVector;
    // Whether the lit dummy has moved at all since the hit; before that LDRestDummy::LiftGraceMs holds the judgement.
    bool bLifted = false;

    enum class EStep : uint8 { None, Lit, Judged, ResetDue };
    // One boundary: a new hit of the owner's skill lights the ring (Standing -> Ring); a lit dummy whose foot no longer moved
    // since the last sample (or that was hit SettleMs ago) is judged (PushedOut / Short) and its reset falls ResetMs later;
    // at the reset the caller springs it home and calls Reset.
    EStep Step(int64 NowMs, const FVector& FootCm, bool bSkillHit, double RingCm, int64 ResetMs, int64 SettleMs);
    void Reset(const FVector& HomeCm, double RingCm);
};
