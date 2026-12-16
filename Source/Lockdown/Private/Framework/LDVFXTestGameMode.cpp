#include "Framework/LDVFXTestGameMode.h"
#include "Framework/LDPlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/World.h"
#include "Engine/NetDriver.h"
#include "Framework/LDDemoEntry.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "Framework/LDPracticeRoom.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDDemoContentCatalog.h"

namespace
{
FName SpawnTag(int32 Seat)
{
    if (Seat == 0) { return TEXT("VFXPlayer"); }
    if (Seat < LDMatchLifecycle::VFXMaxPlayers) { return FName(*FString::Printf(TEXT("VFXPlayer%d"), Seat + 1)); }
    return FName(*FString::Printf(TEXT("VFXDummy%d"), Seat - LDMatchLifecycle::VFXMaxPlayers + 1));
}
}

bool ALDVFXTestGameMode::IsTestWorld(const UWorld* World)
{
    if (!World) { return false; }
    const ALDGameState* State = World->GetGameState<ALDGameState>();
    if (const ALDGameMode* Mode = World->GetAuthGameMode<ALDGameMode>()) { return Mode->IsVFXTestMode(); }
    if (State && State->GameModeClass) { return State->GameModeClass == StaticClass(); }
    // Initial replication can publish the roster before GameModeClass reaches the client.
    return LDDemoEntry::ExpectedGameMode(World) == StaticClass();
}

bool ALDVFXTestGameMode::IsSpawnTag(FName Tag)
{
    for (int32 Seat = 0; Seat < LDMatchLifecycle::VFXMaxContenders; ++Seat)
    {
        if (Tag == SpawnTag(Seat)) { return true; }
    }
    return false;
}

bool ALDVFXTestGameMode::CollectStarts(UWorld* World, TArray<APlayerStart*>& Out, FString& Error)
{
    Out.Reset();
    TMap<FName,APlayerStart*> Tagged;
    for (TActorIterator<APlayerStart> It(World); It; ++It)
    {
        const FName Tag = It->PlayerStartTag;
        if (It->IsEditorOnly() || !IsSpawnTag(Tag)) { continue; }
        if (APlayerStart* Existing = Tagged.FindRef(Tag))
        {
            if (Tag != SpawnTag(0)) { Error = TEXT("Duplicate VFX test spawn: ") + Tag.ToString(); return false; }
            // The geometry registry and the match must choose the same authored player start.
            if (Existing->GetPathName() < It->GetPathName()) { continue; }
        }
        Tagged.Add(Tag, *It);
    }
    for (int32 Seat = 0; Seat < LDMatchLifecycle::VFXMaxContenders; ++Seat)
    {
        const FName Tag = SpawnTag(Seat);
        APlayerStart* Start = Tagged.FindRef(Tag);
        if (!Start) { Error = TEXT("Missing VFX test spawn: ") + Tag.ToString(); return false; }
        Out.Add(Start);
    }
    return true;
}

void ALDVFXTestGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    ExpectedPlayers = FMath::Clamp(UGameplayStatics::GetIntOption(Options, TEXT("LDVFXPlayers"), 1),
        1, LDMatchLifecycle::VFXMaxPlayers);
    Super::InitGame(MapName, Options, ErrorMessage);
}

void ALDVFXTestGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);
    TryStartTest();
}

void ALDVFXTestGameMode::StartPlay()
{
    Super::StartPlay();
    bWorldReady = true;
    if (HasAuthority() && !RoomState)
    {
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        RoomState = GetWorld()->SpawnActor<ALDPracticeRoomState>(Spawn);
        PublishRoomState();
    }
    GetWorldTimerManager().SetTimer(ArrivalTimer, this, &ALDVFXTestGameMode::TryStartTest, .25f, true);
    TryStartTest();
}

void ALDVFXTestGameMode::TryStartTest()
{
    if (!bWorldReady) { return; }
    if (MatchPhase != ELDMatchPhase::Lobby) { GetWorldTimerManager().ClearTimer(ArrivalTimer); return; }
    if (!LobbyHost.IsValid()) { return; }
    // Seamless travel can finish independently for each connection. A guest who actually disconnects
    // during the transition ceases to count as soon as the retained listen driver drops the connection.
    int32 Needed = ExpectedPlayers;
    if (const UNetDriver* Driver = GetWorld()->GetNetDriver())
    {
        Needed = FMath::Min(Needed, 1 + Driver->ClientConnections.Num());
    }
    if (Contenders.Num() < Needed) { return; }
    GetWorldTimerManager().ClearTimer(ArrivalTimer);
    FString Error;
    TArray<APlayerStart*> Selected;
    if (!CollectStarts(GetWorld(), Selected, Error)) { FaultAuthority(Error); return; }
    Starts.Reset();
    for (APlayerStart* Start : Selected) { Starts.Add(Start); }
    LobbyAISlots.Reset(LDMatchLifecycle::VFXDummyCount);
    for (int32 Slot = 0; Slot < LDMatchLifecycle::VFXDummyCount; ++Slot) { LobbyAISlots.Add(FGuid::NewGuid()); }
    ELDSessionReject Reject;
    if (!CheckDemoStartInputs(Error) || !StartDemoMatch(Reject, Error))
    {
        FaultAuthority(Error.IsEmpty() ? TEXT("Failed to start VFX test field; see LD_MATCH_START_ABORTED.") : Error);
        return;
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_VFX_TEST_FIELD_READY dummies=%d generation=%u humans=%d"), LockedAISlots.Num(),
        MatchContext.Generation, RosterOrder.Num() - LockedAISlots.Num());
}

bool ALDVFXTestGameMode::IsDummy(const FGuid& Id) const
{
    return LockedAISlots.Contains(Id);
}

