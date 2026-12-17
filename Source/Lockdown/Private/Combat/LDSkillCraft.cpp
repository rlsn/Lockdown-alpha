#include "Combat/LDSkillCraft.h"
#include "Combat/LDEffectOps.h"
#include "Combat/LDMilestones.h"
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

    // A cost term adds, held at the numeric domain's end instead of refusing the card (a negative term adds nothing).
    void AddHeld(int64& InOut, int64 Amount)
    {
        if (Amount<=0) { return; }
        InOut=FMath::Max<int64>(InOut,0)>MAX_int64-Amount ? MAX_int64 : FMath::Max<int64>(InOut,0)+Amount;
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

    // 配方豁免 (PO 2026-12): marks what one completed recipe added to a skill (FLDDemoEffectDefinition::RecipeShareBp). Before:
    // the skill's rows before the recipe merged in; After: the same rows after it (AddCopy keeps them in order and appends the
    // rows it lays). A row the recipe laid is wholly the recipe's; a push or pull it lengthened keeps the cards' part of its
    // distance (rounded toward the cards, so a card's own heavy push stays heavy); a centre stun it gave a ground impact is
    // the recipe's. Another row it merged into keeps its own (its cards already carry that control).
    void MarkRecipeShare(const FLDDemoAbilityValues& Before, FLDDemoAbilityValues& After)
    {
        const auto RowCm=[](const FLDDemoRational& Value)
        { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; };
        for (int32 Index=0; Index<After.Effects.Num(); ++Index)
        {
            FLDDemoEffectDefinition& Row=After.Effects[Index];
            if (!Before.Effects.IsValidIndex(Index)) { Row.RecipeShareBp=10000; continue; }
            const FLDDemoEffectDefinition& Was=Before.Effects[Index];
            switch (Row.GetOp())
            {
            case ELDDemoEffectOp::Knockback: case ELDDemoEffectOp::Pull:
            {
                const double FromCm=RowCm(Was.DistanceCm), ToCm=RowCm(Row.DistanceCm);
                if (!(ToCm>FromCm) || !(ToCm>0.)) { break; }
                const double CardsCm=FromCm*double(10000-FMath::Min<int32>(Was.RecipeShareBp,10000))/10000.;
                Row.RecipeShareBp=uint16(FMath::Clamp<int64>(FMath::FloorToInt64((1.-CardsCm/ToCm)*10000.),0,10000));
                break;
            }
            case ELDDemoEffectOp::GroundImpact:
                if (Was.ExtraDurationMs<=0 && Row.ExtraDurationMs>0) { Row.RecipeShareBp=10000; }
                break;
            default: break;
            }
        }
    }
}

void LDSkillCraft::ApplyNonAttack(const FLDDemoNonAttackParameters& Parameters, FLDDemoAbilityValues& Values)
{
    Values.MomentumCostP2=LDSkillCraftDetail::ScaleCost(Values.MomentumCostP2,Parameters.CostBp);
    Values.CooldownMs=LDSkillCraftDetail::ScaleCost(Values.CooldownMs,Parameters.CooldownBp);
    for (FLDDemoEffectDefinition& Row : Values.Effects)
    {
        // The direct damage: the ops that give a skill the damage term (Clauses; Provided drops it on a 非攻击 slot).
        if (LDEffectOps::Of(Row.GetOp()).Clauses & (1u<<uint8(ELDSkillClause::Damage)))
        {
            Row.BaseP2=Row.ADRatioBp=Row.APRatioBp=Row.MaxHPRatioBp=Row.ResistRatioBp=0;
            Row.RatioBp=0;
        }
    }
}

void LDSkillCraft::AddNonAttack(const FLDDemoNonAttackParameters& Parameters, FLDSkillPassiveTerms& Terms)
{
    // 战术专精 grows the same terms on every delivery: shields and heals, the covered ground of its areas, push and pull
    // distances and the creations' health.
    Terms.RestoreBp+=Parameters.GainBp;
    Terms.SurfaceBp+=Parameters.GainBp;
    Terms.PushBp+=Parameters.GainBp;
    Terms.HealthBp+=Parameters.GainBp;
}

int64 LDSkillCraft::RadiusDeltaBp(int64 SurfaceDeltaBp)
{
    if (SurfaceDeltaBp<=0) { return 0; }
    return FMath::RoundToInt64((FMath::Sqrt(1.+double(SurfaceDeltaBp)/10000.)-1.)*10000.);
}

bool LDSkillCraft::IsPayloadOp(ELDDemoEffectOp Op)
{
    return (LDEffectOps::Of(Op).Flags & LDEffectOps::Payload)!=0;
}

LDSkillCraft::FKinetic LDSkillCraft::Kinetic(const FLDDemoFlightParameters& P, double SpeedCmPerSec, double BlankCmPerSec)
{
    FKinetic Out;
    if (P.KineticStepBp<=0 || !(BlankCmPerSec>0.) || !FMath::IsFinite(SpeedCmPerSec) || SpeedCmPerSec<=BlankCmPerSec) { return Out; }
    // Whole steps only; the epsilon keeps an exact multiple (4,000 x 1.6) from flooring a step short.
    const double AboveBp=(SpeedCmPerSec/BlankCmPerSec-1.)*10000.;
    Out.Steps=int64(FMath::FloorToDouble(FMath::Min(AboveBp,1.e12)/double(P.KineticStepBp)+1.e-6));
    Out.DamageBp=FMath::Min(Out.Steps*P.KineticDamagePerStepBp,P.FlightDamageCapBp);
    Out.PushBp=FMath::Min(Out.Steps*P.KineticPushPerStepBp,P.KineticPushCapBp);
    return Out;
}

int64 LDSkillCraft::FlightDamageBp(const FLDDemoFlightParameters& P, int64 FlightAmpBp, int64 KineticBp)
{
    return FMath::Min(FMath::Max<int64>(FlightAmpBp,0)+FMath::Max<int64>(KineticBp,0),P.FlightDamageCapBp);
}

