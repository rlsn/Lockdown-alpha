#pragma once
#include "CoreMinimal.h"

class UWorld;
class ULDMapRegistry;
class FLDSightGeometry;

// A skill flight's path off the walls it meets: the authority's AdvanceProjectiles and the owner's aim preview (ULDHUD) run
// these same steps, so the preview's legs are the ones the flight will fly.
namespace LDFlightPath
{
    // One reach trace's answer along a flight segment (FLDSightGeometry::TraceReach: Visible is clear, Blocked or a point
    // off the registered world stops it, anything else is a fault).
    enum class ESight : uint8 { Clear, Stopped, Fault };
    // Bisection steps locating where a flight segment first meets a wall or the world edge.
    constexpr int32 Bisections = 12;

    // The longest clear prefix (0..1) of From->To whose whole segment Trace stopped: Bisections halvings, each tracing from
    // From. False when a trace faults.
    LOCKDOWN_API bool Bisect(TFunctionRef<ESight(const FVector&, const FVector&)> Trace, const FVector& From, const FVector& To,
        double& OutFraction);

    // How far a flight leg from From (its launch height) along the planar Dir runs, up to Cm, before a wall or the world
    // edge stops it, on Sight's skill-reach query as the authority's flight meets it. False when the sight faults or From
    // is off the registered world.
    LOCKDOWN_API bool ClearCm(const FLDSightGeometry& Sight, const FVector& From, const FVector& Dir, double Cm, double& OutCm);

    // The walkable ground under At (its own height off the registered ground), and the eye height the reach query keeps
    // over it (the registered SightSampleHeightCm, 100 cm without one).
    LOCKDOWN_API FVector OnGround(const ULDMapRegistry& Registry, const FVector& At);
    LOCKDOWN_API double EyeCm(const ULDMapRegistry& Registry);

    // The planar normal of the static wall a flight heading In stopped at: a WorldStatic trace at EyeCm over the ground at the
    // stop, 20 cm back to 60 cm on. Zero when it finds none.
    LOCKDOWN_API FVector StaticWallNormal(const UWorld& World, const FVector& GroundStop, double Eye, const FVector& In);

    // wall_bounce: In mirrored on the wall's Normal, straight back without a normal (or when the mirror vanishes).
    LOCKDOWN_API FVector WallBounce(const FVector& In, const FVector& Normal);

    // A board's turn (ReflectFlight): Heading mirrored about the board's Face normal; straight back without a face or end on
    // (|cos| between the heading and the face normal under EdgeOn, COMBAT.BoardEdgeOnRatio).
    LOCKDOWN_API FVector BoardTurn(const FVector& Heading, const FVector& Face, double EdgeOn);
}
