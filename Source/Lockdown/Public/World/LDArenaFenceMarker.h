#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDArenaFenceMarker.generated.h"

struct FLDObjectiveView;
class UInstancedStaticMeshComponent;

// Local scenery built from the public F2 circle; it does not participate in movement, navigation or hit queries.
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDArenaFenceMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDArenaFenceMarker();
    bool Show(const FLDObjectiveView& View, FString& Error);
private:
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Posts;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rails;
    double ShownRadius = 0;
    bool bRaised = false;
};
