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
    default: return TEXT("Unknown");
    }
}

bool RestTestRunGates(FAutomationTestBase& Test)
{
    using EKind = ELDBuildCommandKind;
    using EReason = ELDGrowthReason;
    // Spec §3.13: the shop keeps the rest window like the respec; points and deliveries change whenever the build does.
    const EKind Kinds[] = {EKind::AllocatePoints, EKind::ShopBuy, EKind::Respec, EKind::ShopRefresh, EKind::SetDelivery};
    struct FRow
    {
        const TCHAR* What;
        LDProgression::FBuildContext Context;
        bool bRest;
        EReason Expected[5];
    };
    const EReason NotRest = EReason::NotRestWindow;
    const EReason Locked = EReason::BuildLocked;
    const EReason Closed = EReason::PhaseClosed;
    const EReason Phase = EReason::LifePhaseChanged;
    const FRow Matrix[] = {
        {TEXT("field, alive (in combat or not)"), RestTestContext(ERestTestStage::Live, ELDLifePhase::Alive), false,
            {EReason::None, NotRest, NotRest, NotRest, EReason::None}},
        {TEXT("field, dead"), RestTestContext(ERestTestStage::Live, ELDLifePhase::Dead), false,
            {EReason::None, NotRest, NotRest, NotRest, EReason::None}},
        {TEXT("rest window, alive"), RestTestContext(ERestTestStage::Rest, ELDLifePhase::Alive), true,
            {EReason::None, EReason::None, EReason::None, EReason::None, EReason::None}},
        {TEXT("rest window, dead"), RestTestContext(ERestTestStage::Rest, ELDLifePhase::Dead), true,
            {EReason::None, EReason::Dead, EReason::Dead, EReason::Dead, EReason::None}},
        {TEXT("rest return step"), RestTestContext(ERestTestStage::RestLocked, ELDLifePhase::Alive), false,
            {EReason::None, Locked, Locked, Locked, EReason::None}},
        {TEXT("closed"), RestTestContext(ERestTestStage::Closed, ELDLifePhase::Alive), false,
            {Closed, Closed, Closed, Closed, Closed}},
        {TEXT("unspawned in the rest window"), RestTestContext(ERestTestStage::Rest, ELDLifePhase::Unspawned), true,
            {Phase, Phase, Phase, Phase, Phase}}};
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
    for (const uint8 Unknown : {uint8(4), uint8(19), uint8(20), uint8(38), uint8(39), uint8(41), uint8(255)})
    {
        bGood &= RestTestReason(Test, FString::Printf(TEXT("Command kind %u is refused, not mapped to a neighbour"), uint32(Unknown)),
            LDProgression::CommandGate(static_cast<EKind>(Unknown), Rest), EReason::InvalidRequest);
    }

    const TPair<EKind, uint8> KindNumbers[] = {{EKind::Respec, 21}, {EKind::ShopBuy, 36}, {EKind::ShopRefresh, 37},
        {EKind::SetDelivery, 40}};
    for (const TPair<EKind, uint8>& Row : KindNumbers)
    {
        bGood &= Test.TestEqual(FString::Printf(TEXT("%s travels as %u"), RestTestKindName(Row.Key), uint32(Row.Value)),
            int32(static_cast<uint8>(Row.Key)), int32(Row.Value));
    }
    const TPair<EReason, uint16> ReasonNumbers[] = {{EReason::BuildLocked, 70}, {EReason::NothingToRespec, 73},
        {EReason::NotRestWindow, 75}, {EReason::CommandRetired, 212},
        {EReason::ShopSoldOut, 201}, {EReason::ShopStale, 202}, {EReason::BuildCardLimit, 203}, {EReason::NoShop, 204}, {EReason::MedalLimit, 208}};
    for (const TPair<EReason, uint16>& Row : ReasonNumbers)
    {
        const FString Name = LDGrowthWire::ReasonName(Row.Key);
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s travels as %u and decodes to its own name"), *Name, uint32(Row.Value)),
            LDGrowthWire::Raw(Row.Key) == Row.Value && Name != TEXT("Unknown")
            && Name == LDGrowthWire::ReasonName(LDGrowthWire::Reason(Row.Value)));
    }
    // 71 (the retired skill merchant's pool reason), 77 and the fixed actives' 48, 72, 74 and 182 carry no name.
    for (const uint16 Unassigned : {uint16(48), uint16(71), uint16(72), uint16(74), uint16(77), uint16(182), uint16(209)})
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
    // Level 3 at 140 XP earned 9 points, 4 of them allocated.
    const int64 XP = 140;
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

