#include "UI/LDAimDecals.h"

#include "Components/DecalComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/PackageName.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UI/LDHUD.h"
#include "UI/LDUIInks.h"
#include "UI/LDWorldLabels.h"
#include "World/LDCaptureMarker.h"

DEFINE_LOG_CATEGORY_STATIC(LogLDAimDecals, Log, All);

namespace
{
    // The targeting pass (Scripts/MakeAimTargetMaterial.py) and the art decal (Scripts/MakeAimDecalMaterial.py: one texture
    // stamped in an HDR ink) that still lays the standing Foot ring and the world's other markers.
    const TCHAR* const AimTargetDecalPath = TEXT("/Game/Lockdown/Art/VFX/Aim/M_LDAimTarget");
    const TCHAR* const AimRingDecalPath = TEXT("/Game/Lockdown/Art/VFX/Aim/M_LDAimArt");
    const TCHAR* const AimTrackedRing = TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_circle02");
    // The standing wall pieces other world markers still use (LDAimDecal::StandWall).
    const TCHAR* const AimWallMesh = TEXT("/Game/Lockdown/Art/VFX/Aim/SM_LDAimCylinder");
    const TCHAR* const AimWallMaterial = TEXT("/Game/Lockdown/Art/VFX/Aim/M_LDAimWall");
    // Cobalt's clean ring atlas (the airdrop, showdown and flight outlines: LDAimDecal::CobaltRingTexture).
    const TCHAR* const AimCobaltRings = TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Textures/T_CVX_P_Rings_2x2");

    template <typename T>
    T* AimLoadByPath(const TCHAR* Package)
    {
        if (!FPackageName::DoesPackageExist(Package)) { return nullptr; }
        return LoadObject<T>(nullptr, *FString::Printf(TEXT("%s.%s"), Package, *FPackageName::GetShortName(Package)));
    }

    const FName AimRingTexName(TEXT("RingTex")), AimMainName(TEXT("MainColor")), AimBlackName(TEXT("BlackColor")),
        AimOpacityName(TEXT("Opacity")), AimSpinName(TEXT("RotateSpeed")), AimTileName(TEXT("TileU")), AimPanName(TEXT("PanU")),
        AimTileVName(TEXT("TileV")), AimPanVName(TEXT("PanV")), AimCellUName(TEXT("CellU")), AimCellVName(TEXT("CellV")),
        AimDiscName(TEXT("DiscSoft")), AimConeCosName(TEXT("ConeCos")), AimConeEdgeName(TEXT("ConeEdge")), AimWallTexName(TEXT("WallTex")),
        AimModeName(TEXT("Mode")), AimWallPanName(TEXT("Pan")), AimFadePowerName(TEXT("FadePower"));
    // M_LDAimTarget's parameters (see Scripts/MakeAimTargetMaterial.py).
    const FName TgtMarks(TEXT("Marks")), TgtTune(TEXT("Tune")), TgtTune2(TEXT("Tune2")), TgtTune3(TEXT("Tune3"));

