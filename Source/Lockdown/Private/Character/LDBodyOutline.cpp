#include "Character/LDBodyOutline.h"

FLinearColor LDBodyOutline::LineInk()
{
    const FLinearColor Red(FColor(0xFF, 0x1F, 0x2E));
    return FLinearColor(Red.R * 3.f, Red.G * 3.f, Red.B * 3.f, 1.f);
}

void LDBodyOutline::FTrack::Step(bool bHovered, bool bLocked, double Now, float DeltaSeconds)
{
    const float Delta = FMath::IsFinite(DeltaSeconds) ? FMath::Max(DeltaSeconds, 0.f) : 0.f;
    const bool bShown = bHovered || bLocked;
    Line = FMath::Clamp(Line + (bShown ? Delta / float(LineInSeconds) : -Delta / float(LeaveSeconds)), 0.f, 1.f);
    if (bLocked)
    {
        if (LockedAt < 0.) { LockedAt = Now; }
        const float At = FMath::Clamp(float((Now - LockedAt) / BlinkSeconds), 0.f, 1.f);
        Fill = At < FillPeakAt ? FMath::Max(Fill, At / FillPeakAt)
            : FMath::Lerp(1.f, SettledFill, (At - FillPeakAt) / (1.f - FillPeakAt));
        return;
    }
    LockedAt = -1.;
    Fill = FMath::Max(0.f, Fill - Delta / float(LeaveSeconds));
}

float LDBodyOutline::FTrack::Blink(double Now) const
{
    return LockedAt < 0. ? 0.f : FMath::Clamp(1.f - float((Now - LockedAt) / BlinkSeconds), 0.f, 1.f);
}

LDBodyOutline::FLook LDBodyOutline::LookOf(const FTrack& Track, double Now)
{
    const float White = Track.Blink(Now);
    FLook Out;
    Out.Glow = LineInk() * (1.f - White) + FLinearColor(3.f, 3.f, 3.f, 1.f) * White;
    Out.Line = Track.Line;
    Out.Fill = FMath::Max(Track.Fill * FillOpacity, White * BlinkOpacity);
    return Out;
}

double LDBodyOutline::WidthCm(double DistanceCm, double HorizontalFovDegrees, int32 ViewportWidthPx)
{
    if (!(DistanceCm > 0.) || !(HorizontalFovDegrees > 0.) || HorizontalFovDegrees >= 170. || ViewportWidthPx <= 0) { return 0.; }
    const double PixelCm = 2. * DistanceCm * FMath::Tan(FMath::DegreesToRadians(HorizontalFovDegrees * .5)) / double(ViewportWidthPx);
    return FMath::Min(PixelCm * LinePx, MaxLineCm);
}
