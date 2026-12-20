#include "Development/LDProgressionRules.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "Algo/Compare.h"
#include "Combat/LDChainRules.h"
#include "Combat/LDSkillCraft.h"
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

// A level-6 build with Q's default delivery and Unspent of its earned stat points left (the rest allocated to the first stat).
FLDGrowthBuild Build(const FLDDemoContentDefinitions& Content, int64 Unspent = 18)
{
    FLDGrowthBuild Out = LDProgression::StartBuild(Content);
    Out.Level = 6;
    // A build after R2: Q, W and E are open.
    Out.SlotCount = 3;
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
    TSet<FName> Cards;
    for (const FLDShopSlot& Slot : Slots)
    {
        Cards.Add(Slot.Definition);
    }
    bool bGood = TestTrue(TEXT("Spec §3.13: card slots only, all distinct and unsold"),
        Slots.Num() == Shop.CardSlots && Cards.Num() == Shop.CardSlots
        && !Slots.ContainsByPredicate([](const FLDShopSlot& Slot) { return Slot.bSold || Slot.Kind != ELDShopItemKind::Card; }));
    bGood &= TestTrue(TEXT("The stock is a stocked revision with no refresh yet"),
        Progression.Shop.bStocked && Progression.Shop.Revision == 1 && Progression.Shop.Refreshes == 0 && Progression.Shop.Stocks == 1);
    FLDProgressionState Again;
    Stocked(*this, Content, Of, Again);
    bGood &= TestTrue(TEXT("The same seed draws the same shelf"), Algo::Compare(Again.Shop.Slots, Slots,
        [](const FLDShopSlot& A, const FLDShopSlot& B) { return A.Kind == B.Kind && A.Definition == B.Definition; }));
    bGood &= TestEqual(TEXT("Prices: card, build-card offer"), FString::Printf(TEXT("%d/%d"),
        LDProgression::ShopPrice(Content.Parameters, ELDShopItemKind::Card, Progression.Shop),
        LDProgression::ShopBuildCardPrice(Content.Parameters, Progression.Shop)), FString::Printf(TEXT("%d/%d"), 5, 5));
    // The vocabulary weighting favours cards sharing the build's keys in the weighted slots (statistically over many seeds).
    int32 Weighted = 0, Plain = 0;
    const uint32 Vocab = LDProgression::BuildVocab(Content, Of);
    for (uint32 Seed = 1; Seed <= 200; ++Seed)
    {
        TArray<FLDShopSlot> Draw;
        LDProgression::DrawShop(Content, Of, LDProgression::ShopSeed(Secret, Contender, Seed), Draw);
        for (int32 Index = 0; Index < Draw.Num(); ++Index)
        {
            const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Row)
            { return FName(*Row.Id) == Draw[Index].Definition; });
            const bool bShares = Card && (Card->VocabMask & Vocab) != 0;
            (Index < Shop.VocabCardSlots ? Weighted : Plain) += bShares ? 1 : 0;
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
    const uint8 CardSlot = 0;
    const int64 ExpectedCardPrice = LDProgression::ShopSlotPrice(Content, Rich.Shop.Slots[CardSlot], Rich.Shop);
    bool bGood = Reason(*this, TEXT("Buying a card"), LDProgression::ApplyShopBuy(Content, Of, Rich, CardSlot, Rich.Shop.Revision, Rest, Out,
        OutProgression, Outcome), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("The card joins the library for its rarity price and the slot is sold"),
        Outcome.Kind == ELDShopItemKind::Card && Out.Cards.Num() == 1 && !Out.Cards[0].IsInstalled() && Out.Cards[0].Id == Rich.Shop.Slots[CardSlot].Definition
        && ExpectedCardPrice >= 3 && ExpectedCardPrice <= Content.Parameters.Shop.CardPrice
        && Unspent(Content, Out, OutProgression) == Points - ExpectedCardPrice && Out.ShopSpentPoints == ExpectedCardPrice
        && OutProgression.Shop.Slots[CardSlot].bSold && OutProgression.Shop.Revision == Rich.Shop.Revision + 1 && Outcome.PointsPaid == ExpectedCardPrice);
    {
        // Spec §3.13 undo: the purchase the commit recorded reverts once, in the same life and stock, in the shop's own window.
        FLDGrowthBuild Recorded = Out;
        Recorded.Undo.Kind = ELDBuildCommandKind::ShopBuy;
        Recorded.Undo.Life = 1;
        Recorded.Undo.ShopStocks = OutProgression.Shop.Stocks;
        Recorded.Undo.Points = Outcome.PointsPaid;
        Recorded.Undo.BoughtSerial = Outcome.CardSerial;
        Recorded.Undo.ShopSlot = CardSlot;
        Recorded.Undo.ShopRevision = OutProgression.Shop.Revision;
        FLDGrowthBuild Reverted;
        FLDProgressionState RevertedProgression;
        bGood &= Reason(*this, TEXT("Undoing the purchase"), LDProgression::ApplyUndo(Content, Recorded, OutProgression, 1, Rest, Reverted,
            RevertedProgression), ELDGrowthReason::None);
        bGood &= TestTrue(TEXT("The card leaves, its price returns and its slot is for sale again"), Reverted.Cards.IsEmpty()
            && Reverted.ShopSpentPoints == 0 && Unspent(Content, Reverted, RevertedProgression) == Points
            && !RevertedProgression.Shop.Slots[CardSlot].bSold && RevertedProgression.Shop.Revision == OutProgression.Shop.Revision + 1
            && Reverted.Undo.Kind == ELDBuildCommandKind::None);
        FLDGrowthBuild Again;
        FLDProgressionState AgainProgression;
        bGood &= Reason(*this, TEXT("One step only"), LDProgression::ApplyUndo(Content, Reverted, RevertedProgression, 1, Rest, Again,
            AgainProgression), ELDGrowthReason::NothingToUndo);
        bGood &= Reason(*this, TEXT("Not in another life"), LDProgression::ApplyUndo(Content, Recorded, OutProgression, 2, Rest, Again,
            AgainProgression), ELDGrowthReason::NothingToUndo);
        bGood &= Reason(*this, TEXT("Not once the rest's shop window closed"), LDProgression::ApplyUndo(Content, Recorded, OutProgression, 1,
            Context(EStage::Live), Again, AgainProgression), ELDGrowthReason::NotRestWindow);
        FLDProgressionState Restocked = OutProgression;
        ++Restocked.Shop.Stocks;
        bGood &= Reason(*this, TEXT("Not after a restock"), LDProgression::ApplyUndo(Content, Recorded, Restocked, 1, Rest, Again,
            AgainProgression), ELDGrowthReason::NothingToUndo);
    }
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
    // The build-card item: one BuildCard offer queued, at most SHOP.SkillPointMaxPerMatch per match.
    const uint8 Point = FLDBuildCommand::ShopSkillPointSlot;
    bGood &= Reason(*this, TEXT("Buying a build-card offer"), LDProgression::ApplyShopBuy(Content, Of, Rich, Point, Rich.Shop.Revision, Rest, Out,
        OutProgression, Outcome), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("It queues one build-card offer for its price"), Out.BoughtBuildCards == 1
        && OutProgression.CardQueue.Num() == Rich.CardQueue.Num() + 1 && OutProgression.CardQueue.Last() == ELDCardOfferSource::BuildCard
        && OutProgression.CardOffersEarned == Rich.CardOffersEarned + 1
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
    const uint64 PreviousRevision = State.Shop.Revision;
    Paying.BoughtBuildCards = Terms.SkillPointMaxPerMatch;
    bGood &= Reason(*this,TEXT("Final entry opens a new shopping round"),LDProgression::StockShop(Content,Paying,State,Secret,Contender,true),ELDGrowthReason::None);
    LDProgression::FShopOutcome Purchase;
    const auto Final = Context(EStage::FinalField,ELDLifePhase::Dead);
    bGood &= Reason(*this,TEXT("A late R3 order cannot buy the new shelf"),LDProgression::ApplyShopBuy(Content,Paying,State,0,PreviousRevision,
        Final,StaleBuild,Stale,Purchase),ELDGrowthReason::ShopStale);
    bGood &= Reason(*this,TEXT("Final does not restore the match-wide pack allowance"),LDProgression::ApplyShopBuy(Content,Paying,State,
        FLDBuildCommand::ShopSkillPointSlot,State.Shop.Revision,Final,StaleBuild,Stale,Purchase),ELDGrowthReason::BuildCardLimit);
    bGood &= Reason(*this,TEXT("A dead finalist can actually buy a shelf card"),LDProgression::ApplyShopBuy(Content,Paying,State,0,State.Shop.Revision,
        Final,StaleBuild,Stale,Purchase),ELDGrowthReason::None);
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
    // Spec §6.4: skipping a card offer pays CARDS.SkipPoints as awarded points.
    const FLDGrowthBuild Of = Build(Content, 0);
    const LDProgression::FBuildContext Rest = Context(EStage::Rest);
    FLDProgressionState Cards;
    Cards.CumulativeXP = Content.Progression.XPThresholds[5];
    uint16 First = 0, Last = 0;
    LDProgression::QueueCardOffers(Cards, ELDCardOfferSource::LevelUp, 1, First, Last);
    bool bDrawn = false;
    LDProgression::RefreshCardOffer(Content, Of, Cards, Secret, Contender, bDrawn);
    FLDProgressionState Skipped;
    FLDGrowthBuild SkippedBuild;
    bool bGood = Reason(*this, TEXT("Skipping a card offer"), LDProgression::ApplySkipCards(Content, Of, Cards, Cards.CardOffer->OfferId, Rest,
        SkippedBuild, Skipped), ELDGrowthReason::None);
    bGood &= TestTrue(TEXT("It pays CARDS.SkipPoints (2) and resolves the offer"), SkippedBuild.AwardedPoints == 2
        && Unspent(Content, SkippedBuild, Skipped) == 2 && !Skipped.CardOffer.IsSet());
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
    // Offers and shelves hold passive and build cards only; an element drop leads with an element build card and a rest's
    // mechanism offer with a mechanism build card, the rest of either any build card; the Boss shows five build cards.
    // Phase 4 P4-A: a mechanism also moves its caster (dash, leap, backstep) or guards and rebounds (架招, 反弹).
    bool bOfferForms = true, bShelfForms = true, bElement = true, bBoss = true, bMechanism = true, bRest = true;
    constexpr uint32 Mechanics = (1u << uint8(ELDSkillClause::Displace)) | (1u << uint8(ELDSkillClause::Creation))
        | (1u << uint8(ELDSkillClause::Element)) | (1u << uint8(ELDSkillClause::SelfGain)) | (1u << uint8(ELDSkillClause::SelfMove));
    const auto IsMechanism = [&Content, &Mechanics](FName Id)
    {
        const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([Id](const FLDDemoCardDefinition& Row) { return FName(*Row.Id) == Id; });
        const bool bGuards = Card && Card->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
        {
            const ELDDemoEffectOp Op = Effect.GetOp();
            return Op == ELDDemoEffectOp::GuardRebound || Op == ELDDemoEffectOp::ReflectStance || Op == ELDDemoEffectOp::ControlGuard
                || Op == ELDDemoEffectOp::PushRebound;
        });
        return Card && Card->Form == ELDCardForm::Build
            && ((LDSkillCraft::Clauses(ELDDemoTargetMode::Self, Card->Effects) & Mechanics) != 0 || bGuards);
    };
    const int32 Size = LDProgression::CardOfferSize(Content.Parameters, ELDCardOfferSource::ElementCard);
    for (uint32 Seed = 1; Seed <= 300; ++Seed)
    {
        TArray<FName> Offer, Element, Boss, Mechanism, Rest;
        LDProgression::DrawCardOffer(Content, Of, 3, LDProgression::ShopSeed(Secret, Contender, Seed), 0, Offer);
        for (const FName& Card : Offer) { bOfferForms &= FormOf(Card) == ELDCardForm::Body || FormOf(Card) == ELDCardForm::Build; }
        TArray<FLDShopSlot> Shelf;
        LDProgression::DrawShop(Content, Of, LDProgression::ShopSeed(Secret, Contender, Seed), Shelf);
        for (const FLDShopSlot& Slot : Shelf)
        {
            bShelfForms &= Slot.Kind != ELDShopItemKind::Card || FormOf(Slot.Definition) == ELDCardForm::Body
                || FormOf(Slot.Definition) == ELDCardForm::Build;
        }
        bElement &= LDProgression::DrawCardOfferForSource(Content, Of, ELDCardOfferSource::ElementCard, Seed, 0, Element) == ELDGrowthReason::None
            && Element.Num() == Size && TSet<FName>(Element).Num() == Size && TypeOf(Element[0]) == ELDCardType::Element
            && Algo::AllOf(Element, [&](FName Id) { return FormOf(Id) == ELDCardForm::Build; });
        bBoss &= LDProgression::DrawCardOfferForSource(Content, Of, ELDCardOfferSource::BossBuildCard, Seed, 0, Boss) == ELDGrowthReason::None
            && Boss.Num() == 5 && TSet<FName>(Boss).Num() == 5 && Algo::AllOf(Boss, [&](FName Id) { return FormOf(Id) == ELDCardForm::Build; });
        bMechanism &= LDProgression::DrawCardOfferForSource(Content, Of, ELDCardOfferSource::RestMechanism, Seed, 0, Mechanism) == ELDGrowthReason::None
            && Mechanism.Num() == Size && TSet<FName>(Mechanism).Num() == Size && IsMechanism(Mechanism[0])
            && Algo::AllOf(Mechanism, [&](FName Id) { return FormOf(Id) == ELDCardForm::Build; });
        bRest &= LDProgression::DrawCardOfferForSource(Content, Of, ELDCardOfferSource::Rest, Seed, 0, Rest) == ELDGrowthReason::None
            && Rest.Num() == Size && Algo::AllOf(Rest, [&](FName Id) { return FormOf(Id) == ELDCardForm::Build; });
    }
    bGood &= TestTrue(TEXT("Card offers hold passive and build cards only"), bOfferForms);
    bGood &= TestTrue(TEXT("Shelves sell passive and build cards only"), bShelfForms);
    bGood &= TestTrue(TEXT("An element drop offers an element build card first, then other build cards"), bElement);
    bGood &= TestTrue(TEXT("The Boss offers five distinct build cards"), bBoss);
    bGood &= TestTrue(TEXT("A rest's mechanism offer leads with a build card that displaces, creates, adds an element, gains, moves its caster or guards"), bMechanism);
    // Phase 4 P4-A: the caster's own moves and the tactical guards and rebounds join the mechanism pool; a pure modifier stays out.
    for (const TPair<const TCHAR*, bool>& Row : TArray<TPair<const TCHAR*, bool>>{{TEXT("build_bolt"), true}, {TEXT("build_leap"), true},
        {TEXT("build_recoil"), true}, {TEXT("build_vanish"), true}, {TEXT("build_hit_back"), true}, {TEXT("build_shake"), true},
        {TEXT("build_bouncy"), true}, {TEXT("build_guard"), true}, {TEXT("build_gravity"), true}, {TEXT("build_leash"), true},
        {TEXT("build_all_in"), false}, {TEXT("build_charge"), false}, {TEXT("card_live_wire"), false}})
    {
        const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([&Row](const FLDDemoCardDefinition& Def) { return Def.Id == Row.Key; });
        bGood &= TestTrue(FString::Printf(TEXT("%s %s a mechanism build card"), Row.Key, Row.Value ? TEXT("is") : TEXT("is not")),
            Card && LDProgression::IsMechanismBuild(*Card) == Row.Value && IsMechanism(FName(Row.Key)) == Row.Value);
    }
    bGood &= TestTrue(TEXT("A rest's build offer shows build cards"), bRest);
    // A chance of 0 never drops; 10000 always does; the same seed decides the same way.
    bGood &= TestFalse(TEXT("A zero chance drops nothing"), LDProgression::ElementDropHits(7, 0));
    bGood &= TestTrue(TEXT("A certain chance drops"), LDProgression::ElementDropHits(7, 10000));
    // Approved rates: only level-ups and kills drop element offers (ELEMENT.*DropChance).
    const FLDDemoElementDropParameters& M = Content.Parameters.ElementDrop;
    bGood &= TestEqual(TEXT("Element drop chances"), FString::Printf(TEXT("%lld/%lld"), M.LevelChanceBp, M.KillChanceBp),
        FString(TEXT("1500/1500")));
    // With a card offer every two levels (L2, L4, L6), levels 3 and 5 of 1 -> 6 roll for an element drop.
    bGood &= TestTrue(TEXT("Non-offer levels roll for an element drop"),
        LDProgression::ElementDropLevels(Content.Parameters.Cards, 1, 6) == TArray<int32>({3, 5}));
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
