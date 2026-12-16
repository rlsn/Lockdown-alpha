#include "Combat/LDCombatDirector.h"

#include "Character/LDCharacter.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDTacticalRules.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Vision/LDViewTypes.h"

// Issue #345 tactical combat entities (stagger bleeds, slipper pickups, cordon lines, phantom decoys) and dynamic
// synergy state trackers (active_unplug parry miss refund, card_eagle_stance, card_skate_blade, card_hulking_presence).
namespace LDCombatSynergyDetail
{
    double Cm(const FLDDemoRational& Value)
    {
        return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.;
    }

    int64 Share(int64 Value, int64 Bp)
    {
        if (Value <= 0 || Bp <= 0) { return 0; }
        return Value / 10000 * Bp + Value % 10000 * Bp / 10000;
    }

    bool StandsOnAnyIce(const TArray<FLDGroundState>& Grounds, const FVector& FootCm, int64 NowMs)
    {
        for (const FLDGroundState& Ground : Grounds)
        {
            if (Ground.ExpiresAtMs <= NowMs || Ground.Kind != ELDGroundStateKind::Ice) { continue; }
            if (LDCombatElements::GroundContains(Ground, FootCm)) { return true; }
        }
        return false;
    }
}

int64 ALDCombatDirector::BonusMaxHpP2Of(const FLDBodyCombatState& Body) const
{
    const FLDDemoContentSnapshot* Content = Catalog();
    if (!Content) { return 0; }
    return LDTactical::BonusMaxHPOf(Content->Get().Parameters, GrowthLevelOf(Body), Body.Resources.MaxHpP2);
}

double ALDCombatDirector::HulkingAreaScaleOf(const FLDBodyCombatState& Body, int64 AppliedAreaBp) const
{
    TArray<FLDPassiveEffectRef> Hulks;
    FString Error;
    int64 BonusBp = 0;
    const int64 BonusHPP2 = BonusMaxHpP2Of(Body);
    if (BonusHPP2 > 0 && CollectPassiveEffects(Body.AttributeProjection, ELDDemoEffectOp::HulkingPresence, Hulks, Error))
    {
        for (const FLDPassiveEffectRef& Ref : Hulks)
        {
            if (Ref.Effect.LimitP2 > 0)
            {
                BonusBp += (BonusHPP2 / Ref.Effect.LimitP2) * Ref.Effect.RatioBp;
            }
        }
    }
    // 越杀越大: each kill stack widens the areas by DAILY.GrowPerKill.
    const double Grow = LDCombatSourceRules::KillGrowScale(Body.DailyGrowPct);
    return LDTactical::AreaScaleBeside(AppliedAreaBp, FMath::Min<int64>(BonusBp, 10000)) * Grow;
}

FLDReleaseGeometry ALDCombatDirector::ReleaseGeometryOf(const FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms) const
{
    return LDCombatSourceRules::ReleaseGeometryOf(Terms.Target, Terms.Values, HulkingAreaScaleOf(Body, Terms.AreaBp),
        LDCombatSourceRules::KillGrowScale(Body.DailyGrowPct));
}

int64 ALDCombatDirector::PassivePushResistBp(const FLDBodyCombatState& Body) const
{
    // Every passive push resistance source adds here (LDCombatSourceRules::PassivePushKeepBp): 大块头有威慑's knockback_cut
    // per hp_step of bonus max HP, and 重装接盘's cut of the carrier's first push in a wave (Phase 2F).
    const int64 HeavyBp = HeavyCarryResistBp(Body);
    TArray<FLDPassiveEffectRef> Hulks;
    FString Error;
    if (!CollectPassiveEffects(Body.AttributeProjection, ELDDemoEffectOp::HulkingPresence, Hulks, Error) || Hulks.IsEmpty())
    {
        return HeavyBp;
    }
    const int64 BonusHPP2 = BonusMaxHpP2Of(Body);
    if (BonusHPP2 <= 0) { return HeavyBp; }
    int64 SumBp = HeavyBp;
    for (const FLDPassiveEffectRef& Ref : Hulks)
    {
        if (Ref.Effect.LimitP2 > 0)
        {
            SumBp += (BonusHPP2 / Ref.Effect.LimitP2) * Ref.Effect.SecondaryRatioBp;
        }
    }
    return SumBp;
}

