#pragma once

#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"

struct FLDAttributeProjection;
struct FLDProjectedAttributes;
class FLDDemoContentSnapshot;
class FLDCompileContent;

// Modular skill crafting: a crafted Q/W/E skill is one delivery blank (an abilities row) plus the build
// cards (ELDCardForm::Build) installed on it. Compose folds the cards' payload and bound costs into the blank's release
// terms; the release, hit, element and area code then runs the result like any other active.
//
// The result never depends on the order the cards were installed or received in: every merge rule is commutative.
// Copies of one card are separate cards, so a second copy adds its payload and its costs again. Product decision 2026-12:
// any combination that makes sense installs (no exclusive keys, no exclusions, no cost ceiling); only a missing
// prerequisite (Fits, Missing) refuses a card. Combination extremes are runtime caps (FoldOverBar, MaxCastHealthBp,
// MaxProjectilesPerCast), never install refusals.
// The summed deltas (basis points over x1) the generic passive (delivery_amp) and a 战术专精 slot put into one learned release.
// BuffBp: the self_buff stat amounts; HealthBp: the health of the creations it leaves (bags and walls, link stakes).
// SurfaceBp (Review1-A): an area grown as covered ground (战术专精 区域面积): its radii grow by the root of 1 + SurfaceBp
// (LDSkillCraft::RadiusDeltaBp), its band widths by 1 + SurfaceBp (LDQuantity::EAreaShape).
struct FLDSkillPassiveTerms
{
    int64 AreaBp=0, ReachBp=0, FlightBp=0, LifeBp=0, PushBp=0, HoldBp=0, RestoreBp=0, ZoneBp=0, BuffBp=0, HealthBp=0, SurfaceBp=0;
};

// What a release sends travelling (LDSkillCraft::Carriers): the flies term's carriers. Recoil: the caster's own bounce off the
// body its hit strikes (dash_back), which only goes faster.
enum class ELDSkillCarrier : uint8 { Flight=1, Knock=2, Bag=4, Dash=8, Leap=16, Recoil=32 };

// What a skill's payload gives the modifier terms that need it (rule A, LDSkillCraft::HostShape): Area, a creation whose area can
// grow under a locked target (a zone, a bag or wall, a trap); SelfMove, its caster's own move (a dash, a recoil, a leap) that a self
// release's reach lengthens and its speed hastens; Ram, a move that carries its caster into bodies (a dash, a leap). Any: whatever the
// delivery could carry (LDSkillCraft::Fits).
enum class ELDSkillHost : uint8 { Area=1, SelfMove=2, Ram=4, Any=0xFF };

namespace LDSkillCraft
{
    // The payload operations a build card adds to its host's release (the rest of a build card is a workshop modifier such
    // as reshape, hp_cost or skill_lifesteal, handled by the existing card handlers, or its craft_cost):
    //   hit riders   damage, hp_damage, burn, breach, wet, electrify, chill, rot, slow, stun, knockback, pull,
    //                momentum_gain, momentum_steal, dash_back, swap (the last four ride the release's native damaging hits);
    //   propagation  chain_bounce (a unit), projectile_pierce (a flight);
    //   self effects shield, heal, dispel_slow, cleanse, self_buff (a timed damage cut), dash (toward the aim), on the
    //                caster at release;
    //   creations    zone (+ zone_damage, zone_slow, zone_burn, zone_wet), bag, contact_trap.
    LOCKDOWN_API bool IsPayloadOp(ELDDemoEffectOp Op);

    // Whether a host of this delivery can deliver Op to what its release reaches (the general form of Op).
    LOCKDOWN_API bool Delivers(ELDDemoTargetMode Mode, ELDDemoEffectOp Op);

    // Whether a host of this delivery can deliver this effect (Delivers, narrowed by the effect's own terms: a pull toward
    // the centre needs a centre, a ground impact or a self area).
    LOCKDOWN_API bool DeliversEffect(ELDDemoTargetMode Mode, const FLDDemoEffectDefinition& Effect);

    // Whether a reshape modifier changes a host of this delivery in at least one of its terms (area, cast range, far bonus,
    // control time), given what the host carries (Host: ELDSkillHost bits; Any for what the delivery could ever carry).
    LOCKDOWN_API bool ReshapeActs(ELDDemoTargetMode Mode, const FLDDemoEffectDefinition& Effect, uint8 Host=uint8(ELDSkillHost::Any));

