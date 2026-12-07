#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Core/LDLog.h"
#include "Framework/LDDemoEntry.h"
#include "Development/LDDevGrowthFixture.h"
#include "Development/LDDemoContentCatalog.h"
#include "Evaluation/LDEvaluationSeeds.h"
#include "Framework/LDPlayerController.h"
#include "UI/LDControlSettings.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameSession.h"
#include "Engine/NetDriver.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDGrowthDirector.h"
#include "Navigation/LDNavigationComponent.h"
#include "Character/LDCharacter.h"
#include "Vision/LDVisionDirector.h"
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace
{
    FString RejectionText(ELDSessionReject Reason)
    {
        switch (Reason)
        {
        case ELDSessionReject::NotOwner: return TEXT("这个连接不是房间成员。");
        case ELDSessionReject::NotHost: return TEXT("只有房主可以调整 AI 对手、开始本局或带房间返回 Lobby。");
        case ELDSessionReject::WrongPhase: return TEXT("当前阶段不能执行这个房间命令。");
        case ELDSessionReject::RoomFull: return FString::Printf(TEXT("房间的 %d 个参赛名额已满。"), LDMatchLifecycle::MaxContenders);
        case ELDSessionReject::NotAllReady: return TEXT("所有在线真人（含房主）都准备后才能开始对局。");
        case ELDSessionReject::StaleRoster: return TEXT("房间名单已变化，请确认后重新准备。");
        case ELDSessionReject::StaleMatch: return TEXT("这个请求已不属于当前对局。");
        case ELDSessionReject::RequestConflict: return TEXT("这个请求编号已用于不同的内容。");
        case ELDSessionReject::RequestInFlight: return TEXT("请等待上一个房间命令完成。");
        case ELDSessionReject::ReceiptExpired: return TEXT("这个请求早于已保留的回执，不会再次执行。");
        case ELDSessionReject::MatchClosed: return TEXT("本局结果已锁定。");
        case ELDSessionReject::SpawnBlocked: return TEXT("开局出生位置无法放置，房间已回到 Lobby。");
        case ELDSessionReject::MissingDemoDefinition: return TEXT("当前版本无法开始 Demo 对局，房间已回到 Lobby。");
        case ELDSessionReject::AuthorityFault: return TEXT("房间因权威错误已停止，请离开房间并返回主菜单。");
        case ELDSessionReject::None: return TEXT("");
        default: return TEXT("无效的房间命令。");
        }
    }
}

bool ALDGameMode::IsGameplayWriteOpen(const FLDMatchContext& Context) const
{
    return IsDemoRoom() && Context.IsValid() && Context == MatchContext
        && (MatchPhase == ELDMatchPhase::Rest || MatchPhase == ELDMatchPhase::Development
            || MatchPhase == ELDMatchPhase::CaptureOpen);
}

bool ALDGameMode::AdvanceRoster(FString& Reason, bool bClearReady)
{
    if (RosterRevision == MAX_uint64 || LobbyPublicRevision == MAX_uint64)
    {
        MatchPhase = ELDMatchPhase::Faulted;
        Reason = TEXT("房间版本号已用尽，请返回主菜单后重新创建房间。");
        UE_LOG(LogLDMatch, Error, TEXT("LD_ROOM_REVISION_EXHAUSTED"));
        return false;
    }
    const uint64 PreviousRevision = RosterRevision;
    ++RosterRevision;
    for (auto& Pair : Contenders)
    {
        if (bClearReady)
        {
            Pair.Value.State.bReady = false;
            Pair.Value.ReadyRosterRevision = 0;
        }
        else if (Pair.Value.State.bReady && Pair.Value.ReadyRosterRevision == PreviousRevision)
        {
            Pair.Value.ReadyRosterRevision = RosterRevision;
        }
    }
    return true;
}