bool ALDCombatDirector::IsEagleStanceActive(const FLDBodyCombatState& Body, int64 NowMs) const
{
    TArray<FLDPassiveEffectRef> Eagles;
    FString Error;
    if (!CollectPassiveEffects(Body.BuildProjection, ELDDemoEffectOp::EagleStance, Eagles, Error) || Eagles.IsEmpty())
    {
        return false;
    }
    if (NowMs < Body.EagleLingerUntilMs) { return true; }
    const int64 DelayMs = Eagles[0].Effect.DelayMs;
    return Body.bHasLastStillFoot && DelayMs > 0 && NowMs - Body.StillSinceMs >= DelayMs;
}

bool ALDCombatDirector::AdvanceStaggerBleeds(int64 NowMs, FString& Error)
{
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body = Pair.Value;
        if (!Pair.Key.IsValid() || Body.bPendingDeath || Body.StaggerBleeds.IsEmpty()) { continue; }
        for (int32 Idx = Body.StaggerBleeds.Num() - 1; Idx >= 0; --Idx)
        {
            FLDBodyCombatState::FStaggerBleed& Bleed = Body.StaggerBleeds[Idx];
            while (Bleed.TicksLeft > 0 && Bleed.RemainingP2 > 0 && Bleed.NextTickMs <= NowMs)
            {
                const int64 TickP2 = FMath::Max<int64>(1, Bleed.RemainingP2 / Bleed.TicksLeft);
                Bleed.RemainingP2 = FMath::Max<int64>(0, Bleed.RemainingP2 - TickP2);
                --Bleed.TicksLeft;
                if (Bleed.TicksLeft > 0 && !LDMatchLifecycle::AddDurationMs(Bleed.NextTickMs, Bleed.IntervalMs, Bleed.NextTickMs, Error))
                {
                    return false;
                }
                FLDCombatHit TickHit;
                TickHit.HitId = FGuid::NewGuid();
                TickHit.EffectId = FGuid::NewGuid();
                TickHit.Target = {Body.Victim, Body.Identity};
                TickHit.SourceBody = Bleed.SourceBody;
                TickHit.SourceEntity = Bleed.SourceEntity;
                TickHit.CreditOwner = Bleed.CreditOwner;
                TickHit.Source = Bleed.Source;
                TickHit.HitClass = ELDCombatHitClass::Ability;
                TickHit.BaseP2 = TickP2;
                TickHit.bStatusSettle = true;
                TickHit.bPeriodic = true;
                TickHit.bDotTick = true;
                TickHit.bSilent = true;
                PendingHits.Add(MoveTemp(TickHit));
            }
            if (Bleed.TicksLeft <= 0 || Bleed.RemainingP2 <= 0)
            {
                Body.StaggerBleeds.RemoveAt(Idx);
            }
        }
    }
    return true;
}

