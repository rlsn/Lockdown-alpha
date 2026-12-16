#include "World/LDCaptureMarker.h"
#include "Character/LDImpactFx.h"
#include "NiagaraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    // Presentation-only ring dimensions; they do not change the approved capture radius or any rule. The ring is laid inside
    // its radius (P1-C): its painted outer edge is the approved circle itself.
    constexpr int32 LDCaptureMarkerSegments = 48;
    constexpr double LDCaptureMarkerWidthCm = 24.;
    constexpr double LDCaptureMarkerHeightCm = 2.;
    constexpr double LDCaptureMarkerLiftCm = .3;
    constexpr double LDCaptureMarkerJointOverlap = 1.04;
    // The engine cube's half extent (cm) the chords scale from.
    constexpr double LDCaptureMarkerCubeHalfCm = 50.;
}

bool LDGroundRing::ChordTransforms(double RadiusCm, TArray<FTransform>& Out)
{
    Out.Reset();
    if (!FMath::IsFinite(RadiusCm) || RadiusCm <= LDCaptureMarkerWidthCm) { return false; }
    // Each chord's outer face ends on the approved circle (its joints overlap slightly so the line reads as closed), so no
    // painted point lies outside RadiusCm and the band runs inward from it (its centre line about RadiusCm - width / 2).
    const double Step = UE_DOUBLE_TWO_PI / LDCaptureMarkerSegments;
    const double HalfLength = RadiusCm * FMath::Sin(Step * .5) * LDCaptureMarkerJointOverlap;
    const double Outer = FMath::Sqrt(FMath::Max(0., RadiusCm * RadiusCm - HalfLength * HalfLength));
    const double Mid = Outer - LDCaptureMarkerWidthCm * .5;
    const FVector Scale(HalfLength * 2. / (2. * LDCaptureMarkerCubeHalfCm), LDCaptureMarkerWidthCm / (2. * LDCaptureMarkerCubeHalfCm),
        LDCaptureMarkerHeightCm / (2. * LDCaptureMarkerCubeHalfCm));
    Out.Reserve(LDCaptureMarkerSegments);
    for (int32 Index = 0; Index < LDCaptureMarkerSegments; ++Index)
    {
        const double Angle = Step * (Index + .5);
        const FVector Local(FMath::Cos(Angle) * Mid, FMath::Sin(Angle) * Mid, LDCaptureMarkerLiftCm + LDCaptureMarkerHeightCm * .5);
        Out.Add(FTransform(FRotator(0., FMath::RadiansToDegrees(Angle) + 90., 0.), Local, Scale));
    }
    return true;
}

double LDGroundRing::OuterEdgeCm(TConstArrayView<FTransform> Chords)
{
    double Farthest = 0.;
    for (const FTransform& Chord : Chords)
    {
        for (const double X : {-LDCaptureMarkerCubeHalfCm, LDCaptureMarkerCubeHalfCm})
        {
            for (const double Y : {-LDCaptureMarkerCubeHalfCm, LDCaptureMarkerCubeHalfCm})
            {
                Farthest = FMath::Max(Farthest, FVector(Chord.TransformPosition(FVector(X, Y, 0.))).Size2D());
            }
        }
    }
    return Farthest;
}

double LDGroundRing::BandCentreCm(double RadiusCm)
{
    return FMath::Max(0., RadiusCm - LDCaptureMarkerWidthCm * .5);
}

UInstancedStaticMeshComponent* LDGroundRing::Create(AActor& Owner, FName Name)
{
    // The cooked engine cube the generated world and the humanoid visuals already use.
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube"));
    UInstancedStaticMeshComponent* Ring = Owner.CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
    Ring->SetMobility(EComponentMobility::Movable);
    Ring->SetStaticMesh(Cube.Object);
    Ring->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Ring->SetCollisionResponseToAllChannels(ECR_Ignore);
    Ring->SetGenerateOverlapEvents(false);
    Ring->SetCanEverAffectNavigation(false);
    Ring->SetCastShadow(false);
    return Ring;
}

bool LDGroundRing::Lay(UInstancedStaticMeshComponent* Ring, double RadiusCm)
{
    TArray<FTransform> Chords;
    if (!Ring || !Ring->GetStaticMesh() || !ChordTransforms(RadiusCm, Chords)) { return false; }
    Ring->ClearInstances();
    for (const FTransform& Chord : Chords) { Ring->AddInstance(Chord); }
    return true;
}

