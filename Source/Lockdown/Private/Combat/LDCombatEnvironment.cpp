#include "Combat/LDCombatDirector.h"
#include "Core/LDLog.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Framework/LDLifeAuthority.h"
#include "Combat/LDCombatElements.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Engine/World.h"
#include "World/LDBreakableProp.h"

// Environmental damage (the final showdown's street closure) and the body health read its settlement uses; P4-D street props.

bool ALDCombatDirector::ApplyEnvironmentDamage(const FLDCombatBodyRef& Ref, int64 AmountP2, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    ILDLifeAuthority* Mode=Authority();
    ALDCharacter* Actor=nullptr;
    FLDBodyCombatState* Body=FindBody(Ref,&Actor);
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::Effects)!=ELDCommitReject::None || AmountP2<0)
    {
        Error=TEXT("Environmental damage needs a non-negative amount and the current Effects permit.");
        return false;
    }
    // A body already gone or locked dead takes nothing more.
    if (!Body || !Actor || Body->bPendingDeath || AmountP2==0) { Error.Reset(); return true; }
#if WITH_DEV_AUTOMATION_TESTS
    if (Ref.Victim.Kind==ELDVictimKind::Contender && Mode->IsDevInvulnerable(Ref.Victim.EntityId))
    { Error.Reset(); return true; }
#endif
    const int64 Before=Body->Resources.HpP2;
    Body->Resources.HpP2=Body->HealthAfterHit(Before-FMath::Min(AmountP2,Before));
    Body->LastDummyHitP2=Body->bInfiniteDummyHealth ? AmountP2 : 0;
    ++Body->Resources.Revision;
    const FGuid HitId=FGuid::NewGuid();
    Body->Cues.LastHitAtMs=Mode->GetAuthorityNowMs();
    Body->Cues.LastHitId=HitId;
    Body->Cues.LastHitLook=0;
    Body->Cues.LastHitFlags=0;
    MarkViewChanged(Ref.Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_ENVIRONMENT_DAMAGE t=%lld victim=%s life=%u dmg=%s hp=%s->%s"),Mode->GetAuthorityNowMs(),
        *LDLog::Id(Ref.Victim.EntityId),Ref.Victim.Life,*LDLog::P2(AmountP2),*LDLog::P2(Before),*LDLog::P2(Body->Resources.HpP2));
    if (Body->Resources.HpP2>0) { Error.Reset(); return true; }
    // An unowned environmental death: the normal life commit, no credit, no assist, no reward.
    FLDCombatHit Hit;
    Hit.HitId=HitId;
    Hit.EffectId=Hit.HitId;
    Hit.Target=Ref;
    return LockDeath(*Actor,*Body,Hit,Error);
}

bool ALDCombatDirector::ReadBodyHealth(const FLDCombatBodyRef& Ref, int64& OutHpP2, int64& OutMaxHpP2) const
{
    const FLDBodyCombatState* Body=FindBody(Ref);
    if (!Body) { return false; }
    OutHpP2=Body->Resources.HpP2;
    OutMaxHpP2=Body->Resources.MaxHpP2;
    return true;
}

namespace LDCombatPropDetail
{
    double PropCm(const FLDDemoRational& Value)
    { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }

    // A street prop's elements carry the level-1 snapshot of nobody's stats and no source entity (no ground quota, turf or
    // self-immunity of anyone); only their credit is the contender who broke it (ALDBreakableProp::Breaker), so a kill by its
    // overload, puddle or ice pays and recaps him. Invalid: unowned.
    FLDElementApplier PropApplier(const FGuid& Credit)
    {
        FLDElementApplier Applier;
        Applier.Level=1;
        Applier.CreditOwner=Credit;
        return Applier;
    }
}

bool ALDCombatDirector::IsPropGround(const FLDGroundState& Ground) const
{
    return PropGroundSerials.Contains(Ground.CreatedSerial);
}

