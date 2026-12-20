#include "Combat/LDCombatDirector.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Combat/LDTacticalRules.h"
#include "Components/CapsuleComponent.h"
#include "Core/LDLog.h"
#include "Framework/LDLifeAuthority.h"
#include "Framework/LDMatchLifecycleTypes.h"

// Source inheritance and the re-routing cards (docs/systems/COMBAT_AND_GROWTH.md#改道与派生结算). Every carrier a release
// leaves behind (zone, tether, bag, trap, link line, stored shield, tab) settles from the release's own payload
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
    Hit.bCreationContact=Kind==ELDDemoEffectOp::Tape || Kind==ELDDemoEffectOp::LinkLine || Kind==ELDDemoEffectOp::CreationBurst
        || Kind==ELDDemoEffectOp::BurstAgain;
    Hit.ChainDepth=uint8(FMath::Min<int32>(int32(Hit.ChainDepth)+1,255));
    // A share stays a delivery share; a scale above the whole payload (a stored shield's burst) multiplies the package.
    if (ScaleBp<=10000) { Hit.DeliveryScaleBp=Share(Hit.DeliveryScaleBp,ScaleBp); }
    else { Hit.PackageScaleBp=FMath::Min<int64>(Share(Hit.PackageScaleBp,ScaleBp),100000); }
    // The release's once-per-release terms stay with its own hits.
    Hit.TetherMs=0;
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
    // 重装接盘 (Phase 2F): the push before and after the keep, when another body's push got through a stance.
    double HeavyFullCm=-1., HeavyKeptCm=0.;
    if (Push.SourceEntity!=Body.Victim.EntityId)
    {
        bool bVoided=false;
        if (!TryFlop(Body,Push,NowMs,bVoided,Error)) { return false; }
        if (bVoided) { return true; }
        if (!bKept)
        {
            const int64 KeepBp=DisplacementKeepBp(Body,NowMs);
            const double FullCm=PushCm;
            PushCm*=double(KeepBp)/10000.;
            // ST-01: a stance that refuses the push floats "抵抗".
            if (KeepBp<=0) { CueBody(Body,LDObservation::EventResisted,NowMs,Push.SourceEntity); }
            else { HeavyFullCm=FullCm; HeavyKeptCm=PushCm; }
        }
    }
    if (Body.bOnEnemyIce)
    {
        FLDGroundTerms Ground;
        if (!GroundTerms(Ground,Error)) { return false; }
        PushCm*=double(Ground.IceDisplacementScaleBp)/10000.;
    }
    // 扎马步 (DisplacementKeepBp 0): the push does not move it.
    if (PushCm<=1.) { return true; }
    FString MoveError;
    if (!Move->StartDemoDash(Along,PushCm,double(PushMs)/1000.,MoveError,true))
    {
        UE_LOG(LogLDCombat,Warning,TEXT("LD_COMBAT_FORCED_PUSH_REFUSED victim=%s error=%s"),*LDLog::Id(Body.Victim.EntityId),*MoveError);
        return true;
    }
    // The wave's first push that moved the carrier spent its cut.
    if (HeavyFullCm>=0.) { SpendHeavyCarry(Body,*Move,HeavyFullCm,HeavyKeptCm,NowMs); }
    // Presentation: the body is seen pushed for the motion (a hit pose, no dash wake), still without any control.
    Body.ForcedPushUntilMs=NowMs+PushMs;
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_FORCED_PUSH t=%lld victim=%s by=%s from=%s cm=%.0f ms=%lld way=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        *LDLog::Id(Push.SourceEntity),*FootOf(Target).ToCompactString(),PushCm,PushMs,*Along.ToCompactString());
    // A juggle mark rode the motion this push replaces (ApplyKnockback): it ends with it.
    Body.JuggleHolder.Invalidate();
    Body.JuggleUntilMs=0;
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
        // shield_store composes after a yield: every yielded layer can hold the release's payload copy.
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
        // 上头's package: its received share and its stats extend the same way.
        const FLDDemoStatPackage* Package=SelfBuffPackage(*Body,Buff);
        if (DurationMs>0 && Package && Package->ReceiveBp>0)
        {
            Body->Branch.ReceiveBp=Body->Branch.ReceiveUntilMs>NowMs ? FMath::Max(Body->Branch.ReceiveBp,Package->ReceiveBp) : Package->ReceiveBp;
            if (!LDMatchLifecycle::AddDurationMs(FMath::Max(NowMs,Body->Branch.ReceiveUntilMs),DurationMs,Body->Branch.ReceiveUntilMs,Error))
            { return false; }
        }
        if (DurationMs>0 && (!Buff.Stats.IsEmpty() || (Package && !Package->Stats.IsEmpty())))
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
            if (Package) { Bonus.Stats.Append(Package->Stats); }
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
    // The shield as it stands (after rot), so what it absorbs is measured against what it really held. Only a grant that
    // really joined the shield (it names the shield's newest grant) holds a copy: a grant capped to nothing stores nothing.
    if (!Ledger || !LayerId.IsValid() || !Body.Shield.IsSet() || Body.Shield->EffectId!=LayerId || Body.Resources.ShieldP2<=0) { return; }
    FLDCombatBranchState::FShieldBranch& Row=Body.Branch.ShieldBranchFor(LayerId,Body.ShieldPoolSerial);
    Row.Stored=Ledger;
    Row.StoredP2=Body.Resources.ShieldP2;
    Row.Exit=Ledger->Exit;
    Ledger->bStored=true;
}

