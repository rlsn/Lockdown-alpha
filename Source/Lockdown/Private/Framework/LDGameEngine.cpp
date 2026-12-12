#include "Framework/LDGameEngine.h"
#include "Core/LDLog.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Engine/GameViewportClient.h"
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
    constexpr float MenuFps = 60.f;
    constexpr float UnfocusedFps = 30.f;
}

float ULDGameEngine::GetMaxTickRate(float DeltaTime, bool bAllowFrameRateSmoothing) const
{
    const float Base = Super::GetMaxTickRate(DeltaTime, bAllowFrameRateSmoothing);
    static const bool bHandsOff = IsRunningDedicatedServer() || FApp::IsUnattended()
        || FParse::Param(FCommandLine::Get(), TEXT("RenderOffScreen"));
    static IConsoleVariable* const MaxFps = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"));
    if (bHandsOff || !MaxFps || (MaxFps->GetFlags() & ECVF_SetByMask) >= ECVF_SetByCommandline) { return Base; }
    const UWorld* World = nullptr;
    for (const FWorldContext& Context : WorldList)
    {
        if (Context.WorldType == EWorldType::Game && Context.World()) { World = Context.World(); break; }
    }
    if (!World) { return Base; }
    float Cap = 0.f;
    const auto* Local = Cast<ALDPlayerController>(World->GetFirstPlayerController());
    if (Local && Local->IsLocalController())
    {
        const auto* Public = World->GetGameState<ALDGameState>();
        const bool bMatchPage = Public && Public->PublicMatch.Generation
            && (Public->PublicMatch.Phase == ELDMatchPhase::Lobby || Public->PublicMatch.Phase == ELDMatchPhase::Results);
        if (Local->IsFrontend() || bMatchPage) { Cap = LDFrameCapDetail::MenuFps; }
    }
    bool bUnfocused = FSlateApplication::IsInitialized() && !FSlateApplication::Get().IsActive();
    if (!bUnfocused && GameViewport)
    {
        const TSharedPtr<SWindow> Window = GameViewport->GetWindow();
        bUnfocused = Window.IsValid() && Window->IsWindowMinimized();
    }
    const UNetDriver* Net = World->GetNetDriver();
    const bool bServingGuests = World->GetNetMode() == NM_ListenServer && Net && !Net->ClientConnections.IsEmpty();
    if (bUnfocused && !bServingGuests) { Cap = Cap > 0.f ? FMath::Min(Cap, LDFrameCapDetail::UnfocusedFps) : LDFrameCapDetail::UnfocusedFps; }
    if (Cap <= 0.f) { return Base; }
    return Base > 0.f ? FMath::Min(Base, Cap) : Cap;
}
