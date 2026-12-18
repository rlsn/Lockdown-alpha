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
    // Review1-B 卸货口外推: the dock centre of a locker_* point. Clear(centre, radius, foot) answers whether the circle of radius
    // around centre is clear flat ground (and its foot). The locker point itself when its DockRadiusCm circle is clear;
    // otherwise, from PushMinCm to PushMaxCm in steps of PushStepCm (never beyond DockRadiusCm, so the locker point stays inside
    // the dock circle), the first centre whose CoreClearCm circle is clear, trying 16 directions with the open street first
    // (the side whose probes at DockRadiusCm stand on ground). False when none is (OutPushCm: the push, 0 for the point itself).
    LOCKDOWN_API bool PushDockCentre(const FVector& LockerCm, double DockRadiusCm, double CoreClearCm, double PushMinCm, double PushMaxCm,
        double PushStepCm, TFunctionRef<bool(const FVector2D&, double, FVector&)> Clear, FVector& OutCentreCm, double& OutPushCm);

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
    // route at least PadRadiusCm past the fork and at least PadMainClearCm (below; never less than PadRadiusCm) from the main
    // route (a fight on the main road never treads on it), farther than StartClearCm from the route's start and EndClearCm from
    // its end (outside the turf and the gate), whose walkable ground Ground resolves (within GroundToleranceCm of the route's
    // height). False for a route pair without a side route or without such a point.
    LOCKDOWN_API bool DeriveBoostPad(const FRoutePair& Routes, double PadRadiusCm, TFunctionRef<bool(const FVector&, FVector&)> Ground,
        FVector& OutPadCm, double StartClearCm = 0., double EndClearCm = 0.);
    // Review1-B 北坡直道加速带: the side route's middle straight. Along the side route's stretch apart from the main route (from
    // its fork to the last point farther than PadRadiusCm from the main route), the point nearest the stretch's middle where the
    // side route runs straight (within PadRadiusCm / 4 of the chord two radii either way), at least PadMainClearCm from the main
    // route, the route's ends' clearances and two radii from every Kept pad, on ground Ground resolves.
    LOCKDOWN_API bool DeriveStraightPad(const FRoutePair& Routes, double PadRadiusCm, TFunctionRef<bool(const FVector&, FVector&)> Ground,
        TConstArrayView<FVector> Kept, FVector& OutPadCm, double StartClearCm = 0., double EndClearCm = 0.);
    constexpr double GroundToleranceCm = 100.;
    // The final's pads: the authored final_boost_* points when the level places any (they always win); otherwise one derived
    // pad per route pair with a side route (DeriveBoostPad, the 窄桥东口切北坡 entry) and, when that side route is longer than
    // the main one by more than TwinDetourCm (> 0), a second on its middle straight (DeriveStraightPad, 北坡海岸中段直道); a pad
    // within two radii of one already kept counts once. OutKinds (optional): 0 entry, 1 straight per derived pad. True when
    // the pads were derived.
    LOCKDOWN_API bool PlanBoostPads(TConstArrayView<FVector> Authored, TConstArrayView<FRoutePair> Routes, double PadRadiusCm,
        TFunctionRef<bool(const FVector&, FVector&)> Ground, TArray<FVector>& Out, double StartClearCm = 0., double EndClearCm = 0.,
        double TwinDetourCm = -1., TArray<uint8>* OutKinds = nullptr);

    // P3-C 加速带 footprint: a pad of radius R paints a runway PadHalfLengthOfRadius * R either way along its forward and
    // PadHalfWidthOfRadius * R either side, inside its pickup circle (LDGroundRing::RunwayStrokes, the marker's decal).
    constexpr double PadHalfLengthOfRadius = .9;
    constexpr double PadHalfWidthOfRadius = .55;
    // Seating (presentation geometry, never a rule number): a derived pad may move up to PadSeatSlideOfRadius radii along its
    // route, only where the route turns by at most PadSeatMaxTurnDeg over the footprint, and lies along the road within
    // PadSeatMaxAxisDeg of the route's chord (a grid route cuts a ramp's corner; the ramp runs straight down).
    constexpr double PadSeatSlideOfRadius = 4.;
