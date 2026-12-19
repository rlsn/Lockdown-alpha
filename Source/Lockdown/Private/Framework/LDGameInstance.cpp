#include "Framework/LDGameInstance.h"
#include "Core/LDLog.h"
#include "UI/LDCursor.h"
#include "Audio/LDAudioSubsystem.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDGameEngine.h"
#include "Engine/Engine.h"
#include "Engine/UserInterfaceSettings.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "Engine/World.h"
#include "Probes/LDDemoEntryProbe.h"
#include "Character/LDCharacter.h"
#include "Framework/LDPlayerController.h"
#include "Navigation/LDNavigationComponent.h"
#include "UI/LDControlsPanel.h"
#include "UI/LDHUD.h"
#include "UI/LDUIRoot.h"
#include "Vision/LDWorldViewRelay.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/CoreDelegates.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/UObjectGlobals.h"

namespace
{
    // The applied VSync differs from the player's setting, unless only because a menu page holds vsync on
    // (ULDGameEngine::SyncMenuVSync): that hold never reaches the saved settings and ends in the match.
    bool IsPlayerVSyncUnapplied(const UGameUserSettings& Settings)
    {
        const auto* Engine = Cast<ULDGameEngine>(GEngine);
        return Settings.IsVSyncDirty() && !(Engine && Engine->IsMenuVSyncHeld());
    }

    // A pending connection that fails is a failed join; an established game connection that fails interrupts
    // a session. The frontend adds its own context prefix, so these texts carry only the reason. The engine's raw
    // detail (addresses, connection names, timers) stays in its own log line and is not shown to the player.
    FString DescribeNetworkFailure(ENetworkFailure::Type Type, bool bInSession)
    {
        const TCHAR* Reason = TEXT("网络连接失败");
        bool bSessionLoss = bInSession;
        switch (Type)
        {
        case ENetworkFailure::ConnectionLost: Reason = bInSession ? TEXT("与房主的连接已断开") : TEXT("与房间的连接已断开"); break;
        case ENetworkFailure::ConnectionTimeout: Reason = bInSession ? TEXT("与房主的连接超时") : TEXT("连接超时"); break;
        case ENetworkFailure::PendingConnectionFailure: Reason = TEXT("无法与房间建立连接"); bSessionLoss = false; break;
        case ENetworkFailure::FailureReceived: Reason = bInSession ? TEXT("房主结束了连接") : TEXT("房主拒绝了加入"); break;
        case ENetworkFailure::OutdatedClient: Reason = TEXT("本机版本比房主旧"); break;
        case ENetworkFailure::OutdatedServer: Reason = TEXT("房主版本比本机旧"); break;
        case ENetworkFailure::NetGuidMismatch:
        case ENetworkFailure::NetChecksumMismatch: Reason = TEXT("与房主的数据不一致"); break;
        case ENetworkFailure::NetDriverAlreadyExists:
        case ENetworkFailure::NetDriverCreateFailure:
        case ENetworkFailure::NetDriverListenFailure: Reason = TEXT("本机网络初始化失败"); bSessionLoss = false; break;
        default: break;
        }
        // One plain sentence and the next step; the engine's code stays in the trailing （…）, which the frontend folds
        // behind its 详情 toggle.
        const FString Text = FString::Printf(TEXT("%s%s（%s）"), bSessionLoss ? TEXT("会话中断：") : TEXT(""), Reason, ENetworkFailure::ToString(Type));
        const bool bJoinHint = !bInSession && (Type == ENetworkFailure::ConnectionLost || Type == ENetworkFailure::ConnectionTimeout
            || Type == ENetworkFailure::PendingConnectionFailure);
        return Text + (bJoinHint ? TEXT("。核对房主地址，确认房主还开着房间，再加入一次。")
            : bSessionLoss ? TEXT("。回主菜单后可以重新加入。") : TEXT("。"));
    }

    FString DescribeTravelFailure(ETravelFailure::Type Type)
    {
        const TCHAR* Reason = TEXT("进入房间失败");
        switch (Type)
        {
        case ETravelFailure::NoLevel:
        case ETravelFailure::LoadMapFailure:
        case ETravelFailure::PackageMissing: Reason = TEXT("无法加载对局地图"); break;
        case ETravelFailure::PackageVersion: Reason = TEXT("地图版本与房主不一致"); break;
        case ETravelFailure::InvalidURL: Reason = TEXT("房间地址无效"); break;
        case ETravelFailure::PendingNetGameCreateFailure: Reason = TEXT("无法与房间建立连接"); break;
        case ETravelFailure::TravelFailure:
        case ETravelFailure::ServerTravelFailure:
        case ETravelFailure::ClientTravelFailure: Reason = TEXT("切换地图失败"); break;
        default: break;
        }
        return FString::Printf(TEXT("%s（%s）"), Reason, ETravelFailure::ToString(Type))
            + (Type == ETravelFailure::PendingNetGameCreateFailure ? TEXT("。核对房主地址，确认房主还开着房间，再加入一次。")
                : Type == ETravelFailure::PackageVersion ? TEXT("。换成和房主同一个版本再加入。") : TEXT("。再试一次；还不行就重启游戏。"));
    }

    // A start that reaches no screen at all says why in a system dialog before the process ends; an unattended run
    // (automation, commandlets, CI, -nullrhi) only logs.
    void ShowFatalStart(const FString& Reason)
    {
        if (FApp::IsUnattended() || IsRunningCommandlet() || GIsAutomationTesting || !FApp::CanEverRender()) { return; }
        FPlatformMisc::MessageBoxExt(EAppMsgType::Ok, *(FString(TEXT("游戏没能启动：")) + Reason), FApp::GetProjectName());
    }
}

