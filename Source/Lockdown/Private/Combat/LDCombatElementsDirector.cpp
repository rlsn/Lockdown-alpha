#include "Combat/LDCombatDirector.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatKeywords.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"

// Spec §8 six elements and fifteen reactions on Combat's body records (docs/systems/COMBAT_AND_GROWTH.md "元素、反应与地面状态"),
// the element actives' deliveries (S09 line, S10 chain) and the S16 stance; the pure rules live in LDCombatElements.cpp and the
// ground states in LDCombatGroundDirector.cpp.
namespace LDCombatElementsDirectorDetail
{
    double Cm(const FLDDemoRational& Value)
    { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }

    FLDElementApplier ApplierOf(const FLDCombatHit& Hit)
    {
        FLDElementApplier Applier;
        Applier.SourceEntity=Hit.SourceEntity;
        Applier.SourceBody=Hit.SourceBody;
        Applier.CreditOwner=Hit.CreditOwner;
        Applier.Source=Hit.Source;
        Applier.Level=FMath::Max(Hit.ElementLevel,1);
        Applier.SourceAPP2=FMath::Max<int64>(Hit.ElementAPP2,0);
        Applier.SkillRowP2=FMath::Max<int64>(Hit.ElementRowP2,0);
        Applier.EffectId=Hit.EffectId;
        Applier.CastLedger=Hit.CastLedger;
        return Applier;
    }

    // A status or settle damage hit of one applier on Target (AI spec §8: never a skill hit, never an element carrier).
    FLDCombatHit SettleHit(const FLDElementApplier& Applier, const FLDCombatBodyRef& Target, const FGuid& EffectId, int64 BaseP2)
    {
        FLDCombatHit Hit;
        Hit.HitId=FGuid::NewGuid();
        Hit.EffectId=EffectId;
        Hit.Target=Target;
        Hit.SourceBody=Applier.SourceBody;
        Hit.SourceEntity=Applier.SourceEntity;
        Hit.CreditOwner=Applier.CreditOwner;
        Hit.Source=Applier.Source;
        Hit.HitClass=ELDCombatHitClass::Ability;
        Hit.BaseP2=BaseP2;
        Hit.bStatusSettle=true;
        return Hit;
    }

    FLDElementExtras ExtrasOf(const FLDCombatHit& Hit)
    {
        FLDElementExtras Extras;
        Extras.RotCutBp=Hit.RotCutBp;
        Extras.RotMs=Hit.RotMs;
        return Extras;
    }
}

bool ALDCombatDirector::ElementTerms(FLDElementTerms& Out, FString& Error) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("Element rules require the approved Demo content."); return false; }
    Out=FLDElementTerms::From(Content->Get().Parameters);
    if (!Out.IsUsable()) { Error=TEXT("The approved Demo content has no usable element terms."); return false; }
    return true;
}

bool ALDCombatDirector::GroundTerms(FLDGroundTerms& Out, FString& Error) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("Ground states require the approved Demo content."); return false; }
    Out=FLDGroundTerms::From(Content->Get().Parameters);
    if (!Out.IsUsable()) { Error=TEXT("The approved Demo content has no usable ground-state terms."); return false; }
    return true;
}

bool ALDCombatDirector::StampElementSnapshot(const FLDBodyCombatState& Source, FLDCombatHit& InOut, FString& Error) const
{
    InOut.ElementLevel=GrowthLevelOf(Source);
    InOut.ElementAPP2=FMath::Max<int64>(Source.AttributeProjection.Final.APP2,0);
    Error.Reset();
    return true;
}

ELDCombatElement ALDCombatDirector::ElementOfBody(const FLDBodyCombatState& Body, int64 NowMs) const
{
    return LDCombatElements::ElementOf(LDCombatKeywords::BurnActive(Body.Burn,NowMs),Body.ElementMark,NowMs);
}

void ALDCombatDirector::ClearMark(FLDBodyCombatState& Body)
{
    if (Body.ElementMark.Kind==ELDCombatElement::None) { return; }
    const FGuid Slow=Body.ElementMark.SlowEffectId;
    const FGuid AttackSlow=Body.ElementMark.AttackSlowEffectId;
    if (Slow.IsValid()) { Body.Slows.RemoveAll([&Slow](const FLDCombatSlow& Row) { return Row.EffectId==Slow; }); }
    if (AttackSlow.IsValid()) { Body.AttackSlows.RemoveAll([&AttackSlow](const FLDCombatSlow& Row) { return Row.EffectId==AttackSlow; }); }
    Body.ElementMark=FLDCombatElementMark();
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
}

const FLDCombatHit::FCardElementEntry* FLDCombatHit::FirstNonFireCardElement() const
{
    for (const ELDCombatElement Kind : {ELDCombatElement::Water, ELDCombatElement::Shock, ELDCombatElement::Chill, ELDCombatElement::Rot})
    {
        if (const FCardElementEntry* Card = CardElements.FindByPredicate([Kind](const FCardElementEntry& Row) { return Row.Element == Kind; }))
        { return Card; }
    }
    return nullptr;
}

