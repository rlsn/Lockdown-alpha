#include "Probes/LDNetCreationProbe.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Probes/LDProbeSession.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Character/LDImpactFx.h"
#include "Combat/LDCombatDirector.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Ticker.h"
#include "Development/LDDemoContentIds.h"
#include "Development/LDDevTestProtocol.h"
#include "Dom/JsonObject.h"
#include "Engine/GameViewportClient.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "ImageCore.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Navigation/LDNavigationComponent.h"
#include "UnrealClient.h"
#include "Vision/LDViewTypes.h"
#include "Vision/LDWorldViewRelay.h"

// The creations over a real connection (Scripts/CaptureNetCreations.ps1). The Host runs the scene through its own casts of
// installed cards, a DEV push of the client (ALDCombatDirector::DevKnockback) and the captures' clean field
// (DevClearCreations); before each moment it writes NetMoment-NN.json (what it laid, where, which way, what the client should
// see). The client watches each moment through its own connection only (its observed frame, the proxies its view relay presents,
// its own body), takes four rendered stills of it, and judges what it saw. Named, not anonymous: unity builds merge files.
namespace LDNetCreationDetail
{
// Each moment's stills, in seconds after its marker appears.
constexpr double NetStillOffsets[] = {.15, .6, 1.4, 2.4};
// A moment lasts at least this long on the client (its stills and samples), however soon the next marker comes.
constexpr double NetMomentMinSeconds = 2.6;
// A creation of the moment is the one within this of the marker's centre.
constexpr double NetMatchRadiusCm = 320.;
// A frame step of the own body this long, and over 2.5 walks of the frame, outside a push, is a jump (a correction).
constexpr double NetJumpCm = 60.;
// A creation's line or arrow within this of the authority's is the same pose.
constexpr double NetYawToleranceDeg = 12.;
// The client's stage: the aim captures' sunlit street beside the west-field camp (the room spawns at random).
const FVector NetClientSpot(-6655.5, 2419.2, 1400.);

TArray<TSharedPtr<FJsonValue>> NetVec(const FVector& Value)
{
    return {MakeShared<FJsonValueNumber>(Value.X), MakeShared<FJsonValueNumber>(Value.Y), MakeShared<FJsonValueNumber>(Value.Z)};
}

FVector NetReadVec(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field)
{
    const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
    if (!Object || !Object->TryGetArrayField(Field, Values) || Values->Num() < 2) { return FVector::ZeroVector; }
    return FVector((*Values)[0]->AsNumber(), (*Values)[1]->AsNumber(), Values->Num() > 2 ? (*Values)[2]->AsNumber() : 0.);
}

bool NetKindMatches(const FString& Kind, ELDObservedProjectileLook Look, uint8 Creation)
{
    using ELook = ELDObservedProjectileLook;
    if (Kind == TEXT("wall")) { return Look == ELook::BagWall; }
    if (Kind == TEXT("trap")) { return Look == ELook::FlyerArmed || Look == ELook::FlyerArming; }
    if (Kind == TEXT("board")) { return Look == ELook::Bag && Creation == LDObservation::CreationBoard; }
    if (Kind == TEXT("tape")) { return Look == ELook::CordonTape && Creation == LDObservation::CreationTape; }
    if (Kind == TEXT("stake")) { return Look == ELook::Bag && Creation == LDObservation::CreationStake; }
    return false;
}

// How far a body-sized sphere runs from Foot along Way before static geometry stops it, and whether ground lies under it.
double NetClearRun(UWorld& InWorld, const FVector& Foot, const FVector& Way, double MaxCm, bool& bGround)
{
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDNetClear), false);
    for (TActorIterator<APawn> It(&InWorld); It; ++It) { Query.AddIgnoredActor(*It); }
    FHitResult Hit;
    const FVector Start = Foot + FVector(0, 0, 70);
    const double Run = InWorld.SweepSingleByChannel(Hit, Start, Start + Way * MaxCm, FQuat::Identity, ECC_WorldStatic,
        FCollisionShape::MakeSphere(38.f), Query) ? Hit.Distance : MaxCm;
    bGround = true;
    for (double Along = 100.; Along < Run; Along += 150.)
    {
        FHitResult Floor;
        const FVector Under = Foot + Way * Along;
        if (!InWorld.LineTraceSingleByChannel(Floor, Under + FVector(0, 0, 200), Under - FVector(0, 0, 200), ECC_WorldStatic, Query))
        { bGround = false; break; }
    }
    return Run;
}

FVector NetFootOf(const ACharacter& Body)
{
    return Body.GetActorLocation() - FVector(0, 0, Body.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
}

}

namespace LDDemoTests
{
class FNetCreationProbe : public LDProbeSession::FProbeFiles
{
public:
    static constexpr const TCHAR* ProbeSetupId = TEXT("Net");
    TWeakObjectPtr<ALDPlayerController> Controller;
    FString Role, Error;
    double Deadline = 0, NextCommandAt = 0, NextReadyAt = 0, BlockedSince = 0, NextSkipAt = 0, FieldAt = 0;
    bool Passed = true, Written = false, bJoined = false, bLobbyConfigured = false, bPlaceSent = false;
    double PlaceAt = 0;
    // Consecutive client frames under 100 ms since the client stood on its spot: the scene waits for a steady client, about
    // 10 s without a hitch (its first seconds hitch for over a second while shaders compile, longer than a wall's 0.3 s rise
    // warning, and a lagging client opens each moment late).
    int32 SteadyFrames = 0;
    TArray<TSharedPtr<FJsonValue>> Checks, Moments, Stills;
    enum class EStage : uint8 { Join, Lobby, Field, Run, Done };
    EStage Stage = EStage::Join;

    bool IsHost() const { return Role == TEXT("Host"); }

