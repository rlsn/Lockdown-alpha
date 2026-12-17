#pragma once
#include "CoreMinimal.h"
#include "Math/Color.h"

// The red outline of the enemy under the pointer and of the one the own attack order goes for: the line comes up on hover, the
// body blinks white once when it becomes the target, then keeps the line and a faint red over it until it no longer is.
// Pure timing; ULDNavigationComponent::UpdateOutlines puts it on the one or two bodies it concerns
// (ULDHumanoidVisualComponent::WearOutline, LDHitVfx::OutlineMaterial). Local presentation of units this player sees.
namespace LDBodyOutline
{
    inline constexpr double LineInSeconds = .09;
    inline constexpr double LeaveSeconds = .16;
    inline constexpr double BlinkSeconds = .32;
    // The fill stands at its full share this far into the blink and settles to SettledFill by its end.
    inline constexpr float FillPeakAt = .3f;
    inline constexpr float SettledFill = .55f;
    // The red's and the white's opacity over the body at full share.
    inline constexpr float FillOpacity = .24f;
    inline constexpr float BlinkOpacity = .8f;
    inline constexpr float LinePx = 3.f;
    inline constexpr double MaxLineCm = 7.;
    // Unlit emissive over the tone mapper's shoulder, so the line stays red in daylight.
    LOCKDOWN_API FLinearColor LineInk();

    struct LOCKDOWN_API FTrack
    {
        FGuid Handle;
        float Line = 0.f;
        float Fill = 0.f;
        double LockedAt = -1.;
        void Step(bool bHovered, bool bLocked, double Now, float DeltaSeconds);
        // 1 at the instant it became the target, 0 once the blink is over.
        float Blink(double Now) const;
        bool IsShown() const { return Line > 0.f || Fill > 0.f; }
    };

    struct FLook
    {
        FLinearColor Glow = FLinearColor::Black;
        float Line = 0.f;
        float Fill = 0.f;
    };
    LOCKDOWN_API FLook LookOf(const FTrack& Track, double Now);
    // The width that covers LinePx at DistanceCm under a horizontal field of view, at most MaxLineCm.
    LOCKDOWN_API double WidthCm(double DistanceCm, double HorizontalFovDegrees, int32 ViewportWidthPx);
}
