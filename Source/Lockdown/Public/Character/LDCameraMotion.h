#pragma once

#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"

// The owner camera's short moves (presentation only, on the local client): the push-in of an own kill, the nudge of a heavy
// hit taken, the step back while the own delivery reads and the glide to whoever struck the own body down. Pure curves over
// local seconds; the camera's owners (ALDCharacter, ULDNavigationComponent) feed them. Nothing here grants sight: units,
// effects and ground fog come from the server's view of this player whatever the camera frames.
namespace LDCameraMotion
{
    // An own kill: the picture grows by the push share and springs back within KillSeconds.
    inline constexpr float KillSeconds = .28f;
    inline constexpr float KillPeakAt = .3f;
    // 0 at rest, 1 at the peak.
    LOCKDOWN_API float KillPush(float AgeSeconds);
    // The arm length factor of a push (Share .04 = the picture 4% larger at the peak); exactly 1 at rest.
    LOCKDOWN_API float KillArmFactor(float AgeSeconds, float Share);
    // A2 定局: while the decisive seal slams down (SealSeconds) the winner camera pushes in by SealShare on the kill's swing
    // and settles back; exactly 1 outside it.
    inline constexpr float SealShare = .12f;
    LOCKDOWN_API float SealArmFactor(float AgeSeconds, float SealSeconds);

    // A heavy hit on the own body: it broke the shield, or took at least a tenth of the maximum health (shield included),
    // the share the death chart marks as heavy.
    LOCKDOWN_API bool IsHeavyHit(uint8 HitFlags, int64 LostP2, int64 MaxHealthP2);
    inline constexpr float NudgeSeconds = .34f;
    inline constexpr float NudgePeakAt = .18f;
    inline constexpr float NudgeCm = 24.f;
    LOCKDOWN_API float Nudge(float AgeSeconds);
    // The ground direction a blow drives the body: away from where the striker stood. Zero when both stand together.
    LOCKDOWN_API FVector BlowDirection(const FVector& StrikerCm, const FVector& BodyCm);

    // The own delivery reading: one step back over DeliveryOutSeconds, and home again over DeliveryBackSeconds.
    inline constexpr float DeliveryArmFactor = 1.18f;
    inline constexpr float DeliveryOutSeconds = .52f;
    inline constexpr float DeliveryBackSeconds = .48f;
    // Moves the linear progress 0..1 one frame on; DeliveryFactor eases it into the arm length factor (exactly 1 at rest).
    LOCKDOWN_API float AdvanceDelivery(float Progress, bool bReading, float DeltaSeconds);
    LOCKDOWN_API float DeliveryFactor(float Progress);

    // The glide after the own death: the fall settles, the camera goes to where the killer was last seen, holds and returns.
    inline constexpr double GlideWaitSeconds = .5;
    inline constexpr double GlideOutSeconds = .65;
    inline constexpr double GlideHoldSeconds = 1.;
    inline constexpr double GlideBackSeconds = .56;
    inline constexpr double GlideSeconds = GlideWaitSeconds + GlideOutSeconds + GlideHoldSeconds + GlideBackSeconds;
    inline constexpr double MarkInAt = GlideWaitSeconds + .56;
    inline constexpr double MarkInSeconds = .2;
    inline constexpr double MarkOutSeconds = .16;
    struct FGlide
    {
        // How far the camera stands from its own place (0) towards the killer's (1).
        float Share = 0.f;
        // The killer's mark: its opacity and the size it pops in from.
        float Mark = 0.f;
        float MarkScale = 1.f;
        bool bDone = false;
    };
    LOCKDOWN_API FGlide GlideAt(double AgeSeconds);

    // One death's glide. Begin takes a fixed world point once; nothing can move it afterwards.
    struct LOCKDOWN_API FDeathGlide
    {
        uint32 Match = 0;
        uint32 Life = 0;
        FVector AtCm = FVector::ZeroVector;
        int32 Seat = INDEX_NONE;
        double StartedAt = -1.;
        bool IsRunning() const { return StartedAt >= 0.; }
        // False (nothing starts) for a life whose glide already ran, was stopped or was declined.
        bool Begin(uint32 InMatch, uint32 InLife, const FVector& InAtCm, int32 InSeat, double Now);
        // Marks the life as answered without a glide.
        void Decline(uint32 InMatch, uint32 InLife);
        bool Answered(uint32 InMatch, uint32 InLife) const { return Match == InMatch && Life == InLife; }
        void Stop() { StartedAt = -1.; }
    };

