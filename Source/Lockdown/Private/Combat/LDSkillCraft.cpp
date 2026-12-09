#include "Combat/LDSkillCraft.h"
#include "Combat/LDReleaseQuantity.h"

#include "Combat/LDAttributeProjection.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDSkillGrowth.h"

namespace LDSkillCraftDetail
{
    bool AddInto(int64& InOut, int64 Amount)
    {
        if (Amount<0 || InOut<0 || InOut>MAX_int64-Amount) { return false; }
        InOut+=Amount;
        return true;
    }

    bool AddCount(int32& InOut, int32 Amount)
    {
        if (Amount<0 || InOut<0 || InOut>MAX_int32-Amount) { return false; }
        InOut+=Amount;
        return true;
    }

    // A + B as an exact rational; both are nonnegative lengths in cm.
    bool AddCm(FLDDemoRational& InOut, const FLDDemoRational& Amount)
    {
        if (Amount.Denominator<=0 || Amount.Numerator<0) { return false; }
        if (InOut.Denominator<=0) { InOut=Amount; return true; }
        const int64 A=InOut.Numerator, B=InOut.Denominator, C=Amount.Numerator, D=Amount.Denominator;
        if (B==D) { return AddInto(InOut.Numerator,C); }
        if (A>MAX_int64/D || C>MAX_int64/B || B>MAX_int64/D || A*D>MAX_int64-C*B) { return false; }
        InOut.Numerator=A*D+C*B;
        InOut.Denominator=B*D;
        return true;
    }

    // The larger of two nonnegative lengths (an unset length is 0).
    bool MaxCm(FLDDemoRational& InOut, const FLDDemoRational& Amount)
    {
        if (Amount.Denominator<=0) { return Amount.Numerator==0; }
        if (Amount.Numerator<0) { return false; }
        if (InOut.Denominator<=0) { InOut=Amount; return true; }
        const int64 A=InOut.Numerator, B=InOut.Denominator, C=Amount.Numerator, D=Amount.Denominator;
        if ((A>0 && D>MAX_int64/A) || (C>0 && B>MAX_int64/C)) { return false; }
        if (C*B>A*D) { InOut=Amount; }
        return true;
    }

    bool AddPackage(FLDDemoEffectDefinition& Into, const FLDDemoEffectDefinition& Effect)
    {
        return AddInto(Into.BaseP2,Effect.BaseP2) && AddInto(Into.ADRatioBp,Effect.ADRatioBp) && AddInto(Into.APRatioBp,Effect.APRatioBp)
            && AddInto(Into.MaxHPRatioBp,Effect.MaxHPRatioBp)
            && AddInto(Into.ResistRatioBp,Effect.ResistRatioBp);
    }

    FLDDemoEffectDefinition& FindOrAdd(FLDDemoAbilityValues& Values, ELDDemoEffectOp Op, bool& bAdded)
    {
        FLDDemoEffectDefinition* Found=Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Row) { return Row.GetOp()==Op; });
        bAdded=Found==nullptr;
        if (Found) { return *Found; }
        FLDDemoEffectDefinition& Row=Values.Effects.AddDefaulted_GetRef();
        Row.Opcode=static_cast<uint16>(Op);
        return Row;
    }

    // A momentum cost scaled by a share (rounded up).
    int64 ScaleCost(int64 CostP2, int64 Bp)
    {
        return CostP2/10000*Bp+(CostP2%10000*Bp+9999)/10000;
    }

    bool IsCasterDelivery(ELDDemoTargetMode Mode)
    {
        return Mode==ELDDemoTargetMode::Self || Mode==ELDDemoTargetMode::Unit || Mode==ELDDemoTargetMode::DirectionProjectile
            || Mode==ELDDemoTargetMode::GroundPoint;
    }
}

void LDSkillCraft::ApplyNonAttack(const FLDDemoNonAttackParameters& Parameters, FLDDemoAbilityValues& Values)
{
    Values.MomentumCostP2=LDSkillCraftDetail::ScaleCost(Values.MomentumCostP2,Parameters.CostBp);
    for (FLDDemoEffectDefinition& Row : Values.Effects)
    {
        switch (Row.GetOp())
        {
        case ELDDemoEffectOp::Damage: case ELDDemoEffectOp::ZoneDamage: case ELDDemoEffectOp::HpDamage: case ELDDemoEffectOp::Bleed:
            Row.BaseP2=Row.ADRatioBp=Row.APRatioBp=Row.MaxHPRatioBp=Row.ResistRatioBp=0;
            Row.RatioBp=0;
            break;
        default: break;
        }
    }
}

void LDSkillCraft::AddNonAttack(const FLDDemoNonAttackParameters& Parameters, ELDDemoTargetMode Mode, FLDSkillPassiveTerms& Terms)
{
    switch (Mode)
    {
    case ELDDemoTargetMode::Unit: Terms.ReachBp+=Parameters.UnitRangeBp; break;
    case ELDDemoTargetMode::DirectionProjectile:
        Terms.ReachBp+=Parameters.DirectionRangeBp;
        Terms.FlightBp+=Parameters.DirectionSpeedBp;
        break;
    case ELDDemoTargetMode::GroundPoint: Terms.AreaBp+=Parameters.GroundAreaBp; break;
    case ELDDemoTargetMode::Self:
        Terms.RestoreBp+=Parameters.SelfGainBp;
        Terms.BuffBp+=Parameters.SelfGainBp;
        break;
    default: break;
    }
}

bool LDSkillCraft::IsPayloadOp(ELDDemoEffectOp Op)
{
    switch (Op)
    {
    case ELDDemoEffectOp::Damage: case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::Breach: case ELDDemoEffectOp::Wet:
    case ELDDemoEffectOp::Electrify: case ELDDemoEffectOp::Chill: case ELDDemoEffectOp::Rot: case ELDDemoEffectOp::Slow:
    case ELDDemoEffectOp::Stun: case ELDDemoEffectOp::Knockback: case ELDDemoEffectOp::Pull:
    case ELDDemoEffectOp::MomentumGain: case ELDDemoEffectOp::MomentumSteal: case ELDDemoEffectOp::DashBack:
    case ELDDemoEffectOp::Shield: case ELDDemoEffectOp::Heal: case ELDDemoEffectOp::DispelSlow:
    case ELDDemoEffectOp::Zone: case ELDDemoEffectOp::ZoneDamage: case ELDDemoEffectOp::ZoneSlow: case ELDDemoEffectOp::ZoneBurn:
    case ELDDemoEffectOp::ZoneWet: case ELDDemoEffectOp::Bag: case ELDDemoEffectOp::ContactTrap:
    case ELDDemoEffectOp::Dash: case ELDDemoEffectOp::SelfBuff: case ELDDemoEffectOp::ChainBounce:
    case ELDDemoEffectOp::ProjectilePierce: case ELDDemoEffectOp::Swap: case ELDDemoEffectOp::Cleanse:
    case ELDDemoEffectOp::HpDamage:
    case ELDDemoEffectOp::Flight: case ELDDemoEffectOp::ProjectileReturn: case ELDDemoEffectOp::WallBounce:
    case ELDDemoEffectOp::ProjectileCarry: case ELDDemoEffectOp::ReflectStance: case ELDDemoEffectOp::DisplaceResist:
    case ELDDemoEffectOp::HomeTurf: case ELDDemoEffectOp::Bleed: case ELDDemoEffectOp::ControlGuard:
    case ELDDemoEffectOp::AllIn: case ELDDemoEffectOp::SlideOn: case ELDDemoEffectOp::LockBreak:
    case ELDDemoEffectOp::ImpactMagic: case ELDDemoEffectOp::TallyDouble:
    case ELDDemoEffectOp::PushCrash: case ELDDemoEffectOp::PushTransfer: case ELDDemoEffectOp::PushRebound:
    case ELDDemoEffectOp::Tether: case ELDDemoEffectOp::ProjectileFan:
    case ELDDemoEffectOp::Tape:
    case ELDDemoEffectOp::Demolish: case ELDDemoEffectOp::EscortBag: case ELDDemoEffectOp::Leap:
    case ELDDemoEffectOp::Flop: case ELDDemoEffectOp::LowHpAmp: case ELDDemoEffectOp::GroundMark:
    case ELDDemoEffectOp::Charge:
    case ELDDemoEffectOp::ShieldStore: case ELDDemoEffectOp::ZoneAttach: case ELDDemoEffectOp::CreationBurst:
    case ELDDemoEffectOp::ShareYield:
    case ELDDemoEffectOp::LinkLine: case ELDDemoEffectOp::Tab: case ELDDemoEffectOp::BlinkBack:
        return true;
    default:
        return false;
    }
}

