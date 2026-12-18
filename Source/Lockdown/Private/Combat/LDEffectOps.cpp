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
        {.Op=Op::EmpowerBasic, .Name=TEXT("empower_basic"), .Flags=CardToo|Body|CustomFields},
        {.Op=Op::Thorns, .Name=TEXT("thorns"), .Flags=CardOnly|Body},
        {.Op=Op::TriggeredShield, .Name=TEXT("triggered_shield"), .Flags=CardOnly|Body|CustomFields},
        {.Op=Op::DispelSlow, .Name=TEXT("dispel_slow"), .Flags=Payload|BuildPayload},
        {.Op=Op::Knockback, .Name=TEXT("knockback"), .Flags=Payload|BuildPayload, .Clauses=C(Displace), .Carrier=K(Knock)},
        {.Op=Op::Zone, .Name=TEXT("zone"), .Flags=Payload|ZoneRow|BuildPayload, .Clauses=C(Zone)|C(Creation)|C(Anchor), .Area=EFields::Radius},
        {.Op=Op::ZoneSlow, .Name=TEXT("zone_slow"), .Flags=Payload|ZoneRow|BuildPayload, .Clauses=C(Slow)},
        {.Op=Op::ZoneDamage, .Name=TEXT("zone_damage"), .Flags=Payload|ZoneRow|BuildPayload, .Clauses=C(Damage)},
        {.Op=Op::Breach, .Name=TEXT("breach"), .Flags=Payload|CardToo|BuildPayload|Body},
        {.Op=Op::Burn, .Name=TEXT("burn"), .Flags=Payload|CardToo|BuildPayload, .Clauses=C(Element)|C(Burn)},
        {.Op=Op::ZoneBurn, .Name=TEXT("zone_burn"), .Flags=Payload|ZoneRow|BuildPayload, .Clauses=C(Element)|C(Burn)},
        {.Op=Op::GroundImpact, .Name=TEXT("ground_impact"), .Flags=CustomFields, .Area=EFields::Ringed},
        {.Op=Op::ContactTrap, .Name=TEXT("contact_trap"), .Flags=Payload|BuildPayload|CustomFields, .Clauses=C(Trap)|C(Creation)|C(Anchor)|C(Zone), .Area=EFields::Ringed},
        {.Op=Op::Wet, .Name=TEXT("wet"), .Flags=Payload|BuildPayload, .Clauses=C(Element)},
        {.Op=Op::Electrify, .Name=TEXT("electrify"), .Flags=Payload|BuildPayload, .Clauses=C(Element)},
        // A chain starts from the unit a targeted release strikes or the first body a flight strikes.
        {.Op=Op::ChainBounce, .Name=TEXT("chain_bounce"), .Flags=Payload|BuildPayload, .Deliveries=M(Unit)|M(DirectionProjectile), .Area=EFields::Radius},
        {.Op=Op::ZoneWet, .Name=TEXT("zone_wet"), .Flags=Payload|ZoneRow|BuildPayload, .Clauses=C(Element)},
        {.Op=Op::BasicElement, .Name=TEXT("basic_element"), .Flags=CardOnly|CustomFields},
        {.Op=Op::IdleReadyAmp, .Name=TEXT("idle_ready_amp"), .Flags=CardOnly},
        {.Op=Op::KnockbackImpact, .Name=TEXT("knockback_impact"), .Flags=CardOnly|Body|CustomFields},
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
        {.Op=Op::SelfBuff, .Name=TEXT("self_buff"), .Flags=Payload|BuildPayload|CustomFields, .Clauses=C(SelfGain)},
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
        {.Op=Op::SkillElement, .Name=TEXT("skill_element"), .Flags=CardOnly|BuildModifier|CustomFields},
        {.Op=Op::DashContactReset, .Name=TEXT("dash_contact_reset"), .Flags=CardOnly|Body},
        {.Op=Op::DashSplit, .Name=TEXT("dash_split"), .Flags=CardOnly|Body},
        {.Op=Op::DashPhase, .Name=TEXT("dash_phase"), .Flags=CardOnly|Body},
        {.Op=Op::TakedownReset, .Name=TEXT("takedown_reset"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::LastStand, .Name=TEXT("last_stand"), .Flags=CardOnly|Body},
        {.Op=Op::ReactionMomentum, .Name=TEXT("reaction_momentum"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::ReactionElement, .Name=TEXT("reaction_element"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::SkillCrit, .Name=TEXT("skill_crit"), .Flags=CardOnly|Body|CustomFields},
        {.Op=Op::LifestealSkills, .Name=TEXT("lifesteal_skills"), .Flags=CardOnly|Body},
        {.Op=Op::ArmorToHp, .Name=TEXT("armor_to_hp"), .Flags=CardOnly|Body},
        {.Op=Op::OverhealShield, .Name=TEXT("overheal_shield"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::MissingHpAttackSpeed, .Name=TEXT("missing_hp_attack_speed"), .Flags=CardOnly|Body},
        {.Op=Op::HasteMomentum, .Name=TEXT("haste_momentum"), .Flags=CardOnly|Body},
        {.Op=Op::KillGrowth, .Name=TEXT("kill_growth"), .Flags=CardOnly|Body|CustomFields},
        {.Op=Op::ControlGrowth, .Name=TEXT("control_growth"), .Flags=CardOnly|Body|CustomFields},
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
        {.Op=Op::SpeedFactor, .Name=TEXT("speed_factor"), .Flags=CardOnly|Body|CustomFields},
        {.Op=Op::HitGrowth, .Name=TEXT("hit_growth"), .Flags=CardOnly|Body|CustomFields},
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
        {.Op=Op::SkateBlade, .Name=TEXT("skate_blade"), .Flags=CardOnly|Body|CustomFields},
        {.Op=Op::TonnageCrush, .Name=TEXT("tonnage_crush"), .Flags=CardOnly|Body},
        {.Op=Op::HulkingPresence, .Name=TEXT("hulking_presence"), .Flags=CardOnly|Body},
        {.Op=Op::IronHedgehog, .Name=TEXT("iron_hedgehog"), .Flags=CardOnly|Body},
        {.Op=Op::FuelTheFire, .Name=TEXT("fuel_the_fire"), .Flags=CardOnly|BuildModifier|Body},
        {.Op=Op::RogueWorks, .Name=TEXT("rogue_works"), .Flags=CardOnly|Body},
        {.Op=Op::MartialScholar, .Name=TEXT("martial_scholar"), .Flags=CardOnly|Body},
        {.Op=Op::CraftCost, .Name=TEXT("craft_cost"), .Flags=CardOnly|BuildModifier|CustomFields},
        {.Op=Op::Heal, .Name=TEXT("heal"), .Flags=Payload|BuildPayload, .Clauses=C(SelfGain)},
        {.Op=Op::DeliveryAmp, .Name=TEXT("delivery_amp"), .Flags=CardOnly|BuildModifier|Body|CustomFields},
        {.Op=Op::BagBurst, .Name=TEXT("bag_burst"), .Flags=CardOnly|Body},
        {.Op=Op::CritHeal, .Name=TEXT("crit_heal"), .Flags=CardOnly|Body},
        {.Op=Op::ArmorToAd, .Name=TEXT("armor_to_ad"), .Flags=CardOnly|Body},
        // A swap trades places with the one body a unit or a flight strikes first; an area has no single body.
        {.Op=Op::Swap, .Name=TEXT("swap"), .Flags=Payload|BuildPayload, .Deliveries=M(Unit)|M(DirectionProjectile)},
        {.Op=Op::Cleanse, .Name=TEXT("cleanse"), .Flags=Payload|BuildPayload},
        {.Op=Op::HpDamage, .Name=TEXT("hp_damage"), .Flags=Payload|CardToo|BuildPayload|Body, .Clauses=C(Damage)},
        {.Op=Op::HitRefund, .Name=TEXT("hit_refund"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::StatScale, .Name=TEXT("stat_scale"), .Flags=CardOnly|BuildModifier|CustomFields},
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
        {.Op=Op::Bleed, .Name=TEXT("bleed"), .Flags=Payload|CardOnly|BuildModifier|Body, .Clauses=C(Damage)},
        {.Op=Op::ControlGuard, .Name=TEXT("control_guard"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::AllIn, .Name=TEXT("all_in"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::SlideOn, .Name=TEXT("slide_on"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::LockBreak, .Name=TEXT("lock_break"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::ImpactMagic, .Name=TEXT("impact_magic"), .Flags=Payload|CardOnly|BuildModifier},
        {.Op=Op::TallyDouble, .Name=TEXT("tally_double"), .Flags=Payload|CardOnly|BuildModifier|Body},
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
        // Phase 2E 动作化 build cards (LDCombatCards2E.cpp).
        {.Op=Op::RapidFire, .Name=TEXT("rapid_fire"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::SweetSpot, .Name=TEXT("sweet_spot"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::HeadOn, .Name=TEXT("head_on"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::HpLead, .Name=TEXT("hp_lead"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::GuardRebound, .Name=TEXT("guard_rebound"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::CrowdSurge, .Name=TEXT("crowd_surge"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::QuickWit, .Name=TEXT("quick_wit"), .Flags=CardOnly|BuildModifier},
        // Recipe-only effects (LDCombatRecipes.cpp).
        {.Op=Op::LeashHaste, .Name=TEXT("leash_haste"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::CatchRefund, .Name=TEXT("catch_refund"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::TabHeal, .Name=TEXT("tab_heal"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::JuggleRefund, .Name=TEXT("juggle_refund"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::StanceBurst, .Name=TEXT("stance_burst"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::BurstAgain, .Name=TEXT("burst_again"), .Flags=CardOnly|BuildModifier},
        {.Op=Op::BodyRebound, .Name=TEXT("body_rebound"), .Flags=CardOnly|Body},
        {.Op=Op::IceDash, .Name=TEXT("ice_dash"), .Flags=CardOnly|Body},
    };
#undef M
#undef C
#undef H
#undef K

    using D = FLDDemoEffectDefinition;
    using enum EFieldKind;
    // The data fields of every op without CustomFields, grouped by op in native id order, each op's in the importer's read
    // order; an op with no rows has no data fields. DemoContent.py reads these rows (one per line) for the schema check, its
    // bounds check and the native fixture export. Rules between fields stay in the importer (EffectRules).
    constexpr FFieldRow FieldTable[] = {
        {.Op=Op::Damage, .Key=TEXT("base"), .Unit=Points, .Fixed=&D::BaseP2},
        {.Op=Op::Damage, .Key=TEXT("ap_ratio"), .Unit=Multiplier, .Fixed=&D::APRatioBp},
        {.Op=Op::Damage, .Key=TEXT("resist_ratio"), .Unit=Multiplier, .bOptional=true, .Fixed=&D::ResistRatioBp},
        {.Op=Op::Damage, .Key=TEXT("ad_ratio"), .Unit=Multiplier, .Fixed=&D::ADRatioBp},
        {.Op=Op::Damage, .Key=TEXT("max_hp_ratio"), .Unit=Multiplier, .Fixed=&D::MaxHPRatioBp},
        {.Op=Op::Damage, .Key=TEXT("monster_multiplier"), .Unit=Multiplier, .bOptional=true, .Min=10001, .Fixed=&D::CostRatioBp},
        {.Op=Op::Shield, .Key=TEXT("base"), .Unit=Hp, .Fixed=&D::BaseP2},
        {.Op=Op::Shield, .Key=TEXT("ap_ratio"), .Unit=Multiplier, .Fixed=&D::APRatioBp},
        {.Op=Op::Shield, .Key=TEXT("resist_ratio"), .Unit=Multiplier, .bOptional=true, .Fixed=&D::ResistRatioBp},
        {.Op=Op::Shield, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Shield, .Key=TEXT("ad_ratio"), .Unit=Multiplier, .bOptional=true, .Fixed=&D::ADRatioBp},
        {.Op=Op::Shield, .Key=TEXT("max_hp_ratio"), .Unit=Probability, .bOptional=true, .Max=10000, .Fixed=&D::MaxHPRatioBp},
        // 揍人续命 (Phase 2E): a contender's third primary punch heals its puncher MaxHPRatioBp of its own max HP (SecondaryRatioBp
        // of that against a body that is not a contender); never a share of the damage, so a crit does not grow it.
        {.Op=Op::Lifesteal, .Key=TEXT("max_hp_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::MaxHPRatioBp},
        {.Op=Op::Lifesteal, .Key=TEXT("monster_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::SecondaryRatioBp},
        // A build card's forward dash (the innate D dash is projected from character.dash, not parsed here).
        // A backward dash goes against the aim.
        {.Op=Op::Dash, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::Dash, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Dash, .Key=TEXT("ghost"), .Unit=PositiveSec, .bOptional=true, .Min=1, .Fixed=&D::ExtraDurationMs},
        {.Op=Op::Dash, .Key=TEXT("backward"), .Unit=Flag, .bOptional=true, .Bool=&D::bReverse},
        // A slow always leaves some move speed; the projection clamps the rest to STAT.MoveSpeed.Min.
        {.Op=Op::Slow, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        {.Op=Op::Slow, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::SelfArea, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::Stun, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // Y01 reflects RatioBp of a direct hit; A11/K13 ride along their hit with one stat ratio.
        {.Op=Op::Thorns, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        // DispelSlow, Swap, Cleanse (no fields): a build card's position swap (the first body its release strikes) and full
        // cleanse of its caster.
        // A push along the caster-to-target direction; a block ends it early, stunning for wall_stun when a branch names one.
        {.Op=Op::Knockback, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::Knockback, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Knockback, .Key=TEXT("wall_stun"), .Unit=PositiveSec, .bOptional=true, .Min=1, .Fixed=&D::ExtraDurationMs},
        {.Op=Op::Zone, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::Zone, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Zone, .Key=TEXT("interval"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        {.Op=Op::Zone, .Key=TEXT("delay"), .Unit=Sec, .Fixed=&D::DelayMs},
        {.Op=Op::Zone, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=20, .Int=&D::Count},
        // #198: every IntervalMs from the zone's start, the enemies inside are slowed by RatioBp for DurationMs.
        {.Op=Op::ZoneSlow, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        {.Op=Op::ZoneSlow, .Key=TEXT("interval"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        {.Op=Op::ZoneSlow, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::ZoneDamage, .Key=TEXT("base"), .Unit=Points, .Fixed=&D::BaseP2},
        {.Op=Op::ZoneDamage, .Key=TEXT("ad_ratio"), .Unit=Multiplier, .Fixed=&D::ADRatioBp},
        {.Op=Op::ZoneDamage, .Key=TEXT("ap_ratio"), .Unit=Multiplier, .Fixed=&D::APRatioBp},
        // stacks: per hit of an active; basic_stacks: per primary basic hit of a card, never both.
        {.Op=Op::Breach, .Key=TEXT("stacks"), .Unit=Count, .bOptional=true, .Min=1, .Max=10, .Int=&D::Count},
        {.Op=Op::Breach, .Key=TEXT("basic_stacks"), .Unit=Count, .bOptional=true, .Min=1, .Max=10, .Int=&D::BasicCount},
        {.Op=Op::Burn, .Key=TEXT("stacks"), .Unit=Count, .bOptional=true, .Min=1, .Max=10, .Int=&D::Count},
        {.Op=Op::Burn, .Key=TEXT("basic_stacks"), .Unit=Count, .bOptional=true, .Min=1, .Max=10, .Int=&D::BasicCount},
        {.Op=Op::ZoneBurn, .Key=TEXT("stacks"), .Unit=Count, .Min=1, .Max=10, .Int=&D::Count},
        {.Op=Op::ZoneBurn, .Key=TEXT("interval"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        {.Op=Op::ChainBounce, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=16, .Int=&D::Count},
        {.Op=Op::ChainBounce, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::ChainBounce, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        {.Op=Op::ChainBounce, .Key=TEXT("interval"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        {.Op=Op::IdleReadyAmp, .Key=TEXT("interval"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        {.Op=Op::IdleReadyAmp, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::SkillLifesteal, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::ProjectilePierce, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=24, .Int=&D::Count},
        {.Op=Op::ProjectilePierce, .Key=TEXT("damage_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::MultiplierBp},
        {.Op=Op::HitHasteOther, .Key=TEXT("cooldown"), .Unit=PositiveSec, .Min=1, .Fixed=&D::AmountMs},
        {.Op=Op::SetupMark, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::SetupMark, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::ReactionHaste, .Key=TEXT("cooldown"), .Unit=PositiveSec, .Min=1, .Fixed=&D::AmountMs},
        // Branch term: two pulled bodies that meet each take this damage.
        // A build card's pull gathers toward its impact, creation or self area instead of the caster.
        {.Op=Op::Pull, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::Pull, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Pull, .Key=TEXT("min_distance"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::Pull, .Key=TEXT("base"), .Unit=Points, .bOptional=true, .Fixed=&D::BaseP2},
        {.Op=Op::Pull, .Key=TEXT("ad_ratio"), .Unit=Multiplier, .bOptional=true, .Fixed=&D::ADRatioBp},
        {.Op=Op::Pull, .Key=TEXT("center"), .Unit=Flag, .bOptional=true, .Bool=&D::bCenterOnly},
        {.Op=Op::MomentumGain, .Key=TEXT("momentum"), .Unit=Momentum, .Min=1, .Fixed=&D::BaseP2},
        {.Op=Op::MomentumGain, .Key=TEXT("center"), .Unit=Flag, .bOptional=true, .Bool=&D::bCenterOnly},
        {.Op=Op::MomentumSteal, .Key=TEXT("momentum"), .Unit=Momentum, .Min=1, .Fixed=&D::BaseP2},
        {.Op=Op::MomentumSteal, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::MultiplierBp},
        {.Op=Op::MomentumSteal, .Key=TEXT("delay"), .Unit=PositiveSec, .bOptional=true, .Min=1, .Fixed=&D::DelayMs},
        {.Op=Op::MomentumSteal, .Key=TEXT("free_cast"), .Unit=PositiveSec, .bOptional=true, .Min=1, .Fixed=&D::ExtraDurationMs},
        {.Op=Op::DashBack, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::DashBack, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::DashBack, .Key=TEXT("as_dash"), .Unit=Flag, .bOptional=true, .Bool=&D::bAsDash},
        // Y06 scales with its holder's max HP instead of AP.
        {.Op=Op::ShieldBurstBreak, .Key=TEXT("base"), .Unit=Points, .Fixed=&D::BaseP2},
        {.Op=Op::ShieldBurstBreak, .Key=TEXT("ap_ratio"), .Unit=Multiplier, .Fixed=&D::APRatioBp},
        {.Op=Op::ShieldBurstBreak, .Key=TEXT("max_hp_ratio"), .Unit=Probability, .bOptional=true, .Fixed=&D::MaxHPRatioBp},
        {.Op=Op::ShieldBurstBreak, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::ComboMomentum, .Key=TEXT("momentum"), .Unit=Momentum, .Min=1, .Fixed=&D::LimitP2},
        {.Op=Op::BasicCooldownCut, .Key=TEXT("cooldown"), .Unit=PositiveSec, .Min=1, .Fixed=&D::AmountMs},
        {.Op=Op::ComboKnockback, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::ComboKnockback, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::ComboDouble, .Key=TEXT("damage_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::MultiplierBp},
        // A09: attack speed past ExtraDistanceCm attacks/s (its threshold) turns into extra-strike chance.
        {.Op=Op::OvercapExtraHit, .Key=TEXT("threshold"), .Unit=AttackRate, .Rational=&D::ExtraDistanceCm},
        {.Op=Op::OvercapExtraHit, .Key=TEXT("step"), .Unit=AttackRate, .Rational=&D::StepRate},
        {.Op=Op::OvercapExtraHit, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::BasicApRider, .Key=TEXT("ap_ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::APRatioBp},
        // The holder keeps the stacks while the target stays within RadiusCm (none: only DurationMs after the last hit).
        {.Op=Op::FocusAttackSpeed, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::FocusAttackSpeed, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::FocusAttackSpeed, .Key=TEXT("max_stacks"), .Unit=Count, .Min=1, .Max=100, .Int=&D::Count},
        {.Op=Op::FocusAttackSpeed, .Key=TEXT("radius"), .Unit=Cm, .bOptional=true, .Rational=&D::RadiusCm},
        {.Op=Op::SkillHitMomentum, .Key=TEXT("momentum"), .Unit=Momentum, .Min=1, .Fixed=&D::LimitP2},
        {.Op=Op::AutoRecast, .Key=TEXT("damage_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::MultiplierBp},
        {.Op=Op::AutoRecast, .Key=TEXT("delay"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DelayMs},
        {.Op=Op::SkillDamageFactor, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::HpCost, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::SkillAdRider, .Key=TEXT("ad_ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::ADRatioBp},
        {.Op=Op::SkillGrowth, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::DashSplit, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::DashSplit, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::LastStand, .Key=TEXT("threshold"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        {.Op=Op::LastStand, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::ReactionMomentum, .Key=TEXT("momentum"), .Unit=Momentum, .Min=1, .Fixed=&D::LimitP2},
        {.Op=Op::ReactionElement, .Key=TEXT("relay"), .Unit=Flag, .bOptional=true, .Bool=&D::bRelay},
        {.Op=Op::ArmorToHp, .Key=TEXT("max_hp"), .Unit=Hp, .Min=1, .Fixed=&D::BaseP2},
        // Healing overflow and direct damage share this capped shield operation.
        {.Op=Op::OverhealShield, .Key=TEXT("cap_ratio"), .Unit=Probability, .bOptional=true, .Min=1, .Max=10000, .Fixed=&D::MultiplierBp},
        {.Op=Op::OverhealShield, .Key=TEXT("damage_ratio"), .Unit=Multiplier, .bOptional=true, .Min=1, .Max=30000, .Fixed=&D::RatioBp},
        {.Op=Op::OverhealShield, .Key=TEXT("shield_cap"), .Unit=Probability, .bOptional=true, .Min=1, .Max=10000, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::OverhealShield, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::MissingHpAttackSpeed, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::HasteMomentum, .Key=TEXT("haste"), .Unit=Points, .Min=1, .Fixed=&D::BaseP2},
        {.Op=Op::HasteMomentum, .Key=TEXT("momentum"), .Unit=Momentum, .Min=1, .Fixed=&D::LimitP2},
        {.Op=Op::IdleCharge, .Key=TEXT("interval"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        {.Op=Op::IdleCharge, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::IdleCharge, .Key=TEXT("max_stacks"), .Unit=Count, .Min=1, .Max=100, .Int=&D::Count},
        {.Op=Op::ElementAura, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        // ElementKeep (no fields): the elements its host applies stay on their body through the reactions they take part in.
        // A reaction its host triggers splashes RatioBp of its primary damage over RadiusCm.
        {.Op=Op::ReactionFactor, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::ReactionFactor, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::BurnCap, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=100, .Int=&D::Count},
        // An own cut and duration (S21 A1, N3 B1); absent = the approved COMBAT.Rot* terms.
        {.Op=Op::Rot, .Key=TEXT("ratio"), .Unit=Probability, .bOptional=true, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        {.Op=Op::Rot, .Key=TEXT("duration"), .Unit=PositiveSec, .bOptional=true, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::DashIce, .Key=TEXT("width"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::DashIce, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::GroundGrowth, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::GroundGrowth, .Key=TEXT("interval"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        // N4: life (BaseP2 + LimitP2 per level, times RatioBp when set), body radius (DistanceCm), blast radius (RadiusCm),
        // the live count (Count) and its length as a wall (ExtraDistanceCm, 0 = a block).
        {.Op=Op::Bag, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Bag, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=2, .Int=&D::Count},
        {.Op=Op::Bag, .Key=TEXT("hp_base"), .Unit=Hp, .Min=1, .Fixed=&D::BaseP2},
        {.Op=Op::Bag, .Key=TEXT("hp_per_level"), .Unit=Hp, .Fixed=&D::LimitP2},
        {.Op=Op::Bag, .Key=TEXT("hp_ratio"), .Unit=Probability, .bOptional=true, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        // Phase 4 筑墙: the wall's life adds this share of its caster's max HP (LDSkillCraft::BagLifeP2).
        {.Op=Op::Bag, .Key=TEXT("max_hp_ratio"), .Unit=Probability, .bOptional=true, .Min=1, .Max=10000, .Fixed=&D::MaxHPRatioBp},
        {.Op=Op::Bag, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::Bag, .Key=TEXT("size"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::Bag, .Key=TEXT("length"), .Unit=Cm, .bOptional=true, .Rational=&D::ExtraDistanceCm},
        // A05: range bonus DistanceCm, flight speed ExtraDistanceCm (cm per second), body radius RadiusCm.
        {.Op=Op::BasicProjectile, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::BasicProjectile, .Key=TEXT("speed"), .Unit=Speed, .Rational=&D::ExtraDistanceCm},
        {.Op=Op::BasicProjectile, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::ComboSweep, .Key=TEXT("angle"), .Unit=Angle, .Rational=&D::AngleDegrees},
        {.Op=Op::ComboSweep, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        // ComboCast (no fields): a third-step hit releases the skill the card names, free at CARDS.FistSkillShare.
        {.Op=Op::ControlAmp, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::ControlAmp, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // K07 area MultiplierBp (x), K10 range RatioBp (+) and far DistanceCm + far_ratio SecondaryRatioBp, K11 control
        // CostRatioBp (+).
        {.Op=Op::Reshape, .Key=TEXT("area"), .Unit=Multiplier, .bOptional=true, .Min=10001, .Fixed=&D::MultiplierBp},
        {.Op=Op::Reshape, .Key=TEXT("range"), .Unit=Multiplier, .bOptional=true, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::Reshape, .Key=TEXT("far_ratio"), .Unit=Multiplier, .bOptional=true, .Min=1, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::Reshape, .Key=TEXT("control"), .Unit=Multiplier, .bOptional=true, .Min=1, .Fixed=&D::CostRatioBp},
        {.Op=Op::Reshape, .Key=TEXT("far"), .Unit=Cm, .bOptional=true, .Rational=&D::DistanceCm},
        {.Op=Op::ShieldSpend, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::RecentCastAmp, .Key=TEXT("interval"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        {.Op=Op::RecentCastAmp, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        // D07: dash distance +RatioBp; each contact takes BaseP2 + ADRatioBp x AD and a DistanceCm/DurationMs push.
        {.Op=Op::DashRam, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::DashRam, .Key=TEXT("base"), .Unit=Points, .Fixed=&D::BaseP2},
        {.Op=Op::DashRam, .Key=TEXT("ad_ratio"), .Unit=Multiplier, .Fixed=&D::ADRatioBp},
        {.Op=Op::DashRam, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::DashRam, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Tally, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=100, .Int=&D::Count},
        {.Op=Op::Tally, .Key=TEXT("base"), .Unit=Points, .Min=1, .Fixed=&D::BaseP2},
        {.Op=Op::Tally, .Key=TEXT("ap_ratio"), .Unit=Multiplier, .Fixed=&D::APRatioBp},
        {.Op=Op::Tally, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::BrainSpeed, .Key=TEXT("ap_step"), .Unit=Points, .Min=1, .Fixed=&D::LimitP2},
        {.Op=Op::BrainSpeed, .Key=TEXT("attack_speed_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::BrainSpeed, .Key=TEXT("haste_step"), .Unit=Count, .Min=1, .Max=1000, .Int=&D::Count},
        {.Op=Op::BrainSpeed, .Key=TEXT("base"), .Unit=Points, .Min=1, .Fixed=&D::BaseP2},
        {.Op=Op::SpellbladeEcho, .Key=TEXT("charges"), .Unit=Count, .Min=1, .Max=10, .Int=&D::Count},
        {.Op=Op::SpellbladeEcho, .Key=TEXT("ap_ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::SpellbladeEcho, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::SpellbladeEcho, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::HeavyMallet, .Key=TEXT("threshold"), .Unit=AttackRate, .Rational=&D::ExtraDistanceCm},
        {.Op=Op::HeavyMallet, .Key=TEXT("convert_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        // Phase 2E: the third punch's damage and push bonus stops at max_ratio; a third punch pinned on a wall stuns wall_stun.
        {.Op=Op::HeavyMallet, .Key=TEXT("max_ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::MultiplierBp},
        {.Op=Op::HeavyMallet, .Key=TEXT("wall_stun"), .Unit=PositiveSec, .Min=1, .Fixed=&D::ExtraDurationMs},
        {.Op=Op::ProjectileFlightAmp, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::ProjectileFlightAmp, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::ProjectileFlightAmp, .Key=TEXT("max_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::EagleStance, .Key=TEXT("delay"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DelayMs},
        {.Op=Op::EagleStance, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::EagleStance, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::RunawayTrain, .Key=TEXT("speed_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::RunawayTrain, .Key=TEXT("distance_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::RunawayTrain, .Key=TEXT("wall_refund"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::CostRatioBp},
        {.Op=Op::TonnageCrush, .Key=TEXT("max_hp_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::TonnageCrush, .Key=TEXT("monster_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::HulkingPresence, .Key=TEXT("hp_step"), .Unit=Hp, .Min=1, .Fixed=&D::LimitP2},
        {.Op=Op::HulkingPresence, .Key=TEXT("area_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::HulkingPresence, .Key=TEXT("knockback_cut"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::IronHedgehog, .Key=TEXT("resist_ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::FuelTheFire, .Key=TEXT("settle_duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::RogueWorks, .Key=TEXT("hp_share"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::RogueWorks, .Key=TEXT("base"), .Unit=Points, .Fixed=&D::BaseP2},
        {.Op=Op::RogueWorks, .Key=TEXT("ap_ratio"), .Unit=Multiplier, .Fixed=&D::APRatioBp},
        {.Op=Op::MartialScholar, .Key=TEXT("ad_threshold"), .Unit=Points, .Min=1, .Fixed=&D::LimitP2},
        {.Op=Op::MartialScholar, .Key=TEXT("ap_threshold"), .Unit=Count, .Min=1, .Max=1000, .Int=&D::Count},
        {.Op=Op::MartialScholar, .Key=TEXT("momentum_steal"), .Unit=Momentum, .Min=1, .Fixed=&D::BaseP2},
        {.Op=Op::MartialScholar, .Key=TEXT("skill_bonus"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::MartialScholar, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // A build card's heal of its caster at release: BaseP2 + APRatioBp + MaxHPRatioBp (own max HP), through HealBody.
        {.Op=Op::Heal, .Key=TEXT("base"), .Unit=Hp, .Fixed=&D::BaseP2},
        {.Op=Op::Heal, .Key=TEXT("ap_ratio"), .Unit=Multiplier, .bOptional=true, .Fixed=&D::APRatioBp},
        {.Op=Op::Heal, .Key=TEXT("max_hp_ratio"), .Unit=Probability, .bOptional=true, .Max=10000, .Fixed=&D::MaxHPRatioBp},
        // 回春 (Phase 2E): the release heals RatioBp of it at once; the rest follows when DurationMs pass without a direct hit
        // from another contender (FLDBodyCombatState::MendRestP2).
        {.Op=Op::Heal, .Key=TEXT("first_ratio"), .Unit=Probability, .bOptional=true, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        {.Op=Op::Heal, .Key=TEXT("window"), .Unit=PositiveSec, .bOptional=true, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::BagBurst, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::CritHeal, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::ArmorToAd, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        // A share of the struck body's max HP (MaxHPRatioBp) and current HP (RatioBp) joins the hit; LimitP2 caps it on a
        // body that is not a contender.
        {.Op=Op::HpDamage, .Key=TEXT("max_hp_ratio"), .Unit=Probability, .bOptional=true, .Min=1, .Max=10000, .Fixed=&D::MaxHPRatioBp},
        {.Op=Op::HpDamage, .Key=TEXT("ratio"), .Unit=Probability, .bOptional=true, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::HpDamage, .Key=TEXT("limit"), .Unit=Points, .Min=1, .Fixed=&D::LimitP2},
        // The share of its own remaining cooldown a build card's release returns on its first native hit; Phase 2E 点名换人:
        // SecondaryRatioBp instead when that hit (or a later one of the release) strikes a contender without the holder's mark,
        // at most once per IntervalMs per slot; every contender it strikes is marked for DurationMs.
        {.Op=Op::HitRefund, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        {.Op=Op::HitRefund, .Key=TEXT("fresh_ratio"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::HitRefund, .Key=TEXT("mark"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::HitRefund, .Key=TEXT("window"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        // A flight's shape factors (x1 = 10000 bp, below one slows or narrows): speed MultiplierBp, radius RatioBp, reach
        // SecondaryRatioBp; copies multiply.
        {.Op=Op::Flight, .Key=TEXT("speed_ratio"), .Unit=Multiplier, .bOptional=true, .Min=1000, .Max=100000, .Fixed=&D::MultiplierBp},
        {.Op=Op::Flight, .Key=TEXT("radius_ratio"), .Unit=Multiplier, .bOptional=true, .Min=1000, .Max=100000, .Fixed=&D::RatioBp},
        {.Op=Op::Flight, .Key=TEXT("range_ratio"), .Unit=Multiplier, .bOptional=true, .Min=1000, .Max=100000, .Fixed=&D::SecondaryRatioBp},
        // ProjectileReturn (no fields): a flight that flies back to its caster at the end of its reach.
        // A flight that bounces off blocking geometry Count times (copies add).
        {.Op=Op::WallBounce, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=8, .Int=&D::Count},
        // The caster reflects the enemy flights that reach it for DurationMs after the release (copies add).
        {.Op=Op::ReflectStance, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // Another body's forced displacement does not move the caster for DurationMs after the release (扎马步).
        {.Op=Op::DisplaceResist, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // A damage over time on the struck body: base + AD share in total, over Count ticks every IntervalMs.
        {.Op=Op::Bleed, .Key=TEXT("base"), .Unit=Points, .Fixed=&D::BaseP2},
        {.Op=Op::Bleed, .Key=TEXT("ad_ratio"), .Unit=Multiplier, .bOptional=true, .Fixed=&D::ADRatioBp},
        {.Op=Op::Bleed, .Key=TEXT("ticks"), .Unit=Count, .Min=1, .Max=16, .Int=&D::Count},
        {.Op=Op::Bleed, .Key=TEXT("interval"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        // The caster keeps RatioBp of the hard controls it takes for DurationMs after the release (the next Count of them,
        // every one without a count).
        {.Op=Op::ControlGuard, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        {.Op=Op::ControlGuard, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::ControlGuard, .Key=TEXT("count"), .Unit=Count, .bOptional=true, .Min=1, .Max=8, .Int=&D::Count},
        // The release pays the whole momentum bar and its package grows by the paid share of its cost, at most MultiplierBp.
        {.Op=Op::AllIn, .Key=TEXT("max_ratio"), .Unit=Multiplier, .Min=10001, .Max=100000, .Fixed=&D::MultiplierBp},
        // A pushed or pulled body slides DistanceCm further along the push after it.
        {.Op=Op::SlideOn, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        // The release breaks the locks other bodies hold on its caster and makes it unlockable for DurationMs.
        {.Op=Op::LockBreak, .Key=TEXT("unlockable"), .Unit=Sec, .Fixed=&D::DurationMs},
        // The skill's pushes travel further on AP (a stat_scale knockback beside it) and their impact damage grows APRatioBp
        // of the caster's AP.
        {.Op=Op::ImpactMagic, .Key=TEXT("ap_ratio"), .Unit=Multiplier, .Min=1, .Max=100000, .Fixed=&D::APRatioBp},
        // Each release marks each body it strikes once; at Count marks the next release doubles its package (copies lower the
        // threshold by one, at least three).
        {.Op=Op::TallyDouble, .Key=TEXT("count"), .Unit=Count, .Min=3, .Max=20, .Int=&D::Count},
        // A pushed body that hits a wall is stunned SecondaryDurationMs; one that hits a body: both take the impact damage
        // (BaseP2 + ADRatioBp of the caster's AD) and DurationMs of stun.
        {.Op=Op::PushCrash, .Key=TEXT("wall_stun"), .Unit=PositiveSec, .Min=1, .Fixed=&D::SecondaryDurationMs},
        {.Op=Op::PushCrash, .Key=TEXT("body_stun"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::PushCrash, .Key=TEXT("base"), .Unit=Points, .Fixed=&D::BaseP2},
        {.Op=Op::PushCrash, .Key=TEXT("ad_ratio"), .Unit=Multiplier, .bOptional=true, .Min=1, .Max=100000, .Fixed=&D::ADRatioBp},
        // A pushed body that hits another hands RatioBp of its remaining push on along the same direction.
        {.Op=Op::PushTransfer, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        // A pushed body that hits a wall rebounds along the wall's normal for RatioBp of its remaining push, Count times.
        {.Op=Op::PushRebound, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::PushRebound, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=4, .Int=&D::Count},
        // The first body struck is tied to the caster for DurationMs: past DistanceCm both are dragged back (by weight); the
        // tie breaks past RadiusCm, on the caster's hard control or on a death.
        {.Op=Op::Tether, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Tether, .Key=TEXT("length"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::Tether, .Key=TEXT("break"), .Unit=Cm, .Rational=&D::RadiusCm},
        // The bodies one release ties (one without it).
        {.Op=Op::Tether, .Key=TEXT("count"), .Unit=Count, .bOptional=true, .Min=1, .Max=4, .Int=&D::Count},
        // The flight leaves as Count flights over AngleDegrees (each extra copy adds BasicCount), each with the whole payload.
        {.Op=Op::ProjectileFan, .Key=TEXT("count"), .Unit=Count, .Min=2, .Max=9, .Int=&D::Count},
        {.Op=Op::ProjectileFan, .Key=TEXT("extra"), .Unit=Count, .Min=1, .Max=4, .Int=&D::BasicCount},
        {.Op=Op::ProjectileFan, .Key=TEXT("angle"), .Unit=Angle, .Rational=&D::AngleDegrees},
        // A DistanceCm tape across the landing point for DurationMs: an enemy that crosses it is stunned SecondaryDurationMs
        // and slowed RatioBp for ExtraDurationMs, once per tape.
        {.Op=Op::Tape, .Key=TEXT("length"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::Tape, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Tape, .Key=TEXT("stun"), .Unit=PositiveSec, .Min=1, .Fixed=&D::SecondaryDurationMs},
        {.Op=Op::Tape, .Key=TEXT("slow"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        {.Op=Op::Tape, .Key=TEXT("slow_duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::ExtraDurationMs},
        // Demolish (no fields): demolition is a route toggle: bags, walls and traps use this release's full payload; enemy zones end.
        // A small bag of BaseP2 life and RadiusCm follows DistanceCm behind the caster for DurationMs, stopping flights.
        {.Op=Op::EscortBag, .Key=TEXT("hp"), .Unit=Hp, .Min=1, .Fixed=&D::BaseP2},
        {.Op=Op::EscortBag, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::EscortBag, .Key=TEXT("offset"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::EscortBag, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // The caster arcs to the ground point over DurationMs, over bodies, bags and low walls.
        {.Op=Op::Leap, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // For DurationMs the next direct hit or forced displacement from another body is void: BaseP2 momentum back and, the
        // attacker within DistanceCm, SecondaryDurationMs of stun on it.
        {.Op=Op::Flop, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Flop, .Key=TEXT("momentum"), .Unit=Momentum, .Fixed=&D::BaseP2},
        {.Op=Op::Flop, .Key=TEXT("stun"), .Unit=PositiveSec, .Min=1, .Fixed=&D::SecondaryDurationMs},
        {.Op=Op::Flop, .Key=TEXT("reach"), .Unit=Cm, .Rational=&D::DistanceCm},
        // The release's package and hard controls grow RatioBp for every tenth of the caster's missing health.
        {.Op=Op::LowHpAmp, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        // GroundMark (no fields): the ground state of the element chosen on install under the release (its landing, its
        // caster, its target, along its flight), at that state's own GROUND.* radius and life.
        // The release's windup (its craft_cost windup) is a charge: its cast range, areas, knockback and pull distance and
        // damage package grow RatioBp, and its caster moves SecondaryRatioBp slower until it releases.
        {.Op=Op::Charge, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::Charge, .Key=TEXT("slow"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::SecondaryRatioBp},
        // The original release still lands. A copy bursts at RatioBp when broken or SecondaryRatioBp when expired; when no
        // shield is available, grant MaxHPRatioBp of max HP for DurationMs and store the copy there.
        {.Op=Op::ShieldStore, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::ShieldStore, .Key=TEXT("cap"), .Unit=Multiplier, .Min=1, .Max=100000, .Fixed=&D::MultiplierBp},
        {.Op=Op::ShieldStore, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::ShieldStore, .Key=TEXT("expiry_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::ShieldStore, .Key=TEXT("fallback_shield"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::MaxHPRatioBp},
        {.Op=Op::ShieldStore, .Key=TEXT("fallback_duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // Phase 4 P4-A: the fallback shield's share of the caster's resistance (LDSkillCraft::ShieldStoreFallbackP2).
        {.Op=Op::ShieldStore, .Key=TEXT("resist_ratio"), .Unit=Multiplier, .bOptional=true, .Fixed=&D::ResistRatioBp},
        // A creation of the skill that ends (blown, broken or run out) settles RatioBp of the payload on the Count nearest
        // enemies within RadiusCm.
        {.Op=Op::CreationBurst, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=6, .Int=&D::Count},
        {.Op=Op::CreationBurst, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::CreationBurst, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        // The release's shield, heal and self buff land per body struck: RatioBp of them on a direct hit, SecondaryRatioBp on
        // a pulse, at most Count bodies.
        {.Op=Op::ShareYield, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::ShareYield, .Key=TEXT("pulse_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::ShareYield, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=8, .Int=&D::Count},
        // link_line: the release leaves a stake (BaseP2 life, RadiusCm, DurationMs); a body crossing a line from it to another
        // of its owner's creations takes RatioBp of the payload.
        {.Op=Op::LinkLine, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::LinkLine, .Key=TEXT("hp"), .Unit=Hp, .Min=1, .Fixed=&D::BaseP2},
        {.Op=Op::LinkLine, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::LinkLine, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // A hit deals its damage only; the rest of its payload waits DurationMs on the body for the caster's next basic hit,
        // which settles it with RatioBp of the damage.
        {.Op=Op::Tab, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::Tab, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        // Within DurationMs of a release the same key again blinks the caster beside the nearest thing the release left.
        {.Op=Op::BlinkBack, .Key=TEXT("window"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // Released while its caster stands in one of its own creations, the skill's knockback, control, area and creation
        // lives grow by RatioBp.
        {.Op=Op::HomeTurf, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        // ProjectileCarry (no fields): a flight that pushes the bodies and own creations it touches along with it to the end
        // of its reach.
        {.Op=Op::ShieldDamage, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Max=30000, .Fixed=&D::RatioBp},
        // Chase layers on one target: each takes RatioBp of its move speed to the holder and BaseP2 of its resistance against
        // the holder's own hits, up to Count layers, kept while it stays within RadiusCm or for DurationMs after leaving. A
        // build card's copy marks its host's target for ExtraDurationMs, during which the holder's basics lay the layers.
        {.Op=Op::ChaseSteal, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::ChaseSteal, .Key=TEXT("resist_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::ResistRatioBp},
        {.Op=Op::ChaseSteal, .Key=TEXT("max_stacks"), .Unit=Count, .Min=1, .Max=100, .Int=&D::Count},
        {.Op=Op::ChaseSteal, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::ChaseSteal, .Key=TEXT("duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::ChaseSteal, .Key=TEXT("window"), .Unit=PositiveSec, .bOptional=true, .Min=1, .Fixed=&D::ExtraDurationMs},
        // The host's elements ride the holder's next release of another skill within DurationMs.
        {.Op=Op::ElementHandoff, .Key=TEXT("window"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        // A body the host knocked, struck in flight by another of the holder's skills: RatioBp more damage and the host's push again.
        {.Op=Op::Juggle, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::Juggle, .Key=TEXT("landing_ratio"), .Unit=Probability, .bOptional=true, .Min=1, .Max=10000, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::Juggle, .Key=TEXT("window"), .Unit=PositiveSec, .bOptional=true, .Min=1, .Fixed=&D::DurationMs},
        // Phase 2E 滞空托举: the host's pushes slide ExtraDurationMs longer (same distance, slower), the window to follow them up.
        {.Op=Op::Juggle, .Key=TEXT("extend"), .Unit=PositiveSec, .bOptional=true, .Min=1, .Fixed=&D::ExtraDurationMs},
        // The host's self move shoves the bodies it strikes DistanceCm, ExtraDistanceCm more per LimitP2 of max HP the holder
        // has over each, and deals MaxHPRatioBp of the holder's bonus max HP.
        {.Op=Op::BulkShove, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::BulkShove, .Key=TEXT("hp_step"), .Unit=Hp, .Min=1, .Fixed=&D::LimitP2},
        {.Op=Op::BulkShove, .Key=TEXT("step_distance"), .Unit=Cm, .Rational=&D::ExtraDistanceCm},
        {.Op=Op::BulkShove, .Key=TEXT("max_hp_ratio"), .Unit=Probability, .Max=10000, .Fixed=&D::MaxHPRatioBp},
        // The health the host's release paid: RatioBp of it as damage on the release's first hit.
        {.Op=Op::HpPaidDamage, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        // Phase 2E 连珠炮: the host release fires Count shots in all (BasicCount when its caster attacks at StepRate or faster)
        // over DurationMs; every shot after the first is a derived copy at RatioBp of the payload without its push. A locked or
        // self barrage breaks once its target is past MultiplierBp of the cast range.
        {.Op=Op::RapidFire, .Key=TEXT("count"), .Unit=Count, .Min=2, .Max=8, .Int=&D::Count},
        {.Op=Op::RapidFire, .Key=TEXT("max_count"), .Unit=Count, .Min=2, .Max=8, .Int=&D::BasicCount},
        {.Op=Op::RapidFire, .Key=TEXT("threshold"), .Unit=AttackRate, .Rational=&D::StepRate},
        {.Op=Op::RapidFire, .Key=TEXT("window"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::RapidFire, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::RapidFire, .Key=TEXT("break_ratio"), .Unit=Multiplier, .Min=10001, .Fixed=&D::MultiplierBp},
        // Phase 2E 手感火热: the host's first struck body crits for certain in the geometry's sweet spot: a flight past RatioBp of
        // its range, a ground impact inside SecondaryRatioBp of its radius, a self area's ring from CostRatioBp of its radius
        // out, a locked hit on the target's back.
        {.Op=Op::SweetSpot, .Key=TEXT("flight_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::SweetSpot, .Key=TEXT("inner_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::SweetSpot, .Key=TEXT("outer_ratio"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::CostRatioBp},
        // Phase 2E 铁头功: a host hit on a body in its windup, dash or swing deals the card's damage x MultiplierBp and resets the
        // body's combo.
        {.Op=Op::HeadOn, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=10001, .Fixed=&D::MultiplierBp},
        // Phase 2E 吨位碾压: a host hit on a body whose health share is below the holder's pushes it DistanceCm more and slows
        // it SecondaryRatioBp for SecondaryDurationMs.
        {.Op=Op::HpLead, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::HpLead, .Key=TEXT("slow"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::SecondaryRatioBp},
        {.Op=Op::HpLead, .Key=TEXT("slow_duration"), .Unit=PositiveSec, .Min=1, .Fixed=&D::SecondaryDurationMs},
        // Phase 2E 护身: another contender breaking the host's shield pushes every enemy within RadiusCm DistanceCm away; a shield
        // that runs out unbroken returns RatioBp of the host's remaining cooldown.
        {.Op=Op::GuardRebound, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::GuardRebound, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        {.Op=Op::GuardRebound, .Key=TEXT("refund"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        // Phase 2E 人堆增压: every enemy contender past the first a host release strikes adds RatioBp to its damage and push,
        // at most MultiplierBp.
        {.Op=Op::CrowdSurge, .Key=TEXT("ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::RatioBp},
        {.Op=Op::CrowdSurge, .Key=TEXT("max_ratio"), .Unit=Multiplier, .Min=1, .Fixed=&D::MultiplierBp},
        // Phase 2E 顺势省劲: a host hit cuts the momentum cost of the holder's next release of another skill within DurationMs
        // by RatioBp, growing with cooldown haste to SecondaryRatioBp at STAT.CooldownHaste.Max.
        {.Op=Op::QuickWit, .Key=TEXT("window"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DurationMs},
        {.Op=Op::QuickWit, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::QuickWit, .Key=TEXT("max_ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::SecondaryRatioBp},
        // While the host's tether holds, each direct hit of its caster on the tied body cuts the caster's other skills by
        // AmountMs, at most once per IntervalMs.
        {.Op=Op::LeashHaste, .Key=TEXT("cooldown"), .Unit=PositiveSec, .Min=1, .Fixed=&D::AmountMs},
        {.Op=Op::LeashHaste, .Key=TEXT("interval"), .Unit=PositiveSec, .Min=1, .Fixed=&D::IntervalMs},
        // A returned flight that struck someone and ends within RadiusCm of its thrower returns RatioBp of the host's remaining cooldown.
        {.Op=Op::CatchRefund, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        {.Op=Op::CatchRefund, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        // A settled tab of the host heals its holder for RatioBp of the tab's damage.
        {.Op=Op::TabHeal, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        // Another skill landing the host's juggle follow-up returns RatioBp of the host's remaining cooldown.
        {.Op=Op::JuggleRefund, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
        // The first blow the host's flop or reflect stance voids pushes every enemy within RadiusCm DistanceCm away.
        {.Op=Op::StanceBurst, .Key=TEXT("distance"), .Unit=Cm, .Rational=&D::DistanceCm},
        {.Op=Op::StanceBurst, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        // The host's creation_burst sticks to a struck body and bursts around it DelayMs later, on Count bodies at RatioBp.
        {.Op=Op::BurstAgain, .Key=TEXT("delay"), .Unit=PositiveSec, .Min=1, .Fixed=&D::DelayMs},
        {.Op=Op::BurstAgain, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=6, .Int=&D::Count},
        {.Op=Op::BurstAgain, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::BurstAgain, .Key=TEXT("radius"), .Unit=Cm, .Rational=&D::RadiusCm},
        // Every push its holder causes turns back off a wall at RatioBp, Count times.
        {.Op=Op::BodyRebound, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=10000, .Fixed=&D::RatioBp},
        {.Op=Op::BodyRebound, .Key=TEXT("count"), .Unit=Count, .Min=1, .Max=4, .Int=&D::Count},
        // The innate dash started on the holder's own ice takes RatioBp off its cooldown.
        {.Op=Op::IceDash, .Key=TEXT("ratio"), .Unit=Probability, .Min=1, .Max=9999, .Fixed=&D::RatioBp},
    };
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

TConstArrayView<LDEffectOps::FFieldRow> LDEffectOps::AllFields()
{
    return LDEffectOpsDetail::FieldTable;
}

TConstArrayView<LDEffectOps::FFieldRow> LDEffectOps::Fields(ELDDemoEffectOp Op)
{
    // Each op's first row and row count, by native id.
    static const TArray<TPair<int32, int32>> Index = []
    {
        TArray<TPair<int32, int32>> Out;
        for (int32 Row = 0; Row < UE_ARRAY_COUNT(LDEffectOpsDetail::FieldTable); ++Row)
        {
            const int32 RowId = int32(LDEffectOpsDetail::FieldTable[Row].Op);
            while (Out.Num() <= RowId) { Out.Add({0, 0}); }
            if (Out[RowId].Value == 0) { Out[RowId].Key = Row; }
            ++Out[RowId].Value;
        }
        return Out;
    }();
    const int32 Id = int32(Op);
    return Index.IsValidIndex(Id) ? AllFields().Slice(Index[Id].Key, Index[Id].Value) : TConstArrayView<FFieldRow>();
}

const TCHAR* LDEffectOps::FixedUnit(EFieldKind Unit)
{
    switch (Unit)
    {
    case EFieldKind::Points: return TEXT("points");
    case EFieldKind::Hp: return TEXT("hp");
    case EFieldKind::Momentum: return TEXT("momentum");
    case EFieldKind::Probability:
    case EFieldKind::Multiplier: return TEXT("ratio");
    case EFieldKind::Sec:
    case EFieldKind::PositiveSec: return TEXT("ms");
    default: return nullptr;
    }
}

const TCHAR* LDEffectOps::FixedStorage(EFieldKind Unit)
{
    switch (Unit)
    {
    case EFieldKind::Points:
    case EFieldKind::Hp:
    case EFieldKind::Momentum: return TEXT("p2");
    case EFieldKind::Probability:
    case EFieldKind::Multiplier: return TEXT("bp");
    case EFieldKind::Sec:
    case EFieldKind::PositiveSec: return TEXT("ms");
    default: return nullptr;
    }
}

const TCHAR* LDEffectOps::RationalUnit(EFieldKind Unit)
{
    switch (Unit)
    {
    case EFieldKind::Cm: return TEXT("cm");
    case EFieldKind::Speed: return TEXT("cm/s");
    case EFieldKind::Angle: return TEXT("degrees");
    case EFieldKind::AttackRate: return TEXT("attacks/s");
    default: return nullptr;
    }
}

void LDEffectOps::ScaleCopy(FLDDemoEffectDefinition& Effect, int64 ShareBp)
{
    if (ShareBp >= 10000 || ShareBp <= 0) { return; }
    const ELDDemoEffectOp Op = Effect.GetOp();
    const auto Scale = [ShareBp](int64 Value)
    {
        return Value <= 0 ? Value : Value / 10000 * ShareBp + Value % 10000 * ShareBp / 10000;
    };
    const auto ScaleCm = [ShareBp](FLDDemoRational& Distance)
    {
        if (Distance.Numerator <= 0 || Distance.Denominator <= 0) { return; }
        Distance.Numerator *= ShareBp;
        Distance.Denominator *= 10000;
        int64 A = Distance.Numerator, B = Distance.Denominator;
        while (B != 0) { const int64 T = A % B; A = B; B = T; }
        if (A > 1) { Distance.Numerator /= A; Distance.Denominator /= A; }
    };
    const auto ScaleStats = [&Scale, &ScaleCm](TArray<FLDDemoStatBonus>& Stats)
    {
        for (FLDDemoStatBonus& Bonus : Stats) { Bonus.Amount = Scale(Bonus.Amount); ScaleCm(Bonus.Cm); }
    };
    switch (Op)
    {
    // Costs and shape factors: a second copy pays and reshapes as authored.
    case ELDDemoEffectOp::CraftCost: case ELDDemoEffectOp::HpCost: case ELDDemoEffectOp::ControlGuard:
    case ELDDemoEffectOp::Reshape: case ELDDemoEffectOp::Flight: case ELDDemoEffectOp::AllIn:
    // Phase 2E: a sweet spot's lines and a head-on factor are shapes, not strengths.
    case ELDDemoEffectOp::SweetSpot: case ELDDemoEffectOp::HeadOn:
        return;
    // Review1-A: a barrage's shot count, window, threshold and break stay its shape; the share each follow-up shot deals is its
    // strength, so a second copy adds its share at the copy share (the compile sums the copies' shares).
    case ELDDemoEffectOp::RapidFire:
        Effect.RatioBp = Scale(Effect.RatioBp);
        return;
    // Review1-A: the ops read by their own hooks (CustomFields) scale their strength terms too: amounts, coefficients and
    // shares, the stats they lend, a push's run-up distance and a control's length. Their cadence, counts, radii, windows,
    // thresholds and elements stay as authored.
    case ELDDemoEffectOp::SelfBuff:
        Effect.RatioBp = Scale(Effect.RatioBp);
        ScaleStats(Effect.Stats);
        for (FLDDemoStatPackage& Package : Effect.ByStat) { ScaleStats(Package.Stats); Package.ReceiveBp = Scale(Package.ReceiveBp); }
        return;
    case ELDDemoEffectOp::EmpowerBasic:
        Effect.BaseP2 = Scale(Effect.BaseP2);
        Effect.ADRatioBp = Scale(Effect.ADRatioBp);
        Effect.APRatioBp = Scale(Effect.APRatioBp);
        Effect.LimitP2 = Scale(Effect.LimitP2);
        if (Effect.ExtraDurationMs > 0) { Effect.ExtraDurationMs = FMath::Max<int64>(1, Scale(Effect.ExtraDurationMs)); }
        ScaleStats(Effect.Stats);
        return;
    case ELDDemoEffectOp::TriggeredShield:
        Effect.BaseP2 = Scale(Effect.BaseP2);
        Effect.MaxHPRatioBp = Scale(Effect.MaxHPRatioBp);
        Effect.SecondaryRatioBp = Scale(Effect.SecondaryRatioBp);
        return;
    case ELDDemoEffectOp::KnockbackImpact:
        Effect.BaseP2 = Scale(Effect.BaseP2);
        Effect.ADRatioBp = Scale(Effect.ADRatioBp);
        Effect.APRatioBp = Scale(Effect.APRatioBp);
        Effect.MaxHPRatioBp = Scale(Effect.MaxHPRatioBp);
        Effect.ResistRatioBp = Scale(Effect.ResistRatioBp);
        if (Effect.SecondaryDurationMs > 0) { Effect.SecondaryDurationMs = FMath::Max<int64>(1, Scale(Effect.SecondaryDurationMs)); }
        return;
    case ELDDemoEffectOp::StatScale:
        // build_run_hit's run-up: its share of the move speed and the push it adds at most (its window stays).
        Effect.RatioBp = FMath::Max<int64>(1, Scale(Effect.RatioBp));
        ScaleCm(Effect.DistanceCm);
        return;
    case ELDDemoEffectOp::DeliveryAmp:
        Effect.RatioBp = Scale(Effect.RatioBp);
        Effect.SecondaryRatioBp = Scale(Effect.SecondaryRatioBp);
        Effect.MultiplierBp = Scale(Effect.MultiplierBp);
        Effect.CostRatioBp = Scale(Effect.CostRatioBp);
        return;
    case ELDDemoEffectOp::SkillCrit:
        Effect.RatioBp = Scale(Effect.RatioBp);
        ScaleStats(Effect.Stats);
        return;
    case ELDDemoEffectOp::KillGrowth: case ELDDemoEffectOp::ControlGrowth: case ELDDemoEffectOp::HitGrowth:
        ScaleStats(Effect.Stats);
        return;
    case ELDDemoEffectOp::SpeedFactor:
        Effect.RatioBp = FMath::Max<int64>(1, Scale(Effect.RatioBp));
        return;
    case ELDDemoEffectOp::SkateBlade:
        Effect.BaseP2 = Scale(Effect.BaseP2);
        Effect.APRatioBp = Scale(Effect.APRatioBp);
        ScaleStats(Effect.Stats);
        return;
    default:
        break;
    }
    // The other ops with their own hooks have no strength of their own (an element, a shape, a cost).
    if (Of(Op).Flags & CustomFields) { return; }
    for (const FFieldRow& Row : Fields(Op))
    {
        const FStringView Key(Row.Key);
        switch (Row.Unit)
        {
        case EFieldKind::Points: case EFieldKind::Hp: case EFieldKind::Momentum:
            if (Row.Fixed) { Effect.*Row.Fixed = Scale(Effect.*Row.Fixed); }
            break;
        case EFieldKind::Probability: case EFieldKind::Multiplier:
            // A threshold, a factor (a value above x1 that multiplies) or a self cost is no strength of the copy.
            if (Row.Fixed && Row.Min <= 10000 && Key != TEXT("hp_below") && Key != TEXT("threshold") && Key != TEXT("slow")
                && Key != TEXT("first_ratio") && !(Op == ELDDemoEffectOp::Lifesteal && Key == TEXT("monster_ratio")))
            { Effect.*Row.Fixed = Scale(Effect.*Row.Fixed); }
            break;
        case EFieldKind::Cm:
            if (Row.Rational && Key == TEXT("distance")) { ScaleCm(Effect.*Row.Rational); }
            break;
        case EFieldKind::PositiveSec:
            // The length of a control the copy lays (a stun, a slow); every other time is cadence or a window.
            if (Row.Fixed && Key == TEXT("duration") && (Op == ELDDemoEffectOp::Stun || Op == ELDDemoEffectOp::Slow))
            { Effect.*Row.Fixed = FMath::Max<int64>(1, Scale(Effect.*Row.Fixed)); }
            break;
        default:
            break;
        }
    }
}
