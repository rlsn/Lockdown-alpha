#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDAimDecals.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class UPostProcessComponent;
class UTexture2D;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UTexture;
class ULDHUD;
class USceneComponent;

// The aim indicator's marks (docs/systems/VISION_AND_UI.md, aim preview; docs/systems/VFX.md, aim indicator), drawn by the
// procedural targeting pass M_LDAimTarget (Scripts/MakeAimTargetMaterial.py, a port of the PO-approved prototype
// Artifacts/ux-candidates/aim-vfx-redesign/targeting-v2/b.html): one post-process material after the tone mapper composites
// every mark of the frame over the scene as the prototype composites over its screenshot, the marks read from a small table
// texture (one row per shape):
//   Area      the circular area (a landing, a self area): own view with the living filament; a threat with its charge, the
//             burning cracks and the 24-segment countdown; a thrown own landing also lays a marching tether from the caster,
//             the beads of its arc and a beam with an orb over the landing; a secondary (fanned) landing only its boundary
//             filament and ground light, or as a threat its boundary and cracks;
//   Reach     a range: the thin dashed ring with 12 ticks;
//   Corridor  a flight, line or dash: the corridor from the caster; a threat charges from its start;
//   Lock      the unit a targeted skill will strike: the precision reticle (its invalid look when out of range), a tether from
//             the caster; a threat lock (on the local body) adds the clockwise wipe ring of the windup;
//   Cone      a fan from its apex;
//   Foot      a body's standing ring (the own feet, a Boss): the tracked thin ring through the art decal M_LDAimArt.
// A light curtain with rising motes (the prototype's volum) stands on the outline of every main area, cone, corridor and
// reticle; a lock adds the beam and orb over its target. The ground layer paints only the ground (bodies stay clean); the
// standing layers are hidden behind nearer bodies and walls; overlapping marks never add up in brightness.
// Two views of the same shapes (FMark::bThreat): own (the skill's one colour, a warm-white core) and threat (danger
// red-orange, what other players see to dodge, charging with Progress). A threat mark that ends with its charge full plays
// the release (flash, dissolve, shock ring) for ReleaseSeconds after it is gone.
namespace LDAimDecal
{
    enum class EKind : uint8 { Area, Reach, Corridor, Lock, Cone, Foot };
    // Projection depth (cm) up and down: the decals lie on slopes and steps within it.
    constexpr double DepthCm = 160.;
    // The ring textures' rims sit this far out of their half width (the decal is a little wider than the radius): the rune
    // ring's outer rim and the Cobalt clean ring cell's (measured from the textures); the tracked thin ring T_Vfx_circle02's.
    constexpr double RingRimFraction = .94;
    constexpr double CobaltRingRim = .76;
    constexpr double TrackedRingRim = .815;
    // A thrown landing's hand height (the HUD records where a throw leaves the hand).
    constexpr double ArcFromCm = 115.;
    // A new mark's reveal and a finished threat's release (seconds).
    constexpr float RevealSeconds = .45f;
    constexpr float ReleaseSeconds = .8f;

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
        // Corridor: a placed footprint (a wall, a board's face, a tape, a relay's highlight): its rectangle runs exactly from At
        // for LengthCm, without the aim corridor's gap at the caster.
        bool bFlush = false;
        FLinearColor Ink = FLinearColor::White;
        // 1 a main mark; under .9 a secondary one (a fanned landing): dimmer, no tether.
        float Strength = 1.f;
        float Fill = .12f;
        // A short brightening (the self skill's press flash, a tap imprint).
        float Pulse = 0.f;
        // Area (a thrown landing) and Lock: the caster at From, a tether runs from it. Cone: its half angle (degrees).
        bool bArc = false;
        FVector From = FVector::ZeroVector;
        float HalfAngleDeg = 0.f;
        // A windup's or a landing's run to its impact (0..1); under 0 a plain aim.
        float Progress = -1.f;
        // The whole run's real length (s: the windup to its impact, a landing's warning from when it showed); 0 unknown. A
        // threat's charge is drawn one frame ahead on it, so even a windup of a few frames sweeps full at its impact.
        float RunSeconds = 0.f;
        // A threat that ends with its run about full plays its release there (false: a ring that is not where it strikes,
        // such as a thrown skill's accent or heavy ring at the caster's feet).
        bool bRelease = true;
        // Lock: the target is in reach (the reticle's invalid look when not).
        bool bValid = true;
        // Another player's warning (or the dev preview of the own cast as others see it): danger ink and a closing fill.
        bool bThreat = false;
        // An own mark's skill element (LDHudNext::OwnSkillInk: 0 none, 1..5): the targeting look's own colour, white for none.
        // -1: read from Ink.
        int8 Element = -1;
    };
    // The danger ink every threat mark takes (the enemy ground ink).
    LOCKDOWN_API FLinearColor ThreatInk(float Opacity);
    // The decal ink of a preview colour: its hue purified (the weak channels pushed down) and lit over-bright, so the art keeps
    // a strong element colour through the tone mapper on a sunlit street instead of washing to white.
    LOCKDOWN_API FLinearColor LitInk(const FLinearColor& Preview);
    // The deep blue-violet the dark discs and belts lay under the art.
    LOCKDOWN_API FLinearColor UnderInk(const FLinearColor& Preview);

    // Shared pieces for the world's other markers (an airdrop, a showdown circle, a flight's outline) in the same art.
    // A tracked _LevelUpSpawn texture by name (T_Vfx_*), and the local store's clean Cobalt ring (null without it).
    LOCKDOWN_API UTexture* TrackedTexture(const TCHAR* Name);
    LOCKDOWN_API UTexture* CobaltRingTexture();
    // Every asset the marks and these pieces load by name on first use (the existing ones only), for a background preload.
    LOCKDOWN_API void AddPreloadPaths(TArray<FSoftObjectPath>& Out);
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
// holds the targeting pass (an unbound post-process component with the M_LDAimTarget instance and its mark table) and pools
// the standing rings' decals (docs/systems/VISION_AND_UI.md). A controller is hidden in game, and a component of a hidden
// actor never renders, so the marks have an actor of their own. It ticks after the cameras update and before the scene is
// drawn: each tick it asks its HUD for this frame's marks (ULDHUD::CollectAimMarks, the geometry the HUD's screen lines use)
// and writes them, switching the pass off with no mark and hiding every ring left over; its HUD gone, it hides everything.
UCLASS(Transient, NotPlaceable)
class LOCKDOWN_API ALDAimDecalsActor : public AActor
{
    GENERATED_BODY()
public:
    ALDAimDecalsActor();
    static constexpr int32 MaxDecals = 16;
    static constexpr int32 MaxMarks = 32;
    static constexpr int32 MarkColumns = 9;
    static constexpr int32 MaxReleases = 8;
    void Bind(ULDHUD* InHud);
    // Writes Marks and hides the rest; false when the material is missing or the pass or rings do not render.
    bool Present(TConstArrayView<LDAimDecal::FMark> Marks, float DeltaSeconds = 0.f);
    void HideAll();
    // The material loaded and the pass confirmed to render: the HUD then leaves these marks to the carrier.
    bool IsLive() const { return bReady && !bNotRendering; }
    bool Ready();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // The shapes shown: the pass's marks plus the standing rings.
    int32 ShownCount() const { return ShownMarks + ShownRings; }
    // The aim marks laid (every kind but a body's standing Foot ring), those laid as threats and the releases playing.
    int32 ShownAimMarkCount() const { return ShownAimMarks; }
    int32 ShownThreatCount() const { return ShownThreats; }
    int32 ShownReleaseCount() const { return Releases.Num(); }
    // The marks standing a light curtain.
    int32 ShownCurtainCount() const { return ShownCurtains; }
    // The marks the HUD gave the last tick (the aim capture writes each one's screen box beside a still).
    TConstArrayView<LDAimDecal::FMark> LaidMarks() const { return Frame; }
    // The last tick's game-thread cost (ms): the whole tick (the HUD's mark collection and Present) and Present alone (with
    // the mark table's upload); read by the aim capture's perf stage.
    double DevTickMs = 0.;
    double DevPresentMs = 0.;

private:
    // The targeting pass's shapes (the mark table's first column, x).
    enum class EShape : uint8 { Area = 0, Cone = 1, Reticle = 2, Corridor = 3, Range = 4, Tether = 5, Ring = 255 };
    struct FPiece
    {
        EShape Shape = EShape::Area;
        // The ground point (its Z the ground the shape lies on): a circle's centre, a cone's apex, a corridor's or tether's start.
        FVector Centre = FVector::ZeroVector;
        // The shape's heading (radians, from +X toward +Y).
        double Heading = 0.;
        float RadiusCm = 0.f, HalfAngle = 0.f, LengthCm = 0.f, WidthCm = 0.f;
        FLinearColor Colour = FLinearColor::White, Hot = FLinearColor::White;
        float Opacity = 1.f, Charge = -1.f, Wipe = -1.f, Release = -1.f, Fringe = 0.f, Pulse = 0.f;
        float Gap0 = 50.f, Gap1 = 200.f;
        // The standing layers: the curtain and motes (0 none), the beam and orb's height and the thrown arc's apex (px, 0 none),
        // the arc leaving From.
        float Volum = 0.f, MarkerPx = 0.f, TrajPx = 0.f;
        FVector From = FVector::ZeroVector;
        bool bThreat = false, bValid = true, bRipple = false, bLite = false, bRelease = true;
    };
    // A finished threat playing its release.
    struct FRelease { FPiece Piece; float Age = 0.f; };
    // What a mark row showed last frame: the same shape close by keeps its age (the reveal and the reticle's acquire).
    struct FSlotMemory { EShape Shape = EShape::Ring; bool bThreat = false; FVector At = FVector::ZeroVector; float Age = 0.f; };
    void Lay(const FPiece& Piece, float DeltaSeconds);
    bool LayRing(const FVector& Centre, double Radius, const FLinearColor& Ink, float Opacity, int32& Used);
    UDecalComponent* DecalSlot(int32 Index);
    // Uploads the rows written this frame and switches the pass on or off; false when it does not render.
    bool ShowPass();

