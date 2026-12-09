#include "Combat/LDEffectOps.h"

#include "Combat/LDSkillCraft.h"

namespace LDEffectOpsDetail
{
    using Op = ELDDemoEffectOp;
    using namespace LDEffectOps;
#define M(Mode) uint8(1u << uint8(ELDDemoTargetMode::Mode))
#define C(Clause) uint16(1u << uint8(ELDSkillClause::Clause))
#define H(Host) uint8(ELDSkillHost::Host)
#define K(Carrier) uint8(ELDSkillCarrier::Carrier)
    // One row per op, in native id order; a field left out has no fact. DemoContent.py reads the names and flags of these rows,
    // one per line.
    //
    // Deliveries (what each delivery really does with the release: ReleaseAbility, BuildReleasePayload, DeliverReleasePayload,
    // StartSkillDelivery, ReleaseMechanics): every delivery hands the one hit payload to the bodies it reaches (a unit, a
    // flight's contacts, a ground impact or creation, a self area), so the per-hit riders and the pull toward the caster ride
    // all four; shields, heals and cleanses land on the caster at release; a creation (zone, bag, trap, tape, stake, its burst
    // and link) stands on the landed ground point, around the caster for a self delivery, under a locked target's feet or where
    // a flight stops. A flight's pierce, return and wall bounces also carry what else the skill sends travelling (the card
    // requires the flies term; LDSkillCraft::Missing checks the carrier), and a locked hit pierces its target.
    // constexpr: constant-initialised, so the importer's static op masks may read it.
    constexpr FFacts Table[] = {
        {.Op=Op::Damage, .Name=TEXT("damage"), .Flags=Payload|BuildPayload, .Clauses=C(Damage)},
        {.Op=Op::Shield, .Name=TEXT("shield"), .Flags=Payload|BuildPayload, .Clauses=C(Shield)|C(SelfGain)},
        {.Op=Op::Lifesteal, .Name=TEXT("lifesteal"), .Flags=CardOnly|Body},
        {.Op=Op::Dash, .Name=TEXT("dash"), .Flags=Payload|BuildPayload, .Clauses=C(SelfMove), .Host=H(SelfMove)|H(Ram), .Carrier=K(Dash), .Reach=EFields::Move},
        {.Op=Op::Slow, .Name=TEXT("slow"), .Flags=Payload|BuildPayload, .Clauses=C(Slow)},
        {.Op=Op::SelfArea, .Name=TEXT("self_area"), .Flags=0, .Area=EFields::Radius},
        {.Op=Op::Stun, .Name=TEXT("stun"), .Flags=Payload|BuildPayload, .Clauses=C(HardControl)},
        {.Op=Op::EmpowerBasic, .Name=TEXT("empower_basic"), .Flags=CardToo|Body},
        {.Op=Op::Thorns, .Name=TEXT("thorns"), .Flags=CardOnly|Body},
        {.Op=Op::TriggeredShield, .Name=TEXT("triggered_shield"), .Flags=CardOnly|Body},
        {.Op=Op::DispelSlow, .Name=TEXT("dispel_slow"), .Flags=Payload|BuildPayload},
        {.Op=Op::Knockback, .Name=TEXT("knockback"), .Flags=Payload|BuildPayload, .Clauses=C(Displace), .Carrier=K(Knock)},
        {.Op=Op::Zone, .Name=TEXT("zone"), .Flags=Payload|ZoneRow|BuildPayload, .Clauses=C(Zone)|C(Creation)|C(Anchor), .Area=EFields::Radius},
        {.Op=Op::ZoneSlow, .Name=TEXT("zone_slow"), .Flags=Payload|ZoneRow|BuildPayload, .Clauses=C(Slow)},
        {.Op=Op::ZoneDamage, .Name=TEXT("zone_damage"), .Flags=Payload|ZoneRow|BuildPayload, .Clauses=C(Damage)},
        {.Op=Op::Breach, .Name=TEXT("breach"), .Flags=Payload|CardToo|BuildPayload|Body},
        {.Op=Op::Burn, .Name=TEXT("burn"), .Flags=Payload|CardToo|BuildPayload, .Clauses=C(Element)|C(Burn)},
        {.Op=Op::ZoneBurn, .Name=TEXT("zone_burn"), .Flags=Payload|ZoneRow|BuildPayload, .Clauses=C(Element)|C(Burn)},
        {.Op=Op::GroundImpact, .Name=TEXT("ground_impact"), .Flags=0, .Area=EFields::Ringed},
        {.Op=Op::ContactTrap, .Name=TEXT("contact_trap"), .Flags=Payload|BuildPayload, .Clauses=C(Trap)|C(Creation)|C(Anchor)|C(Zone), .Area=EFields::Ringed},
        {.Op=Op::Wet, .Name=TEXT("wet"), .Flags=Payload|BuildPayload, .Clauses=C(Element)},
        {.Op=Op::Electrify, .Name=TEXT("electrify"), .Flags=Payload|BuildPayload, .Clauses=C(Element)},
        // A chain starts from the unit a targeted release strikes or the first body a flight strikes.
        {.Op=Op::ChainBounce, .Name=TEXT("chain_bounce"), .Flags=Payload|BuildPayload, .Deliveries=M(Unit)|M(DirectionProjectile), .Area=EFields::Radius},
        {.Op=Op::ZoneWet, .Name=TEXT("zone_wet"), .Flags=Payload|ZoneRow|BuildPayload, .Clauses=C(Element)},
        {.Op=Op::BasicElement, .Name=TEXT("basic_element"), .Flags=CardOnly},
        {.Op=Op::IdleReadyAmp, .Name=TEXT("idle_ready_amp"), .Flags=CardOnly},
        {.Op=Op::KnockbackImpact, .Name=TEXT("knockback_impact"), .Flags=CardOnly|Body},
        {.Op=Op::SkillLifesteal, .Name=TEXT("skill_lifesteal"), .Flags=CardOnly|BuildModifier},
        // Carried by: each goes on through the bodies it meets (a dash strikes each body it passes; a kicked bag already slides
        // through them).
        {.Op=Op::ProjectilePierce, .Name=TEXT("projectile_pierce"), .Flags=Payload|BuildPayload, .CarriedBy=K(Flight)|K(Knock)|K(Dash)},
        {.Op=Op::HitHasteOther, .Name=TEXT("hit_haste_other"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::SetupMark, .Name=TEXT("setup_mark"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::ReactionHaste, .Name=TEXT("reaction_haste"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::Pull, .Name=TEXT("pull"), .Flags=Payload|BuildPayload, .Clauses=C(Displace), .Carrier=K(Knock)},
        {.Op=Op::MomentumGain, .Name=TEXT("momentum_gain"), .Flags=Payload|BuildPayload},
        {.Op=Op::MomentumSteal, .Name=TEXT("momentum_steal"), .Flags=Payload|BuildPayload},
        {.Op=Op::DashBack, .Name=TEXT("dash_back"), .Flags=Payload|BuildPayload, .Clauses=C(SelfMove), .Host=H(SelfMove), .Carrier=K(Recoil), .Reach=EFields::Move},
        {.Op=Op::SelfBuff, .Name=TEXT("self_buff"), .Flags=Payload|BuildPayload, .Clauses=C(SelfGain)},
        {.Op=Op::ShieldBurstBreak, .Name=TEXT("shield_burst_break"), .Flags=CardToo|Body},
        {.Op=Op::ComboMomentum, .Name=TEXT("combo_momentum"), .Flags=CardOnly|Body},
        {.Op=Op::BasicCooldownCut, .Name=TEXT("basic_cooldown_cut"), .Flags=CardOnly|Body},
        {.Op=Op::ComboSkillHit, .Name=TEXT("combo_skill_hit"), .Flags=CardOnly|Body},
        {.Op=Op::ComboKnockback, .Name=TEXT("combo_knockback"), .Flags=CardOnly|Body},
        {.Op=Op::ComboDouble, .Name=TEXT("combo_double"), .Flags=CardOnly|Body},
        {.Op=Op::OvercapExtraHit, .Name=TEXT("overcap_extra_hit"), .Flags=CardOnly|Body},
        {.Op=Op::BasicApRider, .Name=TEXT("basic_ap_rider"), .Flags=CardOnly|Body},
        {.Op=Op::FocusAttackSpeed, .Name=TEXT("focus_attack_speed"), .Flags=CardOnly|Body},
        {.Op=Op::SkillHitMomentum, .Name=TEXT("skill_hit_momentum"), .Flags=CardOnly},
        {.Op=Op::AutoRecast, .Name=TEXT("auto_recast"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::SkillDamageFactor, .Name=TEXT("skill_damage_factor"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::HpCost, .Name=TEXT("hp_cost"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::SkillAdRider, .Name=TEXT("skill_ad_rider"), .Flags=CardOnly},
        {.Op=Op::SkillGrowth, .Name=TEXT("skill_growth"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::SkillElement, .Name=TEXT("skill_element"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::DashContactReset, .Name=TEXT("dash_contact_reset"), .Flags=CardOnly|Body},
        {.Op=Op::DashSplit, .Name=TEXT("dash_split"), .Flags=CardOnly|Body},
        {.Op=Op::DashPhase, .Name=TEXT("dash_phase"), .Flags=CardOnly|Body},
        {.Op=Op::TakedownReset, .Name=TEXT("takedown_reset"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::LastStand, .Name=TEXT("last_stand"), .Flags=CardOnly|Body},
        {.Op=Op::ReactionMomentum, .Name=TEXT("reaction_momentum"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::ReactionElement, .Name=TEXT("reaction_element"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::SkillCrit, .Name=TEXT("skill_crit"), .Flags=CardOnly|Body},
        {.Op=Op::LifestealSkills, .Name=TEXT("lifesteal_skills"), .Flags=CardOnly|Body},
        {.Op=Op::ArmorToHp, .Name=TEXT("armor_to_hp"), .Flags=CardOnly|Body},
        {.Op=Op::OverhealShield, .Name=TEXT("overheal_shield"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::MissingHpAttackSpeed, .Name=TEXT("missing_hp_attack_speed"), .Flags=CardOnly|Body},
        {.Op=Op::HasteMomentum, .Name=TEXT("haste_momentum"), .Flags=CardOnly|Body},
        {.Op=Op::KillGrowth, .Name=TEXT("kill_growth"), .Flags=CardOnly|Body},
        {.Op=Op::ControlGrowth, .Name=TEXT("control_growth"), .Flags=CardOnly|Body},
        {.Op=Op::IdleCharge, .Name=TEXT("idle_charge"), .Flags=CardOnly|Body},
        {.Op=Op::ElementAura, .Name=TEXT("element_aura"), .Flags=CardOnly|Body},
        {.Op=Op::ElementKeep, .Name=TEXT("element_keep"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::ReactionFactor, .Name=TEXT("reaction_factor"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::BurnCap, .Name=TEXT("burn_cap"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::Rot, .Name=TEXT("rot"), .Flags=Payload|BuildPayload, .Clauses=C(Element)},
        {.Op=Op::Chill, .Name=TEXT("chill"), .Flags=Payload|BuildPayload, .Clauses=C(Element)},
        {.Op=Op::DashIce, .Name=TEXT("dash_ice"), .Flags=CardOnly|Body},
        {.Op=Op::GroundRelocate, .Name=TEXT("ground_relocate"), .Flags=CardOnly|Body},
        {.Op=Op::DoubleStall, .Name=TEXT("double_stall"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::GroundGrowth, .Name=TEXT("ground_growth"), .Flags=CardOnly|Body},
        {.Op=Op::Bag, .Name=TEXT("bag"), .Flags=Payload|BuildPayload, .Clauses=C(Bag)|C(Creation)|C(Anchor)|C(Zone)|C(Displace), .Carrier=K(Bag), .Area=EFields::Created},
        {.Op=Op::BasicProjectile, .Name=TEXT("basic_projectile"), .Flags=CardOnly|Body},
        {.Op=Op::ComboSweep, .Name=TEXT("combo_sweep"), .Flags=CardOnly|Body},
        {.Op=Op::ComboCast, .Name=TEXT("combo_cast"), .Flags=CardOnly|Body},
        {.Op=Op::SpeedFactor, .Name=TEXT("speed_factor"), .Flags=CardOnly|Body},
        {.Op=Op::HitGrowth, .Name=TEXT("hit_growth"), .Flags=CardOnly|Body},
        {.Op=Op::ControlAmp, .Name=TEXT("control_amp"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::Reshape, .Name=TEXT("reshape"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::ShieldSpend, .Name=TEXT("shield_spend"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::RecentCastAmp, .Name=TEXT("recent_cast_amp"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::DashRam, .Name=TEXT("dash_ram"), .Flags=CardOnly|Body},
        {.Op=Op::Tally, .Name=TEXT("tally"), .Flags=CardOnly|Body},
        {.Op=Op::BrainSpeed, .Name=TEXT("brain_speed"), .Flags=CardOnly|Body},
        {.Op=Op::SpellbladeEcho, .Name=TEXT("spellblade_echo"), .Flags=CardOnly|Body},
        {.Op=Op::HeavyMallet, .Name=TEXT("heavy_mallet"), .Flags=CardOnly|Body},
        // Carried by: what it strikes, by the distance it travelled: a dash crashes into the first body it meets (each one it
        // passes with 糖葫芦); a leap strikes where it lands.
        {.Op=Op::ProjectileFlightAmp, .Name=TEXT("projectile_flight_amp"), .Flags=CardOnly|BuildModifier|Body, .CarriedBy=K(Flight)|K(Knock)|K(Bag)|K(Dash)|K(Leap)},
        {.Op=Op::EagleStance, .Name=TEXT("eagle_stance"), .Flags=CardOnly|Body},
        {.Op=Op::RunawayTrain, .Name=TEXT("runaway_train"), .Flags=CardOnly|Body},
        {.Op=Op::SkateBlade, .Name=TEXT("skate_blade"), .Flags=CardOnly|Body},
        {.Op=Op::TonnageCrush, .Name=TEXT("tonnage_crush"), .Flags=CardOnly|Body},
        {.Op=Op::HulkingPresence, .Name=TEXT("hulking_presence"), .Flags=CardOnly|Body},
        {.Op=Op::IronHedgehog, .Name=TEXT("iron_hedgehog"), .Flags=CardOnly|Body},
        {.Op=Op::FuelTheFire, .Name=TEXT("fuel_the_fire"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::RogueWorks, .Name=TEXT("rogue_works"), .Flags=CardOnly|Body},
        {.Op=Op::MartialScholar, .Name=TEXT("martial_scholar"), .Flags=CardOnly|Body},
        {.Op=Op::CraftCost, .Name=TEXT("craft_cost"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::Heal, .Name=TEXT("heal"), .Flags=Payload|BuildPayload, .Clauses=C(SelfGain)},
        {.Op=Op::DeliveryAmp, .Name=TEXT("delivery_amp"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::BagBurst, .Name=TEXT("bag_burst"), .Flags=CardOnly|Body},
        {.Op=Op::CritHeal, .Name=TEXT("crit_heal"), .Flags=CardOnly|Body},
        {.Op=Op::ArmorToAd, .Name=TEXT("armor_to_ad"), .Flags=CardOnly|Body},
        // A swap trades places with the one body a unit or a flight strikes first; an area has no single body.
        {.Op=Op::Swap, .Name=TEXT("swap"), .Flags=Payload|BuildPayload, .Deliveries=M(Unit)|M(DirectionProjectile)},
        {.Op=Op::Cleanse, .Name=TEXT("cleanse"), .Flags=Payload|BuildPayload},
        {.Op=Op::HpDamage, .Name=TEXT("hp_damage"), .Flags=Payload|BuildPayload, .Clauses=C(Damage)},
        {.Op=Op::HitRefund, .Name=TEXT("hit_refund"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::StatScale, .Name=TEXT("stat_scale"), .Flags=CardOnly|BuildModifier},
        // A flight's shape and carry need a flight.
        {.Op=Op::Flight, .Name=TEXT("flight"), .Flags=Payload|CardOnly|BuildModifier, .Deliveries=M(DirectionProjectile)},
        // Carried by: a flight, a knocked body or a kicked bag turns back at its end; a dash, a leap or a recoil travels back to
        // where it started.
        {.Op=Op::ProjectileReturn, .Name=TEXT("projectile_return"), .Flags=Payload|CardOnly|BuildModifier, .CarriedBy=K(Flight)|K(Knock)|K(Bag)|K(Dash)|K(Leap)|K(Recoil)},
        // Carried by: a flight or a kicked bag turns off a wall; a knocked body rebounds off one (a wall the skill raises bounces
        // both).
        {.Op=Op::WallBounce, .Name=TEXT("wall_bounce"), .Flags=Payload|CardOnly|BuildModifier, .CarriedBy=K(Flight)|K(Bag)},
        {.Op=Op::ReflectStance, .Name=TEXT("reflect_stance"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::DisplaceResist, .Name=TEXT("displace_resist"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::Bleed, .Name=TEXT("bleed"), .Flags=Payload|CardOnly|BuildModifier, .Clauses=C(Damage)},
        {.Op=Op::ControlGuard, .Name=TEXT("control_guard"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::AllIn, .Name=TEXT("all_in"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::SlideOn, .Name=TEXT("slide_on"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::LockBreak, .Name=TEXT("lock_break"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::ImpactMagic, .Name=TEXT("impact_magic"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::TallyDouble, .Name=TEXT("tally_double"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::PushCrash, .Name=TEXT("push_crash"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::PushTransfer, .Name=TEXT("push_transfer"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::PushRebound, .Name=TEXT("push_rebound"), .Flags=Payload|CardOnly|BuildModifier, .CarriedBy=K(Knock)|K(Bag)},
        // A tether ties the one body a unit or a flight strikes first.
        {.Op=Op::Tether, .Name=TEXT("tether"), .Flags=Payload|CardOnly|BuildModifier, .Deliveries=M(Unit)|M(DirectionProjectile)},
        // A fan splits a flight, or a ground impact into three landings around the throw.
        {.Op=Op::ProjectileFan, .Name=TEXT("projectile_fan"), .Flags=Payload|CardOnly|BuildModifier, .Deliveries=M(DirectionProjectile)|M(GroundPoint)},
        // A tape lies across a ground point or a locked target's feet, or along a flight's aim from the caster's foot.
        {.Op=Op::Tape, .Name=TEXT("tape"), .Flags=Payload|CardOnly|BuildModifier, .Deliveries=M(Unit)|M(DirectionProjectile)|M(GroundPoint), .Clauses=C(Creation)|C(Zone), .Area=EFields::Length},
        // A demolition sets off the creations its release strikes; a locked release strikes a body only.
        {.Op=Op::Demolish, .Name=TEXT("demolish"), .Flags=Payload|CardOnly|BuildModifier, .Deliveries=M(Self)|M(DirectionProjectile)|M(GroundPoint)},
        {.Op=Op::EscortBag, .Name=TEXT("escort_bag"), .Flags=Payload|CardOnly|BuildModifier, .Area=EFields::Radius},
        // A leap needs somewhere to land: the ground point, or beside a locked target.
        {.Op=Op::Leap, .Name=TEXT("leap"), .Flags=Payload|CardOnly|BuildModifier, .Deliveries=M(Unit)|M(GroundPoint), .Clauses=C(SelfMove), .Host=H(SelfMove)|H(Ram), .Carrier=K(Leap)},
        {.Op=Op::Flop, .Name=TEXT("flop"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::LowHpAmp, .Name=TEXT("low_hp_amp"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::GroundMark, .Name=TEXT("ground_mark"), .Flags=Payload|CardOnly|BuildModifier, .Clauses=C(Zone)|C(Element)},
        {.Op=Op::Charge, .Name=TEXT("charge"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::ShieldStore, .Name=TEXT("shield_store"), .Flags=Payload|CardOnly|BuildModifier, .Area=EFields::Radius},
        {.Op=Op::ZoneAttach, .Name=TEXT("zone_attach"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::CreationBurst, .Name=TEXT("creation_burst"), .Flags=Payload|CardOnly|BuildModifier, .Area=EFields::Radius},
        {.Op=Op::ShareYield, .Name=TEXT("share_yield"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::LinkLine, .Name=TEXT("link_line"), .Flags=Payload|CardOnly|BuildModifier, .Clauses=C(Creation)|C(Anchor)|C(Zone), .Area=EFields::Radius},
        {.Op=Op::Tab, .Name=TEXT("tab"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::BlinkBack, .Name=TEXT("blink_back"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::HomeTurf, .Name=TEXT("home_turf"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::ProjectileCarry, .Name=TEXT("projectile_carry"), .Flags=Payload|CardOnly|BuildModifier, .Deliveries=M(DirectionProjectile)},
        {.Op=Op::ShieldDamage, .Name=TEXT("shield_damage"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::ChaseSteal, .Name=TEXT("chase_steal"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::ElementHandoff, .Name=TEXT("element_handoff"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::Juggle, .Name=TEXT("juggle"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::BulkShove, .Name=TEXT("bulk_shove"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::HpPaidDamage, .Name=TEXT("hp_paid_damage"), .Flags=CardOnly|BuildModifier},
    };
#undef M
#undef C
#undef H
#undef K
}

TConstArrayView<LDEffectOps::FFacts> LDEffectOps::All()
{
    return LDEffectOpsDetail::Table;
}

const LDEffectOps::FFacts& LDEffectOps::Of(ELDDemoEffectOp Op)
{
    // Row index by native id (-1: no row).
    static const TArray<int16> Index = []
    {
        TArray<int16> Out;
        for (int32 Row = 0; Row < UE_ARRAY_COUNT(LDEffectOpsDetail::Table); ++Row)
        {
            const int32 RowId = int32(LDEffectOpsDetail::Table[Row].Op);
            while (Out.Num() <= RowId) { Out.Add(-1); }
            Out[RowId] = int16(Row);
        }
        return Out;
    }();
    static const FFacts None{};
    const int32 Id = int32(Op);
    return Index.IsValidIndex(Id) && Index[Id] >= 0 ? LDEffectOpsDetail::Table[Index[Id]] : None;
}

const LDEffectOps::FFacts* LDEffectOps::Find(FStringView Name)
{
    for (const FFacts& Facts : LDEffectOpsDetail::Table)
    {
        if (Name.Equals(Facts.Name, ESearchCase::CaseSensitive)) { return &Facts; }
    }
    return nullptr;
}
