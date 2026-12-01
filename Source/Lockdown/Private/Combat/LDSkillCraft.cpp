#include "Combat/LDSkillCraft.h"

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

    // Two packages of different types make a magical one, so the result never depends on which came first.
    void MergeType(FLDDemoEffectDefinition& Into, const FLDDemoEffectDefinition& Effect, bool bAdded)
    {
        if (bAdded) { Into.DamageType=Effect.DamageType; }
        else if (Into.DamageType!=Effect.DamageType) { Into.DamageType=ELDDemoDamageType::Magical; }
    }

    bool AddPackage(FLDDemoEffectDefinition& Into, const FLDDemoEffectDefinition& Effect)
    {
        return AddInto(Into.BaseP2,Effect.BaseP2) && AddInto(Into.ADRatioBp,Effect.ADRatioBp) && AddInto(Into.APRatioBp,Effect.APRatioBp)
            && AddInto(Into.AdaptiveRatioBp,Effect.AdaptiveRatioBp) && AddInto(Into.MaxHPRatioBp,Effect.MaxHPRatioBp)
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

// no_damage (a support card): every damage component and health share of the skill is zeroed (its hits still land
// with their other effects), its momentum is scaled and its cooldown cut.
void LDSkillCraft::ApplySupport(FLDDemoAbilityValues& Values)
{
    // dual_damage: the face's adaptive share is read twice, on AD into the physical component and on AP into the magical one.
    if (Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Row) { return Row.GetOp()==ELDDemoEffectOp::DualDamage; }))
    {
        int64 ShareBp=0;
        const auto Typed=[&Values](ELDDemoDamageType Type, int32 Skip) -> int32
        {
            return Values.Effects.IndexOfByPredicate([&Values, Type, Skip](const FLDDemoEffectDefinition& Row)
                { return &Row!=&Values.Effects[Skip] && Row.GetOp()==ELDDemoEffectOp::Damage && Row.AdaptiveRatioBp==0
                    && Row.DamageType==Type; });
        };
        for (int32 Index=Values.Effects.Num()-1; Index>=0; --Index)
        {
            FLDDemoEffectDefinition& Row=Values.Effects[Index];
            if (Row.GetOp()!=ELDDemoEffectOp::Damage || Row.AdaptiveRatioBp<=0) { continue; }
            ShareBp+=Row.AdaptiveRatioBp;
            Row.AdaptiveRatioBp=0;
            // The emptied adaptive row joins the component of its type, so each type keeps one row whatever the card order.
            const int32 Into=Typed(Row.DamageType,Index);
            if (Into!=INDEX_NONE)
            {
                FLDDemoEffectDefinition& Held=Values.Effects[Into];
                Held.BaseP2+=Row.BaseP2;Held.ADRatioBp+=Row.ADRatioBp;Held.APRatioBp+=Row.APRatioBp;
                Held.MaxHPRatioBp+=Row.MaxHPRatioBp;Held.ResistRatioBp+=Row.ResistRatioBp;
                Values.Effects.RemoveAt(Index);
            }
        }
        const auto Component=[&Values](ELDDemoDamageType Type) -> FLDDemoEffectDefinition&
        {
            if (FLDDemoEffectDefinition* Held=Values.Effects.FindByPredicate([Type](const FLDDemoEffectDefinition& Row)
                { return Row.GetOp()==ELDDemoEffectOp::Damage && Row.AdaptiveRatioBp==0 && Row.DamageType==Type; }))
            { return *Held; }
            FLDDemoEffectDefinition& Added=Values.Effects.AddDefaulted_GetRef();
            Added.Opcode=static_cast<uint16>(ELDDemoEffectOp::Damage);
            Added.DamageType=Type;
            return Added;
        };
        if (ShareBp>0)
        {
            Component(ELDDemoDamageType::Physical).ADRatioBp+=ShareBp;
            Component(ELDDemoDamageType::Magical).APRatioBp+=ShareBp;
        }
    }
    const FLDDemoEffectDefinition* Support=Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Row)
    { return Row.GetOp()==ELDDemoEffectOp::NoDamage; });
    if (!Support) { return; }
    Values.MomentumCostP2=LDSkillCraftDetail::ScaleCost(Values.MomentumCostP2,Support->RatioBp);
    Values.CooldownMs=FMath::Max<int64>(0,Values.CooldownMs-Support->AmountMs);
    for (FLDDemoEffectDefinition& Row : Values.Effects)
    {
        switch (Row.GetOp())
        {
        case ELDDemoEffectOp::Damage: case ELDDemoEffectOp::ZoneDamage: case ELDDemoEffectOp::HpDamage: case ELDDemoEffectOp::Bleed:
            Row.BaseP2=Row.ADRatioBp=Row.APRatioBp=Row.AdaptiveRatioBp=Row.MaxHPRatioBp=Row.ResistRatioBp=0;
            Row.RatioBp=0;
            break;
        default: break;
        }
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
    case ELDDemoEffectOp::ReflectStance: case ELDDemoEffectOp::BagReflect: case ELDDemoEffectOp::DisplaceResist:
    case ELDDemoEffectOp::ZoneSteady: case ELDDemoEffectOp::Bleed: case ELDDemoEffectOp::ControlGuard:
    case ELDDemoEffectOp::AllIn: case ELDDemoEffectOp::SlideOn: case ELDDemoEffectOp::LockBreak:
    case ELDDemoEffectOp::DualDamage: case ELDDemoEffectOp::ImpactMagic: case ELDDemoEffectOp::TallyDouble:
    case ELDDemoEffectOp::PushCrash: case ELDDemoEffectOp::PushTransfer: case ELDDemoEffectOp::PushRebound:
    case ELDDemoEffectOp::Tether: case ELDDemoEffectOp::ProjectileFan: case ELDDemoEffectOp::ZonePush:
    case ELDDemoEffectOp::Tape: case ELDDemoEffectOp::BagSlide: case ELDDemoEffectOp::ZoneFollow:
    case ELDDemoEffectOp::Demolish: case ELDDemoEffectOp::EscortBag: case ELDDemoEffectOp::Leap:
    case ELDDemoEffectOp::Flop: case ELDDemoEffectOp::LowHpAmp: case ELDDemoEffectOp::GroundIce:
    case ELDDemoEffectOp::Charge:
    case ELDDemoEffectOp::ShieldStore: case ELDDemoEffectOp::ZoneAttach: case ELDDemoEffectOp::CreationBurst:
    case ELDDemoEffectOp::ReturnYield: case ELDDemoEffectOp::ShareYield: case ELDDemoEffectOp::HomeYield:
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
//   - a zone stands on the landed ground point, or around the caster's release foot for a self delivery; a unit or a flight
//     has no point to leave it on;
//   - a bag or trap stands on a ground point only.
bool LDSkillCraft::Delivers(ELDDemoTargetMode Mode, ELDDemoEffectOp Op)
{
    if (!IsPayloadOp(Op) || !LDSkillCraftDetail::IsCasterDelivery(Mode)) { return false; }
    switch (Op)
    {
    // A zone stands on the ground point, around a self caster, under a locked target or where a flight stops.
    case ELDDemoEffectOp::Zone: case ELDDemoEffectOp::ZoneDamage: case ELDDemoEffectOp::ZoneSlow: case ELDDemoEffectOp::ZoneBurn:
    case ELDDemoEffectOp::ZoneWet:
        return true;
    // A bag or trap stands on the ground point, at a self caster or where a flight stops; never on a locked body (it would
    // always land).
    case ELDDemoEffectOp::Bag: case ELDDemoEffectOp::ContactTrap:
        return Mode!=ELDDemoTargetMode::Unit;
    // A chain starts from the unit a targeted release strikes or the first body a flight strikes; only a flight has bodies
    // to pass through.
    case ELDDemoEffectOp::ChainBounce:
        return Mode==ELDDemoTargetMode::Unit || Mode==ELDDemoTargetMode::DirectionProjectile;
    // A flight's shape, its return and its wall bounces need a flight.
    case ELDDemoEffectOp::ProjectilePierce: case ELDDemoEffectOp::Flight: case ELDDemoEffectOp::ProjectileReturn:
    case ELDDemoEffectOp::WallBounce:
        return Mode==ELDDemoTargetMode::DirectionProjectile;
    // A reflecting or sliding bag stands where a bag does.
    case ELDDemoEffectOp::BagReflect: case ELDDemoEffectOp::BagSlide:
        return Mode!=ELDDemoTargetMode::Unit;
    // A tether ties the one body a unit or a flight strikes first; a fan splits a flight.
    case ELDDemoEffectOp::Tether:
        return Mode==ELDDemoTargetMode::Unit || Mode==ELDDemoTargetMode::DirectionProjectile;
    case ELDDemoEffectOp::ProjectileFan:
        return Mode==ELDDemoTargetMode::DirectionProjectile;
    // A fan blows from a placed or carried zone; a tape and a leap need the ground point; a following zone needs its caster.
    case ELDDemoEffectOp::ZonePush:
        return Mode==ELDDemoTargetMode::GroundPoint || Mode==ELDDemoTargetMode::Self;
    case ELDDemoEffectOp::Tape: case ELDDemoEffectOp::Leap:
        return Mode==ELDDemoTargetMode::GroundPoint;
    case ELDDemoEffectOp::ZoneFollow:
        return Mode==ELDDemoTargetMode::Self;
    // A returning flight's yields need a flight; a creation's burst and link stand where creations do.
    case ELDDemoEffectOp::ReturnYield:
        return Mode==ELDDemoTargetMode::DirectionProjectile;
    case ELDDemoEffectOp::CreationBurst: case ELDDemoEffectOp::LinkLine:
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
    if (!Delivers(Mode,Effect.GetOp())) { return false; }
    // A pull toward the centre gathers on the ground impact, creation or self area it lands with; a unit hit or a flight
    // has no centre (its anchor would be the caster's release foot).
    if (Effect.GetOp()==ELDDemoEffectOp::Pull && Effect.bCenterOnly)
    {
        return Mode==ELDDemoTargetMode::GroundPoint || Mode==ELDDemoTargetMode::Self;
    }
    return true;
}

bool LDSkillCraft::Fits(ELDDemoTargetMode Mode, const FLDDemoCardDefinition& Card)
{
    if (Card.Form!=ELDCardForm::Build) { return false; }
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        if (IsPayloadOp(Effect.GetOp()) && !DeliversEffect(Mode,Effect)) { return false; }
        if (Effect.GetOp()==ELDDemoEffectOp::Reshape && !ReshapeActs(Mode,Effect)) { return false; }
        // A build card's delivery_amp shapes only its own host, so it must name that delivery (or any).
        if (Effect.GetOp()==ELDDemoEffectOp::DeliveryAmp && (Effect.DeliveryMask & (1u << uint8(Mode)))==0) { return false; }
    }
    return true;
}

bool LDSkillCraft::PicksSkill(const FLDDemoCardDefinition& Card)
{
    return Card.Form==ELDCardForm::Body && Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
    { return Effect.GetOp()==ELDDemoEffectOp::ComboCast; });
}