// What each delivery really does with the release (ReleaseAbility, BuildReleasePayload, DeliverReleasePayload,
// StartSkillDelivery, ReleaseMechanics):
//   - every delivery hands the one hit payload to the bodies it reaches (a unit, a flight's contacts, a ground impact or
//     creation, a self area), so the per-hit riders and the pull toward the caster ride all four;
//   - shields, heals and cleanses land on the caster at release, whatever the delivery;
//   - a creation (zone, bag, trap, tape, stake) stands on the landed ground point, around the caster for a self delivery,
//     under a locked target's feet or where a flight stops.
bool LDSkillCraft::Delivers(ELDDemoTargetMode Mode, ELDDemoEffectOp Op)
{
    if (!IsPayloadOp(Op) || !LDSkillCraftDetail::IsCasterDelivery(Mode)) { return false; }
    switch (Op)
    {
    // A zone stands on the ground point, around a self caster, under a locked target or where a flight stops.
    case ELDDemoEffectOp::Zone: case ELDDemoEffectOp::ZoneDamage: case ELDDemoEffectOp::ZoneSlow: case ELDDemoEffectOp::ZoneBurn:
    case ELDDemoEffectOp::ZoneWet:
        return true;
    // A bag or trap stands on the ground point, at a self caster, under a locked target or where a flight stops.
    case ELDDemoEffectOp::Bag: case ELDDemoEffectOp::ContactTrap:
        return true;
    // A chain starts from the unit a targeted release strikes or the first body a flight strikes; only a flight has bodies
    // to pass through.
    case ELDDemoEffectOp::ChainBounce:
        return Mode==ELDDemoTargetMode::Unit || Mode==ELDDemoTargetMode::DirectionProjectile;
    // A flight's shape and carry need a flight. Its pierce, return and wall bounces also carry what else the skill sends
    // travelling (rule 1: the card requires the flies term; Legal checks the carrier), and a locked hit pierces its target.
    case ELDDemoEffectOp::Flight: case ELDDemoEffectOp::ProjectileCarry:
        return Mode==ELDDemoTargetMode::DirectionProjectile;
    case ELDDemoEffectOp::ProjectilePierce: case ELDDemoEffectOp::ProjectileReturn: case ELDDemoEffectOp::WallBounce:
        return true;
    // A tether ties the one body a unit or a flight strikes first.
    case ELDDemoEffectOp::Tether:
        return Mode==ELDDemoTargetMode::Unit || Mode==ELDDemoTargetMode::DirectionProjectile;
    // A fan splits a flight, or a ground impact into three landings around the throw.
    case ELDDemoEffectOp::ProjectileFan:
        return Mode==ELDDemoTargetMode::DirectionProjectile || Mode==ELDDemoTargetMode::GroundPoint;
    // A tape lies across a ground point or a locked target's feet, or along a flight's aim from the caster's foot.
    case ELDDemoEffectOp::Tape:
        return Mode==ELDDemoTargetMode::GroundPoint || Mode==ELDDemoTargetMode::DirectionProjectile || Mode==ELDDemoTargetMode::Unit;
    // A leap needs somewhere to land: the ground point, or beside a locked target.
    case ELDDemoEffectOp::Leap:
        return Mode==ELDDemoTargetMode::GroundPoint || Mode==ELDDemoTargetMode::Unit;
    // A creation's burst and link stand where creations do.
    case ELDDemoEffectOp::CreationBurst: case ELDDemoEffectOp::LinkLine:
        return true;
    // A demolition sets off the creations its release strikes; a locked release strikes a body only.
    case ELDDemoEffectOp::Demolish:
        return Mode!=ELDDemoTargetMode::Unit;
    // A swap trades places with the one body a unit or a flight strikes first; an area has no single body.
    case ELDDemoEffectOp::Swap:
        return Mode==ELDDemoTargetMode::Unit || Mode==ELDDemoTargetMode::DirectionProjectile;
    default:
        return true;
    }
}

bool LDSkillCraft::DeliversEffect(ELDDemoTargetMode Mode, const FLDDemoEffectDefinition& Effect)
{
    // A pull toward the centre gathers on the ground impact or self area, the locked target's feet or where a flight stops.
    return Delivers(Mode,Effect.GetOp());
}

bool LDSkillCraft::AreaActs(ELDDemoTargetMode Mode, uint8 Host)
{
    return Mode!=ELDDemoTargetMode::Unit || (Host & uint8(ELDSkillHost::Area))!=0;
}

bool LDSkillCraft::ReachActs(ELDDemoTargetMode Mode, uint8 Host)
{
    return Mode!=ELDDemoTargetMode::Self || (Host & uint8(ELDSkillHost::SelfMove))!=0;
}

bool LDSkillCraft::SpeedActs(ELDDemoTargetMode Mode, uint8 Host)
{
    // A flight, or the caster's own dash or recoil with any delivery.
    return Mode==ELDDemoTargetMode::DirectionProjectile || (Host & uint8(ELDSkillHost::SelfMove))!=0;
}

uint8 LDSkillCraft::HostShape(TConstArrayView<FLDDemoEffectDefinition> Effects)
{
    uint8 Out=0;
    for (const FLDDemoEffectDefinition& Effect : Effects)
    {
        // What ScaleReleaseArea grows under a locked target.
        if (!LDQuantity::EffectFields(Effect.GetOp(),ELDQty::Area).IsEmpty()) { Out|=uint8(ELDSkillHost::Area); }
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Dash: case ELDDemoEffectOp::Leap: Out|=uint8(ELDSkillHost::SelfMove)|uint8(ELDSkillHost::Ram); break;
        case ELDDemoEffectOp::DashBack: Out|=uint8(ELDSkillHost::SelfMove); break;
        default: break;
        }
    }
    return Out;
}

bool LDSkillCraft::EffectActs(ELDDemoTargetMode Mode, const FLDDemoEffectDefinition& Effect, uint8 Host)
{
    if (!LDSkillCraftDetail::IsCasterDelivery(Mode)) { return false; }
    switch (Effect.GetOp())
    {
    case ELDDemoEffectOp::CraftCost: return false;
    case ELDDemoEffectOp::Reshape: return ReshapeActs(Mode,Effect,Host);
    case ELDDemoEffectOp::DeliveryAmp:
        // AddPassive and ApplyPassives: the area, the reach and the speed where they act; the creation life whatever the host
        // leaves.
        return (Effect.DeliveryMask & (1u << uint8(Mode)))!=0
            && ((Effect.RatioBp>0 && AreaActs(Mode,Host)) || (Effect.SecondaryRatioBp>0 && ReachActs(Mode,Host))
                || (Effect.MultiplierBp>0 && SpeedActs(Mode,Host)) || Effect.CostRatioBp>0);
    case ELDDemoEffectOp::StatScale:
        return Effect.ScaleTerm!=uint8(ELDSkillScaleTerm::Area) || AreaActs(Mode,Host);
    // An element card's body row acts only when the card sits on the body.
    case ELDDemoEffectOp::SkillElement: return false;
    // A shove rides a move that carries the caster into bodies (a dash's contacts, a leap's landing); a recoil leaves them.
    case ELDDemoEffectOp::BulkShove: return (Host & uint8(ELDSkillHost::Ram))!=0;
    default:
        return !IsPayloadOp(Effect.GetOp()) || DeliversEffect(Mode,Effect);
    }
}

bool LDSkillCraft::Fits(ELDDemoTargetMode Mode, const FLDDemoCardDefinition& Card)
{
    if (Card.Form!=ELDCardForm::Build) { return false; }
    // Rule A: a card fits a delivery that delivers every payload it carries and that one of its effects acts on; a modifier
    // term the delivery has no use for (a unit hit's area, a self area's reach, a ground point's flight speed) stays inert.
    bool bActs=false;
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        if (IsPayloadOp(Effect.GetOp()) && !DeliversEffect(Mode,Effect)) { return false; }
        bActs|=EffectActs(Mode,Effect);
    }
    return bActs;
}

bool LDSkillCraft::SitsOnBody(const FLDDemoCardDefinition& Card)
{
    return Card.Form==ELDCardForm::Build && Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
    { return Effect.GetOp()==ELDDemoEffectOp::SkillElement; });
}

bool LDSkillCraft::PicksSkill(const FLDDemoCardDefinition& Card)
{
    return Card.Form==ELDCardForm::Body && Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
    { return Effect.GetOp()==ELDDemoEffectOp::ComboCast; });
}

