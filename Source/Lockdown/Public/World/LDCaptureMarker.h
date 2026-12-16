#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Framework/LDCaptureTypes.h"
#include "LDCaptureMarker.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

class UPrimitiveComponent;
class UNiagaraComponent;
class USceneComponent;

// A flat painted ring of chords on the registered ground, shared by the capture and dorm boundaries. Presentation only:
// no collision, overlap, navigation or shadow, and its dimensions never change an approved radius or rule.
namespace LDGroundRing
{
    // Constructor-time: the ring component on the cooked engine cube with every gameplay influence off.
    LOCKDOWN_API UInstancedStaticMeshComponent* Create(AActor& Owner, FName Name);
    // Lays the chords of a closed circle of RadiusCm around the owner's origin; false when it cannot be drawn. P1-C: the ring
    // is laid inside the circle, its painted outer edge exactly RadiusCm (the approved boundary a body inside reads).
    LOCKDOWN_API bool Lay(UInstancedStaticMeshComponent* Ring, double RadiusCm);
    // The chord instances Lay places for RadiusCm (engine-cube transforms round the origin); false (none) when it cannot be drawn.
    LOCKDOWN_API bool ChordTransforms(double RadiusCm, TArray<FTransform>& Out);
    // The farthest painted point of such chords from the origin in plan (cm).
    LOCKDOWN_API double OuterEdgeCm(TConstArrayView<FTransform> Chords);
    // The centre line of the band laid inside RadiusCm (its outer edge less half its width): where its glow sits.
    LOCKDOWN_API double BandCentreCm(double RadiusCm);
    // Tints the ring with the generated character material; false with a reason when it is missing.
    LOCKDOWN_API bool Paint(AActor& Owner, UInstancedStaticMeshComponent& Ring, UMaterialInstanceDynamic*& OutPaint, FString& Error);
    LOCKDOWN_API bool IsPresentationOnly(const UPrimitiveComponent* Component);
    // The ring's designed look over its line (LDSliceVfx::ESystem System: a band, the danger side, the next ring, an
    // area), kept on Owner at Centre and RadiusCm in Tint; bShow false, or a process that cannot show it, removes
    // Existing and returns null. Presentation only.
    LOCKDOWN_API UNiagaraComponent* Glow(USceneComponent& Owner, UNiagaraComponent* Existing, bool bShow, uint8 System, const FVector& Centre, double RadiusCm,
        const FLinearColor& Tint, float Intensity = 2.2f);