LDSkillCraft::EFlightTier LDSkillCraft::FlightTierOf(const FLDDemoFlightParameters& P, double SpeedCmPerSec, double BlankCmPerSec)
{
    if (!(BlankCmPerSec>0.) || !FMath::IsFinite(SpeedCmPerSec) || SpeedCmPerSec<=0.) { return EFlightTier::Standard; }
    const double RatioBp=SpeedCmPerSec/BlankCmPerSec*10000.+1.e-6;
    if (P.SupersonicFromBp>0 && RatioBp>=double(P.SupersonicFromBp)) { return EFlightTier::Supersonic; }
    if (P.FastFromBp>0 && RatioBp>=double(P.FastFromBp)) { return EFlightTier::Fast; }
    if (RatioBp<double(P.HeavyBelowBp)) { return EFlightTier::Heavy; }
    return EFlightTier::Standard;
}

// Which deliveries deliver each payload, and why: the Deliveries of its LDEffectOps row.
bool LDSkillCraft::Delivers(ELDDemoTargetMode Mode, ELDDemoEffectOp Op)
{
    return IsPayloadOp(Op) && LDSkillCraftDetail::IsCasterDelivery(Mode) && (LDEffectOps::Of(Op).Deliveries & (1u<<uint8(Mode)))!=0;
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
        // A dash, a recoil or a leap moves the caster.
        Out|=LDEffectOps::Of(Effect.GetOp()).Host;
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
    // Phase 2E 人堆增压: it counts the contenders one release strikes, so it needs an area to strike several.
    case ELDDemoEffectOp::CrowdSurge: return AreaActs(Mode,Host);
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
    // A knocked or pulled body, a kicked bag, the caster's dash, recoil or leap.
    for (const FLDDemoEffectDefinition& Effect : Effects) { Out|=LDEffectOps::Of(Effect.GetOp()).Carrier; }
    return Out;
}

uint8 LDSkillCraft::CarriedBy(const FLDDemoEffectDefinition& Effect)
{
    constexpr uint8 Flight=uint8(ELDSkillCarrier::Flight), Knock=uint8(ELDSkillCarrier::Knock), Bag=uint8(ELDSkillCarrier::Bag),
        Dash=uint8(ELDSkillCarrier::Dash), Leap=uint8(ELDSkillCarrier::Leap), Recoil=uint8(ELDSkillCarrier::Recoil);
    switch (Effect.GetOp())
    {
    case ELDDemoEffectOp::StatScale:
        switch (ELDSkillScaleTerm(Effect.ScaleTerm))
        {
        // A recoil strikes nothing: it goes faster (and comes back with 回旋镖).
        case ELDSkillScaleTerm::FlightSpeed: return Flight|Bag|Dash|Leap|Recoil;
        case ELDSkillScaleTerm::KnockbackDistance: return Knock;
        default: return 0;
        }
    // A return, a pierce, a flight amp, a wall bounce or a push rebound: the CarriedBy of its LDEffectOps row.
    default: return LDEffectOps::Of(Effect.GetOp()).CarriedBy;
    }
}

uint16 LDSkillCraft::Clauses(ELDDemoTargetMode Mode, TConstArrayView<FLDDemoEffectDefinition> Effects)
{
    const auto Bit=[](ELDSkillClause Clause) { return uint16(1u<<uint8(Clause)); };
    uint16 Out=Mode==ELDDemoTargetMode::DirectionProjectile ? Bit(ELDSkillClause::Projectile) : 0;
    // Each op's own terms (its LDEffectOps row): a tape and a link_line stake are creations too (creation_burst when they end), a
    // stake is a bag to blink back to, and every creation and a ground mark leave something on the field (zone: double_stall
    // keeps one more of it); a bag its owner kicks slides off (it is pushed, and it flies, rule B); an element ground is an
    // element too (the reaction cards read it on the struck bodies).
    for (const FLDDemoEffectDefinition& Effect : Effects) { Out|=LDEffectOps::Of(Effect.GetOp()).Clauses; }
    // Somewhere to go back to (blink_back): what the release leaves, or what it sends off (its flight, a body it knocks); a
    // dash or a leap carries only its caster.
    if (Out & (Bit(ELDSkillClause::Projectile)|Bit(ELDSkillClause::Displace))) { Out|=Bit(ELDSkillClause::Anchor); }
    // Rule 1 and B: what travels flies (a flight, a knocked body, a kicked bag, the caster's dash, leap or recoil).
    if (Carriers(Mode,Effects)!=0) { Out|=Bit(ELDSkillClause::Flies); }
    return Out;
}

