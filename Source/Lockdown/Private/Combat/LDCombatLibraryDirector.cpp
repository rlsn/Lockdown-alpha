#include "Combat/LDCombatDirector.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Combat/LDCombatElements.h"
#include "Components/CapsuleComponent.h"
#include "Core/LDLog.h"
#include "Engine/World.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDLifeAuthority.h"

// The r2 card library's runtime pieces: tapes, tethers, leaps, sliding and escort bags, following zones, flop, demolition and
// the answers of a stopped push (crash, transfer, rebound). Rules: docs/systems/COMBAT_AND_GROWTH.md#白板技能合成.

namespace LDCombatLibraryDetail
{
    double Cm(const FLDDemoRational& Value) { return Value.Denominator>0 ? double(Value.Numerator)/Value.Denominator : 0.; }

    // Whether the 2D segments P-Q and A-B cross.
    bool Crosses(const FVector& P, const FVector& Q, const FVector& A, const FVector& B)
    {
        const auto Side=[](const FVector& From, const FVector& To, const FVector& At)
        { return (To.X-From.X)*(At.Y-From.Y)-(To.Y-From.Y)*(At.X-From.X); };
        const double D1=Side(A,B,P), D2=Side(A,B,Q), D3=Side(P,Q,A), D4=Side(P,Q,B);
        return ((D1>0 && D2<0) || (D1<0 && D2>0)) && ((D3>0 && D4<0) || (D3<0 && D4>0));
    }

    FLDCombatHit Bare(const FGuid& EffectId, const FLDCombatBodyRef& Target, const FLDCombatBodyRef& From, const FGuid& Credit,
        const FLDCombatSourceRef& Source)
    {
        FLDCombatHit Hit;
        Hit.HitId=FGuid::NewGuid();
        Hit.EffectId=EffectId;
        Hit.Target=Target;
        Hit.SourceBody=From;
        Hit.SourceEntity=From.Victim.EntityId;
        Hit.CreditOwner=Credit;
        Hit.Source=Source;
        Hit.HitClass=ELDCombatHitClass::Ability;
        return Hit;
    }
}

bool ALDCombatDirector::ReleaseLibrary(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms,
    const FVector& OriginFoot, const FVector& TargetPoint, const FVector& Direction, const FGuid& EffectId, int64 NowMs, FString& Error)
{
    using namespace LDCombatLibraryDetail;
    const FLDDemoAbilityValues& Values=Terms.Values;
    const auto Find=[&Values](ELDDemoEffectOp Op)
    { return Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Row) { return Row.GetOp()==Op; }); };
    const FVector Aim=FVector(Direction.X,Direction.Y,0.).GetSafeNormal();
    const FGuid Credit=Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid();
    // ground_ice: ice where the release lands (along a flight's whole reach).
    if (const FLDDemoEffectDefinition* Ice=Find(ELDDemoEffectOp::GroundIce))
    {
        FLDElementApplier Applier;
        Applier.SourceEntity=Body.Victim.EntityId;
        Applier.SourceBody={Body.Victim,Body.Identity};
        Applier.CreditOwner=Credit;
        Applier.Source=Source;
        Applier.Level=GrowthLevelOf(Body);
        Applier.SourceAPP2=FMath::Max<int64>(Body.AttributeProjection.Final.APP2,0);
        Applier.EffectId=EffectId;
        const double Radius=Cm(Ice->RadiusCm);
        if (Terms.Target.Mode==ELDDemoTargetMode::DirectionProjectile && !Aim.IsNearlyZero())
        {
            double Reach=0;
            if (!CastRangeCm(Body,Terms.Target,Reach,Error)) { return false; }
            if (!SpawnGround(ELDGroundStateKind::Ice,Applier,OriginFoot+Aim*Reach*.5,NowMs,Error,Radius,Ice->DurationMs,
                FVector2D(Aim.X,Aim.Y),Reach*.5)) { return false; }
        }
        else
        {
            const FVector Centre=Terms.Target.Mode==ELDDemoTargetMode::Self ? OriginFoot : FVector(TargetPoint.X,TargetPoint.Y,OriginFoot.Z);
            if (!SpawnGround(ELDGroundStateKind::Ice,Applier,Centre,NowMs,Error,Radius,Ice->DurationMs)) { return false; }
        }
    }
    // tape: a line across the landing point, square to the throw.
    if (const FLDDemoEffectDefinition* Line=Find(ELDDemoEffectOp::Tape); Line && Terms.Target.Mode==ELDDemoTargetMode::GroundPoint)
    {
        const FVector Square=Aim.IsNearlyZero() ? FVector::RightVector : FVector(-Aim.Y,Aim.X,0.);
        const FVector Centre(TargetPoint.X,TargetPoint.Y,OriginFoot.Z);
        const double Half=Cm(Line->DistanceCm)*.5;
        FLDCombatTape& Laid=Tapes.AddDefaulted_GetRef();
        Laid.EffectId=EffectId;
        Laid.SourceBody={Body.Victim,Body.Identity};
        Laid.SourceEntity=Body.Victim.EntityId;
        Laid.CreditOwner=Credit;
        Laid.Source=Source;
        Laid.A=Centre-Square*Half;
        Laid.B=Centre+Square*Half;
        Laid.EndMs=NowMs+Line->DurationMs;
        Laid.StunMs=Line->SecondaryDurationMs;
        Laid.SlowBp=Line->RatioBp;
        Laid.SlowMs=Line->ExtraDurationMs;
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TAPE t=%lld owner=%s a=%s b=%s until=%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),
            *Laid.A.ToCompactString(),*Laid.B.ToCompactString(),Laid.EndMs);
    }
    return true;
}

