#pragma once

#include "Framework/LDGameMode.h"
#include "Framework/LDPracticeRoom.h"
#include "Development/LDGrowthProtocol.h"
#include "LDVFXTestGameMode.generated.h"

class APlayerStart;
class ALDPracticeRoomState;

UCLASS()
class LOCKDOWN_API ALDVFXTestGameMode : public ALDGameMode
{
    GENERATED_BODY()

public:
    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual void StartPlay() override;
    virtual void PostLogin(APlayerController* NewPlayer) override;
    virtual bool IsVFXTestMode() const override { return true; }

    static constexpr int64 DummyRespawnWaitMs = 3000;
    static bool IsTestWorld(const UWorld* World);
    static bool IsSpawnTag(FName Tag);
    static bool CollectStarts(UWorld* World, TArray<APlayerStart*>& Out, FString& Error);
    bool IsDummy(const FGuid& Id) const;
    const APlayerStart* SpawnFor(const FGuid& Id) const;
    bool HasInfiniteDummyHealth() const { return bInfiniteDummyHealth; }
    bool SetDummyInfiniteHealth(bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Detail);

    // ---- P4-C 后街练功场 (LDPracticeRoom.h): the strip's toggles, committed by ALDGrowthDirector inside the Transactions permit
    // (ELDDevTestOp SetPractice*). None when applied; otherwise nothing changed and Detail says why.
    // A 好友斗牛 death stands again where the body fell after this wait, full (the approved P4-C design).
    static constexpr int64 DuelRespawnWaitMs = LDPracticeRoom::DuelRespawnWaitMs;
    // ① The caller's combat price: Amount 0 无限连招 (unlimited skills), 8 / 16 the real cooldowns and momentum bar (the level
    // itself is raised by the growth reward path before this runs).
    ELDGrowthReason SetPracticeBudget(const FGuid& Contender, int64 Amount, const FLDGameplayWritePermit& Permit, FString& Detail);
    // ② Room-wide sparring mode; an unavailable mode (LDPracticeRoom::IsSparringAvailable) is refused.
    ELDGrowthReason SetPracticeSparring(int64 Mode, const FLDGameplayWritePermit& Permit, FString& Detail);
    // ③ 一键复原街区: every human's cooldown tracks ready (its unlimited setting kept) and LDPracticeRoom::OnBlockReset raised
    // for the breakable props; 好友斗牛 PK on or off.
    ELDGrowthReason ResetPracticeBlock(const FLDGameplayWritePermit& Permit, FString& Detail);
    ELDGrowthReason SetPracticeDuel(bool bOn, const FLDGameplayWritePermit& Permit, FString& Detail);
    ELDPracticeSparring GetSparring() const { return Sparring; }
    bool IsDuel() const { return bDuel; }
    uint32 GetBlockResets() const { return BlockResets; }
    // A human seat of this field (not one of its dummies).
    bool IsPracticeHuman(const FGuid& Id) const;
    // Read by the authority's combat, camp and life rules (the practice field only; every other mode never asks):
    // Source's effect may not reach Target (duel off, two different humans).
    bool IsolatesPracticeHit(const FGuid& Source, const FGuid& Target) const;
    // 木桩: the monster dummies take no hostile source.
    bool MonstersStandStill() const { return LDPracticeRoom::MonstersStandStill(Sparring); }
    // 好友斗牛: a dead human stands again where his body fell, after DuelRespawnWaitMs instead of OrdinaryMs.
    bool RespawnsInPlace(const FGuid& Id) const { return bDuel && IsPracticeHuman(Id); }
    int64 PracticeRespawnWaitMs(const FGuid& Id, int64 OrdinaryMs) const { return LDPracticeRoom::RespawnWaitMs(bDuel, IsPracticeHuman(Id), OrdinaryMs); }

private:
    void PublishRoomState();
    UPROPERTY() TObjectPtr<ALDPracticeRoomState> RoomState;
    ELDPracticeSparring Sparring = ELDPracticeSparring::MonstersFightBack;
    bool bDuel = false;
    uint32 BlockResets = 0;
    void TryStartTest();
    TArray<TWeakObjectPtr<APlayerStart>> Starts;
    FTimerHandle ArrivalTimer;
    int32 ExpectedPlayers = 1;
    bool bWorldReady = false;
    bool bInfiniteDummyHealth = false;
};
