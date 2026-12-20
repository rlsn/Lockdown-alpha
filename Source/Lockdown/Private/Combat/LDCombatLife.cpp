#include "Combat/LDCombatDirector.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDControlRules.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentIds.h"
#include "Framework/LDLifeAuthority.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Engine/World.h"

namespace LDCombatLifeDetail
{
    double ToDouble(const FLDDemoRational& Value)
    { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }

    void ApplyMoveSpeed(ALDCharacter& Body, const FLDProjectedAttributes& Final)
    {
        const double Speed=ToDouble(Final.MoveSpeedCmPerSec);
        if (FMath::IsFinite(Speed) && Speed>0 && Speed<=MAX_flt) { Body.GetCharacterMovement()->MaxWalkSpeed=float(Speed); }
    }
}

const FLDBodyCombatState* ALDCombatDirector::StateFor(const ALDCharacter* Body) const
{ return Bodies.Find(const_cast<ALDCharacter*>(Body)); }

void ALDCombatDirector::AppendObservedStatuses(const ALDCharacter& Actor, int64 NowMs, TArray<FLDObservedStatus>& Out) const
{
    const auto* Body=StateFor(&Actor);
    if (!Body || Body->bPendingDeath) { return; }
    // Several Root instances show as one cue with the latest remaining deadline.
    if (const int64 RootUntil=LDTactical::ActiveRootUntilMs(Body->Roots,NowMs); RootUntil>0)
    { Out.Add({uint8(ELDDemoStatusId::Root),1,RootUntil}); }
    if (Body->Shield.IsSet() && Body->Shield->ExpiresAtMs>NowMs && Body->Resources.ShieldP2>0)
    { Out.Add({uint8(ELDDemoStatusId::Shield),1,Body->Shield->ExpiresAtMs==MAX_int64 ? 0 : Body->Shield->ExpiresAtMs}); }
    // A slow shows its strongest instance; timed bonuses and control marks show one cue each with the latest deadline.
    if (const int64 SlowUntil=LDTactical::StrongestSlowUntilMs(Body->Slows,NowMs); SlowUntil>0)
    { Out.Add({uint8(ELDDemoStatusId::Slow),1,SlowUntil}); }
    int64 BoostUntil=0;
    for (const auto& Bonus : Body->TimedBonuses) { if (Bonus.ExpiresAtMs>NowMs) { BoostUntil=FMath::Max(BoostUntil,Bonus.ExpiresAtMs); } }
    if (BoostUntil>0) { Out.Add({uint8(ELDDemoStatusId::StatBoost),1,BoostUntil}); }
    // Disarm and stun are public control cues like Root (latest remaining deadline).
    if (const int64 DisarmUntil=LDTactical::ActiveRootUntilMs(Body->Disarms,NowMs); DisarmUntil>0)
    { Out.Add({uint8(ELDDemoStatusId::Disarm),1,DisarmUntil}); }
    if (const int64 StunUntil=LDTactical::ActiveRootUntilMs(Body->Stuns,NowMs); StunUntil>0)
    { Out.Add({uint8(ELDDemoStatusId::Stun),1,StunUntil}); }
    // PO 2026-12-09: a taunt and a stored empowered basic are public too (the latest pending package's deadline); who
    // taunts stays in the owner's own view only.
    if (LDControl::IsTaunted(Body->Taunt,NowMs)) { Out.Add({uint8(ELDDemoStatusId::Taunt),1,Body->Taunt->ExpiresAtMs}); }
    int64 EmpoweredUntil=0;
    for (const FLDCombatEmpower& Package : Body->Empowers) { if (Package.ExpiresAtMs>NowMs) { EmpoweredUntil=FMath::Max(EmpoweredUntil,Package.ExpiresAtMs); } }
    if (EmpoweredUntil>0) { Out.Add({uint8(ELDDemoStatusId::Empowered),1,EmpoweredUntil}); }
    // #112: knockback is a public cue too.
    AppendMechanicsStatuses(*Body,NowMs,Out);
    // #147: silence, breach x stacks (status exposed) and burn x stacks.
    AppendKeywordStatuses(*Body,NowMs,Out);
}

