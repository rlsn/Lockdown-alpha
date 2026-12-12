#include "Combat/LDCombatDirector.h"
#include "Framework/LDPacingTypes.h"
#include "Core/LDLog.h"
#include "Character/LDCharacter.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDLifeAuthority.h"
#include "Framework/LDCaptureTypes.h"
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

bool ALDCombatDirector::FormDailyTethers(double ReachCm, double LengthCm, int64 DurationMs, int64 RetieMs,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    ILDLifeAuthority* Mode=Authority();
    if (!Mode || Mode->ValidateWritePermit(Permit,ELDCommitPhase::RespawnsAndWorld)!=ELDCommitReject::None || !FMath::IsFinite(ReachCm)
        || !FMath::IsFinite(LengthCm) || ReachCm<=0 || LengthCm<=0 || DurationMs<=0 || RetieMs<0)
    {
        Error=TEXT("The tether hotspot needs the current RespawnsAndWorld permit, a positive reach, length and duration.");
        return false;
    }
    PairDailyTethers(ReachCm,LengthCm,DurationMs,RetieMs,Mode->GetAuthorityNowMs());
    Error.Reset();
    return true;
}

void ALDCombatDirector::PairDailyTethers(double ReachCm, double LengthCm, int64 DurationMs, int64 RetieMs, int64 NowMs)
{
    const ILDLifeAuthority* Mode=Authority();
    DailyReties.RemoveAll([NowMs](const FDailyRetie& Row) { return Row.UntilMs<=NowMs; });
    const auto Tied=[this](const FGuid& Id)
    {
        return Tethers.ContainsByPredicate([&Id](const FLDCombatTether& Tie)
        { return Tie.bDaily && (Tie.Caster.Victim.EntityId==Id || Tie.Target.Victim.EntityId==Id); });
    };
    // The free contenders on the field, in contender order: never a camp member (the dealer is one), a dead, suspended or
    // protected body, one in the rest space or one already on a rope.
    struct FFreeBody { FGuid Id; FLDCombatBodyRef Ref; FVector Foot; };
    TArray<FFreeBody> Free;
    for (const auto& Pair : Bodies)
    {
        const ALDCharacter* Actor=Pair.Key.Get();
        const FLDBodyCombatState& Body=Pair.Value;
        const FGuid& Id=Body.Victim.EntityId;
        if (!Actor || !Id.IsValid() || Body.Victim.Kind!=ELDVictimKind::Contender || Body.bPendingDeath || Body.bSuspended || Tied(Id)
            || (Mode && (Mode->IsInRestSpace(Id) || Mode->IsContenderProtected(Id)))) { continue; }
        Free.Add({Id,{Body.Victim,Body.Identity},FootOf(*Actor)});
    }
    if (Free.Num()<2) { return; }
    Free.Sort([](const FFreeBody& Left, const FFreeBody& Right) { return Left.Id<Right.Id; });
    // Every pair within reach that may tie again, closest first: the first pair to form takes both bodies.
    struct FTetherCandidate { int32 First=0, Second=0; double Apart=0; };
    TArray<FTetherCandidate> Candidates;
    for (int32 First=0; First<Free.Num(); ++First)
    {
        for (int32 Second=First+1; Second<Free.Num(); ++Second)
        {
            const double Apart=FVector::Dist2D(Free[First].Foot,Free[Second].Foot);
            const FGuid& A=Free[First].Id;
            const FGuid& B=Free[Second].Id;
            if (Apart>ReachCm || DailyReties.ContainsByPredicate([&A,&B](const FDailyRetie& Row) { return Row.A==A && Row.B==B; })) { continue; }
            Candidates.Add({First,Second,Apart});
        }
    }
    Candidates.StableSort([](const FTetherCandidate& Left, const FTetherCandidate& Right) { return Left.Apart<Right.Apart; });
    TSet<int32> Taken;
    for (const FTetherCandidate& Candidate : Candidates)
    {
        if (Taken.Contains(Candidate.First) || Taken.Contains(Candidate.Second)) { continue; }
        Taken.Add(Candidate.First);
        Taken.Add(Candidate.Second);
        FLDCombatTether& Tie=Tethers.AddDefaulted_GetRef();
        Tie.EffectId=FGuid::NewGuid();
        Tie.Caster=Free[Candidate.First].Ref;
        Tie.Target=Free[Candidate.Second].Ref;
        Tie.EndMs=NowMs+DurationMs;
        Tie.LengthCm=LengthCm;
        Tie.BreakCm=TNumericLimits<double>::Max();
        Tie.bDaily=true;
        Tie.RetieMs=RetieMs;
        UE_LOG(LogLDCombat,Display,TEXT("LD_DAILY_TETHER t=%lld a=%s b=%s apart_cm=%.0f until=%lld length_cm=%.0f"),NowMs,
            *LDLog::Id(Free[Candidate.First].Id),*LDLog::Id(Free[Candidate.Second].Id),Candidate.Apart,Tie.EndMs,LengthCm);
    }
}

void ALDCombatDirector::EndDailyTethers()
{
    const int32 Ended=Tethers.RemoveAll([](const FLDCombatTether& Tie) { return Tie.bDaily; });
    if (Ended>0) { UE_LOG(LogLDCombat,Display,TEXT("LD_DAILY_TETHER_CLEAR ties=%d"),Ended); }
    DailyReties.Reset();
}

void ALDCombatDirector::ReadDailyTethers(TArray<FLDDailyTetherView>& Out) const
{
    Out.Reset();
    for (const FLDCombatTether& Tie : Tethers)
    {
        if (!Tie.bDaily) { continue; }
        FLDDailyTetherView& View=Out.AddDefaulted_GetRef();
        View.A=Tie.Caster.Victim.EntityId;
        View.B=Tie.Target.Victim.EntityId;
        View.EndsAtMs=Tie.EndMs;
        View.LengthCm=float(Tie.LengthCm);
    }
    Out.Sort([](const FLDDailyTetherView& Left, const FLDDailyTetherView& Right) { return Left.A<Right.A; });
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
