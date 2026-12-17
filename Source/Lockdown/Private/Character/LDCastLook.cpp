#include "Character/LDCastLook.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDDemoContentIds.h"

namespace
{
    float CastCm(const FLDDemoRational& Value)
    {
        return Value.Denominator > 0 ? float(double(Value.Numerator) / double(Value.Denominator)) : 0.f;
    }
    uint16 CastWire(double Cm) { return uint16(FMath::Clamp<double>(FMath::RoundToDouble(Cm), 0., double(MAX_uint16))); }
    int64 Term(int64 RatioBp, int64 StatP2) { return RatioBp > 0 && StatP2 > 0 ? StatP2 / 10000 * RatioBp + StatP2 % 10000 * RatioBp / 10000 : 0; }
}

LDCastLook::FThreatTerms LDCastLook::ThreatTermsOf(const FLDDemoContentParameters& Parameters, int32 Level, int64 ADP2, int64 APP2,
    int64 ResistP2)
{
    FThreatTerms Out;
    Out.ADP2 = ADP2;
    Out.APP2 = APP2;
    Out.ResistP2 = ResistP2;
    Out.ReferenceHPP2 = Parameters.MaxHP.BaseP2 + FMath::Max<int64>(0, int64(Level) - 1) * Parameters.MaxHP.PerLevelP2;
    Out.HeavyDamageBp = Parameters.ThreatHeavyDamageBp;
    Out.AreaDamageBp = Parameters.ThreatAreaDamageBp;
    Out.WideAreaRadiusCm = CastCm(Parameters.ThreatWideAreaRadiusCm);
    Out.DisplaceCm = CastCm(Parameters.ThreatDisplaceCm);
    Out.CommitDisplaceCm = CastCm(Parameters.Grammar.CommitDisplaceCm);
    return Out;
}

int64 LDCastLook::ThreatDamageP2(const FLDDemoAbilityValues& Values, const FThreatTerms& Terms)
{
    // A package as the authority scales it.
    const auto Package = [&Terms](const FLDDemoEffectDefinition& Effect)
    {
        return FMath::Max<int64>(0, Effect.BaseP2) + Term(Effect.ADRatioBp, Terms.ADP2) + Term(Effect.APRatioBp, Terms.APP2)
            + Term(Effect.ResistRatioBp, Terms.ResistP2);
    };
    int64 Damage = 0, ZoneDamage = 0;
    int32 Pulses = 1;
    for (const FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Damage: Damage += Package(Effect); break;
        case ELDDemoEffectOp::ZoneDamage: ZoneDamage += Package(Effect); break;
        case ELDDemoEffectOp::Zone: Pulses = FMath::Max(1, int32(Effect.Count)); break;
        case ELDDemoEffectOp::Bleed:
            Damage += (FMath::Max<int64>(0, Effect.BaseP2) + Term(Effect.ADRatioBp, Terms.ADP2)) * FMath::Max<int64>(0, Effect.Count);
            break;
        case ELDDemoEffectOp::HpDamage:
        {
            int64 Share = Term(Effect.MaxHPRatioBp, Terms.ReferenceHPP2) + Term(Effect.RatioBp, Terms.ReferenceHPP2);
            if (Effect.LimitP2 > 0) { Share = FMath::Min(Share, Effect.LimitP2); }
            Damage += Share;
            break;
        }
        default: break;
        }
    }
    return Damage + ZoneDamage * Pulses;
}

LDCastLook::FHeavyMove LDCastLook::HeavyMoveOf(const FLDDemoAbilityValues& Values, double CommitDisplaceCm, bool bAce)
{
    FHeavyMove Out;
    for (const FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        // 配方豁免 (PO 2026-12): only the delivery's own rows and the installed cards' count; what a completed recipe added
        // (FLDDemoEffectDefinition::RecipeShareBp) never makes a heavy move.
        const int64 OwnBp = 10000 - FMath::Clamp<int64>(Effect.RecipeShareBp, 0, 10000);
        if (OwnBp <= 0) { continue; }
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Stun: case ELDDemoEffectOp::Swap: case ELDDemoEffectOp::Tether: Out.bControl = true; break;
        case ELDDemoEffectOp::GroundImpact: Out.bControl |= Effect.ExtraDurationMs > 0; break;
        case ELDDemoEffectOp::Knockback: case ELDDemoEffectOp::Pull:
            Out.bControl |= CommitDisplaceCm > 0. && double(CastCm(Effect.DistanceCm)) * (double(OwnBp) / 10000.) >= CommitDisplaceCm;
            break;
        default: break;
        }
    }
    Out.bHeavy = Out.bControl || bAce;
    return Out;
}

