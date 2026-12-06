#include "Combat/LDCombatDirector.h"
#include "World/LDFieldEcology.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDLifeAuthority.h"
#include "Region/LDMapRegistry.h"
#include "World/LDCampDirector.h"
#include "Engine/World.h"

bool ALDCombatDirector::ReleaseMonsterSkill(ALDCharacter& Actor,FLDBodyCombatState& Body,const FLDCombatAction& Action,ELDCombatReject& Reject,FString& Error)
{
    Reject=ELDCombatReject::None;
    const FLDDemoMonsterDefinition* Monster=nullptr;
    if(!Catalog() || !Catalog()->FindMonsterByName(Body.MonsterId,Monster,Error)){return false;}
    const auto& Skill=Monster->Skill;
    const int64 Now=Authority()->GetAuthorityNowMs();
    if(Skill.Pattern==ELDMonsterPattern::Guard)
    {if(!LDMatchLifecycle::AddDurationMs(Now,Skill.GuardDurationMs,Body.MonsterGuardUntilMs,Error)){return false;}}
    if(Skill.Pattern==ELDMonsterPattern::Charge)
    {
        auto* Movement=Cast<ULDCharacterMovementComponent>(Actor.GetCharacterMovement());
        if(!Movement){Error=TEXT("A charging monster has no native movement component.");return false;}
        if(IsActionBlocked(Body,ELDCombatControlAction::Move)||!Movement->CanStartDash(Action.Direction,20.))
        {Reject=ELDCombatReject::Blocked;FinishAction(Body,Reject,false);return true;}
        double Distance=-1;
        for(const auto& S:MonsterStrikes){if(S.Token==Action.Token && S.Payload.SourceBody.Victim==Body.Victim){Distance=S.Area.Range;break;}}
        if(Distance<=0){Reject=ELDCombatReject::Blocked;FinishAction(Body,Reject,false);return true;}
        if(!LDMatchLifecycle::AddDurationMs(Now,Skill.PulseIntervalMs,Body.DashUntilMs,Error)
            || !Movement->StartDemoDash(Action.Direction,Distance,double(Skill.PulseIntervalMs)/1000.,Error)){return false;}
        Body.DashContact=MakeShared<FLDCombatDashContact>();
        Body.DashContact->Body={Body.Victim,Body.Identity};
        Body.DashContact->StartMs=Now;Body.DashContact->EndMs=Body.DashUntilMs;
        Body.DashContact->Direction=Action.Direction;
    }
    Body.MonsterAttackCount=(Body.MonsterAttackCount+1)%Skill.Every;
    for(auto& Strike:MonsterStrikes)
    {
        if(Strike.Payload.SourceBody!=FLDCombatBodyRef{Body.Victim,Body.Identity} || Strike.Token!=Action.Token){continue;}
        Strike.bReleased=true;
        auto& Hit=Strike.Payload;
        Hit.HitId=Strike.Key;Hit.EffectId=Strike.Key;Hit.Token=Action.Token;
        Hit.Source.Kind=ELDCombatSourceKind::Basic;
        Hit.Source.DefinitionId=Body.MonsterId;
        Hit.HitClass=ELDCombatHitClass::Ability;
        Hit.ADRatioBp=Strike.Area.RatioBp;Hit.SourceADP2=Body.AttributeProjection.Final.ADP2;
        if(Body.CampStage>=Skill.EvolveStage && Monster->Tier==ELDDemoCampTier::High){Hit.SlowBp=Skill.EvolvedSlowBp;Hit.SlowDurationMs=Skill.EvolvedSlowMs;}
        if(Skill.Pattern==ELDMonsterPattern::Charge)
        {
            // The existing native motion/contact path delivers only the swept, terrain-clipped prefix.
            Hit.bDashContactHit=true;
            Body.DashContact->EffectId=Strike.Key;Body.DashContact->Source=Hit.Source;
            Body.DashContact->NativeHit=Hit;Body.DashContact->NativeHitsRemaining=MAX_int32;
        }
    }
    FinishAction(Body,ELDCombatReject::None,true);
    return true;
}

