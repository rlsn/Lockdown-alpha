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
    UPROPERTY() int64 GuardMs = 0;
    UPROPERTY() int64 DeliverMs = 0;
    UPROPERTY() int32 WinScore = 0;
    // The arena centre (final_capture).
    UPROPERTY() FVector CentreCm = FVector::ZeroVector;
};

struct LOCKDOWN_API FLDShowdownParameters
{
    int64 UnlockDelayMs = 0;
    int64 SprayMs = 0;
    int64 GuardMs = 0;
    int64 DurationMs = 0;
    int64 CooldownMs = 0;
    int64 RespawnMs = 0;
    int64 DeliverMs = 0;
    int64 DropKeepMs = 0;
    int32 WinScore = 0;
    double DeliveryRadiusCm = 0;
    double PickupRadiusCm = 0;

    static bool FromContent(const FLDDemoContentParameters& Content, FLDShowdownParameters& Out, FString& Error);
    bool Validate(FString& Error) const;
};