bool ALDCombatDirector::ApplyPropElement(FLDBodyCombatState& Body, ELDCombatElement Kind, int32 FireStacks, const FGuid& Credit, int64 NowMs,
    FString& Error)
{
    if (Body.bPendingDeath) { return true; }
    // A freeze roots (a hard control): a prop's water never starts one.
    if (LDCombatElements::ReactionOf(ElementOfBody(Body,NowMs),Kind)==ELDCombatReaction::Freeze) { return true; }
    return ApplyElement(Body,Kind,LDCombatPropDetail::PropApplier(Credit),FireStacks,FGuid::NewGuid(),NowMs,Error);
}

bool ALDCombatDirector::BurstPropOverload(const FVector& FootCm, const FGuid& Credit, int64 NowMs, FString& Error)
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("A street prop's overload requires the approved Demo content."); return false; }
    const FLDDemoPropParameters& Terms=Content->Get().Parameters.Props;
    TArray<FLDCombatBodyRef> Reached;
    if (!CollectAreaTargets(FootCm,LDCombatPropDetail::PropCm(Terms.OverloadRadiusCm),nullptr,FGuid(),Reached,Error))
    { Error=TEXT("Prop overload: ")+Error; return false; }
    // 麻 then 烫, the overload's breach on every body it reaches: on a body without an element, an already shocked one or a
    // burning one the shock and the fire react as the standard overload (its strike and armour break). A held wet, chill or
    // rot would take the shock first (conduct, shatter, corrode) and leave the fire nothing to overload, so the blast's shock
    // replaces that mark unreacted and the authoritative overload still settles.
    for (const FLDCombatBodyRef& Ref : Reached)
    {
        if (FLDBodyCombatState* Body=FindBody(Ref); Body && !Body->bPendingDeath)
        {
            const ELDCombatElement Held=ElementOfBody(*Body,NowMs);
            if (Held!=ELDCombatElement::None && Held!=ELDCombatElement::Shock && Held!=ELDCombatElement::Fire) { ClearMark(*Body); }
            if (!ApplyPropElement(*Body,ELDCombatElement::Shock,0,Credit,NowMs,Error)) { return false; }
            if (!Body->bPendingDeath && !ApplyPropElement(*Body,ELDCombatElement::Fire,int32(Terms.OverloadBurnStacks),Credit,NowMs,Error)) { return false; }
        }
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_PROP_OVERLOAD t=%lld at=%s bodies=%d credit=%s"),NowMs,*FootCm.ToString(),Reached.Num(),*LDLog::Id(Credit));
    return true;
}

bool ALDCombatDirector::SettlePropBreak(ALDBreakableProp& Prop, bool bForced, int64 NowMs, FString& Error)
{
    using namespace LDCombatPropDetail;
    PropSeen.Add(&Prop,Prop.BreakSerial());
    const ELDPropTactic Tactic=Prop.Tactic();
    ALDGameMode* Mode=Core();
    const FLDDemoContentSnapshot* Content=Catalog();
    // Pure debris: an ordinary prop, one inside the clearance gate, or a break outside a running field.
    if (Tactic==ELDPropTactic::None || !Mode || !Content || !Mode->IsFieldRunning() || !Prop.IsTacticalHere()) { return true; }
    const FLDDemoContentParameters& Parameters=Content->Get().Parameters;
    const FLDDemoPropParameters& Terms=Parameters.Props;
    const FVector Foot=Prop.FootCm();
    const uint32 Match=Mode->GetMatchContext().Generation;
    const FGuid Credit=Prop.Breaker();
    const auto LayGround=[&](ELDGroundStateKind Kind, double RadiusCm, int64 LifeMs)
    {
        if (!SpawnGround(Kind,PropApplier(Credit),Foot,NowMs,Error,RadiusCm,LifeMs)) { return false; }
        // SpawnGround appends the new state last.
        if (!GroundStates.IsEmpty()) { PropGroundSerials.Add(GroundStates.Last().CreatedSerial); }
        return true;
    };
    UE_LOG(LogLDCombat,Log,TEXT("LD_PROP_TACTIC t=%lld prop=%s tactic=%u forced=%d at=%s credit=%s"),NowMs,*Prop.GetName(),uint32(Tactic),
        bForced ? 1 : 0,*Foot.ToString(),*LDLog::Id(Credit));
    switch (Tactic)
    {
    case ELDPropTactic::Hydrant:
    {
        TArray<FLDCombatBodyRef> Reached;
        if (!CollectAreaTargets(Foot,PropCm(Terms.HydrantWetRadiusCm),nullptr,FGuid(),Reached,Error))
        { Error=TEXT("Prop hydrant: ")+Error; return false; }
        for (const FLDCombatBodyRef& Ref : Reached)
        {
            if (FLDBodyCombatState* Body=FindBody(Ref); Body && !ApplyPropElement(*Body,ELDCombatElement::Water,0,Credit,NowMs,Error)) { return false; }
        }
        // The standard water ground at its standard radius, for the prop's own life.
        return LayGround(ELDGroundStateKind::Puddle,0.,Terms.HydrantPuddleMs);
    }
    case ELDPropTactic::Overload:
        if (bForced) { return BurstPropOverload(Foot,Credit,NowMs,Error); }
        PropFuses.Add({&Prop,Prop.BreakSerial(),Match,Foot,NowMs+Terms.OverloadFuseMs,Credit});
        return true;
    case ELDPropTactic::Cooler:
    {
        if (!LayGround(ELDGroundStateKind::Ice,PropCm(Terms.CoolerIceRadiusCm),Terms.CoolerIceMs)) { return false; }
        PropOrbs.Add({&Prop,Prop.BreakSerial(),Match,Foot,NowMs+Parameters.CampClearOrbMs});
        Prop.ShowOrb(double(Parameters.CampClearOrbMs)/1000.,float(PropCm(Parameters.CampClearOrbRadiusCm)));
        return true;
    }
    default: return true;
    }
}

