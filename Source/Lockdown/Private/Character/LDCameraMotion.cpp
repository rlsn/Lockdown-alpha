#include "Character/LDCameraMotion.h"
#include "Vision/LDViewTypes.h"

namespace LDCameraMotionDetail
{
// 0 to 1 at PeakAt of the way and back to 0 at the end; rises fast and settles softly.
float Swing(float Age, float Seconds, float PeakAt)
{
    if (!FMath::IsFinite(Age) || Age <= 0.f || Age >= Seconds) { return 0.f; }
    const float At = Age / Seconds;
    if (At < PeakAt) { return 1.f - FMath::Square(1.f - At / PeakAt); }
    const float Back = (At - PeakAt) / (1.f - PeakAt);
    return 1.f - FMath::SmoothStep(0.f, 1.f, Back);
}
}

float LDCameraMotion::KillPush(float AgeSeconds) { return LDCameraMotionDetail::Swing(AgeSeconds, KillSeconds, KillPeakAt); }

float LDCameraMotion::KillArmFactor(float AgeSeconds, float Share)
{
    const float Push = KillPush(AgeSeconds) * (FMath::IsFinite(Share) ? FMath::Clamp(Share, 0.f, .5f) : 0.f);
    return Push > 0.f ? 1.f / (1.f + Push) : 1.f;
}

float LDCameraMotion::SealArmFactor(float AgeSeconds, float SealSeconds)
{
    if (!FMath::IsFinite(SealSeconds) || SealSeconds <= 0.f) { return 1.f; }
    const float Push = LDCameraMotionDetail::Swing(AgeSeconds, SealSeconds, KillPeakAt) * SealShare;
    return Push > 0.f ? 1.f / (1.f + Push) : 1.f;
}

bool LDCameraMotion::IsHeavyHit(uint8 HitFlags, int64 LostP2, int64 MaxHealthP2)
{
    return (HitFlags & LDObservation::ShieldBroken) != 0 || (MaxHealthP2 > 0 && LostP2 > 0 && LostP2 >= (MaxHealthP2 + 9) / 10);
}

float LDCameraMotion::Nudge(float AgeSeconds) { return LDCameraMotionDetail::Swing(AgeSeconds, NudgeSeconds, NudgePeakAt); }

FVector LDCameraMotion::BlowDirection(const FVector& StrikerCm, const FVector& BodyCm)
{
    return (BodyCm - StrikerCm).GetSafeNormal2D();
}

float LDCameraMotion::AdvanceDelivery(float Progress, bool bReading, float DeltaSeconds)
{
    const float Step = FMath::IsFinite(DeltaSeconds) ? FMath::Max(DeltaSeconds, 0.f) : 0.f;
    return FMath::Clamp(Progress + (bReading ? Step / DeliveryOutSeconds : -Step / DeliveryBackSeconds), 0.f, 1.f);
}

float LDCameraMotion::DeliveryFactor(float Progress)
{
    if (!FMath::IsFinite(Progress) || Progress <= 0.f) { return 1.f; }
    return FMath::Lerp(1.f, DeliveryArmFactor, FMath::SmoothStep(0.f, 1.f, Progress));
}

LDCameraMotion::FGlide LDCameraMotion::GlideAt(double AgeSeconds)
{
    FGlide Out;
    if (!FMath::IsFinite(AgeSeconds) || AgeSeconds >= GlideSeconds) { Out.bDone = true; return Out; }
    const double HoldEnd = GlideWaitSeconds + GlideOutSeconds + GlideHoldSeconds;
    Out.Share = AgeSeconds < HoldEnd ? float(FMath::SmoothStep(0., 1., (AgeSeconds - GlideWaitSeconds) / GlideOutSeconds))
        : 1.f - float(FMath::SmoothStep(0., 1., (AgeSeconds - HoldEnd) / GlideBackSeconds));
    const float In = float(FMath::Clamp((AgeSeconds - MarkInAt) / MarkInSeconds, 0., 1.));
    const float Away = float(FMath::Clamp((AgeSeconds - HoldEnd) / MarkOutSeconds, 0., 1.));
    Out.Mark = In * (1.f - Away);
    Out.MarkScale = FMath::Lerp(1.6f, 1.f, 1.f - FMath::Square(1.f - In));
    return Out;
}

bool LDCameraMotion::FDeathGlide::Begin(uint32 InMatch, uint32 InLife, const FVector& InAtCm, int32 InSeat, double Now)
{
    if (InMatch == 0 || InLife == 0 || Answered(InMatch, InLife) || InAtCm.ContainsNaN()) { return false; }
    Match = InMatch;
    Life = InLife;
    AtCm = InAtCm;
    Seat = InSeat;
    StartedAt = Now;
    return true;
}

