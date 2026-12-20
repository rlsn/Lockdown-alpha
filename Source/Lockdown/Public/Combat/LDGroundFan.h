#pragma once
#include "CoreMinimal.h"

// projectile_fan on a ground-point release (天女散花 on a thrown Q): Count landings at the aimed distance round the caster's
// foot, the aimed one first. Their total spread widens with the throw (user-approved 2026-12-18 "距离本体越远散的越开"): a
// point-blank throw keeps the tight NearSpreadDegrees (or the fan's own angle when narrower), a full-range throw opens the
// fan's whole AngleDegrees, linearly in the planar throw over RangeCm between. The authority's landings
// (ALDCombatDirector::GroundFanSpots: impact, zone, trap and wall) and the HUD's held preview share this one formula.
namespace LDGroundFan
{
    constexpr double NearSpreadDegrees = 18.;
    // The total spread in degrees of a fan of AngleDegrees thrown ThrowCm of RangeCm. No range (<= 0) opens the whole angle.
    LOCKDOWN_API double SpreadDegrees(double AngleDegrees, double ThrowCm, double RangeCm);
    // Count landings round From at Point's planar distance (each at Point's height), spread SpreadDegrees(...) evenly with
    // the aimed one first. OutYawDeg: each landing's turn from the aim.
    LOCKDOWN_API void Spots(const FVector& From, const FVector& Point, int32 Count, double AngleDegrees, double RangeCm,
        TArray<FVector>& Out, TArray<double>* OutYawDeg = nullptr);
}