LDCastLook::FDangerTerms LDCastLook::DangerTermsOf(const FLDDemoContentParameters& Parameters)
{
    FDangerTerms Out;
    Out.FarCm = CastCm(Parameters.Grammar.ThreatFarCm);
    Out.FarDim = float(FMath::Clamp<int64>(Parameters.Grammar.ThreatFarDimBp, 0, 10000)) / 10000.f;
    Out.LiftCm = CastCm(Parameters.Grammar.ThreatFrameLiftCm);
    return Out;
}

FLinearColor LDCastLook::CrimsonInk() { return FLinearColor(FColor(0xDC, 0x14, 0x3C)); }
FLinearColor LDCastLook::BurntOrangeInk() { return FLinearColor(FColor(0xCC, 0x55, 0x00)); }

LDCastLook::FDangerFrame LDCastLook::DangerFrameOf(const FLDObservedCastView& Cast, bool bOwn, const FDangerProbe& Probe, const FDangerTerms& Terms)
{
    FDangerFrame Out;
    // Review1-A: only a heavy move (its Commit mark) frames; a heavy tier alone (a push under COMBAT.CommitDisplaceCm, high
    // damage) does not.
    if (!IsCast(Cast) || !Marks(Cast, Commit)) { return Out; }
    Out.bFrame = true;
    Out.bControl = Marks(Cast, CommitControl) || Marks(Cast, Control);
    Out.Ink = Out.bControl ? CrimsonInk() : BurntOrangeInk();
    Out.LiftCm = FMath::Max(0., Terms.LiftCm);
    // P3-C: a far caster dims only when its danger shape stays clear of the local body; one reaching it keeps full alarm.
    const bool bReaches = Probe.ClearanceCm >= 0. && Probe.ClearanceCm <= DangerNearCm;
    if (!bOwn && Terms.FarCm > 0. && Probe.CasterCm > Terms.FarCm && !bReaches)
    {
        Out.Opacity = FMath::Clamp(Terms.FarDim, 0.f, 1.f);
        Out.bMuted = true;
    }
    return Out;
}

LDCastLook::FDangerFrame LDCastLook::DangerFrameOf(const FLDObservedCastView& Cast, bool bOwn, double ObserverCm, const FDangerTerms& Terms)
{
    FDangerProbe Probe;
    Probe.CasterCm = ObserverCm;
    Probe.ClearanceCm = DangerEnvelopeClearanceCm(Cast, ObserverCm, LocalBodyRadiusCm);
    return DangerFrameOf(Cast, bOwn, Probe, Terms);
}

LDCastLook::FDangerShape LDCastLook::DangerShapeOf(const FLDObservedCastView& Cast, const FVector& CasterFeet, const FVector& Forward,
    const FVector* LandingCm, bool bLocksObserver)
{
    FDangerShape Out;
    Out.Mode = IsCast(Cast) ? Delivery(Cast) : ELDDemoTargetMode::Self;
    Out.Origin = FVector2D(CasterFeet);
    const FVector2D Facing(Forward);
    Out.Forward = Facing.IsNearlyZero() ? FVector2D(1., 0.) : Facing.GetSafeNormal();
    Out.ReachCm = double(Cast.ReachCm);
    Out.WidthCm = double(Cast.WidthCm);
    if (LandingCm && !LandingCm->ContainsNaN()) { Out.Landing = FVector2D(*LandingCm); }
    Out.bLocksObserver = bLocksObserver;
    return Out;
}

