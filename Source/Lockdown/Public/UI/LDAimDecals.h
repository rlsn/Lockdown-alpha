#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDAimDecals.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class USplineMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture;
class ULDHUD;
class USceneComponent;

// The aim indicator's marks (docs/systems/VISION_AND_UI.md, aim preview; docs/systems/VFX.md), drawn with art textures through
// the project's decal material M_LDAimArt (Scripts/MakeAimDecalMaterial.py): the tracked _LevelUpSpawn rune, gear, ring and
// arrow textures and, where the local Fab store has it, the Cobalt VFX Starter's flow texture, the clean ring and the starred
// halo cells of its ring atlases, and its Holy aura.
//   Area     a ground landing or a self skill's area: a dark soft-edged disc under it, the rune circle turning slowly, a gear
//            ring turning the other way inside it (the main landing), the Cobalt ring exactly on the hit radius and (the main
//            landing) a small rising aura;
//   Reach    a range: a thin ring texture on its dark under-stamp and a dim Cobalt ring on the radius;
//   Corridor a flight, line or dash: one flowing belt as wide as the flight on a dark belt, ending in a square spearhead decal
//            whose point is the corridor's end;
//   Lock     the unit a targeted skill will strike: a dark disc, a turning ring texture and the Cobalt starred halo at its feet;
//   Cone     a fan from its apex: a dark sector, the rune and the Cobalt ring clipped to it and its two sides lit;
//   Foot     a body's standing ring (the own feet, a Boss): a quiet ring texture and the Cobalt ring.
// Three layers stand off the ground (AAA aim, PO 2026-12-19): a flowing energy wall round each landing and lock (SM_LDAimCylinder
// with M_LDAimWall, fading upward), a glowing ribbon arching from the hand to each thrown landing (SM_LDAimRibbon bent by a
// spline mesh), and the Cobalt aura's motes rising in each landing.
// The same marks carry the own windup's ground warning and the own shots' landings in flight (LDWorldLabels::CollectOwnGroundMarks).
namespace LDAimDecal
{
    enum class EKind : uint8 { Area, Reach, Corridor, Lock, Cone, Foot };
    // Projection depth (cm) up and down: the decals lie on slopes and steps within it.
    constexpr double DepthCm = 160.;
    // The ring textures' rims sit this far out of their half width (the decal is a little wider than the radius): the rune
    // ring's outer rim, the Cobalt clean ring cell's and the starred halo cell's (measured from the textures).
    constexpr double RingRimFraction = .94;
    constexpr double CobaltRingRim = .76;
    constexpr double CobaltHaloRim = .67;
    // The dark disc under an area reaches a little past its rim and fades over the last DiscSoft of its radius.
    constexpr double UnderGrow = 1.12;
    constexpr float DiscSoft = .22f;
    // Turning speeds of the rune and the gear (the material's RotateSpeed, radians per second).
    constexpr float RuneSpin = .3f;
    constexpr float GearSpin = -.55f;
    constexpr float LockSpin = 1.2f;
    // The main landing's aura scale (the Cobalt Holy aura): a light sparkle that leaves the gear and rune readable; a fanned
    // landing's is smaller.
    constexpr float AuraScale = .28f;
    constexpr float SecondaryAuraScale = .2f;
    // The energy wall's height round a main landing, a fanned one and a lock.
    constexpr double WallCm = 50., SecondaryWallCm = 36., LockWallCm = 38.;
    // A thrown landing's arc: from the hand's height, its apex rising with the throw, its ribbon width.
    constexpr double ArcFromCm = 115., ArcApexMinCm = 140., ArcApexMaxCm = 260., ArcWidthCm = 34.;