bool LDSkillCraft::PrecisePlacement(TConstArrayView<FLDDemoEffectDefinition> Effects)
{
    return Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
    {
        const ELDDemoEffectOp Op=Effect.GetOp();
        return Op==ELDDemoEffectOp::Bag || Op==ELDDemoEffectOp::ContactTrap || Op==ELDDemoEffectOp::Tape
            || Op==ELDDemoEffectOp::LinkLine;
    });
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
    // A card that answers the skill's damaging hit (接着来, 憋着的气) has no hit to answer on a 非攻击 skill.
    if (bNonAttack && Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
        {
            const ELDDemoEffectOp Op=Effect.GetOp();
            return Op==ELDDemoEffectOp::HitHasteOther || Op==ELDDemoEffectOp::ShieldSpend;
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
    const bool bFree=CostsNothing(Blank,Cards);
    for (int32 Index=0; Index<Cards.Num(); ++Index)
    {
        const FLDDemoCardDefinition* Card=Cards[Index];
        if (!Card || Missing(Mode,Blank,Cards,*Card,bNonAttack)!=0 || (bFree && PaysWithCost(*Card))) { OutCard=Index; }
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
        case ELDDemoEffectOp::Bag:
            Lengthen(Effect,Terms.LifeBp);
            Effect.BaseP2=Grow(Effect.BaseP2,Terms.HealthBp);
            Effect.LimitP2=Grow(Effect.LimitP2,Terms.HealthBp);
            Effect.MaxHPRatioBp=Grow(Effect.MaxHPRatioBp,Terms.HealthBp);
            break;
        case ELDDemoEffectOp::LinkLine: case ELDDemoEffectOp::EscortBag:
            Lengthen(Effect,Terms.LifeBp);
            Effect.BaseP2=Grow(Effect.BaseP2,Terms.HealthBp);
            break;
        case ELDDemoEffectOp::ContactTrap:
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

int64 LDSkillCraft::BagLifeP2(const FLDDemoEffectDefinition& Bag, int64 Level, int64 CasterMaxHpP2)
{
    const auto Part=[](int64 ValueP2, int64 Bp) { return ValueP2<=0 || Bp<=0 ? int64(0) : ValueP2/10000*Bp+ValueP2%10000*Bp/10000; };
    int64 HpP2=FMath::Max<int64>(Bag.BaseP2,0)+FMath::Max<int64>(Bag.LimitP2,0)*(FMath::Max<int64>(Level,1)-1)
        +Part(CasterMaxHpP2,FMath::Min<int64>(Bag.MaxHPRatioBp,10000));
    if (Bag.RatioBp>0) { HpP2=Part(HpP2,Bag.RatioBp); }
    return FMath::Max<int64>(HpP2,0);
}

int64 LDSkillCraft::ShieldStoreFallbackP2(const FLDDemoEffectDefinition& Store, int64 CasterMaxHpP2, int64 CasterResistP2)
{
    const auto Part=[](int64 ValueP2, int64 Bp) { return ValueP2<=0 || Bp<=0 ? int64(0) : ValueP2/10000*Bp+ValueP2%10000*Bp/10000; };
    return Part(CasterMaxHpP2,Store.MaxHPRatioBp)+Part(CasterResistP2,Store.ResistRatioBp);
}
int64 LDSkillCraft::RefundRoom(int64 CapP2, int64 RefundedP2, int64 AmountP2)
{
    return FMath::Clamp<int64>(FMath::Min(AmountP2,CapP2-RefundedP2),0,MAX_int64);
}

const FLDDemoRecipeDefinition* LDSkillCraft::MatchRecipe(TConstArrayView<FLDDemoRecipeDefinition> Recipes,
    ELDDemoTargetMode Delivery, TConstArrayView<FName> Installed, TConstArrayView<ELDDemoElement> Elements)
{
    TArray<const FLDDemoRecipeDefinition*> Completed;
    MatchRecipes(Recipes,Delivery,Installed,Elements,Completed);
    const FLDDemoRecipeDefinition* Best=nullptr;
    int32 BestCopies=0;
    for (const FLDDemoRecipeDefinition* Recipe : Completed)
    {
        int32 Copies=0;
        for (const FLDDemoRecipeCard& Card : Recipe->Cards) { Copies+=Card.Copies; }
        // Strictly more specific only: an equal row later in the table never takes over.
        if (!Best || Copies>BestCopies || (Copies==BestCopies && Best->bAnyDelivery && !Recipe->bAnyDelivery))
        {
            Best=Recipe;
            BestCopies=Copies;
        }
    }
    return Best;
}

int32 LDSkillCraft::RecipeMissing(const FLDDemoRecipeDefinition& Recipe, ELDDemoTargetMode Delivery, TConstArrayView<FName> Installed,
    TConstArrayView<ELDDemoElement> Elements)
{
    if (Recipe.bBody || (!Recipe.bAnyDelivery && Recipe.Delivery!=Delivery)) { return INDEX_NONE; }
    int32 Missing=0;
    for (const FLDDemoRecipeCard& Card : Recipe.Cards)
    {
        int32 Held=0;
        for (int32 Index=0; Index<Installed.Num(); ++Index)
        {
            const ELDDemoElement Chosen=Elements.IsValidIndex(Index) ? Elements[Index] : ELDDemoElement::None;
            Held+=Installed[Index]==Card.Card && (Card.Element==ELDDemoElement::None || Card.Element==Chosen) ? 1 : 0;
        }
        Missing+=FMath::Max(0,Card.Copies-Held);
    }
    return Missing;
}

const FLDDemoRecipeDefinition* LDSkillCraft::SkillRecipe(const FLDAttributeProjection& Projection, FName Active,
    const FLDDemoContentDefinitions& Content, ELDDemoTargetMode Delivery, uint8* OutLevel)
{
    if (Content.Recipes.IsEmpty() || Active.IsNone()) { return nullptr; }
    TArray<FName, TInlineAllocator<16>> Ids;
    TArray<ELDDemoElement, TInlineAllocator<16>> Elements;
    uint8 Level=MAX_uint8;
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        if (Term.TargetKind!=ELDCardTargetKind::Skill || Term.Active!=Active) { continue; }
        Ids.Add(Term.CardId);
        Elements.Add(Term.Element);
        Level=FMath::Min(Level,Term.Level);
    }
    if (Ids.Num()<2) { return nullptr; }
    const FLDDemoRecipeDefinition* Recipe=MatchRecipe(Content.Recipes,Delivery,Ids,Elements);
    if (Recipe && OutLevel) { *OutLevel=Level; }
    return Recipe;
}

void LDSkillCraft::SkillRecipes(const FLDAttributeProjection& Projection, FName Active, const FLDDemoContentDefinitions& Content,
    ELDDemoTargetMode Delivery, TArray<const FLDDemoRecipeDefinition*>& Out, uint8* OutLevel)
{
    Out.Reset();
    if (Content.Recipes.IsEmpty() || Active.IsNone()) { return; }
    TArray<FName, TInlineAllocator<16>> Ids;
    TArray<ELDDemoElement, TInlineAllocator<16>> Elements;
    uint8 Level=MAX_uint8;
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        if (Term.TargetKind!=ELDCardTargetKind::Skill || Term.Active!=Active) { continue; }
        Ids.Add(Term.CardId);
        Elements.Add(Term.Element);
        Level=FMath::Min(Level,Term.Level);
    }
    if (Ids.Num()<2) { return; }
    MatchRecipes(Content.Recipes,Delivery,Ids,Elements,Out);
    if (!Out.IsEmpty() && OutLevel) { *OutLevel=Level; }
}

namespace LDSkillCraftDetail
{
    // The copies of Card (holding its Element, when it names one) among Installed.
    int32 HeldCopies(const FLDDemoRecipeCard& Card, TConstArrayView<FName> Installed, TConstArrayView<ELDDemoElement> Elements)
    {
        int32 Held=0;
        for (int32 Index=0; Index<Installed.Num(); ++Index)
        {
            const ELDDemoElement Chosen=Elements.IsValidIndex(Index) ? Elements[Index] : ELDDemoElement::None;
            Held+=Installed[Index]==Card.Card && (Card.Element==ELDDemoElement::None || Card.Element==Chosen) ? 1 : 0;
        }
        return Held;
    }
}

bool LDSkillCraft::Supersedes(const FLDDemoRecipeDefinition& Wider, const FLDDemoRecipeDefinition& Narrower)
{
    if (&Wider==&Narrower || Wider.bBody || Narrower.bBody) { return false; }
    int32 WiderCopies=0, NarrowerCopies=0;
    for (const FLDDemoRecipeCard& Card : Wider.Cards) { WiderCopies+=Card.Copies; }
    for (const FLDDemoRecipeCard& Card : Narrower.Cards)
    {
        NarrowerCopies+=Card.Copies;
        // The copies Wider asks that also complete this entry (any element where it names none).
        int32 Asked=0;
        for (const FLDDemoRecipeCard& Other : Wider.Cards)
        {
            Asked+=Other.Card==Card.Card && (Card.Element==ELDDemoElement::None || Other.Element==Card.Element) ? Other.Copies : 0;
        }
        if (Asked<Card.Copies) { return false; }
    }
    return WiderCopies>NarrowerCopies || (WiderCopies==NarrowerCopies && Narrower.bAnyDelivery && !Wider.bAnyDelivery);
}

void LDSkillCraft::MatchRecipes(TConstArrayView<FLDDemoRecipeDefinition> Recipes, ELDDemoTargetMode Delivery,
    TConstArrayView<FName> Installed, TConstArrayView<ELDDemoElement> Elements, TArray<const FLDDemoRecipeDefinition*>& Out)
{
    Out.Reset();
    TArray<const FLDDemoRecipeDefinition*, TInlineAllocator<8>> Held;
    for (const FLDDemoRecipeDefinition& Recipe : Recipes)
    {
        if (Recipe.bBody || (!Recipe.bAnyDelivery && Recipe.Delivery!=Delivery)) { continue; }
        bool bHeld=true;
        for (const FLDDemoRecipeCard& Card : Recipe.Cards) { bHeld&=LDSkillCraftDetail::HeldCopies(Card,Installed,Elements)>=Card.Copies; }
        if (bHeld) { Held.Add(&Recipe); }
    }
    // A completed row another completed row strictly contains gives way to it; independent rows all stand.
    for (const FLDDemoRecipeDefinition* Candidate : Held)
    {
        const bool bSuperseded=Held.ContainsByPredicate([Candidate](const FLDDemoRecipeDefinition* Other)
            { return Supersedes(*Other,*Candidate); });
        if (!bSuperseded) { Out.Add(Candidate); }
    }
}

void LDSkillCraft::RecipeWaivers(TConstArrayView<const FLDDemoRecipeDefinition*> Completed, TConstArrayView<FName> Installed,
    TConstArrayView<ELDDemoElement> Elements, TArray<bool>& Out)
{
    Out.Init(false,Installed.Num());
    TArray<bool, TInlineAllocator<16>> Taken;
    for (const FLDDemoRecipeDefinition* Recipe : Completed)
    {
        if (!Recipe) { continue; }
        Taken.Init(false,Installed.Num());
        // The entries naming an element take their copies first, so an entry naming none never takes the copy they need.
        for (const bool bNamed : {true, false})
        {
            for (const FLDDemoRecipeCard& Card : Recipe->Cards)
            {
                if ((Card.Element!=ELDDemoElement::None)!=bNamed) { continue; }
                int32 Left=Card.Copies;
                for (int32 Index=0; Index<Installed.Num() && Left>0; ++Index)
                {
                    const ELDDemoElement Chosen=Elements.IsValidIndex(Index) ? Elements[Index] : ELDDemoElement::None;
                    if (Taken[Index] || Installed[Index]!=Card.Card || (bNamed && Card.Element!=Chosen)) { continue; }
                    Taken[Index]=true;
                    Out[Index]=true;
                    --Left;
                }
            }
        }
    }
}

void LDSkillCraft::CardWaivers(TConstArrayView<FLDDemoRecipeDefinition> Recipes, ELDDemoTargetMode Delivery,
    TConstArrayView<const FLDDemoCardDefinition*> Cards, TConstArrayView<ELDDemoElement> Elements, TArray<bool>& Out)
{
    TArray<FName, TInlineAllocator<16>> Ids;
    for (const FLDDemoCardDefinition* Card : Cards) { Ids.Add(Card ? FName(*Card->Id) : NAME_None); }
    TArray<const FLDDemoRecipeDefinition*> Completed;
    if (Ids.Num()>=2) { MatchRecipes(Recipes,Delivery,Ids,Elements,Completed); }
    RecipeWaivers(Completed,Ids,Elements,Out);
}

bool LDSkillCraft::WaiveCraftCost(FLDDemoEffectDefinition& Row)
{
    if (Row.GetOp()!=ELDDemoEffectOp::CraftCost) { return false; }
    if (Row.BaseP2>0) { Row.BaseP2=0; }
    if (Row.DelayMs>0) { Row.DelayMs=0; }
    Row.RatioBp=0;
    return true;
}

const FLDDemoRecipeDefinition* LDSkillCraft::MatchBodyRecipe(TConstArrayView<FLDDemoRecipeDefinition> Recipes,
    TConstArrayView<FName> Installed, TConstArrayView<ELDDemoElement> Elements)
{
    const FLDDemoRecipeDefinition* Best=nullptr;
    int32 BestCopies=0;
    for (const FLDDemoRecipeDefinition& Recipe : Recipes)
    {
        if (!Recipe.bBody) { continue; }
        int32 Copies=0;
        bool bHeld=true;
        for (const FLDDemoRecipeCard& Card : Recipe.Cards)
        {
            bHeld&=LDSkillCraftDetail::HeldCopies(Card,Installed,Elements)>=Card.Copies;
            Copies+=Card.Copies;
        }
        // Strictly more specific only: an equal row later in the table never takes over.
        if (bHeld && (!Best || Copies>BestCopies))
        {
            Best=&Recipe;
            BestCopies=Copies;
        }
    }
    return Best;
}

void LDSkillCraft::MatchBodyRecipes(TConstArrayView<FLDDemoRecipeDefinition> Recipes, TConstArrayView<FName> Installed,
    TConstArrayView<ELDDemoElement> Elements, TArray<const FLDDemoRecipeDefinition*>& Out)
{
    Out.Reset();
    for (const FLDDemoRecipeDefinition& Recipe : Recipes)
    {
        if (Recipe.bBody && BodyRecipeMissing(Recipe,Installed,Elements)==0) { Out.Add(&Recipe); }
    }
}

int32 LDSkillCraft::BodyRecipeMissing(const FLDDemoRecipeDefinition& Recipe, TConstArrayView<FName> Installed,
    TConstArrayView<ELDDemoElement> Elements)
{
    if (!Recipe.bBody) { return INDEX_NONE; }
    int32 Missing=0;
    for (const FLDDemoRecipeCard& Card : Recipe.Cards)
    {
        Missing+=FMath::Max(0,Card.Copies-LDSkillCraftDetail::HeldCopies(Card,Installed,Elements));
    }
    return Missing;
}

void LDSkillCraft::BodyRecipes(const FLDAttributeProjection& Projection, const FLDDemoContentDefinitions& Content,
    TArray<const FLDDemoRecipeDefinition*>& Out, uint8* OutLevel)
{
    Out.Reset();
    if (!Content.Recipes.ContainsByPredicate([](const FLDDemoRecipeDefinition& Recipe) { return Recipe.bBody; })) { return; }
    TArray<FName, TInlineAllocator<16>> Ids;
    TArray<ELDDemoElement, TInlineAllocator<16>> Elements;
    uint8 Level=MAX_uint8;
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        if (Term.TargetKind!=ELDCardTargetKind::Body) { continue; }
        Ids.Add(Term.CardId);
        Elements.Add(Term.Element);
        Level=FMath::Min(Level,Term.Level);
    }
    if (Ids.Num()<2) { return; }
    MatchBodyRecipes(Content.Recipes,Ids,Elements,Out);
    if (!Out.IsEmpty() && OutLevel) { *OutLevel=Level; }
}

