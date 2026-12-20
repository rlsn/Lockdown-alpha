#include "Probes/LDDemoPerfBudgetProbe.h"
#include "Probes/LDProbeReport.h"
#include "Vision/LDWorldViewRelay.h"
#include "Core/LDLog.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Art/LDArtCatalog.h"
#include "Art/LDArtSubsystem.h"
#include "AudioDeviceHandle.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Character/LDCameraSettings.h"
#include "Character/LDCharacter.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDImpactFx.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Ticker.h"
#include "Development/LDDemoContentIds.h"
#include "Dom/JsonObject.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDPlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RenderTimer.h"
#include "Scalability.h"
#include "Serialization/JsonSerializer.h"
#include "ShaderCompiler.h"
#include "UnrealClient.h"
#include "World/LDCampDirector.h"
#include "World/LDCampMember.h"

namespace
{
    // Frame budgets approved for this machine (docs/demo/CONTENT_AND_BALANCE.md, 性能预算): the low preset holds
    // 120 FPS and the high preset 60 FPS with a full crowd on screen.
    struct FPerfTier { const TCHAR* Name; int32 Level; double BudgetMs; };
    const FPerfTier PerfTiers[] = { {TEXT("low"), 0, 1000. / 120.}, {TEXT("high"), 2, 1000. / 60.} };
    // Open floor south of the flagpole that the art capture also frames.
    const FVector PerfFocus(0., -1100., 0.);
    constexpr double PrimerSeconds = 4., WarmSeconds = 3., SampleSeconds = 6.;
    // The most opponent AI a room takes (FLDSessionCommand::SetAICount).
    constexpr uint8 MatchAI = uint8(LDMatchLifecycle::MaxOpponents);
    // P3-F real-load pacing (-LDDemoPerfBudgetPacing): no frame-time budget is approved for a phase transition's worst frame
    // or for a crowded fight's tail, so these are proposals (three and two frames of the high preset's 60 FPS budget) that
    // the report states and never gates until the PO approves numbers (docs/systems/VERIFICATION.md).
    constexpr double PacingProposedTransitionMaxMs = 3. * 1000. / 60.;
    constexpr double PacingProposedBarrageP99Ms = 2. * 1000. / 60.;
    // The final barrage: a frame counts while at least PacingBarrageContenders living contenders stand within
    // PacingBarrageRadiusCm of the Host; PacingBarrageFrames of them close the window, PacingBarrageMinFrames make it valid.
    constexpr int32 PacingBarrageContenders = 6;
    constexpr double PacingBarrageRadiusCm = 1500.;
    constexpr int32 PacingBarrageFrames = 600, PacingBarrageMinFrames = 300;
    constexpr double PacingStepSeconds = 60., PacingBarrageSeconds = 120., PacingSettleSeconds = 3., PacingTailSeconds = 3.;

    struct FPerfBody
    {
        TWeakObjectPtr<AActor> Actor;
        TWeakObjectPtr<ULDHumanoidVisualComponent> Visual;
        FVector Centre = FVector::ZeroVector;
        double Phase = 0.;
        bool bRuns = false;
    };

    struct FPerfSample { double FrameMs, GameMs, RenderMs, RhiMs, GpuMs; };

    struct FPerfBudgetProbe
    {
        TWeakObjectPtr<UWorld> World;
        TWeakObjectPtr<ALDPlayerController> Controller;
        TWeakObjectPtr<ACameraActor> Camera;
        FString Directory;
        TArray<FPerfBody> Bodies;
        // Spec §17: the crowd scene also carries the full public load of ground states (GROUND.MaxTotal footprints, every
        // kind and shape, each with its owner outline), drawn by the same client proxies a match uses.
        TArray<TWeakObjectPtr<ALDObservedGroundProxy>> Grounds;
        // Their states and the clock of the last publication (renewed before they run out, as a live view would).
        TArray<FLDObservedGroundState> GroundStates;
        double GroundsAppliedAt = 0.;
        TArray<TSharedPtr<FJsonValue>> Windows, Checks, Primers;
        TArray<FPerfSample> Samples;
        double StartedAt = FPlatformTime::Seconds(), PhaseAt = 0., Clock = 0., SentAt = 0.;
        FVector Focus = PerfFocus;
        uint32 StartedGeneration = 0;
        // Match mode: the Host plays a real match against the AI under its own game camera; the crowd joins around it.
        bool bMatch = false;
        // P3-F pacing mode (a match, real audio): the R1 entry and exit transitions and the final's barrage, measured on the
        // high preset through the ordinary timeline (DEV skips shorten only the waits in between).
        bool bPacing = false;
        int32 PacingStep = 0;
        double PacingStepAt = 0., PacingMarkAt = -1., NextTeleportAt = 0.;
        const TCHAR* PacingName = nullptr;
        TArray<double> PacingFrames, BarrageFrames;
        int32 PacingCompileFrames = 0, PacingMostNear = 0;
        TArray<TSharedPtr<FJsonValue>> PacingWindows;
        // Windows run per tier: the empty field, then the crowd.
        int32 Stage = 0, Window = 0, PrimerFrames = 0;
        bool Failed = false, BudgetFailed = false;

