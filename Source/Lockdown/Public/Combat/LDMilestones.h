#pragma once

#include "CoreMinimal.h"
#include "Development/LDDemoContentIds.h"

struct FLDDemoContentDefinitions;
struct FLDDemoMilestoneParameters;

// The five stats in design order (体格, 脸皮, 力道, 脑力, 身手).
enum class ELDMilestoneStat : uint8 { Physique, ThickSkin, Strength, Brains, Agility, Count };

// Each stat's milestone tier, 0 (none) to 3. A higher tier holds the lower ones; falling below a threshold loses the tier.
struct LOCKDOWN_API FLDMilestoneTiers
{
    uint8 Tiers[int32(ELDMilestoneStat::Count)] = {};

    int32 Of(ELDMilestoneStat Stat) const { return Tiers[int32(Stat)]; }
    bool Has(ELDMilestoneStat Stat, int32 Tier) const { return Tier > 0 && Of(Stat) >= Tier; }
    // One bit per stat at the top tier, the only tier other contenders see.
    uint8 TopMask() const;
    bool operator==(const FLDMilestoneTiers& Other) const;
    bool operator!=(const FLDMilestoneTiers& Other) const { return !(*this == Other); }
};

namespace LDMilestones
{
    constexpr int32 TopTier = 3;
    constexpr int32 StatCount = int32(ELDMilestoneStat::Count);

    // The projected points of each stat: allocated plus one per installed card that names the stat.
    struct FStatPoints
    {
        int32 Points[StatCount] = {};
        int32 Of(ELDMilestoneStat Stat) const { return Points[int32(Stat)]; }
    };

    LOCKDOWN_API bool StatOf(ELDDemoStatId Id, ELDMilestoneStat& Out);
    // The catalog stat id ("stat_physique") of a stat; empty for Count.
    LOCKDOWN_API FString StatIdOf(ELDMilestoneStat Stat);
    LOCKDOWN_API bool StatOf(const FString& StatId, ELDMilestoneStat& Out);
    // The points that open Tier (1..3), 0 outside.
    LOCKDOWN_API int64 Threshold(const FLDDemoMilestoneParameters& P, int32 Tier);
    LOCKDOWN_API int32 TierFor(const FLDDemoMilestoneParameters& P, int64 Points);
    LOCKDOWN_API FLDMilestoneTiers TiersOf(const FLDDemoMilestoneParameters& P, const FStatPoints& Points);
    // Adds one installed copy of a card (its stat point); false when the catalog has no such card.
    LOCKDOWN_API bool AddCard(FStatPoints& Points, const FLDDemoContentDefinitions& Content, FName CardId);
    // Adds allocated points of a stat id; false when the id names no stat.
    LOCKDOWN_API bool AddAllocated(FStatPoints& Points, const FString& StatId, int32 Count);
    // 千层: the total shield a holder may carry at this max HP and resistance.
    LOCKDOWN_API int64 LayersCapP2(const FLDDemoMilestoneParameters& P, int64 MaxHpP2, int64 ResistP2);
    // 分期: the cooldown added for MissingP2 momentum, before haste.
    LOCKDOWN_API int64 InstallmentMs(const FLDDemoMilestoneParameters& P, int64 MissingP2);
    // 游斗: the HP a camp member reaches home with when it regains at most RegainBp of MaxHpP2 (10000 = the full reset).
    LOCKDOWN_API int64 LeashReturnHpP2(int64 HpBeforeP2, int64 MaxHpP2, int64 RegainBp);
    // Share of a P2 amount in basis points, floored without overflow.
    LOCKDOWN_API int64 ShareP2(int64 ValueP2, int64 Bp);

    // 掏兜 (Phase 2E): whether a committed hit lays a stack. Only a contender's own third primary basic punch (not an extra
    // strike, a rider or a derived copy) on a carrier does, and one basic action (Token) lays at most one stack, so no copy of
    // the same punch landing in the same instant lays a second.
    struct FPickpocketHit
    {
        bool bThirdPrimary = false;
        bool bExtraStrike = false;
        bool bRider = false;
        bool bDerived = false;
        uint64 Token = 0;
    };
    LOCKDOWN_API bool PickpocketCounts(const FPickpocketHit& Hit, uint64 LastToken, bool bSameCarrierInWindow);
    // The stacks that knock a carrier's emblem down: MILESTONE.PickpocketStacks, or MILESTONE.PickpocketOverheatStacks on a
    // carrier Phase 2F's 8 s stall overheated (never more than a cool carrier needs).
    LOCKDOWN_API int32 PickpocketStacksToKnock(const FLDDemoMilestoneParameters& P, bool bOverheated);
    // 重装接盘 (Phase 2F): the passive push resistance (bp, a term of 1 / (1 + sum)) that cuts a push by CutBp on its own.
    LOCKDOWN_API int64 HeavyCarryResistBp(int64 CutBp);
}
