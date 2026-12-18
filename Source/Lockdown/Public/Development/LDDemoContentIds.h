#pragma once

#include "CoreMinimal.h"

// Reservations describe the wire format, not an approved or enabled content set.
// Retired identities must never be reused: skill 0..61 and item 0..98, 107, 113..114.
enum class ELDDemoCharacterId : uint8 { CharacterDemo=1 };
// Abilities are the crafted delivery rows 137-148 (Q, W, E x ground, directional, targeted, self); 0-136 are retired.
enum class ELDDemoAbilityId : uint8
{
    CraftQGround=137, CraftQDirectional=138, CraftQTargeted=139, CraftQSelf=140,
    CraftWGround=141, CraftWDirectional=142, CraftWTargeted=143, CraftWSelf=144,
    CraftEGround=145, CraftEDirectional=146, CraftETargeted=147, CraftESelf=148
};
// #198: the five point-bought stats share the former attribute-card number space; 0-26 are retired.
enum class ELDDemoStatId : uint8
{
    StatPhysique=27, StatThickSkin=28, StatStrength=29, StatBrains=30, StatAgility=31
};
// The card library (r2, issue #402): passives and build cards keep their numbers from 200; the r2 additions take 326 on. Every
// number of a deleted card is retired (native_ids.json retired_ranges) and never reused.
enum class ELDDemoCardId : uint16
{
    CardThirdBreath=200, CardThirdShove=203, CardLongArm=204, CardWideSwing=206, CardMuscleMemory=212, CardNextUp=219,
    CardEncore=224, CardCrowdHit=225, CardLongReach=228, CardHeldBreath=232,
    CardPractice=235, CardBumpReset=244, CardDoubleDash=248, CardPassThrough=249, CardHeadDown=250, CardIceTrail=253,
    CardMoveTurf=254, CardTakedown=257, CardHangOn=258, CardThickHide=268, CardPunchHeal=272, CardKillStreak=275,
    CardLiveWire=280, CardSpellbladeEcho=291, CardHeavyMallet=292, CardSkateBlade=297, CardHulkingPresence=299,
    CardFuelTheFire=303, BuildBlaze=306, BuildFrost=307, BuildHeavy=308, BuildSoak=309, BuildSnare=310, BuildSpark=311,
    BuildGravity=312, BuildWall=313, BuildGuard=316, BuildMend=317, BuildLeech=318,
    BuildMine=319, BuildHook=320, BuildDrain=321, BuildBloodPact=323, BuildRecoil=324, BuildRot=325, BuildGouge=326,
    BuildBreach=327, BuildTonnage=328, BuildBulk=329, BuildIronHead=330, BuildRunHit=331, BuildHotHand=332,
    BuildQuickBrain=333, BuildRapidFire=334, BuildSwap=335, BuildSkewer=336, BuildContagion=337,
    BuildBolt=340, BuildShake=342, BuildPump=343,
    BuildRefresh=350,
    BuildLongSoak=352, BuildLouderBlast=353, BuildReactionRefund=354, BuildBleed=355, BuildSkid=357,
    BuildTurf=358, BuildStance=359, BuildBoomerang=360, BuildBulldozer=361, BuildBouncy=362, BuildLetFly=363,
    BuildDoubleStall=365, BuildHitBack=366, BuildAllIn=367, CardFistSkill=369,
    BuildIce=371,
    BuildWave=372,
    BuildBurnGuard=373,
    BuildApPush=375,
    BuildTally=376,
    BuildBallKick=377,
    BuildBowling=378,
    BuildLeash=380,
    BuildFanShot=381,
    BuildTape=383,
    BuildDemolish=386,
    BuildEscort=387,
    BuildLeap=388,
    BuildVanish=389,
    BuildFlop=390,
    BuildDesperado=391,
    CardPinAmp=393,
    BuildCharge=394, BuildShieldStore=395, BuildGift=396, BuildUnpack=397, BuildShare=399,
    BuildGang=401, BuildTab=402, BuildOnMyWay=403, BuildShieldStrike=405,
    CardSpikyHide=406, CardSetupLine=408, CardComboChain=409, CardChargeUp=410, CardEagleStance=411, CardHeatedUp=412,
    CardStickyFists=413, CardHandsFirst=415, BuildPassItOn=416, BuildJuggle=417, BuildNoLoitering=418,
    BuildShoveThrough=419, BuildBloodMoney=420
};
enum class ELDDemoMonsterId : uint8 { MonsterScavenger=1, MonsterGuardian=2, MonsterDean=3, MonsterAdvisor=4, MonsterPromoter=5, MonsterCourier=6, MonsterAgent=7, MonsterGuard=8, MonsterAuditor=9, MonsterClient=10, MonsterDirector=11, MonsterFinalClient=12, MonsterProperty=13, MonsterRider=14, MonsterDebtRunner=15, MonsterTout=16, MonsterCook=17, MonsterDumper=18, MonsterFumigator=19 };
// Public status ids stay below 64 (the observation uniqueness check is a 64-bit mask; #112 C2 uses 20, #147 v7 25..26,
// #198 elements 30..32, issue #287 P4 chill and rot 36..37; ST-03 owner-only windows 38..43).
// Retired status identities must never be reused: 7..8, 11, 15..19, 21..24, 28..29, 33 (native_ids.json retired_ranges).
enum class ELDDemoStatusId : uint8 { Root=1, Shield=2, CampReturning=3, RespawnProtection=4,
    Slow=5, StatBoost=6, Exposed=9, Taunt=10,
    Disarm=12, Stun=13, Empowered=14,
    Knockback=20, Silence=25, Burn=26, AttackSlowed=27,
    Wet=30, Electrified=31, Braced=32, CampEnraged=34, CampGuarding=35, Chilled=36, Rotten=37,
    ControlGuarded=38, PushResist=39, FlopReady=40, LockFree=41, Juggled=42, Shattered=43, Tethered=44 };