        bool Check(bool Passed, const FString& Name)
        {
            LDProbeReport::AddCheck(Checks, Name, Passed);
            Failed |= !Passed;
            if (!Passed) { UE_LOG(LogLDTest, Error, TEXT("LD_PERF_BUDGET_CHECK_FAILED %s"), *Name); }
            return Passed;
        }

        bool Finish(const FString& Error = FString())
        {
            if (!Error.IsEmpty()) { Check(false, Error); }
            if (auto* Local = Controller.Get()) { Local->SetDevArtCaptureCamera(nullptr); }
            auto Report = MakeShared<FJsonObject>();
            Report->SetBoolField(TEXT("passed"), !Failed);
            Report->SetBoolField(TEXT("budget_passed"), !Failed && !BudgetFailed);
            Report->SetStringField(TEXT("scope"), bPacing
                ? TEXT("DEV real-load pacing fixture in a real Demo match on the Listen Host against the most AI a room takes, with real audio, on the high preset: the R1 rest entry and exit transitions (their worst frame) and the final field's barrage of at least six contenders (its 99th percentile frame). Reports proposed thresholds only; measures this machine only.")
                : bMatch
                ? TEXT("DEV frame budget fixture in a real Demo match on the Listen Host against three AI: the game camera, uncapped, with the match alone and a crowd of real presented bodies at the low and high presets. Measures this machine only; not a gameplay, network or minimum-spec acceptance.")
                : TEXT("DEV frame budget fixture in the Demo map Lobby on the Listen Host: the game camera over open floor, uncapped, with the empty field and a crowd of real presented bodies at the low and high presets. Measures this machine only; not a gameplay, network or minimum-spec acceptance."));
            Report->SetStringField(TEXT("rhi"), GDynamicRHI ? FString(GDynamicRHI->GetName()) : FString());
            Report->SetStringField(TEXT("adapter"), GRHIAdapterName);
            Report->SetNumberField(TEXT("width"), GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport ? GEngine->GameViewport->Viewport->GetSizeXY().X : 0);
            Report->SetNumberField(TEXT("height"), GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport ? GEngine->GameViewport->Viewport->GetSizeXY().Y : 0);
            Report->SetStringField(TEXT("mode"), bPacing ? TEXT("pacing") : bMatch ? TEXT("match") : TEXT("lobby"));
            Report->SetBoolField(TEXT("audio"), !FParse::Param(FCommandLine::Get(), TEXT("nosound")));
            Report->SetNumberField(TEXT("bodies"), Bodies.Num());
            Report->SetArrayField(TEXT("primers"), Primers);
            Report->SetArrayField(TEXT("windows"), Windows);
            Report->SetArrayField(TEXT("pacing"), PacingWindows);
            Report->SetArrayField(TEXT("checks"), Checks);
            const FString Path = Directory / TEXT("PerfBudget.json");
            const bool Written = LDProbeReport::Publish(Report, Path);
            UE_LOG(LogLDTest, Display, TEXT("LD_DEMO_PERF_BUDGET passed=%d budget_passed=%d report=%s"), !Failed && Written, !Failed && !BudgetFailed, *Path);
            FPlatformMisc::RequestExitWithStatus(false, !Failed && Written ? 0 : 1);
            return false;
        }

        void Spawn(UWorld& Target, uint8 Seat, uint8 Creature, const FVector& Centre, bool bRuns)
        {
            FActorSpawnParameters Params;
            Params.ObjectFlags |= RF_Transient;
            Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            AActor* Actor = Target.SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
            if (!Actor) { return; }
            auto* Visual = NewObject<ULDHumanoidVisualComponent>(Actor, TEXT("PerfBody"));
            Actor->SetRootComponent(Visual);
            Visual->RegisterComponent();
            if (Creature) { Visual->ApplyMonsterLook(Creature); }
            else { Visual->ApplyPalette(Seat); }
            const float HalfHeight = GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
            FPerfBody& Body = Bodies.AddDefaulted_GetRef();
            Body.Actor = Actor;
            Body.Visual = Visual;
            Body.Centre = Centre + FVector(0., 0., HalfHeight);
            Body.Phase = Bodies.Num() * 0.7;
            Body.bRuns = bRuns;
            Actor->SetActorLocationAndRotation(Body.Centre, FRotator(0., 135., 0.));
        }

