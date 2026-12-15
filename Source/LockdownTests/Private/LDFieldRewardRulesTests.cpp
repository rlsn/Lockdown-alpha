#include "Development/LDProgressionRules.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"
#include "Combat/LDSkillCraft.h"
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
    // Field offers come only from level-ups and kills: every field event, marked camp and (Phase 2D) the Boss pays attribute
    // points, and only the bounty kill still queues an offer.
    const FLDDemoContentParameters& P = Content.Parameters;
    const TPair<ELDFieldRewardKind, int64> Paying[] = {
        {ELDFieldRewardKind::BuildDraw, 2}, {ELDFieldRewardKind::HighMarker, 1}, {ELDFieldRewardKind::CardOffer, 2},
        {ELDFieldRewardKind::BuildCardOffer, 1}, {ELDFieldRewardKind::MiniFlagOffer, 2}, {ELDFieldRewardKind::ArenaOffer, 5},
        {ELDFieldRewardKind::LockerOffer, 1}, {ELDFieldRewardKind::PeddlerOffer, 2}, {ELDFieldRewardKind::FridgeOffer, 1},
        {ELDFieldRewardKind::BonusOffer, 2}, {ELDFieldRewardKind::BossKill, 2}, {ELDFieldRewardKind::ArenaFloor, 2},
        {ELDFieldRewardKind::Escort, 4}, {ELDFieldRewardKind::PointOrb, 1}, {ELDFieldRewardKind::CommissionElite, 2},
        {ELDFieldRewardKind::CommissionMid, 1}, {ELDFieldRewardKind::ColdLocker, 2}};
    for (const TPair<ELDFieldRewardKind, int64>& Row : Paying)
    {
        LDProgression::FFieldGrant Grant;
        bGood &= FieldTestReason(Test, TEXT("The field reward draws"), LDProgression::DrawFieldReward(Content, Build, Row.Key, 7, Grant),
            ELDGrowthReason::None);
        bGood &= Test.TestTrue(FString::Printf(TEXT("Field reward kind %u pays %lld points and no offer"), uint32(Row.Key), Row.Value),
            Grant.Result == ELDFieldRewardResult::Points && Grant.Points == Row.Value);
    }
    bGood &= Test.TestTrue(TEXT("The approved placeholders sit in content"), P.AirdropRewardPoints == 2 && P.CampMarkHighPoints == 1
        && P.CampMarkElitePoints == 2 && P.Affix.AuditPoints == 1);
    LDProgression::FFieldGrant Bounty;
    LDProgression::DrawFieldReward(Content, Build, ELDFieldRewardKind::BountyOffer, 7, Bounty);
    bGood &= Test.TestTrue(TEXT("The bounty kill still queues its offer"),
        Bounty.Result == ELDFieldRewardResult::CardOffer && Bounty.OfferSource == ELDCardOfferSource::Bounty);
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
    bool bGood = FieldTestReason(Test, TEXT("Draw the arena award from approved content"),
        LDProgression::DrawFieldReward(Content, Build, ELDFieldRewardKind::ArenaOffer, 7, Grant), ELDGrowthReason::None);
    const int32 QueuedBefore = Progression.CardQueue.Num();
    bGood &= FieldTestReason(Test, TEXT("The arena points are granted"), LDProgression::ApplyFieldGrant(Content, Grant,
        TEXT("arena"), 2, 0, Build, Progression), ELDGrowthReason::None);
    bGood &= Test.TestTrue(TEXT("The points are awarded, no offer is queued and the reward is recorded with its points"),
        Progression.CardQueue.Num() == QueuedBefore && Build.AwardedPoints == 5 && Progression.FieldRewards.Num() == 1
        && Progression.FieldRewards[0].Result == ELDFieldRewardResult::Points && Progression.FieldRewards[0].Points == 5);
    LDProgression::FFieldGrant Crowd;
    // 3 base plus one per full pair of entrants, held to the Phase 2D range 5-7.
    const int64 Expected[] = {5, 5, 5, 5, 5, 6, 6, 7, 7, 7};
    for (int32 Entrants = 1; Entrants <= UE_ARRAY_COUNT(Expected); ++Entrants)
    {
        bGood &= FieldTestReason(Test, TEXT("The arena award uses complete groups of entrants"),
            LDProgression::DrawFieldReward(Content, Build, ELDFieldRewardKind::ArenaOffer, 7, Crowd, Entrants), ELDGrowthReason::None);
        bGood &= Test.TestEqual(FString::Printf(TEXT("Award for %d entrants"), Entrants), Crowd.Points, Expected[Entrants - 1]);
    }
    bGood &= FieldTestReason(Test, TEXT("A zero entrant scale is refused"),
        LDProgression::DrawFieldReward(Content, Build, ELDFieldRewardKind::ArenaOffer, 7, Crowd, 0), ELDGrowthReason::DataInvalid);
    LDProgression::FFieldGrant Stats;
    Stats.Result = ELDFieldRewardResult::StatBonus;
    bGood &= FieldTestReason(Test, TEXT("The Boss stat bonus is granted"), LDProgression::ApplyFieldGrant(Content, Stats,
        TEXT("boss"), 1, 0, Build, Progression), ELDGrowthReason::None);
    bGood &= Test.TestTrue(TEXT("Every stat gains two allocated points and no offer is queued"),
        Progression.CardQueue.Num() == QueuedBefore && !Build.StatPoints.ContainsByPredicate([](int32 Points) { return Points != 2; }));
    LDProgression::FFieldGrant Bounty;
    Bounty.Result = ELDFieldRewardResult::CardOffer;
    Bounty.OfferSource = ELDCardOfferSource::Bounty;
    bGood &= FieldTestReason(Test, TEXT("The bounty offer is granted"), LDProgression::ApplyFieldGrant(Content, Bounty,
        TEXT("bounty"), 3, 0, Build, Progression), ELDGrowthReason::None);
    bGood &= Test.TestTrue(TEXT("The bounty kill queues one offer"), Progression.CardQueue.Num() == QueuedBefore + 1
        && Progression.CardQueue.Last() == ELDCardOfferSource::Bounty);
    LDProgression::FFieldGrant Empty;
    bGood &= FieldTestReason(Test, TEXT("A grant without a result is refused"), LDProgression::ApplyFieldGrant(Content, Empty,
        TEXT("airdrop"), 3, 0, Build, Progression), ELDGrowthReason::DataInvalid);
    const TPair<ELDGrowthReason, uint16> Numbers[] = {{ELDGrowthReason::FieldRewardDuplicate, 167}, {ELDGrowthReason::NoCardOffer, 190}};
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

