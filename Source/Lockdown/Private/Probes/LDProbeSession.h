#pragma once

#include "Probes/LDProbeReport.h"
#include "Core/LDLog.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDPlayerController.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"

// The shared lifecycle of the isolated owned-connection probes: entry and role arguments, the join barrier, the role report
// and the runner's release. Call the free functions qualified; their locals carry unusual names for the unity build.
namespace LDProbeSession
{
// Reads the role arguments (see LDProbeReport::ReadRoleArguments) and bounds them; anything invalid ends the process with 2.
template <typename TValidRole = bool (*)(const FString&)>
bool ReadArguments(const TCHAR* ArgumentPrefix, const TCHAR* LogTag, FString& OutDirectory, FString& OutRole, int32& InOutTimeout,
    int32 MinTimeout, int32 MaxTimeout, TValidRole IsValidRole = &LDProbeReport::IsHostOrClient)
{
    if (LDProbeReport::ReadRoleArguments(ArgumentPrefix, OutDirectory, OutRole, InOutTimeout) && IsValidRole(OutRole)
        && InOutTimeout >= MinTimeout && InOutTimeout <= MaxTimeout) { return true; }
    UE_LOG(LogLDTest, Error, TEXT("%s Invalid isolated test arguments."), LogTag);
    FPlatformMisc::RequestExitWithStatus(false, 2);
    return false;
}

// A probe's entry on the sole Demo world's local controller under its switch: the probe with its arguments, controller and
// deadline, or null when the switch is off or the arguments ended the process.
template <typename TProbe, typename TValidRole = bool (*)(const FString&)>
TSharedPtr<TProbe> Open(ALDPlayerController& Entrant, const TCHAR* Switch, const TCHAR* ArgumentPrefix, const TCHAR* LogTag,
    int32& InOutTimeout, int32 MinTimeout, int32 MaxTimeout, TValidRole IsValidRole = &LDProbeReport::IsHostOrClient)
{
    if (!FParse::Param(FCommandLine::Get(), Switch) || !Entrant.IsLocalController()
        || UWorld::RemovePIEPrefix(Entrant.GetWorld()->GetOutermost()->GetName()) != LDDemoEntry::WorldMap) { return nullptr; }
    const TSharedRef<TProbe> Opened = MakeShared<TProbe>();
    if (!ReadArguments(ArgumentPrefix, LogTag, Opened->Output, Opened->Role, InOutTimeout, MinTimeout, MaxTimeout, IsValidRole))
    { return nullptr; }
    Opened->Controller = &Entrant;
    Opened->Deadline = FPlatformTime::Seconds() + InOutTimeout;
    return Opened;
}

// After its report a process waits for the runner's release (Finish for the Host, FinishClients for every other role) and
// then exits with 0; false once it is exiting.
inline bool AwaitRelease(const FString& ReleaseDirectory, bool bReleaseHost)
{
    if (!FPaths::FileExists(FPaths::Combine(ReleaseDirectory, bReleaseHost ? TEXT("Finish") : TEXT("FinishClients")))) { return true; }
    FPlatformMisc::RequestExitWithStatus(false, 0);
    return false;
}

// Adds passed, role, detail and checks to the role report, publishes it as <Role>.json and logs "<LogTag> role=... passed=...
// detail=..."; a failed or unwritten report exits with 2.
inline bool PublishRole(const TSharedRef<FJsonObject>& RoleReport, const FString& ReportDirectory, const FString& ReportRole,
    const FString& ReportDetail, bool bReportPassed, const TArray<TSharedPtr<FJsonValue>>& ReportChecks, bool& bOutWritten, const TCHAR* LogTag)
{
    RoleReport->SetBoolField(TEXT("passed"), bReportPassed);
    RoleReport->SetStringField(TEXT("role"), ReportRole);
    RoleReport->SetStringField(TEXT("detail"), ReportDetail);
    RoleReport->SetArrayField(TEXT("checks"), ReportChecks);
    bOutWritten = LDProbeReport::Publish(RoleReport, FPaths::Combine(ReportDirectory, ReportRole + TEXT(".json")));
    UE_LOG(LogLDTest, Display, TEXT("%s role=%s passed=%d detail=%s"), LogTag, *ReportRole, bReportPassed && bOutWritten, *ReportDetail);
    if (bReportPassed && bOutWritten) { return true; }
    FPlatformMisc::RequestExitWithStatus(false, 2);
    return false;
}

// An owning client leaves through the formal room exit: ending the process is an unexpected disconnect, whose contender the
// authority keeps for reconnection. With bBindWorld the world it leaves is the controller's at the request. False once the
// process exits: 0 when the room let it go, 2 without a controller or when it is still connected 20 s after the request.
inline bool LeaveRoom(const TWeakObjectPtr<ALDPlayerController>& Leaver, TWeakObjectPtr<UWorld>& LeftWorld, bool bBindWorld,
    bool& bLeaveRequested, double& LeaveRequestedAt, double LeaveNow, const TCHAR* LogTag)
{
    if (!bLeaveRequested)
    {
        ALDPlayerController* LeavingOwner = Leaver.Get();
        if (!LeavingOwner)
        {
            UE_LOG(LogLDTest, Error, TEXT("%s_LEAVE_FAILED no owning controller"), LogTag);
            FPlatformMisc::RequestExitWithStatus(false, 2);
            return false;
        }
        if (bBindWorld) { LeftWorld = LeavingOwner->GetWorld(); }
        LeavingOwner->LeaveDemoRoom();
        bLeaveRequested = true;
        LeaveRequestedAt = LeaveNow;
    }
    if (!Leaver.IsValid() || !LeftWorld.IsValid() || !LeftWorld->GetNetDriver()) { FPlatformMisc::RequestExitWithStatus(false, 0); return false; }
    if (LeaveNow - LeaveRequestedAt < 20) { return true; }
    UE_LOG(LogLDTest, Error, TEXT("%s_LEAVE_FAILED owning client did not leave the room"), LogTag);
    FPlatformMisc::RequestExitWithStatus(false, 2);
    return false;
}

// The join barrier: this role's <Role>Joined.json (with bHostReady also the Host's HostReady.json); the Host then waits until
// HostSeated() before Claim(bHost, bLinked) records whether this role holds its Listen Host or owning remote connection, and a
// passed join calls Advance(). A marker or claim failure ends with Finish().
template <typename TProbe, typename THostSeated, typename TClaim, typename TAdvance>
bool TickJoin(TProbe& Joiner, const UWorld& JoinWorld, ALDPlayerController& JoinOwner, const FLDLobbyView& JoinLobby, bool bHostReady,
    THostSeated&& HostSeated, TClaim&& Claim, TAdvance&& Advance)
{
    if (!JoinOwner.IsLocalController() || !JoinOwner.GetLocalPlayer() || !JoinLobby.Generation) { return true; }
    const bool bJoinHost = Joiner.Role == TEXT("Host");
    if (!Joiner.bJoined)
    {
        if (!Joiner.Mark(Joiner.Role + TEXT("Joined.json")) || (bHostReady && bJoinHost && !Joiner.Mark(TEXT("HostReady.json"))))
        { return Joiner.Finish(); }
        Joiner.bJoined = true;
    }
    if (bJoinHost && !HostSeated()) { return true; }
    Claim(bJoinHost, bJoinHost ? JoinWorld.GetNetMode() == NM_ListenServer && JoinOwner.HasAuthority()
        : JoinWorld.GetNetMode() == NM_Client && !JoinOwner.HasAuthority() && JoinOwner.GetNetConnection() != nullptr);
    if (!Joiner.Passed) { return Joiner.Finish(); }
    Advance();
    return true;
}

// A role's scenario directory: its reports, markers and the runner's release files.
struct FProbeFiles
{
    FString Output;