    bool Check(bool bValue, const TCHAR* CheckId, const FString& Name, const FString& Detail = FString())
    {
        const TSharedRef<FJsonObject> Row = LDProbeReport::AddCheck(Checks, Name, bValue, CheckId);
        if (!Detail.IsEmpty()) { Row->SetStringField(TEXT("detail"), Detail); }
        Passed &= bValue;
        if (!bValue && Error.IsEmpty()) { Error = FString(CheckId) + TEXT(" ") + Name + (Detail.IsEmpty() ? FString() : TEXT(": ") + Detail); }
        return bValue;
    }
    bool Mark(const FString& Name, const TSharedRef<FJsonObject>& Value = MakeShared<FJsonObject>())
    {
        if (LDProbeReport::PublishReady(FPaths::Combine(Output, Name), Value)) { return true; }
        Check(false, ProbeSetupId, TEXT("The scenario could not persist its marker ") + Name);
        return false;
    }
    bool Fail(const TCHAR* CheckId, const FString& Why)
    {
        Check(false, CheckId, Why);
        return Finish();
    }
    // The role report, written whatever it found (the runner reads every failure from it); the process then waits for its release.
    bool Finish()
    {
        if (Written) { return true; }
        if (StillHook.IsValid()) { UGameViewportClient::OnScreenshotCaptured().Remove(StillHook); StillHook.Reset(); }
        if (!IsHost() && Watch.Index >= 0) { CloseMoment(); }
        const TSharedRef<FJsonObject> Report = MakeShared<FJsonObject>();
        Report->SetBoolField(TEXT("passed"), Passed);
        Report->SetStringField(TEXT("role"), Role);
        Report->SetStringField(TEXT("detail"), Error);
        Report->SetBoolField(TEXT("dev_probe"), true);
        Report->SetNumberField(TEXT("stage"), int32(Stage));
        Report->SetArrayField(TEXT("checks"), Checks);
        Report->SetArrayField(TEXT("moments"), Moments);
        Report->SetArrayField(TEXT("stills"), Stills);
        Report->SetBoolField(TEXT("growth_fixture"), FParse::Param(FCommandLine::Get(), TEXT("LDDevGrowthFixture")));
        if (const ALDPlayerController* ReportOwner = Controller.Get())
        {
            Report->SetNumberField(TEXT("generation"), ReportOwner->OwnerState.Match);
            Report->SetNumberField(TEXT("life"), ReportOwner->OwnerState.Life);
        }
        Written = LDProbeReport::Publish(Report, FPaths::Combine(Output, Role + TEXT(".json")));
        UE_LOG(LogLDTest, Display, TEXT("LD_NET_CREATION_PROBE role=%s passed=%d written=%d detail=%s"), *Role, Passed ? 1 : 0, Written ? 1 : 0, *Error);
        if (!Written) { FPlatformMisc::RequestExitWithStatus(false, 2); return false; }
        return true;
    }
    static bool DevOp(ALDPlayerController& PC, ELDDevTestOp Op, int64 Amount, FName Definition = NAME_None, uint8 Slot = 0)
    {
        ELDGrowthReason Reason = ELDGrowthReason::None;
        return PC.SubmitDevTest(Op, Amount, Reason, Definition, Slot, 0) != 0;
    }

    bool Tick()
    {
        const double NetNow = FPlatformTime::Seconds();
        if (Written) { return LDProbeSession::AwaitRelease(Output, IsHost()); }
        if (NetNow >= Deadline)
        {
            return Fail(TEXT("Net"), FString::Printf(TEXT("The scenario did not finish within its deadline (stage %d, host step %d, client moment %d)"),
                int32(Stage), StepIndex, Watch.Index));
        }
        ALDPlayerController* PC = Controller.Get();
        UWorld* NetWorld = PC ? PC->GetWorld() : nullptr;
        if (!PC || !NetWorld) { return Fail(TEXT("Net"), TEXT("The owning controller or its world ended before the scenario finished")); }
        const ALDGameState* Public = NetWorld->GetGameState<ALDGameState>();
        if (!Public) { return true; }
        const UNetDriver* Driver = NetWorld->GetNetDriver();
        const FLDLobbyView& Lobby = Public->DemoLobby;
        if (Stage == EStage::Join)
        {
            return LDProbeSession::TickJoin(*this, *NetWorld, *PC, Lobby, true,
                [&] { return Exists(TEXT("Client1Joined.json")) && Lobby.Members.Num() == 2 && Driver && Driver->ClientConnections.Num() == 1; },
                [&](bool bClaimHost, bool bClaimLinked) { Check(bClaimLinked, TEXT("Net"), bClaimHost
                    ? TEXT("A participating Listen Host with its own local player serves one owning connection")
                    : TEXT("Client1 plays through a real owning remote connection")); },
                [this] { Stage = EStage::Lobby; });
        }
        const bool bLinked = IsHost() ? Driver && Driver->ClientConnections.Num() == 1 : Driver && Driver->ServerConnection != nullptr;
        if (!bLinked) { return Fail(TEXT("Net"), TEXT("The owning connection dropped before the scenario finished")); }
        if (Stage == EStage::Lobby)
        {
            // The R0 rest: both ready, and the Host skips it (its DEV preparation skip).
            if (Lobby.Phase == ELDMatchPhase::Rest)
            {
                if (PC->OwnerState.bCanRestReady && !PC->OwnerState.bRestReady && NetNow >= NextReadyAt) { PC->SubmitRestReady(true); NextReadyAt = NetNow + 1.; }
                if (IsHost() && PC->ReadOwnProgression() && NetNow >= NextSkipAt) { DevOp(*PC, ELDDevTestOp::SkipPreparation, 0); NextSkipAt = NetNow + 1.5; }
            }
            return LDProbeSession::TickLobby(*this, NetNow, *PC, Lobby, {TEXT("Net"), TEXT("The room left the Lobby without opening play: "),
                TEXT("The ordinary lobby Start stays refused with both humans ready: "), 2, true, 30.},
                [this] { Stage = EStage::Field; FieldAt = FPlatformTime::Seconds(); return true; },
                [this, PC]() -> TOptional<bool>
                {
                    // No hotspot: a voted fog, typhoon or swap would move the bodies and hide the creations under the stills.
                    ALDGameMode* HostMode = PC->GetWorld() ? PC->GetWorld()->GetAuthGameMode<ALDGameMode>() : nullptr;
                    if (!HostMode) { return Fail(TEXT("Net"), TEXT("The Listen Host has no authority game mode")); }
                    HostMode->bDevDailyOff = true;
                    return {};
                },
                [](bool) {});
        }
        if (Stage == EStage::Field)
        {
            // The first field life (the R0 rest body is life 1), alive and commanding.
            const ALDCharacter* Own = Cast<ALDCharacter>(PC->GetPawn());
            if (!Own || PC->OwnerState.LifePhase != ELDLifePhase::Alive || !PC->CanWorldCommand()) { return true; }
            if (NetNow - FieldAt < 1.5) { return true; }
            if (IsHost())
            {
                for (const FLDLobbyMember& Member : Lobby.Members) { if (!Member.Host) { ClientId = Member.ContenderId; } }
                if (!Check(ClientId.IsValid(), TEXT("Net"), TEXT("The room holds the owning client's contender"))) { return Finish(); }
                BuildHostSteps();
                StepReadyAt = NetNow + (Steps.IsEmpty() ? 0. : Steps[0].Delay);
            }
            else
            {
                if (!bPlaceSent)
                {
                    ELDGrowthReason Reason = ELDGrowthReason::None;
                    if (NetNow < NextCommandAt) { return true; }
                    NextCommandAt = NetNow + 1.;
                    if (PC->SubmitDevTest(ELDDevTestOp::TeleportToCamera, 0, Reason, NAME_None, 0, 0, LDNetCreationDetail::NetClientSpot) == 0) { return true; }
                    bPlaceSent = true;
                    PlaceAt = NetNow;
                    return true;
                }
                SteadyFrames = FApp::GetDeltaTime() < .1 ? SteadyFrames + 1 : 0;
                // The client's effect pack loaded too: in an uncooked game its async load runs ~20 s, and the first effect
                // that needs it meanwhile waits for it on the game thread (LD_VFX_LATE_SYNC, a multi-second stall).
                const ULDImpactFxSubsystem* ClientFx = NetWorld->GetSubsystem<ULDImpactFxSubsystem>();
                const bool bFxReady = !ClientFx || ClientFx->IsLoaded();
                if (NetNow - PlaceAt < 1.5 || ((SteadyFrames < 300 || !bFxReady) && NetNow - PlaceAt < 90.)) { return true; }
                if (!StillHook.IsValid())
                {
                    StillHook = UGameViewportClient::OnScreenshotCaptured().AddLambda([this](int32 Width, int32 Height, const TArray<FColor>& Bitmap)
                    { OnStill(Width, Height, Bitmap); });
                }
                // A process's first still stalls its game thread ~0.6 s (the first readback and the image encoder's first
                // use); taken inside the first moment it ate the wall's 0.3 s rise warning. One throwaway still first.
                if (!bWarmStillTaken)
                {
                    bWarmStillTaken = true;
                    PendingStill = WarmStillName;
                    FScreenshotRequest::RequestScreenshot(TEXT("LDNetStill.png"), true, false);
                    return true;
                }
                if (!PendingStill.IsEmpty() || FScreenshotRequest::IsScreenshotRequested()) { return true; }
                if (!Mark(TEXT("ClientPlaced.json"))) { return Finish(); }
            }
            Stage = EStage::Run;
            return true;
        }
        if (Stage == EStage::Run) { return IsHost() ? TickHost(NetNow, *PC) : TickClient(NetNow, *PC); }
        return true;
    }

