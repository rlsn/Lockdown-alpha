#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDBodyPuppet.generated.h"

class ULDHumanoidVisualComponent;

// Client presentation of a body that just died: a non-replicated, collision-free actor (never a pawn, never attached
// to a proxy or a body) that copies the body's look and placement, falls on its back and removes itself.
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDBodyPuppet : public AActor
{
    GENERATED_BODY()
public:
    ALDBodyPuppet();
    virtual void Tick(float Delta) override;
    // An observed body's published death: the fall plays at once. Null when the world cannot spawn it.
    static ALDBodyPuppet* SpawnFall(const ULDHumanoidVisualComponent& Source);
    ULDHumanoidVisualComponent* FallingBody() const;
private:
    static ALDBodyPuppet* Spawn(const ULDHumanoidVisualComponent& Source);
    UPROPERTY() TObjectPtr<ULDHumanoidVisualComponent> Body;
};