    bool Save(const TSharedRef<FJsonObject>& Value, const FString& Name) const { return LDProbeReport::Publish(Value, FPaths::Combine(Output, Name)); }
    bool Exists(const FString& Name) const { return FPaths::FileExists(FPaths::Combine(Output, Name)); }
    TSharedPtr<FJsonObject> Load(const FString& Name) const { return LDProbeReport::Load(FPaths::Combine(Output, Name)); }
    bool AllMarkers(const TCHAR* Suffix) const { return LDProbeReport::AllPublished(Output, LDProbeReport::HostAndClients, Suffix); }
};

// What tells one probe's normal lobby from another's: the id and texts of its lobby failures, the number of members it waits
// for, whether each must be a human, and how long a refused Start may last with all of them ready.
struct FLobbyRules
{
    const TCHAR* FailId;
    const TCHAR* LeftWhy;
    const TCHAR* RefusedWhy;
    int32 Members;
    bool bHumansOnly;
    double BlockLimit;
};

// The normal lobby path: no AI seats, every member ready, then the Host's ordinary Start request every 2 s. Opened() ends the
// tick once play opens (Development or CaptureOpen); Configure() runs on the Host once the seats are empty, and a set result
// ends the tick before LobbyConfigured.json; Starting(bRequest) runs on the Host on each tick the ready room may start.
template <typename TProbe, typename TOpened, typename TConfigure, typename TStarting>
bool TickLobby(TProbe& Lobbyist, double LobbyNow, ALDPlayerController& LobbyOwner, const FLDLobbyView& RoomLobby, const FLobbyRules& Rules,
    TOpened&& Opened, TConfigure&& Configure, TStarting&& Starting)
{
    if (RoomLobby.Phase == ELDMatchPhase::Development || RoomLobby.Phase == ELDMatchPhase::CaptureOpen) { return Opened(); }
    if (RoomLobby.Phase == ELDMatchPhase::Starting || RoomLobby.Phase == ELDMatchPhase::Rest) { return true; }
    if (RoomLobby.Phase != ELDMatchPhase::Lobby)
    {
        return Lobbyist.Fail(Rules.FailId, Rules.LeftWhy + StaticEnum<ELDMatchPhase>()->GetNameStringByValue(int64(RoomLobby.Phase)));
    }
    const bool bLobbyHost = Lobbyist.Role == TEXT("Host");
    if (bLobbyHost && !Lobbyist.bLobbyConfigured)
    {
        if (RoomLobby.AICount != 0)
        {
            if (LobbyNow >= Lobbyist.NextCommandAt) { LobbyOwner.SetDemoAICount(0); Lobbyist.NextCommandAt = LobbyNow + 1; }
            return true;
        }
        if (const TOptional<bool> ConfigureEnded = Configure()) { return *ConfigureEnded; }
        if (!Lobbyist.Mark(TEXT("LobbyConfigured.json"))) { return Lobbyist.Finish(); }
        Lobbyist.bLobbyConfigured = true;
    }
    if (!Lobbyist.Exists(TEXT("LobbyConfigured.json"))) { return true; }
    if (!LobbyOwner.OwnerState.bReady && LobbyNow >= Lobbyist.NextReadyAt) { LobbyOwner.SetDemoReady(true); Lobbyist.NextReadyAt = LobbyNow + 1; }
    if (!bLobbyHost) { return true; }
    const bool bRoomReady = RoomLobby.Members.Num() == Rules.Members && !RoomLobby.Members.ContainsByPredicate(
        [&Rules](const FLDLobbyMember& RoomSeat) { return (Rules.bHumansOnly && RoomSeat.Kind != ELDContenderKind::Human) || !RoomSeat.Ready; });
    if (!bRoomReady) { Lobbyist.BlockedSince = 0; return true; }
    if (RoomLobby.CanStart)
    {
        Lobbyist.BlockedSince = 0;
        const bool bStartRequest = LobbyNow >= Lobbyist.NextCommandAt;
        Starting(bStartRequest);
        if (bStartRequest) { LobbyOwner.StartDemoMatch(); Lobbyist.NextCommandAt = LobbyNow + 2; }
        return true;
    }
    if (Lobbyist.BlockedSince == 0) { Lobbyist.BlockedSince = LobbyNow; }
    if (LobbyNow - Lobbyist.BlockedSince <= Rules.BlockLimit) { return true; }
    return Lobbyist.Fail(Rules.FailId, Rules.RefusedWhy + RoomLobby.StartBlocker);
}

// The three-human scenario state and normal-start lifecycle shared by probes whose checks carry ids. TProbe supplies Finish()
// and ProbeSetupId, the id of its marker, join and lobby failures.
template <typename TProbe>
class TRoleProbe : public FProbeFiles
{
public:
    TWeakObjectPtr<ALDPlayerController> Controller;
    TWeakObjectPtr<UWorld> World;
    FString Role, Error, CatalogDigest, PendingImage;
    double Deadline = 0, StageAt = 0, NextCommandAt = 0, NextReadyAt = 0, BlockedSince = 0, ImageAt = 0;
    int32 Stage = 0;
    bool Passed = true, Written = false, bJoined = false, bLobbyConfigured = false;
    TArray<TSharedPtr<FJsonValue>> Checks, Images;

