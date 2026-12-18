#pragma once

#include "Combat/LDCombatDirector.h"
#include "World/LDBreakableProp.h"
#include "EngineUtils.h"

namespace LDPropHits
{
inline bool CanDamage(const FLDCombatHit& Hit)
{
    return Hit.SourceBody.Victim.Kind == ELDVictimKind::Contender
        && Hit.SourceBody.IsValid() && Hit.PackageScaleBp > 0 && Hit.DeliveryScaleBp > 0
        && (Hit.BaseP2 > 0 || Hit.ADRatioBp > 0 || Hit.APRatioBp > 0 || Hit.MaxHPRatioBp > 0);
}

template <class FContains>
void SweepArea(UWorld& World, const FVector& Origin, const FGuid& Beat, FContains Contains, bool bDemolish = false, const FGuid& By = FGuid())
{
    for (TActorIterator<ALDBreakableProp> It(&World); It; ++It)
    {
        if (It->IsBroken()) { continue; }
        const FVector Near = It->NearestSide(Origin);
        if (FMath::Abs(Near.Z-Origin.Z) <= 180. && Contains(Near) && It->HasClearAttack(Origin))
        { It->AcceptDamage(Beat, bDemolish, By); }
    }
}

inline void Circle(UWorld& World, const FVector& Origin, double Radius, const FLDCombatHit& Hit, double Inner = 0., bool bOuterDamages = true)
{
    if (!CanDamage(Hit) || Radius <= 0.) { return; }
    const double RadiusSquared = FMath::Square(bOuterDamages ? Radius : Inner);
    SweepArea(World, Origin, FGuid::NewGuid(), [&](const FVector& Near)
    { return FVector::DistSquared2D(Origin, Near) <= RadiusSquared; }, Hit.DemolishBp > 0, Hit.CreditOwner);
}

// A wall's blast: everything within Radius of the line Origin +- HalfLine, each prop measured from and in clear sight of
// the point of the line nearest it.
inline void AlongLine(UWorld& World, const FVector& Origin, const FVector& HalfLine, double Radius, const FLDCombatHit& Hit)
{
    if (!CanDamage(Hit) || Radius <= 0.) { return; }
    const FVector Half(HalfLine.X, HalfLine.Y, 0.);
    const FGuid Beat = FGuid::NewGuid();
    for (TActorIterator<ALDBreakableProp> It(&World); It; ++It)
    {
        if (It->IsBroken()) { continue; }
        const FVector Prop = It->GetActorLocation();
        const FVector Flat(Origin.X, Origin.Y, 0.);
        const FVector OnLine = FMath::ClosestPointOnSegment(FVector(Prop.X, Prop.Y, 0.), Flat - Half, Flat + Half) + FVector(0, 0, Origin.Z);
        const FVector Near = It->NearestSide(OnLine);
        if (FMath::Abs(Near.Z - OnLine.Z) <= 180. && FVector::DistSquared2D(OnLine, Near) <= FMath::Square(Radius) && It->HasClearAttack(OnLine))
        { It->AcceptDamage(Beat, Hit.DemolishBp > 0, Hit.CreditOwner); }
    }
}

inline void Cone(UWorld& World, const FVector& Origin, const FVector& Direction, double Radius, double CosAngle, const FLDCombatHit& Hit)
{
    if (!CanDamage(Hit) || Radius <= 0.) { return; }
    SweepArea(World, Origin, FGuid::NewGuid(), [&](const FVector& Near)
    {
        const FVector Delta(Near.X-Origin.X, Near.Y-Origin.Y, 0.);
        return Delta.SizeSquared() <= FMath::Square(Radius)
            && (Delta.IsNearlyZero() || FVector::DotProduct(Delta.GetSafeNormal(), Direction) >= CosAngle);
    }, Hit.DemolishBp > 0, Hit.CreditOwner);
}

inline void Line(UWorld& World, const FVector& Origin, const FVector& Direction, double Range, double HalfWidth, const FLDCombatHit& Hit)
{
    if (!CanDamage(Hit) || Range <= 0.) { return; }
    SweepArea(World, Origin, FGuid::NewGuid(), [&](const FVector& Near)
    {
        const FVector Offset(Near.X-Origin.X, Near.Y-Origin.Y, 0.);
        const double Ahead = FVector::DotProduct(Offset, Direction);
        return Ahead >= 0. && Ahead <= Range && FVector::CrossProduct(Direction, Offset).Size() <= HalfWidth;
    }, Hit.DemolishBp > 0, Hit.CreditOwner);
}
}