// Level-ups queue one ordinary offer every CARDS.OfferEveryLevels levels and no BuildCard offer; the audit affix's field
// reward is one; a BuildCard offer shows only build cards a learned crafted skill carries, fewer when fewer
// can, and the ordinary draw when none can (never empty).
bool FieldTestRunBuildCardOffer(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    using ESource = ELDCardOfferSource;
    bool bGood = Test.TestTrue(TEXT("Levels 2 to 7 queue level 4's and level 6's ordinary offer"),
        LDProgression::LevelUpOfferSources(Content.Parameters, 2, 7) == TArray<ESource>({ESource::LevelUp, ESource::LevelUp}));
    const TArray<ESource> Whole = LDProgression::LevelUpOfferSources(Content.Parameters, 1, 16);
    bGood &= Test.TestTrue(TEXT("A whole match of levels queues eight ordinary offers and no build-card offer"),
        Whole.Num() == 8 && !Whole.Contains(ESource::BuildCard));
    bGood &= Test.TestTrue(TEXT("An odd level queues none"), LDProgression::LevelUpOfferSources(Content.Parameters, 4, 5).IsEmpty());

    // A crafted row is learnable only into its own slot (LDProgression::CraftedSlot); the ground delivery carries the most
    // build cards (areas, bags and traps are ground or self only), the self delivery fewer.
    FLDGrowthBuild Plain = LDProgression::StartBuild(Content);
    Plain.Level = 6;
    Plain.SlotCount = 3;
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
            // A card that picks its element installs with one of its own (the first, as the workshop offers it).
            const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return FName(*Row.Id) == Id; });
            if (Card && !Card->ChooseElements.IsEmpty()) { Target.Element = Card->ChooseElements[0]; }
            return LDProgression::CardTargetReason(Content, On, Id, Target) != ELDGrowthReason::None;
        });
    };
    const int32 Size = LDProgression::CardOfferSize(Content.Parameters, ESource::BuildCard);
    for (uint64 Seed = 1; Seed <= 32; ++Seed)
    {
        TArray<FName> Options, Again, Fallback, SelfOptions;
        bGood &= FieldTestReason(Test, TEXT("A build-card offer draws"), LDProgression::DrawCardOfferForSource(Content, Crafted,
            ESource::BuildCard, Seed, 0, Options), ELDGrowthReason::None);
        LDProgression::DrawCardOfferForSource(Content, Crafted, ESource::BuildCard, Seed, 0, Again);
        bGood &= Test.TestTrue(FString::Printf(TEXT("With a crafted host it shows CARDS.OfferSize distinct build cards, fixed by its seed (seed %llu: %d of %d, distinct %d, build %d, same %d, fits %d: %s)"),
            Seed, Options.Num(), Size, TSet<FName>(Options).Num(), FieldTestAllBuild(Content, Options) ? 1 : 0, Options == Again ? 1 : 0,
            FitsHost(Crafted, Ground, Options) ? 1 : 0, *FString::JoinBy(Options, TEXT(","), [](FName Id) { return Id.ToString(); })),
            Options.Num() == Size && TSet<FName>(Options).Num() == Size && FieldTestAllBuild(Content, Options) && Options == Again
            && FitsHost(Crafted, Ground, Options));
        LDProgression::DrawCardOfferForSource(Content, SelfOnly, ESource::BuildCard, Seed, 0, SelfOptions);
        bGood &= Test.TestTrue(TEXT("A self host is offered only build cards its delivery carries"),
            SelfOptions.Num() == Size && FieldTestAllBuild(Content, SelfOptions) && FitsHost(SelfOnly, Self, SelfOptions));
        bGood &= FieldTestReason(Test, TEXT("A build-card offer without a learned skill draws"), LDProgression::DrawCardOfferForSource(Content,
            Plain, ESource::BuildCard, Seed, 0, Fallback), ELDGrowthReason::None);
        // The only build cards a body can take are element cards, which also sit on the body (LDSkillCraft::SitsOnBody).
        bGood &= Test.TestTrue(TEXT("Without a learned skill it is an ordinary offer of the same size"),
            Fallback.Num() == Size && !Fallback.ContainsByPredicate([&](FName Id)
            {
                const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return FName(*Row.Id) == Id; });
                return FieldTestAllBuild(Content, {Id}) && !(Card && LDSkillCraft::SitsOnBody(*Card));
            }));
    }
    // Only two build cards the host can carry: the offer shows those two.
    FLDDemoContentDefinitions Few = Content;
    int32 Kept = 0;
    Few.Cards.RemoveAll([&](const FLDDemoCardDefinition& Row)
    {
        return Row.Form == ELDCardForm::Build && (!LDProgression::HasValidSkillHost(Content, Crafted, FName(*Row.Id)) || ++Kept > 2);
    });
    TArray<FName> Two;
    LDProgression::DrawCardOfferForSource(Few, Crafted, ESource::BuildCard, 5, 0, Two);
    bGood &= Test.TestTrue(TEXT("Fewer eligible build cards give fewer options, never an empty offer"),
        Kept > 2 && Two.Num() == 2 && FieldTestAllBuild(Few, Two));

    return bGood;
}

