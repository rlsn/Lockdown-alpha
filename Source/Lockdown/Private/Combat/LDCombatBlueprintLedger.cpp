#include "Combat/LDCombatDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDLifeAuthority.h"

// #198 §10: the build blueprint ledger is fed only from the points where Combat commits a build install, a release, a hit,
// a heal, a repayment, a regeneration, a shield, a component proc or a refusal. It never decides anything; a missing record
// simply records nothing.

namespace LDCombatBlueprintLedgerDetail
{
// §16.3: a rest life is in the rest isolation group; what it does there is never a match fact of the build.
bool IsRestLife(const FLDBodyCombatState& Body)
{
    return Body.IsolationGroup.IsValid();
}

// The refusals a player reads as "this build could not do that now"; protocol, staleness and phase refusals are not facts.
bool IsGameplayRefusal(ELDCombatReject Reason)
{
    switch (Reason)
    {
    case ELDCombatReject::Busy:
    case ELDCombatReject::Cooldown:
    case ELDCombatReject::AttackNotReady:
    case ELDCombatReject::MomentumShort:
    case ELDCombatReject::HealthShort:
    case ELDCombatReject::ControlBlocked:
    case ELDCombatReject::TargetUnavailable:
    case ELDCombatReject::InvalidDirection:
    case ELDCombatReject::OutOfRange:
    case ELDCombatReject::Blocked:
    case ELDCombatReject::LockMissOutOfRange:
    case ELDCombatReject::LockMissBlocked:
    case ELDCombatReject::LockMissBroken:
    case ELDCombatReject::TargetUnlockable:
        return true;
    default:
        return false;
    }
}
}

int32 ALDCombatDirector::LedgerVersion(const FGuid& Contender)
{
    const FLDCombatEntityRecord* Record=FindRecord(Contender);
    const ILDLifeAuthority* Mode=Authority();
    if (!Record || Record->Kind!=ELDVictimKind::Contender || !Mode) { return INDEX_NONE; }
    return BuildLedger.Observe(Contender,Record->Build,Mode->GetAuthorityNowMs());
}

void ALDCombatDirector::LedgerBuildInstalled(const FGuid& Contender, const FLDBuildProjectionInput& Previous)
{
    const FLDCombatEntityRecord* Record=FindRecord(Contender);
    const ILDLifeAuthority* Mode=Authority();
    if (!Record || Record->Kind!=ELDVictimKind::Contender || !Mode) { return; }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    // The replaced build is the match-start version when this is the contender's first change.
    BuildLedger.Observe(Contender,Previous,NowMs);
    BuildLedger.Observe(Contender,Record->Build,NowMs);
}

void ALDCombatDirector::LedgerEffectReleased(const FLDBodyCombatState& Body, const FGuid& EffectId, ELDBlueprintFact Counted)
{
    if (Body.Victim.Kind!=ELDVictimKind::Contender || LDCombatBlueprintLedgerDetail::IsRestLife(Body)) { return; }
    const FGuid& Contender=Body.Victim.EntityId;
    const int32 Version=LedgerVersion(Contender);
    if (Version==INDEX_NONE) { return; }
    BuildLedger.NoteEffect(EffectId,Contender,Version);
    if (Counted!=ELDBlueprintFact::Count) { BuildLedger.Add(Contender,Version,Counted,1); }
}

