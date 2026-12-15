#include "World/LDFieldEscort.h"
#include "World/LDFieldPacing.h"

namespace LDFieldEscortDetail
{
double DistanceToPolyline(const FVector2D& Point, TConstArrayView<FVector> Line)
{
    if (Line.Num() == 1) { return FVector2D::Distance(Point, FVector2D(Line[0])); }
    double Best = MAX_dbl;
    for (int32 Index = 0; Index + 1 < Line.Num(); ++Index)
    {
        const FVector2D A(Line[Index]), B(Line[Index + 1]);
        const FVector2D Segment = B - A;
        const double LengthSq = Segment.SizeSquared();
        const double Along = LengthSq > UE_DOUBLE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(Point - A, Segment) / LengthSq, 0., 1.) : 0.;
        Best = FMath::Min(Best, FVector2D::Distance(Point, A + Segment * Along));
    }
    return Best;
}
}

bool LDFieldEscort::Qualifies(const FDock& Dock, double MinCm, double MaxCm)
{
    return Dock.PathCm >= MinCm && Dock.PathCm <= MaxCm && Dock.bClear && Dock.bTwoRoutes;
}

int32 LDFieldEscort::PickDock(TConstArrayView<FDock> Docks, double MinCm, double MaxCm, uint64 Seed, bool& bOutFallback)
{
    bOutFallback = false;
    TArray<int32> Qualified;
    for (int32 Index = 0; Index < Docks.Num(); ++Index)
    {
        if (Qualifies(Docks[Index], MinCm, MaxCm)) { Qualified.Add(Index); }
    }
    // The draw is over the ids' lexical order, so the candidates' order never changes the dock.
    Qualified.Sort([&Docks](int32 A, int32 B) { return Docks[A].Id.LexicalLess(Docks[B].Id); });
    if (!Qualified.IsEmpty()) { return Qualified[LDFieldPacing::Draw(Seed, 0xE5C0, Qualified.Num())]; }
    int32 Best = INDEX_NONE;
    double BestMiss = MAX_dbl;
    for (int32 Index = 0; Index < Docks.Num(); ++Index)
    {
        if (Docks[Index].PathCm < 0.) { continue; }
        const double Miss = Docks[Index].PathCm < MinCm ? MinCm - Docks[Index].PathCm : FMath::Max(0., Docks[Index].PathCm - MaxCm);
        if (Best == INDEX_NONE || Miss < BestMiss || (Miss == BestMiss && Docks[Index].Id.LexicalLess(Docks[Best].Id)))
        {
            Best = Index;
            BestMiss = Miss;
        }
    }
    bOutFallback = Best != INDEX_NONE;
    return Best;
}

bool LDFieldEscort::RoutesSeparated(TConstArrayView<FVector> First, TConstArrayView<FVector> Second, double SeparationCm,
    double EndExemptCm)
{
    if (First.IsEmpty() || Second.Num() < 2 || !(SeparationCm > 0.)) { return false; }
    const FVector2D Start(Second[0]), Finish(Second.Last());
    const double Step = SeparationCm / 4.;
    bool bApart = false;
    for (int32 Index = 0; Index + 1 < Second.Num(); ++Index)
    {
        const FVector2D A(Second[Index]), B(Second[Index + 1]);
        const double Length = FVector2D::Distance(A, B);
        const int32 Samples = FMath::Max(1, FMath::CeilToInt32(Length / Step));
        for (int32 Sample = 0; Sample <= Samples; ++Sample)
        {
            const FVector2D Point = FMath::Lerp(A, B, double(Sample) / double(Samples));
            if (FVector2D::Distance(Point, Start) <= EndExemptCm || FVector2D::Distance(Point, Finish) <= EndExemptCm) { continue; }
            if (LDFieldEscortDetail::DistanceToPolyline(Point, First) < SeparationCm) { return false; }
            bApart = true;
        }
    }
    // A second route wholly inside the end exemptions shares the first's street.
    return bApart;
}

