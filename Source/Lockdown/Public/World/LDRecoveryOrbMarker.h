#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Development/LDDemoContentDefinitions.h"
#include "LDRecoveryOrbMarker.generated.h"

// Client-side presentation of a field pickup that the observer is allowed to see: the health pack cross, tinted per rune.
UCLASS(Blueprintable, NotPlaceable, Transient)
class LOCKDOWN_API ALDRecoveryOrbMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDRecoveryOrbMarker();
    static TSubclassOf<ALDRecoveryOrbMarker> PresentationClass();
    static FSoftObjectPath PresentationPath();
    // A health pack keeps the cross material as authored; a rune tints the cross's CrossColor and CrossGlow parameters.
    bool Build(const FVector& CenterCm, ELDFieldPickupKind InKind, uint64 InSerial, uint32 InGeneration, FString& Error);
    ELDFieldPickupKind GetKind() const { return Kind; }
    uint64 GetSerial() const { return Serial; }
    uint32 GetGeneration() const { return Generation; }
protected:
    // The cross colors of the runes; the glow is the color times GlowScale.
    UPROPERTY(EditDefaultsOnly, Category = "Rune") FLinearColor SpeedColor = FLinearColor(0.80f, 0.03f, 0.02f);
    UPROPERTY(EditDefaultsOnly, Category = "Rune") FLinearColor DamageColor = FLinearColor(0.02f, 0.08f, 0.85f);
    UPROPERTY(EditDefaultsOnly, Category = "Rune") FLinearColor ShieldColor = FLinearColor(0.02f, 0.62f, 0.78f);
    UPROPERTY(EditDefaultsOnly, Category = "Rune") FLinearColor StealthColor = FLinearColor(0.01f, 0.01f, 0.012f);
    UPROPERTY(EditDefaultsOnly, Category = "Rune") FLinearColor ArcaneColor = FLinearColor(0.85f, 0.10f, 0.45f);
    // Phase 2D 属性回血球: the same cross in gold, so a point orb reads apart from a plain recovery orb and every rune.
    UPROPERTY(EditDefaultsOnly, Category = "Rune") FLinearColor PointOrbColor = FLinearColor(1.f, 0.62f, 0.05f);
    UPROPERTY(EditDefaultsOnly, Category = "Rune", meta = (ClampMin = "0")) float GlowScale = 0.3f;
private:
    bool Tint(FString& Error);
    ELDFieldPickupKind Kind = ELDFieldPickupKind::Recovery;
    uint64 Serial = 0;
    uint32 Generation = 0;
};