void ALDCombatDirector::LedgerHitCommitted(const FLDCombatHit& Hit, const FLDBodyCombatState& Victim, const FLDDamageEvaluation& Damage)
{
    // A rest life never meets the field: isolation keeps both sides of a rest hit inside the rest group.
    if (LDCombatBlueprintLedgerDetail::IsRestLife(Victim)) { return; }
    // Protection, a miss and a zero result commit no damage; a self-inflicted hit is neither dealt nor taken.
    if (Damage.DamageP2<=0 || Hit.SourceEntity==Victim.Victim.EntityId) { return; }
    if (Hit.CreditOwner.IsValid() && Hit.CreditOwner!=Victim.Victim.EntityId)
    {
        // The version that released the effect; a reaction without a recorded release (thorns, retort, burst) belongs to
        // the version installed when it commits.
        int32 Version=BuildLedger.EffectVersion(Hit.EffectId,Hit.CreditOwner);
        if (Version==INDEX_NONE) { Version=LedgerVersion(Hit.CreditOwner); }
        if (Version!=INDEX_NONE)
        {
            BuildLedger.Add(Hit.CreditOwner,Version,ELDBlueprintFact::DamageDealt,Damage.DamageP2);
            if (Victim.Victim.Kind==ELDVictimKind::Contender)
            { BuildLedger.Add(Hit.CreditOwner,Version,ELDBlueprintFact::DamageToContenders,Damage.DamageP2); }
        }
    }
    const FLDCombatEntityRecord* Attacker=FindRecord(Hit.CreditOwner);
    const bool bContenderCredit=Attacker&&Attacker->Kind==ELDVictimKind::Contender&&Hit.CreditOwner!=Victim.Victim.EntityId;
    // The peak burst counts every non-training reaction, a camp's too; only the damage-to-players buckets below need a
    // contender victim.
    if(bContenderCredit&&Hit.ReactionKind!=ELDCombatReaction::None)
    {
        FReportCounters& Report=ReportCounters.FindOrAdd(Hit.CreditOwner);
        int64& Burst=BoundaryReactionDamage.FindOrAdd(Hit.EffectId);
        Burst+=Damage.DamageP2;
        Report.PeakReactionP2=FMath::Max(Report.PeakReactionP2,Burst);
    }
    if (Victim.Victim.Kind!=ELDVictimKind::Contender) { return; }
    if(bContenderCredit)
    {
        FReportCounters& Report=ReportCounters.FindOrAdd(Hit.CreditOwner);
        (Hit.ReactionKind!=ELDCombatReaction::None ? Report.ReactionToPlayersP2 : Report.HitToPlayersP2)+=Damage.DamageP2;
    }
    const FGuid& Contender=Victim.Victim.EntityId;
    const int32 Version=LedgerVersion(Contender);
    if (Version==INDEX_NONE) { return; }
    BuildLedger.Add(Contender,Version,ELDBlueprintFact::DamageTaken,Damage.DamageP2);
    BuildLedger.Add(Contender,Version,ELDBlueprintFact::ShieldAbsorbed,Damage.ShieldMitigatedP2);
    BuildLedger.Add(Contender,Version,ELDBlueprintFact::HealthLost,Damage.HPLostP2);
}

void ALDCombatDirector::LedgerHealed(const FLDBodyCombatState& Body, int64 HealedP2)
{
    if (Body.Victim.Kind!=ELDVictimKind::Contender || HealedP2<=0 || LDCombatBlueprintLedgerDetail::IsRestLife(Body)) { return; }
    const int32 Version=LedgerVersion(Body.Victim.EntityId);
    if (Version!=INDEX_NONE) { BuildLedger.Add(Body.Victim.EntityId,Version,ELDBlueprintFact::Healing,HealedP2); }
}

void ALDCombatDirector::LedgerShieldGranted(const FLDBodyCombatState& Body, int64 AmountP2,const FLDCombatSourceRef& Source)
{
    if (Body.Victim.Kind!=ELDVictimKind::Contender || AmountP2<=0 || LDCombatBlueprintLedgerDetail::IsRestLife(Body)) { return; }
    const int32 Version=LedgerVersion(Body.Victim.EntityId);
    if (Version!=INDEX_NONE) { BuildLedger.Add(Body.Victim.EntityId,Version,ELDBlueprintFact::ShieldGranted,AmountP2); }
    if(Source.Kind==ELDCombatSourceKind::Card&&!Source.DefinitionId.IsNone())
    {
        ReportCounters.FindOrAdd(Body.Victim.EntityId).CardShields.FindOrAdd(Source.DefinitionId)+=AmountP2;
    }
}

void ALDCombatDirector::LedgerRegenerated(const FLDBodyCombatState& Body, int64 RestoredP2)
{
    if (Body.Victim.Kind!=ELDVictimKind::Contender || RestoredP2<=0 || LDCombatBlueprintLedgerDetail::IsRestLife(Body)) { return; }
    const int32 Version=LedgerVersion(Body.Victim.EntityId);
    if (Version!=INDEX_NONE) { BuildLedger.Add(Body.Victim.EntityId,Version,ELDBlueprintFact::Regeneration,RestoredP2); }
}

