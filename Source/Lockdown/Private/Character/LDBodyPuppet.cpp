#include "Character/LDBodyPuppet.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Engine/World.h"

ALDBodyPuppet::ALDBodyPuppet()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = true;
    SetActorEnableCollision(false);
    Body = CreateDefaultSubobject<ULDHumanoidVisualComponent>(TEXT("FallingBody"));
    RootComponent = Body;
}

ALDBodyPuppet* ALDBodyPuppet::Spawn(const ULDHumanoidVisualComponent& Source)
{
    UWorld* World = Source.GetWorld();
    if (!World || World->bIsTearingDown || !World->IsGameWorld() || World->GetNetMode() == NM_DedicatedServer) { return nullptr; }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Params.ObjectFlags |= RF_Transient;
    ALDBodyPuppet* Puppet = World->SpawnActor<ALDBodyPuppet>(ALDBodyPuppet::StaticClass(), Source.GetComponentTransform(), Params);
    if (Puppet) { Puppet->Body->CopyLook(Source); }
    return Puppet;
}

ALDBodyPuppet* ALDBodyPuppet::SpawnFall(const ULDHumanoidVisualComponent& Source)
{
    ALDBodyPuppet* Puppet = Spawn(Source);
    if (Puppet) { Puppet->Body->PlayFall(); }
    return Puppet;
}

ULDHumanoidVisualComponent* ALDBodyPuppet::FallingBody() const
{
    return Body;
}

void ALDBodyPuppet::Tick(float Delta)
{
    Super::Tick(Delta);
    Body->Animate(FVector::ZeroVector, Delta);
    if (Body->IsFallen()) { Destroy(); }
}
