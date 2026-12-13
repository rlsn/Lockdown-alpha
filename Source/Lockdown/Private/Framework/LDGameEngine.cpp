#include "Framework/LDGameEngine.h"
#include "Core/LDLog.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/GameUserSettings.h"
#include "Engine/NetDriver.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Widgets/SWindow.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDDemoEntry.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "Probes/LDDemoEntryProbe.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"

EBrowseReturnVal::Type ULDGameEngine::Browse(FWorldContext& Context, FURL URL, FString& Error)
{
    auto* Instance = Cast<ULDGameInstance>(Context.OwningGameInstance);
#if WITH_DEV_AUTOMATION_TESTS
    ON_SCOPE_EXIT { if (Instance) { LDDemoTests::EndEntryBrowse(*Instance); } };
#endif
    if (URL.IsLocalInternal())
    {
        FString Options;
        for (const FString& Option : URL.Op) { Options += TEXT("?") + Option; }
        FString Rejection;
        if (LDDemoEntry::ValidateSelection(URL.Map, Options, Rejection))
        {
            if (URL.Map == LDDemoEntry::WorldMap
                && (!LDDemoEntry::VerifyRuntimeFiles(Rejection) || !LDDemoEntry::VerifyWorldPackages(Rejection)))
            {
                Error = Rejection;
            }
            else
            {
                UPackage* Package = LoadPackage(nullptr, *URL.Map, LOAD_None);
                const UWorld* World = Package ? UWorld::FindWorldInPackage(Package) : nullptr;
                const AWorldSettings* Settings = World ? World->GetWorldSettings() : nullptr;
                if (!Settings) { Rejection = TEXT("无法加载请求的 Demo 入口世界。"); }
                else if (Settings->DefaultGameMode && Settings->DefaultGameMode != LDDemoEntry::ExpectedGameMode(World))
                { Rejection = TEXT("Demo 世界保存了已退役的 GameMode，必须使用 LDGameMode。"); }
            }
        }
        if (!Rejection.IsEmpty())
        {
            Error = Rejection;
            if (Instance) { Instance->RecordEntryRejectionBeforeWorld(URL.ToString(), Rejection); }
#if WITH_DEV_AUTOMATION_TESTS
            if (Instance) { LDDemoTests::ObserveEntryBeforeWorld(*Instance); }
#endif
            UE_LOG(LogLDMatch, Error, TEXT("LD_DEMO_BROWSE_REJECTED %s"), *Rejection);
            return EBrowseReturnVal::Failure;
        }
    }
    return Super::Browse(Context, URL, Error);
}

namespace LDFrameCapDetail
{
    constexpr float UnfocusedFps = 30.f;

    // Dedicated servers, unattended runs and off-screen renders keep the engine's own frame pacing.
    bool HandsOff()
    {
        static const bool bHandsOff = IsRunningDedicatedServer() || FApp::IsUnattended()
            || FParse::Param(FCommandLine::Get(), TEXT("RenderOffScreen"));
        return bHandsOff;
    }

    // A console variable set from the command line, -ExecCmds or the console belongs to whoever set it.
    bool SetAboveCode(const IConsoleVariable* Variable)
    {
        return !Variable || (Variable->GetFlags() & ECVF_SetByMask) >= ECVF_SetByCommandline;
    }

    const UWorld* FindGameWorld(const TIndirectArray<FWorldContext>& Contexts)
    {
        for (const FWorldContext& Context : Contexts)
        {
            if (Context.WorldType == EWorldType::Game && Context.World()) { return Context.World(); }
        }
        return nullptr;
    }

    // The title page, a lobby or a match's results page is on the local player's screen.
    bool IsMenuPage(const UWorld& World)
    {
        const auto* Local = Cast<ALDPlayerController>(World.GetFirstPlayerController());
        if (!Local || !Local->IsLocalController()) { return false; }
        if (Local->IsFrontend()) { return true; }
        const auto* Public = World.GetGameState<ALDGameState>();
        return Public && Public->PublicMatch.Generation
            && (Public->PublicMatch.Phase == ELDMatchPhase::Lobby || Public->PublicMatch.Phase == ELDMatchPhase::Results);
    }
}