void ALDCombatDirector::LedgerCardTriggered(const FLDBodyCombatState& Holder, FName Card, FName Host)
{
    // Spec §6.5: a card trigger is one step of the chain it fired in.
    const ILDLifeAuthority* Mode=Authority();
    if (Mode) { ChainStep(Holder.Victim.EntityId,Card,Mode->GetAuthorityNowMs()); }
    if (Holder.Victim.Kind!=ELDVictimKind::Contender || Card.IsNone()) { return; }
    // The owner's receipt, rest training included: the HUD tells it once (APP_SPEC §7 personal lane).
    if (Mode)
    {
        const int64 NowMs=Mode->GetAuthorityNowMs();
        TArray<FLDCardTriggerCue>& Cues=CardTriggerCues.FindOrAdd(Holder.Victim.EntityId);
        Cues.RemoveAll([NowMs](const FLDCardTriggerCue& Cue) { return NowMs-Cue.AtMs>CardTriggerCueMs; });
        if (Cues.Num()>=CardTriggerCueMax) { Cues.RemoveAt(0,Cues.Num()-CardTriggerCueMax+1); }
        Cues.Add({Card,Host,NowMs,++CardTriggerCueSerial});
        MarkViewChanged(Holder.Victim.EntityId);
    }
    if (LDCombatBlueprintLedgerDetail::IsRestLife(Holder)) { return; }
    ++CardTriggerCounts.FindOrAdd(Holder.Victim.EntityId).FindOrAdd(Card);
    const int32 Version=LedgerVersion(Holder.Victim.EntityId);
    if (Version!=INDEX_NONE) { BuildLedger.Add(Holder.Victim.EntityId,Version,ELDBlueprintFact::Triggers,1); }
}

void ALDCombatDirector::LedgerActionRefused(const FGuid& Entity, ELDCombatReject Reason)
{
    if (!LDCombatBlueprintLedgerDetail::IsGameplayRefusal(Reason)) { return; }
    const FLDBodyCombatState* Body=FindEntityBody(Entity);
    if (Body && LDCombatBlueprintLedgerDetail::IsRestLife(*Body)) { return; }
    const int32 Version=LedgerVersion(Entity);
    if (Version!=INDEX_NONE) { BuildLedger.Add(Entity,Version,ELDBlueprintFact::Rejections,1); }
}