// What CompileCardActive and the far bonus (AppendDamageFactors) do with a reshape on each delivery: the area grows a
// flight's radius, a ground impact or a self area, never a unit hit; the cast range grows a unit's or a flight's reach; the
// far bonus needs a direct hit away from the caster, which a self area centred on the caster is not; the control time grows
// any control the host's cards give it.
bool LDSkillCraft::ReshapeActs(ELDDemoTargetMode Mode, const FLDDemoEffectDefinition& Effect)
{
    if (Effect.GetOp()!=ELDDemoEffectOp::Reshape || !LDSkillCraftDetail::IsCasterDelivery(Mode)) { return false; }
    const bool bArea=Effect.MultiplierBp>10000 && Mode!=ELDDemoTargetMode::Unit;
    const bool bRange=Effect.RatioBp>0 && (Mode==ELDDemoTargetMode::Unit || Mode==ELDDemoTargetMode::DirectionProjectile);
    const bool bFar=Effect.SecondaryRatioBp>0 && Mode!=ELDDemoTargetMode::Self;
    return bArea || bRange || bFar || Effect.CostRatioBp>0;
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
        case ELDDemoEffectOp::Zone: Out|=Bit(ELDSkillClause::Zone)|Bit(ELDSkillClause::Anchor); break;
        case ELDDemoEffectOp::Bag: Out|=Bit(ELDSkillClause::Bag)|Bit(ELDSkillClause::Creation)|Bit(ELDSkillClause::Anchor); break;
        case ELDDemoEffectOp::ContactTrap:
            Out|=Bit(ELDSkillClause::Trap)|Bit(ELDSkillClause::Creation)|Bit(ELDSkillClause::Anchor); break;
        case ELDDemoEffectOp::Shield: Out|=Bit(ELDSkillClause::Shield)|Bit(ELDSkillClause::SelfGain); break;
        case ELDDemoEffectOp::Heal: case ELDDemoEffectOp::SelfBuff: Out|=Bit(ELDSkillClause::SelfGain); break;
        case ELDDemoEffectOp::Dash: case ELDDemoEffectOp::DashBack: Out|=Bit(ELDSkillClause::SelfMove); break;
        default: break;
        }
    }
    return Out;
}