// What CompileCardActive and the far bonus (AppendDamageFactors) do with a reshape on each delivery: the area grows a flight's
// radius, a ground impact, a self area or the creations a locked skill leaves, never a bare unit hit; the cast range grows a
// unit's, a flight's or a ground point's reach and a self release's own moves; the far bonus needs a direct hit away from the
// caster, which a self area centred on the caster is not; the control time grows any control the host's cards give it.
bool LDSkillCraft::ReshapeActs(ELDDemoTargetMode Mode, const FLDDemoEffectDefinition& Effect, uint8 Host)
{
    if (Effect.GetOp()!=ELDDemoEffectOp::Reshape || !LDSkillCraftDetail::IsCasterDelivery(Mode)) { return false; }
    const bool bArea=Effect.MultiplierBp>10000 && AreaActs(Mode,Host);
    const bool bRange=Effect.RatioBp>0 && ReachActs(Mode,Host);
    const bool bFar=Effect.SecondaryRatioBp>0 && Mode!=ELDDemoTargetMode::Self;
    return bArea || bRange || bFar || Effect.CostRatioBp>0;
}

uint8 LDSkillCraft::Carriers(ELDDemoTargetMode Mode, TConstArrayView<FLDDemoEffectDefinition> Effects)
{
    uint8 Out=Mode==ELDDemoTargetMode::DirectionProjectile ? uint8(ELDSkillCarrier::Flight) : 0;
    for (const FLDDemoEffectDefinition& Effect : Effects)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Knockback: case ELDDemoEffectOp::Pull: Out|=uint8(ELDSkillCarrier::Knock); break;
        case ELDDemoEffectOp::Bag: Out|=uint8(ELDSkillCarrier::Bag); break;
        case ELDDemoEffectOp::Dash: Out|=uint8(ELDSkillCarrier::Dash); break;
        case ELDDemoEffectOp::DashBack: Out|=uint8(ELDSkillCarrier::Recoil); break;
        case ELDDemoEffectOp::Leap: Out|=uint8(ELDSkillCarrier::Leap); break;
        default: break;
        }
    }
    return Out;
}

uint8 LDSkillCraft::CarriedBy(const FLDDemoEffectDefinition& Effect)
{
    constexpr uint8 Flight=uint8(ELDSkillCarrier::Flight), Knock=uint8(ELDSkillCarrier::Knock), Bag=uint8(ELDSkillCarrier::Bag),
        Dash=uint8(ELDSkillCarrier::Dash), Leap=uint8(ELDSkillCarrier::Leap), Recoil=uint8(ELDSkillCarrier::Recoil);
    switch (Effect.GetOp())
    {
    // A flight, a knocked body or a kicked bag turns back at its end; a dash, a leap or a recoil travels back to where it started.
    case ELDDemoEffectOp::ProjectileReturn: return Flight|Knock|Bag|Dash|Leap|Recoil;
    // Each goes on through the bodies it meets (a dash strikes each body it passes; a kicked bag already slides through them).
    case ELDDemoEffectOp::ProjectilePierce: return Flight|Knock|Dash;
    // What it strikes, by the distance it travelled: a dash crashes into the first body it meets (each one it passes with
    // 糖葫芦); a leap strikes where it lands.
    case ELDDemoEffectOp::ProjectileFlightAmp: return Flight|Knock|Bag|Dash|Leap;
    // A flight or a kicked bag turns off a wall; a knocked body rebounds off one (a wall the skill raises bounces both).
    case ELDDemoEffectOp::WallBounce: return Flight|Bag;
    case ELDDemoEffectOp::PushRebound: return Knock|Bag;
    case ELDDemoEffectOp::StatScale:
        switch (ELDSkillScaleTerm(Effect.ScaleTerm))
        {
        // A recoil strikes nothing: it goes faster (and comes back with 回旋镖).
        case ELDSkillScaleTerm::FlightSpeed: return Flight|Bag|Dash|Leap|Recoil;
        case ELDSkillScaleTerm::KnockbackDistance: return Knock;
        default: return 0;
        }
    default: return 0;
    }
}

uint16 LDSkillCraft::Clauses(ELDDemoTargetMode Mode, TConstArrayView<FLDDemoEffectDefinition> Effects)
{
    const auto Bit=[](ELDSkillClause Clause) { return uint16(1u<<uint8(Clause)); };
    uint16 Out=Mode==ELDDemoTargetMode::DirectionProjectile ? Bit(ELDSkillClause::Projectile) : 0;
    for (const FLDDemoEffectDefinition& Effect : Effects)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Damage: case ELDDemoEffectOp::ZoneDamage: case ELDDemoEffectOp::HpDamage: case ELDDemoEffectOp::Bleed:
            Out|=Bit(ELDSkillClause::Damage); break;
        case ELDDemoEffectOp::Knockback: case ELDDemoEffectOp::Pull: Out|=Bit(ELDSkillClause::Displace); break;
        case ELDDemoEffectOp::Stun: Out|=Bit(ELDSkillClause::HardControl); break;
        case ELDDemoEffectOp::Slow: case ELDDemoEffectOp::ZoneSlow: Out|=Bit(ELDSkillClause::Slow); break;
        case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::ZoneBurn:
            Out|=Bit(ELDSkillClause::Element)|Bit(ELDSkillClause::Burn); break;
        case ELDDemoEffectOp::Wet: case ELDDemoEffectOp::Electrify: case ELDDemoEffectOp::Chill:
        case ELDDemoEffectOp::Rot: case ELDDemoEffectOp::ZoneWet:
            Out|=Bit(ELDSkillClause::Element); break;
        case ELDDemoEffectOp::Zone: Out|=Bit(ELDSkillClause::Zone)|Bit(ELDSkillClause::Creation)|Bit(ELDSkillClause::Anchor); break;
        // A tape and a link_line stake are creations too (creation_burst when they end); a stake is a bag to blink back to.
        // Every creation, and a ground mark, leaves something on the field (zone: double_stall keeps one more of it).
        case ELDDemoEffectOp::Tape: Out|=Bit(ELDSkillClause::Creation)|Bit(ELDSkillClause::Zone); break;
        case ELDDemoEffectOp::LinkLine: Out|=Bit(ELDSkillClause::Creation)|Bit(ELDSkillClause::Anchor)|Bit(ELDSkillClause::Zone); break;
        // A bag its owner kicks slides off: it is pushed, and it flies (rule B).
        case ELDDemoEffectOp::Bag:
            Out|=Bit(ELDSkillClause::Bag)|Bit(ELDSkillClause::Creation)|Bit(ELDSkillClause::Anchor)|Bit(ELDSkillClause::Zone)
                |Bit(ELDSkillClause::Displace);
            break;
        case ELDDemoEffectOp::ContactTrap:
            Out|=Bit(ELDSkillClause::Trap)|Bit(ELDSkillClause::Creation)|Bit(ELDSkillClause::Anchor)|Bit(ELDSkillClause::Zone); break;
        // An element ground is an element too (the reaction cards read it on the struck bodies).
        case ELDDemoEffectOp::GroundMark: Out|=Bit(ELDSkillClause::Zone)|Bit(ELDSkillClause::Element); break;
        case ELDDemoEffectOp::Shield: Out|=Bit(ELDSkillClause::Shield)|Bit(ELDSkillClause::SelfGain); break;
        case ELDDemoEffectOp::Heal: case ELDDemoEffectOp::SelfBuff: Out|=Bit(ELDSkillClause::SelfGain); break;
        case ELDDemoEffectOp::Dash: case ELDDemoEffectOp::DashBack: case ELDDemoEffectOp::Leap:
            Out|=Bit(ELDSkillClause::SelfMove); break;
        default: break;
        }
    }
    // Somewhere to go back to (blink_back): what the release leaves, or what it sends off (its flight, a body it knocks); a
    // dash or a leap carries only its caster.
    if (Out & (Bit(ELDSkillClause::Projectile)|Bit(ELDSkillClause::Displace))) { Out|=Bit(ELDSkillClause::Anchor); }
    // Rule 1 and B: what travels flies (a flight, a knocked body, a kicked bag, the caster's dash, leap or recoil).
    if (Carriers(Mode,Effects)!=0) { Out|=Bit(ELDSkillClause::Flies); }
    return Out;
}

