#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "World/LDCaptureMarker.h"
#include "LDShowdownRingMarker.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UDecalComponent;
class UStaticMeshComponent;

// Local presentation of one painted circle pair (LDGroundRing) around a public centre: the current circle and, while it is
// previewed, the next one. The HUD owns one per Turf Rush delivery gate (ULDHUD::SyncGateRings) and one for a mid-field
// objective's circle (the mini flag or the arena). P3-C: its ground grammar (LDGroundRing::EGrammar) follows the key it is built
// with (a contested gate or objective lays the warm-gold double track over its circle; a boost pad is no circle but the street's
// air-pressure guide plate SM_LD_SpeedPad lying along its road and slope, its teal chevrons and gold fins breathing, with a low
// DashWake air flow along it; a teal chevron decal over a gold under-stroke stands in while the plate is not imported) unless
// SetGrammar names another. Phase 5A: a delivery gate, the open F3 dock and a mini flag also stand their catalog prop on the circle
// (EFixture, LDObjectiveProps).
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
    // A runway's forward direction (ground plane, unit): by default the pad's seated road forward from the public match
    // (LDGroundRing::RunwayAlong); SetRunwayForward fixes it on the ground plane.
    void SetRunwayForward(const FVector2D& Forward);
    const FVector2D& GetRunwayForward() const { return RunwayForward; }
    bool IsBaseShown() const;
    // The runway is shown: its plate, or the chevron decal standing in for it; and its air flow, where effects show.
    bool IsRunwayShown() const;
    bool IsRunwayPlateShown() const;
    bool IsRunwayWindShown() const;
    // The road's forward the runway lies along (unit, pitched with the slope).
    const FVector& GetRunwayAlong() const { return ShownAlong; }
    static FLinearColor SafeColor();
    static FLinearColor PreviewColor();
    uint32 GetGeneration() const { return Generation; }
    uint32 GetKey() const { return Key; }
    const FVector& GetCentre() const { return Centre; }
    double GetSafeRadius() const { return SafeRadius; }
    bool IsPreviewShown() const;
    bool IsPresentationOnly() const;
    // Phase 5A (LDObjectiveProps): the objective's standing prop on this circle, read from the public match by the circle's centre:
    // a delivery gate's turnstile and the open F3 dock's counter on its edge facing the centre (the gate towards the turf, the dock
    // towards the box's start), lit while a delivery read runs or is held; an F1 mini flag's banner inside its circle in the seat
    // tint of whoever sprays it (neutral when nobody does). None for any other circle, or while its prop is not in the catalog.
    // 3D: an announced F3 dock already stands on standby, lit at DockStandbyGlow of the dock green.
    static constexpr float DockStandbyGlow = .08f;
    enum class EFixture : uint8 { None, Gate, Dock, Flag };
    EFixture GetFixture() const { return Fixture; }
    bool IsFixtureShown() const;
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
    // P3-C: the contested gold double track; the boost pad's runway: the teal chevron decal, its gold under-stroke and the air flow.
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Base;
    // The circles' look (AAA rings, PO 2026-12-19): the chord rings above keep the layout and every visibility rule but no
    // longer render; each shown circle is an art decal ring on the ground and a flowing energy wall on its edge.
    UPROPERTY() TObjectPtr<UDecalComponent> SafeArt;
    UPROPERTY() TObjectPtr<UDecalComponent> PreviewArt;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> SafeWall;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> PreviewWall;
    double PreviewRadius = 0;
    void SyncArt();
    UPROPERTY() TObjectPtr<UDecalComponent> Runway;
    UPROPERTY() TObjectPtr<UDecalComponent> RunwayUnder;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BasePaint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RunwayPaint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RunwayUnderPaint;
    UPROPERTY() TObjectPtr<class UNiagaraComponent> RunwayWind;
    // The plate (LDSliceVfx::EMesh::SpeedPad): Body the flat character paint in dark iron, Trim the slice material breathing.
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Plate;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> PlateBody;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> PlateTrim;
    LDGroundRing::EGrammar Grammar = LDGroundRing::EGrammar::Contested;
    FVector2D RunwayForward = FVector2D::ZeroVector;
    // The road's forward the runway lies along (unit, pitched with the slope).
    FVector ShownAlong = FVector::ZeroVector;
    bool bRunwayForwardFixed = false;
    // The decal paint or the plate's paints failed once this build (reported once, never retried every frame).
    bool bRunwayPaintFailed = false;
    bool bPlatePaintFailed = false;
    double LaidBaseCm = 0;
    double LaidRunwayCm = 0;
    FVector LaidRunwayAlong = FVector::ZeroVector;
    float LaidWindScale = -1.f;
    void ShowRunway(double RadiusCm);
    void HideRunway();
    // Lays the plate when its mesh and paints are there; false (the decal stands in) otherwise.
    bool ShowPlate(double RadiusCm, bool bRelay, float EffectScale);
    // Phase 5A: stands, lights and tints the fixture for the circle of RadiusCm (hidden for none).
    void ShowFixture(double RadiusCm);
    void HideFixture();
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Prop;
    EFixture Fixture = EFixture::None;
    FBox PropBounds = FBox(ForceInit);
    double PropLaidCm = 0;
    FVector PropToward = FVector::ZeroVector;
    FLinearColor PropGlow = FLinearColor(-1.f, -1.f, -1.f, -1.f);
    FLinearColor PropTint = FLinearColor(-1.f, -1.f, -1.f, -1.f);
    // A1: the gate's last seen read (emblem serial, due time) and when a kill last pushed it on (world seconds; <0 none).
    uint32 SeenDueSerial = 0;
    int64 SeenDueAtMs = 0;
    double GateBurstAt = -1.;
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