        bool Setup(UWorld& Target)
        {
            const FLDArtResolved* Art = ULDArtSubsystem::Get(&Target);
            if (!Check(Art != nullptr, TEXT("The art catalog resolved at startup"))) { return false; }
            // Every contender seat and every camp tier, so each worn part and garment is drawn (the Dean wears the cloth cape).
            const uint8 Tiers[] = { uint8(ELDDemoMonsterId::MonsterScavenger), uint8(ELDDemoMonsterId::MonsterGuardian),
                uint8(ELDDemoMonsterId::MonsterDean), uint8(ELDDemoMonsterId::MonsterAdvisor) };
            const FVector Across(UE_INV_SQRT_2, UE_INV_SQRT_2, 0.), Down(UE_INV_SQRT_2, -UE_INV_SQRT_2, 0.);
            int32 Index = 0;
            for (uint8 Seat = 0; Seat < LDArt::SeatCount; ++Seat, ++Index)
            {
                Spawn(Target, Seat, 0, Focus + Across * ((Index % 5 - 2) * 260.) + Down * ((Index / 5) * 300. - 150.), Index % 2 == 0);
            }
            for (const uint8 Tier : Tiers)
            {
                Spawn(Target, 0, Tier, Focus + Across * ((Index % 5 - 2) * 260.) + Down * ((Index / 5) * 300. - 150.), Index % 2 == 0);
                ++Index;
            }
            if (!Check(Bodies.Num() == LDArt::SeatCount + UE_ARRAY_COUNT(Tiers), FString::Printf(TEXT("Spawned %d presented bodies"), Bodies.Num()))) { return false; }
            for (int32 Ground = 0; Ground < LDObservation::MaxGroundStates; ++Ground)
            {
                FLDObservedGroundState State;
                State.Id = uint8(Ground + 1);
                State.Kind = uint8(1 + Ground % 6);
                State.Shape = static_cast<ELDObservedGroundShape>(Ground % 3);
                State.OwnerSeat = uint8(Ground % LDObservation::MaxPresentations);
                State.CentreCm = Focus + Across * ((Ground % 8 - 3.5) * 220.) + Down * ((Ground / 8) * 220. - 440.);
                State.RadiusCm = 180.f;
                State.ExtentCm = State.Shape == ELDObservedGroundShape::Band ? 200.f : State.Shape == ELDObservedGroundShape::Sector ? 60.f : 0.f;
                State.Heading = uint8(Ground * 37);
                State.TotalMs = 6000;
                State.RemainingMs = 3000;
                FActorSpawnParameters Params;
                Params.ObjectFlags |= RF_Transient;
                ALDObservedGroundProxy* Proxy = Target.SpawnActor<ALDObservedGroundProxy>(ALDObservedGroundProxy::StaticClass(),
                    FTransform(State.CentreCm), Params);
                if (!Proxy) { continue; }
                Proxy->Apply(State, Clock);
                Grounds.Add(Proxy);
                GroundStates.Add(State);
            }
            if (!Check(Grounds.Num() == LDObservation::MaxGroundStates, FString::Printf(TEXT("Spawned %d ground states"), Grounds.Num()))) { return false; }
            auto* Local = Cast<ALDPlayerController>(Target.GetFirstPlayerController());
            if (!Check(Local != nullptr, TEXT("Budget fixture has a local Lockdown controller"))) { return false; }
            Controller = Local;
            Uncap(Target);
            if (bMatch) { return true; }
            FActorSpawnParameters Params;
            Params.ObjectFlags |= RF_Transient;
            ACameraActor* View = Target.SpawnActor<ACameraActor>(Params);
            if (!Check(View != nullptr, TEXT("Budget camera spawned"))) { return false; }
            const UCameraComponent* Game = GetDefault<ALDCharacter>()->Camera;
            View->GetCameraComponent()->SetFieldOfView(Game->FieldOfView);
            View->GetCameraComponent()->PostProcessSettings = Game->PostProcessSettings;
            View->GetCameraComponent()->PostProcessBlendWeight = 1.f;
            View->GetCameraComponent()->bConstrainAspectRatio = false;
            View->SetActorTransform(ALDCharacter::DefaultArmCameraPose(Focus, LDCamera::DefaultArmLength));
            Camera = View;
            Local->SetDevArtCaptureCamera(View);
            Local->SetViewTarget(View);
            return true;
        }

