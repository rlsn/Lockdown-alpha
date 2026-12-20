#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Combat/LDGroundLanding.h"
#include "Combat/LDGroundFan.h"
#include "LDPropHits.h"
#include "Combat/LDDashContactRules.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDControlRules.h"
#include "Core/LDLog.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Character/LDNativeMotionTypes.h"
#include "Components/CapsuleComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDLifeAuthority.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "Engine/World.h"

namespace LDCombatSkillDetail
{
    double Cm(const FLDDemoRational& Value) { return double(Value.Numerator) / double(Value.Denominator); }
    int64 Share(int64 Value, int64 Bp) { return Value / 10000 * Bp + Value % 10000 * Bp / 10000; }
    const FLDDemoEffectDefinition* Op(const FLDDemoAbilityValues& Values, ELDDemoEffectOp Kind)
    { return Values.Effects.FindByPredicate([Kind](const auto& Effect) { return Effect.GetOp() == Kind; }); }

    struct FSpan
    {
        FVector From, To;
        double Start=0, End=0;
        FVector At(double Time) const
        { return End > Start ? FMath::Lerp(From, To, FMath::Clamp((Time - Start) / (End - Start), 0., 1.)) : To; }
    };

    void TargetSpans(const FLDNativeMotionBatch& Batch, TArray<FSpan>& Out)
    {
        double Cursor=Batch.Step.StartServerSeconds;
        FVector Foot=Batch.StartFootCm;
        for (const auto& Record : Batch.Records)
        {
            if (Record.StartServerSeconds > Cursor) { Out.Add({Foot, Foot, Cursor, Record.StartServerSeconds}); }
            if (Record.Kind == ELDNativeMotionRecordKind::Movement && Record.EndServerSeconds > Record.StartServerSeconds)
            { Out.Add({Record.FromFootCm, Record.ToFootCm, Record.StartServerSeconds, Record.EndServerSeconds}); }
            Cursor=Record.EndServerSeconds;
            Foot=Record.ToFootCm;
        }
        if (Cursor < Batch.Step.EndServerSeconds) { Out.Add({Foot, Foot, Cursor, Batch.Step.EndServerSeconds}); }
    }

    struct FContact
    {
        TSharedPtr<FLDCombatDashContact> Dash;
        FLDCombatBodyRef Target;
        double At=0;
    };
}

void ALDCombatDirector::GroundFanSpots(const FVector& From, const FVector& Point, const FLDDemoEffectDefinition* Fan, double RangeCm,
    TArray<FVector>& Out, TArray<double>* OutYawDeg)
{
    // projectile_fan on a ground release: Count landings at the aimed distance, spread round the caster over the fan's angle
    // as wide as the throw is long (LDGroundFan, the HUD's preview too), the aimed one first.
    LDGroundFan::Spots(From, Point, Fan ? Fan->Count : 1, Fan ? LDCombatSkillDetail::Cm(Fan->AngleDegrees) : 0., RangeCm, Out, OutYawDeg);
}

bool ALDCombatDirector::LandFanSpots(const ALDCharacter& Caster, TArray<FVector>& Spots, TArray<double>* Yaws, FString& Error,
    const FVector* Origin) const
{
    const UWorld* World=GetWorld();
    const auto* Registry=World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
    const auto* Geometry=Registry ? Registry->GetGeometry() : nullptr;
    const bool bRegistered=Registry && Registry->Enabled() && Geometry && !Geometry->Surfaces.IsEmpty();
    const FVector Foot=Origin ? *Origin : FootOf(Caster);
    const FLDDemoContentSnapshot* Content=Catalog();
    FCollisionShape Capsule;
    if (bRegistered && (!Content || !ULDMapRegistry::ContentCapsule(*Content, Capsule, Error))) { return false; }
    for (int32 SpotIndex=Spots.Num()-1; SpotIndex>=1; --SpotIndex)
    {
        if (!bRegistered)
        {
            if (FVector Ground; World && LDCreationGround::GroundNear(*World, Spots[SpotIndex], Ground)) { Spots[SpotIndex].Z=Ground.Z; }
            continue;
        }
        TOptional<FVector> Landed;
        if (!LDGroundLanding::Resolve(*Registry, Foot, Spots[SpotIndex], FVector::Dist2D(Foot, Spots[SpotIndex])+1.,
            Capsule, Landed, Error)) { return false; }
        if (Landed.IsSet()) { Spots[SpotIndex]=*Landed; continue; }
        Spots.RemoveAt(SpotIndex);
        if (Yaws && Yaws->IsValidIndex(SpotIndex)) { Yaws->RemoveAt(SpotIndex); }
    }
    return true;
}

bool ALDCombatDirector::IsAggressiveEntry(const FLDCombatBodyRef& Ref, ELDCombatEntry Entry) const
{
    if (Entry != ELDCombatEntry::Dash) { return true; }
    const auto* Body=FindBody(Ref);
    if (!Body) { return false; }
    // D06: a D that strikes on contact is an offensive entry.
    TArray<FLDPassiveEffectRef> Phases;
    FString Error;
    FLDCombatSourceRef Innate;
    Innate.Kind=ELDCombatSourceKind::Innate;
    Innate.DefinitionId=LDCombatSourceRules::InnateDashId();
    if (!CardsOn(Body->AttributeProjection, ELDDemoEffectOp::DashPhase, Innate, Phases, Error))
    {
        UE_LOG(LogLDCombat, Error, TEXT("LD_COMBAT_TRIGGER_UNRESOLVED body=%s op=dash_contact error=%s"),
            *LDLog::Id(Ref.Victim.EntityId), *Error);
        return true;
    }
    return !Phases.IsEmpty();
}

void FLDRunUpHistory::Record(const FLDNativeMotionBatch& Batch, int64 WindowMs)
{
    const double Cutoff=Batch.Step.EndServerSeconds-double(WindowMs)/1000.;
    int32 Old=0;
    while (Old<Steps.Num() && Steps[Old].End<=Cutoff) { ++Old; }
    if (Old) { Steps.RemoveAt(0,Old,EAllowShrinking::No); }
    for (const auto& Move : Batch.Records)
    {
        if (Move.bActiveWalk && Move.Kind==ELDNativeMotionRecordKind::Movement && !Move.RootMotion
            && Move.EndServerSeconds>Move.StartServerSeconds && Move.EndServerSeconds>Cutoff)
        { Steps.Add({Move.StartServerSeconds,Move.EndServerSeconds,FVector2D(Move.ToFootCm-Move.FromFootCm)}); }
    }
}