bool ALDGameMode::AdmitRoomMember(ALDPlayerController* Controller, FString& Reason, bool bFromRoomTravel)
{
    Reason.Reset();
    if (!Controller || !IsDemoRoom() || !MatchContext.IsValid())
    {
        Reason = TEXT("The Demo room has not completed entry validation.");
        return false;
    }
    if (MatchPhase != ELDMatchPhase::Lobby)
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::MatchAlreadyStarted,
            TEXT("The match has already started. Mid-match joining and reconnecting are not supported."));
        return false;
    }
    if (Contenders.Contains(Controller)) { return true; }
    if (bRoomTravelPending || (bPracticeRoomSelected && Contenders.Num() >= LDMatchLifecycle::VFXMaxPlayers))
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::RoomFull, TEXT("测试房已满或正在切换地图。"));
        return false;
    }
    if (IsVFXTestMode() ? Contenders.Num() >= LDMatchLifecycle::VFXMaxPlayers
        : Contenders.Num() + LobbyAISlots.Num() >= LDMatchLifecycle::MaxContenders)
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::RoomFull,
            IsVFXTestMode() ? TEXT("测试关卡的三个真人位置已满。") : *RejectionText(ELDSessionReject::RoomFull));
        return false;
    }
    if (!bFromRoomTravel && !LobbyHost.IsValid() && !Controller->IsLocalController())
    {
        Reason = TEXT("The Listen Host has not joined the room yet.");
        return false;
    }
    // InitNewPlayer applied the validated ?LDName= or the explicit default; a fixture without a name takes the
    // default, and any other PlayerState name (an online subsystem nickname) is refused rather than shown.
    FString Name = Controller->PlayerState ? Controller->PlayerState->GetPlayerName() : FString();
    if (Name.IsEmpty()) { Name = LDMatchLifecycle::DefaultContenderName; }
    else if (FString NameError; !ULDControlSettings::ValidatePlayerName(Name, NameError))
    {
        Reason = LDDemoEntry::MakeJoinRefusal(LDDemoEntry::JoinRefusal::InvalidName,
            *(TEXT("the contender name is not a chosen Demo name: ") + NameError));
        return false;
    }
    if (!AdvanceRoster(Reason)) { return false; }
    if (!LobbyHost.IsValid() && Controller->IsLocalController()) { LobbyHost = Controller; }
    FLDContenderRecord Record;
#if WITH_DEV_AUTOMATION_TESTS
    // A fresh GUID unless the process runs a build evaluation (-LDBuildEvaluation), where identities replay.
    Record.Session = LDEvaluationSeeds::NextSessionId();
#else
    Record.Session = FGuid::NewGuid();
#endif
    Record.Name = Name;
    Record.State.Match = MatchContext.Generation;
    Record.State.Life = 0;
    Record.State.bActive = false;
    Record.State.bLobbyHost = LobbyHost == Controller;
    Record.State.Hp = Record.State.MaxHp = 0;
    if (Record.State.bLobbyHost) { RosterOrder.Insert(Record.Session, 0); }
    else { RosterOrder.Add(Record.Session); }
    Lives.Add(Record.Session);
    Contenders.Add(Controller, MoveTemp(Record));
    FLDContenderRecord& Added=Contenders.FindChecked(Controller);
    Added.ReconnectTicket=FGuid::NewGuid();
    Controller->ClientReconnectTicket(Added.ReconnectTicket);
    return true;
}

int32 ALDGameMode::GetNumPlayers()
{
    int32 Count = Super::GetNumPlayers();
    // A retained body still occupies its contender slot, not another connection in the engine's login capacity.
    for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        const auto* Player = Cast<ALDPlayerController>(It->Get());
        if (Player && Player->bParkedForReconnect && Player->PlayerState && !MustSpectate(It->Get())) { --Count; }
    }
    return Count;
}

bool ALDGameMode::CanParkDisconnectedMember(ALDPlayerController& Controller) const
{
    const FLDContenderRecord* Record=Contenders.Find(&Controller);
    return IsDemoRoom()&&!GetWorld()->bIsTearingDown&&Record&&Record->Kind==ELDContenderKind::Human
        &&!Record->bLeft&&!Record->bDisconnected&&Record->ReconnectTicket.IsValid()
        &&!Controller.bExplicitRoomLeave&&LobbyHost!=&Controller
        &&(IsGameplayWriteOpen(MatchContext)||MatchPhase==ELDMatchPhase::Results);
}

void ALDGameMode::NotifySeatDeparture(ALDPlayerController& Departing, bool bDisconnected)
{
    const ALDGameState* Public = GetGameState<ALDGameState>();
    const FLDContenderRecord* Record = Contenders.Find(&Departing);
    if (!IsGameplayWriteOpen(MatchContext) || GetWorld()->bIsTearingDown || !Public || !Record
        || Record->Kind != ELDContenderKind::Human || LobbyHost == &Departing) { return; }

    // Use the last published seat plate, before an explicit leave removes its roster row.
    const auto& Roster = Public->DemoLobby.Members;
    const int32 Seat = Roster.IndexOfByPredicate([Record](const FLDLobbyMember& Member)
    { return Member.ContenderId == Record->Session; });
    if (Public->DemoLobby.Generation != MatchContext.Generation || Seat == INDEX_NONE) { return; }

    for (const auto& Pair : Contenders)
    {
        ALDPlayerController* Recipient = Pair.Key.Get();
        const FLDContenderRecord& Member = Pair.Value;
        if (Recipient && Member.Session != Record->Session && Member.Kind == ELDContenderKind::Human
            && !Member.bDisconnected && !Member.bLeft && !Recipient->bExplicitRoomLeave
            && (Recipient->IsLocalController() || Recipient->GetNetConnection()))
        {
            Recipient->ClientSeatDeparture(MatchContext.Generation, uint8(Seat), Roster[Seat].Name, bDisconnected);
        }
    }
}

