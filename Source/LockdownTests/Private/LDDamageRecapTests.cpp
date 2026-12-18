#include "Combat/LDDamageRecap.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/LDCombatControlRules.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "Misc/AutomationTest.h"
#include "UI/LDHUDModel.h"
#include "UI/LDRecapChain.h"
#include "UI/LDResultReport.h"
#include "UI/LDTerms.h"
#include "UI/LDUIIcons.h"
#include "Vision/LDViewTypes.h"

// Named scope keeps these fixtures unique inside unity translation units.
namespace LDDamageRecapTests
{
const FGuid Killer(0xD4, 0, 0, 0x10), Helper(0xD4, 0, 0, 0x20), Third(0xD4, 0, 0, 0x30), Fourth(0xD4, 0, 0, 0x40), Fifth(0xD4, 0, 0, 0x50);

FLDCombatSourceRef Source(ELDCombatSourceKind Kind, const TCHAR* Id = nullptr)
{
    FLDCombatSourceRef Ref;
    Ref.Kind = Kind;
    if (Id) { Ref.DefinitionId = FName(Id); }
    return Ref;
}

FLDDamageLine Line(const FGuid& Contender, const FLDCombatSourceRef& Ref, int64 DamageP2, const TCHAR* Monster = nullptr)
{
    FLDDamageLine Out;
    Out.Contender = Contender;
    if (Monster) { Out.MonsterId = FName(Monster); }
    Out.Source = Ref;
    Out.DamageP2 = DamageP2;
    return Out;
}

// The death recap sums what one life took inside the assist window (inclusive at its edge), per attacker and source:
// attackers by their total, each attacker's sources by amount, ties in a fixed order. Older samples are dropped.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapWindowTest, "Lockdown.Rules.DamageRecap.Window",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapWindowTest::RunTest(const FString& Parameters)
{
    const FLDCombatSourceRef Basic = Source(ELDCombatSourceKind::Basic);
    const FLDCombatSourceRef Bolt = Source(ELDCombatSourceKind::Learned, TEXT("ability_bolt"));
    const FLDCombatSourceRef Thorns = Source(ELDCombatSourceKind::Card, TEXT("card_hang_on"));
    TArray<FLDDamageSample> Log;
    TestFalse(TEXT("A hit without positive damage is not a sample"), LDDamageRecap::Record(Log, Line(Killer, Basic, 0), 1000, 15000));
    TestFalse(TEXT("No window, no sample"), LDDamageRecap::Record(Log, Line(Killer, Basic, 500), 1000, 0));
    TestTrue(TEXT("A positive hit is recorded"), LDDamageRecap::Record(Log, Line(Helper, Basic, 4000), 1000, 15000));
    LDDamageRecap::Record(Log, Line(Helper, Bolt, 9000), 9000, 15000);
    LDDamageRecap::Record(Log, Line(Killer, Bolt, 3000), 9000, 15000);
    LDDamageRecap::Record(Log, Line(FGuid(), Basic, 2500, TEXT("monster_low")), 12000, 15000);
    LDDamageRecap::Record(Log, Line(Killer, Basic, 1000), 16000, 15000);
    TestEqual(TEXT("A sample exactly at the window edge is kept"), Log.Num(), 5);
    LDDamageRecap::Record(Log, Line(Killer, Basic, 2000), 16001, 15000);
    TestTrue(TEXT("A sample one millisecond past the window is dropped"), Log.Num() == 5 && Log[0].AtMs == 9000);
    LDDamageRecap::Record(Log, Line(Killer, Thorns, 2000), 20000, 15000);

    TArray<FLDDamageLine> Out;
    LDDamageRecap::Summarize(Log, 24000, 15000, Out);
    // Helper 9000 (bolt); Killer 3000 bolt + 3000 basic + 2000 thorns = 8000; monster 2500.
    TestEqual(TEXT("One line per attacker and source"), Out.Num(), 5);
    TestTrue(TEXT("The attacker with the largest total comes first"), Out.Num() == 5 && Out[0].Contender == Helper && Out[0].DamageP2 == 9000);
    TestTrue(TEXT("Equal sources of one attacker keep the source order (basic before learned)"),
        Out.Num() == 5 && Out[1].Contender == Killer && Out[1].Source == Basic && Out[1].DamageP2 == 3000
        && Out[2].Contender == Killer && Out[2].Source == Bolt && Out[2].DamageP2 == 3000
        && Out[3].Contender == Killer && Out[3].Source == Thorns && Out[3].DamageP2 == 2000);
    TestTrue(TEXT("A camp attacker is its own group"), Out.Num() == 5 && !Out[4].Contender.IsValid()
        && Out[4].MonsterId == FName(TEXT("monster_low")) && Out[4].DamageP2 == 2500);
    LDDamageRecap::Summarize(Log, 24001, 15000, Out);
    TestTrue(TEXT("The window is counted back from the fatal hit"), Out.Num() == 3 && Out[0].Contender == Killer && Out[0].Source == Basic && Out[0].DamageP2 == 3000);
    LDDamageRecap::Summarize(Log, 10000, 15000, Out);
    TestTrue(TEXT("Hits after the death never count"), Out.Num() == 2 && Out[0].Contender == Helper && Out[1].Contender == Killer);
    LDDamageRecap::Summarize(Log, 24000, 0, Out);
    TestTrue(TEXT("No window, no recap"), Out.IsEmpty());

    TArray<FLDDamageLine> Totals;
    TestFalse(TEXT("A total ignores a non-positive amount"), LDDamageRecap::AddTotal(Totals, Basic, 0));
    LDDamageRecap::AddTotal(Totals, Basic, 1500);
    LDDamageRecap::AddTotal(Totals, Bolt, 4000);
    LDDamageRecap::AddTotal(Totals, Basic, 2500);
    LDDamageRecap::AddTotal(Totals, Thorns, 4000);
    LDDamageRecap::SortTotals(Totals);
    TestTrue(TEXT("Totals add up per source and sort largest first, ties by source"), Totals.Num() == 3
        && Totals[0].Source == Basic && Totals[0].DamageP2 == 4000 && Totals[1].Source == Bolt && Totals[2].Source == Thorns);

    FString Error;
    TestTrue(TEXT("A summarized recap is a valid list"), LDDamageRecap::ValidateLines(Totals, Error));
    TArray<FLDDamageLine> Bad = Totals;
    Bad.Add(Totals[0]);
    TestFalse(TEXT("A repeated attacker and source is refused"), LDDamageRecap::ValidateLines(Bad, Error));
    Bad = Totals;
    Bad[1].DamageP2 = 0;
    TestFalse(TEXT("A line without a positive amount is refused"), LDDamageRecap::ValidateLines(Bad, Error));
    Bad.Reset();
    for (int32 Index = 0; Index <= LDDamageRecap::MaxLines; ++Index) { Bad.Add(Line(FGuid(0xD5, 0, 0, uint32(Index + 1)), Basic, 100)); }
    TestFalse(TEXT("A list above the transport bound is refused"), LDDamageRecap::ValidateLines(Bad, Error));
    return true;
}

FLDDamageLine Chain(const FGuid& Contender, const FLDCombatSourceRef& Ref, int64 DamageP2, const FGuid& Setter, uint8 Consumed, uint8 Reaction)
{
    FLDDamageLine Out = Line(Contender, Ref, DamageP2);
    Out.Setter = Setter;
    Out.Consumed = Consumed;
    Out.Reaction = Reaction;
    return Out;
}

// Reaction damage keeps its rule chain (who set the consumed element, which element, which reaction) as its own line.
// Receivers refuse a malformed chain or reaction prompt.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapChainTest, "Lockdown.Rules.DamageRecap.Chain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapChainTest::RunTest(const FString& Parameters)
{
    const FLDCombatSourceRef Zap = Source(ELDCombatSourceKind::Learned, TEXT("zap"));
    TArray<FLDDamageSample> Log;
    LDDamageRecap::Record(Log, Line(Killer, Zap, 2000), 1000, 30000);
    LDDamageRecap::Record(Log, Chain(Killer, Zap, 5000, Helper, 2, 2), 1000, 30000);
    LDDamageRecap::Record(Log, Chain(Killer, Zap, 1000, Helper, 2, 2), 8000, 30000);
    LDDamageRecap::Record(Log, Chain(Killer, Zap, 500, Third, 2, 2), 9000, 30000);
    TArray<FLDDamageLine> Out;
    LDDamageRecap::Summarize(Log, 10000, 30000, Out);
    TestEqual(TEXT("One line per source and rule chain"), Out.Num(), 3);
    TestTrue(TEXT("Reaction damage with one setter adds up"), Out.Num() == 3
        && Out[0].Setter == Helper && Out[0].Consumed == 2 && Out[0].Reaction == 2 && Out[0].DamageP2 == 6000);
    TestTrue(TEXT("Plain damage of the same source is its own line"), Out.Num() == 3 && !Out[1].Setter.IsValid() && Out[1].Reaction == 0
        && Out[1].DamageP2 == 2000);
    TestTrue(TEXT("Another setter is another line"), Out.Num() == 3 && Out[2].Setter == Third && Out[2].DamageP2 == 500);

    FString Error;
    TestTrue(TEXT("A summarized chain is a valid list"), LDDamageRecap::ValidateLines(Out, Error));
    TArray<FLDDamageLine> Bad = Out;
    Bad[0].Reaction = 0;
    TestFalse(TEXT("A consumed element without a reaction is refused"), LDDamageRecap::ValidateLines(Bad, Error));
    Bad = Out;
    Bad[1].Setter = Helper;
    TestFalse(TEXT("A setter on plain damage is refused"), LDDamageRecap::ValidateLines(Bad, Error));
    Bad = Out;
    Bad[0].Reaction = 16;
    TestFalse(TEXT("An unknown reaction is refused"), LDDamageRecap::ValidateLines(Bad, Error));
    TArray<FLDDamageLine> Splash = {Chain(Killer, Zap, 700, FGuid(), 0, 3)};
    TestTrue(TEXT("An Overload splash (a reaction that consumed nothing on this body) is a valid line"), LDDamageRecap::ValidateLines(Splash, Error));
    Splash[0].Setter = Helper;
    TestFalse(TEXT("A setter without a consumed element is refused"), LDDamageRecap::ValidateLines(Splash, Error));

    FLDReactionAssistView Assist;
    Assist.Match = 3;
    Assist.Life = 1;
    Assist.Trigger = Killer;
    Assist.Consumed = 2;
    Assist.Reaction = 2;
    Assist.AtMs = 5000;
    TestTrue(TEXT("A complete assist prompt is accepted"), LDDamageRecap::ValidateReactionAssist(Assist, Error));
    FLDReactionAssistView NoTrigger = Assist;
    NoTrigger.Trigger.Invalidate();
    TestTrue(TEXT("An assist prompt with an unseen (unnamed) trigger is accepted"), LDDamageRecap::ValidateReactionAssist(NoTrigger, Error));
    FLDReactionAssistView NoLife = Assist;
    NoLife.Life = 0;
    TestFalse(TEXT("An assist prompt without the setter's life is refused"), LDDamageRecap::ValidateReactionAssist(NoLife, Error));
    FLDReactionAssistView NoElement = Assist;
    NoElement.Consumed = 0;
    TestFalse(TEXT("An assist prompt without an element is refused"), LDDamageRecap::ValidateReactionAssist(NoElement, Error));
    FLDReactionAssistView NoMatch = Assist;
    NoMatch.Match = 0;
    TestFalse(TEXT("An assist prompt without a match is refused"), LDDamageRecap::ValidateReactionAssist(NoMatch, Error));
    return true;
}

// The death banner names the rule chain of reaction damage, as text and as icon chain nodes (who triggered → what it
// consumed → what it produced), and tags the killer and the credited assisters. The setter of a reaction hears it once as
// an event feed line and a prompt; stale or other-match prompts are skipped.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapChainDisplayTest, "Lockdown.Rules.DamageRecap.ChainDisplay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapChainDisplayTest::RunTest(const FString& Parameters)
{
    const FLDCombatSourceRef Zap = Source(ELDCombatSourceKind::Learned, TEXT("zap"));
    const FLDCombatSourceRef Basic = Source(ELDCombatSourceKind::Basic);
    FLDLobbyView Lobby;
    const auto Member = [&Lobby](const FGuid& Id, const TCHAR* Name)
    {
        FLDLobbyMember& Row = Lobby.Members.AddDefaulted_GetRef();
        Row.ContenderId = Id;
        Row.Name = Name;
    };
    const FGuid Self(0xD4, 0, 0, 0x99);
    Member(Self, TEXT("我"));
    Member(Killer, TEXT("老王"));
    Member(Helper, TEXT("阿强"));
    Member(Third, TEXT("小李"));
    FLDOwnerState Own;
    Own.Match = 3;
    Own.Life = 2;
    Own.ContenderId = Self;
    Own.LifePhase = ELDLifePhase::Dead;
    FLDDeathRecapView Recap;
    Recap.Match = 3;
    Recap.Life = 2;
    Recap.WindowMs = 15000;
    Recap.Killer = Killer;
    Recap.Assisters = {Helper};
    FLDDamageLine Fatal = Chain(Killer, Zap, 30000, Helper, 2, 2);
    FLDDamageLine Own2 = Chain(Killer, Basic, 10000, Self, 3, 3);
    FLDDamageLine Help = Line(Helper, Basic, 20000);
    FLDDamageLine Other = Line(Third, Basic, 8000);
    Recap.Lines = {Fatal, Own2, Help, Other};
    const LDHUD::FDamageListView View = LDHUD::DeathRecap(Recap, Own, Lobby, nullptr);
    TestTrue(TEXT("The recap covers the assist window"), View.bAvailable && View.Heading == TEXT("近 15 秒　承受 680") && View.Rows.Num() == 3);
    TestTrue(TEXT("Reaction damage names its chain: someone else's setup, your own setup; the killer row is tagged"), View.Rows.Num() == 3
        && View.Rows[0] == FString::Printf(TEXT("老王 400 · zap → 阿强的wet → %s 300 · %s → 你的electrified → %s 100 · 击杀"),
            LDTerms::ReactionConduct, LDTerms::BasicAttack, LDTerms::ReactionOverload));
    TestTrue(TEXT("A credited assister is tagged"), View.Rows.Num() == 3
        && View.Rows[1] == FString::Printf(TEXT("阿强 200 · %s 200 · %s"), LDTerms::BasicAttack, LDTerms::Assist));
    TestTrue(TEXT("An attacker neither killer nor assister has no tag"), View.Rows.Num() == 3
        && View.Rows[2] == FString::Printf(TEXT("小李 80 · %s 80"), LDTerms::BasicAttack));

    using LDHUD::ERecapNode;
    using LDHUD::ERecapLink;
    const auto Is = [](const LDHUD::FRecapNode& Node, ERecapNode Kind, ERecapLink Link, const FString& Text)
    { return Node.Kind == Kind && Node.Link == Link && Node.Text == Text; };
    TestEqual(TEXT("Every recap row has its icon chain"), View.Chains.Num(), View.Rows.Num());
    const TArray<LDHUD::FRecapNode> Nodes = View.Chains.IsValidIndex(0) ? View.Chains[0].Nodes : TArray<LDHUD::FRecapNode>();
    TestTrue(TEXT("The chain starts with the attacker and its total"), Nodes.Num() == 13
        && Is(Nodes[0], ERecapNode::Attacker, ERecapLink::None, TEXT("老王")) && Nodes[0].Glyph == TEXT("老")
        && Is(Nodes[1], ERecapNode::Amount, ERecapLink::None, TEXT("400")));
    TestTrue(TEXT("Someone else's setup reads source → setter's state → reaction"), Nodes.Num() == 13
        && Nodes[2].Kind == ERecapNode::Source && Nodes[2].Link == ERecapLink::Gap && Nodes[2].Name == TEXT("zap")
        && Is(Nodes[3], ERecapNode::Setter, ERecapLink::Arrow, TEXT("阿强"))
        && Nodes[4].Kind == ERecapNode::State && Nodes[4].Link == ERecapLink::None && Nodes[4].Name == TEXT("wet")
        && Is(Nodes[5], ERecapNode::Reaction, ERecapLink::Arrow, LDTerms::ReactionConduct)
        && Is(Nodes[6], ERecapNode::Amount, ERecapLink::None, TEXT("300")));
    TestTrue(TEXT("The own setup reads 你, a basic attack shows its glyph, and the killer is tagged last"), Nodes.Num() == 13
        && Nodes[7].Kind == ERecapNode::Source && Nodes[7].IconId.IsEmpty() && Nodes[7].Glyph == LDHUD::IconGlyph(LDTerms::BasicAttack)
        && Is(Nodes[8], ERecapNode::Setter, ERecapLink::Arrow, TEXT("你"))
        && Nodes[9].Name == TEXT("electrified") && Is(Nodes[10], ERecapNode::Reaction, ERecapLink::Arrow, LDTerms::ReactionOverload)
        && Is(Nodes[12], ERecapNode::Tag, ERecapLink::Gap, TEXT("击杀")));
    TestTrue(TEXT("An assister's chain ends with its tag"), View.Chains.Num() == 3 && View.Chains[1].Nodes.Num() == 5
        && Is(View.Chains[1].Nodes.Last(), ERecapNode::Tag, ERecapLink::Gap, LDTerms::Assist) && View.Chains[2].Nodes.Num() == 4);

    // A private string table names the fixture rows, so no display text is reported missing.
    const FName Table(TEXT("LDDamageRecapChainFixture"));
    FStringTableRef Names = FStringTable::NewStringTable();
    Names->SetNamespace(Table.ToString());
    FLDDemoContentDefinitions Content;
    for (const TCHAR* Id : {TEXT("zap"), TEXT("wet")})
    {
        FLDDemoDisplayDefinition Display;
        Display.Id = Id;
        Display.Namespace = Table.ToString();
        Display.NameKey = FString(Id) + TEXT(".name");
        Display.IconId = FString(TEXT("icon_")) + Id;
        Content.Display.Add(Display);
#if WITH_EDITORONLY_DATA
        Names->SetSourceString(FTextKey(*Display.NameKey), Id, FString());
#else
        Names->SetSourceString(FTextKey(*Display.NameKey), Id);
#endif
    }
    FStringTableRegistry::Get().RegisterStringTable(Table, Names);
    TArray<LDHUD::FRecapNode> Icons;
    LDHUD::ReactionChainNodes(&Content, Fatal, Self, TEXT("阿强"), Icons);
    TestTrue(TEXT("The source and the consumed state show their content icons"), Icons.Num() == 4
        && Icons[0].IconId == TEXT("icon_zap") && Icons[2].IconId == TEXT("icon_wet") && Icons[3].IconId.IsEmpty());
    // A creature has a display row for its name but no icon picture: its attack shows a glyph and asks for no texture.
    FLDDemoMonsterDefinition Creature;
    Creature.Id = TEXT("zap");
    Content.Monsters.Add(Creature);
    Icons.Reset();
    LDHUD::ReactionChainNodes(&Content, Fatal, Self, TEXT("阿强"), Icons);
    TestTrue(TEXT("A creature source shows its glyph instead of an icon"), Icons.Num() == 4
        && Icons[0].IconId.IsEmpty() && !Icons[0].Glyph.IsEmpty() && Icons[2].IconId == TEXT("icon_wet"));
    TestTrue(TEXT("A creature id has no content icon"), LDHUD::ContentIconId(&Content, TEXT("zap")).IsEmpty()
        && LDHUD::ContentIconId(&Content, TEXT("wet")) == TEXT("icon_wet"));
    Content.Monsters.Reset();
    Icons.Reset();
    LDHUD::ReactionChainNodes(&Content, Line(Killer, Source(ELDCombatSourceKind::Innate), 100), Self, FString(), Icons);
    TestTrue(TEXT("The innate dash shows the dash icon and no chain"), Icons.Num() == 1 && Icons[0].IconId == LDUIIcons::Dash);
    Icons.Reset();
    LDHUD::ReactionChainNodes(&Content, Chain(Killer, Zap, 700, FGuid(), 0, 3), Self, FString(), Icons);
    TestTrue(TEXT("An Overload splash links the source straight to the reaction"), Icons.Num() == 2
        && Is(Icons[1], ERecapNode::Reaction, ERecapLink::Arrow, LDTerms::ReactionOverload));
    Icons.Reset();
    LDHUD::ReactionChainNodes(&Content, Chain(Killer, Zap, 100, FGuid(), 2, 2), Self, FString(), Icons);
    TestTrue(TEXT("An unnamed setter leaves the state alone after the arrow"), Icons.Num() == 3
        && Icons[1].Kind == ERecapNode::State && Icons[1].Link == ERecapLink::Arrow);
    FStringTableRegistry::Get().UnregisterStringTable(Table);
    FLDDamageLine SelfSet = Chain(Killer, Zap, 100, Killer, 1, 1);
    TestEqual(TEXT("The attacker's own setup names nobody"), LDHUD::ReactionChainText(nullptr, SelfSet, Self, TEXT("老王")),
        FString::Printf(TEXT("zap → burn → %s"), LDTerms::ReactionFog));
    FLDDeathRecapView ByCamp = Recap;
    ByCamp.Killer.Invalidate();
    ByCamp.KillerMonsterId = FName(TEXT("monster_low"));
    ByCamp.Lines = {Line(FGuid(), Basic, 4000, TEXT("monster_low"))};
    TestTrue(TEXT("A camp member that landed the fatal hit is tagged as the killer"),
        LDHUD::DeathRecap(ByCamp, Own, Lobby, nullptr).Rows == TArray<FString>{FString::Printf(TEXT("monster_low 40 · %s 40 · 击杀"), LDTerms::BasicAttack)});

    FLDReactionAssistView Assist;
    Assist.Match = 3;
    Assist.Life = 2;
    Assist.Trigger = Killer;
    Assist.Consumed = 2;
    Assist.Reaction = 2;
    Assist.AtMs = 19000;
    const FString Told = FString::Printf(TEXT("你的wet被老王引爆（%s）"), LDTerms::ReactionConduct);
    TestEqual(TEXT("The assist prompt names the setter's state, the trigger and the reaction"), LDHUD::ReactionAssistText(nullptr, Assist, TEXT("老王")), Told);
    FLDPublicMatchView Public;
    Public.Generation = 3;
    Public.Phase = ELDMatchPhase::Development;
    FLDKillFeedView Kills;
    Kills.Generation = 3;
    TArray<FLDReactionAssistView> Assists;
    LDHUD::FEventFeedInput In;
    In.Public = &Public;
    In.Kills = &Kills;
    In.Lobby = &Lobby;
    In.Self = Self;
    In.OwnReactionAssists = &Assists;
    In.OwnLife = 2;
    In.bClock = true;
    In.NowMs = 20000;
    In.LocalSeconds = 100;
    LDHUD::FEventFeed Feed;
    Feed.Observe(In);
    FLDReactionAssistView Stale = Assist;
    Stale.AtMs = 1000;
    Stale.Serial = 1;
    FLDReactionAssistView OtherMatch = Assist;
    OtherMatch.Match = 2;
    OtherMatch.Serial = 2;
    FLDReactionAssistView Fresh = Assist;
    Fresh.Serial = 3;
    Assists = {Stale, OtherMatch, Fresh};
    In.LocalSeconds = 101;
    Feed.Observe(In);
    TestTrue(TEXT("A fresh own assist is told once as a personal prompt, never a feed line; stale and other-match ones are not"),
        Feed.Lines().IsEmpty() && Feed.AssistPrompts() == TArray<FString>({Told}));
    In.LocalSeconds = 102;
    Feed.Observe(In);
    TestTrue(TEXT("An assist already told is not told again"), Feed.Lines().IsEmpty() && Feed.AssistPrompts().IsEmpty());
    return true;
}

// The rule chain names only what the reader may know. A setter the dead victim never met as an attacker in its recap window
// nor among its credited assisters stays unnamed (and its rows merge); an Overload splash says the reaction without a
// consumed state; a prompt whose trigger the setter did not see names nobody; a prompt kept before the feed's first
// observation is still told once, but not before the clock dates it; prompts of an earlier life are never told; one that
// arrives before the own life is known waits for it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapChainSourcesTest, "Lockdown.Rules.DamageRecap.ChainSources",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapChainSourcesTest::RunTest(const FString& Parameters)
{
    const FLDCombatSourceRef Zap = Source(ELDCombatSourceKind::Learned, TEXT("zap"));
    const FLDCombatSourceRef Basic = Source(ELDCombatSourceKind::Basic);
    const FGuid Victim(0xD4, 0, 0, 0x99);
    TArray<FLDDamageSample> Log;
    LDDamageRecap::Record(Log, Line(Fifth, Basic, 100), 1000, 30000);
    LDDamageRecap::Record(Log, Line(Fourth, Basic, 100), 2000, 30000);
    LDDamageRecap::Record(Log, Chain(Killer, Zap, 3000, Helper, 2, 2), 9000, 30000);
    LDDamageRecap::Record(Log, Chain(Killer, Zap, 1000, Third, 2, 2), 9000, 30000);
    LDDamageRecap::Record(Log, Chain(Killer, Zap, 400, Fifth, 2, 2), 9100, 30000);
    LDDamageRecap::Record(Log, Chain(Killer, Zap, 200, Fourth, 1, 1), 9200, 30000);
    LDDamageRecap::Record(Log, Chain(Killer, Zap, 300, Victim, 3, 3), 9300, 30000);
    // Death at 10000 with an 8500 ms window: Fifth's own hit at 1000 lies outside it.
    LDDamageRecap::HideUnreadableSetters(Log, 10000, 8500, Victim, {Helper});
    TArray<FLDDamageLine> Out;
    LDDamageRecap::Summarize(Log, 10000, 8500, Out);
    const FLDDamageLine* Assisted = Out.FindByPredicate([](const FLDDamageLine& Row) { return Row.Setter == Helper; });
    const FLDDamageLine* Attacker = Out.FindByPredicate([](const FLDDamageLine& Row) { return Row.Setter == Fourth; });
    const FLDDamageLine* Own = Out.FindByPredicate([&Victim](const FLDDamageLine& Row) { return Row.Setter == Victim; });
    const FLDDamageLine* Unnamed = Out.FindByPredicate([](const FLDDamageLine& Row) { return Row.Reaction == 2 && !Row.Setter.IsValid(); });
    TestTrue(TEXT("A credited assister, an attacker inside the window and the victim itself stay named"),
        Assisted && Assisted->DamageP2 == 3000 && Attacker && Attacker->DamageP2 == 200 && Own && Own->DamageP2 == 300);
    TestTrue(TEXT("Setters the victim never met inside the window are hidden and their rows merge"),
        Unnamed && Unnamed->DamageP2 == 1400 && !Out.ContainsByPredicate([](const FLDDamageLine& Row) { return Row.Setter == Third || Row.Setter == Fifth; }));
    FString Error;
    TestTrue(TEXT("The hidden recap is a valid list"), LDDamageRecap::ValidateLines(Out, Error));
    TestEqual(TEXT("An unnamed setter shows the state alone"), Unnamed ? LDHUD::ReactionChainText(nullptr, *Unnamed, Victim, FString()) : FString(),
        FString::Printf(TEXT("zap → wet → %s"), LDTerms::ReactionConduct));
    TestEqual(TEXT("An Overload splash shows the reaction without a consumed state"),
        LDHUD::ReactionChainText(nullptr, Chain(Killer, Zap, 700, FGuid(), 0, 3), Victim, FString()),
        FString::Printf(TEXT("zap → %s"), LDTerms::ReactionOverload));

    FLDReactionAssistView Assist;
    Assist.Match = 3;
    Assist.Life = 2;
    Assist.Consumed = 1;
    Assist.Reaction = 1;
    Assist.AtMs = 19000;
    const FString Anonymous = FString::Printf(TEXT("你的burn被引爆（%s）"), LDTerms::ReactionFog);
    TestEqual(TEXT("A trigger the setter did not see is never named"), LDHUD::ReactionAssistText(nullptr, Assist, TEXT("老王")), Anonymous);

    FLDPublicMatchView Public;
    Public.Generation = 3;
    Public.Phase = ELDMatchPhase::Development;
    FLDKillFeedView Kills;
    Kills.Generation = 3;
    FLDReactionAssistView Kept = Assist;
    Kept.Serial = 1;
    TArray<FLDReactionAssistView> Assists = {Kept};
    LDHUD::FEventFeedInput In;
    In.Public = &Public;
    In.Kills = &Kills;
    In.Self = Victim;
    In.OwnReactionAssists = &Assists;
    In.OwnLife = 2;
    In.bClock = false;
    In.NowMs = 0;
    In.LocalSeconds = 99;
    LDHUD::FEventFeed Feed;
    Feed.Observe(In);
    TestTrue(TEXT("A kept prompt waits while the clock is unknown"), Feed.Lines().IsEmpty() && Feed.AssistPrompts().IsEmpty());
    In.bClock = true;
    In.NowMs = 20000;
    In.LocalSeconds = 100;
    Feed.Observe(In);
    TestTrue(TEXT("A fresh prompt kept before the feed's first dated observation is told once"),
        Feed.AssistPrompts() == TArray<FString>({Anonymous}));
    FLDReactionAssistView OldLife = Assist;
    OldLife.Life = 1;
    OldLife.Serial = 2;
    Assists.Add(OldLife);
    In.LocalSeconds = 101;
    Feed.Observe(In);
    TestTrue(TEXT("A prompt of an earlier life is not told"), Feed.AssistPrompts().IsEmpty());
    FLDReactionAssistView Fresh = Assist;
    Fresh.Serial = 3;
    Assists.Add(Fresh);
    In.OwnLife = 0;
    In.LocalSeconds = 102;
    Feed.Observe(In);
    TestTrue(TEXT("Without the own current life nothing is told yet"), Feed.AssistPrompts().IsEmpty());
    FLDReactionAssistView Next = Assist;
    Next.Serial = 4;
    Assists.Add(Next);
    In.OwnLife = 2;
    In.LocalSeconds = 103;
    Feed.Observe(In);
    TestTrue(TEXT("The waiting prompt and the next one of the own life are told in order"),
        Feed.AssistPrompts() == TArray<FString>({Anonymous, Anonymous}) && Feed.Lines().IsEmpty());
    return true;
}

// A prompt is a reliable owner RPC that can overtake the replicated match and own life it belongs to: the feed waits for
// them instead of dropping it, also across a match change. The owner keeps prompts only of the newest (match, life): a late
// prompt of an earlier one is stale and never wipes newer ones.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapAssistOrderingTest, "Lockdown.Rules.DamageRecap.AssistOrdering",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapAssistOrderingTest::RunTest(const FString& Parameters)
{
    FLDReactionAssistView Base;
    Base.Match = 3;
    Base.Life = 2;
    Base.Consumed = 2;
    Base.Reaction = 2;
    Base.AtMs = 19000;
    TArray<FLDReactionAssistView> Kept;
    uint64 Serial = 0;
    FString Error;
    using LDDamageRecap::EAssistKeep;
    TestTrue(TEXT("A prompt ahead of the known own state is kept"),
        LDDamageRecap::KeepReactionAssist(Kept, Serial, Base, 3, 1, 6, Error) == EAssistKeep::Kept && Kept.Num() == 1 && Kept[0].Serial == 1);
    FLDReactionAssistView Earlier = Base;
    Earlier.Life = 1;
    TestTrue(TEXT("A late prompt of an earlier life is stale and wipes nothing"),
        LDDamageRecap::KeepReactionAssist(Kept, Serial, Earlier, 0, 0, 6, Error) == EAssistKeep::Stale && Kept.Num() == 1 && Serial == 1);
    FLDReactionAssistView NextMatch = Base;
    NextMatch.Match = 4;
    NextMatch.Life = 1;
    TestTrue(TEXT("A prompt older than the known own state is stale"),
        LDDamageRecap::KeepReactionAssist(Kept, Serial, Base, 4, 1, 6, Error) == EAssistKeep::Stale && Kept.Num() == 1);
    TestTrue(TEXT("A newer match replaces the kept prompts of the older one"),
        LDDamageRecap::KeepReactionAssist(Kept, Serial, NextMatch, 3, 2, 6, Error) == EAssistKeep::Kept
        && Kept.Num() == 1 && Kept[0].Match == 4 && Kept[0].Serial == 2);
    FLDReactionAssistView Broken = NextMatch;
    Broken.Reaction = 0;
    TestTrue(TEXT("A malformed prompt is invalid"),
        LDDamageRecap::KeepReactionAssist(Kept, Serial, Broken, 4, 1, 6, Error) == EAssistKeep::Invalid && Kept.Num() == 1);
    for (int32 Index = 0; Index < 6; ++Index) { LDDamageRecap::KeepReactionAssist(Kept, Serial, NextMatch, 4, 1, 6, Error); }
    TestTrue(TEXT("Only the newest prompts up to the cap are kept"), Kept.Num() == 6 && Kept[0].Serial == 3 && Kept.Last().Serial == 8);

    FLDPublicMatchView Public;
    Public.Generation = 3;
    Public.Phase = ELDMatchPhase::Development;
    TArray<FLDReactionAssistView> Assists;
    LDHUD::FEventFeedInput In;
    In.Public = &Public;
    In.OwnReactionAssists = &Assists;
    In.OwnLife = 2;
    In.bClock = true;
    In.NowMs = 20000;
    In.LocalSeconds = 100;
    LDHUD::FEventFeed Feed;
    Feed.Observe(In);
    FLDReactionAssistView Ahead = Base;
    Ahead.Life = 3;
    Ahead.Serial = 1;
    Assists.Add(Ahead);
    In.LocalSeconds = 101;
    Feed.Observe(In);
    TestTrue(TEXT("A prompt of a life not known yet waits"), Feed.Lines().IsEmpty());
    In.OwnLife = 3;
    In.LocalSeconds = 102;
    Feed.Observe(In);
    TestTrue(TEXT("It is told once the own life catches up"), Feed.AssistPrompts().Num() == 1);
    FLDReactionAssistView NewMatch = NextMatch;
    NewMatch.Serial = 2;
    Assists = {NewMatch};
    In.LocalSeconds = 103;
    Feed.Observe(In);
    TestTrue(TEXT("A prompt of a match not known yet waits"), Feed.AssistPrompts().IsEmpty());
    Public.Generation = 4;
    In.OwnLife = 1;
    In.LocalSeconds = 104;
    Feed.Observe(In);
    TestTrue(TEXT("It is told on the first observation of its match"), Feed.AssistPrompts().Num() == 1);
    In.LocalSeconds = 105;
    Feed.Observe(In);
    TestTrue(TEXT("A told prompt is never told again"), Feed.AssistPrompts().IsEmpty());
    return true;
}

// The death banner shows only the recap of exactly the dead life; the result page only the summary of exactly the result
// shown. Both stay inside their fixed row counts: what does not fit is summed into one 其他 entry.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapDisplayTest, "Lockdown.Rules.DamageRecap.Display",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapDisplayTest::RunTest(const FString& Parameters)
{
    const FLDCombatSourceRef Basic = Source(ELDCombatSourceKind::Basic);
    const FLDCombatSourceRef Dash = Source(ELDCombatSourceKind::Innate, TEXT("innate_dash"));
    const FLDCombatSourceRef Bolt = Source(ELDCombatSourceKind::Learned, TEXT("ability_bolt"));
    const FLDCombatSourceRef Wave = Source(ELDCombatSourceKind::Learned, TEXT("ability_wave"));
    const FLDCombatSourceRef Thorns = Source(ELDCombatSourceKind::Card, TEXT("card_hang_on"));
    TestEqual(TEXT("A basic reads the basic attack term"), LDHUD::DamageSourceName(nullptr, Basic), FString(LDTerms::BasicAttack));
    TestEqual(TEXT("The innate dash reads the dash term"), LDHUD::DamageSourceName(nullptr, Dash), FString(LDTerms::Dash));
    TestEqual(TEXT("Without display text an ability reads its id, never another name"), LDHUD::DamageSourceName(nullptr, Bolt), FString(TEXT("ability_bolt")));
    TestEqual(TEXT("A source without identity is named as such"), LDHUD::DamageSourceName(nullptr, FLDCombatSourceRef()), FString(TEXT("其他来源")));

    FLDLobbyView Lobby;
    const auto Member = [&Lobby](const FGuid& Id, const TCHAR* Name)
    {
        FLDLobbyMember& Row = Lobby.Members.AddDefaulted_GetRef();
        Row.ContenderId = Id;
        Row.Name = Name;
    };
    Member(Killer, TEXT("小红"));
    Member(Helper, TEXT("阿强"));
    FLDOwnerState Own;
    Own.Match = 3;
    Own.Life = 2;
    Own.LifePhase = ELDLifePhase::Dead;
    FLDDeathRecapView Recap;
    Recap.Match = 3;
    Recap.Life = 2;
    Recap.WindowMs = 15000;
    Recap.Lines = {Line(Killer, Bolt, 30050), Line(Killer, Basic, 12000), Line(Killer, Wave, 5000), Line(Killer, Thorns, 2501),
        Line(Helper, Basic, 8000), Line(FGuid(), Basic, 4000, TEXT("monster_low"))};
    LDHUD::FDamageListView View = LDHUD::DeathRecap(Recap, Own, Lobby, nullptr);
    TestTrue(TEXT("The recap of the dead life is shown with the window and the total"),
        View.bAvailable && View.Heading == TEXT("近 15 秒　承受 616") && View.Rows.Num() == 3);
    TestTrue(TEXT("An attacker row names it, its total and its largest sources; the rest is one entry"), View.Rows.Num() == 3
        && View.Rows[0] == FString::Printf(TEXT("小红 496 · ability_bolt 301 · %s 120 · 其他 76"), LDTerms::BasicAttack));
    TestTrue(TEXT("A camp attacker reads its definition"), View.Rows.Num() == 3
        && View.Rows[1] == FString::Printf(TEXT("阿强 80 · %s 80"), LDTerms::BasicAttack)
        && View.Rows[2] == FString::Printf(TEXT("monster_low 40 · %s 40"), LDTerms::BasicAttack));

    FLDOwnerState Alive = Own;
    Alive.LifePhase = ELDLifePhase::Alive;
    TestFalse(TEXT("A living player has no recap"), LDHUD::DeathRecap(Recap, Alive, Lobby, nullptr).bAvailable);
    FLDOwnerState NextLife = Own;
    NextLife.Life = 3;
    TestFalse(TEXT("An earlier life's recap is never shown for a later death"), LDHUD::DeathRecap(Recap, NextLife, Lobby, nullptr).bAvailable);
    FLDOwnerState NextMatch = Own;
    NextMatch.Match = 4;
    TestFalse(TEXT("Another match's recap is never shown"), LDHUD::DeathRecap(Recap, NextMatch, Lobby, nullptr).bAvailable);
    TestFalse(TEXT("No recap delivered, nothing shown"), LDHUD::DeathRecap(FLDDeathRecapView(), Own, Lobby, nullptr).bAvailable);
    {
        // The fatal crafted skill's composition: the last row, one card per copy, within the row bound.
        FLDDeathRecapView Composed = Recap;
        Composed.FatalSource.Kind = ELDCombatSourceKind::Learned;
        Composed.FatalSource.DefinitionId = TEXT("active_test_fatal");
        Composed.FatalCards = {TEXT("card_test_a"), TEXT("card_test_a"), TEXT("card_test_b")};
        const LDHUD::FDamageListView WithCast = LDHUD::DeathRecap(Composed, Own, Lobby, nullptr);
        TestTrue(TEXT("The fatal composition is the last row with every card"), WithCast.Rows.Num() >= 1 && WithCast.Rows.Num() <= LDHUD::DeathRecapAttackersMax
            && WithCast.Rows.Last().StartsWith(TEXT("致命 · ")) && WithCast.Rows.Last().EndsWith(TEXT("card_test_a · card_test_a · card_test_b"))
            && WithCast.Chains.Num() == WithCast.Rows.Num() && WithCast.Chains.Last().Nodes.Num() == 5);
        FLDDeathRecapView Plain = Recap;
        Plain.FatalCards = {TEXT("card_test_a")};
        TestFalse(TEXT("Cards without a fatal skill show no composition"), LDHUD::DeathRecap(Plain, Own, Lobby, nullptr).Rows.Last().StartsWith(TEXT("致命")));
    }

    FLDDeathRecapView Quiet = Recap;
    Quiet.Lines.Reset();
    View = LDHUD::DeathRecap(Quiet, Own, Lobby, nullptr);
    TestTrue(TEXT("A death without hostile damage says so and lists nothing"),
        View.bAvailable && View.Rows.IsEmpty() && View.Heading == TEXT("近 15 秒没有受到其他单位的伤害"));

    FLDDeathRecapView Crowd = Recap;
    Crowd.Lines = {Line(Killer, Basic, 5000), Line(Helper, Basic, 4000), Line(Third, Basic, 3000), Line(Fourth, Basic, 2000), Line(Fifth, Basic, 1000)};
    View = LDHUD::DeathRecap(Crowd, Own, Lobby, nullptr);
    TestTrue(TEXT("More attackers than rows: the last row sums the rest"), View.Rows.Num() == LDHUD::DeathRecapAttackersMax
        && View.Rows.Last() == TEXT("其他 2 个攻击者 30") && View.Rows[2].StartsWith(TEXT("未列名参赛者 30")));

    FLDResultView Result;
    Result.Generation = 3;
    Result.ResultId = FGuid(0xD6, 0, 0, 1);
    FLDDamageSummaryView Summary;
    Summary.Match = 3;
    Summary.ResultId = Result.ResultId;
    Summary.Lines = {Line(FGuid(), Bolt, 120000), Line(FGuid(), Basic, 45001)};
    View = LDHUD::DamageSummary(Summary, Result, nullptr);
    TestTrue(TEXT("The own damage of the shown result lists each source"), View.bAvailable && View.Heading == TEXT("你造成的伤害 1651")
        && View.Rows.Num() == 2 && View.Rows[0] == TEXT("ability_bolt 1200") && View.Rows[1] == FString::Printf(TEXT("%s 451"), LDTerms::BasicAttack));
    FLDResultView Other = Result;
    Other.ResultId = FGuid(0xD6, 0, 0, 2);
    TestFalse(TEXT("Another result's summary is not available"), LDHUD::DamageSummary(Summary, Other, nullptr).bAvailable);
    TestFalse(TEXT("No summary delivered: not available, never zeros"), LDHUD::DamageSummary(FLDDamageSummaryView(), Result, nullptr).bAvailable);
    FLDDamageSummaryView None = Summary;
    None.Lines.Reset();
    View = LDHUD::DamageSummary(None, Result, nullptr);
    TestTrue(TEXT("A delivered empty summary says no damage was dealt"), View.bAvailable && View.Rows.IsEmpty() && View.Heading == TEXT("你本局没有造成伤害"));
    FLDDamageSummaryView Many = Summary;
    Many.Lines.Reset();
    for (int32 Index = 0; Index < LDHUD::DamageSummarySourcesMax + 2; ++Index)
    { Many.Lines.Add(Line(FGuid(), Source(ELDCombatSourceKind::Card, *FString::Printf(TEXT("card_%02d"), Index)), 100 * (20 - Index))); }
    View = LDHUD::DamageSummary(Many, Result, nullptr);
    TestTrue(TEXT("More sources than cells: the last cell sums the rest"), View.Rows.Num() == LDHUD::DamageSummarySourcesMax
        && View.Rows.Last() == TEXT("其他 36") && View.Heading == TEXT("你造成的伤害 155"));

    // Any seat's breakdown on the results page: the sender keeps the largest SeatLines sources and sums the rest.
    {
        const FGuid Rival(0xD6, 0, 0, 7);
        TArray<FLDDamageLine> Totals;
        for (int32 Index = 0; Index < LDDamageRecap::SeatLines + 3; ++Index)
        { Totals.Add(Line(FGuid(), Source(ELDCombatSourceKind::Card, *FString::Printf(TEXT("card_%02d"), Index)), 100 * (20 - Index))); }
        const FLDSeatDamageView Seat = LDDamageRecap::SeatDamage(Rival, Totals);
        TestTrue(TEXT("A seat keeps its largest sources and sums the rest"), Seat.bAvailable && Seat.Contender == Rival
            && Seat.Lines.Num() == LDDamageRecap::SeatLines && Seat.Lines[0].DamageP2 == 2000 && Seat.RestP2 == 1200 + 1100 + 1000);
        FLDDamageSummaryView Shared = Summary;
        Shared.Seats = {Seat};
        FLDResultView PageResult = Result;
        PageResult.Rows.AddDefaulted_GetRef().ContenderId = Killer;
        PageResult.Rows.AddDefaulted_GetRef().ContenderId = Rival;
        {
            FLDResultView Unclaimed = PageResult;
            Unclaimed.Winner.Invalidate();
            Unclaimed.Reason = ELDMatchEndReason::NoChampion;
            FString Title, WinnerName, Reason;
            ULDResultReport::MomentLines(Unclaimed, Title, WinnerName, Reason);
            TestTrue(TEXT("A scoreless finish explains that nobody delivered"), WinnerName.IsEmpty() && Reason.Contains(TEXT("没人交成")));
            for (auto& Row : Unclaimed.Rows) { Row.TurfScore = 1; }
            ULDResultReport::MomentLines(Unclaimed, Title, WinnerName, Reason);
            TestFalse(TEXT("A scored tie is not a scoreless finish"), Reason.Contains(TEXT("没人交成")));
            Unclaimed.Reason = ELDMatchEndReason::HostEnded;
            ULDResultReport::MomentLines(Unclaimed, Title, WinnerName, Reason);
            TestTrue(TEXT("A host stop is not a timeout"), Reason.Contains(TEXT("房主")) && !Reason.Contains(TEXT("时间到")));
            Unclaimed.Reason = ELDMatchEndReason::ScoreTimeout;
            Unclaimed.Decider = ELDResultDecider::EarlierScore;
            Unclaimed.Winner = Rival;
            Unclaimed.Rows.Last().Name = TEXT("先交者");
            ULDResultReport::MomentLines(Unclaimed, Title, WinnerName, Reason);
            TestTrue(TEXT("The tie-break identifies the champion independently of the last visible event"),
                WinnerName == TEXT("先交者") && Reason.Contains(WinnerName));
        }
        ULDResultReport* Page = NewObject<ULDResultReport>();
        Shared.Lines = {Line(FGuid(), Bolt, 8000), Line(FGuid(), Basic, 2000)};
        Page->Present(PageResult, Killer, Shared, nullptr);
        TArray<FString> Names, Percents;
        TArray<float> Widths;
        TestTrue(TEXT("An 80 percent leader fills only 80 percent of the report track"),
            Page->SourcesOf(Killer, Names, Percents, &Widths) && Widths.Num()==2 && Percents[0]==TEXT("80%")
            && FMath::IsNearlyEqual(Widths[0],148.f*.8f));
        View = LDHUD::SeatDamageSummary(Shared, Result, Rival, nullptr);
        int64 AllP2 = 0;
        for (const FLDDamageLine& Each : Totals) { AllP2 += Each.DamageP2; }
        TestTrue(TEXT("The other column uses the same track and includes undisplayed damage in its denominator"),
            Page->SourcesOf(Rival, Names, Percents, &Widths) && Widths.Num()==4
            && FMath::IsNearlyEqual(Widths[0],148.f*2000.f/float(AllP2),.001f));
        TestTrue(TEXT("Another seat's breakdown counts its summed rest in the total and the last cell"),
            View.bAvailable && View.Heading == FString::Printf(TEXT("造成的伤害 %lld"), AllP2 / 100)
            && View.Rows.Num() == LDHUD::DamageSummarySourcesMax && View.Rows.Last().StartsWith(TEXT("其他 ")));
        TestEqual(TEXT("The shares of a seat add up to its whole total"), [&View]
        { float Sum = 0.f; for (const LDHUD::FDamageShareRow& Row : View.Shares) { Sum += Row.Share; } return FMath::RoundToInt(Sum * 100.f); }(), 100);
        TestFalse(TEXT("A seat the summary does not list is not available"),
            LDHUD::SeatDamageSummary(Shared, Result, FGuid(0xD6, 0, 0, 8), nullptr).bAvailable);
        TestFalse(TEXT("A seat of another result is not available"), LDHUD::SeatDamageSummary(Shared, Other, Rival, nullptr).bAvailable);
        FLDSeatDamageView Silent;
        Silent.Contender = Rival;
        Silent.bAvailable = true;
        Shared.Seats = {Silent};
        View = LDHUD::SeatDamageSummary(Shared, Result, Rival, nullptr);
        TestTrue(TEXT("A seat without damage says so"), View.bAvailable && View.Rows.IsEmpty() && View.Heading == TEXT("本局没有造成伤害"));
    }
    return true;
}

// ST-03 (mock C1) fixture: one fight of 980 taken (860 health + a 120 shield) over the last 15 s before a death at 100 s.
// A camp rider, Helper (credited assister) and Killer hit; Helper roots, Killer stuns, Third (never hit, no assist) roots.
const FGuid TimelineVictim(0xD4, 0, 0, 0x99);
constexpr int64 TimelineWindow = 15000, TimelineDeath = 100000;
void TimelineFight(TArray<FLDDamageSample>& Log, TArray<FLDControlSample>& Controls)
{
    const FLDCombatSourceRef Basic = Source(ELDCombatSourceKind::Basic);
    const FLDCombatSourceRef Lock = Source(ELDCombatSourceKind::Learned, TEXT("active_lock"));
    const FLDCombatSourceRef Freeze = Source(ELDCombatSourceKind::Learned, TEXT("active_freeze"));
    const auto Hit = [&Log](const FLDDamageLine& Each, int64 AtMs, int64 ShieldP2, int64 HealthAfterP2, int64 ShieldAfterP2)
    { LDDamageRecap::Record(Log, Each, AtMs, TimelineWindow, ShieldP2, HealthAfterP2, ShieldAfterP2); };
    Hit(Line(Killer, Basic, 5000), 80000, 0, 86000, 12000);
    Hit(Line(FGuid(), Basic, 2000, TEXT("monster_rider")), 86000, 2000, 86000, 10000);
    Hit(Line(FGuid(), Basic, 2000, TEXT("monster_rider")), 87400, 2000, 86000, 8000);
    Hit(Line(FGuid(), Basic, 2000, TEXT("monster_rider")), 89000, 2000, 86000, 6000);
    Hit(Line(Helper, Basic, 4400), 90200, 4400, 86000, 1600);
    Hit(Line(Helper, Freeze, 15000), 91400, 1600, 72600, 0);
    Hit(Line(Killer, Lock, 30000), 92400, 0, 42600, 0);
    Hit(Line(Helper, Basic, 4400), 94000, 0, 38200, 0);
    Hit(Line(Killer, Basic, 4800), 96000, 0, 33400, 0);
    Hit(Line(Killer, Basic, 4800), 96200, 0, 28600, 0);
    Hit(Line(Killer, Basic, 9600), 97800, 0, 19000, 0);
    Hit(Line(Killer, Lock, 19000), 100000, 0, 0, 0);
    const auto Control = [&Controls](const FGuid& Who, ELDControlKind Kind, int64 AtMs, int64 DurationMs)
    {
        FLDControlSample Sample;
        Sample.AtMs = AtMs;
        Sample.DurationMs = DurationMs;
        Sample.Kind = uint8(Kind);
        Sample.Contender = Who;
        return LDDamageRecap::RecordControl(Controls, Sample, TimelineWindow);
    };
    Control(Helper, ELDControlKind::Root, 91400, 1500);
    Control(Killer, ELDControlKind::Stun, 92400, 800);
    Control(Third, ELDControlKind::Root, 95000, 500);
}

// The server keeps each hit's shield share and the pools it left, and every control received; the death's timeline holds
// what fell inside the window, merges one attacker's quick repeats, names only readable appliers and stays in its bounds.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapTimelineTest, "Lockdown.Rules.DamageRecap.Timeline",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapTimelineTest::RunTest(const FString& Parameters)
{
    TArray<FLDDamageSample> Log;
    TArray<FLDControlSample> Controls;
    TimelineFight(Log, Controls);
    FLDControlSample Empty;
    Empty.AtMs = 99000;
    TestFalse(TEXT("A control without duration is not recorded"), LDDamageRecap::RecordControl(Controls, Empty, TimelineWindow));
    TArray<FLDRecapHit> Hits;
    TArray<FLDRecapControl> Received;
    LDDamageRecap::Timeline(Log, Controls, TimelineDeath, TimelineWindow, TimelineVictim, {Helper}, Hits, Received);
    int64 TakenP2 = 0, ShieldP2 = 0;
    for (const FLDRecapHit& Hit : Hits) { TakenP2 += Hit.HealthP2 + Hit.ShieldP2; ShieldP2 += Hit.ShieldP2; }
    TestEqual(TEXT("Only hits inside the window, Killer's two basics 200 ms apart as one"), Hits.Num(), 10);
    TestTrue(TEXT("Taken and shield-absorbed amounts add up"), TakenP2 == 98000 && ShieldP2 == 12000);
    TestTrue(TEXT("The oldest hit comes first, counted back from the death"), Hits.Num() == 10 && Hits[0].BeforeMs == 14000
        && Hits[0].MonsterId == FName(TEXT("monster_rider")) && Hits[0].HealthP2 == 0 && Hits[0].ShieldP2 == 2000 && Hits[0].ShieldAfterP2 == 10000);
    TestTrue(TEXT("A merged tick sits at its latest hit with the pools that hit left"), Hits.Num() == 10 && Hits[7].Contender == Killer
        && Hits[7].BeforeMs == 3800 && Hits[7].HealthP2 == 9600 && Hits[7].HealthAfterP2 == 28600);
    TestTrue(TEXT("A hit through the shield splits into its shield and health parts"), Hits.Num() == 10 && Hits[4].Contender == Helper
        && Hits[4].ShieldP2 == 1600 && Hits[4].HealthP2 == 13400 && Hits[4].HealthAfterP2 == 72600);
    TestTrue(TEXT("The fatal hit ends the line at zero"), Hits.Num() == 10 && Hits.Last().BeforeMs == 0 && Hits.Last().HealthAfterP2 == 0);
    TestTrue(TEXT("Every control received is captured, oldest first, with its applier"), Received.Num() == 3
        && Received[0].Kind == uint8(ELDControlKind::Root) && Received[0].BeforeMs == 8600 && Received[0].DurationMs == 1500 && Received[0].Contender == Helper
        && Received[1].Kind == uint8(ELDControlKind::Stun) && Received[1].BeforeMs == 7600 && Received[1].DurationMs == 800 && Received[1].Contender == Killer);
    TestTrue(TEXT("A contender the victim never met in the window and that is no assister stays unnamed"), Received.Num() == 3
        && Received[2].BeforeMs == 5000 && !Received[2].Contender.IsValid());

    // Controls are clipped to the window and cut at the death; a camp applier keeps its definition.
    TArray<FLDControlSample> Edges;
    FLDControlSample Early;
    Early.AtMs = 84000;
    Early.DurationMs = 2000;
    Early.Kind = uint8(ELDControlKind::Knockback);
    Early.MonsterId = FName(TEXT("monster_rider"));
    LDDamageRecap::RecordControl(Edges, Early, TimelineWindow);
    FLDControlSample Late = Early;
    Late.AtMs = 99500;
    Late.Kind = uint8(ELDControlKind::Silence);
    LDDamageRecap::RecordControl(Edges, Late, TimelineWindow);
    LDDamageRecap::Timeline(Log, Edges, TimelineDeath, TimelineWindow, TimelineVictim, {}, Hits, Received);
    TestTrue(TEXT("A control begun before the window starts at its edge; one running at the death ends there"), Received.Num() == 2
        && Received[0].BeforeMs == 15000 && Received[0].DurationMs == 1000 && Received[0].MonsterId == FName(TEXT("monster_rider"))
        && Received[1].BeforeMs == 500 && Received[1].DurationMs == 500);
    for (int32 Index = 0; Index < LDDamageRecap::MaxControls + 3; ++Index) { Late.AtMs = 99000 + Index; LDDamageRecap::RecordControl(Edges, Late, TimelineWindow); }
    TestEqual(TEXT("The server keeps the newest controls up to the cap"), Edges.Num(), LDDamageRecap::MaxControls);

    // Many quick hits: the timeline widens its merge until it fits, and the amounts still add up.
    TArray<FLDDamageSample> Burst;
    for (int32 Index = 0; Index < 60; ++Index)
    {
        LDDamageRecap::Record(Burst, Line(Killer, Source(ELDCombatSourceKind::Card, *FString::Printf(TEXT("card_%02d"), Index)), 100),
            88000 + 200 * Index, TimelineWindow, 0, 50000, 0);
    }
    LDDamageRecap::Timeline(Burst, {}, TimelineDeath, TimelineWindow, TimelineVictim, {}, Hits, Received);
    int64 BurstP2 = 0;
    for (const FLDRecapHit& Hit : Hits) { BurstP2 += Hit.HealthP2; }
    TestTrue(TEXT("A burst above the bound merges into at most MaxHits ticks with nothing lost"), Hits.Num() <= LDDamageRecap::MaxHits
        && Hits.Num() > 1 && BurstP2 == 6000);

    FLDDeathRecapView View;
    View.Match = 3;
    View.Life = 2;
    View.WindowMs = TimelineWindow;
    View.MaxHealthP2 = 86000;
    LDDamageRecap::Timeline(Log, Controls, TimelineDeath, TimelineWindow, TimelineVictim, {Helper}, View.Hits, View.Controls);
    FString Error;
    TestTrue(TEXT("A built timeline is valid"), LDDamageRecap::ValidateTimeline(View, Error));
    FLDDeathRecapView Bad = View;
    Swap(Bad.Hits[0], Bad.Hits[1]);
    TestFalse(TEXT("Hits out of order are refused"), LDDamageRecap::ValidateTimeline(Bad, Error));
    Bad = View;
    Bad.Controls[0].Kind = uint8(ELDControlKind::Slow);
    TestFalse(TEXT("A slow is no control of the timeline"), LDDamageRecap::ValidateTimeline(Bad, Error));
    Bad = View;
    Bad.MaxHealthP2 = 0;
    TestFalse(TEXT("Hits without a max health are refused"), LDDamageRecap::ValidateTimeline(Bad, Error));
    Bad = View;
    Bad.Hits[0].BeforeMs = TimelineWindow + 1;
    TestFalse(TEXT("A hit outside the window is refused"), LDDamageRecap::ValidateTimeline(Bad, Error));
    Bad = View;
    while (Bad.Hits.Num() <= LDDamageRecap::MaxHits) { const FLDRecapHit Copy = Bad.Hits.Last(); Bad.Hits.Add(Copy); }
    TestFalse(TEXT("A timeline above its bound is refused"), LDDamageRecap::ValidateTimeline(Bad, Error));

    // Overkill is not health: the line takes the health the hit really took.
    {
        TArray<FLDDamageSample> Over;
        FLDDamageLine Fatal;
        Fatal.Contender = Killer;
        Fatal.DamageP2 = 100000;
        LDDamageRecap::Record(Over, Fatal, TimelineDeath, TimelineWindow, 0, 0, 0, 2000);
        LDDamageRecap::Timeline(Over, {}, TimelineDeath, TimelineWindow, TimelineVictim, {}, Hits, Received);
        TestTrue(TEXT("A fatal overkill hit keeps its whole amount but starts the line at the health it took"), Hits.Num() == 1
            && Hits[0].HealthP2 == 100000 && Hits[0].HealthBeforeP2 == 2000);
    }
    // A heal between two merged hits does not inflate where the line starts.
    {
        TArray<FLDDamageSample> Healed;
        FLDDamageLine Bite;
        Bite.Contender = Killer;
        Bite.DamageP2 = 8000;
        LDDamageRecap::Record(Healed, Bite, TimelineDeath - 100, TimelineWindow, 0, 2000, 0, 8000);
        LDDamageRecap::Record(Healed, Bite, TimelineDeath, TimelineWindow, 0, 2000, 0, 8000);
        LDDamageRecap::Timeline(Healed, {}, TimelineDeath, TimelineWindow, TimelineVictim, {}, Hits, Received);
        TestTrue(TEXT("A merged group starts from the pools before its first hit"), Hits.Num() == 1 && Hits[0].HealthBeforeP2 == 10000
            && Hits[0].HealthP2 == 16000 && Hits[0].HealthAfterP2 == 2000);
    }
    // At one timestamp the last committed hit stays last, even when an older group grows into it.
    {
        TArray<FLDDamageSample> Same;
        FLDDamageLine A, B;
        A.Contender = Killer;
        A.DamageP2 = 1000;
        B.Contender = Helper;
        B.DamageP2 = 1000;
        LDDamageRecap::Record(Same, A, TimelineDeath - 100, TimelineWindow, 0, 3000, 0, 1000);
        LDDamageRecap::Record(Same, B, TimelineDeath, TimelineWindow, 0, 2000, 0, 1000);
        LDDamageRecap::Record(Same, A, TimelineDeath, TimelineWindow, 0, 0, 0, 1000);
        LDDamageRecap::Timeline(Same, {}, TimelineDeath, TimelineWindow, TimelineVictim, {}, Hits, Received);
        TestTrue(TEXT("The merged fatal group ends the line at zero"), Hits.Num() == 2 && Hits.Last().Contender == Killer
            && Hits.Last().HealthAfterP2 == 0);
    }
    // Interleaved attackers: the line starts before the earliest hit even when its group ends after another's.
    {
        TArray<FLDDamageSample> Mixed;
        FLDDamageLine A, B;
        A.Contender = Killer;
        A.DamageP2 = 1000;
        B.Contender = Helper;
        B.DamageP2 = 1000;
        LDDamageRecap::Record(Mixed, A, TimelineDeath - 200, TimelineWindow, 0, 9000, 0, 1000);
        LDDamageRecap::Record(Mixed, B, TimelineDeath - 100, TimelineWindow, 0, 8000, 0, 1000);
        LDDamageRecap::Record(Mixed, A, TimelineDeath, TimelineWindow, 0, 7000, 0, 1000);
        LDDamageRecap::Timeline(Mixed, {}, TimelineDeath, TimelineWindow, TimelineVictim, {}, Hits, Received);
        TestTrue(TEXT("The line starts from the pools before the earliest hit"), Hits.Num() == 2 && Hits[0].Contender == Helper
            && Hits[0].HealthBeforeP2 == 10000);
    }
    // A control that ended early (taunt dropped, root cleansed) is cut where it ended.
    {
        TArray<FLDControlSample> Cut;
        FLDControlSample Taunt;
        Taunt.AtMs = TimelineDeath - 5000;
        Taunt.DurationMs = 3000;
        Taunt.Kind = uint8(ELDControlKind::Taunt);
        LDDamageRecap::RecordControl(Cut, Taunt, TimelineWindow);
        TestEqual(TEXT("Ending a running taunt cuts it"), LDDamageRecap::EndControls(Cut, uint8(ELDControlKind::Taunt), TimelineDeath - 4000), 1);
        TestEqual(TEXT("Another kind is left alone"), LDDamageRecap::EndControls(Cut, uint8(ELDControlKind::Root), TimelineDeath - 4000), 0);
        LDDamageRecap::Timeline({}, Cut, TimelineDeath, TimelineWindow, TimelineVictim, {}, Hits, Received);
        TestTrue(TEXT("The cut taunt spans only the time it held"), Received.Num() == 1 && Received[0].DurationMs == 1000);
    }
    return true;
}

// The panel of the dead player only: the heading sums the timeline (taken, shield-absorbed, controlled with overlaps once),
// the chart's line, ticks and spans follow it, its totals match the attacker rows, and the recap travels by a reliable
// client RPC (the owning connection alone).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapTimelineViewTest, "Lockdown.Rules.DamageRecap.TimelineView",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapTimelineViewTest::RunTest(const FString& Parameters)
{
    TArray<FLDDamageSample> Log;
    TArray<FLDControlSample> Controls;
    TimelineFight(Log, Controls);
    FLDLobbyView Lobby;
    for (const TPair<FGuid, const TCHAR*>& Each : {TPair<FGuid, const TCHAR*>(TimelineVictim, TEXT("我")),
        TPair<FGuid, const TCHAR*>(Killer, TEXT("老王")), TPair<FGuid, const TCHAR*>(Helper, TEXT("阿强"))})
    {
        FLDLobbyMember& Row = Lobby.Members.AddDefaulted_GetRef();
        Row.ContenderId = Each.Key;
        Row.Name = Each.Value;
    }
    FLDOwnerState Own;
    Own.Match = 3;
    Own.Life = 2;
    Own.ContenderId = TimelineVictim;
    Own.LifePhase = ELDLifePhase::Dead;
    FLDDeathRecapView Recap;
    Recap.Match = 3;
    Recap.Life = 2;
    Recap.WindowMs = TimelineWindow;
    Recap.Killer = Killer;
    Recap.Assisters = {Helper};
    Recap.MaxHealthP2 = 86000;
    LDDamageRecap::Summarize(Log, TimelineDeath, TimelineWindow, Recap.Lines);
    LDDamageRecap::Timeline(Log, Controls, TimelineDeath, TimelineWindow, TimelineVictim, Recap.Assisters, Recap.Hits, Recap.Controls);

    const LDHUD::FDamageListView List = LDHUD::DeathRecap(Recap, Own, Lobby, nullptr);
    TestEqual(TEXT("The tally reads the health really lost, the shield broken and the controlled time (overlaps once)"), List.Heading,
        FString(TEXT("近15秒：实扣血 860 · 破盾 120 · 被控总计 2.3秒")));
    TestTrue(TEXT("Attacker rows: the killer and the assister tagged, the camp rider last"), List.Rows.Num() == 3
        && List.Rows[0].StartsWith(TEXT("老王 682")) && List.Rows[0].EndsWith(TEXT("击杀"))
        && List.Rows[1].StartsWith(TEXT("阿强 238")) && List.Rows[1].EndsWith(LDTerms::Assist) && List.Rows[2].StartsWith(TEXT("monster_rider 60")));

    const LDHUD::FDeathTimelineView Chart = LDHUD::DeathTimeline(Recap, Own, Lobby);
    int64 LinesP2 = 0;
    for (const FLDDamageLine& Each : Recap.Lines) { LinesP2 += Each.DamageP2; }
    TestTrue(TEXT("The chart's totals match the attacker rows"), Chart.bAvailable && Chart.TakenP2 == LinesP2 && Chart.TakenP2 == 98000
        && Chart.ShieldP2 == 12000 && Chart.ControlledMs == 2300);
    TestTrue(TEXT("The line starts at the pools the first hit found and ends at zero"), Chart.Steps.Num() == 11
        && FMath::IsNearlyEqual(Chart.Steps[0].X, 0.f) && FMath::IsNearlyEqual(Chart.Steps[0].Health, 86000.f / 98000.f, 1e-4f)
        && FMath::IsNearlyEqual(Chart.Steps[0].Shield, 12000.f / 98000.f, 1e-4f)
        && FMath::IsNearlyEqual(Chart.Steps.Last().X, 1.f) && FMath::IsNearlyEqual(Chart.Steps.Last().Health, 0.f));
    TestTrue(TEXT("Ticks take the attacker's seat (camp grey); heavy hits carry their amount"), Chart.Ticks.Num() == 10
        && Chart.Ticks[0].bCamp && Chart.Ticks[0].Seat == INDEX_NONE && Chart.Ticks[0].Label.IsEmpty()
        && Chart.Ticks[4].Seat == 2 && Chart.Ticks[4].Label == TEXT("-150")
        && Chart.Ticks[5].Seat == 1 && Chart.Ticks[5].Label == TEXT("-300") && Chart.Ticks.Last().Label == TEXT("-190")
        && !Chart.Ticks[7].bHeavy);
    TestTrue(TEXT("Controls are spans with their name and seconds; an unnamed applier has no seat"), Chart.Spans.Num() == 3
        && Chart.Spans[0].Label == TEXT("定身 1.5秒") && Chart.Spans[0].Seat == 2 && FMath::IsNearlyEqual(Chart.Spans[0].Width, .1f, 1e-4f)
        && Chart.Spans[1].Label == TEXT("眩晕 0.8秒") && Chart.Spans[1].Seat == 1
        && Chart.Spans[2].Seat == INDEX_NONE && !Chart.Spans[2].bCamp);
    TestTrue(TEXT("The axis holds exactly the -15, -10 and -5 second marks and the death"), Chart.Axis.Num() == 4 && Chart.Axis[0].Label == TEXT("-15秒")
        && Chart.Axis[1].Label == TEXT("-10秒") && Chart.Axis[2].Label == TEXT("-5秒") && Chart.Axis[3].Label == TEXT("阵亡")
        && FMath::IsNearlyEqual(Chart.Axis[0].X, 0.f) && FMath::IsNearlyEqual(Chart.Axis[1].X, 1.f / 3.f, 1e-4f)
        && FMath::IsNearlyEqual(Chart.Axis[2].X, 2.f / 3.f, 1e-4f) && FMath::IsNearlyEqual(Chart.Axis[3].X, 1.f));

    // 控制来源: per source, largest first, its kinds and its own seconds; the third root's applier stays unnamed (SC-06).
    TestTrue(TEXT("Control sources: the assister's root, the killer's stun, then the unnamed applier"), Chart.Sources.Num() == 3
        && Chart.Sources[0].Name == TEXT("阿强") && Chart.Sources[0].Seat == 2 && Chart.Sources[0].Kinds == TArray<FString>{TEXT("定身")}
        && Chart.Sources[0].Ms == 1500 && Chart.Sources[0].Seconds == TEXT("1.5秒") && FMath::IsNearlyEqual(Chart.Sources[0].Share, 1.f)
        && Chart.Sources[1].Name == TEXT("老王") && Chart.Sources[1].Seat == 1 && Chart.Sources[1].Kinds == TArray<FString>{TEXT("眩晕")}
        && Chart.Sources[1].Seconds == TEXT("0.8秒") && FMath::IsNearlyEqual(Chart.Sources[1].Share, 800.f / 1500.f, 1e-4f)
        && Chart.Sources[2].Name == TEXT("不明来源") && Chart.Sources[2].Seat == INDEX_NONE && !Chart.Sources[2].bCamp && Chart.Sources[2].Ms == 500);
    // The band: one row, the overlap taken by the stun begun later, its pieces never overlapping and adding up to 被控.
    float BandWidth = 0.f;
    bool bApart = true;
    for (int32 Index = 0; Index < Chart.Band.Num(); ++Index)
    {
        BandWidth += Chart.Band[Index].Width;
        bApart &= Chart.Band[Index].Label.IsEmpty() && (Index == 0 || Chart.Band[Index - 1].X + Chart.Band[Index - 1].Width <= Chart.Band[Index].X + 1e-4f);
    }
    TestTrue(TEXT("The merged control band has one piece per source run, without words or overlaps"), Chart.Band.Num() == 3 && bApart
        && Chart.Band[0].Seat == 2 && FMath::IsNearlyEqual(Chart.Band[0].X, 6400.f / 15000.f, 1e-4f) && FMath::IsNearlyEqual(Chart.Band[0].Width, 1000.f / 15000.f, 1e-4f)
        && Chart.Band[1].Seat == 1 && FMath::IsNearlyEqual(Chart.Band[1].X, 7400.f / 15000.f, 1e-4f) && FMath::IsNearlyEqual(Chart.Band[1].Width, 800.f / 15000.f, 1e-4f)
        && Chart.Band[2].Seat == INDEX_NONE && FMath::IsNearlyEqual(BandWidth, float(Chart.ControlledMs) / 15000.f, 1e-4f));

    // The attacker list: seat, the amount really removed and its share, the bar's two lanes, the largest moves and the tags.
    TestTrue(TEXT("The attacker list follows the rows with seats, amounts and shares"), List.Attackers.Num() == 3
        && List.Attackers[0].Name == TEXT("老王") && List.Attackers[0].Seat == 1 && List.Attackers[0].Amount == TEXT("682") && List.Attackers[0].Share == TEXT("70%")
        && List.Attackers[0].Tag == TEXT("击杀") && List.Attackers[0].bFatal
        && List.Attackers[1].Name == TEXT("阿强") && List.Attackers[1].Seat == 2 && List.Attackers[1].Share == TEXT("24%") && List.Attackers[1].Tag == LDTerms::Assist
        && !List.Attackers[1].bFatal && List.Attackers[2].bCamp && List.Attackers[2].Seat == INDEX_NONE && List.Attackers[2].Share == TEXT("6%"));
    float Lanes = 0.f;
    for (const LDHUD::FDeathAttackerRow& Row : List.Attackers) { Lanes += Row.HealthShare + Row.ShieldShare; }
    TestTrue(TEXT("Each bar splits its share into health lost and shield broken; all bars add up to the window"), List.Attackers.Num() == 3
        && FMath::IsNearlyEqual(List.Attackers[0].HealthShare, 68200.f / 98000.f, 1e-4f) && FMath::IsNearlyEqual(List.Attackers[0].ShieldShare, 0.f)
        && FMath::IsNearlyEqual(List.Attackers[1].HealthShare, 17800.f / 98000.f, 1e-4f) && FMath::IsNearlyEqual(List.Attackers[1].ShieldShare, 6000.f / 98000.f, 1e-4f)
        && FMath::IsNearlyEqual(List.Attackers[2].HealthShare, 0.f) && FMath::IsNearlyEqual(Lanes, 1.f, 1e-4f));
    TestTrue(TEXT("An attacker's moves come largest first"), List.Attackers.Num() == 3
        && List.Attackers[0].Moves == TArray<FString>{TEXT("active_lock"), LDTerms::BasicAttack}
        && List.Attackers[1].Moves == TArray<FString>{TEXT("active_freeze"), LDTerms::BasicAttack});

    FLDOwnerState NextLife = Own;
    NextLife.Life = 3;
    FLDOwnerState Alive = Own;
    Alive.LifePhase = ELDLifePhase::Alive;
    TestTrue(TEXT("Another life's or a living player's timeline is never drawn"),
        !LDHUD::DeathTimeline(Recap, NextLife, Lobby).bAvailable && !LDHUD::DeathTimeline(Recap, Alive, Lobby).bAvailable);
    FLDDeathRecapView Quiet = Recap;
    Quiet.Hits.Reset();
    Quiet.Controls.Reset();
    TestFalse(TEXT("A recap without hits or controls draws no chart"), LDHUD::DeathTimeline(Quiet, Own, Lobby).bAvailable);
    const UFunction* Rpc = ALDPlayerController::StaticClass()->FindFunctionByName(TEXT("ClientDeathRecap"));
    TestTrue(TEXT("The recap, timeline included, is a reliable client RPC to the owning connection only"),
        Rpc && Rpc->HasAllFunctionFlags(FUNC_Net | FUNC_NetClient | FUNC_NetReliable) && !Rpc->HasAnyFunctionFlags(FUNC_NetMulticast));
    return true;
}

// The death panel's 控制来源 (combat death recap): overlapping controls count once in 被控总计 and within each source; the
// sources come largest first with their kinds in ELDControlKind order, at most DeathControlSourcesMax; a camp member reads its
// definition. The fatal cast's composition is the attacker list's last row.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapControlSourcesTest, "Lockdown.Rules.DamageRecap.ControlSources",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapControlSourcesTest::RunTest(const FString& Parameters)
{
    FLDLobbyView Lobby;
    for (const TPair<FGuid, const TCHAR*>& Each : {TPair<FGuid, const TCHAR*>(Killer, TEXT("老王")), TPair<FGuid, const TCHAR*>(Helper, TEXT("阿强")),
        TPair<FGuid, const TCHAR*>(Third, TEXT("小李")), TPair<FGuid, const TCHAR*>(Fifth, TEXT("小周"))})
    {
        FLDLobbyMember& Row = Lobby.Members.AddDefaulted_GetRef();
        Row.ContenderId = Each.Key;
        Row.Name = Each.Value;
    }
    FLDOwnerState Own;
    Own.Match = 3;
    Own.Life = 2;
    Own.ContenderId = TimelineVictim;
    Own.LifePhase = ELDLifePhase::Dead;
    FLDDeathRecapView Recap;
    Recap.Match = 3;
    Recap.Life = 2;
    Recap.WindowMs = TimelineWindow;
    const auto Control = [&Recap](const FGuid& Who, const TCHAR* Monster, ELDControlKind Kind, int32 BeforeMs, int32 DurationMs)
    {
        FLDRecapControl& Row = Recap.Controls.AddDefaulted_GetRef();
        Row.Contender = Who;
        if (Monster) { Row.MonsterId = FName(Monster); }
        Row.Kind = uint8(Kind);
        Row.BeforeMs = BeforeMs;
        Row.DurationMs = DurationMs;
    };
    // The killer's stun and knockback overlap by 0.5 s, the assister's root overlaps the knockback by 0.5 s: 6..9 s once.
    Control(Killer, nullptr, ELDControlKind::Knockback, 8500, 1000);
    Control(Killer, nullptr, ELDControlKind::Stun, 9000, 1000);
    Control(Helper, nullptr, ELDControlKind::Root, 8000, 2000);
    Control(FGuid(), TEXT("monster_rider"), ELDControlKind::Knockback, 3000, 500);
    Control(Fifth, nullptr, ELDControlKind::Silence, 2000, 300);
    Control(Third, nullptr, ELDControlKind::Disarm, 1000, 200);
    const LDHUD::FDeathTimelineView Chart = LDHUD::DeathTimeline(Recap, Own, Lobby);
    int64 RawMs = 0;
    for (const FLDRecapControl& Each : Recap.Controls) { RawMs += Each.DurationMs; }
    TestTrue(TEXT("被控总计 counts overlapping controls once"), Chart.bAvailable && RawMs == 5000 && Chart.ControlledMs == 4000);
    TestTrue(TEXT("Sources come by their own controlled time, the smallest beyond the bound left out"), Chart.Sources.Num() == LDHUD::DeathControlSourcesMax
        && Chart.Sources[0].Name == TEXT("阿强") && Chart.Sources[0].Ms == 2000 && Chart.Sources[1].Name == TEXT("老王")
        && Chart.Sources[2].Name == TEXT("monster_rider") && Chart.Sources[2].bCamp && Chart.Sources[2].Ms == 500
        && Chart.Sources[3].Name == TEXT("小周") && Chart.Sources[3].Seconds == TEXT("0.3秒")
        && !Chart.Sources.ContainsByPredicate([](const LDHUD::FDeathControlSource& Each) { return Each.Name == TEXT("小李"); }));
    TestTrue(TEXT("One source's overlapping controls count once and list each kind in order"), Chart.Sources.Num() == LDHUD::DeathControlSourcesMax
        && Chart.Sources[1].Ms == 1500 && Chart.Sources[1].Seconds == TEXT("1.5秒") && Chart.Sources[1].Seat == 0
        && Chart.Sources[1].Kinds == TArray<FString>({TEXT("眩晕"), TEXT("击退")}) && FMath::IsNearlyEqual(Chart.Sources[1].Share, .75f, 1e-4f));
    float BandWidth = 0.f;
    for (const LDHUD::FDeathTimelineSpan& Piece : Chart.Band) { BandWidth += Piece.Width; }
    TestTrue(TEXT("The band covers the controlled time once"), FMath::IsNearlyEqual(BandWidth, 4000.f / 15000.f, 1e-4f));

    // The composition row: the fatal skill, its cards with their copies counted.
    Recap.Lines = {Line(Killer, Source(ELDCombatSourceKind::Learned, TEXT("active_test_fatal")), 5000)};
    Recap.Killer = Killer;
    Recap.FatalSource = Source(ELDCombatSourceKind::Learned, TEXT("active_test_fatal"));
    Recap.FatalCards = {TEXT("card_test_a"), TEXT("card_test_a"), TEXT("card_test_b")};
    const LDHUD::FDamageListView List = LDHUD::DeathRecap(Recap, Own, Lobby, nullptr);
    TestTrue(TEXT("The fatal cast's composition closes the attacker list"), List.Attackers.Num() == 2 && List.Attackers.Num() == List.Rows.Num()
        && List.Attackers.Last().bComposition && List.Attackers.Last().Name == TEXT("active_test_fatal") && List.Attackers.Last().Tag == TEXT("致命")
        && List.Attackers.Last().Moves == TArray<FString>({TEXT("card_test_a×2"), TEXT("card_test_b")}) && List.Attackers.Last().Recipe.IsEmpty());
    // B4: the recipe those cards completed rides the composition row for the hover callout.
    Recap.FatalRecipe = TEXT("recipe_test_combo");
    const LDHUD::FDamageListView Recipe = LDHUD::DeathRecap(Recap, Own, Lobby, nullptr);
    TestTrue(TEXT("The composition row names the fatal recipe"), Recipe.Attackers.Num() == 2 && Recipe.Attackers.Last().bComposition
        && Recipe.Attackers.Last().Recipe == TEXT("recipe_test_combo") && Recipe.Attackers[0].Recipe.IsEmpty());
    TestTrue(TEXT("The composition row's callout names the fatal skill, recipe and cards once each"), Recipe.Attackers.Last().bCallout
        && Recipe.Attackers.Last().CalloutSkill == TEXT("active_test_fatal") && Recipe.Attackers.Last().CalloutRecipe == TEXT("recipe_test_combo")
        && Recipe.Attackers.Last().CalloutCards == TArray<FString>({TEXT("card_test_a×2"), TEXT("card_test_b")})
        && Recipe.Attackers.Last().CalloutIcons.Num() == 2);

    // B4 死因透视: every contender attacker's main crafted skill (the one that hurt most, basics never) carries its own callout.
    Recap.Lines = {Line(Helper, Source(ELDCombatSourceKind::Learned, TEXT("active_test_main")), 7000),
        Line(Helper, Source(ELDCombatSourceKind::Basic), 9000), Line(Helper, Source(ELDCombatSourceKind::Learned, TEXT("active_test_side")), 2000),
        Line(Killer, Source(ELDCombatSourceKind::Learned, TEXT("active_test_fatal")), 5000), Line(TimelineVictim, Source(ELDCombatSourceKind::Learned, TEXT("active_test_self")), 900)};
    const TArray<TPair<FGuid, FLDCombatSourceRef>> Mains = LDDamageRecap::MainSkills(Recap.Lines, TimelineVictim);
    TestTrue(TEXT("Each contender attacker's main skill, in the lines' order, never the victim's own"), Mains.Num() == 2
        && Mains[0].Key == Helper && Mains[0].Value.DefinitionId == TEXT("active_test_main") && Mains[1].Key == Killer
        && Mains[1].Value.DefinitionId == TEXT("active_test_fatal"));
    FLDRecapBuild HelperBuild;
    HelperBuild.Attacker = Helper;
    HelperBuild.Source = Source(ELDCombatSourceKind::Learned, TEXT("active_test_main"));
    HelperBuild.Cards = {TEXT("card_test_b"), TEXT("card_test_b")};
    HelperBuild.Recipe = TEXT("recipe_test_helper");
    Recap.Builds = {HelperBuild};
    const LDHUD::FDamageListView Builds = LDHUD::DeathRecap(Recap, Own, Lobby, nullptr);
    const int32 HelperRow = Builds.Attackers.IndexOfByPredicate([](const LDHUD::FDeathAttackerRow& Row) { return Row.CalloutSkill == TEXT("active_test_main"); });
    TestTrue(TEXT("A non-fatal attacker row shows its own composition"), Builds.Attackers.IsValidIndex(HelperRow) && !Builds.Attackers[HelperRow].bComposition
        && Builds.Attackers[HelperRow].CalloutRecipe == TEXT("recipe_test_helper")
        && Builds.Attackers[HelperRow].CalloutCards == TArray<FString>({TEXT("card_test_b×2")})
        && LDRecapChain::CalloutRowOf(Builds.Attackers, HelperRow) == HelperRow);
    TArray<LDHUD::FDeathAttackerRow> Hover;
    Hover.AddDefaulted(3);
    Hover[1].bFatal = true;
    Hover[2].bComposition = Hover[2].bFatal = Hover[2].bCallout = true;
    TestTrue(TEXT("The fatal attacker without its own composition shows the fatal one; a plain row shows none"),
        LDRecapChain::CalloutRowOf(Hover, 1) == 2 && LDRecapChain::CalloutRowOf(Hover, 0) == INDEX_NONE
        && LDRecapChain::CalloutRowOf(Hover, 2) == 2 && LDRecapChain::CalloutRowOf(Hover, 5) == INDEX_NONE);
    return true;
}

// P1-E honest ledger: each attacker line carries the health its hits really took (the fatal overkill excluded) and the
// shield they broke; over one death the health adds up to what the dead life had before the window, never to the overkill
// total. Every attacker row draws its twin-lane bar on one scale, and the last hit's attacker gets the 致命 diamond.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapLedgerTest, "Lockdown.Rules.DamageRecap.Ledger",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapLedgerTest::RunTest(const FString& Parameters)
{
    const FLDCombatSourceRef Basic = Source(ELDCombatSourceKind::Basic);
    const FLDCombatSourceRef Bolt = Source(ELDCombatSourceKind::Learned, TEXT("ability_bolt"));
    constexpr int64 HealthBeforeP2 = 50000, ShieldBeforeP2 = 8000;
    TArray<FLDDamageSample> Log;
    // Helper's hit is resisted: 6000 of damage drain all 8000 of the shield. The camp bite takes 20000 of health. The killer's
    // bolt lands 100000 on the last 30000: 70000 of it is overkill.
    LDDamageRecap::Record(Log, Line(Helper, Basic, 6000), TimelineDeath - 10000, TimelineWindow, 6000, HealthBeforeP2, 0, 0, ShieldBeforeP2);
    LDDamageRecap::Record(Log, Line(FGuid(), Basic, 20000, TEXT("monster_low")), TimelineDeath - 5000, TimelineWindow, 0, 30000, 0, 20000, 0);
    LDDamageRecap::Record(Log, Line(Killer, Bolt, 100000), TimelineDeath, TimelineWindow, 0, 0, 0, 30000, 0);
    FLDDeathRecapView Recap;
    Recap.Match = 3;
    Recap.Life = 2;
    Recap.WindowMs = TimelineWindow;
    Recap.Killer = Killer;
    Recap.Assisters = {Helper};
    Recap.MaxHealthP2 = HealthBeforeP2;
    LDDamageRecap::Summarize(Log, TimelineDeath, TimelineWindow, Recap.Lines);
    LDDamageRecap::Timeline(Log, {}, TimelineDeath, TimelineWindow, TimelineVictim, Recap.Assisters, Recap.Hits, Recap.Controls);
    int64 DamageP2 = 0, HealthLostP2 = 0, ShieldBrokenP2 = 0;
    bool bLedger = true;
    for (const FLDDamageLine& Each : Recap.Lines)
    {
        DamageP2 += Each.DamageP2;
        HealthLostP2 += Each.HealthLostP2;
        ShieldBrokenP2 += Each.ShieldBrokenP2;
        bLedger &= Each.HasLedger();
    }
    TestTrue(TEXT("Every summarized line carries its ledger"), bLedger && Recap.Lines.Num() == 3);
    TestEqual(TEXT("The health lost adds up to the health the dead life had, overkill excluded"), HealthLostP2, HealthBeforeP2);
    TestEqual(TEXT("The shield broken adds up to the whole pool, resistance not taken off"), ShieldBrokenP2, ShieldBeforeP2);
    TestTrue(TEXT("The committed damage still counts the overkill"), DamageP2 == 126000 && Recap.Lines.Num() == 3
        && Recap.Lines[0].Contender == Killer && Recap.Lines[0].DamageP2 == 100000 && Recap.Lines[0].HealthLostP2 == 30000);
    FString Error;
    TestTrue(TEXT("A ledgered recap is a valid list"), LDDamageRecap::ValidateLines(Recap.Lines, Error));
    {
        TArray<FLDDamageLine> Bad = Recap.Lines;
        Bad[0].HealthLostP2 = Bad[0].DamageP2 + 1;
        TestFalse(TEXT("More health lost than damage is refused"), LDDamageRecap::ValidateLines(Bad, Error));
        Bad = Recap.Lines;
        Bad[1].ShieldBrokenP2 = -2;
        TestFalse(TEXT("A negative ledger other than unknown is refused"), LDDamageRecap::ValidateLines(Bad, Error));
    }
    {
        // Samples without the pools' amounts (older callers) fall back to the mitigated split of the damage.
        TArray<FLDDamageSample> Plain;
        LDDamageRecap::Record(Plain, Line(Killer, Basic, 5000), TimelineDeath, TimelineWindow, 2000);
        TArray<FLDDamageLine> Lines;
        LDDamageRecap::Summarize(Plain, TimelineDeath, TimelineWindow, Lines);
        TestTrue(TEXT("An unknown ledger reads the shield share and the rest as health"), Lines.Num() == 1
            && Lines[0].ShieldBrokenP2 == 2000 && Lines[0].HealthLostP2 == 3000);
    }

    FLDLobbyView Lobby;
    for (const TPair<FGuid, const TCHAR*>& Each : {TPair<FGuid, const TCHAR*>(TimelineVictim, TEXT("我")),
        TPair<FGuid, const TCHAR*>(Killer, TEXT("老王")), TPair<FGuid, const TCHAR*>(Helper, TEXT("阿强"))})
    {
        FLDLobbyMember& Row = Lobby.Members.AddDefaulted_GetRef();
        Row.ContenderId = Each.Key;
        Row.Name = Each.Value;
    }
    FLDOwnerState Own;
    Own.Match = 3;
    Own.Life = 2;
    Own.ContenderId = TimelineVictim;
    Own.LifePhase = ELDLifePhase::Dead;
    const LDHUD::FDamageListView View = LDHUD::DeathRecap(Recap, Own, Lobby, nullptr);
    TestEqual(TEXT("The tally is what the hits really removed (health lost and shield broken, the fatal overkill excluded)"), View.Heading,
        FString(TEXT("近15秒：实扣血 500 · 破盾 80 · 被控总计 0.0秒")));
    TestEqual(TEXT("That total is exactly the bars' health and shield lanes"), HealthLostP2 + ShieldBrokenP2, int64(58000));
    TestTrue(TEXT("Each row and source amount reads what it broke and really took; the last hit is 致命"), View.Rows.Num() == 3
        && View.Rows[0] == TEXT("老王 300 · 破盾 0 扣血 300 · 【致命】 · ability_bolt 300 · 击杀")
        && View.Rows[1] == FString::Printf(TEXT("monster_low 200 · 破盾 0 扣血 200 · %s 200"), LDTerms::BasicAttack)
        && View.Rows[2] == FString::Printf(TEXT("阿强 80 · 破盾 80 扣血 0 · %s 80 · %s"), LDTerms::BasicAttack, LDTerms::Assist));
    using LDHUD::ERecapNode;
    const auto Find = [](const LDHUD::FRecapChain& Chain, ERecapNode Kind) { return Chain.Nodes.FindByPredicate([Kind](const LDHUD::FRecapNode& Node) { return Node.Kind == Kind; }); };
    TestTrue(TEXT("Every attacker row draws its bar right after its total"), View.Chains.Num() == 3
        && View.Chains[0].Nodes.Num() == 7 && View.Chains[0].Nodes[2].Kind == ERecapNode::Ledger && View.Chains[0].Nodes[2].Link == LDHUD::ERecapLink::Gap
        && View.Chains[1].Nodes[2].Kind == ERecapNode::Ledger && View.Chains[2].Nodes[2].Kind == ERecapNode::Ledger);
    TestTrue(TEXT("The 致命 diamond sits beside the last hit's bar, on no other row"), View.Chains.Num() == 3
        && View.Chains[0].Nodes[3].Kind == ERecapNode::Fatal && View.Chains[0].Nodes[3].Link == LDHUD::ERecapLink::None
        && !Find(View.Chains[1], ERecapNode::Fatal) && !Find(View.Chains[2], ERecapNode::Fatal));
    float HealthShares = 0.f;
    for (const LDHUD::FRecapChain& Chain : View.Chains) { if (const LDHUD::FRecapNode* Bar = Find(Chain, ERecapNode::Ledger)) { HealthShares += Bar->HealthShare; } }
    TestTrue(TEXT("Both lanes share one scale: the red lanes fill the life once, the cyan lane is the broken pool"), View.Chains.Num() == 3
        && FMath::IsNearlyEqual(HealthShares, 1.f, 1e-4f) && FMath::IsNearlyEqual(View.Chains[0].Nodes[2].HealthShare, .6f, 1e-4f)
        && FMath::IsNearlyEqual(View.Chains[0].Nodes[2].ShieldShare, 0.f) && FMath::IsNearlyEqual(View.Chains[2].Nodes[2].ShieldShare, .16f, 1e-4f)
        && FMath::IsNearlyEqual(View.Chains[2].Nodes[2].HealthShare, 0.f));
    FLDDeathRecapView Legacy = Recap;
    for (FLDDamageLine& Each : Legacy.Lines) { Each.HealthLostP2 = Each.ShieldBrokenP2 = -1; }
    const LDHUD::FDamageListView Old = LDHUD::DeathRecap(Legacy, Own, Lobby, nullptr);
    TestTrue(TEXT("Without a ledger the rows keep their plain form and draw no bar"), Old.Chains.Num() == 3
        && !Find(Old.Chains[0], ERecapNode::Ledger) && !Find(Old.Chains[0], ERecapNode::Fatal) && Old.Heading == TEXT("近 15 秒　承受 1260　护盾吸收 60"));
    return true;
}

// 终局技能输出: a contender's damage counts for the slot of the skill that dealt it. A delivery swap keeps the slot (the
// crafted row's slot, never the delivery), a card on a skill counts for that skill's slot, and basic attacks, the dash, body
// cards, a card split over two slots or one no longer installed count as 普/他. Only another contender's loss counts (health
// lost plus shield drained), and the final field's bucket takes the final field's hits alone.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapSkillSlotsTest, "Lockdown.Rules.DamageRecap.SkillSlots",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapSkillSlotsTest::RunTest(const FString& Parameters)
{
    FLDDemoContentDefinitions Content;
    const auto Ability = [&Content](const TCHAR* Id, ELDDemoAbilityId Native)
    {
        FLDDemoAbilityDefinition& Row = Content.Abilities.AddDefaulted_GetRef();
        Row.Id = Id;
        Row.NativeId = uint8(Native);
    };
    Ability(TEXT("craft_q_ground"), ELDDemoAbilityId::CraftQGround);
    Ability(TEXT("craft_q_targeted"), ELDDemoAbilityId::CraftQTargeted);
    Ability(TEXT("craft_w_self"), ELDDemoAbilityId::CraftWSelf);
    Ability(TEXT("craft_e_directional"), ELDDemoAbilityId::CraftEDirectional);
    const auto Learn = [](FLDBuildProjectionInput& Build, const TCHAR* Id, ELDCombatEntry Entry)
    {
        FLDLearnedActiveValue& Row = Build.Actives.AddDefaulted_GetRef();
        Row.AbilityId = Id;
        Row.Entry = Entry;
    };
    const auto Install = [](FLDBuildProjectionInput& Build, const TCHAR* Card, ELDCardTargetKind Kind, const TCHAR* On = nullptr)
    {
        FLDInstalledCardValue& Row = Build.Cards.AddDefaulted_GetRef();
        Row.CardId = Card;
        Row.Serial = uint16(Build.Cards.Num());
        Row.TargetKind = Kind;
        if (On) { Row.Active = On; }
    };
    FLDBuildProjectionInput Before;
    Learn(Before, TEXT("craft_q_ground"), ELDCombatEntry::Q);
    Learn(Before, TEXT("craft_w_self"), ELDCombatEntry::W);
    Learn(Before, TEXT("craft_e_directional"), ELDCombatEntry::E);
    Install(Before, TEXT("card_encore"), ELDCardTargetKind::Skill, TEXT("craft_q_ground"));
    Install(Before, TEXT("card_hang_on"), ELDCardTargetKind::Body);
    Install(Before, TEXT("card_split"), ELDCardTargetKind::Skill, TEXT("craft_w_self"));
    Install(Before, TEXT("card_split"), ELDCardTargetKind::Skill, TEXT("craft_e_directional"));
    const FLDCombatSourceRef QGround = Source(ELDCombatSourceKind::Learned, TEXT("craft_q_ground"));
    const FLDCombatSourceRef QTargeted = Source(ELDCombatSourceKind::Learned, TEXT("craft_q_targeted"));
    const FLDCombatSourceRef Encore = Source(ELDCombatSourceKind::Card, TEXT("card_encore"));
    using LDDamageRecap::SkillSlotOf;
    using LDDamageRecap::SlotOther;
    TestTrue(TEXT("Each learned skill counts for its own entry"), SkillSlotOf(QGround, Before, Content) == 0
        && SkillSlotOf(Source(ELDCombatSourceKind::Learned, TEXT("craft_w_self")), Before, Content) == 1
        && SkillSlotOf(Source(ELDCombatSourceKind::Learned, TEXT("craft_e_directional")), Before, Content) == 2);
    TestTrue(TEXT("A card on a skill counts for that skill's slot"), SkillSlotOf(Encore, Before, Content) == 0);
    TestTrue(TEXT("Basic attacks, the dash, a body card, a card on two slots, an uninstalled card and an unknown skill are 普/他"),
        SkillSlotOf(Source(ELDCombatSourceKind::Basic), Before, Content) == SlotOther
        && SkillSlotOf(Source(ELDCombatSourceKind::Innate, TEXT("dash")), Before, Content) == SlotOther
        && SkillSlotOf(Source(ELDCombatSourceKind::Card, TEXT("card_hang_on")), Before, Content) == SlotOther
        && SkillSlotOf(Source(ELDCombatSourceKind::Card, TEXT("card_split")), Before, Content) == SlotOther
        && SkillSlotOf(Source(ELDCombatSourceKind::Card, TEXT("card_gone")), Before, Content) == SlotOther
        && SkillSlotOf(Source(ELDCombatSourceKind::Learned, TEXT("ability_bolt")), Before, Content) == SlotOther
        && SkillSlotOf(FLDCombatSourceRef(), Before, Content) == SlotOther);
    // The Q delivery is swapped mid-match and its card moves with it: the new delivery, the old one's lingering hits and the
    // card all stay one Q.
    FLDBuildProjectionInput After = Before;
    After.Actives[0].AbilityId = TEXT("craft_q_targeted");
    After.Cards[0].Active = TEXT("craft_q_targeted");
    TestTrue(TEXT("A delivery swap keeps every Q hit on Q"), SkillSlotOf(QTargeted, After, Content) == 0
        && SkillSlotOf(QGround, After, Content) == 0 && SkillSlotOf(Encore, After, Content) == 0);

    LDDamageRecap::FSlotDamage Damage;
    TestTrue(TEXT("A Q hit before the final field counts for the match"),
        LDDamageRecap::AddSlotDamage(Damage, SkillSlotOf(QGround, Before, Content), true, false, 30000, 10000));
    TestFalse(TEXT("A camp member's loss is no damage to players"), LDDamageRecap::AddSlotDamage(Damage, 0, false, true, 50000, 0));
    TestFalse(TEXT("A hit that took nothing counts nothing"), LDDamageRecap::AddSlotDamage(Damage, 1, true, true, 0, 0));
    LDDamageRecap::AddSlotDamage(Damage, SkillSlotOf(QTargeted, After, Content), true, true, 20000, 0);
    LDDamageRecap::AddSlotDamage(Damage, SkillSlotOf(Encore, After, Content), true, true, 5000, 0);
    LDDamageRecap::AddSlotDamage(Damage, 1, true, true, 12000, 3000);
    LDDamageRecap::AddSlotDamage(Damage, SkillSlotOf(Source(ELDCombatSourceKind::Basic), After, Content), true, true, 8000, 0);
    TestTrue(TEXT("The final field holds its own hits only, one Q row across the swap"), Damage.FinalP2[0] == 25000
        && Damage.FinalP2[1] == 15000 && Damage.FinalP2[2] == 0 && Damage.FinalP2[SlotOther] == 8000);
    TestTrue(TEXT("The match holds every hit on a contender, health lost plus shield drained"), Damage.MatchP2[0] == 65000
        && Damage.MatchP2[1] == 15000 && Damage.MatchP2[2] == 0 && Damage.MatchP2[SlotOther] == 8000);

    FLDSeatDamageView Seat;
    Seat.Contender = Killer;
    Seat.bAvailable = true;
    LDDamageRecap::WriteSlotDamage(Damage, Seat);
    FString Error;
    TestTrue(TEXT("The seat carries both spans, Q to 普/他"), LDDamageRecap::ValidateSlotDamage(Seat, Error)
        && Seat.SlotFinalP2.Num() == LDDamageRecap::SkillSlots && Seat.SlotMatchP2.Num() == LDDamageRecap::SkillSlots
        && Seat.SlotFinalP2[0] == 25000 && Seat.SlotMatchP2[0] == 65000);
    FLDSeatDamageView Bad = Seat;
    Bad.SlotFinalP2[1] = Bad.SlotMatchP2[1] + 1;
    TestFalse(TEXT("A final field above the match is refused"), LDDamageRecap::ValidateSlotDamage(Bad, Error));
    Bad = Seat;
    Bad.SlotMatchP2.SetNum(LDDamageRecap::SkillSlots - 1);
    TestFalse(TEXT("A slot list of another length is refused"), LDDamageRecap::ValidateSlotDamage(Bad, Error));
    Bad = Seat;
    Bad.bAvailable = false;
    TestFalse(TEXT("A seat without a statistic carries no slot damage"), LDDamageRecap::ValidateSlotDamage(Bad, Error));
    return true;
}

// 终局技能输出 on the results page: every seat reads the final field's slot damage, Q / W / E / 普/他 always in place with its
// figure and its share of the seat's own total; a page whose final field saw no damage reads the whole match and says so.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDamageRecapSkillSlotPageTest, "Lockdown.Rules.DamageRecap.SkillSlotPage",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDamageRecapSkillSlotPageTest::RunTest(const FString& Parameters)
{
    TestEqual(TEXT("Below ten thousand the figure is grouped by thousands"), ULDResultReport::SkillDamageText(428000, 428.f / 820.f),
        FString(TEXT("4,280 · 52%")));
    TestEqual(TEXT("From ten thousand it reads in thousands"), ULDResultReport::SkillDamageText(1240000, .61f), FString(TEXT("12.4k · 61%")));
    TestEqual(TEXT("A slot that dealt nothing reads 0 · 0%"), ULDResultReport::SkillDamageText(0, 0.f), FString(TEXT("0 · 0%")));
    TestEqual(TEXT("A small figure stays whole"), ULDResultReport::SkillDamageText(92000, 92.f / 820.f), FString(TEXT("920 · 11%")));

    const FGuid Me(0xD7, 0, 0, 2), Rival(0xD7, 0, 0, 3);
    FLDResultView Result;
    Result.Generation = 4;
    Result.ResultId = FGuid(0xD7, 0, 0, 1);
    Result.Rows.AddDefaulted_GetRef().ContenderId = Me;
    Result.Rows.AddDefaulted_GetRef().ContenderId = Rival;
    const auto Seat = [](const FGuid& Id, const TArray<int64>& FinalP2, const TArray<int64>& MatchP2)
    {
        FLDSeatDamageView Out;
        Out.Contender = Id;
        Out.bAvailable = true;
        Out.SlotFinalP2 = FinalP2;
        Out.SlotMatchP2 = MatchP2;
        return Out;
    };
    FLDDamageSummaryView Summary;
    Summary.Match = 4;
    Summary.ResultId = Result.ResultId;
    Summary.Seats = {Seat(Me, {428000, 300000, 92000, 0}, {600000, 400000, 92000, 50000}), Seat(Rival, {0, 0, 0, 0}, {10000, 0, 0, 0})};
    ULDResultReport::FSkillDamage Mine = ULDResultReport::SkillDamageOf(Summary, Result, Me);
    TestTrue(TEXT("The final field's slots, each with its share of the seat's own total"), Mine.bAvailable && !Mine.bWholeMatch
        && Mine.TotalP2 == 820000 && Mine.P2[0] == 428000 && Mine.P2[3] == 0
        && ULDResultReport::SkillDamageText(Mine.P2[0], Mine.Share[0]) == TEXT("4,280 · 52%")
        && ULDResultReport::SkillDamageText(Mine.P2[1], Mine.Share[1]) == TEXT("3,000 · 37%")
        && ULDResultReport::SkillDamageText(Mine.P2[3], Mine.Share[3]) == TEXT("0 · 0%"));
    const ULDResultReport::FSkillDamage Theirs = ULDResultReport::SkillDamageOf(Summary, Result, Rival);
    TestTrue(TEXT("B6: the leading slot gets the gold edge, a seat that dealt nothing none"), ULDResultReport::TopSkillSlot(Mine) == 0
        && ULDResultReport::TopSkillSlot(Theirs) == INDEX_NONE && ULDResultReport::SkillRollIn(ULDResultReport::SkillRollSeconds) == 1.f
        && ULDResultReport::SkillRollIn(ULDResultReport::SkillRollSeconds * .5f) < 1.f);
    TestTrue(TEXT("A seat without final damage still reads the final field, all at zero"), Theirs.bAvailable && !Theirs.bWholeMatch
        && Theirs.TotalP2 == 0 && Theirs.P2[0] == 0 && Theirs.Share[0] == 0.f);
    FString Title, Subtitle;
    ULDResultReport::SkillDamageHeading(Mine.bWholeMatch, Title, Subtitle);
    TestTrue(TEXT("The final field's panel says so"), Title == TEXT("终局技能输出 · Q / W / E") && Subtitle == TEXT("终局技能伤害"));
    ULDResultReport* Page = NewObject<ULDResultReport>();
    Page->Present(Result, Me, Summary, nullptr);
    ULDResultReport::FSkillDamage Shown;
    TestTrue(TEXT("The page holds the same slots for the own and the compared seat"), Page->SkillsOf(Me, Shown) && Shown.TotalP2 == 820000
        && Page->Compared() == Rival && Page->SkillsOf(Rival, Shown) && Shown.TotalP2 == 0);

    // Nobody dealt damage on the final field (it ended before, a host stop): the whole match, labelled honestly.
    FLDDamageSummaryView Early = Summary;
    Early.Seats = {Seat(Me, {0, 0, 0, 0}, {1240000, 0, 0, 0}), Seat(Rival, {0, 0, 0, 0}, {0, 0, 0, 0})};
    Mine = ULDResultReport::SkillDamageOf(Early, Result, Me);
    TestTrue(TEXT("Without final damage the page falls back to the whole match"), Mine.bAvailable && Mine.bWholeMatch
        && ULDResultReport::SkillDamageText(Mine.P2[0], Mine.Share[0]) == TEXT("12.4k · 100%"));
    TestTrue(TEXT("Every seat of that page reads the whole match"), ULDResultReport::SkillDamageOf(Early, Result, Rival).bWholeMatch);
    ULDResultReport::SkillDamageHeading(Mine.bWholeMatch, Title, Subtitle);
    TestTrue(TEXT("The fallback is named the whole match"), Title == TEXT("整局技能输出 · Q / W / E") && Subtitle == TEXT("整局技能伤害"));
    FLDDamageSummaryView Quiet = Summary;
    Quiet.Seats = {Seat(Me, {0, 0, 0, 0}, {0, 0, 0, 0})};
    TestFalse(TEXT("A match without any damage to players keeps the final field's label"),
        ULDResultReport::SkillDamageOf(Quiet, Result, Me).bWholeMatch);

    FLDResultView Other = Result;
    Other.ResultId = FGuid(0xD7, 0, 0, 9);
    TestFalse(TEXT("Another result's summary is not available"), ULDResultReport::SkillDamageOf(Summary, Other, Me).bAvailable);
    FLDDamageSummaryView Bare = Summary;
    Bare.Seats[0].SlotFinalP2.Reset();
    Bare.Seats[0].SlotMatchP2.Reset();
    TestFalse(TEXT("A seat without slot damage is not available, never zeros"), ULDResultReport::SkillDamageOf(Bare, Result, Me).bAvailable);
    return true;
}
}

#endif