uint16 LDSkillCraft::Provided(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Blank,
    TConstArrayView<const FLDDemoCardDefinition*> Cards)
{
    uint16 Out=Clauses(Mode,Blank.Effects);
    bool bSupport=false;
    for (const FLDDemoCardDefinition* Card : Cards)
    {
        if (!Card) { continue; }
        Out|=Clauses(Mode,Card->Effects);
        bSupport=bSupport || Card->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp()==ELDDemoEffectOp::NoDamage; });
    }
    // A support skill (no_damage) deals no damage: a card requiring damage cannot share it.
    if (bSupport) { Out&=~uint16(1u<<uint8(ELDSkillClause::Damage)); }
    return Out;
}

bool LDSkillCraft::Legal(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Blank,
    TConstArrayView<const FLDDemoCardDefinition*> Cards, int32& OutCard)
{
    OutCard=INDEX_NONE;
    const uint16 Provided=LDSkillCraft::Provided(Mode,Blank,Cards);
    TSet<FName> Keys;
    for (int32 Index=0; Index<Cards.Num(); ++Index)
    {
        const FLDDemoCardDefinition* Card=Cards[Index];
        if (!Card) { OutCard=Index; continue; }
        bool bDuplicate=false;
        if (!Card->ExclusiveKey.IsNone()) { Keys.Add(Card->ExclusiveKey,&bDuplicate); }
        if (bDuplicate || (Card->RequiresMask & ~Provided)!=0) { OutCard=Index; }
    }
    return OutCard==INDEX_NONE;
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
    if (Effect.GetOp()!=ELDDemoEffectOp::EffectAmp) { return false; }
    Terms.PushBp+=Effect.RatioBp;
    Terms.HoldBp+=Effect.SecondaryRatioBp;
    Terms.RestoreBp+=Effect.MultiplierBp;
    Terms.ZoneBp+=Effect.CostRatioBp;
    return true;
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
    if (Target.Mode==ELDDemoTargetMode::Unit || Target.Mode==ELDDemoTargetMode::DirectionProjectile
        || Target.Mode==ELDDemoTargetMode::GroundPoint)
    { GrowCm(Target.RangeCm,Terms.ReachBp); }
    if (Target.Mode==ELDDemoTargetMode::DirectionProjectile) { GrowCm(Target.ProjectileSpeedCmPerSec,Terms.FlightBp); }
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
        case ELDDemoEffectOp::Bag: case ELDDemoEffectOp::ContactTrap: Lengthen(Effect,Terms.LifeBp); break;
        case ELDDemoEffectOp::Knockback: GrowCm(Effect.DistanceCm,Terms.PushBp); break;
        case ELDDemoEffectOp::Stun: case ELDDemoEffectOp::Slow: case ELDDemoEffectOp::ZoneSlow:
            Effect.DurationMs=Grow(Effect.DurationMs,Terms.HoldBp);
            break;
        case ELDDemoEffectOp::Shield: case ELDDemoEffectOp::Heal:
            for (int64* Amount : {&Effect.BaseP2,&Effect.ADRatioBp,&Effect.APRatioBp,&Effect.MaxHPRatioBp,&Effect.ResistRatioBp})
            { *Amount=Grow(*Amount,Terms.RestoreBp); }
            break;
        default: break;
        }
    }
    // The pull turns the knockback, so it travels the longer distance too.
    if (PullTerms.IsSet()) { GrowCm(PullTerms->DistanceCm,Terms.PushBp); }
}

