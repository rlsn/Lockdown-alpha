#pragma once

#include "CoreMinimal.h"

struct FPostProcessSettings;

namespace LDCamera
{
    // The fixed exposure every gameplay camera renders with: manual, no physical-camera term, no bias, brightness 1.
    void ApplyFixedExposure(FPostProcessSettings& Settings);

    inline constexpr float DefaultArmLength = 2250.f;
    inline constexpr float MinArmLength = 1300.f;
    inline constexpr float MaxArmLength = 2400.f;
    inline constexpr float ZoomStep = 80.f;
    // Saved zoom values retain their meaning; every camera pose uses 70% of the previous 1.2x arm.
    inline constexpr float ArmScale = .84f;
    inline constexpr float Pitch = -62.f;
    // #97: north-up (world -Y at the top of the screen), so the square field and its minimap line up with the screen.
    inline constexpr float Yaw = -90.f;
    inline constexpr float FieldOfView = 55.f;
    inline constexpr float TargetOffsetZ = 20.f;

    inline float PanDelta(float Delta)
    {
        // A stalled frame is not a history of pointer/key input; do not turn it into a multi-metre pan.
        return FMath::IsFinite(Delta) ? FMath::Clamp(Delta,0.f,.05f) : 0.f;
    }

    inline double TrackGroundHeight(double CurrentZ, double TargetZ, float Delta)
    {
        if (!FMath::IsFinite(Delta) || Delta <= 0.f) { return CurrentZ; }
        // Height settles with elapsed time even when a slow frame caps horizontal pan input.
        return FMath::Lerp(CurrentZ, TargetZ, 1. - FMath::Exp(-10. * double(Delta)));
    }

    inline bool IsValidArmLength(float Value)
    { return FMath::IsFinite(Value) && Value >= MinArmLength && Value <= MaxArmLength; }
}