bool LDSkillCraft::RecipeRowActs(ELDDemoTargetMode Delivery, const FLDDemoEffectDefinition& Row)
{
    // blink_back needs somewhere to return to (the anchor a card asks for with requires): a recipe has no requires, so its
    // row acts only where the delivery itself always leaves one, a flight.
    if (Row.GetOp()==ELDDemoEffectOp::BlinkBack && Delivery!=ELDDemoTargetMode::DirectionProjectile) { return false; }
    return !IsPayloadOp(Row.GetOp()) || DeliversEffect(Delivery,Row);
}

bool LDSkillCraft::RecipeRows(const FLDDemoRecipeDefinition& Recipe, ELDDemoTargetMode Delivery, int64 PerLevelBp, uint8 Level,
    TArray<FLDDemoEffectDefinition>& Out)
{
    Out.Reset();
    const int64 Factor=LDSkillGrowth::FactorBp(PerLevelBp,FMath::Max<uint8>(Level,1));
    for (const FLDDemoEffectDefinition& Authored : Recipe.Effects)
    {
        if (!RecipeRowActs(Delivery,Authored)) { continue; }
        FLDDemoEffectDefinition& Row=Out.AddDefaulted_GetRef();
        if (Factor<=0 || !LDSkillGrowth::GrowEffect(Authored,Factor,Row))
        {
            Out.Reset();
            return false;
        }
        if (Row.GetOp()==ELDDemoEffectOp::GroundMark) { Row.Element=Recipe.GroundElement; }
    }
    return true;
}

