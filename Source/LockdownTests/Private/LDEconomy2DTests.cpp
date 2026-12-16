#include "World/LDCampActivation.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/LDOpponentPolicy.h"
#include "Algo/Reverse.h"
#include "Combat/LDAssistRules.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDProgressionRules.h"
#include "Misc/AutomationTest.h"
#include "World/LDFieldMarkers.h"
#include "World/LDFieldPacing.h"
#include "World/LDLeaderNotice.h"
#include "LDTestApprovedFixture.h"

// Phase 2D economy (CONTENT_AND_BALANCE): the hungry camp rotation, the XP curve and overflow ladder, the AI's own point
// value, the headline event rewards and their soft cap, the point orbs' pick limit and the bounty pool.
namespace LDEconomy2DTests
{
// A test-only map of 64 camps (positions are not the approved world's): 16 per quadrant around the origin, each quadrant
// holding 2 Upper, 2 Elite, 4 High, 4 Mid and 4 Low camps at rising distances.
TArray<LDCampActivation::FCamp> MakeCamps()
{
    TArray<LDCampActivation::FCamp> Out;
    const ELDDemoCampTier Tiers[] = {ELDDemoCampTier::Upper, ELDDemoCampTier::Upper, ELDDemoCampTier::Elite, ELDDemoCampTier::Elite,
        ELDDemoCampTier::High, ELDDemoCampTier::High, ELDDemoCampTier::High, ELDDemoCampTier::High,
        ELDDemoCampTier::Mid, ELDDemoCampTier::Mid, ELDDemoCampTier::Mid, ELDDemoCampTier::Mid,
        ELDDemoCampTier::Low, ELDDemoCampTier::Low, ELDDemoCampTier::Low, ELDDemoCampTier::Low};
    const FVector2D Signs[] = {{1, 1}, {-1, 1}, {1, -1}, {-1, -1}};
    for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
    {
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Tiers); ++Index)
        {
            const double Reach = 1000. + 700. * Index;
            Out.Add({FName(*FString::Printf(TEXT("c%d_%02d"), Quadrant, Index)), Tiers[Index],
                FVector(Signs[Quadrant].X * Reach, Signs[Quadrant].Y * (500. + 300. * (Index % 5)), 0.)});
        }
    }
    return Out;
}