    // 追镜 (2026-12-20 playtest): a blink or dash used to throw the followed camera to the new place in one frame. The camera
    // now follows the body exactly at walking pace (any speed up to FollowFreeSpeedCm, above STAT.MoveSpeed.Max 540) and
    // only the jump beyond that pace is left behind as a lag that it catches up with (exponential, FollowHalfLifeSeconds).
    // A move farther than FollowSnapCm in one frame (respawn, a new body) snaps. Presentation only: sight is the server's.
    inline constexpr float FollowFreeSpeedCm = 700.f;
    inline constexpr float FollowHalfLifeSeconds = .1f;
    inline constexpr float FollowMaxLagCm = 1600.f;
    inline constexpr float FollowSnapCm = 4000.f;
    struct LOCKDOWN_API FFollow
    {
        // Where the camera stands minus where the body is shown.
        FVector LagCm = FVector::ZeroVector;
        FVector LastTargetCm = FVector::ZeroVector;
        bool bHasTarget = false;
        void Reset() { LagCm = FVector::ZeroVector; bHasTarget = false; }
        // One frame: the followed centre for the body shown at TargetCm.
        FVector Step(const FVector& TargetCm, float DeltaSeconds);
    };

    // 进场片花 (HUD motion batch 3, bold): as the bumper opens on the field the picture settles from EntryZoom closer over
    // EntrySeconds (ease-out cubic); exactly 1 outside it.
    inline constexpr double EntrySeconds = LDMotionTokens::Moment;
    inline constexpr float EntryZoom = 1.05f;
    LOCKDOWN_API float EntryArmFactor(double AgeSeconds);

    // 复活回场 (HUD motion batch 3, bold): the server-confirmed respawn of the own body. The camera drops from RespawnArmShare
    // higher with a small lead along the view over RespawnSeconds (ease-out cubic), lightly motion-blurred over its first
    // RespawnBlurSeconds; the colour comes back as a circle growing from the body to the screen's diagonal, its front ring lit.
    inline constexpr double RespawnSeconds = .75;
    inline constexpr double RespawnBlurSeconds = .3;
    inline constexpr float RespawnArmShare = .25f;
    // The mock's 40 px lead at 1080 p, as ground centimetres at the default zoom.
    inline constexpr float RespawnLeadCm = 60.f;
    // The motion blur amount at the drop's start (the engine default is .5).
    inline constexpr float RespawnBlurAmount = .6f;
    inline constexpr double SweepDelaySeconds = .06;
    inline constexpr double SweepSeconds = .6;
    inline constexpr float SweepFeatherPx = 260.f;
    inline constexpr float SweepFrontLift = .28f;
    // The front ring's light fades over this tail of the sweep.
    inline constexpr double SweepFrontFadeFrom = .42;
    // The grey of a downed view (the saturation it keeps).
    inline constexpr float DownedSaturation = .45f;
    // The importer-built post-process material that greys the view outside the coloured circle (LDDemoPostProcessImport,
    // ImportDemoArt.ps1 -Mode ImportPostProcess). Without it the view falls back to the camera's whole-screen saturation.
    inline constexpr const TCHAR* SweepMaterial = TEXT("/Game/Lockdown/Art/PostProcess/M_RespawnSweep");
    // Its parameters: how much of the downed grey shows outside the circle (0..1), the body's place in viewport UV (RG),
    // the circle's radius and feather in viewport pixels and the front ring's brightening.
    inline constexpr const TCHAR* SweepGreyParameter = TEXT("Grey");
    inline constexpr const TCHAR* SweepCentreParameter = TEXT("Centre");
    inline constexpr const TCHAR* SweepRadiusParameter = TEXT("Radius");
    inline constexpr const TCHAR* SweepFeatherParameter = TEXT("Feather");
    inline constexpr const TCHAR* SweepLiftParameter = TEXT("Lift");
    // The viewport's size in pixels (RG), so radius and feather stay round on any aspect.
    inline constexpr const TCHAR* SweepViewportParameter = TEXT("Viewport");
    // The arm length factor of the drop (Strength 1 the full drop, .45 reduced effects, 0 none); exactly 1 outside it.
    LOCKDOWN_API float RespawnArmFactor(double AgeSeconds, float Strength = 1.f);
    // How far along the view the drop still leads the body, 1 at its start down to 0.
    LOCKDOWN_API float RespawnLead(double AgeSeconds);
    // The motion blur share of the drop, 1 at its start down to 0 at RespawnBlurSeconds.
    LOCKDOWN_API float RespawnBlur(double AgeSeconds);
    struct FSweep
    {
        // The coloured circle's radius as a share of the screen's diagonal, 0..1.
        float Reach = 0.f;
        // The brightening of its front ring.
        float Lift = 0.f;
        bool bDone = false;
    };
    LOCKDOWN_API FSweep SweepAt(double AgeSeconds);
    // Sees the own life go from Dead to Alive in the same match on the accepted owner state; nothing is predicted.
    struct LOCKDOWN_API FRespawnWatch
    {
        double At = -1.;
        // True on the sample the body stood up again.
        bool Observe(uint32 InMatch, bool bDead, bool bAlive, double Now);
        // Seconds since then, negative before any.
        double Age(double Now) const { return At >= 0. ? Now - At : -1.; }
    private:
        uint32 Match = 0;
        bool bWasDead = false;
    };
}
