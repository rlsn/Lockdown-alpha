#include "World/LDShowdownRingMarker.h"
#include "World/LDCaptureMarker.h"
#include "Character/LDHitVfx.h"
#include "Character/LDImpactFx.h"
#include "Core/LDLog.h"
#include "Components/DecalComponent.h"
#include "Engine/World.h"
#include "Framework/LDGameState.h"
#include "NiagaraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"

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
    // The runway is painted on the ground (a decal never collides, blocks navigation or casts a shadow).
    Runway = CreateDefaultSubobject<UDecalComponent>(TEXT("Runway"));
    RunwayUnder = CreateDefaultSubobject<UDecalComponent>(TEXT("RunwayUnder"));
    for (UDecalComponent* Decal : {Runway.Get(), RunwayUnder.Get()})
    {
        Decal->SetupAttachment(Safe);
        Decal->SetUsingAbsoluteLocation(true);
        Decal->SetUsingAbsoluteRotation(true);
        Decal->SetUsingAbsoluteScale(true);
        // Higher draws later: the teal chevrons over their gold under-stroke, both over the floor's older decals.
        Decal->SortOrder = Decal == Runway ? 2 : 1;
        Decal->FadeScreenSize = 0.f;
        Decal->SetVisibility(false);
    }
    // The plate lies on the road: never collides, affects navigation, casts a shadow or takes the floor's decals.
    Plate = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Plate"));
    Plate->SetupAttachment(Safe);
    Plate->SetUsingAbsoluteLocation(true);
    Plate->SetUsingAbsoluteRotation(true);
    Plate->SetUsingAbsoluteScale(true);
    Plate->SetMobility(EComponentMobility::Movable);
    Plate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Plate->SetCollisionResponseToAllChannels(ECR_Ignore);
    Plate->SetGenerateOverlapEvents(false);
    Plate->SetCanEverAffectNavigation(false);
    Plate->SetCastShadow(false);
    Plate->SetReceivesDecals(false);
    Plate->SetVisibility(false);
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
    if (!LDGroundRing::Paint(*this, *Safe, NewSafe, Error) || !LDGroundRing::Paint(*this, *Preview, NewPreview, Error)
        || (Base && !LDGroundRing::Paint(*this, *Base, NewBase, Error)))
    { return false; }
    SafePaint = NewSafe;
    PreviewPaint = NewPreview;
    BasePaint = NewBase;
    if (BasePaint) { BasePaint->SetVectorParameterValue(TEXT("Tint"), LDGroundRing::ContestedGold()); }
    Grammar = LDGroundRing::GrammarOfKey(InKey);
    LaidBaseCm = LaidRunwayCm = 0;
    LaidRunwayAlong = ShownAlong = FVector::ZeroVector;
    LaidWindScale = -1.f;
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
    HideRunway();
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
    HideRunway();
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

void ALDShowdownRingMarker::HideRunway()
{
    if (Runway) { Runway->SetVisibility(false); }
    if (RunwayUnder) { RunwayUnder->SetVisibility(false); }
    if (Plate) { Plate->SetVisibility(false); }
    if (IsValid(RunwayWind)) { RunwayWind->DestroyComponent(); }
    RunwayWind = nullptr;
    LaidWindScale = -1.f;
}

