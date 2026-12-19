#include "World/LDShowdownRingMarker.h"
#include "World/LDCaptureMarker.h"
#include "World/LDObjectiveProps.h"
#include "Art/LDArtCatalog.h"
#include "Character/LDHitVfx.h"
#include "Character/LDImpactFx.h"
#include "Core/LDLog.h"
#include "Components/DecalComponent.h"
#include "Engine/World.h"
#include "Framework/LDGameState.h"
#include "NiagaraComponent.h"
#include "Region/LDMapRegistry.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDHUDModel.h"
#include "UI/LDAimDecals.h"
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
    // The chords keep the circle's geometry and visibility (its rules and checks read them); the art below is what renders.
    for (UPrimitiveComponent* Chords : {static_cast<UPrimitiveComponent*>(Safe.Get()), static_cast<UPrimitiveComponent*>(Preview.Get()),
        static_cast<UPrimitiveComponent*>(Base.Get())})
    {
        Chords->SetRenderInMainPass(false);
        Chords->SetRenderInDepthPass(false);
        Chords->SetCastShadow(false);
    }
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
    Prop = LDObjectiveProps::CreateFixture(*this, TEXT("Fixture"));
    Prop->SetupAttachment(Safe);
    Prop->SetUsingAbsoluteLocation(true);
    Prop->SetUsingAbsoluteRotation(true);
    Prop->SetUsingAbsoluteScale(true);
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
    HideFixture();
    SyncArt();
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

void ALDShowdownRingMarker::SyncArt()
{
    // A circle in its tint: the art ring on its radius (Cobalt's clean ring where installed) and a wall standing on it.
    const auto One = [this](TObjectPtr<UDecalComponent>& Art, TObjectPtr<UStaticMeshComponent>& Wall, bool bShown, double RadiusCm,
        const FLinearColor& Tint, int32 Sort)
    {
        bShown = bShown && FMath::IsFinite(RadiusCm) && RadiusCm > 1.;
        if (bShown)
        {
            UTexture* Cobalt = LDAimDecal::CobaltRingTexture();
            LDAimDecal::FDecalArt Ring;
            Ring.Texture = Cobalt ? Cobalt : LDAimDecal::TrackedTexture(TEXT("T_Vfx_Center_Ring02"));
            Ring.Tile = Cobalt ? .5f : 1.f;
            Ring.Ink = LDAimDecal::LitInk(Tint.CopyWithNewOpacity(1.f));
            Ring.Opacity = .95f;
            Ring.Sort = Sort;
            bShown = LDAimDecal::LayDecal(*Safe, Art, RadiusCm / (Cobalt ? LDAimDecal::CobaltRingRim : LDAimDecal::RingRimFraction),
                FVector(0, 0, 4), Ring);
            LDAimDecal::StandWall(*Safe, Wall, RadiusCm, 70., LDAimDecal::LitInk(Tint.CopyWithNewOpacity(1.f)) * .4f, .8f, .45f, 2.2f);
        }
        if (IsValid(Art)) { Art->SetVisibility(bShown); }
        if (IsValid(Wall)) { Wall->SetVisibility(bShown); }
    };
    One(SafeArt, SafeWall, Safe && Safe->IsVisible(), SafeRadius, SafeTint, 3);
    One(PreviewArt, PreviewWall, Preview && Preview->IsVisible(), PreviewRadius, PreviewColor(), 4);
}

