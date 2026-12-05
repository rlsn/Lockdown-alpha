#include "Framework/LDPlayerController.h"
#include "Development/LDBreakoutPresets.h"
#include "Core/LDLog.h"

#include "Development/LDGrowthDirector.h"
#include "Engine/World.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"
#include "HAL/PlatformProperties.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDDemoEntry.h"
#include "HAL/IConsoleManager.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Navigation/LDNavigationComponent.h"
#include "Character/LDCameraSettings.h"
#include "Region/LDMapRegistry.h"
#include "UI/LDUIRoot.h"
#include "UI/LDHUD.h"
#include "UI/LDDevTestPanel.h"
#include "UI/LDControlsPanel.h"

uint64 ALDPlayerController::SubmitDevTest(ELDDevTestOp Op, int64 Amount, ELDGrowthReason& OutLocalReason, FName Definition,
    uint8 Slot, uint8 Stat, FVector CameraPosition, const FLDResearchBuild& ResearchBuild, FGuid ResearchTarget)
{
    FLDDevTestCommand Command;
    Command.Op = Op;
    Command.Amount = Amount;
    Command.Slot = Slot;
    Command.Stat = Stat;
    Command.CameraPosition = CameraPosition;
    Command.ResearchBuild = ResearchBuild;
    Command.ResearchTarget = ResearchTarget;
    if (!Definition.IsNone() && !FLDDefinitionWire::Encode(Definition, Command.Definition))
    {
        OutLocalReason = ELDGrowthReason::InvalidRequest;
        return 0;
    }
    // The shape is checked before a request id is reserved, so a malformed command consumes nothing.
    Command.RequestId = 1;
    OutLocalReason = LDDevTest::ValidateShape(Command);
    if (OutLocalReason != ELDGrowthReason::None)
    {
        return 0;
    }
    const uint64 RequestId = BeginGrowthRequest(DevTestCursor, OutLocalReason);
    if (RequestId == 0)
    {
        return 0;
    }
    Command.Generation = OwnerState.Match;
    Command.Life = OwnerState.Life;
    Command.RequestId = RequestId;
    ServerDevTestCommand(Command);
    return RequestId;
}

void ALDPlayerController::ServerDevTestCommand_Implementation(const FLDDevTestCommand& Command)
{
    ALDGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ALDGameMode>() : nullptr;
    const FGuid Contender = Mode ? Mode->ContenderId(this) : FGuid();
    if (!Mode || !Mode->Growth || !Contender.IsValid())
    {
        ClientDevTestResult(LDDevTest::Refused(Command, ELDGrowthReason::DataNotReady,
            TEXT("The authority has no growth domain or this connection is not a contender of the current match.")));
        return;
    }
    // The server resolves both the owner and the host from the caller's authenticated connection.
    const bool bRoomHost = Mode->IsVFXTestMode() ? OwnerState.bLobbyHost : IsLocalController();
    ClientDevTestResult(Mode->Growth->QueueDevTest(Contender, Command, bRoomHost));
}