bool ALDCombatDirector::AdvanceLibrary(int64 NowMs, FString& Error)
{
    using namespace LDCombatLibraryDetail;
    // zone_follow: a following zone stands on its owner's foot.
    for (FLDCombatZone& Zone : Zones)
    {
        if (!Zone.bFollow) { continue; }
        ALDCharacter* HolderActor=nullptr;
        const FLDBodyCombatState* Holder=FindBody(Zone.SourceBody,&HolderActor);
        if (Holder && HolderActor && !Holder->bPendingDeath)
        {
            Zone.CentreCm=FootOf(*HolderActor);
            // A following fan blows where its holder faces.
            if (Zone.PushCm>0)
            {
                const FVector Forward=HolderActor->GetActorForwardVector().GetSafeNormal2D();
                if (!Forward.IsNearlyZero()) { Zone.Facing=Forward; }
            }
        }
    }
    // Tapes: an enemy whose foot crossed the line since the last step trips it once.
    for (int32 Index=Tapes.Num()-1; Index>=0; --Index)
    {
        FLDCombatTape& Line=Tapes[Index];
        if (Line.EndMs<=NowMs) { Tapes.RemoveAt(Index); continue; }
        const FLDBodyCombatState* Layer=FindBody(Line.SourceBody);
        TArray<FLDCombatBodyRef> Near;
        if (!CollectAreaTargets((Line.A+Line.B)*.5,FVector::Dist2D(Line.A,Line.B)*.5+300.,Layer,Line.SourceEntity,Near,Error))
        { Error=TEXT("Tape: ")+Error; return false; }
        for (const FLDCombatBodyRef& Ref : Near)
        {
            ALDCharacter* WalkerActor=nullptr;
            const FLDBodyCombatState* Walker=FindBody(Ref,&WalkerActor);
            if (!Walker || !WalkerActor || Line.Tripped.Contains(Ref.Victim.EntityId)) { continue; }
            const FVector Foot=FootOf(*WalkerActor);
            if (const FVector* Before=Line.LastFoot.Find(Ref.Victim.EntityId); Before && Crosses(*Before,Foot,Line.A,Line.B))
            {
                Line.Tripped.Add(Ref.Victim.EntityId);
                FLDCombatHit Trip=Bare(FGuid::NewGuid(),Ref,Line.SourceBody,Line.CreditOwner,Line.Source);
                Trip.StunDurationMs=Line.StunMs;
                Trip.SlowBp=Line.SlowBp;
                Trip.SlowDurationMs=Line.SlowMs;
                PendingHits.Add(MoveTemp(Trip));
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TAPE_TRIP t=%lld owner=%s victim=%s"),NowMs,*LDLog::Id(Line.SourceEntity),
                    *LDLog::Id(Ref.Victim.EntityId));
            }
            Line.LastFoot.Add(Ref.Victim.EntityId,Foot);
        }
    }
    // Tethers: past the length both ends are dragged back, the lighter further; the tie breaks past its break length, on the
    // caster's hard control or on a death.
    for (int32 Index=Tethers.Num()-1; Index>=0; --Index)
    {
        FLDCombatTether& Tie=Tethers[Index];
        ALDCharacter* CasterActor=nullptr;
        ALDCharacter* TargetActor=nullptr;
        FLDBodyCombatState* Caster=FindBody(Tie.Caster,&CasterActor);
        FLDBodyCombatState* Tied=FindBody(Tie.Target,&TargetActor);
        const bool bAlive=Caster && Tied && CasterActor && TargetActor && !Caster->bPendingDeath && !Tied->bPendingDeath;
        const double Apart=bAlive ? FVector::Dist2D(FootOf(*CasterActor),FootOf(*TargetActor)) : 0.;
        if (!bAlive || Tie.EndMs<=NowMs || Apart>Tie.BreakCm || !Caster->Stuns.IsEmpty() || !Caster->Knockbacks.IsEmpty())
        {
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TETHER_END t=%lld caster=%s target=%s"),NowMs,*LDLog::Id(Tie.Caster.Victim.EntityId),
                *LDLog::Id(Tie.Target.Victim.EntityId));
            Tethers.RemoveAt(Index);
            continue;
        }
        if (Apart<=Tie.LengthCm || NowMs<Tie.NextPullMs) { continue; }
        Tie.NextPullMs=NowMs+TetherPullMs;
        const FVector CasterFoot=FootOf(*CasterActor), TargetFoot=FootOf(*TargetActor);
        const double CasterKeep=double(DisplacementKeepBp(*Caster,CasterFoot,NowMs)), TargetKeep=double(DisplacementKeepBp(*Tied,TargetFoot,NowMs));
        const double Excess=Apart-Tie.LengthCm;
        const FVector Toward=FVector(TargetFoot.X-CasterFoot.X,TargetFoot.Y-CasterFoot.Y,0.).GetSafeNormal();
        const auto Drag=[&](ALDCharacter& Who, const FVector& Way, double Distance)
        {
            auto* Move=Cast<ULDCharacterMovementComponent>(Who.GetCharacterMovement());
            FString DragError;
            if (Move && Distance>1. && !Move->StartDemoDash(Way,Distance,double(TetherPullMs)/1000.,DragError,true))
            { UE_LOG(LogLDCombat,Warning,TEXT("LD_COMBAT_TETHER_DRAG_REFUSED error=%s"),*DragError); }
        };
        Drag(*CasterActor,Toward,Excess*CasterKeep/FMath::Max(CasterKeep+TargetKeep,1.));
        // The tied body's drag is a forced push of the source skill: its push answers ride it.
        if (const double TargetCm=Excess*TargetKeep/FMath::Max(CasterKeep+TargetKeep,1.); TargetCm>1.)
        {
            const FLDCombatSourceRef Exit=Tie.CastLedger ? Tie.CastLedger->Exit : FLDCombatSourceRef();
            const FLDCombatHit Pull=RoutePush(Tie.CastLedger.Get(),Tie.EffectId,Tie.Target,Tie.Caster,
                Caster->Victim.Kind==ELDVictimKind::Contender ? Caster->Victim.EntityId : FGuid(),Exit,TargetCm,TetherPullMs);
            if (!ForcedPush(*TargetActor,*Tied,Pull,-Toward,true,NowMs,Error)) { Error=TEXT("Tether: ")+Error; return false; }
        }
    }
    // Leaps: the arc over everything between, landing on the walkable point it was aimed at.
    for (int32 Index=Leaps.Num()-1; Index>=0; --Index)
    {
        const FLDCombatLeap Arc=Leaps[Index];
        ALDCharacter* JumperActor=nullptr;
        const FLDBodyCombatState* Jumper=FindBody(Arc.Body,&JumperActor);
        auto* Move=JumperActor ? Cast<ULDCharacterMovementComponent>(JumperActor->GetCharacterMovement()) : nullptr;
        if (!Jumper || !JumperActor || !Move || Jumper->bPendingDeath)
        {
            if (Move) { Move->SetMovementMode(MOVE_Walking); }
            Leaps.RemoveAt(Index);
            continue;
        }
        const double Phase=FMath::Clamp(double(NowMs-Arc.StartMs)/double(FMath::Max<int64>(Arc.EndMs-Arc.StartMs,1)),0.,1.);
        const double Half=JumperActor->GetCapsuleComponent() ? JumperActor->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.;
        const FVector Foot=FMath::Lerp(Arc.From,Arc.To,Phase)+FVector(0,0,4.*LeapApexCm*Phase*(1.-Phase));
        JumperActor->SetActorLocation(Foot+FVector(0,0,Half),false,nullptr,ETeleportType::TeleportPhysics);
        // A teleport outside native motion (as a swap): the life's motion stream continues from the arc's foot.
        if (ALDGameMode* Mode=Core(); Mode && !Mode->RebaseBodyMotion(Arc.Body,NowMs,ELDCommitPhase::Effects,Error))
        { Error=TEXT("Leap: ")+Error; return false; }
        if (Phase>=1.)
        {
            Move->SetMovementMode(MOVE_Walking);
            Leaps.RemoveAt(Index);
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_LEAP_LAND t=%lld body=%s at=%s"),NowMs,*LDLog::Id(Arc.Body.Victim.EntityId),
                *Arc.To.ToCompactString());
        }
    }
    // Bags: an escort follows behind its owner; a sliding bag moves on, stopped by static geometry, pushing who it meets.
    UWorld* World=GetWorld();
    for (FLDCombatBag& Bag : Bags)
    {
        ALDCombatBagBlocker* Blocker=Cast<ALDCombatBagBlocker>(Bag.Blocker.Get());
        if (Bag.bEscort)
        {
            ALDCharacter* Keeper=nullptr;
            const FLDBodyCombatState* KeeperBody=FindBody(Bag.Payload.SourceBody,&Keeper);
            if (!KeeperBody || !Keeper || KeeperBody->bPendingDeath) { Bag.ExpiresAtMs=FMath::Min(Bag.ExpiresAtMs,NowMs); continue; }
            Bag.CentreCm=FootOf(*Keeper)-Keeper->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis(Bag.FollowAngleDeg,FVector::UpVector)*Bag.FollowCm;
            if (Blocker) { Blocker->Shape(Bag.CentreCm,FVector2D(1,0),Bag.BodyRadiusCm,Bag.BodyRadiusCm,ALDCombatBagBlocker::HeightCm); }
            continue;
        }
        if (Bag.SlideLeftCm<=0 || !World) { continue; }
        const double Step=FMath::Min(Bag.SlideLeftCm,BagSlideCmPerSec*double(FMath::Max<int64>(NowMs-Bag.MovedAtMs,0))/1000.);
        Bag.MovedAtMs=NowMs;
        if (Step<=0) { continue; }
        const FVector Lift(0,0,ALDCombatBagBlocker::HeightCm*.5);
        FVector To=Bag.CentreCm+Bag.SlideDir*Step;
        FHitResult Wall;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(LDBagSlide),false);
        if (World->SweepSingleByObjectType(Wall,Bag.CentreCm+Lift,To+Lift,FQuat::Identity,FCollisionObjectQueryParams(ECC_WorldStatic),
            FCollisionShape::MakeSphere(FMath::Max(Bag.BodyRadiusCm-5.,5.)),Query))
        {
            To=FVector(Wall.Location.X,Wall.Location.Y,Bag.CentreCm.Z);
            Bag.SlideLeftCm=0;
        }
        else { Bag.SlideLeftCm-=Step; }
        Bag.CentreCm=To;
        if (Blocker) { Blocker->Shape(Bag.CentreCm,FVector2D(1,0),Bag.BodyRadiusCm,Bag.BodyRadiusCm,ALDCombatBagBlocker::HeightCm); }
        // Rule 3: a bag its owner's own hit slid settles its release on each legal body it runs into, once per slide, pushed
        // away from the bag as its blast would.
        if (Bag.bSlideSettles)
        {
            TArray<FLDCombatBodyRef> Met;
            if (!CollectAreaTargets(Bag.CentreCm,Bag.BodyRadiusCm+40.,FindBody(Bag.Payload.SourceBody),Bag.Payload.SourceEntity,Met,Error))
            { return false; }
            for (const FLDCombatBodyRef& Ref : Met)
            {
                if (Bag.SlidePushed.Contains(Ref.Victim.EntityId)) { continue; }
                Bag.SlidePushed.Add(Ref.Victim.EntityId);
                FLDCombatHit Settle=Bag.Payload;
                Settle.HitId=FGuid::NewGuid();
                Settle.Target=Ref;
                if (Settle.KnockbackCm>0 && (!Settle.bKnockbackPull || Settle.bKnockbackFromAnchor))
                { Settle.bKnockbackFromAnchor=true; Settle.KnockbackAnchorCm=Bag.CentreCm-Bag.SlideDir*Bag.BodyRadiusCm; }
                PendingHits.Add(MoveTemp(Settle));
                UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_SLIDE_SETTLE t=%lld owner=%s target=%s"),NowMs,*LDLog::Id(Bag.Payload.SourceEntity),
                    *LDLog::Id(Ref.Victim.EntityId));
            }
            continue;
        }
        // Each body the bag runs into is pushed on along its slide, once per slide.
        if (Bag.SlidePushCm<=0) { continue; }
        for (auto& Pair : Bodies)
        {
            ALDCharacter* Met=Pair.Key.Get();
            FLDBodyCombatState& MetBody=Pair.Value;
            if (!Met || MetBody.bPendingDeath || MetBody.Victim.EntityId==Bag.Payload.SourceEntity
                || Bag.SlidePushed.Contains(MetBody.Victim.EntityId) || IsIsolated(Bag.Payload.SourceEntity,MetBody)) { continue; }
            const double Reach=Bag.BodyRadiusCm+(Met->GetCapsuleComponent() ? Met->GetCapsuleComponent()->GetScaledCapsuleRadius() : 40.);
            if (FVector::Dist2D(FootOf(*Met),Bag.CentreCm)>Reach) { continue; }
            Bag.SlidePushed.Add(MetBody.Victim.EntityId);
            // The shove carries the bag's skill's push answers (crash, transfer, rebound, slide, impact damage).
            const FLDCombatHit Shove=RoutePush(Bag.Payload.CastLedger.Get(),Bag.Payload.EffectId,{MetBody.Victim,MetBody.Identity},
                Bag.Payload.SourceBody,Bag.Payload.CreditOwner,Bag.Payload.Source,Bag.SlidePushCm,
                FMath::Max<int64>(1,int64(Bag.SlidePushCm/BagSlideCmPerSec*1000.)));
            if (!ForcedPush(*Met,MetBody,Shove,Bag.SlideDir,false,NowMs,Error)) { Error=TEXT("Bag slide push: ")+Error; return false; }
        }
    }
    return AdvanceRoutes(NowMs,Error);
}

