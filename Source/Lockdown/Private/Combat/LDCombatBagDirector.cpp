#include "Combat/LDCombatDirector.h"
#include "LDPropHits.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Combat/LDCombatElements.h"
#include "Core/LDLog.h"
#include "Character/LDCharacter.h"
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

bool ALDCombatDirector::PlaceBag(FLDBodyCombatState& Body, const FLDCombatHit& Payload, const FLDDemoEffectDefinition& Effect,
    const FVector& Centre, int64 NowMs, FString& Error, bool bStake)
{
    UWorld* World = GetWorld();
    if (!World) { Error = TEXT("A bag needs the authority world."); return false; }
    const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / Value.Denominator : 0.; };
    FLDCombatBag Bag;
    Bag.Payload = Payload;
    Bag.ObservedKey = FGuid::NewGuid();
    Bag.CentreCm = Centre;
    Bag.BodyRadiusCm = Cm(Effect.DistanceCm);
    Bag.BlastRadiusCm = Cm(Effect.RadiusCm);
    Bag.WallHalfWidthCm = Cm(Effect.ExtraDistanceCm) * .5;
    Bag.CreatedSerial = ++NextAreaSerial;
    Bag.bStake = bStake;
    // Life: base + per level above the first, at the caster's level now; a dynamite bag (B) keeps RatioBp of it.
    const int64 Level = FMath::Max(GrowthLevelOf(Body), 1);
    int64 HpP2 = Effect.BaseP2 + Effect.LimitP2 * (Level - 1);
    if (Effect.RatioBp > 0) { HpP2 = HpP2 / 10000 * Effect.RatioBp + HpP2 % 10000 * Effect.RatioBp / 10000; }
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
    if (Bag.BodyRadiusCm <= 0 || Bag.BlastRadiusCm <= 0 || !LDMatchLifecycle::AddDurationMs(NowMs, Effect.DurationMs, Bag.ExpiresAtMs, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("A bag needs a body, a blast and a life."); }
        return false;
    }
    // One skill keeps Count live bags (A: two), Y12 one more per copy; the oldest goes quietly.
    int32 Allowed = FMath::Max(Effect.Count, 1);
    TArray<FLDPassiveEffectRef> Stalls;
    if (!HostedOn(Body.AttributeProjection, ELDDemoEffectOp::DoubleStall, Payload.Source, Stalls, Error)) { return false; }
    Allowed += Stalls.Num();
    TArray<int32> Owned;
    for (int32 Index = 0; Index < Bags.Num(); ++Index)
    {
        if (Bags[Index].Payload.SourceEntity == Body.Victim.EntityId && Bags[Index].Payload.Source == Payload.Source
            && Bags[Index].bStake == bStake) { Owned.Add(Index); }
    }
    for (int32 Drop = Owned.Num() - Allowed; Drop >= 0; --Drop) { RemoveBag(Owned[Drop]); }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Params.ObjectFlags |= RF_Transient;
    ALDCombatBagBlocker* Blocker = World->SpawnActor<ALDCombatBagBlocker>(Params);
    if (!Blocker) { Error = TEXT("The bag's blocker could not be spawned."); return false; }
    Blocker->Shape(Centre, FVector2D(1, 0), Bag.BodyRadiusCm, Bag.BodyRadiusCm, ALDCombatBagBlocker::HeightCm);
    Bag.Blocker = Blocker;
    // A1: a wall to the newest other live bag of the same skill, as long as both stand.
    if (Bag.WallHalfWidthCm > 0)
    {
        const FLDCombatBag* Partner = nullptr;
        for (const FLDCombatBag& Other : Bags)
        {
            if (Other.Payload.SourceEntity == Body.Victim.EntityId && Other.Payload.Source == Payload.Source
                && (!Partner || Other.CreatedSerial > Partner->CreatedSerial)) { Partner = &Other; }
        }
        if (Partner && FVector::Dist2D(Partner->CentreCm, Centre) > Partner->BodyRadiusCm + Bag.BodyRadiusCm)
        {
            const FVector Span = Centre - Partner->CentreCm;
            ALDCombatBagBlocker* Wall = World->SpawnActor<ALDCombatBagBlocker>(Params);
            if (!Wall) { Blocker->Destroy(); Error = TEXT("The bag wall's blocker could not be spawned."); return false; }
            Wall->Shape((Partner->CentreCm + Centre) * .5, FVector2D(Span.X, Span.Y), Span.Size2D() * .5, Bag.WallHalfWidthCm,
                ALDCombatBagBlocker::HeightCm);
            Bag.WallTo = Partner->ObservedKey;
            Bag.WallKey = FGuid::NewGuid();
            Bag.WallBlocker = Wall;
        }
    }
    UE_LOG(LogLDCombat, Log, TEXT("LD_BAG t=%lld owner=%s via=%s centre=%s hp=%lld blast=%.0f until=%lld wall=%d"), NowMs,
        *LDLog::Id(Body.Victim.EntityId), *LDLog::Source(Payload.Source), *Centre.ToCompactString(), Bag.HpP2, Bag.BlastRadiusCm,
        Bag.ExpiresAtMs, Bag.WallKey.IsValid() ? 1 : 0);
    Bags.Add(MoveTemp(Bag));
    return true;
}