bool ALDCombatDirector::PrepareContenderBody(ALDCharacter& Body,const FLDVictimKey& Victim,
    const FLDGameplayWritePermit& Permit,FLDBodyCombatState& Out,FString& Error) const
{
    Out={};
    const auto* Mode=Authority();
    const auto* Content=Catalog();
    if (!Mode || !Content || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None
        || !Victim.IsValid() || Victim.Kind!=ELDVictimKind::Contender
        || !Body.HasAuthority() || Body.GetWorld()!=GetWorld() || Bodies.Contains(&Body))
    {
        Error=TEXT("Contender body preparation requires a new authority body and the current RespawnsAndWorld permit.");
        return false;
    }
    for (const auto& Pair : Bodies)
    {
        if (Pair.Value.Victim.EntityId==Victim.EntityId)
        { Error=TEXT("This contender already has a registered Combat body."); return false; }
    }
    // A new life starts from the persistent build; only the very first life may build the empty level-1 projection.
    const auto* Record=FindRecord(Victim.EntityId);
    FLDAttributeProjection Projection;
    FLDObservedPublicFacts Facts;
    Facts.Level=1;
    if (Record)
    {
        Projection=Record->Projection;
        Facts.Level=Record->Build.Level;
        if (!PublicActivesOf(Record->Build,*Content,Facts.Actives))
        { Error=TEXT("Persistent Q/W actives have no approved public active definition."); return false; }
    }
    else
    {
        if (Victim.Life!=1) { Error=TEXT("Only the first contender life may start without a persistent Combat record."); return false; }
        const FLDAttributeBuildValues Initial(1,{});
        const auto Result=LDAttributeProjection::Project(Initial,*Content);
        if (!Result.IsSuccess())
        {
            Error=TEXT("Initial attributes are invalid: ")+Result.Error.Field+TEXT(": ")+Result.Error.Message;
            return false;
        }
        Projection=Result.Value.GetValue();
    }
    const auto& Attributes=Projection.Final;
    if (Attributes.MaxHPP2<=0 || Content->Get().Parameters.Momentum.StartP2<=0)
    {
        Error=TEXT("Contender resources are not defined by the validated Demo content.");
        return false;
    }
    const auto& Parameters=Content->Get().Parameters;
    FLDBasicTimingInput TimingInput;
    TimingInput.BaseAttackSpeed=Parameters.AttackSpeed.Base;
    TimingInput.CurrentAttackSpeed=Attributes.AttackSpeed;
    TimingInput.BaseWindupMs=Parameters.BasicAttackWindupMs;
    const auto Timing=LDTactical::EvaluateBasicTiming(TimingInput,*Content);
    if (!Timing.IsSuccess())
    {
        Error=TEXT("Basic timing is invalid: ")+Timing.Error.Field+TEXT(": ")+Timing.Error.Message;
        return false;
    }
    FLDBodyCombatState State;
    State.Identity=FGuid::NewGuid();
    State.Victim=Victim;
    const auto* TestMode=Cast<ALDVFXTestGameMode>(Core());
    State.bInfiniteDummyHealth=TestMode && TestMode->HasInfiniteDummyHealth() && TestMode->IsDummy(Victim.EntityId);
    // Every life (initial or respawn) starts with full HP at the newest maximum and momentum at MOMENTUM.Start.
    State.Resources.HpP2=State.Resources.MaxHpP2=Attributes.MaxHPP2;
    State.Resources.MomentumP2=Content->Get().Parameters.Momentum.StartP2;
    State.Resources.Revision=1;
    State.BasicTiming=Timing.Value.GetValue();
    State.BuildProjection=Projection;
    State.AttributeProjection=MoveTemp(Projection);
    State.AttributeRevision=1;
    State.PublicFacts=MoveTemp(Facts);
    // The out-of-combat window and regeneration both start at this life's actual commit time.
    State.LastCombatAtMs=State.RegenThroughMs=Mode->GetAuthorityNowMs();
    // Y22: a new life charges from its own start.
    State.IdleSinceMs=State.LastCombatAtMs;
    Out=MoveTemp(State);
    Error.Reset();
    return true;
}

