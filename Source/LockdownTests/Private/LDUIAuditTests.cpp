#include "Misc/AutomationTest.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/HittestGrid.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UI/LDUIAudit.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDUIPaint.h"
#include "Engine/Texture2D.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
    LDUIAudit::FTextItem Item(const TCHAR* Text,FVector2D Min,FVector2D Size,const void* Owner,int32 Layer=1)
    {
        LDUIAudit::FTextItem Out;
        Out.Rect=FBox2D(Min,Min+Size);
        Out.Visible=Out.Rect;
        Out.Text=Text;
        Out.Surface=TEXT("LDHUD");
        Out.Owner=Owner;
        Out.Layer=Layer;
        return Out;
    }
    LDUIAudit::FTarget Target(FVector2D Min,FVector2D Size,const void* Owner,LDUIAudit::ETarget Kind=LDUIAudit::ETarget::Icon,int32 Layer=0)
    {
        LDUIAudit::FTarget Out;
        Out.Rect=FBox2D(Min,Min+Size);
        Out.Visible=Out.Rect;
        Out.Name=TEXT("<target>");
        Out.Surface=TEXT("LDHUD");
        Out.Owner=Owner;
        Out.Kind=Kind;
        Out.Layer=Layer;
        return Out;
    }
    int32 Count(const TArray<LDUIAudit::FProblem>& Problems,LDUIAudit::EKind Kind)
    {
        return Problems.FilterByPredicate([Kind](const LDUIAudit::FProblem& P){return P.Kind==Kind;}).Num();
    }
}

