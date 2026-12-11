#include "Combat/LDCombatDirector.h"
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

bool ALDCombatDirector::ApplyTyphoon(const FVector2D& Direction, double PushCm, const FLDGameplayWritePermit& Permit, FString& Error)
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
    UE_LOG(LogLDCombat,Display,TEXT("LD_DAILY_TYPHOON t=%lld direction=%s pushed=%d grounds=%d"),Permit.GetBoundary().AtMs,
        *Direction.ToString(),Pushed,GroundStates.Num());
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
