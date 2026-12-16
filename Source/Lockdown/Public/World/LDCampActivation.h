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
// HotspotShareBp share of ActiveCount camps nearest the hotspots; then the rest. Dormant camps never stand,
// show no icon and are never drawn for markers or commissions.
// Spatial spread (playtest 0.17.0): no step stands a camp another active camp crowds (Crowds) while one it would not crowd
// is left for that step; the hotspot share skips crowded camps and takes the nearest regardless only when too few remain.
// The floor camps and the rest are drawn by seeded farthest-point sampling: a camp leaving every open quadrant floor a
// spaced camp, then one in an empty district (the camps' plan extent cut 4 x 4), then the farthest from the active camps
// with a seeded jitter. A final repair swaps a camp of each crowded pair left for an unpicked camp no other active camp crowds
// whenever that keeps every floor, quadrant coverage and the hotspot share's spread rule that held (same tier, same quadrant,
// nearest first); a crowded pair stays only when no such swap exists.
namespace LDCampActivation
{
    // Two active camps closer than MinActiveGapCm in plan, on one floor (anchors less than SameFloorCm apart in height),
    // crowd each other.
    constexpr double MinActiveGapCm = 900.;
    constexpr double SameFloorCm = 300.;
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
    // Whether camps at A and B crowd each other (MinActiveGapCm, SameFloorCm).
    LOCKDOWN_API bool Crowds(const FVector& A, const FVector& B);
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