bool ALDCombatDirector::ApplyElements(FLDBodyCombatState& Target, const FLDCombatHit& Hit, FLDBodyCombatState* Source, int64 NowMs,
    FString& Error, FLDAppliedCardElement* OutCard)
{
    using namespace LDCombatElementsDirectorDetail;
    if (OutCard) { *OutCard=FLDAppliedCardElement(); }
    const FLDElementExtras Extras=ExtrasOf(Hit);
    const bool bLivingSource=Source && !Source->bPendingDeath;
    // A card's element on a hit replaces the hit's own, and of several cards the first in the fixed order (fire, water,
    // shock, chill, rot) applies. A hit's own elements (S09 3A2 water and shock, S10 3A1 shock and fire) all apply as one
    // batch in that order. Ticks, settles,
    // reflections, added damage and shield answers carry none of the source's triggers.
    const bool bCardFire=bLivingSource && Hit.CardBurnStacks>0;
    const bool bCardElement=bCardFire || (bLivingSource && !Hit.CardElements.IsEmpty());
    const auto SourceApplier=[this,Source,CastLedger=Hit.CastLedger,Row=Hit.ElementRowP2](const FLDCombatSourceRef& Ref)
    {
        FLDElementApplier Applier;
        Applier.SourceEntity=Source->Victim.EntityId;
        Applier.SourceBody={Source->Victim,Source->Identity};
        Applier.CreditOwner=Source->Victim.Kind==ELDVictimKind::Contender ? Source->Victim.EntityId : FGuid();
        Applier.Source=Ref;
        Applier.Level=GrowthLevelOf(*Source);
        Applier.SourceAPP2=FMath::Max<int64>(Source->AttributeProjection.Final.APP2,0);
        // A card element riding a learned skill's hit is that skill's element.
        Applier.SkillRowP2=FMath::Max<int64>(Row,0);
        Applier.CastLedger=CastLedger;
        return Applier;
    };
    // A card's fire on this hit (K19, ApplyCardElement): one application of all its layers.
    if (bCardFire)
    {
        if (!ApplyElement(Target,ELDCombatElement::Fire,SourceApplier(Hit.CardBurnSource),
            Hit.CardBurnStacks,Hit.HitId,NowMs,Error)) { return false; }
        if (OutCard) { OutCard->bApplied=bElementApplied; OutCard->bFire=true; }
        return true;
    }
    // Fire is first in the fixed order, so A15 goes before the other card elements of the hit; without one, the hit's
    // own fire layers below keep their place.
    // A15 (basic_stacks) rides the last step of the basic combo only, like the other basic element cards. Every copy's
    // layers join one application, so a reaction that application triggers never drops the other copies' layers.
    const int32 LastComboStep=Catalog() ? Catalog()->Get().Parameters.Combo.StepRatiosBp.Num() : 0;
    if (bLivingSource && Hit.HitClass==ELDCombatHitClass::BasicPrimary && !Hit.bReflect && !Hit.bAddedDamage && !Hit.bPeriodic
        && !Hit.bStatusSettle && !Hit.bFromShieldTrigger && int32(Hit.ComboStep)==LastComboStep
        && (Hit.BurnStacks<=0 || !Hit.CardElements.IsEmpty()))
    {
        TArray<FLDPassiveEffectRef> Passives;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::Burn,Passives,Error)) { return false; }
        int32 Stacks=0;
        const FLDPassiveEffectRef* First=nullptr;
        for (const FLDPassiveEffectRef& Ref : Passives)
        {
            if (Ref.Effect.BasicCount<=0) { continue; }
            Stacks+=Ref.Effect.BasicCount;
            if (!First) { First=&Ref; }
        }
        if (First)
        {
            if (!ApplyElement(Target,ELDCombatElement::Fire,SourceApplier(First->Source),Stacks,Hit.HitId,NowMs,Error)) { return false; }
            // Each copy's layers on this primary basic are one trigger, when the application was not dropped.
            if (bElementApplied)
            {
                for (const FLDPassiveEffectRef& Ref : Passives) { if (Ref.Effect.BasicCount>0) { LedgerCardTriggered(*Source,Ref.Key); } }
            }
            return true;
        }
    }
    // Another card's element on this hit (A16-A19, K20-K24, D12): the first in the fixed order.
    if (bCardElement)
    {
        if (const FLDCombatHit::FCardElementEntry* Card = Hit.FirstNonFireCardElement())
        {
            const FLDElementExtras CardExtras=Card->Element==ELDCombatElement::Rot ? Extras : FLDElementExtras();
            if (!ApplyElement(Target,Card->Element,SourceApplier(Card->Source),0,Hit.HitId,NowMs,Error,CardExtras)) { return false; }
            if (OutCard) { OutCard->bApplied=bElementApplied; OutCard->Source=Card->Source; }
        }
        return true;
    }
    // The hit's own fire layers, then its native elements (its release snapshot), in the fixed order.
    if (Hit.BurnStacks>0 && !ApplyElement(Target,ELDCombatElement::Fire,ApplierOf(Hit),Hit.BurnStacks,Hit.HitId,NowMs,Error))
    { return false; }
    for (const ELDCombatElement Kind : {ELDCombatElement::Water,ELDCombatElement::Shock,ELDCombatElement::Chill,
        ELDCombatElement::Rot})
    {
        if ((Hit.NativeElements & LDCombatElements::Bit(Kind))!=0
            && !ApplyElement(Target,Kind,ApplierOf(Hit),0,Hit.HitId,NowMs,Error,Extras)) { return false; }
    }
    return true;
}

