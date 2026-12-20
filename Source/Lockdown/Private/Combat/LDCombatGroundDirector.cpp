#include "Combat/LDCombatDirector.h"
#include "Framework/LDPacingTypes.h"
#include "LDPropHits.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDGameMode.h"
#include "Vision/LDViewTypes.h"

// Spec §8.3 ground states (docs/systems/COMBAT_AND_GROWTH.md "地面状态"): puddle, ice, fire, miasma and field.
// They harm only their owner's enemies, never block, hide or collide, convert when an element lands inside, and are
// public (LDWorldViewRelay sends every live one with its owner's seat). Ice is an authoritative movement parameter: its
// enemies accelerate and brake at GROUND.IceAccelScale and their knockbacks and dashes go GROUND.IceDisplacementScale as far.
namespace LDCombatGroundDetail
{
    FLDCombatHit GroundHit(const FLDElementApplier& GroundOwner, const FLDCombatBodyRef& Target, int64 BaseP2)
    {
        FLDCombatHit Hit;
        Hit.HitId=FGuid::NewGuid();
        Hit.EffectId=FGuid::NewGuid();
        Hit.Target=Target;
        Hit.SourceBody=GroundOwner.SourceBody;
        Hit.SourceEntity=GroundOwner.SourceEntity;
        Hit.CreditOwner=GroundOwner.CreditOwner;
        Hit.Source=GroundOwner.Source;
        Hit.HitClass=ELDCombatHitClass::Ability;
        Hit.BaseP2=BaseP2;
        Hit.bStatusSettle=true;
        Hit.bPeriodic=true;
        return Hit;
    }

    // The planar reach of a ground state from its centre (its bounding circle).
    double Reach(const FLDGroundState& Ground)
    {
        return Ground.HalfLengthCm>0 ? Ground.HalfLengthCm+Ground.RadiusCm : Ground.RadiusCm;
    }
}

