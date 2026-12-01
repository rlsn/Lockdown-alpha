#include "Combat/LDCombatDirector.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDTacticalRules.h"
#include "Core/LDLog.h"
#include "Framework/LDLifeAuthority.h"
#include "Framework/LDMatchLifecycleTypes.h"

// Source inheritance and the re-routing cards (docs/systems/COMBAT_AND_GROWTH.md#改道与派生结算). Every carrier a release
// leaves behind (zone, fan, tether, bag, trap, link line, stored shield, tab) settles from the release's own payload
// (FLDCombatCastLedger::SourcePayload) through QueueDerived: once per release, trigger and body, never native, so a derived
// settle starts no further derived settle, rider, refund or momentum.

namespace LDCombatRouteDetail
{
    int64 Share(int64 Value, int64 Bp) { return Value<=0 || Bp<=0 ? 0 : Value/10000*Bp+Value%10000*Bp/10000; }
    double Cm(const FLDDemoRational& Value) { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }
    // blink_back: the dash to the creation and how far beside it the caster stops.
    constexpr int64 BlinkMs=150;
    constexpr double BlinkStandOffCm=90.;

    bool Crosses(const FVector& P, const FVector& Q, const FVector& A, const FVector& B)
    {
        const auto Side=[](const FVector& From, const FVector& To, const FVector& At)
        { return (To.X-From.X)*(At.Y-From.Y)-(To.Y-From.Y)*(At.X-From.X); };
        const double D1=Side(A,B,P), D2=Side(A,B,Q), D3=Side(P,Q,A), D4=Side(P,Q,B);
        // The step leaves one side and reaches the line or beyond (a foot sampled on the line counts on that step, not the
        // next); the line's ends count as on it.
        const bool bLeaves=(D1<0 && D2>=0) || (D1>0 && D2<=0);
        const bool bWithin=(D3<=0 && D4>=0) || (D3>=0 && D4<=0);
        return bLeaves && bWithin && !(D3==0 && D4==0);
    }
}

bool ALDCombatDirector::QueueDerived(const TSharedPtr<FLDCombatCastLedger>& Ledger, ELDDemoEffectOp Kind, const FLDCombatBodyRef& Target,
    int64 ScaleBp, const FVector& FromCm)
{
    using namespace LDCombatRouteDetail;
    if (!Ledger || !Ledger->SourcePayload || ScaleBp<=0 || !Target.Victim.EntityId.IsValid()
        || !Ledger->TakeDerived(uint16(Kind),Target.Victim.EntityId)) { return false; }
    FLDCombatHit Hit=*Ledger->SourcePayload;
    Hit.HitId=FGuid::NewGuid();
    Hit.Target=Target;
    Hit.bDerived=true;
    Hit.ChainDepth=uint8(FMath::Min<int32>(int32(Hit.ChainDepth)+1,255));
    // A share stays a delivery share; a scale above the whole payload (a stored shield's burst) multiplies the package.
    if (ScaleBp<=10000) { Hit.DeliveryScaleBp=Share(Hit.DeliveryScaleBp,ScaleBp); }
    else { Hit.PackageScaleBp=FMath::Min<int64>(Share(Hit.PackageScaleBp,ScaleBp),100000); }
    // The release's once-per-release terms stay with its own hits.
    Hit.TetherMs=0;
    Hit.bTallyDouble=false;
    if (Hit.KnockbackCm>0 && !Hit.bKnockbackPull) { Hit.bKnockbackFromAnchor=true; Hit.KnockbackAnchorCm=FromCm; }
    Hit.CastLedger=Ledger;
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_DERIVED src=%s via=%s kind=%u victim=%s scale_bp=%lld"),*LDLog::Id(Hit.SourceEntity),
        *LDLog::Source(Hit.Source),uint32(Kind),*LDLog::Id(Target.Victim.EntityId),ScaleBp);
    PendingHits.Add(MoveTemp(Hit));
    return true;
}

