#pragma once

#include "Framework/LDGameMode.h"
#include "LDVFXTestGameMode.generated.h"

class APlayerStart;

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

private:
    void TryStartTest();
    TArray<TWeakObjectPtr<APlayerStart>> Starts;
    FTimerHandle ArrivalTimer;
    int32 ExpectedPlayers = 1;
    bool bWorldReady = false;
    bool bInfiniteDummyHealth = false;
};