bool ALDCombatDirector::SpawnGround(ELDGroundStateKind Kind, const FLDElementApplier& GroundOwner, const FVector& Centre, int64 NowMs,
    FString& Error, double RadiusCm, int64 LifeMs, const FVector2D& Heading, double HalfLengthCm, double AngleDegrees,
    int64 VulnerableBp, int64 AttackSlowBp)
{
    if (Kind==ELDGroundStateKind::None) { return true; }
    FLDGroundTerms Terms;
    if (!GroundTerms(Terms,Error)) { return false; }
    const FLDGroundKindTerms& KindTerms=Terms.Of(Kind);
    FLDGroundState Ground;
    Ground.Kind=Kind;
    Ground.Owner=GroundOwner;
    Ground.CentreCm=Centre;
    Ground.RadiusCm=RadiusCm>0 ? RadiusCm : KindTerms.RadiusCm;
    Ground.Heading=Heading.IsNearlyZero() ? FVector2D(1,0) : Heading.GetSafeNormal();
    Ground.HalfLengthCm=FMath::Max(HalfLengthCm,0.);
    Ground.AngleDegrees=FMath::Clamp(AngleDegrees,0.,360.);
    Ground.VulnerableBp=VulnerableBp;
    Ground.AttackSlowBp=AttackSlowBp;
    Ground.StartMs=NowMs;
    const int64 Life=LifeMs>0 ? LifeMs : KindTerms.LifeMs;
    if (!FMath::IsFinite(Ground.RadiusCm) || Ground.RadiusCm<=0
        || !GroundLifeEndMs(NowMs,Life,Ground.ExpiresAtMs,Error)
        || !LDMatchLifecycle::AddDurationMs(NowMs,KindTerms.TickMs,Ground.NextTickMs,Error))
    {
        if (Error.IsEmpty()) { Error=TEXT("A ground state needs a positive radius and life."); }
        return false;
    }
    // A skill keeps one live instance of each ground kind it places (Y12: one more per copy); then the caps evict the oldest
    // of the owner and of the map so this one fits.
    if (GroundOwner.Source.Kind==ELDCombatSourceKind::Learned && GroundOwner.EffectId.IsValid())
    {
        int32 Allowed=1;
        if (const FLDBodyCombatState* Body=FindBody(GroundOwner.SourceBody); Body && !Body->bPendingDeath)
        {
            TArray<FLDPassiveEffectRef> Stalls;
            if (!HostedOn(Body->AttributeProjection,ELDDemoEffectOp::DoubleStall,GroundOwner.Source,Stalls,Error)) { return false; }
            Allowed+=Stalls.Num();
        }
        TArray<int32> Same;
        for (int32 Index=0; Index<GroundStates.Num(); ++Index)
        {
            const FLDGroundState& Live=GroundStates[Index];
            if (Live.Owner.SourceEntity==GroundOwner.SourceEntity && Live.Source==GroundOwner.Source && Live.Kind==Kind
                && Live.Source.Kind==ELDCombatSourceKind::Learned)
            { Same.Add(Index); }
        }
        Same.Sort([this](int32 Left, int32 Right) { return GroundStates[Left].CreatedSerial<GroundStates[Right].CreatedSerial; });
        TArray<int32> Drop;
        for (int32 Index=0; Index<=Same.Num()-Allowed; ++Index) { Drop.Add(Same[Index]); }
        Drop.Sort([](int32 Left, int32 Right) { return Left>Right; });
        for (const int32 Index : Drop) { GroundStates.RemoveAt(Index); }
        Ground.Source=GroundOwner.Source;
    }
    TArray<int32> Evicted;
    LDCombatElements::GroundEvictions(GroundStates,GroundOwner.SourceEntity,Terms.MaxPerOwner,Terms.MaxTotal,Evicted);
    for (const int32 Index : Evicted)
    {
        UE_LOG(LogLDCombat,Log,TEXT("LD_GROUND_EVICT t=%lld id=%u kind=%s owner=%s"),NowMs,GroundStates[Index].Id,
            LDCombatElements::GroundName(GroundStates[Index].Kind),*LDLog::Id(GroundStates[Index].Owner.SourceEntity));
        GroundStates.RemoveAt(Index);
    }
    // The public id is one byte on the wire: the next free one among the live states (at most 40 live, so one is free).
    do { NextGroundId=NextGroundId%255+1; }
    while (GroundStates.ContainsByPredicate([this](const FLDGroundState& Live) { return Live.Id==NextGroundId; }));
    Ground.Id=NextGroundId;
    Ground.CreatedSerial=++NextAreaSerial;
    UE_LOG(LogLDCombat,Log,TEXT("LD_GROUND t=%lld id=%u kind=%s owner=%s via=%s centre=%s radius=%.0f life=%lld"),NowMs,Ground.Id,
        LDCombatElements::GroundName(Kind),*LDLog::Id(GroundOwner.SourceEntity),*LDLog::Source(GroundOwner.Source),*Centre.ToString(),
        Ground.RadiusCm,Life);
    // Spec §6.5: a ground state left by a chain's effect is one step of it.
    ChainStep(GroundOwner.SourceEntity,LDChain::GroundStep(LDCombatElements::GroundName(Kind)),NowMs);
    GroundStates.Add(MoveTemp(Ground));
    return true;
}