void LDFieldEscort::DetourAims(TConstArrayView<FVector> Route, double SeparationCm, TArray<FVector>& Out)
{
    Out.Reset();
    if (Route.Num() < 2 || !(SeparationCm > 0.)) { return; }
    double Total = 0.;
    for (int32 Index = 0; Index + 1 < Route.Num(); ++Index) { Total += FVector::Dist2D(Route[Index], Route[Index + 1]); }
    // The route's midpoint by walked length.
    FVector Middle = Route[0];
    double Walked = 0.;
    for (int32 Index = 0; Index + 1 < Route.Num(); ++Index)
    {
        const double Length = FVector::Dist2D(Route[Index], Route[Index + 1]);
        if (Walked + Length >= Total / 2. && Length > 0.)
        {
            Middle = FMath::Lerp(Route[Index], Route[Index + 1], (Total / 2. - Walked) / Length);
            break;
        }
        Walked += Length;
    }
    const FVector Along = (Route.Last() - Route[0]).GetSafeNormal2D();
    if (Along.IsNearlyZero()) { return; }
    const FVector Side(-Along.Y, Along.X, 0.);
    for (const double Scale : {2., 3., 5.})
    {
        for (const double Sign : {1., -1.}) { Out.Add(Middle + Side * (Sign * Scale * SeparationCm)); }
    }
}

double LDFieldEscort::PolylineCm(TConstArrayView<FVector> Points)
{
    double Total = 0.;
    for (int32 Index = 0; Index + 1 < Points.Num(); ++Index) { Total += FVector::Dist(Points[Index], Points[Index + 1]); }
    return Total;
}

bool LDFieldEscort::ExtractRoutes(TFunctionRef<bool(const FVector&, const FVector&, TArray<FVector>&)> Walk,
    TFunctionRef<bool(const FVector&, FVector&)> Ground, const FVector& From, const FVector& To, double SeparationCm,
    double EndExemptCm, FRoutePair& Out)
{
    Out = FRoutePair();
    if (!Walk(From, To, Out.Main) || Out.Main.IsEmpty()) { Out.Main.Reset(); return false; }
    Out.MainCm = PolylineCm(Out.Main);
    TArray<FVector> Aims;
    DetourAims(Out.Main, SeparationCm, Aims);
    for (const FVector& Aim : Aims)
    {
        FVector Via;
        TArray<FVector> First, Second;
        if (!Ground(Aim, Via) || !Walk(From, Via, First) || !Walk(Via, To, Second) || First.IsEmpty() || Second.IsEmpty()) { continue; }
        TArray<FVector> Alternative = First;
        Alternative.Append(Second.GetData() + (Second[0].Equals(First.Last(), 1.) ? 1 : 0), Second.Num() - (Second[0].Equals(First.Last(), 1.) ? 1 : 0));
        if (!RoutesSeparated(Out.Main, Alternative, SeparationCm, EndExemptCm)) { continue; }
        Out.Side = MoveTemp(Alternative);
        Out.SideCm = PolylineCm(Out.Side);
        break;
    }
    return true;
}

bool FLDEscortState::Open(const FLDTurfRushParams& Base, int64 LifeMs, const FLDTurfGate& Dock, const FVector& OriginCm, int64 AtMs,
    TArray<FLDTurfEvent>& Out, FString& Error)
{
    Reset();
    FLDTurfRushParams Params = Base;
    Params.WinScore = 1;
    Params.LifeMs = LifeMs;
    if (!Rush.Begin(Params, {Dock}, Error)) { return false; }
    Rush.Place(OriginCm, AtMs, Out);
    bOut = true;
    LastBoxCm = OriginCm;
    MarkerCm = OriginCm;
    Error.Reset();
    return true;
}