bool ALDShowdownRingMarker::ShowPlate(double RadiusCm, bool bRelay, float EffectScale)
{
    UWorld* World = GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    UStaticMesh* Mesh = Impacts ? Impacts->PropMesh(LDSliceVfx::EMesh::SpeedPad) : nullptr;
    if (!Plate || !Mesh) { return false; }
    if (!PlateBody || !PlateTrim)
    {
        if (bPlatePaintFailed) { return false; }
        // Body: the flat character paint in dark iron. Trim: the slice material reading tex_slash_edge at the plate's UVs (its
        // white-hot core for the chevrons in Core, its ink band for the fins in Ink).
        const auto Load = [](const FString& Package) { return LoadObject<UObject>(nullptr, *(Package + TEXT(".") + FPackageName::GetShortName(Package))); };
        UMaterialInterface* Iron = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character"));
        UMaterialInterface* Slice = Cast<UMaterialInterface>(Load(LDSliceVfx::Material));
        UTexture2D* Mask = Cast<UTexture2D>(Load(LDSliceVfx::TexturePackage(LDSliceVfx::ETex::SlashEdge)));
        UTexture2D* Noise = Cast<UTexture2D>(Load(LDSliceVfx::TexturePackage(LDSliceVfx::ETex::DissolveNoise)));
        if (!Iron || !Slice || !Mask || !Noise)
        {
            bPlatePaintFailed = true;
            UE_LOG(LogLDContent, Error, TEXT("LD_RUNWAY_PLATE asset=missing paints (character material, slice material or its masks); the chevron decal stands in"));
            return false;
        }
        PlateBody = UMaterialInstanceDynamic::Create(Iron, this);
        PlateTrim = UMaterialInstanceDynamic::Create(Slice, this);
        PlateBody->SetVectorParameterValue(TEXT("Tint"), LDGroundRing::RunwayIron());
        PlateTrim->SetTextureParameterValue(LDSliceVfx::MaskParameter, Mask);
        PlateTrim->SetTextureParameterValue(LDSliceVfx::NoiseParameter, Noise);
        PlateTrim->SetVectorParameterValue(LDSliceVfx::FlipParameter, FLinearColor(1.f, 1.f, 0.f, 1.f));
        PlateTrim->SetVectorParameterValue(LDSliceVfx::ShapeParameter, FLinearColor(-1.f, 2.f, 0.f, 0.f));
        PlateTrim->SetScalarParameterValue(LDSliceVfx::FadeParameter, 1.f);
    }
    if (Plate->GetStaticMesh() != Mesh)
    {
        Plate->SetStaticMesh(Mesh);
        Plate->SetMaterial(0, PlateBody);
        Plate->SetMaterial(1, PlateTrim);
        bRelay = true;
    }
    if (bRelay)
    {
        const FVector Up = LDGroundRing::RunwayPlateRotation(ShownAlong).RotateVector(FVector::UpVector);
        Plate->SetWorldLocationAndRotation(GetActorLocation() + Up * LDGroundRing::RunwayPlateLiftCm, LDGroundRing::RunwayPlateRotation(ShownAlong));
        Plate->SetWorldScale3D(LDGroundRing::RunwayPlateScale(RadiusCm));
    }
    // The breathing light: the chevrons' teal and the fins' gold swell together (HDR, the slice material is unlit).
    const float Breath = LDGroundRing::RunwayBreath(World ? World->GetTimeSeconds() : 0., EffectScale);
    const FLinearColor Teal = LDGroundRing::RunwayTeal() * (2.4f * Breath), Gold = LDGroundRing::RunwayGold() * (1.5f * Breath);
    PlateTrim->SetVectorParameterValue(LDSliceVfx::CoreParameter, FLinearColor(Teal.R, Teal.G, Teal.B, 1.f));
    PlateTrim->SetVectorParameterValue(LDSliceVfx::GlowParameter, FLinearColor(Teal.R, Teal.G, Teal.B, 1.f));
    PlateTrim->SetVectorParameterValue(LDSliceVfx::InkParameter, FLinearColor(Gold.R, Gold.G, Gold.B, 1.f));
    Plate->SetVisibility(true);
    return true;
}