void ULDGameInstance::RecordEntryRejectionBeforeWorld(const FString& URL, const FString& Reason)
{
    LastRejectedEntryURL = URL;
    ConnectionMessage = Reason;
}

void ULDGameInstance::StartGameInstance()
{
    FString Requested;
    if (!GetMapOverrideName(FCommandLine::Get(), Requested)) { Requested = LDDemoEntry::FrontendMap; }
    FURL DefaultURL;
    DefaultURL.LoadURLConfig(TEXT("DefaultPlayer"), GGameIni);
    FString Error;
    auto* Engine = GetEngine();
    if (!Engine || !Engine->IsA<ULDGameEngine>() || !WorldContext)
    {
        UE_LOG(LogLDMatch, Error, TEXT("LD_DEMO_ENTRY_REJECTED Missing configured Demo game engine or world context."));
        ShowFatalStart(TEXT("游戏引擎配置缺失。重新安装游戏后再试。"));
        FPlatformMisc::RequestExitWithStatus(false, 1);
        return;
    }
    const FName ContextHandle = WorldContext->ContextHandle;
    const auto Outcome = Engine->Browse(*WorldContext, FURL(&DefaultURL, *Requested, TRAVEL_Partial), Error);
    if (Outcome == EBrowseReturnVal::Failure)
    {
        if (ConnectionMessage.IsEmpty()) { ConnectionMessage = Error; }
        WorldContext = &Engine->GetWorldContextFromHandleChecked(ContextHandle);
        FString RecoveryError;
        const auto Recovery = Engine->Browse(*WorldContext, FURL(nullptr, LDDemoEntry::FrontendMap, TRAVEL_Absolute), RecoveryError);
        if (Recovery != EBrowseReturnVal::Success)
        {
            UE_LOG(LogLDMatch, Error, TEXT("LD_DEMO_FRONTEND_RECOVERY_FAILED %s"), *RecoveryError);
            ShowFatalStart(FString::Printf(TEXT("主菜单加载失败（%s）。重新安装游戏后再试。"), *RecoveryError));
            FPlatformMisc::RequestExitWithStatus(false, 1);
            return;
        }
    }
    BroadcastOnStart();
}

AGameModeBase* ULDGameInstance::CreateGameModeForURL(FURL URL, UWorld* World)
{
    if (EntryReturnTicker.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(EntryReturnTicker);
        EntryReturnTicker.Reset();
    }
    if (EntryAttemptSerial == MAX_uint64)
    {
        ConnectionMessage = TEXT("房间进入序号已用尽，请重启游戏。");
        UE_LOG(LogLDMatch, Error, TEXT("LD_DEMO_ENTRY_REJECTED %s"), *ConnectionMessage);
        return nullptr;
    }
    const uint64 Attempt = ++EntryAttemptSerial;
    FString Options, Error;
    for (const FString& Option : URL.Op) { Options += TEXT("?") + Option; }
    if (!World) { World = GetWorld(); }
    const auto* Settings = World ? World->GetWorldSettings() : nullptr;
    if (!World || !Settings)
    {
        Error = TEXT("地图缺少有效的 WorldSettings，无法进入房间。");
    }
    else if (LDDemoEntry::ValidateSelection(World->GetOutermost()->GetName(), Options, Error)
        && Settings->DefaultGameMode && Settings->DefaultGameMode != LDDemoEntry::ExpectedGameMode(World))
    {
        Error = TEXT("地图保存了已退役的 GameMode，必须使用 LDGameMode。");
    }
    if (!Error.IsEmpty())
    {
#if WITH_DEV_AUTOMATION_TESTS
        if (World) { LDDemoTests::ObserveRejectedEntry(*this, *World); }
#endif
        LastRejectedEntryURL = URL.ToString();
        ConnectionMessage = Error;
        UE_LOG(LogLDMatch, Error, TEXT("LD_DEMO_ENTRY_REJECTED %s"), *Error);
        if (World && World->GetGameInstance() == this)
        {
            const TWeakObjectPtr<UWorld> RejectedWorld = World;
            EntryReturnTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this,
                [this, Attempt, RejectedWorld](float)
                {
                    EntryReturnTicker.Reset();
                    if (EntryAttemptSerial == Attempt && RejectedWorld.IsValid() && GetWorld() == RejectedWorld.Get())
                    {
                        UGameplayStatics::OpenLevel(this, LDDemoEntry::FrontendMap);
                    }
                    return false;
                }));
        }
        return nullptr;
    }
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Spawn.ObjectFlags |= RF_Transient;
    return World->SpawnActor<ALDGameMode>(LDDemoEntry::ExpectedGameMode(World), Spawn);
}

bool ULDGameInstance::AllocateMatchGeneration(uint32& Generation, FString& Error)
{
    Error.Reset();
    if (!LDMatchLifecycle::AllocateGeneration(AuthorityGeneration, Generation))
    {
        Error = TEXT("对局代次已用尽，请重启游戏后再创建房间。");
        UE_LOG(LogLDMatch, Error, TEXT("LD_MATCH_GENERATION_EXHAUSTED"));
        return false;
    }
    return true;
}

void ULDGameInstance::OnStart()
{
    Super::OnStart();
    // A dedicated server has no viewport and no pointer.
    if (UGameViewportClient* Viewport = GetGameViewportClient()) { LDCursor::Install(*Viewport); }
}

