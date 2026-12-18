#include "UI/LDWorldLabels.h"
#include "Character/LDCharacter.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDTerms.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDemoContentIds.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Vision/LDViewTypes.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "LDTestApprovedDisplay.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace
{
// A private table id keeps the fixture away from the real DemoContent display table and the HUD rules fixture. Its names
// are the approved catalog's (#111), so expectations read them through WorldLabelName instead of repeating them.
const FName WorldLabelFixtureTable(TEXT("LDWorldLabelsDisplayFixture"));
const TCHAR* const WorldLabelFixtureIds[]={TEXT("root"),TEXT("shield"),TEXT("respawn_protection"),TEXT("camp_returning"),TEXT("monster_scavenger"),TEXT("monster_guardian")};
TMap<FString,FString> WorldLabelFixtureNames;
FString WorldLabelName(const TCHAR* Id)
{
    const FString* Name=WorldLabelFixtureNames.Find(Id);
    return Name?*Name:FString(Id);
}
FLDDemoContentDefinitions WorldLabelFixtureContent()
{
    FLDDemoContentDefinitions Content;
    for(const TCHAR* Id:WorldLabelFixtureIds)
    {FLDDemoDisplayDefinition Display;Display.Id=Id;Display.Namespace=WorldLabelFixtureTable.ToString();Display.NameKey=FString(Id)+TEXT(".name");Display.DescriptionKey=FString(Id)+TEXT(".description");Content.Display.Add(Display);}
    FLDDemoMonsterDefinition Scavenger;Scavenger.Id=TEXT("monster_scavenger");Scavenger.NativeId=uint8(ELDDemoMonsterId::MonsterScavenger);Content.Monsters.Add(Scavenger);
    FLDDemoMonsterDefinition Guardian;Guardian.Id=TEXT("monster_guardian");Guardian.NativeId=uint8(ELDDemoMonsterId::MonsterGuardian);Content.Monsters.Add(Guardian);
    return Content;
}
bool WorldLabelRegisterFixtureTable(FAutomationTestBase& Test)
{
    if(!LDTestApprovedDisplay::Names(Test,WorldLabelFixtureNames)){return false;}
    FStringTableRef Table=FStringTable::NewStringTable();Table->SetNamespace(WorldLabelFixtureTable.ToString());
    for(const TCHAR* Id:WorldLabelFixtureIds)
    {
        const FString* Name=WorldLabelFixtureNames.Find(Id);
        if(!Name){Test.AddError(FString::Printf(TEXT("The approved catalog has no display name for %s."),Id));return false;}
        const FString Key=FString(Id)+TEXT(".name");
        // Development game targets also compile these tests; only editor builds have the dev-notes overload.
#if WITH_EDITORONLY_DATA
        Table->SetSourceString(FTextKey(*Key),*Name,FString());
#else
        Table->SetSourceString(FTextKey(*Key),*Name);
#endif
    }
    FStringTableRegistry::Get().RegisterStringTable(WorldLabelFixtureTable,Table);
    return true;
}
FLDObservedStatus WorldLabelStatus(ELDDemoStatusId Id,int64 ExpiresAtServerMs,uint8 Stacks=1)
{FLDObservedStatus Status;Status.StatusId=uint8(Id);Status.ExpiresAtServerMs=ExpiresAtServerMs;Status.Stacks=Stacks;return Status;}
// A visible rival with every target-card field set, so any leak into the label would show.
FLDObservedUnitView WorldLabelRival()
{
    FLDObservedUnitView Unit;Unit.Handle=FGuid::NewGuid();Unit.ObservationEpoch=3;Unit.StateRevision=1;Unit.Kind=ELDObservedUnitKind::Contender;
    Unit.AuthorizedFieldMask=LDObservation::ContenderFields;Unit.Presentation=2;Unit.ContenderId=FGuid::NewGuid();Unit.Level=7;
    Unit.Health.CurrentP2=45001;Unit.Health.MaxP2=60000;Unit.MomentumBar=153;
    return Unit;
}
FLDObservedUnitView WorldLabelCampMember(ELDDemoMonsterId Creature)
{
    FLDObservedUnitView Unit;Unit.Handle=FGuid::NewGuid();Unit.ObservationEpoch=4;Unit.StateRevision=1;Unit.Kind=ELDObservedUnitKind::CampMember;
    Unit.AuthorizedFieldMask=LDObservation::CampFields;Unit.CreatureId=uint8(Creature);Unit.Health.CurrentP2=100;Unit.Health.MaxP2=200;
    return Unit;
}
// Every label field, so a test tells an unchanged label from one that changed.
bool WorldLabelSame(const LDWorldLabels::FLabel& A,const LDWorldLabels::FLabel& B)
{
    return A.Name.Equals(B.Name,ESearchCase::CaseSensitive)&&A.Status.Equals(B.Status,ESearchCase::CaseSensitive)&&A.bContender==B.bContender
        &&A.Presentation==B.Presentation&&A.CreatureId==B.CreatureId&&A.Level==B.Level&&A.bHealth==B.bHealth&&A.HealthFraction==B.HealthFraction&&A.bShield==B.bShield;
}
// The local owner alive in public match 5, life 2, and its own combat projection of that life with a body.
FLDOwnerState WorldLabelOwner()
{FLDOwnerState Own;Own.Match=5;Own.Life=2;Own.LifePhase=ELDLifePhase::Alive;return Own;}
FLDCombatOwnerView WorldLabelOwnCombat()
{
    FLDCombatOwnerView Combat;Combat.Generation=5;Combat.Life=2;Combat.bHasBody=true;
    Combat.HPP2=30000;Combat.MaxHPP2=60000;Combat.MomentumP2=5000;Combat.MaxMomentumP2=20000;
    return Combat;
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsContenderNameTest,"Lockdown.Rules.WorldLabels.ContenderName",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsContenderNameTest::RunTest(const FString& Parameters)
{
    if(!WorldLabelRegisterFixtureTable(*this)){return false;}
    ON_SCOPE_EXIT{FStringTableRegistry::Get().UnregisterStringTable(WorldLabelFixtureTable);};
    const FLDDemoContentDefinitions Content=WorldLabelFixtureContent();
    const FLDObservedUnitView Rival=WorldLabelRival();
    FLDLobbyView Lobby;FLDLobbyMember Member;Member.ContenderId=Rival.ContenderId;Member.Name=TEXT("玩家甲");Lobby.Members.Add(Member);
    const LDWorldLabels::FLabel Listed=LDWorldLabels::Build(Rival,LDHUD::RosterName(Lobby,Rival.ContenderId),&Content,10.);
    TestEqualSensitive(TEXT("A visible contender is labelled with its public roster name"),Listed.Name,FString(TEXT("玩家甲")));
    TestTrue(TEXT("A contender label keeps its presentation key for the identity tint and no creature"),Listed.bContender&&Listed.Presentation==Rival.Presentation&&Listed.CreatureId==0);
    TestTrue(TEXT("Without public statuses there is no status line, not a filler"),Listed.Status.IsEmpty());
    FLDObservedUnitView Unlisted=WorldLabelRival();Unlisted.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::RespawnProtection,12000));
    const FString Roster=LDHUD::RosterName(Lobby,Unlisted.ContenderId);
    const LDWorldLabels::FLabel Missing=LDWorldLabels::Build(Unlisted,Roster,&Content,10.);
    TestTrue(TEXT("A contender the public roster does not list gets an empty name, never an invented or placeholder one"),Roster.IsEmpty()&&Missing.Name.IsEmpty()&&Missing.bContender);
    TestEqualSensitive(TEXT("The unlisted contender's public statuses are still labelled"),Missing.Status,WorldLabelName(TEXT("respawn_protection"))+TEXT(" 2.0 秒"));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsCampMemberNameTest,"Lockdown.Rules.WorldLabels.CampMemberName",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsCampMemberNameTest::RunTest(const FString& Parameters)
{
    if(!WorldLabelRegisterFixtureTable(*this)){return false;}
    ON_SCOPE_EXIT{FStringTableRegistry::Get().UnregisterStringTable(WorldLabelFixtureTable);};
    const FLDDemoContentDefinitions Content=WorldLabelFixtureContent();
    const LDWorldLabels::FLabel Teacher=LDWorldLabels::Build(WorldLabelCampMember(ELDDemoMonsterId::MonsterGuardian),TEXT("玩家甲"),&Content,0.);
    TestEqualSensitive(TEXT("A camp member is labelled with its approved display name, never a roster name"),Teacher.Name,WorldLabelName(TEXT("monster_guardian")));
    TestTrue(TEXT("A camp member label carries its creature and no contender tint"),!Teacher.bContender&&Teacher.CreatureId==uint8(ELDDemoMonsterId::MonsterGuardian)&&Teacher.Presentation==0);
    TestEqualSensitive(TEXT("The low tier has its own approved display name"),LDWorldLabels::Build(WorldLabelCampMember(ELDDemoMonsterId::MonsterScavenger),FString(),&Content,0.).Name,WorldLabelName(TEXT("monster_scavenger")));
    const uint8 Unapproved=9;
    FLDObservedUnitView Unknown=WorldLabelCampMember(ELDDemoMonsterId::MonsterGuardian);Unknown.CreatureId=Unapproved;
    const FString UnknownName=LDWorldLabels::Build(Unknown,FString(),&Content,0.).Name;
    TestTrue(TEXT("An unapproved creature reads as the HUD reports it, never as a guessed approved name"),
        UnknownName==LDHUD::CreatureName(&Content,Unapproved)&&!UnknownName.IsEmpty()&&UnknownName!=WorldLabelName(TEXT("monster_guardian"))&&UnknownName!=WorldLabelName(TEXT("monster_scavenger")));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsStatusLineTest,"Lockdown.Rules.WorldLabels.StatusLine",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsStatusLineTest::RunTest(const FString& Parameters)
{
    if(!WorldLabelRegisterFixtureTable(*this)){return false;}
    ON_SCOPE_EXIT{FStringTableRegistry::Get().UnregisterStringTable(WorldLabelFixtureTable);};
    const FLDDemoContentDefinitions Content=WorldLabelFixtureContent();
    auto Status=[&Content](const FLDObservedUnitView& Unit,double SampledAtServerSec){return LDWorldLabels::Build(Unit,TEXT("玩家甲"),&Content,SampledAtServerSec).Status;};
    FLDObservedUnitView Rival=WorldLabelRival();Rival.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::RespawnProtection,11401));
    TestEqualSensitive(TEXT("Respawn protection shows its remaining time rounded up to a tenth"),Status(Rival,10.),WorldLabelName(TEXT("respawn_protection"))+TEXT(" 1.5 秒"));
    Rival.Statuses[0].ExpiresAtServerMs=11400;
    TestEqualSensitive(TEXT("An exact tenth is not rounded further"),Status(Rival,10.),WorldLabelName(TEXT("respawn_protection"))+TEXT(" 1.4 秒"));
    Rival.Statuses[0].ExpiresAtServerMs=10001;
    TestEqualSensitive(TEXT("A live protection never reads zero"),Status(Rival,10.),WorldLabelName(TEXT("respawn_protection"))+TEXT(" 0.1 秒"));
    Rival.Statuses[0].ExpiresAtServerMs=11500;
    TestEqualSensitive(TEXT("The remainder counts from the frame's own authority sample"),Status(Rival,10.25),WorldLabelName(TEXT("respawn_protection"))+TEXT(" 1.3 秒"));
    FLDObservedUnitView Mixed=WorldLabelRival();
    Mixed.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::Root,12500));
    Mixed.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::Shield,11000,2));
    Mixed.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::RespawnProtection,11401));
    const FString MixedLine=Status(Mixed,10.);
    TestEqualSensitive(TEXT("Public statuses keep frame order with approved names, stacks and remaining time"),MixedLine,WorldLabelName(TEXT("root"))+TEXT(" 2.5 秒 · ")+WorldLabelName(TEXT("shield"))+TEXT(" ×2 1.0 秒 · ")+WorldLabelName(TEXT("respawn_protection"))+TEXT(" 1.5 秒"));
    TestEqualSensitive(TEXT("The label reads exactly like the target card's status line"),TEXT("状态：")+MixedLine,LDHUD::ObservedCard(Mixed,TEXT("玩家甲"),&Content,10.).Statuses);
    const LDWorldLabels::FLabel MixedLabel=LDWorldLabels::Build(Mixed,TEXT("玩家甲"),&Content,10.);
    FString Joined;for(const LDWorldLabels::FLabel::FStatusPart& Part:MixedLabel.StatusParts){Joined+=(Joined.IsEmpty()?TEXT(""):TEXT(" · "))+Part.Text;}
    TestTrue(TEXT("Coloured status parts are the line's own parts, each with its status, in frame order"),Joined==MixedLine&&MixedLabel.StatusParts.Num()==3
        &&MixedLabel.StatusParts[0].StatusId==uint8(ELDDemoStatusId::Root)&&MixedLabel.StatusParts[1].StatusId==uint8(ELDDemoStatusId::Shield)
        &&MixedLabel.StatusParts[2].StatusId==uint8(ELDDemoStatusId::RespawnProtection));
    FLDObservedUnitView Camp=WorldLabelCampMember(ELDDemoMonsterId::MonsterScavenger);Camp.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::CampReturning,0));
    TestEqualSensitive(TEXT("An untimed status shows just its approved name"),Status(Camp,10.),WorldLabelName(TEXT("camp_returning")));
    Camp.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::Root,10800));
    TestEqualSensitive(TEXT("Untimed and timed statuses share one line in frame order"),Status(Camp,10.),WorldLabelName(TEXT("camp_returning"))+TEXT(" · ")+WorldLabelName(TEXT("root"))+TEXT(" 0.8 秒"));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsWhitelistTest,"Lockdown.Rules.WorldLabels.Whitelist",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsWhitelistTest::RunTest(const FString& Parameters)
{
    if(!WorldLabelRegisterFixtureTable(*this)){return false;}
    ON_SCOPE_EXIT{FStringTableRegistry::Get().UnregisterStringTable(WorldLabelFixtureTable);};
    const FLDDemoContentDefinitions Content=WorldLabelFixtureContent();
    FLDObservedUnitView Rival=WorldLabelRival();Rival.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::Root,12500));
    const LDWorldLabels::FLabel Label=LDWorldLabels::Build(Rival,TEXT("玩家甲"),&Content,10.);
    const FString Shown=Label.Name+TEXT("\n")+Label.Status;
    TestEqualSensitive(TEXT("A label's text is the name and the public statuses only"),Shown,TEXT("玩家甲\n")+WorldLabelName(TEXT("root"))+TEXT(" 2.5 秒"));
    for(const TCHAR* Private:{TEXT("等级"),LDTerms::Health,LDTerms::Momentum,TEXT("空槽"),TEXT("451"),TEXT("600"),TEXT("120"),TEXT("200"),LDTerms::Experience,TEXT("冷却"),TEXT("技能")})
    {TestFalse(FString::Printf(TEXT("A world label shows no non-whitelisted field: %s"),Private),Shown.Contains(Private,ESearchCase::CaseSensitive));}
    TestTrue(TEXT("Beside its text a label carries only the level, the health fraction and shield presence"),
        Label.Level==7&&Label.bHealth&&Label.HealthFraction==float(45001./60000.)&&!Label.bShield);
    // Everything outside the label's subset changes: momentum, pose, observation identity and a stray creature id
    // on a contender. None of it may reach the label.
    FLDObservedUnitView Changed=Rival;
    Changed.Handle=FGuid::NewGuid();Changed.ObservationEpoch=9;Changed.StateRevision=77;
    Changed.MomentumBar=0;
    Changed.FeetCm=FVector(1234,-567,89);Changed.Facing=4321;Changed.CreatureId=uint8(ELDDemoMonsterId::MonsterGuardian);
    TestTrue(TEXT("Fields outside the label never change it"),WorldLabelSame(LDWorldLabels::Build(Changed,TEXT("玩家甲"),&Content,10.),Label)&&Label.CreatureId==0);
    // Level and health are in the subset: each changes exactly its own label field and nothing else.
    FLDObservedUnitView Grown=Rival;Grown.Level=10;
    LDWorldLabels::FLabel Expected=Label;Expected.Level=10;
    TestTrue(TEXT("A new level changes only the label's level"),WorldLabelSame(LDWorldLabels::Build(Grown,TEXT("玩家甲"),&Content,10.),Expected));
    FLDObservedUnitView Hurt=Rival;Hurt.Health.CurrentP2=1;Hurt.Health.MaxP2=99999;
    Expected=Label;Expected.HealthFraction=float(1./99999.);
    TestTrue(TEXT("New health changes only the label's health fraction"),WorldLabelSame(LDWorldLabels::Build(Hurt,TEXT("玩家甲"),&Content,10.),Expected));
    FLDObservedUnitView Camp=WorldLabelCampMember(ELDDemoMonsterId::MonsterGuardian);Camp.Presentation=3;Camp.ContenderId=Rival.ContenderId;Camp.Level=5;
    const LDWorldLabels::FLabel CampLabel=LDWorldLabels::Build(Camp,TEXT("玩家甲"),&Content,10.);
    TestTrue(TEXT("A camp member never takes a contender's name, tint or level"),CampLabel.Name==WorldLabelName(TEXT("monster_guardian"))&&CampLabel.Presentation==0&&CampLabel.Level==0&&!CampLabel.bContender);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsHealthBarTest,"Lockdown.Rules.WorldLabels.HealthBar",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsHealthBarTest::RunTest(const FString& Parameters)
{
    if(!WorldLabelRegisterFixtureTable(*this)){return false;}
    ON_SCOPE_EXIT{FStringTableRegistry::Get().UnregisterStringTable(WorldLabelFixtureTable);};
    const FLDDemoContentDefinitions Content=WorldLabelFixtureContent();
    auto Labelled=[&Content](const FLDObservedUnitView& Unit){return LDWorldLabels::Build(Unit,TEXT("玩家甲"),&Content,10.);};
    FLDObservedUnitView Rival=WorldLabelRival();Rival.Health.CurrentP2=15000;Rival.Health.MaxP2=60000;
    const LDWorldLabels::FLabel Quarter=Labelled(Rival);
    TestTrue(TEXT("A visible contender has a health bar and its level"),Quarter.bHealth&&Quarter.Level==7);
    TestEqual(TEXT("The bar fills current over maximum health"),Quarter.HealthFraction,.25f);
    Rival.Health.CurrentP2=0;
    const LDWorldLabels::FLabel Drained=Labelled(Rival);
    TestTrue(TEXT("Known zero health is an empty bar, not a missing one"),Drained.bHealth&&Drained.HealthFraction==0.f);
    Rival.Health.CurrentP2=70000;
    TestEqual(TEXT("Health above its maximum fills the bar and never overflows it"),Labelled(Rival).HealthFraction,1.f);
    for(const int64 MaxP2:{int64(0),int64(-60000)})
    {
        Rival.Health.CurrentP2=0;Rival.Health.MaxP2=MaxP2;
        const LDWorldLabels::FLabel Unknown=Labelled(Rival);
        TestTrue(FString::Printf(TEXT("A health maximum of %lld draws no bar rather than an empty one"),MaxP2),!Unknown.bHealth&&Unknown.HealthFraction==0.f);
    }
    Rival.Health.CurrentP2=-1;Rival.Health.MaxP2=60000;
    TestFalse(TEXT("A malformed current never reads as an empty bar"),Labelled(Rival).bHealth);
    FLDObservedUnitView Camp=WorldLabelCampMember(ELDDemoMonsterId::MonsterScavenger);Camp.Level=3;
    const LDWorldLabels::FLabel CampLabel=Labelled(Camp);
    TestTrue(TEXT("A camp member gets a health bar but never a level, even a stray one"),CampLabel.bHealth&&CampLabel.Level==0);
    TestEqual(TEXT("A camp member's bar fills current over maximum health"),CampLabel.HealthFraction,.5f);
    FLDObservedUnitView Shielded=WorldLabelRival();Shielded.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::Root,12500));
    TestFalse(TEXT("Another public status is no shield"),Labelled(Shielded).bShield);
    Shielded.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::Shield,11000,2));
    const LDWorldLabels::FLabel Calm=Labelled(Shielded);
    TestTrue(TEXT("The public shield status marks the bar and is still named in the status line"),Calm.bShield&&Calm.Status.Contains(WorldLabelName(TEXT("shield")),ESearchCase::CaseSensitive));
    Camp.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::Shield,0));
    TestTrue(TEXT("A camp member's shield status marks its bar too"),Labelled(Camp).bShield);
    // The public shield bar is the shield's share of the maximum HP (its segment follows the health fill).
    FLDObservedUnitView Thick=WorldLabelRival();Thick.ShieldBar=LDObservation::ShieldBarFull/5;
    TestEqual(TEXT("The shield segment is its share of the maximum HP"),Labelled(Thick).ShieldFraction,float(LDObservation::ShieldBarFull/5)/float(LDObservation::ShieldBarFull));
    TestEqual(TEXT("No shield bar draws no segment"),Labelled(WorldLabelRival()).ShieldFraction,0.f);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsOwnBarsTest,"Lockdown.Rules.WorldLabels.OwnBars",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsOwnBarsTest::RunTest(const FString& Parameters)
{
    const FLDOwnerState Own=WorldLabelOwner();const FLDCombatOwnerView Combat=WorldLabelOwnCombat();
    const LDWorldLabels::FOwnBars Bars=LDWorldLabels::OwnBars(Own,5,Combat);
    TestTrue(TEXT("The own body's bars show for its own current match, life and body"),Bars.bVisible&&Bars.bMomentum);
    TestEqual(TEXT("Health fills its share of the bar"),Bars.Health,.5f);
    TestEqual(TEXT("Without a shield nothing follows the health fill"),Bars.Shield,0.f);
    TestEqual(TEXT("Momentum fills its own bar"),Bars.Momentum,.25f);
    auto Hidden=[](const LDWorldLabels::FOwnBars& Result){return !Result.bVisible&&!Result.bMomentum&&Result.Health==0.f&&Result.Shield==0.f&&Result.Momentum==0.f;};
    FLDCombatOwnerView Stale=Combat;Stale.Life=1;
    TestTrue(TEXT("A projection of an earlier life hides the bars"),Hidden(LDWorldLabels::OwnBars(Own,5,Stale)));
    Stale=Combat;Stale.Generation=4;
    TestTrue(TEXT("A projection of another match hides the bars"),Hidden(LDWorldLabels::OwnBars(Own,5,Stale)));
    TestTrue(TEXT("An owner state of another public match hides the bars"),Hidden(LDWorldLabels::OwnBars(Own,6,Combat)));
    FLDOwnerState Other=Own;Other.Match=0;Stale=Combat;Stale.Generation=0;
    TestTrue(TEXT("Without a public match nothing is current"),Hidden(LDWorldLabels::OwnBars(Other,0,Stale)));
    Other=Own;Other.Life=0;Stale=Combat;Stale.Life=0;
    TestTrue(TEXT("Without a life nothing is current"),Hidden(LDWorldLabels::OwnBars(Other,5,Stale)));
    for(const ELDLifePhase Phase:{ELDLifePhase::Unspawned,ELDLifePhase::Dead,ELDLifePhase::Left})
    {
        Other=Own;Other.LifePhase=Phase;
        TestTrue(FString::Printf(TEXT("Life phase %d hides the bars"),int32(Phase)),Hidden(LDWorldLabels::OwnBars(Other,5,Combat)));
    }
    Stale=Combat;Stale.bHasBody=false;
    TestTrue(TEXT("A life without a body has no bars"),Hidden(LDWorldLabels::OwnBars(Own,5,Stale)));
    for(const int64 MaxHPP2:{int64(0),int64(-1)})
    {
        Stale=Combat;Stale.HPP2=0;Stale.MaxHPP2=MaxHPP2;
        TestTrue(FString::Printf(TEXT("A health maximum of %lld hides the bars instead of drawing them empty"),MaxHPP2),Hidden(LDWorldLabels::OwnBars(Own,5,Stale)));
    }
    Stale=Combat;Stale.HPP2=-1;
    TestTrue(TEXT("A malformed health never reads as an empty bar"),Hidden(LDWorldLabels::OwnBars(Own,5,Stale)));
    FLDCombatOwnerView Shielded=Combat;Shielded.ShieldP2=12000;
    const LDWorldLabels::FOwnBars Appended=LDWorldLabels::OwnBars(Own,5,Shielded);
    TestEqual(TEXT("The shield leaves the health fill as it is"),Appended.Health,.5f);
    TestEqual(TEXT("The shield follows the health fill at its share of the health maximum"),Appended.Shield,.2f);
    Shielded.HPP2=45000;Shielded.ShieldP2=30000;
    const LDWorldLabels::FOwnBars Scaled=LDWorldLabels::OwnBars(Own,5,Shielded);
    TestEqual(TEXT("Health and shield beyond the bar share it in proportion: health"),Scaled.Health,.6f);
    TestEqual(TEXT("Health and shield beyond the bar share it in proportion: shield"),Scaled.Shield,.4f);
    TestEqual(TEXT("Together they fill the bar exactly"),Scaled.Health+Scaled.Shield,1.f);
    Shielded.HPP2=60000;Shielded.ShieldP2=60000;
    const LDWorldLabels::FOwnBars Even=LDWorldLabels::OwnBars(Own,5,Shielded);
    TestTrue(TEXT("Full health with as much shield splits the bar evenly"),Even.Health==.5f&&Even.Shield==.5f);
    FLDCombatOwnerView NoMomentum=Combat;NoMomentum.MomentumP2=0;NoMomentum.MaxMomentumP2=0;
    const LDWorldLabels::FOwnBars HealthOnly=LDWorldLabels::OwnBars(Own,5,NoMomentum);
    TestTrue(TEXT("Without a known momentum maximum the momentum bar is omitted and the health bar stays"),HealthOnly.bVisible&&!HealthOnly.bMomentum&&HealthOnly.Momentum==0.f&&HealthOnly.Health==.5f);
    NoMomentum.MaxMomentumP2=20000;
    const LDWorldLabels::FOwnBars Spent=LDWorldLabels::OwnBars(Own,5,NoMomentum);
    TestTrue(TEXT("Known zero momentum is an empty momentum bar, not a missing one"),Spent.bMomentum&&Spent.Momentum==0.f);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsOwnStatusIconsTest,"Lockdown.Rules.WorldLabels.OwnStatusIcons",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsOwnStatusIconsTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("No status paints no icon"),LDWorldLabels::OwnStatusIconRects(0,100.f,50.f,22.f,3.f,6).IsEmpty());
    const TArray<FSlateRect> Two=LDWorldLabels::OwnStatusIconRects(2,100.f,50.f,22.f,3.f,6);
    TestTrue(TEXT("A short row is centred over the bars and rests on the anchor"),Two.Num()==2
        &&FMath::IsNearlyEqual(Two[0].Left,100.f-23.5f)&&FMath::IsNearlyEqual(Two[1].Right,100.f+23.5f)
        &&Two[0].Bottom==50.f&&Two[0].Top==28.f&&FMath::IsNearlyEqual(Two[1].Left-Two[0].Right,3.f));
    // Eight statuses: a full row of six on the anchor, the other two centred on the row above, never capped.
    const TArray<FSlateRect> Eight=LDWorldLabels::OwnStatusIconRects(8,100.f,50.f,22.f,3.f,6);
    bool bFirstRow=Eight.Num()==8;
    for(int32 Index=0;bFirstRow&&Index<6;++Index){bFirstRow&=Eight[Index].Bottom==50.f;}
    TestTrue(TEXT("The first six fill the bottom row, left to right and centred"),bFirstRow
        &&FMath::IsNearlyEqual(Eight[0].Left,100.f-73.5f)&&FMath::IsNearlyEqual(Eight[5].Right,100.f+73.5f)&&Eight[0].Left<Eight[1].Left);
    TestTrue(TEXT("Further statuses stack upward on a centred row"),Eight[6].Bottom==25.f&&Eight[7].Bottom==25.f
        &&FMath::IsNearlyEqual(Eight[6].Left,100.f-23.5f)&&FMath::IsNearlyEqual(Eight[7].Right,100.f+23.5f));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsSegmentedTrailTest,"Lockdown.Rules.WorldLabels.SegmentedTrail",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsSegmentedTrailTest::RunTest(const FString& Parameters)
{
    // #328 §1.2: 100 HP minor ticks (<3500 HP), 250 HP minor ticks (>=3500 HP), 1000 HP full-height major ticks.
    TArray<LDWorldLabels::FBarTick> Ticks1000,Ticks3200,Ticks4000;
    LDWorldLabels::BuildHealthTicks(100000,100000,0,108.f,Ticks1000);
    int32 Major1000=0;for(const auto& T:Ticks1000){if(T.bMajor){++Major1000;}}
    TestTrue(TEXT("1000 HP fragile unit has 9 minor 100-HP ticks and 0 interior 1000-HP dividers"),Ticks1000.Num()==9&&Major1000==0);

    LDWorldLabels::BuildHealthTicks(320000,320000,0,108.f,Ticks3200);
    int32 Major3200=0;for(const auto& T:Ticks3200){if(T.bMajor){++Major3200;}}
    TestEqual(TEXT("3200 HP bruiser has 3 interior 1000-HP major dividers"),Major3200,3);

    LDWorldLabels::BuildHealthTicks(400000,400000,0,108.f,Ticks4000);
    int32 Major4000=0;for(const auto& T:Ticks4000){if(T.bMajor){++Major4000;}}
    TestTrue(TEXT(">=3500 HP switches minor ticks to 250 HP (15 interior ticks total, 3 major)"),Ticks4000.Num()==15&&Major4000==3);

    // #328 §1.3-§1.4: 120ms white damage hold, 2.4x MaxHP/s smooth decay, >=18% MaxHP shake, heal snap & shield break.
    LDWorldLabels::FBarTrailState Trail;
    LDWorldLabels::AdvanceBarTrail(Trail,100000,100000,20000,0,FGuid(),1.00);
    TestTrue(TEXT("Primed at full HP"),Trail.bPrimed&&FMath::IsNearlyEqual(Trail.TrailHPP2,100000.));

    // Hit breaks 200 shield and drops HP 1000 -> 750 (25% >= 18% MaxHP).
    LDWorldLabels::AdvanceBarTrail(Trail,75000,100000,0,0,FGuid(1,0,0,1),1.05);
    TestNearlyEqual(TEXT("Trail holds PreviousHP during 0..120ms window"),Trail.TrailHPP2,100000.,1e-2);
    TestNearlyEqual(TEXT(">=18% MaxHP drop triggers bar shake"),Trail.LastShakeAtSec,1.05,1e-4);
    TestNearlyEqual(TEXT("Shield >0 -> 0 under damage triggers 6-shard shield break"),Trail.LastShieldBreakAtSec,1.05,1e-4);

    // At +80ms (still <= 120ms): white trail still held at 100000.
    LDWorldLabels::AdvanceBarTrail(Trail,75000,100000,0,0,FGuid(1,0,0,1),1.13);
    TestNearlyEqual(TEXT("Still inside 120ms hold"),Trail.TrailHPP2,100000.,1e-2);

    // At 1.18s (0.01s after the 1.17s hold deadline -> decay 2.4 * 100000 * 0.01 = 2400 P2 -> 97600 P2).
    LDWorldLabels::AdvanceBarTrail(Trail,75000,100000,0,0,FGuid(1,0,0,1),1.18);
    TestNearlyEqual(TEXT("After 120ms hold, white trail decays strictly by time past deadline"),Trail.TrailHPP2,97600.,1.);

    // Frequent 10ms updates across the exact same 1.05..1.18 window produce the identical trail height.
    LDWorldLabels::FBarTrailState FrequentTrail;
    LDWorldLabels::AdvanceBarTrail(FrequentTrail,100000,100000,20000,0,FGuid(),1.00);
    LDWorldLabels::AdvanceBarTrail(FrequentTrail,75000,100000,0,0,FGuid(1,0,0,1),1.05);
    for(int32 StepMs=10;StepMs<=130;StepMs+=10)
    {
        LDWorldLabels::AdvanceBarTrail(FrequentTrail,75000,100000,0,0,FGuid(1,0,0,1),1.05+double(StepMs)/1000.);
    }
    TestNearlyEqual(TEXT("Sparse and frequent ticks match to the point"),Trail.TrailHPP2,FrequentTrail.TrailHPP2,1e-2);

    // Heal 750 -> 920 snaps trail up and records 180ms green flash.
    LDWorldLabels::AdvanceBarTrail(Trail,92000,100000,0,0,FGuid(1,0,0,1),1.22);
    TestNearlyEqual(TEXT("Heal above TrailHP snaps TrailHP immediately"),Trail.TrailHPP2,92000.,1.);
    TestNearlyEqual(TEXT("Heal arms 180ms green flash"),Trail.LastHealedAtSec,1.22,1e-4);

    // #329 §4.3: Throttled (~70ms) visibility-trace cache & screen-space capsule silhouette bounds.
    TestTrue(TEXT("Fresh negative timestamp refreshes occlusion immediately"),LDWorldLabels::ShouldRefreshOcclusion(-10.,5.0));
    TestFalse(TEXT("Sample within 70ms throttle interval reuses cached occlusion result"),LDWorldLabels::ShouldRefreshOcclusion(5.00,5.05));
    TestTrue(TEXT("Sample at >= 70ms refreshes occlusion result"),LDWorldLabels::ShouldRefreshOcclusion(5.00,5.071));
    FSlateRect SilRect;
    TestTrue(TEXT("Projected capsule head/foot computes valid silhouette bounds"),
        LDWorldLabels::ComputeSilhouetteBounds(FVector2f(500.f,420.f),FVector2f(500.f,510.f),22.f,SilRect)
        &&FMath::IsNearlyEqual(SilRect.Top,420.f)&&FMath::IsNearlyEqual(SilRect.Bottom,510.f)
        &&FMath::IsNearlyEqual(SilRect.Right-SilRect.Left,44.f));
    TestFalse(TEXT("Degenerate tiny capsule height is rejected"),
        LDWorldLabels::ComputeSilhouetteBounds(FVector2f(500.f,500.f),FVector2f(500.f,503.f),10.f,SilRect));

    // Wall-hugging occlusion (#341 review): a static wall immediately in front of the character (within the final 4% of
    // the camera-to-chest ray, Hit.Time > 0.96) still triggers the silhouette, while pawns/movable proxies do not.
    {
        const auto WorldValues=UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
            .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
        UWorld* OccWorld=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&WorldValues);
        if(!TestNotNull(TEXT("Occlusion physics fixture world"),OccWorld)){return false;}
        ON_SCOPE_EXIT{OccWorld->DestroyWorld(false);};

        const FVector CamPos(0.,-2000.,1200.);
        const FVector UnitFeet(0.,0.,0.);
        const FVector Chest=UnitFeet+FVector(0.,0.,90.);
        // Place a thin static wall only 25cm ahead of the chest along the ray (Hit.Time ~= 0.989 > 0.96).
        const FVector RayDir=(Chest-CamPos).GetSafeNormal();
        auto* WallActor=OccWorld->SpawnActor<AActor>();
        auto* WallBox=NewObject<UBoxComponent>(WallActor);
        WallActor->SetRootComponent(WallBox);
        WallActor->AddInstanceComponent(WallBox);
        WallBox->SetMobility(EComponentMobility::Static);
        WallBox->SetBoxExtent(FVector(200.,8.,200.));
        WallBox->SetWorldLocation(Chest-RayDir*25.);
        WallBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        WallBox->SetCollisionObjectType(ECC_WorldStatic);
        WallBox->SetCollisionResponseToAllChannels(ECR_Block);
        WallBox->RegisterComponentWithWorld(OccWorld);

        TestTrue(TEXT("Wall-hugging character 25cm behind a static wall (Hit.Time > 0.96) is detected as occluded"),
            LDWorldLabels::IsChestOccludedByStaticWorld(*OccWorld,CamPos,UnitFeet));

        // Place a Movable blocker and a Pawn BETWEEN the camera and the static wall -> retrace ignores them and still finds the static wall!
        auto* BlockerPawn=OccWorld->SpawnActor<ALDCharacter>();
        if(BlockerPawn)
        {
            BlockerPawn->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
            BlockerPawn->SetActorLocation(Chest-RayDir*160.);
        }
        auto* MovableActor=OccWorld->SpawnActor<AActor>();
        auto* MovableBox=NewObject<UBoxComponent>(MovableActor);
        MovableActor->SetRootComponent(MovableBox);
        MovableActor->AddInstanceComponent(MovableBox);
        MovableBox->SetMobility(EComponentMobility::Movable);
        MovableBox->SetBoxExtent(FVector(80.,8.,80.));
        MovableBox->SetWorldLocation(Chest-RayDir*90.);
        MovableBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        MovableBox->SetCollisionResponseToAllChannels(ECR_Block);
        MovableBox->RegisterComponentWithWorld(OccWorld);

        TestTrue(TEXT("Movable/Pawn blockers in front of a static wall are ignored and retrace still detects static wall occlusion"),
            LDWorldLabels::IsChestOccludedByStaticWorld(*OccWorld,CamPos,UnitFeet));

        // Now move the static wall behind the character while keeping the Pawn and Movable blockers in front -> NOT occluded.
        WallBox->SetWorldLocation(Chest+RayDir*120.);
        TestFalse(TEXT("Static wall behind character and Pawn/Movable components in front do not count as static world occlusion"),
            LDWorldLabels::IsChestOccludedByStaticWorld(*OccWorld,CamPos,UnitFeet));
    }
    return true;
}
// S4: one visual language for world marks. Each status's edge says what it does to its bearer (control white, hurts red,
// helps green, milestone gold), an element held is a disc, the row puts control first and an unfocused crowd member shows
// at most a few marks with a "+N" for the rest; the short windows (免控, 站稳) are marks too, never floating words.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsStatusLanguageTest,"Lockdown.Rules.WorldLabels.StatusLanguage",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsStatusLanguageTest::RunTest(const FString& Parameters)
{
    using ETone=LDWorldLabels::EStatusTone;
    const auto Tone=[](ELDDemoStatusId Id){return LDWorldLabels::StatusTone(uint8(Id));};
    for(const ELDDemoStatusId Id:{ELDDemoStatusId::Stun,ELDDemoStatusId::Root,ELDDemoStatusId::Taunt,ELDDemoStatusId::Silence,ELDDemoStatusId::Disarm,ELDDemoStatusId::Knockback})
    {TestTrue(FString::Printf(TEXT("Hard control %d reads as control"),int32(Id)),Tone(Id)==ETone::Control);}
    // The six ST-03 own windows: four help their bearer, two hurt.
    for(const ELDDemoStatusId Id:{ELDDemoStatusId::ControlGuarded,ELDDemoStatusId::PushResist,ELDDemoStatusId::FlopReady,ELDDemoStatusId::LockFree})
    {TestTrue(FString::Printf(TEXT("Window %d helps"),int32(Id)),Tone(Id)==ETone::Helps);}
    for(const ELDDemoStatusId Id:{ELDDemoStatusId::Juggled,ELDDemoStatusId::Shattered,ELDDemoStatusId::Burn,ELDDemoStatusId::Wet})
    {TestTrue(FString::Printf(TEXT("Status %d hurts"),int32(Id)),Tone(Id)==ETone::Hurts);}
    for(const bool bColorblind:{false,true})
    {
        const FLinearColor Inks[]={LDWorldLabels::ToneEdge(ETone::Control,bColorblind),LDWorldLabels::ToneEdge(ETone::Hurts,bColorblind),
            LDWorldLabels::ToneEdge(ETone::Helps,bColorblind),LDWorldLabels::ToneEdge(ETone::Milestone,bColorblind),LDWorldLabels::ToneEdge(ETone::Overflow,bColorblind)};
        for(int32 A=0;A<UE_ARRAY_COUNT(Inks);++A)
        {
            for(int32 B=A+1;B<UE_ARRAY_COUNT(Inks);++B)
            {TestTrue(FString::Printf(TEXT("Edge inks %d and %d differ (colour blind %d)"),A,B,int32(bColorblind)),!Inks[A].Equals(Inks[B],.05f));}
        }
    }
    // An element held is a disc with its character; any other status is not.
    FString Glyph;FLinearColor Ink;
    TestTrue(TEXT("Wet is a disc"),LDWorldLabels::ElementDisc(uint8(ELDDemoStatusId::Wet),Glyph,Ink)&&Glyph==TEXT("湿"));
    TestFalse(TEXT("A shield is no disc"),LDWorldLabels::ElementDisc(uint8(ELDDemoStatusId::Shield),Glyph,Ink));
    // Build marks each part with its tone and element shape.
    FLDObservedUnitView Rival=WorldLabelRival();
    Rival.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::Shield,11000));
    Rival.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::Burn,11000,3));
    Rival.Statuses.Add(WorldLabelStatus(ELDDemoStatusId::Stun,10500));
    Rival.MilestoneTopMask=1u;
    const LDWorldLabels::FLabel Label=LDWorldLabels::Build(Rival,TEXT("玩家甲"),nullptr,10.);
    if(!TestEqual(TEXT("Three statuses and a milestone"),Label.StatusParts.Num(),4)){return false;}
    TestTrue(TEXT("The shield helps"),Label.StatusParts[0].Tone==ETone::Helps&&!Label.StatusParts[0].bElement);
    TestTrue(TEXT("The burn is an element disc with its stacks"),Label.StatusParts[1].bElement&&Label.StatusParts[1].Stacks==3&&Label.StatusParts[1].Tone==ETone::Hurts);
    TestTrue(TEXT("The stun is control"),Label.StatusParts[2].Tone==ETone::Control);
    TestTrue(TEXT("The milestone is gold-edged and last in rank"),Label.StatusParts[3].bMilestone&&Label.StatusParts[3].Tone==ETone::Milestone);
    // The row: control, hurts, helps, milestones; ties keep their frame order.
    int32 Hidden=-1;
    const TArray<int32> All=LDWorldLabels::ShownStatusOrder(Label.StatusParts,0,Hidden);
    TestTrue(TEXT("The focused row shows every mark in priority order"),All==TArray<int32>({2,1,0,3})&&Hidden==0);
    const TArray<int32> Fits=LDWorldLabels::ShownStatusOrder(Label.StatusParts,4,Hidden);
    TestTrue(TEXT("Four marks fit an unfocused row whole"),Fits.Num()==4&&Hidden==0);
    TArray<LDWorldLabels::FLabel::FStatusPart> Crowd=Label.StatusParts;
    Crowd.Append(LDWorldLabels::CueParts(LDObservation::ControlImmune|LDObservation::PushSteady));
    const TArray<int32> Cut=LDWorldLabels::ShownStatusOrder(Crowd,LDWorldLabels::UnfocusedStatusMax,Hidden);
    TestTrue(TEXT("A crowded row keeps its most urgent marks and one +N for the rest"),
        Cut.Num()==LDWorldLabels::UnfocusedStatusMax-1&&Hidden==Crowd.Num()-Cut.Num()&&Cut[0]==2&&Cut[1]==1);
    // The short windows are helping marks with the character that says what they do, never a floating word.
    const TArray<LDWorldLabels::FLabel::FStatusPart> Cues=LDWorldLabels::CueParts(LDObservation::ControlImmune|LDObservation::PushSteady);
    TestTrue(TEXT("免控 and 站稳 are two helping marks"),Cues.Num()==2&&Cues[0].Glyph==TEXT("免")&&Cues[1].Glyph==TEXT("稳")
        &&Cues[0].Tone==ETone::Helps&&Cues[1].Tone==ETone::Helps);
    TestTrue(TEXT("No cue flag, no mark"),LDWorldLabels::CueParts(0).IsEmpty());
    // P1-D 免控霸体: the gilded frame wins over the Boss's and a target's while the immunity lasts.
    using EFrame=LDWorldLabels::EBarFrame;
    TestTrue(TEXT("急眼了 or 免控 gild the bar over any other frame"),LDWorldLabels::BarFrameOf(LDObservation::ProtoAgencyGuard,true,true)==EFrame::Immune
        &&LDWorldLabels::BarFrameOf(LDObservation::ControlImmune,false,false)==EFrame::Immune);
    TestTrue(TEXT("Without it the Boss, then a target, then nothing frames the bar"),LDWorldLabels::BarFrameOf(LDObservation::PushSteady,true,true)==EFrame::Boss
        &&LDWorldLabels::BarFrameOf(0,false,true)==EFrame::Target&&LDWorldLabels::BarFrameOf(0,false,false)==EFrame::None);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsAdaptiveTicksTest,"Lockdown.Rules.WorldLabels.AdaptiveTicks",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsAdaptiveTicksTest::RunTest(const FString& Parameters)
{
    // The step widens from 100 HP while ticks would sit under 6 px apart; heavy ticks every 1000, every 5000 from a 1000 step.
    const auto Rule=[](double SpanHP,float Width){return LDHUDStyle::HealthTicks(SpanHP,Width);};
    TestTrue(TEXT("A fragile bar keeps 100 HP ticks"),Rule(1000.,128.f).Step==100&&Rule(1000.,128.f).Heavy==1000);
    TestTrue(TEXT("3200 HP on 128 px: 100 is 4 px, so 250"),Rule(3200.,128.f).Step==250);
    TestTrue(TEXT("9697 HP on 128 px: 250 is 3.3 px, so 500"),Rule(9697.,128.f).Step==500&&Rule(9697.,128.f).Heavy==1000);
    TestTrue(TEXT("20000 HP on 128 px: 1000 HP ticks, heavy every 5000"),Rule(20000.,128.f).Step==1000&&Rule(20000.,128.f).Heavy==5000);
    TestTrue(TEXT("60000 HP on 128 px: the coarsest step is 2500"),Rule(60000.,128.f).Step==2500&&Rule(60000.,128.f).Heavy==5000);
    TestTrue(TEXT("A wide action bar keeps finer ticks"),Rule(9697.,640.f).Step==100);
    TArray<LDWorldLabels::FBarTick> Ticks;
    LDWorldLabels::BuildHealthTicks(969700,969700,0,128.f,Ticks);
    int32 Major=0;float MinGap=1000.f;
    for(int32 Index=0;Index<Ticks.Num();++Index)
    {
        if(Ticks[Index].bMajor){++Major;}
        if(Index>0){MinGap=FMath::Min(MinGap,Ticks[Index].X-Ticks[Index-1].X);}
    }
    TestTrue(TEXT("9697 HP draws 19 ticks at least 6 px apart, 9 of them heavy"),Ticks.Num()==19&&Major==9&&MinGap>=6.f);
    return true;
}