bool ALDCombatDirector::TryFlop(FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs, bool& bVoided, FString& Error)
{
    using namespace LDCombatLibraryDetail;
    bVoided=false;
    if (Body.FlopUntilMs<=NowMs || !Hit.SourceEntity.IsValid() || Hit.SourceEntity==Body.Victim.EntityId) { return true; }
    if (!IsNativeDirectHit(Hit) && Hit.KnockbackCm<=0) { return true; }
    Body.FlopUntilMs=0;
    ++Body.StateRevision;
    bVoided=true;
    GrantMomentum(Body,Body.FlopMomentumP2,ELDMomentumBook::Other);
    ALDCharacter* SelfActor=nullptr;
    ALDCharacter* AttackerActor=nullptr;
    FindBody({Body.Victim,Body.Identity},&SelfActor);
    const FLDBodyCombatState* Attacker=FindBody(Hit.SourceBody,&AttackerActor);
    const bool bNear=Attacker && AttackerActor && SelfActor && !Attacker->bPendingDeath
        && FVector::Dist2D(FootOf(*SelfActor),FootOf(*AttackerActor))<=Body.FlopReachCm;
    if (bNear && Body.FlopStunMs>0)
    {
        FLDCombatSourceRef Flop;
        Flop.Kind=ELDCombatSourceKind::Card;
        Flop.DefinitionId=FName(TEXT("build_flop"));
        FLDCombatHit Penalty=Bare(FGuid::NewGuid(),Hit.SourceBody,{Body.Victim,Body.Identity},
            Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid(),Flop);
        Penalty.StunDurationMs=Body.FlopStunMs;
        PendingHits.Add(MoveTemp(Penalty));
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_FLOP t=%lld body=%s by=%s penalty=%d"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        *LDLog::Id(Hit.SourceEntity),int32(bNear));
    return true;
}

bool ALDCombatDirector::AnswerPushBlock(FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatKnockbackImpact& Impact, bool bBody,
    const ALDCharacter* Blocker, int64 NowMs, FString& Error)
{
    using namespace LDCombatLibraryDetail;
    if (!Impact.Push) { return true; }
    const FLDCombatHit& Push=*Impact.Push;
    const double LeftShare=FMath::Clamp(double(Impact.EndMs-NowMs)/double(FMath::Max<int64>(Impact.EndMs-Impact.StartMs,1)),0.,1.);
    const double LeftCm=Impact.PushCm*LeftShare;
    const FVector Way=FVector(Impact.Direction.X,Impact.Direction.Y,0.).GetSafeNormal();
    const auto HandOn=[&](ALDCharacter& To, FLDBodyCombatState& ToBody, const FVector& Along, double Distance, int32 Rebounds)
    {
        FLDCombatHit Hand=Push;
        Hand.HitId=FGuid::NewGuid();
        Hand.Target={ToBody.Victim,ToBody.Identity};
        // Rule 1: a rebound keeps the body's flight going (its distance, its return home); a body run into starts its own.
        const bool bSame=&ToBody==&Body;
        Hand.KnockbackFlownCm=bSame ? Impact.PriorFlownCm+(Impact.PushCm-LeftCm) : 0.;
        Hand.bKnockbackReturn=bSame && Push.bKnockbackReturn;
        if (!bSame) { Hand.KnockbackReturnCm=FVector::ZeroVector; }
        Hand.KnockbackMs=FMath::Max<int64>(1,int64(double(Push.KnockbackMs)*Distance/FMath::Max(Push.KnockbackCm,1.)));
        Hand.KnockbackCm=Distance;
        Hand.KnockbackSlideCm=0;
        Hand.bKnockbackPull=false;
        Hand.bKnockbackFromAnchor=true;
        Hand.KnockbackAnchorCm=FootOf(To)-Along*100.;
        Hand.KnockbackRebounds=Rebounds;
        bool bApplied=false;
        return ApplyKnockback(To,ToBody,Hand,NowMs,bApplied,Error);
    };
    if (bBody)
    {
        ALDCharacter* OtherActor=nullptr;
        const FLDBodyCombatState* Seen=Blocker ? StateFor(Blocker) : nullptr;
        FLDBodyCombatState* Other=Seen ? FindBody({Seen->Victim,Seen->Identity},&OtherActor) : nullptr;
        if (!Other || !OtherActor || Other==&Body || Other->bPendingDeath || IsIsolated(Push.SourceEntity,*Other)
            || Other->Victim.EntityId==Push.SourceEntity) { return true; }
        // push_crash: both are stunned; the body run into takes the impact damage too.
        if (Push.KnockbackBodyStunMs>0)
        {
            for (const FLDCombatBodyRef& Ref : {FLDCombatBodyRef{Body.Victim,Body.Identity},FLDCombatBodyRef{Other->Victim,Other->Identity}})
            {
                FLDCombatHit Stun=Bare(FGuid::NewGuid(),Ref,Push.SourceBody,Push.CreditOwner,Push.KnockbackSource);
                Stun.StunDurationMs=Push.KnockbackBodyStunMs;
                PendingHits.Add(MoveTemp(Stun));
            }
            if (Impact.ImpactP2>0)
            {
                FLDCombatHit Crash=Bare(FGuid::NewGuid(),{Other->Victim,Other->Identity},Push.SourceBody,Push.CreditOwner,Push.KnockbackSource);
                Crash.BaseP2=Impact.ImpactP2;
                Crash.bAddedDamage=true;
                PendingHits.Add(MoveTemp(Crash));
            }
        }
        // push_transfer: what is left of the push goes on through the body run into (each body takes one release's push once).
        if (Push.KnockbackTransferBp>0 && Other->TransferredEffectId!=Push.EffectId && LeftCm*Push.KnockbackTransferBp/10000.>10.)
        {
            Body.TransferredEffectId=Push.EffectId;
            Other->TransferredEffectId=Push.EffectId;
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PUSH_TRANSFER t=%lld from=%s to=%s cm=%.0f"),NowMs,*LDLog::Id(Body.Victim.EntityId),
                *LDLog::Id(Other->Victim.EntityId),LeftCm*Push.KnockbackTransferBp/10000.);
            if (!HandOn(*OtherActor,*Other,Way,LeftCm*Push.KnockbackTransferBp/10000.,Push.KnockbackRebounds)) { return false; }
        }
        return true;
    }
    // push_rebound: the wall turns the push back along its normal.
    if (Push.KnockbackRebounds>0 && Push.KnockbackReboundBp>0 && !Way.IsNearlyZero())
    {
        const double Distance=FMath::Max(LeftCm,Impact.PushCm*.25)*Push.KnockbackReboundBp/10000.;
        if (Distance<=10.) { return true; }
        FVector Normal=-Way;
        FHitResult Hit;
        const FVector Foot=FootOf(Actor)+FVector(0,0,50.);
        if (GetWorld() && GetWorld()->LineTraceSingleByChannel(Hit,Foot-Way*30.,Foot+Way*120.,ECC_WorldStatic,
            FCollisionQueryParams(SCENE_QUERY_STAT(LDPushRebound),false)) && !FVector(Hit.ImpactNormal.X,Hit.ImpactNormal.Y,0.).IsNearlyZero())
        { Normal=FVector(Hit.ImpactNormal.X,Hit.ImpactNormal.Y,0.).GetSafeNormal(); }
        const FVector Out=(Way-2.*FVector::DotProduct(Way,Normal)*Normal).GetSafeNormal2D();
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PUSH_REBOUND t=%lld body=%s cm=%.0f left=%d"),NowMs,*LDLog::Id(Body.Victim.EntityId),
            Distance,Push.KnockbackRebounds-1);
        return HandOn(Actor,Body,Out.IsNearlyZero() ? -Way : Out,Distance,Push.KnockbackRebounds-1);
    }
    return true;
}

