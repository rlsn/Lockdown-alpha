#include "Framework/LDGameMode.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDMilestones.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "NavMesh/RecastNavMesh.h"

// Phase 2F 终局双路猫鼠 (APP_SPEC §2.2, CONTENT_AND_BALANCE): the carrier chase of the final's emblem and the F3 escort's box.
// The rules are pure (Framework/LDTurfRush.h: FLDCarrierLocator, FLDCarrierPing, FLDCarrierHeat, FLDZoneChannelHolds;
// World/LDFieldEscort.h: the two routes); every number is CHASE.* / MILESTONE.*, every place a semantic anchor and every
// distance a complete map-registry walk.

namespace LDGameModeChaseDetail
{
// How often a carrier's walk to the gate is measured for the overheat watch (a query budget, not a rule number: the stall
// clock itself runs on every boundary).
constexpr int64 PathSampleMs = 250;

double Cm(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; }

// The field navigation as the traversal audit's route grid: every navmesh polygon linked to the turf's (the audit floods
// the same way from the capture point). False without navigation there.
bool FieldGrid(UWorld& World, const FLDDemoContentSnapshot& Content, const FVector& TurfCm, LDFieldEscort::FRouteGrid& Out)
{
    UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
    const ARecastNavMesh* Recast = Nav ? Cast<ARecastNavMesh>(Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)) : nullptr;
    FCollisionShape Capsule;
    FString Error;
    if (!Recast || !ULDMapRegistry::ContentCapsule(Content, Capsule, Error)) { return false; }
    const double Radius = Capsule.GetCapsuleRadius();
    const NavNodeRef Start = Recast->FindNearestPoly(TurfCm, FVector(Radius * 2., Radius * 2., 180.));
    if (Start == INVALID_NAVNODEREF) { return false; }
    TSet<NavNodeRef> Reached{Start};
    TArray<NavNodeRef> Open{Start}, Neighbours;
    TArray<FVector> Vertices;
    while (!Open.IsEmpty())
    {
        const NavNodeRef Poly = Open.Pop(EAllowShrinking::No);
        Vertices.Reset();
        if (Recast->GetPolyVerts(Poly, Vertices)) { Out.Add(Vertices); }
        Neighbours.Reset();
        Recast->GetPolyNeighbors(Poly, Neighbours);
        for (const NavNodeRef Next : Neighbours)
        {
            bool bAlready = false;
            Reached.Add(Next, &bAlready);
            if (!bAlready) { Open.Add(Next); }
        }
    }
    return !Out.IsEmpty();
}
}

FLDCarrierLocator ALDGameMode::ChaseLocator() const
{
    if (!DemoContent) { return FLDCarrierLocator(); }
    const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
    return FLDCarrierLocator::Sonar(P.Chase.SonarPulseMs, P.Chase.SonarDelayMs, P.Milestone.GhostDelayMs);
}

FLDCarrierHeatParams ALDGameMode::ChaseHeatParams() const
{
    FLDCarrierHeatParams Out;
    if (!DemoContent) { return Out; }
    const FLDDemoChaseParameters& C = DemoContent->Get().Parameters.Chase;
    Out.StallMs = C.OverheatStallMs;
    Out.ProgressCm = LDGameModeChaseDetail::Cm(C.OverheatProgressCm);
    Out.GateDistanceCm = LDGameModeChaseDetail::Cm(C.OverheatGateDistanceCm);
    return Out;
}

bool ALDGameMode::ChaseFoot(const FVector& AimCm, FVector& OutFootCm) const
{
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    return Registry && Registry->ResolveWalkableGround(FVector2D(AimCm), OutFootCm);
}

bool ALDGameMode::ChaseWalk(const FVector& FromCm, const FVector& ToCm, TArray<FVector>& OutPoints) const
{
    OutPoints.Reset();
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    FCollisionShape Capsule;
    FString Error;
    if (!DemoContent || !Registry || !ULDMapRegistry::ContentCapsule(*DemoContent, Capsule, Error)) { return false; }
    const FLDMapBinding* Capture = Registry->Resolve(FName(*DemoContent->Get().World.CaptureId), Registry->Generation);
    const FName Surface = Capture ? Capture->Surface : NAME_None;
    ELDWorldQueryFailure Failure;
    const auto Ground = [&](const FVector& Foot, FLDLegalGround& Out)
    {
        if (Registry->QueryGround(Registry->Revision(), Foot, Capsule, Surface, Out, Failure, Error)) { return true; }
        // A foot against a wall or on a seam: its walkable floor below the same point.
        FVector Floor;
        return Registry->ResolveWalkableGround(FVector2D(Foot), Floor)
            && Registry->QueryGround(Registry->Revision(), Floor, Capsule, Surface, Out, Failure, Error);
    };
    FLDLegalGround From, To;
    FLDCompletePath Path;
    if (!Ground(FromCm, From) || !Ground(ToCm, To)
        || !Registry->QueryCompletePath(Registry->Revision(), From, To, Capsule, Path, Failure, Error)) { return false; }
    OutPoints = MoveTemp(Path.Points);
    return !OutPoints.IsEmpty();
}

