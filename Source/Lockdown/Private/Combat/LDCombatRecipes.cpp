#include "Combat/LDCombatDirector.h"

#include "Character/LDCharacter.h"
#include "Combat/LDCombatSourceRules.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDLifeAuthority.h"
#include "Framework/LDMatchLifecycleTypes.h"

// Recipe-only effects (content.json recipes[].effects; docs/systems/COMBAT_AND_GROWTH.md): 扒手's leash_haste, 乒乓's
// catch_refund, 讨债's tab_heal, 追身's juggle_refund, 假摔's stance_burst, 套娃's burst_again, 滚刀刺猬 / 滚远点's
// body_rebound and 冰上漂's ice_dash. They arrive as modifier rows of the completed recipe (CollectPassiveEffects).

namespace LDCombatRecipesDetail
{
    int64 ShareOf(int64 Value, int64 Bp) { return Value<=0 || Bp<=0 ? 0 : Value/10000*Bp+Value%10000*Bp/10000; }
    double CmOf(const FLDDemoRational& Value) { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }
    FLDCombatSourceRef LearnedHost(FName Active)
    {
        FLDCombatSourceRef Out;
        Out.Kind=ELDCombatSourceKind::Learned;
        Out.DefinitionId=Active;
        return Out;
    }
    // The holder's own punch or a skill's own hit: no rider, tick, settle, reflection or derived copy.
    bool IsOwnBlow(const FLDCombatHit& Hit)
    {
        return IsNativeDirectHit(Hit) || (Hit.HitClass==ELDCombatHitClass::BasicPrimary && !Hit.bRider && !Hit.bReflect && !Hit.bAddedDamage
            && !Hit.bDerived && !Hit.bPeriodic && !Hit.bStatusSettle);
    }
}

void ALDCombatDirector::RefundHostCooldown(FLDBodyCombatState& Holder, const FLDCombatSourceRef& Host, int64 RatioBp, FName Card,
    int64 NowMs, const TCHAR* Reason)
{
    FLDCombatEntityRecord* Record=FindRecord(Holder.Victim.EntityId);
    FLDCombatTrack* Track=Record ? Record->Tracks.FindByPredicate([&Host](const FLDCombatTrack& Row)
    { return Row.Kind==ELDCombatSourceKind::Learned && Row.DefinitionId==Host.DefinitionId; }) : nullptr;
    const int64 Refundable=Track ? Track->ReadyAtMs-NowMs-FMath::Max<int64>(Track->LastInstallmentMs,0) : 0;
    if (!Track || Refundable<=0 || RatioBp<=0 || Holder.bPendingDeath) { return; }
    // The slot's shortest reuse still holds (CutReadyAt).
    Track->CutReadyAt(NowMs,LDCombatRecipesDetail::ShareOf(Refundable,RatioBp));
    MarkViewChanged(Holder.Victim.EntityId);
    LedgerCardTriggered(Holder,Card,Host.DefinitionId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_%s_REFUND t=%lld holder=%s host=%s ready=%lld"),Reason,NowMs,*LDLog::Id(Holder.Victim.EntityId),
        *Host.DefinitionId.ToString(),Track->ReadyAtMs);
}

