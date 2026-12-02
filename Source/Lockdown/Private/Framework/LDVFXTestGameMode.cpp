#include "Framework/LDVFXTestGameMode.h"
#include "Framework/LDPlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/World.h"
#include "Engine/NetDriver.h"
#include "Framework/LDDemoEntry.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "EngineUtils.h"

namespace
{
FName SpawnTag(int32 Seat)
{
    if (Seat == 0) { return TEXT("VFXPlayer"); }
    if (Seat < LDMatchLifecycle::VFXMaxPlayers) { return FName(*FString::Printf(TEXT("VFXPlayer%d"), Seat + 1)); }
    return FName(*FString::Printf(TEXT("VFXDummy%d"), Seat - LDMatchLifecycle::VFXMaxPlayers + 1));
}
}

bool ALDVFXTestGameMode::IsTestWorld(const UWorld* World)
{
    if (!World) { return false; }
    const ALDGameState* State = World->GetGameState<ALDGameState>();
    if (const ALDGameMode* Mode = World->GetAuthGameMode<ALDGameMode>()) { return Mode->IsVFXTestMode(); }
    if (State && State->GameModeClass) { return State->GameModeClass == StaticClass(); }
    // Initial replication can publish the roster before GameModeClass reaches the client.
    return LDDemoEntry::ExpectedGameMode(World) == StaticClass();
}

bool ALDVFXTestGameMode::IsSpawnTag(FName Tag)
{
    for (int32 Seat = 0; Seat < LDMatchLifecycle::VFXMaxContenders; ++Seat)
    {
        if (Tag == SpawnTag(Seat)) { return true; }
    }
    return false;
}

bool ALDVFXTestGameMode::CollectStarts(UWorld* World, TArray<APlayerStart*>& Out, FString& Error)
{
    Out.Reset();
    TMap<FName,APlayerStart*> Tagged;
    for (TActorIterator<APlayerStart> It(World); It; ++It)
    {
        const FName Tag = It->PlayerStartTag;
        if (It->IsEditorOnly() || !IsSpawnTag(Tag)) { continue; }
        if (APlayerStart* Existing = Tagged.FindRef(Tag))
        {
            if (Tag != SpawnTag(0)) { Error = TEXT("Duplicate VFX test spawn: ") + Tag.ToString(); return false; }
            // The geometry registry and the match must choose the same authored player start.
            if (Existing->GetPathName() < It->GetPathName()) { continue; }
        }
        Tagged.Add(Tag, *It);
    }
    for (int32 Seat = 0; Seat < LDMatchLifecycle::VFXMaxContenders; ++Seat)
    {
        const FName Tag = SpawnTag(Seat);
        APlayerStart* Start = Tagged.FindRef(Tag);
        if (!Start) { Error = TEXT("Missing VFX test spawn: ") + Tag.ToString(); return false; }
        Out.Add(Start);
    }
    return true;
}

void ALDVFXTestGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    ExpectedPlayers = FMath::Clamp(UGameplayStatics::GetIntOption(Options, TEXT("LDVFXPlayers"), 1),
        1, LDMatchLifecycle::VFXMaxPlayers);
    Super::InitGame(MapName, Options, ErrorMessage);
}

void ALDVFXTestGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);
    TryStartTest();
}

void ALDVFXTestGameMode::StartPlay()
{
    Super::StartPlay();
    bWorldReady = true;
    GetWorldTimerManager().SetTimer(ArrivalTimer, this, &ALDVFXTestGameMode::TryStartTest, .25f, true);
    TryStartTest();
}

void ALDVFXTestGameMode::TryStartTest()
{
    if (!bWorldReady) { return; }
    if (MatchPhase != ELDMatchPhase::Lobby) { GetWorldTimerManager().ClearTimer(ArrivalTimer); return; }
    if (!LobbyHost.IsValid()) { return; }
    // Seamless travel can finish independently for each connection. A guest who actually disconnects
    // during the transition ceases to count as soon as the retained listen driver drops the connection.
    int32 Needed = ExpectedPlayers;
    if (const UNetDriver* Driver = GetWorld()->GetNetDriver())
    {
        Needed = FMath::Min(Needed, 1 + Driver->ClientConnections.Num());
    }
    if (Contenders.Num() < Needed) { return; }
    GetWorldTimerManager().ClearTimer(ArrivalTimer);
    FString Error;
    TArray<APlayerStart*> Selected;
    if (!CollectStarts(GetWorld(), Selected, Error)) { FaultAuthority(Error); return; }
    Starts.Reset();
    for (APlayerStart* Start : Selected) { Starts.Add(Start); }
    LobbyAISlots.Reset(LDMatchLifecycle::VFXDummyCount);
    for (int32 Slot = 0; Slot < LDMatchLifecycle::VFXDummyCount; ++Slot) { LobbyAISlots.Add(FGuid::NewGuid()); }
    ELDSessionReject Reject;
    if (!CheckDemoStartInputs(Error) || !StartDemoMatch(Reject, Error))
    {
        FaultAuthority(Error.IsEmpty() ? TEXT("Failed to start VFX test field; see LD_MATCH_START_ABORTED.") : Error);
        return;
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_VFX_TEST_FIELD_READY dummies=%d generation=%u humans=%d"), LockedAISlots.Num(),
        MatchContext.Generation, RosterOrder.Num() - LockedAISlots.Num());
}

bool ALDVFXTestGameMode::IsDummy(const FGuid& Id) const
{
    return LockedAISlots.Contains(Id);
}

const APlayerStart* ALDVFXTestGameMode::SpawnFor(const FGuid& Id) const
{
    const int32 Dummy = LockedAISlots.IndexOfByKey(Id);
    const int32 Seat = Dummy != INDEX_NONE ? LDMatchLifecycle::VFXMaxPlayers + Dummy : RosterOrder.IndexOfByKey(Id);
    return Starts.IsValidIndex(Seat) ? Starts[Seat].Get() : nullptr;
}