double ALDGameMode::ChaseWalkCm(const FVector& FromCm, const FVector& ToCm) const
{
    TArray<FVector> Points;
    return ChaseWalk(FromCm, ToCm, Points) ? LDFieldEscort::PolylineCm(Points) : -1.;
}

bool ALDGameMode::ReadFieldRouteGrid(const FVector& TurfCm, LDFieldEscort::FRouteGrid& Out) const
{
    return GetWorld() && DemoContent && LDGameModeChaseDetail::FieldGrid(*GetWorld(), *DemoContent, TurfCm, Out);
}

double ALDGameMode::ChaseSideOffCm(const FVector& FootCm) const
{
    double Best = -1.;
    for (const LDFieldEscort::FRoutePair& Routes : Chase.Routes)
    {
        if (Routes.Side.Num() < 2) { continue; }
        const double Off = LDFieldEscort::DistanceToPolylineCm(FootCm, Routes.Side);
        if (Best < 0. || Off < Best) { Best = Off; }
    }
    return Best;
}

double ALDGameMode::ChaseSideLeftCm(const FVector& FootCm) const
{
    if (!DemoContent) { return -1.; }
    const double CorridorCm = LDGameModeChaseDetail::Cm(DemoContent->Get().Parameters.Chase.RouteSeparationCm);
    double Best = -1.;
    for (const LDFieldEscort::FRoutePair& Routes : Chase.Routes)
    {
        double Off = 0.;
        if (Routes.Side.Num() < 2) { continue; }
        const double Along = LDFieldEscort::ProjectAlongCm(Routes.Side, FootCm, &Off);
        if (Off > CorridorCm) { continue; }
        const double Left = FMath::Max(0., LDFieldEscort::Length2DCm(Routes.Side) - Along);
        if (Best < 0. || Left < Best) { Best = Left; }
    }
    return Best;
}

bool ALDGameMode::ChaseOnSideRoute(const FVector& FootCm) const
{
    if (!DemoContent) { return false; }
    const double CorridorCm = LDGameModeChaseDetail::Cm(DemoContent->Get().Parameters.Chase.RouteSeparationCm);
    return Chase.Routes.ContainsByPredicate([&](const LDFieldEscort::FRoutePair& Routes)
    {
        return Routes.Side.Num() >= 2 && LDFieldEscort::DistanceToPolylineCm(FootCm, Routes.Side) <= CorridorCm
            && LDFieldEscort::DistanceToPolylineCm(FootCm, Routes.Main) > CorridorCm;
    });
}

