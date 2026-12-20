#include "Combat/LDCombatDirector.h"
#include "LDPropHits.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDSkillCraft.h"
#include "Core/LDLog.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Engine/World.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"

// Spec §5 N4 占座书包 (CONTENT_AND_BALANCE §4.2): a Combat-owned obstacle, not a body. It blocks bodies (a server blocker
// and, while seen, the owning client's observation proxy) and the enemy flights that reach it; enemy flights, ground blasts,
// channelled cones and release areas damage it. When its life runs out or it is knocked out it blows: damage to
// the owner's enemies around it, with its branch terms.

int64 ALDCombatDirector::RawBagDamageP2(const FLDCombatHit& Hit)
{
    // The hit's own amount before crits, factors and resistances: a bag has none of them.
    const auto ScaleTerm = [](int64 ValueP2, int64 RatioBp) -> int64
    {
        if (ValueP2 <= 0 || RatioBp <= 0) { return 0; }
        return ValueP2 / 10000 * RatioBp + ValueP2 % 10000 * RatioBp / 10000;
    };
    const int64 Scale = Hit.DeliveryScaleBp > 0 ? Hit.DeliveryScaleBp : 10000;
    const int64 Raw = FMath::Max<int64>(Hit.BaseP2, 0) + ScaleTerm(Hit.SourceADP2, Hit.ADRatioBp)
        + ScaleTerm(Hit.SourceAPP2, Hit.APRatioBp);
    // The package multiplier (a cordon or third-wave boost, an auto-recast share) scales the hit's own amount too.
    const int64 Package = Hit.PackageScaleBp > 0 ? Hit.PackageScaleBp : 10000;
    return ScaleTerm(ScaleTerm(FMath::Max<int64>(Raw, 0), Scale), Package);
}

bool ALDCombatDirector::BagIsEnemyOf(const FLDCombatBag& Bag, const FGuid& Source) const
{
    if (!Source.IsValid() || Source == Bag.Payload.SourceEntity) { return false; }
    FGuid BagGroup, SourceGroup;
    const bool bBag = ActingGroup(Bag.Payload.SourceEntity, BagGroup), bSource = ActingGroup(Source, SourceGroup);
    return bBag == bSource && (!bBag || BagGroup == SourceGroup);
}

ALDCombatDirector::FGrownBag ALDCombatDirector::GrownBagOf(const FLDDemoEffectDefinition& Bag, double GrowScale,
    const FLDDemoRational& WallCap)
{
    const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / Value.Denominator : 0.; };
    const double Grow = FMath::IsFinite(GrowScale) && GrowScale > 0. ? GrowScale : 1.;
    FGrownBag Out;
    Out.BodyCm = Cm(Bag.DistanceCm) * Grow;
    Out.BlastCm = Cm(Bag.RadiusCm) * Grow;
    double RunCm = Cm(Bag.ExtraDistanceCm) * Grow;
    const double CapCm = Cm(WallCap);
    if (RunCm > 0. && CapCm > 0. && RunCm + 2. * Out.BodyCm > CapCm)
    {
        const double HeldCm = CapCm - 2. * Out.BodyCm;
        RunCm = HeldCm > 0. ? HeldCm : 1.;
    }
    Out.HalfLengthCm = RunCm * .5;
    return Out;
}

