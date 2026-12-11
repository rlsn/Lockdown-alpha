#include "Development/LDProgressionRules.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

// #198 rest services (approved spec §4.4 NPC, §5 install/rebuild matrix): pure LDProgression rules only.
namespace
{
using ERestTestStage = LDProgression::EMatchStage;

bool RestTestReason(FAutomationTestBase& Test, const FString& What, ELDGrowthReason Actual, ELDGrowthReason Expected)
{
    return Test.TestEqual(What, LDGrowthWire::ReasonName(Actual), LDGrowthWire::ReasonName(Expected));
}

LDProgression::FBuildContext RestTestContext(ERestTestStage Stage, ELDLifePhase Phase)
{
    LDProgression::FBuildContext Context;
    Context.Stage = Stage;
    Context.LifePhase = Phase;
    return Context;
}

// The crafted delivery rows the tests place: Q's targeted, W's ground and E's directional delivery.
const FName RestTestQ(TEXT("craft_q_targeted"));
const FName RestTestW(TEXT("craft_w_ground"));
const FName RestTestE(TEXT("craft_e_directional"));

bool RestTestFixture(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& OutCatalog)
{
    if (!LDTestApprovedFixture::Read(Test, OutCatalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = OutCatalog->Get();
    bool bGood = Test.TestTrue(TEXT("Fixture carries the opening points"), Content.Parameters.OpeningPoints == 3);
    bGood &= Test.TestTrue(TEXT("Fixture carries the five point-bought stats"), Content.Stats.Num() == 5);
    return bGood;
}

FLDGrowthBuild RestTestBuild(const FLDDemoContentDefinitions& Content, uint8 Level, TArray<FLDLearnedActive> Actives,
    TArray<int32> Points = {})
{
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = Level;
    // A build after R2: Q, W and E are open.
    Build.SlotCount = 3;
    Build.Actives = MoveTemp(Actives);
    if (!Points.IsEmpty())
    {
        Build.StatPoints = MoveTemp(Points);
    }
    LDProgression::NormalizeBuild(Build);
    return Build;
}

// Nothing queued.
FLDProgressionState RestTestSettled(int64 XP)
{
    FLDProgressionState Progression;
    Progression.CumulativeXP = XP;
    return Progression;
}

int64 RestTestUnspent(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int64 XP)
{
    int64 Unspent = -1;
    return LDProgression::UnspentPoints(Content, Build, XP, Unspent) == ELDGrowthReason::None ? Unspent : -1;
}

const TCHAR* RestTestKindName(ELDBuildCommandKind Kind)
{
    switch (Kind)
    {
    case ELDBuildCommandKind::AllocatePoints: return TEXT("AllocatePoints");
    case ELDBuildCommandKind::ShopBuy: return TEXT("ShopBuy");
    case ELDBuildCommandKind::ShopRefresh: return TEXT("ShopRefresh");
    case ELDBuildCommandKind::Respec: return TEXT("Respec");
    case ELDBuildCommandKind::SetDelivery: return TEXT("SetDelivery");
    case ELDBuildCommandKind::SellCard: return TEXT("SellCard");
    case ELDBuildCommandKind::TradeCards: return TEXT("TradeCards");
    case ELDBuildCommandKind::SetNonAttack: return TEXT("SetNonAttack");
    case ELDBuildCommandKind::Undo: return TEXT("Undo");
    default: return TEXT("Unknown");
    }
}

bool RestTestRunGates(FAutomationTestBase& Test)
{
    using EKind = ELDBuildCommandKind;
    using EReason = ELDGrowthReason;
    // Spec §3.13: the shop keeps the rest window like the respec; points change whenever the build does, deliveries never
    // by a living field body.
    const EKind Kinds[] = {EKind::AllocatePoints, EKind::ShopBuy, EKind::Respec, EKind::ShopRefresh, EKind::SetDelivery,
        EKind::SellCard, EKind::TradeCards};
    struct FRow
    {
        const TCHAR* What;
        LDProgression::FBuildContext Context;
        bool bRest;
        EReason Expected[7];
    };
    const EReason NotRest = EReason::NotRestWindow;
    const EReason Locked = EReason::BuildLocked;
    const EReason Closed = EReason::PhaseClosed;
    const EReason Phase = EReason::LifePhaseChanged;
    const FRow Matrix[] = {
        {TEXT("field, alive (in combat or not)"), RestTestContext(ERestTestStage::Live, ELDLifePhase::Alive), false,
            {EReason::None, NotRest, NotRest, NotRest, EReason::FieldBuild, EReason::FieldBuild, EReason::FieldBuild}},
        {TEXT("field, dead"), RestTestContext(ERestTestStage::Live, ELDLifePhase::Dead), false,
            {EReason::None, NotRest, NotRest, NotRest, EReason::None, EReason::None, EReason::None}},
        {TEXT("final field, alive"), RestTestContext(ERestTestStage::FinalField, ELDLifePhase::Alive), false,
            {EReason::None, EReason::None, EReason::None, EReason::None, EReason::None, EReason::None, EReason::None}},
        {TEXT("final field, respawning"), RestTestContext(ERestTestStage::FinalField, ELDLifePhase::Dead), false,
            {EReason::None, EReason::None, EReason::None, EReason::None, EReason::None, EReason::None, EReason::None}},
        {TEXT("rest window, alive"), RestTestContext(ERestTestStage::Rest, ELDLifePhase::Alive), true,
            {EReason::None, EReason::None, EReason::None, EReason::None, EReason::None, EReason::None, EReason::None}},
        {TEXT("rest window, dead"), RestTestContext(ERestTestStage::Rest, ELDLifePhase::Dead), true,
            {EReason::None, EReason::Dead, EReason::Dead, EReason::Dead, EReason::None, EReason::None, EReason::None}},
        {TEXT("rest return step"), RestTestContext(ERestTestStage::RestLocked, ELDLifePhase::Alive), false,
            {EReason::None, Locked, Locked, Locked, EReason::None, EReason::None, EReason::None}},
        {TEXT("closed"), RestTestContext(ERestTestStage::Closed, ELDLifePhase::Alive), false,
            {Closed, Closed, Closed, Closed, Closed, Closed, Closed}},
        {TEXT("unspawned in the rest window"), RestTestContext(ERestTestStage::Rest, ELDLifePhase::Unspawned), true,
            {Phase, Phase, Phase, Phase, Phase, Phase, Phase}}};
    bool bGood = true;
    constexpr int32 KindCount = UE_ARRAY_COUNT(Kinds);
    for (const FRow& Row : Matrix)
    {
        bGood &= Test.TestTrue(FString::Printf(TEXT("IsRestWindow is %s, %s"), Row.bRest ? TEXT("true") : TEXT("false"), Row.What),
            LDProgression::IsRestWindow(Row.Context) == Row.bRest);
        for (int32 Index = 0; Index < KindCount; ++Index)
        {
            bGood &= RestTestReason(Test, FString::Printf(TEXT("%s, %s"), RestTestKindName(Kinds[Index]), Row.What),
                LDProgression::CommandGate(Kinds[Index], Row.Context), Row.Expected[Index]);
        }
    }
    const LDProgression::FBuildContext Rest = RestTestContext(ERestTestStage::Rest, ELDLifePhase::Alive);
    bGood &= RestTestReason(Test, TEXT("LearnGate in the rest window"),
        LDProgression::LearnGate(RestTestContext(ERestTestStage::Rest, ELDLifePhase::Alive)), EReason::None);
    bGood &= RestTestReason(Test, TEXT("LearnGate in the return step (#222)"),
        LDProgression::LearnGate(RestTestContext(ERestTestStage::RestLocked, ELDLifePhase::Alive)), EReason::None);
    // The retired fixed-active commands are known and refused as retired, never mapped to a neighbour.
    for (const EKind Retired : {EKind::ActiveChoice, EKind::LearnBlueprint, EKind::ReplaceActive, EKind::ForgetActive,
        EKind::SkipActiveOffer, EKind::RankUpSkill, EKind::SellBlueprint})
    {
        bGood &= RestTestReason(Test, FString::Printf(TEXT("Retired command kind %u is refused as retired"), uint32(Retired)),
            LDProgression::CommandGate(Retired, Rest), EReason::CommandRetired);
    }
    for (const uint8 Unknown : {uint8(4), uint8(19), uint8(20), uint8(38), uint8(39), uint8(45), uint8(255)})
    {
        bGood &= RestTestReason(Test, FString::Printf(TEXT("Command kind %u is refused, not mapped to a neighbour"), uint32(Unknown)),
            LDProgression::CommandGate(static_cast<EKind>(Unknown), Rest), EReason::InvalidRequest);
    }

    const TPair<EKind, uint8> KindNumbers[] = {{EKind::Respec, 21}, {EKind::ShopBuy, 36}, {EKind::ShopRefresh, 37},
        {EKind::SetDelivery, 40}, {EKind::SellCard, 41}, {EKind::TradeCards, 42}, {EKind::SetNonAttack, 43}, {EKind::Undo, 44}};
    for (const TPair<EKind, uint8>& Row : KindNumbers)
    {
        bGood &= Test.TestEqual(FString::Printf(TEXT("%s travels as %u"), RestTestKindName(Row.Key), uint32(Row.Value)),
            int32(static_cast<uint8>(Row.Key)), int32(Row.Value));
    }
    const TPair<EReason, uint16> ReasonNumbers[] = {{EReason::BuildLocked, 70}, {EReason::NothingToRespec, 73},
        {EReason::NotRestWindow, 75}, {EReason::CommandRetired, 212},
        {EReason::ShopSoldOut, 201}, {EReason::ShopStale, 202}, {EReason::BuildCardLimit, 203}, {EReason::NoShop, 204},
        {EReason::NothingToUndo, 209}};
    for (const TPair<EReason, uint16>& Row : ReasonNumbers)
    {
        const FString Name = LDGrowthWire::ReasonName(Row.Key);
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s travels as %u and decodes to its own name"), *Name, uint32(Row.Value)),
            LDGrowthWire::Raw(Row.Key) == Row.Value && Name != TEXT("Unknown")
            && Name == LDGrowthWire::ReasonName(LDGrowthWire::Reason(Row.Value)));
    }
    // 71 (the retired skill merchant's pool reason), 77, the fixed actives' 48, 72, 74 and 182, and 208 (the retired medal
    // limit) carry no name.
    for (const uint16 Unassigned : {uint16(48), uint16(71), uint16(72), uint16(74), uint16(77), uint16(182), uint16(208)})
    {
        bGood &= Test.TestEqual(FString::Printf(TEXT("Unassigned growth reason %u has no name"), uint32(Unassigned)),
            FString(LDGrowthWire::ReasonName(LDGrowthWire::Reason(Unassigned))), FString(TEXT("Unknown")));
    }
    return bGood;
}

bool RestTestRunRespec(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!RestTestFixture(Test, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const LDProgression::FBuildContext Rest = RestTestContext(ERestTestStage::Rest, ELDLifePhase::Alive);
    FLDGrowthBuild Out;
    int64 Refunded = -1;
    // Level 3 at 215 XP earned 9 points, 4 of them allocated.
    const int64 XP = 215;
    const FLDGrowthBuild Built = RestTestBuild(Content, 3, {{RestTestQ, 0}, {RestTestW, 1}}, {1, 0, 2, 0, 1});
    const int64 Before = RestTestUnspent(Content, Built, XP);
    bool bGood = Test.TestEqual(TEXT("Before the respec, earned minus allocated is unspent"), Before, int64(9 - 4));
    bGood &= RestTestReason(Test, TEXT("A respec in the rest window"),
        LDProgression::ApplyRespec(Content, Built, XP, {}, Rest, Out, Refunded), ELDGrowthReason::None);
    bGood &= Test.TestTrue(TEXT("Every allocated point returns"),
        Refunded == 4 && Out.StatPoints == TArray<int32>({0, 0, 0, 0, 0})
        && RestTestUnspent(Content, Out, XP) == 9 && Out.Actives.Num() == 2 && Out.Level == 3 && Out.Revision == Built.Revision);
    const FLDGrowthBuild Respecced = Out;
    bGood &= RestTestReason(Test, TEXT("A respec with nothing allocated"),
        LDProgression::ApplyRespec(Content, Respecced, XP, {}, Rest, Out, Refunded), ELDGrowthReason::NothingToRespec);
    bGood &= Test.TestTrue(TEXT("A refused respec refunds nothing"), Refunded == 0);
    bGood &= RestTestReason(Test, TEXT("A respec on the field"),
        LDProgression::ApplyRespec(Content, Built, XP, {}, RestTestContext(ERestTestStage::Live, ELDLifePhase::Alive), Out, Refunded),
        ELDGrowthReason::NotRestWindow);
    bGood &= Test.TestTrue(TEXT("A respec refused on the field changes nothing"), Refunded == 0 && Out.StatPoints == Built.StatPoints);
    bGood &= RestTestReason(Test, TEXT("A respec while builds are locked"),
        LDProgression::ApplyRespec(Content, Built, XP, {}, RestTestContext(ERestTestStage::RestLocked, ELDLifePhase::Alive), Out,
            Refunded), ELDGrowthReason::BuildLocked);
    bGood &= RestTestReason(Test, TEXT("A respec of a build that allocated more than it earned"),
        LDProgression::ApplyRespec(Content, RestTestBuild(Content, 1, {}, {5, 0, 0, 0, 0}), 0, {}, Rest, Out, Refunded),
        ELDGrowthReason::AuthorityFault);
    // The workshop's single-point refund: named counts per stat, at most what each holds, in the rest window only.
    bGood &= RestTestReason(Test, TEXT("One point of the third stat back"),
        LDProgression::ApplyRespec(Content, Built, XP, {0, 0, 1, 0, 0}, Rest, Out, Refunded), ELDGrowthReason::None);
    bGood &= Test.TestTrue(TEXT("Only that point returns"), Refunded == 1 && Out.StatPoints == TArray<int32>({1, 0, 1, 0, 1})
        && RestTestUnspent(Content, Out, XP) == 6);
    bGood &= RestTestReason(Test, TEXT("More than a stat holds"),
        LDProgression::ApplyRespec(Content, Built, XP, {0, 1, 0, 0, 0}, Rest, Out, Refunded), ELDGrowthReason::NothingToRespec);
    bGood &= Test.TestTrue(TEXT("A refused single refund changes nothing"), Out.StatPoints == Built.StatPoints && Refunded == 0);
    bGood &= RestTestReason(Test, TEXT("A count list of the wrong length"),
        LDProgression::ApplyRespec(Content, Built, XP, {1}, Rest, Out, Refunded), ELDGrowthReason::InvalidRequest);
    bGood &= RestTestReason(Test, TEXT("An all-zero count list"),
        LDProgression::ApplyRespec(Content, Built, XP, {0, 0, 0, 0, 0}, Rest, Out, Refunded), ELDGrowthReason::InvalidRequest);
    bGood &= RestTestReason(Test, TEXT("A single refund on the field (points only go in there)"),
        LDProgression::ApplyRespec(Content, Built, XP, {0, 0, 1, 0, 0}, RestTestContext(ERestTestStage::Live, ELDLifePhase::Alive), Out,
            Refunded), ELDGrowthReason::NotRestWindow);
    return bGood;
}

FLDCardInstance RestTestCard(uint16 Serial, FName Id, ELDCardTargetKind Kind = ELDCardTargetKind::None, FName Active = NAME_None)
{
    FLDCardInstance Instance;
    Instance.Serial = Serial;
    Instance.Id = Id;
    Instance.OfferOrdinal = Serial;
    Instance.Target.Kind = Kind;
    Instance.Target.Active = Active;
    return Instance;
}

}

// #198 rest services: the Live/Rest/RestLocked/Closed legality matrix of every build command kind, IsRestWindow and the
// wire numbers of the rest kinds and reasons.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoRestServicesGatesTest, "Lockdown.Rules.DemoRest.Services.Gates",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoRestServicesGatesTest::RunTest(const FString& Parameters)
{
    return RestTestRunGates(*this);
}

// #198 §5: a respec returns the allocated points.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoRestServicesRespecTest, "Lockdown.Rules.DemoRest.Services.Respec",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoRestServicesRespecTest::RunTest(const FString& Parameters)
{
    return RestTestRunRespec(*this);
}

#endif
