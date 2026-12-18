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
class USceneComponent;
struct FLDDemoPropParameters;
struct FLDDemoWorldGeometry;

UENUM(BlueprintType)
enum class ELDBreakableFinish : uint8 { Debris, Vehicle, Hydrant };

// P4-D: what a prop does on breaking besides its debris (ALDBreakableProp::Tactic, settled by ALDCombatDirector with standard
// elements and ground states): a hydrant's water, a vehicle's or power box's overload, a soda cooler's ice and momentum orb.
enum class ELDPropTactic : uint8 { None, Hydrant, Overload, Cooler };

USTRUCT()
struct FLDBreakableState
{
    GENERATED_BODY()
    UPROPERTY() uint8 Hits = 0;
    UPROPERTY() uint32 Serial = 0;
    UPROPERTY() double BrokenAt = -1.;
    // P4-D presentation (server time, -1 none): a vehicle's red warning ring from OverloadAt until its burst at OverloadUntil
    // (the same instant: a burst at once), and a cooler's momentum orb until OrbUntil (-1 again once taken).
    UPROPERTY() double OverloadAt = -1.;
    UPROPERTY() double OverloadUntil = -1.;
    UPROPERTY() float OverloadRadiusCm = 0.f;
    UPROPERTY() double OrbUntil = -1.;
    UPROPERTY() float OrbRadiusCm = 0.f;
};

// P4-D clearance gate (LDPropClearance::Judge): how far a prop's foot is from the capture flagpole and the nearest
// final_delivery_* gate (planar, -1 without one), and the walkable clear width of a deck between two drops through it (-1: no
// such deck narrower than the limit). A prop near either objective or on such a narrow bridge is pure debris.
struct FLDPropClearance
{
    double CaptureCm = -1.;
    double DeliveryCm = -1.;
    double DeckWidthCm = -1.;
    bool bNearCapture = false;
    bool bNearDelivery = false;
    bool bNarrowBridge = false;
    bool Degrades() const { return bNearCapture || bNearDelivery || bNarrowBridge; }
};

namespace LDPropClearance
{
    // Engineering sampling terms, not gameplay values: chords through the foot in Directions headings over a half turn,
    // sampled every SampleCm; a chord side ends at a wall or where walkable support within a step stops, and is open (a deck
    // edge) when nothing stands within DropCm below the deck there or EdgeProbeCm past a thin rail. A support edge found
    // between two samples is bisected to EdgePrecisionCm and kept at its supported end (a deck never reads wider than it is),
    // then read exactly off the deck's side face when one stands inside that bracket.
    constexpr int32 Directions = 12;
    constexpr double SampleCm = 20.;
    constexpr double EdgePrecisionCm = 2.;
    constexpr double EdgeProbeCm = 120.;
    constexpr double DropCm = 150.;
    // The narrowest walkable chord through FootCm whose both ends open on a drop, when it is below LimitCm; else -1. Reads only
    // native WorldStatic collision (props are WorldDynamic), so a street between walls or a wide quay is no bridge. The width
    // is read to 0.1 cm: a deck exactly LimitCm wide is not narrow (the limit itself is clear).
    LOCKDOWN_API double DeckWidthCm(const UWorld& World, const FVector& FootCm, double LimitCm);
    // The gate at FootCm from the map's semantic anchors (ELDDemoWorldAnchorKind::Capture and FinalDelivery, never a fixed
    // coordinate) and Terms (PROP.CaptureClearCm, DeliveryClearCm, BridgeClearWidthCm).
    LOCKDOWN_API FLDPropClearance Judge(const UWorld& World, const FLDDemoWorldGeometry& Geometry, const FVector& FootCm,
        const FLDDemoPropParameters& Terms);
}

// Public street scenery, map-authored or laid out by the match world's authority (LDPropLayout). It has no combat body, health
// rewards, or environmental damage.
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
    // bDemolish (a build_demolish hit, P4-D): a tactical prop (IsTacticalHere) blows at once whatever its durability.
    // By: the contender whose hit it is (invalid: none); the last one before the break is its Breaker.
    bool AcceptDamage(const FGuid& HitId, bool bDemolish = false, const FGuid& By = FGuid());
    // P4-D, authority: the prop breaks outright (a push through it, demolition); false when already broken. The break is
    // marked forced, so a tactical vehicle bursts with no warning (TakeForcedBreak).
    bool BreakByForce(const FGuid& By = FGuid());
    // Authority: the contender credited with the current break (the last contender hit, or the forcing push's owner); its
    // tactic's overload, wet and ice carry his credit. Invalid when nobody is known.
    const FGuid& Breaker() const { return BreakerId; }
    // P4-C 一键复原街区 (authority): a broken prop stands again at once and a damaged one is mended; false when nothing changed
    // or a body stands in its footprint.
    bool RestoreNow();
    // The authority's forced mark of the current break, cleared by the read.
    bool TakeForcedBreak();
    // The prop's tactic by its finish (a soda cooler is told by its intact mesh, SM_QD_Breakable_PlasticCooler).
    ELDPropTactic Tactic() const;
    // Authority: whether its tactic acts where it stands (LDPropClearance::Judge against the approved PROP.* terms and the
    // registered map); false for pure debris, without the content or the map. Cached for the prop's life.
    bool IsTacticalHere() const;
    // The centre of its footprint on the ground it stands on.
    FVector FootCm() const;
    // Authority presentation of the settled tactic (replicated in State): the overload warning ring for FuseSeconds (0: a burst
    // at once) and the momentum orb for LifeSeconds until taken.
    void ShowOverload(double FuseSeconds, float RadiusCm);
    void ShowOrb(double LifeSeconds, float RadiusCm);
    void TakeOrb();
    bool HasOrb() const;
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
    friend class FLDBreakablePropTacticsTest;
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
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> WaterJet;
    // P4-D presentation: the overload's warning ring and the momentum orb's glow, on a transient world-space anchor.
    UPROPERTY(Transient) TObjectPtr<USceneComponent> FxAnchor;
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> OverloadRing;
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> OrbGlow;
    // The break serial whose overload blast already played here.
    uint32 BlastShownSerial = 0;
    // B1 presentation: a hit that does not break the prop rocks a collisionless copy of its mesh for a moment (the prop's
    // own static mesh and its collision never move).
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Shaker;
    uint8 SeenHits = 0;
    double WobbleAt = -1.;
    void NoteHits();
    void EndWobble();
    bool bForcedBreak = false;
    FGuid LastStruckBy;
    FGuid BreakerId;
    mutable TOptional<bool> TacticalHere;
    void Break(bool bForced);
    void PresentTactic(double Now);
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
    void ClearFragments();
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
