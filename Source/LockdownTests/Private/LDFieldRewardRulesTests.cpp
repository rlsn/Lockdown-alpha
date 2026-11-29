#include "Development/LDProgressionRules.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

// Field rewards (spec §4.2/§4.4, outer parameters §5): pure LDProgression rules over the approved catalog. A build part is an
// active blueprint or one card three-choice (spec §6.4).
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
    Build.Actives.Add({FName(*Content.Abilities[0].Id), 0});
    Build.PendingBlueprints.Add(FName(*Content.Abilities[1].Id));
    LDProgression::NormalizeBuild(Build);

    // BuildDraw: both classes appear across seeds, never a blueprint already held, and the same seed draws the same reward.
    int32 Blueprints = 0, CardOffers = 0;
    for (uint64 Seed = 1; Seed <= 64; ++Seed)
    {
        LDProgression::FFieldGrant Grant, Again;
        bGood &= FieldTestReason(Test, TEXT("BuildDraw draws"), LDProgression::DrawFieldReward(Content, Build,
            ELDFieldRewardKind::BuildDraw, Seed, Grant), ELDGrowthReason::None);
        LDProgression::DrawFieldReward(Content, Build, ELDFieldRewardKind::BuildDraw, Seed, Again);
        bGood &= Test.TestTrue(TEXT("BuildDraw is fixed by its seed"), Grant.Result == Again.Result && Grant.Definition == Again.Definition);
        if (Grant.Result == ELDFieldRewardResult::Blueprint)
        {
            ++Blueprints;
            bGood &= Test.TestTrue(TEXT("A drawn blueprint is neither learned nor pending"),
                !Build.FindActive(Grant.Definition) && !Build.HasBlueprint(Grant.Definition));
        }
        else
        {
            ++CardOffers;
            bGood &= Test.TestTrue(TEXT("Otherwise one card three-choice"), Grant.Result == ELDFieldRewardResult::CardOffer
                && Grant.Definition.IsNone());
        }
    }
    bGood &= Test.TestTrue(TEXT("Both halves of the 50/50 class roll occur over 64 seeds"), Blueprints > 8 && CardOffers > 8);

    // No eligible active: the build reward is always the card offer and the high-tier blueprint is held. Every fixed active is
    // held; a crafted delivery row is never a blueprint.
    FLDGrowthBuild Exhausted = Build;
    for (const FLDDemoAbilityDefinition& Ability : Content.Abilities)
    {
        const FName Id(*Ability.Id);
        if (!Ability.bCrafted && !Exhausted.FindActive(Id) && !Exhausted.HasBlueprint(Id)) { Exhausted.PendingBlueprints.Add(Id); }
    }
    LDProgression::NormalizeBuild(Exhausted);
    bool bOnlyCards = true;
    for (uint64 Seed = 1; Seed <= 16; ++Seed)
    {
        LDProgression::FFieldGrant Grant;
        LDProgression::DrawFieldReward(Content, Exhausted, ELDFieldRewardKind::BuildDraw, Seed, Grant);
        bOnlyCards &= Grant.Result == ELDFieldRewardResult::CardOffer;
    }
    bGood &= Test.TestTrue(TEXT("With no eligible active the build reward is always a card offer"), bOnlyCards);
    LDProgression::FFieldGrant Held;
    LDProgression::DrawFieldReward(Content, Exhausted, ELDFieldRewardKind::Blueprint, 7, Held);
    bGood &= Test.TestTrue(TEXT("A high-tier blueprint with no eligible active is held"), Held.Result == ELDFieldRewardResult::BlueprintHeld);
    LDProgression::FFieldGrant Elite;
    LDProgression::DrawFieldReward(Content, Exhausted, ELDFieldRewardKind::CardOffer, 7, Elite);
    bGood &= Test.TestTrue(TEXT("The elite camp marker always gives a card offer"), Elite.Result == ELDFieldRewardResult::CardOffer);

    // A held blueprint is granted once an active becomes eligible again.
    FLDGrowthBuild Freed = Exhausted;
    FLDProgressionState Progression;
    LDProgression::FFieldGrant HeldGrant;
    HeldGrant.Result = ELDFieldRewardResult::BlueprintHeld;
    bGood &= FieldTestReason(Test, TEXT("A held blueprint installs"), LDProgression::ApplyFieldGrant(Content, HeldGrant,
        TEXT("camp_marker_high"), 1, 0, Freed, Progression), ELDGrowthReason::None);
    bGood &= Test.TestTrue(TEXT("Nothing is released while no active is eligible"),
        !LDProgression::ReleaseHeldBlueprints(Content, FGuid(1, 2, 3, 4), FGuid(5, 6, 7, 8), Freed, Progression)
        && Progression.HeldBlueprints == 1 && Progression.FieldRewards.Num() == 1);
    const FName Released = Freed.Actives[0].Id;
    Freed.Actives.Reset();
    bGood &= Test.TestTrue(TEXT("Forgetting an active releases the held blueprint as that active"),
        LDProgression::ReleaseHeldBlueprints(Content, FGuid(1, 2, 3, 4), FGuid(5, 6, 7, 8), Freed, Progression)
        && Progression.HeldBlueprints == 0 && Freed.HasBlueprint(Released));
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
    Plain.Actives.Add({FName(TEXT("active_elbow")), 0});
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
        bGood &= FieldTestReason(Test, TEXT("A build-card offer without a crafted host draws"), LDProgression::DrawCardOfferForSource(Content,
            Plain, ESource::BuildCard, Seed, Fallback), ELDGrowthReason::None);
        bGood &= Test.TestTrue(TEXT("Without a crafted host it is an ordinary offer of the same size"),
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
    bGood &= Test.TestTrue(TEXT("It queues one build-card offer and no skill point"), Audit.Result == ELDFieldRewardResult::CardOffer
        && Audit.OfferSource == ESource::BuildCard && Progression.CardQueue == TArray<ESource>({ESource::BuildCard})
        && LDProgression::SkillPoints(Content, Plain) == 0);
    return bGood;
}
}

// §4.2: the Boss/airdrop build reward's 50/50 class roll and its fallback, the high-tier blueprint (held when the pool is
// empty) and the elite card offer.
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
