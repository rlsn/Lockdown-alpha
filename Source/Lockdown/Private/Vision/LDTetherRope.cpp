#include "Vision/LDTetherRope.h"
#include "Art/LDLocalArt.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Core/LDLog.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace LDTetherRopeDetail
{
    // /Engine/BasicShapes/Cylinder is 100 cm tall along Z and 100 cm across, centred on its pivot.
    constexpr double RopeCylinderCm = 100.;
    // Each strand segment runs a little past its ends so the bends never open a gap.
    constexpr double RopeSegmentOverlap = 1.12;
    // Points along the centre line that measure the hang by arc length for the tape.
    constexpr int32 ArcSamples = 64;
    // A tape mesh shorter than this along X is not a rope piece.
    constexpr double MinTapePieceCm = 10.;

    FTransform RopeSegment(const FVector& From, const FVector& To, double DiameterCm)
    {
        const FVector Along = To - From;
        const double Length = Along.Size();
        const FQuat Turn = FQuat::FindBetweenNormals(FVector::UpVector, Along.GetSafeNormal());
        return FTransform(Turn, (From + To) * .5,
            FVector(DiameterCm / RopeCylinderCm, DiameterCm / RopeCylinderCm, Length * RopeSegmentOverlap / RopeCylinderCm));
    }

    // The hang both looks share: tautness, sag, thickness and ink. False (Out empty) when there is nothing to draw.
    bool Hang(const FVector& A, const FVector& B, double LengthCm, LDTetherRope::FShape& Out, double& OutApart)
    {
        Out = LDTetherRope::FShape();
        OutApart = FVector::Dist(A, B);
        if (OutApart < 1. || !(LengthCm > 0.)) { return false; }
        Out.Taut = FMath::Clamp(OutApart / LengthCm, 0., 1.);
        // A parabola of the same arc length as the rope: arc = d + 8 s^2 / (3 d).
        Out.SagCm = FMath::Min(FMath::Sqrt(3. * OutApart * FMath::Max(LengthCm - OutApart, 0.) / 8.), LDTetherRope::MaxSagCm);
        const double Strain = FMath::SmoothStep(LDTetherRope::TautFromShare, 1., Out.Taut);
        Out.ThicknessCm = FMath::Lerp(LDTetherRope::SlackThicknessCm, LDTetherRope::TautThicknessCm, Strain);
        Out.Ink = FMath::Lerp(LDTetherRope::SlackInk, LDTetherRope::TautInk, float(Strain));
        return true;
    }

    using FArcPoints = TArray<FVector, TInlineAllocator<ArcSamples + 1>>;
    using FArcLengths = TArray<double, TInlineAllocator<ArcSamples + 1>>;

    // The centre line at ArcSamples + 1 evenly spaced parameters and the arc length from A to each.
    void SampleArc(const FVector& A, const FVector& B, double SagCm, FArcPoints& Points, FArcLengths& Along)
    {
        Points.Reset();
        Along.Reset();
        for (int32 Index = 0; Index <= ArcSamples; ++Index)
        {
            const FVector Point = LDTetherRope::Centre(A, B, SagCm, double(Index) / ArcSamples);
            Along.Add(Index == 0 ? 0. : Along.Last() + FVector::Dist(Points.Last(), Point));
            Points.Add(Point);
        }
    }

    // The point at arc length S from A; before A or past B the line runs on along its end direction.
    FVector PointAt(const FArcPoints& Points, const FArcLengths& Along, double S)
    {
        const int32 Last = Points.Num() - 1;
        if (S <= 0.) { return Points[0] + (Points[1] - Points[0]).GetSafeNormal() * S; }
        if (S >= Along[Last]) { return Points[Last] + (Points[Last] - Points[Last - 1]).GetSafeNormal() * (S - Along[Last]); }
        int32 Index = 1;
        while (Along[Index] < S) { ++Index; }
        const double Span = Along[Index] - Along[Index - 1];
        return FMath::Lerp(Points[Index - 1], Points[Index], Span > 0. ? (S - Along[Index - 1]) / Span : 0.);
    }
}

