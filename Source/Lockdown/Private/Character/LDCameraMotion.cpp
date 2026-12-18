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