double LDCastLook::DangerClearanceCm(const FDangerShape& Shape, const FVector& BodyFeet, double BodyRadiusCm)
{
    // P4 A6: a C-12 incoming lock on the local body is inside the danger whatever the delivery's shape or its caster's distance.
    if (Shape.bLocksObserver) { return 0.; }
    const FVector2D Body(BodyFeet);
    const double Radius = FMath::Max(BodyRadiusCm, 0.);
    const auto Clear = [Radius](double GapCm) { return FMath::Max(0., GapCm - Radius); };
    const auto Band = [&](double HalfWidthCm)
    {
        const FVector2D End = Shape.Origin + Shape.Forward * FMath::Max(Shape.ReachCm, 0.);
        const FVector2D Along = End - Shape.Origin;
        const double Length2 = Along.SizeSquared();
        const double T = Length2 > UE_DOUBLE_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(Body - Shape.Origin, Along) / Length2, 0., 1.) : 0.;
        return Clear(FVector2D::Distance(Body, Shape.Origin + Along * T) - FMath::Max(HalfWidthCm, 0.));
    };
    switch (Shape.Mode)
    {
    case ELDDemoTargetMode::DirectionProjectile:
    case ELDDemoTargetMode::DirectionLine: return Band(Shape.WidthCm);
    // A charge sweeps at least the charging body's width along its path.
    case ELDDemoTargetMode::DirectionDash: return Band(FMath::Max(Shape.WidthCm, LocalBodyRadiusCm));
    case ELDDemoTargetMode::DirectionCone:
    {
        const FVector2D Offset = Body - Shape.Origin;
        const double Distance = Offset.Size();
        const double Reach = FMath::Max(Shape.ReachCm, 0.);
        const double Half = FMath::Clamp(Shape.ConeHalfAngleRad, 0., UE_DOUBLE_PI);
        const double Angle = Distance > UE_DOUBLE_SMALL_NUMBER
            ? FMath::Acos(FMath::Clamp(FVector2D::DotProduct(Offset / Distance, Shape.Forward), -1., 1.)) : 0.;
        if (Angle <= Half) { return Clear(Distance - Reach); }
        // Outside its sides: the nearer edge.
        const double Side = FVector2D::CrossProduct(Shape.Forward, Offset) >= 0. ? 1. : -1.;
        const FVector2D Edge = Shape.Forward.GetRotated(FMath::RadiansToDegrees(Side * Half));
        const double T = FMath::Clamp(FVector2D::DotProduct(Offset, Edge), 0., Reach);
        return Clear(FVector2D::Distance(Offset, Edge * T));
    }
    case ELDDemoTargetMode::GroundPoint:
        if (Shape.Landing.IsSet()) { return Clear(FVector2D::Distance(Body, Shape.Landing.GetValue()) - FMath::Max(Shape.WidthCm, 0.)); }
        return Clear(FVector2D::Distance(Body, Shape.Origin) - FMath::Max(Shape.ReachCm, 0.) - FMath::Max(Shape.WidthCm, 0.));
    case ELDDemoTargetMode::Unit: return TNumericLimits<double>::Max();
    default: return Clear(FVector2D::Distance(Body, Shape.Origin) - FMath::Max(Shape.ReachCm, 0.));
    }
}

bool LDCastLook::LocksObserver(const FLDWorldView& Frame, const FGuid& CasterHandle)
{
    return CasterHandle.IsValid() && Frame.IncomingLocks.ContainsByPredicate(
        [&CasterHandle](const FLDObservedIncomingLock& Lock) { return Lock.SourceHandle == CasterHandle; });
}

double LDCastLook::DangerEnvelopeClearanceCm(const FLDObservedCastView& Cast, double CasterCm, double BodyRadiusCm)
{
    if (CasterCm < 0. || !IsCast(Cast)) { return -1.; }
    const double Reach = double(Cast.ReachCm), Width = double(Cast.WidthCm);
    double Envelope = Reach;
    switch (Delivery(Cast))
    {
    case ELDDemoTargetMode::DirectionProjectile: case ELDDemoTargetMode::DirectionLine: case ELDDemoTargetMode::GroundPoint:
        Envelope = Reach + Width; break;
    case ELDDemoTargetMode::DirectionDash: Envelope = Reach + FMath::Max(Width, LocalBodyRadiusCm); break;
    // A locked target's own observer is told by the lock (C-12); by distance alone it is the caster's.
    case ELDDemoTargetMode::Unit: return -1.;
    default: break;
    }
    return FMath::Max(0., CasterCm - Envelope - FMath::Max(BodyRadiusCm, 0.));
}

