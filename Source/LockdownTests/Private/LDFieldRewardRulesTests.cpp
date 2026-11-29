#include "Development/LDProgressionRules.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

// Field rewards (spec §4.2/§4.4, outer parameters §5): pure LDProgression rules over the approved catalog. Every build reward
// is one card three-choice (spec §6.4).
namespace
{
bool FieldTestReason(FAutomationTestBase& Test, const FString& What, ELDGrowthReason Actual, ELDGrowthReason Expected)
{
    return Test.TestEqual(What, LDGrowthWire::ReasonName(Actual), LDGrowthWire::ReasonName(Expected));
}

bool FieldTestRunDraw(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    bool bGood = true;
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = 5;
    LDProgression::NormalizeBuild(Build);
    // The Boss/airdrop build draw and the elite marker each queue one card offer, for every seed.
    for (const ELDFieldRewardKind Kind : {ELDFieldRewardKind::BuildDraw, ELDFieldRewardKind::CardOffer})
    {
        bool bCards = true;
        for (uint64 Seed = 1; Seed <= 16; ++Seed)
        {
            LDProgression::FFieldGrant Grant;
            bGood &= FieldTestReason(Test, TEXT("The field reward draws"), LDProgression::DrawFieldReward(Content, Build, Kind, Seed, Grant),
                ELDGrowthReason::None);
            bCards &= Grant.Result == ELDFieldRewardResult::CardOffer && Grant.OfferSource == ELDCardOfferSource::FieldReward;
        }
        bGood &= Test.TestTrue(FString::Printf(TEXT("Field reward kind %u is always one field card offer"), uint32(Kind)), bCards);
    }
    LDProgression::FFieldGrant High;
    LDProgression::DrawFieldReward(Content, Build, ELDFieldRewardKind::HighMarker, 7, High);
    bGood &= Test.TestTrue(TEXT("The high-tier camp marker gives a build-card offer"),
        High.Result == ELDFieldRewardResult::CardOffer && High.OfferSource == ELDCardOfferSource::BuildCard);
    LDProgression::FFieldGrant Boss;
    LDProgression::DrawFieldReward(Content, Build, ELDFieldRewardKind::BossKill, 7, Boss);
    bGood &= Test.TestTrue(TEXT("The Boss kill gives its legendary card offer"),
        Boss.Result == ELDFieldRewardResult::CardOffer && Boss.OfferSource == ELDCardOfferSource::BossLegendary);
    return bGood;
}

bool FieldTestRunCardOffer(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = 3;
    FLDProgressionState Progression;
    LDProgression::FFieldGrant Grant;
    Grant.Result = ELDFieldRewardResult::CardOffer;
    const int32 QueuedBefore = Progression.CardQueue.Num();
    bool bGood = FieldTestReason(Test, TEXT("The elite card offer is granted"), LDProgression::ApplyFieldGrant(Content, Grant,
        TEXT("camp_marker_elite"), 2, 0, Build, Progression), ELDGrowthReason::None);
    bGood &= Test.TestTrue(TEXT("One field-reward card offer is queued and the reward recorded"),
        Progression.CardQueue.Num() == QueuedBefore + 1 && Progression.CardQueue.Last() == ELDCardOfferSource::FieldReward
        && Progression.CardOffersEarned == 1 && Progression.FieldRewards.Num() == 1
        && Progression.FieldRewards[0].Result == ELDFieldRewardResult::CardOffer && Build.Cards.IsEmpty());
    LDProgression::FFieldGrant Empty;
    bGood &= FieldTestReason(Test, TEXT("A grant without a result is refused"), LDProgression::ApplyFieldGrant(Content, Empty,
        TEXT("airdrop"), 3, 0, Build, Progression), ELDGrowthReason::DataInvalid);
    const TPair<ELDGrowthReason, uint16> Numbers[] = {{ELDGrowthReason::FieldRewardDuplicate, 167}, {ELDGrowthReason::FinalLocked, 170},
        {ELDGrowthReason::NoFinalMod, 171}, {ELDGrowthReason::NoCardOffer, 190}};
    for (const TPair<ELDGrowthReason, uint16>& Row : Numbers)
    {
        bGood &= Test.TestTrue(FString::Printf(TEXT("%s travels as %u"), LDGrowthWire::ReasonName(Row.Key), uint32(Row.Value)),
            LDGrowthWire::Raw(Row.Key) == Row.Value && FString(LDGrowthWire::ReasonName(Row.Key)) != TEXT("Unknown"));
    }
    return bGood;
}

bool FieldTestAllBuild(const FLDDemoContentDefinitions& Content, const TArray<FName>& Options)
{
    return !Options.IsEmpty() && !Options.ContainsByPredicate([&Content](FName Id)
    {
        const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return FName(*Row.Id) == Id; });
        return !Card || Card->Form != ELDCardForm::Build;
    });
}