// The live audit (-LDUIAudit) reports what a player would see as a layout bug and stays quiet about what they would not:
// a shadow, tightly stacked lines, text hidden under a panel painted above it, damage numbers piling over the nameplates,
// a count set on its icon, a button's own label.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIAuditRulesTest,"Lockdown.Rules.UIAudit.Rules",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIAuditRulesTest::RunTest(const FString& Parameters)
{
    using namespace LDUIAudit;
    const int32 A=0,B=0;
    const FVector2D Window(1280,720);
    const TArray<FTextItem> Crossing{Item(TEXT("攻击 120"),{100,100},{80,20},&A),Item(TEXT("冷却 3s"),{150,108},{70,20},&B)};
    TestEqual(TEXT("Two texts crossing each other's glyphs overlap"),Count(FindProblems(Crossing,{},{},Window),EKind::Overlap),1);

    const TArray<FTextItem> Shadow{Item(TEXT("胜利"),{100,100},{60,30},&A),Item(TEXT("胜利"),{103,103},{60,30},&B)};
    TestEqual(TEXT("A drop shadow is not an overlap"),FindProblems(Shadow,{},{},Window).Num(),0);
    const TArray<FTextItem> BigShadow{Item(TEXT("3"),{619,135},{82,183},&A),Item(TEXT("3"),{624,140},{82,183},&B)};
    TestEqual(TEXT("A big figure's wider shadow is not an overlap"),FindProblems(BigShadow,{},{},Window).Num(),0);
    const TArray<FTextItem> Flash{Item(TEXT("LV"),{176,98},{20,23},&A),Item(TEXT("LV 16"),{165,80},{89,47},&B)};
    TestEqual(TEXT("A flash restating its own surface's line is not an overlap"),FindProblems(Flash,{},{},Window).Num(),0);

    const TArray<FTextItem> Stacked{Item(TEXT("第一行"),{100,100},{80,20},&A),Item(TEXT("第二行"),{100,118},{80,20},&B)};
    TestEqual(TEXT("Lines touching by their padding do not overlap"),FindProblems(Stacked,{},{},Window).Num(),0);

    TArray<FTextItem> OwnLines{Item(TEXT("长说明"),{100,100},{80,20},&A),Item(TEXT("长说明"),{100,108},{80,20},&A)};
    OwnLines[0].bTextWidget=OwnLines[1].bTextWidget=true;
    TestEqual(TEXT("A text block's own lines never count against each other"),FindProblems(OwnLines,{},{},Window).Num(),0);

    const TArray<FCover> Panel{{FBox2D(FVector2D(0,0),FVector2D(400,400)),5}};
    TestEqual(TEXT("Texts under an opaque panel painted above them are hidden"),FindProblems(Crossing,{},Panel,Window).Num(),0);
    const TArray<FCover> Below{{FBox2D(FVector2D(0,0),FVector2D(400,400)),0}};
    TestEqual(TEXT("A panel painted below the texts hides nothing"),Count(FindProblems(Crossing,{},Below,Window),EKind::Overlap),1);

    const TArray<FCover> Between{{FBox2D(FVector2D(140,90),FVector2D(240,140)),3}};
    TArray<FTextItem> Popup=Crossing;
    Popup[1].Layer=5;
    TestEqual(TEXT("A panel between two texts hides where they cross"),FindProblems(Popup,{},Between,Window).Num(),0);

    TArray<FTextItem> World=Crossing;
    World[0].Surface=World[1].Surface=TEXT("LDWorldLabels");
    TestEqual(TEXT("Nameplates crossing each other overlap"),Count(FindProblems(World,{},{},Window),EKind::Overlap),1);
    World[1].Surface=TEXT("LDWorldFeedback");
    TestEqual(TEXT("A damage number over a nameplate is by design"),FindProblems(World,{},{},Window).Num(),0);
    World[0].Surface=TEXT("LDWorldFeedback");
    TestEqual(TEXT("Damage numbers piling up are by design"),FindProblems(World,{},{},Window).Num(),0);
    World[0].Surface=TEXT("LDHUD");
    TestEqual(TEXT("A damage number over the fixed HUD overlaps"),Count(FindProblems(World,{},{},Window),EKind::Overlap),1);
    TArray<FTextItem> Plate{Item(TEXT("AI6"),{1250,10},{60,20},&A)};
    Plate[0].Surface=TEXT("LDWorldLabels");
    Plate[0].Visible=FBox2D(FVector2D(1250,10),FVector2D(1280,30));
    TestEqual(TEXT("A nameplate sliding off the window edge is not offscreen"),FindProblems(Plate,{},{},Window).Num(),0);

    const int32 C=0;
    const TArray<FTextItem> Name{Item(TEXT("冲击波"),{100,100},{80,20},&A,2)};
    const TArray<FTarget> Crossed{Target({164,94},{32,32},&C)};
    TestEqual(TEXT("A text crossing an icon's edge is over it"),Count(FindProblems(Name,Crossed,{},Window),EKind::OverIcon),1);
    const TArray<FTextItem> Stack{Item(TEXT("3"),{176,112},{10,14},&A,2)};
    TestEqual(TEXT("A count set on its icon is by design"),FindProblems(Stack,Crossed,{},Window).Num(),0);
    const TArray<FTarget> Inline{Target({130,102},{16,16},&C)};
    TestEqual(TEXT("An icon inline in a run is by design"),FindProblems(Name,Inline,{},Window).Num(),0);
    const TArray<FCover> Card{{FBox2D(FVector2D(150,90),FVector2D(200,130)),1}};
    TestEqual(TEXT("A panel between the icon and the text hides where they cross"),FindProblems(Name,Crossed,Card,Window).Num(),0);
    const TArray<FCover> OverIcon{{FBox2D(FVector2D(150,90),FVector2D(200,130)),3}};
    TestEqual(TEXT("An icon hidden under a panel crosses nothing"),Count(FindProblems(Name,Crossed,OverIcon,Window),EKind::OverIcon),0);

    const int32 Btn=0;
    const TArray<FTarget> Buttons{Target({150,95},{120,30},&Btn,ETarget::Button)};
    TestEqual(TEXT("A text crossing a button it is not part of is over it"),Count(FindProblems(Name,Buttons,{},Window),EKind::OverButton),1);
    TArray<FTextItem> Label=Name;
    Label[0].Button=&Btn;
    TestEqual(TEXT("A button's own label is not"),FindProblems(Label,Buttons,{},Window).Num(),0);

    TArray<FTextItem> Hint{Item(TEXT("怎么玩 · 走位"),{80,527},{400,24},&A,2)};
    Hint[0].Surface=TEXT("WBP_UIRoot_C");
    TArray<FTarget> Minimap{Target({0,538},{185,180},&C,ETarget::Panel,4)};
    Minimap[0].Surface=TEXT("LDMinimap");
    const TArray<FCover> MinimapCover{{Minimap[0].Rect,4}};
    TestEqual(TEXT("Another surface's panel painted over part of a text is in the way"),Count(FindProblems(Hint,Minimap,MinimapCover,Window),EKind::UnderPanel),1);
    Minimap[0].Surface=TEXT("WBP_UIRoot_C");
    TestEqual(TEXT("A surface's own panel over its text is its layout"),FindProblems(Hint,Minimap,MinimapCover,Window).Num(),0);
    Minimap[0].Surface=TEXT("LDMinimap");
    Minimap[0].Layer=1;
    TestEqual(TEXT("A panel painted below the text is its backdrop"),FindProblems(Hint,Minimap,{{Minimap[0].Rect,1}},Window).Num(),0);
    Minimap[0].Layer=4;
    Hint[0].Surface=TEXT("LDWorldFeedback");
    TestEqual(TEXT("A damage number drifting under a HUD panel is by design"),FindProblems(Hint,Minimap,MinimapCover,Window).Num(),0);
    Hint[0].Surface=TEXT("LDResultReport");
    TArray<FTarget> Modal{Target({90,120},{1100,560},&C,ETarget::Panel,4)};
    Modal[0].Surface=TEXT("LDBlueprintPanel");
    TestEqual(TEXT("A page's line peeking out under a modal is by design"),FindProblems(Hint,Modal,{{Modal[0].Rect,4}},Window).Num(),0);

    TArray<FTextItem> Cut{Item(TEXT("被截断的说明文字"),{100,100},{120,20},&A)};
    Cut[0].Visible=FBox2D(FVector2D(100,100),FVector2D(170,120));
    TestEqual(TEXT("A run cut across its width is clipped"),Count(FindProblems(Cut,{},{},Window),EKind::Clipped),1);
    Cut[0].Visible=FBox2D(FVector2D(100,100),FVector2D(220,110));
    TestEqual(TEXT("A list scrolling a run out vertically is not clipped"),FindProblems(Cut,{},{},Window).Num(),0);

    TArray<FTextItem> Edge{Item(TEXT("出屏"),{1250,10},{60,20},&A)};
    Edge[0].Visible=FBox2D(FVector2D(1250,10),FVector2D(1280,30));
    TestEqual(TEXT("A run past the window edge is offscreen"),Count(FindProblems(Edge,{},{},Window),EKind::Offscreen),1);

    FTracker Tracker;
    const TArray<FProblem> Problems=FindProblems(Crossing,{},{},Window);
    TestEqual(TEXT("A problem is not reported the frame it appears"),Tracker.Update(Crossing,{},Problems,10.).Num(),0);
    TestEqual(TEXT("Nor while a tween could still be passing"),Tracker.Update(Crossing,{},Problems,10.2).Num(),0);
    TestEqual(TEXT("It is reported once it stays"),Tracker.Update(Crossing,{},Problems,10.35).Num(),1);
    TestEqual(TEXT("And only once"),Tracker.Update(Crossing,{},Problems,11.).Num(),0);
    TArray<FTextItem> Ticked=Crossing;
    Ticked[1].Text=TEXT("冷却 2s");
    TestEqual(TEXT("A ticking number is the same problem"),FTracker::KeyOf(Problems[0],Ticked,{}),FTracker::KeyOf(Problems[0],Crossing,{}));

    FTracker Flicker;
    Flicker.Update(Crossing,{},Problems,20.);
    Flicker.Update(Crossing,{},Problems,20.1);
    TestEqual(TEXT("A gap restarts the persistence clock"),Flicker.Update(Crossing,{},Problems,20.6).Num(),0);

    FTracker Over;
    const TArray<FProblem> OverProblems=FindProblems(Name,Crossed,{},Window);
    Over.Update(Name,Crossed,OverProblems,30.);
    Over.Update(Name,Crossed,OverProblems,30.1);
    Over.Update(Name,Crossed,OverProblems,30.2);
    const TArray<FReport> OverReports=Over.Update(Name,Crossed,OverProblems,30.35);
    TestTrue(TEXT("A text over an icon reports the icon"),OverReports.Num()==1&&OverReports[0].Target.IsSet()&&!OverReports[0].B.IsSet());
    return true;
}