bool ALDCombatDirector::BurstStoredShield(FLDBodyCombatState& Body, const TSharedPtr<FLDCombatCastLedger>& Ledger, int64 StoredP2,
    bool bBroken, const FLDCombatSourceRef& Exit, FString& Error)
{
    using namespace LDCombatRouteDetail;
    const FLDDemoEffectDefinition* Store=Ledger ? Ledger->Route(ELDDemoEffectOp::ShieldStore) : nullptr;
    const ALDCharacter* Actor=ActorOf(Body);
    if (!Store || !Actor || Body.bPendingDeath) { return true; }
    // A broken shield releases the larger share; an expired shield releases the smaller one.
    const int64 Cap=Store->MultiplierBp>0 ? Store->MultiplierBp : MAX_int64;
    const int64 ShareBp=bBroken ? Store->RatioBp : Store->SecondaryRatioBp;
    const int64 ScaleBp=FMath::Min<int64>(ShareBp,Cap);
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
        // A release with no hostile payload (a plain self shield) stores the shield itself: its amount as damage.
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
        Blast.bDerived=true;
        Blast.CastLedger=Ledger;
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
    FLDCombatBodyRef Carrier;
    for (const TPair<double,FLDCombatBodyRef>& Row : Near)
    {
        if (Shards>=FMath::Max(Burst->Count,1)) { break; }
        if (!QueueDerived(Ledger,ELDDemoEffectOp::CreationBurst,Row.Value,Burst->RatioBp,Centre)) { continue; }
        ++Shards;
        // burst_again jumps to the nearest struck body, another one than the creation rode when there is one.
        if (!Carrier.Victim.EntityId.IsValid() || Carrier==Ledger->AttachTo) { Carrier=Row.Value; }
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_CREATION_BURST owner=%s via=%s at=%s shards=%d"),*LDLog::Id(Payload.SourceEntity),
        *LDLog::Source(Payload.Source),*Centre.ToCompactString(),Shards);
    return Shards==0 || QueueSecondBurst(Payload,Carrier,Error);
}