void ALDShowdownRingMarker::Show(double SafeRadiusCm, bool bPreview, double PreviewRadiusCm)
{
    SafeRadius = SafeRadiusCm;
    PreviewRadius = PreviewRadiusCm;
    if (Grammar == LDGroundRing::EGrammar::Runway)
    {
        HideFixture();
        ShowRunway(SafeRadiusCm);
        SyncArt();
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
    ShowFixture(Safe->IsVisible() ? SafeRadiusCm : Preview->IsVisible() ? PreviewRadiusCm : 0.);
    SyncArt();
}

void ALDShowdownRingMarker::HideFixture()
{
    if (Prop) { Prop->SetVisibility(false); }
    Fixture = EFixture::None;
    PropLaidCm = 0;
    PropGlow = PropTint = FLinearColor(-1.f, -1.f, -1.f, -1.f);
}

void ALDShowdownRingMarker::ShowFixture(double RadiusCm)
{
    UWorld* World = GetWorld();
    const ALDGameState* State = World ? World->GetGameState<ALDGameState>() : nullptr;
    if (!Prop || !State || Grammar != LDGroundRing::EGrammar::Contested || !FMath::IsFinite(RadiusCm) || RadiusCm <= 0.
        || State->PublicMatch.Generation != Generation)
    {
        HideFixture();
        return;
    }
    const FLDPublicMatchView& Public = State->PublicMatch;
    // The circle is a gate's (ULDHUD::SyncGateRings keys them from MAX_uint32 down) or an objective row's, told by its centre.
    EFixture Want = EFixture::None;
    const FLDObjectiveView* Goal = nullptr;
    FVector Toward = Centre;
    if (Key >= 0xFFFFFF00u)
    {
        if (Public.Gates.ContainsByPredicate([this](const FLDDeliveryGateView& Gate) { return FVector::Dist2D(Gate.CentreCm, Centre) <= 1.; }))
        {
            Want = EFixture::Gate;
            Toward = Public.TurfCentreCm;
        }
    }
    else if ((Goal = Public.Objectives.FindByPredicate([this](const FLDObjectiveView& Row)
        { return Row.IsLive() && FVector::Dist2D(Row.CentreCm, Centre) <= 1.; })) != nullptr)
    {
        if (Goal->Kind == ELDObjectiveKind::MiniFlag) { Want = EFixture::Flag; }
        // 3D: the announced dock already stands, dark on standby, so the 10 s notice has its fixture.
        else if (Goal->Kind == ELDObjectiveKind::Escort && (Goal->Phase == ELDObjectivePhase::Open || Goal->Phase == ELDObjectivePhase::Announced))
        {
            Want = EFixture::Dock;
            Toward = Goal->OriginCm;
        }
    }
    if (Want == EFixture::None)
    {
        HideFixture();
        return;
    }
    if (Want != Fixture)
    {
        HideFixture();
        const TCHAR* Id = Want == EFixture::Gate ? LDObjectiveProps::GateTurnstile : Want == EFixture::Dock ? LDObjectiveProps::EscortDock
            : LDObjectiveProps::MiniflagBanner;
        const TCHAR* Use = Want == EFixture::Gate ? TEXT("the delivery gate (its ring only)") : Want == EFixture::Dock ? TEXT("the F3 dock (its ring only)")
            : TEXT("the mini flag (its ring only)");
        Fixture = Want;
        UStaticMesh* Mesh = LDObjectiveProps::FindMesh(*this, Id, Use);
        if (!Mesh || !LDObjectiveProps::Dress(*Prop, Mesh))
        {
            Prop->SetStaticMesh(nullptr);
            return;
        }
        PropBounds = Mesh->GetBoundingBox();
    }
    if (!Prop->GetStaticMesh()) { return; }
    if (PropLaidCm <= 0. || FMath::Abs(RadiusCm - PropLaidCm) >= 1. || !PropToward.Equals(Toward, 1.))
    {
        // The gate and the dock stand on their circle's edge facing its centre; the flag stands in its middle.
        FTransform Placement = Want == EFixture::Flag ? FTransform(Centre) : LDObjectiveProps::EdgeFacingCentre(Centre, RadiusCm, Toward);
        const ULDMapRegistry* Registry = World->GetSubsystem<ULDMapRegistry>();
        FVector Surface;
        if (Registry && Registry->ResolveWalkableGround(FVector2D(Placement.GetTranslation()), Surface))
        { Placement.SetTranslation(FVector(Placement.GetTranslation().X, Placement.GetTranslation().Y, Surface.Z)); }
        Prop->SetWorldTransform(LDObjectiveProps::OnFootprint(PropBounds, Placement));
        PropLaidCm = RadiusCm;
        PropToward = Toward;
    }
    const double Seconds = World->GetTimeSeconds();
    FLinearColor Glow = FLinearColor::Black;
    if (Want == EFixture::Gate)
    {
        // A1: a kill pushing the read on bursts the gate gold once (with gold sparks); a match-point carry quickens its breath.
        const FLDEmblemView* Read = Public.Emblems.IsEmpty() ? nullptr : &Public.Emblems[0];
        const int64 DueAtMs = Read && Read->Carrier.IsValid() ? Read->DeliverDueAtMs : 0;
        const uint32 Serial = Read ? Read->Serial : 0;
        if (Serial == SeenDueSerial && LDObjectiveProps::IsReadPushed(SeenDueAtMs, DueAtMs))
        {
            GateBurstAt = Seconds;
            if (ULDImpactFxSubsystem* Impacts = World->GetSubsystem<ULDImpactFxSubsystem>())
            { Impacts->Kit(Prop->GetComponentLocation() + FVector(0., 0., 60.), LDHitVfx::ImmuneSparksOf(1.f), *this); }
        }
        SeenDueSerial = Serial;
        SeenDueAtMs = DueAtMs;
        Glow = LDObjectiveProps::GateGlow(LDObjectiveProps::GateRead(Public), Seconds, !LDHUD::MatchPointCarriers(Public).IsEmpty(),
            GateBurstAt >= 0. ? Seconds - GateBurstAt : -1.);
    }
    else if (Want == EFixture::Dock)
    {
        // The open dock keeps a faint green light; a running read swells it.
        const LDObjectiveProps::ERead Read = LDObjectiveProps::DockRead(*Goal);
        Glow = Goal->Phase == ELDObjectivePhase::Announced ? LDBroadcast::DockGreen * DockStandbyGlow
            : Read == LDObjectiveProps::ERead::Idle ? LDBroadcast::DockGreen * .3f : LDObjectiveProps::ReadGlow(Read, Seconds, LDBroadcast::DockGreen);
    }
    else
    {
        const FLinearColor Tint = LDObjectiveProps::FlagTint(*Goal, State->DemoLobby);
        if (!Tint.Equals(PropTint, 1.e-3f))
        {
            PropTint = Tint;
            // The cloth takes the faction colour; a banner without a named cloth slot glows faintly in it instead.
            bool bCloth = false;
            const TArray<FName> Slots = Prop->GetMaterialSlotNames();
            for (int32 Index = 0; Index < Slots.Num(); ++Index)
            {
                if (!LDObjectiveProps::IsTintSlotName(Slots[Index].ToString())) { continue; }
                if (auto* Paint = Cast<UMaterialInstanceDynamic>(Prop->GetMaterial(Prop->GetMaterialIndex(Slots[Index]))))
                {
                    Paint->SetVectorParameterValue(ULDArtCatalog::TintParameter, Tint);
                    bCloth = true;
                }
            }
            PropGlow = FLinearColor(-1.f, -1.f, -1.f, -1.f);
            Glow = bCloth || Tint.Equals(LDObjectiveProps::FlagNeutral(), 1.e-3f) ? FLinearColor::Black : Tint * .3f;
        }
        else { Glow = PropGlow; }
    }
    if (!Glow.Equals(PropGlow, 1.e-3f))
    {
        PropGlow = Glow;
        LDObjectiveProps::SetGlow(*Prop, Glow);
    }
    Prop->SetVisibility(true);
}

bool ALDShowdownRingMarker::IsFixtureShown() const
{
    return Prop && Prop->IsVisible() && Prop->GetStaticMesh() != nullptr;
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
    // The breathing light: the chevrons' teal and the fins' gold swell together (HDR, the slice material is unlit); A1: faster
    // while a match-point contender carries the emblem.
    const ALDGameState* State = World ? World->GetGameState<ALDGameState>() : nullptr;
    const bool bMatchPoint = State && State->PublicMatch.Generation == Generation && !LDHUD::MatchPointCarriers(State->PublicMatch).IsEmpty();
    const double BreathClock = (World ? World->GetTimeSeconds() : 0.) * (bMatchPoint ? LDObjectiveProps::MatchPointBreathScale : 1.);
    const float Breath = LDGroundRing::RunwayBreath(BreathClock, EffectScale);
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
        SyncArt();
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
        && LDGroundRing::IsPresentationOnly(Plate) && LDGroundRing::IsPresentationOnly(Prop);
}
