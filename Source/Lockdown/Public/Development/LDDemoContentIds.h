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
enum class ELDDemoFinalModId : uint8
{
    FinalHitAndRun=25, FinalClearOut=26, FinalKillSeconds=27, FinalUsurp=28,
    FinalCarryFlag=29, FinalCage=30, FinalPrivatePole=31, FinalDoubleYellow=32
};
// Issue #287 spec §7 build cards: A01-A19 take 200-218, K01-K25 219-243, D01-D12 244-255 and Y01-Y29 256-284 (P2, P4 and the
// #292 P5 cards); the element medals 285-289. The #198 components 0-199 and the single-element cards 214-218, 237-242 and 255
// and the deleted perfect-dodge/overdrive cards 247, 252, 266 and 296 are retired and never reused.
enum class ELDDemoCardId : uint16
{
    CardThirdBreath=200, CardPunchThink=201, CardSolidPunch=202, CardThirdShove=203, CardLongArm=204, CardBothHands=205,
    CardWideSwing=206, CardFistSkill=207, CardQuickHands=208, CardSlowCraft=209, CardScholarPunch=210, CardHeatedUp=211,
    CardMuscleMemory=212, CardBreachFist=213, CardNextUp=219,   CardSetupLine=222, CardPinAmp=223,
    CardEncore=224, CardCrowdHit=225, CardAgainNow=226, CardBigOne=227, CardLongReach=228,
      CardHeldBreath=232,   CardPractice=235,
    CardComboChain=236, CardBlastReload=243, CardBumpReset=244,  CardDashPunch=246,
    CardDoubleDash=248, CardPassThrough=249, CardHeadDown=250,  CardIceTrail=253,
    CardMoveTurf=254, CardSpikyHide=256, CardTakedown=257, CardHangOn=258, CardReactionRefund=259,
    CardWaveAfter=260, CardShellBurst=261, CardHardSkin=262, CardBallKick=263, CardSkillCrit=264, CardSkillDrain=265,
    CardDoubleStall=267, CardThickHide=268, CardOverfed=269, CardBerserk=270, CardQuickBrain=271,
    CardPunchHeal=272, CardRunHit=273, CardGrowFat=274, CardKillStreak=275, CardToughSkin=276, CardChargeUp=277,
    CardTurfGrowth=278, CardTally=279, CardLiveWire=280, CardLongSoak=281, CardLouderBlast=282, CardEndlessBurn=283,
    CardBurnGuard=284,
    CardBrainSpeed=290, CardSpellbladeEcho=291, CardHeavyMallet=292, CardLetBulletsFly=293, CardEagleStance=294,
    CardRunawayTrain=295, CardSkateBlade=297, CardTonnageCrush=298, CardHulkingPresence=299,
    CardIronHedgehog=300, CardReactivePlating=301, CardDesperado=302, CardFuelTheFire=303, CardRogueWorks=304,
    CardMartialScholar=305,
    BuildBlaze=306, BuildFrost=307, BuildHeavy=308, BuildSoak=309, BuildSnare=310, BuildSpark=311,
    BuildGravity=312, BuildWall=313, BuildGroundFire=314, BuildPuddle=315, BuildGuard=316, BuildMend=317, BuildLeech=318,
    BuildMine=319, BuildHook=320, BuildDrain=321, BuildSurge=322, BuildBloodPact=323, BuildRecoil=324, BuildRot=325
};
enum class ELDDemoMonsterId : uint8 { MonsterScavenger=1, MonsterGuardian=2, MonsterDean=3, MonsterAdvisor=4, MonsterPromoter=5, MonsterCourier=6, MonsterAgent=7, MonsterGuard=8, MonsterAuditor=9, MonsterClient=10, MonsterDirector=11, MonsterFinalClient=12, MonsterProperty=13 };
// Public status ids stay below 64 (the observation uniqueness check is a 64-bit mask; #112 C2 uses 20, #147 v7 25..26,
// #198 elements 30..32, issue #287 P4 chill and rot 36..37).
// Retired status identities must never be reused: 7..8, 11, 15..19, 21..24, 28..29, 33 (native_ids.json retired_ranges).
enum class ELDDemoStatusId : uint8 { Root=1, Shield=2, CampReturning=3, RespawnProtection=4,
    Slow=5, StatBoost=6, Exposed=9, Taunt=10,
    Disarm=12, Stun=13, Empowered=14,
    Knockback=20, Silence=25, Burn=26, AttackSlowed=27,
    Wet=30, Electrified=31, Braced=32, CampEnraged=34, CampGuarding=35, Chilled=36, Rotten=37 };
