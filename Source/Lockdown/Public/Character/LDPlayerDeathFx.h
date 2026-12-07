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
    // Another body's death bursts audibly once, if it comes into sight within SplatWindowSeconds of the event; the own death
    // has only the room-public KillNotice (a local player without a living body away from the burst stays silent).
    bool bSplatPending = false;
    static constexpr float SplatWindowSeconds = .5f;
};