int32 LDSkillCraft::RecipeCopiesOf(const FLDDemoRecipeDefinition* Recipe, FName Card)
{
    int32 Copies=0;
    if (Recipe)
    {
        for (const FLDDemoRecipeCard& Row : Recipe->Cards) { Copies+=Row.Card==Card ? Row.Copies : 0; }
    }
    return Copies;
}

int32 LDSkillCraft::RecipesCopiesOf(TConstArrayView<const FLDDemoRecipeDefinition*> Recipes, FName Card)
{
    int32 Copies=0;
    for (const FLDDemoRecipeDefinition* Recipe : Recipes) { Copies=FMath::Max(Copies,RecipeCopiesOf(Recipe,Card)); }
    return Copies;
}

int64 LDSkillCraft::CopyShareBp(int32 CopyIndex, int32 RecipeCopies, int64 DuplicateShareBp)
{
    if (CopyIndex<=0 || CopyIndex<RecipeCopies) { return 10000; }
    return FMath::Clamp<int64>(DuplicateShareBp,1,10000);
}

bool LDSkillCraft::HasEvolvedPair(TConstArrayView<FName> Cards, const FLDDemoRecipeDefinition* Recipe)
{
    TArray<const FLDDemoRecipeDefinition*, TInlineAllocator<1>> One;
    if (Recipe) { One.Add(Recipe); }
    return HasEvolvedPairOf(Cards,One);
}