void ALDGameMode::NotifySeatReturn(ALDPlayerController& Returning)
{
    const FLDContenderRecord* Record = Contenders.Find(&Returning);
    if (!IsGameplayWriteOpen(MatchContext) || GetWorld()->bIsTearingDown || !Record || Record->Kind != ELDContenderKind::Human) { return; }
    for (const auto& Pair : Contenders)
    {
        ALDPlayerController* Recipient = Pair.Key.Get();
        const FLDContenderRecord& Member = Pair.Value;
        if (Recipient && Member.Session != Record->Session && Member.Kind == ELDContenderKind::Human
            && !Member.bDisconnected && !Member.bLeft && !Recipient->bExplicitRoomLeave
            && (Recipient->IsLocalController() || Recipient->GetNetConnection()))
        {
            Recipient->ClientSeatReturn(MatchContext.Generation);
        }
    }
}

bool ALDGameMode::ParkDisconnectedMember(ALDPlayerController& Controller,FString& Error)
{
    if(!CanParkDisconnectedMember(Controller))
    {Error=TEXT("This connection has no retainable match participant.");return false;}
    FLDContenderRecord& Existing=Contenders.FindChecked(&Controller);
    const FGuid Id=Existing.Session;
    const FLDLifeRecord* Life=Lives.Find(Id);
    APawn* Pawn=Life?Life->Actor.Get():nullptr;
    auto* Parked=GetWorld()->SpawnActorDeferred<ALDPlayerController>(ALDPlayerController::StaticClass(),FTransform::Identity,
        nullptr,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if(!Parked){Error=TEXT("Could not retain the disconnected participant's controller.");return false;}
    Parked->bParkedForReconnect=true;
    Parked->OwnerState=Existing.State;
    Controller.Navigation->TransferReconnectLedgerTo(*Parked->Navigation);
    if(Combat&&Life&&Life->Phase==ELDLifePhase::Alive)
    {
        FLDCombatCaller Caller;
        uint64 Through=0;
        if(!Combat->ResolveControllerCaller(Controller,Caller,Error)||!Combat->ReadDirectRequestCursor(Id,Through,Error))
        {Parked->Destroy();return false;}
        if(Through)
        {
            FLDCombatCancelRequest Cancel;
            Cancel.Generation=MatchContext.Generation;Cancel.Life=Life->Life;Cancel.ThroughDirectSequence=Through;
            const auto Receipt=Combat->CancelAction(Caller,Cancel);
            if(Receipt.Phase==ELDCombatPhase::Rejected)
            {Error=TEXT("Disconnected participant's outstanding combat requests could not be cancelled.");Parked->Destroy();return false;}
        }
    }
    FLDContenderRecord Saved=MoveTemp(Existing);
    Saved.bDisconnected=true;
    Controller.UnPossess();
    Contenders.Remove(&Controller);
    Contenders.Add(Parked,MoveTemp(Saved));
    UGameplayStatics::FinishSpawningActor(Parked,FTransform::Identity);
    if(Pawn){Parked->Possess(Pawn);}
    if(Vision){Vision->UnregisterObserver(Id);}
    SyncOwner(Parked);
    NotifySeatDeparture(*Parked, true);
    PublishLobby();
    UE_LOG(LogLDMatch,Display,TEXT("LD_MEMBER_DISCONNECTED contender=%s generation=%u life=%u"),*LDLog::Id(Id),MatchContext.Generation,Life?Life->Life:0);
    Error.Reset();return true;
}

bool ALDGameMode::ResumeRoomMember(ALDPlayerController& Controller,const FGuid& Ticket,FString& Error)
{
    const auto Reject=[this,&Controller,&Error](const TCHAR* Reason)
    {
        Error=Reason;
        if(FTimerHandle* Handle=PendingReconnects.Find(&Controller)){GetWorldTimerManager().ClearTimer(*Handle);}
        PendingReconnects.Remove(&Controller);
        UE_LOG(LogLDMatch,Warning,TEXT("LD_RECONNECT_REJECTED %s"),*Error);
        if(!GameSession||!GameSession->KickPlayer(&Controller,FText::FromString(Error))){Controller.Destroy();}
        return false;
    };
    if(!PendingReconnects.Contains(&Controller)||!Ticket.IsValid())
    {return Reject(TEXT("无法恢复：连接没有有效的本局恢复凭据。"));}
    ALDPlayerController* Previous=nullptr;
    for(auto& Pair:Contenders)
    {
        if(Pair.Value.bDisconnected&&!Pair.Value.bLeft&&Pair.Value.ReconnectTicket==Ticket)
        {Previous=Pair.Key.Get();break;}
    }
    if(!Previous||!Previous->bParkedForReconnect||!IsMemberPresent(Contenders.FindChecked(Previous).Session))
    {return Reject(TEXT("无法恢复：本局角色已离开，或恢复凭据已失效。"));}
    if(!IsGameplayWriteOpen(MatchContext)&&MatchPhase!=ELDMatchPhase::Results)
    {return Reject(TEXT("无法恢复：房间已结束当前对局。"));}
    FLDContenderRecord& Before=Contenders.FindChecked(Previous);
    const FGuid Id=Before.Session;
    uint64 BuildNext=0,BuildPending=0,DevNext=0,DevPending=0,DirectThrough=0;
    if(!Development||!Growth||!Combat||!Development->ReadBuildRequestCursor(Id,BuildNext,BuildPending,Error)
        ||!Growth->ReadDevRequestCursor(Id,DevNext,DevPending,Error)||!Combat->ReadDirectRequestCursor(Id,DirectThrough,Error))
    {
        const FString Failure=Error.IsEmpty()?TEXT("Reconnect has no current authority domains."):Error;
        FaultAuthority(Failure);return Reject(TEXT("无法恢复：权威请求流不可用。"));
    }
    const uint64 SessionThrough=Before.SessionRequests.ProcessedThrough();
    if(SessionThrough==MAX_uint64){return Reject(TEXT("无法恢复：房间命令编号已用尽。"));}
    Previous->Navigation->TransferReconnectLedgerTo(*Controller.Navigation);
    const FLDMoveIdentity Move=Controller.Navigation->ReconnectOrderWatermark();
    APawn* Pawn=Previous->GetPawn();
    Previous->UnPossess();
    FLDContenderRecord Saved=MoveTemp(Before);
    Saved.bDisconnected=false;Saved.ReconnectTicket=FGuid::NewGuid();
    Contenders.Remove(Previous);
    Contenders.Add(&Controller,MoveTemp(Saved));
    ChangeName(&Controller,Contenders.FindChecked(&Controller).Name,false);
    if(Pawn){Controller.Possess(Pawn);}
    if(FTimerHandle* Handle=PendingReconnects.Find(&Controller)){GetWorldTimerManager().ClearTimer(*Handle);}
    PendingReconnects.Remove(&Controller);
    if(Vision&&!Vision->RegisterObserver(Id,&Controller,Error))
    {FaultAuthority(Error);Previous->Destroy();return Reject(TEXT("无法恢复：本局观察通道未能重建。"));}
    Controller.ClientRestoreRequestCursors(MatchContext.Generation,BuildNext,BuildPending,DevNext,DevPending,
        DirectThrough,SessionThrough,Move.Order,Move.Epoch);
    Controller.ClientReconnectTicket(Contenders.FindChecked(&Controller).ReconnectTicket);
    SyncOwner(&Controller);
    Previous->Destroy();
    PublishLobby();
    NotifySeatReturn(Controller);
    if(MatchPhase==ELDMatchPhase::Results){PublishBuildBlueprints();PublishDamageSummaries();}
    UE_LOG(LogLDMatch,Display,TEXT("LD_MEMBER_RECONNECTED contender=%s generation=%u life=%u build_next=%llu direct_through=%llu"),
        *LDLog::Id(Id),MatchContext.Generation,Contenders.FindChecked(&Controller).State.Life,BuildNext,DirectThrough);
    Error.Reset();return true;
}

void ALDGameMode::LeaveRoomMember(ALDPlayerController& Controller)
{
    const FLDContenderRecord* Record=Contenders.Find(&Controller);
    if(!Record||Record->Kind!=ELDContenderKind::Human)
    {Controller.ClientWasKicked(FText::FromString(TEXT("这个连接不是房间成员。")));return;}
    Controller.bExplicitRoomLeave=true;
    if(LobbyHost==&Controller){CloseRoomForHostDeparture(&Controller);}
    // Voluntary leaver returns cleanly to Frontend with an empty failure message; other members in CloseRoomForHostDeparture
    // already received the explicit Host-left reason above.
    Controller.ClientDemoRoomClosed(MatchContext.Generation,FString());
}

bool ALDGameMode::BeginPracticeTravel(bool bEntering, FString& Detail)
{
    UWorld* World = GetWorld();
    const FString Target = bEntering
        ? FString::Printf(TEXT("%s?LDVFXPlayers=%d"), LDDemoEntry::VFXTestMap, Contenders.Num())
        : FString(LDDemoEntry::WorldMap);
    bUseSeamlessTravel = true;
    bRoomTravelPending = true;
    if (!World->ServerTravel(Target, true))
    {
        bRoomTravelPending = false;
        bUseSeamlessTravel = false;
        Detail = TEXT("无法切换地图，请重试。");
        return false;
    }
    Detail = bEntering ? TEXT("正在进入测试场。") : TEXT("正在全员返回大厅。");
    return true;
}

bool ALDGameMode::CheckDemoStartInputs(FString& Reason) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDStart_CheckInputs);
    if (!LDDemoEntry::VerifyRuntimeFiles(Reason) || !LDDemoEntry::VerifyWorldPackages(Reason)) { return false; }
    Reason = StartGateBlocker();
    return Reason.IsEmpty();
}