// The former skill-point sources: SKILL.PointLevels queue a BuildCard offer after that level's ordinary one; the audit
// affix's field reward is one; a BuildCard offer shows only build cards a learned crafted skill carries, fewer when fewer
// can, and the ordinary draw when none can (never empty).
bool FieldTestRunBuildCardOffer(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    using ESource = ELDCardOfferSource;
    bool bGood = Test.TestTrue(TEXT("Levels 2 to 7 queue level 3's and level 6's ordinary offer, each followed by a build-card offer"),
        LDProgression::LevelUpOfferSources(Content.Parameters, 2, 7)
            == TArray<ESource>({ESource::LevelUp, ESource::BuildCard, ESource::LevelUp, ESource::BuildCard}));
    const TArray<ESource> Whole = LDProgression::LevelUpOfferSources(Content.Parameters, 1, 16);
    bGood &= Test.TestTrue(TEXT("A whole match of levels queues five ordinary and five build-card offers"),
        Whole.Num() == 10 && Whole.FilterByPredicate([](ESource S) { return S == ESource::BuildCard; }).Num() == 5);
    bGood &= Test.TestTrue(TEXT("A level outside both lists queues none"), LDProgression::LevelUpOfferSources(Content.Parameters, 3, 5).IsEmpty());

    // A crafted row is learnable only into its own slot (LDProgression::CraftedSlot); the ground delivery carries the most
    // build cards (areas, bags and traps are ground or self only), the self delivery fewer.
    FLDGrowthBuild Plain = LDProgression::StartBuild(Content);
    Plain.Level = 6;
    Plain.Actives.Reset();
    const FName Ground = LDProgression::CraftedRow(Content, 1, ELDDemoTargetMode::GroundPoint);
    const FName Self = LDProgression::CraftedRow(Content, 1, ELDDemoTargetMode::Self);
    FLDGrowthBuild Crafted = Plain;
    Crafted.Actives.Add({Ground, 1});
    LDProgression::NormalizeBuild(Crafted);
    FLDGrowthBuild SelfOnly = Plain;
    SelfOnly.Actives.Add({Self, 1});
    LDProgression::NormalizeBuild(SelfOnly);
    bGood &= Test.TestTrue(TEXT("The fixture builds are valid"), !Ground.IsNone() && !Self.IsNone()
        && LDProgression::ValidateBuild(Content, Crafted) == ELDGrowthReason::None
        && LDProgression::ValidateBuild(Content, SelfOnly) == ELDGrowthReason::None);
    // Every option fits the named crafted host.
    const auto FitsHost = [&Content](const FLDGrowthBuild& On, FName Host, const TArray<FName>& Options)
    {
        return !Options.ContainsByPredicate([&](FName Id)
        {
            FLDCardTarget Target;
            Target.Kind = ELDCardTargetKind::Skill;
            Target.Active = Host;
            return LDProgression::CardTargetReason(Content, On, Id, Target) != ELDGrowthReason::None;
        });
    };
    const int32 Size = LDProgression::CardOfferSize(Content.Parameters, ESource::BuildCard);
    for (uint64 Seed = 1; Seed <= 32; ++Seed)
    {
        TArray<FName> Options, Again, Fallback, SelfOptions;
        bGood &= FieldTestReason(Test, TEXT("A build-card offer draws"), LDProgression::DrawCardOfferForSource(Content, Crafted,
            ESource::BuildCard, Seed, Options), ELDGrowthReason::None);
        LDProgression::DrawCardOfferForSource(Content, Crafted, ESource::BuildCard, Seed, Again);
        bGood &= Test.TestTrue(TEXT("With a crafted host it shows CARDS.OfferSize distinct build cards, fixed by its seed"),
            Options.Num() == Size && TSet<FName>(Options).Num() == Size && FieldTestAllBuild(Content, Options) && Options == Again
            && FitsHost(Crafted, Ground, Options));
        LDProgression::DrawCardOfferForSource(Content, SelfOnly, ESource::BuildCard, Seed, SelfOptions);
        bGood &= Test.TestTrue(TEXT("A self host is offered only build cards its delivery carries"),
            SelfOptions.Num() == Size && FieldTestAllBuild(Content, SelfOptions) && FitsHost(SelfOnly, Self, SelfOptions));
        bGood &= FieldTestReason(Test, TEXT("A build-card offer without a learned skill draws"), LDProgression::DrawCardOfferForSource(Content,
            Plain, ESource::BuildCard, Seed, Fallback), ELDGrowthReason::None);
        bGood &= Test.TestTrue(TEXT("Without a learned skill it is an ordinary offer of the same size"),
            Fallback.Num() == Size && !Fallback.ContainsByPredicate([&](FName Id) { return FieldTestAllBuild(Content, {Id}); }));
    }
    // Only two build cards the host can carry: the offer shows those two.
    FLDDemoContentDefinitions Few = Content;
    int32 Kept = 0;
    Few.Cards.RemoveAll([&](const FLDDemoCardDefinition& Row)
    {
        return Row.Form == ELDCardForm::Build && (!LDProgression::HasValidSkillHost(Content, Crafted, FName(*Row.Id)) || ++Kept > 2);
    });
    TArray<FName> Two;
    LDProgression::DrawCardOfferForSource(Few, Crafted, ESource::BuildCard, 5, Two);
    bGood &= Test.TestTrue(TEXT("Fewer eligible build cards give fewer options, never an empty offer"),
        Kept > 2 && Two.Num() == 2 && FieldTestAllBuild(Few, Two));

    LDProgression::FFieldGrant Audit;
    bGood &= FieldTestReason(Test, TEXT("The audit affix's reward draws"), LDProgression::DrawFieldReward(Content, Plain,
        ELDFieldRewardKind::BuildCardOffer, 3, Audit), ELDGrowthReason::None);
    FLDProgressionState Progression;
    bGood &= FieldTestReason(Test, TEXT("The audit affix's reward installs"), LDProgression::ApplyFieldGrant(Content, Audit,
        TEXT("ca_audit_camp"), 1, 0, Plain, Progression), ELDGrowthReason::None);
    bGood &= Test.TestTrue(TEXT("It queues one build-card offer"), Audit.Result == ELDFieldRewardResult::CardOffer
        && Audit.OfferSource == ESource::BuildCard && Progression.CardQueue == TArray<ESource>({ESource::BuildCard}));
    return bGood;
}
}

// §4.2: the Boss/airdrop draw and the elite camp marker give a card offer, the high-tier marker a build-card offer, the Boss kill
// its legendary offer.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoFieldRewardDrawTest, "Lockdown.Rules.DemoFieldReward.Draw",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoFieldRewardDrawTest::RunTest(const FString& Parameters)
{
    return FieldTestRunDraw(*this);
}

// Spec §6.4: a field card offer joins the card offer queue and is recorded.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoFieldRewardCardOfferTest, "Lockdown.Rules.DemoFieldReward.CardOffer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoFieldRewardCardOfferTest::RunTest(const FString& Parameters)
{
    return FieldTestRunCardOffer(*this);
}

// The former skill-point sources (level nodes, audit affix) queue build-card offers that degrade to fewer options or an
// ordinary offer, never an empty one.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoFieldRewardBuildCardOfferTest, "Lockdown.Rules.DemoFieldReward.BuildCardOffer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoFieldRewardBuildCardOfferTest::RunTest(const FString& Parameters)
{
    return FieldTestRunBuildCardOffer(*this);
}

#endif
