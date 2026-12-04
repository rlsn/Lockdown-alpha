#pragma once

#include "CoreMinimal.h"
#include "Development/LDGrowthProtocol.h"
#include "Combat/LDCombatTypes.h"
#include "LDResearchWorkbench.generated.h"

struct FLDGrowthBuild;
struct FLDProgressionState;
struct FLDDemoContentDefinitions;

// A recipe, not a savegame: no request ids, revisions, card serials, live effects or opponent secrets.
USTRUCT()
struct LOCKDOWN_API FLDResearchBuild
{
    GENERATED_BODY()
    UPROPERTY() uint8 Level = 0;
    UPROPERTY() int64 XP = 0;
    UPROPERTY() int64 ExtraPoints = 0;
    UPROPERTY() int64 ShopSpentPoints = 0;
    UPROPERTY() TArray<int32> Points;
    UPROPERTY() TArray<FLDActiveSlotView> Actives;
    UPROPERTY() TArray<FLDCardInstanceView> Cards;
};

USTRUCT()
struct LOCKDOWN_API FLDResearchSample
{
    GENERATED_BODY()
    UPROPERTY() uint32 Match = 0;
    UPROPERTY() int64 AtMs = 0;
    UPROPERTY() uint64 BuildRevision = 0;
    UPROPERTY() FLDResearchBuild Build;
    // ELDBlueprintFact order, summed from the existing Combat ledger.
    UPROPERTY() TArray<int64> Facts;
    UPROPERTY() TArray<FLDDamageLine> Sources;
};

namespace LDResearch
{
    inline constexpr int32 MaxCards = 128;
    inline constexpr int32 PresetSlots = 8;
    LOCKDOWN_API bool SameBuild(const FLDResearchBuild& A, const FLDResearchBuild& B);
    LOCKDOWN_API bool Shape(const FLDResearchBuild& Recipe, bool bEmpty = false);
    LOCKDOWN_API FLDResearchBuild Capture(const FLDGrowthBuild& Build, const FLDProgressionState& Progression);
    // Builds and validates entirely before touching authority state; reuses the ordinary install rules.
    LOCKDOWN_API ELDGrowthReason Compile(const FLDDemoContentDefinitions& Content, const FLDResearchBuild& Recipe,
        uint16 NextSerial, FLDGrowthBuild& Out, FString& Error);
    LOCKDOWN_API bool EncodePreset(const FString& Catalog, const FString& Map, const FLDResearchBuild& Recipe,
        const FVector& Bookmark, FString& Json, FString& Error);
    LOCKDOWN_API bool DecodePreset(const FString& Catalog, const FString& Map, const FString& Json,
        FLDResearchBuild& Recipe, FVector& Bookmark, FString& Error);
    LOCKDOWN_API bool Save(int32 Slot, const FString& Catalog, const FString& Map, const FLDResearchBuild& Recipe,
        const FVector& Bookmark, FString& Error);
    LOCKDOWN_API bool Load(int32 Slot, const FString& Catalog, const FString& Map, FLDResearchBuild& Recipe,
        FVector& Bookmark, FString& Error);
}
