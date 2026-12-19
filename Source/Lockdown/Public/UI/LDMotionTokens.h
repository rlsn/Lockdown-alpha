#pragma once
#include "CoreMinimal.h"

// The UI's shared motion tokens (PO 2026-12-19): every named duration, stagger and scale the HUD motion batches agree on,
// named by role rather than by widget. Constants elsewhere that mean one of these are bound to it, so retiming a role is one
// edit here. One-off values stay where they are used. All durations are seconds of local real time.
namespace LDMotionTokens
{
    // ---- durations, shortest first ----
    inline constexpr double Hover=.08;     // a pointer settling on a target
    inline constexpr double Flash=.06;     // a white flash on a beat
    inline constexpr double Snap=.10;      // a hard state change that still moves
    inline constexpr double Leave=.11;     // collapsing out of view
    inline constexpr double Flick=.12;     // a cut, a press, a cell lighting
    inline constexpr double Enter=.16;     // sliding into view, a short exit
    inline constexpr double Knock=.20;     // a knock or pop that returns at once
    inline constexpr double Land=.22;      // Arrive / Settle landing, the default pulse
    inline constexpr double Flip=.24;      // a figure or card turning over, a short flight
    inline constexpr double Settle=.26;    // a label easing between two layouts
    inline constexpr double Roll=.30;      // a figure rolling, a stamp falling
    inline constexpr double Sheen=.34;     // a light crossing a block
    inline constexpr double Burst=.36;     // shards and rings leaving a point
    inline constexpr double Ring=.42;      // a frame burst's ring
    inline constexpr double Wave=.45;      // a wave front, a thaw, a seal, an overflow flight
    inline constexpr double Glide=.52;     // a long flight home
    inline constexpr double Moment=.70;    // a named moment on screen
    inline constexpr double Hold=.90;      // a glow that holds before it fades

    // ---- staggers ----
    inline constexpr double StaggerStep=.045; // members of a crowd, motes of a reward
    inline constexpr double StaggerSlot=.06;  // slots of a bar, delayed fills

    // ---- scales ----
    inline constexpr float PopScale=1.2f;     // LDMotion::Pop, the last-three clock knock
    inline constexpr float BurstScale=1.4f;   // LDFx::Burst's ring at its widest
    inline constexpr float StampScale=1.16f;  // a winner stamped down
    inline constexpr float SettleBig=1.35f;   // a score plate settling after a change
    inline constexpr float PortraitPop=1.12f; // a portrait answering a respawn
}