    // Where each modifier term acts (rule A): the area on every delivery but a locked hit, and on a locked skill that leaves a
    // creation under its target (Area); the reach on every delivery but a self area, and on a self skill whose caster moves
    // (SelfMove: the move goes farther); the speed on a flight, and on a self skill whose caster moves (the move goes faster).
    LOCKDOWN_API bool AreaActs(ELDDemoTargetMode Mode, uint8 Host=uint8(ELDSkillHost::Any));
    LOCKDOWN_API bool ReachActs(ELDDemoTargetMode Mode, uint8 Host=uint8(ELDSkillHost::Any));
    LOCKDOWN_API bool SpeedActs(ELDDemoTargetMode Mode, uint8 Host=uint8(ELDSkillHost::Any));

    // The ELDSkillHost bits these effects give a skill (OR the blank's and every installed card's).
    LOCKDOWN_API uint8 HostShape(TConstArrayView<FLDDemoEffectDefinition> Effects);
    // A build card that may also sit on the body: an element card, whose skill_element row is its element on the basics.
    LOCKDOWN_API bool SitsOnBody(const FLDDemoCardDefinition& Card);

    // Whether every payload operation of Card can be delivered by a host of this delivery, and at least one of its effects
    // acts on what such a host could carry (rule A: a modifier term the delivery has no use for stays inert and greyed on the
    // card, EffectActs). A card that does not fit is refused before it is installed; one whose terms act only on what the skill
    // does not carry yet waits for it (Missing); it is never installed to do nothing.
    LOCKDOWN_API bool Fits(ELDDemoTargetMode Mode, const FLDDemoCardDefinition& Card);

    // Whether one effect of a build card changes a host of this delivery carrying Host (ELDSkillHost bits): a payload it
    // delivers, a reshape or delivery_amp term that acts on it (ReshapeActs, AreaActs, ReachActs, SpeedActs), a stat_scale term
    // it has, any other modifier (an hp_cost pays the skill in health); never its craft_cost.
    LOCKDOWN_API bool EffectActs(ELDDemoTargetMode Mode, const FLDDemoEffectDefinition& Effect, uint8 Host=uint8(ELDSkillHost::Any));

    // What a release of this delivery with these effects sends travelling (ELDSkillCarrier bits): its own flight, the bodies it
    // knocks or pulls, the bags its owner kicks, its caster's dash, leap or recoil. Any of them gives the flies term.
    LOCKDOWN_API uint8 Carriers(ELDDemoTargetMode Mode, TConstArrayView<FLDDemoEffectDefinition> Effects);

    // The carriers a flies card's effect acts on (0: the effect needs none): a return on every one; a pierce on a flight, a
    // knocked body or a dash; the flight amp on a flight, a knocked body, a kicked bag, a dash (on the body it crashes into) or
    // a leap's landing; the flight speed scale on a flight, a bag, a dash, a leap or a recoil; the push distance scale on a
    // knock.
    LOCKDOWN_API uint8 CarriedBy(const FLDDemoEffectDefinition& Effect);

    // 战术专精 (a Q/W/E slot's toggle, FLDLearnedActive::bNonAttack) on composed Values: it replaces the slot's table. Every
    // direct damage is zeroed (the base and ratios of damage, zone_damage, hp_damage and bleed; the hits still land with every
    // other effect, elements, burn, rot and reactions included), the momentum cost becomes the CostBp share and the cooldown the
    // CooldownBp share of the composed ones (both rounded up).
    LOCKDOWN_API void ApplyNonAttack(const FLDDemoNonAttackParameters& Parameters, FLDDemoAbilityValues& Values);

    // The gain of a 战术专精 skill, the same on every delivery, added to its release's passive terms so it sums with delivery_amp
    // into one factor per term: GainBp more shield and heal, push and pull distance and creation health, and GainBp more
    // covered ground (SurfaceBp, Review1-A: a radius grows by the root of 1 + GainBp, a band width by 1 + GainBp).
    LOCKDOWN_API void AddNonAttack(const FLDDemoNonAttackParameters& Parameters, FLDSkillPassiveTerms& Terms);
    // The radius delta (bp over x1, rounded) that grows a circle's covered ground by SurfaceDeltaBp: sqrt(1 + delta) - 1.
    LOCKDOWN_API int64 RadiusDeltaBp(int64 SurfaceDeltaBp);

