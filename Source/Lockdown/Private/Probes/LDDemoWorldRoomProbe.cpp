#include "Probes/LDDemoEntryProbe.h"
#include "Core/LDLog.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Combat/LDCombatElements.h"
#include "Character/LDCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Navigation/LDNavigationComponent.h"
#include "Vision/LDWorldViewRelay.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "UObject/UObjectIterator.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/PlatformProperties.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDHUD.h"
#include "UI/LDUIRoot.h"
#include "UnrealClient.h"
#include "Framework/LDPlayerController.h"
#include "Development/LDDemoContentCatalog.h"
#include "Navigation/LDDemoNavigationSystem.h"
#include "Region/LDMapRegistry.h"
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

// Real practice-map attacks. The only fixtures are build choices available in the practice menu.
struct FPracticeHitVfxProbe
{
    TWeakObjectPtr<ALDPlayerController> Controller;
    TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
    FString Output, Step = TEXT("awaiting practice field");
    FGuid TargetId;
    double Deadline = 0, NextOrder = 0;
    bool bPrepared = false, bBasicDone = false, bSent = false, bObserved = false, bOwnerHit = false;
    uint64 Frames[3] = {};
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
            TEXT("/Game/NiagaraExplosion01/Niagaras/Air/N_ExplosionAir_009")
        };
        for (TObjectIterator<UNiagaraComponent> It; It; ++It)
        {
            if (It->GetWorld() != &World || !It->IsRegistered() || !It->IsActive() || !It->GetAsset()) { continue; }
            for (int32 I = bBasicDone ? 1 : 0; I < (bBasicDone ? 3 : 1); ++I)
            {
                if (Frames[I] || It->GetAsset()->GetPackage()->GetName() != Systems[I]) { continue; }
                const double Distance = FVector::Dist(It->GetComponentLocation(), Centre);
                const FString Asset = FPaths::GetCleanFilename(Systems[I]);
                Report->SetNumberField(Asset + TEXT("_distance_cm"), Distance);
                if (Distance > 1.) { continue; }
                Frames[I] = GFrameCounter;
                Report->SetStringField(Asset + TEXT("_system"), Systems[I]);
                Report->SetStringField(Asset + TEXT("_location"), It->GetComponentLocation().ToString());
                Report->SetStringField(Asset + TEXT("_capsule_centre"), Centre.ToString());
                Report->SetNumberField(Asset + TEXT("_frame"), Frames[I]);
            }
        }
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
                bOwnerHit |= PC->CombatView.Cues.LastDealtAtMs > BaselineDealt && (PC->CombatView.Cues.LastDealtFlags & LDObservation::Critical) != 0;
                bObserved |= Target->RecentHitAgePlusOneMs && Target->RecentHitId.IsValid() && (Target->HitFlags & LDObservation::Critical) != 0;
                Report->SetBoolField(TEXT("basic_owner_critical"), bOwnerHit);
                Report->SetBoolField(TEXT("basic_observer_critical"), bObserved);
                if (bOwnerHit && bObserved && Frames[0])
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
                    if (Frames[1] != Frames[2]) { Step = TEXT("overload components first observed on different frames"); return End(false); }
                    const FString Shot = FPaths::Combine(Output, TEXT("Overload.png"));
                    if (!Report->HasField(TEXT("overload_screenshot")))
                    {
                        FScreenshotRequest::RequestScreenshot(Shot, false, false);
                        Report->SetStringField(TEXT("overload_screenshot"), Shot);
                        PC->StopCombatAndOrders();
                    }
                    if (FPaths::FileExists(Shot) && FPaths::FileExists(FPaths::Combine(Output, TEXT("BasicCritical.png"))))
                    { Step = TEXT("real basic critical and crafted overload verified"); return End(true); }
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
    bool CheckOrdinaryMenu(ALDPlayerController& PC, const FLDLobbyView& Lobby)
    {
        if (Lobby.DevTestSession || !PC.RootUI) { return false; }
        // Uncooked editor-game intentionally retains the developer opt-in. Test denial on the shipped runtime path.
        return !FPlatformProperties::RequiresCookedData()
            || (!PC.ToggleDevTestMenu() && PC.RootUI->ActiveMainPanel() != ELDUIMainPanel::DevTest);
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
        if (IsHost() && All(TEXT("FieldChecked")) && CanSend(Now)) { PC->ReturnFromPractice(); }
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
    if (FParse::Param(FCommandLine::Get(), TEXT("LDPracticeHitVfxProbe")))
    {
        if (!Controller.IsLocalController() || !Controller.GetLocalPlayer() || !ALDVFXTestGameMode::IsTestWorld(Controller.GetWorld())) { return; }
        auto Hit = MakeShared<FPracticeHitVfxProbe>();
        if (!FParse::Value(FCommandLine::Get(), TEXT("LDPracticeHitVfxOutput="), Hit->Output)
            || !FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(Hit->Output), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), TEXT("Artifacts")))
            || !IFileManager::Get().MakeDirectory(*Hit->Output, true))
        {
            UE_LOG(LogLDTest, Error, TEXT("LD_PRACTICE_HIT_VFX requires a project Artifacts output directory."));
            FPlatformMisc::RequestExitWithStatus(false, 2);
            return;
        }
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
