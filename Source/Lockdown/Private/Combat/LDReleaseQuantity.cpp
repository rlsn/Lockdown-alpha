#include "Combat/LDReleaseQuantity.h"

#include "Combat/LDEffectOps.h"

TConstArrayView<LDQuantity::FCmField> LDQuantity::EffectFields(ELDDemoEffectOp Op, ELDQty Qty)
{
    using E = FLDDemoEffectDefinition;
    static const FCmField Distance[] = {&E::DistanceCm};
    static const FCmField Radius[] = {&E::RadiusCm};
    // An impact's inner ring and a trap's trigger ring grow with it.
    static const FCmField Ringed[] = {&E::RadiusCm, &E::DistanceCm};
    // A creation grows with its area: the bag's body and its length as a wall.
    static const FCmField Created[] = {&E::RadiusCm, &E::DistanceCm, &E::ExtraDistanceCm};
    // Which fields carry the quantity: the Reach (the caster's own moves) or the Area of Op's LDEffectOps row. The area of a
    // board, a stake, a shield's or an ended creation's release and a chain's next look is its radius; a tape's is its length.
    const LDEffectOps::FFacts& Facts = LDEffectOps::Of(Op);
    switch (Qty == ELDQty::Reach ? Facts.Reach : Facts.Area)
    {
    case LDEffectOps::EFields::Move: case LDEffectOps::EFields::Length: return MakeArrayView(Distance);
    case LDEffectOps::EFields::Radius: return MakeArrayView(Radius);
    case LDEffectOps::EFields::Ringed: return MakeArrayView(Ringed);
    case LDEffectOps::EFields::Created: return MakeArrayView(Created);
    default: return {};
    }
}

bool LDQuantity::MovesTakeReach(ELDDemoTargetMode Mode)
{
    // Every crafted delivery: a dash or recoil a card brings is part of the skill's reach, with or without a cast range.
    return Mode == ELDDemoTargetMode::Self || CastRangeTakesReach(Mode);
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
    ForEachTargetArea(Target, [&Visit](FLDDemoRational& Cm, EAreaShape) { Visit(Cm); });
}

LDQuantity::EAreaShape LDQuantity::AreaShapeOf(ELDDemoEffectOp Op)
{
    const LDEffectOps::EFields Fields = LDEffectOps::Of(Op).Area;
    return Fields == LDEffectOps::EFields::Length || Fields == LDEffectOps::EFields::Move ? EAreaShape::Band : EAreaShape::Radius;
}

void LDQuantity::ForEachTargetArea(FLDDemoTargetDefinition& Target, TFunctionRef<void(FLDDemoRational&, EAreaShape)> Visit)
{
    Visit(Target.ProjectileRadiusCm, EAreaShape::Band);
    Visit(Target.LineHalfWidthCm, EAreaShape::Band);
    // A cone's area is its reach.
    if (Target.Mode == ELDDemoTargetMode::DirectionCone) { Visit(Target.RangeCm, EAreaShape::Radius); }
}

void LDQuantity::ForEachEffect(ELDQty Qty, FLDDemoAbilityValues& Values,
    TFunctionRef<void(FLDDemoEffectDefinition&, FLDDemoRational&)> Visit)
{
    for (FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        for (const FCmField Field : EffectFields(Effect.GetOp(), Qty)) { Visit(Effect, Effect.*Field); }
    }
}
