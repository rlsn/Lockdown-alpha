#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDTacticalRules.h"
#include "Combat/LDControlRules.h"
#include "Combat/LDMilestones.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDLifeAuthority.h"

// Stat milestones on Combat's body records (APP_SPEC §4): each rule reads only its holder's projected tier and MILESTONE.*.
namespace LDCombatMilestoneDetail
{
    const FLDBodyCombatState* LivingContender(const TMap<TWeakObjectPtr<ALDCharacter>,FLDBodyCombatState>& Bodies,
        const FGuid& Contender, const ALDCharacter** OutActor=nullptr)
    {
        for (const auto& Pair : Bodies)
        {
            const FLDBodyCombatState& Body=Pair.Value;
            if (Pair.Key.IsValid() && !Body.bPendingDeath && Body.Victim.Kind==ELDVictimKind::Contender
                && Body.Victim.EntityId==Contender)
            {
                if (OutActor) { *OutActor=Pair.Key.Get(); }
                return &Body;
            }
        }
        return nullptr;
    }
}

bool ALDCombatDirector::HasMilestone(const FLDBodyCombatState& Body, ELDMilestoneStat Stat, int32 Tier)
{
    return Body.Victim.Kind==ELDVictimKind::Contender && Body.BuildProjection.Milestones.Has(Stat,Tier);
}

int32 ALDCombatDirector::MilestoneTierOf(const FGuid& Contender, ELDMilestoneStat Stat) const
{
    const FLDBodyCombatState* Body=LDCombatMilestoneDetail::LivingContender(Bodies,Contender);
    return Body ? Body->BuildProjection.Milestones.Of(Stat) : 0;
}

void ALDCombatDirector::ReadZoneContests(const FVector2D& CentreCm, double RadiusCm, int64 NowMs, TArray<FGuid>& Out) const
{
    Out.Reset();
    const ILDLifeAuthority* Mode=Authority();
    for (const FLDCombatZone& Zone : Zones)
    {
        const FGuid& ZoneOwner=Zone.CreditOwner;
        if (!ZoneOwner.IsValid() || Out.Contains(ZoneOwner) || NowMs<Zone.StartMs || NowMs>=Zone.EndMs) { continue; }
        if (FVector2D::Distance(FVector2D(Zone.CentreCm),CentreCm)>Zone.RadiusCm+RadiusCm) { continue; }
        const FLDBodyCombatState* Body=LDCombatMilestoneDetail::LivingContender(Bodies,ZoneOwner);
        if (!Body || Body->IsolationGroup.IsValid() || !HasMilestone(*Body,ELDMilestoneStat::Brains,LDMilestones::TopTier)
            || (Mode && Mode->IsContenderProtected(ZoneOwner)))
        {
            continue;
        }
        Out.Add(ZoneOwner);
    }
}

void ALDCombatDirector::ReadZoneHolds(const FVector2D& CentreCm, double RadiusCm, int64 NowMs,
    TConstArrayView<TPair<FGuid, FVector2D>> Feet, TArray<FGuid>& Out) const
{
    Out.Reset();
    TArray<FGuid> Holders;
    ReadZoneContests(CentreCm, RadiusCm, NowMs, Holders);
    if (Holders.IsEmpty()) { return; }
    for (const FLDCombatZone& Zone : Zones)
    {
        if (!Holders.Contains(Zone.CreditOwner) || NowMs < Zone.StartMs || NowMs >= Zone.EndMs
            || FVector2D::Distance(FVector2D(Zone.CentreCm), CentreCm) > Zone.RadiusCm + RadiusCm)
        {
            continue;
        }
        for (const TPair<FGuid, FVector2D>& Foot : Feet)
        {
            if (Foot.Key != Zone.CreditOwner && !Out.Contains(Foot.Key)
                && FVector2D::Distance(FVector2D(Zone.CentreCm), Foot.Value) <= Zone.RadiusCm)
            {
                Out.Add(Foot.Key);
            }
        }
    }
}