void ALDShowdownRingMarker::ShowRunway(double RadiusCm)
{
    // No circle: the pad is the runway alone (a ring glow would read as one more green circle in a FFA scrum).
    Safe->SetVisibility(false);
    Preview->SetVisibility(false);
    if (Base) { Base->SetVisibility(false); }
    SafeGlow = LDGroundRing::Glow(*Safe, SafeGlow, false, uint8(LDSliceVfx::ESystem::RingDanger), GetActorLocation(), 0., GlowTint);
    PreviewGlow = LDGroundRing::Glow(*Safe, PreviewGlow, false, uint8(LDSliceVfx::ESystem::RingNext), GetActorLocation(), 0., PreviewColor());
    if (!Runway || !RunwayUnder || !FMath::IsFinite(RadiusCm) || RadiusCm <= 40.)
    {
        HideRunway();
        return;
    }
    UWorld* World = GetWorld();
    if (bRunwayForwardFixed) { ShownAlong = FVector(RunwayForward, 0.); }
    else
    {
        // The road's forward the authority seated the pad with (public match), else derived from the turf and the gates.
        const ALDGameState* State = World ? World->GetGameState<ALDGameState>() : nullptr;
        TArray<FVector, TInlineAllocator<4>> Gates;
        FVector Turf = GetActorLocation();
        if (State)
        {
            Turf = State->PublicMatch.TurfCentreCm;
            for (const FLDDeliveryGateView& Gate : State->PublicMatch.Gates) { Gates.Add(Gate.CentreCm); }
            ShownAlong = LDGroundRing::RunwayAlong(GetActorLocation(), State->PublicMatch.Showdown, Turf, Gates);
        }
        else { ShownAlong = FVector(LDGroundRing::RunwayForward(GetActorLocation(), Turf, Gates), 0.); }
        RunwayForward = FVector2D(ShownAlong).GetSafeNormal();
    }
    const bool bRelay = LaidRunwayCm <= 0 || FMath::Abs(RadiusCm - LaidRunwayCm) >= 1.
        || FVector::DotProduct(ShownAlong, LaidRunwayAlong) < FMath::Cos(FMath::DegreesToRadians(2.));
    LaidRunwayCm = RadiusCm;
    LaidRunwayAlong = ShownAlong;
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    const float EffectScale = Impacts ? Impacts->LocalEffectScale() : 1.f;
    // The plate is the runway; its decal stands in only while the plate is not imported.
    const bool bPlate = FApp::CanEverRender() && ShowPlate(RadiusCm, bRelay, EffectScale);
    if (!bPlate)
    {
        if (Plate) { Plate->SetVisibility(false); }
        if (!RunwayPaint && !bRunwayPaintFailed)
        {
            FString Error;
            RunwayPaint = LDGroundRing::RunwayDecalPaint(*this, LDGroundRing::RunwayTeal(), LDGroundRing::RunwayGold(), Error);
            RunwayUnderPaint = RunwayPaint ? LDGroundRing::RunwayDecalPaint(*this, LDGroundRing::RunwayGold(), LDGroundRing::RunwayGold(), Error) : nullptr;
            if (!RunwayPaint || !RunwayUnderPaint)
            {
                bRunwayPaintFailed = true;
                UE_LOG(LogLDContent, Error, TEXT("LD_RUNWAY_DECAL_UNAVAILABLE %s"), *Error);
            }
            else
            {
                Runway->SetDecalMaterial(RunwayPaint);
                RunwayUnder->SetDecalMaterial(RunwayUnderPaint);
            }
        }
        if (RunwayPaint && RunwayUnderPaint && bRelay)
        {
            // The gold under-stroke a little larger and trailing behind the teal chevrons: a two-tone spray along the road.
            const FRotator Rotation = LDGroundRing::RunwayDecalRotation(ShownAlong);
            const FVector Size = LDGroundRing::RunwayDecalSize(RadiusCm);
            Runway->SetWorldLocationAndRotation(GetActorLocation(), Rotation);
            Runway->DecalSize = Size;
            RunwayUnder->SetWorldLocationAndRotation(GetActorLocation() - ShownAlong * (Size.Y * .12), Rotation);
            RunwayUnder->DecalSize = FVector(Size.X, Size.Y * 1.06, Size.Z * 1.12);
            Runway->MarkRenderStateDirty();
            RunwayUnder->MarkRenderStateDirty();
        }
    }
    Runway->SetVisibility(!bPlate && RunwayPaint != nullptr);
    RunwayUnder->SetVisibility(!bPlate && RunwayUnderPaint != nullptr);
    // A low fast air flow along the road over the pad, towards the gate (the dash's wake: air streaks and torn-up dust),
    // under the local player's effect scale; none where effects are off.
    if (!Impacts || EffectScale <= 0.f)
    {
        if (IsValid(RunwayWind)) { RunwayWind->DestroyComponent(); }
        RunwayWind = nullptr;
        LaidWindScale = -1.f;
        return;
    }
    if (bRelay || !IsValid(RunwayWind) || LaidWindScale != EffectScale)
    {
        const FVector Up = LDGroundRing::RunwayPlateRotation(ShownAlong).RotateVector(FVector::UpVector);
        const double HalfLength = LDGroundRing::RunwayDecalSize(RadiusCm).Y;
        // DashWake streaks fly 60-130 cm over its Start, spawned behind it: Start sinks under the pad's front so they skim the
        // plate low and run its length.
        const FVector Start = GetActorLocation() + ShownAlong * HalfLength - Up * LDGroundRing::RunwayWindSinkCm;
        RunwayWind = Impacts->ShowLoop(*Safe, RunwayWind, LDSliceVfx::ESystem::DashWake, Start, Start + ShownAlong * 100.,
            LDGroundRing::RunwayTeal(), float(LDGroundRing::RunwayDecalSize(RadiusCm).Z * .5), 1.4f * FMath::Clamp(EffectScale, .45f, 1.f), 1.e4f, false);
        LaidWindScale = EffectScale;
    }
}

bool ALDShowdownRingMarker::IsBaseShown() const
{
    return Base && Base->IsVisible() && Base->GetInstanceCount() > 0;
}

bool ALDShowdownRingMarker::IsRunwayShown() const
{
    return IsRunwayPlateShown() || (Runway && Runway->IsVisible() && Runway->GetDecalMaterial() != nullptr);
}

bool ALDShowdownRingMarker::IsRunwayPlateShown() const
{
    return Plate && Plate->IsVisible() && Plate->GetStaticMesh() != nullptr;
}

bool ALDShowdownRingMarker::IsRunwayWindShown() const
{
    return IsValid(RunwayWind);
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
        && LDGroundRing::IsPresentationOnly(Plate);
}
