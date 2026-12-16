#include "World/LDFieldEscort.h"
#include "World/LDFieldPacing.h"
#include "Algo/Reverse.h"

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

bool LDFieldEscort::PushDockCentre(const FVector& LockerCm, double DockRadiusCm, double CoreClearCm, double PushMinCm, double PushMaxCm,
    double PushStepCm, TFunctionRef<bool(const FVector2D&, double, FVector&)> Clear, FVector& OutCentreCm, double& OutPushCm)
{
    OutPushCm = 0.;
    const FVector2D Locker(LockerCm);
    FVector Foot;
    if (Clear(Locker, DockRadiusCm, Foot))
    {
        OutCentreCm = Foot;
        return true;
    }
    if (!(PushStepCm > 0.) || !(PushMinCm > 0.) || PushMaxCm < PushMinCm) { return false; }
    // The open street: the sum of the probe directions that stand on ground at the dock's edge, minus those that do not.
    constexpr int32 Directions = 16;
    TArray<FVector2D> Dirs;
    FVector2D Open = FVector2D::ZeroVector;
    for (int32 Index = 0; Index < Directions; ++Index)
    {
        const double Angle = UE_DOUBLE_TWO_PI * double(Index) / double(Directions);
        const FVector2D Dir(FMath::Cos(Angle), FMath::Sin(Angle));
        Dirs.Add(Dir);
        FVector Probe;
        Open += Clear(Locker + Dir * DockRadiusCm, 0., Probe) ? Dir : -Dir;
    }
    const FVector2D Street = Open.GetSafeNormal();
    TArray<int32> Order;
    for (int32 Index = 0; Index < Directions; ++Index) { Order.Add(Index); }
    if (!Street.IsNearlyZero())
    {
        Order.StableSort([&Dirs, &Street](int32 A, int32 B) { return FVector2D::DotProduct(Dirs[A], Street) > FVector2D::DotProduct(Dirs[B], Street) + 1e-9; });
    }
    for (double Push = PushMinCm; Push <= FMath::Min(PushMaxCm, DockRadiusCm) + UE_DOUBLE_KINDA_SMALL_NUMBER; Push += PushStepCm)
    {
        for (const int32 Index : Order)
        {
            if (!Clear(Locker + Dirs[Index] * Push, CoreClearCm, Foot)) { continue; }
            OutCentreCm = Foot;
            OutPushCm = Push;
            return true;
        }
    }
    return false;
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

double LDFieldEscort::DistanceToPolylineCm(const FVector& Point, TConstArrayView<FVector> Line)
{
    return Line.IsEmpty() ? MAX_dbl : LDFieldEscortDetail::DistanceToPolyline(FVector2D(Point), Line);
}

double LDFieldEscort::Length2DCm(TConstArrayView<FVector> Line)
{
    double Total = 0.;
    for (int32 Index = 0; Index + 1 < Line.Num(); ++Index) { Total += FVector::Dist2D(Line[Index], Line[Index + 1]); }
    return Total;
}

double LDFieldEscort::ProjectAlongCm(TConstArrayView<FVector> Line, const FVector& Point, double* OutOffCm)
{
    double BestAlong = 0., BestOff = Line.IsEmpty() ? MAX_dbl : FVector::Dist2D(Point, Line[0]);
    double Walked = 0.;
    const FVector2D At(Point);
    for (int32 Index = 0; Index + 1 < Line.Num(); ++Index)
    {
        const FVector2D A(Line[Index]), B(Line[Index + 1]);
        const FVector2D Segment = B - A;
        const double Length = Segment.Size();
        const double T = Length > UE_DOUBLE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(At - A, Segment) / (Length * Length), 0., 1.) : 0.;
        const double Off = FVector2D::Distance(At, A + Segment * T);
        if (Off < BestOff)
        {
            BestOff = Off;
            BestAlong = Walked + T * Length;
        }
        Walked += Length;
    }
    if (OutOffCm) { *OutOffCm = BestOff; }
    return BestAlong;
}

FVector LDFieldEscort::PointAlong(TConstArrayView<FVector> Line, double AlongCm)
{
    if (Line.IsEmpty()) { return FVector::ZeroVector; }
    double Walked = 0.;
    for (int32 Index = 0; Index + 1 < Line.Num(); ++Index)
    {
        const double Length = FVector::Dist2D(Line[Index], Line[Index + 1]);
        if (Walked + Length >= AlongCm && Length > 0.)
        {
            return FMath::Lerp(Line[Index], Line[Index + 1], FMath::Clamp((AlongCm - Walked) / Length, 0., 1.));
        }
        Walked += Length;
    }
    return AlongCm <= 0. ? Line[0] : Line.Last();
}

