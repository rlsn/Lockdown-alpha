#include "Probes/LDDemoEntryProbe.h"
#include "Core/LDLog.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Combat/LDCombatElements.h"
#include "Character/LDCharacter.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Character/LDHitFeel.h"
#include "Character/LDPlayerDeathFx.h"
#include "Components/CapsuleComponent.h"
#include "Navigation/LDNavigationComponent.h"
#include "Vision/LDWorldViewRelay.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "UObject/UObjectIterator.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/PlatformProperties.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDHUD.h"
#include "UI/LDDevTestPanel.h"
#include "UI/LDWorkshop.h"
#include "Framework/LDPracticeRoom.h"
#include "Development/LDProgressionRules.h"
#include "World/LDShowdownRingMarker.h"
#include "UI/LDUIRoot.h"
#include "UnrealClient.h"
#include "Framework/LDPlayerController.h"
#include "Development/LDDemoContentCatalog.h"
#include "Navigation/LDDemoNavigationSystem.h"
#include "Region/LDMapRegistry.h"
#include "World/LDCampDirector.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonReader.h"

namespace
{
struct FRoomProbe
{
    TWeakObjectPtr<ALDPlayerController> Controller;
    FString Output;
    FString Role;
    double Deadline = 0;
    bool ReadyWritten = false;
    bool ResultWritten = false;
};

bool Save(const TSharedRef<FJsonObject>& Report, const FString& File)
{
    FString Json;
    const FString Temporary = File + TEXT(".tmp");
    return FJsonSerializer::Serialize(Report, TJsonWriterFactory<>::Create(&Json))
        && FFileHelper::SaveStringToFile(Json, *Temporary, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
        && IFileManager::Get().Move(*File, *Temporary, true, true);
}

struct FDeathParticleCounts
{
    int32 BloodDrops = INDEX_NONE;
    int32 Smoke = INDEX_NONE;
    int32 Decals = INDEX_NONE;
};

FDeathParticleCounts ReadDeathParticles(UNiagaraComponent& Fx)
{
    FDeathParticleCounts Counts;
    const auto Niagara = Fx.GetSystemInstanceController();
    if (!Niagara || !Niagara->GetSystemInstance_Unsafe()) { return Counts; }
    Niagara->WaitForConcurrentTickAndFinalize();
    const auto* Instance = Niagara->GetSystemInstance_Unsafe();
    if (!Instance || !Fx.GetAsset()) { return Counts; }
    const auto Emitters = Instance->GetEmitters();
    const auto& Handles = Fx.GetAsset()->GetEmitterHandles();
    for (int32 I = 0; I < FMath::Min(Emitters.Num(), Handles.Num()); ++I)
    {
        const FName Emitter = Handles[I].GetName();
        const int32 Count = Emitters[I]->GetTotalSpawnedParticles();
        if (Emitter == TEXT("Blood_Drop_Ground_Main")) { Counts.BloodDrops = Count; }
        else if (Emitter == TEXT("smoke001")) { Counts.Smoke = Count; }
        else if (Emitter == TEXT("Blood_Decal")) { Counts.Decals = Count; }
    }
    return Counts;
}

// Exercise the possessed player's combat projection, including refresh and natural expiry.
struct FPlayerWornFxProbe
{
    TWeakObjectPtr<ALDPlayerController> Controller;
    FString Output;
    int32 Index = 0;
    double Deadline = 0., RequestedAt = -1.;
    bool bRefreshed = false;
    int64 FirstExpiry = 0, LastExpiry = 0;
    double NextLobbyRequest = 0.;
    TWeakObjectPtr<UNiagaraComponent> Worn;
    TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();

    bool Finish(bool bPassed, const FString& Detail)
    {
        Report->SetBoolField(TEXT("passed"), bPassed);
        Report->SetStringField(TEXT("detail"), Detail);
        const bool bSaved = Save(Report, FPaths::Combine(Output, TEXT("PlayerStates.json")));
        UE_LOG(LogLDTest, Display, TEXT("LD_PLAYER_STATES passed=%d detail=%s"), bPassed, *Detail);
        FPlatformMisc::RequestExitWithStatus(false, bPassed && bSaved ? 0 : 2);
        return false;
    }

    bool Tick()
    {
        struct FCase { ELDCombatElement Element; ELDDemoStatusId Status; const TCHAR* Asset; };
        static const FCase Cases[] = {
            {ELDCombatElement::Rot, ELDDemoStatusId::Rotten, TEXT("/Game/Lockdown/Art/VFX/Niagara/Trials/NS_Spawn_Ninja_Root_Trial")},
            {ELDCombatElement::Shock, ELDDemoStatusId::Electrified, TEXT("/Game/ElectricFX/Niagara/Electric/NS_Electric_Orb")},
            {ELDCombatElement::Chill, ELDDemoStatusId::Chilled, TEXT("/Game/_IceTsunamiVFX/NS/NS_AttachIceChill")},
            {ELDCombatElement::Fire, ELDDemoStatusId::Burn, TEXT("/Game/Lockdown/Art/VFX/Niagara/Trials/NS_BodyFire_NF_Trial")}
        };
        if (Index == UE_ARRAY_COUNT(Cases)) { return Finish(true, TEXT("All four statuses refreshed on the possessed player and cleared at expiry")); }
        const FCase& Test = Cases[Index];
        const double Now = FPlatformTime::Seconds();
        if (Now >= Deadline) { return Finish(false, FString::Printf(TEXT("Timed out waiting for %s"), Test.Asset)); }
        auto* PC = Controller.Get();
        UWorld* World = PC ? PC->GetWorld() : nullptr;
        const auto* GS = World ? World->GetGameState<ALDGameState>() : nullptr;
        if (!GS) { return true; }
        if (GS->DemoLobby.Phase == ELDMatchPhase::Lobby)
        {
            if (Now < NextLobbyRequest) { return true; }
            NextLobbyRequest = Now + .5;
            if (GS->DemoLobby.AICount != 1) { PC->SetDemoAICount(1); }
            else if (!PC->OwnerState.bReady) { PC->SetDemoReady(true); }
            else if (GS->DemoLobby.CanStart) { PC->StartDemoMatch(); }
            return true;
        }
        if (GS->DemoLobby.Phase == ELDMatchPhase::Rest && PC->OwnerState.bCanRestReady && !PC->OwnerState.bRestReady)
        { PC->SubmitRestReady(true); }
        if (GS->DemoLobby.Phase != ELDMatchPhase::Development) { return true; }
        auto* Player = PC ? Cast<ALDCharacter>(PC->GetPawn()) : nullptr;
        int64 ServerMs;
        if (!Player || !PC->CanWorldCommand() || !PC->ReadDemoAuthorityTimeMs(ServerMs)) { return true; }
        ELDGrowthReason Reason = ELDGrowthReason::None;
        if (!PC->bDevInvulnerable)
        {
            if (Now >= NextLobbyRequest)
            {
                PC->SubmitDevTest(ELDDevTestOp::SetInvulnerable, 1, Reason);
                NextLobbyRequest = Now + .5;
            }
            return true;
        }
        const auto Apply = [&]() { return PC->SubmitDevTest(ELDDevTestOp::ApplyElement, int64(Test.Element), Reason) != 0; };
        if (RequestedAt < 0.)
        {
            if (Apply()) { RequestedAt = Now; }
            return true;
        }
        const auto* Status = PC->CombatView.Statuses.FindByPredicate([&](const FLDCombatStatusView& Row)
        { return Row.StatusId == uint8(Test.Status) && Row.ExpiresAtMs > ServerMs; });
        TInlineComponentArray<UNiagaraComponent*> Components(Player);
        UNiagaraComponent* Active = nullptr;
        for (auto* Fx : Components)
        {
            // A parked worn system (paused and hidden for reuse, ULDImpactFxSubsystem::RestLoop) is not worn.
            if (!Fx->IsActive() || Fx->IsPaused() || !Fx->IsVisible() || !Fx->GetAsset() || Fx->GetAsset()->GetPackage()->GetName() != Test.Asset) { continue; }
            if (Active) { return Finish(false, FString(TEXT("Duplicate worn system ")) + Test.Asset); }
            Active = Fx;
        }
        if (LastExpiry && ServerMs < LastExpiry && (!Status || !Active))
        {
            return Finish(false, FString(TEXT("Lost a worn effect before expiry: ")) + Test.Asset);
        }
        if (Status && Active)
        {
            if (Worn.IsValid() && Worn.Get() != Active) { return Finish(false, FString(TEXT("Instance replaced during status ")) + Test.Asset); }
            auto* Body = Player->FindComponentByClass<ULDHumanoidVisualComponent>();
            FVector Feet, Head;
            double Radius = 0.;
            if (!Body || !Active->GetAttachParent() || !Body->PresentedPickVolume(Feet, Head, Radius))
            { return Finish(false, FString(TEXT("Missing visible body or attachment: ")) + Test.Asset); }
            if (Test.Element == ELDCombatElement::Shock || Test.Element == ELDCombatElement::Rot)
            {
                const FVector At = Test.Element == ELDCombatElement::Shock ? (Feet + Head) * .5 : Feet;
                if (!Active->GetComponentLocation().Equals(At, 3.)) { return Finish(false, FString(TEXT("Wrong anchor: ")) + Test.Asset); }
            }
            else if (!Cast<USkeletalMeshComponent>(Active->GetAttachParent()))
            { return Finish(false, FString(TEXT("Expected player's skeletal mesh: ")) + Test.Asset); }
            LastExpiry = Status->ExpiresAtMs;
            Worn = Active;
            if (!FirstExpiry) { FirstExpiry = Status->ExpiresAtMs; }
            if (!bRefreshed && Now - RequestedAt >= 1.)
            {
                FScreenshotRequest::RequestScreenshot(FPaths::Combine(Output, FString::Printf(TEXT("%d.png"), Index)), false, false);
                bRefreshed = Apply();
            }
            if (Status->ExpiresAtMs > FirstExpiry)
            {
                Report->SetStringField(Test.Asset, Active->GetAttachParent()->GetPathName());
            }
        }
        if (!Status && !Active && bRefreshed && Report->HasField(Test.Asset))
        {
            ++Index;
            Worn.Reset();
            FirstExpiry = LastExpiry = 0;
            RequestedAt = -1.;
            bRefreshed = false;
        }
        return true;
    }
};

// Real practice-map attacks. The only fixtures are build choices available in the practice menu.
struct FPracticeHitVfxProbe
{
    TWeakObjectPtr<ALDPlayerController> Controller;
    TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
    FString Output, Step = TEXT("awaiting practice field");
    FGuid TargetId;
    double Deadline = 0, NextOrder = 0;
    bool bPrepared = false, bBasicDone = false, bSent = false, bObserved = false, bOwnerHit = false;
    // Critical, both overload layers, and the basic-attack blood burst.
    uint64 Frames[4] = {};
    bool bOverloadDone = false, bDeathSeen = false;
    FVector TargetFeet = FVector::ZeroVector;
    TWeakObjectPtr<ALDPlayerDeathFx> DeathActor;
    double DeathObservedAt = 0.;
    int32 DeathDropCount = INDEX_NONE, DeathSmokeCount = INDEX_NONE, DeathDecalCount = 0;
    double FirstDeathDecalAt = -1.;
    int64 BaselineDealt = 0;

    bool End(bool bPassed)
    {
        Report->SetStringField(TEXT("last_step"), Step);
        Report->SetStringField(TEXT("dummy"), TargetId.ToString(EGuidFormats::Digits));
        Report->SetBoolField(TEXT("passed"), bPassed);
        const bool bSaved = Save(Report, FPaths::Combine(Output, TEXT("PracticeHitVfx.json")));
        UE_LOG(LogLDTest, Display, TEXT("LD_PRACTICE_HIT_VFX passed=%d saved=%d step=%s"), bPassed, bSaved, *Step);
        FPlatformMisc::RequestExitWithStatus(false, bPassed && bSaved ? 0 : 2);
        return false;
    }

    bool Prepare(ALDPlayerController& PC, ALDVFXTestGameMode& Mode, const FLDProgressionView& View)
    {
        ELDGrowthReason Reason = ELDGrowthReason::None;
        if (!Mode.HasInfiniteDummyHealth())
        {
            Step = TEXT("set dummy infinite health");
            PC.SubmitDevTest(ELDDevTestOp::SetDummyInfiniteHealth, 1, Reason);
            return false;
        }
        FLDBuildCommand Cmd;
        Cmd.CatalogDigest = View.CatalogDigest;
        Cmd.ExpectedBuildRevision = View.BuildRevision;
        const int32 Strength = View.StatPoints.IndexOfByPredicate([](const FLDStatPointsView& S){ return S.StatId == TEXT("stat_strength"); });
        if (Strength == INDEX_NONE) { Step = TEXT("waiting for strength projection"); return false; }
        const int32 Needed = 100 - View.StatPoints[Strength].Points;
        if (Needed > View.UnspentPoints)
        {
            Step = TEXT("grant practice points");
            PC.SubmitDevTest(ELDDevTestOp::GrantTestPoints, Needed - View.UnspentPoints, Reason);
            return false;
        }
        if (Needed > 0)
        {
            Step = TEXT("allocate strength for basic critical hits");
            Cmd.Kind = ELDBuildCommandKind::AllocatePoints;
            Cmd.PointCounts.SetNumZeroed(View.StatPoints.Num());
            Cmd.PointCounts[Strength] = uint8(Needed);
            PC.SubmitBuild(Cmd, Reason);
            return false;
        }
        const FName Q = TEXT("craft_q_targeted");
        if (!View.Actives.ContainsByPredicate([&](const FLDActiveSlotView& A){ return A.Slot == 0 && A.DefinitionId == Q; }))
        {
            Step = TEXT("set targeted Q");
            Cmd.Kind = ELDBuildCommandKind::SetDelivery;
            Cmd.Slot = 0;
            FLDDefinitionWire::Encode(Q, Cmd.Option);
            PC.SubmitBuild(Cmd, Reason);
            return false;
        }
        for (FName Id : {FName(TEXT("build_blaze")), FName(TEXT("build_spark"))})
        {
            const auto* Card = View.Cards.FindByPredicate([&](const FLDCardInstanceView& C){ return C.DefinitionId == Id; });
            if (!Card)
            {
                Step = TEXT("grant ") + Id.ToString();
                PC.SubmitDevTest(ELDDevTestOp::GrantCard, 1, Reason, Id);
                return false;
            }
            if (Card->Target.Kind != ELDCardTargetKind::Skill || Card->Target.Active != Q)
            {
                Step = TEXT("install ") + Id.ToString();
                Cmd.Kind = ELDBuildCommandKind::InstallCard;
                Cmd.CardSerial = Card->Serial;
                Cmd.CardTarget = ELDCardTargetKind::Skill;
                FLDDefinitionWire::Encode(Q, Cmd.TargetDefinition);
                PC.SubmitBuild(Cmd, Reason);
                return false;
            }
        }
        return true;
    }

    void Capture(UWorld& World, const FVector& Centre)
    {
        static const FString Systems[] = {
            TEXT("/Game/StrikeVFX/FX/FX_RefractStrike1"),
            TEXT("/Game/NiagaraExplosion01/Niagaras/Air/N_ExplosionAir_005"),
            TEXT("/Game/NiagaraExplosion01/Niagaras/Air/N_ExplosionAir_009"),
            TEXT("/Game/SuperVFXPack/NiagaraSystem/飞血1")
        };
        for (TObjectIterator<UNiagaraComponent> It; It; ++It)
        {
            if (It->GetWorld() != &World || !It->IsRegistered() || !It->IsActive() || !It->GetAsset()) { continue; }
            for (int32 I = 0; I < UE_ARRAY_COUNT(Systems); ++I)
            {
                const bool bBlood = I == 3;
                if (bBasicDone != (I == 1 || I == 2) || Frames[I] || It->GetAsset()->GetPackage()->GetName() != Systems[I]) { continue; }
                const double Distance = FVector::Dist(It->GetComponentLocation(), Centre);
                const FString Asset = FPaths::GetCleanFilename(Systems[I]);
                Report->SetNumberField(Asset + TEXT("_distance_cm"), Distance);
                if (bBlood ? (Distance <= 1. || Distance > 150.) : Distance > 1.) { continue; }
                Frames[I] = GFrameCounter;
                Report->SetStringField(Asset + TEXT("_system"), Systems[I]);
                Report->SetStringField(Asset + TEXT("_location"), It->GetComponentLocation().ToString());
                Report->SetStringField(Asset + TEXT("_capsule_centre"), Centre.ToString());
                Report->SetNumberField(Asset + TEXT("_frame"), Frames[I]);
            }
        }
    }

    bool CheckDeath(ALDPlayerController& PC, ALDVFXTestGameMode& Mode)
    {
        UWorld* World = PC.GetWorld();
        const double Now = World->GetTimeSeconds();
        if (!bDeathSeen)
        {
            for (TActorIterator<ALDPlayerDeathFx> It(PC.GetWorld()); It; ++It)
            {
                if (FVector::DistSquared(It->GetActorLocation(), TargetFeet) > FMath::Square(70.)) { continue; }
                const auto* Fx = Cast<UNiagaraComponent>(It->GetRootComponent());
                if (!Fx || !Fx->IsActive() || !Fx->GetAsset()) { continue; }
                const FString Asset = Fx->GetAsset()->GetPackage()->GetName();
                Report->SetStringField(TEXT("death_system"), Asset);
                Report->SetStringField(TEXT("death_location"), Fx->GetComponentLocation().ToString());
                if (Asset != TEXT("/Game/Gunsmith_VFX_Pack/VFX/Global_Gun_VFX/NS_Blood_Hit1"))
                { Step = TEXT("unexpected player death effect"); return End(false); }
                FLDContenderLifeRead Life;
                FString Error;
                if (!Mode.ReadContenderLife(Mode.GetMatchContext(), TargetId, Life, Error) || Life.Phase != ELDLifePhase::Dead)
                { Step = TEXT("death effect did not follow committed dummy death"); return End(false); }
                bDeathSeen = true;
                DeathActor = *It;
                DeathObservedAt = Now;
                PC.StopCombatAndOrders();
                break;
            }
        }
        if (!bDeathSeen) { return true; }
        const double Elapsed = Now - DeathObservedAt;
        for (TActorIterator<ALDPlayerDeathFx> It(World); It; ++It)
        {
            if (*It != DeathActor.Get() && FVector::DistSquared(It->GetActorLocation(), TargetFeet) <= FMath::Square(70.))
            { Step = TEXT("more than one death effect actor for the committed death"); return End(false); }
        }
        const FString Shot = FPaths::Combine(Output, TEXT("DeathBlood.png"));
        if (Elapsed >= .12 && !Report->HasField(TEXT("death_screenshot")))
        {
            FScreenshotRequest::RequestScreenshot(Shot, false, false);
            Report->SetStringField(TEXT("death_screenshot"), Shot);
        }
        if (Elapsed >= .25)
        {
            if (auto* Actor = DeathActor.Get())
            {
                auto* Fx = CastChecked<UNiagaraComponent>(Actor->GetRootComponent());
                const FDeathParticleCounts Counts = ReadDeathParticles(*Fx);
                if (Counts.Decals > 1)
                { Step = TEXT("one death spawned multiple ground decals"); return End(false); }
                if (Counts.Decals > DeathDecalCount)
                {
                    FirstDeathDecalAt = Elapsed;
                    DeathDecalCount = Counts.Decals;
                }
                if (DeathDropCount == INDEX_NONE) { DeathDropCount = Counts.BloodDrops; }
                if (DeathSmokeCount == INDEX_NONE) { DeathSmokeCount = Counts.Smoke; }
                if (Counts.BloodDrops > DeathDropCount || Counts.Smoke > DeathSmokeCount)
                { Step = TEXT("death emitter spawned a second burst"); return End(false); }
            }
        }
        const FString DecalShot = FPaths::Combine(Output, TEXT("DeathDecal.png"));
        if (FirstDeathDecalAt >= 0. && Elapsed >= FirstDeathDecalAt + .25
            && !Report->HasField(TEXT("death_decal_screenshot")))
        {
            FScreenshotRequest::RequestScreenshot(DecalShot, false, false);
            Report->SetStringField(TEXT("death_decal_screenshot"), DecalShot);
        }
        // Watch through the original burst loop boundaries and the longest source-particle lifetime.
        if (Elapsed < 8.5 || !FPaths::FileExists(Shot) || (DeathDecalCount > 0 && !FPaths::FileExists(DecalShot))) { return true; }
        Report->SetNumberField(TEXT("death_observed_seconds"), Elapsed);
        Report->SetNumberField(TEXT("death_blood_drop_particles"), DeathDropCount);
        Report->SetNumberField(TEXT("death_smoke_particles"), DeathSmokeCount);
        Report->SetNumberField(TEXT("death_decal_particles"), DeathDecalCount);
        Report->SetNumberField(TEXT("death_first_decal_seconds"), FirstDeathDecalAt);
        if (DeathDecalCount <= 0)
        { Step = TEXT("death particles did not spawn any decals"); return End(false); }
        if (DeathDropCount <= 0 || DeathSmokeCount <= 0)
        { Step = TEXT("initial death bursts were not detected"); return End(false); }
        Step = TEXT("victim blood, no basic swing trail, crafted overload and one death burst verified");
        return End(true);
    }

    bool Tick()
    {
        const double Now = FPlatformTime::Seconds();
        if (Now >= Deadline) { return End(false); }
        auto* PC = Controller.Get();
        UWorld* World = PC ? PC->GetWorld() : nullptr;
        auto* Mode = World ? World->GetAuthGameMode<ALDVFXTestGameMode>() : nullptr;
        if (!Mode || !PC->GetPawn() || !PC->Navigation || !PC->CanWorldCommand()) { return true; }
        if (!bPrepared)
        {
            const auto* View = PC->ReadOwnProgression();
            if (View && Now >= NextOrder)
            {
                NextOrder = Now + .5;
                bPrepared = Prepare(*PC, *Mode, *View);
                if (bPrepared) { Report->SetStringField(TEXT("attacker"), PC->OwnerState.ContenderId.ToString(EGuidFormats::Digits)); }
            }
            return true;
        }

        if (bOverloadDone)
        {
            if (!CheckDeath(*PC, *Mode)) { return false; }
            if (bDeathSeen) { return true; }
        }

        const auto* Relay = PC->LocalView();
        if (!Relay) { return true; }
        const auto Read = Relay->ReadObservedFrame();
        if (Read.Status != ELDObservedViewStatus::Current || !Read.Frame) { return true; }
        const FVector Here = PC->GetPawn()->GetActorLocation();
        const FLDObservedUnitView* Target = nullptr;
        for (const auto& U : Read.Frame->Units)
        {
            if (!Mode->IsDummy(U.ContenderId) || (TargetId.IsValid() && TargetId != U.ContenderId)) { continue; }
            if (!Target || FVector::DistSquared2D(Here, U.FeetCm) < FVector::DistSquared2D(Here, Target->FeetCm)) { Target = &U; }
        }
        if (!Target)
        {
            Step = TEXT("approach authored dummies for visibility");
            if (!TargetId.IsValid() && Now >= NextOrder)
            {
                TArray<APlayerStart*> Starts;
                FString Error;
                if (Mode->CollectStarts(World, Starts, Error))
                {
                    APlayerStart* Closest = Starts[LDMatchLifecycle::VFXMaxPlayers];
                    for (int32 I = LDMatchLifecycle::VFXMaxPlayers + 1; I < Starts.Num(); ++I)
                    {
                        if (FVector::DistSquared2D(Here, Starts[I]->GetActorLocation()) < FVector::DistSquared2D(Here, Closest->GetActorLocation())) { Closest = Starts[I]; }
                    }
                    PC->Navigation->Navigate(Closest->GetActorLocation());
                }
                NextOrder = Now + 2.;
            }
            return true;
        }
        TargetId = Target->ContenderId;
        TargetFeet = Target->FeetCm;
        if (bOverloadDone)
        {
            Step = TEXT("wait for the selected dummy to die from basic attacks");
            if (Now >= NextOrder)
            {
                if (Mode->HasInfiniteDummyHealth())
                {
                    ELDGrowthReason Reason = ELDGrowthReason::None;
                    PC->SubmitDevTest(ELDDevTestOp::SetDummyInfiniteHealth, 0, Reason);
                }
                else { PC->Navigation->AttackUnit(Target->Handle, Target->ObservationEpoch); }
                NextOrder = Now + 1.;
            }
            return true;
        }
        FLDContenderLifeRead Life;
        ALDCharacter* Body = nullptr;
        FString Error;
        if (!Mode->ReadContenderLife(Mode->GetMatchContext(), TargetId, Life, Error)) { return true; }
        Mode->ResolveBody(Mode->GetMatchContext(), Life.Body, Body);
        if (!Body || !Body->GetCapsuleComponent()) { return true; }
        const FVector Centre = Body->GetCapsuleComponent()->GetComponentLocation();

        if (bSent)
        {
            Capture(*World, Centre);
            if (!bBasicDone)
            {
                for (TObjectIterator<UNiagaraComponent> It; It; ++It)
                {
                    if (It->GetWorld() != World || !It->IsRegistered() || !It->IsActive() || !It->GetAsset()) { continue; }
                    const FString Asset = It->GetAsset()->GetName();
                    if (Asset.StartsWith(TEXT("NS_LDSwing")) || Asset.StartsWith(TEXT("NS_LDTell")))
                    { Step = TEXT("basic attack spawned an attacker trail or windup arc"); return End(false); }
                }
                Report->SetBoolField(TEXT("basic_trail_absent"), true);
                bOwnerHit |= PC->CombatView.Cues.LastDealtAtMs > BaselineDealt && (PC->CombatView.Cues.LastDealtFlags & LDObservation::Critical) != 0;
                bObserved |= Target->RecentHitAgePlusOneMs && Target->RecentHitId.IsValid() && (Target->HitFlags & LDObservation::Critical) != 0;
                Report->SetBoolField(TEXT("basic_owner_critical"), bOwnerHit);
                Report->SetBoolField(TEXT("basic_observer_critical"), bObserved);
                const bool bBasicWound = (Target->HitFlags & LDObservation::BasicWound) != 0;
                Report->SetBoolField(TEXT("basic_observer_wound"), bBasicWound);
                if (bOwnerHit && bObserved && bBasicWound && Frames[0] && Frames[3])
                {
                    FScreenshotRequest::RequestScreenshot(FPaths::Combine(Output, TEXT("BasicCritical.png")), false, false);
                    PC->StopCombatAndOrders();
                    bBasicDone = true;
                    bSent = bObserved = false;
                    NextOrder = Now + .75;
                    return true;
                }
            }
            else
            {
                bObserved |= Target->RecentReactionAgePlusOneMs && Target->RecentReaction == uint8(ELDCombatReaction::Overload);
                Report->SetBoolField(TEXT("q_observer_overload"), bObserved);
                if (bObserved && Frames[1] && Frames[2])
                {
                    if (Target->HitFlags & LDObservation::BasicWound) { Step = TEXT("crafted Q was marked as a basic wound"); return End(false); }
                    if (Frames[1] != Frames[2]) { Step = TEXT("overload components first observed on different frames"); return End(false); }
                    const FString Shot = FPaths::Combine(Output, TEXT("Overload.png"));
                    if (!Report->HasField(TEXT("overload_screenshot")))
                    {
                        FScreenshotRequest::RequestScreenshot(Shot, false, false);
                        Report->SetStringField(TEXT("overload_screenshot"), Shot);
                        PC->StopCombatAndOrders();
                    }
                    if (FPaths::FileExists(Shot) && FPaths::FileExists(FPaths::Combine(Output, TEXT("BasicCritical.png"))))
                    {
                        bOverloadDone = true;
                        NextOrder = Now;
                        return true;
                    }
                    return true;
                }
            }
        }
        if (Now >= NextOrder)
        {
            if (!bBasicDone)
            {
                Step = TEXT("basic attack - waiting for owner, observed critical and strike VFX");
                if (!bSent) { BaselineDealt = PC->CombatView.Cues.LastDealtAtMs; }
                PC->Navigation->AttackUnit(Target->Handle, Target->ObservationEpoch);
            }
            else
            {
                Step = TEXT("targeted fire + shock Q - waiting for observed overload and both explosions");
                FLDCombatTarget Aim;
                Aim.Kind = ELDCombatTargetKind::Unit;
                Aim.Observed = Target->Handle;
                Aim.ObservationEpoch = Target->ObservationEpoch;
                const FVector Feet = Target->FeetCm;
                PC->ActivateCombatEntry(ELDCombatEntry::Q, &Aim, &Feet);
                ELDCombatEntry Armed;
                if (PC->ReadArmedCombatEntry(Armed) && Armed == ELDCombatEntry::Q) { PC->ConfirmArmedEntry(Aim, &Feet); }
            }
            bSent = true;
            NextOrder = Now + 3.;
        }
        return true;
    }
};

// This scenario survives the two controller replacements by finding the current owner's controller each tick.
struct FPracticeRoomProbe
{
    TWeakObjectPtr<UGameInstance> Instance;
    FString Output, Role;
    TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
    double Deadline = 0, LastAction = -1000., FirstCastAt = 0;
    int64 InitialPoints = 0, CastMomentum = 0;
    uint32 ReceiptCursor = 0;
    uint32 LobbyGeneration = 0, FieldGeneration = 0, ReturnGeneration = 0;
    int32 FieldStep = 0;
    double MenuOpenedAt = 0.;
    bool bScreenshotRequested = false;
    bool bMenuChecked = false, bFieldChecked = false, bPointsRequested = false, bReadyFile = false;
    bool bIsolationChecked = false, bResult = false;
    bool bSawOwnBlood = false, bSawTargetBlood = false, bDeathPairScreenshotRequested = false;
    int64 IncomingBefore = 0, OutgoingBefore = 0;
    double FirstAttackAt = -1., AllDeathDecalsAt = -1.;
    int32 MonsterStep = 0, MonsterCamp = INDEX_NONE;
    double MonsterDeadline = 0., MonsterDeathAt = 0., MonsterArrivedAt = 0., NextMonsterOrder = 0.;
    bool bMonsterEngaged = false, bMonsterStruck = false, bMonsterAttackCue = false, bMonsterCastCue = false;
    bool bMonsterShotRequested = false, bMonstersChecked = false;
    // P4-C: the 后街练功场 strip and its three toggles, driven through the strip's own buttons.
    bool bTogglesChecked = false, bStripChecked = false, bBudgetChecked = false;
    bool bSawDuelOn = false, bSawDuelOff = false, bSawReset = false, bSawStill = false, bSawFight = false;
    int32 BudgetStep = 0;
    double StripSince = 0.;
    // Phase 4R 模拟持章冲圈 AI: the mode seen with its ring, the host's watch of a round, and the teardown seen.
    bool bSawRunner = false, bSawRunnerOff = false, bRunnerWatched = false, bRunnerCarried = false;
    double RunnerSince = 0., RunnerRingSince = 0., RunnerMovedCm = 0.;

    bool IsHost() const { return Role == TEXT("Host"); }
    bool IsCaster() const { return Role == TEXT("Client1"); }
    FString File(const FString& Name) const { return FPaths::Combine(Output, Name + TEXT(".json")); }
    bool Exists(const FString& Name) const { return FPaths::FileExists(File(Name)); }
    bool All(const FString& Phase) const
    { return Exists(TEXT("Host-") + Phase) && Exists(TEXT("Client1-") + Phase) && Exists(TEXT("Client2-") + Phase); }
    bool CanSend(double Now)
    {
        if (Now - LastAction < 1.) { return false; }
        LastAction = Now;
        return true;
    }
    void Mark(const FString& Phase)
    {
        if (Exists(Role + TEXT("-") + Phase)) { return; }
        auto Note = MakeShared<FJsonObject>();
        Note->SetStringField(TEXT("role"), Role);
        Note->SetStringField(TEXT("stage"), Phase);
        Save(Note, File(Role + TEXT("-") + Phase));
        UE_LOG(LogLDTest, Display, TEXT("LD_PRACTICE_ROOM_PROBE role=%s stage=%s"), *Role, *Phase);
    }
    bool End(bool Passed, const FString& Detail)
    {
        Report->SetBoolField(TEXT("passed"), Passed);
        Report->SetStringField(TEXT("role"), Role);
        Report->SetStringField(TEXT("detail"), Detail);
        Report->SetNumberField(TEXT("field_step"), FieldStep);
        Report->SetNumberField(TEXT("lobby_generation"), LobbyGeneration);
        Report->SetNumberField(TEXT("field_generation"), FieldGeneration);
        Report->SetNumberField(TEXT("return_generation"), ReturnGeneration);
        bResult = Save(Report, File(Role));
        if (!Passed || !bResult)
        {
            UE_LOG(LogLDTest, Error, TEXT("LD_PRACTICE_ROOM_PROBE role=%s failed: %s"), *Role, *Detail);
            FPlatformMisc::RequestExitWithStatus(false, 2);
            return false;
        }
        return true;
    }
    bool CheckConcurrentVfx(ALDPlayerController& PC, const FLDLobbyView& Lobby, double Now)
    {
        UWorld* World = PC.GetWorld();
        TArray<FGuid> Humans;
        for (const auto& Member : Lobby.Members)
        {
            if (Member.Kind == ELDContenderKind::Human) { Humans.Add(Member.ContenderId); }
        }
        Humans.Sort();
        const int32 Local = Humans.IndexOfByKey(PC.OwnerState.ContenderId);
        if (Humans.Num() != 3 || Local == INDEX_NONE) { return End(false, TEXT("Concurrent VFX requires three distinct owners.")); }
        // P4-C: the humans hurt one another only with 好友斗牛 PK on.
        const ALDPracticeRoomState* Room = ALDPracticeRoomState::Find(World);
        if (!Room || !Room->bDuel)
        {
            ELDGrowthReason Refusal;
            if (IsHost() && CanSend(Now)) { PC.SubmitDevTest(ELDDevTestOp::SetPracticeDuel, 1, Refusal); }
            return true;
        }
        const FString Site = File(TEXT("VfxSite"));
        if (IsHost() && !FPaths::FileExists(Site))
        {
            const FVector Centre = PC.GetPawn()->GetActorLocation() - FVector(0, 0, 90);
            auto Note = MakeShared<FJsonObject>();
            Note->SetStringField(TEXT("foot"), Centre.ToString());
            if (!Save(Note, Site)) { return End(false, TEXT("Could not publish the combat staging point.")); }
        }
        if (!Exists(Role + TEXT("-VfxPositioned")))
        {
            FString Text;
            TSharedPtr<FJsonObject> Note;
            if (!FFileHelper::LoadFileToString(Text, *Site) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Note))
            { return true; }
            FVector Centre;
            FString Foot;
            if (!Note->TryGetStringField(TEXT("foot"), Foot) || !Centre.InitFromString(Foot))
            { return End(false, TEXT("Invalid combat staging point.")); }
            const FVector Offset[] = {{0, 0, 0}, {190, 0, 0}, {85, 165, 0}};
            const FVector Destination = Centre + Offset[Local];
            if (FVector::Dist2D(PC.GetPawn()->GetActorLocation(), Destination) > 60.)
            {
                if (PC.Navigation && PC.CanWorldCommand() && CanSend(Now)) { PC.Navigation->Navigate(Destination); }
                return true;
            }
            PC.StopCombatAndOrders();
            Mark(TEXT("VfxPositioned"));
        }
        if (!All(TEXT("VfxPositioned"))) { return true; }
        if (!Exists(Role + TEXT("-MutualVfx")))
        {
            const auto* View = PC.LocalView();
            if (!View || !PC.Navigation || !PC.CanWorldCommand()) { return true; }
            const auto Read = View->ReadObservedFrame();
            if (Read.Status != ELDObservedViewStatus::Current || !Read.Frame) { return true; }
            const FGuid TargetId = Humans[(Local + 1) % Humans.Num()];
            const auto* Target = Read.Frame->Units.FindByPredicate([&](const auto& U) { return U.ContenderId == TargetId; });
            if (!Target) { return true; }
            if (FirstAttackAt < 0.)
            {
                IncomingBefore = PC.CombatView.Cues.LastHitAtMs;
                OutgoingBefore = PC.CombatView.Cues.LastDealtAtMs;
                FirstAttackAt = Now;
                Mark(TEXT("VfxArmed"));
            }
            if (!All(TEXT("VfxArmed"))) { return true; }
            const bool bIncoming = PC.CombatView.Cues.LastHitAtMs > IncomingBefore
                && (PC.CombatView.Cues.LastHitFlags & LDObservation::BasicWound);
            const bool bOutgoing = PC.CombatView.Cues.LastDealtAtMs > OutgoingBefore;
            for (TObjectIterator<UNiagaraComponent> It; It; ++It)
            {
                if (It->GetWorld() != World || !It->IsActive() || !It->GetAsset() || It->GetAsset()->GetName() != TEXT("飞血1"))
                { continue; }
                const FVector At = It->GetComponentLocation();
                const double OwnDistance = FVector::Dist2D(At, PC.GetPawn()->GetActorLocation());
                const double TargetDistance = FVector::Dist2D(At, Target->FeetCm);
                bSawOwnBlood |= OwnDistance < 80. && OwnDistance < TargetDistance;
                bSawTargetBlood |= TargetDistance < 80. && TargetDistance < OwnDistance;
            }
            if (bIncoming && bOutgoing && bSawOwnBlood && bSawTargetBlood)
            {
                PC.StopCombatAndOrders();
                Report->SetBoolField(TEXT("mutual_basic_blood"), true);
                Mark(TEXT("MutualVfx"));
                return true;
            }
            if (CanSend(Now)) { PC.Navigation->AttackUnit(Target->Handle, Target->ObservationEpoch); }
            return true;
        }
        if (!All(TEXT("MutualVfx"))) { return true; }
        if (IsHost() && !Exists(TEXT("Host-DeathPairSent")))
        {
            auto* GS = World->GetGameState<ALDGameState>();
            auto* Body = Cast<ALDCharacter>(PC.GetPawn());
            if (!GS || !Body) { return End(false, TEXT("No host body for the simultaneous presentation fixture.")); }
            const FVector Foot = Body->GetActorLocation() - FVector(0, 0, Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
            // Two nearby deaths and two at identical coordinates, through the real RPC in one authority frame.
            const FVector Close = Foot - FVector(145, 0, 0);
            const FVector Same = Foot + FVector(145, 0, 0);
            GS->MulticastPlayerDeathFx(Close - FVector(24, 0, 0), FVector::UpVector, FVector::ForwardVector);
            GS->MulticastPlayerDeathFx(Close + FVector(24, 0, 0), FVector::UpVector, -FVector::ForwardVector);
            GS->MulticastPlayerDeathFx(Same, FVector::UpVector, FVector::ForwardVector);
            GS->MulticastPlayerDeathFx(Same, FVector::UpVector, FVector::ForwardVector);
            Mark(TEXT("DeathPairSent"));
        }
        if (!Exists(TEXT("Host-DeathPairSent"))) { return true; }
        if (!Exists(Role + TEXT("-ConcurrentVfx")))
        {
            TArray<FVector, TInlineAllocator<4>> Positions;
            int32 Decals = 0;
            for (TActorIterator<ALDPlayerDeathFx> It(World); It; ++It)
            {
                auto* Fx = Cast<UNiagaraComponent>(It->GetRootComponent());
                if (!Fx || !Fx->IsActive() || !Fx->GetAsset() || Fx->GetAsset()->GetName() != TEXT("NS_Blood_Hit1")) { continue; }
                Positions.Add(Fx->GetComponentLocation());
                const int32 Particles = ReadDeathParticles(*Fx).Decals;
                if (Particles > 1) { return End(false, TEXT("A single death spawned more than one decal.")); }
                if (Particles == 1) { ++Decals; }
            }
            if (Positions.Num() > 4) { return End(false, TEXT("Death cues created more than four effects.")); }
            if (Positions.Num() == 4 && Decals == 4)
            {
                Positions.Sort([](const FVector& A, const FVector& B) { return A.X < B.X; });
                const double CloseDistance = FVector::Dist(Positions[0], Positions[1]);
                const double SameDistance = FVector::Dist(Positions[2], Positions[3]);
                if (!FMath::IsNearlyEqual(CloseDistance, 48., 2.) || SameDistance > 1.
                    || FVector::Dist(Positions[1], Positions[2]) < 250.)
                { return End(false, TEXT("Concurrent death effects did not preserve both pairs of world positions.")); }
                Report->SetNumberField(TEXT("concurrent_death_fx"), Positions.Num());
                Report->SetNumberField(TEXT("concurrent_death_decals"), Decals);
                Report->SetNumberField(TEXT("close_death_separation_cm"), CloseDistance);
                Report->SetNumberField(TEXT("same_death_separation_cm"), SameDistance);
                if (IsHost())
                {
                    if (AllDeathDecalsAt < 0.) { AllDeathDecalsAt = World->GetTimeSeconds(); }
                    if (World->GetTimeSeconds() - AllDeathDecalsAt < 1.3) { return true; }
                    const FString Shot = FPaths::Combine(Output, TEXT("ConcurrentDeathDecals.png"));
                    if (!FPaths::FileExists(Shot))
                    {
                        if (!bDeathPairScreenshotRequested)
                        {
                            FScreenshotRequest::RequestScreenshot(Shot, false, false);
                            bDeathPairScreenshotRequested = true;
                        }
                        return true;
                    }
                }
                Mark(TEXT("ConcurrentVfx"));
            }
        }
        return true;
    }
    // Phase 4R (every role): this role's painted ring of 模拟持章冲圈 AI is the final's delivery radius (TURF.DeliveryRadiusCm)
    // at the replicated centre and its runner one of the room's AI seats; the host also checks the route band and that the
    // runner is a registered dummy seat. False only once End reported a failure.
    bool CheckRunnerRing(ALDPlayerController& PC, const ALDPracticeRoomState& Room, const ALDShowdownRingMarker& Painted)
    {
        TSharedPtr<const FLDDemoContentSnapshot> Approved;
        FString Refusal;
        if (!LDDemoEntry::LoadRuntimeContent(Approved, Refusal) || !Approved)
        { return End(false, Refusal.IsEmpty() ? FString(TEXT("No approved content for the emblem runner check.")) : Refusal); }
        const FLDDemoRational& Radius = Approved->Get().Parameters.TurfDeliveryRadiusCm;
        const double ApprovedCm = Radius.Denominator > 0 ? double(Radius.Numerator) / double(Radius.Denominator) : 0.;
        const auto* GS = PC.GetWorld()->GetGameState<ALDGameState>();
        const bool bAI = GS && GS->DemoLobby.Members.ContainsByPredicate([&Room](const FLDLobbyMember& M)
            { return M.ContenderId == Room.Runner && M.Kind == ELDContenderKind::OpponentAI; });
        Report->SetNumberField(TEXT("practice_runner_ring_cm"), Painted.GetSafeRadius());
        Report->SetNumberField(TEXT("practice_runner_ring_data_cm"), ApprovedCm);
        Report->SetBoolField(TEXT("practice_runner_ai"), bAI);
        if (!(ApprovedCm > 0.) || !FMath::IsNearlyEqual(Painted.GetSafeRadius(), ApprovedCm, .5)
            || !FMath::IsNearlyEqual(double(Room.RingRadiusCm), ApprovedCm, .5) || !Painted.GetCentre().Equals(Room.RingCentreCm, 1.) || !bAI)
        {
            return End(false, FString::Printf(TEXT("The emblem runner's ring is %.1f cm (approved %.1f cm) or its runner is no AI seat."),
                Painted.GetSafeRadius(), ApprovedCm));
        }
        if (IsHost())
        {
            const auto* Mode = PC.GetWorld()->GetAuthGameMode<ALDVFXTestGameMode>();
            const FVector RouteStart = Mode ? Mode->GetRunnerLoop().GetStart() : FVector::ZeroVector;
            Report->SetNumberField(TEXT("practice_runner_span_cm"), FVector::Dist2D(RouteStart, Room.RingCentreCm));
            if (!Mode || !Mode->IsDummy(Room.Runner) || !Mode->GetRunnerLoop().IsActive()
                || !LDPracticeRoom::IsRunnerSpan(RouteStart, Room.RingCentreCm))
            { return End(false, TEXT("The emblem runner is not a registered dummy seat, or its ring lies outside the route band.")); }
        }
        return true;
    }
    // Phase 4R (host): watches 模拟持章冲圈 AI for at most 30 s, until the runner carried its badge and a round finished
    // (delivered, interrupted, killed or expired). False only once End reported a failure; bRunnerWatched when done.
    bool WatchRunner(ALDPlayerController& PC, const ALDPracticeRoomState& Room, double Now)
    {
        if (RunnerSince == 0.) { RunnerSince = Now; }
        const auto* Mode = PC.GetWorld()->GetAuthGameMode<ALDVFXTestGameMode>();
        if (!Mode || !Mode->GetRunnerLoop().IsActive()) { return End(false, TEXT("The emblem runner's loop is not running.")); }
        FLDCombatBodyRef RunnerBody;
        FVector RunnerFoot = FVector::ZeroVector;
        if (Mode->ReadLivingBody(Room.Runner, RunnerBody, RunnerFoot))
        { RunnerMovedCm = FMath::Max(RunnerMovedCm, FVector::Dist2D(RunnerFoot, Mode->GetRunnerLoop().GetStart())); }
        bRunnerCarried |= Room.RunnerPhase == ELDPracticeRunnerPhase::Run || Room.RunnerPhase == ELDPracticeRunnerPhase::Read
            || Room.RunnerDeliveries > 0 || Room.RunnerOutcome == ELDPracticeRunnerOutcome::Interrupted;
        if (!(bRunnerCarried && Room.RunnerFinished > 0) && Now - RunnerSince < 30.) { return true; }
        const TCHAR* Outcome = Room.RunnerOutcome == ELDPracticeRunnerOutcome::Delivered ? TEXT("delivered")
            : Room.RunnerOutcome == ELDPracticeRunnerOutcome::Interrupted ? TEXT("interrupted")
            : Room.RunnerOutcome == ELDPracticeRunnerOutcome::Killed ? TEXT("killed")
            : Room.RunnerOutcome == ELDPracticeRunnerOutcome::Expired ? TEXT("expired") : TEXT("none");
        Report->SetBoolField(TEXT("practice_runner_carried"), bRunnerCarried);
        Report->SetNumberField(TEXT("practice_runner_rounds"), Room.RunnerFinished);
        Report->SetNumberField(TEXT("practice_runner_deliveries"), Room.RunnerDeliveries);
        Report->SetNumberField(TEXT("practice_runner_moved_cm"), RunnerMovedCm);
        Report->SetStringField(TEXT("practice_runner_outcome"), Outcome);
        if (!bRunnerCarried) { return End(false, TEXT("The emblem runner never picked up its badge.")); }
        bRunnerWatched = true;
        return true;
    }
    // Phase 4R (Client2): after L16 -> L8 the contender stands at exactly L8: the level, its threshold XP and exactly the
    // points L8 earns, all unspent (the rebuild refunded every allocation). False only once End reported a failure.
    bool CheckDowngrade(const FLDProgressionView& Own)
    {
        TSharedPtr<const FLDDemoContentSnapshot> Approved;
        FString Refusal;
        if (!LDDemoEntry::LoadRuntimeContent(Approved, Refusal) || !Approved)
        { return End(false, Refusal.IsEmpty() ? FString(TEXT("No approved content for the downgrade check.")) : Refusal); }
        int64 Earned = 0;
        const bool bEarned = LDProgression::EarnedPoints(Approved->Get(), Own.Level, Own.CumulativeXP, Earned) == ELDGrowthReason::None;
        const bool bExactXP = Own.CumulativeXP == Own.LevelThresholdXP;
        Report->SetNumberField(TEXT("practice_budget_downgrade_level"), Own.Level);
        Report->SetBoolField(TEXT("practice_budget_downgrade_exact_xp"), bExactXP);
        Report->SetNumberField(TEXT("practice_budget_downgrade_points"), double(Own.UnspentPoints));
        Report->SetNumberField(TEXT("practice_budget_downgrade_points_expected"), bEarned ? double(Earned) : -1.);
        if (Own.Level != LDPracticeRoom::BudgetLevels[0] || !bExactXP || !bEarned || Own.UnspentPoints != Earned || Own.ShopSpentPoints != 0)
        {
            return End(false, FString::Printf(TEXT("L16 -> L8 left level %u, %lld XP (threshold %lld), %lld unspent points (L8 earns %lld)."),
                uint32(Own.Level), Own.CumulativeXP, Own.LevelThresholdXP, Own.UnspentPoints, Earned));
        }
        return true;
    }
    // P4-C (every role): the strip shows its three toggles (the room ones for the host only); Client2 runs its 连招 cycle
    // (L8 → 无限连招 → L8 → L16 → L8: the real level, then unlimited, then real cooldowns again, then up to L16 and, Phase 4R,
    // back down to exactly L8); the host turns 好友斗牛 on and off, resets the block once and switches the sparring to 木桩, back
    // to 野怪反击, to 模拟持章冲圈 AI (Phase 4R: a round watched) and back to 野怪反击, and every role sees each room state replicate.
    // False only once End reported a failure; bTogglesChecked when this role is done.
    bool CheckToggles(ALDPlayerController& PC, double Now)
    {
        ULDDevTestPanel* Panel = PC.HUDUI ? PC.HUDUI->DevTestPanel.Get() : nullptr;
        if (!Panel) { return End(false, TEXT("The practice field has no strip panel.")); }
        const auto Button = [Panel](const TCHAR* Name) { return Cast<ULDCommandButton>(Panel->GetWidgetFromName(Name)); };
        const ALDPracticeRoomState* Room = ALDPracticeRoomState::Find(PC.GetWorld());
        if (!bStripChecked)
        {
            if (StripSince == 0.) { StripSince = Now; }
            UWidget* Strip = Panel->GetWidgetFromName(TEXT("PracticeStrip"));
            ULDWorkshop* Page = PC.HUDUI->Workshop.Get();
            if (Page && Page->IsOpen() && CanSend(Now)) { PC.HUDUI->ToggleWorkshop(); }
            if (!Strip || !Strip->IsVisible() || !Room)
            {
                if (Now - StripSince > 20.) { return End(false, TEXT("The practice strip never showed.")); }
                return true;
            }
            for (const TCHAR* Name : {TEXT("PracticeBudget0"), TEXT("PracticeBudget1"), TEXT("PracticeBudget2"), TEXT("PracticeSparring0"),
                TEXT("PracticeSparring1"), TEXT("PracticeSparring2"), TEXT("PracticeReset"), TEXT("PracticeDuel")})
            {
                if (!Button(Name)) { return End(false, FString::Printf(TEXT("The practice strip lacks %s."), Name)); }
            }
            // Phase 4R: 模拟持章冲圈 AI is offered like the other room toggles, to the host only.
            if (Button(TEXT("PracticeReset"))->GetIsEnabled() != IsHost() || Button(TEXT("PracticeDuel"))->GetIsEnabled() != IsHost()
                || Button(TEXT("PracticeSparring2"))->GetIsEnabled() != IsHost() || !Button(TEXT("PracticeBudget1"))->GetIsEnabled())
            { return End(false, TEXT("The practice strip's room toggles (the emblem runner included) are not host-only.")); }
            if (Room->Sparring != ELDPracticeSparring::MonstersFightBack || Room->bDuel || Room->RunnerPhase != ELDPracticeRunnerPhase::Off)
            { return End(false, TEXT("The practice room did not start with monsters fighting back, the duel off and no emblem runner.")); }
            bStripChecked = true;
            Report->SetBoolField(TEXT("practice_strip"), true);
            Mark(TEXT("Strip"));
        }
        if (!All(TEXT("Strip")) || !Room) { return true; }
        // Every role watches the room state replicate in order.
        bSawDuelOn |= Room->bDuel;
        bSawDuelOff |= bSawDuelOn && !Room->bDuel;
        bSawReset |= Room->ResetSerial > 0;
        bSawStill |= Room->Sparring == ELDPracticeSparring::Dummies;
        bSawFight |= bSawStill && Room->Sparring == ELDPracticeSparring::MonstersFightBack;
        if (bSawDuelOn) { Mark(TEXT("DuelOn")); }
        if (bSawStill) { Mark(TEXT("Still")); }
        // Phase 4R: every role sees 模拟持章冲圈 AI with its ring painted locally, then its teardown (no ring, no badge).
        const ALDShowdownRingMarker* RunnerRing = Room->GetRingMarker();
        if (!bSawRunner && bSawFight && Room->Sparring == ELDPracticeSparring::EmblemRunner)
        {
            if (RunnerRingSince == 0.) { RunnerRingSince = Now; }
            if (Room->Runner.IsValid() && RunnerRing && RunnerRing->GetGeneration() == Room->RunnerSerial)
            {
                if (!CheckRunnerRing(PC, *Room, *RunnerRing)) { return false; }
                bSawRunner = true;
                Mark(TEXT("Runner"));
            }
            else if (Now - RunnerRingSince > 20.) { return End(false, TEXT("The emblem runner's ring was never painted.")); }
        }
        if (bSawRunner && !bSawRunnerOff && Room->Sparring == ELDPracticeSparring::MonstersFightBack
            && Room->RunnerPhase == ELDPracticeRunnerPhase::Off && !Room->bBadgeShown && !RunnerRing)
        {
            bSawRunnerOff = true;
            Report->SetBoolField(TEXT("practice_runner_teardown"), true);
        }
        if (IsHost())
        {
            if (!bSawDuelOn) { if (CanSend(Now)) { Button(TEXT("PracticeDuel"))->OnClicked.Broadcast(); } return true; }
            if (!All(TEXT("DuelOn"))) { return true; }
            if (!bSawDuelOff) { if (CanSend(Now)) { Button(TEXT("PracticeDuel"))->OnClicked.Broadcast(); } return true; }
            if (!bSawReset) { if (CanSend(Now)) { Button(TEXT("PracticeReset"))->OnClicked.Broadcast(); } return true; }
            if (!bSawStill) { if (CanSend(Now)) { Button(TEXT("PracticeSparring0"))->OnClicked.Broadcast(); } return true; }
            if (!All(TEXT("Still"))) { return true; }
            if (!bSawFight) { if (CanSend(Now)) { Button(TEXT("PracticeSparring1"))->OnClicked.Broadcast(); } return true; }
            if (!bSawRunner)
            {
                if (Room->Sparring != ELDPracticeSparring::EmblemRunner && CanSend(Now)) { Button(TEXT("PracticeSparring2"))->OnClicked.Broadcast(); }
                return true;
            }
            if (!All(TEXT("Runner"))) { return true; }
            if (!bRunnerWatched)
            {
                if (!WatchRunner(PC, *Room, Now)) { return false; }
                if (!bRunnerWatched) { return true; }
            }
            if (!bSawRunnerOff)
            {
                if (Room->Sparring == ELDPracticeSparring::EmblemRunner && CanSend(Now)) { Button(TEXT("PracticeSparring1"))->OnClicked.Broadcast(); }
                return true;
            }
        }
        if (Role == TEXT("Client2") && !bBudgetChecked)
        {
            const FLDProgressionView* Own = PC.ReadOwnProgression();
            if (!Own) { return true; }
            const bool bUnlimited = PC.CombatView.bUnlimitedSkills;
            const int64 CheckLevel = LDPracticeRoom::BudgetLevels[0], TopLevel = LDPracticeRoom::BudgetLevels[1];
            const TCHAR* Next = BudgetStep == 1 ? TEXT("PracticeBudget0") : BudgetStep == 3 ? TEXT("PracticeBudget2") : TEXT("PracticeBudget1");
            const bool bDone = BudgetStep == 1 ? bUnlimited
                : BudgetStep == 3 ? !bUnlimited && Own->Level >= TopLevel
                : BudgetStep == 4 ? !bUnlimited && Own->Level == CheckLevel
                : !bUnlimited && Own->Level >= CheckLevel;
            if (!bDone) { if (CanSend(Now)) { Button(Next)->OnClicked.Broadcast(); } return true; }
            if (BudgetStep == 0) { Report->SetNumberField(TEXT("practice_budget_level"), Own->Level); }
            if (BudgetStep == 3) { Report->SetNumberField(TEXT("practice_budget_peak_level"), Own->Level); }
            if (BudgetStep == 4 && !CheckDowngrade(*Own)) { return false; }
            if (++BudgetStep < 5) { return true; }
            bBudgetChecked = true;
        }
        if (!bSawDuelOff || !bSawReset || !bSawFight || !bSawRunnerOff) { return true; }
        Report->SetBoolField(TEXT("practice_toggles"), true);
        Report->SetNumberField(TEXT("practice_reset_serial"), Room->ResetSerial);
        bTogglesChecked = true;
        Mark(TEXT("Toggles"));
        return true;
    }
    bool CheckOrdinaryMenu(ALDPlayerController& PC, const FLDLobbyView& Lobby)
    {
        if (Lobby.DevTestSession || !PC.RootUI) { return false; }
        // Uncooked editor-game intentionally retains the developer opt-in. Test denial on the shipped runtime path.
        return !FPlatformProperties::RequiresCookedData()
            || (!PC.ToggleDevTestMenu() && PC.RootUI->ActiveMainPanel() != ELDUIMainPanel::DevTest);
    }
    // App Spec §8 (host only): one monster dummy per camp species stands at its home; the nearest one, provoked, chases and
    // strikes back, dies and stands again after the test dummies' wait. With -LDPracticeCapture the host then walks into
    // the grid for PracticeMonsters.png. False only once End reported a failure; bMonstersChecked when done.
    bool CheckMonsterDummies(ALDPlayerController& PC, double Now)
    {
        UWorld* World = PC.GetWorld();
        auto* Mode = World->GetAuthGameMode<ALDVFXTestGameMode>();
        const ALDCampDirector* Camps = Mode ? Mode->Camps.Get() : nullptr;
        const FLDCampMatchState* State = Camps ? &Camps->GetState() : nullptr;
        if (!State || !State->IsActive() || !PC.GetPawn()) { return End(false, TEXT("The test field has no monster dummies.")); }
        if (Now >= MonsterDeadline && MonsterStep > 0) { return End(false, FString::Printf(TEXT("Monster dummy step %d timed out."), MonsterStep)); }
        const FVector Here = PC.GetPawn()->GetActorLocation();
        if (MonsterStep == 0)
        {
            if (Camps->HasPendingInitialCamps()) { return true; }
            TSharedPtr<const FLDDemoContentSnapshot> Content;
            FString Error;
            if (!LDDemoEntry::LoadRuntimeContent(Content, Error)) { return End(false, Error); }
            TSet<FName> Species;
            for (const FLDDemoMonsterDefinition& Monster : Content->Get().Monsters)
            {
                if (Monster.Tier != ELDDemoCampTier::Boss) { Species.Add(FName(*Monster.Id)); }
            }
            TArray<TSharedPtr<FJsonValue>> Names;
            for (int32 Camp = 0; Camp < State->NumCamps(); ++Camp)
            {
                const FLDCampSpec& Spec = State->GetRoster()->Camps[Camp];
                const FLDCampGroupState& Group = *State->FindCamp(Camp);
                ALDCharacter* Body = nullptr;
                if (Group.Members.Num() != 1 || !Group.Members[0].bAlive || Group.SelectedSpecies != TArray<FName>{Spec.MonsterId}
                    || Mode->ResolveBody(Mode->GetMatchContext(), Group.Members[0].Body, Body) != ELDCommitReject::None || !Body
                    || FVector::Dist2D(Body->GetActorLocation(), Spec.AnchorCm) > 300. || Species.Remove(Spec.MonsterId) != 1)
                { return End(false, FString::Printf(TEXT("Monster dummy %s is not one living body of its species at home."), *Spec.CampId.ToString())); }
                Names.Add(MakeShared<FJsonValueString>(Spec.MonsterId.ToString()));
                if (MonsterCamp == INDEX_NONE || FVector::DistSquared2D(Here, Spec.AnchorCm)
                    < FVector::DistSquared2D(Here, State->GetRoster()->Camps[MonsterCamp].AnchorCm)) { MonsterCamp = Camp; }
            }
            if (!Species.IsEmpty() || State->NumCamps() == 0) { return End(false, TEXT("A camp species has no monster dummy.")); }
            Report->SetArrayField(TEXT("monster_dummies"), Names);
            Report->SetStringField(TEXT("monster_target"), State->GetRoster()->Camps[MonsterCamp].MonsterId.ToString());
            MonsterStep = 1;
            MonsterDeadline = Now + 90.;
        }
        const FLDCampSpec& Spec = State->GetRoster()->Camps[MonsterCamp];
        const FLDCampMemberState& Member = State->FindCamp(MonsterCamp)->Members[0];
        if (MonsterStep == 1)
        {
            bMonsterEngaged |= Member.bAlive && Member.Brain.Phase == ELDCampBrainPhase::Engaged;
            bMonsterStruck |= bMonsterEngaged && PC.OwnerState.Hp < PC.OwnerState.MaxHp;
            const FLDObservedUnitView* Target = nullptr;
            if (const auto* Relay = PC.LocalView())
            {
                const auto Read = Relay->ReadObservedFrame();
                for (int32 Index = 0; Read.Frame && Index < Read.Frame->Units.Num(); ++Index)
                {
                    const FLDObservedUnitView& U = Read.Frame->Units[Index];
                    if (U.Kind != ELDObservedUnitKind::CampMember || U.CreatureId != Spec.CreatureId) { continue; }
                    if (!Target || FVector::DistSquared2D(U.FeetCm, Spec.AnchorCm) < FVector::DistSquared2D(Target->FeetCm, Spec.AnchorCm)) { Target = &U; }
                }
            }
            if (Target)
            {
                bMonsterAttackCue |= Target->ActionCue == ELDObservedActionCue::Attack;
                bMonsterCastCue |= Target->ActionCue == ELDObservedActionCue::Cast;
            }
            if (!Member.bAlive)
            {
                if (!bMonsterEngaged || !bMonsterAttackCue)
                { return End(false, TEXT("The provoked monster dummy died without chasing and striking back.")); }
                PC.StopCombatAndOrders();
                MonsterDeathAt = Now;
                MonsterStep = 2;
                return true;
            }
            if (Now >= NextMonsterOrder)
            {
                NextMonsterOrder = Now + 1.;
                if (Target) { PC.Navigation->AttackUnit(Target->Handle, Target->ObservationEpoch); }
                else { PC.Navigation->Navigate(Spec.AnchorCm); }
            }
            return true;
        }
        if (MonsterStep == 2)
        {
            if (!Member.bAlive) { return true; }
            const double Respawn = Now - MonsterDeathAt;
            if (Member.Life != 2 || Respawn < 2.5 || Respawn > 8.)
            { return End(false, FString::Printf(TEXT("The monster dummy stood again as life %u after %.2f s."), Member.Life, Respawn)); }
            Report->SetBoolField(TEXT("monster_engaged"), bMonsterEngaged);
            Report->SetBoolField(TEXT("monster_attack_cue"), bMonsterAttackCue);
            Report->SetBoolField(TEXT("monster_cast_cue"), bMonsterCastCue);
            Report->SetBoolField(TEXT("monster_struck_host"), bMonsterStruck);
            Report->SetNumberField(TEXT("monster_respawn_s"), Respawn);
            Report->SetBoolField(TEXT("monster_respawned"), true);
            MonsterStep = FParse::Param(FCommandLine::Get(), TEXT("LDPracticeCapture")) ? 3 : 4;
            MonsterArrivedAt = 0;
        }
        if (MonsterStep == 3)
        {
            // The middle of the grid: the Mid and High columns' middle row.
            const FLDCampSpec& First = State->GetRoster()->Camps[0];
            const FVector Centre(First.AnchorCm.X + 2.5 * LDCamp::TestFieldColumnSpacingCm, First.AnchorCm.Y + LDCamp::TestFieldRowSpacingCm,
                First.AnchorCm.Z);
            const FString Shot = FPaths::Combine(Output, TEXT("PracticeMonsters.png"));
            if (MonsterArrivedAt == 0.)
            {
                if (FVector::Dist2D(Here, Centre) > 300.)
                {
                    if (Now >= NextMonsterOrder) { NextMonsterOrder = Now + 2.; PC.Navigation->Navigate(Centre); }
                    return true;
                }
                MonsterArrivedAt = Now;
            }
            if (Now - MonsterArrivedAt < 1.5) { return true; }
            if (!bMonsterShotRequested)
            {
                FScreenshotRequest::RequestScreenshot(Shot, true, false, false, FIntRect(), true);
                bMonsterShotRequested = true;
            }
            if (!FPaths::FileExists(Shot)) { return true; }
            Report->SetStringField(TEXT("monster_screenshot"), Shot);
            MonsterStep = 4;
        }
        bMonstersChecked = MonsterStep == 4;
        return true;
    }

    bool Tick()
    {
        if (bResult)
        {
            if (FPaths::FileExists(FPaths::Combine(Output, TEXT("Finish"))))
            { FPlatformMisc::RequestExitWithStatus(false, 0); return false; }
            return true;
        }
        const double Now = FPlatformTime::Seconds();
        if (Now >= Deadline) { return End(false, TEXT("Timed out waiting for travel, a room marker or an owner projection.")); }
        UGameInstance* GI = Instance.Get();
        auto* PC = GI ? Cast<ALDPlayerController>(GI->GetFirstLocalPlayerController()) : nullptr;
        UWorld* World = PC ? PC->GetWorld() : nullptr;
        const auto* GS = World ? World->GetGameState<ALDGameState>() : nullptr;
        if (!GS || !PC->RootUI || !PC->GetLocalPlayer() || !PC->IsLocalController()
            || !GS->DemoLobby.Generation || GS->DemoLobby.Generation != PC->OwnerState.Match) { return true; }
        const FLDLobbyView& Lobby = GS->DemoLobby;
        const bool bField = ALDVFXTestGameMode::IsTestWorld(World);
        const auto OwnMember = Lobby.Members.FindByPredicate([&](const FLDLobbyMember& M)
        { return M.ContenderId == PC->OwnerState.ContenderId && M.Kind == ELDContenderKind::Human; });
        if (!OwnMember) { return true; }
        if (!bField && Lobby.Phase == ELDMatchPhase::Lobby)
        {
            if (!LobbyGeneration) { LobbyGeneration = Lobby.Generation; }
            if (IsHost() && !bReadyFile) { bReadyFile = Save(MakeShared<FJsonObject>(), File(TEXT("HostReady"))); }
            if (Lobby.Members.Num() != 3 || Lobby.AICount != 0) { return true; }
            if (!FieldGeneration)
            {
                if (!CheckOrdinaryMenu(*PC, Lobby)) { return End(false, TEXT("Ordinary lobby exposed the practice menu.")); }
                Mark(TEXT("Lobby"));
                if (!All(TEXT("Lobby"))) { return true; }
                if (IsHost() && !Lobby.PracticeSelected && CanSend(Now)) { PC->SetPracticeMode(true); }
                if (!Lobby.PracticeSelected) { return true; }
            }
            else
            {
                ReturnGeneration = Lobby.Generation;
                if (ReturnGeneration <= FieldGeneration || Lobby.PracticeSelected || !CheckOrdinaryMenu(*PC, Lobby))
                { return End(false, TEXT("Returning players did not receive a fresh ordinary Lobby.")); }
                Mark(TEXT("Returned"));
                if (!All(TEXT("Returned"))) { return true; }
            }
            if (!IsHost() && !OwnMember->Ready && CanSend(Now)) { PC->SetDemoReady(true); }
            if (IsHost() && Lobby.CanStart && CanSend(Now)) { PC->StartDemoMatch(); }
            return true;
        }
        if (!bField && ReturnGeneration && Lobby.Phase == ELDMatchPhase::Rest && PC->GetPawn())
        {
            if (!CheckOrdinaryMenu(*PC, Lobby) || PC->CombatView.bUnlimitedSkills || Lobby.Members.Num() != 3)
            { return End(false, TEXT("A fresh ordinary match leaked practice settings or exposed its menu.")); }
            Report->SetBoolField(TEXT("cooked_ordinary_menu_blocked"), FPlatformProperties::RequiresCookedData());
            return End(true, TEXT("Three owners returned and started an ordinary match."));
        }
        if (!bField || Lobby.Phase != ELDMatchPhase::Development || !PC->GetPawn() || !Lobby.DevTestSession
            || PC->CombatView.Generation != Lobby.Generation || !PC->ReadOwnProgression()) { return true; }
        if (Lobby.Members.Num() != 9 || Lobby.AICount != 6 || !PC->OwnerState.bActive || OwnMember->Host != IsHost())
        { return End(false, TEXT("Missing practice owner, live body or six dummy seats.")); }
        if (!FieldGeneration)
        {
            FieldGeneration = Lobby.Generation;
            if (World->GetNetMode() != (IsHost() ? NM_ListenServer : NM_Client) || FieldGeneration <= LobbyGeneration)
            { return End(false, TEXT("Unexpected practice net mode or generation.")); }
            TArray<TSharedPtr<FJsonValue>> Ids;
            for (const auto& M : Lobby.Members)
            {
                Ids.Add(MakeShared<FJsonValueString>(M.ContenderId.ToString(EGuidFormats::Digits)));
                if (IsHost())
                {
                    const auto* Mode = World->GetAuthGameMode<ALDVFXTestGameMode>();
                    const auto* Registry = World->GetSubsystem<ULDMapRegistry>();
                    const APlayerStart* Start = Mode ? Mode->SpawnFor(M.ContenderId) : nullptr;
                    const auto* Site = Registry && Start ? Registry->Resolve(Start->PlayerStartTag, Registry->Generation) : nullptr;
                    FLDCombatBodyRef Body; FVector Foot;
                    if (!Site || !Mode->ReadLivingBody(M.ContenderId, Body, Foot)
                        || Mode->IsDummy(M.ContenderId) != (M.Kind == ELDContenderKind::OpponentAI)
                        || FVector::Dist2D(Foot, Site->Position) > 10.)
                    { return End(false, TEXT("A contender lacks a correctly classified living body at the authored start.")); }
                }
            }
            Report->SetArrayField(TEXT("field_ids"), Ids);
            Report->SetStringField(TEXT("owner"), PC->OwnerState.ContenderId.ToString(EGuidFormats::Digits));
            InitialPoints = PC->ReadOwnProgression()->UnspentPoints;
        }
        if (!bMenuChecked)
        {
            if (MenuOpenedAt == 0.)
            {
                if (!PC->ToggleDevTestMenu() || PC->RootUI->ActiveMainPanel() != ELDUIMainPanel::DevTest)
                { return End(false, TEXT("Owner could not open the test panel.")); }
                MenuOpenedAt = Now;
            }
            if (Now - MenuOpenedAt < .2) { return true; }
            auto* Panel = PC->HUDUI ? PC->HUDUI->DevTestPanel.Get() : nullptr;
            auto* Practice = Panel ? Panel->GetWidgetFromName(TEXT("VFXPracticeSection")) : nullptr;
            auto* Picker = Panel ? Cast<UComboBoxString>(Panel->GetWidgetFromName(TEXT("PracticeFeelPicker"))) : nullptr;
            auto* Increase = Panel ? Cast<ULDCommandButton>(Panel->GetWidgetFromName(TEXT("PracticeFeelIncrease"))) : nullptr;
            auto* Decrease = Panel ? Cast<ULDCommandButton>(Panel->GetWidgetFromName(TEXT("PracticeFeelDecrease"))) : nullptr;
            if (!Practice || !Practice->IsVisible() || !Picker || !Picker->IsVisible() || !Increase || !Decrease
                || !Panel->GetWidgetFromName(TEXT("PracticeFeelReset")) || !Panel->GetWidgetFromName(TEXT("PracticeFeelCopy")))
            { return End(false, TEXT("Practice hit-feel controls are missing or hidden.")); }
            const float BeforeFeel = LDHitFeel::Value(Picker->GetSelectedIndex());
            Increase->OnClicked.Broadcast();
            const bool bIncreased = LDHitFeel::Value(Picker->GetSelectedIndex()) > BeforeFeel;
            Decrease->OnClicked.Broadcast();
            if (!bIncreased || !FMath::IsNearlyEqual(LDHitFeel::Value(Picker->GetSelectedIndex()), BeforeFeel))
            { return End(false, TEXT("Practice hit-feel adjustment did not apply and restore.")); }
            if (IsHost() && FParse::Param(FCommandLine::Get(), TEXT("LDPracticeCapture")))
            {
                const FString Shot = FPaths::Combine(Output, TEXT("PracticeMenu.png"));
                if (Now - MenuOpenedAt < 1.) { return true; }
                if (!bScreenshotRequested)
                {
                    FScreenshotRequest::RequestScreenshot(Shot, true, false, false, FIntRect(), true);
                    bScreenshotRequested = true;
                }
                if (!FPaths::FileExists(Shot)) { return true; }
            }
            PC->ToggleDevTestMenu();
            bMenuChecked = true;
            Mark(TEXT("Menu"));
        }
        if (!All(TEXT("Menu"))) { return true; }
        if (IsHost() && !bMonstersChecked)
        {
            if (!CheckMonsterDummies(*PC, Now)) { return false; }
            if (!bMonstersChecked) { return true; }
        }
        ELDGrowthReason Reason;
        if (!Lobby.bVFXDummyInfiniteHealth)
        {
            if (IsHost() && CanSend(Now)) { PC->SubmitDevTest(ELDDevTestOp::SetDummyInfiniteHealth, 1, Reason); }
            return true;
        }
        if (IsCaster() && !bFieldChecked)
        {
            const auto* Q = PC->CombatView.Entries.FindByPredicate([](const FLDCombatEntryView& E){ return E.Entry == ELDCombatEntry::Q; });
            if (!Q || !PC->HUDUI || !PC->HUDUI->ChoicesPanel) { return true; }
            if (FieldStep == 0)
            {
                if (Q->DefinitionId != TEXT("craft_q_self"))
                {
                    if (CanSend(Now)) { PC->HUDUI->ChoicesPanel->SetDelivery(0, TEXT("craft_q_self")); }
                    return true;
                }
                if (Q->NextCooldownMs <= 0) { return End(false, TEXT("The ordinary self skill has no cooldown.")); }
                Report->SetNumberField(TEXT("normal_cooldown_ms"), Q->NextCooldownMs);
                ++FieldStep;
            }
            if (FieldStep == 1)
            {
                if (!bPointsRequested && CanSend(Now))
                { bPointsRequested = PC->SubmitDevTest(ELDDevTestOp::GrantTestPoints, 17, Reason) != 0; }
                if (PC->ReadOwnProgression()->UnspentPoints != InitialPoints + 17) { return true; }
                ++FieldStep;
            }
            if (FieldStep == 2)
            {
                if (!PC->CombatView.bUnlimitedSkills)
                { if (CanSend(Now)) { PC->SubmitDevTest(ELDDevTestOp::SetNoCooldown, 1, Reason); } return true; }
                if (Q->MomentumCostP2 != 0 || Q->NextCooldownMs != 0)
                { return End(false, TEXT("Unlimited skills retained a cooldown or momentum price.")); }
                Mark(TEXT("Enabled")); ++FieldStep;
            }
            if (FieldStep == 3 || FieldStep == 5)
            {
                if (!PC->CanWorldCommand() || !CanSend(Now)) { return true; }
                if (FieldStep == 3) { FirstCastAt = Now; CastMomentum = PC->CombatView.MomentumP2; }
                ReceiptCursor = PC->CombatReceipts.Serial();
                PC->ActivateCombatEntry(ELDCombatEntry::Q);
                ++FieldStep; return true;
            }
            if (FieldStep == 4 || FieldStep == 6)
            {
                const auto* Receipt = PC->CombatReceipts.FindLatestSince(ReceiptCursor, [](const FLDCombatActionReceipt& R)
                { return R.Entry == ELDCombatEntry::Q && (R.Phase == ELDCombatPhase::Released || R.Phase == ELDCombatPhase::Finished || R.Phase == ELDCombatPhase::Rejected); });
                if (!Receipt) { return true; }
                if (Receipt->Phase == ELDCombatPhase::Rejected || Q->NextCooldownMs != 0 || PC->CombatView.MomentumP2 < CastMomentum)
                { return End(false, FString::Printf(TEXT("Unlimited cast rejected or charged, reason %u."), uint32(Receipt->Reject))); }
                if (FieldStep == 6)
                {
                    const double GapMs = (Now - FirstCastAt) * 1000.;
                    Report->SetNumberField(TEXT("two_releases_ms"), GapMs);
                    if (GapMs >= Report->GetNumberField(TEXT("normal_cooldown_ms")))
                    { return End(false, TEXT("The second cast did not beat the normal cooldown.")); }
                }
                ++FieldStep; return true;
            }
            if (FieldStep == 7)
            {
                if (!Exists(TEXT("Host-Isolated")) || !Exists(TEXT("Client2-Isolated"))) { return true; }
                if (PC->CombatView.bUnlimitedSkills)
                { if (CanSend(Now)) { PC->SubmitDevTest(ELDDevTestOp::SetNoCooldown, 0, Reason); } return true; }
                if (Q->NextCooldownMs <= 0) { return End(false, TEXT("Disabling unlimited skills did not restore cooldown.")); }
                ++FieldStep; bFieldChecked = true;
            }
        }
        if (!IsCaster() && !bIsolationChecked && Exists(TEXT("Client1-Enabled")))
        {
            if (PC->CombatView.bUnlimitedSkills || PC->ReadOwnProgression()->UnspentPoints != InitialPoints)
            { return End(false, TEXT("A remote owner's personal test settings leaked to this owner.")); }
            Mark(TEXT("Isolated")); bIsolationChecked = bFieldChecked = true;
        }
        if (bFieldChecked) { Mark(TEXT("FieldChecked")); }
        if (!All(TEXT("FieldChecked"))) { return true; }
        if (!bTogglesChecked)
        {
            if (!CheckToggles(*PC, Now)) { return false; }
            if (!bTogglesChecked) { return true; }
        }
        if (!All(TEXT("Toggles"))) { return true; }
        if (FParse::Param(FCommandLine::Get(), TEXT("LDPracticeConcurrentVfx")))
        {
            if (!CheckConcurrentVfx(*PC, Lobby, Now)) { return false; }
            if (!All(TEXT("ConcurrentVfx"))) { return true; }
        }
        if (IsHost() && CanSend(Now)) { PC->ReturnFromPractice(); }
        return true;
    }
};

bool TickRoom(const TSharedRef<FRoomProbe>& Probe)
{
    if (Probe->ResultWritten && FPaths::FileExists(FPaths::Combine(Probe->Output, TEXT("Finish"))))
    {
        FPlatformMisc::RequestExitWithStatus(false, 0);
        return false;
    }
    auto* Controller = Probe->Controller.Get();
    auto* World = Controller ? Controller->GetWorld() : nullptr;
    const auto* State = World ? World->GetGameState<ALDGameState>() : nullptr;
    auto* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
    const bool TimedOut = FPlatformTime::Seconds() >= Probe->Deadline;
    FString Error;
    bool LocalReady = Controller && World && State && Registry && Registry->Enabled()
        && Controller->IsLocalController() && Controller->GetLocalPlayer()
        && State->DemoLobby.Generation != 0 && State->DemoLobby.Phase == ELDMatchPhase::Lobby
        && Controller->OwnerState.Match == State->DemoLobby.Generation;
    if (LocalReady && Probe->Role == TEXT("Host") && !Probe->ReadyWritten)
    {
        auto Ready = MakeShared<FJsonObject>();
        Ready->SetBoolField(TEXT("ready"), true);
        Ready->SetNumberField(TEXT("generation"), State->DemoLobby.Generation);
        Probe->ReadyWritten = Save(Ready, FPaths::Combine(Probe->Output, TEXT("HostReady.json")));
        if (!Probe->ReadyWritten)
        {
            UE_LOG(LogLDTest, Error, TEXT("LD_DEMO_ROOM_PROBE Could not persist Host readiness."));
            FPlatformMisc::RequestExitWithStatus(false, 2);
            return false;
        }
    }
    if (Probe->ResultWritten && !TimedOut) { return true; }
    if ((!LocalReady || State->DemoLobby.Members.Num() != 3) && !TimedOut) { return true; }

    auto Report = MakeShared<FJsonObject>();
    TArray<TSharedPtr<FJsonValue>> Checks;
    bool Passed = !TimedOut;
    const auto Check = [&](bool Value, const TCHAR* Name)
    {
        auto Row = MakeShared<FJsonObject>();
        Row->SetStringField(TEXT("name"), Name);
        Row->SetBoolField(TEXT("passed"), Value);
        Checks.Add(MakeShared<FJsonValueObject>(Row));
        Passed &= Value;
    };
    Check(!TimedOut, TEXT("Normal owned connection and world reached readiness before the deadline"));
    Check(LocalReady, TEXT("Local player received the authoritative Lobby generation and valid native world"));
    FString Digest;
    Check(LDDemoEntry::VerifyRuntimeFiles(Error, &Digest), TEXT("The actual process validates the compiled content root and native catalog"));
    if (LocalReady)
    {
        Check(UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) == LDDemoEntry::WorldMap,
            TEXT("The connection is in the sole Demo world"));
        const auto* Nav = Cast<ULDDemoNavigationSystem>(World->GetNavigationSystem());
        Check(Nav && Nav->HasApprovedAgent(), TEXT("The same approved navigation agent is configured on this connection"));
        if (Probe->Role == TEXT("Host"))
        {
            const auto* Driver = World->GetNetDriver();
            Check(World->GetNetMode() == NM_ListenServer && Controller->HasAuthority()
                && Driver && Driver->ClientConnections.Num() == 2, TEXT("Listen Host has two real owned client connections"));
        }
        else
        {
            Check(World->GetNetMode() == NM_Client && !Controller->HasAuthority()
                && Controller->GetNetConnection() != nullptr, TEXT("Remote local player is connected through its owning network connection"));
        }
        int32 Hosts = 0;
        TSet<FGuid> Members;
        TArray<TSharedPtr<FJsonValue>> Ids;
        for (const auto& Member : State->DemoLobby.Members)
        {
            Hosts += Member.Host ? 1 : 0;
            Check(Member.Kind == ELDContenderKind::Human && Member.ContenderId.IsValid(),
                TEXT("Roster rows are real human contenders with valid identities"));
            Members.Add(Member.ContenderId);
            Ids.Add(MakeShared<FJsonValueString>(Member.ContenderId.ToString(EGuidFormats::Digits)));
        }
        Check(Members.Num() == 3 && Hosts == 1 && State->DemoLobby.AICount == 0,
            TEXT("Three-human roster has one Host and no fabricated AI bodies"));
        Report->SetArrayField(TEXT("contenders"), Ids);
        Report->SetNumberField(TEXT("generation"), State->DemoLobby.Generation);
        Check(State->DemoLobby.Phase==ELDMatchPhase::Lobby && !State->DemoLobby.CanStart && !State->DemoLobby.StartBlocker.IsEmpty(),
            TEXT("Incomplete gameplay remains explicitly gated"));
        int32 Pawns = 0;
        for (TActorIterator<APawn> It(World); It; ++It) { ++Pawns; }
        Check(Pawns == 0, TEXT("Loading a Lobby does not spawn unregistered gameplay or spectator bodies"));
        Report->SetNumberField(TEXT("pawns"), Pawns);
        TSharedPtr<const FLDDemoContentSnapshot> Catalog;
        FCollisionShape Capsule;
        const auto* Start = Registry->Resolve(TEXT("s00"), Registry->Generation);
        FLDLegalGround Origin, Flag;
        FLDCompletePath Path;
        ELDWorldQueryFailure Failure;
        const bool NavigationReady = LDDemoEntry::LoadRuntimeContent(Catalog, Error)
            && ULDMapRegistry::ContentCapsule(*Catalog, Capsule, Error) && Start
            && Registry->QueryGround(Registry->Revision(), Start->Position, Capsule, Start->Surface, Origin, Failure, Error)
            && Registry->Resolve(FName(*Catalog->Get().World.CaptureId), Registry->Generation)
            && Registry->QueryGround(Registry->Revision(), Registry->Resolve(FName(*Catalog->Get().World.CaptureId), Registry->Generation)->Position,
                Capsule, Registry->Resolve(FName(*Catalog->Get().World.CaptureId), Registry->Generation)->Surface, Flag, Failure, Error)
            && Registry->QueryCompletePath(Registry->Revision(), Origin, Flag, Capsule, Path, Failure, Error);
        Check(NavigationReady, TEXT("This connection resolves real ground and a complete path to the flagpole"));
        if (NavigationReady) { Report->SetNumberField(TEXT("capture_path_cm"), Path.LengthCm); }
    }
    Report->SetBoolField(TEXT("passed"), Passed);
    Report->SetStringField(TEXT("role"), Probe->Role);
    Report->SetStringField(TEXT("catalog_sha256"), Digest);
    Report->SetStringField(TEXT("detail"), Error);
    Report->SetStringField(TEXT("scope"), TEXT("Three real human Lobby connections, native saved-world/agent/ground/path binding and no gameplay activation. Not AI, sparse vision, CMC traversal or a playable match."));
    Report->SetArrayField(TEXT("checks"), Checks);
    Probe->ResultWritten = Save(Report, FPaths::Combine(Probe->Output, Probe->Role + TEXT(".json")));
    UE_LOG(LogLDTest, Display, TEXT("LD_DEMO_ROOM_PROBE role=%s passed=%d"), *Probe->Role, Passed && Probe->ResultWritten);
    if (!Passed || !Probe->ResultWritten)
    {
        FPlatformMisc::RequestExitWithStatus(false, 2);
        return false;
    }
    return true;
}
}