void ALDPlayerController::ClientDevTestResult_Implementation(const FLDDevTestResult& Result)
{
    SettleGrowthRequest(DevTestCursor, Result.Generation, Result.RequestId, Result.bSequenceReserved,
        Result.Status == ELDAdmissionStatus::Final);
    const ELDDevTestOp Op = Result.bHasReceipt ? Result.Receipt.Op : ELDDevTestOp::None;
    const FString& Detail = Result.bHasReceipt ? Result.Receipt.Detail : Result.Detail;
    UE_LOG(LogLDGrowth, Display, TEXT("LD_DEV_TEST_RESULT match=%u request=%llu status=%u op=%s reason=%s detail=%s"),
        Result.Generation, Result.RequestId, uint32(Result.Status), LDDevTest::OpName(Op),
        LDGrowthWire::ReasonName(LDGrowthWire::Reason(Result.Reason)), *Detail);
    if (IsLocalController())
    {
        if (Result.Status == ELDAdmissionStatus::AdmissionRejected)
        {
            PostIntentNotice(FString::Printf(TEXT("测试模式：请求被拒绝（%s）"),
                LDGrowthWire::ReasonName(LDGrowthWire::Reason(Result.Reason))));
        }
        else if (Result.Status == ELDAdmissionStatus::Final && Result.bHasReceipt && Op != ELDDevTestOp::ReadResearch)
        {
            const bool bApplied = Result.Receipt.Header.Outcome == ELDReceiptOutcome::Applied;
            PostIntentNotice(bApplied
                ? FString::Printf(TEXT("测试模式：%s 已生效"), LDDevTest::OpLabel(Op))
                : FString::Printf(TEXT("测试模式：%s 被拒绝（%s）"), LDDevTest::OpLabel(Op),
                    LDGrowthWire::ReasonName(LDGrowthWire::Reason(Result.Receipt.Header.Reason))));
        }
    }
    OnDevTestResult.Broadcast(Result);
    if (Result.RequestId == DevTeleportRequest
        && (Result.Status == ELDAdmissionStatus::Final || Result.Status == ELDAdmissionStatus::AdmissionRejected))
    {
        DevTeleportRequest = 0;
        if (Result.bHasReceipt && Result.Receipt.Header.Outcome == ELDReceiptOutcome::Applied) { EndDevFreeCamera(); }
    }
}

void ALDPlayerController::ServerEnableDevTest_Implementation(uint32 Generation)
{
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    auto* Mode = GetWorld()->GetAuthGameMode<ALDGameMode>();
    if (!Mode || Generation != OwnerState.Match || !Mode->IsGameplayWriteOpen(Mode->GetMatchContext())) { return; }
    // Only the authority's local player can opt an ordinary room into testing. Remote players need an opted-in room.
    if (IsLocalController() && !FPlatformProperties::RequiresCookedData() && !Mode->IsVFXTestMode())
    {
        Mode->EnableRuntimeDevTest();
    }
#endif
}

void ALDPlayerController::EndDevFreeCamera()
{
    if (IsValid(DevFreeCamera)) { DevFreeCamera->Destroy(); }
    DevFreeCamera = nullptr;
    DevTeleportRequest = 0;
    UpdateLocalViewTarget();
    ReleaseLocalInput();
}

bool ALDPlayerController::IsDevFreeCameraActive() const { return IsValid(DevFreeCamera.Get()); }

void ALDPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
    if (IsValid(DevFreeCamera)) { DevFreeCamera->Destroy(); }
    DevFreeCamera = nullptr;
    if (RootUI) { RootUI->RemoveFromParent(); }
    if (HUDUI) { HUDUI->RemoveFromParent(); }
    if (ControlsUI) { ControlsUI->RemoveFromParent(); }
    Super::EndPlay(Reason);
}

void ALDPlayerController::ToggleDevFreeCamera()
{
#if WITH_DEV_AUTOMATION_TESTS
    const auto* State = GetWorld()->GetGameState<ALDGameState>();
    if (!State || !State->DemoLobby.DevTestSession || !IsWorldLifeValid() || DevTeleportRequest) { return; }
    if (IsValid(DevFreeCamera))
    {
        ELDGrowthReason Reason;
        // Submit may settle synchronously on a listen host, so latch before making the RPC.
        DevTeleportRequest = DevTestCursor.Generation == OwnerState.Match ? DevTestCursor.Next : 1;
        const uint64 Sent = SubmitDevTest(ELDDevTestOp::TeleportToCamera, 0, Reason, NAME_None, 0, 0,
            DevFreeCamera->GetActorLocation());
        if (!Sent) { DevTeleportRequest = 0; PostIntentNotice(TEXT("传送请求未发送，请稍后重试")); }
        return;
    }
    StopCombatAndOrders();
    DevFreeCamera = GetWorld()->SpawnActor<ACameraActor>();
    if (!DevFreeCamera) { PostIntentNotice(TEXT("无法创建自由镜头")); return; }
    DevFreeCamera->SetActorLocationAndRotation(PlayerCameraManager->GetCameraLocation(), PlayerCameraManager->GetCameraRotation());
    DevFreeCamera->GetCameraComponent()->FieldOfView = PlayerCameraManager->GetFOVAngle();
    DevCameraGroundZ.Reset();
    DevCameraMatch = OwnerState.Match;
    DevCameraLife = OwnerState.Life;
    CancelArmedCombat();
    QueuedCombat = {};
    SetViewTarget(DevFreeCamera);
#endif
}