void ALDCombatDirector::RemoveBag(int32 Index)
{
    if (!Bags.IsValidIndex(Index)) { return; }
    const FGuid Key = Bags[Index].ObservedKey;
    if (AActor* Blocker = Bags[Index].Blocker.Get()) { Blocker->Destroy(); }
    if (AActor* Wall = Bags[Index].WallBlocker.Get()) { Wall->Destroy(); }
    Bags.RemoveAt(Index);
    // A wall needs both of its bags.
    for (FLDCombatBag& Other : Bags)
    {
        if (Other.WallTo != Key) { continue; }
        if (AActor* Wall = Other.WallBlocker.Get()) { Wall->Destroy(); }
        Other.WallBlocker.Reset();
        Other.WallTo.Invalidate();
        Other.WallKey.Invalidate();
    }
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
    // demolish: the hit tears bags DemolishBp as hard.
    int64 Raw = RawBagDamageP2(Hit);
    if (Hit.DemolishBp > 10000) { Raw = Raw / 10000 * Hit.DemolishBp + Raw % 10000 * Hit.DemolishBp / 10000; }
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
    const ELDSightResult Sight = Mode->GetVisionAuthority()->TraceReach(Anchor, Point, Registry->Revision());
    if (Sight == ELDSightResult::Visible) { bSees = true; }
    else if (Sight != ELDSightResult::Blocked && Sight != ELDSightResult::OutOfRange)
    {
        Error = TEXT("Area sight failed on a bag.");
        return false;
    }
    return true;
}

bool ALDCombatDirector::HitBagsInCircle(const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs, FString& Error,
    int32* InOutUnvisitedGroundCount)
{
    for (FLDCombatBag& Bag : Bags)
    {
        const bool bEnemy = BagIsEnemyOf(Bag, Payload.SourceEntity);
        const bool bOwn = IsOwnCreationHit(Payload, Bag.Payload.SourceEntity, Bag.Payload.EffectId);
        if ((!bEnemy && !bOwn) || FVector::Dist2D(Bag.CentreCm, Centre) > RadiusCm + Bag.BodyRadiusCm) { continue; }
        bool bSees = false;
        if (!AreaSees(Centre, Bag.CentreCm, bSees, Error)) { return false; }
        if (!bSees) { continue; }
        if (bEnemy) { DamageBag(Bag, Payload, NowMs); continue; }
        if (!OwnBagRiders(Bag, Payload, NowMs, Error)) { return false; }
        TouchOwnBag(Bag, Payload, Centre, NowMs);
    }
    if (!TouchOwnTraps(Centre, RadiusCm, Payload, NowMs, Error)) { return false; }
    // demolish: the area also ends the enemy traps and zones it reaches.
    if (Payload.DemolishBp > 0) { DemolishInCircle(Centre, RadiusCm, Payload, NowMs, InOutUnvisitedGroundCount); }
    return true;
}

