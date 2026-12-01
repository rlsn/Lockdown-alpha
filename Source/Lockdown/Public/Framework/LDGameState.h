#pragma once
#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/GameStateBase.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDCaptureTypes.h"
#include "World/LDAirdropMarker.h"
#include "World/LDCaptureMarker.h"
#include "LDGameState.generated.h"

UCLASS()
class LOCKDOWN_API ALDPlayerState : public APlayerState
{
    GENERATED_BODY()
public:
    ALDPlayerState();
};

UCLASS()
class LOCKDOWN_API ALDGameState : public AGameStateBase
{
    GENERATED_BODY()
public:
    UPROPERTY(ReplicatedUsing=OnRep_DemoLobby) FLDLobbyView DemoLobby;
    UFUNCTION() void OnRep_DemoLobby();
    UPROPERTY(ReplicatedUsing=OnRep_DemoClock) FLDDemoClockView DemoClock;
    UFUNCTION() void OnRep_DemoClock();
    // Capture/endgame public read models: the circle, the frozen result and the kill feed.
    UPROPERTY(ReplicatedUsing=OnRep_PublicMatch) FLDPublicMatchView PublicMatch;
    UFUNCTION() void OnRep_PublicMatch();
    UPROPERTY(ReplicatedUsing=OnRep_MatchResult) FLDResultView MatchResult;
    UFUNCTION() void OnRep_MatchResult();
    UPROPERTY(ReplicatedUsing=OnRep_KillFeed) FLDKillFeedView KillFeed;
    UFUNCTION() void OnRep_KillFeed();
    UFUNCTION(NetMulticast, Reliable)
    void MulticastPlayerDeathFx(FVector_NetQuantize Floor, FVector_NetQuantizeNormal Normal, FVector_NetQuantizeNormal Away);
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    // Local presentation only: the visible flagpole boundary of the current match, never replicated.
    const ALDCaptureMarker* GetCaptureMarker() const { return CaptureMarker.Get(); }
    // Turf Rush: the markers of turfs 1.. (turf 0 is the capture marker), in public order.
    TArray<const ALDCaptureMarker*> GetTurfMarkers() const;
    // 画地 for this machine's player: the turf rings (bit n = turf n, turf 0 the capture marker) his own zone contests,
    // painted in Ink; the others in their state's ink.
    void ShowViewerZoneContests(uint8 Mask, const FLinearColor& Ink) const;
    // Local presentation only: the current public airdrop (D26, #79), never replicated.
    const ALDAirdropMarker* GetAirdropMarker() const { return AirdropMarker.Get(); }
private:
    // The match phases whose public world events (airdrop, charms) are drawn in the scene of this machine.
    bool ShowsWorldEvents() const;
    // Builds the boundary from this machine's world data for an active public match, and removes it otherwise.
    void SyncCaptureMarker();
    TWeakObjectPtr<ALDCaptureMarker> CaptureMarker;
    uint32 CaptureMarkerFailedGeneration = 0;
    TArray<TWeakObjectPtr<ALDCaptureMarker>> TurfMarkers;
    // The airdrop ring and crate, rebuilt for each drop serial.
    void SyncAirdropMarker();
    TWeakObjectPtr<ALDAirdropMarker> AirdropMarker;
    uint32 AirdropMarkerFailedGeneration = 0;
    FLDLobbyView LatestDemoLobby;
    FLDDemoClockView LatestDemoClock;
    FLDPublicMatchView LatestPublicMatch;
    FLDResultView LatestMatchResult;
    FLDKillFeedView LatestKillFeed;
};