bool ALDCombatDirector::ConvertGroundAt(const FVector& Foot, ELDCombatElement Incoming, const FLDElementApplier& Applier,
    int64 NowMs, FString& Error)
{
    using namespace LDCombatGroundDetail;
    if (Incoming==ELDCombatElement::None || GroundStates.IsEmpty()) { return true; }
    FLDGroundTerms Terms;
    FLDElementTerms Elements;
    if (!GroundTerms(Terms,Error) || !ElementTerms(Elements,Error)) { return false; }
    // Snapshot the states that contain the landing point: a conversion may add fog and bursts.
    TArray<uint32> Hits;
    for (const FLDGroundState& Ground : GroundStates)
    {
        if (Ground.ExpiresAtMs>NowMs && LDCombatElements::GroundConversion(Ground.Kind,Incoming).Any()
            && LDCombatElements::GroundContains(Ground,Foot)) { Hits.Add(Ground.Id); }
    }
    for (const uint32 Id : Hits)
    {
        const int32 Index=GroundStates.IndexOfByPredicate([Id](const FLDGroundState& Row) { return Row.Id==Id; });
        if (Index==INDEX_NONE) { continue; }
        const FLDGroundState Before=GroundStates[Index];
        const LDCombatElements::FGroundConversion Conversion=LDCombatElements::GroundConversion(Before.Kind,Incoming);
        if (!Conversion.Any()) { continue; }
        // A converted state belongs to whoever landed the element.
        if (Conversion.Becomes!=ELDGroundStateKind::None)
        {
            const FLDGroundKindTerms& Into=Terms.Of(Conversion.Becomes);
            FLDGroundState& Ground=GroundStates[Index];
            Ground.Kind=Conversion.Becomes;
            Ground.Owner=Applier;
            Ground.Source=FLDCombatSourceRef();
            Ground.VulnerableBp=0;
            Ground.AttackSlowBp=0;
            ++Ground.Version;
            if (!GroundLifeEndMs(NowMs,Into.LifeMs,Ground.ExpiresAtMs,Error)
                || !LDMatchLifecycle::AddDurationMs(NowMs,Into.TickMs,Ground.NextTickMs,Error)) { return false; }
        }
        if (Conversion.bFog)
        {
            Fogs.RemoveAll([&Applier](const FLDCombatFog& Fog) { return Fog.Owner.SourceEntity==Applier.SourceEntity; });
            FLDCombatFog& Fog=Fogs.AddDefaulted_GetRef();
            Fog.EffectId=FGuid::NewGuid();
            Fog.Owner=Applier;
            Fog.CentreCm=Before.CentreCm;
            Fog.RadiusCm=Elements.FogRadiusCm;
            Fog.StartMs=NowMs;
            Fog.NextPulseMs=NowMs;
            if (!LDMatchLifecycle::AddDurationMs(NowMs,Elements.FogMs,Fog.EndMs,Error)) { return false; }
        }
        if (Conversion.bBurst)
        {
            // Miasma + fire: everyone inside takes MethaneRatio x R (one methane blast), credited to the element's applier.
            const int64 R=LDCombatElements::ReactionDamageP2(Applier,Elements);
            const int64 Amount=LDCombatElements::ScaledP2(R,Elements.MethaneRatioBp);
            TArray<FLDCombatBodyRef> Inside;
            if (!CollectAreaTargets(Before.CentreCm,Reach(Before),FindBody(Applier.SourceBody),Applier.SourceEntity,Inside,Error))
            { Error=TEXT("Ground burst: ")+Error; return false; }
            for (const FLDCombatBodyRef& Ref : Inside)
            {
                ALDCharacter* Actor=nullptr;
                if (!FindBody(Ref,&Actor) || !Actor || !LDCombatElements::GroundContains(Before,FootOf(*Actor))) { continue; }
                FLDCombatHit Burst=GroundHit(Applier,Ref,Amount);
                Burst.bPeriodic=false;
                Burst.ReactionKind=ELDCombatReaction::Methane;
                Burst.GroundKind=uint8(Before.Kind);
                PendingHits.Add(MoveTemp(Burst));
            }
        }
        UE_LOG(LogLDCombat,Log,TEXT("LD_GROUND_CONVERT t=%lld id=%u from=%s element=%s into=%s by=%s fog=%d burst=%d vanish=%d"),
            NowMs,Before.Id,LDCombatElements::GroundName(Before.Kind),LDCombatElements::ElementName(Incoming),
            LDCombatElements::GroundName(Conversion.Becomes),*LDLog::Id(Applier.SourceEntity),Conversion.bFog,
            Conversion.bBurst,Conversion.bVanishes);
        if (Conversion.bVanishes)
        {
            const int32 Gone=GroundStates.IndexOfByPredicate([Id](const FLDGroundState& Row) { return Row.Id==Id; });
            if (Gone!=INDEX_NONE) { GroundStates.RemoveAt(Gone); }
        }
    }
    return true;
}