bool ALDCombatDirector::PrepareCampMemberBody(ALDCharacter& Body,const FLDVictimKey& Victim,FName MonsterId,uint8 CampStage,ELDCampAffix Affix,bool bPeddler,
    const TArray<FLDCampCard>& Cards,const FLDGameplayWritePermit& Permit,FLDBodyCombatState& Out,FString& Error) const
{
    Out={};
    const auto* Mode=Authority();
    const auto* Content=Catalog();
    if (!Mode || !Content || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None
        || !Victim.IsValid() || Victim.Kind!=ELDVictimKind::CampMember
        || !Body.HasAuthority() || Body.GetWorld()!=GetWorld() || Bodies.Contains(&Body))
    {
        Error=TEXT("Camp body preparation requires a new authority body and the current RespawnsAndWorld permit.");
        return false;
    }
    for (const auto& Pair : Bodies)
    {
        if (Pair.Value.Victim.EntityId==Victim.EntityId)
        { Error=TEXT("This camp member already has a registered Combat body."); return false; }
    }
    const FLDDemoMonsterDefinition* BaseMonster=nullptr;
    if (!Content->FindMonsterByName(MonsterId,BaseMonster,Error)) { return false; }
    // #97: this life's stats at its spawn stage; the Boss is not a camp and only ever takes stage 0.
    FLDDemoMonsterDefinition Grown;
    if ((BaseMonster->Tier==ELDDemoCampTier::Boss && CampStage!=0)
        || !LDCampGrowth::ScaleBody(Content->Get().Parameters,*BaseMonster,CampStage,Grown,Error)
        || !LDCampGrowth::ApplySpawnTerms(Content->Get().Parameters,Affix,bPeddler,Grown,Error))
    {
        if (Error.IsEmpty()) { Error=TEXT("The Boss does not take camp growth."); }
        return false;
    }
    const FLDDemoMonsterDefinition* Monster=&Grown;
    if (Monster->HPP2<=0 || Monster->AttackWindupMs<=0 || Monster->AttackIntervalMs<=Monster->AttackWindupMs)
    {
        Error=TEXT("The approved monster definition has no executable body values.");
        return false;
    }
    FLDBodyCombatState State;
    State.Identity=FGuid::NewGuid();
    State.Victim=Victim;
    State.MonsterId=MonsterId;
    State.CampStage=CampStage;
    State.CampAffix=Affix;
    State.bPeddler=bPeddler;
    // The test field's camps are its monster dummies: the host's infinite life covers them too.
    const auto* TestMode=Cast<ALDVFXTestGameMode>(Core());
    State.bInfiniteDummyHealth=TestMode && TestMode->HasInfiniteDummyHealth();
    auto& Final=State.AttributeProjection.Final;
    Final.MaxHPP2=Monster->HPP2;
    Final.ADP2=Monster->AttackP2;
    Final.APP2=Monster->APP2;
    Final.ResistP2=Monster->ResistP2;
    Final.AttackSpeed=Monster->AttackSpeed;
    Final.MoveSpeedCmPerSec=Monster->MoveSpeedCmPerSec;
    Final.AttackRangeCm=Monster->AttackRangeCm;
    Final.HPRegenPerSec=Monster->HPRegenPerSec;
    Final.CritChanceBp=Monster->CritChanceBp;
    Final.CooldownHasteP2=0;
    // Camp cards act through the body rows alone: the card's stat point and projection-built terms need a contender build.
    for (const FLDCampCard& Card : Cards)
    {
        const FLDDemoCardDefinition* Definition=nullptr;
        if (!Content->FindCardByName(Card.CardId,Definition,Error) || !Definition || !Definition->bCamp)
        {
            if (Error.IsEmpty()) { Error=FString::Printf(TEXT("%s is not a camp card."),*Card.CardId.ToString()); }
            return false;
        }
        // Index the card operations as Project does, so effect lookups keep their fast skip on camp members.
        for (const FLDDemoEffectDefinition& Effect : Definition->Effects)
        {
            if (Effect.Opcode < FLDAttributeProjection::CardOpWords * 64)
            { State.AttributeProjection.CardOps[Effect.Opcode / 64] |= uint64(1) << (Effect.Opcode % 64); }
        }
    }
    State.AttributeProjection.bCardOpsIndexed=true;
    State.AttributeProjection.InstalledCards=LDCampGrowth::CardTerms(Content->Get().Parameters,Cards,CampStage);
    State.BuildProjection=State.AttributeProjection;
    // Camp members hold no momentum (POLICY.CampMomentumPolicy=NotApplicable): their skills cost nothing.
    State.Resources.HpP2=State.Resources.MaxHpP2=Monster->HPP2;
    State.Resources.Revision=1;
    State.BasicTiming.IntervalMs=Monster->AttackIntervalMs;
    State.BasicTiming.WindupMs=Monster->AttackWindupMs;
    State.AttributeRevision=1;
    FLDObservedPublicFacts Facts;
    Facts.CreatureId=Monster->NativeId;
    State.PublicFacts=MoveTemp(Facts);
    State.LastCombatAtMs=State.RegenThroughMs=Mode->GetAuthorityNowMs();
    // A camp card such as charge_up charges from the spawn, as a contender's new life does.
    State.IdleSinceMs=State.LastCombatAtMs;
    Out=MoveTemp(State);
    Error.Reset();
    return true;
}