double FLDRunUpHistory::NetCm(double NowSeconds, int64 WindowMs) const
{
    const double Cutoff=NowSeconds-double(WindowMs)/1000.;
    FVector2D Net=FVector2D::ZeroVector;
    for (const auto& Step : Steps)
    {
        if (Step.End<=Cutoff) { continue; }
        // Clip the oldest segment, not the whole frame, when the window starts partway through a walk.
        Net+=Step.Delta*((Step.End-FMath::Max(Step.Start,Cutoff))/(Step.End-Step.Start));
    }
    return Net.Size();
}

void ALDCombatDirector::CaptureSkillMotion(TSharedPtr<const FLDNativeMotionBatch> Batch)
{
    auto* Body=FindBody(Batch->Body);
    if (Body && !Body->bPendingDeath && Body->BuildProjection.RunUpWindowMs>0)
    { Body->RunUp.Record(*Batch,Body->BuildProjection.RunUpWindowMs); }
    ContactMotion.Add({MoveTemp(Batch), Body ? Body->DashContact : nullptr});
}

bool ALDCombatDirector::StartSkillDelivery(FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms, const FLDCombatAction& Action,
    FLDCombatHit& Payload, int64 NowMs, bool& bHandled, FString& Error)
{
    using namespace LDCombatSkillDetail;
    bHandled=false;
    const FLDDemoAbilityValues& Values=Terms.Values;
    const FLDDemoTargetDefinition& Target=Terms.Target;
    // A ground point is reached as far as the release range (U05 eagle stance included), the reach the order approached with.
    double GroundReachCm=Cm(Target.RangeCm);
    if (Target.Mode==ELDDemoTargetMode::GroundPoint && !CastRangeCm(Body,Target,GroundReachCm,Error)) { return false; }
    // A flight places its bag and trap where it stops (LandProjectile); a self release places them at its caster (the bag
    // behind it) and still strikes its area.
    const bool bFlight=Target.Mode==ELDDemoTargetMode::DirectionProjectile;
    const bool bSelf=Target.Mode==ELDDemoTargetMode::Self;
    if (bFlight && !bLandingDelivery) { return true; }
    const auto* Releaser=ActorOf(Body);
    const FVector SelfFoot=Releaser ? FootOf(*Releaser) : FVector::ZeroVector;
    // A ground point aims from the foot it was accepted at (a light windup may walk on): its point, fan, bags and zone all open
    // from there, as its preview and its locked landings did.
    const bool bGroundAim=Target.Mode==ELDDemoTargetMode::GroundPoint && !bLandingDelivery;
    const FVector AimFoot=bGroundAim && Action.AcceptFootCm.IsSet() ? *Action.AcceptFootCm : SelfFoot;
    FVector Aim=FVector(Action.Direction.X,Action.Direction.Y,0.).GetSafeNormal2D();
    if (Aim.IsNearlyZero() && Releaser) { Aim=Releaser->GetActorForwardVector().GetSafeNormal2D(); }
    const FVector Behind=SelfFoot-Aim*SelfBagBehindCm;
    const auto* Impact=Op(Values, ELDDemoEffectOp::GroundImpact);
    const auto* Trap=Op(Values, ELDDemoEffectOp::ContactTrap);
    const auto* Bag=Op(Values, ELDDemoEffectOp::Bag);
    if (!Bag && !Impact && !Trap) { return true; }
    if (!Releaser) { Error=TEXT("A ground skill lost its releasing body."); return false; }
    // The point a creation stands on: the requested point within reach, a locked target's feet, or where a flight stopped.
    const bool bLocked=Target.Mode==ELDDemoTargetMode::Unit;
    FVector Point=AimFoot + FVector(Action.TargetPoint.X-AimFoot.X, Action.TargetPoint.Y-AimFoot.Y, 0).GetClampedToMaxSize(GroundReachCm);
    Point.Z=Action.TargetPoint.Z;
    if (bLandingDelivery || bLocked) { Point=Action.TargetPoint; }
    // double_stall: every bag and trap also stands at its caster (a bag just behind it; in front of it for a self release).
    TArray<FLDPassiveEffectRef> Stalls;
    if (!HostedOn(Body.AttributeProjection, ELDDemoEffectOp::DoubleStall, Payload.Source, Stalls, Error)) { return false; }
    const bool bStall=!Stalls.IsEmpty();
    const FVector Front=SelfFoot+Aim*SelfBagBehindCm;
    // projectile_fan on a ground release: three landings (GroundFanSpots).
    const FLDDemoEffectDefinition* GroundFan=Target.Mode==ELDDemoTargetMode::GroundPoint && !bLandingDelivery
        ? Op(Values, ELDDemoEffectOp::ProjectileFan) : nullptr;
    // C-12 / 天女散花: a previewed throw lands on the landings its windup locked and warned, the fanned ones included.
    const bool bLockedFan=GroundFan && Action.Landing.IsSet() && Action.Landing->FanCentresCm.Num()==Action.Landing->FanKeys.Num();
    // P1-C: the impact and every creation land with the radii their preview and their public look showed (越杀越大 included):
    // the impact's own, a trap's trigger and blast and a bag's or wall's size grow by the same GrowScale (a wall still held
    // to its cap, GrownBagOf).
    const FLDReleaseGeometry Geometry=ReleaseGeometryOf(Body, Terms);
    // N4: the bag stands at the target point.
    if (Bag)
    {
        FVector Centre=bSelf && !bLandingDelivery ? Behind : Point;
        // A wall lies along a dragged release's line, else square to its throw (the caster's foot to a ground point) or aim.
        // A ground release's wall stands where it was aimed, dragged or not (the HUD previews it there); only a landing
        // flight's bag steps past its impact so the impact still lands.
        FVector Along=Payload.CastLedger.IsValid() ? Payload.CastLedger->LineAlong : FVector::ZeroVector;
        const bool bDragged=!Along.IsNearlyZero();
        if (Impact && bLandingDelivery) { Centre+=Aim*Geometry.ImpactCm; }
        if (!bDragged)
        {
            const FVector Throw=(Target.Mode==ELDDemoTargetMode::GroundPoint && !bLandingDelivery) || bLocked
                ? FVector(Point.X-AimFoot.X,Point.Y-AimFoot.Y,0.).GetSafeNormal2D() : FVector::ZeroVector;
            const FVector Facing=Throw.IsNearlyZero() ? Aim : Throw;
            Along=FVector(-Facing.Y,Facing.X,0.);
        }
        const FLDDemoEffectDefinition* Bounce=Op(Values, ELDDemoEffectOp::WallBounce);
        const FLDDemoEffectDefinition* Rebound=Op(Values, ELDDemoEffectOp::PushRebound);
        // A ground fan lays one at each of its landings, each square to its own throw (a dragged line turns with it), opened
        // from the accepting foot as its preview was.
        TArray<FVector> Spots;
        TArray<double> Yaws;
        GroundFanSpots(AimFoot, Centre, GroundFan, GroundReachCm, Spots, &Yaws);
        if (!LandFanSpots(*Releaser, Spots, &Yaws, Error, bGroundAim ? &AimFoot : nullptr)) { return false; }
        if (bStall) { Spots.Add(bSelf ? Front : Behind); Yaws.Add(0.); }
        for (int32 SpotIndex=0; SpotIndex < Spots.Num(); ++SpotIndex)
        {
            // PlaceBag appends the new bag (after dropping the oldest at the cap) or fails.
            if (!PlaceBag(Body, Payload, *Bag, Spots[SpotIndex], NowMs, Error, false, Along.RotateAngleAxis(Yaws[SpotIndex], FVector::UpVector),
                Geometry.GrowScale, Terms.WallLengthCap))
            { return false; }
            // wall_bounce: its slides turn off walls, and it turns the knocked bodies and flights that strike it.
            if (Bounce)
            {
                FLDCombatBag& Placed=Bags.Last();
                Placed.bBouncy=true;
                Placed.SlideBounces=FMath::Max(Bounce->Count,0);
                Placed.ReboundBp=Rebound ? Rebound->RatioBp : 10000;
                Placed.Rebounds=Rebound ? FMath::Max(Rebound->Count,1) : 1;
            }
        }
        // The creation is additional to the skill's normal hit; self releases already deliver their area as usual.
        // A crafted skill may carry a trap or an impact beside its bag.
        if (!Impact && !Trap) { return true; }
    }
    TArray<FVector> GroundSpots;
    if (bLockedFan)
    {
        GroundSpots.Add(Action.Landing->CentreCm);
        GroundSpots.Append(Action.Landing->FanCentresCm);
    }
    else
    {
        GroundFanSpots(bSelf && !bLandingDelivery ? SelfFoot : AimFoot, bSelf && !bLandingDelivery ? SelfFoot : Point, GroundFan, GroundReachCm, GroundSpots);
        if (!LandFanSpots(*Releaser, GroundSpots, nullptr, Error, bGroundAim ? &AimFoot : nullptr)) { return false; }
    }
    // Mechanics phase 2 (PO-approved 2026-12-20): a spring trap launches along its placement drag, else along the throw (the
    // caster's foot to the trap), else the aim; a skill keeps COMBAT.CreationLiveCap armed traps per copy.
    FVector TrapLaunch=Payload.CastLedger.IsValid() ? FVector(Payload.CastLedger->LineAlong.X,Payload.CastLedger->LineAlong.Y,0.).GetSafeNormal()
        : FVector::ZeroVector;
    if (TrapLaunch.IsNearlyZero()) { TrapLaunch=FVector(Point.X-SelfFoot.X,Point.Y-SelfFoot.Y,0.).GetSafeNormal2D(); }
    if (TrapLaunch.IsNearlyZero()) { TrapLaunch=FVector(Aim.X,Aim.Y,0.).GetSafeNormal2D(); }
    const FLDDemoContentSnapshot* TrapContent=Catalog();
    const int32 TrapLiveCap=TrapContent ? FMath::Max(TrapContent->Get().Parameters.Grammar.CreationLiveCap,1) : 1;
    // Lays one ground effect of Shape (the throw's impact, or a trap) at each of Spots.
    const auto Lay=[&](const FLDDemoEffectDefinition& Shape, bool bAsTrap, TConstArrayView<FVector> Spots, int32 Allowed) -> bool
    {
        for (int32 SpotIndex=0; SpotIndex < Spots.Num(); ++SpotIndex)
        {
            FLDCombatGroundEffect Ground;
            Ground.Payload=Payload;
            Ground.CentreCm=Spots[SpotIndex];
            // C-12: an impact previewed through its windup lands on that landing and keeps its observed key.
            if (!bAsTrap && SpotIndex == 0 && Action.Landing.IsSet())
            {
                Ground.CentreCm=Action.Landing->CentreCm;
                Ground.ObservedKey=Action.Landing->ObservedKey;
            }
            else if (!bAsTrap && bLockedFan && Action.Landing->FanKeys.IsValidIndex(SpotIndex-1))
            { Ground.ObservedKey=Action.Landing->FanKeys[SpotIndex-1]; }
            // Every other ground effect keeps its own observed key: a crafted release may leave a zone, a tape or a trap under
            // the same effect id, and a 再来一遍 repeat lays its impact without the first release's previewed landing.
            else { Ground.ObservedKey=FGuid::NewGuid(); }
            // An impact strikes its whole radius alike; a trap's blast is its damage_ratio of the skill payload. A trap's trigger
            // and blast grow with 越杀越大 as the impact does.
            Ground.RadiusCm=bAsTrap ? Cm(Shape.RadiusCm)*Geometry.GrowScale : Geometry.ImpactCm;
            Ground.InnerRadiusCm=bAsTrap ? Cm(Shape.DistanceCm)*Geometry.GrowScale : Geometry.ImpactInnerCm;
            Ground.OuterRatioBp=bAsTrap ? Shape.SecondaryRatioBp : 10000;
            Ground.bTrap=bAsTrap;
            Ground.Origin=bAsTrap ? ELDCombatGroundOrigin::Trap : ELDCombatGroundOrigin::Impact;
            if (bAsTrap)
            {
                // A trap lies on the walkable floor under its spot, as a bag does (PlaceBag): an aimed point's height is the
                // client's and only a hint, so the plate never sits under the floor or floats over it.
                if (FVector Floor; GetWorld() && LDCreationGround::GroundNear(*GetWorld(), Ground.CentreCm, Floor)) { Ground.CentreCm.Z=Floor.Z; }
                // S19 (spec §9): armed from its placement for its life; a trigger starts its own fuse (AdvanceSkillContent).
                Ground.ReadyAtMs=NowMs;
                Ground.FuseMs=Shape.DelayMs;
                if (Ground.FuseMs < 0 || !LDMatchLifecycle::AddDurationMs(NowMs, Shape.DurationMs, Ground.ExpiresAtMs, Error)) { return false; }
                // A newer trap never sets the old ones off (Mechanics phase 2): past the skill's live cap (COMBAT.CreationLiveCap
                // per copy) the oldest armed one runs out at once, quietly; another skill's traps stay.
                TArray<int32> Owned;
                for (int32 Index=0; Index < GroundEffects.Num(); ++Index)
                {
                    const FLDCombatGroundEffect& Held=GroundEffects[Index];
                    if (Held.bTrap && !Held.bTriggered && Held.ExpiresAtMs > NowMs && Held.Payload.SourceEntity == Body.Victim.EntityId
                        && Held.Payload.Source == Payload.Source) { Owned.Add(Index); }
                }
                Owned.Sort([this](int32 Left, int32 Right) { return GroundEffects[Left].CreatedSerial < GroundEffects[Right].CreatedSerial; });
                const int32 EvictCount=FMath::Max(0,Owned.Num()-Allowed*TrapLiveCap+1);
                for (int32 Drop=0; Drop<EvictCount; ++Drop)
                {
                    if (!GroundEffects.IsValidIndex(Owned[Drop])) { continue; }
                    GroundEffects[Owned[Drop]].ExpiresAtMs=NowMs;
                }
                Ground.LaunchDir=TrapLaunch;
                Ground.CreatedSerial=++NextAreaSerial;
            }
            else if (!LDMatchLifecycle::AddDurationMs(NowMs, Shape.DelayMs, Ground.ReadyAtMs, Error)
                || !LDMatchLifecycle::AddDurationMs(Ground.ReadyAtMs, Shape.DurationMs, Ground.ExpiresAtMs, Error)) { return false; }
            NoteBlinkAnchor(Ground.Payload.SourceEntity,Ground.Payload.EffectId,Ground.ReadyAtMs);
            if (bAsTrap)
            {
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TRAP_PLACED t=%lld owner=%s at=%s trigger_cm=%.0f blast_cm=%.0f until=%lld launch=%s"),NowMs,
                    *LDLog::Id(Ground.Payload.SourceEntity),*Ground.CentreCm.ToCompactString(),Ground.InnerRadiusCm,Ground.RadiusCm,Ground.ExpiresAtMs,
                    *Ground.LaunchDir.ToCompactString());
            }
            GroundEffects.Add(MoveTemp(Ground));
            bHandled=Target.Mode==ELDDemoTargetMode::GroundPoint;
        }
        return true;
    };
    // A throw's own impact lands; a trap on it is left there as well.
    if (Impact && !Lay(*Impact, false, GroundSpots, 0)) { return false; }
    if (!Trap) { return true; }
    // One mine per copy, side by side across the throw with their trigger rings touching; a fan (天女散花, the 地雷阵
    // recipe) repeats that at each of its landings.
    if (const int32 Mines=Trap->Count; Mines>1)
    {
        const FVector Throw=FVector(Point.X-SelfFoot.X, Point.Y-SelfFoot.Y, 0.).GetSafeNormal2D();
        const FVector Facing=Throw.IsNearlyZero() || bSelf ? Aim : Throw;
        const FVector Side(-Facing.Y, Facing.X, 0.);
        const double Spacing=2.*Cm(Trap->DistanceCm)*Geometry.GrowScale;
        TArray<FVector> Laid;
        for (const FVector& Spot : GroundSpots)
        {
            for (int32 Mine=0; Mine < Mines; ++Mine) { Laid.Add(Spot+Side*Spacing*(double(Mine)-double(Mines-1)/2.)); }
        }
        if (!LandFanSpots(*Releaser, Laid, nullptr, Error)) { return false; }
        GroundSpots=MoveTemp(Laid);
    }
    const int32 Fanned=GroundSpots.Num();
    if (bStall) { GroundSpots.Add(bSelf ? Front : SelfFoot); }
    return Lay(*Trap, true, GroundSpots, Stalls.Num()+Fanned);
}