    // Live tuning (dev builds: the ld.Aim.* console variables; shipping keeps these values). PxPerCm: the prototype's screen
    // pixels (1920 wide) per ground cm at the game camera, measured from the own feet ring (62 cm, 57 px across its radius at
    // the default zoom): every prototype width and offset becomes ground cm through it.
    float GAimPxPerCm = .93f;
    float GAimOpacity = 1.f;
    float GAimGain = 1.f;
    float GAimLineWidth = 1.f;
    float GAimHalo = 1.f;
    float GAimRimGlow = 1.f;
    float GAimFill = 1.f;
    float GAimUnderlay = 1.f;
    float GAimMargin = 1.f;
    float GAimCurtain = 1.f;
    float GAimMotes = 1.f;
    // Under -1.5 off; -1 forces no charge; 0..1 forces every threat's charge (and a threat lock's wipe).
    float GAimForceCharge = -2.f;
#if !UE_BUILD_SHIPPING
    FAutoConsoleVariableRef CVarAimPxPerCm(TEXT("ld.Aim.PxPerCm"), GAimPxPerCm, TEXT("Targeting pass: prototype pixels per ground cm."));
    FAutoConsoleVariableRef CVarAimOpacity(TEXT("ld.Aim.Opacity"), GAimOpacity, TEXT("Targeting pass: overall opacity."));
    FAutoConsoleVariableRef CVarAimGain(TEXT("ld.Aim.Gain"), GAimGain, TEXT("Targeting pass: light gain (1 the prototype's)."));
    FAutoConsoleVariableRef CVarAimLineWidth(TEXT("ld.Aim.LineWidth"), GAimLineWidth, TEXT("Targeting pass: line width scale."));
    FAutoConsoleVariableRef CVarAimHalo(TEXT("ld.Aim.Halo"), GAimHalo, TEXT("Targeting pass: silhouette halo strength."));
    FAutoConsoleVariableRef CVarAimRimGlow(TEXT("ld.Aim.RimGlow"), GAimRimGlow, TEXT("Targeting pass: energy rim glow strength."));
    FAutoConsoleVariableRef CVarAimFill(TEXT("ld.Aim.Fill"), GAimFill, TEXT("Targeting pass: charge fill and crack strength."));
    FAutoConsoleVariableRef CVarAimUnderlay(TEXT("ld.Aim.Underlay"), GAimUnderlay, TEXT("Targeting pass: ground darkening under the shape."));
    FAutoConsoleVariableRef CVarAimMargin(TEXT("ld.Aim.Margin"), GAimMargin, TEXT("Targeting pass: decoration margin scale."));
    FAutoConsoleVariableRef CVarAimCurtain(TEXT("ld.Aim.Curtain"), GAimCurtain, TEXT("Targeting pass: light curtain strength."));
    FAutoConsoleVariableRef CVarAimMotes(TEXT("ld.Aim.Motes"), GAimMotes, TEXT("Targeting pass: rising motes strength."));
    FAutoConsoleVariableRef CVarAimForceCharge(TEXT("ld.Aim.ForceCharge"), GAimForceCharge, TEXT("Targeting pass: force every threat's charge (-1 none, 0..1; under -1.5 off)."));
    // Another post-process material for the pass (a package path; the perf probe's A/B reference copy); empty: M_LDAimTarget.
    FString GAimMaterialOverride;
    FAutoConsoleVariableRef CVarAimMaterial(TEXT("ld.Aim.Material"), GAimMaterialOverride, TEXT("Targeting pass: draw with this material package instead (empty: M_LDAimTarget)."));
    FAutoConsoleVariableRef CVarAimOwnAsThreat(TEXT("ld.Aim.OwnAsThreat"), LDWorldLabels::bDevOwnAsThreat, TEXT("Show the own cast as the other players' warning (1)."));
#endif

