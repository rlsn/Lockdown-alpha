#include "World/LDShowdownRingMarker.h"
#include "World/LDCaptureMarker.h"
#include "Character/LDHitVfx.h"
#include "Engine/World.h"
#include "Framework/LDGameState.h"
#include "NiagaraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

ALDShowdownRingMarker::ALDShowdownRingMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
    SetCanBeDamaged(false);
    Safe = LDGroundRing::Create(*this, TEXT("Safe"));
    RootComponent = Safe;
    Preview = LDGroundRing::Create(*this, TEXT("Preview"));
    Preview->SetupAttachment(Safe);
    Base = LDGroundRing::Create(*this, TEXT("Base"));
    Base->SetupAttachment(Safe);
    Runway = LDGroundRing::Create(*this, TEXT("Runway"));
    Runway->SetupAttachment(Safe);
}

bool ALDShowdownRingMarker::Build(const FVector& CentreCm, uint32 InGeneration, uint32 InKey, const FLinearColor& Tint, FString& Error)
{
    if (!InGeneration || !InKey || CentreCm.ContainsNaN() || !Safe || !Safe->GetStaticMesh() || !Preview)
    {
        Error = TEXT("The ground circle needs the match generation, its key, a public centre and the cooked ring mesh.");
        return false;
    }
    UMaterialInstanceDynamic* NewSafe = nullptr;
    UMaterialInstanceDynamic* NewPreview = nullptr;
    UMaterialInstanceDynamic* NewBase = nullptr;
    UMaterialInstanceDynamic* NewRunway = nullptr;
    if (!LDGroundRing::Paint(*this, *Safe, NewSafe, Error) || !LDGroundRing::Paint(*this, *Preview, NewPreview, Error)
        || (Base && !LDGroundRing::Paint(*this, *Base, NewBase, Error)) || (Runway && !LDGroundRing::Paint(*this, *Runway, NewRunway, Error)))
    { return false; }
    SafePaint = NewSafe;
    PreviewPaint = NewPreview;
    BasePaint = NewBase;
    RunwayPaint = NewRunway;
    if (BasePaint) { BasePaint->SetVectorParameterValue(TEXT("Tint"), LDGroundRing::ContestedGold()); }
    if (RunwayPaint) { RunwayPaint->SetVectorParameterValue(TEXT("Tint"), LDGroundRing::RunwayTeal()); }
    Grammar = LDGroundRing::GrammarOfKey(InKey);
    LaidBaseCm = LaidRunwayCm = 0;
    LaidRunwayForward = FVector2D::ZeroVector;
    SafePaint->SetVectorParameterValue(TEXT("Tint"), Tint);
    SafeTint = GlowTint = Tint;
    PreviewPaint->SetVectorParameterValue(TEXT("Tint"), PreviewColor());
    Centre = CentreCm;
    Generation = InGeneration;
    Key = InKey;
    SetActorLocationAndRotation(CentreCm, FRotator::ZeroRotator);
    Safe->SetVisibility(false);
    Preview->SetVisibility(false);
    if (Base) { Base->ClearInstances(); Base->SetVisibility(false); }
    if (Runway) { Runway->ClearInstances(); Runway->SetVisibility(false); }
    Error.Reset();
    return true;
}

bool ALDShowdownRingMarker::Relay(UInstancedStaticMeshComponent* Ring, double RadiusCm, double& InOutLaidCm)
{
    if (!Ring) { return false; }
    // The shrinking ring moves every frame; a sub-centimetre change is not worth re-laying the chords.
    if (InOutLaidCm > 0 && FMath::IsFinite(RadiusCm) && FMath::Abs(RadiusCm - InOutLaidCm) < 1.) { return true; }
    if (!LDGroundRing::Lay(Ring, RadiusCm))
    {
        Ring->ClearInstances();
        InOutLaidCm = 0;
        return false;
    }
    InOutLaidCm = RadiusCm;
    return true;
}

void ALDShowdownRingMarker::Show(double SafeRadiusCm, bool bPreview, double PreviewRadiusCm)
{
    SafeRadius = SafeRadiusCm;
    if (Grammar == LDGroundRing::EGrammar::Runway)
    {
        ShowRunway(SafeRadiusCm);
        return;
    }
    if (Runway) { Runway->SetVisibility(false); }
    // The root's own visibility does not propagate, so the preview keeps its own.
    Safe->SetVisibility(Relay(Safe, SafeRadiusCm, LaidSafeCm));
    Preview->SetVisibility(bPreview && Relay(Preview, PreviewRadiusCm, LaidPreviewCm));
    // P1-C: each glow sits on its band, laid inside its radius (LDGroundRing::BandCentreCm). The current circle's glow takes the
    // tint this circle was built in (a boost pad's green, a gate's violet), never one fixed colour.
    SafeGlow = LDGroundRing::Glow(*Safe, SafeGlow, Safe->IsVisible(), uint8(LDSliceVfx::ESystem::RingDanger), GetActorLocation(),
        LDGroundRing::BandCentreCm(SafeRadiusCm), GlowTint);
    PreviewGlow = LDGroundRing::Glow(*Safe, PreviewGlow, Preview->IsVisible(), uint8(LDSliceVfx::ESystem::RingNext), GetActorLocation(),
        LDGroundRing::BandCentreCm(PreviewRadiusCm), PreviewColor());
    // P3-C: a contested circle lays the static warm-gold double track over it, lifted over every ground ink.
    const bool bBase = Grammar == LDGroundRing::EGrammar::Contested && Safe->IsVisible() && Base;
    if (bBase && (LaidBaseCm <= 0 || FMath::Abs(SafeRadiusCm - LaidBaseCm) >= 1.))
    {
        Base->ClearInstances();
        TArray<FTransform> Tracks;
        LaidBaseCm = LDGroundRing::BaseTrackTransforms(SafeRadiusCm, Tracks) ? SafeRadiusCm : 0.;
        for (const FTransform& Track : Tracks) { Base->AddInstance(Track); }
    }
    if (Base) { Base->SetVisibility(bBase && LaidBaseCm > 0); }
}

