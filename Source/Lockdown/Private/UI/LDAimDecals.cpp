#include "UI/LDAimDecals.h"

#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SplineMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "UI/LDHUD.h"
#include "World/LDCaptureMarker.h"

DEFINE_LOG_CATEGORY_STATIC(LogLDAimDecals, Log, All);

namespace
{
    // The owner's tracked decal library (always there) and the local Fab store's Cobalt pieces (each one optional).
    // The art decal material (Scripts/MakeAimDecalMaterial.py): one texture stamped, turning or flowing, in an HDR ink.
    const TCHAR* const AimRingDecalPath = TEXT("/Game/Lockdown/Art/VFX/Aim/M_LDAimArt");
    const TCHAR* const AimBeltDecalPath = TEXT("/Game/Lockdown/Art/VFX/Aim/M_LDAimArt");
    const TCHAR* const AimTrackedFlow = TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Mark_Arrow03");
    const TCHAR* const AimTrackedRune = TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Ring_Spell_04");
    const TCHAR* const AimTrackedGear = TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Circle_Gear");
    const TCHAR* const AimTrackedReach = TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Center_Ring02");
    const TCHAR* const AimTrackedUnder = TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_circle02");
    const TCHAR* const AimTrackedLock = TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Circle_06");
    const TCHAR* const AimTrackedTip = TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Mark_Arrow05");
    const TCHAR* const AimTrackedSoftRing = TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Ring_Spell_11");
    // The standing pieces (Scripts/MakeAimDecalMaterial.py): the wall cylinder, the arc ribbon and their additive material.
    const TCHAR* const AimWallMesh = TEXT("/Game/Lockdown/Art/VFX/Aim/SM_LDAimCylinder");
    const TCHAR* const AimRibbonMesh = TEXT("/Game/Lockdown/Art/VFX/Aim/SM_LDAimRibbon");
    const TCHAR* const AimWallMaterial = TEXT("/Game/Lockdown/Art/VFX/Aim/M_LDAimWall");
    const TCHAR* const AimCobaltFlow = TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Textures/T_CVX_BeamFlow");
    // Cobalt's 2x2 ring atlases: the clean thin ring (first cell) and the double ring with stars (the halo sheet's third cell).
    const TCHAR* const AimCobaltRings = TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Textures/T_CVX_P_Rings_2x2");
    const TCHAR* const AimCobaltHalos = TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Textures/T_CVX_P_Halos_2x2");
    const TCHAR* const AimCobaltAura = TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Healing_Aura_Seraph");
    const TCHAR* const AimCobaltAuraGold = TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Healing_Aura_Radiant");
    const TCHAR* const AimCobaltAuraGreen = TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Niagara/Holy/NS_CVX_Holy_Healing_Aura_Dawn");

    template <typename T>
    T* AimLoadByPath(const TCHAR* Package)
    {
        if (!FPackageName::DoesPackageExist(Package)) { return nullptr; }
        return LoadObject<T>(nullptr, *FString::Printf(TEXT("%s.%s"), Package, *FPackageName::GetShortName(Package)));
    }


    const FName AimRingTexName(TEXT("RingTex")), AimBeltTexName(TEXT("RingTex")), AimMainName(TEXT("MainColor")), AimBlackName(TEXT("BlackColor")),
        AimOpacityName(TEXT("Opacity")), AimSpinName(TEXT("RotateSpeed")), AimTileName(TEXT("TileU")), AimPanName(TEXT("PanU")), AimTileVName(TEXT("TileV")), AimPanVName(TEXT("PanV")),
        AimCellUName(TEXT("CellU")), AimCellVName(TEXT("CellV")), AimDiscName(TEXT("DiscSoft")),
        AimConeCosName(TEXT("ConeCos")), AimConeEdgeName(TEXT("ConeEdge")), AimWallTexName(TEXT("WallTex")), AimModeName(TEXT("Mode")),
        AimWallPanName(TEXT("Pan")), AimFadePowerName(TEXT("FadePower"));
}

FLinearColor LDAimDecal::LitInk(const FLinearColor& Preview)
{
    // The art decal is emissive. Every channel over about 1.8 would tone-map to white, so the hue is purified first: each
    // channel against the strongest, cubed (a cyan 0.3 / 0.8 / 1 becomes about 0.03 / 0.5 / 1), then lit to Gain.
    // A near-grey ink (a plain cast) has no hue to purify: it takes the aim indicator's cyan instead.
    constexpr float Gain = 4.2f;
    const float Alpha = FMath::Clamp(Preview.A, 0.f, 1.f);
    float Peak = FMath::Max3(Preview.R, Preview.G, Preview.B);
    if (Peak <= KINDA_SMALL_NUMBER) { return FLinearColor(0.f, 0.f, 0.f, Alpha); }
    const float Saturation = (Peak - FMath::Min3(Preview.R, Preview.G, Preview.B)) / Peak;
    const FLinearColor Hued = FMath::Lerp(FLinearColor(.36f, .84f, .98f, 1.f) * Peak, Preview, FMath::Clamp(Saturation / .3f, 0.f, 1.f));
    Peak = FMath::Max3(Hued.R, Hued.G, Hued.B);
    const auto Pure = [Peak](float Channel) { const float Share = FMath::Clamp(Channel / Peak, 0.f, 1.f); return Share * Share * Share * Gain; };
    return FLinearColor(Pure(Hued.R), Pure(Hued.G), Pure(Hued.B), Alpha);
}

