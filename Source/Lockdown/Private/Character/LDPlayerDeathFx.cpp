#include "Character/LDPlayerDeathFx.h"
#include "Audio/LDAudioFeel.h"
#include "Character/LDImpactFx.h"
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

    // P1-E: the system streams in with the world's effects (ULDImpactFxSubsystem); the label object is never loaded here,
    // which re-registered its asset rules on every reload ("Duplicate Rule overrides found for asset PrimaryAssetLabel:特效_玩家阵亡").
    const ULDImpactFxSubsystem* Effects = World.GetSubsystem<ULDImpactFxSubsystem>();
    UNiagaraSystem* System = Effects ? Effects->GetPlayerDeathSystem() : nullptr;
    if (!System)
    {
        UE_LOG(LogLDContent, Error, TEXT("Missing player death Niagara system in 特效_玩家阵亡"));
        return;
    }

    const FVector Up = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
    const FVector Forward = Away.IsNearlyZero() ? FVector::ForwardVector : Away;
    const FTransform Pose(FRotationMatrix::MakeFromZX(Up, Forward).ToQuat(), Floor);
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ALDPlayerDeathFx* PlayerDeath = World.SpawnActor<ALDPlayerDeathFx>(StaticClass(), Pose, Spawn);
    if (!PlayerDeath) { return; }

    const auto* Local = Cast<ALDPlayerController>(World.GetFirstPlayerController());
    const APawn* OwnBody = Local && Local->IsLocalController() ? Local->GetPawn() : nullptr;
    PlayerDeath->bSplatPending = OwnBody && FVector::Dist2D(OwnBody->GetActorLocation(), Floor) > 30.;
    UNiagaraComponent* Component = PlayerDeath->Effect;
    Component->SetAsset(System);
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
    if (bSplatPending && (bVisibleNow || GetGameTimeSinceCreation() >= SplatWindowSeconds))
    {
        bSplatPending = false;
        if (bVisibleNow && GetGameTimeSinceCreation() < SplatWindowSeconds) { LDAudioFeel::WorldCue(*this, ELDAudioCue::DeathSplat, GetActorLocation()); }
    }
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
