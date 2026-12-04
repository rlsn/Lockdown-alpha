#include "Combat/LDCombatDirector.h"

#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDCombatControlRules.h"
#include "Combat/LDCombatCues.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDMomentum.h"
#include "Combat/LDTacticalRules.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDLifeAuthority.h"
#include "Framework/LDMatchLifecycleTypes.h"

// Hit riders and empowered layer terms. A build card's momentum gain, momentum steal and dash back ride on the release's cast
// ledger, so every native direct hit of that release (projectile, zone pulse, impact) applies them; the auto-empower
// experiment's shield bursts and dash-end quakes settle here.

namespace LDCombatBranchDetail
{
    int64 Share(int64 Value, int64 Bp) { return Value<=0 || Bp<=0 ? 0 : Value/10000*Bp+Value%10000*Bp/10000; }
    double Cm(const FLDDemoRational& Value) { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }
    const FLDDemoEffectDefinition* Find(const FLDDemoAbilityValues& Values, ELDDemoEffectOp Op)
    {
        return Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp()==Op; });
    }
    bool IsRider(ELDDemoEffectOp Op)
    {
        return Op==ELDDemoEffectOp::MomentumGain || Op==ELDDemoEffectOp::MomentumSteal || Op==ELDDemoEffectOp::DashBack
            || Op==ELDDemoEffectOp::Swap;
    }
    // A hit of Source's life on Target, owned like its release.
    FLDCombatHit MakeHit(const FLDBodyCombatState& Source, const FLDCombatSourceRef& Exit, const FLDCombatBodyRef& Target, const FGuid& EffectId)
    {
        FLDCombatHit Hit;
        Hit.HitId=FGuid::NewGuid();
        Hit.EffectId=EffectId;
        Hit.Target=Target;
        Hit.SourceBody={Source.Victim,Source.Identity};
        Hit.SourceEntity=Source.Victim.EntityId;
        Hit.CreditOwner=Source.Victim.Kind==ELDVictimKind::Contender ? Source.Victim.EntityId : FGuid();
        Hit.Source=Exit;
        Hit.HitClass=ELDCombatHitClass::Ability;
        Hit.SourceADP2=Source.AttributeProjection.Final.ADP2;
        Hit.SourceAPP2=Source.AttributeProjection.Final.APP2;
        return Hit;
    }
}

bool ALDCombatDirector::ArmBranchRelease(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms, const TSharedPtr<FLDCombatCastLedger>& CastLedger,
    FString& Error)
{
    if (!CastLedger) { Error=TEXT("A release's riders need its cast ledger."); return false; }
    // hit_refund (build cards on this skill): copies and cards add their shares, at most 95% of the remaining cooldown.
    // A free auto recast pays nothing, so it refunds no cooldown either (the release it repeats already did).
    TArray<FLDPassiveEffectRef> Refunds;
    if (Source.Kind==ELDCombatSourceKind::Learned && !CastLedger->bAutoRecast
        && !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::HitRefund,Source,Refunds,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Refunds) { CastLedger->HitRefundBp+=Ref.Effect.RatioBp; }
    CastLedger->HitRefundBp=FMath::Min<int64>(CastLedger->HitRefundBp,9500);
    for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
    {
        if (LDCombatBranchDetail::IsRider(Effect.GetOp())) { CastLedger->Riders.Add(Effect); }
        if (Effect.GetOp()==ELDDemoEffectOp::ProjectileReturn) { CastLedger->bRecoilReturns=true; }
    }
    return true;
}

void ALDCombatDirector::RefundReleaseCooldown(const FLDCombatHit& Hit, FLDBodyCombatState& Source, int64 NowMs)
{
    using namespace LDCombatBranchDetail;
    FLDCombatCastLedger* Ledger=Hit.CastLedger.Get();
    // Once per release, so a refund never refunds again.
    if (!Ledger || Ledger->HitRefundBp<=0 || Ledger->bHitRefunded || Hit.Source.Kind!=ELDCombatSourceKind::Learned || Source.bPendingDeath) { return; }
    Ledger->bHitRefunded=true;
    FLDCombatEntityRecord* Record=FindRecord(Source.Victim.EntityId);
    FLDCombatTrack* Track=Record ? Record->Tracks.FindByPredicate([&Hit](const FLDCombatTrack& Row)
    { return Row.Kind==ELDCombatSourceKind::Learned && Row.DefinitionId==Hit.Source.DefinitionId; }) : nullptr;
    // 分期's shortfall surcharge is a paid cost, not cooldown: only the cooldown before it is refundable.
    const int64 Refundable=Track ? Track->ReadyAtMs-NowMs-FMath::Max<int64>(Track->LastInstallmentMs,0) : 0;
    if (!Track || Refundable<=0) { return; }
    Track->ReadyAtMs=LDCombatSourceRules::ReduceReadyAt(Track->ReadyAtMs,NowMs,Share(Refundable,Ledger->HitRefundBp));
    MarkViewChanged(Source.Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_HIT_REFUND t=%lld src=%s via=%s creation=%d ready=%lld"),NowMs,*LDLog::Id(Source.Victim.EntityId),
        *LDLog::Source(Hit.Source),Hit.bCreationContact ? 1 : 0,Track->ReadyAtMs);
}

