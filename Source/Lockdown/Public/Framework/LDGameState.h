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

class ALDArenaFenceMarker;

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
    // 画地 for this machine's player: the flagpole ring (bit 0) is painted in Ink while his own zone covers the turf.
    void ShowViewerZoneContests(uint8 Mask, const FLinearColor& Ink) const;
    // Local presentation only: the current public airdrop (D26, #79), never replicated.
    const ALDAirdropMarker* GetAirdropMarker() const { return AirdropMarker.Get(); }
    // 3A: the 外卖雨 daily's extra hotspot drop (PublicMatch.Daily.RainDrop), drawn like the field airdrop.
    const ALDAirdropMarker* GetRainAirdropMarker() const { return RainAirdropMarker.Get(); }
private:
    // The match phases whose public world events (airdrop, charms) are drawn in the scene of this machine.
    bool ShowsWorldEvents() const;
    // Builds the boundary from this machine's world data for an active public match, and removes it otherwise.
    void SyncCaptureMarker();
    TWeakObjectPtr<ALDCaptureMarker> CaptureMarker;
    uint32 CaptureMarkerFailedGeneration = 0;
    void SyncArenaFence();
    TWeakObjectPtr<ALDArenaFenceMarker> ArenaFence;
    uint32 ArenaFenceFailedGeneration = 0;
    // The airdrop ring and crate, rebuilt for each drop serial.
    void SyncAirdropMarker();
    TWeakObjectPtr<ALDAirdropMarker> AirdropMarker;
    uint32 AirdropMarkerFailedGeneration = 0;
    void SyncDropMarker(const FLDAirdropView& Drop, TWeakObjectPtr<ALDAirdropMarker>& Slot, uint32& FailedGeneration);
    TWeakObjectPtr<ALDAirdropMarker> RainAirdropMarker;
    uint32 RainAirdropMarkerFailedGeneration = 0;
    // Phase 2B F3: the black box's crate on its hazard-yellow ring (the airdrop crate, re-tinted), following the public box;
    // the crate stands only while the box lies on the ground (Review1-B).
    void SyncEscortMarker();
    // Review1-B 街口预告烟柱 (client presentation only): the amber smoke ring over each hotspot centre while
    // LDCapture::HotspotSmokeLive holds; a looping local timer re-judges the window while a camp rotation is planned.
    void SyncHotspotSmoke();
    TWeakObjectPtr<class ALDHotspotSmokeMarker> HotspotSmoke;
    FTimerHandle HotspotSmokeTimer;
    TWeakObjectPtr<ALDAirdropMarker> EscortMarker;
    uint32 EscortMarkerFailedGeneration = 0;
    // Phase 5A (client presentation only): the final's emblem prop hovering where it lies (ALDEmblemMarker; a carried one is worn
    // by its carrier's shown body), and the public lockers' smart / cold locker props (ALDLockerMarker).
    void SyncEmblemMarker();
    TWeakObjectPtr<class ALDEmblemMarker> EmblemMarker;
    uint32 EmblemMarkerFailedGeneration = 0;
    void SyncLockerMarker();
    TWeakObjectPtr<class ALDLockerMarker> LockerMarker;
    FLDLobbyView LatestDemoLobby;
    FLDDemoClockView LatestDemoClock;
    FLDPublicMatchView LatestPublicMatch;
    FLDResultView LatestMatchResult;
    FLDKillFeedView LatestKillFeed;
};
