#include "World/LDAirdropMarker.h"
#include "World/LDCaptureMarker.h"
#include "World/LDObjectiveProps.h"
#include "Art/LDArtSubsystem.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "UI/LDAimDecals.h"

ALDAirdropMarker::ALDAirdropMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
    SetCanBeDamaged(false);
    Ring = LDGroundRing::Create(*this, TEXT("Ring"));
    RootComponent = Ring;
    Crate = LDGroundRing::Create(*this, TEXT("Crate"));
    Crate->SetupAttachment(Ring);
    Beacon = LDGroundRing::Create(*this, TEXT("Beacon"));
    Beacon->SetupAttachment(Ring);
    for (UPrimitiveComponent* Chords : {static_cast<UPrimitiveComponent*>(Ring.Get()), static_cast<UPrimitiveComponent*>(Beacon.Get())})
    {
        Chords->SetRenderInMainPass(false);
        Chords->SetRenderInDepthPass(false);
        Chords->SetCastShadow(false);
    }
}

void ALDAirdropMarker::SyncArt()
{
    const bool bRing = Ring && Ring->IsVisible() && Radius > 1.;
    bool bRingShown = false;
    if (bRing)
    {
        UTexture* Cobalt = LDAimDecal::CobaltRingTexture();
        LDAimDecal::FDecalArt Art;
        Art.Texture = Cobalt ? Cobalt : LDAimDecal::TrackedTexture(TEXT("T_Vfx_Center_Ring02"));
        Art.Tile = Cobalt ? .5f : 1.f;
        Art.Ink = LDAimDecal::LitInk(ArtInk);
        Art.Opacity = .95f;
        Art.Sort = 3;
        bRingShown = LDAimDecal::LayDecal(*Ring, RingArt, Radius / (Cobalt ? LDAimDecal::CobaltRingRim : LDAimDecal::RingRimFraction), FVector(0, 0, 4), Art);
        LDAimDecal::StandWall(*Ring, RingWall, Radius, 60., LDAimDecal::LitInk(ArtInk) * .4f, .85f, .5f, 2.2f);
    }
    if (IsValid(RingArt)) { RingArt->SetVisibility(bRingShown); }
    if (IsValid(RingWall)) { RingWall->SetVisibility(bRingShown); }
    // The announced drop: a light pillar falling from the sky onto its landing (the beacon's place and height).
    const bool bPillar = IsBeaconVisible() && LDAimDecal::StandWall(*Ring, Pillar, PillarRadiusCm, BeaconHeightCm,
        LDAimDecal::LitInk(ArtInk) * .3f, .6f, -1.2f, 1.6f);
    if (IsValid(Pillar)) { Pillar->SetVisibility(bPillar); }
}

bool ALDAirdropMarker::LayBeacon(FString& Error, const FLinearColor& Ink)
{
    // 3D: while the drop is only announced a thin dim beacon column stands over its landing point, so the 15 s wait reads.
    if (!Beacon || !Beacon->GetStaticMesh()) { return true; }
    UMaterialInstanceDynamic* NewPaint = nullptr;
    if (!LDGroundRing::Paint(*this, *Beacon, NewPaint, Error)) { return false; }
    BeaconPaint = NewPaint;
    BeaconPaint->SetVectorParameterValue(TEXT("Tint"), Ink * .55f);
    Beacon->ClearInstances();
    Beacon->AddInstance(BeaconTransform());
    return true;
}

FTransform ALDAirdropMarker::BeaconTransform()
{
    // The engine cube (100 cm) scaled to a BeaconWidthCm square column BeaconHeightCm tall standing on the ground.
    return FTransform(FRotator::ZeroRotator, FVector(0., 0., BeaconHeightCm * .5),
        FVector(BeaconWidthCm / 100., BeaconWidthCm / 100., BeaconHeightCm / 100.));
}

bool ALDAirdropMarker::Build(const FLDAirdropView& View, double RadiusCm, uint32 InGeneration, FString& Error)
{
    // #97: the landed crate is the catalog's crate prop with its own art materials; without the catalog no crate is drawn.
    // Phase 5A 天降外卖: the takeaway bag (LDObjectiveProps::AirdropBag) when the catalog has it, else that crate.
    const FLDArtResolved* Art = ULDArtSubsystem::Get(this);
    if (!InGeneration || !View.Serial || View.Phase == ELDAirdropPhase::None || View.PositionCm.ContainsNaN()
        || !Crate || !Art || !Art->AirdropCrate || !Art->AirdropCrate->Mesh || !LDGroundRing::Lay(Ring, RadiusCm))
    {
        Error = TEXT("The airdrop marker needs a public drop, the match generation, the art crate, the cooked ring mesh and a positive approved radius.");
        return false;
    }
    UMaterialInstanceDynamic* NewRing = nullptr;
    if (!LDGroundRing::Paint(*this, *Ring, NewRing, Error)) { return false; }
    RingPaint = NewRing;
    RingPaint->SetVectorParameterValue(TEXT("Tint"), Color());
    ArtInk = Color();
    UStaticMesh* Mesh = Art->AirdropCrate->Mesh;
    FTransform Placement = Art->AirdropTransform;
    // The catalog's airdrop prop already is the bag: its own footprint transform. Otherwise the bag stands on its footprint centre.
    if (Art->AirdropCrate->Id != LDObjectiveProps::AirdropBag)
    {
        if (UStaticMesh* Bag = LDObjectiveProps::FindMesh(*this, LDObjectiveProps::AirdropBag, TEXT("the landed airdrop (crate)")))
        {
            Mesh = Bag;
            Placement = LDObjectiveProps::OnFootprint(Bag->GetBoundingBox(), FTransform::Identity);
        }
    }
    Crate->SetStaticMesh(Mesh);
    Crate->EmptyOverrideMaterials();
    Crate->ClearInstances();
    Crate->AddInstance(Placement);
    if (!LayBeacon(Error, Color())) { return false; }
    Center = View.PositionCm;
    Radius = RadiusCm;
    Generation = InGeneration;
    Serial = View.Serial;
    SetActorLocationAndRotation(Center, FRotator::ZeroRotator);
    ShowPhase(View.Phase);
    Error.Reset();
    return true;
}

