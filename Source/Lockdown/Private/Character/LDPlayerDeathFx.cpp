#include "Character/LDPlayerDeathFx.h"
#include "Core/LDLog.h"
#include "Engine/World.h"
#include "Framework/LDPlayerController.h"
#include "Misc/App.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Vision/LDWorldViewRelay.h"

ALDPlayerDeathFx::ALDPlayerDeathFx()
{
    PrimaryActorTick.bCanEverTick = true;
    SetActorEnableCollision(false);
    Effect = CreateDefaultSubobject<UNiagaraComponent>(TEXT("DeathEffect"));
    Effect->SetAutoActivate(false);
    Effect->SetRenderingEnabled(false);
    RootComponent = Effect;
}

void ALDPlayerDeathFx::Play(UWorld& World, FVector Floor, FVector Normal, FVector Away)
{
    if (World.GetNetMode() == NM_DedicatedServer || World.bIsTearingDown || !FApp::CanEverRender()) { return; }

    constexpr TCHAR AssetPath[] = TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_玩家阵亡_血爆.NS_玩家阵亡_血爆");
    UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, AssetPath);
    if (!System)
    {
        UE_LOG(LogLDContent, Error, TEXT("Missing player death Niagara system %s"), AssetPath);
        return;
    }

    const bool bDirected = !Away.IsNearlyZero();
    const FVector Up = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
    const FVector Forward = bDirected ? Away : FVector::ForwardVector;
    const FTransform Pose(FRotationMatrix::MakeFromZX(Up, Forward).ToQuat(), Floor);
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ALDPlayerDeathFx* PlayerDeath = World.SpawnActor<ALDPlayerDeathFx>(StaticClass(), Pose, Spawn);
    if (!PlayerDeath) { return; }

    UNiagaraComponent* Component = PlayerDeath->Effect;
    Component->SetAsset(System);
    Component->SetVariableFloat(TEXT("User.Focus"), bDirected ? 1.f : 0.f);
    // The decal must keep aging even while it is outside the camera or behind fog.
    Component->SetAllowScalability(false);
    Component->OnSystemFinished.AddDynamic(PlayerDeath, &ALDPlayerDeathFx::OnFinished);
    PlayerDeath->UpdateRendering();
    UE_LOG(LogLDWorld, VeryVerbose, TEXT("LD_PLAYER_DEATH_FX_PLAY foot=%s visible=%d"),
        *Floor.ToCompactString(), PlayerDeath->bRendering);
    Component->Activate();
}

void ALDPlayerDeathFx::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    UpdateRendering();
}

void ALDPlayerDeathFx::UpdateRendering()
{
    const auto* Controller = Cast<ALDPlayerController>(GetWorld()->GetFirstPlayerController());
    const auto* View = Controller && Controller->IsLocalController() ? Controller->LocalView() : nullptr;
    const bool bVisibleNow = View && View->CoversAuthoredPoint(GetActorLocation());
    if (bVisibleNow == bRendering) { return; }
    bRendering = bVisibleNow;
    Effect->SetRenderingEnabled(bRendering);
    UE_LOG(LogLDWorld, VeryVerbose, TEXT("LD_PLAYER_DEATH_FX_VISIBILITY foot=%s visible=%d"),
        *GetActorLocation().ToCompactString(), bRendering);
}

void ALDPlayerDeathFx::OnFinished(UNiagaraComponent* Finished)
{
    Destroy();
}