int64 ALDCombatDirector::LeashRegainBp(TConstArrayView<FLDCombatBodyRef> HostileSources, TArray<FGuid>* OutHolders) const
{
    if (OutHolders) { OutHolders->Reset(); }
    const FLDDemoContentSnapshot* Content=Catalog();
    int64 Bp=10000;
    for (const FLDCombatBodyRef& Hostile : HostileSources)
    {
        if (!Content || MilestoneTierOf(Hostile.Victim.EntityId,ELDMilestoneStat::Agility)<1) { continue; }
        Bp=Content->Get().Parameters.Milestone.LeashRegainBp;
        if (OutHolders) { OutHolders->AddUnique(Hostile.Victim.EntityId); }
    }
    return Bp;
}

void ALDCombatDirector::NoteLeashHeld(TConstArrayView<FGuid> Holders)
{
    for (const FGuid& Holder : Holders)
    {
        if (FLDCombatEntityRecord* Record=FindRecord(Holder); Record && Record->Kind==ELDVictimKind::Contender)
        {
            ++Record->LeashHeldCount;
            MarkViewChanged(Holder);
        }
    }
}

void ALDCombatDirector::NoteEmblemKnocked(const FGuid& Source, const FGuid& Carrier)
{
    if (FLDCombatEntityRecord* Record=FindRecord(Source)) { ++Record->KnockedCount; MarkViewChanged(Source); }
    if (FLDCombatEntityRecord* Record=FindRecord(Carrier)) { ++Record->KnockedOffCount; MarkViewChanged(Carrier); }
}

void ALDCombatDirector::ReadZoneClaims(const FVector2D& CentreCm, double RadiusCm, int64 NowMs, TArray<TPair<FGuid, FGuid>>& Out) const
{
    Out.Reset();
    TArray<FGuid> Holders;
    ReadZoneContests(CentreCm, RadiusCm, NowMs, Holders);
    if (Holders.IsEmpty()) { return; }
    for (const FLDCombatZone& Zone : Zones)
    {
        if (!Holders.Contains(Zone.CreditOwner) || NowMs < Zone.StartMs || NowMs >= Zone.EndMs
            || FVector2D::Distance(FVector2D(Zone.CentreCm), CentreCm) > Zone.RadiusCm + RadiusCm)
        {
            continue;
        }
        Out.AddUnique({Zone.CreditOwner, Zone.EffectId});
    }
}

bool ALDCombatDirector::IsHardControlled(const FGuid& Contender, int64 NowMs) const
{
    const FLDBodyCombatState* Body=LDCombatMilestoneDetail::LivingContender(Bodies,Contender);
    return Body && (LDTactical::HasActiveRoot(Body->Roots,NowMs) || LDTactical::HasActiveRoot(Body->Stuns,NowMs)
        || LDTactical::HasActiveRoot(Body->Disarms,NowMs) || LDControl::IsTaunted(Body->Taunt,NowMs)
        || LDTactical::HasActiveRoot(Body->Silences,NowMs) || LDTactical::HasActiveRoot(Body->Knockbacks,NowMs));
}

int64 ALDCombatDirector::HeavyCarryResistBp(const FLDBodyCombatState& Body) const
{
    const ALDGameMode* Mode=Core();
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Mode || !Content || Body.bPendingDeath || !HasMilestone(Body,ELDMilestoneStat::Physique,LDMilestones::TopTier)
        || !Mode->TurfRush.IsActive()) { return 0; }
    const FLDEmblem* Carried=Mode->TurfRush.FindCarried(Body.Victim.EntityId);
    const FLDCombatEntityRecord* Record=FindRecord(Body.Victim.EntityId);
    if (!Carried || !Record || Record->HeavyCarryWave==Carried->Serial) { return 0; }
    return LDMilestones::HeavyCarryResistBp(Content->Get().Parameters.Milestone.HeavyCarryPushCutBp);
}

