#include "Combat/LDReleaseQuantity.h"

TConstArrayView<LDQuantity::FCmField> LDQuantity::EffectFields(ELDDemoEffectOp Op, ELDQty Qty)
{
    using E = FLDDemoEffectDefinition;
    static const FCmField Move[] = {&E::DistanceCm};
    static const FCmField Radius[] = {&E::RadiusCm};
    // An impact's inner ring and a trap's trigger ring grow with it.
    static const FCmField Ringed[] = {&E::RadiusCm, &E::DistanceCm};
    // A creation grows with its area: the bag's body and its length as a wall.
    static const FCmField Created[] = {&E::RadiusCm, &E::DistanceCm, &E::ExtraDistanceCm};
    if (Qty == ELDQty::Reach)
    {
        return Op == ELDDemoEffectOp::Dash || Op == ELDDemoEffectOp::DashBack ? MakeArrayView(Move) : TConstArrayView<FCmField>();
    }
    switch (Op)
    {
    case ELDDemoEffectOp::SelfArea: case ELDDemoEffectOp::Zone: return MakeArrayView(Radius);
    case ELDDemoEffectOp::GroundImpact: case ELDDemoEffectOp::ContactTrap: return MakeArrayView(Ringed);
    case ELDDemoEffectOp::Bag: return MakeArrayView(Created);
    default: return {};
    }
}

bool LDQuantity::MovesTakeReach(ELDDemoTargetMode Mode)
{
    return Mode == ELDDemoTargetMode::Self;
}

bool LDQuantity::CastRangeTakesReach(ELDDemoTargetMode Mode)
{
    return Mode == ELDDemoTargetMode::Unit || Mode == ELDDemoTargetMode::DirectionProjectile || Mode == ELDDemoTargetMode::GroundPoint;
}

void LDQuantity::ForEachTarget(ELDQty Qty, FLDDemoTargetDefinition& Target, TFunctionRef<void(FLDDemoRational&)> Visit)
{
    if (Qty == ELDQty::Reach)
    {
        if (CastRangeTakesReach(Target.Mode)) { Visit(Target.RangeCm); }
        return;
    }
    Visit(Target.ProjectileRadiusCm);
    Visit(Target.LineHalfWidthCm);
    // A cone's area is its reach.
    if (Target.Mode == ELDDemoTargetMode::DirectionCone) { Visit(Target.RangeCm); }
}

void LDQuantity::ForEachEffect(ELDQty Qty, FLDDemoAbilityValues& Values,
    TFunctionRef<void(FLDDemoEffectDefinition&, FLDDemoRational&)> Visit)
{
    for (FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        for (const FCmField Field : EffectFields(Effect.GetOp(), Qty)) { Visit(Effect, Effect.*Field); }
    }
}