    TProbe& AsProbe() { return static_cast<TProbe&>(*this); }

    bool Check(bool bValue, const TCHAR* CheckId, const FString& Name)
    {
        LDProbeReport::AddCheck(Checks, Name, bValue, CheckId);
        Passed &= bValue;
        if (!bValue && Error.IsEmpty()) { Error = FString(CheckId) + TEXT(" ") + Name; }
        return bValue;
    }

    bool Fail(const TCHAR* CheckId, const FString& Why)
    {
        Check(false, CheckId, Why);
        return AsProbe().Finish();
    }

    bool Mark(const FString& Name, const TSharedRef<FJsonObject>& Value = MakeShared<FJsonObject>())
    {
        if (LDProbeReport::PublishReady(FPaths::Combine(Output, Name), Value)) { return true; }
        Check(false, TProbe::ProbeSetupId, TEXT("The isolated scenario could not persist its marker ") + Name);
        return false;
    }

    // From the lobby on, the Host keeps both owning connections and each client its server connection.
    bool StillLinked(const UNetDriver* Driver) const
    {
        return Stage < 1 || (Role == TEXT("Host") ? Driver && Driver->ClientConnections.Num() == 2
            : Driver && Driver->ServerConnection != nullptr);
    }

    bool TickJoin(const UWorld& InWorld, ALDPlayerController& Owner, const FLDLobbyView& Lobby, const UNetDriver* Driver,
        const TCHAR* HostClaim)
    {
        return LDProbeSession::TickJoin(AsProbe(), InWorld, Owner, Lobby, true,
            [&] { return AllMarkers(TEXT("Joined.json")) && Lobby.Members.Num() == 3 && Driver && Driver->ClientConnections.Num() == 2; },
            [&](bool bClaimHost, bool bClaimLinked) { Check(bClaimLinked, TProbe::ProbeSetupId,
                bClaimHost ? HostClaim : TEXT("This contender plays through a real owning remote connection")); },
            [this] { Stage = 1; });
    }