        // Uncapped: the frame time is the work, not the display or a configured limit.
        static void Uncap(UWorld& Target)
        {
            GEngine->bSmoothFrameRate = false;
            GEngine->bUseFixedFrameRate = false;
            for (const TCHAR* Command : { TEXT("r.VSync 0"), TEXT("t.MaxFPS 0") }) { GEngine->Exec(&Target, Command); }
        }

        // Drives the normal lobby as the only human: the most AI the room takes, ready, start; done once the Host's own
        // body stands in the Development phase. Each command is resent at most once a second until the room shows it.
        bool JoinMatch(UWorld& Target, double Now)
        {
            auto* Local = Cast<ALDPlayerController>(Target.GetFirstPlayerController());
            const auto* Public = Target.GetGameState<ALDGameState>();
            if (!Local || !Public || !Local->IsLocalController() || !Public->DemoLobby.Generation) { return false; }
            if (Target.GetNetMode() != NM_ListenServer) { Finish(TEXT("Match mode runs on a Listen Host")); return false; }
            const FLDLobbyView& Lobby = Public->DemoLobby;
            const FLDPublicMatchView& View = Public->PublicMatch;
            const bool bResend = Now - SentAt > 1.;
            if (!StartedGeneration)
            {
                if (Lobby.Phase != ELDMatchPhase::Lobby) { return false; }
                if (Lobby.AICount != MatchAI) { if (bResend) { Local->SetDemoAICount(MatchAI); SentAt = Now; } return false; }
                const FLDLobbyMember* Self = Lobby.Members.FindByPredicate([Local](const FLDLobbyMember& Row) { return Row.ContenderId == Local->OwnerState.ContenderId; });
                if (!Self || !Self->Ready) { if (bResend) { Local->SetDemoReady(true); SentAt = Now; } return false; }
                if (!Lobby.CanStart) { Finish(TEXT("The ready room cannot start: ") + Lobby.StartBlocker); return false; }
                StartedGeneration = Lobby.Generation;
                Local->StartDemoMatch();
                return false;
            }
            // Pacing starts in the opening rest (it skips the build itself); the crowd waits for the field.
            if (View.Generation != Lobby.Generation || !Local->GetPawn()
                || (View.Phase != ELDMatchPhase::Development && !(bPacing && View.Phase == ELDMatchPhase::Rest))) { return false; }
            // The crowd stands around the Host's spawn, in front of its game camera.
            Focus = Local->GetPawn()->GetActorLocation() - FVector(0., 0., GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight());
            return true;
        }

        void SetCrowd(bool bShown)
        {
            for (const FPerfBody& Body : Bodies) { if (Body.Actor.IsValid()) { Body.Actor->SetActorHiddenInGame(!bShown); } }
            for (const TWeakObjectPtr<ALDObservedGroundProxy>& Ground : Grounds) { if (Ground.IsValid()) { Ground->SetActorHiddenInGame(!bShown); } }
        }

        void Animate(float Delta)
        {
            Clock += Delta;
            for (const FPerfBody& Body : Bodies)
            {
                if (!Body.Actor.IsValid() || !Body.Visual.IsValid()) { continue; }
                FVector Velocity = FVector::ZeroVector;
                if (Body.bRuns)
                {
                    // A run lap of 120 cm radius at about 400 cm/s keeps the run clip, the turn and the cape moving.
                    const double Angle = Clock * 3.3 + Body.Phase;
                    const FVector Offset(FMath::Cos(Angle) * 120., FMath::Sin(Angle) * 120., 0.);
                    Velocity = FVector(-FMath::Sin(Angle), FMath::Cos(Angle), 0.) * 400.;
                    Body.Actor->SetActorLocationAndRotation(Body.Centre + Offset, Velocity.Rotation());
                }
                Body.Visual->Animate(Velocity, Delta);
            }
            // Ground states fade over their lives and rebuild their rims each frame like a match's; a publication every
            // two seconds renews them before they run out.
            const bool bRenew = Clock - GroundsAppliedAt >= 2.;
            if (bRenew) { GroundsAppliedAt = Clock; }
            for (int32 Index = 0; Index < Grounds.Num(); ++Index)
            {
                ALDObservedGroundProxy* Proxy = Grounds[Index].Get();
                if (!Proxy || !GroundStates.IsValidIndex(Index)) { continue; }
                if (bRenew) { Proxy->Apply(GroundStates[Index], Clock); }
                Proxy->Present(Clock);
            }
        }

        void ApplyTier(const FPerfTier& Tier)
        {
            Scalability::FQualityLevels Levels = Scalability::GetQualityLevels();
            Levels.SetFromSingleQualityLevel(Tier.Level);
            Scalability::SetQualityLevels(Levels, true);
        }