    // ---- Host: the scene, one step at a time (a step returning false is tried again on the next tick).
    struct FStep { double Delay = 0.; TFunction<bool(ALDPlayerController&)> Do; };
    TArray<FStep> Steps;
    int32 StepIndex = 0;
    double StepReadyAt = 0.;
    FGuid ClientId;
    // The current moment's stage: the client's foot, the open way from it (the Host stands along it) and the way square to it.
    FVector StageFoot = FVector::ZeroVector, StageWay = FVector::ForwardVector, StageSide = FVector::RightVector;
    FVector MomentAt = FVector::ZeroVector, MomentAlong = FVector::ZeroVector;
    int32 MomentIndex = -1;
    FString MomentName;
    TSharedPtr<FJsonObject> HostMoment;

    void Then(double Delay, TFunction<bool(ALDPlayerController&)> Do) { Steps.Add({Delay, MoveTemp(Do)}); }

    ALDGameMode* AuthMode(ALDPlayerController& PC) const { return PC.GetWorld() ? PC.GetWorld()->GetAuthGameMode<ALDGameMode>() : nullptr; }
    ALDCombatDirector* DirectorOf(ALDPlayerController& PC) const { ALDGameMode* M = AuthMode(PC); return M ? M->Combat.Get() : nullptr; }
    ALDCharacter* ClientBody(ALDPlayerController& PC) const
    {
        ALDGameMode* M = AuthMode(PC);
        ALDPlayerController* Remote = M ? M->FindContenderController(ClientId) : nullptr;
        return Remote ? Cast<ALDCharacter>(Remote->GetPawn()) : nullptr;
    }
    static ALDCharacter* HostBody(ALDPlayerController& PC) { return Cast<ALDCharacter>(PC.GetPawn()); }
    static FVector HostFoot(ALDPlayerController& PC) { const ALDCharacter* Body = HostBody(PC); return Body ? LDNetCreationDetail::NetFootOf(*Body) : FVector::ZeroVector; }
    static void Aim(ALDPlayerController& PC, const FVector& Point)
    {
        if (PC.Navigation) { PC.Navigation->DevSetAimRay(TPair<FVector, FVector>(Point + FVector(0, 0, 3000.), FVector(0, 0, -1.))); }
    }
    static void CastAt(ALDPlayerController& PC, ELDCombatEntry Entry, const FVector& Point)
    {
        PC.CancelArmedCombat();
        Aim(PC, Point);
        PC.ActivateCombatEntry(Entry);
        PC.ConfirmArmedCombat();
    }
    static bool TeleportHost(ALDPlayerController& PC, const FVector& Foot)
    {
        ELDGrowthReason Reason = ELDGrowthReason::None;
        return PC.SubmitDevTest(ELDDevTestOp::TeleportToCamera, 0, Reason, NAME_None, 0, 0, Foot + FVector(0, 0, 250.)) != 0;
    }
    // The client's foot and an open way from it 6.5 m long with 5.2 m open to one side and 3 m to the other (else any 6 m way).
    bool FindStage(ALDPlayerController& PC)
    {
        ALDCharacter* Remote = ClientBody(PC);
        UWorld* InWorld = PC.GetWorld();
        if (!Remote || !InWorld) { return false; }
        StageFoot = LDNetCreationDetail::NetFootOf(*Remote);
        for (const bool bStrict : {true, false})
        {
            for (int32 Turn = 0; Turn < 16; ++Turn)
            {
                const FVector Way = FVector(1, 0, 0).RotateAngleAxis(Turn * 22.5, FVector::UpVector);
                const FVector Side = FVector::CrossProduct(Way, FVector::UpVector);
                bool bA = false, bB = false, bC = false;
                if (LDNetCreationDetail::NetClearRun(*InWorld, StageFoot, Way, 650., bA) < (bStrict ? 650. : 600.) || !bA) { continue; }
                if (bStrict && (LDNetCreationDetail::NetClearRun(*InWorld, StageFoot, Side, 520., bB) < 520. || !bB
                    || LDNetCreationDetail::NetClearRun(*InWorld, StageFoot, -Side, 300., bC) < 300. || !bC)) { continue; }
                StageWay = Way;
                StageSide = Side;
                return true;
            }
        }
        StageWay = FVector(1, 0, 0);
        StageSide = FVector(0, 1, 0);
        return true;
    }
    // A spot DistanceCm from the client's foot on its own level (the floor there within a step of the foot, the way to it
    // open): the stage's side first, then its other side, then any of 16 ways; the stage's side when none is level. A spot
    // down a ramp would lay its creation well below the client.
    FVector LevelSpot(ALDPlayerController& PC, double DistanceCm) const
    {
        UWorld* InWorld = PC.GetWorld();
        const FVector Fallback = StageFoot + StageSide * DistanceCm;
        if (!InWorld) { return Fallback; }
        TArray<FVector> Ways = {StageSide, -StageSide};
        for (int32 Turn = 0; Turn < 16; ++Turn) { Ways.Add(FVector(1, 0, 0).RotateAngleAxis(Turn * 22.5, FVector::UpVector)); }
        FCollisionQueryParams Query(SCENE_QUERY_STAT(LDNetLevel), false);
        for (TActorIterator<APawn> It(InWorld); It; ++It) { Query.AddIgnoredActor(*It); }
        for (const FVector& Way : Ways)
        {
            bool bGround = false;
            if (LDNetCreationDetail::NetClearRun(*InWorld, StageFoot, Way, DistanceCm + 40., bGround) < DistanceCm + 40. || !bGround) { continue; }
            const FVector At = StageFoot + Way * DistanceCm;
            FHitResult Floor;
            if (InWorld->LineTraceSingleByChannel(Floor, At + FVector(0, 0, 200), At - FVector(0, 0, 200), ECC_WorldStatic, Query)
                && FMath::Abs(Floor.ImpactPoint.Z - StageFoot.Z) <= 30.) { return FVector(At.X, At.Y, Floor.ImpactPoint.Z); }
        }
        return Fallback;
    }
    // Writes the moment's marker for the client (Kind: which creation; At and Along: where and which way the authority laid it).
    bool Announce(const FString& Kind, const FVector& At, const FVector& Along, bool bWarning, bool bSprung, bool bKnock,
        const FVector* WalkTo = nullptr)
    {
        const TSharedRef<FJsonObject> Marker = MakeShared<FJsonObject>();
        Marker->SetNumberField(TEXT("index"), MomentIndex);
        Marker->SetStringField(TEXT("name"), MomentName);
        Marker->SetStringField(TEXT("kind"), Kind);
        Marker->SetArrayField(TEXT("centre"), LDNetCreationDetail::NetVec(At));
        Marker->SetArrayField(TEXT("along"), LDNetCreationDetail::NetVec(Along.GetSafeNormal2D()));
        Marker->SetBoolField(TEXT("expect_warning"), bWarning);
        Marker->SetBoolField(TEXT("expect_sprung"), bSprung);
        Marker->SetBoolField(TEXT("expect_knock"), bKnock);
        if (WalkTo) { Marker->SetArrayField(TEXT("walk_to"), LDNetCreationDetail::NetVec(*WalkTo)); }
        if (HostMoment) { HostMoment->SetObjectField(TEXT("marker"), Marker); }
        return Save(Marker, FString::Printf(TEXT("NetMoment-%02d.json"), MomentIndex));
    }
    // Every moment: the last one closed, a clean field, the client topped up, the build cleared and Cards installed,
    // the stage found round the client and the Host sent to HostSpot(stage).
    struct FCardAt { const TCHAR* Id; uint8 Slot; };
    void Prelude(const TCHAR* Name, const TArray<FCardAt>& Cards, TFunction<FVector()> HostSpot)
    {
        const FString MomentLabel = Name;
        Then(.5, [this, MomentLabel](ALDPlayerController& PC)
        {
            CloseHostMoment();
            ++MomentIndex;
            MomentName = MomentLabel;
            HostMoment = MakeShared<FJsonObject>();
            HostMoment->SetNumberField(TEXT("index"), MomentIndex);
            HostMoment->SetStringField(TEXT("name"), MomentName);
            PC.CancelArmedCombat();
            if (ALDCombatDirector* Director = DirectorOf(PC)) { HostMoment->SetNumberField(TEXT("cleared"), Director->DevClearCreations()); }
            if (ALDCombatDirector* Director = DirectorOf(PC); Director && ClientBody(PC)) { Director->DevTopUp(*ClientBody(PC)); }
            return DevOp(PC, ELDDevTestOp::ClearCards, 0);
        });
        for (const FCardAt& Card : Cards)
        {
            const FName CardId(Card.Id);
            const uint8 CardSlot = Card.Slot;
            Then(.4, [CardId, CardSlot](ALDPlayerController& PC) { return DevOp(PC, ELDDevTestOp::InstallCard, 0, CardId, CardSlot); });
        }
        Then(.4, [this, HostSpot](ALDPlayerController& PC)
        {
            if (!FindStage(PC)) { return false; }
            const FVector Spot = HostSpot();
            HostMoment->SetArrayField(TEXT("client_foot"), LDNetCreationDetail::NetVec(StageFoot));
            HostMoment->SetArrayField(TEXT("host_spot"), LDNetCreationDetail::NetVec(Spot));
            return TeleportHost(PC, Spot);
        });
        Then(.4, [](ALDPlayerController& PC) { return DevOp(PC, ELDDevTestOp::RefillResources, 0); });
        Then(.9, [this](ALDPlayerController& PC)
        {
            HostMoment->SetArrayField(TEXT("host_foot"), LDNetCreationDetail::NetVec(HostFoot(PC)));
            return true;
        });
    }
    void CloseHostMoment()
    {
        if (!HostMoment) { return; }
        Moments.Add(MakeShared<FJsonValueObject>(HostMoment.ToSharedRef()));
        HostMoment.Reset();
    }
    void BuildHostSteps()
    {
        using TCards = TArray<FCardAt>;
        // Setup: the Host peaceful (nothing the scene sets off hurts it), free casts, three slots, Q ground, W self, E's flight,
        // the field countdown held.
        Then(.2, [](ALDPlayerController& PC) { return DevOp(PC, ELDDevTestOp::SetPeaceful, 1); });
        Then(.4, [](ALDPlayerController& PC) { return DevOp(PC, ELDDevTestOp::SetNoCooldown, 1); });
        Then(.4, [](ALDPlayerController& PC) { return DevOp(PC, ELDDevTestOp::UnlockSlots, 3); });
        Then(.4, [](ALDPlayerController& PC) { return DevOp(PC, ELDDevTestOp::SetSkill, 0, FName(TEXT("craft_q_ground")), 0); });
        Then(.4, [](ALDPlayerController& PC) { return DevOp(PC, ELDDevTestOp::SetSkill, 0, FName(TEXT("craft_w_self")), 1); });
        Then(.4, [](ALDPlayerController& PC) { return DevOp(PC, ELDDevTestOp::SetSkill, 0, FName(TEXT("craft_e_directional")), 2); });
        Then(.4, [](ALDPlayerController& PC) { return DevOp(PC, ELDDevTestOp::SetCountdownPaused, 1); });
        // The client sends itself to the street (NetClientSpot) meanwhile; the scene starts once it stands there.
        Then(.5, [this](ALDPlayerController& PC)
        {
            const ALDCharacter* Remote = ClientBody(PC);
            return Exists(TEXT("ClientPlaced.json")) && Remote && FVector::Dist2D(Remote->GetActorLocation(), LDNetCreationDetail::NetClientSpot) < 400.;
        });
        // 1. A wall rising between the Host and the client (its rise warning, the hostile tint, its line).
        Prelude(TEXT("wall"), TCards{{TEXT("build_wall"), 0}}, [this] { return StageFoot + StageWay * 450.; });
        Then(.1, [this](ALDPlayerController& PC)
        {
            // The marker first: the rise warning lasts 0.3 s.
            MomentAt = StageFoot + StageWay * 170.;
            if (!Announce(TEXT("wall"), MomentAt, StageSide, true, false, false)) { return false; }
            CastAt(PC, ELDCombatEntry::Q, MomentAt);
            return true;
        });
        Then(2.6, [](ALDPlayerController& PC) { PC.CancelArmedCombat(); return true; });
        // 2. A spring trap beside the client (armed, its arrow), then the client pushed onto it (the sprung plate, the launch).
        Prelude(TEXT("trap"), TCards{{TEXT("build_mine"), 0}}, [this] { return StageFoot + StageWay * 450.; });
        Then(.1, [this](ALDPlayerController& PC) { MomentAt = LevelSpot(PC, 220.); CastAt(PC, ELDCombatEntry::Q, MomentAt); return true; });
        Then(.6, [this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            FVector Centre = MomentAt, Launch = FVector(MomentAt - HostFoot(PC)).GetSafeNormal2D();
            bool bSprung = false;
            ALDCombatDirector* Director = DirectorOf(PC);
            const bool bLaid = Director && HostBody(PC) && Director->DevOwnTrap(*HostBody(PC), Centre, Launch, bSprung);
            HostMoment->SetBoolField(TEXT("trap_laid"), bLaid);
            MomentAt = Centre;
            return Announce(TEXT("trap"), Centre, Launch, false, true, true);
        });
        Then(1.2, [this](ALDPlayerController& PC)
        {
            ALDCombatDirector* Director = DirectorOf(PC);
            ALDCharacter* Remote = ClientBody(PC);
            FString Why;
            const FVector From = Remote ? LDNetCreationDetail::NetFootOf(*Remote) : FVector::ZeroVector;
            const bool bPushed = Director && Remote && HostBody(PC)
                && Director->DevKnockback(*Remote, *HostBody(PC), FVector(MomentAt - From).GetSafeNormal2D(), FVector::Dist2D(MomentAt, From) + 60., 400, 0, Why);
            Check(bPushed, TEXT("Net"), TEXT("The Host pushes the client onto the trap through the server's knockback"), Why);
            return true;
        });
        Then(2.4, [](ALDPlayerController&) { return true; });
        // 3. A board stood in front of the Host toward the client; the Host steps aside and the client walks through it.
        Prelude(TEXT("board"), TCards{{TEXT("build_escort"), 1}}, [this] { return StageFoot + StageWay * 450.; });
        Then(.1, [this](ALDPlayerController& PC) { PC.CancelArmedCombat(); Aim(PC, StageFoot); PC.ActivateCombatEntry(ELDCombatEntry::W); return true; });
        Then(.4, [this](ALDPlayerController& PC)
        {
            FVector Centre = StageFoot + StageWay * 330., Along = StageSide;
            ALDCombatDirector* Director = DirectorOf(PC);
            HostMoment->SetBoolField(TEXT("board_stood"), Director && HostBody(PC) && Director->DevOwnBoard(*HostBody(PC), Centre, Along));
            MomentAt = Centre;
            MomentAlong = Along;
            return TeleportHost(PC, StageFoot + StageWay * 450. + StageSide * 350.);
        });
        Then(.3, [this](ALDPlayerController&)
        {
            const FVector WalkTo = MomentAt + FVector(MomentAt - StageFoot).GetSafeNormal2D() * 220.;
            return Announce(TEXT("board"), MomentAt, MomentAlong, false, false, false, &WalkTo);
        });
        Then(3.0, [](ALDPlayerController&) { return true; });
        // 4. A tape laid across the way between them (its laying warning, the hostile tint, its line).
        Prelude(TEXT("tape"), TCards{{TEXT("build_tape"), 0}}, [this] { return StageFoot + StageWay * 450.; });
        Then(.1, [this](ALDPlayerController& PC)
        {
            MomentAt = StageFoot + StageWay * 200.;
            if (!Announce(TEXT("tape"), MomentAt, StageSide, true, false, false)) { return false; }
            CastAt(PC, ELDCombatEntry::Q, MomentAt);
            return true;
        });
        Then(2.6, [](ALDPlayerController& PC) { PC.CancelArmedCombat(); return true; });
        // 5. Two stakes with their link line across the way; the client walks through the first stake.
        Prelude(TEXT("stake"), TCards{{TEXT("build_wall"), 0}, {TEXT("build_gang"), 0}}, [this] { return StageFoot + StageWay * 450.; });
        Then(.1, [this](ALDPlayerController& PC) { CastAt(PC, ELDCombatEntry::Q, StageFoot + StageWay * 220. - StageSide * 180.); return true; });
        Then(.7, [this](ALDPlayerController& PC)
        {
            MomentAt = StageFoot + StageWay * 220. + StageSide * 180.;
            CastAt(PC, ELDCombatEntry::Q, MomentAt);
            return true;
        });
        Then(.6, [this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            const FVector WalkTo = MomentAt + FVector(MomentAt - StageFoot).GetSafeNormal2D() * 220.;
            return Announce(TEXT("stake"), MomentAt, FVector::ZeroVector, false, false, false, &WalkTo);
        });
        Then(3.0, [](ALDPlayerController&) { return true; });
        // 6. A wall raised beside the client from the other side, then the client knocked into it (its shoved look, its samples).
        Prelude(TEXT("wall_knock"), TCards{{TEXT("build_wall"), 0}}, [this] { return StageFoot - StageSide * 250.; });
        Then(.1, [this](ALDPlayerController& PC) { MomentAt = StageFoot + StageSide * 200.; CastAt(PC, ELDCombatEntry::Q, MomentAt); return true; });
        Then(1.0, [this](ALDPlayerController& PC)
        {
            PC.CancelArmedCombat();
            FVector Centre = MomentAt, Along = StageWay;
            double Half = 0.;
            bool bRisen = false;
            ALDCombatDirector* Director = DirectorOf(PC);
            HostMoment->SetBoolField(TEXT("wall_risen"), Director && HostBody(PC) && Director->DevOwnWall(*HostBody(PC), Centre, Along, Half, bRisen) && bRisen);
            MomentAt = Centre;
            return Announce(TEXT("wall"), Centre, Along, false, false, true);
        });
        Then(.3, [this](ALDPlayerController& PC)
        {
            ALDCombatDirector* Director = DirectorOf(PC);
            ALDCharacter* Remote = ClientBody(PC);
            FString Why;
            const bool bPushed = Director && Remote && HostBody(PC)
                && Director->DevKnockback(*Remote, *HostBody(PC), StageSide, 500., 450, 0, Why);
            Check(bPushed, TEXT("Net"), TEXT("The Host knocks the client into the wall through the server's knockback"), Why);
            return true;
        });
        Then(2.4, [](ALDPlayerController&) { return true; });
        // The end: the last moment closed, the done marker, the report.
        Then(.2, [this](ALDPlayerController& PC)
        {
            CloseHostMoment();
            if (ALDCombatDirector* Director = DirectorOf(PC)) { Director->DevClearCreations(); }
            return true;
        });
        // The done marker once the clearing had time to reach the client (it checks the last moment's creation is gone).
        Then(1.5, [this](ALDPlayerController&) { return Mark(TEXT("NetMomentsDone.json")); });
    }
    bool TickHost(double NetNow, ALDPlayerController& PC)
    {
        if (StepIndex >= Steps.Num())
        {
            Stage = EStage::Done;
            Check(Exists(TEXT("NetMomentsDone.json")), TEXT("Net"), TEXT("The Host ran every moment"));
            return Finish();
        }
        if (NetNow < StepReadyAt) { return true; }
        if (!Steps[StepIndex].Do(PC)) { return true; }
        ++StepIndex;
        StepReadyAt = NetNow + (StepIndex < Steps.Num() ? Steps[StepIndex].Delay : 0.);
        return true;
    }