bool ALDCombatDirector::ApplyElement(FLDBodyCombatState& Target, ELDCombatElement Kind, const FLDElementApplier& Applier,
    int32 FireStacks, const FGuid& HitId, int64 NowMs, FString& Error, const FLDElementExtras& Extras)
{
    using namespace LDCombatElementsDirectorDetail;
    bElementApplied=false;
    if (Target.bPendingDeath || Kind==ELDCombatElement::None) { return true; }
    FLDElementTerms Terms;
    FLDKeywordTerms Keywords;
    if (!ElementTerms(Terms,Error) || !KeywordTerms(Keywords,Error)) { return false; }
    // The applier's element cards: Y28 raises the layer cap of its fire (copies add their raise).
    if (const FLDBodyCombatState* ApplierBody=FindBody(Applier.SourceBody); ApplierBody && !ApplierBody->bPendingDeath)
    {
        TArray<FLDPassiveEffectRef> Caps;
        if (!HostedOn(ApplierBody->AttributeProjection,ELDDemoEffectOp::BurnCap,Applier.Source,Caps,Error)) { return false; }
        const int32 BaseCap=Keywords.BurnMaxStacks;
        for (const FLDPassiveEffectRef& Ref : Caps) { Keywords.BurnMaxStacks+=FMath::Max(Ref.Effect.Count-BaseCap,0); }
    }
    if (Kind==ELDCombatElement::Fire && FireStacks<=0) { Error=TEXT("A fire application needs at least one layer."); return false; }
    ALDCharacter* TargetActor=ActorOf(Target);
    if (!TargetActor) { Error=TEXT("An element target has no registered actor."); return false; }
    const FVector Foot=FootOf(*TargetActor);
    const ELDCombatElement Held=ElementOfBody(Target,NowMs);
    if (NowMs>=Target.ReactionLockedUntilMs) { Target.WaveAfterExemptChainId.Invalidate(); }
    // One reaction per body per COMBAT.ReactionLockSec: meanwhile an element that would react is dropped whole unless
    // card_wave_after granted one secondary-reaction exemption for the same rule chain on this body.
    if (NowMs<Target.ReactionLockedUntilMs && LDCombatElements::ReactionOf(Held,Kind)!=ELDCombatReaction::None)
    {
        const bool bWaveExempt=Target.WaveAfterExemptChainId.IsValid() && CurrentChain.IsValid()
            && Target.WaveAfterExemptChainId==CurrentChain && !WaveAfterExemptedChains.Contains(CurrentChain);
        if (!bWaveExempt) { return true; }
        Target.WaveAfterExemptChainId.Invalidate();
        if (WaveAfterExemptedChains.Num()>512) { WaveAfterExemptedChains.Reset(); }
        WaveAfterExemptedChains.Add(CurrentChain);
    }
    bElementApplied=true;
    // Who applied the held element, the setters of a reaction's rule chain: the mark's latest applier; for fire, the applier
    // of every layer that still had ticks to settle (filled from the settled shares below).
    TArray<FGuid> HeldSetters;
    if (Held!=ELDCombatElement::None && Held!=ELDCombatElement::Fire) { HeldSetters.Add(Target.ElementMark.Applier.CreditOwner); }
    // A lapsed mark is gone before anything else reads it. A live mark under fire (one element_keep held through a methane)
    // stays until it lapses.
    if (Target.ElementMark.Kind!=ELDCombatElement::None && NowMs>=Target.ElementMark.ExpiresAtMs) { ClearMark(Target); }
    FLDCombatBurnLayer Layer;
    Layer.SourceEntity=Applier.SourceEntity;
    Layer.SourceBody=Applier.SourceBody;
    Layer.CreditOwner=Applier.CreditOwner;
    Layer.Source=Applier.Source;
    Layer.Level=FMath::Max(Applier.Level,1);
    Layer.SourceAPP2=Applier.SourceAPP2;
    Layer.SkillRowP2=Applier.SkillRowP2;
    RecordAssistContribution(Target,Applier.CreditOwner,NowMs);
    ++Target.StateRevision;
    MarkViewChanged(Target.Victim.EntityId);
    const ELDCombatReaction Reaction=LDCombatElements::ReactionOf(Held,Kind);
    // MOMENTUM.Reaction: the contender who triggers a reaction gains it, once per reaction (under the auto-empower experiment
    // only a player's own hit does; a tick, pulse, ground or settle gains EMPOWER.DerivedReaction).
    if (Reaction!=ELDCombatReaction::None)
    {
        const FLDDemoEmpowerParameters* EmpowerP=EmpowerTerms();
        const int64 ReactionP2=EmpowerP && !bOwnHitScope ? EmpowerP->DerivedReactionP2 : Catalog()->Get().Parameters.Momentum.ReactionP2;
        if (FLDBodyCombatState* Trigger=FindBody(Applier.SourceBody); Trigger && !Trigger->bPendingDeath && ReactionP2>0)
        { GrantMomentum(*Trigger,ReactionP2,ELDMomentumBook::Reaction); }
    }
    if (Reaction==ELDCombatReaction::None)
    {
        if (Kind==ELDCombatElement::Fire)
        {
            if (!LDCombatKeywords::ApplyBurn(Target.Burn,Layer,FireStacks,NowMs,Keywords))
            { Error=TEXT("A fire layer could not be applied with the approved burn terms."); return false; }
        }
        else
        {
            // A new mark, or the same one refreshed (the latest applier holds it; a shock keeps its count, a rot its rhythm
            // and the stronger of its cuts).
            const bool bSame=Held==Kind;
            const FLDCombatElementMark Before=Target.ElementMark;
            ClearMark(Target);
            FLDCombatElementMark& Mark=Target.ElementMark;
            Mark.Kind=Kind;
            Mark.Applier=Applier;
            int64 LifeMs=Kind==ELDCombatElement::Water ? Terms.WetMs : Kind==ELDCombatElement::Shock ? Terms.ShockMs
                : Kind==ELDCombatElement::Chill ? Terms.ChillMs : Terms.RotMs;
            if (Kind==ELDCombatElement::Rot && Extras.RotMs>0) { LifeMs=Extras.RotMs; }
            if (!LDMatchLifecycle::AddDurationMs(NowMs,LifeMs,Mark.ExpiresAtMs,Error)) { return false; }
            if (Kind==ELDCombatElement::Shock && bSame) { Mark.ShockHits=Before.ShockHits; }
            if (Kind==ELDCombatElement::Rot)
            {
                Mark.HealCutBp=Extras.RotCutBp>0 ? Extras.RotCutBp : Terms.RotHealCutBp;
                // 馊掉: a new shield loses RotShieldCutBp, never less than the heal cut.
                Mark.ShieldCutBp=FMath::Max(Terms.RotShieldCutBp,Mark.HealCutBp);
                if (bSame)
                {
                    Mark.HealCutBp=FMath::Max(Mark.HealCutBp,Before.HealCutBp);
                    Mark.ShieldCutBp=FMath::Max(Mark.ShieldCutBp,Before.ShieldCutBp);
                    Mark.ExpiresAtMs=FMath::Max(Mark.ExpiresAtMs,Before.ExpiresAtMs);
                    Mark.NextTickMs=Before.NextTickMs;
                }
                else if (!LDMatchLifecycle::AddDurationMs(NowMs,Terms.RotTickMs,Mark.NextTickMs,Error)) { return false; }
            }
            if (Kind==ELDCombatElement::Water || Kind==ELDCombatElement::Chill)
            {
                FLDControlApplication App;
                App.Kind=ELDControlKind::Slow;
                App.EffectId=FGuid::NewGuid();
                App.SourceEntity=Applier.SourceEntity;
                App.SourceBody=Applier.SourceBody;
                App.CreditOwner=Applier.CreditOwner;
                App.DurationMs=Mark.ExpiresAtMs-NowMs;
                App.RatioBp=Kind==ELDCombatElement::Water ? Terms.WetSlowBp : Terms.ChillMoveSlowBp;
                bool bApplied=false;
                if (!CommitControl(Target,App,NowMs,bApplied,Error)) { return false; }
                Mark.SlowEffectId=App.EffectId;
            }
            if (Kind==ELDCombatElement::Chill)
            {
                FLDCombatSlow Slow;
                Slow.EffectId=FGuid::NewGuid();
                Slow.SourceEntity=Applier.SourceEntity;
                Slow.RatioBp=Terms.ChillAttackSlowBp;
                Slow.ExpiresAtMs=Mark.ExpiresAtMs;
                LDTactical::ApplySlow(Target.AttackSlows,Slow,NowMs);
                Mark.AttackSlowEffectId=Slow.EffectId;
            }
        }
        return ConvertGroundAt(Foot,Kind,Applier,NowMs,Error);
    }
    // A reaction: the held element is consumed; the trigger is the new element's applier. Observers float its name over the target.
    Target.WaveAfterExemptChainId.Invalidate();
    const FLDReactionRule Rule=LDCombatElements::RuleOf(Reaction,Terms);
    Target.Cues.LastReaction=uint8(Reaction);
    Target.Cues.LastReactionAtMs=NowMs;
    Target.Cues.LastReactionElement=uint8(Kind);
    Target.ReactionLockedUntilMs=NowMs+Terms.ReactionLockMs;
    const FLDCombatBodyRef Primary{Target.Victim,Target.Identity};
    int64 R=LDCombatElements::ReactionDamageP2(Applier,Terms);
    const FGuid ReactionId=FGuid::NewGuid();
    // Fog settles the fire at once: the held layers' remaining ticks, or the new layers' full budget, each attributed to its
    // own applier and source as fire damage. Any other reaction consuming fire ends it unsettled.
    // element_keep (a build card on the applying skill): what that skill applied is not consumed by the reaction.
    const auto Keeps=[this,&Error](const FLDCombatBodyRef& By, const FLDCombatSourceRef& Via, bool& bOut)
    {
        bOut=false;
        const FLDBodyCombatState* Holder=FindBody(By);
        if (!Holder || Holder->bPendingDeath) { return true; }
        TArray<FLDPassiveEffectRef> Refs;
        if (!HostedOn(Holder->AttributeProjection,ELDDemoEffectOp::ElementKeep,Via,Refs,Error)) { return false; }
        bOut=!Refs.IsEmpty();
        return true;
    };
    TArray<FLDBurnTickShare> FireShares;
    if (Held==ELDCombatElement::Fire)
    {
        FLDCombatBurn Spent, Kept;
        for (const FLDCombatBurnLayer& Burning : Target.Burn.Layers)
        {
            bool bKeep=false;
            if (!Keeps(Burning.SourceBody,Burning.Source,bKeep)) { return false; }
            (bKeep ? Kept : Spent).Layers.Add(Burning);
        }
        if (Reaction==ELDCombatReaction::Fog) { LDCombatKeywords::BurnRemainingShares(Spent,Keywords,FireShares); }
        for (const FLDBurnTickShare& Share : FireShares) { HeldSetters.AddUnique(Share.CreditOwner); }
        for (const FLDCombatBurnLayer& Burning : Target.Burn.Layers) { HeldSetters.AddUnique(Burning.CreditOwner); }
        Target.Burn=MoveTemp(Kept);
    }
    else if (Kind==ELDCombatElement::Fire && Reaction==ELDCombatReaction::Fog)
    {
        FLDCombatBurn Budget;
        if (!LDCombatKeywords::ApplyBurn(Budget,Layer,FireStacks,NowMs,Keywords))
        { Error=TEXT("A reacting fire could not be budgeted with the approved burn terms."); return false; }
        LDCombatKeywords::BurnRemainingShares(Budget,Keywords,FireShares);
    }
    if (Held!=ELDCombatElement::Fire)
    {
        bool bKeep=false;
        if (!Keeps(Target.ElementMark.Applier.SourceBody,Target.ElementMark.Applier.Source,bKeep)) { return false; }
        if (!bKeep) { ClearMark(Target); }
    }
    for (const FLDBurnTickShare& Share : FireShares)
    {
        FLDElementApplier FireApplier;
        FireApplier.SourceEntity=Share.SourceEntity;
        FireApplier.SourceBody=Share.SourceBody;
        FireApplier.CreditOwner=Share.CreditOwner;
        FireApplier.Source=Share.Source;
        FLDCombatHit Settle=SettleHit(FireApplier,Primary,ReactionId,Share.DamageP2);
        Settle.bBurnTick=true;
        PendingHits.Add(MoveTemp(Settle));
    }
    // The primary target's reaction hit: its damage (a multiple of R) with the reaction's controls and statuses.
    FLDCombatHit Main=SettleHit(Applier,Primary,ReactionId,LDCombatElements::ScaledP2(R,Rule.PrimaryRatioBp));
    Main.ReactionKind=Reaction;
    Main.ReactionConsumed=Held;
    switch (Reaction)
    {
    case ELDCombatReaction::Conduct: Main.SlowBp=Terms.ConductSlowBp; Main.SlowDurationMs=Terms.ConductSlowMs; break;
    case ELDCombatReaction::Overload: Main.BreachStacks=Terms.OverloadBreachStacks; break;
    case ELDCombatReaction::Freeze: Main.RootDurationMs=Terms.FreezeRootMs; break;
    case ELDCombatReaction::Corrode: Main.BreachStacks=Terms.CorrodeBreachStacks; Main.BreachMs=Terms.CorrodeBreachMs; break;
    case ELDCombatReaction::Frostbite: Main.AttackSlowBp=Terms.FrostbiteAttackSlowBp; Main.AttackSlowMs=Terms.FrostbiteMs; break;
    default: break;
    }
    // The chain names a setter only when one applier alone held the consumed element (several burn appliers stay unnamed);
    // every applier is a prompt candidate, told only once this hit commits (ApplyHit).
    if (HeldSetters.Num()==1) { Main.ReactionSetter=HeldSetters[0]; }
    for (const FGuid& Setter : HeldSetters) { if (Setter.IsValid()) { Main.ReactionAssistSetters.AddUnique(Setter); } }
    PendingHits.Add(Main);
    int32 Struck=1;
    // reaction_factor (a build card on the trigger's skill): the reaction splashes RatioBp of its primary damage over the
    // bodies and creations within RadiusCm (copies add their share; the widest radius).
    if (const FLDBodyCombatState* TriggerBody=FindBody(Applier.SourceBody); TriggerBody && !TriggerBody->bPendingDeath)
    {
        TArray<FLDPassiveEffectRef> Louder;
        if (!HostedOn(TriggerBody->AttributeProjection,ELDDemoEffectOp::ReactionFactor,Applier.Source,Louder,Error)) { return false; }
        int64 LouderBp=0;
        double LouderCm=0;
        for (const FLDPassiveEffectRef& Ref : Louder)
        {
            LouderBp+=Ref.Effect.RatioBp;
            LouderCm=FMath::Max(LouderCm,double(Ref.Effect.RadiusCm.Numerator)/double(FMath::Max<int64>(Ref.Effect.RadiusCm.Denominator,1)));
        }
        if (LouderBp>0 && LouderCm>0)
        {
            const FLDCombatHit Blast=SettleHit(Applier,Primary,ReactionId,LDCombatElements::ScaledP2(Main.BaseP2,LouderBp));
            // The creations it reaches see the triggering release, so that release's own creations stay out of reach.
            FLDCombatHit OnCreations=Blast;
            OnCreations.EffectId=Applier.EffectId;
            TArray<FLDCombatBodyRef> Around;
            if (!CollectAreaTargets(Foot,LouderCm,TriggerBody,Applier.SourceEntity,Around,Error)
                || !HitBagsInCircle(Foot,LouderCm,OnCreations,NowMs,Error)) { return false; }
            for (const FLDCombatBodyRef& Ref : Around)
            {
                if (Ref==Primary) { continue; }
                FLDCombatHit Splash=Blast;
                Splash.HitId=FGuid::NewGuid();
                Splash.Target=Ref;
                PendingHits.Add(MoveTemp(Splash));
                ++Struck;
            }
        }
    }
    // The splash: the other enemies of the trigger around the primary (conduct: the wet ones, each consuming its own wet).
    if (Rule.SplashRadiusCm>0 && Rule.SplashRatioBp>0)
    {
        TArray<FLDCombatBodyRef> Around;
        if (!CollectAreaTargets(Foot,Rule.SplashRadiusCm,FindBody(Applier.SourceBody),Applier.SourceEntity,Around,Error))
        { Error=FString(LDCombatElements::ReactionName(Reaction))+TEXT(": ")+Error; return false; }
        for (const FLDCombatBodyRef& Ref : Around)
        {
            if (Ref==Primary) { continue; }
            FLDBodyCombatState* Other=FindBody(Ref);
            if (!Other || Other->bPendingDeath) { continue; }
            FLDCombatHit Splash=SettleHit(Applier,Ref,ReactionId,LDCombatElements::ScaledP2(R,Rule.SplashRatioBp));
            Splash.ReactionKind=Reaction;
            if (Rule.bSplashWetOnly)
            {
                if (ElementOfBody(*Other,NowMs)!=ELDCombatElement::Water) { continue; }
                const FGuid OtherSetter=Other->ElementMark.Applier.CreditOwner;
                bool bKeep=false;
                if (!Keeps(Other->ElementMark.Applier.SourceBody,Other->ElementMark.Applier.Source,bKeep)) { return false; }
                if (!bKeep) { ClearMark(*Other); }
                Splash.ReactionConsumed=ELDCombatElement::Water;
                Splash.ReactionSetter=OtherSetter;
                if (OtherSetter.IsValid()) { Splash.ReactionAssistSetters.Add(OtherSetter); }
            }
            PendingHits.Add(MoveTemp(Splash));
            ++Struck;
        }
    }
    // What the reaction leaves on the primary: fog, a shatter, a stronger rot or new fire. Each is the trigger's own application (the held element is gone, so none of them reacts again).
    TOptional<FLDCombatFog> NewFog;
    switch (Reaction)
    {
    case ELDCombatReaction::Fog:
    {
        Fogs.RemoveAll([&Applier](const FLDCombatFog& Fog) { return Fog.Owner.SourceEntity==Applier.SourceEntity; });
        FLDCombatFog& Fog=Fogs.AddDefaulted_GetRef();
        Fog.EffectId=ReactionId;
        Fog.Owner=Applier;
        Fog.CentreCm=Foot;
        Fog.RadiusCm=Terms.FogRadiusCm;
        Fog.StartMs=NowMs;
        // Its 0 s pulse lands below, inside this batch; the next one follows an interval later.
        if (!LDMatchLifecycle::AddDurationMs(NowMs,Terms.FogIntervalMs,Fog.NextPulseMs,Error)
            || !LDMatchLifecycle::AddDurationMs(NowMs,Terms.FogMs,Fog.EndMs,Error)) { return false; }
        NewFog=Fog;
        break;
    }
    case ELDCombatReaction::Shatter:
        Target.ShatterBp=Terms.ShatterSkillDamageBp;
        if (!LDMatchLifecycle::AddDurationMs(NowMs,Terms.ShatterMs,Target.ShatterUntilMs,Error)) { return false; }
        break;
    case ELDCombatReaction::Ferment:
    {
        FLDElementExtras Strong;
        Strong.RotCutBp=Terms.FermentHealCutBp;
        Strong.RotMs=Terms.FermentRotMs;
        // The ferment's own strong rot takes the body's one mark: a wet that element_keep held would otherwise react again
        // (and be dropped by the reaction lock just set), so the product lands in its place. A kept rot stays and takes the
        // same-rot refresh, keeping its tick schedule.
        if (Target.ElementMark.Kind==ELDCombatElement::Water) { ClearMark(Target); }
        if (!ApplyElement(Target,ELDCombatElement::Rot,Applier,0,HitId,NowMs,Error,Strong)) { return false; }
        break;
    }
    case ELDCombatReaction::Methane:
        // The reaction's own fire lands directly: a rot kept by element_keep would otherwise react again (and be dropped by
        // the reaction lock just set).
        if (!LDCombatKeywords::ApplyBurn(Target.Burn,Layer,Terms.MethaneBurnStacks,NowMs,Keywords))
        { Error=TEXT("A methane burn could not be applied with the approved burn terms."); return false; }
        break;
    default: break;
    }
    // The incoming element also lands on the ground under the primary (before the reaction leaves its own state there).
    if (!ConvertGroundAt(Foot,Kind,Applier,NowMs,Error)) { return false; }
    // The ground state the reaction leaves at the primary's foot.
    if (Rule.Ground!=ELDGroundStateKind::None && !SpawnGround(Rule.Ground,Applier,Foot,NowMs,Error)) { return false; }
    FLDCombatReactionFact Fact;
    Fact.Kind=Reaction;
    Fact.Consumed=Held;
    Fact.TriggerBody=Applier.SourceBody;
    Fact.TriggerEntity=Applier.SourceEntity;
    Fact.TriggerSource=Applier.Source;
    Fact.TriggerEffectId=Applier.EffectId;
    Fact.Primary=Primary;
    Fact.HitId=HitId;
    Fact.AtMs=NowMs;
    Fact.CastLedger=Applier.CastLedger;
    OnReactionCompleted(Fact);
    // Spec §6.5: the reaction is one step of the chain it resolved in.
    ChainStep(Applier.SourceEntity,LDChain::ReactionStep(LDCombatElements::ReactionName(Reaction)),NowMs);
    // The trigger's cards on this reaction (Y04, Y05, K25).
    if (!OnCardReaction(Fact,NowMs,Error)) { return false; }
    UE_LOG(LogLDCombat,Log,TEXT("LD_REACTION t=%lld kind=%s held=%s incoming=%s trigger=%s via=%s primary=%s struck=%d r=%s fire_settles=%d ground=%s"),
        NowMs,LDCombatElements::ReactionName(Reaction),LDCombatElements::ElementName(Held),LDCombatElements::ElementName(Kind),
        *LDLog::Id(Applier.SourceEntity),*LDLog::Source(Applier.Source),*LDLog::Id(Target.Victim.EntityId),Struck,*LDLog::P2(R),
        FireShares.Num(),LDCombatElements::GroundName(Rule.Ground));
    // Spec §11.1/§18.1: a new fog's 0 s wet lands before the batch that made it continues (a later element of the same hit
    // already finds its centre body wet), and later bodies of this boundary read the bodies it wetted.
    return !NewFog.IsSet() || PulseFog(NewFog.GetValue(),NowMs,Error);
}

