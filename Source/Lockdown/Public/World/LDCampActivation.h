#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"

struct FLDDemoContentParameters;
enum class ELDDemoCampTier : uint8;

// Phase 2D 饥饿猎场轮替 (CONTENT_AND_BALANCE): each timed field segment stands only part of the map's camps. The plan is a
// pure, seeded function of the semantic layout (camp anchors as they stand in the segment, the flagpole as the map centre,
// the segment's hotspot centres): no coordinate is authored here. In order, it keeps per map quadrant (around the flagpole)
// at least QuadrantUpper camps standing as Upper or Elite (else Ancient, else the quadrant's strongest) and QuadrantLower
// standing as Low or Mid (Review1-C: one Low and one Mid first when the quadrant has a Low camp; else the quadrant's
// weakest); then at least MinHigh camps standing as High; then the
// HotspotShareBp share of ActiveCount camps nearest the hotspots; then a seeded draw of the rest. Dormant camps never stand,
// show no icon and are never drawn for markers or commissions.
namespace LDCampActivation
{
    struct FCamp
    {
        FName CampId;
        // The tier the camp stands as in the planned segment (LDCampRoster::Lineup).
        ELDDemoCampTier Tier = ELDDemoCampTier(0);
        FVector PositionCm = FVector::ZeroVector;
    };

    struct FRules
    {
        int32 ActiveCount = 0;
        int64 HotspotShareBp = 0;
        int32 MinHigh = 0;
        int32 QuadrantUpper = 0;
        int32 QuadrantLower = 0;
    };

    struct FPlan
    {
        // One flag per input camp.
        TArray<bool> Active;
        // How many active camps the hotspot share counts (the nearest ones) and how far the farthest of them stands from its
        // nearest hotspot (the minimap's hot zone radius); 0 without hotspots.
        int32 HotspotCount = 0;
        double HotspotRadiusCm = 0;
        LOCKDOWN_API int32 Count() const;
    };

    LOCKDOWN_API FRules RulesOf(const FLDDemoContentParameters& Parameters);
    // The number of active camps the hotspot share asks for: ActiveCount x HotspotShareBp, rounded to the nearest camp.
    LOCKDOWN_API int32 HotspotTarget(const FRules& Rules, int32 ActiveCount);
    // Upper or Elite: the 准大野/大野 a quadrant keeps; Low or Mid: its 中低野.
    LOCKDOWN_API bool IsUpper(ELDDemoCampTier Tier);
    LOCKDOWN_API bool IsLower(ELDDemoCampTier Tier);
    // The plan of field segment Segment (0-based) for Seed (the match's pacing seed): identical inputs give identical plans,
    // independent of the order of Camps. Every camp is active when there are no more than ActiveCount.
    LOCKDOWN_API void Plan(TConstArrayView<FCamp> Camps, const FVector& CentreCm, TConstArrayView<FVector> Hotspots,
        const FRules& Rules, uint64 Seed, uint8 Segment, FPlan& Out);
}