    // ---- Client: each moment watched through the own connection.
    struct FMomentWatch
    {
        int32 Index = -1;
        FString Name, Kind;
        FVector Centre = FVector::ZeroVector;
        FVector2D Along = FVector2D::ZeroVector;
        bool bExpectWarning = false, bExpectSprung = false, bExpectKnock = false;
        bool bWalk = false, bWalkSent = false;
        FVector WalkTo = FVector::ZeroVector;
        double StartedAt = 0.;
        int32 StillsTaken = 0;
        bool bViewSeen = false, bViewOwn = false, bProxySeen = false, bProxyOwn = false, bWarningSeen = false, bSprungSeen = false;
        bool bShovedSeen = false, bKnockSeen = false, bLineSeen = false;
        uint32 MaxWarningMs = 0;
        double BestYawErrorDeg = -1.;
        int32 Samples = 0, Jumps = 0;
        double MaxStepCm = 0.;
        int64 HpStart = -1, HpMin = TNumericLimits<int64>::Max();
        FVector LastPos = FVector::ZeroVector;
        double LastAt = -1.;
        TArray<TSharedPtr<FJsonValue>> Track;
    };
    FMomentWatch Watch;
    int32 NextMoment = 0;
    FString PendingStill;
    FDelegateHandle StillHook;
    bool bWarmStillTaken = false;
    static constexpr const TCHAR* WarmStillName = TEXT("WarmStill");

