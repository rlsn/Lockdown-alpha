#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "World/LDCaptureMarker.h"
#include "LDShowdownRingMarker.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

// Local presentation of one painted circle pair (LDGroundRing) around a public centre: the current circle and, while it is
// previewed, the next one. The HUD owns one per Turf Rush delivery gate (ULDHUD::SyncGateRings) and one for a mid-field
// objective's circle (the mini flag or the arena). P3-C: its ground grammar (LDGroundRing::EGrammar) follows the key it is built
// with (a contested gate or objective lays the warm-gold double track over its circle; a boost pad is a mint-teal runway with a
// double chevron along its route instead of a circle) unless SetGrammar names another.
// It is never replicated and has no collision, navigation, sight or height effect; the authority judges every circle from
// the same approved parameters.
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDShowdownRingMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDShowdownRingMarker();
    // Paints the rings for one circle (Key: the showdown or an objective serial) of one match generation; false with a
    // reason when the cooked mesh or material is missing.
    bool Build(const FVector& CentreCm, uint32 InGeneration, uint32 InKey, const FLinearColor& Tint, FString& Error);
    // The current circle and the previewed next circle (bPreview). A radius the ground ring cannot draw hides that ring.
    void Show(double SafeRadiusCm, bool bPreview, double PreviewRadiusCm);
    // Repaints the current circle's line (画地 on the mid-field objective reads in the viewer's own ink); the glow keeps
    // the tint the circle was built in.
    void ShowSafeTint(const FLinearColor& Tint);
    void SetGrammar(LDGroundRing::EGrammar InGrammar) { Grammar = InGrammar; }
    LDGroundRing::EGrammar GetGrammar() const { return Grammar; }
    // A runway's forward direction (ground plane, unit): by default RunwayForward from the public match (the turf and the
    // gates); SetRunwayForward fixes it.
    void SetRunwayForward(const FVector2D& Forward);
    const FVector2D& GetRunwayForward() const { return RunwayForward; }
    bool IsBaseShown() const;
    bool IsRunwayShown() const;
    static FLinearColor SafeColor();
    static FLinearColor PreviewColor();
    uint32 GetGeneration() const { return Generation; }
    uint32 GetKey() const { return Key; }
    const FVector& GetCentre() const { return Centre; }
    double GetSafeRadius() const { return SafeRadius; }
    bool IsPreviewShown() const;
    bool IsPresentationOnly() const;
private:
    // Re-lays Ring at RadiusCm when it changed by at least a centimetre; false (ring hidden) when it cannot be drawn.
    static bool Relay(UInstancedStaticMeshComponent* Ring, double RadiusCm, double& InOutLaidCm);
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Safe;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Preview;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SafePaint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> PreviewPaint;
    // The designed looks over the lines: the danger side of the safe ring, the broken line of the next one.
    UPROPERTY() TObjectPtr<class UNiagaraComponent> SafeGlow;
    UPROPERTY() TObjectPtr<class UNiagaraComponent> PreviewGlow;
    // P3-C: the contested gold double track and the boost pad's runway.
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Base;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Runway;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BasePaint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RunwayPaint;
    LDGroundRing::EGrammar Grammar = LDGroundRing::EGrammar::Contested;
    FVector2D RunwayForward = FVector2D::ZeroVector;
    bool bRunwayForwardFixed = false;
    double LaidBaseCm = 0;
    double LaidRunwayCm = 0;
    FVector2D LaidRunwayForward = FVector2D::ZeroVector;
    void ShowRunway(double RadiusCm);
    FVector Centre = FVector::ZeroVector;
    FLinearColor SafeTint = FLinearColor::Transparent;
    // The tint Build painted the circle in: its glow's colour (ShowSafeTint repaints only the line).
    FLinearColor GlowTint = FLinearColor::Transparent;
    double SafeRadius = 0;
    double LaidSafeCm = 0;
    double LaidPreviewCm = 0;
    uint32 Generation = 0;
    uint32 Key = 0;
};
