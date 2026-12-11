#include "Combat/LDCombatDirector.h"
#include "Framework/LDPacingTypes.h"
#include "Core/LDLog.h"
#include "Character/LDCharacter.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDLifeAuthority.h"
#include "Engine/World.h"

// P6 combat hooks (spec §11.1/§11.3): the typhoon's push, the 串台 swap, and the damage-taken read the locker channel uses.

bool ALDCombatDirector::TookDamageSince(const FLDCombatBodyRef& Ref, int64 SinceMs) const
{
    const FLDBodyCombatState* Body=FindBody(Ref);
    return Body && Body->Cues.LastHitId.IsValid() && Body->Cues.LastHitAtMs>SinceMs;
}

bool ALDCombatDirector::ApplyTyphoon(const FVector2D& Direction, double PushCm, int64 TurnBp, const FLDGameplayWritePermit& Permit, FString& Error)
{
    ILDLifeAuthority* Mode=Authority();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None || Direction.IsNearlyZero()
        || !FMath::IsFinite(PushCm) || PushCm<=0)
    {
        Error=TEXT("The typhoon needs the current RespawnsAndWorld permit, a direction and a positive push.");
        return false;
    }
    FLDElementTerms Terms;
    if (!ElementTerms(Terms,Error)) { return false; }
    const FVector Push(Direction.GetSafeNormal(),0.);
    // Every living contender is blown the same way through the ordinary knockback path (walls stop it); no damage or credit.
    int32 Pushed=0;
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        ALDCharacter* Actor=Pair.Key.Get();
        if (!Actor || Body.bPendingDeath || Body.bSuspended || Body.Victim.Kind!=ELDVictimKind::Contender
            || Mode->IsInRestSpace(Body.Victim.EntityId)) { continue; }
        FLDCombatHit Hit;
        Hit.HitId=FGuid::NewGuid();
        Hit.EffectId=Hit.HitId;
        Hit.Target={Body.Victim,Body.Identity};
        // A zero-damage settle: it still needs a hit class and damage type to pass evaluation.
        Hit.HitClass=ELDCombatHitClass::Ability;
        Hit.bStatusSettle=true;
        Hit.KnockbackCm=PushCm;
        Hit.KnockbackMs=Terms.PushMs;
        Hit.bKnockbackFromAnchor=true;
        Hit.KnockbackAnchorCm=FootOf(*Actor)-Push*100.;
        PendingHits.Add(MoveTemp(Hit));
        ++Pushed;
    }
    // Every ground state drifts as far.
    for (FLDGroundState& Ground : GroundStates)
    {
        Ground.CentreCm+=Push*PushCm;
        ++Ground.Version;
    }
    // Every projectile in flight bends toward the wind from its current point, keeping only the reach it has left.
    int32 Bent=0;
    for (FLDCombatProjectile& Flight : Projectiles)
    {
        const FVector Heading=FVector(Flight.Direction.X,Flight.Direction.Y,0.).GetSafeNormal2D();
        if (TurnBp<=0 || Heading.IsNearlyZero()) { continue; }
        const FVector Bend=LDPacing::TyphoonBend(Heading,FVector2D(Push.X,Push.Y),TurnBp);
        const FVector At=Flight.OriginCm+Heading*Flight.TravelledCm;
        Flight.PriorTravelCm+=Flight.TravelledCm;
        Flight.RangeCm=FMath::Max(0.,Flight.RangeCm-Flight.TravelledCm);
        Flight.OriginCm=FVector(At.X,At.Y,Flight.OriginCm.Z);
        Flight.Direction=FVector(Bend.X,Bend.Y,Flight.Direction.Z);
        Flight.TravelledCm=0;
        ++Bent;
    }
    UE_LOG(LogLDCombat,Display,TEXT("LD_DAILY_TYPHOON t=%lld direction=%s pushed=%d grounds=%d flights=%d"),Permit.GetBoundary().AtMs,
        *Direction.ToString(),Pushed,GroundStates.Num(),Bent);
    Error.Reset();
    return true;
}