void ALDPlayerController::TickDevTestInput(float Delta)
{
    if (!GetLocalPlayer() || IsFrontend()) { return; }
    const bool Control = IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
    const bool Chord = IsInputKeyDown(EKeys::Enter) && Control;
    if (Chord && !bDevMenuChordDown) { ToggleDevTestMenu(); }
    bDevMenuChordDown = Chord;
    // Ctrl+R repeats the open test menu's last action (its own command path, so the authority still decides).
    const bool Repeat = IsInputKeyDown(EKeys::R) && Control;
    if (Repeat && !bDevRepeatChordDown && HUDUI && HUDUI->DevTestPanel && HUDUI->DevTestPanel->IsPanelOpen())
    {
        HUDUI->DevTestPanel->RepeatLast();
    }
    bDevRepeatChordDown = Repeat;
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    const auto* State = GetWorld()->GetGameState<ALDGameState>();
    if (bDevMenuPending && State && State->DemoLobby.DevTestSession && RootUI)
    {
        bDevMenuPending = false;
        RootUI->ToggleMainPanel(ELDUIMainPanel::DevTest);
    }
    if (ALDVFXTestGameMode::IsTestWorld(GetWorld())) { return; }
    const bool Teleport = IsInputKeyDown(EKeys::T);
    if (Teleport && !bDevTeleportKeyDown && !IsWorldInputCaptured() && !bControlsSuppressed) { ToggleDevFreeCamera(); }
    bDevTeleportKeyDown = Teleport;
    if (!IsValid(DevFreeCamera)) { return; }
    if (OwnerState.Match != DevCameraMatch || OwnerState.Life != DevCameraLife || !IsWorldLifeValid())
    { EndDevFreeCamera(); return; }
    if (IsWorldInputCaptured() || bControlsSuppressed || DevTeleportRequest) { return; }
    const auto Axis = [this](FKey Positive, FKey Negative) { return float(IsInputKeyDown(Positive)) - float(IsInputKeyDown(Negative)); };
    FRotator Rotation = DevFreeCamera->GetActorRotation();
    if (IsInputKeyDown(EKeys::RightMouseButton))
    {
        float X = 0, Y = 0;
        GetInputMouseDelta(X, Y);
        Rotation.Yaw += X;
        Rotation.Pitch = FMath::Clamp(Rotation.Pitch + Y, -89.f, 89.f);
        DevFreeCamera->SetActorRotation(Rotation);
    }
    const FRotationMatrix PanAxes(FRotator(0., Rotation.Yaw, 0.));
    const FVector Move = PanAxes.GetUnitAxis(EAxis::X) * Axis(EKeys::W, EKeys::S)
        + PanAxes.GetUnitAxis(EAxis::Y) * Axis(EKeys::D, EKeys::A)
        + FVector::UpVector * Axis(EKeys::E, EKeys::Q);
    const FVector Previous = DevFreeCamera->GetActorLocation();
    FVector Next = Previous + Move.GetClampedToMaxSize(1) * LDCamera::PanDelta(Delta)
        * (IsInputKeyDown(EKeys::LeftShift) ? 6000.f : 1500.f);
    const auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    FVector Ground;
    if (!DevCameraGroundZ && Registry && Registry->ResolveWalkableGround(FVector2D(Previous), Ground, nullptr, false))
    {
        DevCameraGroundZ = Ground.Z;
    }
    if (Registry && Registry->ResolveWalkableGround(FVector2D(Next), Ground, nullptr, false))
    {
        const double LastGround = DevCameraGroundZ.Get(Ground.Z);
        const double SmoothedGround = LDCamera::TrackGroundHeight(LastGround, Ground.Z, Delta);
        Next.Z += SmoothedGround - LastGround;
        DevCameraGroundZ = SmoothedGround;
    }
    DevFreeCamera->SetActorLocation(Next);
#endif
}