uint16 LDSkillCraft::Provided(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Blank,
    TConstArrayView<const FLDDemoCardDefinition*> Cards, bool bNonAttack)
{
    uint16 Out=Clauses(Mode,Blank.Effects);
    for (const FLDDemoCardDefinition* Card : Cards)
    {
        if (Card) { Out|=Clauses(Mode,Card->Effects); }
    }
    // A 非攻击 skill deals no direct damage: a card requiring damage cannot sit on it.
    if (bNonAttack) { Out&=~uint16(1u<<uint8(ELDSkillClause::Damage)); }
    return Out;
}

uint16 LDSkillCraft::Missing(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Blank,
    TConstArrayView<const FLDDemoCardDefinition*> Cards, const FLDDemoCardDefinition& Card, bool bNonAttack)
{
    constexpr uint16 Flies=uint16(1u<<uint8(ELDSkillClause::Flies));
    uint16 Out=Card.RequiresMask & ~Provided(Mode,Blank,Cards,bNonAttack);
    // A card that answers the skill's damaging hit (接着来, 憋着的气, 火上浇油) has no hit to answer on a 非攻击 skill.
    if (bNonAttack && Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
        {
            const ELDDemoEffectOp Op=Effect.GetOp();
            return Op==ELDDemoEffectOp::HitHasteOther || Op==ELDDemoEffectOp::ShieldSpend || Op==ELDDemoEffectOp::FuelTheFire;
        }))
    { Out|=uint16(1u<<uint8(ELDSkillClause::Damage)); }
    // Rule A on this skill: a card whose terms act only on what the skill does not carry yet (a locked skill's area without a
    // creation under its target, a self skill's reach and speed without a move of its caster's own) waits for it.
    if (Card.Form==ELDCardForm::Build)
    {
        uint8 Host=HostShape(Blank.Effects);
        for (const FLDDemoCardDefinition* Other : Cards) { if (Other) { Host|=HostShape(Other->Effects); } }
        bool bActs=false, bWithArea=false, bWithMove=false;
        for (const FLDDemoEffectDefinition& Effect : Card.Effects)
        {
            bActs|=EffectActs(Mode,Effect,Host);
            bWithArea|=EffectActs(Mode,Effect,Host|uint8(ELDSkillHost::Area));
            bWithMove|=EffectActs(Mode,Effect,Host|uint8(ELDSkillHost::SelfMove)|uint8(ELDSkillHost::Ram));
        }
        if (!bActs && bWithArea) { Out|=uint16(1u<<uint8(ELDSkillClause::Zone)); }
        if (!bActs && bWithMove) { Out|=uint16(1u<<uint8(ELDSkillClause::SelfMove)); }
    }
    // 双摊位 keeps one more bag, trap or ground mark and lays a second zone at its caster: it needs one of those (a tape or a
    // stake has no second copy), and a zone a self release already lays at its caster's feet does not count.
    if (Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp()==ELDDemoEffectOp::DoubleStall; }))
    {
        const auto Stalls=[Mode](TConstArrayView<FLDDemoEffectDefinition> Effects)
        {
            return Effects.ContainsByPredicate([Mode](const FLDDemoEffectDefinition& Effect)
            {
                const ELDDemoEffectOp Op=Effect.GetOp();
                return Op==ELDDemoEffectOp::Bag || Op==ELDDemoEffectOp::ContactTrap || Op==ELDDemoEffectOp::GroundMark
                    || (Op==ELDDemoEffectOp::Zone && Mode!=ELDDemoTargetMode::Self);
            });
        };
        bool bStalls=Stalls(Blank.Effects);
        for (const FLDDemoCardDefinition* Other : Cards) { bStalls|=Other && Stalls(Other->Effects); }
        if (!bStalls) { Out|=uint16(1u<<uint8(ELDSkillClause::Zone)); }
    }
    // A bounce card (弹弹乐) needs something to bounce off a wall as well, flies or not (CarriedBy).
    const bool bBounces=Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
    { return Effect.GetOp()==ELDDemoEffectOp::WallBounce || Effect.GetOp()==ELDDemoEffectOp::PushRebound; });
    if ((Card.RequiresMask & Flies)==0 && !bBounces) { return Out; }
    // A flies card needs something on the skill that each of its effects can ride, one of them at least (the rest stay inert,
    // rule A); a locked hit itself passes through its target (rule D).
    uint8 Carried=Carriers(Mode,Blank.Effects);
    for (const FLDDemoCardDefinition* Other : Cards)
    {
        if (Other) { Carried|=Carriers(Mode,Other->Effects); }
    }
    bool bGated=false, bRides=false;
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        const uint8 On=CarriedBy(Effect);
        if (On==0) { continue; }
        bGated=true;
        bRides|=(On & Carried)!=0 || (Mode==ELDDemoTargetMode::Unit && Effect.GetOp()==ELDDemoEffectOp::ProjectilePierce);
    }
    if (bGated && bRides) { Out&=~Flies; }
    else if (bGated) { Out|=Flies; }
    return Out;
}

bool LDSkillCraft::Legal(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Blank,
    TConstArrayView<const FLDDemoCardDefinition*> Cards, int32& OutCard, bool bNonAttack)
{
    OutCard=INDEX_NONE;
    TSet<FName> Keys;
    const bool bFree=CostsNothing(Blank,Cards);
    for (int32 Index=0; Index<Cards.Num(); ++Index)
    {
        const FLDDemoCardDefinition* Card=Cards[Index];
        if (!Card) { OutCard=Index; continue; }
        bool bDuplicate=false;
        if (!Card->ExclusiveKey.IsNone()) { Keys.Add(Card->ExclusiveKey,&bDuplicate); }
        if (bDuplicate || Missing(Mode,Blank,Cards,*Card,bNonAttack)!=0 || (bFree && PaysWithCost(*Card))) { OutCard=Index; }
    }
    return OutCard==INDEX_NONE;
}

bool LDSkillCraft::PaysWithCost(const FLDDemoCardDefinition& Card)
{
    return Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp()==ELDDemoEffectOp::AllIn; });
}

bool LDSkillCraft::CostsNothing(const FLDDemoAbilityValues& Blank, TConstArrayView<const FLDDemoCardDefinition*> Cards)
{
    if (Blank.MomentumCostP2>0) { return false; }
    for (const FLDDemoCardDefinition* Card : Cards) { if (Card && MomentumCostP2(*Card)>0) { return false; } }
    return true;
}

bool LDSkillCraft::NeedsRam(const FLDDemoCardDefinition& Card)
{
    constexpr uint8 Move=uint8(ELDSkillHost::SelfMove), Ram=uint8(ELDSkillHost::Ram);
    bool bActs=false, bRams=false;
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        bActs|=EffectActs(ELDDemoTargetMode::Self,Effect,Move);
        bRams|=EffectActs(ELDDemoTargetMode::Self,Effect,Move|Ram);
    }
    return Card.Form==ELDCardForm::Build && !bActs && bRams;
}

int64 LDSkillCraft::MomentumCostP2(const FLDDemoCardDefinition& Card)
{
    int64 Out=0;
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        if (Effect.GetOp()==ELDDemoEffectOp::CraftCost) { Out+=FMath::Max<int64>(Effect.BaseP2,0); }
    }
    return Out;
}

bool LDSkillCraft::AddPassive(ELDDemoTargetMode Mode, const FLDDemoEffectDefinition& Effect, FLDSkillPassiveTerms& Terms)
{
    if (Effect.GetOp()==ELDDemoEffectOp::DeliveryAmp)
    {
        if ((Effect.DeliveryMask & (1u<<uint8(Mode)))==0) { return false; }
        Terms.AreaBp+=Effect.RatioBp;
        Terms.ReachBp+=Effect.SecondaryRatioBp;
        Terms.FlightBp+=Effect.MultiplierBp;
        Terms.LifeBp+=Effect.CostRatioBp;
        return true;
    }
    return false;
}