bool LDGroundRing::Paint(AActor& Owner, UInstancedStaticMeshComponent& Ring, UMaterialInstanceDynamic*& OutPaint, FString& Error)
{
    UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character"));
    if (!Base)
    {
        Error = TEXT("The generated tint material is missing; rerun asset bootstrap.");
        return false;
    }
    OutPaint = UMaterialInstanceDynamic::Create(Base, &Owner);
    Ring.SetMaterial(0, OutPaint);
    return true;
}

bool LDGroundRing::IsPresentationOnly(const UPrimitiveComponent* Component)
{
    return Component && Component->GetCollisionEnabled() == ECollisionEnabled::NoCollision
        && !Component->GetGenerateOverlapEvents() && !Component->CanEverAffectNavigation();
}

UNiagaraComponent* LDGroundRing::Glow(USceneComponent& Owner, UNiagaraComponent* Existing, bool bShow, uint8 System, const FVector& Centre, double RadiusCm,
    const FLinearColor& Tint, float Intensity)
{
    UWorld* World = Owner.GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    if (!bShow || !Impacts || Centre.ContainsNaN() || !FMath::IsFinite(RadiusCm) || RadiusCm <= 0.)
    {
        if (IsValid(Existing)) { Existing->DestroyComponent(); }
        return nullptr;
    }
    return Impacts->ShowLoop(Owner, Existing, LDSliceVfx::ESystem(System), Centre, Centre + FVector(100., 0., 0.), Tint, float(RadiusCm), Intensity, 1.e4f, true);
}

void ALDCaptureMarker::ShowBand()
{
    // A circle not yet open keeps a quiet band; an open one glows in its state's ink, on the band laid inside the radius.
    if (Ring) { Band = LDGroundRing::Glow(*Ring, Band, Generation != 0, uint8(LDSliceVfx::ESystem::RingBand), Center, LDGroundRing::BandCentreCm(Radius), ColorFor(Shown), Shown == ELDCircleState::NotOpen ? 1.f : 2.2f); }
}

ALDCaptureMarker::ALDCaptureMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
    SetCanBeDamaged(false);
    Ring = LDGroundRing::Create(*this, TEXT("Ring"));
    RootComponent = Ring;
}

bool ALDCaptureMarker::Build(const FVector& CenterCm, double RadiusCm, uint32 InGeneration, FString& Error)
{
    if (!Ring || !Ring->GetStaticMesh() || !InGeneration || CenterCm.ContainsNaN()
        || !FMath::IsFinite(RadiusCm) || RadiusCm <= LDCaptureMarkerWidthCm)
    {
        Error = TEXT("The flagpole boundary needs the cooked ring mesh, the match generation and a positive approved radius.");
        return false;
    }
    UMaterialInstanceDynamic* NewPaint = nullptr;
    if (!LDGroundRing::Paint(*this, *Ring, NewPaint, Error)) { return false; }
    Paint = NewPaint;
    Center = CenterCm;
    Radius = RadiusCm;
    Generation = InGeneration;
    SetActorLocationAndRotation(CenterCm, FRotator::ZeroRotator);
    LDGroundRing::Lay(Ring, RadiusCm);
    ShowState(ELDCircleState::NotOpen);
    Error.Reset();
    return true;
}

void ALDCaptureMarker::ShowState(ELDCircleState State)
{
    Shown = State;
    if (Paint) { Paint->SetVectorParameterValue(TEXT("Tint"), ViewerTint.IsSet() ? ViewerTint.GetValue() : ColorFor(State)); }
    ShowBand();
}

void ALDCaptureMarker::ShowViewerTint(const FLinearColor* Ink)
{
    const TOptional<FLinearColor> Next = Ink ? TOptional<FLinearColor>(*Ink) : TOptional<FLinearColor>();
    if (Next == ViewerTint) { return; }
    ViewerTint = Next;
    if (Paint) { Paint->SetVectorParameterValue(TEXT("Tint"), ViewerTint.IsSet() ? ViewerTint.GetValue() : ColorFor(Shown)); }
}

FLinearColor ALDCaptureMarker::ColorFor(ELDCircleState State)
{
    switch (State)
    {
    // Open and waiting gold, being sprayed green; a closed turf (this wave's emblem is out) reads as shut.
    case ELDCircleState::Empty: return FLinearColor(1.f, .82f, .1f);
    case ELDCircleState::Spraying: return FLinearColor(.12f, .78f, .3f);
    default: return FLinearColor(.55f, .58f, .62f);
    }
}

int32 ALDCaptureMarker::GetSegmentCount() const
{
    return Ring ? Ring->GetInstanceCount() : 0;
}

bool ALDCaptureMarker::IsPresentationOnly() const
{
    return LDGroundRing::IsPresentationOnly(Ring);
}
