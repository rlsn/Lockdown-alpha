#include "Framework/LDGameMode.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDCombatDirector.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Framework/LDPlayerController.h"
#include "Navigation/LDNavigationComponent.h"
#include "Region/LDMapRegistry.h"
#include "World/LDNativeGround.h"
#include "Engine/World.h"
#include "AI/LDOpponentController.h"
#include "GameFramework/WorldSettings.h"

FGuid ALDGameMode::DevResearchAI(const FGuid& Target) const
{
    const FLDLobbyView Lobby = ReadLobby();
    if (!LDDevTest::IsResearchAI(Lobby, Target)) { return {}; }
    ALDPlayerController* Controller = FindContenderController(Target);
    return Cast<ALDOpponentController>(Controller) ? Target : FGuid();
}

bool ALDGameMode::DevControlResearchAI(const FGuid& Target, bool bPaused, const FLDGameplayWritePermit& Permit, FString& Error)
{
    const FGuid Id = DevResearchAI(Target);
    auto* AI = Cast<ALDOpponentController>(FindContenderController(Id));
    if (!AI || ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    { Error = TEXT("该席位不是本局 AI；只能控制开局已注册的对手。"); return false; }
    if (!AI->SetResearchPaused(bPaused, Error)) { return false; }
    Error = bPaused ? TEXT("AI 已停止订单与决策；已释放效果继续结算。") : TEXT("AI 已恢复原有策略（固定假人不运行策略）。");
    return true;
}

bool ALDGameMode::DevResearchSpeed(int64 Percent, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None
        || (Percent != 25 && Percent != 50 && Percent != 100 && Percent != 200))
    { Error = TEXT("模拟速度只支持 0.25、0.5、1、2 倍。"); return false; }
    const float Previous = GetWorldSettings()->TimeDilation, Requested = float(Percent) / 100.f;
    const float Applied = GetWorldSettings()->SetTimeDilation(Requested);
    if (!FMath::IsNearlyEqual(Applied, Requested))
    {
        GetWorldSettings()->SetTimeDilation(Previous);
        Error = TEXT("关卡的时间倍率范围不允许该速度，保留原速度。");
        return false;
    }
    if (!ResearchOriginalSpeed) { ResearchOriginalSpeed = Previous; }
    Error = FString::Printf(TEXT("模拟速度 %.2f 倍；不是阶段跳时。"), double(Percent) / 100.);
    return true;
}

void ALDGameMode::DevRestoreResearchSpeed()
{
    if (ResearchOriginalSpeed && GetWorldSettings())
    {
        GetWorldSettings()->SetTimeDilation(*ResearchOriginalSpeed);
        ResearchOriginalSpeed.Reset();
    }
}

void ALDGameMode::EnableRuntimeDevTest()
{
    if (!HasAuthority() || !IsDemoRoom() || bRuntimeDevTest) { return; }
    bRuntimeDevTest = true;
    PublishLobby();
}

bool ALDGameMode::DevSetPeaceful(const FGuid& Contender, bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !FindContender(Contender))
    { Error = TEXT("和平模式需要当前参赛者与有效对局"); return false; }
    if (bEnabled) { DevPeaceful.Add(Contender); }
    else { DevPeaceful.Remove(Contender); }
    if (auto* PC = FindContenderController(Contender)) { PC->bDevPeaceful = bEnabled; PC->ForceNetUpdate(); }
    Error = bEnabled ? TEXT("和平模式已开启") : TEXT("和平模式已关闭");
    return true;
}

bool ALDGameMode::DevSetInvulnerable(const FGuid& Contender, bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !FindContender(Contender))
    { Error = TEXT("生命不减需要当前参赛者与有效对局"); return false; }
    if (bEnabled) { DevInvulnerable.Add(Contender); }
    else { DevInvulnerable.Remove(Contender); }
    if (auto* PC = FindContenderController(Contender)) { PC->bDevInvulnerable = bEnabled; PC->ForceNetUpdate(); }
    Error = bEnabled ? TEXT("生命不减已开启") : TEXT("生命不减已关闭");
    return true;
}

bool ALDGameMode::DevSetCountdownPaused(bool bPaused, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    { Error = TEXT("暂停倒计时需要有效对局"); return false; }
    const int64 Now = Permit.GetBoundary().AtMs;
    const int64 Shift = Timeline.IsCountdownPaused() && !bPaused ? Now - Timeline.CountdownNowMs(Now) : 0;
    if (!Timeline.DevSetCountdownPaused(bPaused, Now, Error)) { return false; }
    // Final-field deadlines are phase clocks; combat, skill cooldowns and native physics keep their authority clock.
    if (Showdown.bStarted && Shift > 0)
    {
        Showdown.StartedAtMs += Shift;
        Showdown.EndsAtMs += Shift;
    }
    PublishTimeline();
    bPublicMatchDirty = true;
    Error = bPaused ? TEXT("阶段倒计时已暂停，角色与战斗继续运行") : TEXT("阶段倒计时已恢复");
    return true;
}

bool ALDGameMode::DevAdvanceCountdown(int64 SkipMs, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    { Error = TEXT("前进倒计时需要有效对局"); return false; }
    if (Timeline.IsCountdownPaused()) { Error = TEXT("倒计时已暂停，先恢复再前进"); return false; }
    const int64 Now = Permit.GetBoundary().AtMs;
    // The stage keeps its last second: its end, and everything that end commits, happens at an ordinary boundary.
    const int64 EndsAtMs = Showdown.bStarted ? Showdown.EndsAtMs : Timeline.NextDueMs();
    if (EndsAtMs == MAX_int64) { Error = TEXT("当前阶段没有倒计时"); return false; }
    const int64 Skip = FMath::Min(SkipMs, EndsAtMs - Now - 1000);
    if (Skip > 0)
    {
        if (!Timeline.DevAdvanceCountdown(Skip, Error)) { return false; }
        // The final field's deadlines are phase clocks too (the mirror of a resume).
        if (Showdown.bStarted)
        {
            Showdown.StartedAtMs -= Skip;
            Showdown.EndsAtMs -= Skip;
        }
        PublishTimeline();
        bPublicMatchDirty = true;
    }
    Error = FString::Printf(TEXT("阶段倒计时前进 %lld 秒"), FMath::Max<int64>(Skip, 0) / 1000);
    return true;
}