void ULDGameInstance::Init()
{
    Super::Init();
    UseBorderlessWindow();
    // Settings normally load on first use, which applies their volume; only an object that already exists is applied here.
    if (LocalControlSettings) { ApplyAudioPreferences(); }
#if WITH_DEV_AUTOMATION_TESTS
    LDDemoTests::StartEntryObservation(*this);
#endif
    NetworkHandle = GEngine->OnNetworkFailure().AddUObject(this, &ULDGameInstance::NetworkFailed);
    TravelHandle = GEngine->OnTravelFailure().AddUObject(this, &ULDGameInstance::TravelFailed);
    LocalSettingsTickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ULDGameInstance::TickLocalSettings));
    PreLoadMapHandle = FCoreUObjectDelegates::PreLoadMapWithContext.AddUObject(this, &ULDGameInstance::LocalSettingsPreLoadMap);
    PreClientTravelHandle = OnNotifyPreClientTravel().AddUObject(this, &ULDGameInstance::LocalSettingsPreClientTravel);
    EngineExitHandle = FCoreDelegates::OnEnginePreExit.AddUObject(this, &ULDGameInstance::PrepareLocalSettingsForTravel);
    SystemErrorHandle = FCoreDelegates::OnHandleSystemError.AddUObject(this, &ULDGameInstance::HandleSystemError);
}
void ULDGameInstance::Shutdown()
{
    PrepareLocalSettingsForTravel();
    FTSTicker::GetCoreTicker().RemoveTicker(LocalSettingsTickHandle);
    FCoreUObjectDelegates::PreLoadMapWithContext.Remove(PreLoadMapHandle);
    OnNotifyPreClientTravel().Remove(PreClientTravelHandle);
    FCoreDelegates::OnEnginePreExit.Remove(EngineExitHandle);
    FCoreDelegates::OnHandleSystemError.Remove(SystemErrorHandle);
#if WITH_DEV_AUTOMATION_TESTS
    LDDemoTests::StopEntryObservation(*this);
#endif
    if (EntryReturnTicker.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(EntryReturnTicker);
        EntryReturnTicker.Reset();
    }
    if (FailureReturnTicker.IsValid())
    {
        FTSTicker::GetCoreTicker().RemoveTicker(FailureReturnTicker);
        FailureReturnTicker.Reset();
    }
    GEngine->OnNetworkFailure().Remove(NetworkHandle);
    GEngine->OnTravelFailure().Remove(TravelHandle);
    Super::Shutdown();
}

void ULDGameInstance::NoteCrashMatchState(uint32 Generation, uint8 Phase, uint8 TimelineStep)
{
    CrashMatchGeneration = Generation;
    CrashMatchPhase = Phase;
    CrashTimelineStep = TimelineStep;
}

void ULDGameInstance::NoteCrashCommand(const TCHAR* CommandKind)
{
    if (!CommandKind) { return; }
    FCString::Strncpy(CrashLastCommand, CommandKind, UE_ARRAY_COUNT(CrashLastCommand));
}

void ULDGameInstance::HandleSystemError()
{
    const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs"), TEXT("LastCrashContext.json"));
    const FString Payload = FString::Printf(
        TEXT("{\"match_generation\":%u,\"phase\":%u,\"timeline_step\":%u,\"last_command\":\"%s\"}\n"),
        CrashMatchGeneration, uint32(CrashMatchPhase), uint32(CrashTimelineStep), CrashLastCommand);
    FFileHelper::SaveStringToFile(Payload, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
void ULDGameInstance::NetworkFailed(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& ErrorString)
{
    // Pending connections have no world on the driver yet. Resolve their actual
    // owning context rather than losing the message or leaking it to another PIE instance.
    bool bPending = false;
    if (!World && Driver)
    {
        if (const FWorldContext* Context = GEngine->GetWorldContextFromPendingNetGameNetDriver(Driver))
        {
            if (Context->OwningGameInstance != this) { return; }
            World = Context->World();
            bPending = true;
        }
    }
    const bool bInSession = !bPending && World && !World->GetMapName().Contains(TEXT("L_Frontend"));
    // A Host's PreLogin refusal is the failure text of the pending connection; only its stable code is shown.
    FString Refusal;
    if (!bInSession && LDDemoEntry::DescribeJoinRefusal(ErrorString, Refusal)) { ReturnAfterFailure(World, Refusal); return; }
    ReturnAfterFailure(World, DescribeNetworkFailure(Type, bInSession));
}
void ULDGameInstance::TravelFailed(UWorld* World, ETravelFailure::Type Type, const FString&) { ReturnAfterFailure(World, DescribeTravelFailure(Type)); }
void ULDGameInstance::RememberRoomURL(const FString& URL)
{
    ReconnectURL=URL.Replace(TEXT("?LDReconnect=1"),TEXT(""));
}

void ULDGameInstance::ClearReconnect()
{
    ReconnectTicket.Invalidate();ReconnectURL.Reset();
}

bool ULDGameInstance::ReconnectRoom(ALDPlayerController& Controller)
{
    if(!CanReconnect())
    {ConnectionMessage=TEXT("这局已经回不去了。开新房或加入别的房间吧。");return false;}
    Controller.ClientTravel(ReconnectURL+TEXT("?LDReconnect=1"),TRAVEL_Absolute);
    return true;
}
void ULDGameInstance::ReturnAfterRefusal(UWorld* World, const FString& ServerMessage)
{
    FString Reason;
    if (!LDDemoEntry::DescribeJoinRefusal(ServerMessage, Reason)) { Reason = TEXT("房主拒绝了加入。"); }
    ReturnAfterFailure(World, Reason);
}
void ULDGameInstance::ReturnAfterRoomClosed(UWorld* World, const FString& Reason) { ReturnAfterFailure(World, Reason); }
void ULDGameInstance::ReturnAfterFailure(UWorld* World, const FString& Error)
{
    if (!World || World->GetGameInstance() != this) { return; }
    // A refusal or a closed room is followed by its connection closing: the room's first reason stays the shown one.
    if (World == LeavingWorld.Get()) { return; }
    const bool bLeaveMap = !World->GetMapName().Contains(TEXT("L_Frontend"));
    if (bLeaveMap)
    {
        // #337 §1.2: freeze all local input/UI sampling BEFORE teardown or next-tick travel so neither HUD, Minimap,
        // WorldLabels nor WorldViewRelay touches half-destroyed actors, subsystems or owning controllers.
        LeavingWorld = World;
        for (auto It = World->GetPlayerControllerIterator(); It; ++It)
        {
            if (auto* PC = Cast<ALDPlayerController>(It->Get()); PC && PC->IsLocalController())
            {
                PC->ClearControls();
                if (PC->ControlsUI && PC->ControlsUI->IsOpen()) { PC->ControlsUI->ForceClose(); }
                if (PC->HUDUI) { PC->HUDUI->FreezeForWorldTeardown(); }
                if (PC->RootUI) { PC->RootUI->FreezeForWorldTeardown(); }
                if (ALDWorldViewRelay* Relay = PC->LocalView()) { Relay->FreezeForWorldTeardown(); }
            }
        }
    }
    PrepareLocalSettingsForTravel();
    ConnectionMessage = Error;
    if (bLeaveMap)
    {
        if (FailureReturnTicker.IsValid())
        {
            FTSTicker::GetCoreTicker().RemoveTicker(FailureReturnTicker);
            FailureReturnTicker.Reset();
        }
        FailureReturnTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
        {
            FailureReturnTicker.Reset();
            UGameplayStatics::OpenLevel(this, LDDemoEntry::FrontendMap);
            return false;
        }));
    }
}