    // The normal lobby of the three humans; ConfigureLobby() is the Host's Configure() step.
    template <typename TConfigure>
    bool TickLobby(double Now, ALDPlayerController& Owner, const FLDLobbyView& Lobby, TConfigure&& ConfigureLobby)
    {
        return LDProbeSession::TickLobby(AsProbe(), Now, Owner, Lobby, {TProbe::ProbeSetupId, TEXT("The room left the lobby without opening play: "),
            TEXT("The normal lobby Start stays refused with every human ready: "), 3, false, 20.}, [this] { Stage = 2; return true; },
            Forward<TConfigure>(ConfigureLobby), [](bool) {});
    }

    // Completes the role report with the scenario fields and the owner's match and life, then publishes it.
    bool PublishReport(const TSharedRef<FJsonObject>& Report, const TCHAR* LogTag)
    {
        Report->SetBoolField(TEXT("dev_probe"), true);
        Report->SetBoolField(TEXT("normal_start"), true);
        Report->SetStringField(TEXT("catalog_sha256"), CatalogDigest);
        Report->SetNumberField(TEXT("stage"), Stage);
        Report->SetArrayField(TEXT("screenshots"), Images);
        if (const ALDPlayerController* ReportOwner = Controller.Get())
        {
            Report->SetNumberField(TEXT("generation"), ReportOwner->OwnerState.Match);
            Report->SetNumberField(TEXT("life"), ReportOwner->OwnerState.Life);
        }
        return PublishRole(Report, Output, Role, Error, Passed, Checks, Written, LogTag);
    }
};
}
