#pragma once
#include "CoreMinimal.h"

// Which authored action motion a body shows for its current attack or cast (AUDIO_AND_FEEL §7.2). Presentation only: the
// clip is still time-warped so its release lands on the authoritative impact (LDBasketballMotion::SampleTime); nothing here
// changes timing, movement, collision or authority. Built on the project-owned KB basketball bank (ULDBasketballMotionSet).
namespace LDActionMotion
{
    enum class EFamily : uint8
    {
        // Basic combo: step 1 a right-hand jab, step 2 a left-hand cross with more torso, step 3 a full-body finisher.
        Jab,
        Cross,
        Finisher,
        // Skills by their delivery: a one-hand throw (a flight, a targeted strike), a two-hand set shot (a cone or a line),
        // a full-body heavy slam (a ground landing), a guarded ready stance (a self cast).
        OneHandThrow,
        TwoHandShot,
        HeavySlam,
        Ready,
    };
    // ComboStep 1..3 for a basic attack (0 = not a basic); Delivery is the cast's FLDObservedCastView::Delivery (0 = none).
    LOCKDOWN_API EFamily FamilyOf(bool bAttack, uint8 ComboStep, uint8 Delivery);
    LOCKDOWN_API const TCHAR* FamilyName(EFamily Family);

    // How much of the body a family drives over the locomotion: 0..1 for the full body, the upper body and the arms.
    struct FBlend
    {
        float Full = 0.f;
        float Upper = 0.f;
        float Arm = 0.f;
    };
    // Moving bodies keep their legs (no full-body family while running).
    LOCKDOWN_API FBlend BlendOf(EFamily Family, bool bMoving);

    // The body's shape over a strike, read from above: the chest winds one way through the windup and snaps through the
    // other at the release, the cross steps aside, the finisher sinks then drives in. Degrees of yaw (positive turns the
    // body to its right), centimetres to its right and a scale on the forward lunge. Rest before the onset and after
    // Impact + SettleSeconds, peaking exactly at Impact, so the authoritative release time is the body's turning point.
    struct FShape
    {
        float YawDeg = 0.f;
        float SideCm = 0.f;
        float LungeScale = 1.f;
        // S1 heavy slam squash & stretch, presentation only on the body pivot (never the capsule): cm raised, and the
        // body's scale about its feet across (XY) and up (Z).
        float ZCm = 0.f;
        float ScaleXY = 1.f;
        float ScaleZ = 1.f;
    };
    constexpr float SettleSeconds = .25f;
    // The slam's landing squash holds from the impact for this long before it settles back.
    constexpr float SlamLandSeconds = .14f;
    LOCKDOWN_API FShape ShapeOf(EFamily Family, float AgeSeconds, float ImpactSeconds);
    // A delivery with a motion of its own (clips retargeted onto the hooper by Scripts/ImportSkillAnimations.py): a QN_ clip
    // (Quaternius CC0, tracked) or an MX_ clip (Mixamo, local-only: a build without it keeps the family motion), its start, the strike frame the release is
    // warped onto (as for the family clips) and its end in seconds, and the striking hand. It plays on the whole body standing
    // (upper body on the move, OwnBlendOf) and
    // the ball is hidden while it plays (the clip carries no ball). Null for a delivery that keeps its family motion (a
    // ground landing). Delivery as in FamilyOf.
    struct FOwnMotion { uint8 Delivery; const TCHAR* Clip; float Start, Release, End; bool bLeftHand; };
    LOCKDOWN_API const FOwnMotion* OwnMotionOf(uint8 Delivery);
    // The preferred windup of a cast: a Paragon clip retargeted to the hooper (PG_*, local-only Fab Standard,
    // Scripts/ImportParagonAnimations.py), ground landings included. A machine without the local store keeps OwnMotionOf.
    LOCKDOWN_API const FOwnMotion* ParagonMotionOf(uint8 Delivery);
    // The local player's held-aim stance for a delivery (PG_*, local-only); null for no delivery.
    LOCKDOWN_API const TCHAR* ParagonAimClipOf(uint8 Delivery);
    // How much of the body an own motion drives: the whole body standing; a moving body keeps its legs running under it
    // (product decision 2026-12, cast smoothness: a light skill winds up on the move, so its clip must not freeze the legs).
    LOCKDOWN_API FBlend OwnBlendOf(bool bMoving);
}