bool LDSkillCraft::HasEvolvedPairOf(TConstArrayView<FName> Cards, TConstArrayView<const FLDDemoRecipeDefinition*> Recipes)
{
    for (int32 Index=0; Index<Cards.Num(); ++Index)
    {
        int32 Copies=0;
        for (const FName Card : Cards) { Copies+=Card==Cards[Index] ? 1 : 0; }
        if (Copies>=2 && Copies>RecipesCopiesOf(Recipes,Cards[Index])) { return true; }
    }
    return false;
}

bool LDSkillCraft::SkillEvolved(const FLDAttributeProjection& Projection, FName Active, const FLDDemoContentDefinitions& Content,
    ELDDemoTargetMode Delivery)
{
    TArray<FName, TInlineAllocator<16>> Ids;
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        if (Term.TargetKind==ELDCardTargetKind::Skill && Term.Active==Active) { Ids.Add(Term.CardId); }
    }
    if (Ids.Num()<2) { return false; }
    TArray<const FLDDemoRecipeDefinition*> Completed;
    SkillRecipes(Projection,Active,Content,Delivery,Completed);
    return HasEvolvedPairOf(Ids,Completed);
}

bool LDSkillCraft::Castable(const FLDDemoAbilityValues& Blank, TConstArrayView<const FLDDemoCardDefinition*> Cards,
    int64 MaxMomentumP2, int64& OutCostP2, int64 CostShareBp, int64* OutPaidP2, TConstArrayView<bool> Waived)
{
    using namespace LDSkillCraftDetail;
    OutCostP2=Blank.MomentumCostP2;
    if (OutCostP2<0) { return false; }
    for (int32 Index=0; Index<Cards.Num(); ++Index)
    {
        const FLDDemoCardDefinition* Card=Cards[Index];
        if (!Card) { return false; }
        const bool bWaived=Waived.IsValidIndex(Index) && Waived[Index];
        for (const FLDDemoEffectDefinition& Effect : Card->Effects)
        {
            // The momentum every build copy binds (none for a recipe's component copy); its health and the K12 health cost
            // never refuse (CastHealthCostP2 clamps).
            if (Effect.GetOp()!=ELDDemoEffectOp::CraftCost || Card->Form!=ELDCardForm::Build) { continue; }
            FLDDemoEffectDefinition Bound=Effect;
            if (bWaived) { WaiveCraftCost(Bound); }
            if (!AddInto(OutCostP2,Bound.BaseP2)) { return false; }
        }
    }
    // A 非攻击 slot pays its share of the bound cost (ApplyNonAttack).
    if (CostShareBp!=10000) { OutCostP2=ScaleCost(OutCostP2,CostShareBp); }
    // Past the bar the skill still releases from a full bar; the rest is cooldown (FoldOverBar).
    if (OutPaidP2) { *OutPaidP2=MaxMomentumP2>0 ? FMath::Min(OutCostP2,MaxMomentumP2) : OutCostP2; }
    return true;
}

int32 LDSkillCraft::CastRepeats(int32 Repeats, int32 BarrageShots)
{
    const int32 Shots=FMath::Clamp(BarrageShots,1,MaxProjectilesPerCast);
    return FMath::Clamp(Repeats,0,FMath::Max(0,MaxProjectilesPerCast/Shots-1));
}

int32 LDSkillCraft::CastFlightCap(int32 Repeats, int32 BarrageShots)
{
    const int32 Shots=FMath::Clamp(BarrageShots,1,MaxProjectilesPerCast);
    return FMath::Max(1,MaxProjectilesPerCast/((1+CastRepeats(Repeats,Shots))*Shots));
}

void LDSkillCraft::CapFan(FLDDemoAbilityValues& Values, int32 FlightCap)
{
    for (FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        if (Effect.GetOp()==ELDDemoEffectOp::ProjectileFan) { Effect.Count=FMath::Clamp(Effect.Count,1,FMath::Max(FlightCap,1)); }
    }
}

int64 LDSkillCraft::OverBarMs(int64 CostP2, int64 MaxMomentumP2, const FLDDemoMilestoneParameters& Milestone)
{
    if (MaxMomentumP2<=0 || CostP2<=MaxMomentumP2) { return 0; }
    return LDMilestones::InstallmentMs(Milestone,CostP2-MaxMomentumP2);
}

void LDSkillCraft::FoldOverBar(FLDDemoAbilityValues& Values, int64 MaxMomentumP2, const FLDDemoMilestoneParameters& Milestone)
{
    if (MaxMomentumP2<=0 || Values.MomentumCostP2<=MaxMomentumP2) { return; }
    LDSkillCraftDetail::AddHeld(Values.CooldownMs,OverBarMs(Values.MomentumCostP2,MaxMomentumP2,Milestone));
    Values.MomentumCostP2=MaxMomentumP2;
}