FLDCombatHit ALDCombatDirector::RoutePush(const FLDCombatCastLedger* Ledger, const FGuid& EffectId, const FLDCombatBodyRef& Target,
    const FLDCombatBodyRef& From, const FGuid& Credit, const FLDCombatSourceRef& Source, double PushCm, int64 PushMs) const
{
    FLDCombatHit Push;
    if (Ledger && Ledger->SourcePayload)
    {
        // The push answers of the source skill (slide_on, push_crash, push_transfer, push_rebound, impact damage, wall stun).
        const FLDCombatHit& Riders=*Ledger->SourcePayload;
        Push.KnockbackSlideCm=Riders.KnockbackSlideCm;
        Push.KnockbackBodyStunMs=Riders.KnockbackBodyStunMs;
        Push.KnockbackTransferBp=Riders.KnockbackTransferBp;
        Push.KnockbackReboundBp=Riders.KnockbackReboundBp;
        Push.KnockbackRebounds=Riders.KnockbackRebounds;
        Push.bImpactMagic=Riders.bImpactMagic;
        Push.KnockbackWallStunMs=Riders.KnockbackWallStunMs;
        Push.KnockbackImpactP2=Riders.KnockbackImpactP2;
    }
    Push.HitId=FGuid::NewGuid();
    Push.EffectId=EffectId;
    Push.Target=Target;
    Push.SourceBody=From;
    Push.SourceEntity=From.Victim.EntityId;
    Push.CreditOwner=Credit;
    Push.Source=Source;
    Push.HitClass=ELDCombatHitClass::Ability;
    Push.KnockbackSource=Source;
    Push.KnockbackCm=PushCm;
    Push.KnockbackMs=FMath::Max<int64>(PushMs,1);
    return Push;
}

bool ALDCombatDirector::ForcedPush(ALDCharacter& Target, FLDBodyCombatState& Body, const FLDCombatHit& Push, const FVector& Way, bool bKept,
    int64 NowMs, FString& Error)
{
    auto* Move=Cast<ULDCharacterMovementComponent>(Target.GetCharacterMovement());
    const FVector Along=FVector(Way.X,Way.Y,0.).GetSafeNormal();
    if (!Move || Body.bPendingDeath || Along.IsNearlyZero() || Push.KnockbackCm<=1.) { return true; }
    double PushCm=Push.KnockbackCm;
    int64 PushMs=FMath::Max<int64>(Push.KnockbackMs,1);
    // slide_on: the body slides on along the push after it, at the push's speed.
    if (Push.KnockbackSlideCm>0)
    {
        PushMs+=int64(double(PushMs)*Push.KnockbackSlideCm/Push.KnockbackCm);
        PushCm+=Push.KnockbackSlideCm;
    }
    if (Push.SourceEntity!=Body.Victim.EntityId)
    {
        bool bVoided=false;
        if (!TryFlop(Body,Push,NowMs,bVoided,Error)) { return false; }
        if (bVoided) { return true; }
        if (!bKept) { PushCm*=double(DisplacementKeepBp(Body,FootOf(Target),NowMs))/10000.; }
    }
    if (Body.bOnEnemyIce)
    {
        FLDGroundTerms Ground;
        if (!GroundTerms(Ground,Error)) { return false; }
        PushCm*=double(Ground.IceDisplacementScaleBp)/10000.;
    }
    FString MoveError;
    if (!Move->StartDemoDash(Along,PushCm,double(PushMs)/1000.,MoveError,true))
    {
        UE_LOG(LogLDCombat,Warning,TEXT("LD_COMBAT_FORCED_PUSH_REFUSED victim=%s error=%s"),*LDLog::Id(Body.Victim.EntityId),*MoveError);
        return true;
    }
    FLDCombatHit Watched=Push;
    Watched.KnockbackCm=PushCm;
    Watched.KnockbackMs=PushMs;
    return WatchKnockbackImpact(Target,Body,Watched,Along,NowMs,Error);
}