bool ALDCombatDirector::LandProjectile(const FLDCombatProjectile& Flight, int64 NowMs, FString& Error)
{
    if (!Flight.Landing) { return true; }
    FLDBodyCombatState* Thrower=FindBody(Flight.SourceBody);
    if (!Thrower || Thrower->bPendingDeath) { return true; }
    TGuardValue<bool> Landing(bLandingDelivery,true);
    TGuardValue<FGuid> ChainScope(CurrentChain,EffectChains.FindRef(Flight.EffectId));
    FLDCombatAction At;
    At.Direction=Flight.Direction;
    At.TargetPoint=Flight.LandingCm;
    At.Token=Flight.Token;
    FLDCombatHit Payload=Flight.Payload;
    bool bHandled=false;
    if (!StartSkillDelivery(*Thrower,*Flight.Landing,At,Payload,NowMs,bHandled,Error)) { return false; }
    return ReleaseMechanics(*Thrower,Flight.Source,*Flight.Landing,Flight.LandingCm,Flight.LandingCm,Flight.Direction,Flight.EffectId,
        Flight.Token,Flight.Payload.CastLedger,Error);
}

bool ALDCombatDirector::AdvanceSkillContent(int64 NowMs, FString& Error)
{
    if (!AdvanceBags(NowMs,Error) || !AdvanceStaggerBleeds(NowMs,Error) || !AdvanceSynergyStates(NowMs,Error)
        || !AdvanceMilestones(NowMs,Error))
    { return false; }
    for (int32 Index=GroundEffects.Num()-1; Index>=0; --Index)
    {
        auto& Ground=GroundEffects[Index];
        if (Ground.ReadyAtMs > NowMs) { continue; }
        auto* Holder=FindBody(Ground.Payload.SourceBody);
        TArray<FLDCombatBodyRef> Targets;
        // S19: an armed trap waits for a legal enemy within its trigger radius; untriggered at the end of its life it ends
        // without a blast. A trigger starts the fuse; the blast then lands at the trap's own point even past that life.
        if (Ground.bTrap && !Ground.bTriggered)
        {
            if (NowMs >= Ground.ExpiresAtMs)
            {
                // creation_burst: a trap that ran out still throws its release's shards.
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TRAP_EXPIRED t=%lld owner=%s at=%s"),NowMs,*LDLog::Id(Ground.Payload.SourceEntity),
                    *Ground.CentreCm.ToCompactString());
                if (!CreationEnded(Ground.Payload, Ground.CentreCm, Error)) { return false; }
                GroundEffects.RemoveAt(Index);
                continue;
            }
            if (!CollectAreaTargets(Ground.CentreCm, Ground.InnerRadiusCm, Holder,
                Ground.Payload.SourceEntity, Targets, Error)) { return false; }
            if (Targets.IsEmpty()) { continue; }
            Ground.bTriggered=true;
            if (!LDMatchLifecycle::AddDurationMs(NowMs, Ground.FuseMs, Ground.ReadyAtMs, Error)) { return false; }
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TRAP_TRIGGERED t=%lld owner=%s blast_at=%lld at=%s by=%s"),NowMs,
                *LDLog::Id(Ground.Payload.SourceEntity),Ground.ReadyAtMs,*Ground.CentreCm.ToCompactString(),*LDLog::Id(Targets[0].Victim.EntityId));
            if (Ground.ReadyAtMs > NowMs) { continue; }
        }
        // Settle from a row taken out of the list: its area may demolish other traps (DemolishInCircle) and shift the rows.
        FLDCombatGroundEffect Fired=MoveTemp(Ground);
        GroundEffects.RemoveAt(Index);
        if (Fired.bTrap)
        {
            const int64 ScaleBp=Fired.OuterRatioBp>0 ? Fired.OuterRatioBp : 10000;
            Fired.Payload.PackageScaleBp=Fired.Payload.PackageScaleBp/10000*ScaleBp
                +Fired.Payload.PackageScaleBp%10000*ScaleBp/10000;
        }
        if (!CollectAreaTargets(Fired.CentreCm, Fired.RadiusCm, Holder, Fired.Payload.SourceEntity, Targets, Error)) { return false; }
        // Mechanics phase 2 弹簧陷阱 (PO-approved 2026-12-20): the plate snaps up and launches whom it catches along its set
        // direction (COMBAT.TrapLaunchCm over COMBAT.TrapLaunchSec, or the package's own longer push): an ordinary push, so the
        // displacement chain, a wall slam and a body crash all answer it; the skill's package lands on each.
        const FLDDemoContentSnapshot* SpringContent=Fired.bTrap ? Catalog() : nullptr;
        const FLDDemoGrammarParameters* Spring=SpringContent ? &SpringContent->Get().Parameters.Grammar : nullptr;
        const double LaunchCm=Spring && Spring->TrapLaunchCm.Denominator>0
            ? double(Spring->TrapLaunchCm.Numerator)/double(Spring->TrapLaunchCm.Denominator) : 0.;
        for (const auto& Ref : Targets)
        {
            ALDCharacter* Target=nullptr;
            if (!FindBody(Ref, &Target) || !Target) { continue; }
            auto Hit=Fired.Payload;
            Hit.HitId=FGuid::NewGuid();
            Hit.Target=Ref;
            // 手感火热 (Phase 2E) reads where the body stood in the blast.
            Hit.AreaCentreCm=Fired.CentreCm;
            Hit.AreaRadiusCm=Fired.RadiusCm;
            const FVector Launch=Fired.LaunchDir.IsNearlyZero() ? FVector(FootOf(*Target)-Fired.CentreCm).GetSafeNormal2D() : Fired.LaunchDir;
            if (Fired.bTrap && LaunchCm>0. && !Launch.IsNearlyZero())
            {
                if (Hit.bKnockbackPull || Hit.KnockbackCm<LaunchCm)
                { Hit.KnockbackCm=LaunchCm; Hit.KnockbackMs=FMath::Max<int64>(Spring->TrapLaunchMs,1); }
                Hit.bKnockbackPull=false;
                Hit.KnockbackStopCm=0;
                Hit.bKnockbackFromAnchor=true;
                Hit.KnockbackAnchorCm=FootOf(*Target)-Launch*100.;
                if (Hit.KnockbackSource.Kind==ELDCombatSourceKind::None) { Hit.KnockbackSource=Hit.Source; }
            }
            // A blast pushes away from its own point; a centre pull (an anchored pull) gathers toward it.
            else if (Hit.KnockbackCm > 0 && (!Hit.bKnockbackPull || Hit.bKnockbackFromAnchor))
            { Hit.bKnockbackFromAnchor=true; Hit.KnockbackAnchorCm=Fired.CentreCm; }
            PendingHits.Add(MoveTemp(Hit));
        }
        if (!Fired.bTrap)
        {
            if (!HitBagsInCircle(Fired.CentreCm, Fired.RadiusCm, Fired.Payload, NowMs, Error, &Index)) { return false; }
            LDPropHits::Circle(*GetWorld(), Fired.CentreCm, Fired.RadiusCm, Fired.Payload);
        }
        if (Fired.bTrap)
        {
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TRAP_SPRING t=%lld owner=%s at=%s targets=%d launch=%s cm=%.0f"),NowMs,
                *LDLog::Id(Fired.Payload.SourceEntity),*Fired.CentreCm.ToCompactString(),Targets.Num(),*Fired.LaunchDir.ToCompactString(),LaunchCm);
            BurstCreation(Fired.ObservedKey.IsValid() ? Fired.ObservedKey : Fired.Payload.EffectId, Fired.Payload, Fired.CentreCm,
                Fired.RadiusCm, NowMs);
        }
        if (Fired.bTrap && !CreationEnded(Fired.Payload, Fired.CentreCm, Error)) { return false; }
    }
    return ResolveDashContacts(NowMs, Error);
}
bool ALDCombatDirector::ResolveDashContacts(int64 NowMs, FString& Error)
{
    using namespace LDCombatSkillDetail;
    if (ContactMotion.IsEmpty()) { return true; }
    if (!ContactMotion.ContainsByPredicate([](const auto& Frame) { return Frame.Dash.IsValid(); }))
    { ContactMotion.Reset(); return true; }
    const auto* Mode=Authority();
    const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Mode || !Mode->GetVisionAuthority() || !Registry) { Error=TEXT("Dash contacts require the registered sight world."); return false; }
    TArray<FContact> Contacts;
    for (const auto& Frame : ContactMotion)
    {
        if (!Frame.Dash) { continue; }
        const auto& Dash=*Frame.Dash;
        ALDCharacter* SourceActor=nullptr;
        const auto* Source=FindBody(Dash.Body, &SourceActor);
        if (!Source || !SourceActor || Source->bPendingDeath || Source->bSuspended
            || (Source->Victim.Kind==ELDVictimKind::Contender && Mode->IsContenderProtected(Source->Victim.EntityId))) { continue; }
        const double SourceRadius=SourceActor->GetCapsuleComponent()->GetScaledCapsuleRadius();
        const double SourceHeight=SourceActor->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
        if (Dash.NativeHit && LDPropHits::CanDamage(Dash.NativeHit.GetValue()))
        {
            for (const auto& Step : Frame.Batch->Records)
            {
                if (Step.Kind!=ELDNativeMotionRecordKind::Movement
                    || Step.EndServerSeconds*1000. < Dash.StartMs || Step.StartServerSeconds*1000. > Dash.EndMs) { continue; }
                double Fraction=1.;
                if (auto* Prop=ALDBreakableProp::FirstOnSegment(*GetWorld(),Step.FromFootCm,Step.ToFootCm,SourceRadius,Fraction))
                { Prop->AcceptDamage(Dash.EffectId, Dash.NativeHit->DemolishBp>0, Dash.NativeHit->CreditOwner); }
            }
        }
        for (const auto& TargetFrame : ContactMotion)
        {
            if (TargetFrame.Batch->Body == Dash.Body || Dash.Struck.Contains(TargetFrame.Batch->Body)) { continue; }
            ALDCharacter* TargetActor=nullptr;
            const auto* Target=FindBody(TargetFrame.Batch->Body, &TargetActor);
            if (!Target || !TargetActor || Target->bPendingDeath || Target->bSuspended || IsIsolated(Source->Victim.EntityId,*Target)
                || (Source->Victim.Kind==ELDVictimKind::CampMember && Target->Victim.Kind!=ELDVictimKind::Contender)
                || (Target->Victim.Kind == ELDVictimKind::Contender && Mode->IsContenderProtected(Target->Victim.EntityId))) { continue; }
            const double TargetRadius=TargetActor->GetCapsuleComponent()->GetScaledCapsuleRadius();
            const double TargetHeight=TargetActor->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
            TArray<FSpan> Targets;
            TargetSpans(*TargetFrame.Batch, Targets);
            TOptional<double> First;
            for (const auto& Record : Frame.Batch->Records)
            {
                if (Record.Kind != ELDNativeMotionRecordKind::Movement || Record.EndServerSeconds <= Record.StartServerSeconds) { continue; }
                const FSpan Moving{Record.FromFootCm, Record.ToFootCm, Record.StartServerSeconds, Record.EndServerSeconds};
                for (const auto& Station : Targets)
                {
                    const double Start=FMath::Max3(Moving.Start, Station.Start, double(Dash.StartMs)/1000.);
                    const double End=FMath::Min3(Moving.End, Station.End, double(Dash.EndMs)/1000.);
                    if (End <= Start) { continue; }
                    TOptional<double> Fraction;
                    if (!LDDashContactRules::FirstContact(Moving.At(Start)+FVector(0,0,SourceHeight),
                        Moving.At(End)+FVector(0,0,SourceHeight), Station.At(Start)+FVector(0,0,TargetHeight),
                        Station.At(End)+FVector(0,0,TargetHeight), SourceRadius+TargetRadius,
                        SourceHeight+TargetHeight-SourceRadius-TargetRadius, Fraction, Error)) { return false; }
                    if (!Fraction.IsSet()) { continue; }
                    const double At=Start+(End-Start)*Fraction.GetValue();
                    const auto Sight=Mode->GetVisionAuthority()->TraceSight(Moving.At(At), Station.At(At), Registry->Revision());
                    if (Sight == ELDSightResult::Blocked) { continue; }
                    if (Sight != ELDSightResult::Visible) { Error=TEXT("A native dash contact left the registered sight surface."); return false; }
                    if (!First.IsSet() || At < First.GetValue()) { First=At; }
                }
            }
            if (First.IsSet()) { Contacts.Add({Frame.Dash, TargetFrame.Batch->Body, First.GetValue()}); }
        }
    }
    Contacts.Sort([](const FContact& A, const FContact& B)
    {
        if (A.At != B.At) { return A.At < B.At; }
        if (A.Dash->Body.Victim.EntityId != B.Dash->Body.Victim.EntityId) { return A.Dash->Body.Victim.EntityId < B.Dash->Body.Victim.EntityId; }
        return A.Target.Victim.EntityId < B.Target.Victim.EntityId;
    });
    for (const auto& Contact : Contacts)
    {
        auto& Dash=*Contact.Dash;
        auto* Body=FindBody(Dash.Body);
        if (!Body || Body->bPendingDeath || Dash.Struck.Contains(Contact.Target)) { continue; }
        // A crash dash stopped at its first body: the bodies past it were never reached.
        if (Dash.bCrash && Dash.NativeHit.IsSet() && Dash.NativeHitsRemaining<=0) { continue; }
        // Auto-empower (rule E3): an empowered dash settles at most EMPOWER.DashContactCap contacts; the rest are no contact.
        if (Dash.bEmpowered)
        {
            const FLDDemoEmpowerParameters* EmpowerP=EmpowerTerms();
            if (EmpowerP && Dash.Struck.Num()>=EmpowerP->DashContactCap) { continue; }
        }
        Dash.Struck.Add(Contact.Target);
        // Spec §6.5: the contact's cards and hits are steps of the dash's own chain (while it is open).
        TGuardValue<FGuid> ChainScope(CurrentChain,EffectChains.FindRef(Dash.EffectId));
        const bool bNativeHit=Dash.NativeHit.IsSet() && Dash.NativeHitsRemaining>0;
        if (bNativeHit)
        {
            auto Hit=Dash.NativeHit.GetValue();
            Hit.HitId=FGuid::NewGuid();
            Hit.Target=Contact.Target;
            // A piercing skill dash: how far it had flown when it struck this body.
            if (Dash.TravelCm>0. && Dash.EndMs>Dash.StartMs)
            {
                Hit.FlightDistanceCm=Dash.TravelCm*FMath::Clamp((Contact.At*1000.-double(Dash.StartMs))/double(Dash.EndMs-Dash.StartMs),0.,1.);
            }
            PendingHits.Add(MoveTemp(Hit));
            --Dash.NativeHitsRemaining;
            // 让子弹飞 without 糖葫芦: the dash crashed into this body and stops against it (it completes here, so its return
            // and dash-end cards run from where it stopped).
            if (Dash.bCrash) { StopCrashDash(*Body,Dash,NowMs); }
        }
        if (Body->Victim.Kind==ELDVictimKind::CampMember) { continue; }
        // D06: a phasing dash strikes every body it passes with a basic (no combo step).
        if (Dash.bPhase)
        {
            FLDCombatHit Strike;
            if (!MakeBasicStrike(*Body, Contact.Target, Strike, Error)) { return false; }
            PendingHits.Add(MoveTemp(Strike));
            LedgerCardTriggered(*Body, FName(TEXT("card_pass_through")));
        }
        FLDBodyCombatState* Struck=FindBody(Contact.Target);
        // D07: the D dash rams the body it touches.
        if (Struck && !Struck->bPendingDeath && !DashRamHit(*Body, Dash, Contact.Target, Error)) { return false; }
        // bulk_shove: the skill dash shoves each body it touches (once per dash, Struck).
        if (!Dash.Shove.Shoves.IsEmpty() && Struck && !Struck->bPendingDeath
            && !ShoveOnContact(*Body, Dash.Shove, Dash.Source, Dash.EffectId, Contact.Target, NowMs, Error)) { return false; }
        // 碰碰车: the D dash knocks each contender it touches DAILY.BumperPush along itself (walls stop it; no damage).
        const ILDLifeAuthority* Lives=Authority();
        if (Dash.bBumper && Struck && !Struck->bPendingDeath && Struck->Victim.Kind==ELDVictimKind::Contender
            && !(Lives && Lives->IsContenderProtected(Struck->Victim.EntityId)))
        {
            const FLDDemoContentSnapshot* Content=Catalog();
            ALDCharacter* StruckActor=ActorOf(*Struck);
            if (!Content) { Error=TEXT("A bumper push requires the approved Demo content."); return false; }
            const double PushCm=Cm(Content->Get().Parameters.Daily.BumperPushCm);
            if (StruckActor && PushCm>0.)
            {
                FLDCombatHit Push=RoutePush(nullptr, Dash.EffectId, Contact.Target, Dash.Body, Body->Victim.EntityId, Dash.Source,
                    PushCm, Content->Get().Parameters.Elements.PushMs);
                // Along the dash, through the ordinary knockback: interruptions, diminishing and steady immunity all apply.
                Push.bKnockbackFromAnchor=true;
                Push.KnockbackAnchorCm=FootOf(*StruckActor)-Dash.Direction.GetSafeNormal2D()*100.;
                bool bApplied=false;
                if (!ApplyKnockback(*StruckActor, *Struck, Push, NowMs, bApplied, Error)) { return false; }
            }
        }
        // D02: the hosted dash's first real contact cuts the holder's skills (once per action).
        if (!HasteOtherActives(*Body, Dash.Source, Dash.EffectId, NowMs, nullptr, Error)) { return false; }
        const ELDVictimKind ContactKind=Contact.Target.Victim.Kind;
        if (!OnDashContact(*Body, Dash, ContactKind, NowMs, Error, Contact.Target.Victim.EntityId)) { return false; }
        UE_LOG(LogLDCombat,Log,TEXT("LD_DASH_CONTACT t=%lld src=%s target=%s effect=%s native=%d phase=%d"),
            NowMs,*LDLog::Id(Body->Victim.EntityId),*LDLog::Id(Contact.Target.Victim.EntityId),
            *LDLog::Id(Dash.EffectId),bNativeHit,Dash.bPhase);
    }
    // Mechanics phase 2 (PO-approved 2026-12-20): a dash run into an enemy wall strikes it once for COMBAT.DashWallStrikeADRatio
    // of the dasher's AD.
    if (const FLDDemoContentSnapshot* WallContent=Catalog())
    {
        const int64 StrikeBp=WallContent->Get().Parameters.Grammar.DashWallStrikeADRatioBp;
        for (const auto& Frame : ContactMotion)
        {
            if (!Frame.Dash.IsValid() || !Frame.Batch.IsValid() || StrikeBp<=0) { continue; }
            ALDCharacter* Dasher=nullptr;
            const FLDBodyCombatState* DashBody=FindBody(Frame.Dash->Body,&Dasher);
            if (!DashBody || !Dasher || DashBody->bPendingDeath) { continue; }
            const double DashReach=Dasher->GetCapsuleComponent()->GetScaledCapsuleRadius()+2.;
            for (const auto& Record : Frame.Batch->Records)
            {
                if (Record.Kind!=ELDNativeMotionRecordKind::Movement) { continue; }
                const int32 WallIndex=EnemyWallNear(DashBody->Victim.EntityId,Record.FromFootCm,Record.ToFootCm,DashReach);
                if (WallIndex==INDEX_NONE || Bags[WallIndex].DashStruck.Contains(Frame.Dash->EffectId)) { continue; }
                Bags[WallIndex].DashStruck.Add(Frame.Dash->EffectId);
                FLDCombatHit Strike;
                Strike.HitId=FGuid::NewGuid();
                Strike.EffectId=Frame.Dash->EffectId;
                Strike.SourceBody=Frame.Dash->Body;
                Strike.SourceEntity=DashBody->Victim.EntityId;
                Strike.CreditOwner=DashBody->Victim.Kind==ELDVictimKind::Contender ? DashBody->Victim.EntityId : FGuid();
                Strike.HitClass=ELDCombatHitClass::Ability;
                Strike.SourceADP2=DashBody->AttributeProjection.Final.ADP2;
                Strike.ADRatioBp=StrikeBp;
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_WALL_STRUCK t=%lld by=%s wall=%s kind=dash"),NowMs,*LDLog::Id(DashBody->Victim.EntityId),
                    *LDLog::Id(Bags[WallIndex].Payload.SourceEntity));
                DamageBag(Bags[WallIndex],Strike,NowMs);
                break;
            }
        }
    }
    for (const auto& Frame : ContactMotion)
    {
        if (!Frame.Dash.IsValid() || !Frame.Batch.IsValid() || !Frame.Dash->bReset || Frame.Dash->bRefunded) { continue; }
        ALDCharacter* SourceActor=nullptr;
        FLDBodyCombatState* Body=FindBody(Frame.Dash->Body,&SourceActor);
        if (!Body || !SourceActor || Body->bPendingDeath || Body->Victim.Kind==ELDVictimKind::CampMember) { continue; }
        const double SourceRadius=SourceActor->GetCapsuleComponent()->GetScaledCapsuleRadius();
        for (const auto& Record : Frame.Batch->Records)
        {
            if (Record.Kind != ELDNativeMotionRecordKind::Movement || Record.EndServerSeconds <= Record.StartServerSeconds) { continue; }
            double BagFraction=0.;
            if (FirstBagOnSegment(Body->Victim.EntityId, Record.FromFootCm, Record.ToFootCm, SourceRadius, BagFraction) != INDEX_NONE)
            {
                if (!OnDashContact(*Body, *Frame.Dash, ELDVictimKind::CampMember, NowMs, Error)) { return false; }
                break;
            }
        }
    }
    ContactMotion.Reset();
    return true;
}