bool ALDCombatDirector::PlaceBag(FLDBodyCombatState& Body, const FLDCombatHit& Payload, const FLDDemoEffectDefinition& Effect,
    const FVector& Centre, int64 NowMs, FString& Error, bool bStake, const FVector& Along, double GrowScale, const FLDDemoRational& WallCap)
{
    UWorld* World = GetWorld();
    if (!World) { Error = TEXT("A bag needs the authority world."); return false; }
    FLDCombatBag Bag;
    Bag.Payload = Payload;
    Bag.ObservedKey = FGuid::NewGuid();
    Bag.CentreCm = Centre;
    const FGrownBag Grown = GrownBagOf(Effect, GrowScale, WallCap);
    Bag.BodyRadiusCm = Grown.BodyCm;
    Bag.BlastRadiusCm = Grown.BlastCm;
    Bag.HalfLengthCm = Grown.HalfLengthCm;
    Bag.Along = FVector(Along.X, Along.Y, 0.).GetSafeNormal();
    if (Bag.Along.IsNearlyZero()) { Bag.Along = FVector(1, 0, 0); }
    Bag.CreatedSerial = ++NextAreaSerial;
    Bag.bStake = bStake;
    // Life: base + per level above the first + a share of the caster's max HP (筑墙), at the caster's level now; a dynamite
    // bag (B) keeps RatioBp of it (LDSkillCraft::BagLifeP2).
    const int64 Level = FMath::Max(GrowthLevelOf(Body), 1);
    int64 HpP2 = LDSkillCraft::BagLifeP2(Effect, Level, Body.Resources.MaxHpP2);
    {
        TArray<FLDPassiveEffectRef> Rogue;
        if (!CollectPassiveEffects(Body.AttributeProjection, ELDDemoEffectOp::RogueWorks, Rogue, Error)) { return false; }
        int64 ShareBp = 0;
        for (const FLDPassiveEffectRef& Ref : Rogue) { ShareBp += Ref.Effect.RatioBp; }
        if (ShareBp > 0)
        {
            HpP2 += Body.Resources.MaxHpP2 / 10000 * ShareBp + Body.Resources.MaxHpP2 % 10000 * ShareBp / 10000;
            LedgerCardTriggered(Body, Rogue[0].Key);
        }
    }
    Bag.HpP2 = FMath::Max<int64>(HpP2, 1);
    Bag.MaxHpP2 = Bag.HpP2;
    Bag.PlacedAtMs = NowMs;
    if (Bag.BodyRadiusCm <= 0 || Bag.BlastRadiusCm <= 0 || !LDMatchLifecycle::AddDurationMs(NowMs, Effect.DurationMs, Bag.ExpiresAtMs, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("A bag needs a body, a blast and a life."); }
        return false;
    }
    // One skill keeps Count live bags (A: two), Y12 one more per copy; the oldest goes quietly. Mechanics phase 2 (PO-approved
    // 2026-12-20): a skill keeps COMBAT.CreationLiveCap live walls per copy as well, the oldest sinking when another rises.
    const FLDDemoContentSnapshot* Content = Catalog();
    if (!Content) { Error = TEXT("A bag needs the approved Demo content."); return false; }
    const FLDDemoGrammarParameters& Grammar = Content->Get().Parameters.Grammar;
    const bool bWall = Bag.HalfLengthCm > 0 && !bStake;
    int32 Allowed = FMath::Max(Effect.Count, 1);
    TArray<FLDPassiveEffectRef> Stalls;
    if (!HostedOn(Body.AttributeProjection, ELDDemoEffectOp::DoubleStall, Payload.Source, Stalls, Error)) { return false; }
    Allowed += Stalls.Num();
    if (bWall) { Allowed *= FMath::Max(Grammar.CreationLiveCap, 1); }
    TArray<int32> Owned;
    for (int32 Index = 0; Index < Bags.Num(); ++Index)
    {
        if (Bags[Index].Payload.SourceEntity == Body.Victim.EntityId && Bags[Index].Payload.Source == Payload.Source
            && Bags[Index].bStake == bStake && (Bags[Index].HalfLengthCm > 0) == (Bag.HalfLengthCm > 0)) { Owned.Add(Index); }
    }
    for (int32 Drop = Owned.Num() - Allowed; Drop >= 0; --Drop)
    {
        if (bWall)
        {
            UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_WALL_SINK t=%lld owner=%s via=%s cap=%d"), NowMs, *LDLog::Id(Body.Victim.EntityId),
                *LDLog::Source(Payload.Source), Allowed);
        }
        RemoveBag(Owned[Drop]);
    }
    // A wall stands on the walkable ground under its middle (the requested height may be the caster's, a clamped point's).
    if (Bag.HalfLengthCm > 0)
    {
        FVector Ground;
        if (LDCreationGround::GroundNear(*World, Bag.CentreCm, Ground)) { Bag.CentreCm.Z = Ground.Z; }
    }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Params.ObjectFlags |= RF_Transient;
    ALDCombatBagBlocker* Blocker = World->SpawnActor<ALDCombatBagBlocker>(Params);
    if (!Blocker) { Error = TEXT("The bag's blocker could not be spawned."); return false; }
    Bag.Blocker = Blocker;
    ShapeBagBlocker(Bag);
    GhostBodiesInBag(Bag);
    // Mechanics phase 2: a wall rises for COMBAT.WallRiseSec (a warning shows its footprint; shots, blasts and strikes pass it
    // meanwhile, and whoever stood on it is walked through), then stands and shoulders whoever is still on it out (RaiseWall).
    if (bWall && Grammar.WallRiseMs > 0)
    {
        Bag.bRisen = false;
        if (!LDMatchLifecycle::AddDurationMs(NowMs, Grammar.WallRiseMs, Bag.RiseUntilMs, Error)) { return false; }
    }
    UE_LOG(LogLDCombat, Log, TEXT("LD_BAG t=%lld owner=%s via=%s centre=%s hp=%lld blast=%.0f until=%lld length=%.0f along=%s bouncy=%d"), NowMs,
        *LDLog::Id(Body.Victim.EntityId), *LDLog::Source(Payload.Source), *Centre.ToCompactString(), Bag.HpP2, Bag.BlastRadiusCm,
        Bag.ExpiresAtMs, Bag.HalfLengthCm * 2., *Bag.Along.ToCompactString(), Bag.bBouncy ? 1 : 0);
    NoteBlinkAnchor(Bag.Payload.SourceEntity, Bag.Payload.EffectId, NowMs);
    Bags.Add(MoveTemp(Bag));
    return true;
}

void ALDCombatDirector::GhostBodiesInBag(FLDCombatBag& Bag)
{
    // A body the bag lands, slides or rides on is not trapped inside it: the blocker lets that body walk out, then holds it like
    // any other (ReleaseBagGhosts).
    ALDCombatBagBlocker* Blocker = Cast<ALDCombatBagBlocker>(Bag.Blocker.Get());
    if (!Blocker || !Blocker->GetActorEnableCollision()) { return; }
    for (const auto& Pair : Bodies)
    {
        ALDCharacter* Standing = Pair.Key.Get();
        // A body its slide carries stays held by it (it is pushed on ahead, never walked through).
        if (!Standing || Bag.Ghosts.Contains(Standing) || Bag.SlideCarried.Contains(Pair.Value.Victim.EntityId)
            || !Blocker->Footprint().Holds(FootOf(*Standing), Standing->GetCapsuleComponent()->GetScaledCapsuleRadius() + 1.))
        { continue; }
        Standing->GetCapsuleComponent()->IgnoreActorWhenMoving(Blocker, true);
        Bag.Ghosts.Add(Standing);
    }
}

void ALDCombatDirector::ShapeBagBlocker(const FLDCombatBag& Bag)
{
    if (ALDCombatBagBlocker* Blocker = Cast<ALDCombatBagBlocker>(Bag.Blocker.Get()))
    {
        Blocker->Shape(Bag.CentreCm, FVector2D(Bag.Along.X, Bag.Along.Y), Bag.HalfLengthCm + Bag.BodyRadiusCm, Bag.BodyRadiusCm,
            ALDCombatBagBlocker::HeightCm, Bag.HalfLengthCm > 0);
    }
}

void ALDCombatDirector::ReleaseBagGhosts(FLDCombatBag& Bag, bool bAll)
{
    const ALDCombatBagBlocker* Blocker = Cast<ALDCombatBagBlocker>(Bag.Blocker.Get());
    for (int32 Index = Bag.Ghosts.Num() - 1; Index >= 0; --Index)
    {
        ALDCharacter* Ghost = Bag.Ghosts[Index].Get();
        // Clear once its capsule no longer touches the footprint (a hair of margin, so it cannot snag on the edge it left by).
        if (Ghost && Blocker && !bAll && Blocker->Footprint().Holds(FootOf(*Ghost), Ghost->GetCapsuleComponent()->GetScaledCapsuleRadius() + 2.))
        { continue; }
        if (Ghost && Bag.Blocker.IsValid()) { Ghost->GetCapsuleComponent()->IgnoreActorWhenMoving(Bag.Blocker.Get(), false); }
        Bag.Ghosts.RemoveAt(Index);
    }
}

FVector ALDCombatDirector::BagNearest(const FLDCombatBag& Bag, const FVector& Point)
{
    if (Bag.HalfLengthCm <= 0) { return Bag.CentreCm; }
    const double Along = FMath::Clamp(FVector::DotProduct(FVector(Point.X - Bag.CentreCm.X, Point.Y - Bag.CentreCm.Y, 0.), Bag.Along),
        -Bag.HalfLengthCm, Bag.HalfLengthCm);
    return Bag.CentreCm + Bag.Along * Along;
}