void ALDShowdownRingMarker::SetRunwayForward(const FVector2D& Forward)
{
    if (Forward.IsNearlyZero() || Forward.ContainsNaN()) { bRunwayForwardFixed = false; return; }
    RunwayForward = Forward.GetSafeNormal();
    bRunwayForwardFixed = true;
}

void ALDShowdownRingMarker::ShowRunway(double RadiusCm)
{
    // No circle: the pad is the runway alone (a ring glow would read as one more green circle in a FFA scrum).
    Safe->SetVisibility(false);
    Preview->SetVisibility(false);
    if (Base) { Base->SetVisibility(false); }
    SafeGlow = LDGroundRing::Glow(*Safe, SafeGlow, false, uint8(LDSliceVfx::ESystem::RingDanger), GetActorLocation(), 0., GlowTint);
    PreviewGlow = LDGroundRing::Glow(*Safe, PreviewGlow, false, uint8(LDSliceVfx::ESystem::RingNext), GetActorLocation(), 0., PreviewColor());
    if (!Runway) { return; }
    if (!bRunwayForwardFixed)
    {
        // Derived from the public match: the turf and the gates the pad's route runs between (never a fixed coordinate).
        const UWorld* World = GetWorld();
        const ALDGameState* State = World ? World->GetGameState<ALDGameState>() : nullptr;
        TArray<FVector, TInlineAllocator<4>> Gates;
        FVector Turf = GetActorLocation();
        if (State)
        {
            Turf = State->PublicMatch.TurfCentreCm;
            for (const FLDDeliveryGateView& Gate : State->PublicMatch.Gates) { Gates.Add(Gate.CentreCm); }
        }
        RunwayForward = LDGroundRing::RunwayForward(GetActorLocation(), Turf, Gates);
    }
    const bool bRelay = LaidRunwayCm <= 0 || FMath::Abs(RadiusCm - LaidRunwayCm) >= 1.
        || FVector2D::DotProduct(RunwayForward, LaidRunwayForward) < FMath::Cos(FMath::DegreesToRadians(2.));
    if (bRelay)
    {
        Runway->ClearInstances();
        TArray<FTransform> Strokes;
        LaidRunwayCm = LDGroundRing::RunwayTransforms(RadiusCm, RunwayForward, Strokes) ? RadiusCm : 0.;
        LaidRunwayForward = RunwayForward;
        for (const FTransform& Stroke : Strokes) { Runway->AddInstance(Stroke); }
    }
    Runway->SetVisibility(LaidRunwayCm > 0);
}

bool ALDShowdownRingMarker::IsBaseShown() const
{
    return Base && Base->IsVisible() && Base->GetInstanceCount() > 0;
}

bool ALDShowdownRingMarker::IsRunwayShown() const
{
    return Runway && Runway->IsVisible() && Runway->GetInstanceCount() > 0;
}

void ALDShowdownRingMarker::ShowSafeTint(const FLinearColor& Tint)
{
    if (SafePaint && SafeTint != Tint)
    {
        SafeTint = Tint;
        SafePaint->SetVectorParameterValue(TEXT("Tint"), Tint);
    }
}

FLinearColor ALDShowdownRingMarker::SafeColor()
{
    // Violet, distinct from the capture states, the dorm blue and the airdrop orange.
    return FLinearColor(.72f, .22f, 1.f);
}

FLinearColor ALDShowdownRingMarker::PreviewColor()
{
    // A muted lilac: quieter than the safe ring, and no broad white on the floor.
    return FLinearColor(.5f, .44f, .72f);
}

bool ALDShowdownRingMarker::IsPreviewShown() const
{
    return Preview && Preview->IsVisible();
}

bool ALDShowdownRingMarker::IsPresentationOnly() const
{
    return LDGroundRing::IsPresentationOnly(Safe) && LDGroundRing::IsPresentationOnly(Preview) && LDGroundRing::IsPresentationOnly(Base)
        && LDGroundRing::IsPresentationOnly(Runway);
}