    // 势大力沉 (SKILL.Kinetic*): the whole steps of P.KineticStepBp SpeedCmPerSec stands above BlankCmPerSec (none at or below
    // it), the flight damage they add (KineticDamagePerStepBp each, at most FlightDamageCapBp) and the first contact's push
    // (KineticPushPerStepBp each, at most KineticPushCapBp).
    struct FKinetic
    {
        int64 Steps=0;
        int64 DamageBp=0;
        int64 PushBp=0;
    };
    LOCKDOWN_API FKinetic Kinetic(const FLDDemoFlightParameters& P, double SpeedCmPerSec, double BlankCmPerSec);
    // The flight damage factor of one hit: projectile_flight_amp's share plus the kinetic damage, one key, at most
    // P.FlightDamageCapBp.
    LOCKDOWN_API int64 FlightDamageBp(const FLDDemoFlightParameters& P, int64 FlightAmpBp, int64 KineticBp);
    // The flight look of a directional skill flight by its whole speed over its slot's blank speed (PRESENTATION.Flight*):
    // heavy below HeavyBelowBp, fast from FastFromBp, supersonic from SupersonicFromBp, standard otherwise. Its value is the
    // two-bit tier the observed flight carries (LDObservation::FlightTierShift).
    enum class EFlightTier : uint8 { Standard=0, Heavy=1, Fast=2, Supersonic=3 };
    LOCKDOWN_API EFlightTier FlightTierOf(const FLDDemoFlightParameters& P, double SpeedCmPerSec, double BlankCmPerSec);

    // A body card that names one Q/W/E skill when it is installed (combo_cast: the third basic step releases that skill).
    LOCKDOWN_API bool PicksSkill(const FLDDemoCardDefinition& Card);

    // The host terms (one bit per ELDSkillClause) a skill of this delivery provides with these effects (its blank's and
    // every installed card's).
    LOCKDOWN_API uint16 Clauses(ELDDemoTargetMode Mode, TConstArrayView<FLDDemoEffectDefinition> Effects);

    // P1-B 地面投掷超射程规则: a skill whose release sets a standing creation on the spot the player picks, a crossing to close or
    // a corner to mine (its effects place a bag or wall, a contact trap, a tape or a link_line stake). A bombardment, an impact
    // and a lasting zone are not: they cast at their range's rim when clicked beyond it (LDOrderRules::GroundCastPlan).
    LOCKDOWN_API bool PrecisePlacement(TConstArrayView<FLDDemoEffectDefinition> Effects);

    // The host terms a skill of Blank (Mode) with these cards on it provides: Clauses over the blank's and every card's
    // effects, without Damage on a 非攻击 slot.
    LOCKDOWN_API uint16 Provided(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Blank,
        TConstArrayView<const FLDDemoCardDefinition*> Cards, bool bNonAttack=false);

    // Whether this card set is legal on a skill of Blank (Mode): no card misses a term (Missing), and no card paid with the
    // skill's cost sits on a skill that costs nothing (CostsNothing). Product decision 2026-12: copies of any card stack and
    // any two cards may share a skill (no exclusive key, no exclusion: 连珠炮 sits beside 再来一遍 and any fan); only a
    // missing prerequisite refuses. OutCard: the newest (last) offending card's index in Cards, INDEX_NONE when legal.
    LOCKDOWN_API bool Legal(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Blank,
        TConstArrayView<const FLDDemoCardDefinition*> Cards, int32& OutCard, bool bNonAttack=false);

    // The required terms Card (one of Cards) misses on a skill of Blank (Mode) with Cards on it: those Provided (bNonAttack)
    // lacks; flies when none of its flight effects has a carrier on the skill (CarriedBy; a locked hit carries a pierce); and,
    // when none of its effects acts on what the skill carries (rule A, EffectActs with HostShape), the zone term a locked
    // skill's area needs (a creation under its target) or the self-move term a self skill's reach and speed need.
    LOCKDOWN_API uint16 Missing(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Blank,
        TConstArrayView<const FLDDemoCardDefinition*> Cards, const FLDDemoCardDefinition& Card, bool bNonAttack=false);

    // Whether Card's effect is paid with its skill's momentum cost (all_in: 梭哈), and whether a skill of Blank with Cards
    // costs no momentum at all (Legal refuses such a card there: it has nothing to pay).
    LOCKDOWN_API bool PaysWithCost(const FLDDemoCardDefinition& Card);
    LOCKDOWN_API bool CostsNothing(const FLDDemoAbilityValues& Blank, TConstArrayView<const FLDDemoCardDefinition*> Cards);