double ALDCombatDirector::BagGap2D(const FLDCombatBag& Bag, const FVector& Point)
{
    return FMath::Max(FVector::Dist2D(BagNearest(Bag, Point), Point) - Bag.BodyRadiusCm, 0.);
}

double ALDCombatDirector::BagGapToSegment(const FLDCombatBag& Bag, const FVector& From, const FVector& To, double& OutFraction)
{
    const FVector A(From.X, From.Y, 0.), B(To.X, To.Y, 0.);
    const FVector C(Bag.CentreCm.X, Bag.CentreCm.Y, 0.);
    FVector OnSegment, OnBag;
    FMath::SegmentDistToSegmentSafe(A, B, C - Bag.Along * Bag.HalfLengthCm, C + Bag.Along * Bag.HalfLengthCm, OnSegment, OnBag);
    const double Length = FVector::Dist(A, B);
    OutFraction = Length > KINDA_SMALL_NUMBER ? FMath::Clamp(FVector::Dist(A, OnSegment) / Length, 0., 1.) : 0.;
    return FMath::Max(FVector::Dist(OnSegment, OnBag) - Bag.BodyRadiusCm, 0.);
}

FVector ALDCombatDirector::BagFaceNormal(const FLDCombatBag& Bag, const FVector& Point, const FVector& Way)
{
    const FVector Off(Point.X - BagNearest(Bag, Point).X, Point.Y - BagNearest(Bag, Point).Y, 0.);
    if (!Off.IsNearlyZero(1.)) { return Off.GetSafeNormal(); }
    // A mover already on the body line turns off the face it came from.
    const FVector Side(-Bag.Along.Y, Bag.Along.X, 0.);
    const FVector In(Way.X, Way.Y, 0.);
    if (Bag.HalfLengthCm <= 0 || In.IsNearlyZero()) { return -In.GetSafeNormal(); }
    return FVector::DotProduct(In, Side) > 0 ? -Side : Side;
}

void ALDCombatDirector::RemoveBag(int32 Index)
{
    if (!Bags.IsValidIndex(Index)) { return; }
    ReleaseBagGhosts(Bags[Index], true);
    if (AActor* Blocker = Bags[Index].Blocker.Get()) { Blocker->Destroy(); }
    Bags.RemoveAt(Index);
}

void ALDCombatDirector::RemoveBags(TFunctionRef<bool(const FLDCombatBag&)> Which)
{
    for (int32 Index = Bags.Num() - 1; Index >= 0; --Index)
    {
        if (Which(Bags[Index])) { RemoveBag(Index); }
    }
}

void ALDCombatDirector::DamageBag(FLDCombatBag& Bag, const FLDCombatHit& Hit, int64 NowMs)
{
    if (Bag.HpP2 <= 0) { return; }
    // demolish: a struck bag or wall goes off at once, whoever made it (DemolishInCircle).
    if (!Bag.bEscort && Hit.DemolishBp > 0 && Hit.EffectId.IsValid() && Hit.EffectId != Bag.Payload.EffectId) { Bag.Payload = Hit; }
    int64 Raw = Hit.DemolishBp > 0 ? Bag.HpP2 : RawBagDamageP2(Hit);
    Bag.HpP2 -= FMath::Min(Raw, Bag.HpP2);
    UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_HIT t=%lld owner=%s by=%s via=%s damage=%lld hp=%lld"), NowMs, *LDLog::Id(Bag.Payload.SourceEntity),
        *LDLog::Id(Hit.SourceEntity), *LDLog::Source(Hit.Source), Raw, Bag.HpP2);
}

bool ALDCombatDirector::AreaSees(const FVector& Anchor, const FVector& Point, bool& bSees, FString& Error) const
{
    bSees = false;
    const ILDLifeAuthority* Mode = Authority();
    const UWorld* CurrentWorld = GetWorld();
    const ULDMapRegistry* Registry = CurrentWorld ? CurrentWorld->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!Mode || !Mode->GetVisionAuthority() || !Registry)
    {
        Error = TEXT("An area reaching a bag requires the observation owner and the registered world.");
        return false;
    }
    const ALDVisionDirector* Vision = Mode->GetVisionAuthority();
    // The part of a wall standing past the world's edge is out of every area's reach; an anchor outside it still faults.
    if (Vision->InSightBounds(Anchor) && !Vision->InSightBounds(Point)) { return true; }
    const ELDSightResult Sight = Vision->TraceReach(Anchor, Point, Registry->Revision());
    if (Sight == ELDSightResult::Visible) { bSees = true; }
    else if (Sight != ELDSightResult::Blocked && Sight != ELDSightResult::OutOfRange)
    {
        Error = TEXT("Area sight failed on a bag.");
        return false;
    }
    return true;
}

bool ALDCombatDirector::HitBagsInCircle(const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs, FString& Error,
    int32* InOutUnvisitedGroundCount, const FVector& HalfLine)
{
    const FVector Half(HalfLine.X, HalfLine.Y, 0.);
    for (FLDCombatBag& Bag : Bags)
    {
        const bool bEnemy = BagIsEnemyOf(Bag, Payload.SourceEntity);
        const bool bOwn = IsOwnCreationHit(Payload, Bag.Payload.SourceEntity, Bag.Payload.EffectId);
        if (!bEnemy && !bOwn) { continue; }
        // The closest points of the area's anchor (a point, or the part of a wall's line inside the world) and the bag's body line.
        FVector From = Centre, Near = BagNearest(Bag, Centre);
        if (!Half.IsNearlyZero())
        {
            const FVector Flat(Centre.X, Centre.Y, 0.), Mid(Bag.CentreCm.X, Bag.CentreCm.Y, 0.);
            const FVector Body = FVector(Bag.Along.X, Bag.Along.Y, 0.) * FMath::Max(Bag.HalfLengthCm, 0.);
            FMath::SegmentDistToSegmentSafe(Flat - Half, Flat + Half, Mid - Body, Mid + Body, From, Near);
            From = ReachableOnLine(Centre, HalfLine, From);
            Near = BagNearest(Bag, From);
        }
        if (FVector::Dist2D(Near, From) > RadiusCm + Bag.BodyRadiusCm) { continue; }
        bool bSees = false;
        if (!AreaSees(From, Near, bSees, Error)) { return false; }
        if (!bSees || WallShields(From, Near, &Bag)) { continue; }
        if (bEnemy) { DamageBag(Bag, Payload, NowMs); continue; }
        if (!OwnBagRiders(Bag, Payload, NowMs, Error)) { return false; }
        TouchOwnBag(Bag, Payload, From, NowMs);
    }
    if (!TouchOwnTraps(Centre, RadiusCm, Payload, NowMs, Error, HalfLine)) { return false; }
    // demolish: the area also ends the enemy traps and zones it reaches.
    if (Payload.DemolishBp > 0) { DemolishInCircle(Centre, RadiusCm, Payload, NowMs, InOutUnvisitedGroundCount, HalfLine); }
    return true;
}