    void OnStill(int32 Width, int32 Height, const TArray<FColor>& Bitmap)
    {
        if (PendingStill.IsEmpty() || Bitmap.Num() != Width * Height) { return; }
        const FImageView View(Bitmap.GetData(), Width, Height);
        const FString File = FPaths::Combine(Output, PendingStill + TEXT(".jpg"));
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
        if (PendingStill == WarmStillName) { FImageUtils::SaveImageByExtension(*File, View, 90); }
        else if (FImageUtils::SaveImageByExtension(*File, View, 90)) { Stills.Add(MakeShared<FJsonValueString>(PendingStill + TEXT(".jpg"))); }
        else { Check(false, TEXT("Render"), TEXT("A client still is written"), File); }
        PendingStill.Reset();
    }
    bool OpenMoment(int32 Index, double NetNow)
    {
        const TSharedPtr<FJsonObject> Marker = Load(FString::Printf(TEXT("NetMoment-%02d.json"), Index));
        if (!Marker) { return false; }
        Watch = FMomentWatch();
        Watch.Index = Index;
        Watch.Name = Marker->GetStringField(TEXT("name"));
        Watch.Kind = Marker->GetStringField(TEXT("kind"));
        Watch.Centre = LDNetCreationDetail::NetReadVec(Marker, TEXT("centre"));
        const FVector Along = LDNetCreationDetail::NetReadVec(Marker, TEXT("along"));
        Watch.Along = FVector2D(Along.X, Along.Y);
        Marker->TryGetBoolField(TEXT("expect_warning"), Watch.bExpectWarning);
        Marker->TryGetBoolField(TEXT("expect_sprung"), Watch.bExpectSprung);
        Marker->TryGetBoolField(TEXT("expect_knock"), Watch.bExpectKnock);
        Watch.bWalk = Marker->HasField(TEXT("walk_to"));
        Watch.WalkTo = LDNetCreationDetail::NetReadVec(Marker, TEXT("walk_to"));
        Watch.StartedAt = NetNow;
        return true;
    }
    void SampleMoment(double NetNow, ALDPlayerController& PC)
    {
        FMomentWatch& M = Watch;
        // What the own connection's observed frame holds near the marker.
        const ALDWorldViewRelay* Relay = PC.LocalView();
        const FLDObservedFrameRead Read = Relay ? Relay->ReadObservedFrame() : FLDObservedFrameRead();
        if (Read.Frame)
        {
            for (const FLDObservedProjectileView& View : Read.Frame->Projectiles)
            {
                if (View.Look == ELDObservedProjectileLook::CordonTape && View.Creation == LDObservation::CreationLinkLine
                    && FVector::Dist2D(FVector(View.PositionCm), M.Centre) < 600.) { M.bLineSeen = true; }
                if (!LDNetCreationDetail::NetKindMatches(M.Kind, View.Look, View.Creation)
                    || FVector::Dist2D(FVector(View.PositionCm), M.Centre) > LDNetCreationDetail::NetMatchRadiusCm) { continue; }
                M.bViewSeen = true;
                M.bViewOwn |= View.bOwn;
                if (View.WarningRemainingMs > 0 && M.Kind != TEXT("trap")) { M.bWarningSeen = true; M.MaxWarningMs = FMath::Max(M.MaxWarningMs, View.WarningRemainingMs); }
                M.bSprungSeen |= View.Look == ELDObservedProjectileLook::FlyerArming;
            }
            M.bShovedSeen |= (Read.Frame->OwnProtoFlags & LDObservation::Shoved) != 0;
        }
        // What the view relay presents (the proxy actors: their look, side and pose).
        for (TActorIterator<ALDObservedProjectileProxy> It(PC.GetWorld()); It; ++It)
        {
            if (It->IsHidden()) { continue; }
            FLDShownCreation Shown;
            if (!It->ReadShownCreation(Shown) || !LDNetCreationDetail::NetKindMatches(M.Kind, Shown.Look, Shown.Creation)
                || FVector::Dist2D(Shown.Centre, M.Centre) > LDNetCreationDetail::NetMatchRadiusCm) { continue; }
            M.bProxySeen = true;
            M.bProxyOwn |= Shown.bOwn;
            M.bSprungSeen |= Shown.Look == ELDObservedProjectileLook::FlyerArming;
            const FVector2D Expected = M.Along.GetSafeNormal(), Presented = Shown.Along.GetSafeNormal();
            if (!Expected.IsNearlyZero() && !Presented.IsNearlyZero())
            {
                // The proxy's yaw holds either the authority's line or its normal (a board turns to its face), so the
                // pose is the line's within the tolerance up to a quarter turn; a skewed or stale yaw still fails.
                const double Dot = FMath::Abs(FVector2D::DotProduct(Expected, Presented));
                const double Cross = FMath::Abs(FVector2D::CrossProduct(Expected, Presented));
                const double Error2 = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FMath::Max(Dot, Cross), 0., 1.)));
                M.BestYawErrorDeg = M.BestYawErrorDeg < 0. ? Error2 : FMath::Min(M.BestYawErrorDeg, Error2);
            }
        }
        // The own body: its samples (a frame step too long for its walk, outside a push, is a correction), flags and health.
        if (const ALDCharacter* Own = Cast<ALDCharacter>(PC.GetPawn()))
        {
            const FVector At = Own->GetActorLocation();
            const auto* Move = Cast<ULDCharacterMovementComponent>(Own->GetCharacterMovement());
            const bool bKnock = Move && Move->IsKnockbackMotion();
            M.bKnockSeen |= bKnock;
            if (M.LastAt > 0.)
            {
                const double Dt = FMath::Max(NetNow - M.LastAt, 1.e-3);
                const double StepCm = FVector::Dist2D(At, M.LastPos);
                const double Walk = Move ? double(Move->MaxWalkSpeed) : 600.;
                if (!bKnock)
                {
                    M.MaxStepCm = FMath::Max(M.MaxStepCm, StepCm);
                    if (StepCm > LDNetCreationDetail::NetJumpCm && StepCm > 2.5 * Walk * Dt) { ++M.Jumps; }
                }
            }
            if (M.Samples % 3 == 0 && M.Track.Num() < 120)
            {
                const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
                Row->SetNumberField(TEXT("t"), NetNow - M.StartedAt);
                Row->SetArrayField(TEXT("at"), LDNetCreationDetail::NetVec(At));
                Row->SetBoolField(TEXT("knock"), bKnock);
                M.Track.Add(MakeShared<FJsonValueObject>(Row));
            }
            M.LastPos = At;
            M.LastAt = NetNow;
            ++M.Samples;
            // A walk across the creation, sent once a moment after its marker.
            if (M.bWalk && !M.bWalkSent && NetNow - M.StartedAt > .3 && PC.Navigation)
            {
                PC.Navigation->Navigate(M.WalkTo);
                M.bWalkSent = true;
            }
        }
        if (PC.CombatView.bHasBody)
        {
            // The own body's knockback reaches its client as the Knockback status of its owner view (the motion itself runs on
            // the authority only, ULDCharacterMovementComponent::StartDemoDash): the status ALDCharacter::PresentationKnockback poses.
            M.bKnockSeen |= PC.CombatView.Statuses.ContainsByPredicate([](const FLDCombatStatusView& Status)
                { return !Status.bIsPassive && Status.StatusId == uint8(ELDDemoStatusId::Knockback); });
            if (M.HpStart < 0) { M.HpStart = PC.CombatView.HPP2; }
            M.HpMin = FMath::Min(M.HpMin, PC.CombatView.HPP2);
        }
    }
    void CloseMoment()
    {
        FMomentWatch& M = Watch;
        if (M.Index < 0) { return; }
        const FString Label = FString::Printf(TEXT("%02d %s (%s)"), M.Index, *M.Name, *M.Kind);
        const bool bHit = M.HpStart >= 0 && M.HpMin < M.HpStart;
        Check(M.bViewSeen && M.bProxySeen, TEXT("Proxy"), Label + TEXT(": the creation reaches the client and its view relay presents it"),
            FString::Printf(TEXT("view=%d proxy=%d"), M.bViewSeen ? 1 : 0, M.bProxySeen ? 1 : 0));
        Check(M.bProxySeen && !M.bProxyOwn && !M.bViewOwn, TEXT("Tint"), Label + TEXT(": the client sees it as another seat's (the hostile side)"));
        if (!M.Along.IsNearlyZero())
        {
            Check(M.BestYawErrorDeg >= 0. && M.BestYawErrorDeg <= LDNetCreationDetail::NetYawToleranceDeg, TEXT("Pose"),
                Label + TEXT(": the presented line or arrow lies the authority's way"), FString::Printf(TEXT("error %.1f deg"), M.BestYawErrorDeg));
        }
        if (M.bExpectWarning) { Check(M.bWarningSeen, TEXT("Warning"), Label + TEXT(": the rise or laying warning reaches the client (WarningRemainingMs > 0)")); }
        if (M.bExpectSprung) { Check(M.bSprungSeen, TEXT("Pose"), Label + TEXT(": the client sees the plate spring")); }
        if (M.bExpectKnock) { Check(M.bShovedSeen || M.bKnockSeen, TEXT("Knock"), Label + TEXT(": the own body shows the push (Shoved flag or knock motion)")); }
        if (M.bWalk) { Check(M.Jumps == 0, TEXT("Rubber"), Label + TEXT(": the walk through it runs without a correction jump"),
            FString::Printf(TEXT("jumps=%d max_step=%.0f cm samples=%d"), M.Jumps, M.MaxStepCm, M.Samples)); }
        const TSharedRef<FJsonObject> Row = MakeShared<FJsonObject>();
        Row->SetNumberField(TEXT("index"), M.Index);
        Row->SetStringField(TEXT("name"), M.Name);
        Row->SetStringField(TEXT("kind"), M.Kind);
        Row->SetBoolField(TEXT("view_seen"), M.bViewSeen);
        Row->SetBoolField(TEXT("proxy_seen"), M.bProxySeen);
        Row->SetBoolField(TEXT("enemy_tint"), M.bProxySeen && !M.bProxyOwn && !M.bViewOwn);
        Row->SetNumberField(TEXT("yaw_error_deg"), M.BestYawErrorDeg);
        Row->SetBoolField(TEXT("warning_seen"), M.bWarningSeen);
        Row->SetNumberField(TEXT("warning_max_ms"), M.MaxWarningMs);
        Row->SetBoolField(TEXT("sprung_seen"), M.bSprungSeen);
        Row->SetBoolField(TEXT("hit"), bHit);
        Row->SetBoolField(TEXT("link_line_seen"), M.bLineSeen);
        Row->SetBoolField(TEXT("shoved_flag_seen"), M.bShovedSeen);
        Row->SetBoolField(TEXT("knock_motion_seen"), M.bKnockSeen);
        Row->SetBoolField(TEXT("walked"), M.bWalkSent);
        Row->SetNumberField(TEXT("samples"), M.Samples);
        Row->SetNumberField(TEXT("jumps"), M.Jumps);
        Row->SetNumberField(TEXT("max_step_cm"), M.MaxStepCm);
        Row->SetNumberField(TEXT("hp_start_p2"), double(M.HpStart));
        Row->SetNumberField(TEXT("hp_min_p2"), M.HpMin == TNumericLimits<int64>::Max() ? -1. : double(M.HpMin));
        Row->SetArrayField(TEXT("track"), M.Track);
        Moments.Add(MakeShared<FJsonValueObject>(Row));
        M.Index = -1;
    }
    // The moment just watched is over once the Host has cleared the field (DevClearCreations, before the next marker or the
    // done marker is written): nothing of its kind may still reach the client or stand presented near where it was.
    void CheckRemoved(ALDPlayerController& PC)
    {
        const FMomentWatch& M = Watch;
        if (M.Index < 0) { return; }
        int32 Views = 0, Proxies = 0;
        const ALDWorldViewRelay* Relay = PC.LocalView();
        const FLDObservedFrameRead Read = Relay ? Relay->ReadObservedFrame() : FLDObservedFrameRead();
        if (Read.Frame)
        {
            for (const FLDObservedProjectileView& View : Read.Frame->Projectiles)
            {
                if (LDNetCreationDetail::NetKindMatches(M.Kind, View.Look, View.Creation)
                    && FVector::Dist2D(FVector(View.PositionCm), M.Centre) <= LDNetCreationDetail::NetMatchRadiusCm) { ++Views; }
            }
        }
        for (TActorIterator<ALDObservedProjectileProxy> It(PC.GetWorld()); It; ++It)
        {
            if (It->IsHidden()) { continue; }
            FLDShownCreation Shown;
            if (It->ReadShownCreation(Shown) && LDNetCreationDetail::NetKindMatches(M.Kind, Shown.Look, Shown.Creation)
                && FVector::Dist2D(Shown.Centre, M.Centre) <= LDNetCreationDetail::NetMatchRadiusCm) { ++Proxies; }
        }
        Check(Views == 0 && Proxies == 0, TEXT("Removal"), FString::Printf(TEXT("%02d %s (%s): the cleared creation leaves the client's view and its presentation"),
            M.Index, *M.Name, *M.Kind), FString::Printf(TEXT("views=%d proxies=%d"), Views, Proxies));
    }
    bool TickClient(double NetNow, ALDPlayerController& PC)
    {
        if (Watch.Index >= 0)
        {
            SampleMoment(NetNow, PC);
            // The moment's stills, one at a time.
            const int32 Due = Watch.StillsTaken;
            if (Due < int32(UE_ARRAY_COUNT(LDNetCreationDetail::NetStillOffsets)) && PendingStill.IsEmpty() && !FScreenshotRequest::IsScreenshotRequested()
                && NetNow - Watch.StartedAt >= LDNetCreationDetail::NetStillOffsets[Due])
            {
                PendingStill = FString::Printf(TEXT("%02d_%s_%d"), Watch.Index, *Watch.Name, Due);
                FScreenshotRequest::RequestScreenshot(TEXT("LDNetStill.png"), true, false);
                ++Watch.StillsTaken;
            }
        }
        const bool bLong = Watch.Index < 0 || (NetNow - Watch.StartedAt >= LDNetCreationDetail::NetMomentMinSeconds
            && Watch.StillsTaken >= int32(UE_ARRAY_COUNT(LDNetCreationDetail::NetStillOffsets)) && PendingStill.IsEmpty());
        if (!bLong) { return true; }
        if (Exists(FString::Printf(TEXT("NetMoment-%02d.json"), NextMoment)))
        {
            CheckRemoved(PC);
            CloseMoment();
            if (OpenMoment(NextMoment, NetNow)) { ++NextMoment; }
            return true;
        }
        if (Exists(TEXT("NetMomentsDone.json")))
        {
            CheckRemoved(PC);
            CloseMoment();
            Stage = EStage::Done;
            Check(NextMoment >= 6, TEXT("Net"), TEXT("The client watched every moment"), FString::Printf(TEXT("%d moments"), NextMoment));
            return Finish();
        }
        return true;
    }
};

void StartNetCreationProbe(ALDPlayerController& Controller)
{
    int32 Timeout = 600;
    const TSharedPtr<FNetCreationProbe> Probe = LDProbeSession::Open<FNetCreationProbe>(Controller, TEXT("LDNetCreationProbe"),
        TEXT("LDNetCreation"), TEXT("LD_NET_CREATION_PROBE"), Timeout, 120, 1500,
        [](const FString& Entered) { return Entered == TEXT("Host") || Entered == TEXT("Client1"); });
    if (!Probe) { return; }
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Probe](float) { return Probe->Tick(); }));
}
}
#endif