uint16 LDCastLook::ModuleOf(ELDDemoEffectOp Op)
{
    switch (Op)
    {
    case ELDDemoEffectOp::Knockback: case ELDDemoEffectOp::ProjectileCarry: return Knockback;
    case ELDDemoEffectOp::Pull: return Pull;
    case ELDDemoEffectOp::Stun: return Stun;
    case ELDDemoEffectOp::Slow: case ELDDemoEffectOp::ZoneSlow: return Slow;
    case ELDDemoEffectOp::Zone: return Zone;
    case ELDDemoEffectOp::Bag: return Obstacle;
    case ELDDemoEffectOp::ContactTrap: return Trap;
    case ELDDemoEffectOp::Shield: return Shield;
    case ELDDemoEffectOp::Heal: return Heal;
    case ELDDemoEffectOp::Swap: return Swap;
    case ELDDemoEffectOp::ReflectStance: return Reflect;
    case ELDDemoEffectOp::ChainBounce: case ELDDemoEffectOp::WallBounce: return Bounce;
    case ELDDemoEffectOp::ProjectileReturn: return Return;
    case ELDDemoEffectOp::ProjectilePierce: case ELDDemoEffectOp::Flight: return Pierce;
    case ELDDemoEffectOp::Dash: case ELDDemoEffectOp::DashBack: return Dash;
    case ELDDemoEffectOp::SelfBuff: case ELDDemoEffectOp::Cleanse: case ELDDemoEffectOp::ControlGuard:
    case ELDDemoEffectOp::DisplaceResist: return Buff;
    default: return 0;
    }
}

ELDDemoElement LDCastLook::ElementOf(ELDDemoEffectOp Op)
{
    switch (Op)
    {
    case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::ZoneBurn: return ELDDemoElement::Fire;
    case ELDDemoEffectOp::Wet: case ELDDemoEffectOp::ZoneWet: return ELDDemoElement::Water;
    case ELDDemoEffectOp::Electrify: return ELDDemoElement::Electric;
    case ELDDemoEffectOp::Chill: return ELDDemoElement::Chill;
    case ELDDemoEffectOp::Rot: return ELDDemoElement::Rot;
    default: return ELDDemoElement::None;
    }
}

const FLDDemoCardDefinition* LDCastLook::MainCard(TConstArrayView<const FLDDemoCardDefinition*> Cards)
{
    const FLDDemoCardDefinition* Main = nullptr;
    int32 MainCopies = 0;
    for (const FLDDemoCardDefinition* Card : Cards)
    {
        if (!Card || Card->Form != ELDCardForm::Build || Card == Main) { continue; }
        int32 Copies = 0;
        for (const FLDDemoCardDefinition* Each : Cards) { Copies += Each == Card ? 1 : 0; }
        if (Copies > MainCopies || (Copies == MainCopies && Main && Card->NativeId < Main->NativeId)) { Main = Card; MainCopies = Copies; }
    }
    return Main;
}

uint8 LDCastLook::ElementsOf(TConstArrayView<const FLDDemoCardDefinition*> Cards)
{
    uint8 Bits = 0;
    for (const FLDDemoCardDefinition* Card : Cards)
    {
        if (!Card || Card->Form != ELDCardForm::Build) { continue; }
        for (const FLDDemoEffectDefinition& Effect : Card->Effects)
        {
            if (const ELDDemoElement Element = ElementOf(Effect.GetOp()); Element != ELDDemoElement::None) { Bits |= uint8(1 << uint8(Element)); }
        }
    }
    if (Bits == 0) { return 0; }
    uint8 Main = 0;
    if (const FLDDemoCardDefinition* Card = MainCard(Cards))
    {
        for (const FLDDemoEffectDefinition& Effect : Card->Effects)
        {
            const uint8 Element = uint8(ElementOf(Effect.GetOp()));
            if (Element != 0 && (Main == 0 || Element < Main)) { Main = Element; }
        }
    }
    for (uint8 Element = 1; Main == 0 && Element <= 5; ++Element) { if (Bits & (1 << Element)) { Main = Element; } }
    uint8 Packed = Main;
    for (uint8 Element = 1; Element <= 5; ++Element)
    {
        if (Element != Main && (Bits & (1 << Element))) { Packed |= uint8(1 << (2 + Element)); }
    }
    return Packed;
}