bool ALDCombatDirector::AdvanceProps(int64 NowMs, FString& Error)
{
    using namespace LDCombatPropDetail;
    ALDGameMode* Mode=Core();
    UWorld* World=GetWorld();
    const ULDBreakablePropSet* Set=World ? World->GetSubsystem<ULDBreakablePropSet>() : nullptr;
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Mode || !Set || !Content) { return true; }
    const uint32 Match=Mode->GetMatchContext().Generation;
    // Nothing a prop left outlives its field: a rest, the final's entry or a new match drops the bursts and orbs still waiting.
    const bool bField=Mode->IsFieldRunning();
    PropFuses.RemoveAll([bField,Match](const FLDPropFuse& Fuse)
    { return !bField || Fuse.Match!=Match || !Fuse.Prop.IsValid() || Fuse.Prop->BreakSerial()!=Fuse.Serial; });
    for (int32 Index=PropOrbs.Num()-1; Index>=0; --Index)
    {
        const FLDPropOrb& Orb=PropOrbs[Index];
        ALDBreakableProp* Prop=Orb.Prop.Get();
        if (bField && Orb.Match==Match && Prop && Prop->BreakSerial()==Orb.Serial && NowMs<Orb.ExpiresAtMs) { continue; }
        if (Prop && Prop->BreakSerial()==Orb.Serial) { Prop->TakeOrb(); }
        PropOrbs.RemoveAt(Index);
    }
    // New breaks since the last step (a forced one was settled where it broke).
    for (const TWeakObjectPtr<ALDBreakableProp>& Weak : Set->Get())
    {
        ALDBreakableProp* Prop=Weak.Get();
        if (!Prop) { continue; }
        const uint32* Seen=PropSeen.Find(Weak);
        if (!Seen) { PropSeen.Add(Weak,Prop->BreakSerial()); continue; }
        if (*Seen==Prop->BreakSerial()) { continue; }
        if (!Prop->IsBroken()) { PropSeen.Add(Weak,Prop->BreakSerial()); continue; }
        if (!SettlePropBreak(*Prop,Prop->TakeForcedBreak(),NowMs,Error)) { return false; }
    }
    // Vehicle bursts whose warning ran out.
    TArray<FLDPropFuse> Due;
    PropFuses.RemoveAll([NowMs,&Due](const FLDPropFuse& Fuse)
    {
        if (Fuse.DueMs>NowMs) { return false; }
        Due.Add(Fuse);
        return true;
    });
    for (const FLDPropFuse& Fuse : Due)
    {
        if (!BurstPropOverload(Fuse.FootCm,Fuse.Credit,NowMs,Error)) { return false; }
    }
    // The cooler's momentum orb: the nearest living field contender within the recovery orb's pickup radius whose bar is not
    // full takes it.
    const double PickupCm=PropCm(Content->Get().Parameters.CampClearOrbRadiusCm);
    const int64 MaxMomentumP2=Content->Get().Parameters.Momentum.MaxP2;
    for (int32 Index=PropOrbs.Num()-1; Index>=0; --Index)
    {
        const FLDPropOrb Orb=PropOrbs[Index];
        FLDBodyCombatState* Taker=nullptr;
        double TakerCm=0.;
        for (auto& Pair : Bodies)
        {
            const ALDCharacter* Actor=Pair.Key.Get();
            FLDBodyCombatState& Candidate=Pair.Value;
            if (!Actor || Candidate.bPendingDeath || Candidate.bSuspended || Candidate.Victim.Kind!=ELDVictimKind::Contender
                || Mode->IsInRestSpace(Candidate.Victim.EntityId) || Candidate.Resources.MomentumP2>=MaxMomentumP2) { continue; }
            const double Cm=FVector::Dist2D(FootOf(*Actor),Orb.FootCm);
            if (Cm>PickupCm) { continue; }
            if (!Taker || Cm<TakerCm || (Cm==TakerCm && Candidate.Victim.EntityId<Taker->Victim.EntityId))
            {
                Taker=&Candidate;
                TakerCm=Cm;
            }
        }
        if (!Taker) { continue; }
        const int64 Gained=GrantMomentum(*Taker,Content->Get().Parameters.Props.CoolerOrbMomentumP2,ELDMomentumBook::Other);
        UE_LOG(LogLDCombat,Log,TEXT("LD_PROP_ORB_CLAIM t=%lld contender=%s momentum=%s"),NowMs,*LDLog::Id(Taker->Victim.EntityId),
            *LDLog::P2(Gained));
        if (ALDBreakableProp* Prop=Orb.Prop.Get(); Prop && Prop->BreakSerial()==Orb.Serial) { Prop->TakeOrb(); }
        PropOrbs.RemoveAt(Index);
    }
    // The prop ground marks of ground states gone.
    if (PropGroundSerials.Num()>16)
    {
        TSet<uint64> Live;
        for (const FLDGroundState& Ground : GroundStates) { if (PropGroundSerials.Contains(Ground.CreatedSerial)) { Live.Add(Ground.CreatedSerial); } }
        PropGroundSerials=MoveTemp(Live);
    }
    return true;
}