int64 ALDCombatDirector::NextGroundDueMs(int64 NowMs) const
{
    int64 Due=MAX_int64;
    for (const FLDGroundState& Ground : GroundStates)
    {
        if (Ground.NextTickMs>NowMs && Ground.NextTickMs<Ground.ExpiresAtMs) { Due=FMath::Min(Due,Ground.NextTickMs); }
        if (Ground.ExpiresAtMs>NowMs) { Due=FMath::Min(Due,Ground.ExpiresAtMs); }
    }
    return Due;
}

bool ALDCombatDirector::GroundLifeEndMs(int64 NowMs, int64 LifeMs, int64& OutMs, FString& Error) const
{
    return LDMatchLifecycle::AddDurationMs(NowMs,LifeMs,OutMs,Error);
}

bool ALDCombatDirector::AdvanceGround(int64 NowMs, FString& Error)
{
    using namespace LDCombatGroundDetail;
    FLDGroundTerms Terms;
    FLDElementTerms Elements;
    if (!GroundTerms(Terms,Error) || !ElementTerms(Elements,Error)) { return false; }
    // Ticks due by now, taken from a snapshot: a tick's element may convert, move or end other states.
    TArray<FLDGroundState> Due;
    for (FLDGroundState& Ground : GroundStates)
    {
        const FLDGroundKindTerms& Kind=Terms.Of(Ground.Kind);
        while (Ground.NextTickMs<=NowMs && Ground.NextTickMs<Ground.ExpiresAtMs)
        {
            Due.Add(Ground);
            if (!LDMatchLifecycle::AddDurationMs(Ground.NextTickMs,Kind.TickMs,Ground.NextTickMs,Error)) { return false; }
        }
    }
    GroundStates.RemoveAll([NowMs](const FLDGroundState& Ground) { return Ground.ExpiresAtMs<=NowMs; });
    for (const FLDGroundState& Ground : Due)
    {
        if (Ground.Kind==ELDGroundStateKind::Ice) { continue; }
        TArray<FLDCombatBodyRef> Inside;
        if (!CollectAreaTargets(Ground.CentreCm,Reach(Ground),FindBody(Ground.Owner.SourceBody),Ground.Owner.SourceEntity,Inside,Error))
        { Error=TEXT("Ground tick: ")+Error; return false; }
        const int64 R=LDCombatElements::ReactionDamageP2(Ground.Owner.Level,Ground.Owner.SourceAPP2,Elements);
        if ((Ground.Kind==ELDGroundStateKind::Fire || Ground.Kind==ELDGroundStateKind::Field)
            && Ground.Owner.SourceBody.IsValid() && Ground.Owner.SourceBody.Victim.Kind==ELDVictimKind::Contender)
        {
            LDPropHits::SweepArea(*GetWorld(),Ground.CentreCm,FGuid::NewGuid(),[&Ground](const FVector& Near)
            { return LDCombatElements::GroundContains(Ground,Near); },false,Ground.Owner.CreditOwner);
        }
        for (const FLDCombatBodyRef& Ref : Inside)
        {
            ALDCharacter* Actor=nullptr;
            FLDBodyCombatState* Body=FindBody(Ref,&Actor);
            if (!Body || !Actor || Body->bPendingDeath || !LDCombatElements::GroundContains(Ground,FootOf(*Actor))) { continue; }
            // Due holds the state as it was before its schedule moved on: NextTickMs is this tick's own time.
            if (!LDCombatElements::TakeGroundTouch(Body->GroundTouches,Ground.Owner.SourceEntity,uint8(Ground.Kind),Ground.NextTickMs,
                Terms.Of(Ground.Kind).TickMs)) { continue; }
            switch (Ground.Kind)
            {
            case ELDGroundStateKind::Field:
                PendingHits.Add(GroundHit(Ground.Owner,Ref,LDCombatElements::ScaledP2(R,Terms.FieldRatioBp)));
                PendingHits.Last().GroundKind=uint8(Ground.Kind);
                break;
            case ELDGroundStateKind::Miasma:
                // N3 A1: its enemies attack slower while inside.
                if (Ground.AttackSlowBp>0)
                {
                    FLDCombatSlow Slow;
                    Slow.EffectId=FGuid::NewGuid();
                    Slow.SourceEntity=Ground.Owner.SourceEntity;
                    Slow.RatioBp=Ground.AttackSlowBp;
                    if (!LDMatchLifecycle::AddDurationMs(NowMs,Terms.Of(Ground.Kind).TickMs,Slow.ExpiresAtMs,Error)) { return false; }
                    LDTactical::ApplySlow(Body->AttackSlows,Slow,NowMs);
                }
                break;
            default: break;
            }
            const ELDCombatElement Element=LDCombatElements::GroundElement(Ground.Kind);
            // P4-D: a street prop's water never freezes a body (a hard control).
            const bool bPropFreeze=IsPropGround(Ground)
                && LDCombatElements::ReactionOf(ElementOfBody(*Body,NowMs),Element)==ELDCombatReaction::Freeze;
            if (Element!=ELDCombatElement::None && !bPropFreeze
                && !ApplyElement(*Body,Element,Ground.Owner,Element==ELDCombatElement::Fire ? Terms.FireBurnStacks : 0,FGuid::NewGuid(),
                    NowMs,Error)) { return false; }
        }
    }
    // Ice contact (the movement parameter) and Y23's standing start, read from every living body's foot now. Under 路面结冰
    // every field body moves as on an enemy's ice everywhere.
    const ILDLifeAuthority* Mode=Authority();
    const bool bIceDay=Mode && Mode->HasDaily(ELDDailyModifier::Ice);
    const bool bHideDay=Mode && Mode->HasDaily(ELDDailyModifier::HideAndSeek);
    const FLDDemoContentSnapshot* Content=Catalog();
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        ALDCharacter* Actor=Pair.Key.Get();
        if (!Actor || Body.bPendingDeath)
        {
            Body.bOnEnemyIce=false;
            Body.bIceDay=false;
            Body.bDailyHidden=false;
            Body.bHasDailyStillFoot=false;
            Body.TurfSinceMs=0;
            continue;
        }
        const FVector Foot=FootOf(*Actor);
        const bool bDay=bIceDay && !Body.bSuspended
            && (Body.Victim.Kind!=ELDVictimKind::Contender || !Mode->IsInRestSpace(Body.Victim.EntityId));
        bool bIce=bDay, bTurf=false;
        if (bDay!=Body.bIceDay) { Body.bIceDay=bDay; MarkViewChanged(Body.Victim.EntityId); }
        for (const FLDGroundState& Ground : GroundStates)
        {
            if (!LDCombatElements::GroundContains(Ground,Foot)) { continue; }
            if (Ground.Owner.SourceEntity==Body.Victim.EntityId) { bTurf=true; }
            else if (Ground.Kind==ELDGroundStateKind::Ice) { bIce=true; }
        }
        if (bIce!=Body.bOnEnemyIce)
        {
            Body.bOnEnemyIce=bIce;
            MarkViewChanged(Body.Victim.EntityId);
        }
        // 捉迷藏: still for DAILY.HideStill hides a field contender from enemies; a step, a release or damage taken shows him
        // for DAILY.HideReveal.
        bool bHideNow=false;
        if (bHideDay && Content && Body.Victim.Kind==ELDVictimKind::Contender && !Body.bSuspended && !Mode->IsInRestSpace(Body.Victim.EntityId))
        {
            const auto& D=Content->Get().Parameters.Daily;
            if (!Body.bHasDailyStillFoot || FVector::Dist2D(Foot,Body.DailyStillFootCm)>4.)
            {
                Body.DailyStillFootCm=Foot;
                Body.bHasDailyStillFoot=true;
                Body.DailyMovedAtMs=NowMs;
            }
            bHideNow=LDPacing::DailyHidden(NowMs,Body.DailyMovedAtMs,Body.Cues.ReleasedAtMs,
                Body.Cues.LastHitId.IsValid() ? Body.Cues.LastHitAtMs : int64(-1),D.HideStillMs,D.HideRevealMs);
        }
        else { Body.bHasDailyStillFoot=false; }
        if (bHideNow!=Body.bDailyHidden)
        {
            Body.bDailyHidden=bHideNow;
            MarkViewChanged(Body.Victim.EntityId);
            UE_LOG(LogLDCombat,Log,TEXT("LD_DAILY_HIDE t=%lld contender=%s hidden=%d"),NowMs,*LDLog::Id(Body.Victim.EntityId),bHideNow ? 1 : 0);
        }
        if (!bTurf) { Body.TurfSinceMs=0; }
        else if (Body.TurfSinceMs==0) { Body.TurfSinceMs=NowMs; }
    }
    return true;
}