FVector LDTetherRope::Centre(const FVector& A, const FVector& B, double SagCm, double Along)
{
    return FMath::Lerp(A, B, Along) - FVector(0, 0, 4. * SagCm * Along * (1. - Along));
}

void LDTetherRope::Layout(const FVector& A, const FVector& B, double LengthCm, FShape& Out)
{
    using namespace LDTetherRopeDetail;
    double Apart = 0;
    if (!Hang(A, B, LengthCm, Out, Apart)) { return; }
    const double Arc = Apart + 8. * Out.SagCm * Out.SagCm / (3. * Apart);
    const int32 Count = FMath::Clamp(FMath::CeilToInt32(Arc / StepCm), MinSegments, MaxSegments);
    const double StrandCm = Out.ThicknessCm * .55, Lay = Out.ThicknessCm * .26;
    Out.Segments.Reserve(Count * Strands);
    for (int32 Strand = 0; Strand < Strands; ++Strand)
    {
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const double T0 = double(Index) / Count, T1 = double(Index + 1) / Count;
            const FVector P0 = Centre(A, B, Out.SagCm, T0), P1 = Centre(A, B, Out.SagCm, T1);
            const FVector Way = (P1 - P0).GetSafeNormal();
            FVector Side = FVector::CrossProduct(Way, FVector::UpVector).GetSafeNormal();
            if (Side.IsNearlyZero()) { Side = FVector::ForwardVector; }
            const FVector Lift = FVector::CrossProduct(Side, Way);
            const double Phase0 = FMath::DegreesToRadians(Strand * 360. / Strands + Index * TwistDeg);
            const double Phase1 = Phase0 + FMath::DegreesToRadians(TwistDeg);
            const FVector From = P0 + (Side * FMath::Cos(Phase0) + Lift * FMath::Sin(Phase0)) * Lay;
            const FVector To = P1 + (Side * FMath::Cos(Phase1) + Lift * FMath::Sin(Phase1)) * Lay;
            Out.Segments.Add(RopeSegment(From, To, StrandCm));
        }
    }
}

double LDTetherRope::ArcCm(const FVector& A, const FVector& B, double LengthCm)
{
    using namespace LDTetherRopeDetail;
    FShape Shape;
    double Apart = 0;
    if (!Hang(A, B, LengthCm, Shape, Apart)) { return 0.; }
    FArcPoints Points;
    FArcLengths Along;
    SampleArc(A, B, Shape.SagCm, Points, Along);
    return Along.Last();
}

int32 LDTetherRope::TapePieces(double Arc, double PieceCm)
{
    if (!(Arc > 0.) || !(PieceCm > 0.)) { return 0; }
    return FMath::Clamp(FMath::RoundToInt32(Arc / PieceCm), 1, MaxTapePieces);
}

void LDTetherRope::TapeLayout(const FVector& A, const FVector& B, double LengthCm, double PieceCm, double CentreXCm, FShape& Out)
{
    using namespace LDTetherRopeDetail;
    double Apart = 0;
    if (!Hang(A, B, LengthCm, Out, Apart) || !(PieceCm > 0.) || !FMath::IsFinite(CentreXCm)) { Out.Segments.Reset(); return; }
    FArcPoints Points;
    FArcLengths Along;
    SampleArc(A, B, Out.SagCm, Points, Along);
    const int32 Count = TapePieces(Along.Last(), PieceCm);
    const double Start = (Along.Last() - Count * PieceCm) * .5;
    Out.Segments.Reserve(Count);
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const FVector From = PointAt(Points, Along, Start + Index * PieceCm);
        const FVector To = PointAt(Points, Along, Start + (Index + 1) * PieceCm);
        FVector Way = (To - From).GetSafeNormal();
        if (Way.IsNearlyZero()) { Way = (B - A).GetSafeNormal(); }
        FVector Side = FVector::CrossProduct(FVector::UpVector, Way).GetSafeNormal();
        if (Side.IsNearlyZero()) { Side = FVector::RightVector; }
        const FQuat Turn = FRotationMatrix::MakeFromXY(Way, Side).ToQuat();
        Out.Segments.Add(FTransform(Turn, (From + To) * .5 - Turn.RotateVector(FVector(CentreXCm, 0, 0))));
    }
}

