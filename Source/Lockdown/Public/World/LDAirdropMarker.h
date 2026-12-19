#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Framework/LDCaptureTypes.h"
#include "LDAirdropMarker.generated.h"

class UDecalComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;

// Presentation of the current airdrop (天降外卖, D26 #79): a flat painted ring at the approved AIRDROP.PickupRadiusCm
// around the public drop point while it is announced, plus the landed prop once it has landed: the catalog's takeaway bag
// (Phase 5A, LDObjectiveProps::AirdropBag) on its footprint centre, else the catalog's airdrop crate (#97). It only
// mirrors the accepted public airdrop view; it is never replicated and has no collision, navigation, sight or height
// effect.
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDAirdropMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDAirdropMarker();
    // Lays the ring and crate for one drop of one match generation; false with a reason when the cooked mesh or
    // material or the art crate is missing or the view names no drop.
    bool Build(const FLDAirdropView& View, double RadiusCm, uint32 InGeneration, FString& Error);
    // Phase 2B F3: the black box on a hazard-yellow ring of the pickup radius at the box's public place: the catalog's escort case
    // (Phase 5A, LDObjectiveProps::EscortCase), else the airdrop crate; MoveTo follows the box (or its carrier's public marker)
    // as the public view moves it.
    bool BuildEscort(const FVector& BoxCm, double RadiusCm, uint32 InGeneration, uint64 InSerial, FString& Error);
    void MoveTo(const FVector& At);
    // Review1-B: the black box's crate stands only while the box lies on the ground; while someone carries it the ring
    // follows his public marker without a crate (Phase 5A: a ~52 cm case rides on his back, on his body only where the local
    // observer sees it, ULDHumanoidVisualComponent).
    static bool EscortCrateShown(const FLDObjectiveView& Row);
    void ShowEscortCrate(bool bShow);
    // 3D: while the F3 escort is only announced its box point (the objective's OriginCm) shows the ring and the dim beacon, no box.
    void ShowEscortAnnounced(bool bAnnounced);
    static FLinearColor EscortColor();
    // Mirrors the phase of the same drop: the crate appears on landing; a claimed drop shows nothing.
    void ShowPhase(ELDAirdropPhase Phase);
    static FLinearColor Color();
    uint32 GetGeneration() const { return Generation; }
    uint64 GetSerial() const { return Serial; }
    ELDAirdropPhase GetPhase() const { return Shown; }
    const FVector& GetCenter() const { return Center; }
    double GetRadius() const { return Radius; }
    bool IsCrateVisible() const;
    // 3D: the dim landing beacon standing while the drop is only announced (hidden on landing, for escorts and once claimed).
    bool IsBeaconVisible() const;
    bool IsPresentationOnly() const;
    static constexpr double BeaconWidthCm = 14.;
    static constexpr double BeaconHeightCm = 900.;
    static FTransform BeaconTransform();
private:
    bool LayBeacon(FString& Error, const FLinearColor& Ink);
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Beacon;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BeaconPaint;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Ring;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Crate;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RingPaint;
    // The look (AAA, PO 2026-12-19): the ring and beacon chords keep their layout and visibility rules but no longer render;
    // the shown ring is an art decal with an energy wall on its edge, the beacon a light pillar falling from the sky.
    UPROPERTY() TObjectPtr<UDecalComponent> RingArt;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> RingWall;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Pillar;
    FLinearColor ArtInk = FLinearColor::White;
    void SyncArt();
    static constexpr double PillarRadiusCm = 38.;
    FVector Center = FVector::ZeroVector;
    double Radius = 0;
    uint32 Generation = 0;
    uint64 Serial = 0;
    ELDAirdropPhase Shown = ELDAirdropPhase::None;
};