void ALDCombatDirector::GroundFactors(const FLDBodyCombatState& Source, const FLDBodyCombatState& Target, TArray<FLDDamageFactor>& Out) const
{
    const ILDLifeAuthority* Mode=Authority();
    ALDCharacter* TargetActor=ActorOf(Target);
    if (!Mode || !TargetActor) { return; }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    // N1 A1: the owner's damage on an enemy standing on its own ice (the strongest of its states there).
    const FVector Foot=FootOf(*TargetActor);
    int64 Vulnerable=0;
    for (const FLDGroundState& Ground : GroundStates)
    {
        if (Ground.VulnerableBp>0 && Ground.Owner.SourceEntity==Source.Victim.EntityId && LDCombatElements::GroundContains(Ground,Foot))
        { Vulnerable=FMath::Max(Vulnerable,Ground.VulnerableBp); }
    }
    if (Vulnerable>0) { Out.Add({FName(TEXT("ground_vulnerable")),Vulnerable}); }
    // Y23: every full interval its holder has stood on its own ground state (copies add their step).
    if (Source.TurfSinceMs>0)
    {
        TArray<FLDPassiveEffectRef> Turf;
        FString Ignored;
        if (!const_cast<ALDCombatDirector*>(this)->CollectPassiveEffects(Source.AttributeProjection,ELDDemoEffectOp::GroundGrowth,Turf,Ignored))
        { return; }
        for (const FLDPassiveEffectRef& Ref : Turf)
        {
            const int64 Steps=Ref.Effect.IntervalMs>0 ? (NowMs-Source.TurfSinceMs)/Ref.Effect.IntervalMs : 0;
            if (Steps>0) { Out.Add({Ref.Key,Steps*Ref.Effect.RatioBp}); }
        }
    }
}