void ALDCombatDirector::SpendHeavyCarry(FLDBodyCombatState& Body, const ULDCharacterMovementComponent& Move, double PushBeforeCm,
    double PushAfterCm, int64 NowMs)
{
    // StartDemoDash succeeds without a motion when blocking geometry leaves the push no ground to cover.
    if (!Move.IsDashing() || HeavyCarryResistBp(Body)<=0) { return; }
    const ALDGameMode* Mode=Core();
    const FLDEmblem* Carried=Mode ? Mode->TurfRush.FindCarried(Body.Victim.EntityId) : nullptr;
    FLDCombatEntityRecord* Record=FindRecord(Body.Victim.EntityId);
    if (!Carried || !Record) { return; }
    Record->HeavyCarryWave=Carried->Serial;
    ++Record->HeavyCarryCount;
    MarkViewChanged(Body.Victim.EntityId);
    UE_LOG(LogLDCombat,Display,TEXT("LD_MILESTONE_HEAVY_CARRY t=%lld contender=%s emblem=%llu push_cm=%.0f kept_cm=%.0f"),NowMs,
        *LDLog::Id(Body.Victim.EntityId),Carried->Serial,PushBeforeCm,PushAfterCm);
}

void ALDCombatDirector::NoteZoneChannelHold(const FGuid& Holder)
{
    if (FLDCombatEntityRecord* Record=FindRecord(Holder)) { ++Record->ZoneChannelHoldCount; MarkViewChanged(Holder); }
}

void ALDCombatDirector::ReadOwnerMilestones(const FLDBodyCombatState& Body, int64 NowMs, FLDCombatOwnerView& Out) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content || Body.bPendingDeath) { return; }
    const FLDDemoMilestoneParameters& P=Content->Get().Parameters.Milestone;
    if (HasMilestone(Body,ELDMilestoneStat::ThickSkin,2))
    {
        Out.ShieldCapP2=LDMilestones::LayersCapP2(P,Body.Resources.MaxHpP2,Body.AttributeProjection.Final.ResistP2);
    }
    if (HasMilestone(Body,ELDMilestoneStat::ThickSkin,LDMilestones::TopTier))
    {
        Out.HoldShieldNeedP2=FMath::Max<int64>(1,LDMilestones::ShareP2(Body.Resources.MaxHpP2,P.HoldShieldMaxHPBp));
    }
    if (Body.PickpocketStacks>0 && NowMs-Body.PickpocketAtMs<=P.PickpocketWindowMs)
    {
        Out.PickpocketTarget=Body.PickpocketTarget;
        Out.PickpocketStacks=Body.PickpocketStacks;
        Out.PickpocketUntilMs=Body.PickpocketAtMs+P.PickpocketWindowMs;
    }
}

bool ALDCombatDirector::HoldsChannelAgainstControl(const FGuid& Contender) const
{
    const FLDBodyCombatState* Body=LDCombatMilestoneDetail::LivingContender(Bodies,Contender);
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Body || !Content || !HasMilestone(*Body,ELDMilestoneStat::ThickSkin,LDMilestones::TopTier)) { return false; }
    const int64 NeedP2=LDMilestones::ShareP2(Body->Resources.MaxHpP2,Content->Get().Parameters.Milestone.HoldShieldMaxHPBp);
    return Body->Resources.ShieldP2>0 && Body->Resources.ShieldP2>=NeedP2;
}

int64 ALDCombatDirector::LayeredShieldGrant(const FLDBodyCombatState& Body, int64 AmountP2, int64 NowMs,
    int64& InOutDurationMs) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content || AmountP2<=0 || !HasMilestone(Body,ELDMilestoneStat::ThickSkin,2)) { return AmountP2; }
    // 千层: never expires; the total stays under the cap at the holder's max HP and resistance.
    const int64 CapP2=LDMilestones::LayersCapP2(Content->Get().Parameters.Milestone,Body.Resources.MaxHpP2,
        Body.AttributeProjection.Final.ResistP2);
    InOutDurationMs=MAX_int64-NowMs;
    return FMath::Clamp<int64>(CapP2-Body.Resources.ShieldP2,0,AmountP2);
}