// A derived pad unseated within that slide looks again up to PadSeatWideSlideOfRadius radii either way along its route.
constexpr double PadSeatWideSlideOfRadius = 8.;
    constexpr double PadSeatMaxTurnDeg = 20.;
    constexpr double PadSeatMaxAxisDeg = 45.;
    // A road's edges are looked for out to PadSeatReachOfRadius radii either side (a 400 cm street whose route hugs one kerb
    // still shows its far kerb); its back, middle and front cross-sections make one straight road when their middles agree
    // within PadSeatStraightOfHalfWidth runway half widths and their widths within twice that.
    constexpr double PadSeatReachOfRadius = 4.;
    constexpr double PadSeatStraightOfHalfWidth = .5;
    // Review2 落位门槛 (derived pads only; authored pads stay where the level put them). A derived pad's centre stands at least
    // PadMainClearCm off the main route (inside the 750-900 cm band, so fights on the main road around the fork never tread on
    // its 150 cm trigger), and its seat lies flat and smooth: at every station along the footprint its far edges differ by at
    // most PadSeatMaxCrossGrade per centimetre across (0.08, atan 4.6°: never a side-tilted slope; L_Demo's derived_boost_0 sat
    // across the north-slope stairs at 31°), its ends by at most PadSeatMaxGrade along (the field navigation draws stairs as
    // ramps of 0.35 and steeper), and no step between neighbouring samples along a row strays more than PadSeatMaxStepCm from
    // the row's even rise (stair treads, a kerb's overhang).
    constexpr double PadMainClearCm = 800.;
    constexpr double PadSeatMaxCrossGrade = .08;
    constexpr double PadSeatMaxGrade = .25;
    constexpr double PadSeatMaxStepCm = 12.;
    // The walkable ground (the field navigation, FRouteGrid::HeightAt) under a plan point: the height nearest NearZ within
    // ToleranceCm; false where there is none.
    using FWalkableHeight = TFunctionRef<bool(const FVector2D&, double, double, double&)>;
    // Whether the footprint HalfLengthCm along Forward (plan, unit) and HalfWidthCm across round CentreCm lies on one walkable
    // surface: from the centre, every sample (quarter lengths along, half widths across) stands on ground within
    // FRouteGrid::StepCm of the sample before it (never across a cliff, a wall or onto another layer). OutGrade / OutCrossGrade:
    // the rise per centimetre along Forward and across it (to its left, (-Forward.Y, Forward.X)). OutMaxCrossGrade: the steepest
    // rise across, edge to edge, at any of the stations along it (quarter lengths); OutMaxStepCm: the largest difference between
    // a step from one sample to the next along any row and that row's even step (its rise end to end over its eight steps).
    LOCKDOWN_API bool FootprintOnGround(const FVector& CentreCm, const FVector2D& Forward, double HalfLengthCm, double HalfWidthCm,
        FWalkableHeight Walkable, double* OutGrade = nullptr, double* OutCrossGrade = nullptr, double* OutMaxCrossGrade = nullptr,
        double* OutMaxStepCm = nullptr);
    // A pad seated on its road: its centre, its forward along the ground (unit, pitched with the slope, the way its route runs
    // to the gate), the ground's normal, how far it moved in plan and whether its whole footprint stands on walkable ground.
    struct FPadSeat
    {
        FVector CentreCm = FVector::ZeroVector;
        FVector Forward = FVector::ForwardVector;
        FVector Normal = FVector::UpVector;
        double ShiftCm = 0.;
        bool bFits = false;
    };
    // Seats a pad on Line (the route it lies along, turf -> gate). Its forward is the road's axis: of the directions within
    // PadSeatMaxAxisDeg of Line's chord over the footprint, one along which the footprint lies on a straight road first (its
    // back, middle and front cross-sections all bounded within PadSeatReachOfRadius radii and agreeing, see
    // PadSeatStraightOfHalfWidth), then the one along which the footprint's centre line fits across the widest range (skewed
    // across a road it fits less), ties to the chord. With MaxSlideCm > 0 the pad slides along Line in quarter radii (forward
    // only, or both ways with bBothWays) to the first place where Line runs straight, the footprint is centred across its
    // straight road and fits on walkable ground, every footprint sample stays farther than PadRadiusCm from Main and the centre
    // at least PadMainClearCm, the seat lies flat and smooth (PadSeatMaxCrossGrade, PadSeatMaxGrade, PadSeatMaxStepCm), the
    // centre clears the route's ends (StartClearCm, EndClearCm) and two radii from every other pad; a place on a straight road
    // wins over an earlier one at a junction or a plaza edge (which keeps the route's line and runs along its tangent over the
    // footprint). MaxSlideCm 0 keeps the pad where it is (an authored pad) and only orients it. False (Out: the pad unmoved,
    // forward along Line's chord) when no place fits.
    LOCKDOWN_API bool SeatBoostPad(TConstArrayView<FVector> Line, TConstArrayView<FVector> Main, const FVector& PadCm, double PadRadiusCm,
        FWalkableHeight Walkable, double MaxSlideCm, bool bBothWays, TConstArrayView<FVector> OtherPads, double StartClearCm,
        double EndClearCm, FPadSeat& Out);
    // Seats the final's pads (PlanBoostPads' result and kinds): each on the route polyline of Routes nearest it (a side route,
    // else a main one). Derived pads (bMove) slide up to PadSeatSlideOfRadius radii, an entry pad forward along its route
    // and a straight pad either way; authored pads are only oriented.
    LOCKDOWN_API void SeatBoostPads(TConstArrayView<FVector> Pads, TConstArrayView<uint8> Kinds, TConstArrayView<FRoutePair> Routes,
        double PadRadiusCm, FWalkableHeight Walkable, bool bMove, double StartClearCm, double EndClearCm, TArray<FPadSeat>& Out);

    // The route grid shared with the map traversal audit (LDMapTraversalAudit.cpp final_routes, the check behind
    // Lockdown.Rules.StaticScene.MapTraversal): the field navigation rasterised into CellCm cells holding every walkable
    // height over their centres; neighbouring cells link when their heights differ by at most StepCm per cell. Routes finds
    // up to MaxRoutes shortest cell walks A -> B, each avoiding every cell within CorridorCm of the earlier ones except
    // within ExemptCm of either end (two routes never share a street), as cell centres at their walked heights.
    // ExtractRoutes' detour waypoints miss a side route that only a second waypoint keeps off the main street; the F3 dock
    // plan then judges its two routes from here.
    // ThroatSide (Review1-B 咽喉倒推法, the final's side route): only the main route's narrow throat is closed, the cells
    // within CorridorCm of Main between [MainLen - ThroatCm, MainLen - ExemptCm] of its walked length (never within ExemptCm
    // of either end). From the gate the walk to every cell around that throat is measured; going back from the throat along
    // Main, the side route leaves it at the first point whose walk on to the gate never walks back along Main (the natural
    // fork, at most MainLen - ThroatCm along Main), following Main up to the fork and the cells from there. False without
    // such a walk.
    class LOCKDOWN_API FRouteGrid
    {
    public:
        static constexpr double CellCm = 50.;
        static constexpr double StepCm = 45.;
        void Add(TConstArrayView<FVector> Polygon);
        bool IsEmpty() const { return Heights.IsEmpty(); }
        void Routes(const FVector& A, const FVector& B, int32 MaxRoutes, double CorridorCm, double ExemptCm, TArray<TArray<FVector>>& Out) const;
        bool ThroatSide(TConstArrayView<FVector> Main, double ThroatCm, double CorridorCm, double ExemptCm, TArray<FVector>& OutSide,
            double& OutForkAlongCm) const;
        // The walkable height of At's cell nearest NearZ within ToleranceCm (an LDFieldEscort::FWalkableHeight).
        bool HeightAt(const FVector2D& At, double NearZ, double ToleranceCm, double& OutZ) const;

    private:
        TMap<FIntPoint, TArray<double>> Heights;
        static FIntPoint CellOf(const FVector2D& At);
        static FVector2D Centre(const FIntPoint& Cell);
        // A walk node is (cell X, cell Y, height layer within the cell).
        bool Snap(const FVector& At, FIntVector& OutNode) const;
        FVector Point(const FIntVector& Node) const;
        // The shortest walks from Start over the unblocked cells (Dijkstra): each reached node's cost in cells and the node
        // before it. True once Goal is reached (the search stops there); without a Goal every reachable node is measured.
        bool Walk(const FIntVector& Start, const FIntVector* Goal, const TSet<FIntPoint>& Blocked, TMap<FIntVector, double>& OutBest,
            TMap<FIntVector, FIntVector>& OutPrevious) const;
        bool Search(const FIntVector& From, const FIntVector& To, const TSet<FIntPoint>& Blocked, TArray<FIntVector>& OutPath) const;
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
    // delivery ends it Delivered (Winner set), the box's life running out ends it Expired (LastBoxCm: where it is last, its
    // carrier's feet while carried); both only once.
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
