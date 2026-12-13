#pragma once
#include "CoreMinimal.h"
#include "GenericPlatform/ICursor.h"
class UGameViewportClient;

// The game's own pointer: a plain arrow (white face, dark outline) and software tactical shapes in play.
// Windows presents the same plain arrow as a native cursor on the title, lobby and results pages.
namespace LDCursor
{
    // Hovering an attackable enemy contender or camp monster within 12 px: crimson war-sword (#FF4757, #329 §4.3).
    inline constexpr EMouseCursor::Type EnemySword=EMouseCursor::CardinalCross;
    // A confirmed attack-move (A) waits for its left click: crimson-gold precision crosshair.
    inline constexpr EMouseCursor::Type AttackAim=EMouseCursor::Crosshairs;
    // A confirmed active skill waits for its target: cyan-gold precision crosshair (#38BDF8, #329 §4.3).
    inline constexpr EMouseCursor::Type CastAim=EMouseCursor::EyeDropper;
    // Hovering unreachable ground: grey-red forbidden X mark (#329 §4.3).
    inline constexpr EMouseCursor::Type BlockedGround=EMouseCursor::SlashedCircle;
    // Maps every cursor type of this viewport to the tactical cursors; call once per game viewport.
    LOCKDOWN_API void Install(UGameViewportClient& Viewport);
}