    // The prototype's palette (b.html, display values: the pass composites after the tone mapper, as the prototype does over
    // its screenshot): own with a warm-white core, threat, invalid. The threat is a deep red with a red-hot core (never the
    // own warm white), kept apart from the own fire's orange (AimOwnFire) by about 16 degrees of hue; its shape differs too
    // (the hazard boundary, cracks and countdown in AimTargetMaterial.hlsl), so the two never rest on colour alone.
    const FLinearColor AimOwnWhite(.90f, .93f, .97f), AimOwnHot(1.f, .96f, .88f), AimThreat(1.f, .07f, .045f), AimThreatHot(1.f, .34f, .20f),
        AimBad(1.f, .16f, .22f), AimBadHot(1.f, .42f, .40f);
    // The own fire in the targeting look: orange, between the threat's deep red and the own shock's yellow (its ink purified
    // the usual way lands at the threat's red-orange; round 4's amber 1/.48/.08 read as yellow beside the shock).
    const FLinearColor AimOwnFire(1.f, .34f, .05f);
    // The prototype's heights (px): the beam and orb over a landing and over a lock (the threat's over the locked body), the
    // thrown arc's apex.
    constexpr float AimLandingMarkerPx = 118.f, AimLockMarkerPx = 150.f, AimThreatLockMarkerPx = 170.f, AimArcApexPx = 150.f;
    // The own colour of a skill: white with no element (PO 2026-12-19); an element's colour (LDInk::Aim*, as OwnSkillInk gives
    // it) keeps its hue, purified (each channel against the strongest, squared). A mark without its element reads the ink.
    FLinearColor AimOwnColour(const LDAimDecal::FMark& Mark)
    {
        static const FLinearColor ElementInks[6] = {LDInk::AimPlain, LDInk::AimFire, LDInk::AimWater, LDInk::AimShock, LDInk::AimChill, LDInk::AimRot};
        const FLinearColor& Ink = Mark.Element >= 0 && Mark.Element < 6 ? ElementInks[Mark.Element] : Mark.Ink;
        if (Mark.Element == 1 || (Mark.Element < 0 && Ink.Equals(LDInk::AimFire.CopyWithNewOpacity(Ink.A), .02f))) { return AimOwnFire; }
        const float Peak = FMath::Max3(Ink.R, Ink.G, Ink.B);
        if (Mark.Element == 0 || Peak <= KINDA_SMALL_NUMBER
            || FMath::Max3(FMath::Abs(Ink.R - LDInk::AimPlain.R), FMath::Abs(Ink.G - LDInk::AimPlain.G), FMath::Abs(Ink.B - LDInk::AimPlain.B)) < .02f)
        { return AimOwnWhite; }
        const auto Pure = [Peak](float Channel) { const float Share = FMath::Clamp(Channel / Peak, 0.f, 1.f); return Share * Share; };
        return FLinearColor(Pure(Ink.R), Pure(Ink.G), Pure(Ink.B));
    }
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

void LDAimDecal::AddPreloadPaths(TArray<FSoftObjectPath>& Out)
{
    for (const TCHAR* Package : {AimTargetDecalPath, AimRingDecalPath, AimTrackedRing, AimWallMesh, AimWallMaterial, AimCobaltRings,
        TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Center_Ring02")})
    {
        if (FPackageName::DoesPackageExist(Package)) { Out.AddUnique(FSoftObjectPath(FString::Printf(TEXT("%s.%s"), Package, *FPackageName::GetShortName(Package)))); }
    }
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

FLinearColor LDAimDecal::ThreatInk(float Opacity)
{
    return FLinearColor(1.f, .07f, .045f, Opacity);
}


ALDAimDecalsActor::ALDAimDecalsActor()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
    // After the cameras update and before the scene is drawn: the marks written now render this frame.
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    PrimaryActorTick.bTickEvenWhenPaused = true;
    SetReplicates(false);
    SetCanBeDamaged(false);
    SetActorEnableCollision(false);
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    RootComponent->SetMobility(EComponentMobility::Movable);
#if !UE_BUILD_SHIPPING
    // -LDAimNoPassWarm: no warm-up draw, to measure the first aim's pipeline build against it (round 7).
    if (FParse::Param(FCommandLine::Get(), TEXT("LDAimNoPassWarm"))) { WarmFrames = 0; }
#endif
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
    TargetMaterial = AimLoadByPath<UMaterialInterface>(AimTargetDecalPath);
    RingMaterial = AimLoadByPath<UMaterialInterface>(AimRingDecalPath);
    TrackedRing = AimLoadByPath<UTexture>(AimTrackedRing);
    const UMaterial* TargetBase = TargetMaterial ? TargetMaterial->GetMaterial() : nullptr;
    const UMaterial* RingBase = RingMaterial ? RingMaterial->GetMaterial() : nullptr;
    bReady = TargetBase && TargetBase->MaterialDomain == MD_PostProcess && RingBase && RingBase->MaterialDomain == MD_DeferredDecal && TrackedRing;
    if (bReady)
    {
        // The mark table: MarkColumns float4 per mark row, read texel by texel.
        MarkTable = UTexture2D::CreateTransient(MarkColumns, MaxMarks, PF_A32B32G32R32F, TEXT("LDAimMarkTable"));
        bReady = MarkTable != nullptr;
    }
    if (bReady)
    {
        MarkTable->SRGB = false;
        MarkTable->Filter = TF_Nearest;
        MarkTable->NeverStream = true;
        MarkTable->UpdateResource();
        PassPaint = UMaterialInstanceDynamic::Create(TargetMaterial, this);
        PassPaint->SetTextureParameterValue(TgtMarks, MarkTable);
        Pass = NewObject<UPostProcessComponent>(this, TEXT("AimPass"), RF_Transient);
        Pass->SetupAttachment(RootComponent);
        Pass->bUnbound = true;
        Pass->bEnabled = false;
        Pass->Priority = 1000.f;
        Pass->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, PassPaint));
        Pass->RegisterComponent();
        Rows.SetNumZeroed(MarkColumns * MaxMarks);
    }
    if (!bReady)
    {
        UE_LOG(LogLDAimDecals, Warning, TEXT("LD_AIM_DECALS_UNAVAILABLE the targeting pass M_LDAimTarget or the ring library is missing; the aim preview draws screen lines."));
    }
    else
    {
        UE_LOG(LogLDAimDecals, Display, TEXT("LD_AIM_DECALS_READY target=%s"), *TargetMaterial->GetPathName());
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
        UMaterialInstanceDynamic* RingPaint = UMaterialInstanceDynamic::Create(RingMaterial, this);
        Decal->SetDecalMaterial(RingPaint);
        Decal->RegisterComponent();
        Decals.Add(Decal);
        RingPaints.Add(RingPaint);
    }
    return IsValid(Decals[Index]) ? Decals[Index].Get() : nullptr;
}

void ALDAimDecalsActor::Lay(const FPiece& Piece, float DeltaSeconds)
{
    if (Piece.Opacity <= .01f || UsedMarks >= MaxMarks) { return; }
    const int32 Index = UsedMarks++;
    while (Memory.Num() <= Index) { Memory.AddDefaulted(); }
    // The same shape close by keeps its age: a new one reveals over RevealSeconds (the reticle acquires over the same age).
    FSlotMemory& Kept = Memory[Index];
    if (Kept.Shape == Piece.Shape && Kept.bThreat == Piece.bThreat && FVector::DistSquared2D(Kept.At, Piece.Centre) < 400. * 400.) { Kept.Age += DeltaSeconds; }
    else { Kept.Age = 0.f; }
    Kept.Shape = Piece.Shape;
    Kept.bThreat = Piece.bThreat;
    Kept.At = Piece.Centre;
    const float Reveal = Piece.bThreat ? 1.f : FMath::Clamp(Kept.Age / LDAimDecal::RevealSeconds, 0.f, 1.f);
    float Charge = Piece.Charge, Wipe = Piece.Wipe, Volum = Piece.Volum;
    if (Piece.bThreat && GAimForceCharge > -1.5f)
    {
        Charge = GAimForceCharge < 0.f ? -1.f : FMath::Min(GAimForceCharge, 1.f);
        if (Wipe >= 0.f) { Wipe = FMath::Max(Charge, 0.f); }
        if (Volum > 0.f) { Volum = .5f + FMath::Max(Charge, Wipe); }
    }
    if (!Piece.bThreat) { Volum *= Reveal; }
    FLinearColor* Row = &Rows[Index * MarkColumns];
    Row[0] = FLinearColor(float(uint8(Piece.Shape)), Piece.RadiusCm, Piece.HalfAngle, float(Piece.Heading));
    Row[1] = FLinearColor(float(Piece.Centre.X), float(Piece.Centre.Y), Piece.LengthCm, Piece.WidthCm);
    // The age drives the reticle's acquire and a threat's first-frame pop (a threat's charge changes every frame anyway);
    // other rows keep 0 so a steady aim leaves the table unchanged (no upload).
    Row[2] = FLinearColor(Reveal, Charge, Piece.bValid ? 1.f : 0.f, Piece.Shape == EShape::Reticle || Piece.bThreat ? Kept.Age : 0.f);
    Row[3] = FLinearColor(Wipe, Piece.Release, Piece.Fringe * Reveal, Piece.bThreat && Piece.Release < 0.f ? 1.f : 0.f);
    Row[4] = FLinearColor(Piece.bRipple ? 1.f : 0.f, Piece.Gap0, Piece.Gap1, Piece.Pulse);
    Row[5] = FLinearColor(Piece.Colour.R, Piece.Colour.G, Piece.Colour.B, float(Piece.Centre.Z));
    Row[6] = FLinearColor(Piece.Hot.R, Piece.Hot.G, Piece.Hot.B, FMath::Clamp(Piece.Opacity, 0.f, 1.f));
    Row[7] = FLinearColor(Piece.bLite ? 1.f : 0.f, Volum, Piece.MarkerPx, Piece.TrajPx);
    Row[8] = FLinearColor(float(Piece.From.X), float(Piece.From.Y), float(Piece.From.Z), 0.f);
    ShownCurtains += Volum > 0.f ? 1 : 0;
}

bool ALDAimDecalsActor::LayRing(const FVector& Centre, double Radius, const FLinearColor& Ink, float Opacity, int32& Used)
{
    if (Opacity <= .01f || Radius <= 1.) { return true; }
    UDecalComponent* Decal = DecalSlot(Used);
    if (!Decal) { return true; }
    const int32 Index = Used;
    const double Half = Radius / LDAimDecal::TrackedRingRim;
    Decal->SetWorldLocationAndRotation(Centre, LDGroundRing::RunwayDecalRotation(FVector::ForwardVector));
    const FVector Size(LDAimDecal::DepthCm, Half, Half);
    if (!Decal->DecalSize.Equals(Size, .01))
    {
        Decal->DecalSize = Size;
        Decal->MarkRenderStateDirty();
    }
    if (Decal->bHiddenInGame) { Decal->SetHiddenInGame(false); }
    // A component of a hidden actor never renders: the carrier is checked where the first ring shows.
    if (!Decal->ShouldRender())
    {
        bNotRendering = true;
        UE_LOG(LogLDAimDecals, Error, TEXT("LD_AIM_DECALS_NOT_RENDERING the carrier %s hides its decals (hidden=%d); the aim preview draws screen lines."),
            *GetName(), IsHidden() ? 1 : 0);
        return false;
    }
    UMaterialInstanceDynamic* Paint = RingPaints[Index];
    const FLinearColor Lit = LDAimDecal::LitInk(Ink);
    Paint->SetTextureParameterValue(AimRingTexName, TrackedRing);
    Paint->SetVectorParameterValue(AimMainName, Lit);
    Paint->SetVectorParameterValue(AimBlackName, LDAimDecal::UnderInk(Ink));
    Paint->SetScalarParameterValue(AimOpacityName, FMath::Clamp(Opacity, 0.f, 1.f));
    Paint->SetScalarParameterValue(AimSpinName, 0.f);
    Paint->SetScalarParameterValue(AimTileName, 1.f);
    Paint->SetScalarParameterValue(AimTileVName, 1.f);
    Paint->SetScalarParameterValue(AimPanName, 0.f);
    Paint->SetScalarParameterValue(AimPanVName, 0.f);
    Paint->SetScalarParameterValue(AimCellUName, 0.f);
    Paint->SetScalarParameterValue(AimCellVName, 0.f);
    Paint->SetScalarParameterValue(AimDiscName, 0.f);
    Paint->SetScalarParameterValue(AimConeCosName, -2.f);
    Paint->SetScalarParameterValue(AimConeEdgeName, 0.f);
    ++Used;
    return true;
}

bool ALDAimDecalsActor::ShowPass()
{
    if (!IsValid(Pass) || !IsValid(PassPaint) || !IsValid(MarkTable)) { return false; }
#if !UE_BUILD_SHIPPING
    if (GAimMaterialOverride != PassSource)
    {
        PassSource = GAimMaterialOverride;
        UMaterialInterface* Base = PassSource.IsEmpty() ? TargetMaterial.Get() : AimLoadByPath<UMaterialInterface>(*PassSource);
        if (Base && Pass->Settings.WeightedBlendables.Array.Num() == 1)
        {
            PassPaint = UMaterialInstanceDynamic::Create(Base, this);
            PassPaint->SetTextureParameterValue(TgtMarks, MarkTable);
            Pass->Settings.WeightedBlendables.Array[0] = FWeightedBlendable(1.f, PassPaint);
        }
        UE_LOG(LogLDAimDecals, Display, TEXT("LD_AIM_PASS_MATERIAL %s found=%d"), PassSource.IsEmpty() ? AimTargetDecalPath : *PassSource, Base ? 1 : 0);
    }
#endif
    const bool bOn = UsedMarks > 0;
    // The pass's pipeline state is built by the driver on its first draw: in a new package the first aim froze that frame
    // for 1.5 s (round 6, packaged cold run; 60 ms once the driver had cached it). So the carrier draws the pass with no mark
    // for its first frames, at spawn under the room's bumper: with MarkCount 0 the pass returns the frame unchanged.
    const bool bWarm = !bOn && WarmFrames > 0;
    if (bWarm)
    {
        --WarmFrames;
        PassPaint->SetVectorParameterValue(TgtTune3, FLinearColor(GAimMargin, GAimCurtain, GAimMotes, 0.f));
        if (WarmFrames == 0) { UE_LOG(LogLDAimDecals, Display, TEXT("LD_AIM_PASS_WARMED world=%s"), *GetWorld()->GetMapName()); }
    }
    const int32 Count = UsedMarks * MarkColumns;
    // The table as last uploaded: an unchanged frame (a steady aim) uploads nothing.
    const bool bSame = Uploaded.Num() == Count && FMemory::Memcmp(Uploaded.GetData(), Rows.GetData(), Count * sizeof(FLinearColor)) == 0;
    if (bOn && !bSame)
    {
        Uploaded.SetNumUninitialized(Count, EAllowShrinking::No);
        FMemory::Memcpy(Uploaded.GetData(), Rows.GetData(), Count * sizeof(FLinearColor));
        // The rows go to the render thread with their own copy (freed once uploaded).
        FLinearColor* Copy = new FLinearColor[Count];
        FMemory::Memcpy(Copy, Rows.GetData(), Count * sizeof(FLinearColor));
        FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, MarkColumns, UsedMarks);
        MarkTable->UpdateTextureRegions(0, 1, Region, MarkColumns * sizeof(FLinearColor), sizeof(FLinearColor), reinterpret_cast<uint8*>(Copy),
            [](uint8* Data, const FUpdateTextureRegion2D* Regions) { delete[] reinterpret_cast<FLinearColor*>(Data); delete Regions; });
    }
    if (bOn)
    {
        PassPaint->SetVectorParameterValue(TgtTune, FLinearColor(GAimPxPerCm, GAimOpacity, GAimGain, GAimLineWidth));
        PassPaint->SetVectorParameterValue(TgtTune2, FLinearColor(GAimHalo, GAimRimGlow, GAimFill, GAimUnderlay));
        PassPaint->SetVectorParameterValue(TgtTune3, FLinearColor(GAimMargin, GAimCurtain, GAimMotes, float(UsedMarks)));
    }
    if (Pass->bEnabled != (bOn || bWarm)) { Pass->bEnabled = bOn || bWarm; }
    if (bOn && !Pass->ShouldRender())
    {
        bNotRendering = true;
        UE_LOG(LogLDAimDecals, Error, TEXT("LD_AIM_DECALS_NOT_RENDERING the carrier %s hides its targeting pass (hidden=%d); the aim preview draws screen lines."),
            *GetName(), IsHidden() ? 1 : 0);
        return false;
    }
    return true;
}