// The death recap and the per-source totals read the same committed hit as the ledger's damage facts: positive damage on
// another body, shield-absorbed part included, never private training.
void ALDCombatDirector::RecapHitCommitted(const FLDCombatHit& Hit, FLDBodyCombatState& Victim, const FLDDamageEvaluation& Damage, int64 NowMs)
{
    if (Damage.DamageP2<=0 || Hit.SourceEntity==Victim.Victim.EntityId || LDCombatBlueprintLedgerDetail::IsRestLife(Victim)) { return; }
    const FLDCombatEntityRecord* Credited=Hit.CreditOwner.IsValid() && Hit.CreditOwner!=Victim.Victim.EntityId ? FindRecord(Hit.CreditOwner) : nullptr;
    const bool bContenderOwner=Credited && Credited->Kind==ELDVictimKind::Contender;
    if (bContenderOwner) { LDDamageRecap::AddTotal(DamageTotals.FindOrAdd(Hit.CreditOwner),Hit.Source,Damage.DamageP2); }
    // 终局技能输出: what the hit really took from another contender, by the credited skill's slot and the stage it fell in.
    if (bContenderOwner && Victim.Victim.Kind==ELDVictimKind::Contender)
    {
        const FLDDemoContentSnapshot* SlotCatalog=Catalog();
        const ILDLifeAuthority* SlotMode=Authority();
        if (SlotCatalog)
        {
            LDDamageRecap::AddSlotDamage(SkillSlotTotals.FindOrAdd(Hit.CreditOwner),LDDamageRecap::SkillSlotOf(Hit.Source,Credited->Build,SlotCatalog->Get()),
                true,SlotMode && SlotMode->IsShowdown(),Damage.HPLostP2,Damage.ShieldAbsorbedP2);
        }
    }
    if (Victim.Victim.Kind!=ELDVictimKind::Contender || Victim.bPendingDeath) { return; }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { return; }
    FLDDamageLine Line;
    Line.Source=Hit.Source;
    Line.DamageP2=Damage.DamageP2;
    Line.Ground=Hit.GroundKind;
    Line.bBurn=Hit.bBurnTick;
    // Reaction damage keeps its rule chain: an Overload splash consumed nothing on this body; a setter that is not a single
    // contender stays unnamed (LockDeath further hides setters the victim cannot read).
    if (Hit.ReactionKind!=ELDCombatReaction::None)
    {
        Line.Reaction=uint8(Hit.ReactionKind);
        Line.Consumed=uint8(Hit.ReactionConsumed);
        const FLDCombatEntityRecord* Setter=Hit.ReactionConsumed!=ELDCombatElement::None && Hit.ReactionSetter.IsValid()
            ? FindRecord(Hit.ReactionSetter) : nullptr;
        if (Setter && Setter->Kind==ELDVictimKind::Contender) { Line.Setter=Hit.ReactionSetter; }
    }
    if (bContenderOwner) { Line.Contender=Hit.CreditOwner; }
    else if (Hit.SourceBody.Victim.Kind==ELDVictimKind::CampMember)
    {
        // The attacker's definition outlives its body through the persistent Combat record.
        if (const FLDCombatEntityRecord* Monster=FindRecord(Hit.SourceBody.Victim.EntityId)) { Line.MonsterId=Monster->MonsterAtLife(Hit.SourceBody.Victim.Life); }
    }
    // The pools are already committed: the ST-03 timeline keeps what this hit left.
    LDDamageRecap::Record(Victim.DamageLog,Line,NowMs,Content->Get().Parameters.AssistWindowMs,Damage.ShieldMitigatedP2,
        Victim.Resources.HpP2,Victim.Resources.ShieldP2,Damage.HPLostP2,Damage.ShieldAbsorbedP2);
}

// ST-03: a hard control or knockback another body landed on a contender life, with its committed (diminished) duration.
void ALDCombatDirector::RecapControlCommitted(FLDBodyCombatState& Victim, const FLDControlApplication& App, int64 DurationMs, int64 NowMs)
{
    if (Victim.Victim.Kind!=ELDVictimKind::Contender || Victim.bPendingDeath || App.SourceEntity==Victim.Victim.EntityId
        || App.Kind==ELDControlKind::Slow || DurationMs<=0 || LDCombatBlueprintLedgerDetail::IsRestLife(Victim)) { return; }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { return; }
    FLDControlSample Sample;
    Sample.AtMs=NowMs;
    Sample.DurationMs=DurationMs;
    Sample.Kind=uint8(App.Kind);
    const FLDCombatEntityRecord* Credited=App.CreditOwner.IsValid() && App.CreditOwner!=Victim.Victim.EntityId ? FindRecord(App.CreditOwner) : nullptr;
    if (Credited && Credited->Kind==ELDVictimKind::Contender) { Sample.Contender=App.CreditOwner; }
    else if (App.SourceBody.Victim.Kind==ELDVictimKind::CampMember)
    {
        if (const FLDCombatEntityRecord* Monster=FindRecord(App.SourceBody.Victim.EntityId)) { Sample.MonsterId=Monster->MonsterAtLife(App.SourceBody.Victim.Life); }
    }
    LDDamageRecap::RecordControl(Victim.ControlLog,Sample,Content->Get().Parameters.AssistWindowMs);
}

bool ALDCombatDirector::CardTriggersOf(const FGuid& Contender, TArray<FLDCardTriggerRow>& Out) const
{
    Out.Reset();
    const FLDCombatEntityRecord* Record=FindRecord(Contender);
    if (!Record || Record->Kind!=ELDVictimKind::Contender) { return false; }
    if (const TMap<FName,int32>* Counts=CardTriggerCounts.Find(Contender))
    {
        for (const TPair<FName,int32>& Pair : *Counts)
        {
            FLDCardTriggerRow& Row=Out.AddDefaulted_GetRef();
            Row.Card=Pair.Key;
            Row.Count=Pair.Value;
        }
    }
    Out.Sort([](const FLDCardTriggerRow& A, const FLDCardTriggerRow& B) { return A.Card.LexicalLess(B.Card); });
    return true;
}

