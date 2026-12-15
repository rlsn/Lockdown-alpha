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

    // Phase 2F route geometry (the derived 加速带 below and the opponents' route play), all on the ground plane (XY):
    // a point's distance to a polyline; the walked length along Line of its point nearest Point (OutOffCm: that distance);
    // the point AlongCm along Line (clamped to its ends) and a polyline's walked length.
    LOCKDOWN_API double DistanceToPolylineCm(const FVector& Point, TConstArrayView<FVector> Line);
    LOCKDOWN_API double ProjectAlongCm(TConstArrayView<FVector> Line, const FVector& Point, double* OutOffCm = nullptr);
    LOCKDOWN_API FVector PointAlong(TConstArrayView<FVector> Line, double AlongCm);
    LOCKDOWN_API double Length2DCm(TConstArrayView<FVector> Line);
    // Where Side leaves Main (its fork, the walked length along Side): the last point, sampled every OnCm / 4 along Side,
    // that still lies within OnCm / 4 of Main before Side first strays farther than OnCm from it. False when Side never
    // strays that far (or either route is empty).
    LOCKDOWN_API bool ForkAlongCm(TConstArrayView<FVector> Side, TConstArrayView<FVector> Main, double OnCm, double& OutForkCm);
    // 加速带 without an authored final_boost_* (零地编): the side route's entry. From its fork the first point along the side
    // route at least PadRadiusCm past the fork and farther than PadRadiusCm from the main route (a body walking the main route
    // never steps on it), farther than StartClearCm from the route's start and EndClearCm from its end (outside the turf and
    // the gate), whose walkable ground Ground resolves (within GroundToleranceCm of the route's height). False for a route pair
    // without a side route or without such a point.
    LOCKDOWN_API bool DeriveBoostPad(const FRoutePair& Routes, double PadRadiusCm, TFunctionRef<bool(const FVector&, FVector&)> Ground,
        FVector& OutPadCm, double StartClearCm = 0., double EndClearCm = 0.);
    constexpr double GroundToleranceCm = 100.;
    // The final's pads: the authored final_boost_* points when the level places any (they always win); otherwise one derived
    // pad per route pair with a side route (DeriveBoostPad), a pad within two radii of one already kept counting once.
    // True when the pads were derived.
    LOCKDOWN_API bool PlanBoostPads(TConstArrayView<FVector> Authored, TConstArrayView<FRoutePair> Routes, double PadRadiusCm,
        TFunctionRef<bool(const FVector&, FVector&)> Ground, TArray<FVector>& Out, double StartClearCm = 0., double EndClearCm = 0.);

    // The runtime port of the map traversal audit's route grid (LDMapTraversalAudit.cpp FRouteGrid, the check behind
    // Lockdown.Rules.StaticScene.MapTraversal): the field navigation rasterised into CellCm cells holding every walkable
    // height over their centres; neighbouring cells link when their heights differ by at most StepCm per cell. Routes finds
    // up to MaxRoutes shortest cell walks A -> B, each avoiding every cell within CorridorCm of the earlier ones except
    // within ExemptCm of either end (two routes never share a street), as cell centres at their walked heights.
    // ExtractRoutes' detour waypoints miss a side route that only a second waypoint keeps off the main street; the final
    // then takes its side route from here.
    class LOCKDOWN_API FRouteGrid
    {
    public:
        static constexpr double CellCm = 50.;
        static constexpr double StepCm = 45.;
        void Add(TConstArrayView<FVector> Polygon);
        bool IsEmpty() const { return Heights.IsEmpty(); }
        void Routes(const FVector& A, const FVector& B, int32 MaxRoutes, double CorridorCm, double ExemptCm, TArray<TArray<FVector>>& Out) const;

    private:
        TMap<FIntPoint, TArray<double>> Heights;
        static FIntPoint CellOf(const FVector2D& At);
        static FVector2D Centre(const FIntPoint& Cell);
        bool Snap(const FVector& At, FIntPoint& OutCell, int32& OutLayer) const;
        bool Search(const FIntPoint& FromCell, int32 FromLayer, const FIntPoint& ToCell, int32 ToLayer, const TSet<FIntPoint>& Blocked,
            TArray<TPair<FIntPoint, int32>>& OutPath) const;
    };
    // The polyline without the points its straight runs pass within ToleranceCm of (on the ground plane; the ends stay).
    LOCKDOWN_API void SimplifyPolyline(TArray<FVector>& Points, double ToleranceCm);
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
