#include "Development/LDDemoContentJson.h"

#include "Development/LDDemoContentMath.h"
#include "Framework/LDMatchTimeline.h"
#include "Framework/LDPacingTypes.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDSkillGrowth.h"
#include "../Region/LDMapGeometryJson.h"

namespace LDDemoContent
{
namespace
{
// Every attribute clamps to its catalog bounds in the projection (#112 §4), so no source combination is refused; what
// remains to check is that every damage or shield term stays inside int64 at the extreme attributes.
bool BuildEnvelope(const FLDDemoContentDefinitions& D, FNumbers& N, FCheck& Check)
{
    const auto& P = D.Parameters;
    const auto CheckEffect = [&N, &P](const FLDDemoEffectDefinition& Effect, const FString& Path)
    {
        const ELDDemoEffectOp Op = Effect.GetOp();
        const bool bDamage = Op == ELDDemoEffectOp::Damage || Op == ELDDemoEffectOp::EmpowerBasic || Op == ELDDemoEffectOp::ZoneDamage;
        if (!bDamage && Op != ELDDemoEffectOp::Shield)
        {
            return true;
        }
        int64 Base, AP, AD, Resist, Sum;
        if (!N.Mul64(Effect.BaseP2, 10000, Base, Path) || !N.Mul64(P.AP.MaxP2, Effect.APRatioBp, AP, Path)
            || !N.Add64(Base, AP, Sum, Path)
            || !N.Mul64(P.AD.MaxP2, Effect.ADRatioBp, AD, Path) || !N.Add64(Sum, AD, Sum, Path)
            || !N.Mul64(P.Resist.MaxP2, Effect.ResistRatioBp, Resist, Path)
            || !N.Add64(Sum, Resist, Sum, Path))
        {
            return false;
        }
        int64 HP;
        return !bDamage || (N.Mul64(P.MaxHP.MaxP2, Effect.MaxHPRatioBp, HP, Path) && N.Add64(Sum, HP, Sum, Path));
    };
    // Generic growth for cards and periodic effects. Deliveries use the snapshot's per-effect rules below.
    int64 Growth = 0, Factor = 0;
    if (!N.Mul64(FMath::Max(D.Progression.MaxLevel - 1, 0), P.SkillGrowthPerLevelBp, Growth, TEXT("SKILL.GrowthPerLevel"))
        || !N.Add64(10000, Growth, Factor, TEXT("SKILL.GrowthPerLevel")))
    {
        return false;
    }
    const auto Grow = [&N, Factor](int64 AmountP2, int64& Out, const FString& Path)
    {
        int64 Product = 0;
        if (!N.Mul64(AmountP2, Factor, Product, Path)) { return false; }
        Out = Product / 10000;
        return true;
    };
    for (const auto& Ability : D.Abilities)
    {
        FLDDemoAbilityValues Top;
        if (!Check.Require(LDSkillGrowth::GrowDelivery(Ability, P, uint8(D.Progression.MaxLevel), Top),
            Ability.Id, TEXT("level growth multiplication overflow"))) { return false; }
        for (const auto& Effect : Top.Effects)
        {
            if (!CheckEffect(Effect, Ability.Id)) { return false; }
        }
    }
    for (const auto& Card : D.Cards)
    {
        for (const auto& Effect : Card.Effects)
        {
            FLDDemoEffectDefinition Grown = Effect;
            if (!Grow(Effect.BaseP2, Grown.BaseP2, Card.Id) || !CheckEffect(Grown, Card.Id)) { return false; }
        }
    }
    int64 BurnBase = 0, BurnAP = 0, BurnTotal = 0;
    if (!Grow(P.BurnPerSecP2, BurnBase, TEXT("COMBAT.BurnPerSec")) || !N.Mul64(P.AP.MaxP2, P.BurnAPRatioBp, BurnAP, TEXT("COMBAT.BurnAPRatioPerSec"))
        || !N.Add64(BurnBase, BurnAP / 10000, BurnTotal, TEXT("COMBAT.BurnPerSec")))
    {
        return false;
    }
    int64 RotBase = 0, RotAP = 0, RotTotal = 0;
    if (!Grow(P.Elements.RotPerSecP2, RotBase, TEXT("COMBAT.RotPerSec"))
        || !N.Mul64(P.AP.MaxP2, P.Elements.RotAPRatioPerSecBp, RotAP, TEXT("COMBAT.RotAPRatioPerSec"))
        || !N.Add64(RotBase, RotAP / 10000, RotTotal, TEXT("COMBAT.RotPerSec")))
    {
        return false;
    }
    return Check.Good;
}

}

bool ValidateNumbers(const FLDDemoContentDefinitions& D, FCheck& Check)
{
    FNumbers N(Check);
    const auto& P = D.Parameters;
    for (const FLDDemoP2Bounds* Bounds : {&P.MaxHP, &P.AD, &P.AP, &P.Resist})
    {
        int64 Growth, Final;
        if (!N.Mul64(D.Progression.MaxLevel - 1, Bounds->PerLevelP2, Growth, TEXT("stat bounds"))
            || !N.Add64(Bounds->BaseP2, Growth, Final, TEXT("stat bounds"))
            || !Check.Require(Bounds->MinP2 <= Bounds->BaseP2 && Final <= Bounds->MaxP2,
                TEXT("stat bounds"), TEXT("base/level growth is outside the declared bounds")))
        {
            return false;
        }
    }
    for (const FLDDemoRateBounds* Bounds : {&P.HPRegen})
    {
        const FExact Final = N.Add(N.Value(Bounds->Base),
            N.Mul(N.Value(D.Progression.MaxLevel - 1), N.Value(Bounds->PerLevel)));
        if (!Check.Require(N.LE(N.Value(Bounds->Min), N.Value(Bounds->Base)) && N.LE(Final, N.Value(Bounds->Max)),
            TEXT("regeneration bounds"), TEXT("base/level growth is outside the declared bounds")))
        {
            return false;
        }
    }
    if (!Check.Require(P.MaxHP.MinP2 > 0 && P.MaxHP.BaseP2 > 0 && P.AD.BaseP2 > 0,
        TEXT("character"), TEXT("initial HP and attack must be positive"))
        || !Check.Require(P.CooldownHasteBaseP2 <= P.CooldownHasteMaxP2, TEXT("haste"), TEXT("inverted bounds")))
    {
        return false;
    }
    for (const FLDDemoRationalBounds* Bounds : {&P.AttackSpeed, &P.MoveSpeedCmPerSec, &P.AttackRangeCm})
    {
        if (!Check.Require(N.LE(N.Value(Bounds->Min), N.Value(Bounds->Base))
            && N.LE(N.Value(Bounds->Base), N.Value(Bounds->Max)), TEXT("geometry/rate bounds"), TEXT("base outside bounds")))
        {
            return false;
        }
    }
    int64 Interval;
    if (!Check.Require(N.LE(N.Mul(N.Value(2), N.Value(P.CollisionRadiusCm)), N.Value(P.AttackRangeCm.Base)),
            TEXT("basic attack"), TEXT("range requires overlapping bodies"))
        || !N.Interval(P.AttackSpeed.Base, Interval, TEXT("basic attack"))
        || !Check.Require(Interval == D.Character.BasicIntervalMs && P.BasicAttackWindupMs < Interval,
            TEXT("basic attack"), TEXT("derived interval mismatch or invalid windup")))
    {
        return false;
    }
    if (!Check.Require(P.AI.RetreatHPBp < P.AI.ResumeFarmHPBp && P.AI.ResumeFarmHPBp <= P.AI.HighCampEntryHPBp
        && P.AI.LowCampReserveHPBp <= P.AI.HighCampReserveHPBp && P.AI.HighCampReserveHPBp < P.AI.HighCampEntryHPBp
        && P.AI.RetryInitialBackoffMs <= P.AI.RetryMaxBackoffMs, TEXT("AI"), TEXT("inconsistent thresholds/backoff")))
    {
        return false;
    }
    // A whole 0.001 share keeps every P2 maximum an exact 1e-6 P2 per millisecond rate (LDTactical::SettleRegen).
    for (const int64 Bp : {P.OutOfCombatMaxHPRegenBp})
    {
        if (!Check.Require(P.OutOfCombatRegenDelayMs > 0 && Bp > 0 && Bp <= 10000 && Bp % 10 == 0, TEXT("REGEN"),
            TEXT("out-of-combat recovery needs a positive delay and a positive multiple of 0.001 of the maximum per second")))
        {
            return false;
        }
    }
    // D27 (#79): the leader circle always contains the leader and the minimum level exists.
    {
        const auto& Radius = P.LeaderCircleRadiusCm;
        const auto& Offset = P.LeaderCircleMaxOffsetCm;
        const bool bContained = Radius.Denominator > 0 && Offset.Denominator > 0 && Offset.Numerator > 0
            && double(Offset.Numerator) / double(Offset.Denominator) <= double(Radius.Numerator) / double(Radius.Denominator);
        if (!Check.Require(bContained && P.LeaderMinLevel >= 1 && P.LeaderMinLevel <= D.Progression.MaxLevel, TEXT("LEADER"),
            TEXT("the circle must contain the leader and the level must exist")))
        {
            return false;
        }
    }
    // #198 outer §5: the drops land at strictly increasing field progress instants, each announced after T=0 and gone
    // unclaimed before the next announcement; the last one is gone before the final field, which has no build reward
    // target. Camp markers reveal inside their segment.
    {
        const int64 TimedFieldMs = LDPacing::TimedFieldMs(P);
        bool bDrops = TimedFieldMs > 0 && !P.AirdropLandMs.IsEmpty() && P.AirdropLandMs.Num() <= 6 && P.AirdropAnnounceLeadMs > 0
            && P.AirdropExpireMs > 0 && P.AirdropAnnounceLeadMs <= P.AirdropLandMs[0];
        for (int32 Index = 0; bDrops && Index < P.AirdropLandMs.Num(); ++Index)
        {
            const int64 Land = P.AirdropLandMs[Index];
            const int64 Gone = Land <= TimedFieldMs - P.AirdropExpireMs ? Land + P.AirdropExpireMs : MAX_int64;
            const int64 Next = Index + 1 < P.AirdropLandMs.Num() ? P.AirdropLandMs[Index + 1] - P.AirdropAnnounceLeadMs : TimedFieldMs;
            bDrops = Land > 0 && Gone <= Next;
        }
        if (!Check.Require(bDrops, TEXT("AIRDROP"),
                TEXT("drops must be announced after T=0, leave before the next announcement and before the final field"))
            || !Check.Require(P.CampMarkRevealMs > 0 && P.CampMarkRevealMs < LDPacing::ShortestFieldSegmentMs(P), TEXT("CAMPMARK.RevealSec"),
                TEXT("a camp marker must be revealed inside its field segment"))
            || !Check.Require(D.Boss.AppearAtMs > 0 && D.Boss.AppearAtMs < D.Boss.LeaveAtMs && D.Boss.LeaveAtMs <= TimedFieldMs,
                TEXT("boss"), TEXT("the Boss must appear before it leaves, and leave before the final field")))
        {
            return false;
        }
    }
    if (!Check.Require(P.AirdropHealMaxHPBp > 0 && P.AirdropMomentumP2 > 0 && P.AirdropMoveSpeedBp > 0
        && P.AirdropMoveSpeedMs > 0, TEXT("AIRDROP"),
        TEXT("the airdrop healing, momentum and move-speed rewards must all be positive")))
    {
        return false;
    }
    if (!Check.Require(P.RuneSpeedWeightBp + P.RuneArcaneWeightBp + P.RuneStealthWeightBp
            + P.RuneShieldWeightBp + P.RuneDamageWeightBp == 10000
        && P.RuneLowDropBp < P.RuneMidDropBp && P.RuneMidDropBp < P.RuneHighDropBp && P.RuneHighDropBp < P.RuneUpperDropBp
        && P.RuneUpperDropBp < P.RuneEliteDropBp && P.RuneEliteDropBp < P.RuneAncientDropBp
        && P.RuneMapCount + P.FieldMapRecoveryCount <= 48,
        TEXT("RUNE"), TEXT("invalid rune weights, tier chances or map count")))
    {
        return false;
    }
    // Turf Rush: a spray fits after the unlock, the delivery channel ends inside the emblem's life, and both gate and
    // pickup disks are positive.
    if (!Check.Require(P.ShowdownUnlockDelayMs + P.CaptureSprayMs <= P.ShowdownDurationMs
            && P.TurfDeliverMs < P.TurfEmblemLifeMs && P.TurfEmblemLifeMs < P.ShowdownDurationMs
            && P.TurfCooldownMs < P.ShowdownDurationMs && P.TurfRespawnMs < P.ShowdownDurationMs
            && P.TurfMintShieldMs < P.ShowdownDurationMs
            && N.LT(N.Value(0), N.Value(P.TurfDeliveryRadiusCm)) && N.LT(N.Value(0), N.Value(P.TurfPickupRadiusCm)),
            TEXT("TURF"), TEXT("turf, delivery, emblem, respawn and shield clocks or radii are inconsistent")))
    {
        return false;
    }
    // APP_SPEC §2.1: the hotspot vote closes inside every planning window, leaving time to react to its result.
    if (!Check.Require(P.Daily.VoteMs > 0 && P.Daily.VoteMs < FMath::Min(P.RestOpeningBuildMs, P.RestBuildMs), TEXT("DAILY.VoteSec"),
            TEXT("the hotspot vote closes inside every planning window")))
    {
        return false;
    }
    // D21 (#79): the dorm's fast recovery uses the same exact integration as out-of-combat recovery.
    for (const int64 Bp : {P.DormMaxHPRegenBp})
    {
        if (!Check.Require(P.DormRegenDelayMs > 0 && Bp > 0 && Bp <= 10000 && Bp % 10 == 0, TEXT("DORM"),
            TEXT("dorm recovery needs a positive delay and a positive multiple of 0.001 of the maximum per second")))
        {
            return false;
        }
    }
    // Spec §3.13: a shelf of distinct cards.
    if (!Check.Require(P.Shop.CardSlots <= D.Cards.Num(), TEXT("SHOP.CardSlots"), TEXT("a shelf shows distinct cards")))
    {
        return false;
    }
    // #198 points: the opening grant and one grant per level-up to the cap stay inside int64.
    int64 LevelPoints = 0, TotalPoints = 0;
    if (!N.Mul64(D.Progression.MaxLevel - 1, P.PointsPerLevel, LevelPoints, TEXT("GROWTH.PointsPerLevel"))
        || !N.Add64(P.OpeningPoints, LevelPoints, TotalPoints, TEXT("GROWTH.OpeningPoints")))
    {
        return false;
    }
    int64 TotalXP = 0;
    if (!Check.Require(D.Progression.XPThresholds[0] == 0, TEXT("progression"), TEXT("level one starts at zero XP")))
    {
        return false;
    }
    for (int32 I = 0; I < D.Progression.MaxLevel - 1; ++I)
    {
        int64 Growth = 0, Increment = 0;
        if (!N.Mul64(I, P.XPIncreasePerLevel, Growth, TEXT("XP"))
            || !N.Add64(P.XPBaseToNext, Growth, Increment, TEXT("XP")))
        {
            return false;
        }
        const int64 Level = I + 1;
        if (Level >= P.XPSteepFromLevel - 1 && P.XPSteepExtraPerLevel > 0)
        {
            int64 Steep = 0;
            if (!N.Mul64(Level - (P.XPSteepFromLevel - 2), P.XPSteepExtraPerLevel, Steep, TEXT("XP"))
                || !N.Add64(Increment, Steep, Increment, TEXT("XP")))
            {
                return false;
            }
        }
        if (Level >= P.XPTailFromLevel - 1 && !N.Add64(Increment, P.XPTailExtraPerLevel, Increment, TEXT("XP")))
        {
            return false;
        }
        if (!N.Add64(TotalXP, Increment, TotalXP, TEXT("XP"))
            || !Check.Require(D.Progression.XPToNext[I] == Increment && D.Progression.XPThresholds[I + 1] == TotalXP,
                TEXT("progression"), TEXT("threshold/derived increment does not match the XP formula")))
        {
            return false;
        }
    }
    int64 Growth, Reward;
    if (!N.Mul64(D.Progression.MaxLevel - 1, P.PlayerXPPerLevel, Growth, TEXT("player XP reward"))
        || !N.Add64(P.PlayerXPBase, Growth, Reward, TEXT("player XP reward")))
    {
        return false;
    }
    // Three species per camp tier in any order, then the Boss row appended by the importer.
    TSet<ELDDemoCampTier> CampTiers;
    for (int32 Index = 0; Index < D.Monsters.Num() - 1; ++Index) { CampTiers.Add(D.Monsters[Index].Tier); }
    if (!Check.Require(D.Monsters.Num() == 19 && CampTiers.Num() == 6 && !CampTiers.Contains(ELDDemoCampTier::Boss)
        && D.Monsters.Last().Tier == ELDDemoCampTier::Boss && D.Monsters.Last().Id == D.Boss.Id, TEXT("camps"),
        TEXT("six camp tiers with three species each and exactly one Boss are required")))
    {
        return false;
    }
    for (const ELDDemoCampTier Tier : {ELDDemoCampTier::Low,ELDDemoCampTier::Mid,ELDDemoCampTier::High,ELDDemoCampTier::Upper,
        ELDDemoCampTier::Elite,ELDDemoCampTier::Ancient})
    {
        const FLDDemoMonsterDefinition* First=nullptr;
        int32 Count=0;
        for (const auto& M:D.Monsters)
        {
            if(M.Tier!=Tier){continue;} ++Count;
            if(!First){First=&M;}
            if(!Check.Require(M.CountPerCamp==First->CountPerCamp && M.RewardXP==First->RewardXP
                && M.Skill.Every>0 && M.Skill.RatioBp*M.Skill.Pulses<=22500,
                M.Id,TEXT("inconsistent camp pool or invalid monster skill"))){return false;}
        }
        if(!Check.Require(Count==3,TEXT("camps"),TEXT("each camp tier requires three species"))){return false;}
    }
    // #97 camp growth: a positive stage length, 1..255 stages (the stage is one byte), and every scaled value fits.
    {
        int64 Product = 0, Factor = 0;
        bool bGrowth = P.CampGrowthStagesPerSegment > 0 && P.CampGrowthStagesPerSegment <= P.CampGrowthMaxStage && P.CampGrowthMaxStage >= 1 && P.CampGrowthMaxStage <= MAX_uint8
            && P.CampGrowthResistPerStageP2 >= 0;
        for (const int64 Bp : {P.CampGrowthHPPerStageBp, P.CampGrowthAttackPerStageBp, P.CampGrowthRewardXPPerStageBp})
        {
            bGrowth = bGrowth && Bp >= 0 && N.Mul64(Bp, P.CampGrowthMaxStage, Product, TEXT("CAMP.Growth"))
                && N.Add64(10000, Product, Factor, TEXT("CAMP.Growth"));
        }
        for (int32 Index = 0; bGrowth && Index < D.Monsters.Num()-1; ++Index)
        {
            const FLDDemoMonsterDefinition& Monster = D.Monsters[Index];
            bGrowth = N.Mul64(Monster.HPP2, 10000 + P.CampGrowthHPPerStageBp * P.CampGrowthMaxStage, Product, Monster.Id)
                && N.Mul64(Monster.AttackP2, 10000 + P.CampGrowthAttackPerStageBp * P.CampGrowthMaxStage, Product, Monster.Id)
                && N.Mul64(Monster.RewardXP, 10000 + P.CampGrowthRewardXPPerStageBp * P.CampGrowthMaxStage, Product, Monster.Id)
                && N.Mul64(P.CampGrowthResistPerStageP2, P.CampGrowthMaxStage, Factor, Monster.Id)
                && N.Add64(Monster.ResistP2, Factor, Product, Monster.Id);
        }
        if (!Check.Require(bGrowth, TEXT("CAMP.Growth"), TEXT("camp growth needs a positive stage, 1..255 stages and in-range scaled values")))
        {
            return false;
        }
        // D3 personal commissions: grown like a camp reward, so the full reward must fit the same scaling.
        if (!Check.Require(P.CommissionFirstSegment >= 1 && P.CommissionFirstSegment <= FLDTimelineParameters::TimedSegments
                && P.CommissionBaseXP > 0 && P.CommissionMidRewardBp > 0 && P.CommissionMidRewardBp <= 10000
                && N.Mul64(P.CommissionBaseXP, 10000 + P.CampGrowthRewardXPPerStageBp * P.CampGrowthMaxStage, Product, TEXT("COMMISSION.BaseXP")),
                TEXT("COMMISSION"), TEXT("commissions need a timed first segment, a positive reward and a share of it in (0, 1]")))
        {
            return false;
        }
    }
    // Camp cards: body cards whose every operation runs on a camp member, enough of them for each tier's draw without repeats.
    {
        int32 CampCards = 0;
        for (const FLDDemoCardDefinition& Card : D.Cards)
        {
            if (!Card.bCamp) { continue; }
            ++CampCards;
            bool bRuns = Card.Form == ELDCardForm::Body;
            for (const FLDDemoEffectDefinition& Effect : Card.Effects) { bRuns = bRuns && LDCampGrowth::CampCardOp(Effect.GetOp()); }
            if (!Check.Require(bRuns, Card.Id, TEXT("a camp card is a body card whose operations run on a camp member"))) { return false; }
        }
        if (!Check.Require(FMath::Max(FMath::Max3(P.CampHighCards, P.CampEliteCards, P.CampAncientCards),
                FMath::Max(P.CampMidCards, P.CampUpperCards)) <= CampCards, TEXT("CAMP"),
            TEXT("every camp tier draws its cards from the camp cards without repeats"))) { return false; }
    }
    // D26 (#79): the Boss body is contender-sized, reaches past both radii, sees farther than it hits, winds up inside its
    // interval and stays inside the move speed clamp. It carries no kill buff (#198 outer §5 removed the approval buff).
    {
        const FLDDemoMonsterDefinition& Body = D.Monsters.Last();
        if (!Check.Require(N.EQ(N.Value(Body.CollisionRadiusCm), N.Value(P.CollisionRadiusCm))
                && N.LE(N.Add(N.Value(Body.CollisionRadiusCm), N.Value(P.CollisionRadiusCm)), N.Value(Body.AttackRangeCm))
                && N.LT(N.Value(Body.AttackRangeCm), N.Value(D.Boss.AggroRadiusCm)), TEXT("boss"), TEXT("invalid Boss collision/range/aggro geometry"))
            || !Check.Require(Body.AttackWindupMs < Body.AttackIntervalMs && D.Boss.AppearAtMs > 0 && D.Boss.AttackerMemoryMs > 0,
                TEXT("boss"), TEXT("invalid Boss timing"))
            || !Check.Require(N.LE(N.Value(P.MoveSpeedCmPerSec.Min), N.Value(Body.MoveSpeedCmPerSec))
                && N.LE(N.Value(Body.MoveSpeedCmPerSec), N.Value(P.MoveSpeedCmPerSec.Max)), TEXT("boss"), TEXT("Boss move speed outside the clamp")))
        {
            return false;
        }
    }
    for (const auto& Monster : D.Monsters)
    {
        if (Monster.Tier == ELDDemoCampTier::Boss) { continue; }
        int64 RewardTotal;
        if (!N.Interval(Monster.AttackSpeed, Interval, Monster.Id)
            || !Check.Require(Interval == Monster.AttackIntervalMs && Monster.AttackWindupMs < Interval,
                Monster.Id, TEXT("derived attack interval mismatch or invalid windup"))
            || !Check.Require(N.LE(N.Add(N.Value(Monster.CollisionRadiusCm), N.Value(P.CollisionRadiusCm)), N.Value(Monster.AttackRangeCm))
                && N.LT(N.Value(Monster.AttackRangeCm), N.Value(Monster.LeashRadiusCm)), Monster.Id, TEXT("invalid collision/range/leash geometry"))
            || !Check.Require(Monster.PerceptionRadiusCm.Numerator == Monster.LeashRadiusCm.Numerator
                && Monster.PerceptionRadiusCm.Denominator == Monster.LeashRadiusCm.Denominator,
                Monster.Id, TEXT("derived perception radius differs from leash"))
            || !Check.Require(N.LE(N.Value(Monster.Skill.RangeCm),N.Value(Monster.LeashRadiusCm))
                && Monster.Skill.EvolveStage<=255 && Monster.Skill.EchoStage<=255,
                Monster.Id,TEXT("monster skill exceeds the leash or stage storage bound"))
            || !N.Mul64(Monster.CountPerCamp, Monster.RewardXP, RewardTotal, Monster.Id))
        {
            return false;
        }
    }
    return BuildEnvelope(D, N, Check);
}

bool ValidateWorld(const FValue& Value, const FLDDemoContentDefinitions& D, const FLDDemoContentBundle& Bundle, FCheck& Check)
{
    FLDDemoWorldGeometry Geometry;
    FLDDemoContentDigest Source, Schema;
    return LDDemoWorld::Project(Value, D, Geometry, Check)
        && Hash(Bundle.WorldSource, Source, Check, TEXT("world author"))
        && Hash(Bundle.WorldAuthorSchema, Schema, Check, TEXT("world schema"))
        && Check.Require(Source == Geometry.SourceDigest && Schema == Geometry.AuthorSchemaDigest,
            TEXT("world provenance"), TEXT("world author/schema file bytes differ from the trusted payload"));
}
}