bool LDCastLook::Carries(uint8 Packed, ELDDemoElement Element)
{
    const uint8 Value = uint8(Element);
    return Value != 0 && Value <= 5 && (LDObservation::MainElementOf(Packed) == Value || (Packed & (1 << (2 + Value))) != 0);
}

TArray<ELDDemoElement, TInlineAllocator<5>> LDCastLook::Accents(uint8 Packed)
{
    TArray<ELDDemoElement, TInlineAllocator<5>> Out;
    for (uint8 Element = 1; Element <= 5; ++Element)
    {
        if (Packed & (1 << (2 + Element))) { Out.Add(static_cast<ELDDemoElement>(Element)); }
    }
    return Out;
}

FLDObservedCastView LDCastLook::Compose(const FLDDemoTargetDefinition& Target, const FLDDemoAbilityValues& Values, int64 AreaBp,
    TConstArrayView<const FLDDemoCardDefinition*> Cards, const FThreatTerms& Threat, TOptional<double> EffectiveFlightRangeCm,
    bool bTactical, bool bAce, bool bEvolved)
{
    // The composed radii x AreaBp (the widest of each kind); the flight keeps its authored half width.
    const double Area = double(FMath::Max<int64>(AreaBp, 0)) / 10000.;
    FLDReleaseGeometry Geometry;
    for (const FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Zone: Geometry.ZoneCm = FMath::Max<double>(Geometry.ZoneCm, CastCm(Effect.RadiusCm) * Area); break;
        case ELDDemoEffectOp::SelfArea: Geometry.SelfAreaCm = FMath::Max<double>(Geometry.SelfAreaCm, CastCm(Effect.RadiusCm) * Area); break;
        case ELDDemoEffectOp::GroundImpact: Geometry.ImpactCm = FMath::Max<double>(Geometry.ImpactCm, CastCm(Effect.RadiusCm) * Area); break;
        default: break;
        }
    }
    Geometry.FlightHalfWidthCm = CastCm(Target.ProjectileRadiusCm);
    return ComposeWithRadii(Target, Values, Geometry, Cards, Threat, EffectiveFlightRangeCm, bTactical, bAce, bEvolved);
}