bool ALDCombatDirector::OnLeashedHit(FLDBodyCombatState& Source, const FLDCombatHit& Hit, int64 NowMs, FString& Error)
{
    if (Tethers.IsEmpty() || Source.bPendingDeath || !LDCombatRecipesDetail::IsOwnBlow(Hit)) { return true; }
    // The release that tied the body never counts as a hit on a tied one.
    FLDCombatTether* Tie=Tethers.FindByPredicate([&](const FLDCombatTether& Row)
    {
        return !Row.bDaily && Row.CastLedger && Row.EffectId!=Hit.EffectId && Row.EndMs>NowMs && Row.NextHasteMs<=NowMs
            && Row.Caster.Victim.EntityId==Source.Victim.EntityId && Row.Target==Hit.Target;
    });
    if (!Tie) { return true; }
    const FLDCombatSourceRef Host=Tie->CastLedger->Exit;
    TArray<FLDPassiveEffectRef> Hastes;
    if (!CardsOn(Source.AttributeProjection,ELDDemoEffectOp::LeashHaste,Host,Hastes,Error)) { return false; }
    FLDCombatEntityRecord* Record=Hastes.IsEmpty() ? nullptr : FindRecord(Source.Victim.EntityId);
    if (!Record) { return true; }
    const FLDDemoEffectDefinition& Haste=Hastes[0].Effect;
    int32 Cut=0;
    for (FLDCombatTrack& Track : Record->Tracks)
    {
        if (Track.Kind!=ELDCombatSourceKind::Learned || Track.ReadyAtMs<=NowMs || Track.DefinitionId==Host.DefinitionId) { continue; }
        Track.CutReadyAt(NowMs,Haste.AmountMs);
        ++Cut;
    }
    if (Cut==0) { return true; }
    Tie->NextHasteMs=NowMs+Haste.IntervalMs;
    MarkViewChanged(Source.Victim.EntityId);
    LedgerCardTriggered(Source,Hastes[0].Key,Host.DefinitionId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_LEASH_HASTE t=%lld holder=%s target=%s cut=%d"),NowMs,*LDLog::Id(Source.Victim.EntityId),
        *LDLog::Id(Hit.Target.Victim.EntityId),Cut);
    return true;
}

bool ALDCombatDirector::CatchReturnedFlight(const FLDCombatProjectile& Flight, const FVector& At, int64 NowMs, FString& Error)
{
    const TSharedPtr<FLDCombatCastLedger>& Ledger=Flight.Payload.CastLedger;
    ALDCharacter* Actor=nullptr;
    FLDBodyCombatState* Thrower=FindBody(Flight.SourceBody,&Actor);
    // A reflected flight belongs to its reflector: nobody catches it.
    if (!Flight.bStruckAny || !Ledger || !Thrower || !Actor || Thrower->bPendingDeath || !(Ledger->Caster==Flight.SourceBody)) { return true; }
    TArray<FLDPassiveEffectRef> Catches;
    if (!CardsOn(Thrower->AttributeProjection,ELDDemoEffectOp::CatchRefund,Ledger->Exit,Catches,Error)) { return false; }
    if (Catches.IsEmpty() || FVector::Dist2D(FootOf(*Actor),At)>LDCombatRecipesDetail::CmOf(Catches[0].Effect.RadiusCm)
        || !Ledger->TakeDerived(uint16(ELDDemoEffectOp::CatchRefund),Thrower->Victim.EntityId)) { return true; }
    RefundHostCooldown(*Thrower,Ledger->Exit,Catches[0].Effect.RatioBp,Catches[0].Key,NowMs,TEXT("CATCH"));
    ShowCardFx(*Thrower,ELDObservedBodyHitFx::CardQuickWit);
    return true;
}

bool ALDCombatDirector::HealSettledTab(const FLDCombatHit& Settle, FString& Error)
{
    FLDBodyCombatState* Holder=FindBody(Settle.SourceBody);
    if (!Holder || Holder->bPendingDeath || !Settle.RecordedDamageP2.IsSet()) { return true; }
    TArray<FLDPassiveEffectRef> Heals;
    if (!CardsOn(Holder->AttributeProjection,ELDDemoEffectOp::TabHeal,Settle.Source,Heals,Error)) { return false; }
    if (Heals.IsEmpty()) { return true; }
    const int64 HealP2=LDCombatRecipesDetail::ShareOf(Settle.RecordedDamageP2.GetValue(),Heals[0].Effect.RatioBp);
    FString HealError;
    HealBody(*Holder,HealP2,Settle.Source,nullptr,FGuid(),&HealError);
    if (!HealError.IsEmpty()) { Error=MoveTemp(HealError); return false; }
    LedgerCardTriggered(*Holder,Heals[0].Key,Settle.Source.DefinitionId);
    return true;
}