        void CloseWindow(const FPerfTier& Tier, bool bCrowd)
        {
            auto Mean = [this](double FPerfSample::* Field)
            { double Sum = 0.; for (const FPerfSample& Sample : Samples) { Sum += Sample.*Field; } return Samples.IsEmpty() ? 0. : Sum / Samples.Num(); };
            TArray<double> Frames;
            for (const FPerfSample& Sample : Samples) { Frames.Add(Sample.FrameMs); }
            Frames.Sort();
            auto Percentile = [&Frames](double P) { return Frames.IsEmpty() ? 0. : Frames[FMath::Clamp(int32(FMath::CeilToDouble(P * Frames.Num())) - 1, 0, Frames.Num() - 1)]; };
            const double Frame = Mean(&FPerfSample::FrameMs);
            auto Entry = MakeShared<FJsonObject>();
            Entry->SetStringField(TEXT("tier"), Tier.Name);
            Entry->SetNumberField(TEXT("quality_level"), Tier.Level);
            Entry->SetStringField(TEXT("scene"), bCrowd ? TEXT("crowd") : TEXT("empty"));
            Entry->SetNumberField(TEXT("frames"), Samples.Num());
            Entry->SetNumberField(TEXT("frame_ms"), Frame);
            Entry->SetNumberField(TEXT("fps"), Frame > 0. ? 1000. / Frame : 0.);
            Entry->SetNumberField(TEXT("frame_p50_ms"), Percentile(.5));
            Entry->SetNumberField(TEXT("frame_p95_ms"), Percentile(.95));
            Entry->SetNumberField(TEXT("frame_p99_ms"), Percentile(.99));
            Entry->SetNumberField(TEXT("frame_max_ms"), Frames.IsEmpty() ? 0. : Frames.Last());
            Entry->SetNumberField(TEXT("game_ms"), Mean(&FPerfSample::GameMs));
            Entry->SetNumberField(TEXT("render_ms"), Mean(&FPerfSample::RenderMs));
            Entry->SetNumberField(TEXT("rhi_ms"), Mean(&FPerfSample::RhiMs));
            Entry->SetNumberField(TEXT("gpu_ms"), Mean(&FPerfSample::GpuMs));
            Entry->SetNumberField(TEXT("budget_ms"), Tier.BudgetMs);
            const bool bWithin = Frame > 0. && Frame <= Tier.BudgetMs;
            Entry->SetBoolField(TEXT("within_budget"), bWithin);
            Windows.Add(MakeShared<FJsonValueObject>(Entry));
            Check(Samples.Num() >= 30, FString::Printf(TEXT("%s %s window sampled %d frames"), Tier.Name, bCrowd ? TEXT("crowd") : TEXT("empty"), Samples.Num()));
            // The budget holds for the crowd; the empty field is the baseline the bodies add to.
            if (bCrowd) { BudgetFailed |= !bWithin; }
            UE_LOG(LogLDTest, Display, TEXT("LD_PERF_BUDGET_WINDOW tier=%s scene=%s frames=%d frame_ms=%.2f p95_ms=%.2f game_ms=%.2f render_ms=%.2f rhi_ms=%.2f gpu_ms=%.2f budget_ms=%.2f within=%d"),
                Tier.Name, bCrowd ? TEXT("crowd") : TEXT("empty"), Samples.Num(), Frame, Percentile(.95), Mean(&FPerfSample::GameMs),
                Mean(&FPerfSample::RenderMs), Mean(&FPerfSample::RhiMs), Mean(&FPerfSample::GpuMs), Tier.BudgetMs, bWithin);
            Samples.Reset();
        }

        // P3-F pacing: the Host's controller, uncapped, on the high preset, with real audio.
        bool SetupPacing(UWorld& Target)
        {
            auto* Local = Cast<ALDPlayerController>(Target.GetFirstPlayerController());
            const ALDGameMode* Mode = Target.GetAuthGameMode<ALDGameMode>();
            if (!Check(Local != nullptr && Mode != nullptr && Mode->Camps != nullptr, TEXT("Pacing runs on the Listen Host's match and its camp owner")))
            { return false; }
            Controller = Local;
            Uncap(Target);
            // As a player hears it: the run carries no -nosound and opened an audio device.
            Check(!FParse::Param(FCommandLine::Get(), TEXT("nosound")) && Target.GetAudioDevice().IsValid(),
                TEXT("Pacing runs with a real audio device (no -nosound)"));
            ApplyTier(PerfTiers[UE_ARRAY_COUNT(PerfTiers) - 1]);
            return !Failed;
        }

        void OpenPacing(const TCHAR* Name)
        {
            PacingName = Name;
            PacingFrames.Reset();
            BarrageFrames.Reset();
            PacingCompileFrames = 0;
            PacingMostNear = 0;
        }