int64 LDSkillCraft::CastHealthCostP2(int64 MaxHpP2, int64 HPCostBpPerMomentum, int64 CostP2, int64 OtherBp, int64 AvailableHpP2)
{
    if (MaxHpP2<=0 || HPCostBpPerMomentum<=0 || CostP2<=0) { return 0; }
    const int64 CapBp=FMath::Max<int64>(0,MaxCastHealthBp-FMath::Max<int64>(OtherBp,0));
    // The cap: 90% of max health less the bound health, and never past one whole point of the health the body has left.
    int64 CapP2=ShareP2(MaxHpP2,CapBp);
    if (AvailableHpP2>=0) { CapP2=FMath::Clamp<int64>(AvailableHpP2-MinCastHealthLeftP2,0,CapP2); }
    // The whole share of max health the cost asks (bp); from the cap on, the cap.
    if (HPCostBpPerMomentum>MAX_int64/CostP2 || HPCostBpPerMomentum*CostP2/100>=CapBp) { return CapP2; }
    // MaxHp x HPCostBpPerMomentum x cost / 100 / 10000, its terms in the order the authority always paid them.
    const int64 AmountP2=MaxHpP2/10000*HPCostBpPerMomentum*CostP2/100+MaxHpP2%10000*HPCostBpPerMomentum/10000*CostP2/100;
    return FMath::Min(AmountP2,CapP2);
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
    return (LDEffectOps::Of(Op).Flags & LDEffectOps::ZoneRow)!=0;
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
    // A deliverable copy always folds in: a term past its numeric domain is held there instead of refusing the copy
    // (combination limits are runtime caps: FoldOverBar, MaxCastHealthBp, MaxProjectilesPerCast).
    for (const FLDDemoEffectDefinition& Effect : Effects)
    {
        const ELDDemoEffectOp Op=Effect.GetOp();
        if (Op==ELDDemoEffectOp::CraftCost)
        {
            AddHeld(Values.MomentumCostP2,Effect.BaseP2);
            AddHeld(Values.CooldownMs,Effect.AmountMs);
            AddHeld(WindupMs,Effect.DelayMs);
            // The health and self slow it binds are paid at release (ReleaseAbility reads the host's one craft_cost row).
            if (Effect.RatioBp>0 || Effect.SecondaryRatioBp>0 || Effect.MultiplierBp>0)
            {
                bool bBound=false;
                FLDDemoEffectDefinition& Bound=FindOrAdd(Values,Op,bBound);
                Bound.SecondaryRatioBp=FMath::Max(Bound.SecondaryRatioBp,Effect.SecondaryRatioBp);
                // Self vulnerability: the strongest share, durations add.
                Bound.MultiplierBp=FMath::Max(Bound.MultiplierBp,Effect.MultiplierBp);
                AddHeld(Bound.SecondaryDurationMs,Effect.SecondaryDurationMs);
                AddHeld(Bound.ExtraDurationMs,Effect.ExtraDurationMs);
                // The bound health of every copy adds, held at MaxCastHealthBp of max health (never the whole of it).
                AddHeld(Bound.RatioBp,Effect.RatioBp);
                Bound.RatioBp=FMath::Min(Bound.RatioBp,MaxCastHealthBp);
            }
            continue;
        }
        // Workshop modifiers (reshape, hp_cost, skill_lifesteal ...) are read from the installed cards by
        // their own handlers.
        if (!IsPayloadOp(Op)) { continue; }
        if (Op==ELDDemoEffectOp::Damage)
        {
            // One damage package: the face's and every card's damage add into one row and resolve as one hit (a term past the
            // numeric domain stops where it was).
            bool bDamageAdded=false;
            AddPackage(FindOrAdd(Values,Op,bDamageAdded),Effect);
            continue;
        }
        if (Op==ELDDemoEffectOp::GroundMark)
        {
            // One row per chosen element: copies holding the same element add that ground's life once each (Count).
            if (FLDDemoEffectDefinition* Same=Values.Effects.FindByPredicate([&Effect](const FLDDemoEffectDefinition& Row)
                { return Row.GetOp()==ELDDemoEffectOp::GroundMark && Row.Element==Effect.Element; }))
            {
                AddCount(Same->Count,1);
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
            // 回春's split (Phase 2E): one first share and one window, whatever the copies.
            Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            break;
        case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::Breach: case ELDDemoEffectOp::ZoneBurn:
            bFits=AddCount(Into.Count,Effect.Count);
            // Every build card's burn zone beats at the one build-card zone interval (content validation); another rhythm
            // beats at the faster of the two.
            if (Op==ELDDemoEffectOp::ZoneBurn)
            {
                if (bAdded || Into.IntervalMs<=0) { Into.IntervalMs=Effect.IntervalMs; }
                else if (Effect.IntervalMs>0) { Into.IntervalMs=FMath::Min(Into.IntervalMs,Effect.IntervalMs); }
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
            // One zone per release: the largest radius, the pulses of every copy back to back at the one interval (another
            // rhythm, never in approved data, beats at the faster one).
            bFits=MaxCm(Into.RadiusCm,Effect.RadiusCm) && AddInto(Into.DurationMs,Effect.DurationMs) && AddCount(Into.Count,Effect.Count);
            Into.DelayMs=FMath::Max(Into.DelayMs,Effect.DelayMs);
            if (bAdded || Into.IntervalMs<=0) { Into.IntervalMs=Effect.IntervalMs; }
            else if (Effect.IntervalMs>0) { Into.IntervalMs=FMath::Min(Into.IntervalMs,Effect.IntervalMs); }
            break;
        case ELDDemoEffectOp::ZoneSlow:
            Into.RatioBp=FMath::Max(Into.RatioBp,Effect.RatioBp);
            Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
            Into.IntervalMs=bAdded ? Effect.IntervalMs : FMath::Min(Into.IntervalMs,Effect.IntervalMs);
            break;
        case ELDDemoEffectOp::Bag:
            bFits=AddInto(Into.DurationMs,Effect.DurationMs) && AddInto(Into.BaseP2,Effect.BaseP2) && AddInto(Into.LimitP2,Effect.LimitP2)
                && AddInto(Into.MaxHPRatioBp,Effect.MaxHPRatioBp)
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
            // Shape factors multiply (an unset factor is x1), each held within the authored domain of one factor
            // (MinFlightFactorBp..MaxFlightFactorBp) however many copies multiply.
            const auto Mul=[bAdded](int64& Held, int64 Bp)
            {
                const int64 From=bAdded || Held<=0 ? 10000 : Held;
                Held=Bp<=0 ? From : FMath::Clamp<int64>(From*Bp/10000,MinFlightFactorBp,MaxFlightFactorBp);
            };
            Mul(Into.MultiplierBp,Effect.MultiplierBp);
            Mul(Into.RatioBp,Effect.RatioBp);
            Mul(Into.SecondaryRatioBp,Effect.SecondaryRatioBp);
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
                if (Op==ELDDemoEffectOp::Tether) { Into.Count=FMath::Max(Into.Count,Effect.Count); }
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
                // A tab stays open as long as its longest row.
                if (Op==ELDDemoEffectOp::Tab) { Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs); }
                if (bFits && Op==ELDDemoEffectOp::ShieldStore)
                {
                    bFits=AddInto(Into.MaxHPRatioBp,Effect.MaxHPRatioBp) && AddInto(Into.ResistRatioBp,Effect.ResistRatioBp);
                    Into.DurationMs=FMath::Max(Into.DurationMs,Effect.DurationMs);
                }
                break;
            case ELDDemoEffectOp::BlinkBack:
                bFits=AddInto(Into.DurationMs,Effect.DurationMs);
                break;
            default:
                // dual_damage, zone_attach, charge: present once (a further copy adds its costs only).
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
        // A term past the numeric domain stops where it was; the copy's other effects still fold in.
        if (!bFits) { continue; }
        // A trap or a bag lands beside the throw's own impact, which keeps striking (StartSkillDelivery).
    }
    return true;
}

bool LDSkillCraft::Compose(const FLDAttributeProjection& Projection, FName Active, const FLDCompileContent& Content,
    ELDDemoTargetMode Mode, FLDDemoAbilityValues& Values, int64& WindupMs, FString& Error)
{
    const int64 PerLevelBp=Content.Get().Parameters.SkillGrowthPerLevelBp;
    // Phase 2E 同名双卡: a further copy no completed recipe asks for adds CARDS.DuplicateCopyShare of its numbers.
    uint8 RecipeLevel=0;
    TArray<const FLDDemoRecipeDefinition*> Recipes;
    SkillRecipes(Projection,Active,Content.Get(),Mode,Recipes,&RecipeLevel);
    // 成方免代价: the component copies of the completed recipes bind no craft_cost momentum, health or windup.
    TArray<FName, TInlineAllocator<16>> SkillIds;
    TArray<ELDDemoElement, TInlineAllocator<16>> SkillElements;
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        if (Term.TargetKind!=ELDCardTargetKind::Skill || Term.Active!=Active) { continue; }
        SkillIds.Add(Term.CardId);
        SkillElements.Add(Term.Element);
    }
    TArray<bool> Waived;
    RecipeWaivers(Recipes,SkillIds,SkillElements,Waived);
    int32 SkillIndex=0;
    TMap<FName,int32, TInlineSetAllocator<16>> CopiesSeen;
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        if (Term.TargetKind!=ELDCardTargetKind::Skill || Term.Active!=Active) { continue; }
        const bool bWaived=Waived.IsValidIndex(SkillIndex) && Waived[SkillIndex];
        ++SkillIndex;
        const FLDDemoCardDefinition* Card=nullptr;
        FString LookupError;
        if (!Content.FindCardByName(Term.CardId,Card,LookupError) || !Card)
        {
            Error=FString::Printf(TEXT("Installed card %s is not in the approved catalog: %s"),*Term.CardId.ToString(),*LookupError);
            return false;
        }
        if (Card->Form!=ELDCardForm::Build) { continue; }
        const int64 CopyBp=CopyShareBp(CopiesSeen.FindOrAdd(Term.CardId)++,RecipesCopiesOf(Recipes,Term.CardId),
            Content.Get().Parameters.Cards.DuplicateCopyShareBp);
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
            LDEffectOps::ScaleCopy(Each,CopyBp);
            if (bWaived) { WaiveCraftCost(Each); }
            // ground_mark leaves the element this copy was installed with.
            if (Each.GetOp()==ELDDemoEffectOp::GroundMark) { Each.Element=Term.Element; }
        }
        if (!AddCopy(Mode,Grown,Values,WindupMs,Error,Card->NativeId))
        {
            Error=FString::Printf(TEXT("%s on %s: %s"),*Term.CardId.ToString(),*Active.ToString(),*Error);
            return false;
        }
    }
    // Every recipe the cards complete adds its payload rows once (its modifier rows reach their handlers through
    // CollectCardEffects). Recipes are free and never refuse a card: rows that do not merge leave the skill as its cards and
    // the other recipes made it.
    for (const FLDDemoRecipeDefinition* Recipe : Recipes)
    {
        TArray<FLDDemoEffectDefinition> Rows;
        if (RecipeRows(*Recipe,Mode,PerLevelBp,RecipeLevel,Rows))
        {
            Rows.RemoveAll([](const FLDDemoEffectDefinition& Row) { return !IsPayloadOp(Row.GetOp()); });
            FLDDemoAbilityValues Merged=Values;
            int64 MergedWindupMs=WindupMs;
            FString Unmerged;
            if (!Rows.IsEmpty() && AddCopy(Mode,Rows,Merged,MergedWindupMs,Unmerged,Recipe->LayerCard))
            {
                // 配方豁免: what the recipe added never makes the skill a heavy move (LDCastLook::HeavyMoveOf).
                LDSkillCraftDetail::MarkRecipeShare(Values,Merged);
                Values=MoveTemp(Merged);
                WindupMs=MergedWindupMs;
            }
        }
    }
    if (Projection.NonAttackActives.Contains(Active)) { ApplyNonAttack(Content.Get().Parameters.NonAttack,Values); }
    // A cost past the bar releases from a full bar and its excess becomes cooldown (FoldOverBar).
    FoldOverBar(Values,Content.Get().Parameters.Momentum.MaxP2,Content.Get().Parameters.Milestone);
    return true;
}