bool ALDCombatDirector::HitBagsInCone(const FVector& Origin, const FVector& Direction, double RangeCm, double AngleDegrees,
    const FLDCombatHit& Payload, int64 NowMs, FString& Error)
{
    const double CosHalf = FMath::Cos(FMath::DegreesToRadians(AngleDegrees * .5));
    for (FLDCombatBag& Bag : Bags)
    {
        const FVector Offset(Bag.CentreCm.X - Origin.X, Bag.CentreCm.Y - Origin.Y, 0);
        const bool bEnemy = BagIsEnemyOf(Bag, Payload.SourceEntity);
        const bool bOwn = IsOwnCreationHit(Payload, Bag.Payload.SourceEntity, Bag.Payload.EffectId);
        if ((!bEnemy && !bOwn) || Offset.Size() > RangeCm + Bag.BodyRadiusCm) { continue; }
        if (!Offset.IsNearlyZero() && FVector::DotProduct(Direction.GetSafeNormal2D(), Offset.GetSafeNormal()) < CosHalf) { continue; }
        bool bSees = false;
        if (!AreaSees(Origin, Bag.CentreCm, bSees, Error)) { return false; }
        if (!bSees) { continue; }
        if (bEnemy) { DamageBag(Bag, Payload, NowMs); continue; }
        if (!OwnBagRiders(Bag, Payload, NowMs, Error)) { return false; }
        TouchOwnBag(Bag, Payload, Origin, NowMs);
    }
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
    if (Bag.bEscort || Bag.HpP2 <= 0) { return; }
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
        Bag.SlideLeftCm = Distance;
        Bag.SlidePushed.Reset();
        Bag.MovedAtMs = NowMs;
        // A link_line stake carries no blast payload (it never explodes either): it slides but settles nothing.
        Bag.bSlideSettles = !Bag.bStake;
        Bag.SlideHomeCm = Hit.bKnockbackReturn ? Hit.KnockbackReturnCm : FVector::ZeroVector;
        UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_OWN_SLIDE t=%lld owner=%s via=%s cm=%.0f pull=%d"), NowMs, *LDLog::Id(Bag.Payload.SourceEntity),
            *LDLog::Source(Hit.Source), Distance, Hit.bKnockbackPull ? 1 : 0);
        return;
    }
    // A damaging hit sets the bag off: it is knocked out and blows on the next bag pass (AdvanceBags).
    if (RawBagDamageP2(Hit) <= 0) { return; }
    Bag.HpP2 = 0;
    UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_OWN_SETOFF t=%lld owner=%s via=%s"), NowMs, *LDLog::Id(Bag.Payload.SourceEntity),
        *LDLog::Source(Hit.Source));
}