bool ALDGameMode::DevDecideMatch(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !FindContender(Contender))
    { Error = TEXT("直接结算需要当前参赛者与有效对局"); return false; }
    if (MatchPhase != ELDMatchPhase::Development && MatchPhase != ELDMatchPhase::CaptureOpen)
    { Error = TEXT("只能在野外阶段直接结算"); return false; }
    DevDecidedWinner = Contender;
    Error = TEXT("本边界锁定结果");
    return true;
}

bool ALDGameMode::DevRevive(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Error)
{
    FLDLifeRecord* Life = Lives.Find(Contender);
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !FindContender(Contender) || !Life)
    { Error = TEXT("复活需要当前参赛者与有效对局"); return false; }
    if (Life->Phase != ELDLifePhase::Dead || Life->RespawnAtMs <= 0 || !IsFieldRunning()
        || RestLives.Contains(Contender) || PendingPhasePlacement.Contains(Contender))
    { Error = TEXT("只有野外阵亡、正在等待复活的角色可以立即复活"); return false; }
    if (Life->RespawnAtMs > AuthorityNowMs)
    {
        Life->RespawnAtMs = AuthorityNowMs;
        ++Life->Revision;
        bPublicMatchDirty = true;
    }
    Error = TEXT("下一刻复活");
    return true;
}

bool ALDGameMode::DevSkipPreparation(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    { Error = TEXT("跳过准备需要有效对局"); return false; }
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Registry || !Registry->ValidateFieldSpawnPaths(false, Error))
    { if (Error.IsEmpty()) { Error = TEXT("入场检查失败：地图未就绪，角色保留在原处"); } return false; }
    TArray<FLDTimelineEvent> Events;
    if (!Timeline.DevFinishPreparation(Permit.GetBoundary().AtMs, Events, Error)) { return false; }
    if (!ApplyTimelineEvents(Events, Permit, Error)) { return false; }
    PublishTimeline();
    Error = TEXT("准备已跳过，正在进入场景");
    return true;
}

bool ALDGameMode::DevTeleport(const FGuid& Contender, const FVector& CameraPosition,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Life = Lives.Find(Contender);
    ALDCharacter* Body = Life ? Life->Actor.Get() : nullptr;
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !Life
        || Life->Phase != ELDLifePhase::Alive || !Body || CameraPosition.ContainsNaN())
    { Error = TEXT("只有存活角色可以传送"); return false; }
    auto* Movement = Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement());
    if (!Movement || Movement->IsDashing()) { Error = TEXT("请等待位移结束后再传送"); return false; }
    const auto* Capsule = Body->GetCapsuleComponent();
    const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), HalfHeight);
    auto Query = LDNativeGround::Query(*GetWorld());
    Query.AddIgnoredActor(Body);
    FHitResult Hit;
    // Native Pawn collision over the whole world. Static mesh components may use any object channel or mobility.
    const FVector Start = CameraPosition + FVector(0, 0, HalfHeight);
    const FVector End(CameraPosition.X, CameraPosition.Y, -HALF_WORLD_MAX);
    if (!GetWorld()->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, ECC_Pawn, Shape, Query)
        || Hit.bStartPenetrating || !Hit.GetComponent()
        || (!Hit.GetComponent()->IsA<UStaticMeshComponent>() && !LDNativeGround::IsSupport(*Hit.GetComponent()))
        || !Movement->IsWalkable(Hit))
    { Error = TEXT("镜头下方没有可站立的静态表面"); return false; }
    const float FloorGap = (UCharacterMovementComponent::MIN_FLOOR_DIST + UCharacterMovementComponent::MAX_FLOOR_DIST) * .5f;
    const FVector Origin = Hit.Location + FVector(0, 0, FloorGap);
    if (ArenaBlocksTeleport(Life->Body, Movement->GetActorFeetLocation(), Origin))
    { Error = TEXT("擂台尚未开栏，不能传送出圈"); return false; }
    if (GetWorld()->OverlapBlockingTestByChannel(Origin, FQuat::Identity, ECC_Pawn, Shape, Query))
    { Error = TEXT("落点空间不足，无法放下角色"); return false; }
    if (!Body->TeleportTo(Origin, Body->GetActorRotation(), false, true))
    { Error = TEXT("传送失败，角色仍在原位置"); return false; }
    if (auto* Controller = FindContenderController(Contender))
    {
        Controller->Navigation->EndLifeOrders(ELDOrderCancelReason::Stop);
    }
    Movement->StopMovementImmediately();
    Movement->SetMovementMode(MOVE_Walking);
    // Keep the current life's native sequence and retained acknowledgements. Only the discontinuity's pose changes; a rest
    // body is no longer on the spray roster, so it has no presence to rejudge.
    if (!RebaseBodyMotion(Life->Body, Permit.GetBoundary().AtMs, ELDCommitPhase::Transactions, Error))
    { FaultAuthority(Error); return false; }
    SyncOwner(FindContenderController(Contender));
    Error = TEXT("已传送到镜头下方的静态表面");
    return true;
}
#endif
