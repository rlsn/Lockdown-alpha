#include "Combat/LDGroundFan.h"

double LDGroundFan::SpreadDegrees(double AngleDegrees, double ThrowCm, double RangeCm)
{
    if (AngleDegrees <= 0.) { return 0.; }
    if (RangeCm <= 0.) { return AngleDegrees; }
    const double Near = FMath::Min(NearSpreadDegrees, AngleDegrees);
    return FMath::Lerp(Near, AngleDegrees, FMath::Clamp(ThrowCm / RangeCm, 0., 1.));
}

void LDGroundFan::Spots(const FVector& From, const FVector& Point, int32 Count, double AngleDegrees, double RangeCm,
    TArray<FVector>& Out, TArray<double>* OutYawDeg)
{
    Out.Reset();
    if (OutYawDeg) { OutYawDeg->Reset(); }
    Count = FMath::Max(Count, 1);
    const FVector Throw(Point.X - From.X, Point.Y - From.Y, 0.);
    const double Spread = Count > 1 ? SpreadDegrees(AngleDegrees, Throw.Size2D(), RangeCm) : 0.;
    for (int32 Shot = 0; Shot < Count; ++Shot)
    {
        const double Yaw = Count > 1 ? -Spread * .5 + Spread * double(Shot) / double(Count - 1) : 0.;
        const FVector Turned = Throw.RotateAngleAxis(Yaw, FVector::UpVector);
        Out.Add(FVector(From.X + Turned.X, From.Y + Turned.Y, Point.Z));
        if (OutYawDeg) { OutYawDeg->Add(Yaw); }
    }
    // The aimed landing first (it keeps a previewed landing's key).
    if (Count > 1)
    {
        const int32 Middle = (Count - 1) / 2;
        Out.Swap(0, Middle);
        if (OutYawDeg) { OutYawDeg->Swap(0, Middle); }
    }
}