// An independent, fixed draw from the whole universal pool; taking one locks without consuming ordinary build contents.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoFinalModChoiceAndLockTest, "Lockdown.Rules.DemoFinalMod.ChoiceAndLock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoFinalModChoiceAndLockTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!RestTestFixture(*this, Catalog))
    {
        return false;
    }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FName A = RestTestQ, B = RestTestW, D = RestTestE;
    const LDProgression::FBuildContext Rest = RestTestContext(ERestTestStage::Rest, ELDLifePhase::Alive);
    const LDProgression::FBuildContext Locked = RestTestContext(ERestTestStage::RestLocked, ELDLifePhase::Alive);
    const LDProgression::FBuildContext Field = RestTestContext(ERestTestStage::Live, ELDLifePhase::Alive);
    const LDProgression::FBuildContext Dead = RestTestContext(ERestTestStage::Rest, ELDLifePhase::Dead);
    const FLDGrowthBuild Build = RestTestBuild(Content, 6, {{A, 0}, {B, 1}});

    const uint64 Seed = LDProgression::FinalModSeed(FGuid(1, 2, 3, 4), FGuid(5, 6, 7, 8));
    TArray<FName> Options, Again, Other;
    bool bGood = RestTestReason(*this, TEXT("Drawing the final mod options"),
        LDProgression::DrawFinalModOptions(Content, Seed, Options), ELDGrowthReason::None);
    LDProgression::DrawFinalModOptions(Content, Seed, Again);
    LDProgression::DrawFinalModOptions(Content, LDProgression::FinalModSeed(FGuid(1, 2, 3, 4), FGuid(9, 9, 9, 9)), Other);
    const auto InPool = [&Content](FName Id)
    { return Content.FinalMods.ContainsByPredicate([Id](const FLDDemoFinalModDefinition& Row) { return FName(*Row.Id) == Id; }); };
    bGood &= TestTrue(TEXT("Three distinct final rules of the pool, the same for the same seed"),
        Options.Num() == 3 && Options[0] != Options[1] && Options[1] != Options[2] && Options[0] != Options[2]
        && InPool(Options[0]) && InPool(Options[1]) && InPool(Options[2]) && Options == Again);
    bGood &= TestTrue(TEXT("Another contender draws from the same pool independently"), Other.Num() == 3);
    TArray<FName> Extra, Invalid;
    bGood &= TestTrue(TEXT("An extra look keeps the original three and adds one distinct option"),
        LDProgression::DrawFinalModOptions(Content, Seed, Extra, 4) == ELDGrowthReason::None
        && Extra.Num() == 4 && Extra[0] == Options[0] && Extra[1] == Options[1] && Extra[2] == Options[2] && !Options.Contains(Extra[3]));
    bGood &= TestTrue(TEXT("An unsupported option count is rejected"),
        LDProgression::DrawFinalModOptions(Content, Seed, Invalid, 5) == ELDGrowthReason::DataInvalid && Invalid.IsEmpty());
    // Uniform and independent of the build: across many seeds every card leads about equally often.
    TMap<FName, int32> Leads;
    constexpr int32 Draws = 4000;
    for (int32 Index = 0; Index < Draws; ++Index)
    {
        TArray<FName> Drawn;
        LDProgression::DrawFinalModOptions(Content, LDProgression::FinalModSeed(FGuid(1, 2, 3, 4), FGuid(Index, 7, 7, 7)), Drawn);
        if (!Drawn.IsEmpty()) { ++Leads.FindOrAdd(Drawn[0]); }
    }
    const int32 Expected = Draws / FMath::Max(1, Content.FinalMods.Num());
    bool bUniform = Leads.Num() == Content.FinalMods.Num();
    for (const auto& Pair : Leads) { bUniform &= FMath::Abs(Pair.Value - Expected) < Expected / 4; }
    bGood &= TestTrue(TEXT("Every one of the eight cards is drawn about equally often"), bUniform);
    if (Options.Num() != 3)
    {
        return false;
    }

    FLDProgressionState Open = RestTestSettled(600);
    Open.FinalMod.OfferId = FGuid(0xF1, 0, 0, 1);
    Open.FinalMod.Options = Options;
    FLDGrowthBuild Out;
    FLDProgressionState OutProgression;
    const auto Take = [&](const FLDProgressionState& Progression, const FGuid& Id, FName Option, const LDProgression::FBuildContext& Context)
    {
        return LDProgression::ApplyFinalMod(Content, Build, Progression, Id, Option, Context, Out, OutProgression);
    };
    const auto Refused = [&](const TCHAR* What, ELDGrowthReason Actual, ELDGrowthReason ExpectedReason, const FLDProgressionState& Before)
    {
        bool bOk = RestTestReason(*this, What, Actual, ExpectedReason);
        bOk &= TestTrue(FString::Printf(TEXT("%s changes nothing"), What), Out.Actives.Num() == Build.Actives.Num()
            && Out.FinalMod==Build.FinalMod
            && OutProgression.FinalMod.OfferId == Before.FinalMod.OfferId
            && OutProgression.FinalMod.Options == Before.FinalMod.Options && OutProgression.FinalMod.bLocked == Before.FinalMod.bLocked
            && Out.Cards.Num()==Build.Cards.Num());
        return bOk;
    };

    for (const FName& Option : Options)
    {
        bGood &= RestTestReason(*this, TEXT("Taking any drawn rule"), Take(Open, Open.FinalMod.OfferId, Option, Rest), ELDGrowthReason::None);
        bGood &= TestTrue(TEXT("Ordinary actives, cards and the empty E slot are preserved"),
            Out.Actives.Num()==Build.Actives.Num() && Out.FindActive(A) && Out.FindActive(B) && Out.ActiveInSlot(2)==INDEX_NONE
            && Out.Cards.Num()==Build.Cards.Num()
            && Out.FinalMod.DefinitionId==Option && OutProgression.FinalMod.bLocked
            && !OutProgression.FinalMod.IsPending() && LDProgression::ValidateBuild(Content, Out) == ELDGrowthReason::None);
    }
    const FLDProgressionState Taken = OutProgression;

    // ---- Every other attempt is refused with nothing changed ----
    bGood &= Refused(TEXT("Taking it again once locked"), Take(Taken, Open.FinalMod.OfferId, Options[1], Rest), ELDGrowthReason::FinalLocked, Taken);
    bGood &= Refused(TEXT("Taking it while builds are locked"), Take(Open, Open.FinalMod.OfferId, Options[1], Locked),
        ELDGrowthReason::BuildLocked, Open);
    bGood &= Refused(TEXT("Taking it on the field"), Take(Open, Open.FinalMod.OfferId, Options[1], Field), ELDGrowthReason::NotRestWindow, Open);
    bGood &= Refused(TEXT("Taking it while dead"), Take(Open, Open.FinalMod.OfferId, Options[1], Dead), ELDGrowthReason::Dead, Open);
    bGood &= Refused(TEXT("Taking another final mod id"), Take(Open, FGuid(0xF1, 0, 0, 2), Options[1], Rest), ELDGrowthReason::NoFinalMod, Open);
    const FLDProgressionState BeforeOpen = RestTestSettled(600);
    bGood &= Refused(TEXT("Taking it before it opened"), Take(BeforeOpen, Open.FinalMod.OfferId, Options[1], Rest),
        ELDGrowthReason::NoFinalMod, BeforeOpen);
    bGood &= Refused(TEXT("Taking an active outside the final options"), Take(Open, Open.FinalMod.OfferId, D, Rest), ELDGrowthReason::InvalidOption, Open);
    bGood &= TestEqual(TEXT("The final mod gate refuses a locked rest"),
        LDGrowthWire::ReasonName(LDProgression::CommandGate(ELDBuildCommandKind::FinalMod, Locked)),
        LDGrowthWire::ReasonName(ELDGrowthReason::BuildLocked));
    // A taken card stays valid whatever the build later becomes: it binds no source.
    FLDGrowthBuild Bare = RestTestBuild(Content, 6, {});
    Bare.FinalMod.DefinitionId = Options[0];
    bGood &= TestTrue(TEXT("A taken card needs no learned source"), LDProgression::ValidateBuild(Content, Bare) == ELDGrowthReason::None);
    Bare.FinalMod.DefinitionId = FName(TEXT("final_unknown"));
    bGood &= TestTrue(TEXT("A card outside the catalog is corrupt"), LDProgression::ValidateBuild(Content, Bare) == ELDGrowthReason::DataInvalid);
    return bGood;
}

#endif