bool ALDCombatDirector::GrantYieldShare(const TSharedPtr<FLDCombatCastLedger>& LedgerPtr, int64 ShareBp, int64 NowMs, FString& Error)
{
    using namespace LDCombatRouteDetail;
    if (!LedgerPtr || ShareBp<=0) { return true; }
    FLDCombatCastLedger& Ledger=*LedgerPtr;
    ALDCharacter* Actor=nullptr;
    FLDBodyCombatState* Body=FindBody(Ledger.Caster,&Actor);
    if (!Body || !Actor || Body->bPendingDeath) { return true; }
    bool bTimed=false;
    if (const int64 Shield=Share(Ledger.YieldShieldP2,ShareBp); Shield>0)
    {
        const FGuid LayerId=FGuid::NewGuid();
        if (!GrantShieldTo(*Body,Shield,Ledger.YieldShieldMs,LayerId,Body->Victim.EntityId,NowMs,Error,Ledger.Exit)) { return false; }
        // shield_store composes after a yield: every yielded layer holds the release's payload.
        if (Ledger.Route(ELDDemoEffectOp::ShieldStore)) { StoreInShield(*Body,LayerId,LedgerPtr); }
    }
    if (const int64 Heal=Share(Ledger.YieldHealP2,ShareBp); Heal>0)
    {
        FString HealError;
        HealBody(*Body,Heal,Ledger.Exit,nullptr,FGuid(),&HealError);
        if (!HealError.IsEmpty()) { Error=MoveTemp(HealError); return false; }
    }
    if (Ledger.YieldBuff.IsSet())
    {
        // A self buff's share is a share of its time; shares extend the one buff of the release's skill.
        const FLDDemoEffectDefinition& Buff=Ledger.YieldBuff.GetValue();
        const int64 DurationMs=Share(Buff.DurationMs,ShareBp);
        if (DurationMs>0 && Buff.RatioBp>0)
        {
            Body->Branch.GuardBp=Body->Branch.GuardUntilMs>NowMs ? FMath::Max(Body->Branch.GuardBp,Buff.RatioBp) : Buff.RatioBp;
            if (!LDMatchLifecycle::AddDurationMs(FMath::Max(NowMs,Body->Branch.GuardUntilMs),DurationMs,Body->Branch.GuardUntilMs,Error))
            { return false; }
            ++Body->StateRevision;
        }
        if (DurationMs>0 && !Buff.Stats.IsEmpty())
        {
            int64 From=NowMs;
            for (const FLDCombatTimedBonus& Held : Body->TimedBonuses)
            {
                if (Held.SourceDefinition==Ledger.Exit.DefinitionId) { From=FMath::Max(From,Held.ExpiresAtMs); }
            }
            FLDCombatTimedBonus Bonus;
            Bonus.EffectId=FGuid::NewGuid();
            Bonus.SourceDefinition=Ledger.Exit.DefinitionId;
            Bonus.Stats=Buff.Stats;
            if (!LDMatchLifecycle::AddDurationMs(From,DurationMs,Bonus.ExpiresAtMs,Error)) { return false; }
            LDTactical::ApplyTimedBonus(Body->TimedBonuses,Bonus);
            bTimed=true;
        }
    }
    if (bTimed && !RefreshTemporary(*Body,Actor,NowMs,Error)) { return false; }
    ++Body->StateRevision;
    MarkViewChanged(Body->Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_YIELD t=%lld caster=%s via=%s share_bp=%lld"),NowMs,*LDLog::Id(Body->Victim.EntityId),
        *LDLog::Source(Ledger.Exit),ShareBp);
    return true;
}

void ALDCombatDirector::StoreInShield(FLDBodyCombatState& Body, const FGuid& LayerId, const TSharedPtr<FLDCombatCastLedger>& Ledger)
{
    // The layer as granted (after rot), so what it absorbs is measured against what it really held.
    const FLDBodyCombatState::FShieldLayer* Layer=Body.ShieldLayers.FindByPredicate([&LayerId](const FLDBodyCombatState::FShieldLayer& Row)
    { return Row.EffectId==LayerId; });
    if (!Ledger || !Layer || Layer->AmountP2<=0) { return; }
    FLDCombatBranchState::FShieldBranch& Row=Body.Branch.ShieldBranchFor(LayerId);
    Row.Stored=Ledger;
    Row.StoredP2=Layer->AmountP2;
    Row.Exit=Ledger->Exit;
}