bool ALDCombatDirector::RelocateNewestGround(const FLDBodyCombatState& GroundOwner, const FVector& Foot, int64 NowMs, FString& Error)
{
    // The newest not yet moved ground state, zone or trap of the owner (creation order across all three).
    FLDGroundState* Ground=nullptr;
    FLDCombatZone* Zone=nullptr;
    FLDCombatGroundEffect* Trap=nullptr;
    uint64 Newest=0;
    for (FLDGroundState& Row : GroundStates)
    {
        if (Row.Owner.SourceEntity==GroundOwner.Victim.EntityId && !Row.bRelocated && Row.ExpiresAtMs>NowMs && Row.CreatedSerial>Newest)
        { Newest=Row.CreatedSerial; Ground=&Row; Zone=nullptr; Trap=nullptr; }
    }
    for (FLDCombatZone& Row : Zones)
    {
        if (Row.SourceEntity==GroundOwner.Victim.EntityId && !Row.bRelocated && Row.EndMs>NowMs && Row.CreatedSerial>Newest)
        { Newest=Row.CreatedSerial; Zone=&Row; Ground=nullptr; Trap=nullptr; }
    }
    for (FLDCombatGroundEffect& Row : GroundEffects)
    {
        if (Row.bTrap && !Row.bTriggered && Row.Payload.SourceEntity==GroundOwner.Victim.EntityId && !Row.bRelocated
            && Row.CreatedSerial>Newest)
        { Newest=Row.CreatedSerial; Trap=&Row; Ground=nullptr; Zone=nullptr; }
    }
    // Bags and link_line stakes count too.
    FLDCombatBag* Placed=nullptr;
    for (FLDCombatBag& Row : Bags)
    {
        if (!Row.bEscort && Row.HpP2>0 && Row.Payload.SourceEntity==GroundOwner.Victim.EntityId && !Row.bRelocated
            && Row.CreatedSerial>Newest)
        { Newest=Row.CreatedSerial; Placed=&Row; Ground=nullptr; Zone=nullptr; Trap=nullptr; }
    }
    const TCHAR* What=Ground ? TEXT("ground") : Zone ? TEXT("zone") : Trap ? TEXT("trap") : Placed ? TEXT("bag") : nullptr;
    if (!What) { return true; }
    if (Ground) { Ground->CentreCm=Foot; Ground->bRelocated=true; ++Ground->Version; }
    if (Zone)
    {
        CueCreation(Zone->ObservedKey.IsValid() ? Zone->ObservedKey : Zone->EffectId,LDObservation::CueMoved,Zone->CentreCm,NowMs);
        Zone->CentreCm=Foot; Zone->bRelocated=true;
    }
    if (Trap)
    {
        CueCreation(Trap->ObservedKey.IsValid() ? Trap->ObservedKey : Trap->Payload.EffectId,LDObservation::CueMoved,Trap->CentreCm,NowMs);
        Trap->CentreCm=Foot; Trap->bRelocated=true;
    }
    if (Placed)
    {
        CueCreation(Placed->ObservedKey,LDObservation::CueMoved,Placed->CentreCm,NowMs);
        Placed->CentreCm=Foot;
        Placed->SlideLeftCm=0;
        Placed->bRelocated=true;
        ShapeBagBlocker(*Placed);
        // It lands on its owner's dash end: the bodies it now covers walk out of it, as on placement.
        GhostBodiesInBag(*Placed);
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_GROUND_RELOCATE t=%lld owner=%s what=%s to=%s"),NowMs,*LDLog::Id(GroundOwner.Victim.EntityId),What,
        *Foot.ToString());
    Error.Reset();
    return true;
}