bool LDFieldEscort::ForkAlongCm(TConstArrayView<FVector> Side, TConstArrayView<FVector> Main, double OnCm, double& OutForkCm)
{
    OutForkCm = 0.;
    if (Side.Num() < 2 || Main.IsEmpty() || !(OnCm > 0.)) { return false; }
    const double Step = FMath::Max(OnCm / 4., 1.);
    const double Total = Length2DCm(Side);
    double LastOn = 0.;
    for (double Along = 0.; Along <= Total + UE_DOUBLE_KINDA_SMALL_NUMBER; Along += Step)
    {
        const double Off = DistanceToPolylineCm(PointAlong(Side, Along), Main);
        if (Off <= OnCm / 4.) { LastOn = Along; }
        if (Off > OnCm)
        {
            OutForkCm = LastOn;
            return true;
        }
    }
    return false;
}

bool LDFieldEscort::DeriveBoostPad(const FRoutePair& Routes, double PadRadiusCm, TFunctionRef<bool(const FVector&, FVector&)> Ground,
    FVector& OutPadCm, double StartClearCm, double EndClearCm)
{
    double Fork = 0.;
    if (!Routes.HasSide() || !Routes.HasMain() || !ForkAlongCm(Routes.Side, Routes.Main, PadRadiusCm, Fork)) { return false; }
    const double Step = FMath::Max(PadRadiusCm / 4., 1.);
    const double Total = Length2DCm(Routes.Side);
    for (double Along = Fork + PadRadiusCm; Along <= Total; Along += Step)
    {
        const FVector Aim = PointAlong(Routes.Side, Along);
        if (DistanceToPolylineCm(Aim, Routes.Main) <= PadRadiusCm || FVector::Dist2D(Aim, Routes.Side[0]) <= StartClearCm
            || FVector::Dist2D(Aim, Routes.Side.Last()) <= EndClearCm) { continue; }
        FVector Foot;
        if (!Ground(Aim, Foot) || FMath::Abs(Foot.Z - Aim.Z) > GroundToleranceCm || DistanceToPolylineCm(Foot, Routes.Main) <= PadRadiusCm)
        {
            continue;
        }
        OutPadCm = Foot;
        return true;
    }
    return false;
}

bool LDFieldEscort::DeriveStraightPad(const FRoutePair& Routes, double PadRadiusCm, TFunctionRef<bool(const FVector&, FVector&)> Ground,
    TConstArrayView<FVector> Kept, FVector& OutPadCm, double StartClearCm, double EndClearCm)
{
    double Fork = 0.;
    if (!Routes.HasSide() || !Routes.HasMain() || !ForkAlongCm(Routes.Side, Routes.Main, PadRadiusCm, Fork)) { return false; }
    const double Step = FMath::Max(PadRadiusCm / 4., 1.);
    const double Total = Length2DCm(Routes.Side);
    double Rejoin = Fork;
    for (double Along = Fork; Along <= Total; Along += Step)
    {
        if (DistanceToPolylineCm(PointAlong(Routes.Side, Along), Routes.Main) > PadRadiusCm) { Rejoin = Along; }
    }
    const double Reach = 2. * PadRadiusCm;
    const double Middle = (Fork + Rejoin) / 2., Span = (Rejoin - Fork) / 2. - Reach;
    for (double Offset = 0.; Offset <= Span; Offset += Step)
    {
        for (const double Sign : {1., -1.})
        {
            if (Offset == 0. && Sign < 0.) { continue; }
            const double Along = Middle + Sign * Offset;
            const FVector Aim = PointAlong(Routes.Side, Along);
            const FVector Before = PointAlong(Routes.Side, Along - Reach), After = PointAlong(Routes.Side, Along + Reach);
            const bool bStraight = FVector::Dist2D(Before, After) >= 2. * Reach - PadRadiusCm / 4.
                && FMath::PointDistToSegment(FVector(Aim.X, Aim.Y, 0.), FVector(Before.X, Before.Y, 0.), FVector(After.X, After.Y, 0.)) <= PadRadiusCm / 4.;
            if (!bStraight || DistanceToPolylineCm(Aim, Routes.Main) <= PadRadiusCm || FVector::Dist2D(Aim, Routes.Side[0]) <= StartClearCm
                || FVector::Dist2D(Aim, Routes.Side.Last()) <= EndClearCm
                || Kept.ContainsByPredicate([&Aim, Reach](const FVector& Pad) { return FVector::Dist2D(Pad, Aim) <= Reach; })) { continue; }
            FVector Foot;
            if (!Ground(Aim, Foot) || FMath::Abs(Foot.Z - Aim.Z) > GroundToleranceCm || DistanceToPolylineCm(Foot, Routes.Main) <= PadRadiusCm)
            {
                continue;
            }
            OutPadCm = Foot;
            return true;
        }
    }
    return false;
}

