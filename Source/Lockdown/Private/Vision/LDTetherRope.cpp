#include "Vision/LDTetherRope.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace LDTetherRopeDetail
{
    // /Engine/BasicShapes/Cylinder is 100 cm tall along Z and 100 cm across, centred on its pivot.
    constexpr double RopeCylinderCm = 100.;
    // Each strand segment runs a little past its ends so the bends never open a gap.
    constexpr double RopeSegmentOverlap = 1.12;

    FTransform RopeSegment(const FVector& From, const FVector& To, double DiameterCm)
    {
        const FVector Along = To - From;
        const double Length = Along.Size();
        const FQuat Turn = FQuat::FindBetweenNormals(FVector::UpVector, Along.GetSafeNormal());
        return FTransform(Turn, (From + To) * .5,
            FVector(DiameterCm / RopeCylinderCm, DiameterCm / RopeCylinderCm, Length * RopeSegmentOverlap / RopeCylinderCm));
    }
}

FVector LDTetherRope::Centre(const FVector& A, const FVector& B, double SagCm, double Along)
{
    return FMath::Lerp(A, B, Along) - FVector(0, 0, 4. * SagCm * Along * (1. - Along));
}

void LDTetherRope::Layout(const FVector& A, const FVector& B, double LengthCm, FShape& Out)
{
    using namespace LDTetherRopeDetail;
    Out = FShape();
    const double Apart = FVector::Dist(A, B);
    if (Apart < 1. || !(LengthCm > 0.)) { return; }
    Out.Taut = FMath::Clamp(Apart / LengthCm, 0., 1.);
    // A parabola of the same arc length as the rope: arc = d + 8 s^2 / (3 d).
    Out.SagCm = FMath::Min(FMath::Sqrt(3. * Apart * FMath::Max(LengthCm - Apart, 0.) / 8.), MaxSagCm);
    const double Strain = FMath::SmoothStep(TautFromShare, 1., Out.Taut);
    Out.ThicknessCm = FMath::Lerp(SlackThicknessCm, TautThicknessCm, Strain);
    Out.Ink = FMath::Lerp(SlackInk, TautInk, float(Strain));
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
    // One instanced set per rope, made on first need and kept (a match holds at most a handful of ropes at once).
    while (Ropes.Num() < Wanted.Num())
    {
        auto* Rope = NewObject<UInstancedStaticMeshComponent>(this, NAME_None, RF_Transient);
        Rope->SetStaticMesh(Cylinder);
        Rope->SetupAttachment(RootComponent);
        Rope->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Rope->SetCanEverAffectNavigation(false);
        Rope->SetCastShadow(true);
        Rope->SetMobility(EComponentMobility::Movable);
        Rope->RegisterComponent();
        UMaterialInstanceDynamic* Ink = nullptr;
        if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character")))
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
        LDTetherRope::Layout(Wanted[Index].A, Wanted[Index].B, Wanted[Index].LengthCm, Shape);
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