bool ALDCombatDirector::ReturnPush(FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatHit& Push, double FlownCm, int64 NowMs,
    FString& Error)
{
    if (Body.bPendingDeath || Push.KnockbackReturnCm.IsZero()) { return true; }
    const FVector Foot=FootOf(Actor);
    const FVector Home(Push.KnockbackReturnCm.X-Foot.X,Push.KnockbackReturnCm.Y-Foot.Y,0.);
    const double Distance=Home.Size2D();
    if (Distance<=10.) { return true; }
    // The flight home at the push's own speed, with every push answer of its skill; it comes back once.
    FLDCombatHit Back=Push;
    Back.HitId=FGuid::NewGuid();
    Back.Target={Body.Victim,Body.Identity};
    Back.KnockbackMs=FMath::Max<int64>(1,int64(double(Push.KnockbackMs)*Distance/FMath::Max(Push.KnockbackCm,1.)));
    Back.KnockbackCm=Distance;
    Back.KnockbackSlideCm=0;
    Back.bKnockbackPull=false;
    Back.FlingCm=0;
    Back.bKnockbackFromAnchor=true;
    Back.KnockbackAnchorCm=Foot-Home.GetSafeNormal2D()*100.;
    Back.bKnockbackReturn=false;
    Back.KnockbackFlownCm=FlownCm;
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PUSH_RETURN t=%lld body=%s cm=%.0f flown=%.0f"),NowMs,*LDLog::Id(Body.Victim.EntityId),Distance,FlownCm);
    bool bApplied=false;
    return ApplyKnockback(Actor,Body,Back,NowMs,bApplied,Error);
}

