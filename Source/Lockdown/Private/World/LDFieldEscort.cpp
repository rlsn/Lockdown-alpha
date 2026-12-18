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
    const double MainClear = FMath::Max(PadMainClearCm, PadRadiusCm);
    for (double Along = Fork + PadRadiusCm; Along <= Total; Along += Step)
    {
        const FVector Aim = PointAlong(Routes.Side, Along);
        if (DistanceToPolylineCm(Aim, Routes.Main) < MainClear || FVector::Dist2D(Aim, Routes.Side[0]) <= StartClearCm
            || FVector::Dist2D(Aim, Routes.Side.Last()) <= EndClearCm) { continue; }
        FVector Foot;
        if (!Ground(Aim, Foot) || FMath::Abs(Foot.Z - Aim.Z) > GroundToleranceCm || DistanceToPolylineCm(Foot, Routes.Main) < MainClear)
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
    const double MainClear = FMath::Max(PadMainClearCm, PadRadiusCm);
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
            if (!bStraight || DistanceToPolylineCm(Aim, Routes.Main) < MainClear || FVector::Dist2D(Aim, Routes.Side[0]) <= StartClearCm
                || FVector::Dist2D(Aim, Routes.Side.Last()) <= EndClearCm
                || Kept.ContainsByPredicate([&Aim, Reach](const FVector& Pad) { return FVector::Dist2D(Pad, Aim) <= Reach; })) { continue; }
            FVector Foot;
            if (!Ground(Aim, Foot) || FMath::Abs(Foot.Z - Aim.Z) > GroundToleranceCm || DistanceToPolylineCm(Foot, Routes.Main) < MainClear)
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

namespace LDFieldEscortDetail
{
// The plan direction from Line's point AlongA to its point AlongB (zero where they meet).
FVector2D Chord(TConstArrayView<FVector> Line, double AlongA, double AlongB)
{
    return (FVector2D(LDFieldEscort::PointAlong(Line, AlongB)) - FVector2D(LDFieldEscort::PointAlong(Line, AlongA))).GetSafeNormal();
}

FVector2D Turned(const FVector2D& Direction, double Degrees)
{
    const double Radians = FMath::DegreesToRadians(Degrees);
    const double Cos = FMath::Cos(Radians), Sin = FMath::Sin(Radians);
    return FVector2D(Direction.X * Cos - Direction.Y * Sin, Direction.X * Sin + Direction.Y * Cos);
}

// A seat's forward along the ground and the ground's normal from its plan axis and the rises along and across it.
void Orient(LDFieldEscort::FPadSeat& Seat, const FVector2D& Axis, double Grade, double CrossGrade)
{
    const FVector Along(Axis.X, Axis.Y, Grade), Left(-Axis.Y, Axis.X, CrossGrade);
    Seat.Forward = Along.GetSafeNormal();
    const FVector Up = FVector::CrossProduct(Along, Left).GetSafeNormal();
    Seat.Normal = Up.IsNearlyZero() ? FVector::UpVector : Up.Z < 0. ? -Up : Up;
}

// Whether the footprint round Aim along Axis lies on one straight road: walked from Aim along Axis to the footprint's back,
// middle and front, the road across each (every LateralCm within a step of the last, out to Reach either side) has both its
// edges, and their middles agree within PadSeatStraightOfHalfWidth half widths and their widths within twice that (a junction
// or a plaza edge does not). OutMiddle: the middle across the footprint's centre, along (-Axis.Y, Axis.X) from Aim.
bool StraightRoad(const FVector& Aim, const FVector2D& Axis, double HalfLength, double HalfWidth, double Reach, double LateralCm,
    LDFieldEscort::FWalkableHeight Walkable, double& OutMiddle)
{
    const FVector2D Across(-Axis.Y, Axis.X);
    const int32 Steps = FMath::Max(1, FMath::FloorToInt32(Reach / LateralCm));
    double MiddleLow = MAX_dbl, MiddleHigh = -MAX_dbl, WidthLow = MAX_dbl, WidthHigh = -MAX_dbl;
    for (const double Station : {-HalfLength, 0., HalfLength})
    {
        FVector2D At(Aim);
        double Z = Aim.Z;
        for (int32 Quarter = 1; Station != 0. && Quarter <= 4; ++Quarter)
        {
            At = FVector2D(Aim) + Axis * (Station * Quarter / 4.);
            if (!Walkable(At, Z, LDFieldEscort::FRouteGrid::StepCm, Z)) { return false; }
        }
        int32 Count[2] = {0, 0};
        for (int32 Edge = 0; Edge < 2; ++Edge)
        {
            double EdgeZ = Z;
            for (int32 Out2 = 1; Out2 <= Steps; ++Out2)
            {
                double Next = 0.;
                if (!Walkable(At + Across * ((Edge == 0 ? -1. : 1.) * Out2 * LateralCm), EdgeZ, LDFieldEscort::FRouteGrid::StepCm, Next)) { break; }
                Count[Edge] = Out2;
                EdgeZ = Next;
            }
        }
        if (Count[0] >= Steps || Count[1] >= Steps) { return false; }
        const double Middle = double(Count[1] - Count[0]) * LateralCm * .5, Width = double(Count[0] + Count[1]) * LateralCm;
        if (Station == 0.) { OutMiddle = Middle; }
        MiddleLow = FMath::Min(MiddleLow, Middle);
        MiddleHigh = FMath::Max(MiddleHigh, Middle);
        WidthLow = FMath::Min(WidthLow, Width);
        WidthHigh = FMath::Max(WidthHigh, Width);
    }
    const double Tolerance = LDFieldEscort::PadSeatStraightOfHalfWidth * HalfWidth;
    return MiddleHigh - MiddleLow <= Tolerance && WidthHigh - WidthLow <= 2. * Tolerance;
}
}

bool LDFieldEscort::FootprintOnGround(const FVector& CentreCm, const FVector2D& Forward, double HalfLengthCm, double HalfWidthCm,
    FWalkableHeight Walkable, double* OutGrade, double* OutCrossGrade, double* OutMaxCrossGrade, double* OutMaxStepCm)
{
    if (Forward.IsNearlyZero() || Forward.ContainsNaN() || CentreCm.ContainsNaN() || !(HalfLengthCm > 0.) || !(HalfWidthCm >= 0.)) { return false; }
    const FVector2D F = Forward.GetSafeNormal(), S(-F.Y, F.X), Middle(CentreCm);
    constexpr int32 AlongSamples = 4;
    const int32 AcrossSamples = HalfWidthCm > 0. ? 2 : 0;
    double CentreZ = 0.;
    if (!Walkable(Middle, CentreCm.Z, GroundToleranceCm, CentreZ)) { return false; }
    // The spine across, from the centre out to either edge; then each row along, from the spine out to either end. Every
    // sample stands within a step of the one before it.
    TArray<double, TInlineAllocator<5>> Spine;
    Spine.Init(CentreZ, 2 * AcrossSamples + 1);
    for (const int32 Sign : {1, -1})
    {
        double Z = CentreZ;
        for (int32 Across = 1; Across <= AcrossSamples; ++Across)
        {
            double Next = 0.;
            if (!Walkable(Middle + S * (Sign * HalfWidthCm * Across / AcrossSamples), Z, FRouteGrid::StepCm, Next)) { return false; }
            Spine[AcrossSamples + Sign * Across] = Next;
            Z = Next;
        }
    }
    // Every sample's height, by row across (left of the spine positive) and station along (front positive).
    double Rows[5][2 * AlongSamples + 1] = {};
    for (int32 Across = -AcrossSamples; Across <= AcrossSamples; ++Across)
    {
        const FVector2D Row = Middle + S * (AcrossSamples > 0 ? HalfWidthCm * Across / AcrossSamples : 0.);
        double* RowZ = Rows[AcrossSamples + Across];
        RowZ[AlongSamples] = Spine[AcrossSamples + Across];
        for (const int32 Sign : {1, -1})
        {
            double Z = Spine[AcrossSamples + Across];
            for (int32 Along = 1; Along <= AlongSamples; ++Along)
            {
                double Next = 0.;
                if (!Walkable(Row + F * (Sign * HalfLengthCm * Along / AlongSamples), Z, FRouteGrid::StepCm, Next)) { return false; }
                Z = Next;
                RowZ[AlongSamples + Sign * Along] = Z;
            }
        }
    }
    const double* Spine0 = Rows[AcrossSamples];
    if (OutGrade) { *OutGrade = (Spine0[2 * AlongSamples] - Spine0[0]) / (2. * HalfLengthCm); }
    if (OutCrossGrade) { *OutCrossGrade = AcrossSamples > 0 ? (Spine[2 * AcrossSamples] - Spine[0]) / (2. * HalfWidthCm) : 0.; }
    if (OutMaxCrossGrade)
    {
        double Steepest = 0.;
        for (int32 Station = 0; AcrossSamples > 0 && Station <= 2 * AlongSamples; ++Station)
        {
            Steepest = FMath::Max(Steepest, FMath::Abs(Rows[2 * AcrossSamples][Station] - Rows[0][Station]) / (2. * HalfWidthCm));
        }
        *OutMaxCrossGrade = Steepest;
    }
    if (OutMaxStepCm)
    {
        double Largest = 0.;
        for (int32 Row = 0; Row <= 2 * AcrossSamples; ++Row)
        {
            const double Even = (Rows[Row][2 * AlongSamples] - Rows[Row][0]) / double(2 * AlongSamples);
            for (int32 Station = 0; Station < 2 * AlongSamples; ++Station)
            {
                Largest = FMath::Max(Largest, FMath::Abs(Rows[Row][Station + 1] - Rows[Row][Station] - Even));
            }
        }
        *OutMaxStepCm = Largest;
    }
    return true;
}

bool LDFieldEscort::SeatBoostPad(TConstArrayView<FVector> Line, TConstArrayView<FVector> Main, const FVector& PadCm, double PadRadiusCm,
    FWalkableHeight Walkable, double MaxSlideCm, bool bBothWays, TConstArrayView<FVector> OtherPads, double StartClearCm,
    double EndClearCm, FPadSeat& Out)
{
    Out = FPadSeat();
    Out.CentreCm = PadCm;
    if (Line.Num() < 2 || !(PadRadiusCm > 0.) || PadCm.ContainsNaN()) { return false; }
    const double HalfLength = PadHalfLengthOfRadius * PadRadiusCm, HalfWidth = PadHalfWidthOfRadius * PadRadiusCm;
    // The road's edges are looked for out to PadSeatReachOfRadius radii either side, in LateralCm steps; the axis in AxisStepDeg turns.
    constexpr double LateralCm = 10.;
    constexpr double AxisStepDeg = 3.;
    const double Reach = PadSeatReachOfRadius * PadRadiusCm;
    const int32 LateralSteps = FMath::Max(1, FMath::FloorToInt32(Reach / LateralCm));
    const double Total = Length2DCm(Line);
    const double Along0 = ProjectAlongCm(Line, PadCm);
    // Unseated: where it is, along its route's chord, pitched with the ground under it when that much fits.
    FVector2D Chord0 = LDFieldEscortDetail::Chord(Line, Along0 - HalfLength, Along0 + HalfLength);
    if (Chord0.IsNearlyZero()) { Chord0 = (FVector2D(Line.Last()) - FVector2D(Line[0])).GetSafeNormal(); }
    if (Chord0.IsNearlyZero()) { Chord0 = FVector2D(1., 0.); }
    double Grade0 = 0.;
    if (!FootprintOnGround(PadCm, Chord0, HalfLength, 0., Walkable, &Grade0)) { Grade0 = 0.; }
    LDFieldEscortDetail::Orient(Out, Chord0, Grade0, 0.);

    const double Step = FMath::Max(PadRadiusCm / 4., 1.);
    const int32 Slides = MaxSlideCm > 0. ? FMath::FloorToInt32(MaxSlideCm / Step + 1e-6) : 0;
    const bool bMove = Slides > 0;
    const double StraightDot = FMath::Cos(FMath::DegreesToRadians(PadSeatMaxTurnDeg));
    const int32 AxisTurns = FMath::FloorToInt32(PadSeatMaxAxisDeg / AxisStepDeg + 1e-6);
    TOptional<FPadSeat> Open;
    for (int32 Index = 0; Index <= 2 * Slides; ++Index)
    {
        // 0, +1, -1, +2, -2 ... quarter radii along the route (backwards only with bBothWays).
        const double Sign = Index % 2 ? 1. : -1.;
        if (Index > 0 && Sign < 0. && !bBothWays) { continue; }
        const double Along = Along0 + (Index == 0 ? 0. : Sign * double((Index + 1) / 2) * Step);
        if (Along < 0. || Along > Total) { continue; }
        FVector Aim = Index == 0 ? PadCm : PointAlong(Line, Along);
        if (bMove)
        {
            const FVector2D Back = LDFieldEscortDetail::Chord(Line, Along - HalfLength, Along);
            const FVector2D Front = LDFieldEscortDetail::Chord(Line, Along, Along + HalfLength);
            if (Back.IsNearlyZero() || Front.IsNearlyZero() || FVector2D::DotProduct(Back, Front) < StraightDot) { continue; }
        }
        const FVector2D Tangent = LDFieldEscortDetail::Chord(Line, Along - HalfLength, Along + HalfLength);
        double AimZ = 0.;
        if (Tangent.IsNearlyZero() || !Walkable(FVector2D(Aim), Aim.Z, GroundToleranceCm, AimZ)) { continue; }
        Aim.Z = AimZ;
        // The road's axis: a straight road first (StraightRoad: both edges found at the footprint's back, middle and front,
        // agreeing), then the widest fit of the footprint's centre line across it (skewed it fits less), ties to the chord.
        bool bFound = false, bStraight = false, bOnLine = false;
        int32 BestSlack = -1;
        double BestMiddle = 0.;
        FVector2D Axis = Tangent;
        for (int32 Turn = 0; Turn <= 2 * AxisTurns; ++Turn)
        {
            const double Degrees = Turn == 0 ? 0. : (Turn % 2 ? 1. : -1.) * double((Turn + 1) / 2) * AxisStepDeg;
            const FVector2D Try = LDFieldEscortDetail::Turned(Tangent, Degrees);
            if (!FootprintOnGround(Aim, Try, HalfLength, 0., Walkable)) { continue; }
            bOnLine |= Turn == 0;
            const FVector2D Across(-Try.Y, Try.X);
            int32 Count[2] = {0, 0};
            for (int32 Edge = 0; Edge < 2; ++Edge)
            {
                double Z = Aim.Z;
                for (int32 Out2 = 1; Out2 <= LateralSteps; ++Out2)
                {
                    const FVector2D At = FVector2D(Aim) + Across * ((Edge == 0 ? -1. : 1.) * Out2 * LateralCm);
                    double Next = 0.;
                    if (!Walkable(At, Z, FRouteGrid::StepCm, Next) || !FootprintOnGround(FVector(At, Next), Try, HalfLength, 0., Walkable)) { break; }
                    Count[Edge] = Out2;
                    Z = Next;
                }
            }
            double Middle = 0.;
            const bool bRoad = LDFieldEscortDetail::StraightRoad(Aim, Try, HalfLength, HalfWidth, Reach, LateralCm, Walkable, Middle);
            const int32 Slack = Count[0] + Count[1];
            if (!bFound || (bRoad && !bStraight) || (bRoad == bStraight && Slack > BestSlack))
            {
                bFound = true;
                bStraight = bRoad;
                BestSlack = Slack;
                BestMiddle = Middle;
                Axis = Try;
            }
        }
        if (!bFound) { continue; }
        // Centred across a straight road; anywhere else (a junction, a plaza) a derived pad keeps the route's line and runs
        // along its tangent (Review2: never skewed off the way the carrier runs).
        if (bMove && !bStraight)
        {
            if (!bOnLine) { continue; }
            Axis = Tangent;
        }
        const FVector2D Across(-Axis.Y, Axis.X);
        const double Shift = bMove && bStraight ? BestMiddle : 0.;
        FVector Centre = Aim + FVector(Across * Shift, 0.);
        double CentreZ = 0.;
        if (!Walkable(FVector2D(Centre), Aim.Z, FRouteGrid::StepCm, CentreZ)) { continue; }
        Centre.Z = CentreZ;
        double Grade = 0., CrossGrade = 0., MaxCrossGrade = 0., MaxStepCm = 0.;
        if (!FootprintOnGround(Centre, Axis, HalfLength, HalfWidth, Walkable, &Grade, &CrossGrade, &MaxCrossGrade, &MaxStepCm)) { continue; }
        if (bMove)
        {
            // Review2 落位门槛: well off the main road, on a flat, smooth seat (never a side-tilted slope, stairs or a kerb).
            bool bClear = FVector::Dist2D(Centre, Line[0]) > StartClearCm && FVector::Dist2D(Centre, Line.Last()) > EndClearCm
                && DistanceToPolylineCm(Centre, Main) >= FMath::Max(PadMainClearCm, PadRadiusCm) && FMath::Abs(Grade) <= PadSeatMaxGrade
                && MaxCrossGrade <= PadSeatMaxCrossGrade && MaxStepCm <= PadSeatMaxStepCm;
            for (const FVector& Other : OtherPads) { bClear &= FVector::Dist2D(Other, Centre) > 2. * PadRadiusCm; }
            // A body on the main route never treads on the painted runway.
            for (const double A : {-1., 0., 1.})
            {
                for (const double B : {-1., 0., 1.})
                {
                    bClear &= DistanceToPolylineCm(Centre + FVector(Axis * (A * HalfLength) + Across * (B * HalfWidth), 0.), Main) > PadRadiusCm;
                }
            }
            if (!bClear) { continue; }
        }
        FPadSeat Seat;
        Seat.CentreCm = Centre;
        Seat.ShiftCm = FVector::Dist2D(Centre, PadCm);
        Seat.bFits = true;
        LDFieldEscortDetail::Orient(Seat, Axis, Grade, CrossGrade);
        if (bStraight || !bMove)
        {
            Out = Seat;
            return true;
        }
        if (!Open.IsSet()) { Open = Seat; }
    }
    if (!Open.IsSet()) { return false; }
    Out = Open.GetValue();
    return true;
}

void LDFieldEscort::SeatBoostPads(TConstArrayView<FVector> Pads, TConstArrayView<uint8> Kinds, TConstArrayView<FRoutePair> Routes,
    double PadRadiusCm, FWalkableHeight Walkable, bool bMove, double StartClearCm, double EndClearCm, TArray<FPadSeat>& Out)
{
    Out.Reset();
    TArray<FVector> Placed(Pads.GetData(), Pads.Num());
    TArray<FVector> Others;
    for (int32 Index = 0; Index < Pads.Num(); ++Index)
    {
        // The route the pad lies along: the nearest polyline, a side route before a main one.
        const FRoutePair* Pair = nullptr;
        const TArray<FVector>* Line = nullptr;
        double Nearest = MAX_dbl;
        for (const FRoutePair& Each : Routes)
        {
            for (const TArray<FVector>* Route : {&Each.Side, &Each.Main})
            {
                if (Route->Num() < 2) { continue; }
                const double Off = DistanceToPolylineCm(Pads[Index], *Route);
                if (Off < Nearest)
                {
                    Nearest = Off;
                    Pair = &Each;
                    Line = Route;
                }
            }
        }
        Others.Reset();
        for (int32 Other = 0; Other < Placed.Num(); ++Other)
        {
            if (Other != Index) { Others.Add(Placed[Other]); }
        }
        FPadSeat& Seat = Out.AddDefaulted_GetRef();
        if (!Pair || !Line)
        {
            Seat.CentreCm = Pads[Index];
            continue;
        }
        const bool bStraight = Kinds.IsValidIndex(Index) && Kinds[Index] == 1;
        if (!SeatBoostPad(*Line, Pair->Main, Pads[Index], PadRadiusCm, Walkable, bMove ? PadSeatSlideOfRadius * PadRadiusCm : 0., bStraight, Others,
                StartClearCm, EndClearCm, Seat) && bMove)
        {
            // A pad with no seat within its slide (L_Demo's entry pad on the north-slope stairs) looks twice as far, either way,
            // before it is left unseated on a stair or a kerb.
            FPadSeat Wider;
            if (SeatBoostPad(*Line, Pair->Main, Pads[Index], PadRadiusCm, Walkable, PadSeatWideSlideOfRadius * PadRadiusCm, true, Others,
                    StartClearCm, EndClearCm, Wider))
            { Seat = Wider; }
        }
        Placed[Index] = Seat.CentreCm;
    }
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

bool LDFieldEscort::FRouteGrid::HeightAt(const FVector2D& At, double NearZ, double ToleranceCm, double& OutZ) const
{
    const TArray<double>* Zs = Heights.Find(CellOf(At));
    if (!Zs || Zs->IsEmpty()) { return false; }
    double Best = (*Zs)[0];
    for (const double Z : *Zs)
    {
        if (FMath::Abs(Z - NearZ) < FMath::Abs(Best - NearZ)) { Best = Z; }
    }
    if (!(FMath::Abs(Best - NearZ) <= ToleranceCm)) { return false; }
    OutZ = Best;
    return true;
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