void ALDGameMode::BeginChase(const TArray<FLDTurfGate>& Gates)
{
    Chase = FLDChaseFinal();
    Showdown.BoostPadsCm.Reset();
    Showdown.BoostPadForwards.Reset();
    Showdown.BoostRadiusCm = 0.f;
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    const FLDDemoWorldGeometry* Geometry = Registry ? Registry->GetGeometry() : nullptr;
    if (!DemoContent || !Registry || !Geometry) { return; }
    const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
    // 加速带: the level's final_boost_* pads (optional semantic points); a body steps on one within the pickup radius.
    TArray<FLDChaseFinal::FPad> Authored;
    for (const FLDDemoWorldAnchor& Anchor : Geometry->Anchors)
    {
        if (Anchor.Kind != ELDDemoWorldAnchorKind::FinalBoost) { continue; }
        if (const FLDMapBinding* Binding = Registry->Resolve(FName(*Anchor.Id), Registry->Generation))
        {
            Authored.Add({FName(*Anchor.Id), Binding->Position});
        }
    }
    Authored.Sort([](const FLDChaseFinal::FPad& A, const FLDChaseFinal::FPad& B) { return A.Id.LexicalLess(B.Id); });
    // The main and the side route from the turf to each gate (the runtime port of the traversal audit's RouteGrid.Routes).
    const double SeparationCm = LDGameModeChaseDetail::Cm(P.Chase.RouteSeparationCm);
    const double ThroatCm = LDGameModeChaseDetail::Cm(P.Chase.RouteThroatCm);
    const FVector Turf(CaptureCircle.CenterCm.X, CaptureCircle.CenterCm.Y, TurfFloorZ);
    LDFieldEscort::FRouteGrid Grid;
    bool bGridRead = false;
    for (int32 Index = 0; Index < Gates.Num(); ++Index)
    {
        const FVector Gate(Gates[Index].CentreCm.X, Gates[Index].CentreCm.Y, GateFloorZ.IsValidIndex(Index) ? GateFloorZ[Index] : TurfFloorZ);
        LDFieldEscort::FRoutePair& Routes = Chase.Routes.AddDefaulted_GetRef();
        const double ExemptCm = LDFieldEscort::EndExemptCm(SeparationCm, Gates[Index].RadiusCm);
        LDFieldEscort::ExtractRoutes([this](const FVector& A, const FVector& B, TArray<FVector>& Out) { return ChaseWalk(A, B, Out); },
            [this](const FVector& Aim, FVector& Out) { return ChaseFoot(Aim, Out); }, Turf, Gate, SeparationCm, ExemptCm, Routes);
        const TCHAR* SideSource = Routes.HasSide() ? TEXT("detour") : TEXT("none");
        double ForkAlongCm = -1.;
        if (Routes.HasMain())
        {
            if (!bGridRead)
            {
                bGridRead = true;
                ReadFieldRouteGrid(Turf, Grid);
            }
            // Review1-B 咽喉倒推法: close only the main route's narrow throat (its last CHASE.RouteThroatCm before the gate's
            // exemption); the side route follows the main one to its natural fork before the throat.
            TArray<FVector> Side;
            if (Grid.ThroatSide(Routes.Main, ThroatCm, SeparationCm, ExemptCm, Side, ForkAlongCm))
            {
                LDFieldEscort::SimplifyPolyline(Side, LDFieldEscort::FRouteGrid::CellCm * .5);
                Routes.Side = MoveTemp(Side);
                Routes.SideCm = LDFieldEscort::PolylineCm(Routes.Side);
                SideSource = TEXT("throat");
            }
            else if (!Routes.HasSide())
            {
                // A side route only a second waypoint keeps off the main street: the traversal audit's route grid finds it.
                TArray<TArray<FVector>> Found;
                Grid.Routes(Turf, Gate, 2, SeparationCm, ExemptCm, Found);
                if (Found.Num() >= 2)
                {
                    Routes.Side = MoveTemp(Found[1]);
                    LDFieldEscort::SimplifyPolyline(Routes.Side, LDFieldEscort::FRouteGrid::CellCm * .5);
                    Routes.SideCm = LDFieldEscort::PolylineCm(Routes.Side);
                    SideSource = TEXT("grid");
                }
            }
        }
        UE_LOG(LogLDMatch, Display, TEXT("LD_FINAL_ROUTES gate=%s main_cm=%.0f side_cm=%.0f detour_cm=%.0f separation_cm=%.0f throat_cm=%.0f side=%d side_source=%s fork_main_along_cm=%.0f fork=%s"),
            *Gates[Index].Id.ToString(), Routes.MainCm, Routes.SideCm, Routes.HasSide() ? Routes.SideCm - Routes.MainCm : -1., SeparationCm, ThroatCm,
            Routes.HasSide() ? 1 : 0, SideSource, ForkAlongCm,
            ForkAlongCm >= 0. ? *LDLog::Cm(LDFieldEscort::PointAlong(Routes.Main, ForkAlongCm)) : TEXT("-"));
        for (const TArray<FVector>* Route : {&Routes.Main, &Routes.Side})
        {
            TArray<FVector> Shown = *Route;
            LDFieldEscort::SimplifyPolyline(Shown, LDFieldEscort::FRouteGrid::CellCm);
            FString Points;
            for (const FVector& Point : Shown) { Points += (Points.IsEmpty() ? TEXT("") : TEXT(";")) + LDLog::Cm(Point); }
            UE_LOG(LogLDMatch, Display, TEXT("LD_FINAL_ROUTE_POINTS gate=%s route=%s points=%s"), *Gates[Index].Id.ToString(),
                Route == &Routes.Main ? TEXT("main") : TEXT("side"), Points.IsEmpty() ? TEXT("-") : *Points);
        }
    }
    // 零地编: without an authored pad, one pad per side route at its entry where it leaves the main route (DeriveBoostPad, the
    // 窄桥东口切北坡 entry) and, for a side route longer than the main one by more than CHASE.BoostTwinDetourCm, a second on its
    // middle straight (DeriveStraightPad, the 北坡海岸中段直道), outside the turf's and the gates' circles.
    const double RadiusCm = LDGameModeChaseDetail::Cm(P.TurfPickupRadiusCm);
    double GateClearCm = 0.;
    for (const FLDTurfGate& Each : Gates) { GateClearCm = FMath::Max(GateClearCm, double(Each.RadiusCm) + RadiusCm); }
    TArray<FVector> AuthoredCm, PadsCm;
    TArray<uint8> Kinds;
    for (const FLDChaseFinal::FPad& Pad : Authored) { AuthoredCm.Add(Pad.CentreCm); }
    const bool bDerived = LDFieldEscort::PlanBoostPads(AuthoredCm, Chase.Routes, RadiusCm,
        [this](const FVector& Aim, FVector& Out) { return ChaseFoot(Aim, Out); }, PadsCm, CaptureCircle.RadiusCm + RadiusCm, GateClearCm,
        LDGameModeChaseDetail::Cm(P.Chase.BoostTwinDetourCm), &Kinds);
    // P3-C: each pad seated on its road over the field navigation (the route grid): a derived pad slides a little along its
    // route to where its runway fits centred on walkable ground, every pad takes its road's forward along the slope.
    if (!bGridRead && !Chase.Routes.IsEmpty())
    {
        bGridRead = true;
        ReadFieldRouteGrid(Turf, Grid);
    }
    TArray<LDFieldEscort::FPadSeat> Seats;
    LDFieldEscort::SeatBoostPads(PadsCm, bDerived ? TConstArrayView<uint8>(Kinds) : TConstArrayView<uint8>(), Chase.Routes, RadiusCm,
        [&Grid](const FVector2D& At, double NearZ, double ToleranceCm, double& OutZ) { return Grid.HeightAt(At, NearZ, ToleranceCm, OutZ); },
        bDerived, CaptureCircle.RadiusCm + RadiusCm, GateClearCm, Seats);
    if (bDerived)
    {
        for (int32 Index = 0; Index < PadsCm.Num(); ++Index)
        {
            Chase.Pads.Add({FName(*FString::Printf(TEXT("derived_boost_%d"), Index)), Seats.IsValidIndex(Index) ? Seats[Index].CentreCm : PadsCm[Index]});
        }
    }
    else { Chase.Pads = MoveTemp(Authored); }
    Chase.PadRadiusCm = Chase.Pads.IsEmpty() ? 0. : RadiusCm;
    for (int32 Index = 0; Index < Chase.Pads.Num(); ++Index)
    {
        Showdown.BoostPadsCm.Add(Chase.Pads[Index].CentreCm);
        Showdown.BoostPadForwards.Add(Seats.IsValidIndex(Index) ? Seats[Index].Forward : FVector::ForwardVector);
    }
    Showdown.BoostRadiusCm = float(Chase.PadRadiusCm);
    for (int32 Index = 0; Index < Chase.Pads.Num(); ++Index)
    {
        const FLDChaseFinal::FPad& Pad = Chase.Pads[Index];
        const LDFieldEscort::FRoutePair* Routes = Chase.Routes.IsEmpty() ? nullptr : &Chase.Routes[0];
        double ForkCm = -1.;
        if (Routes && Routes->HasSide() && !LDFieldEscort::ForkAlongCm(Routes->Side, Routes->Main, RadiusCm, ForkCm)) { ForkCm = -1.; }
        const auto Off = [&Pad](const TArray<FVector>& Route) { return Route.IsEmpty() ? -1. : LDFieldEscort::DistanceToPolylineCm(Pad.CentreCm, Route); };
        const TCHAR* Kind = !bDerived ? TEXT("authored") : Kinds.IsValidIndex(Index) && Kinds[Index] == 1 ? TEXT("straight") : TEXT("entry");
        const LDFieldEscort::FPadSeat Seat = Seats.IsValidIndex(Index) ? Seats[Index] : LDFieldEscort::FPadSeat();
        UE_LOG(LogLDMatch, Display, TEXT("LD_FINAL_BOOST_PAD id=%s source=%s kind=%s pos=%s main_off_cm=%.0f side_off_cm=%.0f side_along_cm=%.0f side_cm=%.0f fork_along_cm=%.0f fwd=%.3f,%.3f,%.3f normal=%.3f,%.3f,%.3f seat_shift_cm=%.0f seat_fits=%d"),
            *Pad.Id.ToString(), bDerived ? TEXT("derived") : TEXT("authored"), Kind, *LDLog::Cm(Pad.CentreCm), Routes ? Off(Routes->Main) : -1.,
            Routes ? Off(Routes->Side) : -1., Routes && Routes->HasSide() ? LDFieldEscort::ProjectAlongCm(Routes->Side, Pad.CentreCm) : -1.,
            Routes ? Routes->SideCm : -1., ForkCm, Seat.Forward.X, Seat.Forward.Y, Seat.Forward.Z, Seat.Normal.X, Seat.Normal.Y, Seat.Normal.Z,
            Seat.ShiftCm, Seat.bFits ? 1 : 0);
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_FINAL_BOOST_PADS count=%d radius_cm=%.0f state=%s source=%s"), Chase.Pads.Num(), Chase.PadRadiusCm,
        Chase.Pads.IsEmpty() ? TEXT("off") : TEXT("on"), bDerived ? TEXT("derived") : TEXT("authored"));
}