bool ALDCombatDirector::BurstStoredShield(FLDBodyCombatState& Body, const TSharedPtr<FLDCombatCastLedger>& Ledger, int64 StoredP2,
    int64 AbsorbedBp, const FLDCombatSourceRef& Exit, FString& Error)
{
    using namespace LDCombatRouteDetail;
    const FLDDemoEffectDefinition* Store=Ledger ? Ledger->Route(ELDDemoEffectOp::ShieldStore) : nullptr;
    const ALDCharacter* Actor=ActorOf(Body);
    if (!Store || !Actor || Body.bPendingDeath) { return true; }
    // The stored share grows with what the shield absorbed, up to the card's cap.
    const int64 Cap=Store->MultiplierBp>0 ? Store->MultiplierBp : MAX_int64;
    const int64 ScaleBp=FMath::Min<int64>(Store->RatioBp+FMath::Clamp<int64>(AbsorbedBp,0,10000),Cap);
    const FVector Foot=FootOf(*Actor);
    TArray<FLDCombatBodyRef> Around;
    if (!CollectAreaTargets(Foot,Cm(Store->RadiusCm),&Body,Body.Victim.EntityId,Around,Error)) { return false; }
    int32 Struck=0;
    for (const FLDCombatBodyRef& Other : Around)
    {
        if (Ledger->SourcePayload)
        {
            Struck+=QueueDerived(Ledger,ELDDemoEffectOp::ShieldStore,Other,ScaleBp,Foot) ? 1 : 0;
            continue;
        }
        // A release with no hostile payload (a plain self shield) stores the shield itself: its amount as magic damage.
        if (!Ledger->TakeDerived(uint16(ELDDemoEffectOp::ShieldStore),Other.Victim.EntityId)) { continue; }
        FLDCombatHit Blast;
        Blast.HitId=FGuid::NewGuid();
        Blast.EffectId=FGuid::NewGuid();
        Blast.Target=Other;
        Blast.SourceBody={Body.Victim,Body.Identity};
        Blast.SourceEntity=Body.Victim.EntityId;
        Blast.CreditOwner=Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid();
        Blast.Source=Exit;
        Blast.HitClass=ELDCombatHitClass::Ability;
        Blast.BaseP2=Share(StoredP2,ScaleBp);
        Blast.DamageType=ELDDemoDamageType::Magical;
        Blast.bDerived=true;
        Blast.CastLedger=Ledger;
        if (!StampSourceTerms(Body,Blast,Error)) { return false; }
        PendingHits.Add(MoveTemp(Blast));
        ++Struck;
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_SHIELD_STORE_BURST holder=%s via=%s scale_bp=%lld struck=%d"),*LDLog::Id(Body.Victim.EntityId),
        *LDLog::Source(Exit),ScaleBp,Struck);
    return true;
}

bool ALDCombatDirector::CreationEnded(const FLDCombatHit& Payload, const FVector& Centre, FString& Error)
{
    using namespace LDCombatRouteDetail;
    const TSharedPtr<FLDCombatCastLedger>& Ledger=Payload.CastLedger;
    const FLDDemoEffectDefinition* Burst=Ledger ? Ledger->Route(ELDDemoEffectOp::CreationBurst) : nullptr;
    if (!Burst || !Ledger->SourcePayload) { return true; }
    const FLDBodyCombatState* Holder=FindBody(Payload.SourceBody);
    TArray<FLDCombatBodyRef> Around;
    if (!CollectAreaTargets(Centre,Cm(Burst->RadiusCm),Holder,Payload.SourceEntity,Around,Error)) { return false; }
    // The nearest Count bodies, each once per release.
    TArray<TPair<double,FLDCombatBodyRef>> Near;
    for (const FLDCombatBodyRef& Ref : Around)
    {
        ALDCharacter* Actor=nullptr;
        if (FindBody(Ref,&Actor) && Actor) { Near.Emplace(FVector::DistSquared2D(FootOf(*Actor),Centre),Ref); }
    }
    Near.Sort([](const TPair<double,FLDCombatBodyRef>& A, const TPair<double,FLDCombatBodyRef>& B) { return A.Key<B.Key; });
    int32 Shards=0;
    for (const TPair<double,FLDCombatBodyRef>& Row : Near)
    {
        if (Shards>=FMath::Max(Burst->Count,1)) { break; }
        Shards+=QueueDerived(Ledger,ELDDemoEffectOp::CreationBurst,Row.Value,Burst->RatioBp,Centre) ? 1 : 0;
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_CREATION_BURST owner=%s via=%s at=%s shards=%d"),*LDLog::Id(Payload.SourceEntity),
        *LDLog::Source(Payload.Source),*Centre.ToCompactString(),Shards);
    return true;
}

void ALDCombatDirector::WithholdTab(FLDCombatHit& Hit, FLDBodyCombatState& Target, int64 NowMs)
{
    using namespace LDCombatRouteDetail;
    const FLDDemoEffectDefinition* Tab=Hit.CastLedger ? Hit.CastLedger->Route(ELDDemoEffectOp::Tab) : nullptr;
    if (!Tab) { return; }
    // The release's first hit on each body leaves its tab: the whole payload, its damage at the tab's share.
    if (Hit.CastLedger->TakeDerived(uint16(ELDDemoEffectOp::Tab),Target.Victim.EntityId))
    {
        FLDCombatHit Withheld=Hit;
        Withheld.bDerived=true;
        Withheld.DeliveryScaleBp=Share(Hit.DeliveryScaleBp,Tab->RatioBp);
        Withheld.TetherMs=0;
        Withheld.bTallyDouble=false;
        Withheld.bKnockbackFromAnchor=false;
        Target.Tabs.RemoveAll([NowMs](const FLDBodyCombatState::FTab& Row) { return Row.UntilMs<=NowMs; });
        Target.Tabs.Add({MakeShared<const FLDCombatHit>(MoveTemp(Withheld)),Hit.SourceEntity,NowMs+Tab->DurationMs});
        ++Target.StateRevision;
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TAB t=%lld src=%s victim=%s until=%lld"),NowMs,*LDLog::Id(Hit.SourceEntity),
            *LDLog::Id(Target.Victim.EntityId),NowMs+Tab->DurationMs);
    }
    // The hit itself deals only its damage.
    Hit.SlowBp=0;
    Hit.SlowDurationMs=0;
    Hit.StunDurationMs=0;
    Hit.RootDurationMs=0;
    Hit.SilenceDurationMs=0;
    Hit.DisarmDurationMs=0;
    Hit.AttackSlowBp=0;
    Hit.AttackSlowMs=0;
    Hit.KnockbackCm=0;
    Hit.KnockbackMs=0;
    Hit.KnockbackSlideCm=0;
    Hit.BurnStacks=0;
    Hit.BreachStacks=0;
    Hit.NativeElements=0;
    Hit.CardElements.Reset();
    Hit.CardBurnStacks=0;
    Hit.BleedTicks=0;
    Hit.BleedBaseP2=0;
    Hit.BleedADRatioBp=0;
    Hit.TetherMs=0;
}