bool ALDCombatDirector::InstallCombatBody(ALDCharacter& Body,FLDBodyCombatState&& Prepared,
    const FLDGameplayWritePermit& Permit,FLDCombatBodyRef& Out,FString& Error)
{
    Out={};
    const auto* Mode=Authority();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None
        || !Prepared.Identity.IsValid() || !Prepared.Victim.IsValid() || !Prepared.Resources.Revision
        || !Prepared.AttributeRevision || !Prepared.PublicFacts.IsSet() || Bodies.Contains(&Body))
    {
        Error=TEXT("Prepared body lost its registration preconditions.");
        return false;
    }
    for (const auto& Pair : Bodies)
    {
        if (Pair.Value.Victim.EntityId==Prepared.Victim.EntityId)
        { Error=TEXT("Prepared entity already has a registered body."); return false; }
    }
    if (!Records.Contains(Prepared.Victim.EntityId))
    {
        FLDCombatEntityRecord Record;
        Record.Kind=Prepared.Victim.Kind;
        Record.Entity=Prepared.Victim.EntityId;
        Record.MonsterId=Prepared.MonsterId;
        if (Record.Kind==ELDVictimKind::Contender)
        {
            Record.Build.Level=1;
            Record.Projection=Prepared.AttributeProjection;
            // D19: the one persistent innate dash track, ready at match start and kept for the whole match.
            FLDCombatTrack& Dash=Record.Tracks.AddDefaulted_GetRef();
            Dash.IssuedCooldownId=FGuid::NewGuid();
            Dash.Kind=ELDCombatSourceKind::Innate;
            Dash.DefinitionId=LDCombatSourceRules::InnateDashId();
        }
        Records.Add(Record.Entity,MoveTemp(Record));
    }
    else
    {
        const FLDCombatEntityRecord* Existing=Records.Find(Prepared.Victim.EntityId);
        if (!Existing || Existing->Kind!=Prepared.Victim.Kind)
        {
            UE_LOG(LogLDCombat,Error,TEXT("LD_COMBAT_ENTITY_KIND_MISMATCH entity=%s"),*Prepared.Victim.EntityId.ToString());
            Error=TEXT("A Combat entity cannot change its victim kind.");
            return false;
        }
    }
    if(Prepared.Victim.Kind==ELDVictimKind::CampMember)
    {
        auto* Record=Records.Find(Prepared.Victim.EntityId);
        if(!Record)
        {
            UE_LOG(LogLDCombat,Error,TEXT("LD_COMBAT_MISSING_CAMP_RECORD entity=%s"),*Prepared.Victim.EntityId.ToString());
            Error=TEXT("A camp life lost its registered Combat entity record.");
            return false;
        }
        if(Record->MonsterLives.Contains(Prepared.Victim.Life))
        {Error=TEXT("A camp life cannot register another species or physical body.");return false;}
        Record->MonsterId=Prepared.MonsterId;
        Record->MonsterLives.Add(Prepared.Victim.Life,Prepared.MonsterId);
    }
    Out={Prepared.Victim,Prepared.Identity};
    LDCombatLifeDetail::ApplyMoveSpeed(Body,Prepared.AttributeProjection.Final);
    const FGuid Entity=Prepared.Victim.EntityId;
    Bodies.Add(&Body,MoveTemp(Prepared));
    MarkViewChanged(Entity);
    Error.Reset();
    return true;
}

void ALDCombatDirector::RemoveRegisteredBody(const FLDCombatBodyRef& Ref)
{
    for (auto It=Bodies.CreateIterator();It;++It)
    {
        if (It.Value().Victim==Ref.Victim && It.Value().Identity==Ref.BodyIdentity)
        {
            const FGuid Entity=Ref.Victim.EntityId;
            LogMomentumLedger(It.Value());
            ClearBranchState(It.Value());
            // Unreleased work dies with the life; released independent effects stay in Projectiles/PendingHits.
            It.RemoveCurrent();
            MarkViewChanged(Entity);
            return;
        }
    }
    UE_LOG(LogLDCombat,Error,TEXT("LD_DEMO_BODY_RETIRE_MISMATCH"));
}