bool ALDPlayerController::ToggleDevTestMenu()
{
    if (IsFrontend() || !RootUI || !OwnerState.Match) { return false; }
    const auto* State = GetWorld()->GetGameState<ALDGameState>();
    if (State && State->DemoLobby.DevTestSession)
    {
        bDevMenuChordDown = true;
        RootUI->ToggleMainPanel(ELDUIMainPanel::DevTest);
        return true;
    }
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    if (!FPlatformProperties::RequiresCookedData())
    {
        bDevMenuChordDown = true;
        if (HasAuthority()) { bDevMenuPending = true; ServerEnableDevTest(OwnerState.Match); }
        else { PostIntentNotice(TEXT("请房主先按 Ctrl+回车开启测试模式")); }
        return true;
    }
#endif
    return false;
}

#if WITH_DEV_AUTOMATION_TESTS
// ---- DEV console commands: thin senders over SubmitDevTest; the authority decides every result ----
namespace
{
ALDPlayerController* DevTestLocalController(UWorld* World)
{
    if (!World)
    {
        return nullptr;
    }
    for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
    {
        ALDPlayerController* Controller = Cast<ALDPlayerController>(It->Get());
        if (Controller && Controller->IsLocalController())
        {
            return Controller;
        }
    }
    return nullptr;
}

bool DevTestParseAmount(const TArray<FString>& Args, int64& Out, FOutputDevice& Ar, const TCHAR* Usage)
{
    if (Args.Num() != 1 || !LDDevTest::ParseAmount(Args[0], Out))
    {
        Ar.Logf(TEXT("LD_DEV_TEST_REFUSED usage: %s"), Usage);
        return false;
    }
    return true;
}

void DevTestSend(UWorld* World, ELDDevTestOp Op, int64 Amount, FOutputDevice& Ar, FName Definition = NAME_None, uint8 Slot = 0,
    uint8 Stat = 0)
{
    ALDPlayerController* Controller = DevTestLocalController(World);
    if (!Controller)
    {
        Ar.Log(TEXT("LD_DEV_TEST_REFUSED this world has no local Lockdown player controller."));
        return;
    }
    ELDGrowthReason Reason = ELDGrowthReason::None;
    const uint64 RequestId = Controller->SubmitDevTest(Op, Amount, Reason, Definition, Slot, Stat);
    if (RequestId == 0)
    {
        Ar.Logf(TEXT("LD_DEV_TEST_REFUSED %s was not sent: %s"), LDDevTest::OpName(Op), LDGrowthWire::ReasonName(Reason));
        return;
    }
    Ar.Logf(TEXT("LD_DEV_TEST_SENT %s amount=%lld definition=%s slot=%u stat=%u request=%llu; the result follows as LD_DEV_TEST_RESULT."),
        LDDevTest::OpName(Op), Amount, *Definition.ToString(), uint32(Slot), uint32(Stat), RequestId);
}


// The approved runtime catalog this process loaded; the authority validates every command against its own copy.
TSharedPtr<const FLDDemoContentSnapshot> DevTestCatalog(FOutputDevice& Ar)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    FString Error;
    if (!LDDemoEntry::LoadRuntimeContent(Catalog, Error) || !Catalog)
    {
        Ar.Logf(TEXT("LD_DEV_TEST_REFUSED the approved Demo catalog is unavailable: %s"), *Error);
        return nullptr;
    }
    return Catalog;
}