bool ALDCombatDirector::IsOwnCreationHit(const FLDCombatHit& Payload, const FGuid& CreationOwner, const FGuid& CreationEffect) const
{
    // Another release of the same owner: the release that made the creation never reaches it.
    return Payload.SourceEntity.IsValid() && Payload.SourceEntity == CreationOwner && Payload.EffectId.IsValid()
        && Payload.EffectId != CreationEffect;
}

void ALDCombatDirector::TouchOwnBag(FLDCombatBag& Bag, const FLDCombatHit& Hit, const FVector& From, int64 NowMs)
{
    // A link stake stands for its owner's line: the owner's own hits and pushes neither move nor set it off.
    if (Bag.bEscort || Bag.bStake || Bag.HpP2 <= 0) { return; }
    if (Hit.KnockbackCm > 0)
    {
        // A push slides the bag away from where the hit came from, a pull toward it (stopping short as a body would); the
        // sliding bag settles its own release on every body it runs into (AdvanceLibrary).
        FVector Away = FVector(Bag.CentreCm.X - From.X, Bag.CentreCm.Y - From.Y, 0.);
        if (Away.IsNearlyZero())
        {
            ALDCharacter* Caster = nullptr;
            FindBody(Hit.SourceBody, &Caster);
            if (Caster) { Away = FVector(Bag.CentreCm.X - FootOf(*Caster).X, Bag.CentreCm.Y - FootOf(*Caster).Y, 0.); }
        }
        if (Away.IsNearlyZero()) { return; }
        double Distance = Hit.KnockbackCm;
        if (Hit.bKnockbackPull)
        {
            Distance = FMath::Min(Distance, FMath::Max(Away.Size2D() - Hit.KnockbackStopCm, 0.));
            Away = -Away;
        }
        if (Distance <= 1.) { return; }
        CueCreation(Bag.ObservedKey, LDObservation::CueMoved, Bag.CentreCm, NowMs);
        Bag.SlideDir = Away.GetSafeNormal2D();
        // slide_on on the bag's own release (rule B): it slides on past the push.
        Bag.SlideLeftCm = Distance + FMath::Max(Bag.Payload.KnockbackSlideCm, 0.);
        Bag.SlideFlownCm = 0;
        Bag.SlidePushed.Reset(); Bag.SlideCarried.Reset();
        Bag.MovedAtMs = NowMs;
        // A link_line stake carries no direct payload while sliding; ending it still settles its creation burst.
        Bag.bSlideSettles = !Bag.bStake;
        Bag.SlideBouncesLeft = Bag.SlideBounces;
        Bag.SlideHomeCm = Hit.bKnockbackReturn ? Hit.KnockbackReturnCm : FVector::ZeroVector;
        UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_OWN_SLIDE t=%lld owner=%s via=%s cm=%.0f pull=%d"), NowMs, *LDLog::Id(Bag.Payload.SourceEntity),
            *LDLog::Source(Hit.Source), Distance, Hit.bKnockbackPull ? 1 : 0);
        return;
    }
    // A damaging hit sets a bag off: it is knocked out and blows on the next bag pass (AdvanceBags). A wall is set off only by
    // its time, an enemy breaking it, a demolition or its owner's chain bolt: its owner's other hits leave it standing.
    if (RawBagDamageP2(Hit) <= 0 || Bag.HalfLengthCm > 0) { return; }
    Bag.HpP2 = 0;
    UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_OWN_SETOFF t=%lld owner=%s via=%s"), NowMs, *LDLog::Id(Bag.Payload.SourceEntity),
        *LDLog::Source(Hit.Source));
}

bool ALDCombatDirector::TouchOwnTraps(const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs, FString& Error,
    const FVector& HalfLine)
{
    if (Payload.KnockbackCm <= 0 && RawBagDamageP2(Payload) <= 0) { return true; }
    for (FLDCombatGroundEffect& Ground : GroundEffects)
    {
        // A wall's blast reaches the trap from the point of its line nearest it, inside the world.
        const FVector From = ReachableOnLine(Centre, HalfLine, Ground.CentreCm);
        if (!Ground.bTrap || Ground.bTriggered || !IsOwnCreationHit(Payload, Ground.Payload.SourceEntity, Ground.Payload.EffectId)
            || FVector::Dist2D(Ground.CentreCm, From) > RadiusCm + Ground.InnerRadiusCm) { continue; }
        // As for a bag, a wall between the area and the trap keeps it out of reach.
        bool bSees = false;
        if (!AreaSees(From, Ground.CentreCm, bSees, Error)) { return false; }
        if (!bSees) { continue; }
        // A pull gathers the trap toward its centre (stopping short as a body would) and leaves it armed.
        if (Payload.KnockbackCm > 0 && Payload.bKnockbackPull)
        {
            const FVector Toward(From.X - Ground.CentreCm.X, From.Y - Ground.CentreCm.Y, 0.);
            const double Distance = FMath::Min(Payload.KnockbackCm, FMath::Max(Toward.Size2D() - Payload.KnockbackStopCm, 0.));
            if (Distance > 1.)
            {
                CueCreation(Ground.ObservedKey.IsValid() ? Ground.ObservedKey : Ground.Payload.EffectId, LDObservation::CueMoved, Ground.CentreCm, NowMs);
                Ground.CentreCm += Toward.GetSafeNormal2D() * Distance;
            }
            UE_LOG(LogLDCombat, Log, TEXT("LD_COMBAT_TRAP_OWN_PULL t=%lld owner=%s cm=%.0f"), NowMs, *LDLog::Id(Ground.Payload.SourceEntity), Distance);
            continue;
        }
        Ground.bTriggered = true;
        if (!LDMatchLifecycle::AddDurationMs(NowMs, Ground.FuseMs, Ground.ReadyAtMs, Error)) { return false; }
        UE_LOG(LogLDCombat, Log, TEXT("LD_COMBAT_TRAP_OWN_SETOFF t=%lld owner=%s via=%s blast_at=%lld"), NowMs,
            *LDLog::Id(Ground.Payload.SourceEntity), *LDLog::Source(Payload.Source), Ground.ReadyAtMs);
    }
    return true;
}

