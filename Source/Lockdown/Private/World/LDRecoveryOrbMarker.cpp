#include "World/LDRecoveryOrbMarker.h"

#include "Components/SceneComponent.h"

ALDRecoveryOrbMarker::ALDRecoveryOrbMarker()
{
    PrimaryActorTick.bCanEverTick = false;
    SetCanBeDamaged(false);
    SetActorEnableCollision(false);
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Presentation")));
}

FSoftObjectPath ALDRecoveryOrbMarker::PresentationPath()
{
    return FSoftObjectPath(TEXT("/Game/Lockdown/Art/Pickups/BP_HealthPack.BP_HealthPack_C"));
}

TSubclassOf<ALDRecoveryOrbMarker> ALDRecoveryOrbMarker::PresentationClass()
{
    const TSoftClassPtr<ALDRecoveryOrbMarker> Class(PresentationPath());
    return Class.LoadSynchronous();
}

bool ALDRecoveryOrbMarker::Build(const FVector& CenterCm, uint64 InSerial, uint32 InGeneration, FString& Error)
{
    if (!InSerial || !InGeneration || CenterCm.ContainsNaN())
    {
        Error = TEXT("The health pack presentation needs an authorized pickup, a valid location and a match generation.");
        return false;
    }
    Serial = InSerial;
    Generation = InGeneration;
    SetActorLocation(CenterCm);
    Error.Reset();
    return true;
}