bool FLDEscortState::Step(int64 AtMs, const TArray<FLDTurfBodySample>& Bodies, TFunctionRef<FVector(const FGuid&)> LastFootOf,
    TArray<FLDTurfEvent>& Out, FString& Error)
{
    if (!IsRunning()) { Error.Reset(); return true; }
    if (const FLDEmblem* Carried = Box(); Carried && Carried->IsCarried()
        && !Bodies.ContainsByPredicate([Carried](const FLDTurfBodySample& Body) { return Body.Contender == Carried->Carrier && Body.bAlive; }))
    {
        // A carrier who died or left since the last boundary drops the box where he was last alive.
        const FGuid Carrier = Carried->Carrier;
        Rush.Drop(Carrier, LastFootOf(Carrier), AtMs, Out);
    }
    TArray<FGuid> Reached;
    const int32 Before = Out.Num();
    if (!Rush.Step(AtMs, Bodies, Out, Reached, Error)) { return false; }
    for (int32 Index = Before; Index < Out.Num(); ++Index)
    {
        if (Out[Index].Kind == ELDTurfEventKind::Expired) { End = EEnd::Expired; }
    }
    if (!Reached.IsEmpty())
    {
        End = EEnd::Delivered;
        Winner = Reached[0];
        if (const FLDTurfEvent* Delivered = Out.FindByPredicate([](const FLDTurfEvent& Event) { return Event.Kind == ELDTurfEventKind::Delivered; }))
        {
            LastBoxCm = Delivered->PositionCm;
        }
    }
    if (const FLDEmblem* Lying = Box(); Lying && !Lying->IsCarried()) { LastBoxCm = Lying->PositionCm; }
    Error.Reset();
    return true;
}

bool FLDEscortState::RefreshMarker(const FLDCarrierLocator& Locator, int64 AtMs, TFunctionRef<FVector(const FGuid&)> FootOf,
    TFunctionRef<bool(const FGuid&)> Ghosted, bool& bOutPulsed)
{
    bOutPulsed = false;
    LDTurfRush::RecordTrails(Trails, Rush.GetEmblems(), FootOf, AtMs, Locator.TrailMs());
    const FLDEmblem* Carried = Box();
    if (!Carried || !Carried->IsCarried())
    {
        const bool bChanged = Ping.Carrier.IsValid() || !MarkerCm.Equals(LastBoxCm);
        Ping.Advance(Locator, FGuid(), AtMs, false, nullptr, LastBoxCm, false, bOutPulsed);
        Heat.Track(FGuid(), 0, AtMs);
        MarkerCm = LastBoxCm;
        return bChanged;
    }
    const bool bLive = Rush.GetDeliveries().Contains(Carried->Carrier) || Heat.bOverheated;
    const LDTurfRush::FEmblemTrail* Trail = Trails.Find(Carried->Serial);
    const bool bChanged = Ping.Advance(Locator, Carried->Carrier, AtMs, bLive, Trail ? &Trail->Feet : nullptr, FootOf(Carried->Carrier),
        Ghosted(Carried->Carrier), bOutPulsed);
    MarkerCm = Ping.MarkerCm;
    return bChanged;
}

void FLDEscortState::WriteView(FLDObjectiveView& Row) const
{
    const FLDEmblem* Carried = Box();
    Row.Carrier = Carried ? Carried->Carrier : FGuid();
    Row.BoxCm = Carried && Carried->IsCarried() ? MarkerCm : LastBoxCm;
    Row.BoxExpireAtMs = Carried ? Carried->ExpireAtMs : 0;
    const FLDTurfDelivery* Read = Carried && Carried->IsCarried() ? Rush.GetDeliveries().Find(Carried->Carrier) : nullptr;
    Row.DeliverDueAtMs = Read && !Read->bHeld ? Read->DueAtMs : 0;
    Row.DeliverKeptMs = Read && Read->bHeld ? Read->KeptMs : 0;
    Row.bDeliverHeld = Read && Read->bHeld;
    Row.bContested = Row.bDeliverHeld;
    Row.Ping = FLDCarrierPingView();
    if (Carried && Carried->IsCarried())
    {
        Row.Ping.PulseAtMs = Ping.PulseAtMs;
        Row.Ping.NextPulseAtMs = Ping.NextPulseAtMs;
        Row.Ping.bLive = Ping.bLive;
        Row.Ping.bOverheated = Heat.bOverheated;
    }
    if (End == EEnd::Delivered)
    {
        Row.Phase = ELDObjectivePhase::Won;
        Row.Winner = Winner;
        Row.Carrier.Invalidate();
    }
    else if (End == EEnd::Expired)
    {
        Row.Phase = ELDObjectivePhase::Expired;
        Row.Carrier.Invalidate();
    }
}