        static double PacingPercentile(TArray<double> Sorted, double P)
        {
            if (Sorted.IsEmpty()) { return 0.; }
            Sorted.Sort();
            return Sorted[FMath::Clamp(int32(FMath::CeilToDouble(P * Sorted.Num())) - 1, 0, Sorted.Num() - 1)];
        }

        // A transition reports its worst frame, the barrage its 99th percentile over the crowded frames; both against a
        // proposed threshold, never gated.
        void ClosePacing(bool bBarrage)
        {
            if (!PacingName) { return; }
            const TArray<double>& Measured = bBarrage ? BarrageFrames : PacingFrames;
            double Sum = 0., Worst = 0.;
            for (const double FrameMs : Measured) { Sum += FrameMs; Worst = FMath::Max(Worst, FrameMs); }
            const double P99 = PacingPercentile(Measured, .99);
            const double Value = bBarrage ? P99 : Worst;
            const double Proposed = bBarrage ? PacingProposedBarrageP99Ms : PacingProposedTransitionMaxMs;
            auto Entry = MakeShared<FJsonObject>();
            Entry->SetStringField(TEXT("name"), PacingName);
            Entry->SetStringField(TEXT("metric"), bBarrage ? TEXT("frame_p99_ms") : TEXT("frame_max_ms"));
            Entry->SetNumberField(TEXT("frames"), Measured.Num());
            Entry->SetNumberField(TEXT("window_frames"), PacingFrames.Num());
            Entry->SetNumberField(TEXT("frame_mean_ms"), Measured.IsEmpty() ? 0. : Sum / Measured.Num());
            Entry->SetNumberField(TEXT("frame_p99_ms"), P99);
            Entry->SetNumberField(TEXT("frame_max_ms"), Worst);
            Entry->SetNumberField(TEXT("value_ms"), Value);
            Entry->SetNumberField(TEXT("proposed_threshold_ms"), Proposed);
            Entry->SetBoolField(TEXT("within_proposed"), Value <= Proposed);
            // No approved threshold exists: the window reports and never fails the run.
            Entry->SetBoolField(TEXT("gated"), false);
            Entry->SetNumberField(TEXT("shader_compile_frames"), PacingCompileFrames);
            if (bBarrage) { Entry->SetNumberField(TEXT("most_contenders_near"), PacingMostNear); }
            PacingWindows.Add(MakeShared<FJsonValueObject>(Entry));
            Check(Measured.Num() >= (bBarrage ? PacingBarrageMinFrames : 30),
                FString::Printf(TEXT("Pacing %s sampled %d frames"), PacingName, Measured.Num()));
            UE_LOG(LogLDTest, Display, TEXT("LD_PERF_PACING_WINDOW name=%s metric=%s frames=%d value_ms=%.2f max_ms=%.2f proposed_ms=%.2f compile_frames=%d"),
                PacingName, bBarrage ? TEXT("p99") : TEXT("max"), Measured.Num(), Value, Worst, Proposed, PacingCompileFrames);
            PacingName = nullptr;
        }

        void NextPacing(double Now)
        {
            ++PacingStep;
            PacingStepAt = Now;
            PacingMarkAt = -1.;
            SentAt = 0.;
        }

        // True once Seconds passed since the first call for the current step.
        bool PacingWaited(double Now, double Seconds)
        {
            if (PacingMarkAt < 0.) { PacingMarkAt = Now; }
            return Now - PacingMarkAt >= Seconds;
        }