    // Whether Card acts only on a move that carries its caster into bodies (a dash, a leap): its self-move term is that
    // move, which a recoil (it leaves the body it strikes) does not give.
    LOCKDOWN_API bool NeedsRam(const FLDDemoCardDefinition& Card);

    // The flat momentum the copy's craft_cost adds to its host (0 without one).
    LOCKDOWN_API int64 MomentumCostP2(const FLDDemoCardDefinition& Card);

    // The composed momentum cost of a crafted skill with these cards on it (copies repeated): the blank's own cost plus every
    // build card's craft_cost momentum, its CostShareBp share on a 非攻击 slot (ApplyNonAttack; 10000 on an attack slot).
    // OutCostP2 is that cost before FoldOverBar; the release pays at most MaxMomentumP2 of it (OutPaidP2 when given) and the
    // rest becomes cooldown (OverBarMs). A cost past the bar or a health cost never refuses an install (product decision
    // 2026-12). Waived: one flag per card, the component copies of the recipes they complete (CardWaivers), whose craft_cost
    // momentum the skill does not pay (WaiveCraftCost); empty: none. False only on a malformed set (a null card, a negative or
    // overflowing term).
    LOCKDOWN_API bool Castable(const FLDDemoAbilityValues& Blank, TConstArrayView<const FLDDemoCardDefinition*> Cards,
        int64 MaxMomentumP2, int64& OutCostP2, int64 CostShareBp=10000, int64* OutPaidP2=nullptr, TConstArrayView<bool> Waived={});

    // Whether the composer folds these build cards (copies repeated) onto the blank of Mode: AddCopy refuses only a payload
    // the delivery cannot deliver (Fits); a stacked term past its domain is held there (a flight factor at its smallest or
    // largest legal value, a zone's beat at the fastest, bound health at MaxCastHealthBp) instead of refusing.
    LOCKDOWN_API bool Composes(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Blank, TConstArrayView<const FLDDemoCardDefinition*> Cards);

    // ---- Runtime caps on combination extremes (the server's release, the owner's read model and the AI read these) ----

    // The anti-crash cap: one cast (its release, its 连珠炮 follow-up shots and every 再来一遍 replay of them) spawns at most
    // this many flights or fanned ground landings. A pure safety bound at the spawning layer, never an install refusal.
    constexpr int32 MaxProjectilesPerCast=48;
    // The most health one release pays (血契's hp_cost and the craft_cost health it binds, together): 90% of max health. A
    // 血契 release is never refused for health: its cost is further held to the health the body has past one whole point
    // (MinCastHealthLeftP2), so it always casts and never kills.
    constexpr int64 MaxCastHealthBp=9000;
    constexpr int64 MinCastHealthLeftP2=100;
    // hp_paid_damage converts at most this share of the caster's max health (10%), however much the release paid: the
    // 2026-12-20 numbers review keeps 放血 near two blank skill hits instead of a third of a same-level body.
    constexpr int64 MaxPaidHealthDamageBp=1000;
    // The domain a composed flight shape factor (speed, radius, reach) is held to however many copies multiply: the authored
    // bounds of one flight factor (x0.1 .. x10, LDEffectOps), so stacked slowing copies clamp instead of refusing.
    constexpr int64 MinFlightFactorBp=1000;
    constexpr int64 MaxFlightFactorBp=100000;

    // The 再来一遍 repeats one cast fires: Repeats, at most as many as keep (1 + repeats) x barrage shots within
    // MaxProjectilesPerCast releases.
    LOCKDOWN_API int32 CastRepeats(int32 Repeats, int32 BarrageShots);
    // The flights (or fanned landings) each release of a cast may spawn: MaxProjectilesPerCast shared by its releases
    // ((1 + CastRepeats) x barrage shots), at least one.
    LOCKDOWN_API int32 CastFlightCap(int32 Repeats, int32 BarrageShots);
    // Clamps the projectile_fan row of Values to FlightCap flights (at least one).
    LOCKDOWN_API void CapFan(FLDDemoAbilityValues& Values, int32 FlightCap);