    struct FMark
    {
        EKind Kind = EKind::Area;
        // Area, Reach, Lock: the centre on the ground. Corridor: the start.
        FVector At = FVector::ZeroVector;
        // Corridor: the way it points (flat).
        FVector Along = FVector::ForwardVector;
        // Area, Reach, Lock: the radius. Corridor: the half width.
        float RadiusCm = 0.f;
        // Corridor: its length from At.
        float LengthCm = 0.f;
        FLinearColor Ink = FLinearColor::White;
        // 1 a main mark; under .9 a secondary one (a fanned landing): no gear ring, no aura, a dimmer rune.
        float Strength = 1.f;
        float Fill = .12f;
        // A short brightening (the self skill's press flash, a tap imprint).
        float Pulse = 0.f;
        // Area: a thrown landing arcs to it from From (the hand). Cone: its half angle (degrees).
        bool bArc = false;
        FVector From = FVector::ZeroVector;
        float HalfAngleDeg = 0.f;
    };
    // The decal ink of a preview colour: its hue purified (the weak channels pushed down) and lit over-bright, so the art keeps
    // a strong element colour through the tone mapper on a sunlit street instead of washing to white.
    LOCKDOWN_API FLinearColor LitInk(const FLinearColor& Preview);
    // The deep blue-violet the dark discs and belts lay under the art.
    LOCKDOWN_API FLinearColor UnderInk(const FLinearColor& Preview);

    // Shared pieces for the world's other markers (an airdrop, a showdown circle, a flight's outline) in the same art.
    // A tracked _LevelUpSpawn texture by name (T_Vfx_*), and the local store's clean Cobalt ring (null without it).
    LOCKDOWN_API UTexture* TrackedTexture(const TCHAR* Name);
    LOCKDOWN_API UTexture* CobaltRingTexture();
    struct FDecalArt
    {
        UTexture* Texture = nullptr;
        FLinearColor Ink = FLinearColor::White;
        float Opacity = 1.f;
        float Spin = 0.f;
        // Tile .5: the first cell of a 2x2 atlas (the Cobalt ring).
        float Tile = 1.f;
        float ConeCos = -2.f;
        float ConeEdge = 0.f;
        float Disc = 0.f;
        int32 Sort = 0;
    };
    // Lays one M_LDAimArt decal on Slot (made under Parent on first use, never colliding or affecting navigation): centred
    // at Parent's origin + Offset, facing Parent's +X, Half wide each way, DepthCm deep. False without the material.
    LOCKDOWN_API bool LayDecal(USceneComponent& Parent, TObjectPtr<UDecalComponent>& Slot, double Half, const FVector& Offset, const FDecalArt& Art);
    // Stands an M_LDAimWall energy wall (SM_LDAimCylinder) on Slot under Parent: a ring of Radius, Height high, flowing up
    // at Pan, fading upward by FadePower. False without the mesh or material.
    LOCKDOWN_API bool StandWall(USceneComponent& Parent, TObjectPtr<UStaticMeshComponent>& Slot, double Radius, double Height,
        const FLinearColor& Ink, float Opacity, float Pan = .55f, float FadePower = 2.5f, UTexture* Texture = nullptr);
}