const APlayerStart* ALDVFXTestGameMode::SpawnFor(const FGuid& Id) const
{
    const int32 Dummy = LockedAISlots.IndexOfByKey(Id);
    const int32 Seat = Dummy != INDEX_NONE ? LDMatchLifecycle::VFXMaxPlayers + Dummy : RosterOrder.IndexOfByKey(Id);
    return Starts.IsValidIndex(Seat) ? Starts[Seat].Get() : nullptr;
}

bool ALDVFXTestGameMode::IsPracticeHuman(const FGuid& Id) const
{
    return Id.IsValid() && RosterOrder.Contains(Id) && !LockedAISlots.Contains(Id);
}

bool ALDVFXTestGameMode::IsolatesPracticeHit(const FGuid& Source, const FGuid& Target) const
{
    return LDPracticeRoom::IsolatesHit(bDuel, IsPracticeHuman(Source), IsPracticeHuman(Target), Source == Target);
}

void ALDVFXTestGameMode::PublishRoomState()
{
    if (!RoomState) { return; }
    RoomState->Sparring = Sparring;
    RoomState->bDuel = bDuel;
    RoomState->ResetSerial = BlockResets;
    RoomState->ForceNetUpdate();
}

ELDGrowthReason ALDVFXTestGameMode::SetPracticeBudget(const FGuid& Contender, int64 Amount, const FLDGameplayWritePermit& Permit,
    FString& Detail)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !Combat || !Development || !DemoContent)
    { Detail = TEXT("练功场的战斗尚未就绪"); return ELDGrowthReason::StaleContext; }
    if (!IsPracticeHuman(Contender) || !LDPracticeRoom::IsBudget(Amount))
    { Detail = TEXT("只有练功场里的玩家可以切换连招档位"); return ELDGrowthReason::InvalidTarget; }
    const bool bUnlimited = Amount == LDPracticeRoom::UnlimitedBudget;
    if (!Combat->SetUnlimitedSkills(Contender, bUnlimited, Permit, Detail)) { return ELDGrowthReason::DataInvalid; }
    if (bUnlimited)
    {
        Detail = TEXT("无限连招：零冷却、不花劲");
        return ELDGrowthReason::None;
    }
    const FLDGrowthBuild* Build = Development->FindBuild(Contender);
    const int64 MaxMomentum = DemoContent->Get().Parameters.Momentum.MaxP2 / 100;
    Detail = FString::Printf(TEXT("%s：真实冷却与劲耗，劲条上限 %lld"), *LDPracticeRoom::BudgetLabel(Amount), MaxMomentum);
    if (Build && int64(Build->Level) > Amount)
    { Detail += FString::Printf(TEXT("；当前已是 Lv%u，等级只升不降"), uint32(Build->Level)); }
    return ELDGrowthReason::None;
}

ELDGrowthReason ALDVFXTestGameMode::SetPracticeSparring(int64 Mode, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    { Detail = TEXT("练功场尚未就绪"); return ELDGrowthReason::StaleContext; }
    if (Mode < 0 || Mode > int64(ELDPracticeSparring::EmblemRunner)) { Detail = TEXT("没有这个陪练档位"); return ELDGrowthReason::NumericDomain; }
    const ELDPracticeSparring Next = ELDPracticeSparring(Mode);
    if (!LDPracticeRoom::IsSparringAvailable(Next))
    {
        Detail = TEXT("模拟持章冲桥 AI 需要栈桥路线与交章圈：这块练功场地图还没有，陪练保持不变");
        return ELDGrowthReason::InvalidTarget;
    }
    Sparring = Next;
    PublishRoomState();
    Detail = FString(TEXT("陪练：")) + LDPracticeRoom::SparringLabel(Next);
    return ELDGrowthReason::None;
}

ELDGrowthReason ALDVFXTestGameMode::ResetPracticeBlock(const FLDGameplayWritePermit& Permit, FString& Detail)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !Combat || !Development)
    { Detail = TEXT("练功场的战斗尚未就绪"); return ELDGrowthReason::StaleContext; }
    int32 Ready = 0;
    for (const FGuid& Id : RosterOrder)
    {
        if (!IsPracticeHuman(Id)) { continue; }
        FLDCombatOwnerView View;
        // Unlimited skills readies every track when it turns on; the player's own setting is put back right after.
        if (!Combat->BuildOwnerView(Development->MakeCaller(Id), View)) { continue; }
        FString Ignored;
        if (!Combat->SetUnlimitedSkills(Id, true, Permit, Ignored)) { continue; }
        if (!View.bUnlimitedSkills && !Combat->SetUnlimitedSkills(Id, false, Permit, Ignored))
        { Detail = TEXT("复原冷却时无法恢复玩家的连招档位"); return ELDGrowthReason::DataInvalid; }
        ++Ready;
    }
    ++BlockResets;
    LDPracticeRoom::OnBlockReset().Broadcast(GetWorld());
    PublishRoomState();
    Detail = FString::Printf(TEXT("街区已复原：街具复位，%d 名玩家的冷却就绪"), Ready);
    return ELDGrowthReason::None;
}

ELDGrowthReason ALDVFXTestGameMode::SetPracticeDuel(bool bOn, const FLDGameplayWritePermit& Permit, FString& Detail)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    { Detail = TEXT("练功场尚未就绪"); return ELDGrowthReason::StaleContext; }
    bDuel = bOn;
    PublishRoomState();
    Detail = bOn ? TEXT("好友斗牛 PK 开：玩家之间可以互相伤害，倒地 1.5 秒后原地满状态起身") : TEXT("好友斗牛 PK 关：玩家之间互不伤害");
    return ELDGrowthReason::None;
}