void ALDAirdropMarker::ShowPhase(ELDAirdropPhase Phase)
{
    Shown = Phase;
    const bool bOnGround = Phase == ELDAirdropPhase::Announced || Phase == ELDAirdropPhase::Landed;
    Ring->SetVisibility(bOnGround);
    Crate->SetVisibility(Phase == ELDAirdropPhase::Landed);
    if (Beacon) { Beacon->SetVisibility(Phase == ELDAirdropPhase::Announced && Beacon->GetInstanceCount() > 0); }
    SyncArt();
}

bool ALDAirdropMarker::BuildEscort(const FVector& BoxCm, double RadiusCm, uint32 InGeneration, uint64 InSerial, FString& Error)
{
    const FLDArtResolved* Art = ULDArtSubsystem::Get(this);
    if (!InGeneration || !InSerial || BoxCm.ContainsNaN() || !Crate || !Art || !Art->AirdropCrate || !Art->AirdropCrate->Mesh
        || !LDGroundRing::Lay(Ring, RadiusCm))
    {
        Error = TEXT("The escort box marker needs the public box, the match generation, the art crate, the cooked ring mesh and a positive radius.");
        return false;
    }
    UMaterialInstanceDynamic* NewRing = nullptr;
    if (!LDGroundRing::Paint(*this, *Ring, NewRing, Error)) { return false; }
    RingPaint = NewRing;
    RingPaint->SetVectorParameterValue(TEXT("Tint"), EscortColor());
    ArtInk = EscortColor();
    // Phase 5A: the black box is the catalog's escort case on its footprint centre; without it the airdrop crate stands in.
    UStaticMesh* Mesh = Art->AirdropCrate->Mesh;
    FTransform Placement = Art->AirdropTransform;
    if (UStaticMesh* Case = LDObjectiveProps::FindMesh(*this, LDObjectiveProps::EscortCase, TEXT("the black box on the ground (airdrop crate)")))
    {
        Mesh = Case;
        Placement = LDObjectiveProps::OnFootprint(Case->GetBoundingBox(), FTransform::Identity);
    }
    Crate->SetStaticMesh(Mesh);
    Crate->EmptyOverrideMaterials();
    Crate->ClearInstances();
    Crate->AddInstance(Placement);
    // 3D: the announced F3 box point gets the same dim beacon in hazard yellow until the box appears.
    if (!LayBeacon(Error, EscortColor())) { return false; }
    Center = BoxCm;
    Radius = RadiusCm;
    Generation = InGeneration;
    Serial = InSerial;
    SetActorLocationAndRotation(Center, FRotator::ZeroRotator);
    ShowPhase(ELDAirdropPhase::Landed);
    Error.Reset();
    return true;
}

void ALDAirdropMarker::MoveTo(const FVector& At)
{
    if (At.ContainsNaN() || At.Equals(Center, .5)) { return; }
    Center = At;
    SetActorLocation(Center);
}

bool ALDAirdropMarker::EscortCrateShown(const FLDObjectiveView& Row)
{
    return Row.Kind == ELDObjectiveKind::Escort && Row.Phase == ELDObjectivePhase::Open && !Row.Carrier.IsValid();
}

void ALDAirdropMarker::ShowEscortCrate(bool bShow)
{
    if (Crate && Crate->IsVisible() != bShow) { Crate->SetVisibility(bShow); }
}

void ALDAirdropMarker::ShowEscortAnnounced(bool bAnnounced)
{
    if (Beacon) { Beacon->SetVisibility(bAnnounced && Beacon->GetInstanceCount() > 0); }
    if (bAnnounced) { ShowEscortCrate(false); }
    SyncArt();
}

FLinearColor ALDAirdropMarker::EscortColor()
{
    // Industrial hazard yellow (LDBroadcast::HazardYellow), apart from the final's gold emblem.
    return FLinearColor(FColor(0xF2, 0xB8, 0x00));
}

FLinearColor ALDAirdropMarker::Color()
{
    // Warm orange, distinct from the capture states and the dorm blue.
    return FLinearColor(1.f, .45f, .05f);
}

bool ALDAirdropMarker::IsCrateVisible() const
{
    return Crate && Crate->IsVisible();
}

bool ALDAirdropMarker::IsPresentationOnly() const
{
    return LDGroundRing::IsPresentationOnly(Ring) && LDGroundRing::IsPresentationOnly(Crate) && LDGroundRing::IsPresentationOnly(Beacon);
}

bool ALDAirdropMarker::IsBeaconVisible() const
{
    return Beacon && Beacon->IsVisible() && Beacon->GetInstanceCount() > 0;
}