bool LDFieldEscort::PlanBoostPads(TConstArrayView<FVector> Authored, TConstArrayView<FRoutePair> Routes, double PadRadiusCm,
    TFunctionRef<bool(const FVector&, FVector&)> Ground, TArray<FVector>& Out, double StartClearCm, double EndClearCm, double TwinDetourCm,
    TArray<uint8>* OutKinds)
{
    Out = TArray<FVector>(Authored.GetData(), Authored.Num());
    if (OutKinds) { OutKinds->Reset(); }
    if (!Authored.IsEmpty() || !(PadRadiusCm > 0.)) { return false; }
    const auto Keep = [&](const FVector& Pad, uint8 Kind)
    {
        if (Out.ContainsByPredicate([&Pad, PadRadiusCm](const FVector& Kept) { return FVector::Dist2D(Kept, Pad) <= 2. * PadRadiusCm; })) { return; }
        Out.Add(Pad);
        if (OutKinds) { OutKinds->Add(Kind); }
    };
    for (const FRoutePair& Pair : Routes)
    {
        FVector Pad;
        if (!DeriveBoostPad(Pair, PadRadiusCm, Ground, Pad, StartClearCm, EndClearCm)) { continue; }
        Keep(Pad, 0);
        if (TwinDetourCm > 0. && Pair.SideCm - Pair.MainCm > TwinDetourCm
            && DeriveStraightPad(Pair, PadRadiusCm, Ground, Out, Pad, StartClearCm, EndClearCm))
        {
            Keep(Pad, 1);
        }
    }
    return true;
}

FIntPoint LDFieldEscort::FRouteGrid::CellOf(const FVector2D& At)
{
    return FIntPoint(FMath::FloorToInt32(At.X / CellCm), FMath::FloorToInt32(At.Y / CellCm));
}

FVector2D LDFieldEscort::FRouteGrid::Centre(const FIntPoint& Cell)
{
    return FVector2D((Cell.X + .5) * CellCm, (Cell.Y + .5) * CellCm);
}

void LDFieldEscort::FRouteGrid::Add(TConstArrayView<FVector> Polygon)
{
    if (Polygon.Num() < 3) { return; }
    FBox2D Box(ForceInit);
    for (const FVector& Vertex : Polygon) { Box += FVector2D(Vertex); }
    const FIntPoint Min = CellOf(Box.Min), Max = CellOf(Box.Max);
    for (int32 X = Min.X; X <= Max.X; ++X)
    {
        for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
        {
            const FVector At(Centre(FIntPoint(X, Y)), 0.);
            for (int32 K = 1; K + 1 < Polygon.Num(); ++K)
            {
                const FVector Bary = FMath::GetBaryCentric2D(At, FVector(FVector2D(Polygon[0]), 0.), FVector(FVector2D(Polygon[K]), 0.),
                    FVector(FVector2D(Polygon[K + 1]), 0.));
                if (Bary.GetMin() < -1e-4) { continue; }
                Heights.FindOrAdd(FIntPoint(X, Y)).Add(Bary.X * Polygon[0].Z + Bary.Y * Polygon[K].Z + Bary.Z * Polygon[K + 1].Z);
                break;
            }
        }
    }
}

bool LDFieldEscort::FRouteGrid::Snap(const FVector& At, FIntPoint& OutCell, int32& OutLayer) const
{
    const FIntPoint Home = CellOf(FVector2D(At));
    for (int32 Ring = 0; Ring < 8; ++Ring)
    {
        for (int32 DX = -Ring; DX <= Ring; ++DX)
        {
            for (int32 DY = -Ring; DY <= Ring; ++DY)
            {
                if (FMath::Max(FMath::Abs(DX), FMath::Abs(DY)) != Ring) { continue; }
                const TArray<double>* Zs = Heights.Find(Home + FIntPoint(DX, DY));
                if (!Zs) { continue; }
                OutCell = Home + FIntPoint(DX, DY);
                OutLayer = 0;
                for (int32 Layer = 1; Layer < Zs->Num(); ++Layer)
                {
                    if (FMath::Abs((*Zs)[Layer] - At.Z) < FMath::Abs((*Zs)[OutLayer] - At.Z)) { OutLayer = Layer; }
                }
                return true;
            }
        }
    }
    return false;
}