bool ALDCombatDirector::StartTether(const FLDCombatHit& Hit, int64 NowMs)
{
    // One tether per caster: a new one replaces the old.
    Tethers.RemoveAll([&Hit](const FLDCombatTether& Row) { return Row.Caster==Hit.SourceBody; });
    FLDCombatTether& Tie=Tethers.AddDefaulted_GetRef();
    Tie.EffectId=Hit.EffectId;
    Tie.Caster=Hit.SourceBody;
    Tie.Target=Hit.Target;
    Tie.EndMs=NowMs+Hit.TetherMs;
    Tie.LengthCm=Hit.TetherLengthCm;
    Tie.BreakCm=Hit.TetherBreakCm;
    Tie.CastLedger=Hit.CastLedger;
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TETHER t=%lld caster=%s target=%s until=%lld"),NowMs,*LDLog::Id(Hit.SourceEntity),
        *LDLog::Id(Hit.Target.Victim.EntityId),Tie.EndMs);
    return true;
}

bool ALDCombatDirector::StartLeap(FLDBodyCombatState& Body, ALDCharacter& Actor, const FVector& To, int64 DurationMs, int64 NowMs,
    FString& Error)
{
    auto* Move=Cast<ULDCharacterMovementComponent>(Actor.GetCharacterMovement());
    if (!Move) { Error=TEXT("A leap requires the Demo character movement."); return false; }
    const FLDCombatBodyRef Ref{Body.Victim,Body.Identity};
    Leaps.RemoveAll([&Ref](const FLDCombatLeap& Row) { return Row.Body==Ref; });
    Move->StopMovementImmediately();
    Move->SetMovementMode(MOVE_Flying);
    FLDCombatLeap& Arc=Leaps.AddDefaulted_GetRef();
    Arc.Body=Ref;
    Arc.From=FootOf(Actor);
    Arc.To=To;
    Arc.StartMs=NowMs;
    Arc.EndMs=NowMs+FMath::Max<int64>(DurationMs,1);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_LEAP t=%lld body=%s to=%s until=%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),
        *To.ToCompactString(),Arc.EndMs);
    return true;
}

