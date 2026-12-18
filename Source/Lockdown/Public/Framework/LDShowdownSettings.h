#pragma once

#include "CoreMinimal.h"
#include "LDShowdownSettings.generated.h"

struct FLDDemoContentParameters;

// The final field (Turf Rush, App Spec §2.2): when it began and ends, and its turf and score terms, public to everyone.
USTRUCT()
struct LOCKDOWN_API FLDShowdownView
{
    GENERATED_BODY()
    UPROPERTY() bool bStarted = false;
    UPROPERTY() int64 StartedAtMs = 0;
    UPROPERTY() int64 EndsAtMs = 0;
    UPROPERTY() int64 SprayMs = 0;
    // The spray progress floors, ascending inside SprayMs.
    UPROPERTY() TArray<int64> SprayFloorsMs;
    UPROPERTY() int64 DeliverMs = 0;
    UPROPERTY() int64 EmblemLifeMs = 0;
    UPROPERTY() int32 WinScore = 0;
    // Phase 2F 加速带: the final's final_boost_* pads on the streets (none: the pads are off) and the disk a body steps on.
    UPROPERTY() TArray<FVector> BoostPadsCm;
    // P3-C: each pad's forward along its road (unit, pitched with the slope, towards the gate its route leads to), one per
    // BoostPadsCm entry (LDFieldEscort::SeatBoostPads); the runway's chevrons and air flow point this way.
    UPROPERTY() TArray<FVector> BoostPadForwards;
    UPROPERTY() float BoostRadiusCm = 0.f;
};

struct LOCKDOWN_API FLDShowdownParameters
{
    int64 UnlockDelayMs = 0;
    int64 SprayMs = 0;
    TArray<int64> SprayFloorsMs;
    int64 DurationMs = 0;
    // The wait between the wave's emblem leaving (delivered or expired) and the turf reopening.
    int64 CooldownMs = 0;
    int64 RespawnMs = 0;
    int64 DeliverMs = 0;
    int64 EmblemLifeMs = 0;
    // SHOWDOWN.EmblemPickupFloorSec: the life a dropped emblem's new carrier is guaranteed (FLDTurfRushParams::PickupFloorMs).
    int64 EmblemPickupFloorMs = 0;
    int32 WinScore = 0;
    double DeliveryRadiusCm = 0;
    double PickupRadiusCm = 0;
    // A completed spray pays SprayPoints attribute points for each contender's first SprayPointCap sprays, and grants
    // MintShieldMaxHPBp of his max HP as a shield for MintShieldMs.
    int64 SprayPoints = 0;
    int64 SprayPointCap = 0;
    int64 MintShieldMaxHPBp = 0;
    int64 MintShieldMs = 0;

    static bool FromContent(const FLDDemoContentParameters& Content, FLDShowdownParameters& Out, FString& Error);
    bool Validate(FString& Error) const;
};