void LDSkillCraft::ApplyPassives(const FLDSkillPassiveTerms& Terms, FLDDemoTargetDefinition& Target, FLDDemoAbilityValues& Values,
    TOptional<FLDDemoEffectDefinition>& PullTerms)
{
    // floor(Value x (1 + Bp)), and a rational times (1 + Bp); a zero term stays zero.
    const auto Grow=[](int64 Value, int64 Bp) { return Value<=0 || Bp<=0 ? Value : Value/10000*(10000+Bp)+Value%10000*(10000+Bp)/10000; };
    const auto GrowCm=[](FLDDemoRational& Value, int64 Bp)
    {
        if (Bp<=0 || Value.Numerator<=0 || Value.Denominator<=0) { return; }
        Value.Numerator*=10000+Bp;
        Value.Denominator*=10000;
    };
    LDQuantity::ForEachTarget(ELDQty::Reach,Target,[&GrowCm,&Terms](FLDDemoRational& Cm) { GrowCm(Cm,Terms.ReachBp); });
    if (Target.Mode==ELDDemoTargetMode::DirectionProjectile) { GrowCm(Target.ProjectileSpeedCmPerSec,Terms.FlightBp); }
    // The caster's own moves go farther and faster with every delivery.
    if (LDQuantity::MovesTakeReach(Target.Mode)) { StretchSelfMoves(Values,Terms.ReachBp,Terms.FlightBp); }
    // A creation lives longer; a zone keeps its pulse spacing, so the added time holds whole extra pulses.
    const auto Lengthen=[&Grow](FLDDemoEffectDefinition& Effect, int64 Bp)
    {
        if (Bp<=0 || Effect.DurationMs<=0) { return; }
        const int64 Longer=Grow(Effect.DurationMs,Bp);
        if (Effect.GetOp()==ELDDemoEffectOp::Zone && Effect.IntervalMs>0 && Effect.Count>0)
        { Effect.Count+=int32((Longer-Effect.DurationMs)/Effect.IntervalMs); }
        Effect.DurationMs=Longer;
    };
    for (FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Zone: Lengthen(Effect,Terms.LifeBp+Terms.ZoneBp); break;
        case ELDDemoEffectOp::Bag: case ELDDemoEffectOp::ContactTrap: case ELDDemoEffectOp::LinkLine: case ELDDemoEffectOp::EscortBag:
            Lengthen(Effect,Terms.LifeBp);
            break;
        // A tape lives longer, and its stun and slow hold longer.
        case ELDDemoEffectOp::Tape:
            Lengthen(Effect,Terms.LifeBp);
            Effect.SecondaryDurationMs=Grow(Effect.SecondaryDurationMs,Terms.HoldBp);
            Effect.ExtraDurationMs=Grow(Effect.ExtraDurationMs,Terms.HoldBp);
            break;
        // A ground mark's life is its ground's own (GROUND.*): the row keeps the extra share (RatioBp) its life grows by.
        case ELDDemoEffectOp::GroundMark: Effect.RatioBp+=FMath::Max<int64>(Terms.LifeBp,0); break;
        // The stuns a crash gives (a pushed body or a kicked bag striking a wall or a body).
        case ELDDemoEffectOp::PushCrash:
            Effect.DurationMs=Grow(Effect.DurationMs,Terms.HoldBp);
            Effect.SecondaryDurationMs=Grow(Effect.SecondaryDurationMs,Terms.HoldBp);
            break;
        case ELDDemoEffectOp::Stun: case ELDDemoEffectOp::Slow: case ELDDemoEffectOp::ZoneSlow:
            Effect.DurationMs=Grow(Effect.DurationMs,Terms.HoldBp);
            break;
        case ELDDemoEffectOp::Knockback: GrowCm(Effect.DistanceCm,Terms.PushBp); break;
        case ELDDemoEffectOp::Shield: case ELDDemoEffectOp::Heal:
            for (int64* Amount : {&Effect.BaseP2,&Effect.ADRatioBp,&Effect.APRatioBp,&Effect.MaxHPRatioBp,&Effect.ResistRatioBp})
            { *Amount=Grow(*Amount,Terms.RestoreBp); }
            break;
        case ELDDemoEffectOp::SelfBuff:
            for (FLDDemoStatBonus& Stat : Effect.Stats)
            {
                Stat.Amount=Grow(Stat.Amount,Terms.BuffBp);
                GrowCm(Stat.Cm,Terms.BuffBp);
            }
            for (FLDDemoStatPackage& Package : Effect.ByStat)
            {
                Package.ReceiveBp=Grow(Package.ReceiveBp,Terms.BuffBp);
                for (FLDDemoStatBonus& Stat : Package.Stats)
                {
                    Stat.Amount=Grow(Stat.Amount,Terms.BuffBp);
                    GrowCm(Stat.Cm,Terms.BuffBp);
                }
            }
            break;
        default: break;
        }
        // A control another delivery carries (a wall stun, a centre stun, a last-charge stun) holds longer too.
        if (int64* Composed=Effect.ComposedControlMs()) { *Composed=Grow(*Composed,Terms.HoldBp); }
    }
    // The pull turns the knockback, so it travels the longer distance too.
    if (PullTerms.IsSet()) { GrowCm(PullTerms->DistanceCm,Terms.PushBp); }
}

void LDSkillCraft::StretchSelfMoves(FLDDemoAbilityValues& Values, int64 FartherBp, int64 FasterBp)
{
    // The moves are the effects that carry Reach.
    LDQuantity::ForEachEffect(ELDQty::Reach,Values,[FartherBp,FasterBp](FLDDemoEffectDefinition& Effect, FLDDemoRational& Cm)
    {
        if (FartherBp>0 && Cm.Numerator>0 && Cm.Denominator>0)
        {
            Cm.Numerator*=10000+FartherBp;
            Cm.Denominator*=10000;
            if (Effect.DurationMs>0)
            { Effect.DurationMs=Effect.DurationMs/10000*(10000+FartherBp)+Effect.DurationMs%10000*(10000+FartherBp)/10000; }
        }
        if (FasterBp>0 && Effect.DurationMs>0) { Effect.DurationMs=FMath::Max<int64>(1,Effect.DurationMs*10000/(10000+FasterBp)); }
    });
}

int64 LDSkillCraft::ShareP2(int64 AmountP2, int64 Bp)
{
    return AmountP2<=0 || Bp<=0 ? 0 : AmountP2/10000*Bp+AmountP2%10000*Bp/10000;
}

int64 LDSkillCraft::PercentHealthP2(int64 MaxHpP2, int64 HpP2, int64 MaxHPBp, int64 HPBp, bool bContender, int64 CapP2)
{
    const int64 Amount=ShareP2(MaxHpP2,MaxHPBp)+ShareP2(HpP2,HPBp);
    return bContender ? Amount : FMath::Min(Amount,FMath::Max<int64>(CapP2,0));
}

int64 LDSkillCraft::ScaleStatP2(const FLDProjectedAttributes& Final, ELDSkillScaleStat Stat)
{
    switch (Stat)
    {
    case ELDSkillScaleStat::MaxHP: return FMath::Max<int64>(Final.MaxHPP2,0);
    case ELDSkillScaleStat::Resist: return FMath::Max<int64>(Final.ResistP2,0);
    case ELDSkillScaleStat::MoveSpeed:
    {
        const FLDDemoRational& Speed=Final.MoveSpeedCmPerSec;
        return Speed.Denominator>0 && Speed.Numerator>0 && Speed.Numerator<=MAX_int64/100 ? Speed.Numerator*100/Speed.Denominator : 0;
    }
    case ELDSkillScaleStat::AD: return FMath::Max<int64>(Final.ADP2,0);
    case ELDSkillScaleStat::AP: return FMath::Max<int64>(Final.APP2,0);
    // 1% (100 bp) is one point, 100 in points x 100.
    case ELDSkillScaleStat::CritChance: return FMath::Max<int64>(Final.CritChanceBp,0);
    case ELDSkillScaleStat::CooldownHaste: return FMath::Max<int64>(Final.CooldownHasteP2,0);
    // 0.01 attacks per second is one point.
    case ELDSkillScaleStat::AttackSpeed:
    {
        const FLDDemoRational& Rate=Final.AttackSpeed;
        return Rate.Denominator>0 && Rate.Numerator>0 && Rate.Numerator<=MAX_int64/10000 ? Rate.Numerator*10000/Rate.Denominator : 0;
    }
    default: return 0;
    }
}

int64 LDSkillCraft::ScaleDeltaBp(int64 StatP2, int64 RatioBp)
{
    if (StatP2<=0 || RatioBp<=0) { return 0; }
    const int64 Points=StatP2/100;
    return Points>10000/RatioBp ? 10000 : FMath::Min<int64>(Points*RatioBp,10000);
}

int64 LDSkillCraft::RefundRoom(int64 CapP2, int64 RefundedP2, int64 AmountP2)
{
    return FMath::Clamp<int64>(FMath::Min(AmountP2,CapP2-RefundedP2),0,MAX_int64);
}