bool ALDCombatDirector::OwnBagRiders(FLDCombatBag& Bag, const FLDCombatHit& Hit, int64 NowMs, FString& Error)
{
    FLDCombatCastLedger* Ledger = Hit.CastLedger.Get();
    if (!Ledger || Hit.bDerived || Bag.bEscort || Bag.HpP2 <= 0 || !Ledger->RiderStruck.IsEmpty()) { return true; }
    // tether: the release's first contact ties the bag (one tie per caster).
    if (Hit.TetherMs > 0 && !Ledger->bTethered)
    {
        Ledger->bTethered = true;
        StartTether(Hit, NowMs);
        Tethers.Last().BagKey = Bag.ObservedKey;
    }
    // swap: the caster and the bag trade places.
    const bool bSwaps = Ledger->Riders.ContainsByPredicate([](const FLDDemoEffectDefinition& Row) { return Row.GetOp() == ELDDemoEffectOp::Swap; });
    ALDCharacter* Caster = nullptr;
    FLDBodyCombatState* Holder = FindBody(Hit.SourceBody, &Caster);
    if (!bSwaps || Ledger->bSwapped || !Holder || !Caster || Holder->bPendingDeath) { return true; }
    Ledger->bSwapped = true;
    const FVector Foot = FootOf(*Caster);
    const FVector To(Bag.CentreCm.X, Bag.CentreCm.Y, Foot.Z);
    ALDGameMode* Mode = Core();
    if (Mode && Mode->ArenaBlocksTeleport(Hit.SourceBody, Foot, To)) { return true; }
    Caster->SetActorLocation(To + (Caster->GetActorLocation() - Foot), false, nullptr, ETeleportType::TeleportPhysics);
    if (Mode && !Mode->RebaseBodyMotion(Hit.SourceBody, NowMs, ELDCommitPhase::Effects, Error)) { return false; }
    CueCreation(Bag.ObservedKey, LDObservation::CueMoved, Bag.CentreCm, NowMs);
    Bag.CentreCm = FVector(Foot.X, Foot.Y, Bag.CentreCm.Z);
    Bag.SlideLeftCm = 0;
    ShapeBagBlocker(Bag);
    UE_LOG(LogLDCombat, Log, TEXT("LD_COMBAT_SWAP_BAG t=%lld src=%s"), NowMs, *LDLog::Id(Hit.SourceEntity));
    return true;
}

bool ALDCombatDirector::FindOwnBag(const FGuid& OwnerEntity, const FVector& Point, double ReachCm, FGuid& OutKey) const
{
    double Best = TNumericLimits<double>::Max();
    for (const FLDCombatBag& Bag : Bags)
    {
        if (Bag.bEscort || Bag.bStake || Bag.HpP2 <= 0 || Bag.Payload.SourceEntity != OwnerEntity || BagRidesOther(Bag)) { continue; }
        const double Gap = BagGap2D(Bag, Point);
        if (Gap <= ReachCm && Gap < Best) { Best = Gap; OutKey = Bag.ObservedKey; }
    }
    return Best <= ReachCm;
}

bool ALDCombatDirector::BagRidesOther(const FLDCombatBag& Bag)
{
    // zone_attach: a bag stuck to another body is that body's now; its owner can no longer kick it.
    const FLDCombatCastLedger* Ledger = Bag.Payload.CastLedger.Get();
    return Ledger && Ledger->AttachTo.Victim.EntityId.IsValid() && Ledger->AttachTo.Victim.EntityId != Bag.Payload.SourceEntity;
}

bool ALDCombatDirector::OwnBagNearest(const FGuid& OwnerEntity, const FGuid& Key, const FVector& From, FVector& OutNearest) const
{
    const FLDCombatBag* Bag = Bags.FindByPredicate([&Key](const FLDCombatBag& Each) { return Each.ObservedKey == Key; });
    if (!Bag || Bag->HpP2 <= 0 || Bag->Payload.SourceEntity != OwnerEntity || BagRidesOther(*Bag)) { return false; }
    const FVector Line = BagNearest(*Bag, From);
    const FVector Off(From.X - Line.X, From.Y - Line.Y, 0.);
    OutNearest = Line + (Off.IsNearlyZero() ? FVector::ZeroVector : Off.GetSafeNormal() * Bag->BodyRadiusCm);
    return true;
}

bool ALDCombatDirector::KickOwnBag(FLDCombatBag& Bag, const FVector& KickerFoot, int64 NowMs, FString& Error)
{
    const FLDDemoContentSnapshot* Content = Catalog();
    if (!Content) { Error = TEXT("A kick needs the content catalog."); return false; }
    const FLDDemoRational& Kick = Content->Get().Parameters.BagKickCm;
    // Rule B: the kick goes further with its release's push scale (stat_scale knockback) and slides on (slide_on).
    const double Distance = (Kick.Denominator > 0 ? double(Kick.Numerator) / double(Kick.Denominator) : 0.)
        * double(FMath::Max<int64>(Bag.Payload.KickPushBp, 10000)) / 10000. + FMath::Max(Bag.Payload.KnockbackSlideCm, 0.);
    FVector Away(Bag.CentreCm.X - KickerFoot.X, Bag.CentreCm.Y - KickerFoot.Y, 0.);
    // A wall kicked from its side goes off square to its line, away from the kicker.
    if (Bag.HalfLengthCm > 0)
    {
        const FVector Side(-Bag.Along.Y, Bag.Along.X, 0.);
        Away = Side * (FVector::DotProduct(Away, Side) >= 0 ? 1. : -1.);
    }
    if (Away.IsNearlyZero() || Distance <= 1.) { return true; }
    CueCreation(Bag.ObservedKey, LDObservation::CueMoved, Bag.CentreCm, NowMs);
    Bag.SlideDir = Away.GetSafeNormal2D();
    Bag.SlideLeftCm = Distance;
    Bag.SlideFlownCm = 0;
    Bag.SlidePushed.Reset(); Bag.SlideCarried.Reset();
    Bag.MovedAtMs = NowMs;
    Bag.bSlideSettles = true;
    Bag.SlideBouncesLeft = Bag.SlideBounces;
    Bag.SlideHomeCm = FVector::ZeroVector;
    UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_KICK t=%lld owner=%s cm=%.0f dir=%s"), NowMs, *LDLog::Id(Bag.Payload.SourceEntity), Distance,
        *Bag.SlideDir.ToCompactString());
    return true;
}