bool LDFieldEscort::FRouteGrid::Search(const FIntPoint& FromCell, int32 FromLayer, const FIntPoint& ToCell, int32 ToLayer,
    const TSet<FIntPoint>& Blocked, TArray<TPair<FIntPoint, int32>>& OutPath) const
{
    struct FOpen
    {
        double Cost;
        FIntPoint Cell;
        int32 Layer;
        bool operator<(const FOpen& Other) const { return Cost < Other.Cost; }
    };
    const auto Key = [](const FIntPoint& Cell, int32 Layer) { return (int64(Cell.X) << 36) ^ (int64(uint32(Cell.Y)) << 4) ^ Layer; };
    TMap<int64, double> Best;
    TMap<int64, TPair<FIntPoint, int32>> Previous;
    TArray<FOpen> Open;
    Best.Add(Key(FromCell, FromLayer), 0.);
    Open.HeapPush({0., FromCell, FromLayer});
    static const FIntPoint Steps[8] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    while (!Open.IsEmpty())
    {
        FOpen At;
        Open.HeapPop(At, EAllowShrinking::No);
        if (At.Cost > Best.FindRef(Key(At.Cell, At.Layer))) { continue; }
        if (At.Cell == ToCell && At.Layer == ToLayer)
        {
            OutPath.Reset();
            TPair<FIntPoint, int32> Walk(At.Cell, At.Layer);
            OutPath.Add(Walk);
            while (const TPair<FIntPoint, int32>* Back = Previous.Find(Key(Walk.Key, Walk.Value)))
            {
                Walk = *Back;
                OutPath.Add(Walk);
            }
            Algo::Reverse(OutPath);
            return true;
        }
        const double Z = Heights.FindChecked(At.Cell)[At.Layer];
        for (const FIntPoint& Step : Steps)
        {
            const FIntPoint Next = At.Cell + Step;
            const TArray<double>* Zs = Heights.Find(Next);
            if (!Zs || Blocked.Contains(Next)) { continue; }
            const bool bDiagonal = Step.X != 0 && Step.Y != 0;
            if (bDiagonal && (!Heights.Contains(At.Cell + FIntPoint(Step.X, 0)) || !Heights.Contains(At.Cell + FIntPoint(0, Step.Y)))) { continue; }
            const double Length = bDiagonal ? UE_SQRT_2 : 1.;
            for (int32 Layer = 0; Layer < Zs->Num(); ++Layer)
            {
                if (FMath::Abs((*Zs)[Layer] - Z) > StepCm * Length) { continue; }
                const double Cost = At.Cost + Length;
                const int64 Id = Key(Next, Layer);
                if (const double* Old = Best.Find(Id); Old && *Old <= Cost) { continue; }
                Best.Add(Id, Cost);
                Previous.Add(Id, TPair<FIntPoint, int32>(At.Cell, At.Layer));
                Open.HeapPush({Cost, Next, Layer});
            }
        }
    }
    return false;
}

void LDFieldEscort::FRouteGrid::Routes(const FVector& A, const FVector& B, int32 MaxRoutes, double CorridorCm, double ExemptCm,
    TArray<TArray<FVector>>& Out) const
{
    Out.Reset();
    FIntPoint FromCell, ToCell;
    int32 FromLayer = 0, ToLayer = 0;
    if (!Snap(A, FromCell, FromLayer) || !Snap(B, ToCell, ToLayer)) { return; }
    TSet<FIntPoint> Blocked;
    TArray<TPair<FIntPoint, int32>> Path;
    const int32 Reach = FMath::CeilToInt32(CorridorCm / CellCm);
    while (Out.Num() < MaxRoutes && Search(FromCell, FromLayer, ToCell, ToLayer, Blocked, Path))
    {
        TArray<FVector>& Route = Out.AddDefaulted_GetRef();
        for (const TPair<FIntPoint, int32>& Step : Path)
        {
            Route.Add(FVector(Centre(Step.Key), Heights.FindChecked(Step.Key)[Step.Value]));
            for (int32 DX = -Reach; DX <= Reach; ++DX)
            {
                for (int32 DY = -Reach; DY <= Reach; ++DY)
                {
                    const FIntPoint Near = Step.Key + FIntPoint(DX, DY);
                    const FVector2D NearCm = Centre(Near);
                    if ((DX * DX + DY * DY) * CellCm * CellCm > CorridorCm * CorridorCm || FVector2D::Distance(NearCm, FVector2D(A)) <= ExemptCm
                        || FVector2D::Distance(NearCm, FVector2D(B)) <= ExemptCm) { continue; }
                    Blocked.Add(Near);
                }
            }
        }
    }
}