bool ALDAimDecalsActor::Present(TConstArrayView<LDAimDecal::FMark> Marks, float DeltaSeconds)
{
    using namespace LDAimDecal;
    if (!Ready() || bNotRendering)
    {
        HideAll();
        return false;
    }
    const double Px = 1. / FMath::Max(double(GAimPxPerCm), .05);
    int32 UsedRings = 0, AimMarks = 0, Threats = 0;
    bool bOk = true;
    TArray<FPiece, TInlineAllocator<MaxMarks>> Pieces;
    TArray<FPiece, TInlineAllocator<8>> NowCharging;
    // Another player's fanned landings arrive as separate equal threats (one per projectile): of a cluster of equal threat
    // areas overlapping one another, the one nearest the cluster's middle is the main one, the rest secondary.
    TArray<bool, TInlineAllocator<2 * MaxMarks>> FanSide;
    FanSide.Init(false, Marks.Num());
    for (int32 Index = 0; Index < Marks.Num(); ++Index)
    {
        const FMark& Mark = Marks[Index];
        if (!Mark.bThreat || Mark.Kind != EKind::Area || Mark.Strength < .9f) { continue; }
        FVector Middle = FVector::ZeroVector;
        int32 Members = 0;
        const auto Same = [&Mark](const FMark& Other)
        {
            return Other.bThreat && Other.Kind == EKind::Area && FMath::IsNearlyEqual(Other.RadiusCm, Mark.RadiusCm, Mark.RadiusCm * .05f)
                && FVector::Dist2D(Other.At, Mark.At) < 2.2 * Mark.RadiusCm;
        };
        for (const FMark& Other : Marks) { if (Same(Other)) { Middle += Other.At; ++Members; } }
        if (Members < 2) { continue; }
        Middle /= Members;
        for (const FMark& Other : Marks)
        {
            if (&Other != &Mark && Same(Other) && FVector::DistSquared2D(Other.At, Middle) < FVector::DistSquared2D(Mark.At, Middle)) { FanSide[Index] = true; break; }
        }
    }
    for (int32 MarkIndex = 0; MarkIndex < Marks.Num(); ++MarkIndex)
    {
        const FMark& Mark = Marks[MarkIndex];
        if (Mark.Ink.A <= .01f || !(Mark.RadiusCm > 1.f)) { continue; }
        AimMarks += Mark.Kind != EKind::Foot ? 1 : 0;
        Threats += Mark.bThreat ? 1 : 0;
        if (Mark.Kind == EKind::Foot)
        {
            // The standing ring keeps the art decal (the targeting look covers the aim marks only).
            FPiece Ring;
            Ring.Shape = EShape::Ring;
            Ring.Centre = Mark.At;
            Ring.RadiusCm = Mark.RadiusCm;
            Ring.Colour = Mark.Ink;
            Ring.Opacity = Mark.Ink.A * .6f;
            Pieces.Add(Ring);
            continue;
        }
        const bool bMain = Mark.Strength >= .9f && !FanSide[MarkIndex];
        FPiece Piece;
        Piece.Centre = Mark.At;
        Piece.RadiusCm = Mark.RadiusCm;
        Piece.bThreat = Mark.bThreat;
        Piece.bLite = !bMain;
        Piece.Opacity = Mark.Ink.A;
        Piece.Pulse = FMath::Clamp(Mark.Pulse, 0.f, 1.f);
        Piece.Colour = Mark.bThreat ? AimThreat : AimOwnColour(Mark);
        Piece.Hot = Mark.bThreat ? AimThreatHot : AimOwnHot;
        // A threat's charge one frame ahead on its real run: the last frame before the impact shows it full, a windup of a few
        // frames still sweeps from near empty to full.
        const float Lead = Mark.RunSeconds > 0.f ? DeltaSeconds / Mark.RunSeconds : 0.f;
        Piece.Charge = Mark.bThreat && Mark.Progress >= 0.f ? FMath::Clamp(Mark.Progress + Lead, 0.f, 1.f) : -1.f;
        Piece.bRelease = Mark.bRelease;
        // The own view's living filament (the prototype's fringe) on the main shapes; the curtain on the main shapes.
        Piece.Fringe = Mark.bThreat || !bMain ? 0.f : 1.f;
        Piece.Volum = !bMain ? 0.f : (Mark.bThreat ? .5f + FMath::Max(Piece.Charge, 0.f) : 1.f);
        const FVector Flat = FVector(Mark.Along.X, Mark.Along.Y, 0.).GetSafeNormal();
        const FVector Ahead = Flat.IsNearlyZero() ? FVector::ForwardVector : Flat;
        Piece.Heading = FMath::Atan2(Ahead.Y, Ahead.X);
        const double R = Mark.RadiusCm;
        // A tether from the caster: dashes marching from it to the mark, clear of both ends.
        const auto Tether = [&](double EndGapPx, float Share)
        {
            const FVector Span = FVector(Mark.At.X - Mark.From.X, Mark.At.Y - Mark.From.Y, 0.);
            const double Length = Span.Size();
            if (Length < 60. * Px) { return; }
            FPiece Line;
            Line.Shape = EShape::Tether;
            Line.Centre = FVector(Mark.From.X, Mark.From.Y, Mark.At.Z);
            Line.Heading = FMath::Atan2(Span.Y, Span.X);
            Line.LengthCm = float(Length);
            Line.Gap0 = 50.f;
            Line.Gap1 = float(EndGapPx);
            Line.Colour = Piece.Colour * Share;
            Line.Hot = Piece.Hot;
            Line.Opacity = Piece.Opacity;
            Pieces.Add(Line);
        };
        switch (Mark.Kind)
        {
        case EKind::Area:
        {
            Piece.Shape = EShape::Area;
            // A self area (centred on the caster) breathes three outward ripples in the own view.
            Piece.bRipple = !Mark.bThreat && !Mark.bArc && bMain;
            if (!Mark.bThreat && Mark.bArc && bMain)
            {
                // A thrown landing: the tether, the beads of the arc from the hand and the beam with its orb.
                Tether(R / Px + 25., .5f);
                Piece.From = Mark.From;
                Piece.TrajPx = AimArcApexPx;
                Piece.MarkerPx = AimLandingMarkerPx;
            }
            break;
        }
        case EKind::Reach:
        {
            Piece.Shape = EShape::Range;
            Piece.Fringe = Piece.Volum = 0.f;
            Piece.bLite = false;
            break;
        }
        case EKind::Corridor:
        {
            Piece.Shape = EShape::Corridor;
            // The prototype's corridor starts 44 px out from the caster; its x runs from the caster.
            Piece.LengthCm = FMath::Max(Mark.LengthCm, float(60. * Px));
            Piece.WidthCm = Mark.RadiusCm;
            if (Mark.bFlush)
            {
                // A footprint starts where it stands: the prototype's 44 px gap is moved back behind At.
                const double GapCm = 44. * Px;
                Piece.Centre = Mark.At - Ahead * GapCm;
                Piece.LengthCm = float(double(Mark.LengthCm) + GapCm);
            }
            break;
        }
        case EKind::Lock:
        {
            Piece.Shape = EShape::Reticle;
            Piece.bValid = Mark.bValid;
            if (Mark.bThreat)
            {
                // The lock on the local body: the reticle in the danger ink, the windup's clockwise wipe ring round it and the
                // beam with its orb over the body.
                Piece.Wipe = FMath::Max(Piece.Charge, 0.f);
                Piece.Charge = -1.f;
                Piece.Fringe = 0.f;
                Piece.MarkerPx = AimThreatLockMarkerPx;
            }
            else if (!Mark.bValid)
            {
                Piece.Colour = AimBad;
                Piece.Hot = AimBadHot;
                Piece.Fringe = Piece.Volum = 0.f;
            }
            else
            {
                Piece.Fringe = .8f;
                Piece.Volum = .9f;
                Piece.MarkerPx = AimLockMarkerPx;
            }
            if (!Mark.bThreat && Mark.bArc) { Tether(R / Px * 1.7, 1.f); }
            break;
        }
        case EKind::Cone:
        {
            Piece.Shape = EShape::Cone;
            Piece.HalfAngle = FMath::DegreesToRadians(FMath::Clamp(Mark.HalfAngleDeg, 1.f, 179.f));
            break;
        }
        default:
            continue;
        }
        Pieces.Add(Piece);
        if (Piece.bThreat && Piece.Shape != EShape::Range) { NowCharging.Add(Piece); }
    }
    // A threat gone this frame with its charge (or wipe) about full plays its release where it stood.
    for (const FPiece& Was : Charging)
    {
        const float Run = Was.Shape == EShape::Reticle ? Was.Wipe : Was.Charge;
        if (Run < .85f || !Was.bRelease) { continue; }
        const bool bStill = NowCharging.ContainsByPredicate([&Was](const FPiece& Now)
            { return Now.Shape == Was.Shape && FVector::DistSquared2D(Now.Centre, Was.Centre) < 150. * 150.; });
        if (!bStill && Releases.Num() < MaxReleases) { Releases.Add(FRelease{Was, 0.f}); }
    }
    Charging.Reset();
    Charging.Append(NowCharging);
    for (int32 Index = Releases.Num() - 1; Index >= 0; --Index)
    {
        Releases[Index].Age += DeltaSeconds;
        if (Releases[Index].Age >= ReleaseSeconds) { Releases.RemoveAt(Index); }
    }
    for (const FRelease& Each : Releases)
    {
        FPiece Piece = Each.Piece;
        Piece.Release = FMath::Clamp(Each.Age / ReleaseSeconds, 0.f, 1.f);
        Piece.Volum = Piece.MarkerPx = Piece.TrajPx = 0.f;
        Pieces.Add(Piece);
    }
    UsedMarks = 0;
    ShownCurtains = 0;
    for (const FPiece& Piece : Pieces)
    {
        if (Piece.Shape == EShape::Ring) { bOk &= LayRing(Piece.Centre, Piece.RadiusCm, Piece.Colour, Piece.Opacity, UsedRings); }
        else { Lay(Piece, DeltaSeconds); }
        if (!bOk) { break; }
    }
    bOk = bOk && ShowPass();
    if (!bOk && bNotRendering)
    {
        HideAll();
        return false;
    }
    for (int32 Index = UsedRings; Index < ShownRings && Index < Decals.Num(); ++Index)
    {
        if (IsValid(Decals[Index])) { Decals[Index]->SetHiddenInGame(true); }
    }
    for (int32 Index = UsedMarks; Index < Memory.Num(); ++Index) { Memory[Index] = FSlotMemory(); }
    ShownAimMarks = AimMarks;
    ShownThreats = Threats;
    ShownRings = UsedRings;
    ShownMarks = UsedMarks;
    return true;
}