FLDLobbyView ALDGameMode::ReadLobby() const
{
    FLDLobbyView View;
    View.Generation = MatchContext.Generation;
    View.Phase = MatchPhase;
    View.RosterRevision = RosterRevision;
    View.PublicRevision = LobbyPublicRevision;
    if (MatchPhase == ELDMatchPhase::Lobby) { View.PreviousResultId = PreviousLobbyResultId; }
    View.AICount = uint8(LobbyAISlots.Num());
    View.PracticeSelected = bPracticeRoomSelected;
    bool AllReady = !Contenders.IsEmpty();
    for (const FGuid& Id : RosterOrder)
    {
        for (const auto& Pair : Contenders)
        {
            const FLDContenderRecord& Record = Pair.Value;
            // AI records exist only during a match; the AI slots below list them once.
            if (Record.Session != Id || Record.Kind != ELDContenderKind::Human || !IsMemberPresent(Id)) { continue; }
            FLDLobbyMember Member;
            Member.ContenderId = Id;
            Member.Name = Record.Name;
            Member.Kind = Record.Kind;
            Member.Host = Pair.Key == LobbyHost;
            // #337 §4: the Lobby Host is exempt from manually toggling Ready; only guests gate AllReady.
            Member.Ready = Member.Host || (Record.State.bReady && Record.ReadyRosterRevision == RosterRevision);
            if (!Member.Host) { AllReady &= Member.Ready; }
            View.Members.Add(MoveTemp(Member));
        }
    }
    for (int32 Index = 0; Index < LobbyAISlots.Num(); ++Index)
    {
        FLDLobbyMember Member;
        Member.ContenderId = LobbyAISlots[Index];
        Member.Name = FString::Printf(TEXT("%s %d"), IsVFXTestMode() ? TEXT("假人") : TEXT("AI 对手"), Index + 1);
        Member.Kind = ELDContenderKind::OpponentAI;
        if (MatchPhase == ELDMatchPhase::Lobby)
        {
            if (const FGuid* Previous = PreviousLobbyAI.Find(Member.ContenderId)) { Member.PreviousAIContender = *Previous; }
        }
        View.Members.Add(MoveTemp(Member));
    }
    View.StartBlocker = !EntryFailure.IsEmpty() ? EntryFailure.Left(512) : StartGateBlocker();
    // A faulted room publishes the generic stop reason; the diagnostic stays in the authority log.
    if (MatchPhase == ELDMatchPhase::Faulted) { View.StartBlocker = RejectionText(ELDSessionReject::AuthorityFault); }
    else if (MatchPhase != ELDMatchPhase::Lobby) { View.StartBlocker = RejectionText(ELDSessionReject::WrongPhase); }
    else if (!AllReady) { View.StartBlocker = RejectionText(ELDSessionReject::NotAllReady); }
    View.CanStart = View.StartBlocker.IsEmpty() && LobbyHost.IsValid();
    if (MatchPhase == ELDMatchPhase::Results)
    {
        View.WinnerMomentEndsAt = WinnerMomentEndsAt;
        View.RematchReturnAt = RematchReturnAt;
        for (const auto& Pair : Contenders)
        {
            const FLDContenderRecord& Record = Pair.Value;
            if (Record.Kind != ELDContenderKind::Human || Record.bDisconnected || !IsMemberPresent(Record.Session)) { continue; }
            ++View.RematchHumans;
            if (RematchVotes.Contains(Record.Session)) { View.RematchVotes.Add(Record.Session); }
        }
        View.RematchVotes.Sort();
    }
    if (const auto* Practice = Cast<ALDVFXTestGameMode>(this))
    {
        View.DevTestSession = true;
        View.bVFXDummyInfiniteHealth = Practice->HasInfiniteDummyHealth();
    }
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    View.DevTestSession |= LDDevGrowthFixture::IsSwitchPresent() || IsRuntimeDevTestEnabled();
    View.DevContentReload = LDDemoEntry::IsDevContentReload();
#endif
    return View;
}

