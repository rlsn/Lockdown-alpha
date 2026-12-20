#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "LDWallChips.generated.h"

class UStaticMesh;
class UStaticMeshComponent;

// A wall slam's stone chips (ELDMechanicFx::WallSlam on concrete): a short burst of the lockdown-creations chip meshes thrown
// off the wall's face, falling, bouncing once and settling, gone within a second. Presentation only, never a rule.
namespace LDWallChips
{
    // At most MaxPerSlam chips per slam out of a fixed pool of PoolSize; a new slam over a full pool takes the oldest chips.
    constexpr int32 MaxPerSlam = 10;
    constexpr int32 PoolSize = 30;
    // A chip lives LifeSeconds (each 80-100 % of it) and shrinks away over its last FadeSeconds.
    constexpr float LifeSeconds = .9f;
    constexpr float FadeSeconds = .3f;
    // cm/s^2: heavier than real gravity, so a chip lands and settles within its short life.
    constexpr float GravityCm = 2400.f;
    // A landing faster than SettleSpeedCm (cm/s, downward) bounces with Restitution and loses GroundFriction of its slide;
    // a slower one comes to rest. A chip rests RestLiftCm over the floor (its half thickness at the drawn scale).
    constexpr float SettleSpeedCm = 200.f;
    constexpr float Restitution = .25f;
    constexpr float GroundFriction = .55f;
    constexpr float RestLiftCm = 1.5f;
    // The chip meshes (art_assets.json props), authored 2-5 cm across, drawn ScaleMin..ScaleMax times larger so they read
    // from the gameplay camera.
    constexpr int32 VariantCount = 4;
    inline const TCHAR* const VariantIds[VariantCount] = {TEXT("creation_chip_a"), TEXT("creation_chip_b"), TEXT("creation_chip_c"), TEXT("creation_chip_d")};
    constexpr float ScaleMin = 1.6f;
    constexpr float ScaleMax = 2.6f;

    struct FChip
    {
        FVector At = FVector::ZeroVector;
        FVector Velocity = FVector::ZeroVector;
        FVector SpinAxis = FVector::UpVector;
        float SpinDegreesPerSecond = 0.f;
        FQuat Turn = FQuat::Identity;
        float Scale = 1.f;
        double FloorZ = 0.;
        float Age = 0.f;
        // 0: a free pool slot.
        float Life = 0.f;
        bool bResting = false;
        uint8 Variant = 0;
        bool IsLive() const { return Life > 0.f; }
    };
    // How many chips a slam throws by how hard it was (0..1) and the local effect strength (LocalEffectScale; 0 none).
    LOCKDOWN_API int32 CountFor(float Hard, float EffectScale);
    // The slot a new chip takes: a free one, else the oldest live one; INDEX_NONE for an empty pool.
    LOCKDOWN_API int32 PickSlot(TConstArrayView<FChip> Pool);
    // Starts Chip at From thrown off the wall along Off (horizontal, away from the face), harder for a harder slam.
    LOCKDOWN_API void Launch(FChip& Chip, const FVector& From, const FVector& Off, float Hard, double FloorZ, uint8 Variant, FRandomStream& Random);
    // Advances a live chip by Seconds; false (and the slot freed) once its life is over.
    LOCKDOWN_API bool Step(FChip& Chip, float Seconds);
    // The drawn scale: Scale, shrinking to 0 over the last FadeSeconds.
    LOCKDOWN_API float DrawnScale(const FChip& Chip);
}

// The local pool of wall-slam chips: PoolSize mesh components made once on the first slam and reused, hidden when free.
UCLASS()
class LOCKDOWN_API ULDWallChipsSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;
    // Throws a slam's chips from Contact (on the wall's face) off it along Off. False when nothing shows (no chip mesh is
    // in the art catalog yet, a render-less process, or no chips at this strength): the caller keeps its fallback look.
    bool Burst(const FVector& Contact, const FVector& Off, float Hard, float EffectScale, double FloorZ);
    int32 LiveChipCount() const;
private:
    bool EnsurePool();
    void Hide(int32 Slot);
    TArray<LDWallChips::FChip> Chips;
    UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Pieces;
    UPROPERTY(Transient) TObjectPtr<AActor> Host;
    int32 Live = 0;
    uint32 Bursts = 0;
};