bool ALDGameMode::StepChaseBeforeRush(const FLDGameplayWritePermit& Permit, int64 AtMs, TArray<FLDTurfBodySample>& Bodies, FString& Error)
{
    if (!DemoContent || !Combat) { Error.Reset(); return true; }
    const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
    // 画地为牢 终局联动: the carrier standing in a gate whose circle a rival's zone covers is held like a contested read.
    const FLDEmblem* Carried = TurfRush.GetEmblems().FindByPredicate([](const FLDEmblem& Row) { return Row.IsCarried(); });
    FGuid Reader;
    TArray<FLDZoneChannelHolds::FClaim> Claims;
    if (Carried)
    {
        const FLDTurfBodySample* Body = Bodies.FindByPredicate([Carried](const FLDTurfBodySample& Row) { return Row.Contender == Carried->Carrier; });
        // A running read keeps its gate within the keep tolerance past the rim, as FLDTurfRush::Step does.
        const FLDTurfDelivery* Read = TurfRush.GetDeliveries().Find(Carried->Carrier);
        const FLDTurfGate* Gate = !Body ? nullptr : TurfRush.GetGates().FindByPredicate([Body, Read](const FLDTurfGate& Each)
            { return Read && !Read->bLeftGate && Each.Id == Read->Gate ? Read->KeepsOn(Each, Body->FootCm, Body->PushSerial) : Each.Contains(Body->FootCm); });
        if (Gate)
        {
            Reader = Carried->Carrier;
            TArray<TPair<FGuid, FGuid>> Zones;
            Combat->ReadZoneClaims(Gate->CentreCm, Gate->RadiusCm, AtMs, Zones);
            for (const TPair<FGuid, FGuid>& Zone : Zones) { Claims.Add({Zone.Key, Zone.Value}); }
        }
    }
    TArray<FLDZoneChannelHolds::FEdge> Edges;
    const bool bHeld = Chase.ZoneHolds.Step(Carried ? Carried->Serial : 0, Reader, Claims, AtMs, P.Milestone.ZoneChannelHoldMs,
        P.Milestone.ZoneChannelCooldownMs, Edges);
    for (const FLDZoneChannelHolds::FEdge& Edge : Edges)
    {
        const bool bStart = Edge.Kind == FLDZoneChannelHolds::EEdge::Started;
        if (bStart) { Combat->NoteZoneChannelHold(Edge.Hold.Holder); }
        UE_LOG(LogLDMatch, Display, TEXT("LD_MILESTONE_ZONE_CHANNEL state=%s holder=%s carrier=%s zone=%s emblem=%llu held_ms=%lld at_ms=%lld"),
            bStart ? TEXT("start") : TEXT("end"), *LDLog::Id(Edge.Hold.Holder), *LDLog::Id(Edge.Hold.Carrier), *LDLog::Id(Edge.Hold.Zone),
            Chase.ZoneHolds.Wave, bStart ? 0 : FMath::Min(AtMs, Edge.Hold.UntilMs) - Edge.Hold.SinceMs, AtMs);
    }
    if (bHeld)
    {
        if (FLDTurfBodySample* Body = Bodies.FindByPredicate([&Reader](const FLDTurfBodySample& Row) { return Row.Contender == Reader; }))
        {
            Body->bZoneHeld = true;
        }
    }
    // 加速带: stepping onto a pad (not standing on it) boosts once per entry: a carrier more, anyone else less.
    TArray<FVector> Pads;
    for (const FLDChaseFinal::FPad& Pad : Chase.Pads) { Pads.Add(Pad.CentreCm); }
    TArray<TPair<FGuid, FVector>> Feet;
    for (const FLDTurfBodySample& Body : Bodies) { Feet.Emplace(Body.Contender, Body.FootCm); }
    TArray<TPair<FGuid, int32>> Entered;
    LDTurfRush::StepPads(Pads, Chase.PadRadiusCm, Feet, Chase.OnPad, Entered);
    for (const TPair<FGuid, int32>& Entry : Entered)
    {
        const int32 Pad = Entry.Value;
        FLDCombatBodyRef Ref;
        FVector Foot;
        if (!ReadLivingBody(Entry.Key, Ref, Foot)) { continue; }
        const bool bCarrier = TurfRush.IsCarrying(Entry.Key);
        const int64 SpeedBp = bCarrier ? P.Chase.BoostCarrierSpeedBp : P.Chase.BoostChaserSpeedBp;
        const int32 Wards = bCarrier ? P.Chase.BoostSlowWards : 0;
        const int64 BoostMs = bCarrier ? P.Chase.BoostCarrierMs : P.Chase.BoostMs;
        if (!Combat->GrantChaseBoost(Ref, SpeedBp, BoostMs, Wards, Permit, Error)) { return false; }
        UE_LOG(LogLDMatch, Display, TEXT("LD_FINAL_BOOST pad=%s contender=%s carrier=%d speed_bp=%lld slow_wards=%d boost_ms=%lld until_ms=%lld"),
            *Chase.Pads[Pad].Id.ToString(), *LDLog::Id(Entry.Key), bCarrier ? 1 : 0, SpeedBp, Wards, BoostMs, AtMs + BoostMs);
    }
    Error.Reset();
    return true;
}