ULDControlSettings* ULDGameInstance::GetLocalControlSettings()
{
    if (LocalControlSettings) { return LocalControlSettings; }
    const bool NeedsExplicitStorage = FApp::IsUnattended() || IsRunningCommandlet();
    const auto Storage = bUseIsolatedSettings ? IsolatedSettingsStorage
        : NeedsExplicitStorage ? FLDLocalSettingsStorage() : FLDLocalSettingsStorage::User();
    auto Loaded = ULDControlSettings::LoadLocalSettings(Storage);
    LocalSettingsMessage = Loaded.Message;
    LocalControlSettings = Loaded.Settings;
    if (!LocalControlSettings)
    {
        LocalControlSettings = ULDControlSettings::CreateSessionSettings(Storage);
        if (Loaded.RecoverablePreferences)
        {
            LocalControlSettings->bEdgePan = Loaded.RecoverablePreferences->bEdgePan;
            LocalControlSettings->bStartFollowing = Loaded.RecoverablePreferences->bStartFollowing;
            LocalControlSettings->TextScale = Loaded.RecoverablePreferences->TextScale;
            LocalControlSettings->InterfaceScale = Loaded.RecoverablePreferences->InterfaceScale;
            LocalControlSettings->Zoom = Loaded.RecoverablePreferences->Zoom;
            LocalControlSettings->PlayerName = Loaded.RecoverablePreferences->PlayerName;
            LocalControlSettings->MasterVolume = Loaded.RecoverablePreferences->MasterVolume;
            LocalControlSettings->MusicVolume = Loaded.RecoverablePreferences->MusicVolume;
            LocalControlSettings->SfxVolume = Loaded.RecoverablePreferences->SfxVolume;
            LocalControlSettings->UiVolume = Loaded.RecoverablePreferences->UiVolume;
            LocalControlSettings->CameraPanCmPerSec = Loaded.RecoverablePreferences->CameraPanCmPerSec;
            LocalControlSettings->MinimapOrientation = Loaded.RecoverablePreferences->MinimapOrientation;
            LocalControlSettings->bQuickCast = Loaded.RecoverablePreferences->bQuickCast;
            LocalControlSettings->bAutoAttackAfterCast = Loaded.RecoverablePreferences->bAutoAttackAfterCast;
            LocalControlSettings->bSelfCastHold = Loaded.RecoverablePreferences->bSelfCastHold;
            LocalControlSettings->GroundOverreach = Loaded.RecoverablePreferences->GroundOverreach;
            LocalControlSettings->bShowNetworkDiagnostics = Loaded.RecoverablePreferences->bShowNetworkDiagnostics;
            LocalControlSettings->bShowFPS = Loaded.RecoverablePreferences->bShowFPS;
            LocalControlSettings->bReduceCombatEffects = Loaded.RecoverablePreferences->bReduceCombatEffects;
            LocalControlSettings->bCameraShake = Loaded.RecoverablePreferences->bCameraShake;
            LocalControlSettings->bColorblindMode = Loaded.RecoverablePreferences->bColorblindMode;
            LocalControlSettings->bFieldGuide = Loaded.RecoverablePreferences->bFieldGuide;
        }
        LocalControlSettings->RequireRecovery();
        LocalSettingsMessage += TEXT(" 当前按键只在本次运行有效，请到设置中确认恢复。");
        UE_LOG(LogLDMatch, Warning, TEXT("%s"), *LocalSettingsMessage);
    }
    ApplyAudioPreferences();
    ApplyInterfaceScale();
    return LocalControlSettings;
}