void ALDCombatDirector::SettleTabs(const FLDCombatHit& Hit, FLDBodyCombatState& Target, int64 NowMs)
{
    if (Target.Tabs.IsEmpty()) { return; }
    Target.Tabs.RemoveAll([NowMs](const FLDBodyCombatState::FTab& Row) { return Row.UntilMs<=NowMs; });
    if (Hit.HitClass!=ELDCombatHitClass::BasicPrimary || Hit.bRider || Hit.bReflect || Hit.bDerived) { return; }
    for (int32 Index=Target.Tabs.Num()-1; Index>=0; --Index)
    {
        if (Target.Tabs[Index].Holder!=Hit.SourceEntity || !Target.Tabs[Index].Withheld) { continue; }
        FLDCombatHit Settle=*Target.Tabs[Index].Withheld;
        Settle.HitId=FGuid::NewGuid();
        Settle.Target={Target.Victim,Target.Identity};
        Target.Tabs.RemoveAt(Index);
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TAB_SETTLE t=%lld src=%s victim=%s"),NowMs,*LDLog::Id(Hit.SourceEntity),
            *LDLog::Id(Target.Victim.EntityId));
        PendingHits.Add(MoveTemp(Settle));
    }
    ++Target.StateRevision;
}

bool ALDCombatDirector::OnRouteHit(const FLDCombatHit& Hit, FLDBodyCombatState& Target, bool bNativeDirect, int64 NowMs, FString& Error)
{
    if (!bNativeDirect || !Hit.CastLedger || Hit.CastLedger->Routes.IsEmpty()) { return true; }
    FLDCombatCastLedger& Ledger=*Hit.CastLedger;
    const FGuid Struck=Target.Victim.EntityId;
    // zone_attach: the release's zones ride the first body it struck.
    if (Ledger.Route(ELDDemoEffectOp::ZoneAttach) && !Ledger.AttachTo.Victim.EntityId.IsValid())
    {
        Ledger.AttachTo={Target.Victim,Target.Identity};
    }
    // share_yield: each body's first hit pays the share (at most Count bodies); a periodic hit after it pays the pulse share.
    if (const FLDDemoEffectDefinition* Shared=Ledger.Route(ELDDemoEffectOp::ShareYield))
    {
        // Only a counted body (at most Count) shares; a body past the count never registers, so its pulses pay nothing.
        const bool bCounted=Ledger.DerivedSettled.Contains(TPair<uint16,FGuid>(uint16(ELDDemoEffectOp::ShareYield),Struck));
        if (!bCounted)
        {
            if (Ledger.YieldHits<FMath::Max(Shared->Count,1) && Ledger.TakeDerived(uint16(ELDDemoEffectOp::ShareYield),Struck))
            {
                ++Ledger.YieldHits;
                // A zone pulse that finds a body first pays only the pulse share, within the pulse cap.
                int64 Bp=Shared->RatioBp;
                if (Hit.bPeriodic)
                {
                    Bp=FMath::Max<int64>(0,FMath::Min(Shared->SecondaryRatioBp,FLDCombatCastLedger::YieldPulseCapBp-Ledger.YieldPulseBp));
                    Ledger.YieldPulseBp+=Bp;
                }
                if (Bp>0 && !GrantYieldShare(Hit.CastLedger,Bp,NowMs,Error)) { return false; }
            }
        }
        else if (Hit.bPeriodic && Shared->SecondaryRatioBp>0 && Ledger.YieldPulseBp<FLDCombatCastLedger::YieldPulseCapBp)
        {
            const int64 Bp=FMath::Min(Shared->SecondaryRatioBp,FLDCombatCastLedger::YieldPulseCapBp-Ledger.YieldPulseBp);
            Ledger.YieldPulseBp+=Bp;
            if (!GrantYieldShare(Hit.CastLedger,Bp,NowMs,Error)) { return false; }
        }
    }
    // return_yield: the flight counts each body it struck once, paid when the flight ends (AdvanceProjectiles); a hit that
    // applies after its flight ended is paid at once.
    if (const FLDDemoEffectDefinition* Errand=Ledger.Route(ELDDemoEffectOp::ReturnYield);
        Errand && Ledger.YieldHits<FMath::Max(Errand->Count,1) && Ledger.TakeDerived(uint16(ELDDemoEffectOp::ReturnYield),Struck))
    {
        ++Ledger.YieldHits;
        if (Ledger.bFlightEnded)
        {
            Ledger.YieldPaid=Ledger.YieldHits;
            if (!GrantYieldShare(Hit.CastLedger,Errand->RatioBp,NowMs,Error)) { return false; }
        }
    }
    return true;
}