bool ALDCombatDirector::TouchOwnTraps(const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs, FString& Error)
{
    if (Payload.KnockbackCm <= 0 && RawBagDamageP2(Payload) <= 0) { return true; }
    for (FLDCombatGroundEffect& Ground : GroundEffects)
    {
        if (!Ground.bTrap || Ground.bTriggered || !IsOwnCreationHit(Payload, Ground.Payload.SourceEntity, Ground.Payload.EffectId)
            || FVector::Dist2D(Ground.CentreCm, Centre) > RadiusCm + Ground.InnerRadiusCm) { continue; }
        // As for a bag, a wall between the area and the trap keeps it out of reach.
        bool bSees = false;
        if (!AreaSees(Centre, Ground.CentreCm, bSees, Error)) { return false; }
        if (!bSees) { continue; }
        // A pull gathers the trap toward its centre (stopping short as a body would) and leaves it armed.
        if (Payload.KnockbackCm > 0 && Payload.bKnockbackPull)
        {
            const FVector Toward(Centre.X - Ground.CentreCm.X, Centre.Y - Ground.CentreCm.Y, 0.);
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
    Caster->SetActorLocation(To + (Caster->GetActorLocation() - Foot), false, nullptr, ETeleportType::TeleportPhysics);
    if (ALDGameMode* Mode = Core(); Mode && !Mode->RebaseBodyMotion(Hit.SourceBody, NowMs, ELDCommitPhase::Effects, Error)) { return false; }
    CueCreation(Bag.ObservedKey, LDObservation::CueMoved, Bag.CentreCm, NowMs);
    Bag.CentreCm = FVector(Foot.X, Foot.Y, Bag.CentreCm.Z);
    Bag.SlideLeftCm = 0;
    if (ALDCombatBagBlocker* Blocker = Cast<ALDCombatBagBlocker>(Bag.Blocker.Get()))
    { Blocker->Shape(Bag.CentreCm, FVector2D(1, 0), Bag.BodyRadiusCm, Bag.BodyRadiusCm, ALDCombatBagBlocker::HeightCm); }
    ReshapeBagWalls();
    UE_LOG(LogLDCombat, Log, TEXT("LD_COMBAT_SWAP_BAG t=%lld src=%s"), NowMs, *LDLog::Id(Hit.SourceEntity));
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
        if (Bag.HpP2 <= 0 || Bag.bEscort || Flight.OwnBagsTouched.Contains(Bag.ObservedKey)
            || !IsOwnCreationHit(Flight.Payload, Bag.Payload.SourceEntity, Bag.Payload.EffectId)
            || !Approach(Bag.CentreCm, Bag.BodyRadiusCm, T)) { continue; }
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
    double& OutFraction) const
{
    int32 First = INDEX_NONE;
    OutFraction = 1;
    const FVector2D A(From.X, From.Y), B(To.X, To.Y);
    const FVector2D D = B - A;
    const double Length2 = D.SizeSquared();
    for (int32 Index = 0; Index < Bags.Num(); ++Index)
    {
        const FLDCombatBag& Bag = Bags[Index];
        if (Bag.HpP2 <= 0 || !BagIsEnemyOf(Bag, Source)) { continue; }
        // The first contact of a circle of RadiusCm moving A -> B with the bag's circle.
        const FVector2D C(Bag.CentreCm.X, Bag.CentreCm.Y);
        const double Reach = RadiusCm + Bag.BodyRadiusCm;
        const FVector2D F = A - C;
        double Entry = 0;
        if (F.SizeSquared() <= Reach * Reach) { Entry = 0; }
        else
        {
            if (Length2 <= 0) { continue; }
            const double b = 2 * FVector2D::DotProduct(F, D), c = F.SizeSquared() - Reach * Reach;
            const double Disc = b * b - 4 * Length2 * c;
            if (Disc < 0) { continue; }
            Entry = (-b - FMath::Sqrt(Disc)) / (2 * Length2);
            if (Entry < 0 || Entry > 1) { continue; }
        }
        if (First == INDEX_NONE || Entry < OutFraction)
        {
            First = Index;
            OutFraction = Entry;
        }
    }
    return First;
}

bool ALDCombatDirector::AdvanceBags(int64 NowMs, FString& Error)
{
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
        // An escort bag and a stake leave without a blast.
        if (!Blowing.bEscort && !Blowing.bStake && !ExplodeBag(Blowing, NowMs, Error)) { return false; }
        // creation_burst: the ended bag throws its release's shards.
        if (!Blowing.bEscort && !CreationEnded(Blowing.Payload, Blowing.CentreCm, Error)) { return false; }
    }
    return true;
}

bool ALDCombatDirector::ExplodeBag(const FLDCombatBag& Bag, int64 NowMs, FString& Error)
{
    TArray<FLDCombatBodyRef> Targets;
    if (!CollectAreaTargets(Bag.CentreCm, Bag.BlastRadiusCm, FindBody(Bag.Payload.SourceBody), Bag.Payload.SourceEntity, Targets, Error))
    { return false; }
    for (const FLDCombatBodyRef& Ref : Targets)
    {
        FLDCombatHit Hit = Bag.Payload;
        Hit.HitId = FGuid::NewGuid();
        Hit.Target = Ref;
        // The blast pushes away from the bag (B1); a centre pull (an anchored pull) gathers toward it.
        if (Hit.KnockbackCm > 0 && (!Hit.bKnockbackPull || Hit.bKnockbackFromAnchor))
        { Hit.bKnockbackFromAnchor = true; Hit.KnockbackAnchorCm = Bag.CentreCm; }
        PendingHits.Add(MoveTemp(Hit));
    }
    if (!HitBagsInCircle(Bag.CentreCm, Bag.BlastRadiusCm, Bag.Payload, NowMs, Error)) { return false; }
    LDPropHits::Circle(*GetWorld(), Bag.CentreCm, Bag.BlastRadiusCm, Bag.Payload);
    BurstCreation(Bag.ObservedKey, Bag.Payload, Bag.CentreCm, Bag.BlastRadiusCm, NowMs);
    UE_LOG(LogLDCombat, Log, TEXT("LD_BAG_BLAST t=%lld owner=%s via=%s centre=%s knocked_out=%d targets=%d"), NowMs,
        *LDLog::Id(Bag.Payload.SourceEntity), *LDLog::Source(Bag.Payload.Source), *Bag.CentreCm.ToCompactString(), Bag.HpP2 <= 0 ? 1 : 0,
        Targets.Num());
    return true;
}