    // Over the bar: a crafted skill whose composed cost CostP2 passes MaxMomentumP2 is released from a full bar, and the part
    // above it becomes extra cooldown at the 分期 rate (MILESTONE.InstallmentSecPerMomentum, LDMilestones::InstallmentMs).
    // OverBarMs: that extra cooldown (0 at or below the bar).
    LOCKDOWN_API int64 OverBarMs(int64 CostP2, int64 MaxMomentumP2, const FLDDemoMilestoneParameters& Milestone);
    // Folds OverBar into Values: its momentum cost to at most the bar, its cooldown longer by OverBarMs. The one formula the
    // compile (Compose), and so the authority's charge, the admission, the HUD quotes and the AI share.
    LOCKDOWN_API void FoldOverBar(FLDDemoAbilityValues& Values, int64 MaxMomentumP2, const FLDDemoMilestoneParameters& Milestone);
    // 血契 (K12): the health one release pays for its momentum cost, HPCostBpPerMomentum of MaxHpP2 per momentum point of
    // CostP2, at most MaxCastHealthBp of MaxHpP2 less the craft_cost health OtherBp the same release binds, and at most
    // AvailableHpP2 less MinCastHealthLeftP2 (AvailableHpP2: the body's health after the release's other health payments;
    // negative: no such hold). The one formula the authority's charge and every quote read.
    LOCKDOWN_API int64 CastHealthCostP2(int64 MaxHpP2, int64 HPCostBpPerMomentum, int64 CostP2, int64 OtherBp=0,
        int64 AvailableHpP2=-1);

    // Adds one copy of a delivery_amp to the terms of a release of Mode when its delivery mask holds Mode (area, cast range,
    // flight speed, creation life). Copies and cards add their deltas, so the result is order-free. False for another op or
    // a delivery_amp of another delivery.
    LOCKDOWN_API bool AddPassive(ELDDemoTargetMode Mode, const FLDDemoEffectDefinition& Effect, FLDSkillPassiveTerms& Terms);

    // Applies Terms (all but AreaBp, which CompileCardActive adds to the reshape area) to a learned release: cast range with
    // a unit, a flight or a ground point, flight speed with a flight, the caster's dash and recoil with a self release
    // (StretchSelfMoves); a zone's life (with whole extra pulses at its own interval), a bag's and a trap's; knockback and pull
    // distances; stun, slow and zone slow durations; every shield and heal coefficient, every self_buff stat amount. Each term
    // is x(1 + delta).
    LOCKDOWN_API void ApplyPassives(const FLDSkillPassiveTerms& Terms, FLDDemoTargetDefinition& Target, FLDDemoAbilityValues& Values,
        TOptional<FLDDemoEffectDefinition>& PullTerms);

    // A self release's reach and speed on its caster's own moves (dash, dash_back): FartherBp lengthens each move at its speed
    // (distance and time x(1 + delta)), FasterBp shortens its time (/ (1 + delta), at least 1 ms).
    LOCKDOWN_API void StretchSelfMoves(FLDDemoAbilityValues& Values, int64 FartherBp, int64 FasterBp);

    // The part of a release's momentum grant its refund cap still allows: grants of one release add up to at most CapP2
    // (RefundedP2: what it already returned). Never negative.
    LOCKDOWN_API int64 RefundRoom(int64 CapP2, int64 RefundedP2, int64 AmountP2);
    // Bp of Amount (both nonnegative; 0 otherwise), rounded down.
    LOCKDOWN_API int64 ShareP2(int64 AmountP2, int64 Bp);
    // hp_damage: MaxHPBp of the struck body's max HP plus HPBp of its current HP; a body that is not a contender takes at
    // most CapP2 of it.
    LOCKDOWN_API int64 PercentHealthP2(int64 MaxHpP2, int64 HpP2, int64 MaxHPBp, int64 HPBp, bool bContender, int64 CapP2);
    // stat_scale: the caster stat in points x 100 (move speed 1 cm/s = 1 point, crit chance 1% = 1 point); 0 for no stat.
    LOCKDOWN_API int64 ScaleStatP2(const FLDProjectedAttributes& Final, ELDSkillScaleStat Stat);
    // stat_scale's ratio terms (area, control): StatP2 points x RatioBp, at most +100% per copy.
    LOCKDOWN_API int64 ScaleDeltaBp(int64 StatP2, int64 RatioBp);
    // A bag's (or wall's) life when its caster places it at Level (at least 1) with CasterMaxHpP2: hp_base + hp_per_level per
    // level above the first + max_hp_ratio of the caster's max HP (Phase 4 筑墙), of which a dynamite bag keeps hp_ratio.
    // Rounded down; never negative.
    LOCKDOWN_API int64 BagLifeP2(const FLDDemoEffectDefinition& Bag, int64 Level, int64 CasterMaxHpP2);
    // shield_store's fallback shield (no live shield to store into): fallback_shield of the caster's max HP + resist_ratio of its
    // resistance (Phase 4 P4-A), each rounded down; never negative.
    LOCKDOWN_API int64 ShieldStoreFallbackP2(const FLDDemoEffectDefinition& Store, int64 CasterMaxHpP2, int64 CasterResistP2);