// The collector reads what Slate really painted: two text blocks drawn on top of each other overlap, a long text in a
// narrow clipping box loses characters, and a caption laid across a picture or another button's face crosses it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIAuditPaintTest,"Lockdown.Rules.UIAudit.Paint",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIAuditPaintTest::RunTest(const FString& Parameters)
{
    using namespace LDUIAudit;
    if(!FCollector::IsAvailable()){AddInfo(TEXT("Slate debugging is compiled out; the audit is unavailable in this build."));return true;}
    if(!FSlateApplication::IsInitialized()||!FSlateApplication::Get().GetRenderer())
    {
        AddError(TEXT("The Slate application is required to paint text."));
        return false;
    }
    const FSlateFontInfo Font=FCoreStyle::GetDefaultFontStyle("Regular",16);
    UTexture2D* Texture=LoadObject<UTexture2D>(nullptr,TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
    if(!Texture){AddError(TEXT("The engine's default texture is required to paint a picture."));return false;}
    FSlateBrush Picture;
    Picture.SetResourceObject(Texture);
    Picture.DrawAs=ESlateBrushDrawType::Image;
    Picture.ImageSize=FVector2D(32,32);
    const TSharedRef<SWidget> Content=SNew(SOverlay)
        +SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)[SNew(STextBlock).Text(FText::FromString(TEXT("Health 1200"))).Font(Font)]
        +SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(30.f,4.f,0.f,0.f))[SNew(STextBlock).Text(FText::FromString(TEXT("Shield 300"))).Font(Font)]
        +SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(0.f,100.f,0.f,0.f))
        [
            SNew(SBox).WidthOverride(40.f).Clipping(EWidgetClipping::ClipToBounds)
            [SNew(STextBlock).Text(FText::FromString(TEXT("A description far wider than its box"))).Font(Font)]
        ]
        +SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(300.f,40.f,0.f,0.f))
        [SNew(SBox).WidthOverride(32.f).HeightOverride(32.f)[SNew(SImage).Image(&Picture)]]
        +SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(322.f,46.f,0.f,0.f))[SNew(STextBlock).Text(FText::FromString(TEXT("Caption"))).Font(Font)]
        +SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(150.f,140.f,0.f,0.f))
        [
            SNew(SBox).WidthOverride(90.f).HeightOverride(36.f)
            [SNew(SButton).HAlign(HAlign_Left).VAlign(VAlign_Center).ContentPadding(FMargin(0.f))[SNew(STextBlock).Text(FText::FromString(TEXT("OK"))).Font(Font)]]
        ]
        +SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(215.f,146.f,0.f,0.f))[SNew(STextBlock).Text(FText::FromString(TEXT("Hint text"))).Font(Font)];
    const FVector2D Size(400,200);
    const TSharedRef<SWindow> Window=SNew(SWindow).ClientSize(FVector2f(Size));
    Content->SlatePrepass(1.f);
    FCollector Collector;
    FHittestGrid HitTest;
    FSlateWindowElementList Draw{TSharedPtr<SWindow>(Window)};
    Collector.BeginList(Draw);
    Content->Paint(FPaintArgs(nullptr,HitTest,FVector2D::ZeroVector,0.,0.f),FGeometry::MakeRoot(Size,FSlateLayoutTransform()),
        FSlateRect(0,0,Size.X,Size.Y),Draw,0,FWidgetStyle(),true);
    TArray<FTextItem> Texts;
    TArray<FTarget> Targets;
    TArray<FCover> Covers;
    Collector.Gather(Draw,Texts,Targets,Covers);
    TestEqual(TEXT("Every painted text is read with its own string"),Texts.FilterByPredicate([](const FTextItem& T)
        {return T.Text==TEXT("Health 1200")||T.Text==TEXT("Shield 300")||T.Text==TEXT("A description far wider than its box");}).Num(),3);

    const TArray<FProblem> Problems=FindProblems(Texts,Targets,Covers,Size);
    const FProblem* Overlap=Problems.FindByPredicate([](const FProblem& P){return P.Kind==EKind::Overlap;});
    TestTrue(TEXT("The two stacked texts overlap"),Overlap!=nullptr);
    if(Overlap)
    {
        const TSet<FString> Pair{Texts[Overlap->A].Text,Texts[Overlap->B].Text};
        TestTrue(TEXT("The overlap names both texts"),Pair.Contains(TEXT("Health 1200"))&&Pair.Contains(TEXT("Shield 300")));
    }
    const FProblem* Clipped=Problems.FindByPredicate([](const FProblem& P){return P.Kind==EKind::Clipped;});
    TestTrue(TEXT("The text wider than its clipping box is clipped"),Clipped!=nullptr&&Texts[Clipped->A].Text==TEXT("A description far wider than its box"));
    // A picture is told from a plain box by its render resource, which a null RHI never makes: the rules test and the
    // live run cover the icon there.
    const bool bPictures=FSlateApplication::Get().GetRenderer()->GetResourceHandle(Picture).GetResourceProxy()!=nullptr;
    const FProblem* Icon=Problems.FindByPredicate([](const FProblem& P){return P.Kind==EKind::OverIcon;});
    if(bPictures){TestTrue(TEXT("The caption laid across the picture's edge is over it"),Icon!=nullptr&&Texts[Icon->A].Text==TEXT("Caption"));}
    else{AddInfo(TEXT("No render resources under this RHI; the picture is not classified."));}
    const FProblem* Button=Problems.FindByPredicate([](const FProblem& P){return P.Kind==EKind::OverButton;});
    TestTrue(TEXT("The hint laid across the button is over it"),Button!=nullptr&&Texts[Button->A].Text==TEXT("Hint text")
        &&Targets[Button->B].Name==TEXT("<button OK>"));
    TestEqual(TEXT("Nothing else is reported"),Problems.Num(),bPictures?4:3);
    return true;
}