    // P3-C 四类地面几何语法 (docs/systems/VFX.md §地面语法): what a ground circle is tells by its shape and height, not its colour
    // alone. Contested: a contested objective (the centre turf, a delivery gate or dock, a mini flag, the arena) lays a static
    // double track of warm gold (ContestedGold) inside its approved edge, lifted BaseLiftCm over the ground inks and element
    // decals so a fire floor never swallows it. Runway: a boost pad is no circle but a mint-teal (RunwayTeal) cut-corner runway
    // with a double chevron (») pointing along the route's forward direction (RunwayForward). Plain: the rest's dummy ring.
    enum class EGrammar : uint8 { Plain, Contested, Runway };
    // The grammar of a HUD ring key (ULDHUD::SyncGateRings, SyncBoostRings, SyncObjectiveRing, SyncRestDummyRing): a boost pad's
    // 0xB0000000 | index, the rest dummy's 0xD0000000 | serial; every other key (a gate, an objective) is contested.
    LOCKDOWN_API EGrammar GrammarOfKey(uint32 Key);
    LOCKDOWN_API FLinearColor ContestedGold();
    LOCKDOWN_API FLinearColor RunwayTeal();
    constexpr double BaseTrackWidthCm = 5.;
    constexpr double BaseTrackGapCm = 14.;
    constexpr double BaseLiftCm = 4.;
    // The double track's chords: an outer track whose painted edge is RadiusCm and an inner one BaseTrackGapCm further in.
    LOCKDOWN_API bool BaseTrackTransforms(double RadiusCm, TArray<FTransform>& Out);
    // The way a runner crosses a boost pad, on the ground plane from public data only: towards the delivery gate the pad's route
    // leads to (the gate the pad is the smallest detour to from the turf), else away from the turf; unit length (world -Y is
    // north on L_Demo, never assumed here).
    LOCKDOWN_API FVector2D RunwayForward(const FVector& PadCm, const FVector& TurfCm, TConstArrayView<FVector> GatesCm);
    // The runway's strokes round the pad's origin (each a start and an end on the ground plane), all inside RadiusCm: its
    // cut-corner outline first (RunwayOutlineStrokes), then the two chevrons' arms, each ending on its chevron's tip ahead.
    constexpr int32 RunwayOutlineStrokes = 8;
    LOCKDOWN_API bool RunwayStrokes(double RadiusCm, const FVector2D& Forward, TArray<TPair<FVector2D, FVector2D>>& Out);
    LOCKDOWN_API bool RunwayTransforms(double RadiusCm, const FVector2D& Forward, TArray<FTransform>& Out);
    // 画地为牢's low fence: posts and a top rail standing on the zone's edge, FenceHeightCm tall (35-45 cm).
    constexpr double FenceHeightCm = 40.;
    LOCKDOWN_API bool FenceTransforms(double RadiusCm, TArray<FTransform>& Out);
    // An enemy ground field's dark-flame skirt (FFA): a 2 px (5 cm) line SkirtGapCm outside its edge, danger red.
    constexpr double SkirtGapCm = 4.;
    constexpr double SkirtWidthCm = 5.;
    LOCKDOWN_API FLinearColor SkirtRed();
    // A cube segment from A to B on the ground plane, WidthCm wide and HeightCm tall, lifted LiftCm (engine cube transforms).
    LOCKDOWN_API FTransform StrokeTransform(const FVector& A, const FVector& B, double WidthCm, double HeightCm, double LiftCm);
    // A ground field laid by another contender (FFA: every other seat is an enemy; OwnSeat MAX_uint8 when the local body has none).
    LOCKDOWN_API bool IsEnemyField(uint8 OwnerSeat, uint8 OwnSeat);
    // The skirt's line round a closed local outline: each point pushed SkirtGapCm + SkirtWidthCm outward from the origin (a
    // sector's apex stays), so it runs SkirtGapCm outside a 5 cm rim drawn on the outline.
    LOCKDOWN_API void SkirtOutline(TConstArrayView<FVector> Outline, TArray<FVector>& Out);
    // 画地为牢 read from the public match only: a zone circle holds a contested read when it covers a delivery gate (or the F3
    // dock) whose carrier's read a zone holds (bDeliverHeld with FLDCarrierPingView::bZoneHeld), or the final turf while a spray
    // there is frozen (a spray not running with kept progress). Presentation only: the authority decides every hold.
    LOCKDOWN_API bool HoldsRead(const FVector& ZoneCm, double ZoneRadiusCm, const FLDPublicMatchView& Public);
}

// Local presentation of the final turf: a flat painted ring on the ground at the turf's radius around its flagpole, in its
// public state's ink.
// Each machine builds it from its own world data and only mirrors the accepted public spray state; it is never
// replicated and has no collision, navigation, sight or height effect.
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDCaptureMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDCaptureMarker();
    // Lays the ring for one match generation; false with a reason when the cooked mesh or material is missing.
    bool Build(const FVector& CenterCm, double RadiusCm, uint32 InGeneration, FString& Error);
    void ShowState(ELDCircleState State);
    // The contested base's chords shown (P3-C; twice LDGroundRing's segment count once built).
    int32 GetBaseSegmentCount() const;
    // 画地 for this machine's player: while set, the ring is painted in his own ink instead of its state's (local
    // presentation only; the glow keeps the state's ink).
    void ShowViewerTint(const FLinearColor* Ink);
    bool HasViewerTint() const { return ViewerTint.IsSet(); }
    static FLinearColor ColorFor(ELDCircleState State);
    uint32 GetGeneration() const { return Generation; }
    const FVector& GetCenter() const { return Center; }
    double GetRadius() const { return Radius; }
    ELDCircleState GetShownState() const { return Shown; }
    int32 GetSegmentCount() const;
    // True while the ring is pure presentation: no collision, overlap or navigation influence.
    bool IsPresentationOnly() const;
private:
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Ring;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Paint;
    UPROPERTY() TObjectPtr<UNiagaraComponent> Band;
    // P3-C: the contested turf's static warm-gold double track over the band (LDGroundRing::BaseTrackTransforms).
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Base;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BasePaint;
    void ShowBand();
    FVector Center = FVector::ZeroVector;
    double Radius = 0;
    uint32 Generation = 0;
    ELDCircleState Shown = ELDCircleState::NotOpen;
    TOptional<FLinearColor> ViewerTint;
};