void ALDGameMode::StepChaseAfterRush(int64 AtMs, bool& bInOutChanged)
{
    if (!DemoContent) { return; }
    const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
    const FLDCarrierLocator Locator = ChaseLocator();
    const FLDCarrierHeatParams Params = ChaseHeatParams();
    // Emblems no longer carried (or gone) drop their watch and ping.
    for (auto It = Chase.Heats.CreateIterator(); It; ++It)
    {
        const uint64 Serial = It.Key();
        const FLDEmblem* Row = TurfRush.GetEmblems().FindByPredicate([Serial](const FLDEmblem& Each) { return Each.Serial == Serial; });
        if (!Row || !Row->IsCarried())
        {
            Chase.PathSampledAtMs.Remove(Serial);
            Chase.PathBlind.Remove(Serial);
            if (It.Value().bOverheated)
            {
                UE_LOG(LogLDMatch, Display, TEXT("LD_OVERHEAT scope=final state=off reason=carry_end carrier=%s emblem=%llu at_ms=%lld"),
                    *LDLog::Id(It.Value().Carrier), Serial, AtMs);
            }
            It.RemoveCurrent();
        }
    }
    for (auto It = Chase.Pings.CreateIterator(); It; ++It)
    {
        const uint64 Serial = It.Key();
        if (!TurfRush.GetEmblems().ContainsByPredicate([Serial](const FLDEmblem& Each) { return Each.Serial == Serial && Each.IsCarried(); }))
        {
            It.RemoveCurrent();
            bInOutChanged = true;
        }
    }
    LDTurfRush::RecordTrails(CarrierTrails, TurfRush.GetEmblems(), [this](const FGuid& Id) { return TurfLastFoot.FindRef(Id); }, AtMs,
        Locator.TrailMs());
    TMap<uint64, FVector> Markers;
    for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
    {
        if (!Emblem.IsCarried()) { continue; }
        const FVector Foot = TurfLastFoot.FindRef(Emblem.Carrier);
        // 8 秒不推进过热: the walk to the nearest gate, sampled on a budget; hard control pauses the stall clock.
        FLDCarrierHeat& Heat = Chase.Heats.FindOrAdd(Emblem.Serial);
        Heat.Track(Emblem.Carrier, Emblem.Serial, AtMs);
        const int64 Dt = FMath::Max<int64>(0, AtMs - Heat.LastAtMs);
        if (Heat.bOverheated && Dt > 0 && P.Chase.OverheatLifeBurnBp > 10000)
        {
            TurfRush.BurnLife(Emblem.Carrier, Dt * (P.Chase.OverheatLifeBurnBp - 10000) / 10000, AtMs);
        }
        double PathCm = -1., SideLeftCm = -1.;
        bool& bBlind = Chase.PathBlind.FindOrAdd(Emblem.Serial);
        int64& SampledAt = Chase.PathSampledAtMs.FindOrAdd(Emblem.Serial);
        if (AtMs - SampledAt >= LDGameModeChaseDetail::PathSampleMs)
        {
            SampledAt = AtMs;
            double Nearest = -1.;
            const TArray<FLDTurfGate>& Gates = TurfRush.GetGates();
            for (int32 Index = 0; Index < Gates.Num(); ++Index)
            {
                const FVector Gate(Gates[Index].CentreCm.X, Gates[Index].CentreCm.Y, GateFloorZ.IsValidIndex(Index) ? GateFloorZ[Index] : Foot.Z);
                const double Walk = ChaseWalkCm(Foot, Gate);
                if (Walk >= 0. && (Nearest < 0. || Walk < Nearest)) { Nearest = Walk; }
            }
            PathCm = Nearest;
            // A walk that cannot be measured never counts as standing still.
            bBlind = Nearest < 0.;
            SideLeftCm = ChaseSideLeftCm(Foot);
        }
        const bool bHard = bBlind || (Combat && Combat->IsHardControlled(Emblem.Carrier, AtMs));
        const FLDCarrierHeat::EChange Change = Heat.Step(Params, AtMs, PathCm, bHard, SideLeftCm);
        if (Change != FLDCarrierHeat::EChange::None)
        {
            bInOutChanged = true;
            const double SideOffCm = ChaseSideOffCm(Foot);
            UE_LOG(LogLDMatch, Display, TEXT("LD_OVERHEAT scope=final state=%s carrier=%s emblem=%llu path_cm=%.0f best_cm=%.0f side_left_cm=%.0f side_off_cm=%.0f on_side=%d stall_ms=%lld expire_ms=%lld at_ms=%lld"),
                Change == FLDCarrierHeat::EChange::Overheated ? TEXT("on") : TEXT("off"), *LDLog::Id(Emblem.Carrier), Emblem.Serial,
                Heat.LastPathCm, Heat.BestCm, ChaseSideLeftCm(Foot), SideOffCm, ChaseOnSideRoute(Foot) ? 1 : 0, Heat.StallMs, Emblem.ExpireAtMs, AtMs);
        }
        // 声呐脉冲: the public marker, live while he reads at a gate or overheats.
        const bool bReading = TurfRush.GetDeliveries().Contains(Emblem.Carrier);
        const bool bLive = bReading || Heat.bOverheated;
        const bool bGhost = P.Milestone.GhostDelayMs > 0 && Combat
            && Combat->MilestoneTierOf(Emblem.Carrier, ELDMilestoneStat::Agility) >= LDMilestones::TopTier;
        FLDCarrierPing& Ping = Chase.Pings.FindOrAdd(Emblem.Serial);
        const bool bWasLive = Ping.bLive && Ping.Carrier == Emblem.Carrier;
        const LDTurfRush::FEmblemTrail* Trail = CarrierTrails.Find(Emblem.Serial);
        bool bPulsed = false;
        bInOutChanged |= Ping.Advance(Locator, Emblem.Carrier, AtMs, bLive, Trail ? &Trail->Feet : nullptr, Foot, bGhost, bPulsed);
        if (bPulsed)
        {
            UE_LOG(LogLDMatch, Display, TEXT("LD_SONAR_PULSE scope=final carrier=%s emblem=%llu marker=%s foot=%s delay_ms=%lld live=%d next_ms=%lld at_ms=%lld"),
                *LDLog::Id(Emblem.Carrier), Emblem.Serial, *LDLog::Cm(Ping.MarkerCm), *LDLog::Cm(Foot),
                bLive ? 0 : bGhost ? Locator.GhostDelayMs : Locator.DelayMs, bLive ? 1 : 0, Ping.NextPulseAtMs, AtMs);
        }
        if (bLive != bWasLive)
        {
            UE_LOG(LogLDMatch, Display, TEXT("LD_CARRIER_LIVE scope=final state=%s reason=%s carrier=%s emblem=%llu at_ms=%lld"),
                bLive ? TEXT("on") : TEXT("off"), bReading ? TEXT("read") : Heat.bOverheated ? TEXT("overheat") : TEXT("none"),
                *LDLog::Id(Emblem.Carrier), Emblem.Serial, AtMs);
        }
        Markers.Add(Emblem.Serial, Ping.MarkerCm);
    }
    TurfMarkerCm = MoveTemp(Markers);
    TurfMarkerAtMs = AtMs;
}