        // The ordinary timeline from R0 to the final; DEV skips (sent at most once a second) shorten only the waits between
        // the measured windows.
        bool TickPacing(UWorld& Target, float Delta, double Now)
        {
            const ALDGameMode* Mode = Target.GetAuthGameMode<ALDGameMode>();
            ALDPlayerController* Local = Controller.Get();
            if (!Mode || !Mode->Camps || !Local) { return Finish(TEXT("The pacing match ended before its windows completed")); }
            if (PacingName)
            {
                PacingFrames.Add(double(Delta) * 1000.);
                PacingCompileFrames += GShaderCompilingManager && GShaderCompilingManager->IsCompiling() ? 1 : 0;
            }
            if (PacingStep == 5) { return TickBarrage(Target, *Local, Delta, Now); }
            if (Now - PacingStepAt > PacingStepSeconds) { return Finish(FString::Printf(TEXT("Pacing step %d timed out"), PacingStep)); }
            const FLDMatchTimeline& Line = Mode->GetTimeline();
            const auto Send = [this, Local, Now](ELDDevTestOp Op, int64 Amount)
            {
                if (Now - SentAt <= 1.) { return; }
                ELDGrowthReason Reason = ELDGrowthReason::None;
                Local->SubmitDevTest(Op, Amount, Reason);
                SentAt = Now;
            };
            switch (PacingStep)
            {
            case 0:
                // The Host stays alive through the barrage; the opening build is skipped and the first field settles.
                if (!Local->bDevInvulnerable) { Send(ELDDevTestOp::SetInvulnerable, 1); return true; }
                if (Line.GetStage() != ELDMatchStage::Field) { if (Line.IsRest()) { Send(ELDDevTestOp::SkipPreparation, 0); } return true; }
                if (!PacingWaited(Now, PacingSettleSeconds)) { return true; }
                OpenPacing(TEXT("rest_entry"));
                NextPacing(Now);
                return true;
            case 1:
                // F1's end (the field lives retire, the rest lives stand) and the R1 training camps behind their barrier.
                if (!Line.IsRest()) { Send(ELDDevTestOp::AdvanceCountdown, 3600); return true; }
                if (Mode->Camps->IsRestEntryPending() || !PacingWaited(Now, PacingTailSeconds)) { return true; }
                ClosePacing(false);
                NextPacing(Now);
                return true;
            case 2:
                // The R1 build is skipped unmeasured; the exit window opens with the return countdown.
                if (!Line.IsRest()) { return Finish(TEXT("The R1 rest ended before its return step")); }
                if (Line.GetStep() != ELDRestStep::Return) { Send(ELDDevTestOp::AdvanceCountdown, 3600); return true; }
                OpenPacing(TEXT("rest_exit"));
                NextPacing(Now);
                return true;
            case 3:
                // The held field entry: the rest lives retire, the camps retire and stand in slices, the field lives stand.
                if (Line.GetStage() != ELDMatchStage::Field) { if (Line.IsRest()) { Send(ELDDevTestOp::AdvanceCountdown, 3600); } return true; }
                if (!PacingWaited(Now, PacingTailSeconds)) { return true; }
                ClosePacing(false);
                NextPacing(Now);
                return true;
            case 4:
                // F2 opens the final at once (the DEV early opening); the final's opening settles before the barrage.
                if (!Mode->IsShowdown()) { if (Line.GetStage() == ELDMatchStage::Field) { Send(ELDDevTestOp::OpenCapture, 0); } return true; }
                if (!PacingWaited(Now, PacingSettleSeconds)) { return true; }
                OpenPacing(TEXT("final_barrage"));
                NextPacing(Now);
                return true;
            default:
                return Finish(TEXT("Pacing reached an unknown step"));
            }
        }

        // The final's barrage: the invulnerable Host follows the other contenders' centre so the fight stays on its screen; a
        // frame counts while at least PacingBarrageContenders living contenders stand within PacingBarrageRadiusCm of it.
        bool TickBarrage(UWorld& Target, ALDPlayerController& Local, float Delta, double Now)
        {
            const APawn* Own = Local.GetPawn();
            FVector Sum = FVector::ZeroVector;
            int32 Others = 0, Near = 0;
            for (TActorIterator<ALDCharacter> It(&Target); It; ++It)
            {
                const ALDCharacter* Contender = *It;
                if (!Contender || Cast<ALDCampMemberCharacter>(Contender) || Contender->IsHidden() || Contender->IsActorBeingDestroyed()
                    || !Contender->GetController()) { continue; }
                if (Own && FVector::Dist2D(Contender->GetActorLocation(), Own->GetActorLocation()) <= PacingBarrageRadiusCm) { ++Near; }
                if (Contender != Own)
                {
                    Sum += Contender->GetActorLocation();
                    ++Others;
                }
            }
            PacingMostNear = FMath::Max(PacingMostNear, Near);
            if (Near >= PacingBarrageContenders) { BarrageFrames.Add(double(Delta) * 1000.); }
            if (Own && Others > 0 && Now >= NextTeleportAt)
            {
                NextTeleportAt = Now + 1.;
                const FVector Centre = Sum / double(Others);
                // South of the fight (L_Demo's north is -Y), so the game camera looks over it.
                if (FVector::Dist2D(Centre, Own->GetActorLocation()) > 600.)
                {
                    ELDGrowthReason Reason = ELDGrowthReason::None;
                    Local.SubmitDevTest(ELDDevTestOp::TeleportToCamera, 0, Reason, NAME_None, 0, 0, Centre + FVector(0., 400., 120.));
                }
            }
            if (BarrageFrames.Num() < PacingBarrageFrames && Now - PacingStepAt < PacingBarrageSeconds) { return true; }
            ClosePacing(true);
            return Finish();
        }

