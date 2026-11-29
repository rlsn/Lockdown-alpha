#include "Character/LDCastLook.h"
#include "Development/LDDemoContentIds.h"

namespace
{
    float CastCm(const FLDDemoRational& Value)
    {
        return Value.Denominator > 0 ? float(double(Value.Numerator) / double(Value.Denominator)) : 0.f;
    }
    uint16 CastWire(double Cm) { return uint16(FMath::Clamp<double>(FMath::RoundToDouble(Cm), 0., double(MAX_uint16))); }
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
    TConstArrayView<const FLDDemoCardDefinition*> Cards)
{
    FLDObservedCastView Out;
    Out.Delivery = uint8(Target.Mode) + 1;
    Out.Elements = ElementsOf(Cards);
    const double Area = double(FMath::Max<int64>(AreaBp, 0)) / 10000.;
    bool bDamage = false, bHeavy = false;
    double SelfRadius = 0, ImpactRadius = 0;
    for (const FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Damage: case ELDDemoEffectOp::ZoneDamage: bDamage = true; break;
        case ELDDemoEffectOp::Knockback: Out.Ops |= Knockback; bHeavy = true; break;
        case ELDDemoEffectOp::Pull: Out.Ops |= Pull; bHeavy = true; break;
        case ELDDemoEffectOp::Stun: Out.Ops |= Stun; bHeavy = true; break;
        case ELDDemoEffectOp::Slow: case ELDDemoEffectOp::ZoneSlow: Out.Ops |= Slow; break;
        case ELDDemoEffectOp::Zone: Out.Ops |= Zone; break;
        case ELDDemoEffectOp::Bag: Out.Ops |= Obstacle; break;
        case ELDDemoEffectOp::ContactTrap: Out.Ops |= Trap; break;
        case ELDDemoEffectOp::Shield: case ELDDemoEffectOp::Heal: Out.Ops |= Guard; break;
        case ELDDemoEffectOp::SelfArea: SelfRadius = FMath::Max<double>(SelfRadius, CastCm(Effect.RadiusCm) * Area); break;
        case ELDDemoEffectOp::GroundImpact: ImpactRadius = FMath::Max<double>(ImpactRadius, CastCm(Effect.RadiusCm) * Area); break;
        default: break;
        }
    }
    Out.Tier = uint8(bHeavy ? ETier::Heavy : bDamage ? ETier::Strike : ETier::None);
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
    return Out;
}