bool ALDCombatDirector::TouchOwnBagsOnSegment(FLDCombatProjectile& Flight, const FVector& From, const FVector& To, int64 NowMs, FString& Error)
{
    const FVector2D A(From.X, From.Y), B(To.X, To.Y);
    const FVector2D D = B - A;
    const double Length2 = D.SizeSquared();
    const FVector Heading = FVector(D.X, D.Y, 0.).GetSafeNormal();
    // The closest approach of the flight's centre line to a creation within this step; false when it passes clear.
    const auto Approach = [&](const FVector& Centre, double Reach, double& OutT)
    {
        const FVector2D C(Centre.X, Centre.Y);
        OutT = Length2 > 0 ? FMath::Clamp(FVector2D::DotProduct(C - A, D) / Length2, 0., 1.) : 0.;
        return FVector2D::Distance(A + D * OutT, C) <= Flight.RadiusCm + Reach;
    };
    // A pull gathers toward the caster; a push leaves from behind the creation along the flight.
    FVector CasterFoot = From;
    {
        ALDCharacter* Caster = nullptr;
        FindBody(Flight.SourceBody, &Caster);
        if (Caster) { CasterFoot = FootOf(*Caster); }
    }
    // Own bags and armed traps the flight reaches, in the order it meets them.
    struct FMet { double T = 0; int32 Bag = INDEX_NONE; int32 Trap = INDEX_NONE; };
    TArray<FMet> Met;
    for (int32 Index = 0; Index < Bags.Num(); ++Index)
    {
        const FLDCombatBag& Bag = Bags[Index];
        double T = 0;
        // A bouncy wall turns its owner's other flights instead (FirstBagOnSegment); the touch never reaches it first. A carrying
        // flight pushes it like any other wall.
        if (Bag.HpP2 <= 0 || Bag.bEscort || Bag.bStake || (Bag.bBouncy && !Flight.bCarry) || Flight.OwnBagsTouched.Contains(Bag.ObservedKey)
            || !IsOwnCreationHit(Flight.Payload, Bag.Payload.SourceEntity, Bag.Payload.EffectId)
            || BagGapToSegment(Bag, From, To, T) > Flight.RadiusCm) { continue; }
        Met.Add({T, Index, INDEX_NONE});
    }
    for (int32 Index = 0; Index < GroundEffects.Num(); ++Index)
    {
        const FLDCombatGroundEffect& Ground = GroundEffects[Index];
        double T = 0;
        if (!Ground.bTrap || Ground.bTriggered || Flight.OwnBagsTouched.Contains(Ground.ObservedKey)
            || !IsOwnCreationHit(Flight.Payload, Ground.Payload.SourceEntity, Ground.Payload.EffectId)
            || !Approach(Ground.CentreCm, Ground.InnerRadiusCm, T)) { continue; }
        Met.Add({T, INDEX_NONE, Index});
    }
    Met.StableSort([](const FMet& Left, const FMet& Right) { return Left.T < Right.T; });
    for (const FMet& Each : Met)
    {
        const double T = Each.T;
        if (Each.Trap != INDEX_NONE)
        {
            // Rule 2 for traps: a pull gathers the trap toward the caster, armed; a damaging or pushing flight sets it off.
            FLDCombatGroundEffect& Ground = GroundEffects[Each.Trap];
            Flight.OwnBagsTouched.Add(Ground.ObservedKey);
            const FLDCombatHit& Pay = Flight.Payload;
            if (Pay.KnockbackCm > 0 && Pay.bKnockbackPull)
            {
                const FVector Toward(CasterFoot.X - Ground.CentreCm.X, CasterFoot.Y - Ground.CentreCm.Y, 0.);
                const double Distance = FMath::Min(Pay.KnockbackCm, FMath::Max(Toward.Size2D() - Pay.KnockbackStopCm, 0.));
                if (Distance > 1.)
                {
                    CueCreation(Ground.ObservedKey.IsValid() ? Ground.ObservedKey : Ground.Payload.EffectId, LDObservation::CueMoved,
                        Ground.CentreCm, NowMs);
                    Ground.CentreCm += Toward.GetSafeNormal2D() * Distance;
                }
                continue;
            }
            if (Pay.KnockbackCm <= 0 && RawBagDamageP2(Pay) <= 0) { continue; }
            Ground.bTriggered = true;
            if (!LDMatchLifecycle::AddDurationMs(NowMs, Ground.FuseMs, Ground.ReadyAtMs, Error)) { return false; }
            UE_LOG(LogLDCombat, Log, TEXT("LD_COMBAT_TRAP_OWN_SETOFF t=%lld owner=%s via=%s blast_at=%lld"), NowMs,
                *LDLog::Id(Ground.Payload.SourceEntity), *LDLog::Source(Pay.Source), Ground.ReadyAtMs);
            continue;
        }
        FLDCombatBag& Bag = Bags[Each.Bag];
        Flight.OwnBagsTouched.Add(Bag.ObservedKey);
        FLDCombatHit Touch = Flight.Payload;
        Touch.FlightDistanceCm = Flight.PriorTravelCm + Flight.TravelledCm;
        // projectile_carry: the bag slides along with the flight for the reach it has left.
        if (Flight.bCarry)
        {
            // Measured from where this leg of the flight started (the segment may begin past a body it carried).
            const double Left = Flight.RangeCm - FVector2D::Distance(FVector2D(Flight.OriginCm.X, Flight.OriginCm.Y), A + D * T);
            if (Left > 10.) { Touch.KnockbackCm = FMath::Max(Touch.KnockbackCm, Left); Touch.bKnockbackPull = false; }
        }
        // First-contact riders only while the flight has struck no body yet.
        if (Flight.Struck.IsEmpty() && !OwnBagRiders(Bag, Touch, NowMs, Error)) { return false; }
        const FVector PushFrom = Touch.bKnockbackPull ? CasterFoot : Heading.IsNearlyZero() ? From : Bag.CentreCm - Heading * 100.;
        TouchOwnBag(Bag, Touch, PushFrom, NowMs);
    }
    return true;
}