// P3-B CrowdLOD: no unbounded stacking. Three or more contenders within the crowd radius fold their supporting bodies in place
// (the focus layer and the own body never fold, hysteresis keeps a fold a little longer); what overlap is left moves by a
// rigid nudge of at most 12 px sideways and 14 px up or down, held while still near the best; key states are never folded.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsCrowdLodTest,"Lockdown.Rules.WorldLabels.CrowdLOD",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsCrowdLodTest::RunTest(const FString& Parameters)
{
    using FMember=LDWorldLabels::FCrowdMember;
    const auto Member=[](float X,float Y,bool bFocus,bool bWasFolded=false)
    {FMember Each;Each.Anchor=FVector2f(X,Y);Each.bFocus=bFocus;Each.bWasFolded=bWasFolded;return Each;};
    TestTrue(TEXT("Three within the radius: the supporting bodies fold, the own body never"),
        LDWorldLabels::CrowdFold({Member(500.f,400.f,true),Member(560.f,410.f,false),Member(620.f,395.f,false)})==TArray<bool>({false,true,true}));
    TestTrue(TEXT("A focused body (hover, lock, carrier, heavy windup) stays full in the crowd"),
        LDWorldLabels::CrowdFold({Member(500.f,400.f,true),Member(560.f,410.f,true),Member(620.f,395.f,false)})==TArray<bool>({false,false,true}));
    TestTrue(TEXT("Two bodies are no crowd"),LDWorldLabels::CrowdFold({Member(500.f,400.f,false),Member(560.f,400.f,false)})==TArray<bool>({false,false}));
    TestTrue(TEXT("Bodies spread past the radius never fold"),
        LDWorldLabels::CrowdFold({Member(0.f,0.f,false),Member(200.f,0.f,false),Member(400.f,0.f,false)})==TArray<bool>({false,false,false}));
    // 170 px apart: past the radius but within its hysteresis reach.
    TestTrue(TEXT("A loose crowd does not fold anew"),
        LDWorldLabels::CrowdFold({Member(0.f,0.f,false),Member(170.f,0.f,false),Member(85.f,140.f,false)})==TArray<bool>({false,false,false}));
    TestTrue(TEXT("A folded body keeps folding while its crowd stays within the hysteresis reach"),
        LDWorldLabels::CrowdFold({Member(0.f,0.f,false,true),Member(170.f,0.f,false),Member(85.f,140.f,false)})==TArray<bool>({true,false,false}));

    const FSlateRect Label(100.f,100.f,228.f,130.f);
    TestTrue(TEXT("A free label stays on its body"),LDWorldLabels::CrowdNudge(Label,{},nullptr).IsNearlyZero());
    const TArray<FSlateRect> Under{FSlateRect(100.f,124.f,228.f,160.f)};
    const FVector2f Up=LDWorldLabels::CrowdNudge(Label,Under,nullptr);
    TestTrue(TEXT("A small overlap clears with the shortest upward move"),Up.Equals(FVector2f(0.f,-6.f),.01f));
    TArray<FSlateRect> Tower;
    for(int32 Row=0;Row<5;++Row){Tower.Add(FSlateRect(90.f,60.f+10.f*Row,240.f,140.f+10.f*Row));}
    const FVector2f Bounded=LDWorldLabels::CrowdNudge(Label,Tower,nullptr);
    TestTrue(TEXT("A buried label never leaves the rigid bounds (no tower)"),
        FMath::Abs(Bounded.X)<=12.f&&FMath::Abs(Bounded.Y)<=14.f);
    const FVector2f Near(0.f,-8.f);
    TestTrue(TEXT("A held offset near the best is kept (no jitter)"),LDWorldLabels::CrowdNudge(Label,Under,&Near).Equals(Near,.01f));
    const FVector2f Far(30.f,-30.f);
    const FVector2f Replaced=LDWorldLabels::CrowdNudge(Label,Under,&Far);
    TestTrue(TEXT("A held offset far from the best yields to it, within bounds"),Replaced.Equals(Up,.01f));

    // Key states (hard controls, 架招, 免控 / 站稳) stay on a folded bar and never fold into "+N".
    FLDObservedUnitView Rival=WorldLabelRival();
    for(const ELDDemoStatusId Id:{ELDDemoStatusId::Burn,ELDDemoStatusId::Wet,ELDDemoStatusId::Shield,ELDDemoStatusId::Slow,ELDDemoStatusId::Braced,ELDDemoStatusId::Stun})
    {Rival.Statuses.Add(WorldLabelStatus(Id,11000));}
    TArray<LDWorldLabels::FLabel::FStatusPart> Parts=LDWorldLabels::Build(Rival,TEXT("玩家甲"),nullptr,10.).StatusParts;
    Parts.Append(LDWorldLabels::CueParts(LDObservation::ControlImmune|LDObservation::PushSteady));
    int32 Keys=0;
    for(const LDWorldLabels::FLabel::FStatusPart& Part:Parts){Keys+=Part.bKey?1:0;}
    TestEqual(TEXT("Stun, 架招, 免控 and 站稳 are the key states"),Keys,4);
    int32 Hidden=-1;
    const TArray<int32> FoldedRow=LDWorldLabels::CrowdStatusOrder(Parts,LDWorldLabels::UnfocusedStatusMax,true,Hidden);
    bool bOnlyKeys=true;
    for(const int32 Index:FoldedRow){bOnlyKeys&=Parts[Index].bKey;}
    TestTrue(TEXT("A folded bar keeps its key states only, control first"),FoldedRow.Num()==Keys&&Hidden==0&&bOnlyKeys
        &&Parts[FoldedRow[0]].Tone==LDWorldLabels::EStatusTone::Control);
    const TArray<int32> FullRow=LDWorldLabels::CrowdStatusOrder(Parts,LDWorldLabels::UnfocusedStatusMax,false,Hidden);
    int32 KeptKeys=0;
    for(const int32 Index:FullRow){KeptKeys+=Parts[Index].bKey?1:0;}
    TestTrue(TEXT("An unfocused full row never folds a key state into +N"),KeptKeys==Keys&&Hidden==Parts.Num()-FullRow.Num()&&Hidden>0);
    const TArray<int32> FocusRow=LDWorldLabels::CrowdStatusOrder(Parts,0,false,Hidden);
    TestTrue(TEXT("The focus layer shows every mark"),FocusRow.Num()==Parts.Num()&&Hidden==0);

    // Phase 4 A4 (a): every visible bar-carrying unit counts toward a crowd, contenders, camp monsters and the Boss alike, so
    // two contenders and a monster pile fold too; a bar-less label or a public service plate never counts.
    const LDWorldLabels::FLabel RivalLabel=LDWorldLabels::Build(WorldLabelRival(),TEXT("玩家甲"),nullptr,10.);
    const LDWorldLabels::FLabel CampLabel=LDWorldLabels::Build(WorldLabelCampMember(ELDDemoMonsterId::MonsterScavenger),FString(),nullptr,10.);
    const LDWorldLabels::FLabel BossLabel=LDWorldLabels::Build(WorldLabelCampMember(ELDDemoMonsterId::MonsterDean),FString(),nullptr,10.);
    FLDObservedUnitView Barless=WorldLabelCampMember(ELDDemoMonsterId::MonsterScavenger);Barless.Health.MaxP2=0;Barless.Health.CurrentP2=0;
    const LDWorldLabels::FLabel BarlessLabel=LDWorldLabels::Build(Barless,FString(),nullptr,10.);
    TestTrue(TEXT("Contenders, camp monsters and the Boss all count toward a crowd"),LDWorldLabels::CountsInCrowd(RivalLabel,false)
        &&LDWorldLabels::CountsInCrowd(CampLabel,false)&&LDWorldLabels::CountsInCrowd(BossLabel,false));
    TestTrue(TEXT("A bar-less label and a public service plate never count"),!LDWorldLabels::CountsInCrowd(BarlessLabel,false)
        &&!LDWorldLabels::CountsInCrowd(CampLabel,true));
    {
        // The own body (focus), one rival and two monsters within the radius: the non-focus rival and monsters fold.
        TArray<FMember> Pile{Member(500.f,400.f,true)};
        const TArray<TPair<const LDWorldLabels::FLabel*,float>> PileLabels{TPair<const LDWorldLabels::FLabel*,float>(&RivalLabel,560.f),
            TPair<const LDWorldLabels::FLabel*,float>(&CampLabel,610.f),TPair<const LDWorldLabels::FLabel*,float>(&CampLabel,470.f),
            TPair<const LDWorldLabels::FLabel*,float>(&BarlessLabel,530.f)};
        for(const TPair<const LDWorldLabels::FLabel*,float>& Each:PileLabels)
        {if(LDWorldLabels::CountsInCrowd(*Each.Key,false)){Pile.Add(Member(Each.Value,405.f,false));}}
        TestTrue(TEXT("A rival and monsters crowding the own body fold, the bar-less one is no member"),
            LDWorldLabels::CrowdFold(Pile)==TArray<bool>({false,true,true,true}));
        TestTrue(TEXT("Two contenders and one monster are already a crowd"),
            LDWorldLabels::CrowdFold({Member(500.f,400.f,true),Member(560.f,410.f,false),Member(620.f,395.f,false)})==TArray<bool>({false,true,true}));
    }

    // (b) HUD chrome never pushes a bar off its body: the chrome step stays inside the rigid bounds of the head anchor, a
    // label buried in a HUD block fades in place instead of moving, and chrome plus crowd offsets clamp to the same bounds.
    {
        const FSlateRect Hud(0.f,0.f,400.f,120.f);
        const auto Meets=[&Hud](const FSlateRect& Rect)
        {
            return [&Hud,Rect](const FVector2f& By)
            {return Rect.Left+By.X<Hud.Right&&Rect.Right+By.X>Hud.Left&&Rect.Top+By.Y<Hud.Bottom&&Rect.Bottom+By.Y>Hud.Top;};
        };
        const FSlateRect Clear(100.f,200.f,228.f,240.f);
        const LDWorldLabels::FChromeStep Free=LDWorldLabels::ChromeStep(Meets(Clear));
        TestTrue(TEXT("A label clear of the HUD stays on its body, full ink"),Free.Offset.IsNearlyZero()&&!Free.bFade);
        const FSlateRect Grazing(100.f,114.f,228.f,154.f);
        const LDWorldLabels::FChromeStep Step=LDWorldLabels::ChromeStep(Meets(Grazing));
        TestTrue(TEXT("A grazing label clears with the smallest rigid step down, inside the bounds"),!Step.bFade
            &&Step.Offset.Equals(FVector2f(0.f,6.f),.01f)&&!Meets(Grazing)(Step.Offset));
        const FSlateRect Buried(100.f,40.f,228.f,90.f);
        const LDWorldLabels::FChromeStep Deep=LDWorldLabels::ChromeStep(Meets(Buried));
        TestTrue(TEXT("A label buried in a HUD block never leaves its body: it fades in place"),Deep.bFade&&Deep.Offset.IsNearlyZero());
        const FVector2f Whole=LDWorldLabels::RigidOffset(FVector2f(10.f,-12.f),FVector2f(8.f,-10.f));
        TestTrue(TEXT("Chrome step and crowd nudge together never pass the rigid bounds"),Whole.Equals(FVector2f(12.f,-14.f),.01f)
            &&LDWorldLabels::RigidOffset(FVector2f(0.f,6.f),FVector2f(-4.f,2.f)).Equals(FVector2f(-4.f,8.f),.01f));
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsEdgeSpreadTest,"Lockdown.Rules.WorldLabels.EdgeMarkSpread",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsEdgeSpreadTest::RunTest(const FString& Parameters)
{
    // Every public contest target off screen has its edge mark: arrows towards nearby goals spread round the screen's middle.
    const float Gap=LDWorldLabels::EdgeMarkMinGapRad;
    const auto Apart=[](float A,float B){const float D=FMath::Abs(FMath::Fmod(A-B+3.f*UE_PI,2.f*UE_PI)-UE_PI);return D;};
    const TArray<float> Lone=LDWorldLabels::SpreadEdgeAngles(TArray<float>{.4f});
    TestTrue(TEXT("A lone mark keeps its angle"),Lone.Num()==1&&FMath::IsNearlyEqual(Lone[0],.4f,1e-5f));
    const TArray<float> Clear=LDWorldLabels::SpreadEdgeAngles(TArray<float>{-1.f,.5f,2.f});
    TestTrue(TEXT("Marks already apart do not move"),FMath::IsNearlyEqual(Clear[0],-1.f,1e-5f)&&FMath::IsNearlyEqual(Clear[1],.5f,1e-5f)&&FMath::IsNearlyEqual(Clear[2],2.f,1e-5f));
    // Three stacked arrows (F1's two flags and the cold locker behind them) and a fourth clear of them.
    const TArray<float> Stack=LDWorldLabels::SpreadEdgeAngles(TArray<float>{.1f,0.f,.05f,1.5f});
    TestTrue(TEXT("Stacked arrows stand at least the gap apart"),Apart(Stack[0],Stack[2])>=Gap-1e-4f&&Apart(Stack[2],Stack[1])>=Gap-1e-4f);
    TestTrue(TEXT("Their order round the screen is kept"),Stack[1]<Stack[2]&&Stack[2]<Stack[0]);
    TestTrue(TEXT("They spread round their own mean"),FMath::IsNearlyEqual((Stack[0]+Stack[1]+Stack[2])/3.f,.05f,1e-4f));
    TestTrue(TEXT("A mark clear of the cluster stays put"),FMath::IsNearlyEqual(Stack[3],1.5f,1e-5f));
    // Across the back of the circle (+PI / -PI) they still spread, and every angle stays within (-PI, PI].
    const TArray<float> Back=LDWorldLabels::SpreadEdgeAngles(TArray<float>{UE_PI-.02f,-UE_PI+.02f});
    TestTrue(TEXT("Arrows meeting behind the screen's middle spread too"),Apart(Back[0],Back[1])>=Gap-1e-4f);
    TestTrue(TEXT("Spread angles stay within one turn"),Back[0]>-UE_PI&&Back[0]<=UE_PI&&Back[1]>-UE_PI&&Back[1]<=UE_PI);
    // More marks than fit: an even share of the turn.
    TArray<float> Many;for(int32 Index=0;Index<40;++Index){Many.Add(.001f*Index);}
    const TArray<float> Crowd=LDWorldLabels::SpreadEdgeAngles(Many);
    float Closest=UE_PI;
    for(int32 A=0;A<Crowd.Num();++A){for(int32 B=A+1;B<Crowd.Num();++B){Closest=FMath::Min(Closest,Apart(Crowd[A],Crowd[B]));}}
    TestTrue(TEXT("Too many marks share the turn evenly"),Closest>=2.f*UE_PI/40.f-1e-3f);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelsStreetLifeTest,"Lockdown.Rules.WorldLabels.StreetLife",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelsStreetLifeTest::RunTest(const FString& Parameters)
{
    // B3: the peddler greets once on the step in, and again only after the own body stepped well away.
    bool bNear=false;
    TestFalse(TEXT("Far off: no greeting"),LDWorldLabels::GreetPeddler(bNear,900.));
    TestTrue(TEXT("Stepping in greets"),LDWorldLabels::GreetPeddler(bNear,LDWorldLabels::PeddlerGreetCm-1.)&&bNear);
    TestFalse(TEXT("Staying near greets no more"),LDWorldLabels::GreetPeddler(bNear,100.));
    TestFalse(TEXT("Lingering at the edge neither leaves nor greets"),LDWorldLabels::GreetPeddler(bNear,LDWorldLabels::PeddlerLeaveCm-1.)
        ||LDWorldLabels::GreetPeddler(bNear,LDWorldLabels::PeddlerGreetCm-1.));
    TestFalse(TEXT("Stepping away leaves"),LDWorldLabels::GreetPeddler(bNear,LDWorldLabels::PeddlerLeaveCm+1.)||bNear);
    TestTrue(TEXT("and stepping back greets again"),LDWorldLabels::GreetPeddler(bNear,200.));
    TestTrue(TEXT("The name pops, then rests"),LDWorldLabels::PeddlerGreetScale(.14)>1.2f&&LDWorldLabels::PeddlerGreetScale(1.)==1.f
        &&LDWorldLabels::PeddlerGreetScale(-1.)==1.f);
    // The Boss's ring swells and fades once a period.
    const FVector2f Start=LDWorldLabels::BossPulse(0.),Late=LDWorldLabels::BossPulse(LDWorldLabels::BossPulseSeconds*.9);
    TestTrue(TEXT("A pulse starts tight and bright"),Start.X==0.f&&Start.Y>Late.Y&&Late.X>.85f);
    TestTrue(TEXT("and repeats"),LDWorldLabels::BossPulse(LDWorldLabels::BossPulseSeconds*1.5).Equals(LDWorldLabels::BossPulse(LDWorldLabels::BossPulseSeconds*.5),1e-4f));
    return true;
}
#endif
