#include "Character/LDCastLook.h"
#include "Development/LDDemoContentIds.h"
#include "Combat/LDTacticalRules.h"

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
    int64 ArmorP2, int64 MagicResistP2)
{
    FThreatTerms Out;
    Out.ADP2 = ADP2;
    Out.BonusADP2 = LDTactical::BonusADOf(Parameters, Level, ADP2);
    Out.APP2 = APP2;
    Out.ArmorP2 = ArmorP2;
    Out.MagicResistP2 = MagicResistP2;
    Out.ReferenceHPP2 = Parameters.MaxHP.BaseP2 + FMath::Max<int64>(0, int64(Level) - 1) * Parameters.MaxHP.PerLevelP2;
    Out.HeavyDamageBp = Parameters.ThreatHeavyDamageBp;
    Out.AreaDamageBp = Parameters.ThreatAreaDamageBp;
    Out.WideAreaRadiusCm = CastCm(Parameters.ThreatWideAreaRadiusCm);
    Out.DisplaceCm = CastCm(Parameters.ThreatDisplaceCm);
    return Out;
}

int64 LDCastLook::ThreatDamageP2(const FLDDemoAbilityValues& Values, const FThreatTerms& Terms)
{
    // A package as the authority scales it (the adaptive part takes the larger of the extra attack x1.4 and the power).
    const int64 AdaptiveP2 = Terms.BonusADP2 * 14 >= Terms.APP2 * 10 ? Terms.BonusADP2 : Terms.APP2;
    const auto Package = [&Terms, AdaptiveP2](const FLDDemoEffectDefinition& Effect)
    {
        return FMath::Max<int64>(0, Effect.BaseP2) + Term(Effect.ADRatioBp, Terms.ADP2) + Term(Effect.APRatioBp, Terms.APP2)
            + Term(Effect.AdaptiveRatioBp, AdaptiveP2) + Term(Effect.ResistRatioBp, Terms.ArmorP2 + Terms.MagicResistP2);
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

uint16 LDCastLook::ModuleOf(ELDDemoEffectOp Op)
{
    switch (Op)
    {
    case ELDDemoEffectOp::Knockback: return Knockback;
    case ELDDemoEffectOp::Pull: return Pull;
    case ELDDemoEffectOp::Stun: return Stun;
    case ELDDemoEffectOp::Slow: case ELDDemoEffectOp::ZoneSlow: return Slow;
    case ELDDemoEffectOp::Zone: return Zone;
    case ELDDemoEffectOp::Bag: return Obstacle;
    case ELDDemoEffectOp::ContactTrap: return Trap;
    case ELDDemoEffectOp::Shield: return Shield;
    case ELDDemoEffectOp::Heal: return Heal;
    case ELDDemoEffectOp::Swap: return Swap;
    case ELDDemoEffectOp::ReflectStance: case ELDDemoEffectOp::BagReflect: return Reflect;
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
    TConstArrayView<const FLDDemoCardDefinition*> Cards, const FThreatTerms& Threat)
{
    FLDObservedCastView Out;
    Out.Delivery = uint8(Target.Mode) + 1;
    Out.Elements = ElementsOf(Cards);
    const double Area = double(FMath::Max<int64>(AreaBp, 0)) / 10000.;
    bool bDamage = false, bHarm = false, bControl = false, bSwap = false;
    double SelfRadius = 0, ImpactRadius = 0, ZoneRadius = 0, MoveCm = 0;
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
        case ELDDemoEffectOp::Stun: bControl = true; break;
        case ELDDemoEffectOp::Slow: case ELDDemoEffectOp::ZoneSlow: case ELDDemoEffectOp::Bag: case ELDDemoEffectOp::ContactTrap:
            bHarm = true; break;
        case ELDDemoEffectOp::Zone: bHarm = true; ZoneRadius = FMath::Max<double>(ZoneRadius, CastCm(Effect.RadiusCm) * Area); break;
        case ELDDemoEffectOp::SelfArea: SelfRadius = FMath::Max<double>(SelfRadius, CastCm(Effect.RadiusCm) * Area); break;
        case ELDDemoEffectOp::GroundImpact: ImpactRadius = FMath::Max<double>(ImpactRadius, CastCm(Effect.RadiusCm) * Area); break;
        default: break;
        }
    }
    switch (Target.Mode)
    {
    case ELDDemoTargetMode::Self: Out.ReachCm = CastWire(SelfRadius); break;
    case ELDDemoTargetMode::DirectionProjectile:
        Out.ReachCm = CastWire(CastCm(Target.RangeCm));
        Out.WidthCm = CastWire(CastCm(Target.ProjectileRadiusCm));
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
    Out.Threat = uint8((bDisplace ? Displace : 0) | (bControl ? Control : 0));
    const int64 ShareBp = Threat.ReferenceHPP2 > 0 ? ThreatDamageP2(Values, Threat) * 10000 / Threat.ReferenceHPP2 : 0;
    const bool bHeavyDamage = (Threat.HeavyDamageBp > 0 && ShareBp >= Threat.HeavyDamageBp)
        || (Threat.AreaDamageBp > 0 && ShareBp >= Threat.AreaDamageBp && Threat.WideAreaRadiusCm > 0. && CoverCm >= Threat.WideAreaRadiusCm);
    Out.Tier = uint8(bControl || bDisplace || bHeavyDamage ? ETier::Heavy : bDamage || bHarm ? ETier::Strike : ETier::None);
    return Out;
}
