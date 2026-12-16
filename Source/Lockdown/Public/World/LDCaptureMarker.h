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
    void ShowBand();
    FVector Center = FVector::ZeroVector;
    double Radius = 0;
    uint32 Generation = 0;
    ELDCircleState Shown = ELDCircleState::NotOpen;
    TOptional<FLinearColor> ViewerTint;
};
