#pragma once

#include "CoreMinimal.h"
#include "Framework/LDTurfRush.h"

struct FLDObjectiveView;

// Phase 2B F3 违禁黑箱押运 (APP_SPEC §2.1): the black box comes out at the capture point when the third segment's objective
// opens and must reach a green-lit locker_* dock within OBJECTIVE.EscortSec. It is a second FLDTurfRush instance beside the
// final's: the same pickup, the same 2.5 s read (TURF.DeliverSec) in a gate of TURF.DeliveryRadiusCm, the same D0 break rule
// (an eligible rival in the dock only holds the read and keeps its progress; only actually leaving the dock or an effective
// stun that 盾在人在 did not hold clears it), the same 掏兜 knock-down, the same 3.5 s sonar pulse (FLDCarrierLocator, Phase 2F)
// and the same 8 s stall overheat (FLDCarrierHeat).
// The dock is planned once per match from the semantic layout and complete walks: zero coordinates are written anywhere.
namespace LDFieldEscort
{
    // A locker_* candidate: its walk from the capture point (negative: none), whether the dock's ground is clear and whether
    // a second route reaches it well apart from the first.
    struct FDock
    {
        FName Id;
        FVector CentreCm = FVector::ZeroVector;
        double PathCm = -1.;
        bool bClear = false;
        bool bTwoRoutes = false;
    };

    // Whether a candidate is a qualified dock: its walk inside [MinCm, MaxCm], clear ground and two routes.
    LOCKDOWN_API bool Qualifies(const FDock& Dock, double MinCm, double MaxCm);
    // The dock: a seeded draw among the qualified candidates; without one, the reachable candidate whose walk lies nearest
    // the band (bOutFallback set; ties by the lexically smaller id). INDEX_NONE when no candidate has a walk.
    LOCKDOWN_API int32 PickDock(TConstArrayView<FDock> Docks, double MinCm, double MaxCm, uint64 Seed, bool& bOutFallback);
    // Whether every point of Second farther than EndExemptCm from both of its ends lies at least SeparationCm from the
    // polyline First, sampled every SeparationCm / 4 along Second (two routes that never share a street between their ends).
    LOCKDOWN_API bool RoutesSeparated(TConstArrayView<FVector> First, TConstArrayView<FVector> Second, double SeparationCm,
        double EndExemptCm);
    // The waypoints a second route is tried through, nearest first: the first route's midpoint pushed sideways by 2, 3 and
    // 5 times SeparationCm, to the left and to the right of the straight line between its ends.
    LOCKDOWN_API void DetourAims(TConstArrayView<FVector> Route, double SeparationCm, TArray<FVector>& Out);
    // The end exemption RoutesSeparated applies near the capture point and the dock (every route leaves and enters there).
    inline double EndExemptCm(double SeparationCm, double DockRadiusCm) { return SeparationCm + DockRadiusCm; }

    // Phase 2F (shared with the F3 dock plan): the runtime port of the map traversal audit's two-route extraction
    // (LDMapTraversalAudit RouteGrid.Routes): the main route is the complete walk From -> To; the side route is the first
    // walk through a DetourAims waypoint (resolved to walkable ground) that RoutesSeparated keeps SeparationCm apart from it.
    struct FRoutePair
    {
        TArray<FVector> Main;
        TArray<FVector> Side;
        double MainCm = -1.;
        double SideCm = -1.;
        bool HasMain() const { return MainCm >= 0.; }
        bool HasSide() const { return SideCm >= 0.; }
    };
    LOCKDOWN_API double PolylineCm(TConstArrayView<FVector> Points);
    // Walk: the complete walk between two feet (false: none). Ground: an aim's walkable foot (false: none). False without
    // a main route.
    LOCKDOWN_API bool ExtractRoutes(TFunctionRef<bool(const FVector&, const FVector&, TArray<FVector>&)> Walk,
        TFunctionRef<bool(const FVector&, FVector&)> Ground, const FVector& From, const FVector& To, double SeparationCm,
        double EndExemptCm, FRoutePair& Out);
}

// The running escort: its rush (one gate, win score 1), whether the box came out, how it ended, its carrier trails, the
// carrier's sonar ping and overheat watch, and the public marker.
struct LOCKDOWN_API FLDEscortState
{
    enum class EEnd : uint8 { None, Delivered, Expired };
    FLDTurfRush Rush;
    bool bOut = false;
    EEnd End = EEnd::None;
    FGuid Winner;
    FVector LastBoxCm = FVector::ZeroVector;
    LDTurfRush::FEmblemTrails Trails;
    FVector MarkerCm = FVector::ZeroVector;
    FLDCarrierPing Ping;
    FLDCarrierHeat Heat;
    // Whether its end (the delivery's reward, or the expiry) was already settled and told.
    bool bReported = false;

    void Reset() { *this = FLDEscortState(); }
    bool IsRunning() const { return bOut && End == EEnd::None; }
    // The box comes out at OriginCm at AtMs: a rush whose one gate is Dock, won by one delivery, its emblem living LifeMs.
    bool Open(const FLDTurfRushParams& Base, int64 LifeMs, const FLDTurfGate& Dock, const FVector& OriginCm, int64 AtMs,
        TArray<FLDTurfEvent>& Out, FString& Error);
    // One boundary: a carrier missing from Bodies drops the box where he was last (LastFootOf), then the rush steps. A
    // delivery ends it Delivered (Winner set), the box's life running out ends it Expired; both only once.
    bool Step(int64 AtMs, const TArray<FLDTurfBodySample>& Bodies, TFunctionRef<FVector(const FGuid&)> LastFootOf,
        TArray<FLDTurfEvent>& Out, FString& Error);
    // The public marker of the box: where it lies, or its carrier's sonar ping by Locator, his live foot while he reads at the
    // dock or overheats (Heat). True when something public changed; bOutPulsed when a pulse fired.
    bool RefreshMarker(const FLDCarrierLocator& Locator, int64 AtMs, TFunctionRef<FVector(const FGuid&)> FootOf,
        TFunctionRef<bool(const FGuid&)> Ghosted, bool& bOutPulsed);
    // Writes the escort's state into its public row (box, carrier, expiry, dock read, Won/Expired).
    void WriteView(FLDObjectiveView& Row) const;
    const FLDEmblem* Box() const { return Rush.GetEmblems().IsEmpty() ? nullptr : &Rush.GetEmblems()[0]; }
    bool IsCarrying(const FGuid& Contender) const { return IsRunning() && Rush.IsCarrying(Contender); }
};