bool ALDCombatDirector::ApplyDailyTether(TConstArrayView<FGuid> Pairs, double LengthCm, int64 DurationMs, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    ILDLifeAuthority* Mode=Authority();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None || !FMath::IsFinite(LengthCm)
        || LengthCm<=0 || DurationMs<=0)
    {
        Error=TEXT("The tether hotspot needs the current RespawnsAndWorld permit, a positive length and a duration.");
        return false;
    }
    const int64 NowMs=Mode->GetAuthorityNowMs();
    const auto Field=[this,Mode](const FGuid& Id) -> FLDBodyCombatState*
    {
        FLDBodyCombatState* Body=FindEntityBody(Id);
        return Body && !Body->bPendingDeath && !Body->bSuspended && !Mode->IsInRestSpace(Id) ? Body : nullptr;
    };
    int32 Tied=0;
    for (int32 Index=0; Index+1<Pairs.Num(); Index+=2)
    {
        FLDBodyCombatState* A=Field(Pairs[Index]);
        FLDBodyCombatState* B=Field(Pairs[Index+1]);
        if (!A || !B) { continue; }
        FLDCombatTether& Tie=Tethers.AddDefaulted_GetRef();
        Tie.EffectId=FGuid::NewGuid();
        Tie.Caster={A->Victim,A->Identity};
        Tie.Target={B->Victim,B->Identity};
        Tie.EndMs=NowMs+DurationMs;
        Tie.LengthCm=LengthCm;
        Tie.BreakCm=TNumericLimits<double>::Max();
        Tie.bDaily=true;
        ++Tied;
        UE_LOG(LogLDCombat,Log,TEXT("LD_DAILY_TETHER t=%lld a=%s b=%s until=%lld length_cm=%.0f"),NowMs,*LDLog::Id(Pairs[Index]),
            *LDLog::Id(Pairs[Index+1]),Tie.EndMs,LengthCm);
    }
    UE_LOG(LogLDCombat,Display,TEXT("LD_DAILY_TETHER_FIRE t=%lld pairs=%d tied=%d"),NowMs,Pairs.Num()/2,Tied);
    Error.Reset();
    return true;
}

bool ALDCombatDirector::ApplyDailySwap(TConstArrayView<FGuid> Pairs, const FLDGameplayWritePermit& Permit, FString& Error)
{
    ILDLifeAuthority* Mode=Authority();
    ALDGameMode* Game=Core();
    if (!Mode || !Game || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None || Pairs.Num()%2!=0)
    {
        Error=TEXT("The swap needs the current RespawnsAndWorld permit and contender ids two by two.");
        return false;
    }
    const int64 NowMs=Permit.GetBoundary().AtMs;
    const auto FieldBody=[this,Mode](const FGuid& Contender, ALDCharacter*& OutActor) -> FLDBodyCombatState*
    {
        FLDBodyCombatState* Body=Contender.IsValid() ? FindEntityBody(Contender,&OutActor) : nullptr;
        return Body && OutActor && !Body->bPendingDeath && !Body->bSuspended && Body->Victim.Kind==ELDVictimKind::Contender
            && !Mode->IsInRestSpace(Contender) ? Body : nullptr;
    };
    // The swap card's trade (LDCombatBranchDirector.cpp): each body keeps its own capsule height over the other's foot, and
    // both motion streams continue from their new feet. No damage, control or credit.
    int32 Swapped=0;
    for (int32 Index=0; Index+1<Pairs.Num(); Index+=2)
    {
        ALDCharacter* FirstActor=nullptr;
        ALDCharacter* SecondActor=nullptr;
        FLDBodyCombatState* First=FieldBody(Pairs[Index],FirstActor);
        FLDBodyCombatState* Second=FieldBody(Pairs[Index+1],SecondActor);
        if (!First || !Second || FirstActor==SecondActor) { continue; }
        const FVector FirstFoot=FootOf(*FirstActor), SecondFoot=FootOf(*SecondActor);
        if (Game->ArenaBlocksTeleport({First->Victim,First->Identity},FirstFoot,SecondFoot)
            || Game->ArenaBlocksTeleport({Second->Victim,Second->Identity},SecondFoot,FirstFoot)) { continue; }
        const FVector FirstTo=SecondFoot+(FirstActor->GetActorLocation()-FirstFoot);
        const FVector SecondTo=FirstFoot+(SecondActor->GetActorLocation()-SecondFoot);
        FirstActor->SetActorLocation(FirstTo,false,nullptr,ETeleportType::TeleportPhysics);
        SecondActor->SetActorLocation(SecondTo,false,nullptr,ETeleportType::TeleportPhysics);
        if (!Game->RebaseBodyMotion({First->Victim,First->Identity},NowMs,ELDCommitPhase::RespawnsAndWorld,Error)
            || !Game->RebaseBodyMotion({Second->Victim,Second->Identity},NowMs,ELDCommitPhase::RespawnsAndWorld,Error)) { return false; }
        ++First->StateRevision;
        ++Second->StateRevision;
        ++Swapped;
    }
    UE_LOG(LogLDCombat,Display,TEXT("LD_DAILY_SWAP t=%lld swapped=%d"),NowMs,Swapped);
    Error.Reset();
    return true;
}