FLinearColor LDAimDecal::UnderInk(const FLinearColor& Preview)
{
    // A deep blue-violet with a breath of the mark's hue (never a black outline, VFX.md §1).
    return FLinearColor(.008f + Preview.R * .006f, .012f + Preview.G * .006f, .028f + Preview.B * .008f, 1.f);
}

UTexture* LDAimDecal::TrackedTexture(const TCHAR* Name)
{
    static TMap<FName, TWeakObjectPtr<UTexture>> Known;
    if (UTexture* Kept = Known.FindRef(FName(Name)).Get()) { return Kept; }
    UTexture* Found = AimLoadByPath<UTexture>(*(FString(TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/")) + Name));
    if (Found) { Known.Add(FName(Name), Found); }
    return Found;
}

UTexture* LDAimDecal::CobaltRingTexture()
{
    static TWeakObjectPtr<UTexture> Kept;
    static bool bTried = false;
    if (!Kept.IsValid() && !bTried) { bTried = true; Kept = AimLoadByPath<UTexture>(AimCobaltRings); }
    return Kept.Get();
}

bool LDAimDecal::LayDecal(USceneComponent& Parent, TObjectPtr<UDecalComponent>& Slot, double Half, const FVector& Offset, const FDecalArt& Art)
{
    static TWeakObjectPtr<UMaterialInterface> Material;
    if (!Material.IsValid()) { Material = AimLoadByPath<UMaterialInterface>(AimRingDecalPath); }
    if (!Material.IsValid() || !Art.Texture || !FApp::CanEverRender()) { return false; }
    if (!IsValid(Slot))
    {
        Slot = NewObject<UDecalComponent>(Parent.GetOwner(), NAME_None, RF_Transient);
        Slot->SetupAttachment(&Parent);
        Slot->SetUsingAbsoluteScale(true);
        Slot->SetFadeScreenSize(0.f);
        Slot->SetCanEverAffectNavigation(false);
        Slot->SetDecalMaterial(UMaterialInstanceDynamic::Create(Material.Get(), Parent.GetOwner()));
        Slot->RegisterComponent();
    }
    UMaterialInstanceDynamic* Paint = Cast<UMaterialInstanceDynamic>(Slot->GetDecalMaterial());
    if (!Paint) { return false; }
    Paint->SetTextureParameterValue(AimRingTexName, Art.Texture);
    Paint->SetVectorParameterValue(AimMainName, Art.Ink);
    Paint->SetVectorParameterValue(AimBlackName, UnderInk(Art.Ink));
    Paint->SetScalarParameterValue(AimOpacityName, FMath::Clamp(Art.Opacity, 0.f, 1.f));
    Paint->SetScalarParameterValue(AimSpinName, Art.Spin);
    Paint->SetScalarParameterValue(AimTileName, Art.Tile);
    Paint->SetScalarParameterValue(AimTileVName, Art.Tile);
    Paint->SetScalarParameterValue(AimDiscName, Art.Disc);
    Paint->SetScalarParameterValue(AimConeCosName, Art.ConeCos);
    Paint->SetScalarParameterValue(AimConeEdgeName, Art.ConeEdge);
    if (Slot->SortOrder != Art.Sort) { Slot->SetSortOrder(Art.Sort); }
    Slot->SetRelativeLocationAndRotation(Offset, LDGroundRing::RunwayDecalRotation(FVector::ForwardVector));
    const FVector Size(DepthCm, Half, Half);
    if (!Slot->DecalSize.Equals(Size, .01))
    {
        Slot->DecalSize = Size;
        Slot->MarkRenderStateDirty();
    }
    return true;
}

bool LDAimDecal::StandWall(USceneComponent& Parent, TObjectPtr<UStaticMeshComponent>& Slot, double Radius, double Height,
    const FLinearColor& Ink, float Opacity, float Pan, float FadePower, UTexture* Texture)
{
    static TWeakObjectPtr<UStaticMesh> Mesh;
    static TWeakObjectPtr<UMaterialInterface> Material;
    if (!Mesh.IsValid()) { Mesh = AimLoadByPath<UStaticMesh>(AimWallMesh); }
    if (!Material.IsValid()) { Material = AimLoadByPath<UMaterialInterface>(AimWallMaterial); }
    if (!Mesh.IsValid() || !Material.IsValid() || !FApp::CanEverRender() || Radius <= 1.) { return false; }
    if (!IsValid(Slot))
    {
        Slot = NewObject<UStaticMeshComponent>(Parent.GetOwner(), NAME_None, RF_Transient);
        Slot->SetupAttachment(&Parent);
        Slot->SetUsingAbsoluteScale(true);
        Slot->SetStaticMesh(Mesh.Get());
        Slot->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Slot->SetGenerateOverlapEvents(false);
        Slot->SetCanEverAffectNavigation(false);
        Slot->SetCastShadow(false);
        Slot->SetReceivesDecals(false);
        Slot->SetMaterial(0, UMaterialInstanceDynamic::Create(Material.Get(), Parent.GetOwner()));
        Slot->RegisterComponent();
    }
    UMaterialInstanceDynamic* Paint = Cast<UMaterialInstanceDynamic>(Slot->GetMaterial(0));
    if (!Paint) { return false; }
    if (Texture) { Paint->SetTextureParameterValue(AimWallTexName, Texture); }
    Paint->SetVectorParameterValue(AimMainName, FLinearColor(Ink.R, Ink.G, Ink.B, 1.f));
    Paint->SetScalarParameterValue(AimOpacityName, Opacity);
    Paint->SetScalarParameterValue(AimModeName, 0.f);
    Paint->SetScalarParameterValue(AimTileName, float(FMath::Max(1., FMath::RoundToDouble(2. * UE_DOUBLE_PI * Radius / (4. * 90.)))));
    Paint->SetScalarParameterValue(AimWallPanName, Pan);
    Paint->SetScalarParameterValue(AimFadePowerName, FadePower);
    Slot->SetRelativeLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
    Slot->SetWorldScale3D(FVector(Radius / 100., Radius / 100., Height / 100.));
    return true;
}

ALDAimDecalsActor::ALDAimDecalsActor()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
    // After the cameras update and before the scene is drawn: the marks laid now render this frame.
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    PrimaryActorTick.bTickEvenWhenPaused = true;
    SetReplicates(false);
    SetCanBeDamaged(false);
    SetActorEnableCollision(false);
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    RootComponent->SetMobility(EComponentMobility::Movable);
}

void ALDAimDecalsActor::Bind(ULDHUD* InHud)
{
    Hud = InHud;
}

bool ALDAimDecalsActor::Ready()
{
    if (bTried) { return bReady; }
    bTried = true;
    if (!FApp::CanEverRender()) { return false; }
    RingMaterial = AimLoadByPath<UMaterialInterface>(AimRingDecalPath);
    BeltMaterial = AimLoadByPath<UMaterialInterface>(AimBeltDecalPath);
    const auto Texture = [](const TCHAR* Preferred, const TCHAR* Tracked)
    {
        UTexture* Found = Preferred ? AimLoadByPath<UTexture>(Preferred) : nullptr;
        return Found ? Found : AimLoadByPath<UTexture>(Tracked);
    };
    // The rune ring: the spell ring texture this decal material was authored with (the Cobalt magic circle is a soft particle
    // sheet that blurs to a white glow on it).
    RuneTexture = Texture(nullptr, AimTrackedRune);
    GearTexture = Texture(nullptr, AimTrackedGear);
    ReachTexture = Texture(nullptr, AimTrackedReach);
    UnderTexture = Texture(nullptr, AimTrackedUnder);
    LockTexture = Texture(nullptr, AimTrackedLock);
    TipTexture = Texture(nullptr, AimTrackedTip);
    FlowTexture = Texture(AimCobaltFlow, AimTrackedFlow);
    ChevronTexture = Texture(nullptr, AimTrackedFlow);
    SoftRingTexture = Texture(nullptr, AimTrackedSoftRing);
    WallMesh = AimLoadByPath<UStaticMesh>(AimWallMesh);
    RibbonMesh = AimLoadByPath<UStaticMesh>(AimRibbonMesh);
    WallMaterial = AimLoadByPath<UMaterialInterface>(AimWallMaterial);
    CobaltRings = AimLoadByPath<UTexture>(AimCobaltRings);
    CobaltHalos = AimLoadByPath<UTexture>(AimCobaltHalos);
    Aura = AimLoadByPath<UNiagaraSystem>(AimCobaltAura);
    AuraGold = AimLoadByPath<UNiagaraSystem>(AimCobaltAuraGold);
    AuraGreen = AimLoadByPath<UNiagaraSystem>(AimCobaltAuraGreen);
    const UMaterial* RingBase = RingMaterial ? RingMaterial->GetMaterial() : nullptr;
    const UMaterial* BeltBase = BeltMaterial ? BeltMaterial->GetMaterial() : nullptr;
    bReady = RingBase && RingBase->MaterialDomain == MD_DeferredDecal && BeltBase && BeltBase->MaterialDomain == MD_DeferredDecal
        && RuneTexture && GearTexture && ReachTexture && UnderTexture && LockTexture && TipTexture;
    if (!bReady)
    {
        UE_LOG(LogLDAimDecals, Warning, TEXT("LD_AIM_DECALS_UNAVAILABLE the decal library (__AoeVFX / _LevelUpSpawn) is missing; the aim preview draws screen lines."));
    }
    else
    {
        UE_LOG(LogLDAimDecals, Display, TEXT("LD_AIM_DECALS_READY cobalt=%d (ring and halo atlases, flow, aura); without the local store the tracked rune and ring textures stand in."),
            CobaltRings ? 1 : 0);
    }
    return bReady;
}

UDecalComponent* ALDAimDecalsActor::DecalSlot(int32 Index)
{
    if (Index >= MaxDecals) { return nullptr; }
    while (Decals.Num() <= Index)
    {
        UDecalComponent* Decal = NewObject<UDecalComponent>(this, NAME_None, RF_Transient);
        Decal->SetupAttachment(RootComponent);
        Decal->SetUsingAbsoluteLocation(true);
        Decal->SetUsingAbsoluteRotation(true);
        Decal->SetUsingAbsoluteScale(true);
        Decal->SetFadeScreenSize(0.f);
        Decal->SetCanEverAffectNavigation(false);
        Decal->SetHiddenInGame(true);
        UMaterialInstanceDynamic* Ring = UMaterialInstanceDynamic::Create(RingMaterial, this);
        UMaterialInstanceDynamic* Belt = UMaterialInstanceDynamic::Create(BeltMaterial, this);
        Decal->SetDecalMaterial(Ring);
        Decal->RegisterComponent();
        Decals.Add(Decal);
        RingPaints.Add(Ring);
        BeltPaints.Add(Belt);
        SlotMaterial.Add(EStampMaterial::Ring);
    }
    return IsValid(Decals[Index]) ? Decals[Index].Get() : nullptr;
}

bool ALDAimDecalsActor::Stamp(EStampMaterial Kind, UTexture* Texture, const FVector& Centre, const FVector& Along, double HalfLength,
    double HalfWidth, const FLinearColor& Main, const FLinearColor& Black, float Opacity, float Spin, int32& Used, const FStampArt& Art)
{
    if (Opacity <= .01f || HalfLength <= 1. || HalfWidth <= 1.) { return true; }
    UDecalComponent* Decal = DecalSlot(Used);
    if (!Decal) { return false; }
    UMaterialInstanceDynamic* Paint = Kind == EStampMaterial::Belt ? BeltPaints[Used] : RingPaints[Used];
    if (SlotMaterial[Used] != Kind)
    {
        Decal->SetDecalMaterial(Paint);
        SlotMaterial[Used] = Kind;
    }
    // Parameters change only with the mark (an MID skips an unchanged value); the transform moves the proxy on its own.
    if (Texture) { Paint->SetTextureParameterValue(Kind == EStampMaterial::Belt ? AimBeltTexName : AimRingTexName, Texture); }
    Paint->SetVectorParameterValue(AimMainName, Main);
    Paint->SetVectorParameterValue(AimBlackName, Black);
    Paint->SetScalarParameterValue(AimOpacityName, FMath::Clamp(Opacity, 0.f, 1.f));
    if (Kind == EStampMaterial::Ring) { Paint->SetScalarParameterValue(AimSpinName, Spin); }
    else { Paint->SetScalarParameterValue(AimSpinName, 0.f); }
    // A belt flows forward along its length on U, chevrons on V, repeating about once per width.
    const float Repeats = float(FMath::Max(1., HalfLength / FMath::Max(HalfWidth, 1.)));
    const bool bRing = Kind == EStampMaterial::Ring;
    Paint->SetScalarParameterValue(AimTileName, Kind == EStampMaterial::Belt ? Repeats : bRing ? Art.Tile : 1.f);
    Paint->SetScalarParameterValue(AimPanName, Kind == EStampMaterial::Belt ? -.9f : 0.f);
    Paint->SetScalarParameterValue(AimTileVName, Kind == EStampMaterial::Chevrons ? Repeats : bRing ? Art.Tile : 1.f);
    Paint->SetScalarParameterValue(AimPanVName, Kind == EStampMaterial::Chevrons ? 1.2f : 0.f);
    Paint->SetScalarParameterValue(AimCellUName, bRing ? Art.Cell.X : 0.f);
    Paint->SetScalarParameterValue(AimCellVName, bRing ? Art.Cell.Y : 0.f);
    Paint->SetScalarParameterValue(AimDiscName, bRing ? Art.Disc : 0.f);
    Paint->SetScalarParameterValue(AimConeCosName, bRing ? Art.ConeCos : -2.f);
    Paint->SetScalarParameterValue(AimConeEdgeName, bRing ? Art.ConeEdge : 0.f);
    // Later pieces over earlier ones (a rune over its under-stamp, a main landing over its fanned ones).
    if (Decal->SortOrder != Used) { Decal->SetSortOrder(Used); }
    // A decal's U runs across its forward axis: a belt turns a quarter so its flow (along U) runs along its length.
    const bool bBelt = Kind == EStampMaterial::Belt;
    const FVector Facing = bBelt ? FVector(-Along.Y, Along.X, 0.) : Along;
    Decal->SetWorldLocationAndRotation(Centre, LDGroundRing::RunwayDecalRotation(Facing));
    const FVector Size(LDAimDecal::DepthCm, bBelt ? HalfWidth : HalfLength, bBelt ? HalfLength : HalfWidth);
    if (!Decal->DecalSize.Equals(Size, .01))
    {
        Decal->DecalSize = Size;
        Decal->MarkRenderStateDirty();
    }
    if (Decal->bHiddenInGame) { Decal->SetHiddenInGame(false); }
    // A component of a hidden actor never renders: the carrier is checked where the first piece shows.
    if (!Decal->ShouldRender())
    {
        bNotRendering = true;
        UE_LOG(LogLDAimDecals, Error, TEXT("LD_AIM_DECALS_NOT_RENDERING the carrier %s hides its decals (hidden=%d); the aim preview draws screen lines."),
            *GetName(), IsHidden() ? 1 : 0);
        return false;
    }
    ++Used;
    return true;
}

void ALDAimDecalsActor::StandWall(const FVector& Centre, double Radius, double Height, const FLinearColor& Ink, float Opacity, int32& Used)
{
    if (!WallMesh || !WallMaterial || Used >= MaxWalls || Opacity <= .01f || Radius <= 1.) { return; }
    while (Walls.Num() <= Used)
    {
        UStaticMeshComponent* Wall = NewObject<UStaticMeshComponent>(this, NAME_None, RF_Transient);
        Wall->SetupAttachment(RootComponent);
        Wall->SetUsingAbsoluteLocation(true);
        Wall->SetUsingAbsoluteRotation(true);
        Wall->SetUsingAbsoluteScale(true);
        Wall->SetStaticMesh(WallMesh);
        Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Wall->SetGenerateOverlapEvents(false);
        Wall->SetCanEverAffectNavigation(false);
        Wall->SetCastShadow(false);
        Wall->SetReceivesDecals(false);
        Wall->SetHiddenInGame(true);
        UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(WallMaterial, this);
        Paint->SetScalarParameterValue(AimModeName, 0.f);
        Wall->SetMaterial(0, Paint);
        Wall->RegisterComponent();
        Walls.Add(Wall);
        WallPaints.Add(Paint);
    }
    UStaticMeshComponent* Wall = Walls[Used];
    UMaterialInstanceDynamic* Paint = WallPaints[Used];
    if (!IsValid(Wall) || !Paint) { return; }
    Paint->SetVectorParameterValue(AimMainName, FLinearColor(Ink.R, Ink.G, Ink.B, 1.f));
    Paint->SetScalarParameterValue(AimOpacityName, Opacity);
    // The mesh's U runs 0..4 round it: one streak about every 90 cm of the rim.
    Paint->SetScalarParameterValue(AimTileName, float(FMath::Max(1., FMath::RoundToDouble(2. * UE_DOUBLE_PI * Radius / (4. * 90.)))));
    Paint->SetScalarParameterValue(AimWallPanName, .55f);
    Wall->SetWorldLocationAndRotation(Centre, FRotator::ZeroRotator);
    Wall->SetWorldScale3D(FVector(Radius / 100., Radius / 100., Height / 100.));
    if (Wall->bHiddenInGame) { Wall->SetHiddenInGame(false); }
    ++Used;
}

void ALDAimDecalsActor::ArchRibbon(const FVector& From, const FVector& To, double Width, const FLinearColor& Ink, float Opacity, int32& Used)
{
    if (!RibbonMesh || !WallMaterial || Used >= MaxArcs || Opacity <= .01f) { return; }
    const double Flat = FVector::Dist2D(From, To);
    if (Flat < 60.) { return; }
    while (Arcs.Num() <= Used)
    {
        USplineMeshComponent* Arc = NewObject<USplineMeshComponent>(this, NAME_None, RF_Transient);
        Arc->SetupAttachment(RootComponent);
        Arc->SetMobility(EComponentMobility::Movable);
        // World space: the arc's ends are given in world coordinates.
        Arc->SetUsingAbsoluteLocation(true);
        Arc->SetUsingAbsoluteRotation(true);
        Arc->SetUsingAbsoluteScale(true);
        Arc->SetWorldLocationAndRotation(FVector::ZeroVector, FRotator::ZeroRotator);
        Arc->SetStaticMesh(RibbonMesh);
        Arc->SetForwardAxis(ESplineMeshAxis::X, false);
        Arc->SetSplineUpDir(FVector::UpVector, false);
        Arc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Arc->SetGenerateOverlapEvents(false);
        Arc->SetCanEverAffectNavigation(false);
        Arc->SetCastShadow(false);
        Arc->SetReceivesDecals(false);
        Arc->SetHiddenInGame(true);
        UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(WallMaterial, this);
        Paint->SetScalarParameterValue(AimModeName, 1.f);
        if (FlowTexture) { Paint->SetTextureParameterValue(AimWallTexName, FlowTexture); }
        Arc->SetMaterial(0, Paint);
        Arc->RegisterComponent();
        Arcs.Add(Arc);
        ArcPaints.Add(Paint);
    }
    USplineMeshComponent* Arc = Arcs[Used];
    UMaterialInstanceDynamic* Paint = ArcPaints[Used];
    if (!IsValid(Arc) || !Paint) { return; }
    // A parabola is the quadratic Bezier through the apex's control point: as a cubic Hermite its end tangents are twice the
    // control legs.
    const double Apex = FMath::Clamp(Flat * .35, LDAimDecal::ArcApexMinCm, LDAimDecal::ArcApexMaxCm);
    const FVector Control = (From + To) * .5 + FVector(0, 0, 2. * Apex);
    Arc->SetStartAndEnd(From, 2. * (Control - From), To, 2. * (To - Control), false);
    const FVector2D Scale(Width / 100., 1.);
    Arc->SetStartScale(Scale, false);
    Arc->SetEndScale(Scale * .7, false);
    Arc->UpdateMesh();
    Paint->SetVectorParameterValue(AimMainName, FLinearColor(Ink.R, Ink.G, Ink.B, 1.f));
    Paint->SetScalarParameterValue(AimOpacityName, Opacity);
    Paint->SetScalarParameterValue(AimTileName, float(FMath::Max(1., (Flat + 2. * Apex) / 140.)));
    Paint->SetScalarParameterValue(AimWallPanName, 1.4f);
    if (Arc->bHiddenInGame) { Arc->SetHiddenInGame(false); }
    ++Used;
}

void ALDAimDecalsActor::RaiseAura(const FVector& Centre, float Scale, const FLinearColor& Ink, int32& Used)
{
    // Warm (red the strongest channel): gold; green over both others: green; otherwise blue.
    UNiagaraSystem* const Wanted = Ink.R >= Ink.G && Ink.R >= Ink.B ? AuraGold.Get()
        : Ink.G > Ink.B && Ink.G > Ink.R ? AuraGreen.Get() : Aura.Get();
    UNiagaraSystem* const System = Wanted ? Wanted : Aura.Get();
    if (!System || Used >= MaxAuras) { return; }
    while (Auras.Num() <= Used)
    {
        UNiagaraComponent* Effect = NewObject<UNiagaraComponent>(this, NAME_None, RF_Transient);
        Effect->SetupAttachment(RootComponent);
        Effect->SetUsingAbsoluteLocation(true);
        Effect->SetUsingAbsoluteRotation(true);
        Effect->SetUsingAbsoluteScale(true);
        Effect->SetAutoActivate(false);
        Effect->SetAsset(System);
        Effect->SetCanEverAffectNavigation(false);
        Effect->RegisterComponent();
        Auras.Add(Effect);
    }
    UNiagaraComponent* Effect = Auras[Used];
    if (!IsValid(Effect)) { return; }
    if (Effect->GetAsset() != System) { Effect->SetAsset(System); }
    Effect->SetWorldLocationAndRotation(Centre + FVector(0, 0, 2.), FRotator::ZeroRotator);
    Effect->SetWorldScale3D(FVector(Scale));
    if (!Effect->IsActive()) { Effect->Activate(true); }
    ++Used;
}

bool ALDAimDecalsActor::Present(TConstArrayView<LDAimDecal::FMark> Marks)
{
    using namespace LDAimDecal;
    if (!Ready() || bNotRendering)
    {
        HideAll();
        return false;
    }
    int32 UsedDecals = 0, UsedAuras = 0, UsedWalls = 0, UsedArcs = 0, AimMarks = 0;
    bool bOk = true;
    // The Cobalt atlases' cells: the clean ring (first cell) and the starred double ring (the halo sheet's lower left).
    const FStampArt RingCell{.5f, FVector2f(0.f, 0.f), 0.f};
    const FStampArt HaloCell{.5f, FVector2f(0.f, .5f), 0.f};
    const FStampArt UnderDisc{1.f, FVector2f::ZeroVector, DiscSoft};
    for (const FMark& Mark : Marks)
    {
        if (Mark.Ink.A <= .01f || !(Mark.RadiusCm > 1.f)) { continue; }
        AimMarks += Mark.Kind != EKind::Foot ? 1 : 0;
        const FLinearColor Lit = LitInk(Mark.Ink);
        const FLinearColor Dark = UnderInk(Mark.Ink);
        const float Alpha = Mark.Ink.A;
        // A pulse brightens the art a little: more would push the purified ink past the tone mapper's white.
        const float Boost = 1.f + .4f * FMath::Clamp(Mark.Pulse, 0.f, 1.f);
        const FLinearColor Flash(Lit.R * Boost, Lit.G * Boost, Lit.B * Boost, 1.f);
        const double R = Mark.RadiusCm;
        const FVector Flat = FVector(Mark.Along.X, Mark.Along.Y, 0.).GetSafeNormal();
        const FVector Ahead = Flat.IsNearlyZero() ? FVector::ForwardVector : Flat;
        switch (Mark.Kind)
        {
        case EKind::Area:
        {
            const bool bMain = Mark.Strength >= .9f;
            const double Half = R / RingRimFraction;
            // A dark disc presses the sunlit street down under the art; the rune circle turns over it, the gear the other way
            // inside it (the main landing only); Cobalt's clean ring lies exactly on the hit radius; the main landing's aura rises.
            bOk &= Stamp(EStampMaterial::Ring, UnderTexture, Mark.At, FVector::ForwardVector, R * UnderGrow, R * UnderGrow, Dark, Dark,
                Alpha * (bMain ? .68f : .5f), 0.f, UsedDecals, UnderDisc);
            bOk &= Stamp(EStampMaterial::Ring, RuneTexture, Mark.At, FVector::ForwardVector, Half, Half, Flash, Dark,
                Alpha * (bMain ? 1.f : .65f), RuneSpin, UsedDecals);
            if (bMain)
            {
                bOk &= Stamp(EStampMaterial::Ring, GearTexture, Mark.At, FVector::ForwardVector, Half * .62, Half * .62, Flash, Dark,
                    Alpha * .65f, GearSpin, UsedDecals);
            }
            if (CobaltRings)
            {
                const double Rim = R / CobaltRingRim;
                bOk &= Stamp(EStampMaterial::Ring, CobaltRings, Mark.At, FVector::ForwardVector, Rim, Rim, Flash * 1.2f, Dark,
                    Alpha * (bMain ? 1.f : .75f), 0.f, UsedDecals, RingCell);
            }
            // Off the ground: the wall round the rim, the arc from the hand, the motes rising inside.
            StandWall(Mark.At, R, bMain ? WallCm : SecondaryWallCm, Lit * .45f, Alpha * (bMain ? .9f : .6f), UsedWalls);
            if (Mark.bArc) { ArchRibbon(Mark.From, Mark.At + FVector(0, 0, 6.), ArcWidthCm * (bMain ? 1. : .75), Lit * .7f, Alpha * (bMain ? 1.f : .7f), UsedArcs); }
            RaiseAura(Mark.At, bMain ? AuraScale : SecondaryAuraScale, Mark.Ink, UsedAuras);
            break;
        }
        case EKind::Reach:
        {
            const double Half = R / RingRimFraction;
            bOk &= Stamp(EStampMaterial::Ring, ReachTexture, Mark.At, FVector::ForwardVector, Half * 1.03, Half * 1.03, Dark, Dark,
                Alpha * .5f, 0.f, UsedDecals);
            // A range is context, not the strike: thinner and quieter than a landing (the saturated ink glows strongly).
            bOk &= Stamp(EStampMaterial::Ring, ReachTexture, Mark.At, FVector::ForwardVector, Half, Half, Lit, Dark, Alpha * .5f, 0.f, UsedDecals);
            if (CobaltRings)
            {
                const double Rim = R / CobaltRingRim;
                bOk &= Stamp(EStampMaterial::Ring, CobaltRings, Mark.At, FVector::ForwardVector, Rim, Rim, Lit, Dark, Alpha * .35f, 0.f,
                    UsedDecals, RingCell);
            }
            break;
        }
        case EKind::Corridor:
        {
            const double Length = FMath::Max(double(Mark.LengthCm), 1.);
            // The spearhead is square (the arrow sheet's own proportions) with its point on the corridor's end; its wings span a
            // little wider than the flight, and the belts run under it to its middle.
            const double Head = FMath::Clamp(R * 2.1, 30., Length * .3);
            const double Body = FMath::Max(Length - Head, 1.);
            const FVector BodyCentre = Mark.At + Ahead * (Body * .5);
            const FVector HeadCentre = Mark.At + Ahead * (Length - Head);
            // One flowing belt as wide as the flight on a slightly wider dark belt (Cobalt's beam flow), the owner's chevrons
            // streaming over it (the owner's arrow sheets point along V: the decal's forward).
            bOk &= Stamp(EStampMaterial::Belt, FlowTexture, BodyCentre, Ahead, Body * .5 + 6., R * 1.9, Dark, Dark, Alpha * .62f, 0.f, UsedDecals);
            bOk &= Stamp(EStampMaterial::Belt, FlowTexture, BodyCentre, Ahead, Body * .5, R * 1.7, Flash, Dark, Alpha, 0.f, UsedDecals);
            bOk &= Stamp(EStampMaterial::Chevrons, ChevronTexture, BodyCentre, Ahead, Body * .5, R * .9, Lit, Dark, Alpha * .8f, 0.f, UsedDecals);
            bOk &= Stamp(EStampMaterial::Ring, TipTexture, HeadCentre - Ahead * (Head * .04), Ahead, Head * 1.08, Head * 1.08, Dark, Dark,
                Alpha * .62f, 0.f, UsedDecals);
            bOk &= Stamp(EStampMaterial::Ring, TipTexture, HeadCentre, Ahead, Head, Head, Flash, Dark, Alpha, 0.f, UsedDecals);
            break;
        }
        case EKind::Lock:
        {
            const double Half = R / RingRimFraction;
            bOk &= Stamp(EStampMaterial::Ring, UnderTexture, Mark.At, FVector::ForwardVector, R * UnderGrow, R * UnderGrow, Dark, Dark,
                Alpha * .6f, 0.f, UsedDecals, UnderDisc);
            bOk &= Stamp(EStampMaterial::Ring, LockTexture, Mark.At, FVector::ForwardVector, Half, Half, Flash, Dark, Alpha, LockSpin, UsedDecals);
            if (CobaltHalos)
            {
                const double Rim = R / CobaltHaloRim;
                bOk &= Stamp(EStampMaterial::Ring, CobaltHalos, Mark.At, FVector::ForwardVector, Rim, Rim, Flash, Dark, Alpha, 0.f,
                    UsedDecals, HaloCell);
            }
            StandWall(Mark.At, R, LockWallCm, Lit * .45f, Alpha * .8f, UsedWalls);
            break;
        }
        case EKind::Cone:
        {
            // The fan from its apex: every stamp is centred on the apex, facing the fan, and clipped to its half angle.
            const float ConeCos = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(Mark.HalfAngleDeg, 1.f, 179.f)));
            FStampArt Sector{1.f, FVector2f::ZeroVector, DiscSoft, ConeCos, 0.f};
            bOk &= Stamp(EStampMaterial::Ring, UnderTexture, Mark.At, Ahead, R * 1.04, R * 1.04, Dark, Dark, Alpha * .6f, 0.f, UsedDecals, Sector);
            Sector.Disc = 0.f;
            const double Half = R / RingRimFraction;
            bOk &= Stamp(EStampMaterial::Ring, RuneTexture, Mark.At, Ahead, Half, Half, Flash, Dark, Alpha * .75f, 0.f, UsedDecals, Sector);
            FStampArt Rim = CobaltRings ? FStampArt{.5f, FVector2f::ZeroVector, 0.f, ConeCos, 1.f} : FStampArt{1.f, FVector2f::ZeroVector, 0.f, ConeCos, 1.f};
            const double RimHalf = R / (CobaltRings ? CobaltRingRim : RingRimFraction);
            bOk &= Stamp(EStampMaterial::Ring, CobaltRings ? CobaltRings : ReachTexture, Mark.At, Ahead, RimHalf, RimHalf, Flash * 1.2f, Dark,
                Alpha, 0.f, UsedDecals, Rim);
            break;
        }
        case EKind::Foot:
        {
            const double Half = R / RingRimFraction;
            bOk &= Stamp(EStampMaterial::Ring, SoftRingTexture ? SoftRingTexture : ReachTexture, Mark.At, FVector::ForwardVector, Half, Half,
                Flash, Dark, Alpha * .8f, Mark.Strength >= .9f ? .25f : 0.f, UsedDecals);
            if (CobaltRings)
            {
                const double Rim = R / CobaltRingRim;
                bOk &= Stamp(EStampMaterial::Ring, CobaltRings, Mark.At, FVector::ForwardVector, Rim, Rim, Lit, Dark, Alpha * .55f, 0.f,
                    UsedDecals, RingCell);
            }
            break;
        }
        default:
            break;
        }
        if (!bOk) { break; }
    }
    if (!bOk && bNotRendering)
    {
        HideAll();
        return false;
    }
    for (int32 Index = UsedDecals; Index < ShownDecals && Index < Decals.Num(); ++Index)
    {
        if (IsValid(Decals[Index])) { Decals[Index]->SetHiddenInGame(true); }
    }
    for (int32 Index = UsedAuras; Index < ShownAuras && Index < Auras.Num(); ++Index)
    {
        if (IsValid(Auras[Index])) { Auras[Index]->Deactivate(); }
    }
    for (int32 Index = UsedWalls; Index < ShownWalls && Index < Walls.Num(); ++Index)
    {
        if (IsValid(Walls[Index])) { Walls[Index]->SetHiddenInGame(true); }
    }
    for (int32 Index = UsedArcs; Index < ShownArcs && Index < Arcs.Num(); ++Index)
    {
        if (IsValid(Arcs[Index])) { Arcs[Index]->SetHiddenInGame(true); }
    }
    ShownWalls = UsedWalls;
    ShownArcs = UsedArcs;
    ShownAimMarks = AimMarks;
    ShownDecals = UsedDecals;
    ShownAuras = UsedAuras;
    return true;
}