bool ALDCombatDirector::PlaceEscortBag(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDDemoEffectDefinition& Escort,
    const FGuid& EffectId, int64 NowMs, FString& Error)
{
    ALDCharacter* Keeper=nullptr;
    FindBody({Body.Victim,Body.Identity},&Keeper);
    if (!Keeper) { Error=TEXT("An escort bag lost its caster."); return false; }
    FLDCombatHit Payload;
    Payload.EffectId=EffectId;
    Payload.SourceBody={Body.Victim,Body.Identity};
    Payload.SourceEntity=Body.Victim.EntityId;
    Payload.CreditOwner=Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid();
    Payload.Source=Source;
    FLDDemoEffectDefinition Shape;
    Shape.Opcode=static_cast<uint16>(ELDDemoEffectOp::Bag);
    Shape.DistanceCm=Escort.RadiusCm;
    Shape.RadiusCm=Escort.RadiusCm;
    Shape.DurationMs=Escort.DurationMs;
    Shape.BaseP2=Escort.BaseP2;
    const double Behind=LDCombatLibraryDetail::Cm(Escort.DistanceCm);
    // Each copy brings its own bag, spread evenly round the caster from straight behind (two: behind and in front).
    const int32 Copies=FMath::Max(Escort.Count,1);
    Shape.Count=FMath::Max(8,Copies);
    for (int32 Index=0; Index<Copies; ++Index)
    {
        const double Angle=360.*double(Index)/double(Copies);
        const FVector Away=Keeper->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis(Angle,FVector::UpVector);
        // A placed bag is always the newest entry, even when the skill's oldest bag made room for it.
        if (!PlaceBag(Body,Payload,Shape,FootOf(*Keeper)-Away*Behind,NowMs,Error)) { return false; }
        FLDCombatBag& Placed=Bags.Last();
        Placed.bEscort=true;
        Placed.FollowCm=Behind;
        Placed.FollowAngleDeg=Angle;
        // It stops flights (AdvanceProjectiles reads the bag), not bodies: its owner walks through it.
        if (AActor* Wall=Placed.Blocker.Get()) { Wall->SetActorEnableCollision(false); }
    }
    return true;
}