bool ALDCombatDirector::ApplyBranchRiders(const FLDCombatHit& Hit, FLDBodyCombatState& Source, FLDBodyCombatState& Target,
    int64 NowMs, FString& Error)
{
    using namespace LDCombatBranchDetail;
    FLDCombatCastLedger& Ledger=*Hit.CastLedger;
    const FLDCombatBodyRef TargetRef{Target.Victim,Target.Identity};
    // Once-per-target riders reach each body on its first native hit of the release.
    const bool bFirstOnTarget=!Ledger.RiderStruck.Contains(TargetRef);
    if (bFirstOnTarget) { Ledger.RiderStruck.Add(TargetRef); }
    RefundReleaseCooldown(Hit,Source,NowMs);
    for (const FLDDemoEffectDefinition& Effect : Ledger.Riders)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::MomentumGain:
            // Once per release and body; a center-only grant reads the impact's inner ring (a full-share hit).
            if (bFirstOnTarget && (!Effect.bCenterOnly || Hit.DeliveryScaleBp>=10000)) { GrantCastRefund(Source,&Ledger,Effect.BaseP2,ELDMomentumBook::Skill); }
            break;
        case ELDDemoEffectOp::MomentumSteal:
        {
            if (!bFirstOnTarget) { break; }
            const int64 Taken=FMath::Min(FMath::Max<int64>(Target.Resources.MomentumP2,0),Effect.BaseP2);
            if (Taken<=0 || Target.Victim.Kind!=ELDVictimKind::Contender) { break; }
            GrantMomentum(Target,-Taken,ELDMomentumBook::Spent);
            GrantCastRefund(Source,&Ledger,Share(Taken,Effect.MultiplierBp),ELDMomentumBook::Skill);
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_MOMENTUM_STEAL t=%lld src=%s target=%s taken=%s"),NowMs,
                *LDLog::Id(Source.Victim.EntityId),*LDLog::Id(Target.Victim.EntityId),*LDLog::P2(Taken));
            break;
        }
        case ELDDemoEffectOp::DashBack:
        {
            // After the hit the caster dashes away from the body it struck (once per release).
            if (!bFirstOnTarget || Ledger.RiderStruck.Num()>1) { break; }
            ALDCharacter* SourceActor=nullptr;
            ALDCharacter* TargetActor=nullptr;
            FindBody({Source.Victim,Source.Identity},&SourceActor);
            FindBody(TargetRef,&TargetActor);
            auto* Movement=SourceActor ? Cast<ULDCharacterMovementComponent>(SourceActor->GetCharacterMovement()) : nullptr;
            if (!Movement || !TargetActor || Source.bPendingDeath) { break; }
            const FVector Away=(FootOf(*SourceActor)-FootOf(*TargetActor)).GetSafeNormal2D();
            if (Away.IsNearlyZero() || !Movement->CanStartDash(Away,50.)) { break; }
            if (!Movement->StartDemoDash(Away,Cm(Effect.DistanceCm),double(Effect.DurationMs)/1000.,Error)) { return false; }
            if (!LDMatchLifecycle::AddDurationMs(NowMs,Effect.DurationMs,Source.DashUntilMs,Error)) { return false; }
            // It counts as a voluntary dash (dash triggers); with 回旋镖 it comes back to where it started (ResolveDashCompletions).
            if (Effect.bAsDash || Ledger.bRecoilReturns)
            {
                FLDCombatVoluntaryDash& Voluntary=Source.VoluntaryDash.Emplace();
                Voluntary.EffectId=Hit.EffectId;
                Voluntary.Source=Hit.Source;
                Voluntary.StartFootCm=FootOf(*SourceActor);
                Voluntary.EndMs=Source.DashUntilMs;
                Voluntary.ReturnMs=Ledger.bRecoilReturns ? Effect.DurationMs : 0;
                Voluntary.bDashTriggers=Effect.bAsDash;
            }
            break;
        }
        case ELDDemoEffectOp::Swap:
        {
            // A build card's swap: the caster and the first body its release strikes trade places (once per release).
            if (!bFirstOnTarget || Ledger.RiderStruck.Num()>1 || Ledger.bSwapped || Source.bPendingDeath || Target.bPendingDeath) { break; }
            ALDCharacter* SourceActor=nullptr;
            ALDCharacter* TargetActor=nullptr;
            FindBody({Source.Victim,Source.Identity},&SourceActor);
            FindBody(TargetRef,&TargetActor);
            if (!SourceActor || !TargetActor || SourceActor==TargetActor) { break; }
            // A swap is a forced displacement of its victim: it counts toward the victim's diminishing (never shortening it),
            // and a steady or unmovable (扎马步) victim makes the whole swap fail, returning half of the skill's remaining cooldown.
            if (NowMs<Target.Displacement.SteadyUntilMs || DisplacementKeepBp(Target,NowMs)<=0)
            {
                if (FLDCombatEntityRecord* Record=Hit.Source.Kind==ELDCombatSourceKind::Learned ? FindRecord(Source.Victim.EntityId) : nullptr)
                {
                    FLDCombatTrack* Track=Record->Tracks.FindByPredicate([&Hit](const FLDCombatTrack& Row)
                    { return Row.Kind==ELDCombatSourceKind::Learned && Row.DefinitionId==Hit.Source.DefinitionId; });
                    if (Track && Track->ReadyAtMs>NowMs)
                    {
                        Track->ReadyAtMs=LDCombatSourceRules::ReduceReadyAt(Track->ReadyAtMs,NowMs,Share(Track->ReadyAtMs-NowMs,5000));
                        MarkViewChanged(Source.Victim.EntityId);
                    }
                }
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_SWAP_STEADY t=%lld src=%s target=%s"),NowMs,*LDLog::Id(Source.Victim.EntityId),
                    *LDLog::Id(Target.Victim.EntityId));
                break;
            }
            Ledger.bSwapped=true;
            LDCombatControl::DiminishDisplacement(Target.Displacement,NowMs,NowMs);
            // Each body keeps its own capsule height over the other's foot.
            const FVector SourceFoot=FootOf(*SourceActor), TargetFoot=FootOf(*TargetActor);
            const FVector SourceTo=TargetFoot+(SourceActor->GetActorLocation()-SourceFoot);
            const FVector TargetTo=SourceFoot+(TargetActor->GetActorLocation()-TargetFoot);
            SourceActor->SetActorLocation(SourceTo,false,nullptr,ETeleportType::TeleportPhysics);
            TargetActor->SetActorLocation(TargetTo,false,nullptr,ETeleportType::TeleportPhysics);
            // A teleport outside native motion: both lives' motion streams continue from their new feet.
            if (ALDGameMode* Mode=Core())
            {
                if (!Mode->RebaseBodyMotion({Source.Victim,Source.Identity},NowMs,ELDCommitPhase::Effects,Error)
                    || !Mode->RebaseBodyMotion(TargetRef,NowMs,ELDCommitPhase::Effects,Error))
                { return false; }
            }
            // The struck body's visible hit says it was swapped, so both ends of the trade can show it.
            if (Target.Cues.LastHitAtMs!=NowMs || Target.Cues.LastHitId!=Hit.HitId)
            {
                Target.Cues.LastHitAtMs=NowMs;
                Target.Cues.LastHitId=Hit.HitId;
                Target.LastDummyHitP2=0;
                Target.Cues.LastHitLook=uint8(LDCombatCues::ClassifyHit(Hit));
                Target.Cues.LastHitFlags=0;
            }
            Target.Cues.LastHitFlags|=LDObservation::Swapped;
            ++Source.StateRevision;
            ++Target.StateRevision;
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_SWAP t=%lld src=%s target=%s"),NowMs,*LDLog::Id(Source.Victim.EntityId),
                *LDLog::Id(Target.Victim.EntityId));
            break;
        }
        default:
            break;
        }
    }
    return true;
}

