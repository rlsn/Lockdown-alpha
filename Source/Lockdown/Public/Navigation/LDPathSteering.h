#pragma once

#include "CoreMinimal.h"
#include "World/LDWorldQueryTypes.h"

class ACharacter;
class ANavigationData;
class ULDMapRegistry;
struct FCollisionShape;

// Shared path-following math for every server-steered body (contenders and camp members).
// Navigation only supplies direction to the native CharacterMovement; it never integrates position.
namespace LDPathSteering
{
    constexpr double WaypointToleranceCm=12.;
    constexpr double ElevationCornerDeltaZCm=15.;
    constexpr double ElevationWaypointToleranceCm=28.;
    constexpr double ElevationCornerMaxVerticalDiffCm=35.;
    // How much thinner than the body the detour's sweeps are (TryBlockerDetour): a body pressed into a prop starts inside it.
    constexpr double DetourContactSkinCm=2.;

    // True when an intermediate corner Path[Index] (Index < Path.Num() - 1) has been reached/passed.
    // Approaching or leaving an elevation change (>15 cm) or standing on a sloped floor (<0.999 normal Z) requires
    // 28 cm horizontal tolerance AND <=35 cm vertical difference without pure 2D plane-crossing corner skipping.
    LOCKDOWN_API bool ShouldAdvanceCorner(const TArray<FVector>& Path, int32 Index, const FVector& Foot, bool bSlopedFloor);

    // Stops voluntary locomotion without cancelling gravity or an active root-motion source.
    LOCKDOWN_API void HaltLocomotion(ACharacter* Body);
    // Planar distance travelled along the polyline at the point closest to Position.
    LOCKDOWN_API double AlongPath(const TArray<FVector>& Path, const FVector& Position);
    // Unit-bounded planar steering towards Path[Index]; advances Index past reached or passed corners. Only the final
    // point eases in, so hugging an obstacle never slows the body at intermediate corners.
    LOCKDOWN_API FVector Steering(const TArray<FVector>& Path, int32& Index, const ACharacter& Body);
    // Insert a short physically clear detour around a static prop detected on the current route (bodies never block a walk).
    LOCKDOWN_API bool TryBlockerDetour(TArray<FVector>& Path, int32& Index, const ACharacter& Body);
    // Soft body collision (PO 2026-12-11): another body overlapping this one. Anchored: it is not moved (rooted, stunned, in
    // an action, steered by a player, or not walking), so this body takes the whole separation. Order breaks a tie between
    // bodies on the same spot.
    struct FSeparationBody
    {
        FVector2D Centre = FVector2D::ZeroVector;
        double Radius = 0.;
        bool bAnchored = false;
        uint32 Order = 0;
    };
    // The planar velocity pushing a body of Radius at Self apart from the bodies it overlaps: along the line between the
    // centres, CapCmPerSec x (overlap depth / sum of radii) for the pair, of which this body takes half (all of it against an
    // anchored one); the sum is capped at CapCmPerSec.
    LOCKDOWN_API FVector2D SeparationVelocity(const FVector2D& Self, double Radius, uint32 SelfOrder,
        TConstArrayView<FSeparationBody> Others, double CapCmPerSec);
    // A placed bag or wall (ALDCombatBagBlocker; on a remote client the proxies its prediction collides with) is not in the
    // navmesh: when the walk from the body to Path[Index] runs into one, corners round its nearer end (or along a side, past
    // both ends) are inserted before Path[Index], each on walkable ground and clear of static geometry. A creation the body
    // stands in or its waypoint lies at is never walked round. Called every steering step.
    LOCKDOWN_API bool RouteAroundCreations(TArray<FVector>& Path, int32 Index, const ACharacter& Body);
    // How far outside a creation's collision the inserted corners stand.
    constexpr double CreationClearanceCm=30.;
    // Find a short collision-checked walk from a physically grounded body back onto registered terrain.
    LOCKDOWN_API bool FindTerrainExit(const ULDMapRegistry& Registry, const ACharacter& Body, const FVector& Goal,
        FName Surface, FLDLegalGround& Exit);
    // Grounded, no root motion and within Acceptance of Goal (planar footpoint distance).
    LOCKDOWN_API bool AtGoal(const ACharacter& Body, const FVector& Goal, double AcceptanceCm);
    // A blocking body's planar footprint.
    struct FBodyDisc { FVector2D Foot; double Radius=0; };
    // A clicked spot another body stands on cannot be taken (walking into it only pushes the bodies apart, soft collision
    // PO 2026-12-11; #97 had bodies block each other). The spot is held by
    // every other body too close to it for this body to stand there, and by any body touching a holder (a crowd at the
    // spot). A ground walk that touches the holding group has arrived. Touching means footprints within
    // WaypointToleranceCm of contact, the native movement's separation from a blocking capsule included.
    LOCKDOWN_API bool BlockedAtHeldGoal(const FVector2D& Foot, double Radius, const FVector2D& Goal, TConstArrayView<FBodyDisc> Others);
    // BlockedAtHeldGoal for a grounded body against every other live character in its world whose capsule blocks pawns.
    LOCKDOWN_API bool BlockedAtHeldGoal(const ACharacter& Body, const FVector& Goal);
    // Match a validated foot to a native navigation layer vertically, within the body's step height.
    // The caller still validates physical ground; this only accounts for Recast's voxel height without moving XY.
    LOCKDOWN_API bool VerticalNavPoint(const ANavigationData& Data, const FVector& Foot, double HeightToleranceCm, FVector& Out);
    // The navmesh point nearest Foot on Foot's own layer: at most ReachCm across and StepCm up or down. A tall projection
    // beside a raised top can answer with that top instead (a step the body cannot take). False when the layer has none.
    LOCKDOWN_API bool SameLayerNavPoint(const ANavigationData& Data, const FVector& Foot, double ReachCm, double StepCm, FVector& Out);
    // Route endpoint for any registered body from its validated ground: a planner's own start, or the foot of a body it
    // chases. Recast erodes the walkable area conservatively, so a legal capsule against a wall or another body, or one
    // cutting a corner, can stand just outside the mesh: the endpoint then moves to the nearest navmesh point at most one
    // capsule radius away, re-validated as legal ground on the same support. Otherwise Out is BodyGround and the strict
    // registry path query explains any refusal.
    LOCKDOWN_API bool PlanStart(const ULDMapRegistry& Registry, const FLDLegalGround& BodyGround, const FCollisionShape& Capsule,
        FLDLegalGround& Out, ELDWorldQueryFailure& Failure, FString& Error);
    // How a route treats its goal: a clicked ground point, or a body's foot treated like a body.
    enum class EGoal : uint8 { Ground, Body };
    // Complete route from a body's validated ground to Goal on SurfaceId. The start always goes through PlanStart. A body
    // goal goes through PlanStart too. A ground goal is planned exactly as clicked when that is a legal reachable stand;
    // otherwise (a wall, a box top, too close to an obstacle, or a disconnected spot) it is projected at the body's floor
    // height toward the nearest reachable navmesh point. A partial path limits candidates to the start's connected
    // navmesh; candidates must pass legal-ground and complete-route validation. Stale/missing world, surface or capsule
    // errors never project, and projection is refused only when no legal reachable candidate exists. OutGoal is the planned end.
    LOCKDOWN_API bool PlanRoute(const ULDMapRegistry& Registry, const FLDLegalGround& BodyGround, const FVector& Goal,
        FName SurfaceId, EGoal GoalKind, const FCollisionShape& Capsule, FLDCompletePath& OutPath, FLDLegalGround& OutGoal,
        ELDWorldQueryFailure& Failure, FString& Error);
}