    UPROPERTY() TObjectPtr<UMaterialInterface> TargetMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> RingMaterial;
    UPROPERTY() TObjectPtr<UTexture> TrackedRing;
    UPROPERTY() TObjectPtr<UPostProcessComponent> Pass;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> PassPaint;
    UPROPERTY() TObjectPtr<UTexture2D> MarkTable;
    UPROPERTY() TArray<TObjectPtr<UDecalComponent>> Decals;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> RingPaints;
    TArray<FLinearColor> Rows;
    // The pass's material as ld.Aim.Material last named it (dev builds; empty: M_LDAimTarget).
    FString PassSource;
    // The rows last sent to MarkTable (the texture keeps them while the pass is off).
    TArray<FLinearColor> Uploaded;
    TArray<FSlotMemory> Memory;
    TArray<FRelease> Releases;
    // Last frame's charging threats (a release starts when one is gone at full charge).
    TArray<FPiece> Charging;
    TWeakObjectPtr<ULDHUD> Hud;
    TArray<LDAimDecal::FMark> Frame;
    int32 UsedMarks = 0;
    int32 ShownMarks = 0;
    int32 ShownRings = 0;
    int32 ShownAimMarks = 0;
    int32 ShownThreats = 0;
    int32 ShownCurtains = 0;
    bool bTried = false;
    bool bReady = false;
    bool bNotRendering = false;
    // Frames the pass still draws with no mark after the carrier is ready (ShowPass: its pipeline state built at spawn).
    int32 WarmFrames = 3;
};