// Offer slots (spec §4.4): every card the build can use may take every slot. The first slot adds CARDS.OfferScoreWeight per
// synergy point (clauses, required or provided, and vocabulary keys shared with what its host provides; for a passive the keys
// shared with the build), the second per explore point (clauses no learned skill provides and keys the build lacks), later
// slots weigh shared vocabulary; each reroll of one offer fades every bonus, none from the CARDS.RerollWeightFade-th on.
bool FieldTestRunBuildCardOfferSlots(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    FLDGrowthBuild Crafted = LDProgression::StartBuild(Content);
    Crafted.Level = 6;
    Crafted.SlotCount = 3;
    Crafted.Actives.Reset();
    const FName Ground = LDProgression::CraftedRow(Content, 1, ELDDemoTargetMode::GroundPoint);
    Crafted.Actives.Add({Ground, 1});
    LDProgression::NormalizeBuild(Crafted);
    const FLDDemoAbilityDefinition* Host = Content.Abilities.FindByPredicate([Ground](const FLDDemoAbilityDefinition& Row) { return FName(*Row.Id) == Ground; });
    if (!Test.TestTrue(TEXT("The fixture build is valid"), Host && LDProgression::ValidateBuild(Content, Crafted) == ELDGrowthReason::None))
    {
        return false;
    }
    const FLDDemoCardParameters& Cards = Content.Parameters.Cards;
    // No card is installed yet: the host provides its blank's clauses, and the build's vocabulary is the blank's.
    const uint32 Provided = LDSkillCraft::Provided(Host->Target.Mode, Host->Values, TArray<const FLDDemoCardDefinition*>());
    const uint32 Vocab = LDProgression::BuildVocab(Content, Crafted);
    const auto Produces = [](const FLDDemoCardDefinition& Card) { return uint32(LDSkillCraft::Clauses(ELDDemoTargetMode::Self, Card.Effects)); };
    const auto Synergy = [&](const FLDDemoCardDefinition& Card)
    {
        return Card.Form == ELDCardForm::Build
            ? FMath::CountBits((uint32(Card.RequiresMask) | Produces(Card)) & Provided) + FMath::CountBits(Card.VocabMask & Host->VocabMask)
            : FMath::CountBits(Card.VocabMask & Vocab);
    };
    const auto Explore = [&](const FLDDemoCardDefinition& Card)
    {
        return (Card.Form == ELDCardForm::Build ? FMath::CountBits(Produces(Card) & ~Provided) : 0) + FMath::CountBits(Card.VocabMask & ~Vocab);
    };
    const auto Later = [&](const FLDDemoCardDefinition& Card)
    {
        const int32 Shared = FMath::CountBits(Card.VocabMask & Vocab);
        return (Shared >= 2 ? Cards.VocabWeightBp * 3 / 2 : Shared == 1 ? Cards.VocabWeightBp : int64(10000)) - 10000;
    };
    TMap<FName, const FLDDemoCardDefinition*> Legal, LegalBuild;
    for (const FLDDemoCardDefinition& Row : Content.Cards)
    {
        if ((Row.Form != ELDCardForm::Build && Row.Form != ELDCardForm::Body) || !LDProgression::HasValidSkillHost(Content, Crafted, FName(*Row.Id))) { continue; }
        Legal.Add(FName(*Row.Id), &Row);
        if (Row.Form == ELDCardForm::Build) { LegalBuild.Add(FName(*Row.Id), &Row); }
    }
    bool bGood = Test.TestTrue(TEXT("The approved weights: a fifth of a draw per point, gone by the second reroll"),
        Cards.OfferScoreWeightBp == 2000 && Cards.RerollWeightFade == 2);
    // Each slot's weights for every reroll count up to the full fade: the base and the faded bonus, every legal card listed.
    int32 Wrong = 0, PassiveSynergy = 0, PassiveExplore = 0, BuildSynergy = 0;
    const int64 Fade = Cards.RerollWeightFade;
    for (uint32 Rerolls = 0; Rerolls <= uint32(Fade); ++Rerolls)
    {
        for (int32 Slot = 0; Slot < 3; ++Slot)
        {
            TMap<FName, int64> Weights;
            if (LDProgression::CardOfferWeights(Content, Crafted, Slot, Rerolls, Weights) != ELDGrowthReason::None || Weights.Num() != Legal.Num())
            {
                ++Wrong;
                continue;
            }
            for (const TPair<FName, const FLDDemoCardDefinition*>& Each : Legal)
            {
                const FLDDemoCardDefinition& Card = *Each.Value;
                const int64 Bonus = Slot == 0 ? Cards.OfferScoreWeightBp * Synergy(Card) : Slot == 1 ? Cards.OfferScoreWeightBp * Explore(Card) : Later(Card);
                const int64* Weight = Weights.Find(Each.Key);
                Wrong += !Weight || *Weight != 10000 + Bonus * FMath::Max<int64>(0, Fade - Rerolls) / Fade;
                if (Rerolls == 0 && Weight && *Weight > 10000)
                {
                    PassiveSynergy += Slot == 0 && Card.Form == ELDCardForm::Body;
                    PassiveExplore += Slot == 1 && Card.Form == ELDCardForm::Body;
                    BuildSynergy += Slot == 0 && Card.Form == ELDCardForm::Build;
                }
            }
        }
    }
    bGood &= Test.TestTrue(FString::Printf(TEXT("Every legal card weighs base plus its faded slot bonus in every slot (%d wrong)"), Wrong), Wrong == 0);
    bGood &= Test.TestTrue(FString::Printf(TEXT("Build and passive cards both earn the first and second slots' bonuses (%d build, %d/%d passive)"),
        BuildSynergy, PassiveSynergy, PassiveExplore), BuildSynergy > 0 && PassiveSynergy > 0 && PassiveExplore > 0);
    // Offers are three distinct usable build cards fixed by their seed; the first slot leans to synergy until the fade.
    Wrong = 0;
    int32 Leaning[2] = {0, 0};
    // CARDS.OfferScoreWeight is small, so the lean is measured over enough seeds to stand above the draw noise.
    constexpr uint64 LeanSeeds = 2000;
    for (uint64 Seed = 1; Seed <= LeanSeeds; ++Seed)
    {
        for (int32 Pass = 0; Pass < 2; ++Pass)
        {
            const uint32 Rerolls = Pass == 0 ? 0 : uint32(Fade);
            TArray<FName> Options, Again;
            LDProgression::DrawCardOfferForSource(Content, Crafted, ELDCardOfferSource::BuildCard, Seed, Rerolls, Options);
            LDProgression::DrawCardOfferForSource(Content, Crafted, ELDCardOfferSource::BuildCard, Seed, Rerolls, Again);
            const bool bUsable = Options.Num() == 3 && Options == Again && TSet<FName>(Options).Num() == 3
                && !Options.ContainsByPredicate([&LegalBuild](FName Id) { return !LegalBuild.Contains(Id); });
            if (!bUsable) { ++Wrong; continue; }
            Leaning[Pass] += Synergy(*LegalBuild.FindChecked(Options[0])) > 0;
        }
    }
    bGood &= Test.TestTrue(FString::Printf(TEXT("Each offer is three distinct usable build cards, fixed by its seed (%d of %llu wrong)"), Wrong, 2 * LeanSeeds), Wrong == 0);
    bGood &= Test.TestTrue(FString::Printf(TEXT("The first slot shows a synergy card more often before the fade (%d of %llu vs %d)"), Leaning[0], LeanSeeds, Leaning[1]),
        Leaning[0] > Leaning[1]);
    // A pool of three legal build cards is offered whole, whatever their weights.
    FLDDemoContentDefinitions Plain = Content;
    TSet<FName> Kept;
    Plain.Cards.RemoveAll([&](const FLDDemoCardDefinition& Row)
    {
        if (Row.Form != ELDCardForm::Build) { return false; }
        const FName Id(*Row.Id);
        if (!LegalBuild.Contains(Id) || Kept.Num() >= 3) { return true; }
        Kept.Add(Id);
        return false;
    });
    TArray<FName> Whole;
    LDProgression::DrawCardOfferForSource(Plain, Crafted, ELDCardOfferSource::BuildCard, 9, 0, Whole);
    bGood &= Test.TestTrue(FString::Printf(TEXT("Three legal build cards are all offered (%d kept, %d shown)"), Kept.Num(), Whole.Num()),
        Kept.Num() == 3 && Whole.Num() == 3 && TSet<FName>(Whole).Difference(Kept).IsEmpty());
    return bGood;
}
}

// Field rewards pay attribute points (the Boss its stat bonus); only the bounty kill queues an offer.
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

// Build-card offers fill a synergy, an explore and a random slot with usable cards, a missing candidate from the rest.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoFieldRewardBuildCardOfferSlotsTest, "Lockdown.Rules.DemoFieldReward.BuildCardOfferSlots",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoFieldRewardBuildCardOfferSlotsTest::RunTest(const FString& Parameters)
{
    return FieldTestRunBuildCardOfferSlots(*this);
}

#endif