void LDDemoTests::StartWorldRoomProbe(ALDPlayerController& Controller)
{
    const bool bWorn = FParse::Param(FCommandLine::Get(), TEXT("LDPlayerWornVfxProbe"));
    if (bWorn || FParse::Param(FCommandLine::Get(), TEXT("LDPracticeHitVfxProbe")))
    {
        if (!Controller.IsLocalController() || !Controller.GetLocalPlayer()) { return; }
        if (!bWorn && !ALDVFXTestGameMode::IsTestWorld(Controller.GetWorld())) { return; }
        FString Output;
        if (!FParse::Value(FCommandLine::Get(), bWorn ? TEXT("LDPlayerWornVfxOutput=") : TEXT("LDPracticeHitVfxOutput="), Output)
            || !FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Output), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), TEXT("Artifacts")))
            || !IFileManager::Get().MakeDirectory(*Output, true))
        {
            UE_LOG(LogLDTest, Error, TEXT("The player VFX probe requires a project Artifacts output directory."));
            FPlatformMisc::RequestExitWithStatus(false, 2);
            return;
        }
        if (bWorn)
        {
            auto States = MakeShared<FPlayerWornFxProbe>();
            States->Output = Output;
            States->Controller = &Controller;
            States->Deadline = FPlatformTime::Seconds() + 120.;
            FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([States](float){ return States->Tick(); }));
            return;
        }
        auto Hit = MakeShared<FPracticeHitVfxProbe>();
        Hit->Output = Output;
        Hit->Controller = &Controller;
        Hit->Deadline = FPlatformTime::Seconds() + 120.;
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Hit](float){ return Hit->Tick(); }));
        return;
    }
    const bool bPractice = FParse::Param(FCommandLine::Get(), TEXT("LDPracticeRoomProbe"));
    if ((!bPractice && !FParse::Param(FCommandLine::Get(), TEXT("LDDemoWorldRoomProbe"))) || !Controller.IsLocalController()
        || UWorld::RemovePIEPrefix(Controller.GetWorld()->GetOutermost()->GetName()) != LDDemoEntry::WorldMap) { return; }
    auto Probe = MakeShared<FRoomProbe>();
    int32 Timeout = 120;
    FParse::Value(FCommandLine::Get(), TEXT("LDDemoWorldRoomTimeout="), Timeout);
    if (!FParse::Value(FCommandLine::Get(), TEXT("LDDemoWorldRoomOutput="), Probe->Output)
        || !FParse::Value(FCommandLine::Get(), TEXT("LDDemoWorldRoomRole="), Probe->Role)
        || (Probe->Role != TEXT("Host") && Probe->Role != TEXT("Client1") && Probe->Role != TEXT("Client2"))
        || Timeout < 30 || Timeout > 300
        || !FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Probe->Output),
            FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), TEXT("Artifacts"))))
    {
        UE_LOG(LogLDTest, Error, TEXT("LD_DEMO_ROOM_PROBE Invalid isolated test arguments."));
        FPlatformMisc::RequestExitWithStatus(false, 2);
        return;
    }
    if (bPractice)
    {
        static bool bStarted = false;
        if (bStarted) { return; }
        bStarted = true;
        auto Practice = MakeShared<FPracticeRoomProbe>();
        Practice->Instance = Controller.GetGameInstance();
        Practice->Output = Probe->Output;
        Practice->Role = Probe->Role;
        Practice->Deadline = FPlatformTime::Seconds() + Timeout;
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
            [Practice](float) { return Practice->Tick(); }), .1f);
        return;
    }
    Probe->Controller = &Controller;
    Probe->Deadline = FPlatformTime::Seconds() + Timeout;
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
        [Probe](float) { return TickRoom(Probe); }), .1f);
}
#endif