FString DevTestDisplayName(const FLDDemoContentDefinitions& Definitions, const FString& Id)
{
    const FLDDemoDisplayDefinition* Display = Definitions.Display.FindByPredicate(
        [&Id](const FLDDemoDisplayDefinition& Row) { return Row.Id == Id; });
    return Display ? Display->NameText : FString(TEXT("(no display name)"));
}

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestXP(
    TEXT("ld.Dev.XP"),
    TEXT("DEV test session: grant <amount> XP to your own contender (levels and opportunities as from a reward)."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            int64 Amount = 0;
            if (DevTestParseAmount(Args, Amount, Ar, TEXT("ld.Dev.XP <positive amount>")))
            {
                DevTestSend(World, ELDDevTestOp::GrantExperience, Amount, Ar);
            }
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestList(
    TEXT("ld.Dev.List"),
    TEXT("DEV test session: list every crafted delivery and stat id of the approved runtime catalog."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            const TSharedPtr<const FLDDemoContentSnapshot> Catalog = DevTestCatalog(Ar);
            if (!Catalog)
            {
                return;
            }
            const FLDDemoContentDefinitions& Definitions = Catalog->Get();
            Ar.Log(TEXT("LD_DEV_TEST_LIST allocate with ld.Dev.Points <stat> <amount>"));
            for (const FLDDemoAbilityDefinition& Ability : Definitions.Abilities)
            {
                Ar.Logf(TEXT("  active %s %s"), *Ability.Id, *DevTestDisplayName(Definitions, Ability.Id));
            }
            for (const FLDDemoStatDefinition* Stat : Definitions.StatsInDesignOrder())
            {
                Ar.Logf(TEXT("  stat   %s %s"), *Stat->Id, *DevTestDisplayName(Definitions, Stat->Id));
            }
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestPoints(
    TEXT("ld.Dev.Points"),
    TEXT("DEV test session: allocate <amount> of your unspent points to the stat <id>, without the build safe window."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            int64 Amount = 0;
            if (Args.Num() != 2 || !LDDevTest::ParseAmount(Args[1], Amount))
            {
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.Points <stat id> <positive amount>"));
                return;
            }
            DevTestSend(World, ELDDevTestOp::AllocatePoints, Amount, Ar, FName(*Args[0].TrimStartAndEnd()));
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestCard(
    TEXT("ld.Dev.Card"),
    TEXT("DEV test session: put <count> copies (default 1, at most 20) of the build or passive card <id> into your library; "
        "install them on the build page (it opens in a rest or while dead). ld.Dev.Cards lists the ids."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            int64 Count = 1;
            if (Args.IsEmpty() || Args.Num() > 2 || (Args.Num() == 2 && !LDDevTest::ParseAmount(Args[1], Count)))
            {
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.Card <card id> [count 1..20]"));
                return;
            }
            DevTestSend(World, ELDDevTestOp::GrantCard, Count, Ar, FName(*Args[0].TrimStartAndEnd()));
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestCards(
    TEXT("ld.Dev.Cards"),
    TEXT("DEV test session: list every build and passive card id with its display name; an optional filter matches either."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            const TSharedPtr<const FLDDemoContentSnapshot> Catalog = DevTestCatalog(Ar);
            if (!Catalog)
            {
                return;
            }
            const FLDDemoContentDefinitions& Definitions = Catalog->Get();
            const FString Filter = Args.IsEmpty() ? FString() : Args[0].TrimStartAndEnd();
            for (const FLDDemoCardDefinition& Card : Definitions.Cards)
            {
                const FString Name = DevTestDisplayName(Definitions, Card.Id);
                if (Filter.IsEmpty() || Card.Id.Contains(Filter) || Name.Contains(Filter))
                {
                    Ar.Logf(TEXT("  card %s %s"), *Card.Id, *Name);
                }
            }
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestAttr(
    TEXT("ld.Dev.Attr"),
    TEXT("DEV test session: set your DEV attribute term <MaxHP|AD|AP|Resist|Haste|Range|AttackSpeed|MoveSpeed|Crit> "
        "<value> on top of your build (points, cm or percent; 0 removes it). A final value outside its bound is refused."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            const LDDevTest::FStatField* Stat = nullptr;
            if (Args.Num() == 2)
            {
                for (const LDDevTest::FStatField& Row : LDDevTest::StatFields())
                {
                    if (Args[0].TrimStartAndEnd().Equals(Row.ConsoleName, ESearchCase::IgnoreCase))
                    {
                        Stat = &Row;
                    }
                }
            }
            int64 Amount = 0;
            if (!Stat || !LDDevTest::ParseScaled(Args[1], Stat->Decimals, Amount))
            {
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.Attr <stat> <value>, value >= 0 with at most two decimals (Range: whole cm):"));
                for (const LDDevTest::FStatField& Row : LDDevTest::StatFields())
                {
                    Ar.Logf(TEXT("  %-11s %s"), Row.ConsoleName, Row.Unit);
                }
                return;
            }
            DevTestSend(World, ELDDevTestOp::SetAttribute, Amount, Ar, NAME_None, 0, Stat->Stat);
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestClearAttr(
    TEXT("ld.Dev.ClearAttr"),
    TEXT("DEV test session: remove every DEV attribute term of yours; your build itself stays."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            if (!Args.IsEmpty())
            {
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.ClearAttr (no arguments)"));
                return;
            }
            DevTestSend(World, ELDDevTestOp::ClearAttributes, 0, Ar);
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestBreakout(
    TEXT("ld.Dev.Breakout"),
    TEXT("DEV test session: reset yourself and apply one P2 breakout sample (spec 7.6): ld.Dev.Breakout <sample id>; "
        "without an id it lists the samples."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            if (Args.Num() != 1)
            {
                for (const FLDBreakoutPreset& Preset : LDBreakoutPresets::All())
                {
                    Ar.Logf(TEXT("LD_DEV_TEST_LIST breakout %s %s"), Preset.Id, Preset.Label);
                }
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.Breakout <sample id>"));
                return;
            }
            DevTestSend(World, ELDDevTestOp::ApplyBreakoutPreset, 0, Ar, FName(*Args[0].TrimStartAndEnd()));
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestGround(
    TEXT("ld.Dev.Ground"),
    TEXT("DEV test session: one ownerless ground state at your foot: ld.Dev.Ground <1 puddle | 2 ice | 3 fire | 4 miasma | 5 field>."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            int64 Kind = 0;
            if (Args.Num() != 1 || !LDDevTest::ParseAmount(Args[0], Kind) || Kind < 1 || Kind > 5)
            {
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.Ground <1..5>"));
                return;
            }
            DevTestSend(World, ELDDevTestOp::SpawnGroundState, Kind, Ar);
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestReset(
    TEXT("ld.Dev.Reset"),
    TEXT("DEV test session: put yourself back to the match start: level 1, no XP, actives, blueprints, allocated points or "
        "DEV attributes, a fresh opening offer and every cooldown ready."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            if (!Args.IsEmpty())
            {
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.Reset (no arguments)"));
                return;
            }
            DevTestSend(World, ELDDevTestOp::ResetToMatchStart, 0, Ar);
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestRefreshCamps(
    TEXT("ld.Dev.RefreshCamps"),
    TEXT("DEV test session, Listen Host only: every cleared camp waiting for its refresh respawns at the next boundary."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            if (!Args.IsEmpty())
            {
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.RefreshCamps (no arguments)"));
                return;
            }
            DevTestSend(World, ELDDevTestOp::RefreshCamps, 0, Ar);
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestOpenCapture(
    TEXT("ld.Dev.OpenCapture"),
    TEXT("DEV test session, Listen Host only, development phase: open the capture circle now instead of after the full development time."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            if (!Args.IsEmpty())
            {
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.OpenCapture (no arguments)"));
                return;
            }
            DevTestSend(World, ELDDevTestOp::OpenCapture, 0, Ar);
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestRefill(
    TEXT("ld.Dev.Refill"),
    TEXT("DEV test session: refill your living body's HP to its maximum and its momentum bar to full."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            if (!Args.IsEmpty())
            {
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.Refill (no arguments)"));
                return;
            }
            DevTestSend(World, ELDDevTestOp::RefillResources, 0, Ar);
        }));

FAutoConsoleCommandWithWorldArgsAndOutputDevice GLDDevTestResetCooldowns(
    TEXT("ld.Dev.ResetCooldowns"),
    TEXT("DEV test session: make every Q/W/E and gear cooldown of yours ready now."),
    FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
        [](const TArray<FString>& Args, UWorld* World, FOutputDevice& Ar)
        {
            if (!Args.IsEmpty())
            {
                Ar.Log(TEXT("LD_DEV_TEST_REFUSED usage: ld.Dev.ResetCooldowns (no arguments)"));
                return;
            }
            DevTestSend(World, ELDDevTestOp::ResetCooldowns, 0, Ar);
        }));
}
#endif