bool ALDCombatDirector::ReadObservedGround(TArray<FLDObservedGroundFact>& Out, FString& Error) const
{
    Out.Reset();
    const ILDLifeAuthority* Mode=Authority();
    if (!Mode) { Error=TEXT("Observed ground states require the current match."); return false; }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    for (const FLDGroundState& Ground : GroundStates)
    {
        if (Ground.ExpiresAtMs<=NowMs) { continue; }
        FLDObservedGroundFact& Fact=Out.AddDefaulted_GetRef();
        Fact.Id=Ground.Id;
        Fact.Kind=uint8(Ground.Kind);
        Fact.OwnerEntity=Ground.Owner.SourceEntity;
        // The owner's roster seat (its living body now, whichever life it is on).
        ALDCharacter* OwnerActor=nullptr;
        if (FindEntityBody(Ground.Owner.SourceEntity,&OwnerActor) && OwnerActor && Ground.Owner.SourceBody.Victim.Kind==ELDVictimKind::Contender)
        { Fact.OwnerSeat=OwnerActor->PresentationKey; }
        Fact.CentreCm=Ground.CentreCm;
        Fact.RadiusCm=float(Ground.RadiusCm);
        Fact.Heading=Ground.Heading;
        Fact.HalfLengthCm=float(Ground.HalfLengthCm);
        Fact.AngleDegrees=float(Ground.AngleDegrees);
        Fact.RemainingMs=uint32(FMath::Min<int64>(Ground.ExpiresAtMs-NowMs,MAX_uint32));
        Fact.LifeMs=uint32(FMath::Min<int64>(Ground.ExpiresAtMs-Ground.StartMs,MAX_uint32));
    }
    Error.Reset();
    return true;
}