    // Every recipe a crafted skill completes (配方 1C, PO 2026-12): the rows whose delivery is Delivery (or any) and whose every
    // card is among Installed at least its copies, less each row another completed row strictly contains (Supersedes), in
    // table order. Installed: the id of every build card on the skill, copies repeated; Elements: the element each of them was
    // installed with, in the same order (empty: none chose one). A row naming an element counts only the copies holding it.
    // A copy counts toward every row that names its card: two independent recipes sharing a card both complete.
    LOCKDOWN_API void MatchRecipes(TConstArrayView<FLDDemoRecipeDefinition> Recipes, ELDDemoTargetMode Delivery,
        TConstArrayView<FName> Installed, TConstArrayView<ELDDemoElement> Elements, TArray<const FLDDemoRecipeDefinition*>& Out);

    // Whether skill recipe Wider supersedes Narrower: Wider asks at least every copy Narrower asks (a copy holding Narrower's
    // element where it names one), and strictly more copies in all, or as many on a named delivery where Narrower is any.
    LOCKDOWN_API bool Supersedes(const FLDDemoRecipeDefinition& Wider, const FLDDemoRecipeDefinition& Narrower);

    // The headline recipe naming a crafted skill (its icon, its seat title): of MatchRecipes, the one asking the most copies in
    // all, then a delivery-specific row over an any row, then the earlier row. Null without a match.
    LOCKDOWN_API const FLDDemoRecipeDefinition* MatchRecipe(TConstArrayView<FLDDemoRecipeDefinition> Recipes,
        ELDDemoTargetMode Delivery, TConstArrayView<FName> Installed, TConstArrayView<ELDDemoElement> Elements = {});

    // How many copies Installed (Elements as in MatchRecipe) still lacks of Recipe on a skill of Delivery; INDEX_NONE when the
    // recipe names another delivery.
    LOCKDOWN_API int32 RecipeMissing(const FLDDemoRecipeDefinition& Recipe, ELDDemoTargetMode Delivery,
        TConstArrayView<FName> Installed, TConstArrayView<ELDDemoElement> Elements = {});

    // The headline recipe the cards Projection installs on the learned skill Active (of Delivery) complete: MatchRecipe over
    // their ids and elements, by serial. OutLevel: the lowest level among them (the recipe's rows grow with it). Null without a
    // match.
    LOCKDOWN_API const FLDDemoRecipeDefinition* SkillRecipe(const FLDAttributeProjection& Projection, FName Active,
        const FLDDemoContentDefinitions& Content, ELDDemoTargetMode Delivery, uint8* OutLevel = nullptr);

    // Every recipe the cards Projection installs on the learned skill Active (of Delivery) complete: MatchRecipes over their
    // ids and elements, by serial. OutLevel as in SkillRecipe. The one place the server's compile, the card-effect reads, the
    // HUD preview, the build ring and the AI ask, so a preview never promises a recipe the release does not run.
    LOCKDOWN_API void SkillRecipes(const FLDAttributeProjection& Projection, FName Active, const FLDDemoContentDefinitions& Content,
        ELDDemoTargetMode Delivery, TArray<const FLDDemoRecipeDefinition*>& Out, uint8* OutLevel = nullptr);

    // 成方免代价 (配方 1C, PO 2026-12): the component copies of the Completed recipes (MatchRecipes over Installed and
    // Elements): for each completed recipe, the first copies of each of its cards (holding its element where it names one) it
    // asks. One flag per entry of Installed; a copy two recipes ask is waived once. A waived copy's craft_cost binds no
    // momentum, health or windup on that skill (WaiveCraftCost).
    LOCKDOWN_API void RecipeWaivers(TConstArrayView<const FLDDemoRecipeDefinition*> Completed, TConstArrayView<FName> Installed,
        TConstArrayView<ELDDemoElement> Elements, TArray<bool>& Out);
    // RecipeWaivers over build card definitions on a skill of Delivery (Elements as in MatchRecipes): the recipes they
    // complete among Recipes, then their component copies.
    LOCKDOWN_API void CardWaivers(TConstArrayView<FLDDemoRecipeDefinition> Recipes, ELDDemoTargetMode Delivery,
        TConstArrayView<const FLDDemoCardDefinition*> Cards, TConstArrayView<ELDDemoElement> Elements, TArray<bool>& Out);
    // Waives a component copy's craft_cost row: its extra momentum (a positive BaseP2), its bound health (RatioBp) and its
    // extra windup (DelayMs) become zero; its cooldown, self slow and vulnerability stay, and so does every hp_cost (血契 converts
    // the skill's cost, it is no craft cost). False (Row unchanged) for another op. The one rule Compose (the authority's
    // charge, the HUD chip and the build page preview), Castable and Scripts/BuildEvaluationLockdown.py share.
    LOCKDOWN_API bool WaiveCraftCost(FLDDemoEffectDefinition& Row);

