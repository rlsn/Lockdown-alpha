#include "Combat/LDCombatDirector.h"
#include "LDPropHits.h"
#include "Combat/LDDashContactRules.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDControlRules.h"
#include "Core/LDLog.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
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

bool ALDCombatDirector::IsAggressiveEntry(const FLDCombatBodyRef& Ref, ELDCombatEntry Entry) const
{
    if (Entry != ELDCombatEntry::Dash) { return true; }
    const auto* Body=FindBody(Ref);
    if (!Body) { return false; }
    // D06 and D12: a D that strikes or shocks on contact is an offensive entry.
    TArray<FLDPassiveEffectRef> Phases, Shocks;
    FString Error;
    FLDCombatSourceRef Innate;
    Innate.Kind=ELDCombatSourceKind::Innate;
    Innate.DefinitionId=LDCombatSourceRules::InnateDashId();
    if (!CardsOn(Body->AttributeProjection, ELDDemoEffectOp::DashPhase, Innate, Phases, Error)
        || !CardsOn(Body->AttributeProjection, ELDDemoEffectOp::DashContactElement, Innate, Shocks, Error))
    {
        UE_LOG(LogLDCombat, Error, TEXT("LD_COMBAT_TRIGGER_UNRESOLVED body=%s op=dash_contact error=%s"),
            *LDLog::Id(Ref.Victim.EntityId), *Error);
        return true;
    }
    return !Phases.IsEmpty() || !Shocks.IsEmpty();
}