ALDTetherRopeView::ALDTetherRopeView()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
    SetActorEnableCollision(false);
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder"));
    Cylinder = CylinderMesh.Object;
}

void ALDTetherRopeView::Show(TConstArrayView<FEnds> Wanted)
{
    // Phase 5A: the local store's caution tape, resolved once; its piece is its own length along X.
    if (!bTapeResolved && !Wanted.IsEmpty())
    {
        bTapeResolved = true;
        if (UStaticMesh* Mesh = LDLocalArt::LoadMesh(LDLocalArt::CautionTapeMesh, TEXT("the tether rope (cylinder strands)")))
        {
            const FBox Bounds = Mesh->GetBoundingBox();
            const double Piece = Bounds.Max.X - Bounds.Min.X;
            if (Piece >= LDTetherRopeDetail::MinTapePieceCm)
            {
                Tape = Mesh;
                TapePieceCm = Piece;
                TapeCentreXCm = (Bounds.Max.X + Bounds.Min.X) * .5;
            }
            else
            {
                UE_LOG(LogLDContent, Warning, TEXT("LD_LOCAL_ART_INVALID %s is %.1f cm along X, not a tape piece; the tether rope keeps its cylinder strands."),
                    LDLocalArt::CautionTapeMesh, Piece);
            }
        }
    }
    // One instanced set per rope, made on first need and kept (a match holds at most a handful of ropes at once).
    while (Ropes.Num() < Wanted.Num())
    {
        auto* Rope = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
        Rope->SetStaticMesh(Tape ? Tape.Get() : Cylinder.Get());
        Rope->SetupAttachment(RootComponent);
        Rope->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Rope->SetCanEverAffectNavigation(false);
        Rope->SetCastShadow(true);
        Rope->SetMobility(EComponentMobility::Movable);
        Rope->RegisterComponent();
        UMaterialInstanceDynamic* Ink = nullptr;
        // The tape keeps its own materials; only the strands take the hemp ink.
        if (UMaterialInterface* Material = Tape ? nullptr
            : LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character")))
        {
            Ink = UMaterialInstanceDynamic::Create(Material, this);
            Rope->SetMaterial(0, Ink);
        }
        Ropes.Add(Rope);
        Inks.Add(Ink);
    }
    LDTetherRope::FShape Shape;
    for (int32 Index = 0; Index < Ropes.Num(); ++Index)
    {
        UInstancedStaticMeshComponent* Rope = Ropes[Index];
        if (!Wanted.IsValidIndex(Index))
        {
            if (Rope->GetInstanceCount() > 0) { Rope->ClearInstances(); }
            Rope->SetVisibility(false);
            continue;
        }
        if (Tape) { LDTetherRope::TapeLayout(Wanted[Index].A, Wanted[Index].B, Wanted[Index].LengthCm, TapePieceCm, TapeCentreXCm, Shape); }
        else { LDTetherRope::Layout(Wanted[Index].A, Wanted[Index].B, Wanted[Index].LengthCm, Shape); }
        if (Rope->GetInstanceCount() == Shape.Segments.Num())
        {
            Rope->BatchUpdateInstancesTransforms(0, Shape.Segments, true, true);
        }
        else
        {
            Rope->ClearInstances();
            Rope->AddInstances(Shape.Segments, false, true, false);
        }
        if (Inks[Index]) { Inks[Index]->SetVectorParameterValue(TEXT("Tint"), Shape.Ink); }
        Rope->SetVisibility(!Shape.Segments.IsEmpty());
    }
    Shown = Wanted.Num();
}