bool ALDCombatDirector::AdvanceBranches(int64 NowMs, FString& Error)
{
    using namespace LDCombatBranchDetail;
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        ALDCharacter* Actor=Pair.Key.Get();
        FLDCombatBranchState& Branch=Body.Branch;
        if (!Actor || Body.bPendingDeath) { continue; }
        // The empowered dash ended; its quake lands at that foot after its delay.
        if (Branch.DashEndBurst.IsSet() && Branch.DashEndAtMs<=NowMs)
        {
            const FLDDemoEffectDefinition Burst=Branch.DashEndBurst.GetValue();
            Branch.DashEndBurst.Reset();
            FLDElementTerms Terms;
            if (!ElementTerms(Terms,Error)) { return false; }
            const int64 R=LDCombatElements::ReactionDamageP2(GrowthLevelOf(Body),Body.AttributeProjection.Final.APP2,Terms);
            FLDCombatGroundEffect Blast;
            Blast.Payload=MakeHit(Body,Branch.DashEndExit,FLDCombatBodyRef(),Branch.DashEndEffectId);
            Blast.Payload.BaseP2=Share(R+Body.AttributeProjection.Final.ResistP2,Burst.RatioBp);
            Blast.Payload.bDirectAbilityDamage=Burst.RatioBp>0;
            // An empowered move's quake only slows (its slow rides in the secondary terms).
            Blast.Payload.SlowBp=Burst.SecondaryRatioBp;
            Blast.Payload.SlowDurationMs=Burst.SecondaryDurationMs;
            Blast.Payload.CastLedger=Branch.DashEndLedger;
            if (!StampElementSnapshot(Body,Blast.Payload,Error)) { return false; }
            Blast.CentreCm=FootOf(*Actor);
            Blast.RadiusCm=Blast.InnerRadiusCm=Cm(Burst.RadiusCm)*HulkingAreaScaleOf(Body);
            Blast.ObservedKey=FGuid::NewGuid();
            if (!LDMatchLifecycle::AddDurationMs(NowMs,Burst.DelayMs,Blast.ReadyAtMs,Error)) { return false; }
            Blast.ExpiresAtMs=Blast.ReadyAtMs;
            GroundEffects.Add(MoveTemp(Blast));
            Branch.DashEndLedger.Reset();
        }
        // A layer that is gone (spent or lapsed) ends its own terms (checked before statuses expire this boundary).
        for (int32 Index=Branch.ShieldBranches.Num()-1; Index>=0; --Index)
        {
            FLDCombatBranchState::FShieldBranch& Row=Branch.ShieldBranches[Index];
            const FLDBodyCombatState::FShieldLayer* Layer=Body.ShieldLayers.FindByPredicate(
                [&Row](const FLDBodyCombatState::FShieldLayer& Candidate) { return Candidate.EffectId==Row.EffectId; });
            if (!Layer) { Branch.ShieldBranches.RemoveAt(Index); continue; }
            // shield_store: a layer that runs out bursts with the share it absorbed.
            if (Row.Stored && Layer->ExpiresAtMs<=NowMs)
            {
                const TSharedPtr<FLDCombatCastLedger> Ledger=Row.Stored;
                const int64 StoredP2=Row.StoredP2;
                const int64 AbsorbedBp=StoredP2>0 ? FMath::Clamp<int64>((StoredP2-FMath::Max<int64>(Layer->AmountP2,0))*10000/StoredP2,0,10000) : 0;
                const FLDCombatSourceRef Exit=Row.Exit;
                Row.Stored.Reset();
                if (!BurstStoredShield(Body,Ledger,StoredP2,AbsorbedBp,Exit,Error)) { return false; }
            }
            // Auto-empower: an empowered guard's shield also bursts when it runs out.
            if (Row.bBurstOnLapse && Row.BreakBurst.IsSet() && Layer->ExpiresAtMs<=NowMs)
            {
                const FLDDemoEffectDefinition Burst=Row.BreakBurst.GetValue();
                const FLDCombatSourceRef Exit=Row.Exit;
                const int32 Serial=Row.EmpowerSerial;
                Row.BreakBurst.Reset();
                if (!EmpowerShieldBurst(Body,Burst,Exit,Serial,Error)) { return false; }
            }
        }
    }
    return true;
}