void ALDGameMode::PublishLobby()
{
    if (LobbyPublicRevision == MAX_uint64)
    {
        MatchPhase = ELDMatchPhase::Faulted;
        UE_LOG(LogLDMatch, Error, TEXT("LD_LOBBY_PUBLIC_REVISION_EXHAUSTED"));
    }
    else { ++LobbyPublicRevision; }
    if (auto* Public = GetGameState<ALDGameState>())
    {
        Public->DemoLobby = ReadLobby();
        Public->OnRep_DemoLobby();
        Public->ForceNetUpdate();
    }
    for (const auto& Pair : Contenders)
    {
        if (auto* Controller = Pair.Key.Get()) { SyncOwner(Controller); }
    }
    // Every present human wants another round (a vote, or the last holdout leaving): the room goes back on the next tick,
    // outside the command or departure that completed it.
    if (MatchPhase == ELDMatchPhase::Results && RematchAgreed() && GetWorld())
    {
        GetWorldTimerManager().ClearTimer(RematchVoteTimer);
        RematchVoteTimer = GetWorldTimerManager().SetTimerForNextTick(
            FTimerDelegate::CreateUObject(this, &ALDGameMode::ReturnForRematch, ResultView.ResultId, true));
    }
}

void ALDGameMode::OpenRematch()
{
    ClearRematch();
    if (!DemoContent || !GetWorld())
    {
        // Without the match's content there is no approved moment or countdown: the page opens at once and only a vote
        // or the Host returns the room.
        UE_LOG(LogLDMatch, Warning, TEXT("LD_REMATCH_TIMING_UNAVAILABLE generation=%u"), MatchContext.Generation);
        return;
    }
    const FLDDemoContentParameters& Params = DemoContent->Get().Parameters;
    const double Now = GetWorld()->GetTimeSeconds();
    WinnerMomentEndsAt = Now + double(Params.WinnerMomentMs) / 1000.;
    RematchReturnAt = WinnerMomentEndsAt + double(Params.RematchReturnMs) / 1000.;
    GetWorldTimerManager().SetTimer(RematchTimer,
        FTimerDelegate::CreateUObject(this, &ALDGameMode::ReturnForRematch, ResultView.ResultId, false), float(RematchReturnAt - Now), false);
    UE_LOG(LogLDMatch, Display, TEXT("LD_REMATCH_OPEN generation=%u moment_ms=%lld return_ms=%lld"), MatchContext.Generation,
        Params.WinnerMomentMs, Params.RematchReturnMs);
}

