#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDEmblemMarker.generated.h"

class UStaticMeshComponent;

// Phase 5A 终局徽章 lying on the ground: the art catalog's spray-can emblem (LDObjectiveProps::EmblemSpraycan) hovering over the
// public emblem's spot (FLDEmblemView::PositionCm while nobody carries it), turning slowly and glowing in its gold. A carried emblem
// is worn on its carrier's back by his shown body instead (ULDHumanoidVisualComponent), never drawn here. Built from the public
// match only; never replicated, no collision, navigation, sight or shadow. Without the prop it is not spawned and the world label's
// emblem stays the only look.
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDEmblemMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDEmblemMarker();
    virtual void Tick(float DeltaSeconds) override;
    // Stands the emblem of one serial of one match generation at its public ground spot; false with a reason without the prop.
    bool Build(const FVector& SpotCm, uint32 InGeneration, uint64 InSerial, FString& Error);
    void MoveTo(const FVector& SpotCm);
    uint32 GetGeneration() const { return Generation; }
    uint64 GetSerial() const { return Serial; }
    bool IsEmblemShown() const;
    bool IsPresentationOnly() const;
private:
    UPROPERTY() TObjectPtr<USceneComponent> Spot;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Emblem;
    FBox MeshBounds = FBox(ForceInit);
    double Seconds = 0;
    uint32 Generation = 0;
    uint64 Serial = 0;
};