bool ALDCombatDirector::StrikeShock(const FLDBodyCombatState& Holder, const FLDElementApplier& Applier, const FVector& Foot,
    int64 NowMs, FString& Error)
{
    using namespace LDCombatElementsDirectorDetail;
    FLDElementTerms Terms;
    if (!ElementTerms(Terms,Error)) { return false; }
    const int64 Strike=LDCombatElements::ScaledP2(LDCombatElements::ReactionDamageP2(Applier,Terms),
        Terms.ShockRatioBp);
    const FGuid StrikeId=FGuid::NewGuid();
    const FLDCombatBodyRef Self{Holder.Victim,Holder.Identity};
    PendingHits.Add(SettleHit(Applier,Self,StrikeId,Strike));
    TArray<FLDCombatBodyRef> Around;
    if (!CollectAreaTargets(Foot,Terms.ShockSplashRadiusCm,FindBody(Applier.SourceBody),Applier.SourceEntity,Around,Error))
    { Error=TEXT("Shock: ")+Error; return false; }
    int32 Splashed=0;
    for (const FLDCombatBodyRef& Ref : Around)
    {
        if (Ref==Self) { continue; }
        PendingHits.Add(SettleHit(Applier,Ref,StrikeId,Strike));
        ++Splashed;
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_SHOCK t=%lld holder=%s applier=%s strike=%s splashed=%d"),NowMs,*LDLog::Id(Holder.Victim.EntityId),
        *LDLog::Id(Applier.SourceEntity),*LDLog::P2(Strike),Splashed);
    return true;
}