bool ALDCombatDirector::AdvanceMonsterStrikes(int64 NowMs,FString& Error)
{
    TArray<FLDMonsterStrike> Due;
    for(int32 I=MonsterStrikes.Num()-1;I>=0;--I)
    {
        const auto& S=MonsterStrikes[I];
        const auto* Source=FindBody(S.Payload.SourceBody);
        if(!S.bReleased && (!Source || Source->bSuspended || Source->bPendingDeath || !Source->Action.IsSet()
            || Source->Action->Token!=S.Token))
        {MonsterStrikes.RemoveAt(I);continue;}
        if(S.bReleased && S.AtMs<=NowMs){Due.Add(S);MonsterStrikes.RemoveAt(I);}
    }
    Due.Sort([](const auto& A,const auto& B){return A.AtMs==B.AtMs?A.Key<B.Key:A.AtMs<B.AtMs;});
    for(const auto& S:Due)
    {
        const FLDDemoMonsterDefinition* Monster=nullptr;
        if(!Catalog()->FindMonsterByName(S.Payload.Source.DefinitionId,Monster,Error)){return false;}
        // A charge's line warning ends at its release, where its dash starts; the dash itself strikes only the bodies it
        // actually meets (ResolveDashContacts).
        if(Monster->Skill.Pattern==ELDMonsterPattern::Charge){continue;}
        if(Monster->Skill.Pattern==ELDMonsterPattern::Projectile)
        {
            FLDCombatProjectile P;
            P.FlightId=FGuid::NewGuid();P.EffectId=S.Key;P.Token=S.Token;P.Payload=S.Payload;
            P.SourceBody=S.Payload.SourceBody;P.SourceEntity=S.Payload.SourceEntity;P.Source=S.Payload.Source;
P.SourceADP2=S.Payload.SourceADP2;P.ADRatioBp=S.Payload.ADRatioBp;
            P.OriginCm=S.Area.Origin;P.Direction=S.Area.Direction;P.RangeCm=S.Area.Range;P.RadiusCm=S.Area.Radius;
            P.SpeedCmPerSec=double(Monster->Skill.ProjectileSpeedCmPerSec.Numerator)/Monster->Skill.ProjectileSpeedCmPerSec.Denominator;P.AdvancedThroughMs=NowMs;P.SlowBp=S.Payload.SlowBp;P.SlowDurationMs=S.Payload.SlowDurationMs;
            Projectiles.Add(P);continue;
        }
        const auto* Source=FindBody(S.Payload.SourceBody);
        TArray<FLDCombatBodyRef> Targets;
        const double Radius=S.Area.Shape==ELDMonsterShape::Circle?S.Area.Radius:
            S.Area.Shape==ELDMonsterShape::Line?FMath::Sqrt(FMath::Square(S.Area.Range)+FMath::Square(S.Area.Radius)):S.Area.Range;
        if(!CollectAreaTargets(S.Area.Origin,Radius,Source,S.Payload.SourceEntity,Targets,Error)){return false;}
        for(const auto& Target:Targets)
        {
            if(Target.Victim.Kind!=ELDVictimKind::Contender){continue;}
            ALDCharacter* TargetActor=nullptr;
            const auto* TargetBody=FindBody(Target,&TargetActor);
            if(!TargetBody || !TargetActor || !LDMonsterRules::Contains(S.Area,FootOf(*TargetActor))){continue;}
            auto Hit=S.Payload;Hit.HitId=FGuid::NewGuid();Hit.Target=Target;
            PendingHits.Add(Hit);
        }
    }
    return true;
}

bool ALDCombatDirector::CanUseRecoveryPack(const FLDCombatBodyRef& Ref) const
{
    const FLDBodyCombatState* Body = FindBody(Ref);
    if (!Body || Body->bPendingDeath || Body->Victim.Kind != ELDVictimKind::Contender || !Catalog()) { return false; }
    if (LDFieldEcology::NeedsRecovery(Body->Resources.HpP2, Body->Resources.MaxHpP2,
            Body->Resources.MomentumP2, Catalog()->Get().Parameters.Momentum.MaxP2))
    {
        return true;
    }
    // 存粮: full HP and momentum still take a pack while the overflow shield has room.
    if (!HasMilestone(*Body, ELDMilestoneStat::Physique, 1) || Body->Resources.HpP2 <= 0) { return false; }
    const FLDBodyCombatState::FShieldLayer* Layer = Body->StockpileShieldId.IsValid() ? Body->ShieldLayers.FindByPredicate(
        [Body](const FLDBodyCombatState::FShieldLayer& Row) { return Row.EffectId == Body->StockpileShieldId; }) : nullptr;
    const FLDDemoContentParameters& P = Catalog()->Get().Parameters;
    if ((Layer ? Layer->AmountP2 : 0) >= LDMilestones::ShareP2(Body->Resources.MaxHpP2, P.Milestone.StockpileShieldMaxHPBp))
    {
        return false;
    }
    // 千层 caps the total shield: a full total leaves no room for the overflow, so the pack would be spent for nothing.
    return !HasMilestone(*Body, ELDMilestoneStat::ThickSkin, 2) || Body->Resources.ShieldP2
        < LDMilestones::LayersCapP2(P.Milestone, Body->Resources.MaxHpP2, Body->AttributeProjection.Final.ResistP2);
}