        bool Tick(float Delta)
        {
            const double Now = FPlatformTime::Seconds();
            if (Now - StartedAt > 900.) { return Finish(TEXT("Frame budget fixture timed out")); }
            if (!World.IsValid()) { return Finish(TEXT("The Demo world ended before the frame budget completed")); }
            UWorld& Target = *World.Get();
            if (Stage == 0)
            {
                if (Now - StartedAt < 3.) { return true; }
                // The windows measure the steady frame: the world's effects finish loading and warming first (the background
                // load would otherwise share the measured frames).
                if (ULDImpactFxSubsystem* Effects = Target.GetSubsystem<ULDImpactFxSubsystem>()) { Effects->FinishLoadingNow(TEXT("perf_budget")); }
                if (bMatch && !JoinMatch(Target, Now)) { return !Failed; }
                if (bPacing)
                {
                    if (!SetupPacing(Target)) { return Finish(); }
                    Stage = 10;
                    PacingStepAt = Now;
                    return true;
                }
                if (!Setup(Target)) { return Finish(); }
                Stage = 1;
                PhaseAt = -1.;
                return true;
            }
            Animate(Delta);
            auto* Local = Controller.Get();
            if (!Local || (!bMatch && !Camera.IsValid())) { return Finish(TEXT("No budget camera or original local player controller")); }
            if (!bMatch && Local->GetViewTarget() != Camera.Get()) { Local->SetViewTarget(Camera.Get()); }
            if (Stage == 10) { return TickPacing(Target, Delta, Now); }
            if (Stage == 1)
            {
                // Every tier's shaders compile before any window: each preset and the crowd are drawn once first.
                const FPerfTier& Tier = PerfTiers[Window];
                if (PhaseAt < 0.)
                {
                    ApplyTier(Tier);
                    SetCrowd(true);
                    PrimerFrames = 0;
                    PhaseAt = FPlatformTime::Seconds();
                    return true;
                }
                ++PrimerFrames;
                if (Now - PhaseAt < PrimerSeconds || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())) { return true; }
                auto Primer = MakeShared<FJsonObject>();
                Primer->SetStringField(TEXT("tier"), Tier.Name);
                Primer->SetNumberField(TEXT("elapsed_seconds"), Now - PhaseAt);
                Primer->SetNumberField(TEXT("frames"), PrimerFrames);
                Primers.Add(MakeShared<FJsonValueObject>(Primer));
                ++Window;
                PhaseAt = -1.;
                if (Window < UE_ARRAY_COUNT(PerfTiers)) { return true; }
                Stage = 2;
                Window = 0;
            }
            const int32 WindowCount = UE_ARRAY_COUNT(PerfTiers) * 2;
            if (Window >= WindowCount) { return Finish(); }
            const FPerfTier& Tier = PerfTiers[Window / 2];
            const bool bCrowd = Window % 2 == 1;
            if (PhaseAt < 0.)
            {
                ApplyTier(Tier);
                SetCrowd(bCrowd);
                Samples.Reset();
                PhaseAt = Now;
                return true;
            }
            if (Now - PhaseAt < WarmSeconds) { return true; }
            if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())
            {
                // A compile in the window would measure the compiler; restart the warm-up instead.
                Samples.Reset();
                PhaseAt = Now;
                return true;
            }
            Samples.Add({ double(Delta) * 1000., FPlatformTime::ToMilliseconds(GGameThreadTime), FPlatformTime::ToMilliseconds(GRenderThreadTime),
                FPlatformTime::ToMilliseconds(GRHIThreadTime), FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0)) });
            if (Now - PhaseAt < WarmSeconds + SampleSeconds) { return true; }
            CloseWindow(Tier, bCrowd);
            ++Window;
            PhaseAt = -1.;
            return true;
        }
    };
}

void LDDemoTests::StartPerfBudgetProbe(UWorld& World)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("LDDemoPerfBudget"))) { return; }
    FString Directory;
    if (!FParse::Value(FCommandLine::Get(), TEXT("LDDemoPerfBudgetOutput="), Directory)
        || !FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Directory), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("Artifacts"))))
    {
        UE_LOG(LogLDTest, Error, TEXT("The frame budget fixture requires an output directory under Artifacts."));
        FPlatformMisc::RequestExitWithStatus(false, 1);
        return;
    }
    auto Probe = MakeShared<FPerfBudgetProbe>();
    Probe->World = &World;
    Probe->Directory = FPaths::ConvertRelativePathToFull(Directory);
    Probe->bPacing = FParse::Param(FCommandLine::Get(), TEXT("LDDemoPerfBudgetPacing"));
    Probe->bMatch = Probe->bPacing || FParse::Param(FCommandLine::Get(), TEXT("LDDemoPerfBudgetMatch"));
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Probe](float Delta) { return Probe->Tick(Delta); }));
}
#endif