bool ALDCombatDirector::CountShock(FLDBodyCombatState& Target, const FVector& TargetFoot, int64 NowMs, FString& Error)
{
    if (Target.bPendingDeath) { return true; }
    FLDElementTerms Terms;
    if (!ElementTerms(Terms,Error)) { return false; }
    if (!LDCombatElements::CountShockHit(Target.ElementMark,Terms.ShockEveryNth,NowMs)) { return true; }
    MarkViewChanged(Target.Victim.EntityId);
    return StrikeShock(Target,Target.ElementMark.Applier,TargetFoot,NowMs,Error);
}

bool ALDCombatDirector::PulseFog(const FLDCombatFog& Fog, int64 NowMs, FString& Error)
{
    TArray<FLDCombatBodyRef> Inside;
    if (!CollectAreaTargets(Fog.CentreCm,Fog.RadiusCm,FindBody(Fog.Owner.SourceBody),Fog.Owner.SourceEntity,Inside,Error))
    { Error=TEXT("Fog: ")+Error; return false; }
    for (const FLDCombatBodyRef& Ref : Inside)
    {
        FLDBodyCombatState* Body=FindBody(Ref);
        if (!Body || Body->bPendingDeath || ElementOfBody(*Body,NowMs)!=ELDCombatElement::None) { continue; }
        if (!ApplyElement(*Body,ELDCombatElement::Water,Fog.Owner,0,Fog.EffectId,NowMs,Error)) { return false; }
    }
    return true;
}

void ALDCombatDirector::OnReactionCompleted(const FLDCombatReactionFact& Fact)
{
    ReactionFacts.Add(Fact);
    const FLDCombatEntityRecord* Trigger=FindRecord(Fact.TriggerEntity);
    const FLDBodyCombatState* Primary=FindBody(Fact.Primary);
    if(Trigger&&Trigger->Kind==ELDVictimKind::Contender&&Primary&&!Primary->IsolationGroup.IsValid())
    {
        ++ReportCounters.FindOrAdd(Fact.TriggerEntity).Reactions;
    }
}

