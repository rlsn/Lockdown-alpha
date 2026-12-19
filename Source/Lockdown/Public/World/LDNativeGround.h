#pragma once

#include "CoreMinimal.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"

class UPrimitiveComponent;
class UWorld;

// Standing support follows CharacterMovement's Pawn response; LDGroundAim is not an authoring requirement.
namespace LDNativeGround
{
    // Detached template fences must not outlive edited terrain or block native ledge drops.
    LOCKDOWN_API int32 RetireLegacyCliffGuards(UWorld& World);
    LOCKDOWN_API bool IsSupport(const UPrimitiveComponent& Component);
    LOCKDOWN_API FCollisionQueryParams Query(const UWorld& World);
    // Changes whenever an actor joins the world (at its spawn, before its construction, deferred or not) or a level is added
    // to or removed from any world: what an actor iteration of the world can find is the same while the stamp holds (an
    // actor destroyed since is no longer valid). Game thread only.
    struct FSceneStamp
    {
        uint64 Joins = MAX_uint64;
        uint64 Levels = MAX_uint64;
        bool operator==(const FSceneStamp& Other) const { return Joins == Other.Joins && Levels == Other.Levels; }
    };
    LOCKDOWN_API FSceneStamp SceneStamp(const UWorld& World);
    // Query(World), rebuilt only when the world's scene stamp moves; equal to a fresh Query while the scene's actors and
    // their authored tags stay as they are (runtime code never retags or reparents a part).
    LOCKDOWN_API FCollisionQueryParams SharedQuery(const UWorld& World);
    LOCKDOWN_API bool Trace(const UWorld& World, FHitResult& Hit, const FVector& Start, const FVector& End,
        const FCollisionQueryParams& Params);
    LOCKDOWN_API bool Sweep(const UWorld& World, FHitResult& Hit, const FVector& Start, const FVector& End,
        const FCollisionShape& Shape, const FCollisionQueryParams& Params);
    LOCKDOWN_API bool Overlaps(const UWorld& World, const FVector& Centre, const FCollisionShape& Shape,
        const FCollisionQueryParams& Params);
}