ULDControlSettings* ULDGameInstance::UseIsolatedLocalSettings(const FGuid& Fixture)
{
    // Never flush a real user's object while switching a probe to its explicit fixture.
    IsolatedSettingsStorage = FLDLocalSettingsStorage::Automation(Fixture);
    bUseIsolatedSettings = true;
    LocalControlSettings = nullptr;
    LocalSettingsFlushAt = 0;
    return GetLocalControlSettings();
}

void ULDGameInstance::ApplyControlPreferences()
{
    for (const auto* Local : GetLocalPlayers())
    {
        auto* PC = Local ? Cast<ALDPlayerController>(Local->PlayerController) : nullptr;
        if (!PC || PC->Controls != LocalControlSettings) { continue; }
        PC->Navigation->bEdgePan = LocalControlSettings->bEdgePan;
        PC->Navigation->bFollowCamera = LocalControlSettings->bStartFollowing;
        if (auto* Body = Cast<ALDCharacter>(PC->GetPawn())) { Body->CameraArm->TargetArmLength = LocalControlSettings->Zoom; }
        PC->RebuildV05Mappings();
    }
}

void ULDGameInstance::ApplyInterfaceScale()
{
    // The engine multiplies every viewport's screen-size scale by this one value each frame; it is never written to a config.
    if (auto* Interface = GetMutableDefault<UUserInterfaceSettings>())
    { Interface->ApplicationScale = LocalControlSettings ? LocalControlSettings->InterfaceScale : 1.f; }
}

void ULDGameInstance::ApplyAudioPreferences()
{
    if (auto* AudioOutput = GetSubsystem<ULDAudioSubsystem>())
    {
        const auto* Defaults = GetDefault<ULDControlSettings>();
        for (int32 Bus = 0; Bus < LDAudio::BusCount; ++Bus)
        {
            const ULDControlSettings* From = LocalControlSettings ? LocalControlSettings.Get() : Defaults;
            AudioOutput->ApplyBusVolume(ELDAudioBus(Bus), From->BusVolume(ELDAudioBus(Bus)));
        }
    }
}

FLDLocalSettingsSaveResult ULDGameInstance::ApplyLocalSettings(const ULDControlSettings& Draft)
{
    FString Error;
    if (!LocalControlSettings || !LocalControlSettings->ApplyLocalSettings(Draft, Error))
    {
        LocalSettingsMessage = Error.IsEmpty() ? TEXT("本地设置不可用。") : Error;
        return { ELDLocalSettingsSaveStatus::Invalid, LocalSettingsMessage };
    }
    ApplyControlPreferences();
    ApplyAudioPreferences();
    ApplyInterfaceScale();
    return FlushLocalSettings();
}

FLDLocalSettingsSaveResult ULDGameInstance::SetAppliedBusVolume(ELDAudioBus Bus, float Linear)
{
    FString Error;
    if (!LocalControlSettings || !LocalControlSettings->SetAppliedBusVolume(Bus, Linear, Error))
    {
        LocalSettingsMessage = Error.IsEmpty() ? TEXT("本地设置不可用。") : Error;
        return { ELDLocalSettingsSaveStatus::Invalid, LocalSettingsMessage };
    }
    ApplyAudioPreferences();
    RequestLocalSettingsFlush();
    // Nothing is written yet; a recovery-gated file is not replaced by the coming flush either, which is the only case
    // worth a message (the slider already shows the applied value).
    const TCHAR* const Names[] = { TEXT("主音量"), TEXT("音乐音量"), TEXT("音效音量"), TEXT("界面音量"), TEXT("环境音量") };
    static_assert(UE_ARRAY_COUNT(Names) == LDAudio::BusCount, "Every bus needs its settings name.");
    const TCHAR* Name = Names[int32(Bus)];
    const int32 Percent = FMath::RoundToInt(100 * LocalControlSettings->BusVolume(Bus));
    LocalSettingsMessage = LocalControlSettings->NeedsRecovery()
        ? FString::Printf(TEXT("%s %d%% 已在本次运行中应用；原设置文件保持不变，请先在设置中确认替换再保存。"), Name, Percent)
        : FString();
    return { ELDLocalSettingsSaveStatus::NoChanges, LocalSettingsMessage };
}

float ULDGameInstance::GetAppliedBusVolume(ELDAudioBus Bus) const
{
    return LocalControlSettings ? LocalControlSettings->BusVolume(Bus) : GetDefault<ULDControlSettings>()->BusVolume(Bus);
}

FLDLocalSettingsSaveResult ULDGameInstance::FlushLocalSettings(bool VerifyCurrent)
{
    LocalSettingsFlushAt = 0;
    if (!LocalControlSettings || (!LocalControlSettings->IsDirty() && !VerifyCurrent))
    { return { ELDLocalSettingsSaveStatus::NoChanges, TEXT("没有待保存的本地偏好修改。") }; }
    const auto Result = LocalControlSettings->SaveLocalSettings();
    LocalSettingsMessage = Result.Message;
    if (!Result.IsSaved()) { UE_LOG(LogLDMatch, Warning, TEXT("%s"), *Result.Message); }
    return Result;
}