bool ALDCombatDirector::NotifyReactionAssists(const FLDCombatHit& Hit, FString& Error)
{
    ALDGameMode* Mode=Core();
    const FGuid& Trigger=Hit.CreditOwner;
    const FLDCombatEntityRecord* TriggerRecord=Trigger.IsValid() ? FindRecord(Trigger) : nullptr;
    if (!Mode || Hit.ReactionKind==ELDCombatReaction::None || Hit.ReactionConsumed==ELDCombatElement::None
        || !TriggerRecord || TriggerRecord->Kind!=ELDVictimKind::Contender) { Error.Reset(); return true; }
    for (const FGuid& Setter : Hit.ReactionAssistSetters)
    {
        const FLDCombatEntityRecord* SetterRecord=Setter.IsValid() ? FindRecord(Setter) : nullptr;
        if (!SetterRecord || SetterRecord->Kind!=ELDVictimKind::Contender || Setter==Trigger || Setter==Hit.Target.Victim.EntityId
            || ReactionAssists.ContainsByPredicate([&Hit,&Setter](const FReactionAssistSent& Sent)
            { return Sent.ReactionId==Hit.EffectId && Sent.Setter==Setter; })) { continue; }
        FLDReactionAssistView View;
        View.Match=Mode->GetMatchContext().Generation;
        View.Trigger=Trigger;
        View.Consumed=uint8(Hit.ReactionConsumed);
        View.Reaction=uint8(Hit.ReactionKind);
        View.AtMs=Mode->GetAuthorityNowMs();
        FLDReactionAssistView Sent;
        // Unsent (the setter does not see the consumed body now): a later struck body of the same reaction may still tell it.
        const ELDReactionAssistDelivery Result=Mode->SendReactionAssist(Setter,Hit.Target,Hit.SourceBody,View,Sent,Error);
        if (Result==ELDReactionAssistDelivery::AuthorityFault) { Error=TEXT("Reaction prompt sight: ")+Error; return false; }
        if (Result!=ELDReactionAssistDelivery::Sent) { continue; }
        ReactionAssists.Add({Hit.EffectId,Setter,Sent});
        UE_LOG(LogLDCombat,Log,TEXT("LD_REACTION_ASSIST setter=%s trigger=%s named=%d kind=%s target=%s"),*LDLog::Id(Setter),
            *LDLog::Id(Trigger),Sent.Trigger.IsValid(),LDCombatElements::ReactionName(Hit.ReactionKind),*LDLog::Id(Hit.Target.Victim.EntityId));
    }
    Error.Reset();
    return true;
}

bool ALDCombatDirector::StartChain(const FLDCombatHit& Payload, const FLDCombatBodyRef& First, const FVector& FirstFoot,
    const FLDDemoEffectDefinition& Bounce, int64 NowMs, FString& Error)
{
    if (Bounce.Count<=0 || Bounce.IntervalMs<=0 || Bounce.RatioBp<=0 || Bounce.RatioBp>=10000)
    { Error=TEXT("A chain needs bounces, a positive interval and a kept share below one."); return false; }
    FLDCombatChain& Chain=Chains.AddDefaulted_GetRef();
    Chain.Payload=Payload;
    Chain.Struck.Add(First.Victim.EntityId);
    Chain.First=First;
    Chain.Last=First;
    Chain.LastFootCm=FirstFoot;
    Chain.Remaining=Bounce.Count;
    Chain.IntervalMs=Bounce.IntervalMs;
    Chain.RatioBp=Bounce.RatioBp;
    Chain.RadiusCm=LDCombatElementsDirectorDetail::Cm(Bounce.RadiusCm);
    return LDMatchLifecycle::AddDurationMs(NowMs,Bounce.IntervalMs,Chain.NextAtMs,Error);
}

int64 ALDCombatDirector::NextElementsDueMs(int64 NowMs) const
{
    int64 Due=MAX_int64;
    const auto Consider=[&Due,NowMs](int64 At) { if (At>NowMs && At<Due) { Due=At; } };
    for (const FLDCombatFog& Fog : Fogs) { Consider(Fog.NextPulseMs); Consider(Fog.EndMs); }
    for (const FLDCombatChain& Chain : Chains) { Consider(Chain.NextAtMs); }
    for (const auto& Pair : Bodies)
    {
        const FLDBodyCombatState& Body=Pair.Value;
        if (Body.bPendingDeath) { continue; }
        if (Body.ElementMark.Kind!=ELDCombatElement::None) { Consider(Body.ElementMark.ExpiresAtMs); }
        if (Body.ElementMark.Kind==ELDCombatElement::Rot) { Consider(Body.ElementMark.NextTickMs); }
        if (Body.ShatterUntilMs>0) { Consider(Body.ShatterUntilMs); }
        Consider(Body.ContagionReadyAtMs);
    }
    Consider(NextGroundDueMs(NowMs));
    return Due;
}