bool ALDCombatDirector::AdvanceRoutes(int64 NowMs, FString& Error)
{
    using namespace LDCombatRouteDetail;
    // Slingshot: a pulled body is flung on along its caster's facing, with the release's push answers.
    for (int32 Index=Flings.Num()-1; Index>=0; --Index)
    {
        if (Flings[Index].AtMs>NowMs) { continue; }
        const FLDCombatFling Fling=Flings[Index];
        Flings.RemoveAt(Index);
        ALDCharacter* FlungActor=nullptr;
        ALDCharacter* CasterActor=nullptr;
        FLDBodyCombatState* Flung=FindBody(Fling.Body,&FlungActor);
        FindBody(Fling.Push.SourceBody,&CasterActor);
        if (!Flung || !FlungActor || Flung->bPendingDeath || !CasterActor) { continue; }
        const FLDCombatHit& Pulled=Fling.Push;
        const int64 FlingMs=FMath::Max<int64>(1,int64(double(Pulled.KnockbackMs)*Pulled.FlingCm/FMath::Max(Pulled.KnockbackCm,1.)));
        const FLDCombatHit Push=RoutePush(Pulled.CastLedger.Get(),Pulled.EffectId,Fling.Body,Pulled.SourceBody,Pulled.CreditOwner,
            Pulled.KnockbackSource,Pulled.FlingCm,FlingMs);
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_SLINGSHOT t=%lld victim=%s cm=%.0f"),NowMs,*LDLog::Id(Fling.Body.Victim.EntityId),Pulled.FlingCm);
        if (!ForcedPush(*FlungActor,*Flung,Push,CasterActor->GetActorForwardVector(),false,NowMs,Error))
        { Error=TEXT("Slingshot: ")+Error; return false; }
    }
    for (FLDCombatZone& Zone : Zones)
    {
        if (!Zone.CastLedger) { continue; }
        // home_yield: every pulse of the zone its owner stands inside pays the share.
        const FLDDemoEffectDefinition* Home=Zone.CastLedger->Route(ELDDemoEffectOp::HomeYield);
        if (!Home || Zone.NextHomeAtMs<=0) { continue; }
        const int64 Every=Zone.IntervalMs>0 ? Zone.IntervalMs : FLDCombatZone::HomeIntervalMs;
        while (Zone.NextHomeAtMs<=NowMs && Zone.NextHomeAtMs<Zone.EndMs)
        {
            Zone.NextHomeAtMs+=Every;
            ALDCharacter* HolderActor=nullptr;
            const FLDBodyCombatState* Holder=FindBody(Zone.SourceBody,&HolderActor);
            if (!Holder || !HolderActor || Holder->bPendingDeath
                || FVector::DistSquared2D(FootOf(*HolderActor),Zone.CentreCm)>Zone.RadiusCm*Zone.RadiusCm) { continue; }
            if (!GrantYieldShare(Zone.CastLedger,Home->RatioBp,NowMs,Error)) { return false; }
        }
    }
    // link_line: a body whose foot crossed a live segment since the last step pays the release's payload.
    TArray<FLDCombatLinkSegment> Links;
    LinkSegments(Links);
    if (Links.IsEmpty()) { LinkFeet.Reset(); return true; }
    for (const FLDCombatLinkSegment& Link : Links)
    {
        const FLDDemoEffectDefinition* Line=Link.Ledger->Route(ELDDemoEffectOp::LinkLine);
        TArray<FLDCombatBodyRef> Near;
        if (!CollectAreaTargets((Link.A+Link.B)*.5,FVector::Dist2D(Link.A,Link.B)*.5+300.,FindBody(Link.Owner),
            Link.Owner.Victim.EntityId,Near,Error))
        { Error=TEXT("Link line: ")+Error; return false; }
        for (const FLDCombatBodyRef& Ref : Near)
        {
            ALDCharacter* WalkerActor=nullptr;
            if (!FindBody(Ref,&WalkerActor) || !WalkerActor) { continue; }
            const FVector* Before=LinkFeet.Find(Ref.Victim.EntityId);
            const FVector Foot=FootOf(*WalkerActor);
            if (Before && Crosses(*Before,Foot,Link.A,Link.B)) { QueueDerived(Link.Ledger,ELDDemoEffectOp::LinkLine,Ref,Line->RatioBp,Foot); }
        }
    }
    LinkFeet.Reset();
    for (const auto& Pair : Bodies)
    {
        if (const ALDCharacter* Walker=Pair.Key.Get(); Walker && !Pair.Value.bPendingDeath) { LinkFeet.Add(Pair.Value.Victim.EntityId,FootOf(*Walker)); }
    }
    return true;
}

