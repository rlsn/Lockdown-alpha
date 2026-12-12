#include "AI/LDCampThreat.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDDemoEntry.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Framework/LDMatchTimeline.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDStyle.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace LDCampGrowthTests
{
// Test-only curve with the approved shape; the numbers are chosen so floors are visible, not the approved ones.
FLDDemoContentParameters MakeParameters()
{
    FLDDemoContentParameters P;
    P.FieldSegmentsMs = {160000, 200000, 240000};
    P.CampGrowthStagesPerSegment = 3;
    P.CampGrowthMaxStage = 10;
    P.CampGrowthHPPerStageBp = 1200;
    P.CampGrowthAttackPerStageBp = 800;
    P.CampGrowthResistPerStageP2 = 200;
    P.CampGrowthRewardXPPerStageBp = 1000;
    return P;
}

FLDDemoMonsterDefinition MakeMonster()
{
    FLDDemoMonsterDefinition M;
    M.Id = TEXT("monster_test");
    M.Tier = ELDDemoCampTier::High;
    M.CountPerCamp = 1;
    M.HPP2 = 9001;
    M.AttackP2 = 4801;
    M.ResistP2 = 2000;
    M.AttackIntervalMs = 1539;
    M.AttackWindupMs = 500;
    M.RewardXP = 21;
    return M;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampGrowthTest, "Lockdown.Rules.DemoCamp.Growth",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampGrowthTest::RunTest(const FString& Parameters)
{
    using namespace LDCampGrowthTests;
    const FLDDemoContentParameters P = MakeParameters();
    const FLDDemoMonsterDefinition Base = MakeMonster();

    // 1. Each field uses a single growth stage, with three stages between field entries; segments end at their own lengths
    // and the stage stops growing after the last timed segment.
    bool bGood = true;
    for (const auto& [SinceMs, Expected] : TArray<TTuple<int64, uint8>>{
        {-5000, 0}, {0, 0}, {159999, 0}, {160000, 3}, {359999, 3}, {360000, 6}, {599999, 6}, {600000, 9}, {MAX_int64, 9}})
    {
        bGood &= TestEqual(FString::Printf(TEXT("A life spawned %lld ms after T=0 takes stage %u"), SinceMs, Expected),
            LDCampGrowth::Stage(P, SinceMs), Expected);
    }
    FLDDemoContentParameters Unset;
    bGood &= TestEqual(TEXT("Without an approved curve every life stays at stage 0"), LDCampGrowth::Stage(Unset, 600000), uint8(0));

    // 2. Stage 0 is the base definition; each stage adds a floored share of the base HP and attack and a flat resist.
    FLDDemoMonsterDefinition Grown;
    FString Error;
    bGood &= TestTrue(TEXT("Stage 0 scales"), LDCampGrowth::ScaleBody(P, Base, 0, Grown, Error));
    bGood &= TestTrue(TEXT("Stage 0 keeps the base values"), Grown.HPP2 == Base.HPP2 && Grown.AttackP2 == Base.AttackP2
        && Grown.ResistP2 == Base.ResistP2);
    bGood &= TestTrue(TEXT("Stage 3 scales"), LDCampGrowth::ScaleBody(P, Base, 3, Grown, Error));
    // 9001 * 1.36 = 12241.36 and 4801 * 1.24 = 5953.24, floored in P2; resistance +6 points.
    bGood &= TestEqual(TEXT("Stage 3 HP is +36% floored"), Grown.HPP2, int64(12241));
    bGood &= TestEqual(TEXT("Stage 3 attack is +24% floored"), Grown.AttackP2, int64(5953));
    bGood &= TestEqual(TEXT("Stage 3 resistance is +6 points"), Grown.ResistP2, int64(2600));
    bGood &= TestTrue(TEXT("Growth leaves attack timing and base rewards alone"), Grown.AttackIntervalMs == Base.AttackIntervalMs
        && Grown.AttackWindupMs == Base.AttackWindupMs && Grown.RewardXP == Base.RewardXP
        && Grown.Id == Base.Id && Grown.Tier == Base.Tier);
    bGood &= TestTrue(TEXT("The cap stage scales"), LDCampGrowth::ScaleBody(P, Base, 10, Grown, Error));
    bGood &= TestEqual(TEXT("The cap stage HP is +120%"), Grown.HPP2, int64(19802));

    // 3. A stage past the cap is refused without a partial result.
    bGood &= TestFalse(TEXT("A stage past the cap is refused"), LDCampGrowth::ScaleBody(P, Base, 11, Grown, Error));
    bGood &= TestTrue(TEXT("The refusal names the stage and keeps the base values"), !Error.IsEmpty() && Grown.HPP2 == Base.HPP2);
    FLDDemoMonsterDefinition Huge = Base;
    Huge.HPP2 = MAX_int64 / 2;
    bGood &= TestFalse(TEXT("An overflowing HP is refused"), LDCampGrowth::ScaleBody(P, Huge, 10, Grown, Error));

    // 4. The XP reward grows by its own share, floored; gold is not part of the curve.
    int64 XP = 0;
    bGood &= TestTrue(TEXT("Stage 0 XP"), LDCampGrowth::RewardXP(P, Base, 0, XP) && XP == 21);
    bGood &= TestTrue(TEXT("Stage 3 XP is +30% floored"), LDCampGrowth::RewardXP(P, Base, 3, XP) && XP == 27);
    bGood &= TestTrue(TEXT("The cap stage XP doubles"), LDCampGrowth::RewardXP(P, Base, 10, XP) && XP == 42);
    bGood &= TestFalse(TEXT("XP past the cap is refused"), LDCampGrowth::RewardXP(P, Base, 11, XP));
    return bGood;
}
// A2 (PO 2026-12-09): a camp's danger shows as its growth band; every standing camp of a timed field segment has that
// segment's stage, so the minimap and the commission plate know it without seeing the camp.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampGrowthBandTest, "Lockdown.Rules.DemoCamp.GrowthBand",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampGrowthBandTest::RunTest(const FString& Parameters)
{
    using namespace LDCampGrowthTests;
    const FLDDemoContentParameters P = MakeParameters();
    bool bGood = true;
    // 1. Stage to band: base, 1-3, 4-6, 7 and up; an unknown stage reads as base.
    for (const auto& [Stage, Band] : TArray<TTuple<int32, int32>>{
        {INDEX_NONE, 0}, {0, 0}, {1, 1}, {3, 1}, {4, 2}, {6, 2}, {7, 3}, {9, 3}, {10, 3}, {40, 3}})
    {
        bGood &= TestEqual(FString::Printf(TEXT("Stage %d is band %d"), Stage, Band), LDHUDStyle::CampBand(Stage), Band);
    }
    // 2. Each band its own colour, a thicker frame up the scale, and only the top band glows.
    TSet<uint32> Inks;
    for (int32 Band = 0; Band < LDHUDStyle::CampBands; ++Band) { Inks.Add(LDHUDStyle::CampBandInk(Band).ToFColor(true).ToPackedARGB()); }
    bGood &= TestEqual(TEXT("Four bands, four colours"), Inks.Num(), LDHUDStyle::CampBands);
    bGood &= TestTrue(TEXT("The bands run grey to the live red"), LDHUDStyle::CampBandInk(0).ToFColor(true) == FColor(0xD7, 0xDC, 0xE2)
        && LDHUDStyle::CampBandInk(3).ToFColor(true) == FColor(0xE8, 0x00, 0x2E));
    bGood &= TestTrue(TEXT("The frame thickens band by band"), LDHUDStyle::CampBandFrame(0) == 1.5f && LDHUDStyle::CampBandFrame(1) == 2.f
        && LDHUDStyle::CampBandFrame(2) == 2.5f && LDHUDStyle::CampBandFrame(3) == 3.f);
    bGood &= TestTrue(TEXT("Only the top band glows"), LDHUDStyle::CampBandGlow(2).A == 0.f && LDHUDStyle::CampBandGlow(3).A > 0.f);
    // 4. A segment's stage is the stage of every life spawned in it.
    for (const int64 SinceMs : {int64(1), int64(159999), int64(160000), int64(359999), int64(360000), int64(599999), int64(600000)})
    {
        bGood &= TestEqual(FString::Printf(TEXT("A life spawned %lld ms after T=0 has its segment's stage"), SinceMs),
            LDCampGrowth::SegmentStage(P, LDCampGrowth::FieldSegment(P, SinceMs)), LDCampGrowth::Stage(P, SinceMs));
    }
    bGood &= TestEqual(TEXT("The stage stops at the cap"), LDCampGrowth::SegmentStage(P, 200), uint8(10));
    bGood &= TestEqual(TEXT("Without an approved curve a segment stays at stage 0"), LDCampGrowth::SegmentStage(FLDDemoContentParameters(), 2), uint8(0));
    // 5. Standing camps: known in a timed field from the public timeline only; a rest mixes old and refilled camps, the final
    // field has none.
    FLDTimelineView Timeline;
    Timeline.Stage = ELDMatchStage::Field;
    for (const auto& [Segment, Stage] : TArray<TTuple<uint8, int32>>{{0, 0}, {1, 3}, {2, 6}})
    {
        Timeline.FieldSegment = Segment;
        bGood &= TestEqual(FString::Printf(TEXT("Every camp standing in segment %u has stage %d"), Segment, Stage), LDHUD::StandingCampStage(&P, Timeline), Stage);
    }
    bGood &= TestEqual(TEXT("Without content the stage is unknown"), LDHUD::StandingCampStage(nullptr, Timeline), int32(INDEX_NONE));
    Timeline.Stage = ELDMatchStage::Rest;
    Timeline.FieldSegment = 2;
    bGood &= TestEqual(TEXT("In a rest the stage is unknown"), LDHUD::StandingCampStage(&P, Timeline), int32(INDEX_NONE));
    Timeline.Stage = ELDMatchStage::FinalField;
    Timeline.FieldSegment = 3;
    bGood &= TestEqual(TEXT("In the final field the stage is unknown"), LDHUD::StandingCampStage(&P, Timeline), int32(INDEX_NONE));
    Timeline.Stage = ELDMatchStage::None;
    Timeline.FieldSegment = 0;
    bGood &= TestEqual(TEXT("Before the match the stage is unknown"), LDHUD::StandingCampStage(&P, Timeline), int32(INDEX_NONE));
    return bGood;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampThreatTest, "Lockdown.Rules.DemoCampThreat",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampThreatTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FString Error;
    if (!TestTrue(TEXT("Approved runtime content loads"), LDDemoEntry::LoadRuntimeContent(Content, Error) && Content.IsValid())) { return false; }
    const FLDDemoContentParameters& P = Content->Get().Parameters;
    // 1. The verdict thresholds: HP lost under CAMP.ThreatRiskyHPLoss can, under CAMP.ThreatCannotHPLoss risky, else cannot.
    TestTrue(TEXT("The approved thresholds are 40% and 80%"), P.CampThreatRiskyHPLossBp == 4000 && P.CampThreatCannotHPLossBp == 8000);
    FLDCampCostEstimate Estimate;
    Estimate.Status = ELDCampCostStatus::Ok;
    const auto Lost = [&](int64 TakenP2) { Estimate.DamageTakenP2 = TakenP2; return LDCampThreat::Classify(Estimate, 100000, P); };
    TestTrue(TEXT("39.99% lost can"), Lost(39990) == ELDCampThreat::Can);
    TestTrue(TEXT("40% lost is risky"), Lost(40000) == ELDCampThreat::Risky);
    TestTrue(TEXT("79.99% lost is risky"), Lost(79990) == ELDCampThreat::Risky);
    TestTrue(TEXT("80% lost cannot"), Lost(80000) == ELDCampThreat::Cannot);
    Estimate.Status = ELDCampCostStatus::NotFeasible;
    TestTrue(TEXT("A camp that cannot be cleared cannot"), LDCampThreat::Classify(Estimate, 100000, P) == ELDCampThreat::Cannot);
    Estimate.Status = ELDCampCostStatus::EstimateUnavailable;
    TestTrue(TEXT("No estimate reads unknown"), LDCampThreat::Classify(Estimate, 100000, P) == ELDCampThreat::Unknown);
    // 2. The recommended level is the lowest level whose bare reference build can.
    const auto Species = [&](ELDDemoCampTier Tier)
    { return Content->Get().Monsters.FindByPredicate([Tier](const FLDDemoMonsterDefinition& M) { return M.Tier == Tier; }); };
    const FLDDemoMonsterDefinition* Low = Species(ELDDemoCampTier::Low);
    const FLDDemoMonsterDefinition* Ancient = Species(ELDDemoCampTier::Ancient);
    if (!TestTrue(TEXT("The catalog has Low and Ancient camps"), Low && Ancient)) { return false; }
    const int32 Top = Content->Get().Progression.MaxLevel;
    for (const FLDDemoMonsterDefinition* One : {Low, Ancient})
    {
        const int32 Level = LDCampThreat::RecommendedLevel(*One, 0, *Content);
        FLDOpponentSelf At, Below;
        TestTrue(*FString::Printf(TEXT("%s: recommended %d is in 1..%d+1"), *One->Id, Level, Top), Level >= 1 && Level <= Top + 1);
        if (Level <= Top)
        {
            TestTrue(*FString::Printf(TEXT("%s: the reference build can at %d"), *One->Id, Level), LDCampThreat::ReferenceSelf(uint8(Level), *Content, At)
                && LDCampThreat::Judge(At, *One, 0, *Content) == ELDCampThreat::Can);
        }
        if (Level > 1)
        {
            TestTrue(*FString::Printf(TEXT("%s: and not one level lower"), *One->Id), LDCampThreat::ReferenceSelf(uint8(Level - 1), *Content, Below)
                && LDCampThreat::Judge(Below, *One, 0, *Content) != ELDCampThreat::Can);
        }
        AddInfo(FString::Printf(TEXT("%s stage 0 recommended level %s"), *One->Id, *LDCampThreat::LevelText(Level, *Content)));
    }
    TestTrue(TEXT("An Ancient camp asks at least the level a Low camp does"),
        LDCampThreat::RecommendedLevel(*Ancient, 0, *Content) >= LDCampThreat::RecommendedLevel(*Low, 0, *Content));
    TestEqual(TEXT("Past the top it reads 16+"), LDCampThreat::LevelText(Top + 1, *Content), FString::Printf(TEXT("%d+"), Top));
    TestTrue(TEXT("Verdict colours"), LDCampThreat::Ink(ELDCampThreat::Can).ToFColor(true) == FColor(0x5B, 0xD6, 0x7A)
        && LDCampThreat::Ink(ELDCampThreat::Risky).ToFColor(true) == FColor(0xFF, 0xC5, 0x3D)
        && LDCampThreat::Ink(ELDCampThreat::Cannot).ToFColor(true) == FColor(0xFF, 0x4D, 0x4F));
    return true;
}
#endif