bool ALDCombatDirector::SyncParkedContenders(const FLDGameplayWritePermit& Permit, FString& Error)
{
    const ALDGameMode* Mode=Core();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None)
    {
        Error=TEXT("The disconnect park follows the core only under the current RespawnsAndWorld permit.");
        return false;
    }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        // Camp members use suspension for the rest freeze; only contenders follow the park.
        if (Body.Victim.Kind!=ELDVictimKind::Contender || Body.bPendingDeath) { continue; }
        const bool bParked=Mode->IsContenderParked(Body.Victim.EntityId);
        if (Body.bSuspended==bParked) { continue; }
        // A parked body releases nothing it had started; already released effects follow their own rules.
        if (bParked) { AbandonAction(Body,ELDCombatReject::Cancelled); }
        Body.bSuspended=bParked;
        // Nothing accrues while parked (RegenerateBodies consumes the interval): a resume restarts the out-of-combat clock.
        Body.RegenThroughMs=FMath::Max(Body.RegenThroughMs,NowMs);
        if (!bParked) { Body.LastCombatAtMs=NowMs; }
        ++Body.StateRevision;
        MarkViewChanged(Body.Victim.EntityId);
        UE_LOG(LogLDCombat,Display,TEXT("LD_CONTENDER_PARK entity=%s parked=%d hp_p2=%lld at_ms=%lld"),*LDLog::Id(Body.Victim.EntityId),
            bParked ? 1 : 0,Body.Resources.HpP2,NowMs);
    }
    Error.Reset();
    return true;
}

void ALDCombatDirector::CancelEntityEffects(const FGuid& Entity)
{
    // Leaving cancels every unsettled effect of the entity; already committed damage and receipts stay.
    Projectiles.RemoveAll([&Entity](const FLDCombatProjectile& Projectile) { return Projectile.SourceEntity==Entity; });
    PendingHits.RemoveAll([&Entity](const FLDCombatHit& Hit) { return Hit.SourceEntity==Entity; });
    Zones.RemoveAll([&Entity](const FLDCombatZone& Zone) { return Zone.SourceEntity==Entity; });
    GroundEffects.RemoveAll([&Entity](const auto& Ground) { return Ground.Payload.SourceEntity==Entity; });
    // #198 F M02: a leaving owner's locked batches never settle.
    // #198: its fogs and chains end; marks it applied end below.
    Fogs.RemoveAll([&Entity](const FLDCombatFog& Fog) { return Fog.Owner.SourceEntity==Entity; });
    // Its bags and ground states end with it.
    RemoveBags([&Entity](const FLDCombatBag& Bag) { return Bag.Payload.SourceEntity==Entity; });
    Tapes.RemoveAll([&Entity](const FLDCombatTape& Tape) { return Tape.SourceEntity==Entity; });
    ForgetCrossingFoot(Entity);
    ShardBursts.RemoveAll([&Entity](const FLDCombatShardBurst& Burst) { return Burst.OwnerEntity==Entity; });
    GroundStates.RemoveAll([&Entity](const FLDGroundState& Ground) { return Ground.Owner.SourceEntity==Entity; });
    ContactMotion.RemoveAll([&Entity](const auto& Frame) { return Frame.Batch->Body.Victim.EntityId==Entity; });
    for (auto& Pair : Bodies)
    {
        auto& Body=Pair.Value;
        const auto FromEntity=[&Entity](const FLDCombatRoot& Instance) { return Instance.SourceEntity==Entity; };
        // A leaving source's controls and marks end with it; the next refresh restores the projected speed.
        int32 Removed=Body.Roots.RemoveAll(FromEntity)+Body.Disarms.RemoveAll(FromEntity)+Body.Stuns.RemoveAll(FromEntity)
            + Body.Slows.RemoveAll([&Entity](const FLDCombatSlow& Slow) { return Slow.SourceEntity==Entity; })
            + Body.AttackSlows.RemoveAll([&Entity](const FLDCombatSlow& Slow) { return Slow.SourceEntity==Entity; })
            + Body.Knockbacks.RemoveAll(FromEntity)
            // #147: its silences and its burn layers end; shared breach stacks stay (they are no damage).
            + Body.Silences.RemoveAll(FromEntity) + LDCombatKeywords::RemoveBurnSource(Body.Burn,Entity)
            // Its unsettled tabs on other bodies.
            + Body.Tabs.RemoveAll([&Entity](const FLDBodyCombatState::FTab& Tab) { return Tab.Holder==Entity; });
        if (Body.Taunt.IsSet() && Body.Taunt->SourceEntity==Entity)
        {
            Body.Taunt.Reset();
            ++Removed;
        }
        if (Body.ElementMark.Kind!=ELDCombatElement::None && Body.ElementMark.Applier.SourceEntity==Entity)
        {
            Body.ElementMark=FLDCombatElementMark();
            ++Removed;
        }
        // B02: a leaving owner's unsettled ledger entries end with it.
        if (Removed>0)
        {
            ++Body.StateRevision;
            MarkViewChanged(Body.Victim.EntityId);
        }
    }
    if (auto* Record=FindRecord(Entity)) { ClosePending(*Record,ELDCombatReject::Cancelled); }
}