int32 ALDCombatDirector::FirstBagOnSegment(const FGuid& Source, const FVector& From, const FVector& To, double RadiusCm,
    double& OutFraction, const FGuid& EffectId, bool bCarried, const FGuid& PassBag) const
{
    int32 First = INDEX_NONE;
    OutFraction = 1;
    const FVector Way(To.X - From.X, To.Y - From.Y, 0.);
    for (int32 Index = 0; Index < Bags.Num(); ++Index)
    {
        const FLDCombatBag& Bag = Bags[Index];
        // An enemy bag stops the flight; a bouncy one of any other release (its owner's too) turns it. A carrying flight pushes
        // every wall it reaches, bouncy or not, so only an enemy board (escort, reflecting) stops or turns it.
        const bool bOwnBouncy = !bCarried && EffectId.IsValid() && Bag.bBouncy && Bag.Payload.SourceEntity == Source
            && Bag.Payload.EffectId != EffectId;
        // Mechanics phase 2: a standing wall stops (or turns) its owner's own flights too, all but the release that raised it;
        // a rising one stops nothing yet.
        const bool bOwnWall = !bCarried && EffectId.IsValid() && Bag.HalfLengthCm > 0 && !Bag.bStake && Bag.Payload.SourceEntity == Source
            && Bag.Payload.EffectId != EffectId;
        // Mechanics phase 2: a board turns its owner's own flights too (carrying ones as well), all but the release that set it;
        // the board that just turned this flight is passed while the flight still touches it (PassBag, no reflection loop).
        if (PassBag.IsValid() && Bag.ObservedKey == PassBag) { continue; }
        const bool bOwnBoard = EffectId.IsValid() && Bag.bReflect && Bag.Payload.SourceEntity == Source && Bag.Payload.EffectId != EffectId;
        const bool bEnemy = BagIsEnemyOf(Bag, Source) && (!bCarried || Bag.bEscort || Bag.bReflect);
        if (Bag.HpP2 <= 0 || (!bEnemy && !bOwnBouncy && !bOwnWall && !bOwnBoard) || (Bag.HalfLengthCm > 0 && !Bag.bRisen)) { continue; }
        const double Reach = RadiusCm + Bag.BodyRadiusCm;
        const auto GapAt = [&](double T) { return FVector::Dist2D(BagNearest(Bag, From + Way * T), From + Way * T); };
        double Entry = 0;
        if (GapAt(0) <= Reach)
        {
            // A flight already touching it and heading away (just turned off it) passes.
            if (FVector::DotProduct(Way, From - BagNearest(Bag, From)) >= 0) { continue; }
        }
        else
        {
            double Closest = 0;
            BagGapToSegment(Bag, From, To, Closest);
            if (GapAt(Closest) > Reach) { continue; }
            // The gap shrinks monotonically up to the closest approach: the first touch lies between.
            double Low = 0, High = Closest;
            for (int32 Step = 0; Step < 24; ++Step)
            {
                const double Mid = (Low + High) * .5;
                (GapAt(Mid) <= Reach ? High : Low) = Mid;
            }
            Entry = High;
        }
        if (First == INDEX_NONE || Entry < OutFraction)
        {
            First = Index;
            OutFraction = Entry;
        }
    }
    return First;
}

void ALDCombatDirector::RaiseWall(FLDCombatBag& Wall, int64 NowMs)
{
    if (Wall.bRisen || NowMs < Wall.RiseUntilMs) { return; }
    Wall.bRisen = true;
    GhostBodiesInBag(Wall);
    // Never trapped: each body on the footprint is shouldered out to the face nearer its feet (its capsule clear of the wall),
    // a short slide of its own that is no control (no window, no diminishing, no interruption).
    const FVector Side(-Wall.Along.Y, Wall.Along.X, 0.);
    int32 Shouldered = 0;
    // COMBAT.WallShoulderSec: the shoulder's slide (not a control).
    const FLDDemoContentSnapshot* ShoulderContent = Catalog();
    const double ShoulderSeconds = ShoulderContent && ShoulderContent->Get().Parameters.Grammar.WallShoulderMs > 0
        ? double(ShoulderContent->Get().Parameters.Grammar.WallShoulderMs) / 1000. : .12;
    for (const TWeakObjectPtr<ALDCharacter>& Ghost : Wall.Ghosts)
    {
        ALDCharacter* Standing = Ghost.Get();
        auto* Move = Standing ? Cast<ULDCharacterMovementComponent>(Standing->GetCharacterMovement()) : nullptr;
        if (!Move) { continue; }
        const FVector Foot = FootOf(*Standing);
        const double Off = FVector::DotProduct(FVector(Foot.X - Wall.CentreCm.X, Foot.Y - Wall.CentreCm.Y, 0.), Side);
        const FVector Out = Off >= 0. ? Side : -Side;
        const double NeedCm = Wall.BodyRadiusCm + Standing->GetCapsuleComponent()->GetScaledCapsuleRadius() + 4. - FMath::Abs(Off);
        if (NeedCm <= 0.) { continue; }
        FString Why;
        if (Move->StartDemoDash(Out, NeedCm, ShoulderSeconds, Why, true)) { ++Shouldered; }
    }
    UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_WALL_RISEN t=%lld owner=%s centre=%s shouldered=%d"), NowMs, *LDLog::Id(Wall.Payload.SourceEntity),
        *Wall.CentreCm.ToCompactString(), Shouldered);
}

bool ALDCombatDirector::WallShields(const FVector& From, const FVector& To, const FLDCombatBag* Except) const
{
    const FVector2D A(From.X, From.Y), B(To.X, To.Y);
    for (const FLDCombatBag& Wall : Bags)
    {
        if (&Wall == Except || Wall.HpP2 <= 0 || Wall.HalfLengthCm <= 0 || !Wall.bRisen || Wall.bStake) { continue; }
        const FVector2D Mid(Wall.CentreCm.X, Wall.CentreCm.Y), Run = FVector2D(Wall.Along.X, Wall.Along.Y).GetSafeNormal();
        const FVector2D Side(-Run.Y, Run.X);
        const double SideA = FVector2D::DotProduct(A - Mid, Side), SideB = FVector2D::DotProduct(B - Mid, Side);
        // Behind it: the two ends lie on opposite faces and the crossing falls on the wall (its ends' half thickness included).
        if (SideA * SideB >= 0.) { continue; }
        const FVector2D Cross = A + (B - A) * (SideA / (SideA - SideB));
        if (FMath::Abs(FVector2D::DotProduct(Cross - Mid, Run)) <= Wall.HalfLengthCm + Wall.BodyRadiusCm) { return true; }
    }
    return false;
}