FLDLocalSettingsSaveResult ULDGameInstance::ConfirmLocalSettingsRecovery()
{
    if (!LocalControlSettings)
    { return { ELDLocalSettingsSaveStatus::Invalid, TEXT("没有可以恢复的本地设置。") }; }
    LocalControlSettings->AllowRecoverySave();
    return FlushLocalSettings();
}

void ULDGameInstance::RequestLocalSettingsFlush()
{ LocalSettingsFlushAt = FPlatformTime::Seconds() + .5; }

void ULDGameInstance::LocalSettingsPreLoadMap(const FWorldContext& Context, const FString& Map)
{
    if (Context.OwningGameInstance == this) { PrepareLocalSettingsForTravel(); }
}
void ULDGameInstance::LocalSettingsPreClientTravel(const FString& URL, ETravelType Type, bool Seamless)
{ PrepareLocalSettingsForTravel(); }

void ULDGameInstance::PrepareLocalSettingsForTravel()
{
    FlushLocalSettings();
    if (bDisplaySettingsDirty) { RetryDisplaySave(); }
}

void ULDGameInstance::UseBorderlessWindow()
{
    // Default to borderless desktop on first launch; preserve a player-chosen WindowMode/Resolution/FrameRateLimit (#331)
    // when GameUserSettings.ini already stores a valid FullscreenMode. Launch overrides (-windowed, -ResX/-ResY) still apply.
    if (GIsEditor || !FApp::CanEverRender() || IsRunningCommandlet() || !Cast<UGameEngine>(GEngine)) { return; }
    auto* Settings = GEngine->GetGameUserSettings();
    if (!Settings) { UE_LOG(LogLDMatch, Error, TEXT("No engine display settings; the window keeps its launch mode.")); return; }
    FString SavedMode;
    const bool bHasSavedMode = GConfig && GConfig->GetString(*Settings->GetClass()->GetPathName(), TEXT("FullscreenMode"), SavedMode, GGameUserSettingsIni)
        && (SavedMode == TEXT("0") || SavedMode == TEXT("1") || SavedMode == TEXT("2"));
    if (!bHasSavedMode)
    {
        LDLocalSettings::HoldBorderlessDesktop(*Settings);
    }
    // ApplyResolutionSettings can also adjust resolution quality; the window choice must not change quality.
    const auto Quality = Settings->ScalabilityQuality;
    Settings->ApplyResolutionSettings(true);
    Settings->ScalabilityQuality = Quality;
}

UGameUserSettings* ULDGameInstance::DisplaySettingsOwner() const
{
    if (!GEngine || !FApp::CanEverRender() || FApp::IsUnattended() || IsRunningCommandlet()
        || !GEngine->GameViewport || !GEngine->GameViewport->Viewport
        || GEngine->GameViewport->GetGameInstance() != this || bUseIsolatedSettings) { return nullptr; }
    return GEngine->GetGameUserSettings();
}

FLDDisplaySettingsResult ULDGameInstance::ReadDisplaySettings(FLDDisplaySettings& Out) const
{
    const auto* Settings = DisplaySettingsOwner();
    if (!Settings)
    { return { ELDDisplaySettingsStatus::Unavailable, TEXT("显示设置需要可交互的游戏窗口；没有应用或保存任何显示设置。") }; }
    Out = FLDDisplaySettings::Read(*Settings);
    if (!Out.IsValid())
    { return { ELDDisplaySettingsStatus::Invalid, TEXT("当前显示配置无效，已禁用显示修改。") }; }
    return { ELDDisplaySettingsStatus::Loaded, TEXT("已读取显示设置。修改在应用前只是草稿。") };
}

FLDDisplaySettingsResult ULDGameInstance::SetDisplayResult(ELDDisplaySettingsStatus Status, const FString& Message)
{
    DisplayResult = { Status, Message };
    if (Status == ELDDisplaySettingsStatus::ApplyFailed || Status == ELDDisplaySettingsStatus::PersistenceFailed)
    { UE_LOG(LogLDMatch, Warning, TEXT("%s"), *Message); }
    return DisplayResult;
}

FLDDisplaySettingsResult ULDGameInstance::ApplyDisplaySettings(const FLDDisplaySettings& Draft)
{
    auto* Settings = DisplaySettingsOwner();
    if (!Settings) { return SetDisplayResult(ELDDisplaySettingsStatus::Unavailable, TEXT("显示设置需要可交互的游戏窗口，没有应用任何显示修改。")); }
    if (!Draft.IsValid()) { return SetDisplayResult(ELDDisplaySettingsStatus::Invalid, TEXT("所选的显示参数无效，没有应用。请改选后再应用。")); }
    const auto TargetQuality = Draft.Quality;
    const FIntPoint Desktop = Settings->GetDesktopResolution();
    const FIntPoint TargetRes = (Draft.WindowMode == EWindowMode::WindowedFullscreen && Desktop.X >= 640 && Desktop.Y >= 360)
        ? Desktop : Draft.Resolution;
    Settings->SetFullscreenMode(Draft.WindowMode);
    Settings->SetScreenResolution(TargetRes);
    Settings->SetFrameRateLimit(Draft.FrameRateLimit);
    Settings->SetVSyncEnabled(Draft.bVSync);
    Settings->ScalabilityQuality = TargetQuality;
    Settings->ApplyResolutionSettings(false);
    Settings->ConfirmVideoMode();
    Settings->ScalabilityQuality = TargetQuality;
    Settings->ApplyNonResolutionSettings();
    bDisplaySettingsDirty = true;
    if (IsPlayerVSyncUnapplied(*Settings) || Scalability::GetQualityLevels() != Draft.Quality)
    { return SetDisplayResult(ELDDisplaySettingsStatus::ApplyFailed, TEXT("显示或画质没有完全应用，可能被引擎覆盖设置锁定；尚未保存。")); }
    // The default render scale (0) is a no-op in the engine; without this, restoring defaults kept the old scale until restart.
    auto* ScreenPercentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
    if (!ScreenPercentage || !LDLocalSettings::ApplyRenderScale(*ScreenPercentage, Draft.Quality.ResolutionQuality))
    { return SetDisplayResult(ELDDisplaySettingsStatus::ApplyFailed, TEXT("画质已应用，但渲染比例没有回到项目默认值；尚未保存。")); }
    return RetryDisplaySave();
}