void LDCameraMotion::FDeathGlide::Decline(uint32 InMatch, uint32 InLife)
{
    Match = InMatch;
    Life = InLife;
    StartedAt = -1.;
}

namespace LDCameraMotionDetail
{
// 1 at the start of a span falling to 0 at its end, eased out cubic; 0 outside it.
float EaseOutLeft(double AgeSeconds, double Seconds)
{
    if (!FMath::IsFinite(AgeSeconds) || AgeSeconds < 0. || AgeSeconds >= Seconds) { return 0.f; }
    const float At = float(AgeSeconds / Seconds);
    return FMath::Cube(1.f - At);
}
}

float LDCameraMotion::RespawnArmFactor(double AgeSeconds, float Strength)
{
    const float Share = RespawnArmShare * (FMath::IsFinite(Strength) ? FMath::Clamp(Strength, 0.f, 1.f) : 0.f);
    return 1.f + Share * LDCameraMotionDetail::EaseOutLeft(AgeSeconds, RespawnSeconds);
}

float LDCameraMotion::RespawnLead(double AgeSeconds) { return LDCameraMotionDetail::EaseOutLeft(AgeSeconds, RespawnSeconds); }

float LDCameraMotion::RespawnBlur(double AgeSeconds)
{
    if (!FMath::IsFinite(AgeSeconds) || AgeSeconds < 0. || AgeSeconds >= RespawnBlurSeconds) { return 0.f; }
    return 1.f - float(AgeSeconds / RespawnBlurSeconds);
}

LDCameraMotion::FSweep LDCameraMotion::SweepAt(double AgeSeconds)
{
    FSweep Out;
    if (!FMath::IsFinite(AgeSeconds) || AgeSeconds >= SweepDelaySeconds + SweepSeconds) { Out.Reach = 1.f; Out.bDone = true; return Out; }
    if (AgeSeconds < SweepDelaySeconds) { return Out; }
    const float At = float((AgeSeconds - SweepDelaySeconds) / SweepSeconds);
    // Ease-out quad: the colour leaves the body fast and reaches the corners softly.
    Out.Reach = 1.f - FMath::Square(1.f - At);
    const float Fade = float(FMath::Clamp((AgeSeconds - SweepDelaySeconds - SweepFrontFadeFrom) / (SweepSeconds - SweepFrontFadeFrom), 0., 1.));
    Out.Lift = SweepFrontLift * (1.f - Fade);
    return Out;
}

bool LDCameraMotion::FRespawnWatch::Observe(uint32 InMatch, bool bDead, bool bAlive, double Now)
{
    if (InMatch != Match) { Match = InMatch; bWasDead = bDead; At = -1.; return false; }
    if (bDead) { bWasDead = true; return false; }
    if (bAlive && bWasDead) { bWasDead = false; At = Now; return true; }
    return false;
}
float LDCameraMotion::EntryArmFactor(double AgeSeconds)
{
    if (AgeSeconds < 0. || AgeSeconds >= EntrySeconds) { return 1.f; }
    const float U = 1.f - float(AgeSeconds / EntrySeconds);
    // The picture EntryZoom larger at the start: the arm that much shorter.
    return FMath::Lerp(1.f / EntryZoom, 1.f, 1.f - U * U * U);
}

FVector LDCameraMotion::FFollow::Step(const FVector& TargetCm, float DeltaSeconds)
{
    const float Delta = FMath::IsFinite(DeltaSeconds) ? FMath::Clamp(DeltaSeconds, 0.f, .25f) : 0.f;
    if (!bHasTarget || TargetCm.ContainsNaN())
    {
        LagCm = FVector::ZeroVector;
        bHasTarget = !TargetCm.ContainsNaN();
        LastTargetCm = TargetCm;
        return TargetCm;
    }
    const FVector Moved = TargetCm - LastTargetCm;
    LastTargetCm = TargetCm;
    if (Moved.SizeSquared() > FMath::Square(double(FollowSnapCm))) { LagCm = FVector::ZeroVector; return TargetCm; }
    // The part of this frame's move beyond the free pace stays behind; the vertical follows the floor at once.
    const FVector Planar(Moved.X, Moved.Y, 0.);
    const FVector Free = Planar.GetClampedToMaxSize(double(FollowFreeSpeedCm) * Delta);
    LagCm -= Planar - Free;
    LagCm.Z = 0.;
    LagCm *= double(FMath::Pow(.5f, Delta / FollowHalfLifeSeconds));
    LagCm = LagCm.GetClampedToMaxSize(FollowMaxLagCm);
    if (LagCm.SizeSquared() < 1.) { LagCm = FVector::ZeroVector; }
    return TargetCm + LagCm;
}