bool ALDCombatDirector::StockpileOverflow(FLDBodyCombatState& Body, int64 OverflowP2, int64 NowMs, FString& Error)
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (OverflowP2<=0 || Body.bPendingDeath || !Content || !HasMilestone(Body,ELDMilestoneStat::Physique,1)) { return true; }
    // The shield is one pool: the overflow tops it up while the whole shield is under 存粮's cap, and the shield then
    // lasts until broken (GrantShieldTo applies rot, a live received share and 千层's cap).
    const int64 CapP2=LDMilestones::ShareP2(Body.Resources.MaxHpP2,Content->Get().Parameters.Milestone.StockpileShieldMaxHPBp);
    const int64 HeldP2=Body.ShieldLive(NowMs) ? Body.Resources.ShieldP2 : 0;
    const int64 AddP2=FMath::Min(OverflowP2,CapP2-HeldP2);
    if (AddP2<=0) { return true; }
    return GrantShieldTo(Body,AddP2,MAX_int64-NowMs,FGuid::NewGuid(),Body.Victim.EntityId,NowMs,Error,FLDCombatSourceRef(),CapP2);
}

void ALDCombatDirector::DamagedMomentum(FLDBodyCombatState& Body, int64 DamageP2, bool bHostile, int64 NowMs)
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!bHostile || DamageP2<=0 || Body.bPendingDeath || !Content || NowMs<Body.DamagedMomentumReadyAtMs
        || !HasMilestone(Body,ELDMilestoneStat::ThickSkin,1))
    {
        return;
    }
    const FLDDemoContentParameters& P=Content->Get().Parameters;
    GrantMomentum(Body,LDMilestones::ShareP2(P.Momentum.BasicPerRefP2,P.Milestone.DamagedMomentumBp),ELDMomentumBook::Other);
    Body.DamagedMomentumReadyAtMs=NowMs+P.Milestone.DamagedMomentumIntervalMs;
}

void ALDCombatDirector::NoteHealthPaid(FLDBodyCombatState& Body, int64 PaidP2, int64 NowMs)
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (PaidP2<=0 || !Content || !HasMilestone(Body,ELDMilestoneStat::Physique,2)) { return; }
    // 回本: every payment adds to the reclaimable HP and restarts its window.
    Body.ReclaimP2=FMath::Min(Body.ReclaimP2+PaidP2,FMath::Max<int64>(0,Body.Resources.MaxHpP2-Body.Resources.HpP2));
    Body.ReclaimUntilMs=NowMs+Content->Get().Parameters.Milestone.ReclaimMs;
    MarkViewChanged(Body.Victim.EntityId);
}

bool ALDCombatDirector::ReclaimOnDamage(FLDBodyCombatState& Source, int64 DealtP2, int64 NowMs, FString& Error)
{
    if (DealtP2<=0 || Source.ReclaimP2<=0 || NowMs>=Source.ReclaimUntilMs || Source.bPendingDeath) { return true; }
    const int64 AmountP2=FMath::Min(DealtP2,Source.ReclaimP2);
    Source.ReclaimP2-=AmountP2;
    if (Source.ReclaimP2<=0) { Source.ReclaimUntilMs=0; }
    MarkViewChanged(Source.Victim.EntityId);
    // A heal like any other: rot cuts it; its overflow (none, below the paid health) feeds no other rule.
    FString HealError;
    HealBody(Source,AmountP2,FLDCombatSourceRef(),nullptr,FGuid(),&HealError);
    if (!HealError.IsEmpty()) { Error=HealError; return false; }
    return true;
}

bool ALDCombatDirector::FinisherCrit(const FLDBodyCombatState& Source, const FLDCombatBodyRef& Target) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content || !HasMilestone(Source,ELDMilestoneStat::Strength,1) || Target.Victim.Kind!=ELDVictimKind::CampMember) { return false; }
    const FLDBodyCombatState* Body=FindBody(Target);
    return Body && !Body->bPendingDeath && Body->Resources.MaxHpP2>0 && Body->Resources.HpP2>0
        && Body->Resources.HpP2<LDMilestones::ShareP2(Body->Resources.MaxHpP2,Content->Get().Parameters.Milestone.FinisherHPBp);
}

bool ALDCombatDirector::InstallmentApplies(const FLDBodyCombatState& Body, bool bInnate, bool bOtherPayment, int64 CostP2) const
{
    return !bInnate && !bOtherPayment && CostP2>0 && Body.Resources.MomentumP2<CostP2
        && HasMilestone(Body,ELDMilestoneStat::Brains,2);
}