bool ALDCombatDirector::DamageTotalsOf(const FGuid& Contender, TArray<FLDDamageLine>& Out) const
{
    Out.Reset();
    const FLDCombatEntityRecord* Record=FindRecord(Contender);
    if (!Record || Record->Kind!=ELDVictimKind::Contender) { return false; }
    if (const TArray<FLDDamageLine>* Totals=DamageTotals.Find(Contender)) { Out=*Totals; }
    LDDamageRecap::SortTotals(Out);
    return true;
}

bool ALDCombatDirector::SlotDamageOf(const FGuid& Contender, FLDSeatDamageView& Seat) const
{
    const FLDCombatEntityRecord* Record=FindRecord(Contender);
    if (!Record || Record->Kind!=ELDVictimKind::Contender) { return false; }
    const LDDamageRecap::FSlotDamage* Found=SkillSlotTotals.Find(Contender);
    LDDamageRecap::WriteSlotDamage(Found ? *Found : LDDamageRecap::FSlotDamage(),Seat);
    return true;
}

bool ALDCombatDirector::ReadResultCombat(const FGuid& Contender,FLDResultCombat& Out) const
{
    Out={};
    const FLDCombatEntityRecord* Record=FindRecord(Contender);
    if(!Record||Record->Kind!=ELDVictimKind::Contender){return false;}

    Out.bAvailable=true;
    // As the owner's own panel reads it (BuildOwnerView): the living body's current projection, with its temporary terms;
    // the record's persistent build projection only without a body.
    const FLDBodyCombatState* Body=FindEntityBody(Contender);
    const FLDAttributeProjection& Projection=Body ? Body->AttributeProjection : Record->Projection;
    for(const FLDAttributeContributions& Attribute:Projection.Contributions)
    {
        FLDResultAttribute& Row=Out.Attributes.AddDefaulted_GetRef();
        Row.Attribute=uint8(Attribute.Attribute);Row.Value=Attribute.Final;
    }
    if(const TArray<FLDBlueprintVersion>* Versions=BuildLedger.Find(Contender))
    {
        for(const FLDBlueprintVersion& Version:*Versions)
        {
            Out.DamageTakenP2+=Version.Facts[int32(ELDBlueprintFact::DamageTaken)].Value;
            Out.ShieldAbsorbedP2+=Version.Facts[int32(ELDBlueprintFact::ShieldAbsorbed)].Value;
            Out.HealingP2+=Version.Facts[int32(ELDBlueprintFact::Healing)].Value;
        }
    }
    TMap<FName,FLDResultCardContribution> Cards;
    if(const FReportCounters* Report=ReportCounters.Find(Contender))
    {
        Out.HitToPlayersP2=Report->HitToPlayersP2;
        Out.ReactionToPlayersP2=Report->ReactionToPlayersP2;
        Out.RecoveryPackP2=Report->RecoveryPackP2;
        Out.Reactions=Report->Reactions;
        Out.PeakReactionP2=Report->PeakReactionP2;
        for(const auto& Entry:Report->CardShields){Cards.FindOrAdd(Entry.Key).ShieldP2=Entry.Value;}
    }
    if(const TArray<FLDDamageLine>* Lines=DamageTotals.Find(Contender))
    {
        for(const FLDDamageLine& Line:*Lines)
        {
            if(Line.Source.Kind==ELDCombatSourceKind::Card&&!Line.Source.DefinitionId.IsNone())
            {
                Cards.FindOrAdd(Line.Source.DefinitionId).DamageP2+=Line.DamageP2;
            }
        }
    }
    if(const TMap<FName,int32>* Counts=CardTriggerCounts.Find(Contender))
    {
        for(const auto& Entry:*Counts){Cards.FindOrAdd(Entry.Key).Triggers=Entry.Value;}
    }
    for(auto& Entry:Cards)
    {
        Entry.Value.Card=Entry.Key;
        Out.Cards.Add(MoveTemp(Entry.Value));
    }
    Out.Cards.Sort([](const FLDResultCardContribution& A,const FLDResultCardContribution& B){return A.Card.LexicalLess(B.Card);});
    return true;
}