FLDDisplaySettingsResult ULDGameInstance::RetryDisplaySave()
{
    auto* Settings = DisplaySettingsOwner();
    if (!Settings) { return SetDisplayResult(ELDDisplaySettingsStatus::Unavailable, TEXT("保存显示设置需要可交互的游戏窗口。")); }
    const auto Expected = FLDDisplaySettings::Read(*Settings);
    if (!Expected.IsValid() || IsPlayerVSyncUnapplied(*Settings) || Scalability::GetQualityLevels() != Expected.Quality)
    { return SetDisplayResult(ELDDisplaySettingsStatus::ApplyFailed, TEXT("请求的显示设置没有完全应用，尚未保存。")); }
    bDisplaySettingsDirty = true;
    if (!GConfig)
    { return SetDisplayResult(ELDDisplaySettingsStatus::PersistenceFailed, TEXT("显示修改已应用，但配置所有者不可用，尚未确认能够保存。")); }
    Settings->SaveSettings();
    const auto Verified = LDLocalSettings::FlushAndVerifyDisplaySettingsFiles(*GConfig, GGameUserSettingsIni,
        GIsEditor ? GEditorSettingsIni : GGameUserSettingsIni, Settings->GetClass()->GetPathName(), Expected);
    if (!Verified.IsSaved()) { return SetDisplayResult(ELDDisplaySettingsStatus::PersistenceFailed, Verified.Message); }
    bDisplaySettingsDirty = false;
    return SetDisplayResult(ELDDisplaySettingsStatus::PersistenceVerified, Verified.Message);
}

bool ULDGameInstance::TickLocalSettings(float Delta)
{
    const double Now = FPlatformTime::Seconds();
    if (LocalSettingsFlushAt > 0 && Now >= LocalSettingsFlushAt) { FlushLocalSettings(); }
    return true;
}

// ---- P4-B 房间短口令 (LDRoomCode) ----
namespace LDRoomCodeDetail
{
    // Crockford base32: no I, L, O or U, so a code survives reading aloud and copying by hand.
    const TCHAR RoomCodeAlphabet[] = TEXT("0123456789ABCDEFGHJKMNPQRSTVWXYZ");
    constexpr uint64 RoomCodeMultiplier = 0x9E3779B97F4A7C15ull;
    constexpr uint64 RoomCodeShortKey = 0x5A3C96E1F7ull;
    constexpr uint64 RoomCodeLongKey = 0x0C3A5F96E1B7D24ull;
    constexpr int32 RoomCodeShortDigits = 8, RoomCodeLongDigits = 12;

    uint64 RoomCodeInverse()
    {
        // The multiplier is odd: Newton's iteration doubles the correct low bits each round (3 -> 96 > 64).
        uint64 Inverse = RoomCodeMultiplier;
        for (int32 Round = 0; Round < 6; ++Round) { Inverse *= 2ull - RoomCodeMultiplier * Inverse; }
        return Inverse;
    }

    uint32 RoomCodeCheck(uint8 Tag, uint32 Address, int32 Port)
    {
        const uint8 Bytes[] = {Tag, uint8(Address >> 24), uint8(Address >> 16), uint8(Address >> 8), uint8(Address),
            uint8(uint32(Port) >> 8), uint8(Port)};
        uint32 Hash = 0x811C9DC5u;
        for (const uint8 Byte : Bytes) { Hash ^= Byte; Hash *= 0x01000193u; }
        return Hash;
    }

    uint64 RoomCodeMix(uint64 Value, uint64 Key, int32 Bits)
    {
        const uint64 Mask = (1ull << Bits) - 1;
        uint64 Mixed = ((Value ^ Key) & Mask) * RoomCodeMultiplier & Mask;
        return Mixed ^ (Mixed >> (Bits / 2));
    }

    uint64 RoomCodeUnmix(uint64 Value, uint64 Key, int32 Bits)
    {
        const uint64 Mask = (1ull << Bits) - 1;
        // Half-width xorshift is its own inverse.
        const uint64 Unshifted = Value ^ (Value >> (Bits / 2));
        return ((Unshifted * RoomCodeInverse() & Mask) ^ Key) & Mask;
    }
}