void ALDCombatDirector::NotePickpocket(FLDBodyCombatState& Source, const FLDCombatHit& Hit, int64 NowMs)
{
    ALDGameMode* Mode=Core();
    const FLDDemoContentSnapshot* Content=Catalog();
    const FGuid& Victim=Hit.Target.Victim.EntityId;
    const bool bCarrier=Mode && ((Mode->TurfRush.IsActive() && Mode->TurfRush.IsCarrying(Victim)) || Mode->Escort.IsCarrying(Victim)
        || Mode->IsSandboxCarrier(Victim));
    if (!Mode || !Content || Hit.Target.Victim.Kind!=ELDVictimKind::Contender || !HasMilestone(Source,ELDMilestoneStat::Strength,LDMilestones::TopTier)
        || !bCarrier)
    {
        return;
    }
    const FLDDemoMilestoneParameters& P=Content->Get().Parameters.Milestone;
    const FGuid& Carrier=Hit.Target.Victim.EntityId;
    const bool bSameWindow=Source.PickpocketTarget==Carrier && NowMs-Source.PickpocketAtMs<=P.PickpocketWindowMs;
    // Phase 2E: the third primary punch lays one stack, however many copies or extra strikes of it land in the same instant.
    LDMilestones::FPickpocketHit Punch;
    Punch.bThirdPrimary=Hit.HitClass==ELDCombatHitClass::BasicPrimary && Hit.ComboStep==3;
    Punch.bExtraStrike=Hit.bExtraStrike || Hit.bAttackSpeedStrike;
    Punch.bRider=Hit.bRider;
    Punch.bDerived=Hit.bDerived;
    Punch.Token=Hit.Token;
    if (!LDMilestones::PickpocketCounts(Punch,Source.PickpocketToken,bSameWindow)) { return; }
    if (!bSameWindow) { Source.PickpocketStacks=0; }
    Source.PickpocketTarget=Carrier;
    Source.PickpocketAtMs=NowMs;
    Source.PickpocketToken=Hit.Token;
    ++Source.PickpocketStacks;
    MarkViewChanged(Source.Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_MILESTONE_PICKPOCKET_STACK t=%lld src=%s carrier=%s stacks=%d token=%llu"),NowMs,
        *LDLog::Id(Source.Victim.EntityId),*LDLog::Id(Carrier),Source.PickpocketStacks,Hit.Token);
    // Phase 2F: an overheated carrier (8 s without progress) drops it at MILESTONE.PickpocketOverheatStacks.
    if (Source.PickpocketStacks>=LDMilestones::PickpocketStacksToKnock(P,Mode->IsCarrierOverheated(Carrier)))
    {
        Mode->PendingEmblemKnocks.Add({Carrier,NowMs,Source.Victim.EntityId});
        Source.PickpocketStacks=0;
        Source.PickpocketTarget.Invalidate();
    }
}

bool ALDCombatDirector::AdvanceMilestones(int64 NowMs, FString& Error)
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { return true; }
    const FLDDemoMilestoneParameters& P=Content->Get().Parameters.Milestone;
    const double StepCm=FMath::Max(1.,P.MileageDistanceCm.Denominator>0 ? double(P.MileageDistanceCm.Numerator)/double(P.MileageDistanceCm.Denominator) : 0.);
    for (auto& Pair : Bodies)
    {
        ALDCharacter* Actor=Pair.Key.Get();
        FLDBodyCombatState& Body=Pair.Value;
        if (!Actor || Body.bPendingDeath || Body.Victim.Kind!=ELDVictimKind::Contender) { continue; }
        if (Body.ReclaimP2>0 && NowMs>=Body.ReclaimUntilMs)
        {
            Body.ReclaimP2=0;
            Body.ReclaimUntilMs=0;
            MarkViewChanged(Body.Victim.EntityId);
        }
        if (Body.PickpocketStacks>0 && NowMs-Body.PickpocketAtMs>P.PickpocketWindowMs)
        {
            Body.PickpocketStacks=0;
            Body.PickpocketTarget.Invalidate();
            MarkViewChanged(Body.Victim.EntityId);
        }
        // 里程: the holder's own running (not a dash or a push) while the D dash cools wears its cooldown down.
        const FVector Foot=FootOf(*Actor);
        const FVector Last=Body.MileageFootCm;
        const bool bHad=Body.bHasMileageFoot;
        Body.MileageFootCm=Foot;
        Body.bHasMileageFoot=true;
        if (!HasMilestone(Body,ELDMilestoneStat::Agility,2)) { Body.MileageCm=0; continue; }
        FLDCombatEntityRecord* Record=FindRecord(Body.Victim.EntityId);
        FLDCombatTrack* Track=Record ? TrackFor(*Record,ELDCombatEntry::Dash) : nullptr;
        if (!Track || Track->ReadyAtMs<=NowMs) { Body.MileageCm=0; continue; }
        const bool bForced=Body.VoluntaryDash.IsSet() || NowMs<Body.DashUntilMs || LDTactical::HasActiveRoot(Body.Knockbacks,NowMs);
        if (!bHad || bForced) { continue; }
        Body.MileageCm+=FVector::Dist2D(Foot,Last);
        int32 Cuts=0;
        while (Body.MileageCm>=StepCm) { Body.MileageCm-=StepCm; ++Cuts; }
        if (Cuts>0)
        {
            Track->CutReadyAt(NowMs,int64(Cuts)*P.MileageCooldownCutMs);
            MarkViewChanged(Body.Victim.EntityId);
        }
    }
    Error.Reset();
    return true;
}