void ALDCombatDirector::LinkSegments(TArray<FLDCombatLinkSegment>& Out) const
{
    // Each owner's skill links its two newest creations (bags, armed traps) of a release that carries the line.
    Out.Reset();
    struct FEnd { uint64 Serial=0; FVector At=FVector::ZeroVector; TSharedPtr<FLDCombatCastLedger> Ledger; FLDCombatBodyRef Owner;
        FName Skill; };
    TArray<FEnd> Ends;
    for (const FLDCombatBag& Bag : Bags)
    {
        if (!Bag.bEscort && Bag.Payload.CastLedger && Bag.Payload.CastLedger->Route(ELDDemoEffectOp::LinkLine))
        { Ends.Add({Bag.CreatedSerial,Bag.CentreCm,Bag.Payload.CastLedger,Bag.Payload.SourceBody,Bag.Payload.Source.DefinitionId}); }
    }
    for (const FLDCombatGroundEffect& Ground : GroundEffects)
    {
        if (Ground.bTrap && !Ground.bTriggered && Ground.Payload.CastLedger && Ground.Payload.CastLedger->Route(ELDDemoEffectOp::LinkLine))
        {
            Ends.Add({Ground.CreatedSerial,Ground.CentreCm,Ground.Payload.CastLedger,Ground.Payload.SourceBody,
                Ground.Payload.Source.DefinitionId});
        }
    }
    if (Ends.Num()<2) { return; }
    Ends.Sort([](const FEnd& A, const FEnd& B) { return A.Serial>B.Serial; });
    TArray<TPair<FGuid,FName>> Linked;
    for (int32 First=0; First<Ends.Num(); ++First)
    {
        const FEnd& A=Ends[First];
        const TPair<FGuid,FName> Key(A.Owner.Victim.EntityId,A.Skill);
        if (Linked.Contains(Key)) { continue; }
        Linked.Add(Key);
        const FEnd* B=nullptr;
        for (int32 Next=First+1; Next<Ends.Num() && !B; ++Next)
        {
            if (Ends[Next].Owner.Victim.EntityId==Key.Key && Ends[Next].Skill==Key.Value) { B=&Ends[Next]; }
        }
        if (!B || FVector::Dist2D(A.At,B->At)<1.) { continue; }
        // The two ends' area serials are unique for the match, so the pair keeps one identity while both stand.
        const FGuid Pair(uint32(A.Serial),uint32(A.Serial>>32),uint32(B->Serial),uint32(B->Serial>>32));
        Out.Add({FGuid::Combine(Key.Key,Pair),A.At,B->At,A.Ledger,A.Owner});
    }
}

void ALDCombatDirector::FollowAttachedZones()
{
    // zone_attach: the zone stands under the body its release first struck while that body lives (before the zones settle).
    for (FLDCombatZone& Zone : Zones)
    {
        if (!Zone.bAttach || !Zone.CastLedger || !Zone.CastLedger->AttachTo.Victim.EntityId.IsValid()) { continue; }
        ALDCharacter* RiderActor=nullptr;
        const FLDBodyCombatState* Rider=FindBody(Zone.CastLedger->AttachTo,&RiderActor);
        if (Rider && RiderActor && !Rider->bPendingDeath) { Zone.CentreCm=FootOf(*RiderActor); }
    }
}