bool LDFieldEscort::FRouteGrid::ThroatSide(TConstArrayView<FVector> Main, double ThroatCm, double CorridorCm, double ExemptCm,
    TArray<FVector>& OutSide, double& OutForkAlongCm) const
{
    OutSide.Reset();
    OutForkAlongCm = 0.;
    const double Total = Length2DCm(Main);
    const double ThroatFrom = FMath::Max(0., Total - ThroatCm), ThroatTo = Total - ExemptCm;
    FIntPoint ToCell;
    int32 ToLayer = 0;
    if (Main.Num() < 2 || !(ThroatCm > 0.) || !(CorridorCm > 0.) || !(ThroatTo > ThroatFrom) || !Snap(Main.Last(), ToCell, ToLayer)) { return false; }
    const FVector2D A(Main[0]), B(Main.Last());
    TSet<FIntPoint> Blocked;
    const int32 Reach = FMath::CeilToInt32(CorridorCm / CellCm);
    for (double Along = ThroatFrom; Along <= ThroatTo + UE_DOUBLE_KINDA_SMALL_NUMBER; Along += CellCm * .5)
    {
        const FVector2D At(PointAlong(Main, FMath::Min(Along, ThroatTo)));
        const FIntPoint Home = CellOf(At);
        for (int32 DX = -Reach; DX <= Reach; ++DX)
        {
            for (int32 DY = -Reach; DY <= Reach; ++DY)
            {
                const FIntPoint Near = Home + FIntPoint(DX, DY);
                const FVector2D NearCm = Centre(Near);
                if (FVector2D::Distance(NearCm, At) > CorridorCm || FVector2D::Distance(NearCm, A) <= ExemptCm || FVector2D::Distance(NearCm, B) <= ExemptCm)
                {
                    continue;
                }
                Blocked.Add(Near);
            }
        }
    }
    // Every cell's walk to the gate around the closed throat, and its next step there.
    struct FOpen
    {
        double Cost;
        FIntPoint Cell;
        int32 Layer;
        bool operator<(const FOpen& Other) const { return Cost < Other.Cost; }
    };
    const auto Key = [](const FIntPoint& Cell, int32 Layer) { return (int64(Cell.X) << 36) ^ (int64(uint32(Cell.Y)) << 4) ^ Layer; };
    TMap<int64, double> Best;
    TMap<int64, TPair<FIntPoint, int32>> Toward;
    TArray<FOpen> Open;
    Best.Add(Key(ToCell, ToLayer), 0.);
    Open.HeapPush({0., ToCell, ToLayer});
    static const FIntPoint Steps[8] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    while (!Open.IsEmpty())
    {
        FOpen At;
        Open.HeapPop(At, EAllowShrinking::No);
        if (At.Cost > Best.FindRef(Key(At.Cell, At.Layer))) { continue; }
        const double Z = Heights.FindChecked(At.Cell)[At.Layer];
        for (const FIntPoint& Step : Steps)
        {
            const FIntPoint Next = At.Cell + Step;
            const TArray<double>* Zs = Heights.Find(Next);
            if (!Zs || Blocked.Contains(Next)) { continue; }
            const bool bDiagonal = Step.X != 0 && Step.Y != 0;
            if (bDiagonal && (!Heights.Contains(At.Cell + FIntPoint(Step.X, 0)) || !Heights.Contains(At.Cell + FIntPoint(0, Step.Y)))) { continue; }
            const double Length = bDiagonal ? UE_SQRT_2 : 1.;
            for (int32 Layer = 0; Layer < Zs->Num(); ++Layer)
            {
                if (FMath::Abs((*Zs)[Layer] - Z) > StepCm * Length) { continue; }
                const double Cost = At.Cost + Length;
                const int64 Id = Key(Next, Layer);
                if (const double* Old = Best.Find(Id); Old && *Old <= Cost) { continue; }
                Best.Add(Id, Cost);
                Toward.Add(Id, TPair<FIntPoint, int32>(At.Cell, At.Layer));
                Open.HeapPush({Cost, Next, Layer});
            }
        }
    }
    // 倒推: back from the throat along Main, the first point whose walk around the throat leaves Main there, never walking
    // back along it (no cell of the walk within CorridorCm of Main lies more than two cells behind the point): the natural
    // fork, as late as the streets allow.
    double ForkAlong = -1.;
    TPair<FIntPoint, int32> ForkCell;
    const double BackCm = 2. * CellCm;
    for (double Along = ThroatFrom; Along >= 0.; Along -= CellCm)
    {
        FIntPoint Cell;
        int32 Layer = 0;
        if (!Snap(PointAlong(Main, Along), Cell, Layer) || Blocked.Contains(Cell) || !Best.Contains(Key(Cell, Layer))) { continue; }
        bool bBack = false;
        TPair<FIntPoint, int32> Walk(Cell, Layer);
        while (const TPair<FIntPoint, int32>* Next = Toward.Find(Key(Walk.Key, Walk.Value)))
        {
            Walk = *Next;
            double Off = 0.;
            const double OnMain = ProjectAlongCm(Main, FVector(Centre(Walk.Key), 0.), &Off);
            if (Off <= CorridorCm && OnMain < Along - BackCm) { bBack = true; break; }
        }
        if (bBack) { continue; }
        ForkAlong = Along;
        ForkCell = TPair<FIntPoint, int32>(Cell, Layer);
        break;
    }
    if (ForkAlong < 0.) { return false; }
    double Walked = 0.;
    OutSide.Add(Main[0]);
    for (int32 Index = 0; Index + 1 < Main.Num(); ++Index)
    {
        Walked += FVector::Dist2D(Main[Index], Main[Index + 1]);
        if (Walked >= ForkAlong) { break; }
        OutSide.Add(Main[Index + 1]);
    }
    const FVector Fork = PointAlong(Main, ForkAlong);
    if (!Fork.Equals(OutSide.Last(), 1.)) { OutSide.Add(Fork); }
    TPair<FIntPoint, int32> Walk = ForkCell;
    while (const TPair<FIntPoint, int32>* Next = Toward.Find(Key(Walk.Key, Walk.Value)))
    {
        Walk = *Next;
        OutSide.Add(FVector(Centre(Walk.Key), Heights.FindChecked(Walk.Key)[Walk.Value]));
    }
    if (!Main.Last().Equals(OutSide.Last(), 1.)) { OutSide.Add(Main.Last()); }
    OutForkAlongCm = ForkAlong;
    return OutSide.Num() >= 2;
}

