#include "Combat/LDFlightPath.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"

bool LDFlightPath::Bisect(TFunctionRef<ESight(const FVector&, const FVector&)> Trace, const FVector& From, const FVector& To,
    double& OutFraction)
{
    OutFraction = 0;
    double Clear = 0, Stopped = 1;
    for (int32 Iteration = 0; Iteration < Bisections; ++Iteration)
    {
        const double Probe = (Clear + Stopped) * .5;
        const ESight Part = Trace(From, FMath::Lerp(From, To, Probe));
        if (Part == ESight::Fault) { return false; }
        if (Part == ESight::Clear) { Clear = Probe; }
        else { Stopped = Probe; }
    }
    OutFraction = Clear;
    return true;
}

bool LDFlightPath::ClearCm(const FLDSightGeometry& Sight, const FVector& From, const FVector& Dir, double Cm, double& OutCm)
{
    OutCm = 0;
    const FVector Planar = FVector(Dir.X, Dir.Y, 0.).GetSafeNormal();
    if (Cm <= 0. || Planar.IsNearlyZero()) { return true; }
    const auto Trace = [&Sight](const FVector& A, const FVector& B)
    {
        switch (Sight.TraceReach(A, B, nullptr, true))
        {
        case ELDSightResult::Visible: return ESight::Clear;
        case ELDSightResult::Blocked:
        case ELDSightResult::InvalidPoint: return ESight::Stopped;
        default: return ESight::Fault;
        }
    };
    const FVector To = From + Planar * Cm;
    const ESight Whole = Trace(From, To);
    if (Whole == ESight::Clear) { OutCm = Cm; return true; }
    if (Whole == ESight::Fault || Sight.TraceReach(From, From, nullptr, true) == ELDSightResult::InvalidPoint) { return false; }
    double Fraction = 0;
    if (!Bisect(Trace, From, To, Fraction)) { return false; }
    OutCm = Fraction * Cm;
    return true;
}

FVector LDFlightPath::OnGround(const ULDMapRegistry& Registry, const FVector& At)
{
    FVector Surface;
    return Registry.ResolveWalkableGround(FVector2D(At), Surface, nullptr, false) ? FVector(At.X, At.Y, Surface.Z) : At;
}

double LDFlightPath::EyeCm(const ULDMapRegistry& Registry)
{
    if (const auto* Geometry = Registry.GetGeometry(); Geometry && Geometry->SightSampleHeightCm.Denominator > 0)
    { return double(Geometry->SightSampleHeightCm.Numerator) / double(Geometry->SightSampleHeightCm.Denominator); }
    return 100.;
}

FVector LDFlightPath::StaticWallNormal(const UWorld& World, const FVector& GroundStop, double Eye, const FVector& In)
{
    const FVector Planar = FVector(In.X, In.Y, 0.).GetSafeNormal();
    if (Planar.IsNearlyZero()) { return FVector::ZeroVector; }
    FHitResult Wall;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(LDFlightWall), false);
    const FVector Probe = GroundStop + FVector(0, 0, Eye);
    // An object query, as the building stop (FLDSightGeometry::TraceReach) meets the wall: a building's collision answers it
    // whatever its trace-channel responses.
    if (World.LineTraceSingleByObjectType(Wall, Probe - Planar * 20., Probe + Planar * 60., FCollisionObjectQueryParams(ECC_WorldStatic), Query))
    {
        const FVector Normal(Wall.ImpactNormal.X, Wall.ImpactNormal.Y, 0.);
        if (!Normal.IsNearlyZero()) { return Normal.GetSafeNormal(); }
    }
    return FVector::ZeroVector;
}

FVector LDFlightPath::WallBounce(const FVector& In, const FVector& Normal)
{
    const FVector Planar(In.X, In.Y, 0.);
    const FVector Face = FVector(Normal.X, Normal.Y, 0.).GetSafeNormal();
    const FVector Use = Face.IsNearlyZero() ? -Planar.GetSafeNormal() : Face;
    const FVector Out = (Planar - 2. * FVector::DotProduct(Planar, Use) * Use).GetSafeNormal2D();
    return Out.IsNearlyZero() ? -Planar.GetSafeNormal2D() : Out;
}

FVector LDFlightPath::BoardTurn(const FVector& Heading, const FVector& Face, double EdgeOn)
{
    const FVector In = FVector(Heading.X, Heading.Y, 0.).GetSafeNormal2D();
    const FVector Normal = FVector(Face.X, Face.Y, 0.).GetSafeNormal2D();
    const FVector Turned = Normal.IsNearlyZero() || FMath::Abs(FVector::DotProduct(In, Normal)) < EdgeOn ? -In
        : (In - 2. * FVector::DotProduct(In, Normal) * Normal).GetSafeNormal2D();
    return Turned.IsNearlyZero() ? -In : Turned;
}