    // Phase 4 P4-A body recipes (FLDDemoRecipeDefinition::bBody): of the body rows whose every card is among Installed (the
    // body cards, copies repeated; Elements as in MatchRecipe) at least its copies, the one asking the most copies, then the
    // earlier row. Skill deliveries never match a body row (MatchRecipe, RecipeMissing). Null without a match.
    LOCKDOWN_API const FLDDemoRecipeDefinition* MatchBodyRecipe(TConstArrayView<FLDDemoRecipeDefinition> Recipes,
        TConstArrayView<FName> Installed, TConstArrayView<ELDDemoElement> Elements = {});
    // Every body row the cards Installed complete, in table order: independent body recipes all stand, like a skill's.
    LOCKDOWN_API void MatchBodyRecipes(TConstArrayView<FLDDemoRecipeDefinition> Recipes, TConstArrayView<FName> Installed,
        TConstArrayView<ELDDemoElement> Elements, TArray<const FLDDemoRecipeDefinition*>& Out);
    // How many copies the body cards Installed still lack of the body Recipe; INDEX_NONE for a skill recipe.
    LOCKDOWN_API int32 BodyRecipeMissing(const FLDDemoRecipeDefinition& Recipe, TConstArrayView<FName> Installed,
        TConstArrayView<ELDDemoElement> Elements = {});
    // The body recipes the cards Projection installs on the body complete (MatchBodyRecipes by serial). OutLevel: their lowest
    // level. Each one's rows (RecipeRows) act as one more body card's (LDCombatSourceRules::CollectCardEffects).
    LOCKDOWN_API void BodyRecipes(const FLDAttributeProjection& Projection, const FLDDemoContentDefinitions& Content,
        TArray<const FLDDemoRecipeDefinition*>& Out, uint8* OutLevel = nullptr);

    // Whether one recipe row does something on a skill of Delivery: a payload only where the delivery delivers it (a row it
    // cannot deliver stays inert, it never refuses a card); a modifier always.
    LOCKDOWN_API bool RecipeRowActs(ELDDemoTargetMode Delivery, const FLDDemoEffectDefinition& Row);

    // A completed recipe's rows on a skill of Delivery, once per skill however many copies its cards have: the authored rows
    // that act there (RecipeRowActs), fixed amounts grown for Level, a ground_mark leaving the recipe's ground element. False
    // when a row does not grow within the numeric domain.
    LOCKDOWN_API bool RecipeRows(const FLDDemoRecipeDefinition& Recipe, ELDDemoTargetMode Delivery, int64 PerLevelBp, uint8 Level,
        TArray<FLDDemoEffectDefinition>& Out);

    // Phase 2E 同名双卡: the copies of Card a recipe asks for (0 without a recipe or when it names another card).
    LOCKDOWN_API int32 RecipeCopiesOf(const FLDDemoRecipeDefinition* Recipe, FName Card);
    // The copies of Card the completed recipes ask for: the most any of them asks (a copy counts toward every one).
    LOCKDOWN_API int32 RecipesCopiesOf(TConstArrayView<const FLDDemoRecipeDefinition*> Recipes, FName Card);
    // The share a copy of a card adds on its host (LDEffectOps::ScaleCopy): 10000 for the first copy and for every copy the
    // host's completed recipe asks for, DuplicateShareBp (CARDS.DuplicateCopyShare) for each further one. CopyIndex counts from 0.
    LOCKDOWN_API int64 CopyShareBp(int32 CopyIndex, int32 RecipeCopies, int64 DuplicateShareBp);
    // 二阶形态 (Phase 2E): a crafted skill holding a second copy of one build card that its recipe does not ask for (the skill's
    // look and sound step up a tier, LDCastLook::Evolved). Cards: the build cards on the skill, one entry per copy.
    LOCKDOWN_API bool HasEvolvedPair(TConstArrayView<FName> Cards, const FLDDemoRecipeDefinition* Recipe);
    // The same read beside every completed recipe (RecipesCopiesOf).
    LOCKDOWN_API bool HasEvolvedPairOf(TConstArrayView<FName> Cards, TConstArrayView<const FLDDemoRecipeDefinition*> Recipes);
    // The same read over the cards Projection installs on the learned skill Active (of Delivery).
    LOCKDOWN_API bool SkillEvolved(const FLDAttributeProjection& Projection, FName Active, const FLDDemoContentDefinitions& Content,
        ELDDemoTargetMode Delivery);