bool ALDCombatDirector::RefundJuggle(FLDBodyCombatState& Source, FName From, int64 NowMs, FString& Error)
{
    const FLDCombatSourceRef Host=LDCombatRecipesDetail::LearnedHost(From);
    TArray<FLDPassiveEffectRef> Refunds;
    if (!CardsOn(Source.AttributeProjection,ELDDemoEffectOp::JuggleRefund,Host,Refunds,Error)) { return false; }
    if (!Refunds.IsEmpty()) { RefundHostCooldown(Source,Host,Refunds[0].Effect.RatioBp,Refunds[0].Key,NowMs,TEXT("JUGGLE")); }
    return true;
}

bool ALDCombatDirector::ArmStanceBurst(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, int64 NowMs, FString& Error)
{
    if (Source.Kind!=ELDCombatSourceKind::Learned) { return true; }
    TArray<FLDPassiveEffectRef> Bursts;
    if (!CardsOn(Body.AttributeProjection,ELDDemoEffectOp::StanceBurst,Source,Bursts,Error)) { return false; }
    const int64 UntilMs=FMath::Max(Body.FlopUntilMs,Body.ReflectUntilMs);
    if (Bursts.IsEmpty() || UntilMs<=NowMs) { return true; }
    Body.StanceBurst=Bursts[0];
    Body.StanceBurstHost=Source;
    Body.StanceBurstUntilMs=UntilMs;
    return true;
}

bool ALDCombatDirector::BurstStance(FLDBodyCombatState& Body, int64 NowMs, FString& Error)
{
    if (!Body.StanceBurst.IsSet()) { return true; }
    // Spent before the burst: its pushes may meet other stances.
    const FLDPassiveEffectRef Row=Body.StanceBurst.GetValue();
    Body.StanceBurst.Reset();
    return Body.StanceBurstUntilMs<=NowMs || GuardReboundBurst(Body,Row.Effect,Body.StanceBurstHost,Row.Key,NowMs,Error);
}

bool ALDCombatDirector::QueueSecondBurst(const FLDCombatHit& Payload, const FLDCombatBodyRef& Carrier, FString& Error)
{
    const ILDLifeAuthority* Mode=Authority();
    const FLDBodyCombatState* Holder=FindBody(Payload.SourceBody);
    const FLDBodyCombatState* Carrying=FindBody(Carrier);
    if (!Mode || !Holder || !Carrying || !Payload.CastLedger) { return true; }
    TArray<FLDPassiveEffectRef> Again;
    if (!CardsOn(Holder->AttributeProjection,ELDDemoEffectOp::BurstAgain,Payload.CastLedger->Exit,Again,Error)) { return false; }
    if (Again.IsEmpty() || !Payload.CastLedger->TakeDerived(uint16(ELDDemoEffectOp::BurstAgain),Holder->Victim.EntityId)) { return true; }
    FLDCombatSecondBurst& Next=SecondBursts.AddDefaulted_GetRef();
    Next.Carrier=Carrier;
    Next.Holder=Payload.SourceBody;
    Next.Ledger=Payload.CastLedger;
    Next.Row=Again[0];
    if (!LDMatchLifecycle::AddDurationMs(Mode->GetAuthorityNowMs(),Again[0].Effect.DelayMs,Next.AtMs,Error)) { return false; }
    ShowCardFx(*Carrying,ELDObservedBodyHitFx::CardRefreshMark);
    return true;
}