const FLDDemoRecipeDefinition* LDSkillCraft::MatchRecipe(TConstArrayView<FLDDemoRecipeDefinition> Recipes,
    ELDDemoTargetMode Delivery, TConstArrayView<FName> Installed, TConstArrayView<ELDDemoElement> Elements)
{
    const FLDDemoRecipeDefinition* Best=nullptr;
    int32 BestCopies=0;
    for (const FLDDemoRecipeDefinition& Recipe : Recipes)
    {
        if (!Recipe.bAnyDelivery && Recipe.Delivery!=Delivery) { continue; }
        int32 Copies=0;
        bool bHeld=true;
        for (const FLDDemoRecipeCard& Card : Recipe.Cards)
        {
            int32 Held=0;
            for (int32 Index=0; Index<Installed.Num(); ++Index)
            {
                const ELDDemoElement Chosen=Elements.IsValidIndex(Index) ? Elements[Index] : ELDDemoElement::None;
                Held+=Installed[Index]==Card.Card && (Card.Element==ELDDemoElement::None || Card.Element==Chosen) ? 1 : 0;
            }
            bHeld&=Held>=Card.Copies;
            Copies+=Card.Copies;
        }
        if (!bHeld) { continue; }
        // Strictly more specific only: an equal row later in the table never takes over.
        if (!Best || Copies>BestCopies || (Copies==BestCopies && Best->bAnyDelivery && !Recipe.bAnyDelivery))
        {
            Best=&Recipe;
            BestCopies=Copies;
        }
    }
    return Best;
}

bool LDSkillCraft::Castable(const FLDDemoAbilityValues& Blank, TConstArrayView<const FLDDemoCardDefinition*> Cards,
    int64 MaxMomentumP2, int64& OutCostP2, int64 CostShareBp)
{
    using namespace LDSkillCraftDetail;
    OutCostP2=Blank.MomentumCostP2;
    if (OutCostP2<0) { return false; }
    int64 HPCostBp=0, BoundHPBp=0;
    for (const FLDDemoCardDefinition* Card : Cards)
    {
        if (!Card) { return false; }
        for (const FLDDemoEffectDefinition& Effect : Card->Effects)
        {
            switch (Effect.GetOp())
            {
            case ELDDemoEffectOp::CraftCost:
                // The bound health of every copy stays below the caster's whole health (AddCopy refuses the rest).
                if (Card->Form!=ELDCardForm::Build || !AddInto(OutCostP2,Effect.BaseP2) || !AddInto(BoundHPBp,Effect.RatioBp)
                    || BoundHPBp>=10000) { return false; }
                break;
            case ELDDemoEffectOp::HpCost:
                if (!AddInto(HPCostBp,Effect.RatioBp)) { return false; }
                break;
            default:
                break;
            }
        }
    }
    // A 非攻击 slot pays its share of the bound cost (ApplyNonAttack).
    if (CostShareBp!=10000) { OutCostP2=ScaleCost(OutCostP2,CostShareBp); }
    // K12: the release pays MaxHp x HPCostBp x cost / 100 / 10000 health and is refused unless the body keeps some.
    if (HPCostBp>0)
    {
        if (OutCostP2>0 && HPCostBp>MAX_int64/OutCostP2) { return false; }
        return HPCostBp*OutCostP2/100<10000;
    }
    return OutCostP2<=MaxMomentumP2;
}

bool LDSkillCraft::Composes(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Blank, TConstArrayView<const FLDDemoCardDefinition*> Cards)
{
    FLDDemoAbilityValues Values=Blank;
    int64 WindupMs=0;
    FString Error;
    for (const FLDDemoCardDefinition* Card : Cards)
    {
        if (!Card) { return false; }
        if (Card->Form==ELDCardForm::Build && !AddCopy(Mode,Card->Effects,Values,WindupMs,Error,Card->NativeId)) { return false; }
    }
    return true;
}

bool LDSkillCraft::IsZoneOp(ELDDemoEffectOp Op)
{
    return Op==ELDDemoEffectOp::Zone || Op==ELDDemoEffectOp::ZoneDamage || Op==ELDDemoEffectOp::ZoneSlow
        || Op==ELDDemoEffectOp::ZoneBurn || Op==ELDDemoEffectOp::ZoneWet;
}