int64 ALDCombatDirector::NextPropDueMs(int64 NowMs) const
{
    int64 Due=MAX_int64;
    for (const FLDPropFuse& Fuse : PropFuses) { if (Fuse.DueMs>NowMs && Fuse.DueMs<Due) { Due=Fuse.DueMs; } }
    for (const FLDPropOrb& Orb : PropOrbs) { if (Orb.ExpiresAtMs>NowMs && Orb.ExpiresAtMs<Due) { Due=Orb.ExpiresAtMs; } }
    return Due;
}

bool ALDCombatDirector::PushIntoProp(FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatKnockbackImpact& Impact, AActor* Blocker,
    const FVector& Direction, double RemainingCm, int64 NowMs, bool& bOutThrough, FString& Error)
{
    bOutThrough=false;
    ALDBreakableProp* Prop=Cast<ALDBreakableProp>(Blocker);
    if (!Prop || Prop->IsBroken()) { return true; }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("A push into a street prop requires the approved Demo content."); return false; }
    const FGuid PushCredit=Impact.Push ? Impact.Push->CreditOwner : FGuid();
    const auto SettleForced=[&]()
    {
        return !Prop->IsBroken() || SettlePropBreak(*Prop,Prop->TakeForcedBreak(),NowMs,Error);
    };
    UE_LOG(LogLDCombat,Log,TEXT("LD_PROP_PUSH t=%lld body=%s prop=%s hits_to_break=%d left_cm=%.0f"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        *Prop->GetName(),Prop->HitsToBreak,RemainingCm);
    if (FMath::Clamp(Prop->HitsToBreak,1,3)>1)
    {
        // A sturdy prop holds like a wall (the caller pins the body on it) and loses one hit; its last hit breaks it outright.
        if (Prop->HitsRemaining()<=1) { Prop->BreakByForce(PushCredit); }
        else { Prop->AcceptDamage(Impact.EffectId.IsValid() ? Impact.EffectId : FGuid::NewGuid(),false,PushCredit); }
        return SettleForced();
    }
    // A fragile prop shatters, and the body flies on with PROP.PushThroughKeep of what the push had left, like a rebound. The
    // remainder is this push's own settled displacement: it goes on along the same heading without passing the displacement
    // resistance, the crowd chain or an enemy's ice a second time (they already shaped RemainingCm), and still stops at the next
    // real block and lands on legal ground like any push.
    Prop->BreakByForce(PushCredit);
    bOutThrough=true;
    if (!SettleForced()) { return false; }
    const double KeepCm=FMath::Max(RemainingCm,0.)*double(Content->Get().Parameters.Props.PushThroughKeepBp)/10000.;
    const FVector Way=FVector(Direction.X,Direction.Y,0.).GetSafeNormal();
    if (!Impact.Push || KeepCm<=10. || Way.IsNearlyZero() || Body.bPendingDeath) { return true; }
    auto* Movement=Cast<ULDCharacterMovementComponent>(Actor.GetCharacterMovement());
    if (!Movement) { Error=TEXT("A push through a street prop requires the Demo character movement."); return false; }
    const FLDCombatHit& Push=*Impact.Push;
    const double LeftShare=FMath::Clamp(double(Impact.EndMs-NowMs)/double(FMath::Max<int64>(Impact.EndMs-Impact.StartMs,1)),0.,1.);
    FLDCombatHit Hand=Push;
    Hand.HitId=FGuid::NewGuid();
    Hand.Target={Body.Victim,Body.Identity};
    Hand.KnockbackFlownCm=Impact.PriorFlownCm+Impact.PushCm*(1.-LeftShare);
    Hand.KnockbackMs=FMath::Max<int64>(1,int64(double(Push.KnockbackMs)*KeepCm/FMath::Max(Push.KnockbackCm,1.)));
    Hand.KnockbackCm=KeepCm;
    Hand.KnockbackSlideCm=0;
    Hand.bKnockbackPull=false;
    Hand.bKnockbackFromAnchor=true;
    Hand.KnockbackAnchorCm=FootOf(Actor)-Way*100.;
    // The knockback window covers the continuation as the push's own did (a knockback window has no diminishing returns).
    FLDControlApplication App;
    App.Kind=ELDControlKind::Knockback;
    App.EffectId=Hand.EffectId;
    App.SourceEntity=Hand.SourceEntity;
    App.SourceBody=Hand.SourceBody;
    App.Source=Hand.KnockbackSource;
    App.CreditOwner=Hand.CreditOwner;
    App.DurationMs=Hand.KnockbackMs;
    bool bApplied=false;
    if (!CommitControl(Body,App,NowMs,bApplied,Error)) { return false; }
    if (!bApplied) { return true; }
    Body.DashContact.Reset();
    Body.VoluntaryDash.Reset();
    FString MoveError;
    if (!Movement->StartDemoDash(Way,KeepCm,double(Hand.KnockbackMs)/1000.,MoveError,true))
    {
        UE_LOG(LogLDCombat,Warning,TEXT("LD_PROP_PUSH_THROUGH_REFUSED t=%lld body=%s error=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId),*MoveError);
        return true;
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_PROP_PUSH_THROUGH t=%lld body=%s left_cm=%.0f keep_cm=%.0f ms=%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        RemainingCm,KeepCm,Hand.KnockbackMs);
    return WatchKnockbackImpact(Actor,Body,Hand,Way,NowMs,Error);
}