#pragma once

#include "CoreMinimal.h"
#include "World/LDWorldQueryTypes.h"

class ACharacter;
class ANavigationData;
class ULDMapRegistry;
struct FCollisionShape;
struct FLDCreationFootprint;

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
    // Blockers no wider than this (half-extent) are props whose footprint a detour may walk past end to end.
    constexpr double DetourPropExtentCm=400.;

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
    // stands in is never walked round (the body walks out of it). P1-A: a waypoint a creation covers (a wall raised on it
    // after the route was planned) is no stop the body can reach: an intermediate corner is dropped, and the route's end
    // moves out of the creation to its first exit (CreationExits, the body's radius and WaypointToleranceCm past the face) on
    // walkable ground clear of static geometry and of every creation, so the walk ends beside the wall instead of pressing
    // against it; Path.Last() then changes, and a caller arriving at its own goal takes the new end. True when the path
    // changed. Called every steering step. Corners stand CreationClearanceCm out, else a body's radius farther; the detour
    // rejoins the route at Path[Index], else (that leg blocked by static geometry) at one of the next two points.
    LOCKDOWN_API bool RouteAroundCreations(TArray<FVector>& Path, int32 Index, const ACharacter& Body);
    // How far outside a creation's collision the inserted corners stand.
    constexpr double CreationClearanceCm=30.;
    // P1-A: where a point inside a creation's plan (grown by a body's Radius) leaves it, ClearanceCm past each of its four
    // faces straight out from the point: the nearest exit first, and of two as near (to the centimetre) the one nearer Foot.
    // Plan positions only (Z is the caller's). A moved route end stands WaypointToleranceCm out, so the body arriving within
    // that tolerance of it still never presses into the creation.
    LOCKDOWN_API void CreationExits(const FLDCreationFootprint& Print, const FVector& Point, const FVector& Foot, double Radius,
        double ClearanceCm, TArray<FVector2D>& Out);
    // Find a short collision-checked walk from a physically grounded body back onto registered terrain. P1-A: a body the native
    // movement left pressed a fraction of a centimetre into a wall or prop starts that walk with a capsule DetourContactSkinCm
    // thinner, which slides out along a leg leading away from it; the rest of the walk takes the whole capsule.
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
    // P1-A shore anchor (界外磁吸贴边): a navmesh ray (ANavigationData::Raycast) from NavFrom (a point on the navmesh) toward
    // Toward's plan position, over the navmesh NavFrom stands on: Out is where it leaves that navmesh (a shore, a wall's foot,
    // the world's edge), or the navmesh point under or over Toward when the ray gets there, at the height of the navmesh
    // there. False without Recast data or when NavFrom is not on the navmesh.
    LOCKDOWN_API bool ShoreAnchor(const ANavigationData& Data, const FVector& NavFrom, const FVector& Toward, FVector& Out);
    // How much farther from a projected click the shore anchor may be than the nearest anchor and still go first (PlanRoute).
    constexpr double ShoreAnchorSlackCm=150.;
    // How a route treats its goal: a clicked ground point, or a body's foot treated like a body.
    enum class EGoal : uint8 { Ground, Body };
    // Complete route from a body's validated ground to Goal on SurfaceId. The start always goes through PlanStart. A body
    // goal goes through PlanStart too. A ground goal is planned exactly as clicked when that is a legal reachable stand;
    // otherwise (a wall, a box top, too close to an obstacle, a disconnected spot, the sea) it is projected onto the reachable
    // navmesh through two anchors (P1-A): the nearest anchor (the navmesh point nearest the click on its own layer) and the
    // shore anchor (ShoreAnchor from the body toward the click). A click with no navmesh on its own layer (the sea, ground
    // far below a pier) takes the shore anchor; otherwise the shore anchor goes first unless the nearest one is more than
    // ShoreAnchorSlackCm nearer the click, so a building clicked in its middle is approached on the body's side while a prop
    // clicked past a hole in the navmesh is still reached. A partial path limits the nearest anchor's candidates to the
    // start's connected navmesh; candidates must pass legal-ground and complete-route validation. The owning client's
    // prediction and click marker plan through this same function, so both sides clamp alike. Stale/missing world, surface
    // or capsule errors never project, and projection is refused only when no legal reachable candidate exists. OutGoal is
    // the planned end.
    LOCKDOWN_API bool PlanRoute(const ULDMapRegistry& Registry, const FLDLegalGround& BodyGround, const FVector& Goal,
        FName SurfaceId, EGoal GoalKind, const FCollisionShape& Capsule, FLDCompletePath& OutPath, FLDLegalGround& OutGoal,
        ELDWorldQueryFailure& Failure, FString& Error);
}