bool LDSkillCraft::AddCopy(ELDDemoTargetMode Mode, TConstArrayView<FLDDemoEffectDefinition> Effects, FLDDemoAbilityValues& Values,
    int64& WindupMs, FString& Error, uint16 Layer)
{
    using namespace LDSkillCraftDetail;
    // Every payload of the copy must be deliverable before any of it is folded in: a refused card leaves the skill alone. A
    // modifier term the delivery has no use for stays inert (Fits, rule A), but a copy none of whose effects acts is refused.
    bool bActs=false;
    for (const FLDDemoEffectDefinition& Effect : Effects) { bActs|=EffectActs(Mode,Effect); }
    if (!bActs)
    {
        Error=FString::Printf(TEXT("A build card does nothing on its host's delivery %d."),int32(Mode));
        return false;
    }
    for (const FLDDemoEffectDefinition& Effect : Effects)
    {
        if (IsPayloadOp(Effect.GetOp()) && !DeliversEffect(Mode,Effect))
        {
            Error=FString::Printf(TEXT("A build card carries effect %d its host's delivery %d cannot deliver."),int32(Effect.GetOp()),int32(Mode));
            return false;
        }
    }
    for (const FLDDemoEffectDefinition& Effect : Effects)
    {
        const ELDDemoEffectOp Op=Effect.GetOp();
        if (Op==ELDDemoEffectOp::CraftCost)
        {
            if (!AddInto(Values.MomentumCostP2,Effect.BaseP2) || !AddInto(Values.CooldownMs,Effect.AmountMs)
                || !AddInto(WindupMs,Effect.DelayMs))
            {
                Error=TEXT("A build card's cost overflows its host.");
                return false;
            }
            // The health and self slow it binds are paid at release (ReleaseAbility reads the host's one craft_cost row).
            if (Effect.RatioBp>0 || Effect.SecondaryRatioBp>0 || Effect.MultiplierBp>0)
            {
                bool bBound=false;
                FLDDemoEffectDefinition& Bound=FindOrAdd(Values,Op,bBound);
                Bound.SecondaryRatioBp=FMath::Max(Bound.SecondaryRatioBp,Effect.SecondaryRatioBp);
                // Self vulnerability: the strongest share, durations add.
                Bound.MultiplierBp=FMath::Max(Bound.MultiplierBp,Effect.MultiplierBp);
                if (!AddInto(Bound.RatioBp,Effect.RatioBp) || !AddInto(Bound.SecondaryDurationMs,Effect.SecondaryDurationMs)
                    || !AddInto(Bound.ExtraDurationMs,Effect.ExtraDurationMs)
                    || Bound.RatioBp>=10000)
                {
                    Error=TEXT("A build card's health cost reaches its host's whole health.");
                    return false;
                }
            }
            continue;
        }
        // Workshop modifiers (reshape, hp_cost, skill_lifesteal ...) are read from the installed cards by
        // their own handlers.
        if (!IsPayloadOp(Op)) { continue; }
        if (Op==ELDDemoEffectOp::Damage)
        {
            // One damage package: the face's and every card's damage add into one row and resolve as one hit.
            bool bDamageAdded=false;
            if (!AddPackage(FindOrAdd(Values,Op,bDamageAdded),Effect))
            {
                Error=TEXT("A build card's damage overflows its host.");
                return false;
            }
            continue;
        }
        if (Op==ELDDemoEffectOp::GroundMark)
        {
            // One row per chosen element: copies holding the same element add that ground's life once each (Count).
            if (FLDDemoEffectDefinition* Same=Values.Effects.FindByPredicate([&Effect](const FLDDemoEffectDefinition& Row)
                { return Row.GetOp()==ELDDemoEffectOp::GroundMark && Row.Element==Effect.Element; }))
            {
                if (!AddCount(Same->Count,1))
                {
                    Error=TEXT("A build card's ground overflows its host.");
                    return false;
                }
            }
            else
            {
                FLDDemoEffectDefinition& Row=Values.Effects.Add_GetRef(Effect);
                Row.Count=1;
            }
            continue;
        }
        bool bAdded=false;
        // A zone row joins its own card's ground layer.
        const bool bZone=IsZoneOp(Op);
        FLDDemoEffectDefinition* Layered=bZone ? Values.Effects.FindByPredicate([Op,Layer](const FLDDemoEffectDefinition& Row)
        { return Row.GetOp()==Op && Row.Layer==Layer; }) : nullptr;
        if (bZone && !Layered)
        {
            Layered=&Values.Effects.AddDefaulted_GetRef();
            Layered->Opcode=static_cast<uint16>(Op);
            Layered->Layer=Layer;
            bAdded=true;
        }
        FLDDemoEffectDefinition& Into=bZone ? *Layered : FindOrAdd(Values,Op,bAdded);
        bool bFits=true;
        switch (Op)
        {
        case ELDDemoEffectOp::ZoneDamage:
            bFits=AddPackage(Into,Effect);
            break;
        case ELDDemoEffectOp::Shield:
            bFits=AddPackage(Into,Effect);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::Heal:
            bFits=AddPackage(Into,Effect);
            break;
        case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::Breach: case ELDDemoEffectOp::ZoneBurn:
            bFits=AddCount(Into.Count,Effect.Count);
            // Every build card's burn zone beats at the one build-card zone interval (content validation).
            if (Op==ELDDemoEffectOp::ZoneBurn)
            {
                if (bAdded) { Into.IntervalMs=Effect.IntervalMs; }
                else if (Into.IntervalMs!=Effect.IntervalMs) { bFits=false; }
            }
            break;
        case ELDDemoEffectOp::Slow:
            Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
            bFits=AddInto(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::Stun:
            bFits=AddInto(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::Knockback:
            bFits=AddCm(Into.DistanceCm,Effect.DistanceCm);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            Into.ExtraDurationMs=FMath::Max(Into.ExtraDurationMs,Effect.ExtraDurationMs);
            break;
        case ELDDemoEffectOp::Pull:
            bFits=AddCm(Into.DistanceCm,Effect.DistanceCm) && MaxCm(Into.RadiusCm,Effect.RadiusCm);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            Into.bCenterOnly=Into.bCenterOnly || Effect.bCenterOnly;
            break;
        case ELDDemoEffectOp::DashBack:
            bFits=AddCm(Into.DistanceCm,Effect.DistanceCm);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            Into.bAsDash=Into.bAsDash || Effect.bAsDash;
            break;
        case ELDDemoEffectOp::Dash:
            bFits=AddCm(Into.DistanceCm,Effect.DistanceCm);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            // A backward dash card turns the skill's dash backward.
            Into.bReverse=Into.bReverse || Effect.bReverse;
            break;
        case ELDDemoEffectOp::SelfBuff:
        {
            // The strongest cut; timed stats add per stat. Pure-cut copies add their durations (SecondaryDurationMs), copies with
            // stats hold the longest (ExtraDurationMs); the buff lasts the longer of the two, whatever the install order.
            Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
            for (const FLDDemoStatBonus& Stat : Effect.Stats)
            {
                FLDDemoStatBonus* Held=Into.Stats.FindByPredicate([&Stat](const FLDDemoStatBonus& Row) { return Row.Stat==Stat.Stat; });
                if (!Held) { Into.Stats.Add(Stat); }
                else if (!AddInto(Held->Amount,Stat.Amount) || (Stat.Cm.Denominator>0 && !AddCm(Held->Cm,Stat.Cm))) { bFits=false; }
            }
            // Per-stat packages add per stat and per bonus (上头 twice is the same choice, twice as strong).
            if (Into.ByStat.IsEmpty()) { Into.ByStat=Effect.ByStat; }
            else if (!Effect.ByStat.IsEmpty())
            {
                for (int32 Index=0;Index<Into.ByStat.Num() && Index<Effect.ByStat.Num();++Index)
                {
                    FLDDemoStatPackage& Held=Into.ByStat[Index];
                    bFits=bFits && AddInto(Held.ReceiveBp,Effect.ByStat[Index].ReceiveBp);
                    for (const FLDDemoStatBonus& Stat : Effect.ByStat[Index].Stats)
                    {
                        FLDDemoStatBonus* Same=Held.Stats.FindByPredicate([&Stat](const FLDDemoStatBonus& Row) { return Row.Stat==Stat.Stat; });
                        if (!Same) { Held.Stats.Add(Stat); }
                        else if (!AddInto(Same->Amount,Stat.Amount) || (Stat.Cm.Denominator>0 && !AddCm(Same->Cm,Stat.Cm))) { bFits=false; }
                    }
                }
            }
            if (Effect.Stats.IsEmpty() && Effect.ByStat.IsEmpty()) { bFits=bFits && AddInto(Into.SecondaryDurationMs,Effect.DurationMs); }
            else { Into.ExtraDurationMs=FMath::Max(Into.ExtraDurationMs,Effect.DurationMs); }
            Into.DurationMs=FMath::Max(Into.SecondaryDurationMs,Into.ExtraDurationMs);
            break;
        }
        case ELDDemoEffectOp::HpDamage:
            bFits=AddInto(Into.MaxHPRatioBp,Effect.MaxHPRatioBp) && AddInto(Into.RatioBp,Effect.RatioBp)
                && AddInto(Into.LimitP2,Effect.LimitP2);
            break;
        case ELDDemoEffectOp::ChainBounce:
            bFits=AddCount(Into.Count,Effect.Count) && MaxCm(Into.RadiusCm,Effect.RadiusCm);
            Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
            Into.IntervalMs=bAdded ? Effect.IntervalMs : FMath::Min(Into.IntervalMs,Effect.IntervalMs);
            break;
        case ELDDemoEffectOp::ProjectilePierce:
            bFits=AddCount(Into.Count,Effect.Count);
            Into.MultiplierBp=FMath::Max(Into.MultiplierBp,Effect.MultiplierBp);
            break;
        case ELDDemoEffectOp::MomentumGain:
            bFits=AddInto(Into.BaseP2,Effect.BaseP2);
            break;
        case ELDDemoEffectOp::MomentumSteal:
            bFits=AddInto(Into.BaseP2,Effect.BaseP2);
            Into.MultiplierBp=FMath::Max(Into.MultiplierBp,Effect.MultiplierBp);
            break;
        case ELDDemoEffectOp::Rot:
            Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::Zone:
            // One zone per release: the largest radius, the pulses of every copy back to back at the one interval.
            bFits=MaxCm(Into.RadiusCm,Effect.RadiusCm) && AddInto(Into.DurationMs,Effect.DurationMs) && AddCount(Into.Count,Effect.Count);
            Into.DelayMs=FMath::Max(Into.DelayMs,Effect.DelayMs);
            if (bAdded) { Into.IntervalMs=Effect.IntervalMs; }
            else if (Into.IntervalMs!=Effect.IntervalMs) { bFits=false; }
            break;
        case ELDDemoEffectOp::ZoneSlow:
            Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            Into.IntervalMs=bAdded ? Effect.IntervalMs : FMath::Min(Into.IntervalMs,Effect.IntervalMs);
            break;
        case ELDDemoEffectOp::Bag:
            bFits=AddInto(Into.DurationMs,Effect.DurationMs) && AddInto(Into.BaseP2,Effect.BaseP2) && AddInto(Into.LimitP2,Effect.LimitP2)
                && MaxCm(Into.RadiusCm,Effect.RadiusCm) && MaxCm(Into.DistanceCm,Effect.DistanceCm)
                && MaxCm(Into.ExtraDistanceCm,Effect.ExtraDistanceCm);
            Into.Count=FMath::Max(Into.Count,Effect.Count);
            Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
            break;
        case ELDDemoEffectOp::ContactTrap:
            // Every copy is a mine of its own (Count), each with one copy's life.
            bFits=MaxCm(Into.RadiusCm,Effect.RadiusCm) && MaxCm(Into.DistanceCm,Effect.DistanceCm)
                && AddCount(Into.Count,FMath::Max(Effect.Count,1));
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            Into.DelayMs=FMath::Max(Into.DelayMs,Effect.DelayMs);
            Into.SecondaryRatioBp=FMath::Max(Into.SecondaryRatioBp,Effect.SecondaryRatioBp);
            break;
        case ELDDemoEffectOp::Flight:
        {
            // Shape factors multiply (an unset factor is x1).
            const auto Mul=[bAdded](int64& Held, int64 Bp)
            {
                const int64 From=bAdded || Held<=0 ? 10000 : Held;
                Held=Bp<=0 ? From : From*Bp/10000;
            };
            Mul(Into.MultiplierBp,Effect.MultiplierBp);
            Mul(Into.RatioBp,Effect.RatioBp);
            Mul(Into.SecondaryRatioBp,Effect.SecondaryRatioBp);
            bFits=Into.MultiplierBp>0 && Into.RatioBp>0 && Into.SecondaryRatioBp>0;
            break;
        }
        case ELDDemoEffectOp::WallBounce:
            bFits=AddCount(Into.Count,Effect.Count);
            break;
        case ELDDemoEffectOp::ControlGuard:
            // The strongest guard; windows add; counts add (a guard without a count holds for the whole window).
            Into.RatioBp=bAdded ? Effect.RatioBp : FMath::Min(Into.RatioBp,Effect.RatioBp);
            Into.Count=bAdded ? Effect.Count : (Into.Count==0 || Effect.Count==0 ? 0 : Into.Count+Effect.Count);
            bFits=AddInto(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::AllIn:
            Into.MultiplierBp=FMath::Max(Into.MultiplierBp,Effect.MultiplierBp);
            break;
        case ELDDemoEffectOp::SlideOn:
            bFits=AddCm(Into.DistanceCm,Effect.DistanceCm);
            break;
        case ELDDemoEffectOp::LockBreak:
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::ImpactMagic:
        case ELDDemoEffectOp::TallyDouble: case ELDDemoEffectOp::PushCrash: case ELDDemoEffectOp::PushTransfer:
        case ELDDemoEffectOp::PushRebound: case ELDDemoEffectOp::Tether: case ELDDemoEffectOp::ProjectileFan:
        case ELDDemoEffectOp::Tape:
        case ELDDemoEffectOp::Demolish: case ELDDemoEffectOp::EscortBag: case ELDDemoEffectOp::Leap:
        case ELDDemoEffectOp::Flop: case ELDDemoEffectOp::LowHpAmp:
        case ELDDemoEffectOp::Charge:
        case ELDDemoEffectOp::ShieldStore: case ELDDemoEffectOp::ZoneAttach: case ELDDemoEffectOp::CreationBurst:
        case ELDDemoEffectOp::ShareYield:
        case ELDDemoEffectOp::LinkLine: case ELDDemoEffectOp::Tab: case ELDDemoEffectOp::BlinkBack:
            // The first copy is the card's own row; further copies merge by the op's stacking rule.
            if (bAdded)
            {
                const uint16 KeptLayer=Into.Layer;
                Into=Effect;
                Into.Layer=KeptLayer;
                break;
            }
            switch (Op)
            {
            case ELDDemoEffectOp::TallyDouble:
                // Each further copy lowers the threshold by one, at least three.
                Into.Count=FMath::Max(3,Into.Count-1);
                break;
            case ELDDemoEffectOp::PushCrash:
                Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
                Into.SecondaryDurationMs=FMath::Max(Into.SecondaryDurationMs,Effect.SecondaryDurationMs);
                bFits=AddInto(Into.BaseP2,Effect.BaseP2) && AddInto(Into.ADRatioBp,Effect.ADRatioBp);
                break;
            case ELDDemoEffectOp::PushTransfer:
                Into.RatioBp=FMath::Min<int64>(10000,Into.RatioBp+Effect.RatioBp);
                break;
            case ELDDemoEffectOp::PushRebound:
                Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
                bFits=AddCount(Into.Count,Effect.Count);
                break;
            case ELDDemoEffectOp::ProjectileFan:
                // Every further copy adds its extra flights.
                bFits=AddCount(Into.Count,Effect.BasicCount);
                break;
            case ELDDemoEffectOp::Tape:
                // Copies lengthen the tape.
                bFits=AddCm(Into.DistanceCm,Effect.DistanceCm);
                break;
            case ELDDemoEffectOp::Demolish:
                // Demolition is a binary route; another copy does not change it.
                bFits=true;
                break;
            case ELDDemoEffectOp::EscortBag:
                // Every copy adds its own bag (the second in front of the caster) and its time to all of them.
                Into.Count=FMath::Max(Into.Count,1);
                bFits=AddCount(Into.Count,1) && AddInto(Into.DurationMs,Effect.DurationMs);
                break;
            case ELDDemoEffectOp::Flop:
                bFits=AddInto(Into.DurationMs,Effect.DurationMs);
                break;
            case ELDDemoEffectOp::LowHpAmp:
                bFits=AddInto(Into.RatioBp,Effect.RatioBp);
                break;
            case ELDDemoEffectOp::ImpactMagic:
                bFits=AddInto(Into.APRatioBp,Effect.APRatioBp);
                break;
            case ELDDemoEffectOp::Leap: case ELDDemoEffectOp::Tether:
                Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
                break;
            case ELDDemoEffectOp::CreationBurst:
                // Copies add their shards.
                bFits=AddCount(Into.Count,Effect.Count);
                break;
            case ELDDemoEffectOp::ShieldStore: case ELDDemoEffectOp::ShareYield:
            case ELDDemoEffectOp::LinkLine: case ELDDemoEffectOp::Tab:
                // Copies add their share (the cap of a stored burst too).
                bFits=AddInto(Into.RatioBp,Effect.RatioBp) && AddInto(Into.MultiplierBp,Effect.MultiplierBp)
                    && AddInto(Into.SecondaryRatioBp,Effect.SecondaryRatioBp);
                if (bFits && Op==ELDDemoEffectOp::ShieldStore)
                {
                    bFits=AddInto(Into.MaxHPRatioBp,Effect.MaxHPRatioBp);
                    Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
                }
                break;
            case ELDDemoEffectOp::BlinkBack:
                bFits=AddInto(Into.DurationMs,Effect.DurationMs);
                break;
            default:
                // dual_damage, zone_attach, charge (its exclusive key keeps it to one copy): present once.
                break;
            }
            break;
        case ELDDemoEffectOp::Bleed:
            // Copies add their damage; the first copy's rhythm.
            bFits=AddInto(Into.BaseP2,Effect.BaseP2) && AddInto(Into.ADRatioBp,Effect.ADRatioBp);
            if (bAdded) { Into.Count=Effect.Count; Into.IntervalMs=Effect.IntervalMs; }
            break;
        case ELDDemoEffectOp::ReflectStance:
            bFits=AddInto(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::DisplaceResist:
            // Windows add.
            bFits=AddInto(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::HomeTurf:
            // Copies add their growth.
            bFits=AddInto(Into.RatioBp,Effect.RatioBp);
            break;
        default:
            // wet, electrify, chill, zone_wet, dispel_slow, cleanse, swap: present once.
            break;
        }
        if (!bFits)
        {
            Error=FString::Printf(TEXT("A build card's effect %d overflows or mismatches its host."),int32(Op));
            return false;
        }
        // A trap or a bag lands beside the throw's own impact, which keeps striking (StartSkillDelivery).
    }
    return true;
}

bool LDSkillCraft::Compose(const FLDAttributeProjection& Projection, FName Active, const FLDCompileContent& Content,
    ELDDemoTargetMode Mode, FLDDemoAbilityValues& Values, int64& WindupMs, FString& Error)
{
    const int64 PerLevelBp=Content.Get().Parameters.SkillGrowthPerLevelBp;
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        if (Term.TargetKind!=ELDCardTargetKind::Skill || Term.Active!=Active) { continue; }
        const FLDDemoCardDefinition* Card=nullptr;
        FString LookupError;
        if (!Content.FindCardByName(Term.CardId,Card,LookupError) || !Card)
        {
            Error=FString::Printf(TEXT("Installed card %s is not in the approved catalog: %s"),*Term.CardId.ToString(),*LookupError);
            return false;
        }
        if (Card->Form!=ELDCardForm::Build) { continue; }
        // Fixed amounts grow with the holder's level like the host's own; ratios, times and costs do not.
        const int64 Factor=LDSkillGrowth::FactorBp(PerLevelBp,Term.Level);
        TArray<FLDDemoEffectDefinition> Grown;
        Grown.Reserve(Card->Effects.Num());
        for (const FLDDemoEffectDefinition& Authored : Card->Effects)
        {
            FLDDemoEffectDefinition& Each=Grown.AddDefaulted_GetRef();
            if (Factor<=0 || !LDSkillGrowth::GrowEffect(Authored,Factor,Each))
            {
                Error=FString::Printf(TEXT("Installed card %s does not grow for level %u."),*Term.CardId.ToString(),uint32(Term.Level));
                return false;
            }
            // ground_mark leaves the element this copy was installed with.
            if (Each.GetOp()==ELDDemoEffectOp::GroundMark) { Each.Element=Term.Element; }
        }
        if (!AddCopy(Mode,Grown,Values,WindupMs,Error,Card->NativeId))
        {
            Error=FString::Printf(TEXT("%s on %s: %s"),*Term.CardId.ToString(),*Active.ToString(),*Error);
            return false;
        }
    }
    if (Projection.NonAttackActives.Contains(Active)) { ApplyNonAttack(Content.Get().Parameters.NonAttack,Values); }
    return true;
}