// The local aim indicator's carrier: a non-replicated, visible, collision-free and navigation-free actor of this machine that
// pools the marks' decals and auras (docs/systems/VISION_AND_UI.md). A controller is hidden in game, and a component of
// a hidden actor never renders, so the marks have an actor of their own. It ticks after the cameras update and before the scene
// is drawn: each tick it asks its HUD for this frame's marks (ULDHUD::CollectAimMarks, the geometry the HUD's screen lines use)
// and lays them, hiding every piece left over; its HUD gone, it hides everything.
UCLASS(Transient, NotPlaceable)
class LOCKDOWN_API ALDAimDecalsActor : public AActor
{
    GENERATED_BODY()
public:
    ALDAimDecalsActor();
    static constexpr int32 MaxDecals = 64;
    static constexpr int32 MaxAuras = 6;
    static constexpr int32 MaxWalls = 8;
    static constexpr int32 MaxArcs = 6;
    void Bind(ULDHUD* InHud);
    // Lays Marks and hides the rest; false when the decal library is missing or the decals do not render.
    bool Present(TConstArrayView<LDAimDecal::FMark> Marks);
    void HideAll();
    // The library loaded and a laid decal confirmed to render: the HUD then leaves these marks to the carrier.
    bool IsLive() const { return bReady && !bNotRendering; }
    bool Ready();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    int32 ShownCount() const { return ShownDecals; }
    int32 ShownWallCount() const { return ShownWalls; }
    // The aim marks laid (every kind but a body's standing Foot ring).
    int32 ShownAimMarkCount() const { return ShownAimMarks; }
    int32 ShownArcCount() const { return ShownArcs; }
    // Whether the Cobalt ring atlases are installed (the local Fab store).
    bool HasCobalt() const { return CobaltRings != nullptr; }

private:
    // Ring: stamped and turning. Belt: flowing along its length on U (a streak sheet). Chevrons: flowing along V (arrow sheets).
    enum class EStampMaterial : uint8 { Ring, Belt, Chevrons };
    // Cell: an atlas cell's corner on a 2x2 sheet (0 or .5 each way; the whole texture when Tile is 1). Disc: a dark disc fading
    // over that share of its radius instead of the texture.
    struct FStampArt
    {
        float Tile = 1.f;
        FVector2f Cell = FVector2f::ZeroVector;
        float Disc = 0.f;
        // A cone's sector: the cosine of its half angle (under -1.5: the whole stamp) and its lit sides.
        float ConeCos = -2.f;
        float ConeEdge = 0.f;
    };
    bool Stamp(EStampMaterial Kind, UTexture* Texture, const FVector& Centre, const FVector& Along, double HalfLength, double HalfWidth,
        const FLinearColor& Main, const FLinearColor& Black, float Opacity, float Spin, int32& Used, const FStampArt& Art = FStampArt());
    // The aura in the mark's one colour (LDHudNext::OwnSkillInk): Cobalt's blue Seraph, gold Radiant or (a green ink: rot) Dawn.
    void RaiseAura(const FVector& Centre, float Scale, const FLinearColor& Ink, int32& Used);
    // A flowing energy wall standing on a ring of Radius, Height high.
    void StandWall(const FVector& Centre, double Radius, double Height, const FLinearColor& Ink, float Opacity, int32& Used);
    // A glowing ribbon arching from From to To (its apex rising with the distance).
    void ArchRibbon(const FVector& From, const FVector& To, double Width, const FLinearColor& Ink, float Opacity, int32& Used);
    UDecalComponent* DecalSlot(int32 Index);

    UPROPERTY() TObjectPtr<UMaterialInterface> RingMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> BeltMaterial;
    UPROPERTY() TObjectPtr<UNiagaraSystem> Aura;
    UPROPERTY() TObjectPtr<UNiagaraSystem> AuraGold;
    UPROPERTY() TObjectPtr<UNiagaraSystem> AuraGreen;
    UPROPERTY() TObjectPtr<UTexture> RuneTexture;
    UPROPERTY() TObjectPtr<UTexture> GearTexture;
    UPROPERTY() TObjectPtr<UTexture> ReachTexture;
    UPROPERTY() TObjectPtr<UTexture> UnderTexture;
    UPROPERTY() TObjectPtr<UTexture> LockTexture;
    UPROPERTY() TObjectPtr<UTexture> TipTexture;
    UPROPERTY() TObjectPtr<UTexture> FlowTexture;
    UPROPERTY() TObjectPtr<UTexture> ChevronTexture;
    UPROPERTY() TObjectPtr<UTexture> CobaltRings;
    UPROPERTY() TObjectPtr<UTexture> CobaltHalos;
    UPROPERTY() TObjectPtr<UTexture> SoftRingTexture;
    UPROPERTY() TObjectPtr<UStaticMesh> WallMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> RibbonMesh;
    UPROPERTY() TObjectPtr<UMaterialInterface> WallMaterial;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Walls;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> WallPaints;
    UPROPERTY() TArray<TObjectPtr<USplineMeshComponent>> Arcs;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> ArcPaints;
    UPROPERTY() TArray<TObjectPtr<UDecalComponent>> Decals;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> RingPaints;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> BeltPaints;
    UPROPERTY() TArray<TObjectPtr<UNiagaraComponent>> Auras;
    TArray<EStampMaterial> SlotMaterial;
    TWeakObjectPtr<ULDHUD> Hud;
    TArray<LDAimDecal::FMark> Frame;
    int32 ShownDecals = 0;
    int32 ShownAuras = 0;
    int32 ShownWalls = 0;
    int32 ShownAimMarks = 0;
    int32 ShownArcs = 0;
    bool bTried = false;
    bool bReady = false;
    bool bNotRendering = false;
};
