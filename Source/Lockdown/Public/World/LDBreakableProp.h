#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "LDBreakableProp.generated.h"

class UBoxComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UStaticMeshComponent;
class UNiagaraComponent;

UENUM(BlueprintType)
enum class ELDBreakableFinish : uint8 { Debris, Vehicle, Hydrant };

USTRUCT()
struct FLDBreakableState
{
    GENERATED_BODY()
    UPROPERTY() uint8 Hits = 0;
    UPROPERTY() uint32 Serial = 0;
    UPROPERTY() double BrokenAt = -1.;
};

// Map-authored, public scenery. It has no combat body, health rewards, or environmental damage.
UCLASS(Blueprintable)
class LOCKDOWN_API ALDBreakableProp : public AActor
{
    GENERATED_BODY()
public:
    ALDBreakableProp();
    virtual void BeginPlay() override;
    virtual void PostRegisterAllComponents() override;
    virtual void PostUnregisterAllComponents() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Breakable") TObjectPtr<UStaticMeshComponent> Intact;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Breakable") TObjectPtr<UBoxComponent> Solid;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Breakable", meta=(ClampMin="1", ClampMax="3")) int32 HitsToBreak = 1;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Breakable") ELDBreakableFinish Finish = ELDBreakableFinish::Debris;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Breakable") bool bSolidWhenIntact = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Breakable") bool bBlocksSight = false;
    UPROPERTY(EditDefaultsOnly, Category="Breakable|Debris") TArray<TObjectPtr<UStaticMesh>> FragmentMeshes;

    UFUNCTION(BlueprintPure, Category="Breakable") bool IsBroken() const { return State.BrokenAt >= 0.; }
    UFUNCTION(BlueprintPure, Category="Breakable") int32 HitsRemaining() const;
    bool AcceptDamage(const FGuid& HitId);
    FBox Bounds() const;
    FVector AttackPoint() const;
    FVector NearestSide(const FVector& From) const;
    bool HasClearAttack(const FVector& From) const;
    bool StopsShots() const;
    uint32 BreakSerial() const { return State.Serial; }

    static ALDBreakableProp* FindAt(UWorld& World, const FVector& Point);
    // bPlanar (skill flights, which ignore heights): a prop on the segment's ground path is met at any height.
    static ALDBreakableProp* FirstOnSegment(UWorld& World, const FVector& Start, const FVector& End,
        double Padding, double& Fraction, bool bTraceHeight = false,
        const TSet<TWeakObjectPtr<ALDBreakableProp>>* Ignore = nullptr, bool bPlanar = false);

private:
    friend class FLDBreakablePropReviewTest;
    UPROPERTY(ReplicatedUsing=OnRep_State) FLDBreakableState State;
    UFUNCTION() void OnRep_State();
    TArray<FGuid, TInlineAllocator<12>> RecentHits;
    struct FFragment
    {
        TWeakObjectPtr<UStaticMeshComponent> Part;
        TWeakObjectPtr<UMaterialInstanceDynamic> Material;
        FVector Centre = FVector::ZeroVector;
        FVector Start = FVector::ZeroVector;
        FVector End = FVector::ZeroVector;
        FRotator Turn = FRotator::ZeroRotator;
        double Flight = .7;
        double Hop = 0.;
    };
    TArray<FFragment> Fragments;
    // Debris pieces of an earlier break, one per fragment mesh in order: hidden when it clears and shown again by the next
    // break instead of new components (their material instances back to the parent's values).
    UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> PooledParts;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> PooledMaterials;
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> Puddle;
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> WaterJet;
    bool bDebrisStarted = false;
    bool bSettled = false;
    double ServerTime() const;
    bool Occupied() const;
    bool CanPresentBreak() const;
    bool RestoreIfReady(double Age);
    void ConfigureCollision();
    void MakeDebris(double Age);
    void StartBurst();
    void UpdateDebris(double Age);
    void ClearDebris();
};

// The breakable props of one world, kept as they register, so per-step segment and point queries skip the actor iterator.
// A world that renders also loads the break effects in the background when it begins play, so a first break never loads
// them on the spot.
UCLASS()
class LOCKDOWN_API ULDBreakablePropSet : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    virtual void OnWorldBeginPlay(UWorld& World) override;
    virtual void Deinitialize() override;
    // A prop that registers or leaves (a level streaming in or out) also changes the live sight blockers.
    void Add(ALDBreakableProp& Prop) { Props.AddUnique(&Prop); ++SightChanges; }
    void Remove(ALDBreakableProp& Prop) { Props.Remove(&Prop); ++SightChanges; }
    const TArray<TWeakObjectPtr<ALDBreakableProp>>& Get() const { return Props; }
    // Counts the times a prop started or stopped blocking sight (broken, restored), so a sight scan in progress can tell.
    void NoteSightChange() { ++SightChanges; }
    uint32 SightSerial() const { return SightChanges; }
private:
    TArray<TWeakObjectPtr<ALDBreakableProp>> Props;
    uint32 SightChanges = 0;
    TSharedPtr<struct FStreamableHandle> EffectLoad;
};