bool ALDCombatDirector::BlinkSpot(const FLDBodyCombatState& Body, const FGuid& EffectId, const FVector& Foot, FVector& OutSpot,
    double& OutStandOff) const
{
    using namespace LDCombatRouteDetail;
    // The nearest bag, trap or zone the release left.
    TOptional<FVector> Spot;
    const auto Consider=[&](const FVector& At, double Beside)
    {
        if (!Spot.IsSet() || FVector::DistSquared2D(Foot,At)<FVector::DistSquared2D(Foot,Spot.GetValue())) { Spot=At; OutStandOff=Beside; }
    };
    for (const FLDCombatBag& Bag : Bags)
    {
        if (!Bag.bEscort && Bag.Payload.EffectId==EffectId && Bag.Payload.SourceEntity==Body.Victim.EntityId)
        { Consider(Bag.CentreCm,Bag.BodyRadiusCm+BlinkStandOffCm); }
    }
    for (const FLDCombatGroundEffect& Ground : GroundEffects)
    {
        if (Ground.bTrap && Ground.Payload.EffectId==EffectId && Ground.Payload.SourceEntity==Body.Victim.EntityId)
        { Consider(Ground.CentreCm,0.); }
    }
    for (const FLDCombatZone& Zone : Zones)
    {
        if (Zone.EffectId==EffectId && Zone.SourceEntity==Body.Victim.EntityId) { Consider(Zone.CentreCm,0.); }
    }
    if (!Spot.IsSet()) { return false; }
    OutSpot=Spot.GetValue();
    return true;
}

int64 ALDCombatDirector::BlinkUntilMs(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, int64 NowMs) const
{
    if (Source.Kind!=ELDCombatSourceKind::Learned) { return 0; }
    const FLDBodyCombatState::FBlinkBack* Row=Body.BlinkBacks.FindByPredicate([&Source,NowMs](const FLDBodyCombatState::FBlinkBack& Each)
    { return Each.Skill==Source.DefinitionId && Each.UntilMs>NowMs; });
    const ALDCharacter* Actor=ActorOf(Body);
    FVector Spot;
    double StandOff=0;
    // Open only while the release still has somewhere to return to (the same search TryBlinkBack runs).
    return Row && Actor && BlinkSpot(Body,Row->EffectId,FootOf(*Actor),Spot,StandOff) ? Row->UntilMs : 0;
}

bool ALDCombatDirector::HasBlinkBack(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, int64 NowMs) const
{
    return BlinkUntilMs(Body,Source,NowMs)>0;
}

bool ALDCombatDirector::TryBlinkBack(FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatSourceRef& Source, int64 NowMs,
    bool& bBlinked, FString& Error)
{
    using namespace LDCombatRouteDetail;
    bBlinked=false;
    Body.BlinkBacks.RemoveAll([NowMs](const FLDBodyCombatState::FBlinkBack& Row) { return Row.UntilMs<=NowMs; });
    const int32 Open=Body.BlinkBacks.IndexOfByPredicate([&Source](const FLDBodyCombatState::FBlinkBack& Row)
    { return Row.Skill==Source.DefinitionId; });
    if (Open==INDEX_NONE || Source.Kind!=ELDCombatSourceKind::Learned) { return true; }
    const FGuid EffectId=Body.BlinkBacks[Open].EffectId;
    const FVector Foot=FootOf(Actor);
    FVector Spot;
    double StandOff=0;
    if (!BlinkSpot(Body,EffectId,Foot,Spot,StandOff)) { return true; }
    Body.BlinkBacks.RemoveAt(Open);
    const FVector Way=FVector(Spot.X-Foot.X,Spot.Y-Foot.Y,0.);
    const double Distance=Way.Size2D()-StandOff;
    bBlinked=true;
    if (Distance<=1.) { return true; }
    auto* Move=Cast<ULDCharacterMovementComponent>(Actor.GetCharacterMovement());
    if (!Move) { Error=TEXT("A blink needs the Demo character movement."); return false; }
    // A very fast dash along the ground: stopped by what blocks it, never a teleport through walls.
    if (!Move->StartDemoDash(Way.GetSafeNormal2D(),Distance,double(BlinkMs)/1000.,Error)) { return false; }
    if (!LDMatchLifecycle::AddDurationMs(NowMs,BlinkMs,Body.DashUntilMs,Error)) { return false; }
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_BLINK_BACK t=%lld body=%s via=%s cm=%.0f"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        *LDLog::Source(Source),Distance);
    return true;
}