// A filled panel painted as a mesh (a broadcast slab) is a cover and a panel though its feathered rim fades to nothing; a
// hollow outline is neither.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDUIAuditMeshPanelTest,"Lockdown.Rules.UIAudit.MeshPanel",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDUIAuditMeshPanelTest::RunTest(const FString& Parameters)
{
    using namespace LDUIAudit;
    if(!FCollector::IsAvailable()){AddInfo(TEXT("Slate debugging is compiled out; the audit is unavailable in this build."));return true;}
    if(!FSlateApplication::IsInitialized()||!FSlateApplication::Get().GetRenderer())
    {
        AddError(TEXT("The Slate application is required to paint."));
        return false;
    }
    const FVector2D Size(400,200);
    const TSharedRef<SWindow> Window=SNew(SWindow).ClientSize(FVector2f(Size));
    const FGeometry Root=FGeometry::MakeRoot(Size,FSlateLayoutTransform());
    FCollector Collector;
    FSlateWindowElementList Draw{TSharedPtr<SWindow>(Window)};
    Collector.BeginList(Draw);
    const LDUIPaint::FContext P(Draw,0,Root);
    const FBox2D Slab(FVector2D(40,40),FVector2D(240,90));
    LDBroadcastPaint::FillSlab(P,5,Slab,FLinearColor::Black);
    const FBox2D Ring(FVector2D(260,40),FVector2D(380,160));
    P.Edge(6,LDUIShapes::EShape::Octagon,Ring,0.f,FLinearColor::White,2.f);
    TArray<FTextItem> Texts;
    TArray<FTarget> Targets;
    TArray<FCover> Covers;
    Collector.Gather(Draw,Texts,Targets,Covers);
    const FCover* Cover=Covers.FindByPredicate([](const FCover& C){return C.Layer==5;});
    TestTrue(TEXT("The slab is a cover"),Cover!=nullptr);
    if(Cover)
    {
        TestTrue(TEXT("Its cover spans the slab's body"),Cover->Rect.Min.X<=Slab.Min.X+12.&&Cover->Rect.Max.X>=Slab.Max.X-12.
            &&Cover->Rect.Min.Y<=Slab.Min.Y+1.&&Cover->Rect.Max.Y>=Slab.Max.Y-1.);
    }
    TestEqual(TEXT("The slab is a panel target"),Targets.FilterByPredicate([](const FTarget& T){return T.Kind==ETarget::Panel&&T.Layer==5;}).Num(),1);
    TestFalse(TEXT("A hollow outline covers nothing"),Covers.ContainsByPredicate([](const FCover& C){return C.Layer==6;}));
    return true;
}