void ALDAimDecalsActor::HideAll()
{
    for (int32 Index = 0; Index < ShownDecals && Index < Decals.Num(); ++Index)
    {
        if (IsValid(Decals[Index])) { Decals[Index]->SetHiddenInGame(true); }
    }
    for (int32 Index = 0; Index < ShownAuras && Index < Auras.Num(); ++Index)
    {
        if (IsValid(Auras[Index])) { Auras[Index]->DeactivateImmediate(); }
    }
    for (int32 Index = 0; Index < ShownWalls && Index < Walls.Num(); ++Index)
    {
        if (IsValid(Walls[Index])) { Walls[Index]->SetHiddenInGame(true); }
    }
    for (int32 Index = 0; Index < ShownArcs && Index < Arcs.Num(); ++Index)
    {
        if (IsValid(Arcs[Index])) { Arcs[Index]->SetHiddenInGame(true); }
    }
    ShownDecals = ShownAuras = ShownWalls = ShownArcs = ShownAimMarks = 0;
}

void ALDAimDecalsActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    ULDHUD* Source = Hud.Get();
    Frame.Reset();
    if (!Source || Source->IsFrozenForTeardown())
    {
        HideAll();
        return;
    }
    Source->CollectAimMarks(Frame);
    // The carrier stands at the local body's feet (its pieces are absolute; this keeps the actor near what it draws).
    if (const APlayerController* Viewer = Source->GetOwningPlayer(); Viewer && Viewer->GetPawn())
    {
        SetActorLocation(Viewer->GetPawn()->GetActorLocation());
    }
    Present(Frame);
}

void ALDAimDecalsActor::EndPlay(const EEndPlayReason::Type Reason)
{
    HideAll();
    Hud.Reset();
    Super::EndPlay(Reason);
}
