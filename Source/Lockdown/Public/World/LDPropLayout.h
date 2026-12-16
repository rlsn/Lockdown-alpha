#pragma once

#include "CoreMinimal.h"
#include "World/LDBreakableProp.h"

class FLDDemoContentSnapshot;
class UWorld;
struct FLDDemoWorldGeometry;

// One street prop of L_Demo's runtime layout (LDPropLayout::Plan): the class, where its footprint centre stands on the ground
// (ALDBreakableProp::FootCm once spawned), the wall or edge it backs onto (AlongWall, unit) and the open lane in front of it
// (LaneDirection, unit, pointing away from the wall), its footprint half extents along and across the wall, and the spawn
// transform that puts it there.
struct LOCKDOWN_API FLDPropPlacement
{
    FString Asset;
    UClass* Class = nullptr;
    ELDPropTactic Tactic = ELDPropTactic::None;
    FVector FootCm = FVector::ZeroVector;
    FVector2D AlongWall = FVector2D(1., 0.);
    FVector2D LaneDirection = FVector2D(0., 1.);
    double HalfLengthCm = 0.;
    double HalfDepthCm = 0.;
    double RadiusCm = 0.;
    FTransform SpawnTransform = FTransform::Identity;
};

// Phase 4R: L_Demo places no breakable prop, so the match world's authority lays its street props out once, the same way
// every time, from the saved map only: the field navigation reachable from the capture flagpole (its wall and edge
// boundaries), the semantic anchors and native WorldStatic collision. Every prop backs onto a straight wall or edge with
// PROP.LayoutLaneClearCm of walkable lane clear in front of its whole length, stands PROP.LayoutKeepClearCm (less its own
// footprint radius) from every anchor, outside PROP.CaptureClearCm of the capture flagpole and PROP.DeliveryClearCm of every
// final_delivery_* gate, off any narrow bridge (LDPropClearance::Judge) and off any chord through its foot shorter than
// PROP.BridgeClearWidthCm that drops away at both ends (a narrow deck or a raised platform's corner), on walkable support over its
// whole footprint, and
// that lane plus both footprints apart from every other prop. Up to PROP.LayoutCount props are picked over Kinds() in order,
// each the candidate farthest from those already picked (the first the farthest from the capture flagpole).
namespace LDPropLayout
{
    // BP_LD_Breakable_<name> classes in pick order (cycled while props are still wanted and a pass places one).
    LOCKDOWN_API TConstArrayView<const TCHAR*> Kinds();
    // The tag every prop of the layout carries.
    LOCKDOWN_API FName Tag();
    // The layout of World (its navigation, collision and Geometry's anchors) under Content's PROP.* terms. False with Error
    // when the world has no field navigation, no capture anchor or no usable prop class; an empty layout is not an error.
    LOCKDOWN_API bool Plan(UWorld& World, const FLDDemoWorldGeometry& Geometry, const FLDDemoContentSnapshot& Content,
        TArray<FLDPropPlacement>& Out, FString& Error);
    // Spawns one planned prop (authority) with its FootCm on the planned foot; null when the spawn failed.
    LOCKDOWN_API ALDBreakableProp* Spawn(UWorld& World, const FLDPropPlacement& Placement);
    // The match world's authority hook (ALDGameMode::StartPlay): plans and spawns the layout once in L_Demo (never in the
    // practice field or another map, never twice in one world). Returns the props spawned.
    LOCKDOWN_API int32 SpawnForWorld(UWorld& World);
}
