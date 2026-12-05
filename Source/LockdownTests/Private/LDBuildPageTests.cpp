#include "UI/LDBuildRingModel.h"
#include "Algo/AllOf.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatTypes.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDComponentStorage.h"
#include "UI/LDWorkshop.h"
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
    Input.Stage=LDProgression::EMatchStage::Rest;Input.RestIndex=1;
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
    for(const ULDWorkshop::ETab Shown:{ULDWorkshop::ETab::Offers,ULDWorkshop::ETab::Library,ULDWorkshop::ETab::Shop})
    {
        Page->ShowTab(Shown);
        Page->PinHover(ULDWorkshop::EHit::None,INDEX_NONE,INDEX_NONE);
        Frame(Case);
        const TCHAR* Name=Shown==ULDWorkshop::ETab::Offers?TEXT("offers"):Shown==ULDWorkshop::ETab::Library?TEXT("library"):TEXT("shop");
        const FString At=FString::Printf(TEXT("%s %.0fx%.0f text %.2f"),Name,Case.Pixels.X,Case.Pixels.Y,Case.Text);
        const TArray<FString> Problems=Page->LayoutProblems();
        TestTrue(At+TEXT(": the layout has no faults ")+FString::Join(Problems,TEXT("; ")),Problems.IsEmpty());
        const auto& L=Page->Layout;
        TestTrue(At+TEXT(": the build has the Q, W, E and 本体 blocks"),L.Rows.Num()>=4&&L.Rows[0].bIsValid&&L.Rows[1].bIsValid&&L.Rows[2].bIsValid&&L.Rows[3].bIsValid);
        TestEqual(At+TEXT(": the five stats"),Count(ULDWorkshop::EHit::Stat),Page->View().Stats.Num());
        TestEqual(At+TEXT(": the three tabs"),Count(ULDWorkshop::EHit::Tab),3);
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
        }
        else if(Shown==ULDWorkshop::ETab::Library){TestEqual(At+TEXT(": every library card shows"),Count(ULDWorkshop::EHit::Hand),Page->View().Hand.Num());}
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
    TestTrue(TEXT("A build option's face names the row it fits or why it does not"),Model.Batches[1].Options.Num()==3
        &&Algo::AllOf(Model.Batches[1].Options,[](const LDBuildRing::FOption& Option){return Option.bFits!=!Option.Miss.IsEmpty()&&(Option.bFits||Option.Changes.IsEmpty());}));
    TestTrue(TEXT("Two copies of one body card install as one face of two"),Model.Hosts[0].Cards.ContainsByPredicate([](const LDBuildRing::FCard& Card){return Card.Copies==2;}));
    TestTrue(TEXT("The shop is open in a rest"),Model.bShop&&Model.bShopOpen);
    // Stash: the first batch folds and goes last; the next becomes the open one.
    Page->ShowTab(ULDWorkshop::ETab::Offers);Page->PinHover(ULDWorkshop::EHit::None,INDEX_NONE,INDEX_NONE);
    const FGuid First=Model.Batches[0].Offer;
    Page->Click(ULDWorkshop::FHit{ULDWorkshop::EHit::Stash,0,INDEX_NONE},false);
    Frame(FCase{FVector2D(1920,1080),1.f});
    TestTrue(TEXT("A stashed batch goes to the end, folded"),Page->BatchOf(3)&&Page->BatchOf(3)->Offer==First&&!Page->IsExpanded(3));
    TestTrue(TEXT("The next batch is open first"),Page->IsExpanded(0)&&Page->BatchOf(0)->Offer==Model.Batches[1].Offer);
    // The death wait: the shop shows but does not open.
    Input.RestIndex=INDEX_NONE;Input.bDead=true;Input.Stage=LDProgression::EMatchStage::Live;
    Frame(FCase{FVector2D(1920,1080),1.f});
    TestTrue(TEXT("The death wait's shop is shown closed"),Page->View().bShop&&!Page->View().bShopOpen);
    // The field: no page, only the chip; the stat ring while the ring key is held.
    Input.Mode=ULDWorkshop::EMode::Closed;Input.bDead=false;Input.bStatRing=false;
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
        Input.Mode=ULDWorkshop::EMode::Open;Input.bDead=false;Input.Stage=LDProgression::EMatchStage::Rest;Input.RestIndex=1;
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
    // The death wait's shop refuses locally.
    Input.RestIndex=INDEX_NONE;Input.bDead=true;Input.Stage=LDProgression::EMatchStage::Live;
    Page->Present(Input);
    Lines.Reset();
    Page->Click(ULDWorkshop::FHit{EHit::Shop,INDEX_NONE,0},false);
    TestTrue(TEXT("The death wait's shop sends nothing and says why"),Sent.Num()==Before+2&&Lines.Num()==1);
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
    Input.bDead=false;Input.Mode=ULDWorkshop::EMode::Closed;View.LifePhase=ELDLifePhase::Alive;View.Life=2;
    Page->Present(Input);
    TestFalse(TEXT("Respawn releases the closed build page's mouse capture without Escape"),PageWidget->HasMouseCapture());
    return true;
}