void ALDGameMode::ClearRematch()
{
    if (GetWorld())
    {
        GetWorldTimerManager().ClearTimer(RematchTimer);
        GetWorldTimerManager().ClearTimer(RematchVoteTimer);
    }
    RematchVotes.Reset();
    WinnerMomentEndsAt = RematchReturnAt = 0;
}

bool ALDGameMode::RematchAgreed() const
{
    int32 Humans = 0;
    for (const auto& Pair : Contenders)
    {
        const FLDContenderRecord& Record = Pair.Value;
        if (Record.Kind != ELDContenderKind::Human || Record.bDisconnected || !IsMemberPresent(Record.Session)) { continue; }
        if (!RematchVotes.Contains(Record.Session)) { return false; }
        ++Humans;
    }
    return Humans > 0;
}

void ALDGameMode::ReturnForRematch(FGuid Result, bool bOnlyIfAgreed)
{
    // A timer of an older result, a room already leaving or a closed room never acts; a vote withdrawn since keeps the page.
    if (MatchPhase != ELDMatchPhase::Results || !Result.IsValid() || ResultView.ResultId != Result || bRoomTravelPending) { return; }
    const bool bAgreed = RematchAgreed();
    if (bOnlyIfAgreed && !bAgreed) { return; }
    FString Error;
    if (!RetireMatch(false, Error))
    {
        FaultAuthority(Error);
        return;
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_REMATCH_RETURN generation=%u cause=%s"), MatchContext.Generation,
        bAgreed ? TEXT("votes") : TEXT("countdown"));
}

