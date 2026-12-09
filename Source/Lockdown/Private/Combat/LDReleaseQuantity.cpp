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
    // A tape's length is its size.
    static const FCmField Length[] = {&E::DistanceCm};
    switch (Op)
    {
    case ELDDemoEffectOp::SelfArea: case ELDDemoEffectOp::Zone: return MakeArrayView(Radius);
    // The board, the stake and the reaches of what a shield or an ended creation releases.
    case ELDDemoEffectOp::EscortBag: case ELDDemoEffectOp::LinkLine: case ELDDemoEffectOp::CreationBurst:
    case ELDDemoEffectOp::ShieldStore: return MakeArrayView(Radius);
    // How far a chain looks for its next body.
    case ELDDemoEffectOp::ChainBounce: return MakeArrayView(Radius);
    case ELDDemoEffectOp::Tape: return MakeArrayView(Length);
    case ELDDemoEffectOp::GroundImpact: case ELDDemoEffectOp::ContactTrap: return MakeArrayView(Ringed);
    case ELDDemoEffectOp::Bag: return MakeArrayView(Created);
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
