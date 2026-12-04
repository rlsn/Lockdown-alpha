#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDRecoveryOrbMarker.generated.h"

// Client-side presentation of a recovery pack that the observer is allowed to see.
UCLASS(Blueprintable, NotPlaceable, Transient)
class LOCKDOWN_API ALDRecoveryOrbMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDRecoveryOrbMarker();
    static TSubclassOf<ALDRecoveryOrbMarker> PresentationClass();
    static FSoftObjectPath PresentationPath();
    bool Build(const FVector& CenterCm, uint64 InSerial, uint32 InGeneration, FString& Error);
    uint64 GetSerial() const { return Serial; }
    uint32 GetGeneration() const { return Generation; }
private:
    uint64 Serial = 0;
    uint32 Generation = 0;
};