bool ALDCombatDirector::RecoverContender(const FLDCombatBodyRef& Ref,int64 MissingBp,int64 MaxBp,int64 MomentumP2,
    const FLDGameplayWritePermit& Permit,FString& Error,int64 FlatHealP2)
{
    if(!Authority() || (Authority()->ValidateWritePermit(Permit,ELDCommitPhase::DeathsAndRewards)!=ELDCommitReject::None
        && Authority()->ValidateWritePermit(Permit,ELDCommitPhase::Transactions)!=ELDCommitReject::None))
    {Error=TEXT("A match event recovery requires the current death or transaction permit.");return false;}
    FLDBodyCombatState* Body=FindBody(Ref);
    if(!Body || Body->bPendingDeath || Body->Victim.Kind!=ELDVictimKind::Contender){return true;}
    const int64 Missing=FMath::Max<int64>(0,Body->Resources.MaxHpP2-Body->Resources.HpP2);
    const int64 Heal=Missing/10000*MissingBp+Missing%10000*MissingBp/10000
        +Body->Resources.MaxHpP2/10000*MaxBp+Body->Resources.MaxHpP2%10000*MaxBp/10000;
    FString HealError;
    const int64 EffectiveHeal = Heal + FMath::Min(FlatHealP2, MAX_int64 - Heal);
    int64 AppliedP2=0;
    if(EffectiveHeal>0){HealBody(*Body,EffectiveHeal,FLDCombatSourceRef(),&AppliedP2,FGuid(),&HealError);}
    if(!HealError.IsEmpty()){Error=MoveTemp(HealError);return false;}
    if(MomentumP2>0){GrantMomentum(*Body,MomentumP2,ELDMomentumBook::Other);}
    if(Authority()->ValidateWritePermit(Permit,ELDCommitPhase::Transactions)==ELDCommitReject::None)
    {
        Body->Cues.LastPickupAtMs=Authority()->GetAuthorityNowMs();
        if (FlatHealP2 > 0)
        {
            Body->Cues.LastRecoveryPackAtMs = Body->Cues.LastPickupAtMs;
            if(AppliedP2>0){ReportCounters.FindOrAdd(Ref.Victim.EntityId).RecoveryPackP2+=AppliedP2;}
        }
        MarkViewChanged(Body->Victim.EntityId);
    }
    return true;
}

bool ALDCombatDirector::GrantMintShield(const FLDCombatBodyRef& Ref,int64 MaxBp,int64 DurationMs,const FLDGameplayWritePermit& Permit,FString& Error)
{
    if(!Authority() || Authority()->ValidateWritePermit(Permit,ELDCommitPhase::Capture)!=ELDCommitReject::None)
    {Error=TEXT("A spray shield lands only at its mint, with the current Capture permit.");return false;}
    FLDBodyCombatState* Body=FindBody(Ref);
    if(!Body || Body->bPendingDeath || Body->Victim.Kind!=ELDVictimKind::Contender){return true;}
    const int64 Amount=Body->Resources.MaxHpP2/10000*MaxBp+Body->Resources.MaxHpP2%10000*MaxBp/10000;
    return Amount<=0 || GrantShieldTo(*Body,Amount,DurationMs,FGuid::NewGuid(),Body->Victim.EntityId,Authority()->GetAuthorityNowMs(),Error);
}