    // Folds one installed copy's level-grown effects into the host's terms:
    //   damage               base and every ratio add into the face's one package, resolved as one hit;
    //   zone_damage          base and every ratio add into the one package;
    //   burn/breach          stacks add;
    //   slow                 the strongest ratio, durations add;
    //   stun                 durations add (the shared control diminishing still applies when it lands);
    //   knockback            distances add, the longest travel time;
    //   pull                 distances add, the longest travel time and stop distance; toward the centre if any copy says so;
    //   wet/electrify/chill/rot, zone_wet, dispel_slow  present once (rot keeps its longest terms);
    //   shield, heal         base and ratios add (a shield keeps its longest duration);
    //   momentum_gain/steal  amounts add (a steal keeps its largest share);
    //   dash_back, dash      distances add, the longest travel time;
    //   self_buff            the strongest damage cut, durations add;
    //   hp_damage            both shares and the monster cap add;
    //   chain_bounce         bounces add, the largest radius and share, the shortest interval;
    //   projectile_pierce    extra bodies add, the largest share;
    //   swap, cleanse        present once;
    //   zone                 the largest radius; durations and pulse counts add at the one build-card interval;
    //   zone_slow            the strongest ratio, the longest duration, the shortest interval; zone_burn stacks add;
    //   bag                  lives and durations add, the largest body, blast, wall and live count;
    //   contact_trap         one mine per copy (Count), the longest life, the largest radii and fuse;
    //   bag/contact_trap     land beside the host's ground_impact, which stays: the creation carries the release's hit payload;
    //   craft_cost           momentum, cooldown and windup add into the host; its health and self slow fold into one
    //                        craft_cost row of the host (health shares add, held at MaxCastHealthBp, the strongest slow,
    //                        slow durations add).
    // False (with Error) when a payload operation cannot be delivered by Mode (or no effect of the copy acts there); a term
    // past its numeric domain is held there instead (product decision 2026-12: stacking never refuses a deliverable copy).
    // Layer: the copy's card (its native id); the zone rows of different cards stay separate ground layers (each its own
    // radius, pulses and payload), copies of one card merge into one layer.
    LOCKDOWN_API bool AddCopy(ELDDemoTargetMode Mode, TConstArrayView<FLDDemoEffectDefinition> Effects,
        FLDDemoAbilityValues& Values, int64& WindupMs, FString& Error, uint16 Layer = 0);

    // Whether Op is a zone row (zone or one of its payloads), kept per ground layer.
    LOCKDOWN_API bool IsZoneOp(ELDDemoEffectOp Op);

    // Folds every build card installed on Active (FLDAttributeProjection::InstalledCards) into the host's terms, the component
    // copies of the recipes they complete without their craft_cost momentum, health and windup (RecipeWaivers,
    // WaiveCraftCost), then the payload rows of every recipe they complete (SkillRecipes, RecipeRows; each recipe's zone rows
    // on its layer card's ground layer; a recipe row that does not merge leaves the skill as its cards and the other recipes
    // made it; what a recipe adds is marked in FLDDemoEffectDefinition::RecipeShareBp, 配方豁免: it never makes a heavy move),
    // then ApplyNonAttack when Active is a 非攻击 slot (FLDAttributeProjection::NonAttackActives), then FoldOverBar (a
    // cost past MOMENTUM.Max becomes cooldown). The recipes' modifier rows reach their handlers through
    // LDCombatSourceRules::CollectCardEffects.
    LOCKDOWN_API bool Compose(const FLDAttributeProjection& Projection, FName Active, const FLDCompileContent& Content,
        ELDDemoTargetMode Mode, FLDDemoAbilityValues& Values, int64& WindupMs, FString& Error);
}
