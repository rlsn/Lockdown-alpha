#include "Development/LDProgressionRules.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "Algo/Compare.h"
#include "Combat/LDChainRules.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

// Issue #292 P5 (spec §3.13, §6.4, §6.5): the rest shop paid in stat points and the offer skips as pure LDProgression rules,
// and the chain key rules (LDChain).
namespace LDShopRulesTests
{
using EStage = LDProgression::EMatchStage;

LDProgression::FBuildContext Context(EStage Stage, ELDLifePhase Phase = ELDLifePhase::Alive)
{
    LDProgression::FBuildContext Out;
    Out.Stage = Stage;
    Out.LifePhase = Phase;
    return Out;
}

bool Reason(FAutomationTestBase& Test, const FString& What, ELDGrowthReason Actual, ELDGrowthReason Expected)
{
    return Test.TestEqual(What, LDGrowthWire::ReasonName(Actual), LDGrowthWire::ReasonName(Expected));
}

const FGuid Secret(0x292, 1, 2, 3);
const FGuid Contender(0x292, 4, 5, 6);

// A level-6 build with the elbow on Q (the shop's skill slots draw other actives) and Unspent of its earned stat points left
// (the rest allocated to the first stat).
FLDGrowthBuild Build(const FLDDemoContentDefinitions& Content, int64 Unspent = 18)
{
    FLDGrowthBuild Out = LDProgression::StartBuild(Content);
    Out.Level = 6;
    Out.Actives.Add({FName(TEXT("active_elbow")), 0});
    int64 Earned = 0;
    LDProgression::EarnedPoints(Content, 6, Content.Progression.XPThresholds[5], Earned);
    Out.StatPoints[0] = int32(Earned - Unspent);
    LDProgression::NormalizeBuild(Out);
    return Out;
}

int64 Unspent(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Of, const FLDProgressionState& State)
{
    int64 Out = -1;
    LDProgression::UnspentPoints(Content, Of, State.CumulativeXP, Out);
    return Out;
}

// A stocked shop of a level-6 contender.
bool Stocked(FAutomationTestBase& Test, const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Of, FLDProgressionState& Out)
{
    Out = FLDProgressionState();
    Out.CumulativeXP = Content.Progression.XPThresholds[5];
    return Reason(Test, TEXT("The shop stocks"), LDProgression::StockShop(Content, Of, Out, Secret, Contender, true), ELDGrowthReason::None);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthShopStockTest, "Lockdown.Rules.Growth.Shop.Stock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthShopStockTest::RunTest(const FString& Parameters)
{
    using namespace LDShopRulesTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDDemoShopParameters& Shop = Content.Parameters.Shop;
    const FLDGrowthBuild Of = Build(Content);
    FLDProgressionState Progression;
    if (!Stocked(*this, Content, Of, Progression)) { return false; }
    const TArray<FLDShopSlot>& Slots = Progression.Shop.Slots;
    TSet<FName> Skills, Cards;
    for (const FLDShopSlot& Slot : Slots)
    {
        (Slot.Kind == ELDShopItemKind::Skill ? Skills : Cards).Add(Slot.Definition);
    }
    bool bGood = TestTrue(TEXT("Spec §3.13: two skill slots then four card slots, all distinct and unsold"),
        Slots.Num() == Shop.SkillSlots + Shop.CardSlots && Skills.Num() == Shop.SkillSlots && Cards.Num() == Shop.CardSlots
        && Slots[0].Kind == ELDShopItemKind::Skill && Slots.Last().Kind == ELDShopItemKind::Card
        && !Slots.ContainsByPredicate([](const FLDShopSlot& Slot) { return Slot.bSold; }));
    bGood &= TestFalse(TEXT("A skill slot never holds a learned skill"), Skills.Contains(FName(TEXT("active_elbow"))));
    bGood &= TestTrue(TEXT("The stock is a stocked revision with no refresh yet"),
        Progression.Shop.bStocked && Progression.Shop.Revision == 1 && Progression.Shop.Refreshes == 0 && Progression.Shop.Stocks == 1);
    FLDProgressionState Again;
    Stocked(*this, Content, Of, Again);
    bGood &= TestTrue(TEXT("The same seed draws the same shelf"), Algo::Compare(Again.Shop.Slots, Slots,
        [](const FLDShopSlot& A, const FLDShopSlot& B) { return A.Kind == B.Kind && A.Definition == B.Definition; }));
    bGood &= TestEqual(TEXT("Prices: card, skill, build-card offer"), FString::Printf(TEXT("%d/%d/%d"),
        LDProgression::ShopPrice(Content.Parameters, ELDShopItemKind::Card, Progression.Shop),
        LDProgression::ShopPrice(Content.Parameters, ELDShopItemKind::Skill, Progression.Shop),
        LDProgression::ShopBuildCardPrice(Content.Parameters, Progression.Shop)), FString::Printf(TEXT("%d/%d/%d"), 2, 2, 3));
    {
        // Spec §11.1 sale day: every price halves, rounded up; the free first refresh stays free.
        FLDShopState Sale = Progression.Shop;
        Sale.bSale = true;
        bGood &= TestEqual(TEXT("Sale-day prices: card, skill, build-card offer, first refresh"), FString::Printf(TEXT("%d/%d/%d/%d"),
            LDProgression::ShopPrice(Content.Parameters, ELDShopItemKind::Card, Sale),
            LDProgression::ShopPrice(Content.Parameters, ELDShopItemKind::Skill, Sale),
            LDProgression::ShopBuildCardPrice(Content.Parameters, Sale), LDProgression::ShopRefreshPrice(Content.Parameters, Sale)),
            FString::Printf(TEXT("%d/%d/%d/%d"), 1, 1, 2, 0));
    }
    // The vocabulary weighting favours cards sharing the build's keys in the weighted slots (statistically over many seeds).
    int32 Weighted = 0, Plain = 0;
    const uint32 Vocab = LDProgression::BuildVocab(Content, Of);
    for (uint32 Seed = 1; Seed <= 200; ++Seed)
    {
        TArray<FLDShopSlot> Draw;
        LDProgression::DrawShop(Content, Of, LDProgression::ShopSeed(Secret, Contender, Seed), Draw);
        for (int32 Index = Shop.SkillSlots; Index < Draw.Num(); ++Index)
        {
            const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Row)
            { return FName(*Row.Id) == Draw[Index].Definition; });
            const bool bShares = Card && (Card->VocabMask & Vocab) != 0;
            (Index - Shop.SkillSlots < Shop.VocabCardSlots ? Weighted : Plain) += bShares ? 1 : 0;
        }
    }
    bGood &= TestTrue(TEXT("The weighted slots show more vocabulary cards than the uniform ones"), Weighted > Plain);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthShopBuyTest, "Lockdown.Rules.Growth.Shop.Buy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthShopBuyTest::RunTest(const FString& Parameters)
{
    using namespace LDShopRulesTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDDemoShopParameters& Terms = Content.Parameters.Shop;
    const FLDGrowthBuild Of = Build(Content);
    const LDProgression::FBuildContext Rest = Context(EStage::Rest);
    FLDProgressionState Rich;
    if (!Stocked(*this, Content, Of, Rich)) { return false; }
    const int64 Points = Unspent(Content, Of, Rich);
    FLDGrowthBuild Out;
    FLDProgressionState OutProgression;
    LDProgression::FShopOutcome Outcome;
    const uint8 CardSlot = uint8(Terms.SkillSlots);
    const int64 ExpectedCardPrice = LDProgression::ShopSlotPrice(Content, Rich.Shop.Slots[CardSlot], Rich.Shop);
    bool bGood = Reason(*this, TEXT("Buying a card"), LDProgression::ApplyShopBuy(Content, Of, Rich, CardSlot, Rich.Shop.Revision, Rest, Out,
        OutProgression, Outcome), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The card joins the library for its rarity price and the slot is sold"),
        Outcome.Kind == ELDShopItemKind::Card && Out.Cards.Num() == 1 && !Out.Cards[0].IsInstalled() && Out.Cards[0].Id == Rich.Shop.Slots[CardSlot].Definition
        && ExpectedCardPrice >= 2 && ExpectedCardPrice <= 4
        && Unspent(Content, Out, OutProgression) == Points - ExpectedCardPrice && Out.ShopSpentPoints == ExpectedCardPrice
        && OutProgression.Shop.Slots[CardSlot].bSold && OutProgression.Shop.Revision == Rich.Shop.Revision + 1 && Outcome.PointsPaid == ExpectedCardPrice);
    {
        // Spec §3.13: a respec never returns what the shop took.
        FLDGrowthBuild Allocated = Out, Respecced;
        Allocated.StatPoints[0] = 5;
        int64 Refunded = 0;
        bGood &= Reason(*this, TEXT("A respec after a purchase"), LDProgression::ApplyRespec(Content, Allocated, Rich.CumulativeXP, {}, Rest,
            Respecced, Refunded), ELDGrowthReason::None);
        bGood &= TestTrue(TEXT("It returns the allocated points only"), Respecced.ShopSpentPoints == ExpectedCardPrice
            && Unspent(Content, Respecced, OutProgression) == 18 - ExpectedCardPrice);
    }
    const FLDProgressionState Bought = OutProgression;
    const FLDGrowthBuild BoughtBuild = Out;
    bGood &= Reason(*this, TEXT("A sold slot"), LDProgression::ApplyShopBuy(Content, BoughtBuild, Bought, CardSlot, Bought.Shop.Revision, Rest, Out,
        OutProgression, Outcome), ELDGrowthReason::ShopSoldOut);
    bGood &= Reason(*this, TEXT("An older shelf revision"), LDProgression::ApplyShopBuy(Content, BoughtBuild, Bought, CardSlot + 1, Rich.Shop.Revision,
        Rest, Out, OutProgression, Outcome), ELDGrowthReason::ShopStale);
    // A skill learns into the lowest empty slot (W here).
    bGood &= Reason(*this, TEXT("Buying a skill"), LDProgression::ApplyShopBuy(Content, Of, Rich, 0, Rich.Shop.Revision, Rest, Out, OutProgression,
        Outcome), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The skill is learned into the lowest empty slot for its price"), Outcome.Kind == ELDShopItemKind::Skill
        && Outcome.Choice.Result == ELDBuildChoiceResult::Learned && Outcome.Choice.Slot == 1 && Out.FindActive(Rich.Shop.Slots[0].Definition)
        && Unspent(Content, Out, OutProgression) == Points - Terms.SkillPrice);
    // Full Q/W/E: it waits as a pending blueprint.
    FLDGrowthBuild Full = Of;
    Full.Actives.Add({FName(TEXT("active_pants_down")), 1});
    Full.Actives.Add({FName(TEXT("active_crotch_grab")), 2});
    LDProgression::NormalizeBuild(Full);
    FLDProgressionState FullShop;
    Stocked(*this, Content, Full, FullShop);
    bGood &= Reason(*this, TEXT("Buying a skill with full slots"), LDProgression::ApplyShopBuy(Content, Full, FullShop, 0, FullShop.Shop.Revision, Rest,
        Out, OutProgression, Outcome), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("It is kept as a blueprint"), Outcome.Choice.Result == ELDBuildChoiceResult::StoredAsBlueprint
        && Out.HasBlueprint(FullShop.Shop.Slots[0].Definition));
    // The build-card item: one BuildCard offer queued, at most SHOP.SkillPointMaxPerMatch per match; no skill point.
    const uint8 Point = FLDBuildCommand::ShopSkillPointSlot;
    bGood &= Reason(*this, TEXT("Buying a build-card offer"), LDProgression::ApplyShopBuy(Content, Of, Rich, Point, Rich.Shop.Revision, Rest, Out,
        OutProgression, Outcome), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("It queues one build-card offer for its price and grants no skill point"), Out.BoughtBuildCards == 1
        && OutProgression.CardQueue.Num() == Rich.CardQueue.Num() + 1 && OutProgression.CardQueue.Last() == ELDCardOfferSource::BuildCard
        && OutProgression.CardOffersEarned == Rich.CardOffersEarned + 1 && LDProgression::SkillPoints(Content, Out) == 0
        && Out.Cards.Num() == Of.Cards.Num() && Outcome.Definition.IsNone() && Outcome.PointsPaid == Terms.SkillPointPrice
        && Unspent(Content, Out, OutProgression) == Points - Terms.SkillPointPrice && OutProgression.Shop.Revision == Rich.Shop.Revision + 1);
    FLDGrowthBuild Maxed = Of;
    Maxed.BoughtBuildCards = Terms.SkillPointMaxPerMatch;
    bGood &= Reason(*this, TEXT("Past the match's build-card offers"), LDProgression::ApplyShopBuy(Content, Maxed, Rich, Point, Rich.Shop.Revision,
        Rest, Out, OutProgression, Outcome), ELDGrowthReason::BuildCardLimit);
    bGood &= TestTrue(TEXT("A refused build-card purchase queues nothing"), OutProgression.CardQueue.Num() == Rich.CardQueue.Num());
    const FLDGrowthBuild Poor = Build(Content, ExpectedCardPrice - 1);
    bGood &= Reason(*this, TEXT("Short of the price"), LDProgression::ApplyShopBuy(Content, Poor, Rich, CardSlot, Rich.Shop.Revision, Rest, Out,
        OutProgression, Outcome), ELDGrowthReason::NotEnoughPoints);
    bGood &= TestEqual(TEXT("A refused purchase spends nothing"), Out.ShopSpentPoints, int64(0));
    bGood &= Reason(*this, TEXT("No shop before the first stock (the opening rest)"), LDProgression::ApplyShopBuy(Content, Of, FLDProgressionState(),
        CardSlot, 1, Rest, Out, OutProgression, Outcome), ELDGrowthReason::NoShop);
    bGood &= Reason(*this, TEXT("The shop on the field"), LDProgression::ApplyShopBuy(Content, Of, Rich, CardSlot, Rich.Shop.Revision,
        Context(EStage::Live), Out, OutProgression, Outcome), ELDGrowthReason::NotRestWindow);
    bGood &= Reason(*this, TEXT("The shop in a locked rest step"), LDProgression::ApplyShopBuy(Content, Of, Rich, CardSlot, Rich.Shop.Revision,
        Context(EStage::RestLocked), Out, OutProgression, Outcome), ELDGrowthReason::BuildLocked);
    bGood &= Reason(*this, TEXT("The shop while dead"), LDProgression::ApplyShopBuy(Content, Of, Rich, CardSlot, Rich.Shop.Revision,
        Context(EStage::Rest, ELDLifePhase::Dead), Out, OutProgression, Outcome), ELDGrowthReason::Dead);
    return bGood;
}

// A pending blueprint sells for GROWTH.BlueprintSellPoints unspent stat points whenever it could be learned: on the field, in
// combat, dead, in the locked return step and in the rest window; never one that is not pending, never after the match.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthBlueprintSellTest, "Lockdown.Rules.Growth.Blueprint.Sell",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthBlueprintSellTest::RunTest(const FString& Parameters)
{
    using namespace LDShopRulesTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FName Pending(TEXT("active_pants_down"));
    FLDGrowthBuild Of = Build(Content);
    Of.PendingBlueprints.Add(Pending);
    LDProgression::NormalizeBuild(Of);
    FLDProgressionState State;
    State.CumulativeXP = Content.Progression.XPThresholds[5];
    const int64 Before = Unspent(Content, Of, State);
    bool bGood = TestEqual(TEXT("A blueprint sells for 1 stat point"), Content.Parameters.BlueprintSellPoints, int64(1));
    for (const LDProgression::FBuildContext& Open : {Context(EStage::Live), Context(EStage::Live, ELDLifePhase::Dead),
        Context(EStage::Rest), Context(EStage::RestLocked), Context(EStage::Rest, ELDLifePhase::Dead)})
    {
        FLDGrowthBuild Out;
        int64 Paid = 0;
        bGood &= Reason(*this, TEXT("Selling a pending blueprint"), LDProgression::ApplySellBlueprint(Content, Of, Pending, Open, Out, Paid),
            ELDGrowthReason::None);
        bGood &= TestTrue(TEXT("The blueprint is gone and its point unspent"), !Out.HasBlueprint(Pending) && Paid == 1
            && Out.AwardedPoints == Of.AwardedPoints + 1 && Unspent(Content, Out, State) == Before + 1
            && LDProgression::ValidateBuild(Content, Out) == ELDGrowthReason::None);
    }
    FLDGrowthBuild Out;
    int64 Paid = 0;
    bGood &= Reason(*this, TEXT("Selling an active that is no pending blueprint"),
        LDProgression::ApplySellBlueprint(Content, Of, FName(TEXT("active_elbow")), Context(EStage::Live), Out, Paid), ELDGrowthReason::NoBlueprint);
    bGood &= TestTrue(TEXT("A refused sale pays nothing"), Paid == 0 && Out.AwardedPoints == Of.AwardedPoints && Out.HasBlueprint(Pending));
    bGood &= Reason(*this, TEXT("Selling after the match"),
        LDProgression::ApplySellBlueprint(Content, Of, Pending, Context(EStage::Closed), Out, Paid), ELDGrowthReason::PhaseClosed);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthShopRefreshTest, "Lockdown.Rules.Growth.Shop.Refresh",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthShopRefreshTest::RunTest(const FString& Parameters)
{
    using namespace LDShopRulesTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    const FLDDemoShopParameters& Terms = Content.Parameters.Shop;
    const FLDGrowthBuild Of = Build(Content);
    const LDProgression::FBuildContext Rest = Context(EStage::Rest);
    FLDProgressionState State;
    if (!Stocked(*this, Content, Of, State)) { return false; }
    FLDGrowthBuild Paying = Of;
    bool bGood = true;
    int32 Spent = 0;
    // Spec §3.13: free, then 1, 2 ... within one rest.
    for (int32 Refresh = 0; Refresh < 3; ++Refresh)
    {
        const int32 Price = Terms.RefreshPrice + Terms.RefreshStep * Refresh;
        bGood &= TestEqual(FString::Printf(TEXT("Refresh %d costs %d"), Refresh + 1, Price), LDProgression::ShopRefreshPrice(Content.Parameters, State.Shop),
            Price);
        FLDProgressionState Next;
        FLDGrowthBuild NextBuild;
        int32 Paid = 0;
        bGood &= Reason(*this, TEXT("A refresh"), LDProgression::ApplyShopRefresh(Content, Paying, State, State.Shop.Revision, Secret, Contender,
            Rest, NextBuild, Next, Paid), ELDGrowthReason::None);
        bGood &= TestTrue(TEXT("It pays its price and draws a new stock"), Paid == Price
            && NextBuild.ShopSpentPoints == Paying.ShopSpentPoints + Price && Next.Shop.Stocks == State.Shop.Stocks + 1
            && Next.Shop.Refreshes == Refresh + 1);
        Spent += Paid;
        State = Next;
        Paying = NextBuild;
    }
    bGood &= TestEqual(TEXT("Three refreshes cost 0 + 1 + 2"), Spent, 3 * Terms.RefreshPrice + 3 * Terms.RefreshStep);
    FLDProgressionState Stale;
    FLDGrowthBuild StaleBuild;
    int32 Paid = 0;
    bGood &= Reason(*this, TEXT("A refresh of an older shelf"), LDProgression::ApplyShopRefresh(Content, Paying, State, State.Shop.Revision - 1,
        Secret, Contender, Rest, StaleBuild, Stale, Paid), ELDGrowthReason::ShopStale);
    bGood &= Reason(*this, TEXT("A paid refresh without the stat points"), LDProgression::ApplyShopRefresh(Content, Build(Content, 0), State,
        State.Shop.Revision, Secret, Contender, Rest, StaleBuild, Stale, Paid), ELDGrowthReason::NotEnoughPoints);
    // The next rest start restocks and resets the price.
    bGood &= Reason(*this, TEXT("The next rest restocks"), LDProgression::StockShop(Content, Of, State, Secret, Contender, true), ELDGrowthReason::None);
    bGood &= TestEqual(TEXT("A new rest starts at the base refresh price"), LDProgression::ShopRefreshPrice(Content.Parameters, State.Shop),
        Terms.RefreshPrice);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthShopSkipPointsTest, "Lockdown.Rules.Growth.Shop.SkipPoints",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthShopSkipPointsTest::RunTest(const FString& Parameters)
{
    using namespace LDShopRulesTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    // Spec §6.4: skipping a card offer pays CARDS.SkipPoints, skipping a skill offer GROWTH.ActiveSkipPoints, as awarded points.
    const FLDGrowthBuild Of = Build(Content, 0);
    const LDProgression::FBuildContext Rest = Context(EStage::Rest);
    FLDProgressionState Cards;
    Cards.CumulativeXP = Content.Progression.XPThresholds[5];
    Cards.ActiveEarned = 1;
    Cards.ActiveConsumed = 1;
    Cards.Records.Add({1, FGuid(1, 1, 1, 1), NAME_None, 1});
    uint16 First = 0, Last = 0;
    LDProgression::QueueCardOffers(Cards, ELDCardOfferSource::LevelUp, 1, First, Last);
    bool bDrawn = false;
    LDProgression::RefreshCardOffer(Content, Of, Cards, Secret, Contender, bDrawn);
    FLDProgressionState Skipped;
    FLDGrowthBuild SkippedBuild;
    bool bGood = Reason(*this, TEXT("Skipping a card offer"), LDProgression::ApplySkipCards(Content, Of, Cards, Cards.CardOffer->OfferId, Rest,
        SkippedBuild, Skipped), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("It pays CARDS.SkipPoints (1) and resolves the offer"), SkippedBuild.AwardedPoints == 1
        && Unspent(Content, SkippedBuild, Skipped) == 1 && !Skipped.CardOffer.IsSet());
    FLDGrowthBuild Active;
    int64 Paid = 0;
    bGood &= Reason(*this, TEXT("Skipping a skill offer"), LDProgression::ApplySkipActiveOffer(Content, Of, Rest, Active, Paid),
        ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("It pays GROWTH.ActiveSkipPoints (1)"), Paid == 1 && Active.AwardedPoints == 1 && Unspent(Content, Active, Cards) == 1);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGrowthElementDropsTest, "Lockdown.Rules.Growth.ElementDrops",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGrowthElementDropsTest::RunTest(const FString& Parameters)
{
    using namespace LDShopRulesTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog->Get();
    FLDGrowthBuild Of = Build(Content);
    // A crafted ground host in slot 1 carries every element build card.
    const FName Ground = LDProgression::CraftedRow(Content, 1, ELDDemoTargetMode::GroundPoint);
    Of.Actives.Add({Ground, 1});
    LDProgression::NormalizeBuild(Of);
    bool bGood = TestTrue(TEXT("The fixture build is valid"), !Ground.IsNone()
        && LDProgression::ValidateBuild(Content, Of) == ELDGrowthReason::None);
    const auto FormOf = [&Content](FName Id)
    {
        const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return FName(*Row.Id) == Id; });
        return Card ? Card->Form : ELDCardForm::Count;
    };
    const auto TypeOf = [&Content](FName Id)
    {
        const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return FName(*Row.Id) == Id; });
        return Card ? Card->Type : ELDCardType::Count;
    };
    // Offers and shelves hold passive and build cards only; an element drop shows element build cards, the Boss five build cards.
    bool bOfferForms = true, bShelfForms = true, bElement = true, bBoss = true;
    const int32 Size = LDProgression::CardOfferSize(Content.Parameters, ELDCardOfferSource::ElementCard);
    for (uint32 Seed = 1; Seed <= 300; ++Seed)
    {
        TArray<FName> Offer, Element, Boss;
        LDProgression::DrawCardOffer(Content, Of, 3, LDProgression::ShopSeed(Secret, Contender, Seed), Offer);
        for (const FName& Card : Offer) { bOfferForms &= FormOf(Card) == ELDCardForm::Body || FormOf(Card) == ELDCardForm::Build; }
        TArray<FLDShopSlot> Shelf;
        LDProgression::DrawShop(Content, Of, LDProgression::ShopSeed(Secret, Contender, Seed), Shelf);
        for (const FLDShopSlot& Slot : Shelf)
        {
            bShelfForms &= Slot.Kind != ELDShopItemKind::Card || FormOf(Slot.Definition) == ELDCardForm::Body
                || FormOf(Slot.Definition) == ELDCardForm::Build;
        }
        bElement &= LDProgression::DrawCardOfferForSource(Content, Of, ELDCardOfferSource::ElementCard, Seed, Element) == ELDGrowthReason::None
            && Element.Num() == Size && Algo::AllOf(Element, [&](FName Id) { return FormOf(Id) == ELDCardForm::Build && TypeOf(Id) == ELDCardType::Element; });
        bBoss &= LDProgression::DrawCardOfferForSource(Content, Of, ELDCardOfferSource::BossBuildCard, Seed, Boss) == ELDGrowthReason::None
            && Boss.Num() == 5 && TSet<FName>(Boss).Num() == 5 && Algo::AllOf(Boss, [&](FName Id) { return FormOf(Id) == ELDCardForm::Build; });
    }
    bGood &= TestTrue(TEXT("Card offers hold passive and build cards only"), bOfferForms);
    bGood &= TestTrue(TEXT("Shelves sell passive and build cards only"), bShelfForms);
    bGood &= TestTrue(TEXT("An element drop offers element build cards"), bElement);
    bGood &= TestTrue(TEXT("The Boss offers five distinct build cards"), bBoss);
    // A chance of 0 never drops; 10000 always does; the same seed decides the same way.
    bGood &= TestFalse(TEXT("A zero chance drops nothing"), LDProgression::ElementDropHits(7, 0));
    bGood &= TestTrue(TEXT("A certain chance drops"), LDProgression::ElementDropHits(7, 10000));
    // Approved rates: the level, camp tier, Boss and event chances (MEDAL.*Chance).
    const FLDDemoMedalParameters& M = Content.Parameters.Medal;
    bGood &= TestEqual(TEXT("Element drop chances"), FString::Printf(TEXT("%lld/%lld/%lld/%lld/%lld/%lld/%lld"), M.LevelChanceBp, M.CampLowChanceBp,
        M.CampHighChanceBp, M.CampEliteChanceBp, M.CampAncientChanceBp, M.BossChanceBp, M.EventChanceBp),
        FString(TEXT("800/0/200/800/2000/10000/2500")));
    bGood &= TestEqual(TEXT("Camp tiers map to their chance"), LDProgression::CampElementDropChanceBp(M, ELDDemoCampTier::Ancient),
        M.CampAncientChanceBp);
    // With a card offer every three levels (L3, L6), levels 2, 4 and 5 of 1 -> 6 roll for an element drop.
    bGood &= TestTrue(TEXT("Non-offer levels roll for an element drop"),
        LDProgression::ElementDropLevels(Content.Parameters.Cards, 1, 6) == TArray<int32>({2, 4, 5}));
    // Over many seeds, roughly the chance hits.
    int32 Hits = 0;
    for (uint32 Seed = 1; Seed <= 2000; ++Seed) { Hits += LDProgression::ElementDropHits(LDProgression::ElementDropSeed(Secret, Contender, Seed), 1500) ? 1 : 0; }
    bGood &= TestTrue(FString::Printf(TEXT("About 15%% of 2000 rolls hit (%d)"), Hits), Hits > 220 && Hits < 380);
    // The retired medal slot (0xFD) is no shop item.
    FLDProgressionState Rich;
    if (!Stocked(*this, Content, Of, Rich)) { return false; }
    FLDGrowthBuild Out;
    FLDProgressionState OutProgression;
    LDProgression::FShopOutcome Outcome;
    bGood &= Reason(*this, TEXT("The retired medal slot"), LDProgression::ApplyShopBuy(Content, Of, Rich, 0xFD, Rich.Shop.Revision,
        Context(EStage::Rest), Out, OutProgression, Outcome), ELDGrowthReason::InvalidRequest);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCombatChainKeyTest, "Lockdown.Rules.Combat.Chain.Key",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCombatChainKeyTest::RunTest(const FString& Parameters)
{
    // Spec §6.5: each kind once, in the order it first appeared; three kinds count.
    const FName Encore(TEXT("card_encore")), Overload = LDChain::ReactionStep(TEXT("Overload")), Kill = LDChain::KillStep();
    TArray<FName> Key;
    LDChain::Key({Encore, Overload, Encore, Kill, Overload}, Key);
    bool bGood = TestTrue(TEXT("The key keeps first appearances"), Key == TArray<FName>({Encore, Overload, Kill}));
    bGood &= TestEqual(TEXT("The log key"), LDChain::Text(Key, TEXT(">")), FString(TEXT("card_encore>reaction_overload>kill")));
    bGood &= TestTrue(TEXT("Three kinds count; two do not"), LDChain::Counts(Key, 3) && !LDChain::Counts({Encore, Kill}, 3));
    bGood &= TestEqual(TEXT("A ground step"), LDChain::GroundStep(TEXT("Ice")), FName(TEXT("ground_ice")));
    TArray<int32> Longest;
    for (const int32 Steps : {3, 7, 4, 9, 5, 6, 2})
    {
        LDChain::KeepLongest(Longest, Steps, 5);
    }
    bGood &= TestTrue(TEXT("Only the five longest stay, longest first"), Longest == TArray<int32>({9, 7, 6, 5, 4}));
    bGood &= TestFalse(TEXT("A shorter chain does not enter a full list"), LDChain::KeepLongest(Longest, 3, 5));
    return bGood;
}

#endif