void ALDCombatDirector::StopCrashDash(FLDBodyCombatState& Body, FLDCombatDashContact& Dash, int64 NowMs)
{
    ALDCharacter* Actor=nullptr;
    FindBody(Dash.Body,&Actor);
    if (auto* Movement=Actor ? Cast<ULDCharacterMovementComponent>(Actor->GetCharacterMovement()) : nullptr) { Movement->StopDemoDash(); }
    Dash.EndMs=FMath::Min(Dash.EndMs,NowMs);
    Body.DashUntilMs=FMath::Min(Body.DashUntilMs,NowMs);
    if (Body.VoluntaryDash.IsSet() && Body.VoluntaryDash->EffectId==Dash.EffectId)
    { Body.VoluntaryDash->EndMs=FMath::Min(Body.VoluntaryDash->EndMs,NowMs); }
    UE_LOG(LogLDCombat,Log,TEXT("LD_DASH_CRASH t=%lld src=%s effect=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId),*LDLog::Id(Dash.EffectId));
}

bool ALDCombatDirector::OnDashContact(FLDBodyCombatState& Body, FLDCombatDashContact& Dash, ELDVictimKind TargetKind, int64 NowMs, FString& Error,
    const FGuid& TargetEntity)
{
    using namespace LDCombatSkillDetail;
    if (Dash.Body!=FLDCombatBodyRef{Body.Victim,Body.Identity})
    { Error=TEXT("Dash contact belongs to another body life."); return false; }
    // D01 (#330 §5.2.5): hitting an enemy contender resets 100% cooldown and refunds 100% paid momentum; hitting a monster or
    // summon cuts 50% of the dash cooldown and refunds no momentum (once per dash).
    // One target refreshes the dash at most once per DashTargetRefreshMs.
    if (const int64* Until=TargetEntity.IsValid() ? Body.DashRefreshedBy.Find(TargetEntity) : nullptr; Until && *Until>NowMs) { return true; }
    if (Dash.bReset && !Dash.bRefunded)
    {
        if (TargetEntity.IsValid()) { Body.DashRefreshedBy.Add(TargetEntity,NowMs+DashTargetRefreshMs); }
        auto* Record=FindRecord(Body.Victim.EntityId);
        auto* Track=Record ? Record->Tracks.FindByPredicate([&Dash](const auto& Row)
        { return Row.Kind == Dash.Source.Kind && Row.DefinitionId == Dash.Source.DefinitionId; }) : nullptr;
        if (!Track) { Error=TEXT("A dash refresh lost its issuing cooldown track."); return false; }
        Dash.bRefunded=true;
        if (Track->LastEffectId==Dash.EffectId && Track->ReadyAtMs>NowMs)
        {
            if (TargetKind==ELDVictimKind::Contender)
            {
                Track->RefreshReadyAt(NowMs);
                // Only the D dash gets its momentum back; a skill's dash gets its cooldown back and nothing else.
                if (Dash.Source.Kind==ELDCombatSourceKind::Innate && Dash.PaidMomentumP2>0)
                {
                    GrantMomentum(Body,Dash.PaidMomentumP2,ELDMomentumBook::Reaction);
                }
            }
            else
            {
                Track->CutReadyAt(NowMs,Track->LastDurationMs/2);
            }
            MarkViewChanged(Body.Victim.EntityId);
            LedgerCardTriggered(Body, FName(TEXT("card_bump_reset")));
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_DASH_RESET t=%lld src=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId));
        }
    }
    return true;
}