int64 ALDCombatDirector::NextBranchDueMs(int64 NowMs) const
{
    int64 Due=MAX_int64;
    const auto Consider=[&Due,NowMs](int64 At) { if (At>NowMs && At<Due) { Due=At; } };
    for (const auto& Pair : Bodies)
    {
        const FLDCombatBranchState& Branch=Pair.Value.Branch;
        if (Branch.DashEndBurst.IsSet()) { Consider(Branch.DashEndAtMs); }
        for (const FLDCombatBranchState::FShieldBranch& Row : Branch.ShieldBranches)
        {
            if (!Row.Stored && (!Row.bBurstOnLapse || !Row.BreakBurst.IsSet())) { continue; }
            for (const FLDBodyCombatState::FShieldLayer& Layer : Pair.Value.ShieldLayers)
            {
                if (Layer.EffectId==Row.EffectId) { Consider(Layer.ExpiresAtMs); }
            }
        }
    }
    return Due;
}

void ALDCombatDirector::ClearBranchState(FLDBodyCombatState& Body)
{
    Body.Branch=FLDCombatBranchState();
}

bool ALDCombatDirector::OnBranchHitTaken(const FLDCombatHit& Hit, FLDBodyCombatState& Target, int64 DamageP2,
    const TArray<FGuid>& BrokenLayers, int64 NowMs, FString& Error)
{
    using namespace LDCombatBranchDetail;
    // A11/K13 rider damage triggers nothing, the taker's layer bursts included.
    if (Hit.SourceEntity==Target.Victim.EntityId || Hit.bRider) { return true; }
    FLDCombatBranchState& Branch=Target.Branch;
    // Every empowered shield layer this hit emptied bursts once, by its own terms (part of its empowered action).
    struct FPendingBurst { FLDDemoEffectDefinition Burst; FLDCombatSourceRef Exit; int32 Serial=0; };
    TArray<FPendingBurst> Bursts;
    for (FLDCombatBranchState::FShieldBranch& Row : Branch.ShieldBranches)
    {
        if (!Row.BreakBurst.IsSet() || !BrokenLayers.Contains(Row.EffectId)) { continue; }
        Bursts.Add({Row.BreakBurst.GetValue(),Row.Exit,Row.EmpowerSerial});
        Row.BreakBurst.Reset();
    }
    // shield_store: a broken layer that held a release's payload bursts with all of it absorbed.
    struct FStoredBurst { TSharedPtr<FLDCombatCastLedger> Ledger; int64 StoredP2=0; FLDCombatSourceRef Exit; };
    TArray<FStoredBurst> Stored;
    for (FLDCombatBranchState::FShieldBranch& Row : Branch.ShieldBranches)
    {
        if (!Row.Stored || !BrokenLayers.Contains(Row.EffectId)) { continue; }
        Stored.Add({Row.Stored,Row.StoredP2,Row.Exit});
        Row.Stored.Reset();
    }
    for (const FStoredBurst& Burst : Stored)
    {
        if (!BurstStoredShield(Target,Burst.Ledger,Burst.StoredP2,10000,Burst.Exit,Error)) { return false; }
    }
    for (const FPendingBurst& Pending : Bursts)
    {
        const FLDDemoEffectDefinition& Burst=Pending.Burst;
        const FLDCombatSourceRef& BurstExit=Pending.Exit;
        if (const ALDCharacter* Actor=ActorOf(Target))
        {
            TArray<FLDCombatBodyRef> Around;
            if (!CollectAreaTargets(FootOf(*Actor),Cm(Burst.RadiusCm),&Target,Target.Victim.EntityId,Around,Error)) { return false; }
            const FGuid BurstId=FGuid::NewGuid();
            for (const FLDCombatBodyRef& Other : Around)
            {
                FLDCombatHit Blast=MakeHit(Target,BurstExit,Other,BurstId);
                Blast.BaseP2=Burst.BaseP2;
                Blast.APRatioBp=Burst.APRatioBp;
                // The burst's authored max-HP share, like the card's burst (Y06): of the holder's bonus max HP.
                Blast.MaxHPRatioBp=Burst.MaxHPRatioBp;
                Blast.SourceMaxHPP2=BonusMaxHpP2Of(Target);
                Blast.bFromShieldTrigger=true;
                Blast.EmpowerSerial=Pending.Serial;
                PendingHits.Add(MoveTemp(Blast));
            }
        }
    }
    return true;
}