void ALDCombatDirector::ClearMilestoneState(FLDBodyCombatState& Body)
{
    Body.DamagedMomentumReadyAtMs=0;
    Body.ReclaimP2=0;
    Body.ReclaimUntilMs=0;
    Body.MileageCm=0;
    Body.bHasMileageFoot=false;
    Body.PickpocketTarget.Invalidate();
    Body.PickpocketStacks=0;
    Body.PickpocketAtMs=0;
    Body.PickpocketToken=0;
}

void ALDCombatDirector::DropLostMilestones(FLDBodyCombatState& Body, const FLDMilestoneTiers& Before, int64 NowMs)
{
    const FLDMilestoneTiers& After=Body.BuildProjection.Milestones;
    const auto Lost=[&](ELDMilestoneStat Stat, int32 Tier) { return Before.Has(Stat,Tier) && !After.Has(Stat,Tier); };
    // The state a lost tier owns ends at once: the lasting shield 存粮 or 千层 kept breaks off unless the other still keeps
    // it, 回本's reclaimable HP fades, 里程's distance and 掏兜's stacks start over.
    const bool bStockpile=Lost(ELDMilestoneStat::Physique,1);
    const bool bLayers=Lost(ELDMilestoneStat::ThickSkin,2);
    const bool bStillLasting=After.Has(ELDMilestoneStat::Physique,1) || After.Has(ELDMilestoneStat::ThickSkin,2);
    if ((bStockpile || bLayers) && !bStillLasting && Body.Shield.IsSet() && Body.Shield->ExpiresAtMs==MAX_int64
        && Body.Resources.ShieldP2>0)
    {
        Body.Shield.Reset();
        Body.Resources.ShieldP2=0;
        ++Body.Resources.Revision;
        ++Body.StateRevision;
    }
    if (Lost(ELDMilestoneStat::Physique,2)) { Body.ReclaimP2=0; Body.ReclaimUntilMs=0; }
    if (Lost(ELDMilestoneStat::Agility,2)) { Body.MileageCm=0; }
    if (Lost(ELDMilestoneStat::Strength,LDMilestones::TopTier)) { Body.PickpocketStacks=0; Body.PickpocketTarget.Invalidate(); }
    for (int32 Index=0; Index<LDMilestones::StatCount; ++Index)
    {
        if (Before.Tiers[Index]!=After.Tiers[Index])
        {
            UE_LOG(LogLDCombat,Log,TEXT("LD_MILESTONE_TIER t=%lld contender=%s stat=%s from=%d to=%d"),NowMs,
                *LDLog::Id(Body.Victim.EntityId),*LDMilestones::StatIdOf(ELDMilestoneStat(Index)),int32(Before.Tiers[Index]),
                int32(After.Tiers[Index]));
        }
    }
    MarkViewChanged(Body.Victim.EntityId);
}