// Every ELDDemoStatusId with its content id, once: the importer's native id table and LDLog::StatusId expand it.
#define LD_DEMO_STATUS_LIST(X) \
    X(Root, "root") X(Shield, "shield") X(CampReturning, "camp_returning") X(CampEnraged, "camp_enraged") \
    X(CampGuarding, "camp_guarding") X(RespawnProtection, "respawn_protection") X(Slow, "slow") \
    X(StatBoost, "stat_boost") X(Exposed, "exposed") X(Taunt, "taunt") X(Disarm, "disarm") X(Stun, "stun") \
    X(Empowered, "empowered") X(Knockback, "knockback") X(Silence, "silence") X(Burn, "burn") \
    X(AttackSlowed, "attack_slowed") X(Wet, "wet") X(Electrified, "electrified") X(Braced, "braced") \
    X(Chilled, "chilled") X(Rotten, "rotten") X(ControlGuarded, "control_guarded") X(PushResist, "push_resist") \
    X(FlopReady, "flop_ready") X(LockFree, "lock_free") X(Juggled, "juggled") X(Shattered, "shattered") \
    X(Tethered, "tethered")
// Effect operations of the crafted deliveries and the build cards' payloads, the cards (196..232; issue #287 spec §7), the
// P4 element/ground-state operations (233..242), the #292 P5 card operations (243..255) and the #345 card operations
// (263..278), the build card cost (279), the build card heal (280), the generic passives (281..286) and the build card atoms (92, 153, 177, 287..291).
// Dash (8) is the innate D dash's move. Retired operation identities must never be reused (native_ids.json retired_ranges): 3..6, 9..11, 13, 15..20, 23, 25..30,
// 32..36, 38..39, 41..49, 51, 53, 55..69, 72..76, 78, 80, 82..89, 93, 95..96, 100, 102, 104, 120..137,
// 139..145, 147..152, 154..155, 159..163, 165..171, 174..175, 178..183, 185..195, 214, 225, 235..237, 252, 254, 256..262, 269, 274..275,
// 282, 285, 292, 297, 299, 302, 306, 314, 316..317, 328, 330.
enum class ELDDemoEffectOp : uint16
{
    Damage=1, Shield=2, Lifesteal=7, Dash=8, Slow=12, SelfArea=14,
    Stun=21, EmpowerBasic=22, Thorns=24, TriggeredShield=31, DispelSlow=37, Knockback=40, Zone=50, ZoneSlow=52,
    ZoneDamage=54, Breach=70, Burn=71, ZoneBurn=77, GroundImpact=79,
    ContactTrap=81, Wet=90, Electrify=91, ChainBounce=92, ZoneWet=94,
    BasicElement=101, IdleReadyAmp=103, KnockbackImpact=138, SkillLifesteal=146, ProjectilePierce=153,
    HitHasteOther=156, SetupMark=157, ReactionHaste=158,
    Pull=164, MomentumGain=172, MomentumSteal=173,
    DashBack=176, SelfBuff=177,
    ShieldBurstBreak=184,
    ComboMomentum=196, BasicCooldownCut=197, ComboSkillHit=198, ComboKnockback=199, ComboDouble=200,
    OvercapExtraHit=201, BasicApRider=202, FocusAttackSpeed=203, SkillHitMomentum=204, AutoRecast=205,
    SkillDamageFactor=206, HpCost=207, SkillAdRider=208, SkillGrowth=209, SkillElement=210, DashContactReset=211,
    DashSplit=212, DashPhase=213, TakedownReset=215, LastStand=216, ReactionMomentum=217,
    ReactionElement=218, SkillCrit=219, LifestealSkills=220, ArmorToHp=221, OverhealShield=222, MissingHpAttackSpeed=223,
    HasteMomentum=224, KillGrowth=226, ControlGrowth=227, IdleCharge=228, ElementAura=229,
    ElementKeep=230, ReactionFactor=231, BurnCap=232,
    Rot=233, Chill=234, DashIce=238, GroundRelocate=239, DoubleStall=240,
    GroundGrowth=241, Bag=242,
    BasicProjectile=243, ComboSweep=244, ComboCast=245, SpeedFactor=246, HitGrowth=247, ControlAmp=248, Reshape=249,
    ShieldSpend=250, RecentCastAmp=251, DashRam=253, Tally=255,
    BrainSpeed=263, SpellbladeEcho=264, HeavyMallet=265, ProjectileFlightAmp=266, EagleStance=267,
    RunawayTrain=268, SkateBlade=270, TonnageCrush=271, HulkingPresence=272,
    IronHedgehog=273, FuelTheFire=276, RogueWorks=277, MartialScholar=278,
    CraftCost=279, Heal=280,
    DeliveryAmp=281, BagBurst=283, CritHeal=284, ArmorToAd=286,
    Swap=287, Cleanse=288, HpDamage=289, HitRefund=290, StatScale=291,
    Flight=293, ProjectileReturn=294, WallBounce=295, ReflectStance=296, DisplaceResist=298, Bleed=300,
    ControlGuard=301, AllIn=303, SlideOn=304, LockBreak=305,
    ImpactMagic=307, TallyDouble=308, PushCrash=309, PushTransfer=310, PushRebound=311,
    Tether=312, ProjectileFan=313, Tape=315,
    Demolish=318, EscortBag=319, Leap=320, Flop=321, LowHpAmp=322, GroundMark=323, Charge=324,
    ShieldStore=325, ZoneAttach=326, CreationBurst=327, ShareYield=329, LinkLine=331,
    Tab=332, BlinkBack=333, HomeTurf=334, ProjectileCarry=335, ShieldDamage=336,
    ChaseSteal=337, ElementHandoff=338, Juggle=339, BulkShove=340, HpPaidDamage=341,
    RapidFire=342, SweetSpot=343, HeadOn=344, HpLead=345, GuardRebound=346, CrowdSurge=347, QuickWit=348,
    LeashHaste=349, CatchRefund=350, TabHeal=351, JuggleRefund=352, StanceBurst=353, BurstAgain=354, BodyRebound=355, IceDash=356
};