bool LDRoomCode::ParseEndpoint(const FString& Endpoint, uint32& OutAddress, int32& OutPort)
{
    OutAddress = 0;
    OutPort = 0;
    FString Host, PortText;
    if (!Endpoint.TrimStartAndEnd().Split(TEXT(":"), &Host, &PortText, ESearchCase::CaseSensitive, ESearchDir::FromEnd)) { return false; }
    const auto AllDigits = [](const FString& Text)
    {
        for (const TCHAR Digit : Text) { if (Digit < TEXT('0') || Digit > TEXT('9')) { return false; } }
        return !Text.IsEmpty();
    };
    if (PortText.Len() > 5 || !AllDigits(PortText)) { return false; }
    const int32 Port = FCString::Atoi(*PortText);
    TArray<FString> Octets;
    if (Port < 1 || Port > 65535 || Host.ParseIntoArray(Octets, TEXT("."), false) != 4) { return false; }
    uint32 Address = 0;
    for (const FString& Octet : Octets)
    {
        if (Octet.Len() > 3 || !AllDigits(Octet)) { return false; }
        const int32 Value = FCString::Atoi(*Octet);
        if (Value > 255) { return false; }
        Address = (Address << 8) | uint32(Value);
    }
    OutAddress = Address;
    OutPort = Port;
    return true;
}

bool LDRoomCode::Encode(const FString& Endpoint, FString& OutCode)
{
    using namespace LDRoomCodeDetail;
    OutCode.Reset();
    uint32 Address = 0;
    int32 Port = 0;
    if (!ParseEndpoint(Endpoint, Address, Port) || Address == 0) { return false; }
    const bool bShort = Port == DefaultPort;
    const int32 Digits = bShort ? RoomCodeShortDigits : RoomCodeLongDigits;
    const uint64 Payload = bShort ? (uint64(Address) << 8) | (RoomCodeCheck('S', Address, Port) & 0xFFu)
        : (uint64(Address) << 28) | (uint64(Port) << 12) | (RoomCodeCheck('L', Address, Port) & 0xFFFu);
    const uint64 Mixed = RoomCodeMix(Payload, bShort ? RoomCodeShortKey : RoomCodeLongKey, Digits * 5);
    FString Body;
    for (int32 Index = 0; Index < Digits; ++Index)
    {
        if (Index > 0 && Index % 4 == 0) { Body.AppendChar(TEXT('-')); }
        Body.AppendChar(RoomCodeAlphabet[(Mixed >> (5 * (Digits - 1 - Index))) & 31]);
    }
    OutCode = TEXT("FG-") + Body;
    return true;
}

bool LDRoomCode::LooksLikeCode(const FString& Typed)
{
    return Typed.TrimStartAndEnd().StartsWith(TEXT("FG-"), ESearchCase::IgnoreCase);
}

bool LDRoomCode::Decode(const FString& Code, FString& OutEndpoint, FString& OutError)
{
    using namespace LDRoomCodeDetail;
    OutEndpoint.Reset();
    OutError.Reset();
    FString Compact = Code.TrimStartAndEnd().ToUpper();
    Compact.ReplaceInline(TEXT(" "), TEXT(""));
    Compact.ReplaceInline(TEXT("-"), TEXT(""));
    if (!Compact.StartsWith(TEXT("FG")))
    {
        OutError = TEXT("房间口令要以 FG- 开头，例如 FG-XXXX-XXXX。");
        return false;
    }
    Compact.RightChopInline(2);
    if (Compact.Len() != RoomCodeShortDigits && Compact.Len() != RoomCodeLongDigits)
    {
        OutError = TEXT("房间口令长度不对：应为 FG-XXXX-XXXX 或 FG-XXXX-XXXX-XXXX。");
        return false;
    }
    uint64 Mixed = 0;
    for (TCHAR Digit : Compact)
    {
        // Read-aloud look-alikes: O is zero, I and L are one.
        if (Digit == TEXT('O')) { Digit = TEXT('0'); }
        else if (Digit == TEXT('I') || Digit == TEXT('L')) { Digit = TEXT('1'); }
        int32 Value = INDEX_NONE;
        for (int32 Index = 0; Index < 32; ++Index) { if (RoomCodeAlphabet[Index] == Digit) { Value = Index; break; } }
        if (Value == INDEX_NONE)
        {
            OutError = FString::Printf(TEXT("房间口令里有无效字符“%c”，请对照房主发来的口令。"), Digit);
            return false;
        }
        Mixed = (Mixed << 5) | uint64(Value);
    }
    const bool bShort = Compact.Len() == RoomCodeShortDigits;
    const uint64 Payload = RoomCodeUnmix(Mixed, bShort ? RoomCodeShortKey : RoomCodeLongKey, Compact.Len() * 5);
    const uint32 Address = uint32(bShort ? Payload >> 8 : Payload >> 28);
    const int32 Port = bShort ? DefaultPort : int32((Payload >> 12) & 0xFFFFu);
    const bool bChecked = bShort ? (Payload & 0xFFu) == (RoomCodeCheck('S', Address, Port) & 0xFFu)
        : (Payload & 0xFFFu) == (RoomCodeCheck('L', Address, Port) & 0xFFFu);
    if (!bChecked || Address == 0 || Port < 1)
    {
        OutError = TEXT("房间口令校验失败：可能抄错了一位，请让房主重新复制。");
        return false;
    }
    OutEndpoint = FString::Printf(TEXT("%u.%u.%u.%u:%d"), Address >> 24, (Address >> 16) & 255u, (Address >> 8) & 255u, Address & 255u, Port);
    return true;
}

FString LDRoomCode::MaskEndpoint(const FString& Endpoint)
{
    FString Host, PortText;
    if (Endpoint.Split(TEXT(":"), &Host, &PortText, ESearchCase::CaseSensitive, ESearchDir::FromEnd) && !PortText.IsEmpty() && PortText.IsNumeric())
    {
        return TEXT("***.***.***.***:") + PortText;
    }
    return TEXT("***.***.***.***");
}