// Effect operations of the crafted deliveries and the build cards' payloads, the cards (196..232; issue #287 spec §7), the
// P4 element/ground-state operations (233..242), the #292 P5 card operations (243..255) and the #345 card operations
// (263..278), the build card cost (279), the build card heal (280), the generic passives (281..286) and the build card atoms (92, 153, 177, 287..291).
// Dash (8) is the innate D dash's move. Retired operation identities must never be reused (native_ids.json retired_ranges): 3..6, 9..11, 13, 15..20, 23, 25..30,
// 32..36, 38..39, 41..49, 51, 53, 55..69, 72..76, 78, 80, 82..89, 93, 95..96, 100, 102, 104, 120..129, 131..137,
// 139..145, 147..152, 154..155, 159..163, 165..171, 174..175, 178..183, 185..195, 235..237, 252, 254, 256..262, 269.
enum class ELDDemoEffectOp : uint16
{
    Damage=1, Shield=2, Lifesteal=7, Dash=8, Slow=12, SelfArea=14,
    Stun=21, EmpowerBasic=22, Thorns=24, TriggeredShield=31, DispelSlow=37, Knockback=40, Zone=50, ZoneSlow=52,
    ZoneDamage=54, Breach=70, Burn=71, ZoneBurn=77, GroundImpact=79,
    ContactTrap=81, Wet=90, Electrify=91, ChainBounce=92, ZoneWet=94,
    BasicElement=101, IdleReadyAmp=103, CooldownCost=130, KnockbackImpact=138, SkillLifesteal=146, ProjectilePierce=153,
    HitHasteOther=156, SetupMark=157, ReactionHaste=158,
    Pull=164, MomentumGain=172, MomentumSteal=173,
    DashBack=176, SelfBuff=177,
    ShieldBurstBreak=184,
    ComboMomentum=196, BasicCooldownCut=197, ComboSkillHit=198, ComboKnockback=199, ComboDouble=200,
    OvercapExtraHit=201, BasicApRider=202, FocusAttackSpeed=203, SkillHitMomentum=204, AutoRecast=205,
    SkillDamageFactor=206, HpCost=207, SkillAdRider=208, SkillGrowth=209, SkillElement=210, DashContactReset=211,
    DashSplit=212, DashPhase=213, DashContactElement=214, TakedownReset=215, LastStand=216, ReactionMomentum=217,
    ReactionElement=218, SkillCrit=219, LifestealSkills=220, ArmorToHp=221, OverhealShield=222, MissingHpAttackSpeed=223,
    HasteMomentum=224, HealGrowth=225, KillGrowth=226, ControlGrowth=227, IdleCharge=228, ElementAura=229,
    ElementDuration=230, ReactionFactor=231, BurnCap=232,
    Rot=233, Chill=234, DashIce=238, GroundRelocate=239, DoubleStall=240,
    GroundGrowth=241, Bag=242,
    BasicProjectile=243, ComboSweep=244, ComboCast=245, SpeedFactor=246, HitGrowth=247, ControlAmp=248, Reshape=249,
    ShieldSpend=250, RecentCastAmp=251, DashRam=253, Tally=255,
    BrainSpeed=263, SpellbladeEcho=264, HeavyMallet=265, ProjectileFlightAmp=266, EagleStance=267,
    RunawayTrain=268, SkateBlade=270, TonnageCrush=271, HulkingPresence=272,
    IronHedgehog=273, ReactivePlating=274, Desperado=275, FuelTheFire=276, RogueWorks=277, MartialScholar=278,
    CraftCost=279, Heal=280,
    DeliveryAmp=281, EffectAmp=282, BagBurst=283, CritHeal=284, ShortHpCost=285, ArmorToAd=286,
    Swap=287, Cleanse=288, HpDamage=289, HitRefund=290, StatScale=291, NoDamage=292,
    Flight=293, ProjectileReturn=294, WallBounce=295, ReflectStance=296, BagReflect=297, DisplaceResist=298, ZoneSteady=299, Bleed=300,
    ControlGuard=301, ControlRebound=302, AllIn=303, SlideOn=304, LockBreak=305
};