int32 ALDCombatDirector::EnemyWallNear(const FGuid& Source, const FVector& From, const FVector& To, double ReachCm) const
{
    int32 First = INDEX_NONE;
    double FirstAt = 2.;
    for (int32 Index = 0; Index < Bags.Num(); ++Index)
    {
        const FLDCombatBag& Wall = Bags[Index];
        if (Wall.HpP2 <= 0 || Wall.HalfLengthCm <= 0 || !Wall.bRisen || Wall.bStake || !BagIsEnemyOf(Wall, Source)) { continue; }
        double Along = 0.;
        if (BagGapToSegment(Wall, From, To, Along) > ReachCm || Along >= FirstAt) { continue; }
        First = Index;
        FirstAt = Along;
    }
    return First;
}

bool ALDCombatDirector::AdvanceBags(int64 NowMs, FString& Error)
{
    // A rising wall stands once its rise ends; a body a bag was placed on is held again once it stands clear.
    for (FLDCombatBag& Rising : Bags) { RaiseWall(Rising, NowMs); }
    for (FLDCombatBag& Standing : Bags) { ReleaseBagGhosts(Standing, false); }
    for (int32 Index = 0; Index < Bags.Num();)
    {
        const FLDCombatBag& Bag = Bags[Index];
        if (Bag.HpP2 > 0 && Bag.ExpiresAtMs > NowMs) { ++Index; continue; }
        // The blast is copied out before the bag goes: a blast may knock out a neighbour, which blows on the next pass.
        FLDCombatBag Blowing = Bag;
        RemoveBag(Index);
        // bag_burst: a bag knocked out (not one that ran out) blasts harder for its owner's copies. The knock-out is the
        // primary event; each bag goes once, so a chain of blasts reaches every live bag at most once.
        const FLDCombatBodyRef OwnerRef = Blowing.Payload.SourceBody;
        const FLDBodyCombatState* BagOwner = Blowing.HpP2 <= 0 ? FindBody(OwnerRef) : nullptr;
        if (BagOwner && !BagOwner->bPendingDeath)
        {
            TArray<FLDPassiveEffectRef> Bursts;
            if (!CollectPassiveEffects(BagOwner->AttributeProjection, ELDDemoEffectOp::BagBurst, Bursts, Error)) { return false; }
            int64 BurstBp = 0;
            for (const FLDPassiveEffectRef& Ref : Bursts) { BurstBp += Ref.Effect.RatioBp; }
            if (BurstBp > 0) { Blowing.Payload.Factors.Add({Bursts[0].Key, BurstBp}); }
        }
        // Escort bags leave without a blast, and so does a link stake (it carries no payload of its own: its line ends with
        // it); every other creation explodes.
        if (Blowing.bStake)
        {
            UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_STAKE_END t=%lld owner=%s at=%s broken=%d"), NowMs, *LDLog::Id(Blowing.Payload.SourceEntity),
                *Blowing.CentreCm.ToCompactString(), Blowing.HpP2 <= 0 ? 1 : 0);
        }
        else if (!Blowing.bEscort && !ExplodeBag(Blowing, NowMs, Error)) { return false; }
        // creation_burst: the ended bag throws its release's shards.
        if (!Blowing.bEscort && !CreationEnded(Blowing.Payload, Blowing.CentreCm, Error)) { return false; }
    }
    return true;
}

bool ALDCombatDirector::ExplodeBag(const FLDCombatBag& Bag, int64 NowMs, FString& Error)
{
    // A wall blows from its whole line: every body, creation and prop within its blast radius of the line's nearest point.
    const FVector HalfLine = Bag.HalfLengthCm > 0 ? FVector(Bag.Along.X, Bag.Along.Y, 0.).GetSafeNormal() * Bag.HalfLengthCm : FVector::ZeroVector;
    TArray<FLDCombatBodyRef> Targets;
    if (!CollectAreaTargets(Bag.CentreCm, Bag.BlastRadiusCm, FindBody(Bag.Payload.SourceBody), Bag.Payload.SourceEntity, Targets, Error,
        HalfLine))
    { return false; }
    for (const FLDCombatBodyRef& Ref : Targets)
    {
        FLDCombatHit Hit = Bag.Payload;
        Hit.HitId = FGuid::NewGuid();
        Hit.Target = Ref;
        // The blast pushes away from the bag (B1), a wall's from the point of its line nearest the body; a centre pull (an
        // anchored pull) gathers toward it.
        if (Hit.KnockbackCm > 0 && (!Hit.bKnockbackPull || Hit.bKnockbackFromAnchor))
        {
            ALDCharacter* Struck = nullptr;
            FindBody(Ref, &Struck);
            Hit.bKnockbackFromAnchor = true;
            Hit.KnockbackAnchorCm = Struck ? NearestOnLine(Bag.CentreCm, HalfLine, FootOf(*Struck)) : Bag.CentreCm;
        }
        PendingHits.Add(MoveTemp(Hit));
    }
    if (!HitBagsInCircle(Bag.CentreCm, Bag.BlastRadiusCm, Bag.Payload, NowMs, Error, nullptr, HalfLine)) { return false; }
    if (HalfLine.IsNearlyZero()) { LDPropHits::Circle(*GetWorld(), Bag.CentreCm, Bag.BlastRadiusCm, Bag.Payload); }
    else { LDPropHits::AlongLine(*GetWorld(), Bag.CentreCm, HalfLine, Bag.BlastRadiusCm, Bag.Payload); }
    BurstCreation(Bag.ObservedKey, Bag.Payload, Bag.CentreCm, Bag.BlastRadiusCm, NowMs, HalfLine);
    UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_BLAST t=%lld owner=%s via=%s centre=%s knocked_out=%d targets=%d"), NowMs,
        *LDLog::Id(Bag.Payload.SourceEntity), *LDLog::Source(Bag.Payload.Source), *Bag.CentreCm.ToCompactString(), Bag.HpP2 <= 0 ? 1 : 0,
        Targets.Num());
    return true;
}