TSet<FName> ActiveIds(TConstArrayView<LDCampActivation::FCamp> Camps, const LDCampActivation::FPlan& Plan)
{
    TSet<FName> Out;
    for (int32 Index = 0; Index < Camps.Num(); ++Index) { if (Plan.Active[Index]) { Out.Add(Camps[Index].CampId); } }
    return Out;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEconomyCampActivationTest, "Lockdown.Rules.Economy.CampActivation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDEconomyCampActivationTest::RunTest(const FString& Parameters)
{
    using namespace LDEconomy2DTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const LDCampActivation::FRules Rules = LDCampActivation::RulesOf(Catalog->Get().Parameters);
    bool bGood = TestTrue(TEXT("Approved rotation: 32 active, 40% at the hotspot, 4 High, a big and two small camps per quadrant"),
        Rules.ActiveCount == 32 && Rules.HotspotShareBp == 4000 && Rules.MinHigh == 4 && Rules.QuadrantUpper == 1 && Rules.QuadrantLower == 2);
    const TArray<LDCampActivation::FCamp> Camps = MakeCamps();
    const FVector Hotspot(9000., 1200., 0.);
    const FVector Hotspots[] = {Hotspot};
    LDCampActivation::FPlan Plan;
    LDCampActivation::Plan(Camps, FVector::ZeroVector, Hotspots, Rules, 0x1234ull, 1, Plan);
    bGood &= TestEqual(TEXT("Half of the 64 camps stand"), Plan.Count(), 32);
    int32 High = 0;
    for (int32 Index = 0; Index < Camps.Num(); ++Index) { High += Plan.Active[Index] && Camps[Index].Tier == ELDDemoCampTier::High ? 1 : 0; }
    bGood &= TestTrue(TEXT("At least four High camps stand"), High >= 4);
    for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
    {
        int32 Upper = 0, Lower = 0, Low = 0, Mid = 0;
        for (int32 Index = 0; Index < Camps.Num(); ++Index)
        {
            if (!Plan.Active[Index] || LDFieldMarkers::Quadrant(Camps[Index].PositionCm, FVector::ZeroVector) != Quadrant) { continue; }
            Upper += LDCampActivation::IsUpper(Camps[Index].Tier) ? 1 : 0;
            Lower += LDCampActivation::IsLower(Camps[Index].Tier) ? 1 : 0;
            Low += Camps[Index].Tier == ELDDemoCampTier::Low ? 1 : 0;
            Mid += Camps[Index].Tier == ELDDemoCampTier::Mid ? 1 : 0;
        }
        bGood &= TestTrue(FString::Printf(TEXT("Quadrant %d keeps a 准大野/大野, two 中低野 and among them a Low and a Mid"), Quadrant),
            Upper >= 1 && Lower >= 2 && Low >= 1 && Mid >= 1);
    }
    // Review1-C: with a single lower floor slot the quadrant's Low comes first.
    LDCampActivation::FRules One = Rules;
    One.QuadrantLower = 1;
    One.ActiveCount = 8;
    One.HotspotShareBp = 0;
    One.MinHigh = 0;
    LDCampActivation::FPlan Sparse;
    LDCampActivation::Plan(Camps, FVector::ZeroVector, {}, One, 0x1234ull, 1, Sparse);
    for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
    {
        int32 Low = 0;
        for (int32 Index = 0; Index < Camps.Num(); ++Index)
        {
            Low += Sparse.Active[Index] && Camps[Index].Tier == ELDDemoCampTier::Low
                && LDFieldMarkers::Quadrant(Camps[Index].PositionCm, FVector::ZeroVector) == Quadrant ? 1 : 0;
        }
        bGood &= TestTrue(FString::Printf(TEXT("One lower slot: quadrant %d keeps its Low"), Quadrant), Low >= 1);
    }
    // The hotspot share: 13 camps (40% of 32, rounded) nearest the hotspot stand, skipping a camp an active one crowds (the
    // playtest 0.17.0 spread): every camp nearer the hotspot than the hot zone's edge stands unless an active camp crowds it.
    const int32 Hot = LDCampActivation::HotspotTarget(Rules, 32);
    bGood &= TestEqual(TEXT("40% of 32 rounds to 13"), Hot, 13);
    TArray<int32> ByHeat;
    for (int32 Index = 0; Index < Camps.Num(); ++Index) { ByHeat.Add(Index); }
    ByHeat.Sort([&Camps, &Hotspot](int32 A, int32 B)
        { return FVector::DistSquared2D(Camps[A].PositionCm, Hotspot) < FVector::DistSquared2D(Camps[B].PositionCm, Hotspot); });
    bool bNearestStand = true;
    int32 InZone = 0;
    for (const int32 Index : ByHeat)
    {
        const double Reach = FVector::Dist2D(Camps[Index].PositionCm, Hotspot);
        if (Reach > Plan.HotspotRadiusCm) { break; }
        InZone += Plan.Active[Index] ? 1 : 0;
        bool bCrowded = false;
        for (int32 Other = 0; Other < Camps.Num(); ++Other)
        {
            bCrowded |= Plan.Active[Other] && LDCampActivation::Crowds(Camps[Index].PositionCm, Camps[Other].PositionCm);
        }
        bNearestStand &= Reach == Plan.HotspotRadiusCm || Plan.Active[Index] || bCrowded;
    }
    bGood &= TestTrue(TEXT("The camps nearest the hotspot stand unless an active camp crowds them"),
        bNearestStand && Plan.HotspotCount == Hot && Plan.HotspotRadiusCm > 0. && InZone >= Hot);
    // Deterministic: the same seed and segment give the same camps whatever order they arrive in; another segment differs.
    TArray<LDCampActivation::FCamp> Reversed = Camps;
    Algo::Reverse(Reversed);
    LDCampActivation::FPlan Again, Other;
    LDCampActivation::Plan(Reversed, FVector::ZeroVector, Hotspots, Rules, 0x1234ull, 1, Again);
    LDCampActivation::Plan(Camps, FVector::ZeroVector, Hotspots, Rules, 0x1234ull, 2, Other);
    bGood &= TestTrue(TEXT("A replay with the same seed plans the same camps"), ActiveIds(Reversed, Again).Includes(ActiveIds(Camps, Plan))
        && ActiveIds(Camps, Plan).Includes(ActiveIds(Reversed, Again)));
    bGood &= TestTrue(TEXT("Another segment rotates the camps"), !ActiveIds(Camps, Other).Includes(ActiveIds(Camps, Plan)));
    // A map with no more camps than the active count stands every camp.
    const TArrayView<const LDCampActivation::FCamp> Few(Camps.GetData(), 20);
    LDCampActivation::FPlan Small;
    LDCampActivation::Plan(Few, FVector::ZeroVector, Hotspots, Rules, 0x1234ull, 0, Small);
    bGood &= TestEqual(TEXT("Twenty camps all stand"), Small.Count(), 20);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEconomyGrowthCurveTest, "Lockdown.Rules.Economy.GrowthCurve",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDEconomyGrowthCurveTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDDemoContentParameters& P = Content.Parameters;
    const int64 Top = Content.Progression.XPThresholds.Last();
    bool bGood = TestEqual(TEXT("L16 takes 9,000 XP"), Top, int64(9000));
    bGood &= TestEqual(TEXT("Camp XP grows 12% per stage (Review1-C)"), P.CampGrowthRewardXPPerStageBp, int64(1200));
    // The overflow ladder: 1,500, then 3,000 more, then 4,500 more ...
    const TPair<int64, int64> Ladder[] = {{0, 0}, {1499, 0}, {1500, 1}, {4499, 1}, {4500, 2}, {8999, 2}, {9000, 3}, {15000, 4}};
    for (const TPair<int64, int64>& Row : Ladder)
    {
        bGood &= TestEqual(FString::Printf(TEXT("%lld overflow XP pays %lld points"), Row.Key, Row.Value),
            LDProgression::OverflowGrants(P.MaxLevelPointsXP, P.MaxLevelPointsXPStep, Row.Key), Row.Value);
    }
    int64 AtTop = 0, Past = 0;
    bGood &= TestTrue(TEXT("Earned points at the cap follow the ladder"),
        LDProgression::EarnedPoints(Content, uint8(Content.Progression.MaxLevel), Top, AtTop) == ELDGrowthReason::None
        && LDProgression::EarnedPoints(Content, uint8(Content.Progression.MaxLevel), Top + 4500, Past) == ELDGrowthReason::None
        && Past - AtTop == 2 * P.MaxLevelPoints);
    // The AI's own point value at the cap is AI.MaxLevelPointXP, unmoved by the ladder's steps; below it the level's step.
    FLDDemoContentDefinitions Steeper = Content;
    Steeper.Parameters.MaxLevelPointsXPStep *= 3;
    bGood &= TestTrue(TEXT("The AI values a top-level point at its own AI.MaxLevelPointXP"),
        LDOpponentPolicy::PointValueXP(Content, uint8(Content.Progression.MaxLevel)) == double(P.AI.MaxLevelPointXP)
        && LDOpponentPolicy::PointValueXP(Steeper, uint8(Content.Progression.MaxLevel)) == double(P.AI.MaxLevelPointXP));
    bGood &= TestEqual(TEXT("Below the cap a point is worth the level's step over its points"),
        LDOpponentPolicy::PointValueXP(Content, 5), double(Content.Progression.XPToNext[4]) / double(P.PointsPerLevel));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEconomyHeadlineRewardsTest, "Lockdown.Rules.Economy.HeadlineRewards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDEconomyHeadlineRewardsTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDDemoContentParameters& P = Content.Parameters;
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = 6;
    LDProgression::NormalizeBuild(Build);
    const auto Points = [&](ELDFieldRewardKind Kind, int32 Scale = 1)
    {
        LDProgression::FFieldGrant Grant;
        return LDProgression::DrawFieldReward(Content, Build, Kind, 7, Grant, Scale) == ELDGrowthReason::None
            && Grant.Result == ELDFieldRewardResult::Points ? Grant.Points : -1;
    };
    bool bGood = TestTrue(TEXT("Headline XP: flag 300, arena 550, escort 680, airdrop 260/440/620, Boss 800"),
        P.Objective.FlagRewardXP == 300 && P.Objective.ArenaRewardXP == 550 && P.Objective.EscortRewardXP == 680
        && P.AirdropRewardXPFor(0) == 260 && P.AirdropRewardXPFor(1) == 440 && P.AirdropRewardXPFor(2) == 620
        && Content.Monsters.Last().Id == Content.Boss.Id && Content.Monsters.Last().RewardXP == 800);
    bGood &= TestTrue(TEXT("Headline points: flag 2, escort 4, Boss 2, a point orb 1, the arena floor 2, commissions 2 / 1"),
        Points(ELDFieldRewardKind::MiniFlagOffer) == 2 && Points(ELDFieldRewardKind::Escort) == 4 && Points(ELDFieldRewardKind::BossKill) == 2
        && Points(ELDFieldRewardKind::PointOrb) == 1 && Points(ELDFieldRewardKind::ArenaFloor) == 2
        && Points(ELDFieldRewardKind::CommissionElite) == 2 && Points(ELDFieldRewardKind::CommissionMid) == 1);
    // The arena winner keeps the approved 3 + one per two entrants, clamped to 5..7.
    const int64 Arena[] = {5, 5, 5, 5, 6, 6, 7};
    for (int32 Entrants = 2; Entrants <= 8; ++Entrants)
    {
        bGood &= TestEqual(FString::Printf(TEXT("Arena winner with %d entrants"), Entrants), Points(ELDFieldRewardKind::ArenaOffer, Entrants),
            Arena[Entrants - 2]);
    }
    bGood &= TestTrue(TEXT("Orbs: 2 at the flag, 3 at the escort, 4 at the Boss (2 per contender) 1.2 s after its fall"),
        P.Objective.FlagOrbs == 2 && P.Objective.EscortOrbs == 3 && P.Economy.BossOrbs == 4 && P.Economy.BossOrbPickLimit == 2
        && P.Economy.BossOrbDelayMs == 1200);
    // No field event queues a card offer: offers come only from level-ups and the bounty kill.
    for (uint8 Kind = uint8(ELDFieldRewardKind::BuildDraw); Kind <= uint8(ELDFieldRewardKind::Last); ++Kind)
    {
        if (ELDFieldRewardKind(Kind) == ELDFieldRewardKind::BountyOffer) { continue; }
        LDProgression::FFieldGrant Grant;
        LDProgression::DrawFieldReward(Content, Build, ELDFieldRewardKind(Kind), 7, Grant);
        bGood &= TestTrue(FString::Printf(TEXT("Field reward kind %u queues no card offer"), uint32(Kind)),
            Grant.Result != ELDFieldRewardResult::CardOffer);
    }
    // The soft cap: past 6 event points in a segment the running total pays half, rounded down.
    const int64 Cap = P.Economy.EventPointSoftCap, Half = P.Economy.EventPointOverflowBp;
    bGood &= TestTrue(TEXT("Approved soft cap: 6 points, then half"), Cap == 6 && Half == 5000);
    bGood &= TestEqual(TEXT("Under the cap a reward pays whole"), LDProgression::CapEventPoints(0, 5, Cap, Half), int64(5));
    bGood &= TestEqual(TEXT("A reward across the cap pays its part below whole, the rest half"), LDProgression::CapEventPoints(4, 7, Cap, Half), int64(4));
    int64 Running = 6, Paid = 0;
    for (int32 Orb = 0; Orb < 4; ++Orb) { Paid += LDProgression::CapEventPoints(Running, 1, Cap, Half); ++Running; }
    bGood &= TestEqual(TEXT("Four one-point orbs past the cap pay two"), Paid, int64(2));
    // A point orb event's pick limit.
    FLDPointOrbEvent Boss;
    Boss.PickLimit = P.Economy.BossOrbPickLimit;
    const FGuid A(1, 0, 0, 1), B(1, 0, 0, 2);
    Boss.NotePick(A);
    const bool bSecond = Boss.CanPick(A);
    Boss.NotePick(A);
    bGood &= TestTrue(TEXT("One contender picks at most two Boss orbs; another still can"), bSecond && !Boss.CanPick(A) && Boss.CanPick(B));
    FLDPointOrbEvent Flag;
    Flag.NotePick(A);
    Flag.NotePick(A);
    bGood &= TestTrue(TEXT("Without a limit anyone picks any number"), Flag.CanPick(A));
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEconomyBountyPoolTest, "Lockdown.Rules.Economy.BountyPool",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDEconomyBountyPoolTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Approved pool: +1 every 90 s, the killer takes 3-5, 8 s assists take +2"),
        P.LeaderSurvivalPointMs == 90000 && P.BountyPoints == 3 && P.BountyMaxPoints == 5 && P.BountyAssistWindowMs == 8000
        && P.BountyAssistPoints == 2);
    bGood &= TestEqual(TEXT("A fresh run has saved nothing"), LDLeaderNotice::SavedPool(1000, 90999, P.LeaderSurvivalPointMs), 0);
    bGood &= TestEqual(TEXT("Each full 90 s saves a point"), LDLeaderNotice::SavedPool(1000, 181000, P.LeaderSurvivalPointMs), 2);
    const TPair<int64, int64> Payout[] = {{0, 3}, {2, 3}, {4, 4}, {5, 5}, {9, 5}};
    for (const TPair<int64, int64>& Row : Payout)
    {
        bGood &= TestEqual(FString::Printf(TEXT("A pool of %lld pays its killer %lld"), Row.Key, Row.Value),
            LDLeaderNotice::BountyPayout(Row.Key, P.BountyPoints, P.BountyMaxPoints), Row.Value);
    }
    // The bounty assists are the assists of the last 8 s only.
    const FGuid Killer(2, 0, 0, 1), Victim(2, 0, 0, 2), Recent(2, 0, 0, 3), Early(2, 0, 0, 4);
    TArray<FLDAssistContribution> Contributions;
    LDAssist::RecordContribution(Contributions, Early, Victim, 100000 - 12000);
    LDAssist::RecordContribution(Contributions, Recent, Victim, 100000 - 5000);
    TArray<FGuid> Assists, BountyAssists;
    LDAssist::SelectAssisters(Contributions, Killer, Victim, 100000, P.AssistWindowMs, [](const FGuid&) { return true; }, Assists);
    LDAssist::SelectAssisters(Contributions, Killer, Victim, 100000, P.BountyAssistWindowMs, [](const FGuid&) { return true; }, BountyAssists);
    bGood &= TestTrue(TEXT("Both assist; only the last 8 s share the bounty"), Assists.Num() == 2 && BountyAssists.Num() == 1
        && BountyAssists[0] == Recent);
    return bGood;
}

#endif
