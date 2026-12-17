#include "UI/LDBuildRingModel.h"
#include "Algo/AllOf.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatTypes.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDComponentStorage.h"
#include "UI/LDTerms.h"
#include "UI/LDWorkshop.h"
#include "UI/LDControlSettings.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Input/HittestGrid.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/WidgetPath.h"
#include "Widgets/SWindow.h"
#include "Internationalization/StringTableCore.h"
#include "Internationalization/StringTableRegistry.h"
#include "LDTestApprovedDisplay.h"
#include "LDTestApprovedFixture.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

namespace
{
// The approved display names, registered for the faces when this editor session has none (like the HUD tests).
bool PageRegisterNames(FAutomationTestBase& Test,const FLDDemoContentDefinitions& Content,FName& OutTable)
{
    OutTable=NAME_None;
    TMap<FString,FString> Names;
    if(!LDTestApprovedDisplay::Names(Test,Names)||Content.Display.IsEmpty()){return false;}
    const FName Namespace(*Content.Display[0].Namespace);
    if(FStringTableRegistry::Get().FindStringTable(Namespace).IsValid()){return true;}
    OutTable=Namespace;
    FStringTableRef Table=FStringTable::NewStringTable();Table->SetNamespace(OutTable.ToString());
    for(const FLDDemoDisplayDefinition& Row:Content.Display)
    {
        const FString* Name=Names.Find(Row.Id);
        if(!Name||Row.Namespace!=OutTable.ToString()){continue;}
        const auto Put=[&](const FString& Key,const FString& Value)
        {
            if(Key.IsEmpty()){return;}
#if WITH_EDITORONLY_DATA
            Table->SetSourceString(FTextKey(*Key),Value,FString());
#else
            Table->SetSourceString(FTextKey(*Key),Value);
#endif
        };
        Put(Row.NameKey,*Name);Put(Row.DescriptionKey,Row.DescriptionText);
    }
    FStringTableRegistry::Get().RegisterStringTable(OutTable,Table);
    return true;
}
// A level-8 own view over the approved catalog in a rest: Q and W crafted (their default deliveries), E not open yet, body
// cards installed (one twice), a build card on Q, two cards in the library, four banked card batches (the head and three
// behind it, build and body cards) and a stocked shop.
FLDProgressionView PageFixtureView(const FLDDemoContentDefinitions& Content)
{
    FLDProgressionView View;View.bValid=true;View.Generation=1;View.Life=1;View.LifePhase=ELDLifePhase::Alive;
    View.Level=8;View.MaxLevel=18;View.BuildRevision=5;View.UnspentPoints=4;View.CardCapacity=8;View.CardRerolls=2;
    View.CatalogDigest=Content.Identity.Root;
    for(const FLDDemoStatDefinition* Stat:Content.StatsInDesignOrder()){View.StatPoints.Add({FName(*Stat->Id),View.StatPoints.Num()==2?6:2});}
    for(uint8 Slot=0;Slot<2;++Slot)
    {
        FLDActiveSlotView& Active=View.Actives.AddDefaulted_GetRef();Active.DefinitionId=LDProgression::DefaultDelivery(Content,Slot);Active.Slot=Slot;
    }
    TArray<FName> Build,Body;
    for(const FLDDemoCardDefinition& Card:Content.Cards){(Card.Form==ELDCardForm::Build?Build:Body).Add(FName(*Card.Id));}
    uint16 Serial=1;
    const auto Own=[&](FName Id,ELDCardTargetKind Kind,FName Active)
    {
        FLDCardInstanceView& Owned=View.Cards.AddDefaulted_GetRef();Owned.Serial=Serial++;Owned.DefinitionId=Id;
        Owned.Target.Kind=Kind;Owned.Target.Active=Active;
    };
    Own(Body[0],ELDCardTargetKind::Body,NAME_None);Own(Body[0],ELDCardTargetKind::Body,NAME_None);Own(Body[1],ELDCardTargetKind::Body,NAME_None);
    // A build card Q's delivery carries.
    const FLDGrowthBuild Shape=LDProgression::BuildFromView(Content,View);
    for(const FName Id:Build)
    {
        FLDCardTarget Target;
        if(LDProgression::DefaultCardTarget(Content,Shape,Id,Target)&&Target.Kind==ELDCardTargetKind::Skill&&Target.Active==View.Actives[0].DefinitionId)
        {Own(Id,ELDCardTargetKind::Skill,Target.Active);break;}
    }
    Own(Build.Last(),ELDCardTargetKind::None,NAME_None);Own(Body.Last(),ELDCardTargetKind::None,NAME_None);
    for(int32 Batch=0;Batch<4;++Batch)
    {
        FLDCardOfferView Offer;Offer.OfferId=FGuid(0x7A,Batch,1,2);Offer.Ordinal=uint16(Batch+1);Offer.OfferRevision=10+Batch;Offer.Level=uint8(3+Batch);
        Offer.Source=Batch%2==0?ELDCardOfferSource::LevelUp:ELDCardOfferSource::BuildCard;
        for(int32 Option=0;Option<3;++Option){Offer.Options.Add(Batch%2==0?Body[2+Batch*3+Option]:Build[Batch*3+Option]);}
        if(Batch==0){View.bHasCardOffer=true;View.CardOffer=Offer;}else{View.BankedOffers.Add(Offer);}
    }
    View.QueuedCardOffers=4;
    View.Shop.bStocked=true;View.Shop.Revision=1;View.Shop.SkillPointPrice=3;View.Shop.SkillPointsMax=2;View.Shop.RefreshPrice=0;
    for(int32 Index=0;Index<4;++Index)
    {
        FLDShopSlotView& Slot=View.Shop.Slots.AddDefaulted_GetRef();Slot.Kind=ELDShopItemKind::Card;Slot.DefinitionId=Build[20+Index];Slot.Price=2;
    }
    return View;
}
// Adds an owned copy of the build card Card installed on the skill in Slot (its first element choice), as a new last serial
// (OutSerial). False when growth's install rule refuses it there.
bool PageAddOnSlot(const FLDDemoContentDefinitions& Content,FLDProgressionView& View,FName Card,uint8 Slot,uint16& OutSerial)
{
    const FLDActiveSlotView* Active=View.Actives.FindByPredicate([Slot](const FLDActiveSlotView& Each){return Each.Slot==Slot;});
    const FLDDemoCardDefinition* Definition=LDHUD::CardDefinitionOf(&Content,Card);
    if(!Active||!Definition||Definition->Form!=ELDCardForm::Build){return false;}
    FLDCardTarget Target;Target.Kind=ELDCardTargetKind::Skill;Target.Active=Active->DefinitionId;
    Target.Element=Definition->ChooseElements.IsEmpty()?ELDDemoElement::None:Definition->ChooseElements[0];
    if(LDProgression::CheckInstall(Content,LDProgression::BuildFromView(Content,View),Card,Target).Reason!=ELDGrowthReason::None){return false;}
    uint16 Serial=1;
    for(const FLDCardInstanceView& Each:View.Cards){Serial=FMath::Max<uint16>(Serial,uint16(Each.Serial+1));}
    FLDCardInstanceView& Owned=View.Cards.AddDefaulted_GetRef();Owned.Serial=Serial;Owned.DefinitionId=Card;
    Owned.Target.Kind=Target.Kind;Owned.Target.Active=Target.Active;Owned.Target.Element=Target.Element;
    OutSerial=Serial;
    return true;
}
// Sets the allocated points of the stat Card names so the view's own milestone points of that stat sit exactly on the first
// tier: one point less loses it. False when its installed cards alone pass the tier.
bool PageSitOnTier1(FLDProgressionView& View,const FLDDemoContentDefinitions& Content,FName Card)
{
    const FString StatId=LDHUD::CardStatId(&Content,Card);
    ELDMilestoneStat Milestone=ELDMilestoneStat::Count;
    FLDStatPointsView* Row=View.StatPoints.FindByPredicate([&StatId](const FLDStatPointsView& Each){return Each.StatId==FName(*StatId);});
    if(!LDMilestones::StatOf(StatId,Milestone)||!Row){return false;}
    const int32 Tier1=int32(Content.Parameters.Milestone.Tier1Points);
    const int32 Points=Row->Points+Tier1-LDHUD::OwnMilestonePoints(View,Content).Of(Milestone);
    if(Points<0){return false;}
    Row->Points=Points;
    return LDHUD::OwnMilestonePoints(View,Content).Of(Milestone)==Tier1;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildPinRingTargetTest,"Lockdown.Rules.BuildPinRingTarget",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDBuildPinRingTargetTest::RunTest(const FString& Parameters)
{
    // P4-C Build Pin C1: a pinned card's plain pick (DefaultCardTarget's host on the page) turns to its pinned row when that row
    // takes it now, and nothing else on the page moves: the same rows, batches, options and library, every other target kept.
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    const FLDProgressionView View=PageFixtureView(Content);
    const LDHUD::FStorageView Storage=LDHUD::CardStorage(View,&Content);
    LDBuildRing::FInputs In;In.Progression=&View;In.Storage=&Storage;In.Content=&Content;
    const LDBuildRing::FView Base=LDBuildRing::Build(In);
    if(!TestTrue(TEXT("The unpinned page builds"),Base.bValid&&!Base.Batches.IsEmpty())){return false;}
    int32 Redirected=0;
    for(const LDBuildRing::FBatch& Batch:Base.Batches)
    {
        for(const LDBuildRing::FOption& Option:Batch.Options)
        {
            if(Option.Form!=ELDCardForm::Build||(Option.TargetHost!=1&&Option.TargetHost!=2)){continue;}
            FLDBuildPin Pin;Pin.Name=TEXT("路标");Pin.Source=TEXT("template:test");
            Pin.Cards.Add({Option.Id,uint8(Option.TargetHost==1?1:0)});
            In.Pin=&Pin;
            const LDBuildRing::FView Pinned=LDBuildRing::Build(In);
            In.Pin=nullptr;
            TestTrue(TEXT("A pin keeps the page's rows, batches and library"),Pinned.Hosts.Num()==Base.Hosts.Num()
                &&Pinned.Batches.Num()==Base.Batches.Num()&&Pinned.Hand.Num()==Base.Hand.Num());
            for(int32 B=0;B<Base.Batches.Num()&&B<Pinned.Batches.Num();++B)
            {
                for(int32 O=0;O<Base.Batches[B].Options.Num()&&O<Pinned.Batches[B].Options.Num();++O)
                {
                    const LDBuildRing::FOption& Before=Base.Batches[B].Options[O];
                    const LDBuildRing::FOption& After=Pinned.Batches[B].Options[O];
                    if(After.Id==Option.Id){continue;}
                    TestTrue(TEXT("An unpinned option keeps its default place"),After.TargetHost==Before.TargetHost&&!After.bPinned);
                }
            }
            const LDBuildRing::FOption* Shown=nullptr;
            for(const LDBuildRing::FBatch& Each:Pinned.Batches)
            {Shown=Each.Options.FindByPredicate([&Option](const LDBuildRing::FOption& Row){return Row.Id==Option.Id;});if(Shown){break;}}
            if(!TestNotNull(TEXT("The pinned option stays on the page"),Shown)){continue;}
            const int32 PinnedHost=Option.TargetHost==1?2:1;
            if(Shown->bPinned)
            {
                ++Redirected;
                TestTrue(TEXT("A pinned pick goes to the pinned row, which takes it"),Shown->TargetHost==PinnedHost&&Shown->bSuggestedFits);
            }
            else{TestEqual(TEXT("A pinned row that cannot take the card keeps the default place"),Shown->TargetHost,Option.TargetHost);}
        }
    }
    TestTrue(TEXT("At least one pinned option moves to its pinned row"),Redirected>0);
    // A pin on the E row, not open in this rest, never moves a card.
    for(const LDBuildRing::FOption& Option:Base.Batches[0].Options)
    {
        FLDBuildPin Pin;Pin.Name=TEXT("路标");Pin.Source=TEXT("template:test");Pin.Cards.Add({Option.Id,2});
        In.Pin=&Pin;
        const LDBuildRing::FView Pinned=LDBuildRing::Build(In);
        In.Pin=nullptr;
        const LDBuildRing::FOption* Shown=Pinned.Batches.IsEmpty()?nullptr
            :Pinned.Batches[0].Options.FindByPredicate([&Option](const LDBuildRing::FOption& Row){return Row.Id==Option.Id;});
        TestTrue(TEXT("A pin on a closed row keeps the default place"),Shown&&!Shown->bPinned&&Shown->TargetHost==Option.TargetHost);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildPageLayoutTest,"Lockdown.Rules.BuildPageLayout",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDBuildPageLayoutTest::RunTest(const FString& Parameters)
{
    // The open page in a rest at 1920x1080 and 1280x720 with 100% and 125% text, on both right-wing pages, plain and with an
    // option hovered: every part on screen, the wings keep the centre clear, no row overlaps, nothing reaches the HUD band, the
    // hover card stays clear of what it describes; the batches all show (the first open), stashing moves one to the end, and
    // the field state draws only its chip and, on the stat key, the stat rows.
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    FName Table;
    if(!PageRegisterNames(*this,Content,Table)){return false;}
    ON_SCOPE_EXIT{if(!Table.IsNone()){FStringTableRegistry::Get().UnregisterStringTable(Table);}};
    if(!FSlateApplication::IsInitialized()){AddError(TEXT("The page layout needs Slate."));return false;}
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!TestNotNull(TEXT("The layout fixture has a world"),World)){return false;}
    ON_SCOPE_EXIT{World->DestroyWorld(false);};
    ULDWorkshop* Page=NewObject<ULDWorkshop>(World);Page->Initialize();
    UWidgetTree* Tree=NewObject<UWidgetTree>();
    auto* Root=Tree->ConstructWidget<UOverlay>();Tree->RootWidget=Root;
    {auto* Slot=Root->AddChildToOverlay(Page);Slot->SetHorizontalAlignment(HAlign_Fill);Slot->SetVerticalAlignment(VAlign_Fill);}
    const TSharedRef<SWidget> Slate=Root->TakeWidget();
    FLDProgressionView View=PageFixtureView(Content);
    ULDWorkshop::FInput Input;Input.Mode=ULDWorkshop::EMode::Open;Input.bShown=true;Input.Progression=&View;Input.Match=1;Input.Content=&Content;
    Input.Stage=LDProgression::EMatchStage::Rest;Input.RestIndex=1;Input.Snapshot=Catalog.Get();
    ULDControlSettings* Bindings=NewObject<ULDControlSettings>();
    Bindings->ResetBindings();
    Input.SetPickHints(*Bindings);
    const FLDAttributeProjectionResult Projected=LDAttributeProjection::Project(FLDAttributeBuildValues(8,{}),*Catalog);
    if(!TestTrue(TEXT("The level-8 build projects"),Projected.IsSuccess())){return false;}
    for(const FLDAttributeContributions& Contribution:Projected.Value->Contributions)
    {
        FLDCombatAttributeRowView& Row=Input.Attributes.AddDefaulted_GetRef();Row.Attribute=uint8(Contribution.Attribute);Row.Final=Contribution.Final;
    }
    struct FCase{FVector2D Pixels;float Text;};
    const FVector2D Origin(-1000000.,-1000000.);
    const auto Frame=[&](const FCase& Case)
    {
        // The HUD lays out at 1080 units tall with the DPI scale the viewport gives; its band sits at its 1080-unit place.
        const float Scale=float(Case.Pixels.Y)/1080.f;
        const FVector2D Local=Case.Pixels/Scale;
        const FGeometry Geometry=FGeometry::MakeRoot(Local,FSlateLayoutTransform(Scale,Origin));
        const FVector2D Min=Origin+FVector2D(Local.X*.5f-493.f,950.f)*Scale,Max=Origin+FVector2D(Local.X*.5f+493.f,1062.f)*Scale;
        Input.Band=FSlateRect(Min.X,Min.Y,Max.X,Max.Y);
        Page->ApplyTextScale(Case.Text);
        for(int32 Tick=0;Tick<3;++Tick)
        {
            Page->Present(Input);
            Slate->SlatePrepass(Scale);
            FHittestGrid HitTest;FSlateWindowElementList Draw{TSharedPtr<SWindow>()};
            Slate->Paint(FPaintArgs(nullptr,HitTest,FVector2D::ZeroVector,1.,1.f/60.f),Geometry,FSlateRect(Origin.X,Origin.Y,Origin.X+Case.Pixels.X,Origin.Y+Case.Pixels.Y),Draw,0,FWidgetStyle(),true);
            Page->NativeTick(Page->GetCachedGeometry(),1.f/60.f);
        }
    };
    // The parts that take the pointer (the board's parts take none while it slides back after a close).
    const auto Count=[Page](ULDWorkshop::EHit Kind){int32 N=0;for(const auto& Each:Page->Layout.Boxes){N+=Each.Hit.Kind==Kind&&(!Each.bBoard||Page->IsOpen());}return N;};
    for(const FCase& Case:{FCase{FVector2D(1920,1080),1.f},FCase{FVector2D(1920,1080),1.25f},FCase{FVector2D(1280,720),1.f},FCase{FVector2D(1280,720),1.25f}})
    // The build always on the left (the stats, a block per skill); one tab of the right workspace at a time.
    for(const ULDWorkshop::ETab Shown:{ULDWorkshop::ETab::Offers,ULDWorkshop::ETab::Library,ULDWorkshop::ETab::Shop,ULDWorkshop::ETab::Stats})
    {
        Page->ShowTab(Shown);
        Page->PinHover(ULDWorkshop::EHit::None,INDEX_NONE,INDEX_NONE);
        Frame(Case);
        const TCHAR* Name=Shown==ULDWorkshop::ETab::Offers?TEXT("offers"):Shown==ULDWorkshop::ETab::Library?TEXT("library")
            :Shown==ULDWorkshop::ETab::Shop?TEXT("shop"):TEXT("stats");
        const FString At=FString::Printf(TEXT("%s %.0fx%.0f text %.2f"),Name,Case.Pixels.X,Case.Pixels.Y,Case.Text);
        const TArray<FString> Problems=Page->LayoutProblems();
        TestTrue(At+TEXT(": the layout has no faults ")+FString::Join(Problems,TEXT("; ")),Problems.IsEmpty());
        const auto& L=Page->Layout;
        TestTrue(At+TEXT(": the build has the Q, W, E and 本体 blocks"),L.Rows.Num()>=4&&L.Rows[0].bIsValid&&L.Rows[1].bIsValid&&L.Rows[2].bIsValid&&L.Rows[3].bIsValid);
        TestEqual(At+TEXT(": the five stats"),Count(ULDWorkshop::EHit::Stat),Page->View().Stats.Num());
        TestEqual(At+TEXT(": the four tabs"),Count(ULDWorkshop::EHit::Tab),4);
        TestEqual(At+TEXT(": element help is available without leaving the build"),Count(ULDWorkshop::EHit::Rules),2);
        for(int32 Reference=0;Reference<2;++Reference)
        {
            Page->PinHover(ULDWorkshop::EHit::Rules,INDEX_NONE,Reference);
            Frame(Case);
            const TArray<FString> HelpProblems=Page->LayoutProblems();
            TestTrue(At+TEXT(": element help fits without scrolling ")+FString::Join(HelpProblems,TEXT("; ")),HelpProblems.IsEmpty());
            TestTrue(At+TEXT(": element help has a visible card"),L.Card.bIsValid);
            TestTrue(At+TEXT(": element help stays below the board header"),Algo::AllOf(L.Boxes,[&L](const auto& Box)
                {return Box.Hit.Kind!=ULDWorkshop::EHit::Tab||L.Card.Min.Y>=Box.Box.Max.Y;}));
        }
        Page->PinHover(ULDWorkshop::EHit::None,INDEX_NONE,INDEX_NONE);
        Page->ProbeClick(ULDWorkshop::EHit::Rules,INDEX_NONE,1);
        Frame(Case);
        TestEqual(At+TEXT(": both element choices plus back and the shield are hit-testable"),Count(ULDWorkshop::EHit::Pair),12);
        Page->ProbeClick(ULDWorkshop::EHit::Pair,0,1);
        Page->ProbeClick(ULDWorkshop::EHit::Pair,1,3);
        Frame(Case);
        TestTrue(At+TEXT(": pair preview fits above the action bar"),L.Tree.bIsValid&&(!L.Band.bIsValid||L.Tree.Max.Y<L.Band.Min.Y));
        TestTrue(At+TEXT(": escape returns to the same tab"),Page->CancelInteraction()&&Page->ShownTab()==Shown);
        Frame(Case);
        TestTrue(At+TEXT(": the smallest text (15 design px) keeps 10 physical px"),15.f*L.F*L.K>=9.9f);
        if(Shown==ULDWorkshop::ETab::Offers)
        {
            TestEqual(At+TEXT(": every batch shows"),L.Batches.Num(),4);
            TestEqual(At+TEXT(": every batch shows its three options"),Count(ULDWorkshop::EHit::Option),4*3);
            // An option hovered: its card beside the right wing, still no faults.
            Page->PinHover(ULDWorkshop::EHit::Option,0,1);
            Frame(Case);
            const TArray<FString> Hovered=Page->LayoutProblems();
            TestTrue(At+TEXT(": the hovered layout has no faults ")+FString::Join(Hovered,TEXT("; ")),Hovered.IsEmpty());
            TestTrue(At+TEXT(": the hover card stands left of the right wing"),L.Card.bIsValid&&L.Card.Max.X<=L.Right.Min.X);
            const auto Saved=View.CardOffer;
            const auto SavedStats=Input.Stats;
            const auto SavedBody=View.Cards[2];
            Input.Stats=LDHUD::CardStatsOf(View.Level,Input.Attributes,&Content.Parameters);
            Input.Stats.AttackSpeedUncappedP2=23000;
            View.Cards[2].DefinitionId=TEXT("card_heavy_mallet");
            ++View.BuildRevision;
            for(const TCHAR* Id:{TEXT("build_juggle"),TEXT("build_run_hit"),TEXT("build_wave"),TEXT("build_rot"),
                TEXT("build_gang"),TEXT("build_demolish"),TEXT("card_hands_first")})
            {
                View.CardOffer.Options[1]=FName(Id);
                View.CardOffer.Source=FName(Id)==TEXT("card_hands_first")?ELDCardOfferSource::LevelUp:ELDCardOfferSource::BuildCard;
                ++View.CardOffer.OfferRevision;++View.ProgressionRevision;
                Frame(Case);
                const FString NameAt=At+TEXT(" ")+Id;
                const auto Lines=Page->ProbeOptionLines(0,1);
                const auto Face=LDHUD::CardFace(FName(Id),&Content,Input.Stats);
                const auto Faults=Page->LayoutProblems();
                TestTrue(NameAt+TEXT(": entire sentence without truncation"),Face.bKnown&&!Lines.IsEmpty()&&FString::Join(Lines,TEXT(""))==Face.SentencePlain);
                TestTrue(NameAt+TEXT(": hover fits ")+FString::Join(Faults,TEXT("; ")),L.Card.bIsValid&&Faults.IsEmpty());
                if(FName(Id)==TEXT("card_hands_first"))
                {
                    const auto Hover=Page->InfoOf({ULDWorkshop::EHit::Option,0,1});
                    TestTrue(NameAt+TEXT(": the installed mallet is reflected in the offer"),
                        FString::Join(Hover.Formula,TEXT(" ")).Contains(TEXT("当前和「千斤重锤」同装：【折算 ×25% → 2.5%】")));
                }
                AddInfo(NameAt+TEXT(": ")+FString::Join(Lines,TEXT(" | ")));
            }
            // P3-D: every card's short face (≤20 characters) shows whole on the frozen option, never "…": in two lines at 100%
            // text, the third reserved line allowed at 125%; the foot line carries the card's whole foot (≤9 characters) at both
            // sizes; the hover keeps the foot and the supplementary line; a card without them shows neither.
            int32 ThirdLines=0;
            for(const FLDDemoCardDefinition& CardRow:Content.Cards)
            {
                View.CardOffer.Options[1]=FName(*CardRow.Id);
                View.CardOffer.Source=CardRow.Form==ELDCardForm::Build?ELDCardOfferSource::BuildCard:ELDCardOfferSource::LevelUp;
                ++View.CardOffer.OfferRevision;++View.ProgressionRevision;
                Frame(Case);
                const FString CardAt=At+TEXT(" ")+CardRow.Id;
                const TArray<FString> FaceLines=Page->ProbeOptionLines(0,1);
                const LDHUD::FCardFaceView ShortFace=LDHUD::CardFace(FName(*CardRow.Id),&Content,Input.Stats);
                const LDBuildRing::FOption* Offered=Page->OptionOf(ULDWorkshop::FHit{ULDWorkshop::EHit::Option,0,1});
                const int32 MaxFaceLines=Case.Text>1.f?3:2;
                if(!TestTrue(FString::Printf(TEXT("%s: the whole face sentence within %d lines: %s"),*CardAt,MaxFaceLines,*FString::Join(FaceLines,TEXT(" | "))),
                    ShortFace.bKnown&&Offered&&Offered->Id==FName(*CardRow.Id)&&!FaceLines.IsEmpty()&&FaceLines.Num()<=MaxFaceLines
                    &&FString::Join(FaceLines,TEXT(""))==Offered->Text)){continue;}
                ThirdLines+=FaceLines.Num()>2?1:0;
                const FString FootShown=Page->ProbeOptionFoot(0,1);
                const bool bRefused=!Offered->bFits&&!Offered->Miss.IsEmpty();
                using ERadar=LDBuildRing::ERadar;
                if(bRefused){TestTrue(CardAt+TEXT(": a refusal says why: ")+FootShown,Offered->Radar.Kind==ERadar::Refused&&FootShown.StartsWith(TEXT("× ")));}
                else
                {
                    // Whole, in one of its wordings; a build card always says where it goes, and the card's own foot leads unless a
                    // recipe has more to say.
                    TestTrue(CardAt+TEXT(": the foot line is whole: ")+FootShown,FootShown.IsEmpty()?Offered->Radar.Lines.IsEmpty():Offered->Radar.Lines.Contains(FootShown));
                    TestTrue(CardAt+TEXT(": a build card that fits says how"),Offered->Form!=ELDCardForm::Build||!FootShown.IsEmpty());
                    if(Offered->Radar.Kind==ERadar::Fits&&!ShortFace.Foot.IsEmpty())
                    {TestTrue(CardAt+TEXT(": the foot line carries the card's own foot: ")+FootShown,FootShown.EndsWith(ShortFace.Foot));}
                }
                const ULDWorkshop::FInfo CardHover=Page->InfoOf(ULDWorkshop::FHit{ULDWorkshop::EHit::Option,0,1});
                TArray<FString> Expected;
                if(!ShortFace.Foot.IsEmpty()){Expected.Add(ShortFace.Foot);}
                if(!ShortFace.Detail.IsEmpty()){Expected.Add(ShortFace.Detail);}
                TestTrue(CardAt+TEXT(": the hover's dim lines are the foot and the detail: ")+FString::Join(CardHover.Details,TEXT(" | ")),CardHover.Details==Expected);
                // Results by default, the equations with Alt; never a glossary or the fixed click tutorial.
                TestFalse(CardAt+TEXT(": the hover shows no equation: ")+FString::Join(CardHover.Formula,TEXT(" | ")),
                    CardHover.Formula.ContainsByPredicate([](const FString& Row){return Row.Contains(TEXT(" = "));}));
                TestFalse(CardAt+TEXT(": the hover repeats no click tutorial"),CardHover.Hint.Contains(TEXT("点击装到")));
                if(CardHover.bFolded)
                {
                    Page->PinFormula(true);
                    const ULDWorkshop::FInfo Spelled=Page->InfoOf(ULDWorkshop::FHit{ULDWorkshop::EHit::Option,0,1});
                    TestTrue(CardAt+TEXT(": Alt spells the numbers out"),!Spelled.bFolded&&(Spelled.Formula!=CardHover.Formula||Spelled.Costs!=CardHover.Costs));
                    Frame(Case);
                    const TArray<FString> SpelledFaults=Page->LayoutProblems();
                    TestTrue(CardAt+TEXT(": the spelled-out hover fits ")+FString::Join(SpelledFaults,TEXT("; ")),SpelledFaults.IsEmpty());
                    Page->PinFormula(false);
                    Frame(Case);
                }
                const TArray<FString> CardFaults=Page->LayoutProblems();
                TestTrue(CardAt+TEXT(": the hover with its detail fits ")+FString::Join(CardFaults,TEXT("; ")),L.Card.bIsValid&&CardFaults.IsEmpty());
            }
            AddInfo(FString::Printf(TEXT("%s: %d of %d card faces take the option's third line"),*At,ThirdLines,Content.Cards.Num()));
            Input.Stats=SavedStats;View.Cards[2]=SavedBody;++View.BuildRevision;
            View.CardOffer=Saved;++View.ProgressionRevision;
            Frame(Case);
        }
        else if(Shown==ULDWorkshop::ETab::Library){TestEqual(At+TEXT(": every library card shows"),Count(ULDWorkshop::EHit::Hand),Page->View().Hand.Num());}
        else if(Shown==ULDWorkshop::ETab::Stats)
        {
            // PV-03: every attribute row and the 现在 / 只看永久 switch; a row's sources open beside the wing without faults.
            TestEqual(At+TEXT(": every attribute row shows"),Count(ULDWorkshop::EHit::Sheet),Page->Sheet().Rows.Num());
            TestTrue(At+TEXT(": the sheet has its eleven rows"),Page->Sheet().Rows.Num()==int32(ELDProjectedAttribute::Count));
            TestEqual(At+TEXT(": the switch's two halves"),Count(ULDWorkshop::EHit::SheetMode),2);
            Page->PinHover(ULDWorkshop::EHit::Sheet,INDEX_NONE,3);
            Frame(Case);
            const TArray<FString> Opened=Page->LayoutProblems();
            TestTrue(At+TEXT(": a row's sources fit without faults ")+FString::Join(Opened,TEXT("; ")),Opened.IsEmpty());
            TestTrue(At+TEXT(": the sources stand left of the right wing"),L.Card.bIsValid&&L.Card.Max.X<=L.Right.Min.X);
            Page->PinHover(ULDWorkshop::EHit::None,INDEX_NONE,INDEX_NONE);
        }
        else
        {
            TestEqual(At+TEXT(": the shelf and the build-card offer"),Count(ULDWorkshop::EHit::Shop),5);
            // Q's icon opens its delivery tree, which ends with the 攻击/非攻击 node; the layout stays clean.
            TestTrue(At+TEXT(": Q's icon takes the pointer for its delivery tree"),L.Boxes.ContainsByPredicate([](const auto& Each)
                {return Each.Hit==ULDWorkshop::FHit{ULDWorkshop::EHit::Deliveries,1,INDEX_NONE};}));
            Page->Click(ULDWorkshop::FHit{ULDWorkshop::EHit::Deliveries,1,INDEX_NONE},false);
            Frame(Case);
            const TArray<FString> TreeFaults=Page->LayoutProblems();
            TestTrue(At+TEXT(": the open delivery tree has no faults ")+FString::Join(TreeFaults,TEXT("; ")),TreeFaults.IsEmpty());
            TestTrue(At+TEXT(": the delivery tree ends with the 攻击/非攻击 node"),L.Tree.bIsValid&&Count(ULDWorkshop::EHit::Toggle)==1);
            TestTrue(At+TEXT(": a press on the tree's nodes, the toggle or its icon keeps the tree for the click"),
                ULDWorkshop::KeepsTreeOpen(ULDWorkshop::EHit::Choice)&&ULDWorkshop::KeepsTreeOpen(ULDWorkshop::EHit::Toggle)
                &&ULDWorkshop::KeepsTreeOpen(ULDWorkshop::EHit::Deliveries)&&!ULDWorkshop::KeepsTreeOpen(ULDWorkshop::EHit::Row));
            Page->CloseTree();
        }
    }
    // The model: the E row waits for R2, W is new in R1, the batches name their source and kind.
    const LDBuildRing::FView& Model=Page->View();
    TestTrue(TEXT("E is locked until R2"),Model.Hosts[3].bLocked&&Model.Hosts[3].UnlockRest==2);
    TestTrue(TEXT("W is the slot R1 opened"),Model.Hosts[2].bFresh&&!Model.Hosts[1].bFresh);
    TestTrue(TEXT("A level-up batch is named by its level, a build-card batch by its kind"),Model.Batches[0].Source==TEXT("Lv3")&&Model.Batches[0].Kind==TEXT("牌")
        &&Model.Batches[1].Kind==TEXT("构筑牌"));
    TestTrue(TEXT("A build option's face fits some row or says why none takes it"),Model.Batches[1].Options.Num()==3
        &&Algo::AllOf(Model.Batches[1].Options,[](const LDBuildRing::FOption& Option){return Option.bFits!=!Option.Miss.IsEmpty();}));
    TestTrue(TEXT("Two copies of one body card install as one face of two"),Model.Hosts[0].Cards.ContainsByPredicate([](const LDBuildRing::FCard& Card){return Card.Copies==2;}));
    TestTrue(TEXT("The shop is open in a rest"),Model.bShop&&Model.bShopOpen);
    // Stash: the first batch folds and goes last; the next becomes the open one.
    Page->ShowTab(ULDWorkshop::ETab::Offers);Page->PinHover(ULDWorkshop::EHit::None,INDEX_NONE,INDEX_NONE);
    const FGuid First=Model.Batches[0].Offer;
    Page->Click(ULDWorkshop::FHit{ULDWorkshop::EHit::Stash,0,INDEX_NONE},false);
    Frame(FCase{FVector2D(1920,1080),1.f});
    TestTrue(TEXT("A stashed batch goes to the end, folded"),Page->BatchOf(3)&&Page->BatchOf(3)->Offer==First&&!Page->IsExpanded(3));
    TestTrue(TEXT("The next batch is open first"),Page->IsExpanded(0)&&Page->BatchOf(0)->Offer==Model.Batches[1].Offer);
    // Only the final field reopens the shelf during the death wait.
    Input.RestIndex=INDEX_NONE;View.LifePhase=ELDLifePhase::Dead;Input.Stage=LDProgression::EMatchStage::Live;
    Frame(FCase{FVector2D(1920,1080),1.f});
    TestTrue(TEXT("The death wait's shop is shown closed"),Page->View().bShop&&!Page->View().bShopOpen);
    Input.Stage=LDProgression::EMatchStage::FinalField;
    Frame(FCase{FVector2D(1920,1080),1.f});
    TestTrue(TEXT("The final opens the shelf even while waiting to respawn"),Page->View().bShopOpen);
    Input.Stage=LDProgression::EMatchStage::Live;
    // The field: no page, only the chip; the stat ring while the ring key is held.
    Input.Mode=ULDWorkshop::EMode::Closed;View.LifePhase=ELDLifePhase::Alive;Input.bStatRing=false;
    for(int32 Tick=0;Tick<12;++Tick){Frame(FCase{FVector2D(1920,1080),1.f});}
    int32 FieldParts=0;for(const auto& Each:Page->Layout.Boxes){FieldParts+=!Each.bBoard;}
    TestTrue(TEXT("The field draws only its chip"),FieldParts==1&&Count(ULDWorkshop::EHit::Chip)==1
        &&Page->Layout.Chip.Min.X>=float(Page->GetCachedGeometry().AbsoluteToLocal(FVector2D(Input.Band.Right,0.)).X));
    Input.bStatRing=true;
    Frame(FCase{FVector2D(1920,1080),1.f});
    TestEqual(TEXT("The held ring key shows one wedge per stat"),Count(ULDWorkshop::EHit::Stat),Page->View().Stats.Num());
    {
        const auto& L=Page->Layout;
        const float Mid=(L.RingInner+L.RingOuter)*.5f;
        const int32 Stats=Page->View().Stats.Num();
        for(int32 Stat=0;Stat<Stats;++Stat)
        {
            const FVector2D At=LDRingPaint::Polar(L.RingCentre,Mid,360.f*Stat/Stats);
            TestTrue(FString::Printf(TEXT("Wedge %d takes the pointer at its middle"),Stat),Page->HitAt(At)==ULDWorkshop::FHit{ULDWorkshop::EHit::Stat,INDEX_NONE,Stat});
            const FVector2D Seam=LDRingPaint::Polar(L.RingCentre,Mid,360.f*(Stat+.5f)/Stats);
            TestTrue(FString::Printf(TEXT("Seam %d takes no pointer to prevent border misclicks"),Stat),Page->HitAt(Seam).IsNone());
        }
        TestTrue(TEXT("The ring's centre and the world beyond it take no pointer"),Page->HitAt(L.RingCentre).IsNone()
            &&Page->HitAt(L.RingCentre+FVector2D(L.RingOuter+20.f,0.)).IsNone());
    }
    TestTrue(TEXT("The field layout has no faults"),Page->LayoutProblems().IsEmpty());
    // Cursor-centric latch, viewport edge clamping for all corners and hovered sectors, and instant release pass-through.
    Input.bStatRing=false;
    Page->PinRing(false);
    {
        // Before the next layout drops the wedges, a released ring already lets the pointer through.
        const FVector2D Wedge=LDRingPaint::Polar(Page->Layout.RingCentre,(Page->Layout.RingInner+Page->Layout.RingOuter)*.5f,0.f);
        Page->Present(Input);
        TestTrue(TEXT("A released ring takes no pointer even before its next layout"),Page->HitAt(Wedge).IsNone());
    }
    Frame(FCase{FVector2D(1920,1080),1.f});
    TestTrue(TEXT("Releasing the ring key drops hit testing on the first frame even while closing"),
        Page->Layout.RingOuter==0.f&&Count(ULDWorkshop::EHit::Stat)==0);
    Page->PinRing(true,FVector2D(640.,360.));
    Frame(FCase{FVector2D(1920,1080),1.f});
    TestTrue(TEXT("Opening latches the cursor position"),Page->Layout.RingCentre.Equals(FVector2D(640.,360.),.5f));
    Page->PinnedRingOrigin=FVector2D(1100.,700.);
    Frame(FCase{FVector2D(1920,1080),1.f});
    TestTrue(TEXT("While held, the latched ring position stays fixed"),Page->Layout.RingCentre.Equals(FVector2D(640.,360.),.5f));
    for(const FVector2D Corner:{FVector2D(10.,10.),FVector2D(1910.,10.),FVector2D(10.,1070.),FVector2D(1910.,1070.)})
    {
        Page->PinRing(false);
        Frame(FCase{FVector2D(1920,1080),1.25f});
        Page->PinRing(true,Corner);
        for(int32 Stat=0;Stat<Page->View().Stats.Num();++Stat)
        {
            Page->PinHover(ULDWorkshop::EHit::Stat,INDEX_NONE,Stat);
            Frame(FCase{FVector2D(1920,1080),1.25f});
            const TArray<FString> EdgeFaults=Page->LayoutProblems();
            TestTrue(FString::Printf(TEXT("Corner (%.0f,%.0f) stat %d stays inside screen without overlap: %s"),
                Corner.X,Corner.Y,Stat,*FString::Join(EdgeFaults,TEXT("; "))),EdgeFaults.IsEmpty()&&Page->Layout.RingCallout.bIsValid);
        }
    }
    Page->PinRing(false);
    Page->PinHover(ULDWorkshop::EHit::None,INDEX_NONE,INDEX_NONE);
    {
        // A long shelf and a library of every card page instead of dropping what does not fit: each page is clean and every
        // item shows on one of them (zero scroll, APP_SPEC §7).
        Input.Mode=ULDWorkshop::EMode::Open;View.LifePhase=ELDLifePhase::Alive;Input.Stage=LDProgression::EMatchStage::Rest;Input.RestIndex=1;
        int32 Extra=0;
        for(const FLDDemoCardDefinition& Card:Content.Cards)
        {
            if(Card.Form!=ELDCardForm::Build||Extra>=12){continue;}
            FLDShopSlotView& Shelf=View.Shop.Slots.AddDefaulted_GetRef();Shelf.Kind=ELDShopItemKind::Card;Shelf.DefinitionId=FName(*Card.Id);Shelf.Price=2;
            ++Extra;
        }
        uint16 Serial=1000;
        for(const FLDDemoCardDefinition& Card:Content.Cards)
        {
            FLDCardInstanceView& Owned=View.Cards.AddDefaulted_GetRef();Owned.Serial=Serial++;Owned.DefinitionId=FName(*Card.Id);
        }
        // Reopen before selecting a tab, as the workshop chooses its default tab on opening.
        Frame(FCase{FVector2D(1920,1080),1.25f});
        for(const ULDWorkshop::ETab Shown:{ULDWorkshop::ETab::Library,ULDWorkshop::ETab::Shop})
        {
            const bool bLibrary=Shown==ULDWorkshop::ETab::Library;
            Page->ShowTab(Shown);
            Frame(FCase{FVector2D(1920,1080),1.25f});
            const int32 Total=bLibrary?Page->View().Hand.Num():Page->View().Shop.Num();
            const int32 Pages=Page->PageCount();
            int32 Seen=0;
            for(int32 Index=0;Index<Pages;++Index)
            {
                const TArray<FString> Faults=Page->LayoutProblems();
                TestTrue(FString::Printf(TEXT("%s page %d has no faults %s"),bLibrary?TEXT("library"):TEXT("shop"),Index+1,*FString::Join(Faults,TEXT("; "))),Faults.IsEmpty());
                Seen+=Count(bLibrary?ULDWorkshop::EHit::Hand:ULDWorkshop::EHit::Shop);
                Page->Click(ULDWorkshop::FHit{ULDWorkshop::EHit::Page,INDEX_NONE,1},false);
                Frame(FCase{FVector2D(1920,1080),1.25f});
            }
            TestEqual(FString::Printf(TEXT("Every %s item shows on one of the pages"),bLibrary?TEXT("library"):TEXT("shop")),Seen,Total);
            if(!bLibrary){TestTrue(TEXT("The long shelf takes more than one page"),Pages>1);}
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildPageIntentTest,"Lockdown.Rules.BuildPageIntent",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDBuildPageIntentTest::RunTest(const FString& Parameters)
{
    // A click is an intent through the existing command owner: an option is picked from its own batch (installed on its
    // suggested place; a right click only collects it), a reroll names its batch, an option dragged onto a row installs
    // there, a library card goes to its suggested row, an installed card goes back, a card of another form and a locked row
    // are refused locally with one line and no command.
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    FName Table;
    if(!PageRegisterNames(*this,Content,Table)){return false;}
    ON_SCOPE_EXIT{if(!Table.IsNone()){FStringTableRegistry::Get().UnregisterStringTable(Table);}};
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!TestNotNull(TEXT("The intent fixture has a world"),World)){return false;}
    ON_SCOPE_EXIT{World->DestroyWorld(false);};
    ULDWorkshop* Page=NewObject<ULDWorkshop>(World);Page->Initialize();Page->TakeWidget();
    ULDComponentStorage* Storage=NewObject<ULDComponentStorage>(World);
    ULDChoicesPanel* Tray=NewObject<ULDChoicesPanel>(World);
    TArray<FLDBuildCommand> Sent;
    const auto Submit=[&Sent](const FLDBuildCommand& Command,ELDGrowthReason& Reason){Sent.Add(Command);Reason=ELDGrowthReason::None;return uint64(Sent.Num());};
    Storage->SubmitBuild=Submit;Storage->PeekRequestId=[&Sent](){return uint64(Sent.Num()+1);};
    Tray->SubmitBuild=Submit;Tray->PeekRequestId=[&Sent](){return uint64(Sent.Num()+1);};
    TArray<FString> Lines;
    Page->Notify=[&Lines](const FString& Line){Lines.Add(Line);};
    Tray->Notify=[&Lines](const FString& Line){Lines.Add(Line);};
    Page->Storage=Storage;Page->Choices=Tray;
    FLDProgressionView View=PageFixtureView(Content);
    const auto Answer=[&]()
    {
        // The command owners answer the last request (rejected), so the next one may go.
        FLDSubmitResult Result;Result.Family=ELDGrowthFamily::Build;Result.Generation=1;Result.RequestId=Sent.Num();Result.Status=ELDAdmissionStatus::AdmissionRejected;
        Storage->HandleSubmit(Result);Tray->HandleSubmit(Result);
    };
    Storage->Present(&View,1,LDProgression::EMatchStage::Rest,ELDLifePhase::Alive,&Content,true);
    Tray->Present(View,1,1,ELDLifePhase::Alive,LDProgression::EMatchStage::Rest,&Content,LDHUD::FSlotKeys());
    ULDWorkshop::FInput Input;Input.Mode=ULDWorkshop::EMode::Open;Input.bShown=true;Input.Progression=&View;Input.Match=1;Input.Content=&Content;
    Input.Stage=LDProgression::EMatchStage::Rest;Input.RestIndex=1;
    Page->Present(Input);
    using EHit=ULDWorkshop::EHit;
    // A click on a banked batch's option picks it from that batch.
    Page->Click(ULDWorkshop::FHit{EHit::Option,2,1},false);
    TestTrue(TEXT("A click picks the option from its own batch and installs it on its suggested place"),Sent.Num()==1&&Sent[0].Kind==ELDBuildCommandKind::PickCard
        &&Sent[0].OfferId==View.BankedOffers[1].OfferId&&Sent[0].OfferRevision==View.BankedOffers[1].OfferRevision
        &&Sent[0].bInstallIfPossible==(Page->View().Batches[2].Options[1].TargetHost!=INDEX_NONE));
    Answer();
    Page->Click(ULDWorkshop::FHit{EHit::Option,0,0},true);
    TestTrue(TEXT("A right click only collects it"),Sent.Num()==2&&Sent[1].Kind==ELDBuildCommandKind::PickCard&&!Sent[1].bInstallIfPossible
        &&Sent[1].OfferId==View.CardOffer.OfferId);
    Answer();
    Page->Click(ULDWorkshop::FHit{EHit::Reroll,3,INDEX_NONE},false);
    TestTrue(TEXT("A batch's reroll names that batch"),Sent.Num()==3&&Sent[2].Kind==ELDBuildCommandKind::RerollCards&&Sent[2].OfferId==View.BankedOffers[2].OfferId);
    Answer();
    // FB-07: a batch's skip names that batch too (the rule pays CARDS.SkipPoints).
    Page->Click(ULDWorkshop::FHit{EHit::Skip,3,INDEX_NONE},false);
    TestTrue(TEXT("A batch's skip names that batch"),Sent.Num()==4&&Sent[3].Kind==ELDBuildCommandKind::SkipCards&&Sent[3].OfferId==View.BankedOffers[2].OfferId
        &&Sent[3].OfferRevision==View.BankedOffers[2].OfferRevision&&Sent[3].Option==FLDDefinitionWire());
    Answer();
    // The skip is not counted below: drop it so the remaining indices stay as they were.
    Sent.Pop();
    // An option of a build-card batch dragged onto the Q row: picked and installed there.
    Page->PressHit=ULDWorkshop::FHit{EHit::Option,1,0};Page->BeginDrag();
    Page->DropAt(ULDWorkshop::FHit{EHit::Row,1,INDEX_NONE});
    const LDHUD::FCraftPreview Preview=LDHUD::CraftPreview(View.BankedOffers[0].Options[0],View,&Content,LDHUD::FCardStats(),LDHUD::FSlotKeys());
    const bool bFitsQ=Preview.Slots.IsValidIndex(0)&&Preview.Slots[0].Fit==LDHUD::ECraftFit::Fits;
    TestTrue(TEXT("A dragged option installs on the row it is dropped on (or is refused with the preview's reason)"),
        bFitsQ?(Sent.Num()==4&&Sent[3].Kind==ELDBuildCommandKind::PickCard&&Sent[3].bInstallIfPossible&&Sent[3].CardTarget==ELDCardTargetKind::Skill)
              :(Sent.Num()==3&&!Lines.IsEmpty()));
    if(bFitsQ){Answer();}
    const int32 Before=Sent.Num();
    // A locked row says which rest opens it.
    Lines.Reset();
    Page->Click(ULDWorkshop::FHit{EHit::Row,3,INDEX_NONE},false);
    TestTrue(TEXT("A locked row names its rest without a command"),Sent.Num()==Before&&Lines.Num()==1&&Lines[0].Contains(TEXT("R2")));
    // A body card from the library on a skill row is refused locally; on the body row it installs.
    const int32 Body=Page->View().Hand.IndexOfByPredicate([](const LDBuildRing::FCard& Card){return Card.Form==ELDCardForm::Body;});
    if(!TestTrue(TEXT("The fixture stores a body card"),Body!=INDEX_NONE)){return false;}
    Page->Selected=Page->View().Hand[Body].Key;
    Page->Click(ULDWorkshop::FHit{EHit::Row,2,INDEX_NONE},false);
    TestTrue(TEXT("A body card on a skill row is refused locally without a command"),Sent.Num()==Before&&Lines.Num()==2);
    Page->Click(ULDWorkshop::FHit{EHit::Row,0,INDEX_NONE},false);
    TestTrue(TEXT("A body card on the body row sends the storage's install"),Sent.Num()==Before+1&&Sent.Last().Kind==ELDBuildCommandKind::InstallCard
        &&Sent.Last().CardTarget==ELDCardTargetKind::Body&&Sent.Last().ExpectedBuildRevision==View.BuildRevision);
    Answer();
    Page->Selected=NAME_None;
    Page->Click(ULDWorkshop::FHit{EHit::Installed,0,0},false);
    TestTrue(TEXT("A click on an installed card sends the storage's uninstall"),Sent.Num()==Before+2&&Sent.Last().Kind==ELDBuildCommandKind::UninstallCard);
    Answer();
    ULDControlSettings* Controls=NewObject<ULDControlSettings>();
    Controls->ResetBindings();
    FString KeyError;
    if(!TestTrue(TEXT("The two actions rebind independently"),Controls->Rebind(TEXT("Pick1"),EKeys::Z,KeyError)
        &&Controls->Rebind(TEXT("QuickPick1"),EKeys::X,KeyError))){return false;}
    Input.SetPickHints(*Controls);
    Page->Present(Input);
    Page->ComputeLayout(FGeometry::MakeRoot(FVector2D(1920,1080),FSlateLayoutTransform()));
    const int32 Batch=Page->KeyBatch();
    if(!TestTrue(TEXT("The offer page has a keyboard batch"),Batch!=INDEX_NONE)){return false;}
    const FString Hint=Page->PickHint({EHit::Option,Batch,0});
    TestTrue(TEXT("The actionable card names both rebound actions"),Hint.Contains(TEXT("Z 拿牌"))&&Hint.Contains(TEXT("Alt+X 仅入包"))
        &&Page->PickHint({EHit::Option,Batch+1,0}).IsEmpty());
    TestTrue(TEXT("The shown Alt chord collects without installing"),Page->HandleKey(Controls->SlotOf(LDControlActions::QuickPicks(),EKeys::X),true)
        &&Sent.Num()==Before+3&&!Sent.Last().bInstallIfPossible);
    Answer();
    TestTrue(TEXT("The shown plain binding requests the recommended slot"),Page->HandleKey(Controls->SlotOf(LDControlActions::Picks(),EKeys::Z),false)
        &&Sent.Num()==Before+4&&Sent.Last().bInstallIfPossible==(Page->View().Batches[Batch].Options[0].TargetHost!=INDEX_NONE));
    Answer();
    // The death wait's shop refuses locally.
    const int32 BeforeDeath=Sent.Num();
    Input.RestIndex=INDEX_NONE;View.LifePhase=ELDLifePhase::Dead;Input.Stage=LDProgression::EMatchStage::Live;
    Page->Present(Input);
    Lines.Reset();
    Page->Click(ULDWorkshop::FHit{EHit::Shop,INDEX_NONE,0},false);
    TestTrue(TEXT("The death wait's shop sends nothing and says why"),Sent.Num()==BeforeDeath&&Lines.Num()==1);
    // Respawning closes the death-wait page while a card press may still own Slate's pointer.
    const TSharedRef<SWidget> PageWidget=Page->TakeWidget();
    const TSharedRef<SWindow> Window=SNew(SWindow).ClientSize(FVector2D(1920,1080))[PageWidget];
    const FGeometry Geometry=FGeometry::MakeRoot(FVector2D(1920,1080),FSlateLayoutTransform());
    FArrangedChildren PathWidgets(EVisibility::All);
    PathWidgets.AddWidget(FArrangedWidget(Window,Geometry));
    PathWidgets.AddWidget(FArrangedWidget(PageWidget,Geometry));
    const FWidgetPath Path(Window,PathWidgets);
    const TSharedPtr<FSlateUser> User=FSlateApplication::Get().GetUser(FSlateApplication::Get().GetUserIndexForMouse());
    if(!TestTrue(TEXT("The death-wait card press captures the real Slate pointer"),
        User.IsValid()&&User->SetPointerCaptor(FSlateApplication::CursorPointerIndex,PageWidget,Path))){return false;}
    ON_SCOPE_EXIT{User->ReleaseCursorCapture();};
    Page->bPressing=true;
    Input.Mode=ULDWorkshop::EMode::Closed;View.LifePhase=ELDLifePhase::Alive;View.Life=2;
    Page->Present(Input);
    TestFalse(TEXT("Respawn releases the closed build page's mouse capture without Escape"),PageWidget->HasMouseCapture());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildPagePredictableTest,"Lockdown.Rules.BuildPagePredictable",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDBuildPagePredictableTest::RunTest(const FString& Parameters)
{
    // Build changes say what they will do before they happen: a full build's pick says it goes to the bag (FB-02), every path
    // that loses a milestone tier asks once more (FB-03), the shop greys what the points do not cover and names what cannot be
    // taken back (FB-06), hover cards list every change (PV-01, PV-02), and a full build's replace goes through (review A/B).
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    FName Table;
    if(!PageRegisterNames(*this,Content,Table)){return false;}
    ON_SCOPE_EXIT{if(!Table.IsNone()){FStringTableRegistry::Get().UnregisterStringTable(Table);}};
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!TestNotNull(TEXT("The fixture has a world"),World)){return false;}
    ON_SCOPE_EXIT{World->DestroyWorld(false);};
    ULDWorkshop* Page=NewObject<ULDWorkshop>(World);Page->Initialize();Page->TakeWidget();
    ULDComponentStorage* Storage=NewObject<ULDComponentStorage>(World);
    ULDChoicesPanel* Tray=NewObject<ULDChoicesPanel>(World);
    TArray<FLDBuildCommand> Sent;
    const auto Submit=[&Sent](const FLDBuildCommand& Command,ELDGrowthReason& Reason){Sent.Add(Command);Reason=ELDGrowthReason::None;return uint64(Sent.Num());};
    Storage->SubmitBuild=Submit;Storage->PeekRequestId=[&Sent](){return uint64(Sent.Num()+1);};
    Tray->SubmitBuild=Submit;Tray->PeekRequestId=[&Sent](){return uint64(Sent.Num()+1);};
    TArray<FString> Lines;
    Page->Notify=[&Lines](const FString& Line){Lines.Add(Line);};
    Tray->Notify=[&Lines](const FString& Line){Lines.Add(Line);};
    Storage->Notify=[&Lines](const FString& Line){Lines.Add(Line);};
    Page->Storage=Storage;Page->Choices=Tray;
    using EHit=ULDWorkshop::EHit;
    TArray<FName> Body;
    for(const FLDDemoCardDefinition& Card:Content.Cards){if(Card.Form!=ELDCardForm::Build){Body.Add(FName(*Card.Id));}}
    FLDProgressionView View=PageFixtureView(Content);
    ULDWorkshop::FInput Input;Input.Mode=ULDWorkshop::EMode::Open;Input.bShown=true;Input.Progression=&View;Input.Match=1;Input.Content=&Content;
    Input.Stage=LDProgression::EMatchStage::Rest;Input.RestIndex=1;
    const FLDAttributeProjectionResult Projected=LDAttributeProjection::Project(FLDAttributeBuildValues(8,{}),*Catalog);
    if(!TestTrue(TEXT("The level-8 build projects"),Projected.IsSuccess())){return false;}
    for(const FLDAttributeContributions& Contribution:Projected.Value->Contributions)
    {
        FLDCombatAttributeRowView& Row=Input.Attributes.AddDefaulted_GetRef();Row.Attribute=uint8(Contribution.Attribute);Row.Final=Contribution.Final;
    }
    const auto Show=[&]()
    {
        Storage->Present(&View,1,LDProgression::EMatchStage::Rest,ELDLifePhase::Alive,&Content,true);
        Tray->Present(View,1,1,ELDLifePhase::Alive,LDProgression::EMatchStage::Rest,&Content,LDHUD::FSlotKeys());
        Page->Present(Input);
    };
    const auto Answer=[&]()
    {
        FLDSubmitResult Result;Result.Family=ELDGrowthFamily::Build;Result.Generation=1;Result.RequestId=Sent.Num();Result.Status=ELDAdmissionStatus::AdmissionRejected;
        Storage->HandleSubmit(Result);Tray->HandleSubmit(Result);
    };
    Show();

    // The comparison belongs to the receiving skill, not to the card's own explanation.
    {
        const LDBuildRing::FView& Model=Page->View();
        bool bCost=false;
        for(int32 Batch=0;Batch<Model.Batches.Num();++Batch)
        {
            for(int32 Option=0;Option<Model.Batches[Batch].Options.Num();++Option)
            {
                const LDBuildRing::FOption& Each=Model.Batches[Batch].Options[Option];
                const ULDWorkshop::FInfo Info=Page->InfoOf(ULDWorkshop::FHit{EHit::Option,Batch,Option});
                if(Info.Name.IsEmpty()){continue;}
                TestTrue(Info.Name+TEXT(": the hover previews no skill"),Info.Changes.IsEmpty()&&!Info.Costs.ContainsByPredicate([](const FString& Line)
                    {return Line.Contains(TEXT("→"))||Line.Contains(TEXT("装上后"));}));
                const LDHUD::FCardFormula Formula=LDHUD::CardFormula(&Content,Each.Id,LDHUD::FCardStats(),1);
                if(Formula.FlatCosts.IsEmpty()){continue;}
                const int32 CostLines=Info.Costs.FilterByPredicate([](const FString& Line){return Line.StartsWith(LDTerms::Momentum)||Line.StartsWith(TEXT("前摇"))
                    ||Line.StartsWith(LDTerms::WorkshopCooldown);}).Num();
                TestEqual(Info.Name+TEXT(": the cost is one line"),CostLines,1);
                bCost=true;
            }
        }
        if(!bCost){AddInfo(TEXT("No offered build card has a craft cost; the cost line was not exercised."));}
        Page->PinHover(EHit::Option,0,0);
        TestEqual(TEXT("A body card never predicts a skill change"),Page->PreviewOf().Host,int32(INDEX_NONE));
        Page->PinHover(EHit::None,INDEX_NONE,INDEX_NONE);
        // The hover states each fact once: no glossary paragraph under the numbers, whose lines already carry the values.
        for(int32 Batch=0;Batch<Model.Batches.Num();++Batch)
        {
            for(int32 Option=0;Option<Model.Batches[Batch].Options.Num();++Option)
            {
                const LDHUD::FCardFaceView Face=LDHUD::CardFace(Model.Batches[Batch].Options[Option].Id,&Content,LDHUD::FCardStats());
                if(!Face.bKnown){continue;}
                const ULDWorkshop::FInfo Info=Page->InfoOf(ULDWorkshop::FHit{EHit::Option,Batch,Option});
                TArray<FString> Said=Info.Formula;Said.Append(Info.Details);Said.Append(Info.Synergy);Said.Append(Info.Places);
                TestFalse(Face.Name+TEXT(": the hover copies no keyword explanation"),
                    Said.ContainsByPredicate([&Face](const FString& Line){return Face.Keywords.Contains(Line)||Line.Contains(TEXT("<b>"));}));
                TestTrue(Face.Name+TEXT(": a build card compares the skills it could join, a body card none"),
                    Face.Form==ELDCardForm::Build?!Info.Places.IsEmpty():Info.Places.IsEmpty());
            }
        }
        // PV-02: the open page's stat hover reads before → after.
        const ULDWorkshop::FInfo Stat=Page->InfoOf(ULDWorkshop::FHit{EHit::Stat,INDEX_NONE,0});
        TestTrue(TEXT("A stat hover on the open page shows each attribute before → after"),
            Stat.Changes.ContainsByPredicate([](const FString& Line){return Line.Contains(TEXT("→"));}));
    }

    {
        const auto Saved=View.BankedOffers[0].Options;
        const int32 Installed=Page->View().Installed;
        View.BankedOffers[0].Options[0]=TEXT("build_blaze");++View.BankedOffers[0].OfferRevision;++View.ProgressionRevision;Show();
        Page->ShowTab(ULDWorkshop::ETab::Offers);
        const int32 Recommended=Page->View().Batches[1].Options[0].TargetHost;
        const int32 Before=Sent.Num();
        Page->PinHover(EHit::Option,1,0);
        const auto Hover=Page->PreviewOf();
        if(!TestTrue(TEXT("Hover follows the actual click target, including its behavior and cost"),
            Recommended>0&&Hover.Host==Recommended&&Hover.Slot&&Hover.Slot->bDefault&&!Hover.Slot->Impact.IsEmpty()
            &&Hover.Slot->WindupMs>Page->View().Hosts[Recommended].WindupMs)){return false;}
        Page->PinDrag(1,0,Recommended==1?2:1);
        TestEqual(TEXT("Dragging overrides the recommendation"),Page->PreviewOf().Host,Recommended==1?2:1);
        Page->PinDrag(1,0,3);
        TestEqual(TEXT("A locked target never falls back to the suggested skill"),Page->PreviewOf().Host,INDEX_NONE);
        Page->PinHover(EHit::None,INDEX_NONE,INDEX_NONE);
        TestTrue(TEXT("Escape consumes the drag, not the open page"),Page->CancelInteraction()&&!Page->CancelInteraction()&&Page->IsOpen());
        TestTrue(TEXT("Cancel clears the row without submitting or changing the build"),!Page->PreviewOf().Slot&&Sent.Num()==Before
            &&Page->View().Installed==Installed);
        Page->PinHover(EHit::Option,1,0);Input.bReadOnly=true;Show();
        TestFalse(TEXT("Read-only offers never promise an install"),Page->PreviewOf().Slot!=nullptr);
        Input.bReadOnly=false;Page->PinHover(EHit::None,INDEX_NONE,INDEX_NONE);
        View.BankedOffers[0].Options=Saved;++View.BankedOffers[0].OfferRevision;++View.ProgressionRevision;Show();
        FLDProgressionView RecipeView=View;
        RecipeView.Cards.Reset();
        const auto PreviewMine=[&](){return LDHUD::CraftPreview(TEXT("build_mine"),RecipeView,&Content,Input.Stats,Input.Keys);};
        const auto First=PreviewMine();
        TestTrue(TEXT("One mine on a ground skill leaves a recipe one copy away"),
            First.Slots.IsValidIndex(1)&&First.Slots[1].RecipeChange.StartsWith(TEXT("再加 ")));
        auto& Mine=RecipeView.Cards.AddDefaulted_GetRef();Mine.Serial=1;Mine.DefinitionId=TEXT("build_mine");
        Mine.Target.Kind=ELDCardTargetKind::Skill;Mine.Target.Active=RecipeView.Actives[1].DefinitionId;
        const auto Second=PreviewMine();
        TestTrue(TEXT("The second mine previews the recipe actually chosen by the matcher"),
            Second.Slots.IsValidIndex(1)&&Second.Slots[1].RecipeChange==TEXT("配成 ")+LDHUD::ContentName(&Content,TEXT("recipe_minefield")));
        // The offered face says the same: one mine names the copy that would finish a recipe, the second names the recipe.
        {
            const auto Offered=[&](const FLDProgressionView& Of)
            {
                FLDProgressionView Offer=Of;
                Offer.bHasCardOffer=true;Offer.CardOffer.Options={FName(TEXT("build_mine"))};
                Offer.CardOffer.Source=ELDCardOfferSource::BuildCard;
                const LDHUD::FStorageView Bag=LDHUD::CardStorage(Offer,&Content);
                LDBuildRing::FInputs In;In.Progression=&Offer;In.Storage=&Bag;In.Content=&Content;In.Stats=Input.Stats;In.Keys=Input.Keys;
                const LDBuildRing::FView Built=LDBuildRing::Build(In);
                return Built.Batches.IsEmpty()?LDBuildRing::FRadar():Built.Batches[0].Options[0].Radar;
            };
            FLDProgressionView NoMine=RecipeView;NoMine.Cards.Reset();
            const LDBuildRing::FRadar Away=Offered(NoMine),Done=Offered(RecipeView);
            TestTrue(TEXT("One card short, the foot names the missing card and the recipe: ")+FString::Join(Away.Lines,TEXT(" | ")),
                Away.Kind==LDBuildRing::ERadar::OneAway&&!Away.Lines.IsEmpty()&&Away.Lines[0].StartsWith(TEXT("◆ 装["))&&Away.Lines[0].Contains(TEXT("再配「"))
                &&Away.Lines[0].Contains(TEXT("」→【")));
            TestTrue(TEXT("Completing it, the foot names the recipe: ")+FString::Join(Done.Lines,TEXT(" | ")),
                Done.Kind==LDBuildRing::ERadar::Completes&&!Done.Lines.IsEmpty()
                &&Done.Lines[0].Contains(TEXT("配成【")+LDHUD::ContentName(&Content,TEXT("recipe_minefield"))+TEXT("】")));
        }
        // P1-E: the copies the recipe asks for stay whole (no 折算 badge); one more folds by CARDS.DuplicateCopyShare.
        TestTrue(TEXT("The recipe's own second mine shows no 折算 badge"),Second.Slots.IsValidIndex(1)
            &&!Second.Slots[1].Changes.ContainsByPredicate([](const FString& Change){return Change.StartsWith(TEXT("【折算"));}));
        FLDCardInstanceView MineTwo=Mine;MineTwo.Serial=2;RecipeView.Cards.Add(MineTwo);
        const auto Third=PreviewMine();
        if(Third.Slots.IsValidIndex(1)&&Third.Slots[1].Fit==LDHUD::ECraftFit::Fits&&!Third.Slots[1].Changes.IsEmpty())
        {
            TestEqual(TEXT("A third mine past the recipe opens its changes with the 折算 badge"),Third.Slots[1].Changes[0],
                LDHUD::FoldBadge(Content.Parameters.Cards.DuplicateCopyShareBp));
        }
        else{AddInfo(TEXT("A third mine changes nothing on this ground skill; its 折算 badge is not shown"));}
    }
    // FB-06: a price the points do not cover greys with its reason; the build-card offer says it cannot be taken back.
    {
        View.UnspentPoints=1;Input.Progression=&View;Show();
        const LDBuildRing::FView& Model=Page->View();
        const int32 Shelf=Model.Shop.IndexOfByPredicate([](const LDBuildRing::FShopItem& Item){return Item.Kind==ELDShopItemKind::Card;});
        const int32 Offer=Model.Shop.IndexOfByPredicate([](const LDBuildRing::FShopItem& Item){return Item.Slot==FLDBuildCommand::ShopSkillPointSlot;});
        TestTrue(TEXT("A shelf card above the points is not affordable"),Shelf!=INDEX_NONE&&!Model.Shop[Shelf].bAffordable);
        TestTrue(TEXT("The build-card offer is marked final"),Offer!=INDEX_NONE&&Model.Shop[Offer].bFinal&&Model.Shop[Offer].Note.Contains(TEXT("限购")));
        if(Shelf!=INDEX_NONE)
        {
            const ULDWorkshop::FInfo Info=Page->InfoOf(ULDWorkshop::FHit{EHit::Shop,INDEX_NONE,Shelf});
            TestTrue(TEXT("An unaffordable item's hover says how many points it needs"),
                Info.Costs.ContainsByPredicate([](const FString& Line){return Line.Contains(TEXT("属性点不够"));})&&Info.Hint.Contains(TEXT("撤回")));
        }
        TestTrue(TEXT("The shelf refresh says it cannot be taken back"),Page->InfoOf(ULDWorkshop::FHit{EHit::ShopRefresh,INDEX_NONE,INDEX_NONE}).Hint.Contains(TEXT("不能撤回")));
        FLDBuildReceipt Bought;Bought.Header.Outcome=ELDReceiptOutcome::Applied;Bought.Kind=ELDBuildCommandKind::ShopBuy;
        Bought.DefinitionId=Body[0];Bought.PointsDelta=-2;Bought.UnspentPointsAfter=3;
        TestTrue(TEXT("A purchase receipt names its price and the points left"),LDHUD::BuildReceiptText(Bought,&Content).EndsWith(LDTerms::ShopPaid(2,3)));
        FLDProgressionView Before=View,After=View;
        Before.UndoKind=ELDBuildCommandKind::ShopBuy;Before.UndoCards={Body[0]};Before.UndoPoints=2;
        After.BuildRevision=Before.BuildRevision+1;
        TestTrue(TEXT("A later build command's view says the purchase can no longer be taken back"),
            LDWorkshop::UndoLapsedLine(Before,After,&Content).Contains(TEXT("已不能撤回")));
        TestTrue(TEXT("The same undo still offered lapses nothing"),LDWorkshop::UndoLapsedLine(Before,Before,&Content).IsEmpty());
        // A second sale of an identical card replaces the first one's undo: the first one has lapsed.
        {
            FLDProgressionView Next=Before;Next.BuildRevision=Before.BuildRevision+1;Next.UndoSerial=Before.UndoSerial+1;
            TestTrue(TEXT("An identical later step still says the earlier one lapsed"),
                LDWorkshop::UndoLapsedLine(Before,Next,&Content).Contains(TEXT("已不能撤回")));
        }
        // An undo that never went (the entry refused it) does not hide the later lapse notice.
        {
            const auto Kept=Tray->SubmitBuild;
            Tray->SubmitBuild=[](const FLDBuildCommand&,ELDGrowthReason& Reason){Reason=ELDGrowthReason::None;return uint64(0);};
            Tray->Present(Before,1,1,ELDLifePhase::Alive,LDProgression::EMatchStage::Rest,&Content,LDHUD::FSlotKeys());
            Lines.Reset();
            TestTrue(TEXT("A refused undo is told as not submitted"),!Tray->UndoLast()
                &&Lines.ContainsByPredicate([](const FString& Line){return Line.Contains(TEXT("没有提交"));}));
            Lines.Reset();
            Tray->Present(After,1,1,ELDLifePhase::Alive,LDProgression::EMatchStage::Rest,&Content,LDHUD::FSlotKeys());
            TestTrue(TEXT("and the later lapse is still told"),Lines.ContainsByPredicate([](const FString& Line){return Line.Contains(TEXT("已不能撤回"));}));
            Tray->SubmitBuild=Kept;
            Tray->Present(View,1,1,ELDLifePhase::Alive,LDProgression::EMatchStage::Rest,&Content,LDHUD::FSlotKeys());
        }
        View.UnspentPoints=4;
    }

    // FB-03: a body card whose stat sits exactly on the first tier: its uninstall, by a click or a drag off the row, asks first.
    {
        const int32 Tier1=int32(Content.Parameters.Milestone.Tier1Points);
        const FString StatId=LDHUD::CardStatId(&Content,Body[1]);
        ELDMilestoneStat Milestone=ELDMilestoneStat::Count;
        if(TestTrue(TEXT("The fixture's body card names a milestone stat"),LDMilestones::StatOf(StatId,Milestone)))
        {
            const int32 Own=LDHUD::OwnMilestonePoints(View,Content).Of(Milestone);
            FLDStatPointsView* Row=View.StatPoints.FindByPredicate([&StatId](const FLDStatPointsView& Each){return Each.StatId==FName(*StatId);});
            if(Row&&Own<=Tier1){Row->Points+=Tier1-Own;}
            View.UnspentPoints=40;
            Show();
            const LDBuildRing::FHost& Host=Page->View().Hosts[0];
            const int32 Index=Host.Cards.IndexOfByPredicate([&Body](const LDBuildRing::FCard& Card){return Card.Definition==Body[1];});
            if(TestTrue(TEXT("The body row shows the card"),Index!=INDEX_NONE))
            {
                const uint16 Serial=LDHUD::CardSerial(Host.Cards[Index].Keys.Last());
                const LDWorkshop::FBuildChange Change=LDWorkshop::UninstallChange(View,Content,Page->ChangeContext(),Serial);
                TestTrue(TEXT("Growth's uninstall rule names the tier it loses"),Change.bApplies&&!Change.Lost.IsEmpty());
                const int32 Before=Sent.Num();
                Lines.Reset();
                Page->Click(ULDWorkshop::FHit{EHit::Installed,0,Index},false);
                TestTrue(TEXT("A click that loses a tier asks first and sends nothing"),Sent.Num()==Before&&Lines.Num()==1&&Lines[0].Contains(TEXT("将失去")));
                Page->ArmedLoss.Reset();
                Lines.Reset();
                Page->PressHit=ULDWorkshop::FHit{EHit::Installed,0,Index};Page->BeginDrag();
                Page->DropAt(ULDWorkshop::FHit());
                TestTrue(TEXT("Dragging it off its row asks first too"),Sent.Num()==Before&&Lines.Num()==1&&Lines[0].Contains(TEXT("将失去")));
                Page->PressHit=ULDWorkshop::FHit{EHit::Installed,0,Index};Page->BeginDrag();
                Page->DropAt(ULDWorkshop::FHit());
                TestTrue(TEXT("The same drag again commits the uninstall"),Sent.Num()==Before+1&&Sent.Last().Kind==ELDBuildCommandKind::UninstallCard);
                Answer();
            }
        }
    }

    // FB-03, the other paths that return a card: a delivery Q cannot keep a card under, the 非攻击 toggle returning a card that
    // needs damage, and a move to W leaving a card on Q without its term each ask first when that card's stat sits exactly on
    // the tier. A stat refund (the open page's wheel and right click) is judged by the same rule.
    {
        LDProgression::FBuildContext RestContext;RestContext.Stage=LDProgression::EMatchStage::Rest;RestContext.LifePhase=ELDLifePhase::Alive;
        TArray<FName> BuildCards;
        for(const FLDDemoCardDefinition& Card:Content.Cards){if(Card.Form==ELDCardForm::Build){BuildCards.Add(FName(*Card.Id));}}
        const auto AsksFirst=[&](const FString& What,const FLDProgressionView& Case,const LDWorkshop::FBuildChange& Change,const TFunction<void()>& Try)
        {
            TestTrue(What+TEXT(": growth's rule names the tier it loses and the card it returns"),Change.bApplies&&!Change.Lost.IsEmpty()&&Change.Returned>=1);
            View=Case;Input.Progression=&View;Show();
            Page->ArmedLoss.Reset();Lines.Reset();
            const int32 Before=Sent.Num();
            Try();
            TestTrue(What+TEXT(": the first try asks and sends nothing"),Sent.Num()==Before
                &&Lines.ContainsByPredicate([](const FString& Line){return Line.Contains(TEXT("将失去"));}));
            Page->ArmedLoss.Reset();
        };
        // A delivery for Q that cannot carry a build card Q holds.
        bool bDelivery=false;
        for(int32 Pick=0;Pick<BuildCards.Num()&&!bDelivery;++Pick)
        {
            FLDProgressionView Case=PageFixtureView(Content);uint16 Serial=0;
            if(!PageAddOnSlot(Content,Case,BuildCards[Pick],0,Serial)){continue;}
            const FLDGrowthBuild Current=LDProgression::BuildFromView(Content,Case);
            for(const ELDDemoTargetMode Mode:{ELDDemoTargetMode::GroundPoint,ELDDemoTargetMode::DirectionProjectile,ELDDemoTargetMode::Unit,ELDDemoTargetMode::Self})
            {
                const FName Delivery=LDProgression::CraftedRow(Content,0,Mode);
                FLDGrowthBuild After;FName Replaced;TArray<uint16> Reclaimed;
                if(Delivery.IsNone()||LDProgression::ApplySetDelivery(Content,Current,0,Delivery,RestContext,After,Replaced,Reclaimed)!=ELDGrowthReason::None
                    ||!Reclaimed.Contains(Serial)||!PageSitOnTier1(Case,Content,BuildCards[Pick])){continue;}
                bDelivery=true;
                AsksFirst(TEXT("A delivery change"),Case,LDWorkshop::DeliveryChange(Case,Content,RestContext,0,Delivery),[&]()
                {
                    Page->Click(ULDWorkshop::FHit{EHit::Deliveries,1,INDEX_NONE},false);
                    const LDHUD::FDeliveryPicker* Picker=Page->PickerOf(1);
                    const int32 Choice=Picker?Picker->Options.IndexOfByPredicate([Delivery](const LDHUD::FDeliveryOption& Listed){return Listed.Row==Delivery;})
                        :INDEX_NONE;
                    if(TestTrue(TEXT("Q's delivery tree lists that delivery"),Choice!=INDEX_NONE)){Page->Click(ULDWorkshop::FHit{EHit::Choice,INDEX_NONE,Choice},false);}
                });
                Page->CloseTree();
                break;
            }
        }
        TestTrue(TEXT("The catalog has a delivery for Q that returns a build card Q can hold"),bDelivery);
        // The 非攻击 toggle on Q returning a build card that needs damage.
        bool bToggle=false;
        for(int32 Pick=0;Pick<BuildCards.Num()&&!bToggle;++Pick)
        {
            FLDProgressionView Case=PageFixtureView(Content);uint16 Serial=0;
            if(!PageAddOnSlot(Content,Case,BuildCards[Pick],0,Serial)){continue;}
            FLDGrowthBuild After;TArray<uint16> Reclaimed;
            if(LDProgression::ApplySetNonAttack(Content,LDProgression::BuildFromView(Content,Case),0,true,RestContext,After,Reclaimed)!=ELDGrowthReason::None
                ||!Reclaimed.Contains(Serial)||!PageSitOnTier1(Case,Content,BuildCards[Pick])){continue;}
            bToggle=true;
            AsksFirst(TEXT("The 非攻击 toggle"),Case,LDWorkshop::NonAttackChange(Case,Content,RestContext,0,true),
                [&](){Page->Click(ULDWorkshop::FHit{EHit::Toggle,1,INDEX_NONE},false);});
        }
        TestTrue(TEXT("The catalog has a build card Q returns when it turns 非攻击"),bToggle);
        // A build card moved from Q to W whose term another card on Q needs: that card goes back.
        bool bMove=false;
        const FName WActive=PageFixtureView(Content).Actives[1].DefinitionId;
        for(int32 Mover=0;Mover<BuildCards.Num()&&!bMove;++Mover)
        {
            FLDProgressionView WithMover=PageFixtureView(Content);uint16 MoverSerial=0;
            if(!PageAddOnSlot(Content,WithMover,BuildCards[Mover],0,MoverSerial)){continue;}
            const FLDDemoCardDefinition* MoverCard=LDHUD::CardDefinitionOf(&Content,BuildCards[Mover]);
            FLDCardTarget OnW;OnW.Kind=ELDCardTargetKind::Skill;OnW.Active=WActive;
            OnW.Element=MoverCard->ChooseElements.IsEmpty()?ELDDemoElement::None:MoverCard->ChooseElements[0];
            for(int32 Left=0;Left<BuildCards.Num()&&!bMove;++Left)
            {
                const FLDDemoCardDefinition* LeftCard=LDHUD::CardDefinitionOf(&Content,BuildCards[Left]);
                FLDProgressionView Case=WithMover;uint16 LeftSerial=0;
                if(!LeftCard||LeftCard->RequiresMask==0||!PageAddOnSlot(Content,Case,BuildCards[Left],0,LeftSerial)){continue;}
                FLDGrowthBuild After;
                if(LDProgression::ApplyInstallCard(Content,LDProgression::BuildFromView(Content,Case),MoverSerial,OnW,RestContext,After)!=ELDGrowthReason::None){continue;}
                const FLDCardInstance* Kept=After.FindCard(LeftSerial);
                if((Kept&&Kept->IsInstalled())||!PageSitOnTier1(Case,Content,BuildCards[Left])){continue;}
                bMove=true;
                AsksFirst(TEXT("A move to another skill"),Case,LDWorkshop::InstallChange(Case,Content,RestContext,MoverSerial,OnW,0),[&]()
                {
                    const int32 WHost=Page->View().Hosts.IndexOfByPredicate([](const LDBuildRing::FHost& Each){return Each.Column==LDHUD::EStorageColumn::SlotW;});
                    Page->Selected=LDHUD::CardKey(BuildCards[Mover],MoverSerial);
                    Page->Click(ULDWorkshop::FHit{EHit::Row,WHost,INDEX_NONE},false);
                });
                Page->Selected=NAME_None;
            }
        }
        TestTrue(TEXT("The catalog has a move from Q to W that returns a card left on Q"),bMove);
        // A stat refund: one point off the tier names it; one point above the tier names none.
        {
            FLDProgressionView Case=PageFixtureView(Content);
            if(TestTrue(TEXT("The fixture's body card stat sits on the first tier"),PageSitOnTier1(Case,Content,Body[1])))
            {
                const FName StatId(*LDHUD::CardStatId(&Content,Body[1]));
                const LDWorkshop::FBuildChange Off=LDWorkshop::RefundChange(Case,Content,StatId,1);
                TestTrue(TEXT("A refund off the tier names it"),Off.bApplies&&!Off.Lost.IsEmpty()&&Off.Returned==0);
                FLDStatPointsView* Points=Case.StatPoints.FindByPredicate([&StatId](const FLDStatPointsView& Each){return Each.StatId==StatId;});
                if(Points){++Points->Points;}
                const LDWorkshop::FBuildChange Kept=LDWorkshop::RefundChange(Case,Content,StatId,1);
                TestTrue(TEXT("A refund that keeps the tier names none"),Kept.bApplies&&Kept.Lost.IsEmpty());
            }
        }
    }

    // FB-02 and review A/B: a full build. A body option's click goes to the bag and says so; a library card stays in hand and
    // its click on an installed card replaces that card.
    {
        View=PageFixtureView(Content);
        const int32 Capacity=LDProgression::CardCapacity(Content.Parameters,View.Level);
        uint16 Serial=200;
        while(View.Cards.FilterByPredicate([](const FLDCardInstanceView& Card){return Card.IsInstalled();}).Num()<Capacity)
        {
            FLDCardInstanceView& Owned=View.Cards.AddDefaulted_GetRef();Owned.Serial=Serial++;Owned.DefinitionId=Body[0];Owned.Target.Kind=ELDCardTargetKind::Body;
        }
        View.CardCapacity=Capacity;
        Input.Progression=&View;Show();
        Page->PinHover(EHit::Option,1,0);
        TestTrue(TEXT("A full build does not preview a skill for a stored pick"),!Page->PreviewOf().Slot);
        Page->PinHover(EHit::None,INDEX_NONE,INDEX_NONE);
        const LDBuildRing::FView& Model=Page->View();
        const int32 Option=Model.Batches[0].Options.IndexOfByPredicate([](const LDBuildRing::FOption& Each){return Each.Form==ELDCardForm::Body&&Each.TargetHost!=INDEX_NONE;});
        if(TestTrue(TEXT("The first batch offers a body card"),Option!=INDEX_NONE))
        {
            const LDBuildRing::FOption& Each=Model.Batches[0].Options[Option];
            TestTrue(TEXT("On a full build a body option goes to the bag"),Each.bToBag&&!Each.bFits&&!Each.Miss.IsEmpty());
            TestTrue(TEXT("Its hover says the click puts it in the bag"),Page->InfoOf(ULDWorkshop::FHit{EHit::Option,0,Option}).Hint.Contains(TEXT("构筑满了")));
            Lines.Reset();
            Page->Click(ULDWorkshop::FHit{EHit::Option,0,Option},false);
            if(TestTrue(TEXT("The click picks it"),!Sent.IsEmpty()&&Sent.Last().Kind==ELDBuildCommandKind::PickCard))
            {
                FLDSubmitResult Result;Result.Family=ELDGrowthFamily::Build;Result.Generation=1;Result.RequestId=Sent.Num();Result.Status=ELDAdmissionStatus::Final;
                Result.bHasBuildReceipt=true;Result.BuildReceipt.Header.Outcome=ELDReceiptOutcome::Applied;Result.BuildReceipt.Kind=ELDBuildCommandKind::PickCard;
                Result.BuildReceipt.CardId=Each.Id;Result.BuildReceipt.bCardInstalled=false;
                Tray->HandleSubmit(Result);
                TestTrue(TEXT("The receipt says the full build sent it to the bag"),!Lines.IsEmpty()&&Lines.Last().Contains(TEXT("构筑满了")));
            }
        }
        // Review A: the replace drops of a stored body card on the body row exist although the level's capacity is full.
        const int32 Hand=Model.Hand.IndexOfByPredicate([](const LDBuildRing::FCard& Card){return Card.Form==ELDCardForm::Body;});
        if(TestTrue(TEXT("The library holds a body card"),Hand!=INDEX_NONE))
        {
            const FName Key=Model.Hand[Hand].Key;
            const TArray<LDHUD::FCardDrop> Replaces=LDHUD::ColumnReplaceDrops(Key,LDHUD::EStorageColumn::Body,View,&Content);
            TestTrue(TEXT("A full build's stored card has a replace drop on each installed body card"),!Replaces.IsEmpty()
                &&Algo::AllOf(Replaces,[](const LDHUD::FCardDrop& Drop){return !Drop.Replacing.IsNone();}));
            // Review B: the click keeps it in hand; a click on an installed body card then sends the replace.
            const int32 Before=Sent.Num();
            Page->Selected=NAME_None;Page->ArmedLoss.Reset();
            Page->Click(ULDWorkshop::FHit{EHit::Hand,INDEX_NONE,Hand},false);
            TestTrue(TEXT("On a full build a library card's click keeps it in hand and sends nothing"),Page->Selected==Key&&Sent.Num()==Before);
            Page->Click(ULDWorkshop::FHit{EHit::Installed,0,0},false);
            if(!Lines.IsEmpty()&&Lines.Last().Contains(TEXT("将失去"))){Page->Click(ULDWorkshop::FHit{EHit::Installed,0,0},false);}
            TestTrue(TEXT("The next click on an installed card sends an install that replaces it"),Sent.Num()==Before+1
                &&Sent.Last().Kind==ELDBuildCommandKind::InstallCard&&Sent.Last().ReplacingSerial!=0);
            Answer();
        }
        // Review A: an exclusive card replaces the one it excludes on a skill (when the catalog has such a pair Q carries).
        const FName QActive=View.Actives[0].DefinitionId;
        const FLDGrowthBuild Shape=LDProgression::BuildFromView(Content,PageFixtureView(Content));
        bool bTested=false;
        for(const FLDDemoCardDefinition& A:Content.Cards)
        {
            if(bTested||A.Form!=ELDCardForm::Build||A.ExclusiveKey.IsNone()){continue;}
            const FLDDemoCardDefinition* B=Content.Cards.FindByPredicate([&A](const FLDDemoCardDefinition& Each)
                {return &Each!=&A&&Each.Form==ELDCardForm::Build&&Each.ExclusiveKey==A.ExclusiveKey;});
            FLDCardTarget OnQ;OnQ.Kind=ELDCardTargetKind::Skill;OnQ.Active=QActive;
            OnQ.Element=A.ChooseElements.IsEmpty()?ELDDemoElement::None:A.ChooseElements[0];
            if(!B||LDProgression::CheckInstall(Content,Shape,FName(*A.Id),OnQ).Reason!=ELDGrowthReason::None){continue;}
            // B alone must fit Q too: then only A stands in its way.
            FLDCardTarget BOnQ=OnQ;BOnQ.Element=B->ChooseElements.IsEmpty()?ELDDemoElement::None:B->ChooseElements[0];
            if(LDProgression::CheckInstall(Content,Shape,FName(*B->Id),BOnQ).Reason!=ELDGrowthReason::None){continue;}
            FLDProgressionView Exclusive=PageFixtureView(Content);
            FLDCardInstanceView& Held=Exclusive.Cards.AddDefaulted_GetRef();Held.Serial=300;Held.DefinitionId=FName(*A.Id);
            Held.Target.Kind=ELDCardTargetKind::Skill;Held.Target.Active=QActive;Held.Target.Element=OnQ.Element;
            FLDCardInstanceView& Stored=Exclusive.Cards.AddDefaulted_GetRef();Stored.Serial=301;Stored.DefinitionId=FName(*B->Id);
            const FName Key=LDHUD::CardKey(Stored.DefinitionId,Stored.Serial);
            const TArray<LDHUD::FCardDrop> Replaces=LDHUD::ColumnReplaceDrops(Key,LDHUD::EStorageColumn::SlotQ,Exclusive,&Content);
            bTested=true;
            TestTrue(FString::Printf(TEXT("%s replaces the %s it excludes on Q"),*B->Id,*A.Id),Replaces.ContainsByPredicate([](const LDHUD::FCardDrop& Drop)
                {return LDHUD::CardSerial(Drop.Replacing)==300;}));
        }
        if(!bTested){AddInfo(TEXT("No exclusive build-card pair fits Q in this catalog; the exclusive replace case was not exercised."));}
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildPageStatsTest,"Lockdown.Rules.BuildPageStats",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDBuildPageStatsTest::RunTest(const FString& Parameters)
{
    // PV-03: the 属性 tab lists every attribute; a row's popover is its source waterfall and rule; 只看永久 hides the temporary
    // steps; a click pins a row. PV-04: a library card's numbers read the permanent build, with a cyan 现在 line under a
    // number a temporary bonus raises, and none without one.
    // The open skills' momentum costs over the bar: the build page says so, and what back-to-back casts then cost.
    {
        LDBuildRing::FView Budget;
        const auto AddHost=[&Budget](LDHUD::EStorageColumn Column,const TCHAR* Key,int64 CostP2,bool bLocked)
        {
            LDBuildRing::FHost& Host=Budget.Hosts.AddDefaulted_GetRef();
            Host.Column=Column;Host.Key=Key;Host.Active=FName(TEXT("craft_test"));Host.CostP2=CostP2;Host.bLocked=bLocked;
        };
        AddHost(LDHUD::EStorageColumn::Body,TEXT(""),0,false);
        AddHost(LDHUD::EStorageColumn::SlotQ,TEXT("Q"),7900,false);
        AddHost(LDHUD::EStorageColumn::SlotW,TEXT("W"),6100,false);
        AddHost(LDHUD::EStorageColumn::SlotE,TEXT("E"),9000,true);
        LDBuildRing::FStat& Brains=Budget.Stats.AddDefaulted_GetRef();
        Brains.Id=FName(TEXT("stat_brains"));Brains.Tier=1;
        TestEqual(TEXT("Over the bar without 分期, the next cast waits for momentum"),LDBuildRing::MomentumBudgetHint(Budget,10000),
            FString(TEXT("Q W 劲耗合计 140 ＞ 劲条 100 · 连放要等回劲")));
        Brains.Tier=2;
        TestEqual(TEXT("With 分期 the shortfall becomes cooldown"),LDBuildRing::MomentumBudgetHint(Budget,10000),
            FString(TEXT("Q W 劲耗合计 140 ＞ 劲条 100 · 连放会分期，多出冷却")));
        TestTrue(TEXT("Under the bar there is no hint"),LDBuildRing::MomentumBudgetHint(Budget,14000).IsEmpty());
        Budget.Hosts[1].bHealthCost=true;
        TestTrue(TEXT("A skill paid in health takes no momentum, so Q W fit the bar"),LDBuildRing::MomentumBudgetHint(Budget,10000).IsEmpty());
    }
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    FName Table;
    if(!PageRegisterNames(*this,Content,Table)){return false;}
    ON_SCOPE_EXIT{if(!Table.IsNone()){FStringTableRegistry::Get().UnregisterStringTable(Table);}};
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!TestNotNull(TEXT("The stats fixture has a world"),World)){return false;}
    ON_SCOPE_EXIT{World->DestroyWorld(false);};
    ULDWorkshop* Page=NewObject<ULDWorkshop>(World);Page->Initialize();Page->TakeWidget();
    FLDProgressionView View=PageFixtureView(Content);
    // The library's build card is one whose damage scales with 攻击力.
    const FLDDemoCardDefinition* Hitter=Content.Cards.FindByPredicate([](const FLDDemoCardDefinition& Card)
    {
        return Card.Form==ELDCardForm::Build&&Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
            {return Effect.Opcode==uint16(ELDDemoEffectOp::Damage)&&Effect.ADRatioBp>0;});
    });
    if(!TestNotNull(TEXT("A build card's damage scales with 攻击力"),Hitter)){return false;}
    FLDCardInstanceView* Loose=View.Cards.FindByPredicate([&Content](const FLDCardInstanceView& Card)
    {
        const FLDDemoCardDefinition* Definition=LDHUD::CardDefinitionOf(&Content,Card.DefinitionId);
        return Card.Target.Kind==ELDCardTargetKind::None&&Definition&&Definition->Form==ELDCardForm::Build;
    });
    if(!TestNotNull(TEXT("The fixture has a library build card"),Loose)){return false;}
    Loose->DefinitionId=FName(*Hitter->Id);
    const int64 Now=50000;
    FLDCombatOwnerView Owner;Owner.Generation=1;Owner.Life=1;Owner.bHasBody=true;Owner.AsOfMs=Now;Owner.Revision=1;
    Owner.Attributes=LDHUD::PermanentAttributes(*Catalog,View,nullptr);
    if(!TestFalse(TEXT("The build projects"),Owner.Attributes.IsEmpty())){return false;}
    ULDWorkshop::FInput Input;Input.Mode=ULDWorkshop::EMode::Open;Input.bShown=true;Input.Progression=&View;Input.Match=1;Input.Content=&Content;
    Input.Stage=LDProgression::EMatchStage::Rest;Input.RestIndex=1;Input.Snapshot=Catalog.Get();Input.NowMs=Now;Input.Combat=&Owner;
    const auto Show=[&]()
    {
        Input.Attributes=Owner.Attributes;Input.Stats=LDHUD::CardStatsOf(View.Level,Owner.Attributes);
        Page->Present(Input);
    };
    using EHit=ULDWorkshop::EHit;
    const auto HitterInfo=[&]()
    {
        const int32 Index=Page->View().Hand.IndexOfByPredicate([Hitter](const LDBuildRing::FCard& Card){return Card.Definition==FName(*Hitter->Id);});
        return Index==INDEX_NONE?ULDWorkshop::FInfo():Page->InfoOf(ULDWorkshop::FHit{EHit::Hand,INDEX_NONE,Index});
    };
    Show();
    const ULDWorkshop::FInfo Plain=HitterInfo();
    TestTrue(TEXT("Without a temporary term the card's numbers have no 现在 line"),!Plain.Formula.IsEmpty()&&Plain.NowLines.IsEmpty());
    // +50 攻击力 from the airdrop for 4 more seconds.
    for(FLDCombatAttributeRowView& Row:Owner.Attributes)
    {
        if(Row.Attribute==uint8(ELDProjectedAttribute::AD)){Row.Final.Numerator+=50*Row.Final.Denominator;}
    }
    FLDCombatPreviewBonus Bonus;FLDDemoStatBonus Stat;Stat.Stat=ELDDemoBonusStat::ADFlat;Stat.Amount=5000;
    Bonus.Stats={Stat};Bonus.SourceDefinition=FName(TEXT("airdrop_move_speed"));Bonus.ExpiresAtMs=Now+4000;
    Owner.PreviewBonuses={Bonus};++Owner.Revision;
    Show();
    const ULDWorkshop::FInfo Boosted=HitterInfo();
    TestTrue(TEXT("A raised damage gets a cyan line naming the bonus and its end"),!Boosted.NowLines.IsEmpty()&&Algo::AllOf(Boosted.NowLines,[&Boosted](int32 Line)
        {return Boosted.Formula.IsValidIndex(Line)&&Boosted.Formula[Line].StartsWith(TEXT("现在 "))&&Boosted.Formula[Line].Contains(TEXT("4 秒后回 "));}));
    TArray<FString> Kept=Boosted.Formula;
    for(int32 Line=Boosted.NowLines.Num()-1;Line>=0;--Line){Kept.RemoveAt(Boosted.NowLines[Line]);}
    TestEqual(TEXT("The card's own lines stay on the permanent build"),FString::Join(Kept,TEXT("\n")),FString::Join(Plain.Formula,TEXT("\n")));
    // BD-05: an element build card on the body lists only its element line and the note, not its idle damage.
    {
        Loose->DefinitionId=FName(TEXT("build_blaze"));Loose->Target.Kind=ELDCardTargetKind::Body;
        Show();
        const LDBuildRing::FView& Ring=Page->View();
        int32 HostIndex=INDEX_NONE,CardIndex=INDEX_NONE;
        for(int32 Each=0;Each<Ring.Hosts.Num()&&HostIndex==INDEX_NONE;++Each)
        {
            if(Ring.Hosts[Each].Form!=ELDCardForm::Body){continue;}
            CardIndex=Ring.Hosts[Each].Cards.IndexOfByPredicate([](const LDBuildRing::FCard& Card){return Card.Definition==FName(TEXT("build_blaze"));});
            if(CardIndex!=INDEX_NONE){HostIndex=Each;}
        }
        if(TestTrue(TEXT("build_blaze sits on the body"),HostIndex!=INDEX_NONE))
        {
            const ULDWorkshop::FInfo OnBody=Page->InfoOf(ULDWorkshop::FHit{EHit::Installed,HostIndex,CardIndex});
            const FString Text=FString::Join(OnBody.Formula,TEXT(" | "));
            TestTrue(TEXT("The body note stays: ")+Text,Text.Contains(TEXT("装在本体上")));
            // Its basic rider (普攻追加伤害, CARDS.BasicScale*) is the body's own line; no skill damage or burn formula shows.
            const FString Skillless=Text.Replace(TEXT("普攻追加伤害"),TEXT(""));
            TestFalse(TEXT("No idle damage or burn formula on the body: ")+Text,Skillless.Contains(TEXT("伤害 "))||Text.Contains(TEXT("灼烧每层每秒")));
            TestTrue(TEXT("No 现在 line points past the kept lines"),OnBody.NowLines.IsEmpty());
        }
        Loose->DefinitionId=FName(*Hitter->Id);Loose->Target.Kind=ELDCardTargetKind::None;
        Show();
    }
    // The 属性 tab.
    Page->ShowTab(ULDWorkshop::ETab::Stats);
    const LDHUD::FStatSheet& Model=Page->Sheet();
    const int32 AD=Model.Rows.IndexOfByPredicate([](const LDHUD::FStatSheetRow& Row){return Row.Attribute==uint8(ELDProjectedAttribute::AD);});
    if(!TestTrue(TEXT("The tab lists every attribute, 攻击力 raised for now"),Model.Rows.Num()==int32(ELDProjectedAttribute::Count)&&AD!=INDEX_NONE
        &&Model.Rows[AD].bTemporary&&Model.Temporary.Num()==1)){return false;}
    const auto HasTemporary=[](const ULDWorkshop::FInfo& Info)
    {return Info.Steps.ContainsByPredicate([](const LDHUD::FStatSheetStep& Step){return Step.Source==LDHUD::EStatSource::Temporary;});};
    const ULDWorkshop::FInfo Row=Page->InfoOf(ULDWorkshop::FHit{EHit::Sheet,INDEX_NONE,AD});
    TestTrue(TEXT("The row's popover is its waterfall down to 现在"),Row.Name==Model.Rows[AD].Name&&Row.Steps.Num()>=3
        &&HasTemporary(Row)&&Row.Steps.Last().Label==TEXT("现在"));
    Page->Click(ULDWorkshop::FHit{EHit::SheetMode,INDEX_NONE,1},false);
    TestTrue(TEXT("只看永久 drops the temporary steps"),Page->bPermanentOnly&&!HasTemporary(Page->InfoOf(ULDWorkshop::FHit{EHit::Sheet,INDEX_NONE,AD})));
    Page->Click(ULDWorkshop::FHit{EHit::SheetMode,INDEX_NONE,0},false);
    TestFalse(TEXT("现在 brings them back"),Page->bPermanentOnly);
    Page->Click(ULDWorkshop::FHit{EHit::Sheet,INDEX_NONE,AD},false);
    TestTrue(TEXT("A click pins the row's sources"),Page->SheetPinned==AD&&Page->Focus()==ULDWorkshop::FHit{EHit::Sheet,INDEX_NONE,AD});
    Page->Click(ULDWorkshop::FHit{EHit::Sheet,INDEX_NONE,AD},false);
    TestEqual(TEXT("Another click lets it go"),Page->SheetPinned,int32(INDEX_NONE));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBuildPageClosedPreviewTest,"Lockdown.Rules.BuildPageClosedPreview",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDBuildPageClosedPreviewTest::RunTest(const FString& Parameters)
{
    // P3-F: the closed pick page runs no CraftPreview for its hidden batches; opening it builds every preview exactly as a page
    // open from the start, and while open a live shield tick alone keeps the fits without previewing again.
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    FName Table;
    if(!PageRegisterNames(*this,Content,Table)){return false;}
    ON_SCOPE_EXIT{if(!Table.IsNone()){FStringTableRegistry::Get().UnregisterStringTable(Table);}};
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false);
    if(!TestNotNull(TEXT("The fixture has a world"),World)){return false;}
    ON_SCOPE_EXIT{World->DestroyWorld(false);};
    FLDProgressionView View=PageFixtureView(Content);
    ULDWorkshop::FInput Input;Input.Mode=ULDWorkshop::EMode::Closed;Input.bShown=true;Input.Progression=&View;Input.Match=1;Input.Content=&Content;
    Input.Stage=LDProgression::EMatchStage::Rest;Input.RestIndex=1;Input.Snapshot=Catalog.Get();
    Input.Stats.CurrentShieldP2=int64(12000);
    const auto SameFits=[](const LDBuildRing::FView& A,const LDBuildRing::FView& B,bool bFaces)
    {
        if(A.Batches.Num()!=B.Batches.Num()){return false;}
        for(int32 Batch=0;Batch<A.Batches.Num();++Batch)
        {
            const TArray<LDBuildRing::FOption>& Left=A.Batches[Batch].Options;
            const TArray<LDBuildRing::FOption>& Right=B.Batches[Batch].Options;
            if(A.Batches[Batch].Offer!=B.Batches[Batch].Offer||Left.Num()!=Right.Num()){return false;}
            for(int32 Option=0;Option<Left.Num();++Option)
            {
                const LDBuildRing::FOption& L=Left[Option];
                const LDBuildRing::FOption& R=Right[Option];
                if(L.Id!=R.Id||L.bFits!=R.bFits||L.Miss!=R.Miss||L.Needs!=R.Needs||L.TargetHost!=R.TargetHost
                    ||L.bSuggestedFits!=R.bSuggestedFits||L.bToBag!=R.bToBag){return false;}
                if(bFaces&&(L.Text!=R.Text||L.Foot!=R.Foot)){return false;}
            }
        }
        return true;
    };
    ULDWorkshop* Lazy=NewObject<ULDWorkshop>(World);Lazy->Initialize();
    Lazy->Present(Input);
    TestTrue(TEXT("The closed page builds its batches without one CraftPreview"),
        Lazy->View().bValid&&!Lazy->View().Batches.IsEmpty()&&Lazy->View().BatchPreviews==0);
    Input.Mode=ULDWorkshop::EMode::Open;
    Lazy->Present(Input);
    ULDWorkshop* Eager=NewObject<ULDWorkshop>(World);Eager->Initialize();
    Eager->Present(Input);
    TestTrue(FString::Printf(TEXT("Opening previews every build option once (%d, open from the start %d)"),Lazy->View().BatchPreviews,Eager->View().BatchPreviews),
        Lazy->View().BatchPreviews>0&&Lazy->View().BatchPreviews==Eager->View().BatchPreviews);
    TestTrue(TEXT("The opened page shows exactly what a page open from the start shows"),SameFits(Lazy->View(),Eager->View(),true));
    Input.Stats.CurrentShieldP2=int64(3000);
    Lazy->Present(Input);
    TestTrue(TEXT("A shield tick alone on the open page keeps the fits without a CraftPreview"),
        Lazy->View().BatchPreviews==0&&SameFits(Lazy->View(),Eager->View(),false));
    Input.Mode=ULDWorkshop::EMode::Closed;
    Lazy->Present(Input);
    TestEqual(TEXT("Closing the page suspends the previews again"),Lazy->View().BatchPreviews,0);
    Input.Mode=ULDWorkshop::EMode::Open;
    Lazy->Present(Input);Eager->Present(Input);
    TestTrue(TEXT("Opening again previews afresh and matches the page that stayed open"),
        Lazy->View().BatchPreviews>0&&SameFits(Lazy->View(),Eager->View(),true));
    return true;
}