bool ALDCombatDirector::SettleSecondBursts(int64 NowMs, FString& Error)
{
    for (int32 Index=SecondBursts.Num()-1; Index>=0; --Index)
    {
        if (SecondBursts[Index].AtMs>NowMs) { continue; }
        const FLDCombatSecondBurst Due=SecondBursts[Index];
        SecondBursts.RemoveAt(Index);
        ALDCharacter* Actor=nullptr;
        const FLDBodyCombatState* Carrying=FindBody(Due.Carrier,&Actor);
        FLDBodyCombatState* Holder=FindBody(Due.Holder);
        // A dead carrier drops it.
        if (!Carrying || !Actor || Carrying->bPendingDeath || !Holder) { continue; }
        const FVector Centre=FootOf(*Actor);
        TArray<FLDCombatBodyRef> Around;
        if (!CollectAreaTargets(Centre,LDCombatRecipesDetail::CmOf(Due.Row.Effect.RadiusCm),Holder,Holder->Victim.EntityId,Around,Error))
        { return false; }
        // The carrier first, then whoever stands by it.
        Around.StableSort([&Due](const FLDCombatBodyRef& A, const FLDCombatBodyRef& B) { return A==Due.Carrier && !(B==Due.Carrier); });
        int32 Struck=0;
        for (const FLDCombatBodyRef& Ref : Around)
        {
            if (Struck>=FMath::Max(Due.Row.Effect.Count,1)) { break; }
            Struck+=QueueDerived(Due.Ledger,ELDDemoEffectOp::BurstAgain,Ref,Due.Row.Effect.RatioBp,Centre) ? 1 : 0;
        }
        ShowCardFx(*Carrying,ELDObservedBodyHitFx::CardGuardBurst);
        LedgerCardTriggered(*Holder,Due.Row.Key,Due.Ledger->Exit.DefinitionId);
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_BURST_AGAIN t=%lld carrier=%s struck=%d"),NowMs,*LDLog::Id(Due.Carrier.Victim.EntityId),Struck);
    }
    return true;
}

bool ALDCombatDirector::TakeBodyRebound(const FLDBodyCombatState& Holder, const FLDBodyCombatState& Victim, FLDCombatHit& Push,
    FString& Error) const
{
    if (Push.bBodyRebound || Holder.Victim.EntityId==Victim.Victim.EntityId) { return true; }
    TArray<FLDPassiveEffectRef> Turns;
    if (!CollectPassiveEffects(Holder.AttributeProjection,ELDDemoEffectOp::BodyRebound,Turns,Error)) { return false; }
    // The stronger of the recipes and the skill's own rebound, never their sum.
    for (const FLDPassiveEffectRef& Ref : Turns)
    {
        Push.KnockbackReboundBp=FMath::Max(Push.KnockbackReboundBp,Ref.Effect.RatioBp);
        Push.KnockbackRebounds=FMath::Max(Push.KnockbackRebounds,Ref.Effect.Count);
        Push.bBodyRebound=true;
    }
    return true;
}

bool ALDCombatDirector::IceDashCutBp(const FLDBodyCombatState& Body, int64& OutBp, FString& Error) const
{
    OutBp=0;
    const ILDLifeAuthority* Mode=Authority();
    const ALDCharacter* Actor=ActorOf(Body);
    if (!Mode || !Actor) { return true; }
    TArray<FLDPassiveEffectRef> Cuts;
    if (!CollectPassiveEffects(Body.AttributeProjection,ELDDemoEffectOp::IceDash,Cuts,Error)) { return false; }
    if (Cuts.IsEmpty()) { return true; }
    const FVector Foot=FootOf(*Actor);
    const int64 NowMs=Mode->GetAuthorityNowMs();
    if (GroundStates.ContainsByPredicate([&](const FLDGroundState& Ground)
        {
            return Ground.Kind==ELDGroundStateKind::Ice && Ground.ExpiresAtMs>NowMs && Ground.Owner.SourceEntity==Body.Victim.EntityId
                && LDCombatElements::GroundContains(Ground,Foot);
        }))
    { OutBp=Cuts[0].Effect.RatioBp; }
    return true;
}