bool ALDCombatDirector::CampPeerDied(const FLDCombatBodyRef& Peer,const FLDGameplayWritePermit& Permit,FString& Error)
{
    if(!Authority() || Authority()->ValidateWritePermit(Permit,ELDCommitPhase::DeathsAndRewards)!=ELDCommitReject::None)
    {Error=TEXT("Camp passive requires the current death permit.");return false;}
    auto* Body=FindBody(Peer);
    if(!Body || Body->bPendingDeath){return true;}
    const FLDDemoMonsterDefinition* Monster=nullptr;
    if(!Catalog()->FindMonsterByName(Body->MonsterId,Monster,Error)){return false;}
    if(Monster->Skill.Pattern==ELDMonsterPattern::Enrage && !Body->bMonsterEnraged)
    {Body->bMonsterEnraged=true;++Body->StateRevision;MarkViewChanged(Body->Victim.EntityId);}
    // Spec §11.2 layoff affix: every fallen mate adds AFFIX.LayoffAttack to the survivors' attack (stacking, this life).
    if(Body->CampAffix==ELDCampAffix::Layoff)
    {
        ++Body->LayoffStacks;
        ApplyLayoffBonus(*Body);
        ALDCharacter* Actor=ActorOf(*Body);
        if(!RefreshTemporary(*Body,Actor,Authority()->GetAuthorityNowMs(),Error)){return false;}
        ++Body->StateRevision;MarkViewChanged(Body->Victim.EntityId);
    }
    return true;
}

bool ALDCombatDirector::CancelCampWindup(const FLDCombatBodyRef& Ref,const FLDGameplayWritePermit& Permit,FString& Error)
{
    if(!Authority() || Authority()->ValidateWritePermit(Permit,ELDCommitPhase::Actions)!=ELDCommitReject::None)
    {Error=TEXT("Camp return cancellation requires the current Actions permit.");return false;}
    ALDCharacter* Actor=nullptr;
    auto* Body=FindBody(Ref,&Actor);
    if(Body && Body->Action.IsSet()){AbandonAction(*Body,ELDCombatReject::Cancelled);}
    if(Body && Body->DashContact)
    {
        Body->DashContact->EndMs=Authority()->GetAuthorityNowMs();
        Body->DashContact.Reset();Body->DashUntilMs=0;
        if(auto* Movement=Actor?Cast<ULDCharacterMovementComponent>(Actor->GetCharacterMovement()):nullptr)
        {Movement->StopDemoDash();}
    }
    return true;
}

bool ALDCombatDirector::EnsureAffixIce(const FLDCombatBodyRef& Member,int64 NowMs,FString& Error)
{
    // Spec §11.2 fridge affix: ice stays under the member's feet (one live ice of its own, refreshed when it melts or it walks off).
    ALDCharacter* Actor=nullptr;
    FLDBodyCombatState* Body=FindBody(Member,&Actor);
    if(!Body || !Actor || Body->bPendingDeath || Body->bSuspended || Body->CampAffix!=ELDCampAffix::Fridge){return true;}
    const FVector Foot=FootOf(*Actor);
    const bool bStanding=GroundStates.ContainsByPredicate([&](const FLDGroundState& Ground)
    { return Ground.Kind==ELDGroundStateKind::Ice && Ground.Owner.SourceEntity==Body->Victim.EntityId && LDCombatElements::GroundContains(Ground,Foot); });
    if(bStanding){return true;}
    FLDElementApplier IceOwner;
    IceOwner.SourceEntity=Body->Victim.EntityId;
    IceOwner.SourceBody=Member;
    return SpawnGround(ELDGroundStateKind::Ice,IceOwner,Foot,NowMs,Error);
}

void ALDCombatDirector::ApplyLayoffBonus(FLDBodyCombatState& Body) const
{
    // One life-long bonus of LayoffStacks x AFFIX.LayoffAttack, rebuilt from the stacks (the phase cleanup drops every
    // timed bonus; the camp life and its fallen mates stay).
    Body.TimedBonuses.RemoveAll([](const FLDCombatTimedBonus& Row) { return Row.SourceDefinition==FName(TEXT("ca_layoff")); });
    if(Body.LayoffStacks<=0){return;}
    FLDCombatTimedBonus Bonus;
    Bonus.EffectId=FGuid::NewGuid();
    Bonus.SourceDefinition=FName(TEXT("ca_layoff"));
    FLDDemoStatBonus& Stat=Bonus.Stats.AddDefaulted_GetRef();
    Stat.Stat=ELDDemoBonusStat::ADBonusRatio;
    Stat.Amount=Catalog()->Get().Parameters.Affix.LayoffAttackBp*Body.LayoffStacks;
    Bonus.ExpiresAtMs=MAX_int64;
    LDTactical::ApplyTimedBonus(Body.TimedBonuses,Bonus);
}
