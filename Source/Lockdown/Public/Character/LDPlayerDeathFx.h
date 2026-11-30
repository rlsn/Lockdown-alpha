#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDPlayerDeathFx.generated.h"

class UNiagaraComponent;

// Local rendering of a public death event. The Niagara simulation continues under fog.
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDPlayerDeathFx : public AActor
{
    GENERATED_BODY()

public:
    ALDPlayerDeathFx();
    static void Play(UWorld& World, FVector Floor, FVector Normal, FVector Away);
    void Tick(float DeltaSeconds) override;

private:
    void UpdateRendering();
    UFUNCTION() void OnFinished(UNiagaraComponent* Finished);

    UPROPERTY() TObjectPtr<UNiagaraComponent> Effect;
    bool bRendering = false;
};