void ALDCombatDirector::SlideBag(FLDCombatBag& Bag, const FLDCombatHit& Hit)
{
    if (Bag.SlideDistanceCm<=0 || Hit.KnockbackCm<=0 || Bag.bEscort) { return; }
    ALDCharacter* Pusher=nullptr;
    FindBody(Hit.SourceBody,&Pusher);
    const FVector From=Hit.bKnockbackFromAnchor || !Pusher ? Hit.KnockbackAnchorCm : FootOf(*Pusher);
    const FVector Away=FVector(Bag.CentreCm.X-From.X,Bag.CentreCm.Y-From.Y,0.).GetSafeNormal();
    if (Away.IsNearlyZero()) { return; }
    const ILDLifeAuthority* Mode=Authority();
    Bag.SlideDir=Away;
    Bag.SlideLeftCm=Bag.SlideDistanceCm;
    Bag.SlidePushed.Reset();
    Bag.MovedAtMs=Mode ? Mode->GetAuthorityNowMs() : 0;
    UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_SLIDE owner=%s by=%s cm=%.0f"),*LDLog::Id(Bag.Payload.SourceEntity),*LDLog::Id(Hit.SourceEntity),
        Bag.SlideDistanceCm);
}

void ALDCombatDirector::DemolishInCircle(const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs)
{
    const int32 Traps=GroundEffects.RemoveAll([&](const FLDCombatGroundEffect& Row)
    {
        return Row.bTrap && !Row.bTriggered && Row.Payload.SourceEntity!=Payload.SourceEntity
            && FVector::Dist2D(Row.CentreCm,Centre)<=RadiusCm+Row.InnerRadiusCm;
    });
    const int32 Ended=Zones.RemoveAll([&](const FLDCombatZone& Row)
    { return Row.SourceEntity!=Payload.SourceEntity && FVector::Dist2D(Row.CentreCm,Centre)<=RadiusCm+Row.RadiusCm; });
    if (Traps>0 || Ended>0)
    {
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_DEMOLISH t=%lld by=%s traps=%d zones=%d"),NowMs,*LDLog::Id(Payload.SourceEntity),Traps,Ended);
    }
}