void ALDCombatDirector::WithholdTab(FLDCombatHit& Hit, FLDBodyCombatState& Target, int64 NowMs, int64 DamageP2)
{
    using namespace LDCombatRouteDetail;
    const FLDDemoEffectDefinition* Tab=Hit.CastLedger ? Hit.CastLedger->Route(ELDDemoEffectOp::Tab) : nullptr;
    if (!Tab) { return; }
    // The release lands normally. Its first hit on each body also records only its damage for the later settlement.
    const bool bRecorded=Hit.CastLedger->TakeDerived(uint16(ELDDemoEffectOp::Tab),Target.Victim.EntityId);
    if (bRecorded)
    {
        FLDCombatHit Withheld=Hit;
        Withheld.bDerived=true;
        Withheld.RecordedDamageP2=Share(DamageP2,Tab->RatioBp);
        Withheld.PackageScaleBp=Share(Hit.PackageScaleBp,Tab->RatioBp);
        Withheld.TetherMs=0;
        Withheld.bKnockbackFromAnchor=false;
        Withheld.SlowBp=0;
        Withheld.SlowDurationMs=0;
        Withheld.StunDurationMs=0;
        Withheld.RootDurationMs=0;
        Withheld.SilenceDurationMs=0;
        Withheld.DisarmDurationMs=0;
        Withheld.AttackSlowBp=0;
        Withheld.AttackSlowMs=0;
        Withheld.KnockbackCm=0;
        Withheld.KnockbackMs=0;
        Withheld.KnockbackSlideCm=0;
        Withheld.BurnStacks=0;
        Withheld.BreachStacks=0;
        Withheld.NativeElements=0;
        Withheld.CardElements.Reset();
        Withheld.CardBurnStacks=0;
        Withheld.BleedTicks=0;
        Withheld.BleedBaseP2=0;
        Withheld.BleedADRatioBp=0;
        Withheld.ImpactMagicP2=0;
        Target.Tabs.RemoveAll([NowMs](const FLDBodyCombatState::FTab& Row) { return Row.UntilMs<=NowMs; });
        Target.Tabs.Add({MakeShared<const FLDCombatHit>(MoveTemp(Withheld)),Hit.SourceEntity,NowMs+Tab->DurationMs});
        ++Target.StateRevision;
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TAB t=%lld src=%s victim=%s until=%lld"),NowMs,*LDLog::Id(Hit.SourceEntity),
            *LDLog::Id(Target.Victim.EntityId),NowMs+Tab->DurationMs);
    }
}

void ALDCombatDirector::SettleTabs(const FLDCombatHit& Hit, FLDBodyCombatState& Target, int64 NowMs)
{
    if (Target.Tabs.IsEmpty()) { return; }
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
        FString HealError;
        if (!HealSettledTab(Settle,HealError))
        { UE_LOG(LogLDCombat,Error,TEXT("LD_COMBAT_TAB_HEAL_FAILED t=%lld error=%s"),NowMs,*HealError); }
        PendingHits.Add(MoveTemp(Settle));
    }
    ++Target.StateRevision;
}