void LDFieldEscort::SimplifyPolyline(TArray<FVector>& Points, double ToleranceCm)
{
    if (Points.Num() < 3) { return; }
    TArray<bool> Keep;
    Keep.Init(false, Points.Num());
    Keep[0] = Keep.Last() = true;
    TArray<TPair<int32, int32>> Spans{{0, Points.Num() - 1}};
    while (!Spans.IsEmpty())
    {
        const TPair<int32, int32> Span = Spans.Pop(EAllowShrinking::No);
        int32 Far = INDEX_NONE;
        double FarCm = ToleranceCm;
        const FVector A(Points[Span.Key].X, Points[Span.Key].Y, 0.), B(Points[Span.Value].X, Points[Span.Value].Y, 0.);
        for (int32 Index = Span.Key + 1; Index < Span.Value; ++Index)
        {
            const double Off = FMath::PointDistToSegment(FVector(Points[Index].X, Points[Index].Y, 0.), A, B);
            if (Off > FarCm) { FarCm = Off; Far = Index; }
        }
        if (Far == INDEX_NONE) { continue; }
        Keep[Far] = true;
        Spans.Add({Span.Key, Far});
        Spans.Add({Far, Span.Value});
    }
    TArray<FVector> Kept;
    for (int32 Index = 0; Index < Points.Num(); ++Index) { if (Keep[Index]) { Kept.Add(Points[Index]); } }
    Points = MoveTemp(Kept);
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
        if (Out[Index].Kind != ELDTurfEventKind::Expired) { continue; }
        End = EEnd::Expired;
        // Where the box is last: its carrier's feet, or where it lay.
        const FGuid Carrier = Out[Index].Contender;
        const FLDTurfBodySample* Held = Carrier.IsValid()
            ? Bodies.FindByPredicate([&Carrier](const FLDTurfBodySample& Body) { return Body.Contender == Carrier; }) : nullptr;
        LastBoxCm = Held ? Held->FootCm : Carrier.IsValid() ? LastFootOf(Carrier) : Out[Index].PositionCm;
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