void LDSkillCraft::SplitShortfall(int64 CostP2, int64 BarP2, int64 HPBpPerMomentum, int64 MaxHpP2, int64& OutMomentumP2,
    int64& OutHealthP2)
{
    const int64 Cost=FMath::Max<int64>(CostP2,0);
    OutMomentumP2=FMath::Clamp<int64>(BarP2,0,Cost);
    const int64 Short=Cost-OutMomentumP2;
    const int64 Rate=FMath::Max<int64>(HPBpPerMomentum,0), MaxHp=FMath::Max<int64>(MaxHpP2,0);
    // The hp_cost formula (LDCombatActions ReleaseAbility) on the shortfall.
    OutHealthP2=Short>0 ? MaxHp/10000*Rate*Short/100+MaxHp%10000*Rate/10000*Short/100 : 0;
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
    case ELDSkillScaleStat::Armor: return FMath::Max<int64>(Final.ArmorP2,0);
    case ELDSkillScaleStat::MagicResist: return FMath::Max<int64>(Final.MagicResistP2,0);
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
    ELDDemoTargetMode Delivery, TConstArrayView<FName> Installed)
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
            for (const FName& Id : Installed) { Held+=Id==Card.Card ? 1 : 0; }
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
    int64 MaxMomentumP2, int64& OutCostP2)
{
    using namespace LDSkillCraftDetail;
    OutCostP2=Blank.MomentumCostP2;
    if (OutCostP2<0) { return false; }
    // cooldown_cost: per card id the copies add their deltas, then the ids multiply (LDCombatCards CardMultiplierBp).
    TMap<FString,int64> CostDeltas;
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
            case ELDDemoEffectOp::CooldownCost:
                CostDeltas.FindOrAdd(Card->Id)+=Effect.CostRatioBp-10000;
                break;
            case ELDDemoEffectOp::HpCost:
                if (!AddInto(HPCostBp,Effect.RatioBp)) { return false; }
                break;
            default:
                break;
            }
        }
    }
    // no_damage: the cost share of the support card (the lowest when copies differ).
    int64 SupportBp=10000;
    for (const FLDDemoCardDefinition* Card : Cards)
    {
        for (const FLDDemoEffectDefinition& Effect : Card->Effects)
        { if (Effect.GetOp()==ELDDemoEffectOp::NoDamage) { SupportBp=FMath::Min(SupportBp,Effect.RatioBp); } }
    }
    if (SupportBp<10000) { OutCostP2=ScaleCost(OutCostP2,SupportBp); }
    if (!CostDeltas.IsEmpty())
    {
        int64 CostBp=10000;
        for (const TPair<FString,int64>& Pair : CostDeltas)
        {
            const int64 Factor=FMath::Max<int64>(10000+Pair.Value,0);
            if (Factor>0 && CostBp>MAX_int64/Factor) { return false; }
            CostBp=CostBp*Factor/10000;
        }
        const int64 Cost=OutCostP2;
        if (CostBp>0 && Cost/10000>MAX_int64/CostBp) { return false; }
        OutCostP2=Cost/10000*CostBp+(Cost%10000*CostBp+9999)/10000;
    }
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
        || Op==ELDDemoEffectOp::ZoneBurn || Op==ELDDemoEffectOp::ZoneWet || Op==ELDDemoEffectOp::ZonePush;
}