bool ALDCombatDirector::OnRouteHit(const FLDCombatHit& Hit, FLDBodyCombatState& Target, bool bNativeDirect, int64 NowMs, FString& Error)
{
    if (!bNativeDirect || !Hit.CastLedger || Hit.CastLedger->Routes.IsEmpty()) { return true; }
    FLDCombatCastLedger& Ledger=*Hit.CastLedger;
    const FGuid Struck=Target.Victim.EntityId;
    // zone_attach: a body the release strikes touches its creations (they ride the first one).
    if (Ledger.Route(ELDDemoEffectOp::ZoneAttach) && !Ledger.AttachTo.Victim.EntityId.IsValid())
    {
        Ledger.AttachTo={Target.Victim,Target.Identity};
    }
    // share_yield: its full baseline is granted at release; each later body pays the configured share, and periodic hits
    // pay their capped pulse share.
    if (const FLDDemoEffectDefinition* Shared=Ledger.Route(ELDDemoEffectOp::ShareYield))
    {
        // Only a counted body (at most Count) shares; a body past the count never registers, so its pulses pay nothing.
        const bool bCounted=Ledger.DerivedSettled.Contains(TPair<uint16,FGuid>(uint16(ELDDemoEffectOp::ShareYield),Struck));
        if (!bCounted)
        {
            if (Ledger.YieldHits<FMath::Max(Shared->Count,1) && Ledger.TakeDerived(uint16(ELDDemoEffectOp::ShareYield),Struck))
            {
                const int32 HitIndex=Ledger.YieldHits++;
                // A zone pulse that finds a body first pays only the pulse share, within the pulse cap.
                int64 Bp=Shared->RatioBp;
                if (Hit.bPeriodic)
                {
                    Bp=FMath::Max<int64>(0,FMath::Min(Shared->SecondaryRatioBp,FLDCombatCastLedger::YieldPulseCapBp-Ledger.YieldPulseBp));
                    Ledger.YieldPulseBp+=Bp;
                }
                else if (HitIndex==0)
                {
                    Bp=0;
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
    return true;
}

bool ALDCombatDirector::AdvanceRoutes(int64 NowMs, FString& Error)
{
    using namespace LDCombatRouteDetail;
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Target=Pair.Value;
        bool bChanged=false;
        for (int32 Index=Target.Tabs.Num()-1; Index>=0; --Index)
        {
            const FLDBodyCombatState::FTab& Tab=Target.Tabs[Index];
            if (Tab.UntilMs>NowMs) { continue; }
            if (Tab.Withheld)
            {
                FLDCombatHit Settle=*Tab.Withheld;
                Settle.HitId=FGuid::NewGuid();
                Settle.Target={Target.Victim,Target.Identity};
                if (!Target.bPendingDeath && !HealSettledTab(Settle,Error)) { return false; }
                PendingHits.Add(MoveTemp(Settle));
            }
            Target.Tabs.RemoveAt(Index);
            bChanged=true;
        }
        if (bChanged) { ++Target.StateRevision; }
    }
    if (!SettleSecondBursts(NowMs,Error)) { return false; }
    // Slingshot: a pulled body is flung on the way it was pulled (its caster's facing when the pull carried no heading).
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
        const FVector FlingWay=Pulled.FlingHeading.IsNearlyZero() ? CasterActor->GetActorForwardVector() : Pulled.FlingHeading;
        if (!ForcedPush(*FlungActor,*Flung,Push,FlingWay,false,NowMs,Error))
        { Error=TEXT("Slingshot: ")+Error; return false; }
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
            if (Before && Crosses(*Before,Foot,Link.A,Link.B) && QueueDerived(Link.Ledger,ELDDemoEffectOp::LinkLine,Ref,Line->RatioBp,Foot))
            { PendingHits.Last().bThreaded=true; }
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
    // Each live stake links to every other live creation of its owner; a lone stake links back to its owner.
    Out.Reset();
    struct FEnd { uint64 Serial=0; FGuid Id; FVector At=FVector::ZeroVector; FGuid Owner; bool bStake=false; };
    const auto SerialId=[](uint64 Serial){return FGuid(uint32(Serial),uint32(Serial>>32),0,0);};
    TArray<FEnd> Ends;
    for (const FLDCombatBag& Bag : Bags)
    {
        if (!Bag.bEscort && Bag.HpP2>0)
        { Ends.Add({Bag.CreatedSerial,SerialId(Bag.CreatedSerial),Bag.CentreCm,Bag.Payload.SourceEntity,Bag.bStake}); }
    }
    for (const FLDCombatGroundEffect& Ground : GroundEffects)
    {
        if (!Ground.bTriggered)
        { Ends.Add({Ground.CreatedSerial,Ground.ObservedKey.IsValid()?Ground.ObservedKey:SerialId(Ground.CreatedSerial),Ground.CentreCm,Ground.Payload.SourceEntity,false}); }
    }
    for (const FLDCombatZone& Zone : Zones)
    {
        Ends.Add({Zone.CreatedSerial,Zone.ObservedKey.IsValid()?Zone.ObservedKey:Zone.EffectId,Zone.CentreCm,Zone.SourceEntity,false});
    }
    for (const FLDCombatTape& Tape : Tapes)
    {
        Ends.Add({0,Tape.EffectId,(Tape.A+Tape.B)*.5,Tape.SourceEntity,false});
    }
    for (const FLDCombatBag& Stake : Bags)
    {
        if (!Stake.bStake || Stake.HpP2<=0 || !Stake.Payload.CastLedger || !Stake.Payload.CastLedger->Route(ELDDemoEffectOp::LinkLine)) { continue; }
        const FGuid StakeId=SerialId(Stake.CreatedSerial);
        bool bHasOther=false;
        for (const FEnd& End : Ends)
        {
            if (End.Owner!=Stake.Payload.SourceEntity || End.Id==StakeId) { continue; }
            if (FVector::Dist2D(Stake.CentreCm,End.At)<1.) { continue; }
            bHasOther=true;
            // Two stakes link once (the newer one draws the line).
            if (End.bStake && End.Serial>Stake.CreatedSerial && Bags.ContainsByPredicate([&End](const FLDCombatBag& Other)
                { return Other.CreatedSerial==End.Serial && Other.bStake && Other.Payload.CastLedger
                    && Other.Payload.CastLedger->Route(ELDDemoEffectOp::LinkLine); })) { continue; }
            const FGuid Pair=FGuid::Combine(StakeId,End.Id);
            Out.Add({FGuid::Combine(End.Owner,Pair),Stake.CentreCm,End.At,Stake.Payload.CastLedger,Stake.Payload.SourceBody,Stake.PlacedAtMs});
        }
        if (!bHasOther)
        {
            ALDCharacter* OwnerActor=nullptr;
            if (FindBody(Stake.Payload.SourceBody,&OwnerActor) && OwnerActor
                && FVector::Dist2D(Stake.CentreCm,FootOf(*OwnerActor))>=1.)
            {
                const FGuid Pair=FGuid::Combine(StakeId,Stake.Payload.SourceEntity);
                Out.Add({FGuid::Combine(Stake.Payload.SourceEntity,Pair),Stake.CentreCm,FootOf(*OwnerActor),
                    Stake.Payload.CastLedger,Stake.Payload.SourceBody,Stake.PlacedAtMs});
            }
        }
    }
}

bool ALDCombatDirector::FollowAttachedCreations(int64 NowMs, FString& Error)
{
    // A recipe zone of a wall stands while its wall stands, round wherever the wall now is.
    for (FLDCombatZone& Zone : Zones)
    {
        if (!Zone.bFollowsWall || Zone.EndMs<=NowMs) { continue; }
        if (!Zone.WallKey.IsValid())
        {
            const FLDCombatBag* Nearest=nullptr;
            for (const FLDCombatBag& Bag : Bags)
            {
                if (Bag.HalfLengthCm<=0 || Bag.HpP2<=0 || Bag.Payload.EffectId!=Zone.EffectId) { continue; }
                if (!Nearest || FVector::DistSquared2D(Bag.CentreCm,Zone.CentreCm)<FVector::DistSquared2D(Nearest->CentreCm,Zone.CentreCm))
                { Nearest=&Bag; }
            }
            // A release whose wall does not stand (yet): the zone keeps its own life where it was laid.
            if (!Nearest) { continue; }
            Zone.WallKey=Nearest->ObservedKey;
        }
        const FLDCombatBag* Wall=Bags.FindByPredicate([&Zone](const FLDCombatBag& Bag) { return Bag.ObservedKey==Zone.WallKey; });
        if (!Wall || Wall->HpP2<=0 || Wall->ExpiresAtMs<=NowMs)
        {
            // An ended zone pulses no more (its end still settles, creation_burst included).
            Zone.EndMs=NowMs;
            Zone.Pulsed=Zone.Count;
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_ZONE_WALL_END t=%lld owner=%s at=%s"),NowMs,*LDLog::Id(Zone.SourceEntity),*Zone.CentreCm.ToCompactString());
            continue;
        }
        Zone.CentreCm=FVector(Wall->CentreCm.X,Wall->CentreCm.Y,Zone.CentreCm.Z);
    }
    // zone_attach (before the zones settle): a release's zones, bags and traps stick to the first body that touches one of
    // them, its owner too (a body the release strikes touches them first, OnRouteHit), and ride it while it lives.
    const auto Attaching=[](const TSharedPtr<FLDCombatCastLedger>& Ledger)
    { return Ledger.IsValid() && Ledger->Route(ELDDemoEffectOp::ZoneAttach)!=nullptr; };
    // The nearest live body in sight whose capsule reaches within ReachCm of the creation claims an unclaimed release.
    // NearestOf gives the creation's point nearest a foot: the gap is measured to it and sight is checked from it.
    const auto ClaimBy=[this,&Error](FLDCombatCastLedger& Ledger, double ReachCm, const auto& NearestOf)
    {
        if (Ledger.AttachTo.Victim.EntityId.IsValid()) { return true; }
        double Best=TNumericLimits<double>::Max();
        for (const auto& Pair : Bodies)
        {
            const ALDCharacter* Actor=Pair.Key.Get();
            if (!Actor || Pair.Value.bPendingDeath) { continue; }
            const FVector Foot=FootOf(*Actor);
            const FVector Near=NearestOf(Foot);
            const double Gap=FVector::Dist2D(Foot,Near)-Actor->GetCapsuleComponent()->GetScaledCapsuleRadius();
            if (Gap>ReachCm || Gap>=Best) { continue; }
            bool bSees=false;
            if (!AreaSees(Near,Foot,bSees,Error)) { Error=TEXT("Creation attach: ")+Error; return false; }
            if (bSees) { Best=Gap; Ledger.AttachTo={Pair.Value.Victim,Pair.Value.Identity}; }
        }
        return true;
    };
    const auto Claim=[&ClaimBy](FLDCombatCastLedger& Ledger, const FVector& Centre, double ReachCm)
    { return ClaimBy(Ledger,ReachCm,[&Centre](const FVector&){ return Centre; }); };
    const auto Rider=[this](const FLDCombatCastLedger& Ledger) -> ALDCharacter*
    {
        if (!Ledger.AttachTo.Victim.EntityId.IsValid()) { return nullptr; }
        ALDCharacter* Actor=nullptr;
        const FLDBodyCombatState* Body=FindBody(Ledger.AttachTo,&Actor);
        return Body && !Body->bPendingDeath ? Actor : nullptr;
    };
    // The step a release first rides its body: the body and each of its creations show it once.
    const auto Stuck=[this,NowMs](FLDCombatCastLedger& Ledger, const FGuid& Key, const FVector& From)
    {
        if (Ledger.AttachCuedAtMs>=0 && Ledger.AttachCuedAtMs!=NowMs) { return; }
        if (Ledger.AttachCuedAtMs<0)
        {
            Ledger.AttachCuedAtMs=NowMs;
            if (FLDBodyCombatState* Host=FindBody(Ledger.AttachTo)) { CueBody(*Host,LDObservation::EventAttached,NowMs); }
        }
        CueCreation(Key,LDObservation::CueAttached,From,NowMs);
    };
    for (FLDCombatZone& Zone : Zones)
    {
        if (!Zone.bAttach || !Attaching(Zone.CastLedger)) { continue; }
        if (!Claim(*Zone.CastLedger,Zone.CentreCm,Zone.RadiusCm)) { return false; }
        const ALDCharacter* On=Rider(*Zone.CastLedger);
        if (!On) { continue; }
        Stuck(*Zone.CastLedger,Zone.ObservedKey.IsValid() ? Zone.ObservedKey : Zone.EffectId,Zone.CentreCm);
        Zone.CentreCm=FootOf(*On);
    }
    // A trap rides under its rider's feet until it goes off.
    for (FLDCombatGroundEffect& Trap : GroundEffects)
    {
        if (!Trap.bTrap || !Attaching(Trap.Payload.CastLedger)) { continue; }
        if (!Claim(*Trap.Payload.CastLedger,Trap.CentreCm,Trap.InnerRadiusCm)) { return false; }
        if (const ALDCharacter* On=Rider(*Trap.Payload.CastLedger))
        {
            Stuck(*Trap.Payload.CastLedger,Trap.ObservedKey.IsValid() ? Trap.ObservedKey : Trap.Payload.EffectId,Trap.CentreCm);
            Trap.CentreCm=FootOf(*On);
        }
    }
    // A tape rides with its middle on its rider's feet.
    for (FLDCombatTape& Line : Tapes)
    {
        if (!Attaching(Line.CastLedger)) { continue; }
        const FVector Middle=(Line.A+Line.B)*.5;
        // A body touching the line anywhere along its length claims it.
        const FVector A=Line.A,B=Line.B;
        const auto OnLine=[&A,&B](const FVector& Foot)
        {
            const FVector Plan=FMath::ClosestPointOnSegment(FVector(Foot.X,Foot.Y,0),FVector(A.X,A.Y,0),FVector(B.X,B.Y,0));
            const double T=FVector::Dist2D(A,B)>UE_KINDA_SMALL_NUMBER ? FVector::Dist2D(A,Plan)/FVector::Dist2D(A,B) : 0.;
            return FMath::Lerp(A,B,T);
        };
        if (!ClaimBy(*Line.CastLedger,0.,OnLine)) { return false; }
        if (const ALDCharacter* On=Rider(*Line.CastLedger))
        {
            Stuck(*Line.CastLedger,Line.EffectId,Middle);
            const FVector Shift=FootOf(*On)-Middle;
            Line.A+=Shift;
            Line.B+=Shift;
        }
    }
    // A bag rides beside its rider, touching it on the side it stood.
    for (FLDCombatBag& Bag : Bags)
    {
        if (Bag.bEscort || !Attaching(Bag.Payload.CastLedger)) { continue; }
        // Touching it counts: a body pressed against a wall stands at its surface, give or take the movement's skin.
        if (!ClaimBy(*Bag.Payload.CastLedger,Bag.BodyRadiusCm+2.,[&Bag](const FVector& Foot){ return BagNearest(Bag,Foot); })) { return false; }
        const ALDCharacter* On=Rider(*Bag.Payload.CastLedger);
        if (!On) { continue; }
        Stuck(*Bag.Payload.CastLedger,Bag.ObservedKey,Bag.CentreCm);
        const FVector Foot=FootOf(*On);
        // A wall rides with its body line beside the rider (its centre keeps its offset along the line).
        const FVector Line=BagNearest(Bag,Foot);
        FVector Side=FVector(Line.X-Foot.X,Line.Y-Foot.Y,0).GetSafeNormal();
        if (Side.IsNearlyZero()) { Side=-On->GetActorForwardVector().GetSafeNormal2D(); }
        Bag.CentreCm=Foot+(Bag.CentreCm-Line)+Side*(Bag.BodyRadiusCm+On->GetCapsuleComponent()->GetScaledCapsuleRadius());
        ShapeBagBlocker(Bag);
        // Its rider (and whoever it is carried onto) is not held by it.
        GhostBodiesInBag(Bag);
    }
    return true;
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
        { Consider(BagNearest(Bag,Foot),Bag.BodyRadiusCm+BlinkStandOffCm); }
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
    // A flight of the release still in the air, and a body its push is still carrying.
    for (const FLDCombatProjectile& Flight : Projectiles)
    {
        if (Flight.EffectId!=EffectId || Flight.SourceEntity!=Body.Victim.EntityId) { continue; }
        const FVector Heading=Flight.Direction.GetSafeNormal2D();
        Consider(FVector(Flight.OriginCm.X+Heading.X*Flight.TravelledCm,Flight.OriginCm.Y+Heading.Y*Flight.TravelledCm,Flight.OriginCm.Z),
            BlinkStandOffCm);
    }
    for (const auto& Pair : Bodies)
    {
        const ALDCharacter* Knocked=Pair.Key.Get();
        if (!Knocked || Pair.Value.bPendingDeath || &Pair.Value==&Body
            || !Pair.Value.Knockbacks.ContainsByPredicate([&](const FLDCombatRoot& Row)
            { return Row.EffectId==EffectId && Row.SourceEntity==Body.Victim.EntityId; })) { continue; }
        Consider(FootOf(*Knocked),Knocked->GetCapsuleComponent()->GetScaledCapsuleRadius()+BlinkStandOffCm);
    }
    // Every live body the release pushed stays an anchor for the window, long after its slide ended.
    if (const FLDBodyCombatState::FBlinkBack* Row=Body.BlinkBacks.FindByPredicate([&EffectId](const FLDBodyCombatState::FBlinkBack& Each)
        { return Each.EffectId==EffectId; }))
    {
        for (const FLDCombatBodyRef& Ref : Row->Knocked)
        {
            ALDCharacter* Knocked=nullptr;
            const FLDBodyCombatState* Pushed=FindBody(Ref,&Knocked);
            if (!Pushed || !Knocked || Pushed->bPendingDeath || Pushed==&Body) { continue; }
            Consider(FootOf(*Knocked),Knocked->GetCapsuleComponent()->GetScaledCapsuleRadius()+BlinkStandOffCm);
        }
    }
    if (!Spot.IsSet()) { return false; }
    OutSpot=Spot.GetValue();
    return true;
}

void ALDCombatDirector::NoteBlinkAnchor(const FGuid& SourceEntity, const FGuid& EffectId, int64 AtMs, const FLDBodyCombatState* Knocked)
{
    if (!SourceEntity.IsValid() || !EffectId.IsValid()) { return; }
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Caster=Pair.Value;
        if (Caster.bPendingDeath || Caster.Victim.EntityId!=SourceEntity) { continue; }
        FLDBodyCombatState::FBlinkBack* Row=Caster.BlinkBacks.FindByPredicate([&EffectId](const FLDBodyCombatState::FBlinkBack& Each)
        { return Each.EffectId==EffectId; });
        if (!Row) { return; }
        if (Knocked && Knocked!=&Caster && !Knocked->bPendingDeath)
        {
            const FLDCombatBodyRef Ref{Knocked->Victim,Knocked->Identity};
            if (Ref.IsValid()) { Row->Knocked.AddUnique(Ref); }
        }
        const int64 Until=AtMs+Row->WindowMs;
        if (Until>Row->UntilMs)
        {
            Row->UntilMs=Until;
            ++Caster.StateRevision;
            MarkViewChanged(Caster.Victim.EntityId);
        }
        return;
    }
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