bool ALDCombatDirector::AdvanceSynergyStates(int64 NowMs, FString& Error)
{
    using namespace LDCombatSynergyDetail;
    const FLDDemoContentSnapshot* Content = Catalog();
    for (auto& Pair : Bodies)
    {
        ALDCharacter* Actor = Pair.Key.Get();
        FLDBodyCombatState& Body = Pair.Value;
        if (!Actor || Body.bPendingDeath) { continue; }
        const FVector Foot = FootOf(*Actor);

        // 2. card_eagle_stance: track standing-still duration and linger window.
        {
            TArray<FLDPassiveEffectRef> Eagles;
            if (!CollectPassiveEffects(Body.BuildProjection, ELDDemoEffectOp::EagleStance, Eagles, Error)) { return false; }
            if (!Eagles.IsEmpty())
            {
                const bool bWasEagle = Body.bEagleStanceActive;
                if (!Body.bHasLastStillFoot)
                {
                    Body.bHasLastStillFoot = true;
                    Body.LastStillFootCm = Foot;
                    Body.StillSinceMs = NowMs;
                }
                else if (FVector::Dist2D(Foot, Body.LastStillFootCm) > 4.0)
                {
                    const int64 DelayMs = Eagles[0].Effect.DelayMs;
                    if (DelayMs > 0 && NowMs - Body.StillSinceMs >= DelayMs)
                    {
                        int64 LingerUntil = 0;
                        if (!LDMatchLifecycle::AddDurationMs(NowMs, Eagles[0].Effect.DurationMs, LingerUntil, Error)) { return false; }
                        Body.EagleLingerUntilMs = FMath::Max(Body.EagleLingerUntilMs, LingerUntil);
                        LedgerCardTriggered(Body, Eagles[0].Key);
                    }
                    Body.LastStillFootCm = Foot;
                    Body.StillSinceMs = NowMs;
                }
                const bool bNowEagle = IsEagleStanceActive(Body, NowMs);
                Body.bEagleStanceActive = bNowEagle;
                if (bWasEagle != bNowEagle && !RefreshTemporary(Body, Actor, NowMs, Error)) { return false; }
            }
        }

        // 3. card_skate_blade: track standing on any ice (own or enemy) + enemies sliding/pushed on ice per 100cm.
        const bool bNowAnyIce = StandsOnAnyIce(GroundStates, Foot, NowMs);
        if (bNowAnyIce != Body.bOnAnyIce)
        {
            Body.bOnAnyIce = bNowAnyIce;
            if (!RefreshTemporary(Body, Actor, NowMs, Error)) { return false; }
        }
        const bool bSlidingOrPushedOnIce = bNowAnyIce && (Body.bOnEnemyIce || LDTactical::HasActiveRoot(Body.Knockbacks, NowMs));
        if (bSlidingOrPushedOnIce)
        {
            if (!Body.bTrackingIceSlide)
            {
                Body.bTrackingIceSlide = true;
                Body.LastIceSlideFootCm = Foot;
                Body.IceSlideAccumCm = 0.;
            }
            else
            {
                Body.IceSlideAccumCm += FVector::Dist2D(Foot, Body.LastIceSlideFootCm);
                Body.LastIceSlideFootCm = Foot;
                for (auto& HolderPair : Bodies)
                {
                    FLDBodyCombatState& Holder = HolderPair.Value;
                    if (!HolderPair.Key.IsValid() || Holder.bPendingDeath || Holder.Victim.EntityId == Body.Victim.EntityId
                        || IsIsolated(Holder.Victim.EntityId, Body))
                    { continue; }
                    TArray<FLDPassiveEffectRef> Skates;
                    if (!CollectPassiveEffects(Holder.AttributeProjection, ELDDemoEffectOp::SkateBlade, Skates, Error)) { return false; }
                    if (Skates.IsEmpty()) { continue; }
                    const double StepCm = FMath::Max(25., Cm(Skates[0].Effect.DistanceCm));
                    if (Body.IceSlideAccumCm >= StepCm && Content)
                    {
                        const int32 Cuts = int32(Body.IceSlideAccumCm / StepCm);
                        Body.IceSlideAccumCm -= double(Cuts) * StepCm;
                        int64 BaseP2 = 0, APBp = 0;
                        for (const FLDPassiveEffectRef& Ref : Skates) { BaseP2 += Ref.Effect.BaseP2; APBp += Ref.Effect.APRatioBp; }
                        FLDCombatHit Cut;
                        Cut.HitId = FGuid::NewGuid();
                        Cut.EffectId = FGuid::NewGuid();
                        Cut.Target = {Body.Victim, Body.Identity};
                        Cut.SourceBody = {Holder.Victim, Holder.Identity};
                        Cut.SourceEntity = Holder.Victim.EntityId;
                        Cut.CreditOwner = Holder.Victim.Kind == ELDVictimKind::Contender ? Holder.Victim.EntityId : FGuid();
                        Cut.Source = Skates[0].Source;
                        Cut.HitClass = ELDCombatHitClass::Ability;
                        Cut.BaseP2 = BaseP2 * Cuts;
                        Cut.APRatioBp = APBp * Cuts;
                        Cut.SourceADP2 = Holder.AttributeProjection.Final.ADP2;
                        Cut.SourceAPP2 = Holder.AttributeProjection.Final.APP2;
                        Cut.bAddedDamage = true;
                        PendingHits.Add(MoveTemp(Cut));
                        LedgerCardTriggered(Holder, Skates[0].Key);
                    }
                }
            }
        }
        else
        {
            Body.bTrackingIceSlide = false;
            Body.IceSlideAccumCm = 0.;
        }
    }
    ShardBursts.RemoveAll([NowMs](const FLDCombatShardBurst& Burst) { return Burst.ExpiresAtMs <= NowMs; });
    return true;
}