void ALDAimDecalsActor::HideAll()
{
    for (int32 Index = 0; Index < ShownRings && Index < Decals.Num(); ++Index)
    {
        if (IsValid(Decals[Index])) { Decals[Index]->SetHiddenInGame(true); }
    }
    if (IsValid(Pass)) { Pass->bEnabled = false; }
    for (FSlotMemory& Kept : Memory) { Kept = FSlotMemory(); }
    Releases.Reset();
    Charging.Reset();
    UsedMarks = ShownMarks = ShownRings = ShownAimMarks = ShownThreats = ShownCurtains = 0;
}

void ALDAimDecalsActor::Tick(float DeltaSeconds)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAimDecals_Tick);
    const uint64 TickBegan = FPlatformTime::Cycles64();
    Super::Tick(DeltaSeconds);
    ULDHUD* Source = Hud.Get();
    Frame.Reset();
    if (!Source || Source->IsFrozenForTeardown())
    {
        HideAll();
        return;
    }
    Source->CollectAimMarks(Frame);
    // The carrier stands at the local body's feet (this keeps the actor near what it draws).
    if (const APlayerController* Viewer = Source->GetOwningPlayer(); Viewer && Viewer->GetPawn())
    {
        SetActorLocation(Viewer->GetPawn()->GetActorLocation());
    }
    const uint64 PresentBegan = FPlatformTime::Cycles64();
    Present(Frame, DeltaSeconds);
    const uint64 Done = FPlatformTime::Cycles64();
    DevPresentMs = FPlatformTime::ToMilliseconds64(Done - PresentBegan);
    DevTickMs = FPlatformTime::ToMilliseconds64(Done - TickBegan);
}

void ALDAimDecalsActor::EndPlay(const EEndPlayReason::Type Reason)
{
    HideAll();
    Hud.Reset();
    Super::EndPlay(Reason);
}
