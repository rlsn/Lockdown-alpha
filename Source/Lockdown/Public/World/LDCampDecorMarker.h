#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "GameFramework/Actor.h"
#include "Framework/LDPacingTypes.h"
#include "LDCampDecorMarker.generated.h"

class UStaticMeshComponent;
class USceneComponent;
struct FLDCommissionView;
struct FLDFieldMarkerView;

// 3C camp props: the catalog's Phase 5A props standing beside a camp so its state reads on the street, not only on a plate —
// a cold locker beside a 冰柜 (Fridge) camp, the escort case beside a 加奖 (Bonus) camp, and a mini flag banner tinted in the
// marker's or commission's ink beside a revealed bounty camp and each open camp of the own commission. Each stands
// SideOffsetCm off the camp centre on its own side (affix +X, bounty -Y, commission +Y) so none stands on the camp's members;
// a cleared camp's prop dims, an expired or void one folds away. Pure presentation (LDObjectiveProps::MakePresentationOnly).
enum class ELDCampDecorKind : uint8 { ColdLocker, EscortCase, Banner };

struct FLDCampDecorPiece
{
    FName Key;
    ELDCampDecorKind Kind = ELDCampDecorKind::Banner;
    FVector AtCm = FVector::ZeroVector;
    FLinearColor Tint = FLinearColor::White;
    bool bDim = false;
};

namespace LDCampDecor
{
    constexpr double SideOffsetCm = 240.;
    // A seen affixed member belongs to the nearest camp centre within AffixMatchCm.
    constexpr double AffixMatchCm = 1500.;
    // An affixed camp counts as cleared once the own body stands within ClearSightCm of its centre and sees none of its members.
    constexpr double ClearSightCm = 900.;
    constexpr float DimGlow = .02f;
    constexpr float LitGlow = .35f;

    struct FAffixCamp
    {
        FName CampId;
        FVector CentreCm = FVector::ZeroVector;
        ELDCampAffix Affix = ELDCampAffix::None;
        bool bCleared = false;
    };

    // The affixed camps this machine has seen in the current (generation, segment): the decor only knows an affix from the
    // members the own sight already shows (FLDObservedUnitView::CampAffix), never through fog. A new generation or segment
    // forgets them all (camps respawn and reroll their affix).
    struct LOCKDOWN_API FAffixMemory
    {
        uint32 Generation = 0;
        uint8 Segment = 0;
        TArray<FAffixCamp> Camps;
        // Camps: every camp centre (id, position); Seen: each visible affixed camp member's feet and affix; OwnAtCm the own body.
        void Observe(uint32 InGeneration, uint8 InSegment, TConstArrayView<TPair<FName, FVector>> CampCentres,
            TConstArrayView<TPair<FVector, ELDCampAffix>> Seen, const FVector& OwnAtCm);
    };

    LOCKDOWN_API bool HasProp(ELDCampAffix Affix);
    // The pieces to stand now: the remembered Fridge/Bonus camps, the Revealed (lit) or Claimed (dim) bounty markers, and the open
    // own commission's camps (done dim, void none).
    LOCKDOWN_API void Collect(TConstArrayView<FAffixCamp> AffixCamps, TConstArrayView<FLDFieldMarkerView> Markers,
        const FLDCommissionView* Commission, const FLinearColor& MarkerInk, const FLinearColor& CommissionInk, TArray<FLDCampDecorPiece>& Out);
}

UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDCampDecorMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDCampDecorMarker();
    // Stands exactly these pieces (by key); each lands on the walkable ground under its point when the map registry knows it.
    void Sync(TConstArrayView<FLDCampDecorPiece> Pieces);
    int32 GetShownCount() const;
    bool IsPresentationOnly() const;
private:
    struct FShown
    {
        TObjectPtr<UStaticMeshComponent> Body;
        ELDCampDecorKind Kind = ELDCampDecorKind::Banner;
        FVector AtCm = FVector::ZeroVector;
        FLinearColor Tint = FLinearColor(-1.f, -1.f, -1.f, -1.f);
        bool bDim = false;
    };
    void Paint(FShown& Shown, const FLDCampDecorPiece& Piece);
    UPROPERTY() TObjectPtr<USceneComponent> Root;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Bodies;
    TMap<FName, FShown> Shown;
};