void ULDGameEngine::Tick(float DeltaSeconds, bool bIdleMode)
{
#if PLATFORM_WINDOWS
    if (GameViewport && !LDFrameCapDetail::HandsOff() && FSlateApplication::IsInitialized())
    {
        const UWorld* World = GameViewport->GetWorld();
        // Let Windows move the menu pointer independently of the rendered frame and its VSync.
        const bool bUseSoftwareCursor = !World || !LDFrameCapDetail::IsMenuPage(*World);
        if (GameViewport->GetIsUsingSoftwareCursorWidgets() != bUseSoftwareCursor)
        {
            GameViewport->SetUseSoftwareCursorWidgets(bUseSoftwareCursor);
            FSlateApplication::Get().QueryCursor();
        }
    }
#endif
    SyncMenuVSync();
    Super::Tick(DeltaSeconds, bIdleMode);
}

void ULDGameEngine::SyncMenuVSync()
{
    bMenuVSyncHeld = false;
    static IConsoleVariable* const VSync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"));
    static IConsoleVariable* const MaxFps = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"));
    UGameUserSettings* Settings = GetGameUserSettings();
    // r.VSync above the game-setting priority (a SystemSettings ini, the command line, -ExecCmds, the console) is not the
    // player's to change either: UGameUserSettings leaves it alone too.
    if (LDFrameCapDetail::HandsOff() || !Settings || !VSync || LDFrameCapDetail::SetAboveCode(MaxFps)
        || (VSync->GetFlags() & ECVF_SetByMask) > ECVF_SetByGameSetting) { return; }
    const UWorld* World = LDFrameCapDetail::FindGameWorld(WorldList);
    const bool bMenu = World && LDFrameCapDetail::IsMenuPage(*World);
    const bool bWanted = bMenu || Settings->IsVSyncEnabled();
    // Only the cvar changes, at the priority the player's own setting applies with; bUseVSync (what SaveSettings writes)
    // keeps the player's choice.
    if (VSync->GetBool() != bWanted) { VSync->Set(bWanted ? 1 : 0, ECVF_SetByGameSetting); }
    bMenuVSyncHeld = bWanted && !Settings->IsVSyncEnabled();
}

float ULDGameEngine::GetMaxTickRate(float DeltaTime, bool bAllowFrameRateSmoothing) const
{
    const float Base = Super::GetMaxTickRate(DeltaTime, bAllowFrameRateSmoothing);
    static IConsoleVariable* const MaxFps = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"));
    if (LDFrameCapDetail::HandsOff() || LDFrameCapDetail::SetAboveCode(MaxFps)) { return Base; }
    const UWorld* World = LDFrameCapDetail::FindGameWorld(WorldList);
    if (!World) { return Base; }
    // The title, lobby and results pages are paced by vsync (SyncMenuVSync), not by a numeric cap: a 60 fps cap without
    // vsync alternates 16.7/30 ms frames on a 59.94 Hz display.
    bool bUnfocused = FSlateApplication::IsInitialized() && !FSlateApplication::Get().IsActive();
    if (!bUnfocused && GameViewport)
    {
        const TSharedPtr<SWindow> Window = GameViewport->GetWindow();
        bUnfocused = Window.IsValid() && Window->IsWindowMinimized();
    }
    const UNetDriver* Net = World->GetNetDriver();
    const bool bServingGuests = World->GetNetMode() == NM_ListenServer && Net && !Net->ClientConnections.IsEmpty();
    if (!bUnfocused || bServingGuests) { return Base; }
    return Base > 0.f ? FMath::Min(Base, LDFrameCapDetail::UnfocusedFps) : LDFrameCapDetail::UnfocusedFps;
}