void ALDCombatDirector::CaptureSkillMotion(TSharedPtr<const FLDNativeMotionBatch> Batch)
{
    const auto* Body=FindBody(Batch->Body);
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
    FVector Aim=FVector(Action.Direction.X,Action.Direction.Y,0.).GetSafeNormal2D();
    if (Aim.IsNearlyZero() && Releaser) { Aim=Releaser->GetActorForwardVector().GetSafeNormal2D(); }
    const FVector Behind=SelfFoot-Aim*SelfBagBehindCm;
    const auto* Impact=Op(Values, ELDDemoEffectOp::GroundImpact);
    const auto* Trap=Op(Values, ELDDemoEffectOp::ContactTrap);
    const auto* Bag=Op(Values, ELDDemoEffectOp::Bag);
    if (!Bag && !Impact && !Trap) { return true; }
    if (!Releaser) { Error=TEXT("A ground skill lost its releasing body."); return false; }
    // The point a creation stands on: the requested point within reach, or where a flight stopped.
    FVector Point=SelfFoot + FVector(Action.TargetPoint.X-SelfFoot.X, Action.TargetPoint.Y-SelfFoot.Y, 0).GetClampedToMaxSize(GroundReachCm);
    Point.Z=Action.TargetPoint.Z;
    if (bLandingDelivery) { Point=Action.TargetPoint; }
    // double_stall: every bag and trap also stands at its caster (a bag just behind it; in front of it for a self release).
    TArray<FLDPassiveEffectRef> Stalls;
    if (!HostedOn(Body.AttributeProjection, ELDDemoEffectOp::DoubleStall, Payload.Source, Stalls, Error)) { return false; }
    const bool bStall=!Stalls.IsEmpty();
    const FVector Front=SelfFoot+Aim*SelfBagBehindCm;
    // N4: the bag stands at the target point; beside a ground impact it stands just past the blast, so the impact still lands.
    if (Bag)
    {
        FVector Centre=bSelf && !bLandingDelivery ? Behind : Point;
        if (Impact && (!bSelf || bLandingDelivery)) { Centre+=Aim*Cm(Impact->RadiusCm); }
        TArray<FVector> Spots{Centre};
        if (bStall) { Spots.Add(bSelf ? Front : Behind); }
        for (const FVector& Spot : Spots)
        {
            // PlaceBag appends the new bag (after dropping the oldest at the cap) or fails.
            if (!PlaceBag(Body, Payload, *Bag, Spot, NowMs, Error)) { return false; }
            FLDCombatBag& Placed=Bags.Last();
            // bag_reflect: the skill's bag turns enemy flights back.
            if (Op(Values, ELDDemoEffectOp::BagReflect)) { Placed.bReflect = true; }
            // bag_slide: the bag slides out away from its caster as it lands, and again when a knockback hit strikes it (SlideBag).
            if (const auto* Slide = Op(Values, ELDDemoEffectOp::BagSlide))
            {
                Placed.SlideDistanceCm = double(Slide->DistanceCm.Numerator) / FMath::Max<int64>(Slide->DistanceCm.Denominator, 1);
                Placed.SlidePushCm = double(Slide->ExtraDistanceCm.Numerator) / FMath::Max<int64>(Slide->ExtraDistanceCm.Denominator, 1);
                const FVector Away=FVector(Spot.X-SelfFoot.X, Spot.Y-SelfFoot.Y, 0.).GetSafeNormal();
                Placed.SlideDir=Away.IsNearlyZero() ? Aim : Away;
                Placed.SlideLeftCm=Placed.SlideDistanceCm;
                Placed.SlidePushed.Reset();
                Placed.MovedAtMs=NowMs;
            }
        }
        bHandled=!bSelf;
        // A crafted skill may carry a trap or an impact beside its bag.
        if (!Impact && !Trap) { return true; }
    }
    TArray<FVector> GroundSpots{bSelf && !bLandingDelivery ? SelfFoot : Point};
    if (bStall && Trap) { GroundSpots.Add(bSelf ? Front : SelfFoot); }
    for (int32 SpotIndex=0; SpotIndex < GroundSpots.Num(); ++SpotIndex)
    {
        const auto& Shape=Impact ? *Impact : *Trap;
        FLDCombatGroundEffect Ground;
        Ground.Payload=Payload;
        Ground.CentreCm=GroundSpots[SpotIndex];
        // C-12: an impact previewed through its windup lands on that landing and keeps its observed key.
        if (Impact && SpotIndex == 0 && Action.Landing.IsSet())
        {
            Ground.CentreCm=Action.Landing->CentreCm;
            Ground.ObservedKey=Action.Landing->ObservedKey;
        }
        // A trap keeps its own observed key: a crafted release may leave a zone under the same effect id.
        else if (Trap) { Ground.ObservedKey=FGuid::NewGuid(); }
        Ground.RadiusCm=Cm(Shape.RadiusCm);
        Ground.InnerRadiusCm=Cm(Shape.DistanceCm);
        Ground.OuterRatioBp=Impact ? Shape.RatioBp : 10000;
        Ground.bTrap=Trap != nullptr;
        Ground.Origin=Trap ? ELDCombatGroundOrigin::Trap : ELDCombatGroundOrigin::Impact;
        if (Trap)
        {
            // S19 (spec §9): armed from its placement for its life; a trigger starts its own fuse (AdvanceSkillContent).
            Ground.ReadyAtMs=NowMs;
            Ground.FuseMs=Shape.DelayMs;
            if (Ground.FuseMs < 0 || !LDMatchLifecycle::AddDurationMs(NowMs, Shape.DurationMs, Ground.ExpiresAtMs, Error)) { return false; }
        }
        else if (!LDMatchLifecycle::AddDurationMs(NowMs, Shape.DelayMs, Ground.ReadyAtMs, Error)
            || !LDMatchLifecycle::AddDurationMs(Ground.ReadyAtMs, Shape.DurationMs, Ground.ExpiresAtMs, Error)) { return false; }
        if (Trap)
        {
            // One trap per owner (content §4; Y12 adds one per copy): a newer one ends the oldest, armed or fusing, without its
            // blast.
            const int32 Allowed=1+Stalls.Num();
            TArray<int32> Owned;
            for (int32 Index=0; Index < GroundEffects.Num(); ++Index)
            {
                if (GroundEffects[Index].bTrap && GroundEffects[Index].Payload.SourceEntity == Body.Victim.EntityId) { Owned.Add(Index); }
            }
            Owned.Sort([this](int32 Left, int32 Right) { return GroundEffects[Left].CreatedSerial < GroundEffects[Right].CreatedSerial; });
            const int32 EvictCount=FMath::Max(0,Owned.Num()-Allowed+1);
            Owned.SetNum(EvictCount);
            Owned.Sort();
            for (int32 Drop=Owned.Num()-1; Drop >= 0; --Drop)
            {
                if (GroundEffects.IsValidIndex(Owned[Drop])) { GroundEffects.RemoveAt(Owned[Drop]); }
            }
            Ground.CreatedSerial=++NextAreaSerial;
        }
        GroundEffects.Add(MoveTemp(Ground));
        bHandled=!bSelf;
    }
    return true;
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
                if (!CreationEnded(Ground.Payload, Ground.CentreCm, Error)) { return false; }
                GroundEffects.RemoveAt(Index);
                continue;
            }
            if (!CollectAreaTargets(Ground.CentreCm, Ground.InnerRadiusCm, Holder,
                Ground.Payload.SourceEntity, Targets, Error)) { return false; }
            if (Targets.IsEmpty()) { continue; }
            Ground.bTriggered=true;
            if (!LDMatchLifecycle::AddDurationMs(NowMs, Ground.FuseMs, Ground.ReadyAtMs, Error)) { return false; }
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TRAP_TRIGGERED t=%lld owner=%s blast_at=%lld"),NowMs,
                *LDLog::Id(Ground.Payload.SourceEntity),Ground.ReadyAtMs);
            if (Ground.ReadyAtMs > NowMs) { continue; }
        }
        if (!CollectAreaTargets(Ground.CentreCm, Ground.RadiusCm, Holder, Ground.Payload.SourceEntity, Targets, Error)) { return false; }
        for (const auto& Ref : Targets)
        {
            ALDCharacter* Target=nullptr;
            if (!FindBody(Ref, &Target) || !Target) { continue; }
            auto Hit=Ground.Payload;
            Hit.HitId=FGuid::NewGuid();
            Hit.Target=Ref;
            if (!Ground.bTrap && FVector::Dist2D(Ground.CentreCm, FootOf(*Target)) > Ground.InnerRadiusCm)
            {
                Hit.DeliveryScaleBp=Hit.DeliveryScaleBp/10000*Ground.OuterRatioBp+Hit.DeliveryScaleBp%10000*Ground.OuterRatioBp/10000;
                Hit.RootDurationMs=0;
            }
            // A blast pushes away from its own point; a centre pull (an anchored pull) gathers toward it.
            if (Hit.KnockbackCm > 0 && (!Hit.bKnockbackPull || Hit.bKnockbackFromAnchor))
            { Hit.bKnockbackFromAnchor=true; Hit.KnockbackAnchorCm=Ground.CentreCm; }
            PendingHits.Add(MoveTemp(Hit));
        }
        if (!HitBagsInCircle(Ground.CentreCm, Ground.RadiusCm, Ground.Payload, NowMs, Error)) { return false; }
        LDPropHits::Circle(*GetWorld(), Ground.CentreCm, Ground.RadiusCm, Ground.Payload,
            Ground.InnerRadiusCm, Ground.bTrap || Ground.OuterRatioBp>0);
        if (Ground.bTrap && !CreationEnded(Ground.Payload, Ground.CentreCm, Error)) { return false; }
        GroundEffects.RemoveAt(Index);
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
            || (Source->Victim.Kind==ELDVictimKind::Contender && (Mode->IsContenderProtected(Source->Victim.EntityId)
                || Mode->IsInputLocked(Mode->GetMatchContext(),Source->Victim.EntityId)))) { continue; }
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
                { Prop->AcceptDamage(Dash.EffectId); }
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
            PendingHits.Add(MoveTemp(Hit));
            --Dash.NativeHitsRemaining;
        }
        if (Body->Victim.Kind==ELDVictimKind::CampMember) { continue; }
        // D06: a phasing dash strikes every body it passes with a basic (no combo step); D12 shocks it.
        if (Dash.bPhase)
        {
            FLDCombatHit Strike;
            if (!MakeBasicStrike(*Body, Contact.Target, Strike, Error)) { return false; }
            PendingHits.Add(MoveTemp(Strike));
            LedgerCardTriggered(*Body, FName(TEXT("card_pass_through")));
        }
        TArray<FLDPassiveEffectRef> Shocks;
        if (!CardsOn(Body->AttributeProjection, ELDDemoEffectOp::DashContactElement, Dash.Source, Shocks, Error)) { return false; }
        FLDBodyCombatState* Struck=FindBody(Contact.Target);
        for (const FLDPassiveEffectRef& Shock : Shocks)
        {
            if (!Struck || Struck->bPendingDeath) { break; }
            FLDElementApplier Applier;
            Applier.SourceEntity=Body->Victim.EntityId;
            Applier.SourceBody=Dash.Body;
            Applier.CreditOwner=Body->Victim.Kind==ELDVictimKind::Contender ? Body->Victim.EntityId : FGuid();
            Applier.Source=Shock.Source;
            Applier.Level=GrowthLevelOf(*Body);
            Applier.SourceAPP2=FMath::Max<int64>(Body->AttributeProjection.Final.APP2, 0);
            // An element-less shock carries the element of the holder's latest skill (SpellbladeElement), if any.
            const ELDCombatElement Kind=Shock.Effect.Element==ELDDemoElement::None ? Body->SpellbladeElement
                : LDCombatElements::FromDemo(Shock.Effect.Element);
            if (Kind==ELDCombatElement::None) { continue; }
            if (!ApplyElement(*Struck, Kind, Applier, Kind==ELDCombatElement::Fire ? 1 : 0, FGuid::NewGuid(), NowMs, Error)) { return false; }
            LedgerCardTriggered(*Body, Shock.Key);
        }
        // D07: the D dash rams the body it touches.
        if (Struck && !Struck->bPendingDeath && !DashRamHit(*Body, Dash, Contact.Target, Error)) { return false; }
        // D02: the hosted dash's first real contact cuts the holder's skills (once per action).
        if (!HasteOtherActives(*Body, Dash.Source, Dash.EffectId, NowMs, Error)) { return false; }
        const ELDVictimKind ContactKind=Contact.Target.Victim.Kind;
        if (!OnDashContact(*Body, Dash, ContactKind, NowMs, Error, Contact.Target.Victim.EntityId)) { return false; }
        UE_LOG(LogLDCombat,Log,TEXT("LD_DASH_CONTACT t=%lld src=%s target=%s effect=%s native=%d phase=%d"),
            NowMs,*LDLog::Id(Body->Victim.EntityId),*LDLog::Id(Contact.Target.Victim.EntityId),
            *LDLog::Id(Dash.EffectId),bNativeHit,Dash.bPhase);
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
                Track->ReadyAtMs=NowMs;
                if (Dash.PaidMomentumP2>0)
                {
                    GrantMomentum(Body,Dash.PaidMomentumP2,ELDMomentumBook::Reaction);
                }
            }
            else
            {
                Track->ReadyAtMs=LDCombatSourceRules::ReduceReadyAt(Track->ReadyAtMs,NowMs,Track->LastDurationMs/2);
            }
            MarkViewChanged(Body.Victim.EntityId);
            LedgerCardTriggered(Body, FName(TEXT("card_bump_reset")));
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_DASH_RESET t=%lld src=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId));
        }
    }
    return true;
}