FLDSessionReceipt ALDGameMode::ProcessSessionCommand(ALDPlayerController* Controller, const FLDSessionRequest& Request)
{
    FLDSessionReceipt Receipt;
    Receipt.Key = Request.Key;
    Receipt.Phase = MatchPhase;
    Receipt.RosterRevision = RosterRevision;
    auto* Record = Contenders.Find(Controller);
    if (!Controller || !Record || Record->Kind != ELDContenderKind::Human || !IsMemberPresent(Record->Session))
    {
        Receipt.Reason = ELDSessionReject::NotOwner;
    }
    else if (!MatchContext.IsValid() || Request.Key.Generation != MatchContext.Generation)
    {
        Receipt.Reason = ELDSessionReject::StaleMatch;
    }
    else if (!Request.HasValidShape()) { Receipt.Reason = ELDSessionReject::InvalidRequest; }
    else
    {
        if (Record->SessionRequests.Begin(Request, Receipt) == ELDSessionWindowResult::ExistingResult)
        {
            if (Receipt.Detail.IsEmpty()) { Receipt.Detail = RejectionText(Receipt.Reason); }
            return Receipt;
        }
        bool Changed = false;
        bool PublishOutcome = false;
        const bool LobbyCommand = Request.Command == ELDSessionCommand::SetReady
            || Request.Command == ELDSessionCommand::SetAICount || Request.Command == ELDSessionCommand::StartMatch
            || Request.Command == ELDSessionCommand::SetPracticeMode;
        if (bRoomTravelPending) { Receipt.Reason = ELDSessionReject::RequestInFlight; }
        else if (!IsDemoRoom()) { Receipt.Reason = ELDSessionReject::WrongPhase; }
        else if (Request.ExpectedRosterRevision != RosterRevision) { Receipt.Reason = ELDSessionReject::StaleRoster; }
        else if (LobbyPublicRevision == MAX_uint64)
        {
            MatchPhase = ELDMatchPhase::Faulted;
            Receipt.Reason = ELDSessionReject::AuthorityFault;
        }
        else if (Request.Command != ELDSessionCommand::SetReady && Request.Command != ELDSessionCommand::VoteRematch
            && LobbyHost != Controller) { Receipt.Reason = ELDSessionReject::NotHost; }
        else if (LobbyCommand && (MatchPhase != ELDMatchPhase::Lobby || IsVFXTestMode())) { Receipt.Reason = ELDSessionReject::WrongPhase; }
        else if (Request.Command == ELDSessionCommand::SetReady)
        {
            Changed = Record->State.bReady != Request.Ready || Record->ReadyRosterRevision != RosterRevision;
            Record->State.bReady = Request.Ready;
            Record->ReadyRosterRevision = RosterRevision;
            Receipt.Outcome = ELDSessionOutcome::Committed;
            Receipt.Reason = ELDSessionReject::None;
            Receipt.Detail = Request.Ready ? TEXT("已准备。") : TEXT("已取消准备。");
        }
        else if (Request.Command == ELDSessionCommand::SetPracticeMode)
        {
            if (Request.Ready && Contenders.Num() > LDMatchLifecycle::VFXMaxPlayers)
            {
                Receipt.Reason = ELDSessionReject::RoomFull;
                Receipt.Detail = TEXT("特效测试最多容纳三名真人。");
            }
            else if ((Changed = bPracticeRoomSelected != Request.Ready) == false || AdvanceRoster(Receipt.Detail))
            {
                bPracticeRoomSelected = Request.Ready;
                if (bPracticeRoomSelected) { LobbyAISlots.Reset(); PreviousLobbyAI.Reset(); }
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = bPracticeRoomSelected ? TEXT("已开启特效测试。") : TEXT("已关闭特效测试。");
            }
            else { Receipt.Reason = ELDSessionReject::AuthorityFault; }
        }
        else if (Request.Command == ELDSessionCommand::SetAICount && bPracticeRoomSelected)
        {
            Receipt.Reason = ELDSessionReject::WrongPhase;
            Receipt.Detail = TEXT("特效测试仅限真人和六个训练假人。");
        }
        else if (Request.Command == ELDSessionCommand::SetAICount)
        {
            if (Contenders.Num() + Request.AICount > LDMatchLifecycle::MaxContenders)
            {
                Receipt.Reason = ELDSessionReject::RoomFull;
            }
            else if ((Changed = Request.AICount != LobbyAISlots.Num()) == false || AdvanceRoster(Receipt.Detail, false))
            {
                while (LobbyAISlots.Num() > Request.AICount) { PreviousLobbyAI.Remove(LobbyAISlots.Pop()); }
                while (LobbyAISlots.Num() < Request.AICount) { LobbyAISlots.Add(FGuid::NewGuid()); }
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = Changed ? TEXT("AI 对手数量已更新。") : TEXT("AI 对手数量未变化。");
            }
            else { Receipt.Reason = ELDSessionReject::AuthorityFault; }
        }
        else if (Request.Command == ELDSessionCommand::StartMatch)
        {
            bool AllReady = !Contenders.IsEmpty()
                && Contenders.Num() + LobbyAISlots.Num() <= LDMatchLifecycle::MaxContenders;
            for (const auto& Pair : Contenders)
            {
                if (Pair.Key != LobbyHost)
                {
                    AllReady &= Pair.Value.State.bReady && Pair.Value.ReadyRosterRevision == RosterRevision;
                }
            }
            if (!AllReady) { Receipt.Reason = ELDSessionReject::NotAllReady; }
            else if (!CheckDemoStartInputs(Receipt.Detail)) { Receipt.Reason = ELDSessionReject::MissingDemoDefinition; }
            else if (bPracticeRoomSelected)
            {
                if (BeginPracticeTravel(true, Receipt.Detail))
                { Receipt.Outcome = ELDSessionOutcome::Committed; Receipt.Reason = ELDSessionReject::None; }
                else { Receipt.Reason = ELDSessionReject::WrongPhase; }
            }
            else if (StartDemoMatch(Receipt.Reason, Receipt.Detail))
            {
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
            }
        }
        else if (Request.Command == ELDSessionCommand::ReturnFromPractice
            || (Request.Command == ELDSessionCommand::EndMatch && IsVFXTestMode()))
        {
            if (IsVFXTestMode() && BeginPracticeTravel(false, Receipt.Detail))
            { Receipt.Outcome = ELDSessionOutcome::Committed; Receipt.Reason = ELDSessionReject::None; }
            else { Receipt.Reason = ELDSessionReject::WrongPhase; }
        }
        else if (Request.Command == ELDSessionCommand::EndMatch)
        {
            if (MatchPhase == ELDMatchPhase::Results) { Receipt.Reason = ELDSessionReject::MatchClosed; }
            else if (!IsGameplayWriteOpen(MatchContext)) { Receipt.Reason = ELDSessionReject::WrongPhase; }
            else if (bAuthorityStepOpen || ActiveWritePermit || PendingCapture.IsSet() || HasPendingRewardRetries())
            {
                // An owed reward settles at the next boundary (and a completed capture with it) before any end.
                Receipt.Reason = ELDSessionReject::RequestInFlight;
            }
            else if (!TryCloseMatch(ELDMatchEndReason::HostEnded, FGuid(), AuthorityNowMs, Receipt.Detail))
            {
                FaultAuthority(Receipt.Detail);
                Receipt.Reason = ELDSessionReject::AuthorityFault;
            }
            else
            {
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = TEXT("房主结束了本局，没有胜者。");
                PublishOutcome = true;
            }
        }
        else if (Request.Command == ELDSessionCommand::ReturnToLobby)
        {
            if (MatchPhase != ELDMatchPhase::Results) { Receipt.Reason = ELDSessionReject::WrongPhase; }
            else if (Request.ExpectedResult != ResultView.ResultId) { Receipt.Reason = ELDSessionReject::StaleMatch; }
            else if (!RetireMatch(false, Receipt.Detail))
            {
                FaultAuthority(Receipt.Detail);
                Receipt.Reason = ELDSessionReject::AuthorityFault;
            }
            else
            {
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = TEXT("房间已回到 Lobby，可以准备新的一局。");
            }
        }
        else if (Request.Command == ELDSessionCommand::VoteRematch)
        {
            if (MatchPhase != ELDMatchPhase::Results || IsVFXTestMode()) { Receipt.Reason = ELDSessionReject::WrongPhase; }
            else if (Request.ExpectedResult != ResultView.ResultId) { Receipt.Reason = ELDSessionReject::StaleMatch; }
            else
            {
                Changed = Request.Ready != RematchVotes.Contains(Record->Session);
                if (Request.Ready) { RematchVotes.Add(Record->Session); }
                else { RematchVotes.Remove(Record->Session); }
                Receipt.Outcome = ELDSessionOutcome::Committed;
                Receipt.Reason = ELDSessionReject::None;
                Receipt.Detail = Request.Ready ? TEXT("你想再来一局。") : TEXT("你撤回了再来一局。");
            }
        }
        else { Receipt.Reason = ELDSessionReject::InvalidRequest; }
        Receipt.Phase = MatchPhase;
        Receipt.RosterRevision = RosterRevision;
        if (Receipt.Detail.IsEmpty()) { Receipt.Detail = RejectionText(Receipt.Reason); }
        // A start abort or a return to the Lobby replaces every request window with the new generation's.
        const bool WindowReplaced = MatchContext.Generation != Request.Key.Generation;
        // Starting may register AI contenders and grow the contender map: never reuse the old pointer.
        Record = Contenders.Find(Controller);
        if (!WindowReplaced && (!Record || !Record->SessionRequests.Complete(Receipt)))
        {
            MatchPhase = ELDMatchPhase::Faulted;
            UE_LOG(LogLDMatch, Error, TEXT("LD_SESSION_RECEIPT_COMMIT_FAILED"));
            Receipt.Outcome = ELDSessionOutcome::Rejected;
            Receipt.Reason = ELDSessionReject::AuthorityFault;
            Receipt.Detail = RejectionText(Receipt.Reason);
            Changed = true;
        }
        if (PublishOutcome) { PublishMatchOutcome(); }
        if (Changed) { PublishLobby(); }
        return Receipt;
    }
    Receipt.Detail = RejectionText(Receipt.Reason);
    return Receipt;
}

bool ALDGameMode::IsSoloPlay() const
{
    TArray<FLDContenderRecord> Records;
    for (const auto& Pair : Contenders) { Records.Add(Pair.Value); }
    return SoloPlay(MatchPhase, Records);
}

bool ALDGameMode::SoloPlay(ELDMatchPhase Phase, TConstArrayView<FLDContenderRecord> Records)
{
    if (Phase != ELDMatchPhase::Rest && Phase != ELDMatchPhase::Development && Phase != ELDMatchPhase::CaptureOpen) { return false; }
    // Opponent AI are contenders too: only the humans still in the room decide whether the menu may pause the match.
    int32 Humans = 0;
    for (const FLDContenderRecord& Record : Records) { if (Record.Kind == ELDContenderKind::Human && !Record.bLeft) { ++Humans; } }
    return Humans == 1;
}