bool LDSkillCraft::AddCopy(ELDDemoTargetMode Mode, TConstArrayView<FLDDemoEffectDefinition> Effects, FLDDemoAbilityValues& Values,
    int64& WindupMs, FString& Error, uint16 Layer)
{
    using namespace LDSkillCraftDetail;
    // Every payload of the copy must be deliverable before any of it is folded in: a refused card leaves the skill alone.
    for (const FLDDemoEffectDefinition& Effect : Effects)
    {
        // The same rule as Fits: a payload the delivery carries, a reshape that acts on it, a delivery_amp naming it.
        if ((IsPayloadOp(Effect.GetOp()) && !DeliversEffect(Mode,Effect))
            || (Effect.GetOp()==ELDDemoEffectOp::Reshape && !ReshapeActs(Mode,Effect))
            || (Effect.GetOp()==ELDDemoEffectOp::DeliveryAmp && (Effect.DeliveryMask & (1u << uint8(Mode)))==0))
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
        if (Op==ELDDemoEffectOp::NoDamage)
        {
            // A support card (one per skill): the lowest cost share, the cuts add; Compose applies it after every card.
            bool bSupport=false;
            FLDDemoEffectDefinition& Support=FindOrAdd(Values,Op,bSupport);
            Support.RatioBp=bSupport ? Effect.RatioBp : FMath::Min(Support.RatioBp,Effect.RatioBp);
            if (!AddInto(Support.AmountMs,Effect.AmountMs)) { Error=TEXT("A support card's cooldown cut overflows."); return false; }
            continue;
        }
        // Workshop modifiers (reshape, cooldown_cost, hp_cost, skill_lifesteal ...) are read from the installed cards by
        // their own handlers.
        if (!IsPayloadOp(Op)) { continue; }
        if (Op==ELDDemoEffectOp::Damage)
        {
            // Damage components (each resolved on its own against the matching resistance): the face's adaptive package, one
            // physical and one magical component; a card's package joins the component of its kind.
            const bool bAdaptive=Effect.AdaptiveRatioBp>0;
            FLDDemoEffectDefinition* Row=Values.Effects.FindByPredicate([&Effect,bAdaptive](const FLDDemoEffectDefinition& Held)
            {
                return Held.GetOp()==ELDDemoEffectOp::Damage
                    && (bAdaptive ? Held.AdaptiveRatioBp>0 : Held.AdaptiveRatioBp==0 && Held.DamageType==Effect.DamageType);
            });
            if (!Row)
            {
                Row=&Values.Effects.AddDefaulted_GetRef();
                Row->Opcode=static_cast<uint16>(Op);
                Row->DamageType=Effect.DamageType;
            }
            if (!AddPackage(*Row,Effect))
            {
                Error=TEXT("A build card's damage overflows its host.");
                return false;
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
            MergeType(Into,Effect,bAdded);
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
            if (Effect.Stats.IsEmpty()) { bFits=bFits && AddInto(Into.SecondaryDurationMs,Effect.DurationMs); }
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
            bFits=AddInto(Into.DurationMs,Effect.DurationMs) && MaxCm(Into.RadiusCm,Effect.RadiusCm)
                && MaxCm(Into.DistanceCm,Effect.DistanceCm);
            Into.DelayMs=FMath::Max(Into.DelayMs,Effect.DelayMs);
            Into.Count=FMath::Max(Into.Count,Effect.Count);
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
        case ELDDemoEffectOp::DualDamage: case ELDDemoEffectOp::ImpactMagic: case ELDDemoEffectOp::ZoneFollow:
        case ELDDemoEffectOp::TallyDouble: case ELDDemoEffectOp::PushCrash: case ELDDemoEffectOp::PushTransfer:
        case ELDDemoEffectOp::PushRebound: case ELDDemoEffectOp::Tether: case ELDDemoEffectOp::ProjectileFan:
        case ELDDemoEffectOp::ZonePush: case ELDDemoEffectOp::Tape: case ELDDemoEffectOp::BagSlide:
        case ELDDemoEffectOp::Demolish: case ELDDemoEffectOp::EscortBag: case ELDDemoEffectOp::Leap:
        case ELDDemoEffectOp::Flop: case ELDDemoEffectOp::LowHpAmp: case ELDDemoEffectOp::GroundIce:
        case ELDDemoEffectOp::Charge:
        case ELDDemoEffectOp::ShieldStore: case ELDDemoEffectOp::ZoneAttach: case ELDDemoEffectOp::CreationBurst:
        case ELDDemoEffectOp::ReturnYield: case ELDDemoEffectOp::ShareYield: case ELDDemoEffectOp::HomeYield:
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
            case ELDDemoEffectOp::ZonePush:
                bFits=AddCm(Into.DistanceCm,Effect.DistanceCm) && MaxCm(Into.AngleDegrees,Effect.AngleDegrees);
                break;
            case ELDDemoEffectOp::Tape:
                // Copies lengthen the tape.
                bFits=AddCm(Into.DistanceCm,Effect.DistanceCm);
                break;
            case ELDDemoEffectOp::BagSlide:
                bFits=AddCm(Into.DistanceCm,Effect.DistanceCm) && MaxCm(Into.ExtraDistanceCm,Effect.ExtraDistanceCm);
                break;
            case ELDDemoEffectOp::Demolish:
                // Copies add their extra multiplier.
                bFits=AddInto(Into.MultiplierBp,Effect.MultiplierBp-10000);
                break;
            case ELDDemoEffectOp::EscortBag: case ELDDemoEffectOp::Flop:
                bFits=AddInto(Into.DurationMs,Effect.DurationMs);
                break;
            case ELDDemoEffectOp::LowHpAmp:
                bFits=AddInto(Into.RatioBp,Effect.RatioBp);
                break;
            case ELDDemoEffectOp::ImpactMagic:
                bFits=AddInto(Into.APRatioBp,Effect.APRatioBp);
                break;
            case ELDDemoEffectOp::GroundIce:
                bFits=AddInto(Into.DurationMs,Effect.DurationMs) && MaxCm(Into.RadiusCm,Effect.RadiusCm);
                break;
            case ELDDemoEffectOp::Leap: case ELDDemoEffectOp::Tether:
                Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
                break;
            case ELDDemoEffectOp::CreationBurst:
                // Copies add their shards.
                bFits=AddCount(Into.Count,Effect.Count);
                break;
            case ELDDemoEffectOp::ShieldStore: case ELDDemoEffectOp::ReturnYield: case ELDDemoEffectOp::ShareYield:
            case ELDDemoEffectOp::HomeYield: case ELDDemoEffectOp::LinkLine: case ELDDemoEffectOp::Tab:
                // Copies add their share (the cap of a stored burst too).
                bFits=AddInto(Into.RatioBp,Effect.RatioBp) && AddInto(Into.MultiplierBp,Effect.MultiplierBp)
                    && AddInto(Into.SecondaryRatioBp,Effect.SecondaryRatioBp);
                break;
            case ELDDemoEffectOp::BlinkBack:
                bFits=AddInto(Into.DurationMs,Effect.DurationMs);
                break;
            default:
                // dual_damage, zone_follow, zone_attach, charge (its exclusive key keeps it to one copy): present once.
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
            // The strongest resistance; windows add.
            Into.RatioBp=bAdded ? Effect.RatioBp : FMath::Min(Into.RatioBp,Effect.RatioBp);
            bFits=AddInto(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::ZoneSteady:
            // Copies multiply what is kept (the release floors the product, ALDCombatDirector::DisplacementKeepBp).
            Into.RatioBp=bAdded ? Effect.RatioBp : FMath::Max<int64>(1,Into.RatioBp*Effect.RatioBp/10000);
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
        // A trap replaces the throw's own impact (the trap carries the payload where it stands); a bag lands beside the
        // impact and keeps it (StartSkillDelivery).
        if (Op==ELDDemoEffectOp::ContactTrap)
        {
            Values.Effects.RemoveAll([](const FLDDemoEffectDefinition& Row) { return Row.GetOp()==ELDDemoEffectOp::GroundImpact; });
        }
    }
    return true;
}

bool LDSkillCraft::Compose(const FLDAttributeProjection& Projection, FName Active, const FLDDemoContentSnapshot& Content,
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
            if (Factor<=0 || !LDSkillGrowth::GrowEffect(Authored,Factor,Grown.AddDefaulted_GetRef()))
            {
                Error=FString::Printf(TEXT("Installed card %s does not grow for level %u."),*Term.CardId.ToString(),uint32(Term.Level));
                return false;
            }
        }
        if (!AddCopy(Mode,Grown,Values,WindupMs,Error,Card->NativeId))
        {
            Error=FString::Printf(TEXT("%s on %s: %s"),*Term.CardId.ToString(),*Active.ToString(),*Error);
            return false;
        }
    }
    ApplySupport(Values);
    return true;
}
