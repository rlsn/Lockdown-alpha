#pragma once

#include "CoreMinimal.h"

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
}