bool ALDCombatDirector::AdvanceElements(int64 NowMs, FString& Error)
{
    using namespace LDCombatElementsDirectorDetail;
    // Fog pulses: wet on every element-free enemy of the owner inside, at the start (inside the batch that made it) and
    // every interval until it ends.
    for (int32 Index=Fogs.Num()-1; Index>=0; --Index)
    {
        while (Fogs.IsValidIndex(Index) && Fogs[Index].NextPulseMs<=NowMs && Fogs[Index].NextPulseMs<Fogs[Index].EndMs)
        {
            FLDElementTerms Terms;
            if (!ElementTerms(Terms,Error)) { return false; }
            const FLDCombatFog Pulse=Fogs[Index];
            if (!LDMatchLifecycle::AddDurationMs(Pulse.NextPulseMs,Terms.FogIntervalMs,Fogs[Index].NextPulseMs,Error)) { return false; }
            if (!PulseFog(Pulse,NowMs,Error)) { return false; }
        }
        if (Fogs.IsValidIndex(Index) && Fogs[Index].EndMs<=NowMs) { Fogs.RemoveAt(Index); }
    }
    // chain_bounce: the nearest not yet struck enemy around the last struck body; with nobody else near (a duel) the bolt
    // bounces back to its first target.
    for (int32 Index=Chains.Num()-1; Index>=0; --Index)
    {
        FLDCombatChain& Chain=Chains[Index];
        while (Chain.Remaining>0 && Chain.NextAtMs<=NowMs)
        {
            ALDCharacter* LastActor=nullptr;
            if (const FLDBodyCombatState* Last=FindBody(Chain.Last,&LastActor); Last && LastActor && !Last->bPendingDeath)
            { Chain.LastFootCm=FootOf(*LastActor); }
            TArray<FLDCombatBodyRef> Around;
            if (!CollectAreaTargets(Chain.LastFootCm,Chain.RadiusCm,FindBody(Chain.Payload.SourceBody),Chain.Payload.SourceEntity,
                Around,Error)) { Error=TEXT("Chain: ")+Error; return false; }
            const FLDCombatBodyRef* Next=nullptr;
            FVector NextFoot=FVector::ZeroVector;
            double NextSquared=0;
            for (const FLDCombatBodyRef& Ref : Around)
            {
                ALDCharacter* Actor=nullptr;
                if (Chain.Struck.Contains(Ref.Victim.EntityId) || !FindBody(Ref,&Actor) || !Actor) { continue; }
                const FVector Foot=FootOf(*Actor);
                const double Squared=FVector::DistSquared2D(Chain.LastFootCm,Foot);
                if (!Next || Squared<NextSquared) { Next=&Ref; NextSquared=Squared; NextFoot=Foot; }
            }
            // The bolt also jumps to its owner's own bags, walls and armed traps, nearer than any enemy, and sets each off.
            FLDCombatBag* NextBag=nullptr;
            FLDCombatGroundEffect* NextTrap=nullptr;
            FVector NextBagAt=FVector::ZeroVector;
            const auto Nearer=[&](const FVector& At, double Reach)
            {
                const double Squared=FVector::DistSquared2D(Chain.LastFootCm,At);
                return Squared<=FMath::Square(Chain.RadiusCm+Reach) && ((!Next && !NextBag && !NextTrap) || Squared<NextSquared);
            };
            // Creations of another release of the owner (never the bolt's own release), in sight of the last struck point.
            const auto Reaches=[&](const FGuid& MadeBy, const FGuid& MadeIn, const FVector& At, bool& bReach)
            {
                bReach=false;
                if (!IsOwnCreationHit(Chain.Payload,MadeBy,MadeIn)) { return true; }
                return AreaSees(Chain.LastFootCm,At,bReach,Error);
            };
            for (FLDCombatBag& Bag : Bags)
            {
                // A wall is reached at the point of its line nearest the bolt, and set off like a bag.
                const FVector Near=BagNearest(Bag,Chain.LastFootCm);
                if (Bag.bEscort || Bag.bStake || Bag.HpP2<=0 || Chain.Struck.Contains(Bag.ObservedKey) || !Nearer(Near,Bag.BodyRadiusCm)) { continue; }
                bool bReach=false;
                if (!Reaches(Bag.Payload.SourceEntity,Bag.Payload.EffectId,Near,bReach)) { Error=TEXT("Chain: ")+Error; return false; }
                if (!bReach) { continue; }
                NextBag=&Bag; NextTrap=nullptr; NextSquared=FVector::DistSquared2D(Chain.LastFootCm,Near); NextBagAt=Near;
            }
            for (FLDCombatGroundEffect& Ground : GroundEffects)
            {
                if (!Ground.bTrap || Ground.bTriggered || Chain.Struck.Contains(Ground.ObservedKey) || !Nearer(Ground.CentreCm,Ground.InnerRadiusCm)) { continue; }
                bool bReach=false;
                if (!Reaches(Ground.Payload.SourceEntity,Ground.Payload.EffectId,Ground.CentreCm,bReach)) { Error=TEXT("Chain: ")+Error; return false; }
                if (!bReach) { continue; }
                NextTrap=&Ground; NextBag=nullptr; NextSquared=FVector::DistSquared2D(Chain.LastFootCm,Ground.CentreCm);
            }
            if (NextBag || NextTrap)
            {
                const FGuid Key=NextBag ? NextBag->ObservedKey : NextTrap->ObservedKey;
                // The bolt is seen jumping from its last point to the creation's record (a bag's carries on to its blast).
                CueCreation(NextBag ? NextBag->ObservedKey : NextTrap->ObservedKey.IsValid() ? NextTrap->ObservedKey : NextTrap->Payload.EffectId,
                    LDObservation::CueZapped,Chain.LastFootCm,NowMs);
                Chain.ScaleBp=Chain.ScaleBp*Chain.RatioBp/10000;
                // It goes on from where it struck: a bag's centre, the point of a wall it reached.
                if (NextBag) { NextBag->HpP2=0; Chain.LastFootCm=NextBagAt; }
                else
                {
                    NextTrap->bTriggered=true;
                    if (!LDMatchLifecycle::AddDurationMs(NowMs,NextTrap->FuseMs,NextTrap->ReadyAtMs,Error)) { return false; }
                    Chain.LastFootCm=NextTrap->CentreCm;
                }
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_CHAIN_CREATION t=%lld owner=%s bag=%d"),NowMs,*LDLog::Id(Chain.Payload.SourceEntity),NextBag ? 1 : 0);
                Chain.Struck.Add(Key);
                Chain.Last=FLDCombatBodyRef();
                --Chain.Remaining;
                if (Chain.Remaining>0 && !LDMatchLifecycle::AddDurationMs(Chain.NextAtMs,Chain.IntervalMs,Chain.NextAtMs,Error)) { return false; }
                continue;
            }
            FLDCombatBodyRef Back;
            if (!Next)
            {
                // The way back to the first target obeys what any hop does: within the radius of the last point, in its sight,
                // and never onto a protected body (CollectAreaTargets judged all three).
                ALDCharacter* FirstActor=nullptr;
                const FLDBodyCombatState* First=FindBody(Chain.First,&FirstActor);
                const bool bReachable=Around.ContainsByPredicate([&Chain](const FLDCombatBodyRef& Ref)
                    { return Ref.Victim.EntityId==Chain.First.Victim.EntityId; });
                if (!First || !FirstActor || First->bPendingDeath || !bReachable) { Chain.Remaining=0; break; }
                Back=Chain.First;
                Next=&Back;
                NextFoot=FootOf(*FirstActor);
            }
            Chain.ScaleBp=Chain.ScaleBp*Chain.RatioBp/10000;
            FLDCombatHit Hit=Chain.Payload;
            Hit.HitId=FGuid::NewGuid();
            Hit.Target=*Next;
            Hit.DeliveryScaleBp=Chain.ScaleBp;
            // A hop's push drives its body on from the point the bolt came from.
            if (Hit.KnockbackCm>0 && Hit.bKnockbackFromAnchor && !Hit.bKnockbackPull && FVector::DistSquared2D(Chain.LastFootCm,NextFoot)>1.)
            { Hit.KnockbackAnchorCm=Chain.LastFootCm; }
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_CHAIN_HOP t=%lld owner=%s from=%s to=%s at=%s back=%d"),NowMs,*LDLog::Id(Chain.Payload.SourceEntity),
                *Chain.LastFootCm.ToCompactString(),*LDLog::Id(Next->Victim.EntityId),*NextFoot.ToCompactString(),Next==&Back ? 1 : 0);
            // Presentation: the hop is drawn as a link between the two bodies in the payload's ink (any element, or none).
            if (ALDGameMode* HopMode=Core())
            { HopMode->ShowChainHop(Chain.Payload.SourceEntity,Chain.LastFootCm,NextFoot,PublicElementsOf(Chain.Payload)); }
            PendingHits.Add(MoveTemp(Hit));
            Chain.Struck.AddUnique(Next->Victim.EntityId);
            Chain.Last=*Next;
            Chain.LastFootCm=NextFoot;
            --Chain.Remaining;
            if (Chain.Remaining>0 && !LDMatchLifecycle::AddDurationMs(Chain.NextAtMs,Chain.IntervalMs,Chain.NextAtMs,Error)) { return false; }
        }
        if (Chain.Remaining<=0) { Chains.RemoveAt(Index); }
    }
    FLDElementTerms Terms;
    if (!ElementTerms(Terms,Error)) { return false; }
    TArray<TWeakObjectPtr<ALDCharacter>> BodyKeys;
    Bodies.GetKeys(BodyKeys);
    for (const TWeakObjectPtr<ALDCharacter>& Key : BodyKeys)
    {
        FLDBodyCombatState* BodyPtr=Bodies.Find(Key);
        if (!BodyPtr) { continue; }
        FLDBodyCombatState& Body=*BodyPtr;
        // Rot ticks due by now (through its end), credited to its latest applier at the applier's snapshot.
        FLDCombatElementMark& Mark=Body.ElementMark;
        while (!Body.bPendingDeath && Mark.Kind==ELDCombatElement::Rot && Mark.NextTickMs>0 && Mark.NextTickMs<=NowMs
            && Mark.NextTickMs<=Mark.ExpiresAtMs)
        {
            FLDCombatHit Tick=SettleHit(Mark.Applier,{Body.Victim,Body.Identity},FGuid::NewGuid(),
                LDCombatElements::RotTickP2(Mark.Applier,Terms));
            Tick.bPeriodic=true;
            Tick.bDotTick=true;
            if (Tick.BaseP2>0) { PendingHits.Add(MoveTemp(Tick)); }
            if (!LDMatchLifecycle::AddDurationMs(Mark.NextTickMs,Terms.RotTickMs,Mark.NextTickMs,Error)) { return false; }
        }
        // A lapsed mark ends (its slows end on the same deadline); a lapsed shatter is gone.
        if (Mark.Kind!=ELDCombatElement::None && Mark.ExpiresAtMs<=NowMs) { ClearMark(Body); }
        if (Body.ShatterUntilMs>0 && Body.ShatterUntilMs<=NowMs) { Body.ShatterBp=0; Body.ShatterUntilMs=0; }
    }
    return AdvanceContagion(NowMs,Error);
}

