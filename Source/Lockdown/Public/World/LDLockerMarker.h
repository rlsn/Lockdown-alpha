#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "World/LDFieldPacing.h"
#include "LDLockerMarker.generated.h"

class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
struct FLDPublicMatchView;

// Phase 5A 野外普通快递柜 and F2 冷区肥柜: the art catalog's smart locker (LDObjectiveProps::LockerSmart) standing on every public
// delivery locker that is out now (FLDPublicMatchView::Lockers), the cold zone's armoured locker (LDObjectiveProps::ColdLocker) on
// the cold one. Unopened its door light glows (the field locker's orange, the cold locker's ice blue) and throbs while someone is
// opening it; one that left the public view before its close was opened and keeps standing dark and knocked ajar until the field
// segment ends, one that left at its close simply goes. Built from the public match only (never who opens it); never replicated,
// no collision, navigation, sight or shadow. Without its prop a locker keeps its previous look (its world plate only).
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDLockerMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDLockerMarker();
    virtual void Tick(float DeltaSeconds) override;
    // Mirrors the public lockers; each faces FaceTowardCm (the flagpole) on the ground plane.
    void Sync(const FLDPublicMatchView& Public, const FVector& FaceTowardCm);
    int32 GetShownCount() const { return Bodies.Num(); }
    int32 GetOpenedCount() const;
    // 3B: every unopened shown locker lays its opening reach (EXPLORE.LockerRadiusCm) as a ground ring in its door light;
    // zero or less draws none. Takes effect at the next Sync.
    void SetReachCm(double InReachCm) { ReachCm = InReachCm; Laid.Reset(); }
    // Ground-ring chord instances laid now (field and cold together).
    int32 GetReachChordCount() const;
    bool IsPresentationOnly() const;
    static FLinearColor FieldGlow();
    static FLinearColor ColdGlow();
private:
    struct FSlot
    {
        FLDLockerView Last;
        FTransform Rest = FTransform::Identity;
        FBox Bounds = FBox(ForceInit);
        FLinearColor ShownGlow = FLinearColor(-1.f, -1.f, -1.f, -1.f);
        bool bOpened = false;
        // A cold locker without its own prop stands in the field locker's body in its cold light.
        bool bColdStandIn = false;
    };
    int32 Find(const FLDLockerView& Row) const;
    bool Add(const FLDLockerView& Row, const FVector& FaceTowardCm);
    void ShowOpened(int32 Index, bool bOpened);
    void Clear();
    void LayReach();
    UPROPERTY() TObjectPtr<USceneComponent> Origin;
    // One body per shown locker, parallel to Slots.
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Bodies;
    TArray<FSlot> Slots;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> FieldReach;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ColdReach;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FieldReachPaint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ColdReachPaint;
    double ReachCm = 0.;
    // The (anchor, cold) rows the reach rings were last laid for, so an unchanged set lays nothing.
    TArray<TPair<FName, bool>> Laid;
    uint32 Generation = 0;
    uint8 Segment = MAX_uint8;
};