void ALDGameMode::StepEscortHeat(int64 AtMs)
{
    const FLDEmblem* Box = Escort.Box();
    if (!DemoContent || !Escort.IsRunning() || !Box || !Box->IsCarried())
    {
        if (Escort.Heat.bOverheated)
        {
            UE_LOG(LogLDWorld, Display, TEXT("LD_OVERHEAT scope=escort state=off reason=carry_end carrier=%s at_ms=%lld"),
                *LDLog::Id(Escort.Heat.Carrier), AtMs);
        }
        Escort.Heat.Track(FGuid(), 0, AtMs);
        return;
    }
    const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
    FLDCarrierHeat& Heat = Escort.Heat;
    const FGuid Carrier = Box->Carrier;
    Heat.Track(Carrier, Box->Serial, AtMs);
    const int64 Dt = FMath::Max<int64>(0, AtMs - Heat.LastAtMs);
    if (Heat.bOverheated && Dt > 0 && P.Chase.OverheatLifeBurnBp > 10000)
    {
        Escort.Rush.BurnLife(Carrier, Dt * (P.Chase.OverheatLifeBurnBp - 10000) / 10000, AtMs);
    }
    double PathCm = -1.;
    bool& bBlind = bEscortPathBlind;
    const FVector Foot = TurfLastFoot.FindRef(Carrier);
    if (AtMs - EscortPathSampledAtMs >= LDGameModeChaseDetail::PathSampleMs)
    {
        EscortPathSampledAtMs = AtMs;
        const FLDObjectiveView* Row = Objective.EscortView();
        const TArray<FLDTurfGate>& Gates = Escort.Rush.GetGates();
        const FVector Dock = Row ? Row->CentreCm : Gates.IsEmpty() ? Foot : FVector(Gates[0].CentreCm.X, Gates[0].CentreCm.Y, Foot.Z);
        PathCm = ChaseWalkCm(Foot, Dock);
        bBlind = PathCm < 0.;
    }
    const bool bHard = bBlind || (Combat && Combat->IsHardControlled(Carrier, AtMs));
    const FLDCarrierHeat::EChange Change = Heat.Step(ChaseHeatParams(), AtMs, PathCm, bHard);
    if (Change != FLDCarrierHeat::EChange::None)
    {
        bPublicMatchDirty = true;
        UE_LOG(LogLDWorld, Display, TEXT("LD_OVERHEAT scope=escort state=%s carrier=%s box=%llu path_cm=%.0f best_cm=%.0f stall_ms=%lld at_ms=%lld"),
            Change == FLDCarrierHeat::EChange::Overheated ? TEXT("on") : TEXT("off"), *LDLog::Id(Carrier), Box->Serial, Heat.LastPathCm,
            Heat.BestCm, Heat.StallMs, AtMs);
    }
}

bool ALDGameMode::IsCarrierOverheated(const FGuid& Contender) const
{
    if (!Contender.IsValid()) { return false; }
    if (const FLDEmblem* Carried = TurfRush.IsActive() ? TurfRush.FindCarried(Contender) : nullptr)
    {
        const FLDCarrierHeat* Heat = Chase.Heats.Find(Carried->Serial);
        if (Heat && Heat->Carrier == Contender && Heat->bOverheated) { return true; }
    }
    return Escort.IsCarrying(Contender) && Escort.Heat.Carrier == Contender && Escort.Heat.bOverheated;
}

int64 ALDGameMode::NextChaseDueMs() const
{
    int64 Due = Chase.ZoneHolds.NextDueMs();
    for (const auto& Pair : Chase.Pings)
    {
        if (Pair.Value.Carrier.IsValid() && Pair.Value.NextPulseAtMs > AuthorityNowMs) { Due = FMath::Min(Due, Pair.Value.NextPulseAtMs); }
    }
    return Due;
}