bool ALDCombatDirector::AdvanceContagion(int64 NowMs, FString& Error)
{
    const ILDLifeAuthority* Mode=Authority();
    if (!Mode || !Mode->HasDaily(ELDDailyModifier::Contagion)) { return true; }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("The contagion hotspot requires the approved Demo content."); return false; }
    const FLDDemoDailyParameters& Daily=Content->Get().Parameters.Daily;
    const double RadiusCm=LDCombatElementsDirectorDetail::Cm(Daily.ContagionRadiusCm);
    if (RadiusCm<=0. || Daily.ContagionCooldownMs<=0) { Error=TEXT("The contagion hotspot needs a positive radius and cooldown."); return false; }
    // Field contenders in entity order (camp members neither carry nor take a passed element): living, unsuspended, outside
    // the rest space and the respawn protection.
    // A carried element as its appliers' snapshots: one for a mark, one per source group of live burn layers for fire.
    struct FPassed { FLDElementApplier Applier; int32 Stacks=1; };
    struct FCarrier { FLDCombatBodyRef Ref; FVector Foot; ELDCombatElement Kind=ELDCombatElement::None; TArray<FPassed, TInlineAllocator<4>> Passed; };
    TArray<FCarrier> Field;
    for (auto& Pair : Bodies)
    {
        const FLDBodyCombatState& Body=Pair.Value;
        ALDCharacter* Actor=Pair.Key.Get();
        if (!Actor || Body.bPendingDeath || Body.bSuspended || Body.Victim.Kind!=ELDVictimKind::Contender
            || Mode->IsInRestSpace(Body.Victim.EntityId) || Mode->IsContenderProtected(Body.Victim.EntityId)) { continue; }
        FCarrier& Row=Field.AddDefaulted_GetRef();
        Row.Ref={Body.Victim,Body.Identity};
        Row.Foot=FootOf(*Actor);
        Row.Kind=ElementOfBody(Body,NowMs);
        // Each copy keeps its own applier's credit and snapshot, but no tie to the release that applied it. Burn layers with the
        // same source and snapshot pass as one group of stacks.
        if (Row.Kind==ELDCombatElement::Fire)
        {
            for (const FLDCombatBurnLayer& Layer : Body.Burn.Layers)
            {
                if (Layer.ExpiresAtMs<=NowMs) { continue; }
                FPassed* Group=Row.Passed.FindByPredicate([&Layer](const FPassed& P)
                {
                    return P.Applier.SourceEntity==Layer.SourceEntity && P.Applier.SourceBody==Layer.SourceBody
                        && P.Applier.CreditOwner==Layer.CreditOwner && P.Applier.Source==Layer.Source
                        && P.Applier.Level==Layer.Level && P.Applier.SourceAPP2==Layer.SourceAPP2
                        && P.Applier.SkillRowP2==Layer.SkillRowP2;
                });
                if (Group) { ++Group->Stacks; continue; }
                FPassed& Added=Row.Passed.AddDefaulted_GetRef();
                Added.Applier.SourceEntity=Layer.SourceEntity;
                Added.Applier.SourceBody=Layer.SourceBody;
                Added.Applier.CreditOwner=Layer.CreditOwner;
                Added.Applier.Source=Layer.Source;
                Added.Applier.Level=Layer.Level;
                Added.Applier.SourceAPP2=Layer.SourceAPP2;
                Added.Applier.SkillRowP2=Layer.SkillRowP2;
            }
            if (Row.Passed.IsEmpty()) { Row.Kind=ELDCombatElement::None; }
        }
        else if (Row.Kind!=ELDCombatElement::None)
        {
            FPassed& Added=Row.Passed.AddDefaulted_GetRef();
            Added.Applier=Body.ElementMark.Applier;
            Added.Applier.EffectId.Invalidate();
            Added.Applier.CastLedger.Reset();
        }
    }
    Field.Sort([](const FCarrier& A, const FCarrier& B) { return A.Ref.Victim.EntityId<B.Ref.Victim.EntityId; });
    // Carriers pass what they held before this pass (a body that takes one now passes it on at a later step); a body takes
    // at most one per cooldown, never its own element back (the applier), nor one it already holds.
    for (const FCarrier& Carrier : Field)
    {
        if (Carrier.Kind==ELDCombatElement::None) { continue; }
        for (const FCarrier& Receiver : Field)
        {
            if (Receiver.Ref.Victim.EntityId==Carrier.Ref.Victim.EntityId
                || FVector::DistSquared2D(Carrier.Foot,Receiver.Foot)>FMath::Square(RadiusCm)) { continue; }
            FLDBodyCombatState* Target=FindBody(Receiver.Ref);
            if (!Target || Target->bPendingDeath || NowMs<Target->ContagionReadyAtMs || IsIsolated(Carrier.Ref.Victim.EntityId,*Target)
                || ElementOfBody(*Target,NowMs)==Carrier.Kind) { continue; }
            // A group never returns to its own applier. The first group applied settles any reaction; later groups only
            // stack onto the element it left (one cooldown per pass).
            bool bAnyApplied=false;
            for (const FPassed& Group : Carrier.Passed)
            {
                if (Group.Applier.SourceEntity==Receiver.Ref.Victim.EntityId) { continue; }
                if (bAnyApplied && (Target->bPendingDeath || ElementOfBody(*Target,NowMs)!=Carrier.Kind)) { break; }
                if (!ApplyElement(*Target,Carrier.Kind,Group.Applier,Group.Stacks,FGuid::NewGuid(),NowMs,Error)) { return false; }
                if (!bElementApplied) { break; }
                bAnyApplied=true;
            }
            if (!bAnyApplied) { continue; }
            if (!LDMatchLifecycle::AddDurationMs(NowMs,Daily.ContagionCooldownMs,Target->ContagionReadyAtMs,Error)) { return false; }
            UE_LOG(LogLDCombat,Log,TEXT("LD_DAILY_CONTAGION t=%lld from=%s to=%s element=%s"),NowMs,*LDLog::Id(Carrier.Ref.Victim.EntityId),
                *LDLog::Id(Receiver.Ref.Victim.EntityId),LDCombatElements::ElementName(Carrier.Kind));
        }
    }
    return true;
}

void ALDCombatDirector::AppendElementStatuses(const FLDBodyCombatState& Body, int64 NowMs, TArray<FLDObservedStatus>& Out) const
{
    if (LDCombatElements::MarkActive(Body.ElementMark,NowMs))
    {
        ELDDemoStatusId Id=ELDDemoStatusId::Wet;
        switch (Body.ElementMark.Kind)
        {
        case ELDCombatElement::Shock: Id=ELDDemoStatusId::Electrified; break;
        case ELDCombatElement::Chill: Id=ELDDemoStatusId::Chilled; break;
        case ELDCombatElement::Rot: Id=ELDDemoStatusId::Rotten; break;
        default: break;
        }
        Out.Add({uint8(Id),1,Body.ElementMark.ExpiresAtMs});
    }
}