FLDObservedCastView LDCastLook::ComposeWithRadii(const FLDDemoTargetDefinition& Target, const FLDDemoAbilityValues& Values,
    const FLDReleaseGeometry& Geometry, TConstArrayView<const FLDDemoCardDefinition*> Cards, const FThreatTerms& Threat,
    TOptional<double> EffectiveFlightRangeCm, bool bTactical, bool bAce, bool bEvolved)
{
    FLDObservedCastView Out;
    Out.Delivery = uint8(Target.Mode) + 1;
    if (bTactical) { Out.Threat |= Tactical; }
    if (bEvolved) { Out.Threat |= Evolved; }
    if (const FHeavyMove Heavy = HeavyMoveOf(Values, Threat.CommitDisplaceCm, bAce); Heavy.bHeavy)
    { Out.Threat |= uint8(Commit | (Heavy.bControl ? CommitControl : 0)); }
    Out.Elements = ElementsOf(Cards);
    bool bDamage = false, bHarm = false, bControl = false, bSwap = false;
    const double SelfRadius = FMath::Max(Geometry.SelfAreaCm, 0.), ImpactRadius = FMath::Max(Geometry.ImpactCm, 0.);
    const double ZoneRadius = FMath::Max(Geometry.ZoneCm, 0.);
    double MoveCm = 0;
    for (const FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        const ELDDemoEffectOp Op = Effect.GetOp();
        Out.Ops |= ModuleOf(Op);
        switch (Op)
        {
        case ELDDemoEffectOp::Damage: case ELDDemoEffectOp::ZoneDamage: case ELDDemoEffectOp::HpDamage: case ELDDemoEffectOp::Bleed:
            bDamage = true; break;
        case ELDDemoEffectOp::Knockback: case ELDDemoEffectOp::Pull:
            MoveCm = FMath::Max<double>(MoveCm, CastCm(Effect.DistanceCm)); bHarm = true; break;
        case ELDDemoEffectOp::Swap: bSwap = true; bHarm = true; break;
        case ELDDemoEffectOp::Charge: Out.Threat |= ChargeWindup; break;
        case ELDDemoEffectOp::Stun: bControl = true; break;
        case ELDDemoEffectOp::Slow: case ELDDemoEffectOp::ZoneSlow: case ELDDemoEffectOp::Bag: case ELDDemoEffectOp::ContactTrap:
        case ELDDemoEffectOp::Zone:
            bHarm = true; break;
        default: break;
        }
    }
    switch (Target.Mode)
    {
    case ELDDemoTargetMode::Self: Out.ReachCm = CastWire(SelfRadius); break;
    case ELDDemoTargetMode::DirectionProjectile:
        Out.ReachCm = CastWire(EffectiveFlightRangeCm.IsSet() ? *EffectiveFlightRangeCm
            : LDCombatSourceRules::FlightRangeCm(Target.Mode, Values, CastCm(Target.RangeCm)));
        Out.WidthCm = CastWire(Geometry.FlightHalfWidthCm);
        break;
    case ELDDemoTargetMode::DirectionLine:
        Out.ReachCm = CastWire(CastCm(Target.RangeCm));
        Out.WidthCm = CastWire(CastCm(Target.LineHalfWidthCm));
        break;
    case ELDDemoTargetMode::GroundPoint:
        Out.ReachCm = CastWire(CastCm(Target.RangeCm));
        Out.WidthCm = CastWire(ImpactRadius);
        break;
    default: Out.ReachCm = CastWire(CastCm(Target.RangeCm)); break;
    }
    // The covered ground as the radius of an equal circle: a self area or a landing, a flight's swept band, a zone it leaves.
    const bool bBand = Target.Mode == ELDDemoTargetMode::DirectionProjectile || Target.Mode == ELDDemoTargetMode::DirectionLine;
    const double BandRadius = bBand ? FMath::Sqrt(double(Out.ReachCm) * 2. * double(Out.WidthCm) / UE_DOUBLE_PI) : 0.;
    const double CoverCm = FMath::Max(FMath::Max(SelfRadius, ImpactRadius), FMath::Max(ZoneRadius, BandRadius));
    // Threat marks and tier (docs/systems/VFX.md, threat tiers): a stun controls; a swap, or a push or pull reaching the
    // displacement threshold, displaces; the damage share of the caster level's base HP weighs in, at a lower bar over a wide
    // area. A dash only moves the caster and counts as neither.
    const bool bDisplace = bSwap || (MoveCm > 0. && MoveCm >= Threat.DisplaceCm);
    Out.Threat |= uint8((bDisplace ? Displace : 0) | (bControl ? Control : 0));
    const int64 ShareBp = Threat.ReferenceHPP2 > 0 ? ThreatDamageP2(Values, Threat) * 10000 / Threat.ReferenceHPP2 : 0;
    const bool bHeavyDamage = (Threat.HeavyDamageBp > 0 && ShareBp >= Threat.HeavyDamageBp)
        || (Threat.AreaDamageBp > 0 && ShareBp >= Threat.AreaDamageBp && Threat.WideAreaRadiusCm > 0. && CoverCm >= Threat.WideAreaRadiusCm);
    Out.Tier = uint8(bControl || bDisplace || bHeavyDamage ? ETier::Heavy : bDamage || bHarm ? ETier::Strike : ETier::None);
    return Out;
}
