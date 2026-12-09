#include "UI/LDUIRoot.h"
#include "Core/LDLog.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDBuildBlueprintComponent.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDBuildBlueprintStore.h"
#include "Navigation/LDNavigationComponent.h"
#include "UI/LDControlSettings.h"
#include "UI/LDControlsPanel.h"
#include "UI/LDChainCodex.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IPAddress.h"
#include "Misc/ConfigCacheIni.h"
#include "SocketSubsystem.h"
#include "UI/LDHUD.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDResultBuild.h"
#include "UI/LDTerms.h"
#include "UI/LDUIBackgrounds.h"
#include "UI/LDWidgets.h"
#include "UI/LDWorldFeedback.h"
#include "UI/LDWorldLabels.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "UI/LDTween.h"
#include "UI/LDUIPaint.h"
#include "UI/LDUIShapes.h"
#include "Engine/Engine.h"
#include "Engine/PendingNetGame.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Styling/CoreStyle.h"

namespace
{
    constexpr int32 MainPanelCount=2;

    int32 MainPanelIndex(ELDUIMainPanel Panel)
    {
        const int32 Index=int32(Panel)-int32(ELDUIMainPanel::Choices);
        return Index>=0&&Index<MainPanelCount?Index:INDEX_NONE;
    }

    bool PanelOpen(const ULDPanel* Panel){return Panel&&Panel->IsPanelOpen();}

    // The configured default port ([URL] Port or -Port=) that a listen Host binds.
    bool ConfiguredListenPort(int32& Out)
    {
        Out=FURL::UrlConfig.DefaultPort;
        return Out>=1&&Out<=65535;
    }

    bool ParsePort(const FString& Text,int32& Out)
    {
        Out=0;
        if(Text.IsEmpty()||Text.Len()>5){return false;}
        for(const TCHAR Character:Text){if(Character<TEXT('0')||Character>TEXT('9')){return false;}}
        Out=FCString::Atoi(*Text);
        return Out>=1&&Out<=65535;
    }

    // PublicMatch is the single phase source; DemoLobby.Phase only mirrors it for the roster.
    const FLDPublicMatchView* CurrentMatch(const ALDGameState* Public)
    {
        return Public&&Public->PublicMatch.Generation?&Public->PublicMatch:nullptr;
    }

    FBox2D BoxOf(const LDUIPaint::FContext& Paint){return FBox2D(FVector2D::ZeroVector,FVector2D(Paint.Geometry.GetLocalSize()));}

    // A failure notice for the player is one plain sentence: every （…） that holds only ASCII (an engine enum, a config key,
    // a refusal code) moves out of the sentence into the detail behind 详情.
    void SplitNotice(const FString& In,FString& Plain,FString& Detail)
    {
        Plain.Reset();Detail.Reset();
        int32 From=0;
        while(From<In.Len())
        {
            const int32 Open=In.Find(TEXT("（"),ESearchCase::CaseSensitive,ESearchDir::FromStart,From);
            const int32 Close=Open==INDEX_NONE?INDEX_NONE:In.Find(TEXT("）"),ESearchCase::CaseSensitive,ESearchDir::FromStart,Open+1);
            if(Close==INDEX_NONE){Plain+=In.Mid(From);break;}
            const FString Inner=In.Mid(Open+1,Close-Open-1);
            bool bCode=!Inner.IsEmpty();
            for(const TCHAR Character:Inner){if(Character>127){bCode=false;break;}}
            if(bCode)
            {
                Plain+=In.Mid(From,Open-From);
                if(!Detail.IsEmpty()){Detail+=TEXT(" · ");}
                Detail+=Inner;
            }
            else{Plain+=In.Mid(From,Close+1-From);}
            From=Close+1;
        }
    }

    // A small count as the word a line of copy uses (三段野外); larger counts stay figures.
    FString CountWord(int32 Count)
    {
        static const TCHAR* const Spoken[]={TEXT("零"),TEXT("一"),TEXT("两"),TEXT("三"),TEXT("四"),TEXT("五"),TEXT("六"),TEXT("七"),TEXT("八"),TEXT("九")};
        return Count>=0&&Count<10?FString(Spoken[Count]):FString::FromInt(Count);
    }

    // Minutes of a content duration: whole minutes as an integer, otherwise one decimal.
    FString MinutesText(int64 Ms)
    {
        return Ms%60000==0?FString::Printf(TEXT("%lld"),Ms/60000):FString::Printf(TEXT("%.1f"),double(Ms)/60000.);
    }

    // 进场片花 timings (interface motion only): the least time it stays once shown, its fade out, and how long one 怎么玩
    // line stays before the next.
    constexpr double BumperMinHoldSec=1.2,BumperFadeSec=.3,BumperHowToSec=5.;

    // Empty lines collapse, so a cleared message never keeps its space or reads as stale text.
    void SetLine(UTextBlock* Text,const FString& Value)
    {
        if(!Text){return;}
        if(!Text->GetText().ToString().Equals(Value,ESearchCase::CaseSensitive)){Text->SetText(FText::FromString(Value));}
        Text->SetVisibility(Value.IsEmpty()?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
    }
    using FRootPainter=TFunction<void(const LDUIPaint::FContext&)>;

    ULDPaintLayer* PaintLayer(UWidgetTree* Tree,FRootPainter Painter)
    {
        auto* Layer=Tree->ConstructWidget<ULDPaintLayer>();Layer->Painter=MoveTemp(Painter);
        return Layer;
    }

    // Child inset over a painted surface that fills the overlay.
    UOverlay* Painted(UWidgetTree* Tree,UWidget* Child,const FMargin& Inset,FRootPainter Painter)
    {
        auto* Surface=Tree->ConstructWidget<UOverlay>();
        UOverlaySlot* LayerSlot=Surface->AddChildToOverlay(PaintLayer(Tree,MoveTemp(Painter)));
        LayerSlot->SetHorizontalAlignment(HAlign_Fill);LayerSlot->SetVerticalAlignment(VAlign_Fill);
        UOverlaySlot* ChildSlot=Surface->AddChildToOverlay(Child);
        ChildSlot->SetHorizontalAlignment(HAlign_Fill);ChildSlot->SetVerticalAlignment(VAlign_Fill);ChildSlot->SetPadding(Inset);
        return Surface;
    }
}

TSharedRef<SWidget> ULDUIRoot::RebuildWidget()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(PC&&WidgetTree&&!ConfirmLayer)
    {
        SetIsFocusable(true);
        auto* Canvas=WidgetTree->ConstructWidget<UCanvasPanel>();
        WidgetTree->RootWidget=Canvas;
        ConfirmRows.SetNum(int32(ELDRootConfirm::Notice)+1);
        ConfirmCancels.SetNum(int32(ELDRootConfirm::Notice)+1);
        const bool bFrontend=PC->IsFrontend();
        if(bFrontend){BuildFrontend(*PC,*Canvas);}else{BuildWorld(*Canvas);}
        BuildConfirm(*Canvas,bFrontend);
    }
    return Super::RebuildWidget();
}

void ULDUIRoot::BuildFrontend(ALDPlayerController& PC,UCanvasPanel& Canvas)
{
    const ULDStartPageDraft* Draft=StartDraft();
    // The title screen is this root over its picture; the frontend map itself renders nothing.
    FrontendBackground=AddBackground(Canvas,LDUIBackgrounds::TitleAsset);
    if(FrontendBackground){FrontendBackground->SetRenderTransformPivot(FVector2D(.5f,.5f));}
    // On air (approved candidate A, the poster column): the picture stays bright on the right where its people stand; a
    // dark band holds the left third for the title and the menu, and the ground darkens toward the bottom edge. A slow
    // neutral haze drifts along the ground (interface motion only, see TickFrontend).
    const auto Cover=[&Canvas](UWidget* Layer,const FMargin& Offsets)
    {
        UCanvasPanelSlot* LayerSlot=Canvas.AddChildToCanvas(Layer);LayerSlot->SetAnchors(FAnchors(0,0,1,1));LayerSlot->SetOffsets(Offsets);
        LayerSlot->SetZOrder(-1);
    };
    Cover(PaintLayer(WidgetTree,[](const LDUIPaint::FContext& Paint)
    {
        const FBox2D Whole=BoxOf(Paint);
        Paint.Shape(Paint.Layer,LDUIPaint::EShape::Rounded,Whole,0.f,LDUIPaint::FFill::Linear(90.f,{{0.f,LDBroadcast::Ink.CopyWithNewOpacity(.96f)},
            {.30f,LDBroadcast::Ink.CopyWithNewOpacity(.9f)},{.52f,LDBroadcast::Ink.CopyWithNewOpacity(.35f)},{.70f,LDBroadcast::Ink.CopyWithNewOpacity(0.f)},
            {1.f,LDBroadcast::Ink.CopyWithNewOpacity(0.f)}}));
        Paint.Shape(Paint.Layer+1,LDUIPaint::EShape::Rounded,Whole,0.f,LDUIPaint::FFill::Linear(180.f,{{0.f,LDBroadcast::Ink.CopyWithNewOpacity(0.f)},
            {.7f,LDBroadcast::Ink.CopyWithNewOpacity(0.f)},{1.f,LDBroadcast::Ink.CopyWithNewOpacity(.85f)}}));
    }),FMargin(0));
    FrontendFog=PaintLayer(WidgetTree,[this](const LDUIPaint::FContext& Paint)
    {
        const FVector2D Size(Paint.Geometry.GetLocalSize());
        const float Breath=.75f+.25f*LDTween::PingPong(FPlatformTime::Seconds()-FrontendShownAt,9.);
        Paint.Shape(Paint.Layer,LDUIPaint::EShape::Rounded,FBox2D(FVector2D(0,Size.Y*.6),Size),0.f,
            LDUIPaint::FFill::Linear(180.f,{{0.f,LDBroadcast::Ink.CopyWithNewOpacity(0.f)},{1.f,LDBroadcast::Ink.CopyWithNewOpacity(.35f)}}),Breath);
    });
    Cover(FrontendFog,FMargin(-60,0,-60,0));
    UVerticalBox* Content=nullptr;
    FrontendPage=MakePage(Canvas,560,Content);
    FrontendPanel=Cast<UBorder>(FrontendPage->GetContent());
    FrontendShownAt=FPlatformTime::Seconds();
    auto Add=[](UVerticalBox* Box,UWidget* Child,float Gap){Box->AddChildToVerticalBox(Child)->SetPadding(FMargin(0,Gap));};
    const auto Whole=[](const LDUIPaint::FContext& Paint){return BoxOf(Paint);};
    // The left column (LIVE, the title in two lines, the menu) at the 1080p reference; it takes pointer input only on its rows.
    auto* Column=WidgetTree->ConstructWidget<UVerticalBox>();Column->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    {
        UCanvasPanelSlot* ColumnSlot=Canvas.AddChildToCanvas(Column);ColumnSlot->SetAnchors(FAnchors(0,0));ColumnSlot->SetAlignment(FVector2D(0,0));
        ColumnSlot->SetPosition(FVector2D(120.f,72.f));ColumnSlot->SetAutoSize(true);
    }
    {
        UTextBlock* Live=DesignText(TEXT("LIVE"),34.f,LDBroadcast::White,LDUIFonts::ERole::Figure);
        Column->AddChildToVerticalBox(Painted(WidgetTree,Live,FMargin(18,6,18,4),[](const LDUIPaint::FContext& Paint)
        {LDBroadcastPaint::FillSlab(Paint,Paint.Layer,BoxOf(Paint),LDBroadcast::LiveRed);}))->SetHorizontalAlignment(HAlign_Left);
        const auto Logo=[this](const FString& Value,float Size,const FLinearColor& Ink)
        {
            // The title is the logo: it keeps its size under the text-size preference (ApplyTextScale skips TitleLogo*).
            UTextBlock* Line=LDWidgets::Text(WidgetTree,Value,FMath::RoundToInt(LDBroadcastPaint::PointsOf(Size)),
                MakeUniqueObjectName(WidgetTree,UTextBlock::StaticClass(),TEXT("TitleLogo")),LDUIFonts::ERole::Title);
            FSlateFontInfo Font=Line->GetFont();Font.SkewAmount=0.f;Line->SetFont(Font);Line->SetColorAndOpacity(Ink);Line->SetAutoWrapText(false);
            return Line;
        };
        // 谁是雾港最强 on the small line, 淫人王 big in orange under it.
        FString Lead=LDTerms::Title;Lead.RemoveFromEnd(LDTerms::Winner);
        Column->AddChildToVerticalBox(Logo(Lead,60.f,LDBroadcast::White))->SetPadding(FMargin(0,18,0,0));
        Column->AddChildToVerticalBox(Logo(LDTerms::Winner,150.f,LDBroadcast::Orange))->SetPadding(FMargin(0,-8,0,0));
        FrontendLogo=Column;
    }
    // The menu: 开始 is the only orange slab; every other row is plain until the pointer
    // or the keyboard focus turns it into the white block. A short grey state on a row's right is read from local data only.
    MainMenu=WidgetTree->ConstructWidget<UVerticalBox>();
    Column->AddChildToVerticalBox(MainMenu)->SetPadding(FMargin(0,16,0,0));
    const auto Row=[this,Whole](ULDCommandButton* Button,const FString& State,bool bPrimary)
    {
        LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
        UTextBlock* Caption=CastChecked<UTextBlock>(Button->GetContent());
        Caption->SetFont(LDUIFonts::Font(bPrimary?LDUIFonts::ERole::Title:LDUIFonts::ERole::Strong,DesignPx(bPrimary?52.f:36.f)));
        Caption->SetJustification(ETextJustify::Left);Caption->SetAutoWrapText(false);
        Caption->SetColorAndOpacity(bPrimary?LDBroadcast::Ink:LDBroadcast::White);
        FButtonStyle Style=Button->GetStyle();
        Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
        Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
        Caption->RemoveFromParent();
        auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();
        UHorizontalBoxSlot* CaptionSlot=Line->AddChildToHorizontalBox(Caption);CaptionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        CaptionSlot->SetVerticalAlignment(VAlign_Center);
        UTextBlock* Side=DesignText(State,bPrimary?22.f:20.f,bPrimary?LDBroadcast::Ink.CopyWithNewOpacity(.7f):LDBroadcast::Grey,
            bPrimary?LDUIFonts::ERole::Strong:LDUIFonts::ERole::Body);
        Line->AddChildToHorizontalBox(Side)->SetVerticalAlignment(VAlign_Center);
        TWeakObjectPtr<ULDCommandButton> Weak(Button);
        auto* Surface=Painted(WidgetTree,Line,FMargin(bPrimary?34.f:26.f,0.f,bPrimary?34.f:26.f,0.f),[Weak,bPrimary,Whole](const LDUIPaint::FContext& Paint)
        {
            const bool bDown=Weak.IsValid()&&Weak->IsPressed()&&Weak->GetIsEnabled();
            const bool bLit=Weak.IsValid()&&(Weak->IsHovered()||Weak->HasKeyboardFocus());
            // A pressed row gives way two units down and right.
            const FBox2D Box=Whole(Paint).ShiftBy(bDown?FVector2D(2.,2.):FVector2D::ZeroVector);
            if(bPrimary)
            {
                // Hover and focus only add the heavier white rule around the slab (APP_SPEC 7 colour semantics).
                if(bLit){LDBroadcastPaint::FillSlab(Paint,Paint.Layer,LDUIPaint::Grow(Box,3.f),LDBroadcast::White);}
                LDBroadcastPaint::FillSlab(Paint,Paint.Layer+1,Box,LDBroadcast::Orange);
                return;
            }
            if(bLit||bDown){LDBroadcastPaint::Block(Paint,Paint.Layer,Box,bDown?LDBroadcast::Grey:LDBroadcast::White);}
        });
        auto* RowBox=WidgetTree->ConstructWidget<USizeBox>();RowBox->SetWidthOverride(560.f);RowBox->SetHeightOverride(bPrimary?96.f:62.f);RowBox->SetContent(Surface);
        Button->SetContent(RowBox);
        MenuRowButtons.Add(Button);
        MenuRowCaptions.Add(bPrimary?nullptr:Caption);
        MenuRowStates.Add(bPrimary?nullptr:Side);
        UVerticalBoxSlot* RowSlot=MainMenu->AddChildToVerticalBox(Button);RowSlot->SetHorizontalAlignment(HAlign_Left);
        RowSlot->SetPadding(FMargin(0,0,0,bPrimary?12.f:0.f));
        return Side;
    };
    StartButton=MakeButton(TEXT("开始"),TEXT("Start"),[this](){ShowStartPage(true);});
    Row(StartButton,FString(),true);
    Row(MakeButton(LDTerms::HowTo,TEXT("HowTo"),[this](){OpenHowTo();}),FString(),false);
    CodexState=Row(MakeButton(LDTerms::ChainCodex,TEXT("ChainCodex"),[this](){OpenCodex();}),FString(),false);
    BlueprintState=Row(MakeButton(LDTerms::BuildBlueprint,TEXT("MenuBuildBlueprint"),[this]()
    {
        // The read-only list of saved blueprints (*.ldbuild.json); on the main menu the panel has no match record to show.
        CloseHowTo();
        if(auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer())){if(Owner->BuildBlueprints){Owner->BuildBlueprints->ToggleViewer();}}
    }),FString(),false);
    Row(MakeButton(TEXT("设置"),TEXT("Settings"),[this](){ToggleMainPanel(ELDUIMainPanel::Settings);}),FString(),false);
    Row(MakeButton(TEXT("退出"),TEXT("Exit"),[this](){OpenConfirm(ELDRootConfirm::Exit);}),FString(),false);
    RefreshMenuStates();
    // A match this computer can rejoin: one card in the top right corner, only while the instance holds a reconnect ticket.
    if(const auto* Instance=GetGameInstance<ULDGameInstance>();Instance&&Instance->CanReconnect())
    {
        ULDCommandButton* Reconnect=MakeButton(TEXT("重新连接本局"),TEXT("Reconnect"),[this]()
        {
            if(auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer()))
            {
                auto* State=GetGameInstance<ULDGameInstance>();
                // A refused rejoin answers the player's own click: the line under the page, not the "returned" dialog.
                if(State&&!State->ReconnectRoom(*Owner))
                {if(ULDStartPageDraft* Draft=StartDraft()){Draft->SeenConnection=State->ConnectionMessage;Draft->Notice=State->ConnectionMessage;Draft->NoticeFor=ELDFrontendAttempt::None;}}
            }
        });
        LDWidgets::SetLook(Reconnect,LDUIPaint::EButton::Ghost);
        UTextBlock* Caption=CastChecked<UTextBlock>(Reconnect->GetContent());
        Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Title,DesignPx(30.f)));Caption->SetJustification(ETextJustify::Left);
        Caption->SetColorAndOpacity(LDBroadcast::White);Caption->SetAutoWrapText(false);
        FButtonStyle Style=Reconnect->GetStyle();
        Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
        Style.NormalPadding=Style.PressedPadding=FMargin(0);Reconnect->SetStyle(Style);
        Caption->RemoveFromParent();
        auto* Card=WidgetTree->ConstructWidget<UVerticalBox>();
        Card->AddChildToVerticalBox(Caption);
        Card->AddChildToVerticalBox(DesignText(TEXT("你的身体还在场上"),22.f,LDBroadcast::Grey,LDUIFonts::ERole::Body))->SetPadding(FMargin(0,6,0,0));
        TWeakObjectPtr<ULDCommandButton> Weak(Reconnect);
        auto* Face=Painted(WidgetTree,Card,FMargin(36,22,28,22),[Weak](const LDUIPaint::FContext& Paint)
        {
            const FBox2D Box=BoxOf(Paint);
            LDBroadcastPaint::Block(Paint,Paint.Layer,Box,LDBroadcast::Ink.CopyWithNewOpacity(.88f));
            LDBroadcastPaint::Block(Paint,Paint.Layer+1,FBox2D(Box.Min,FVector2D(Box.Min.X+8.,Box.Max.Y)),LDBroadcast::Orange);
            if(Weak.IsValid()&&(Weak->IsHovered()||Weak->HasKeyboardFocus())){LDBroadcastPaint::Frame(Paint,Paint.Layer+2,Box,LDBroadcast::White,2.f);}
        });
        auto* Width=WidgetTree->ConstructWidget<USizeBox>();Width->SetWidthOverride(600.f);Width->SetContent(Face);
        Reconnect->SetContent(Width);
        UCanvasPanelSlot* CardSlot=Canvas.AddChildToCanvas(Reconnect);CardSlot->SetAnchors(FAnchors(1,0));CardSlot->SetAlignment(FVector2D(1,0));
        CardSlot->SetPosition(FVector2D(-64.f,64.f));CardSlot->SetAutoSize(true);
        FrontendCorners.Add(Reconnect);
    }
    // The nickname in the bottom left corner; 改昵称 opens the start page on its name field.
    {
        auto* Corner=WidgetTree->ConstructWidget<UHorizontalBox>();Corner->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        NameCornerText=DesignText(FString(),24.f,LDBroadcast::White,LDUIFonts::ERole::Strong);
        Corner->AddChildToHorizontalBox(NameCornerText)->SetVerticalAlignment(VAlign_Center);
        ULDCommandButton* Rename=MakeButton(TEXT("改昵称"),TEXT("EditName"),[this]()
        {
            ShowStartPage(true);
            if(bStartPage&&NameBox){NameBox->SetKeyboardFocus();}
        });
        LDWidgets::SetLook(Rename,LDUIPaint::EButton::Ghost);
        if(UTextBlock* RenameCaption=Cast<UTextBlock>(Rename->GetContent()))
        {RenameCaption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Body,DesignPx(24.f)));RenameCaption->SetColorAndOpacity(LDBroadcast::Grey);}
        UHorizontalBoxSlot* RenameSlot=Corner->AddChildToHorizontalBox(Rename);RenameSlot->SetVerticalAlignment(VAlign_Center);RenameSlot->SetPadding(FMargin(24,0,0,0));
        UCanvasPanelSlot* CornerSlot=Canvas.AddChildToCanvas(Corner);CornerSlot->SetAnchors(FAnchors(0,1));CornerSlot->SetAlignment(FVector2D(0,1));
        CornerSlot->SetPosition(FVector2D(120.f,-44.f));CornerSlot->SetAutoSize(true);
        NameCorner=Corner;
        FrontendCorners.Add(Corner);
    }
    {
        // Spec §6.5: the codex page lists every chain key found on this computer, newest first, with its longest length.
        UVerticalBox* Codex=nullptr;
        CodexPage=MakePage(Canvas,720,Codex);
        CodexPage->SetVisibility(ESlateVisibility::Collapsed);
        Add(Codex,PageTitle(LDTerms::ChainCodex),6);
        CodexCount=Label(FString(),LDHUDStyle::TypeText,LDBroadcast::Grey);
        Add(Codex,CodexCount,2);
        CodexRows=WidgetTree->ConstructWidget<UVerticalBox>();
        Add(Codex,CodexRows,6);
        CodexBack=MakeButton(TEXT("返回"),TEXT("ChainCodexBack"),[this](){CloseCodex();});
        Add(Codex,CodexBack,8);
    }
    {
        // 怎么玩 (on air): one of six short cards on the right of the screen, clear of the title and the menu column; an ink
        // square with a 2 px white rule, the card's index as a big figure, its title and one sentence. Only the actionable
        // control (下一张) is orange; 上一张 and 关闭 are panel blocks with a white rule.
        UVerticalBox* HowTo=nullptr;
        HowToPage=MakePage(Canvas,620,HowTo);
        HowToPage->SetVisibility(ESlateVisibility::Collapsed);
        if(UCanvasPanelSlot* PageSlot=Cast<UCanvasPanelSlot>(HowToPage->Slot))
        {PageSlot->SetAnchors(FAnchors(1.f,.5f));PageSlot->SetAlignment(FVector2D(1.f,.5f));PageSlot->SetPosition(FVector2D(-96.f,-20.f));}
        if(UBorder* Face=Cast<UBorder>(HowToPage->GetContent()))
        {
            Face->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White,0.f,LDBroadcast::White,LDBroadcast::RuleWidth));
            Face->SetBrushColor(LDBroadcast::Ink.CopyWithNewOpacity(.94f));Face->SetPadding(FMargin(32,26));
        }
        auto* Head=WidgetTree->ConstructWidget<UHorizontalBox>();
        HowToCount=LDWidgets::Text(WidgetTree,FString(),Scaled(54),NAME_None,LDUIFonts::ERole::Figure);HowToCount->SetColorAndOpacity(LDBroadcast::White);
        HowToCount->SetAutoWrapText(false);
        Head->AddChildToHorizontalBox(HowToCount)->SetVerticalAlignment(VAlign_Bottom);
        UTextBlock* Tag=Label(LDTerms::HowTo,LDHUDStyle::TypeLead,LDBroadcast::Grey);Tag->SetAutoWrapText(false);
        auto* TagSlot=Head->AddChildToHorizontalBox(Tag);TagSlot->SetVerticalAlignment(VAlign_Bottom);TagSlot->SetPadding(FMargin(16,0,0,10));
        Add(HowTo,Head,0);
        HowToTitle=Label(FString(),LDHUDStyle::TypePage,LDBroadcast::White);
        HowToTitle->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,Scaled(LDHUDStyle::TypeBanner)));
        Add(HowTo,HowToTitle,10);
        HowToBody=Label(FString(),LDHUDStyle::TypeText,LDBroadcast::Grey);
        HowToBody->SetAutoWrapText(true);
        Add(HowTo,HowToBody,6);
        const auto Flat=[this,Whole](ULDCommandButton* Button,bool bOrange)
        {
            UTextBlock* Caption=Cast<UTextBlock>(Button->GetContent());
            FButtonStyle Style=Button->GetStyle();
            Style.Normal=FSlateColorBrush(FLinearColor::Transparent);Style.Hovered=Style.Normal;Style.Pressed=Style.Normal;Style.Disabled=Style.Normal;
            Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
            if(!Caption){return Button;}
            Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,Scaled(LDHUDStyle::TypeText)));
            Caption->SetColorAndOpacity(bOrange?LDBroadcast::Ink:LDBroadcast::White);
            Caption->RemoveFromParent();
            TWeakObjectPtr<ULDCommandButton> Weak(Button);
            Button->SetContent(Painted(WidgetTree,Caption,FMargin(26,8,26,8),[Weak,bOrange,Whole](const LDUIPaint::FContext& Paint)
            {
                const FBox2D Box=Whole(Paint);
                const bool bHot=Weak.IsValid()&&Weak->IsHovered();
                if(bOrange){LDBroadcastPaint::FillSlab(Paint,Paint.Layer,Box,bHot?LDBroadcast::Gold:LDBroadcast::Orange);return;}
                LDBroadcastPaint::FillSlab(Paint,Paint.Layer,Box,LDBroadcast::White);
                const FBox2D Inner(Box.Min+FVector2D(LDBroadcast::RuleWidth,LDBroadcast::RuleWidth),Box.Max-FVector2D(LDBroadcast::RuleWidth,LDBroadcast::RuleWidth));
                LDBroadcastPaint::FillSlab(Paint,Paint.Layer+1,Inner,bHot?LDBroadcast::Raised:LDBroadcast::Panel);
            }));
            return Button;
        };
        auto* Pager=WidgetTree->ConstructWidget<UHorizontalBox>();
        Pager->AddChildToHorizontalBox(Flat(MakeButton(TEXT("上一张"),TEXT("HowToPrevious"),[this](){ShowHowTo(HowToIndex-1);}),false));
        Pager->AddChildToHorizontalBox(Flat(MakeButton(TEXT("下一张"),TEXT("HowToNext"),[this](){ShowHowTo(HowToIndex+1);}),true))->SetPadding(FMargin(12,0,0,0));
        Pager->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        HowToBack=Flat(MakeButton(TEXT("关闭"),TEXT("HowToBack"),[this](){CloseHowTo();}),false);
        Pager->AddChildToHorizontalBox(HowToBack);
        Add(HowTo,Pager,18);
    }
    // The first main menu on this computer opens 怎么玩 by itself.
    if(PC.IsFrontend()&&GConfig)
    {
        bool bSeen=false;
        GConfig->GetBool(TEXT("Lockdown.HowTo"),TEXT("bSeen"),bSeen,GGameUserSettingsIni);
        if(!bSeen){OpenHowTo();}
    }

    StartPage=WidgetTree->ConstructWidget<UVerticalBox>();
    Add(Content,StartPage,0);
    Add(StartPage,PageTitle(TEXT("开始")),6);
    Add(StartPage,Label(TEXT("名称"),LDHUDStyle::TypeText,LDBroadcast::Grey),2);
    NameBox=MakeTextBox(FString::Printf(TEXT("最多 %d 个字"),ULDControlSettings::MaxPlayerNameChars),TEXT("PlayerName"));
    if(PC.Controls){NameBox->SetText(FText::FromString(PC.Controls->PlayerName));}
    Add(StartPage,NameBox,4);
    // Two cards side by side, 我开房 and 我加入, each with its one primary button; while its attempt runs a ring turns on the card,
    // and its result or failure stays on the same card with the typed values.
    const auto Card=[this](const TCHAR* Title,UWidget* Help,UVerticalBox*& Body)
    {
        Body=WidgetTree->ConstructWidget<UVerticalBox>();
        auto* Head=WidgetTree->ConstructWidget<UHorizontalBox>();
        UTextBlock* Heading=Label(Title,LDHUDStyle::TypeBanner,LDBroadcast::White);Heading->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Title,Heading->GetFont().Size));
        Head->AddChildToHorizontalBox(Heading)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        if(Help){Head->AddChildToHorizontalBox(Help)->SetVerticalAlignment(VAlign_Center);}
        Body->AddChildToVerticalBox(Head)->SetPadding(FMargin(0,0,0,10));
        return Painted(WidgetTree,Body,FMargin(24,20),[](const LDUIPaint::FContext& Paint)
        {Paint.Panel(Paint.Layer,FBox2D(FVector2D::ZeroVector,FVector2D(Paint.Geometry.GetLocalSize())));});
    };
    const auto CardStatus=[this](UVerticalBox* Body,TObjectPtr<UWidget>& Ring,TObjectPtr<UTextBlock>& Notice)
    {
        auto* Ringed=WidgetTree->ConstructWidget<USizeBox>();Ringed->SetWidthOverride(26);Ringed->SetHeightOverride(26);
        Ringed->SetContent(PaintLayer(WidgetTree,[](const LDUIPaint::FContext& Paint)
        {
            const FVector2D Size(Paint.Geometry.GetLocalSize());const float Radius=float(FMath::Min(Size.X,Size.Y))*.5f-2.f;
            Paint.Arc(Paint.Layer,Size*.5,Radius,1.f,FLinearColor(1,1,1,.14f),3.f);
            Paint.Arc(Paint.Layer+1,Size*.5,Radius,.3f,LDBroadcast::Orange,3.f,float(FMath::Fmod(FPlatformTime::Seconds()*1.2,1.)));
        }));
        Ringed->SetVisibility(ESlateVisibility::Collapsed);Ring=Ringed;
        auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>();
        UHorizontalBoxSlot* RingSlot=Row->AddChildToHorizontalBox(Ringed);RingSlot->SetVerticalAlignment(VAlign_Center);RingSlot->SetPadding(FMargin(0,0,10,0));
        Notice=Label(FString(),LDHUDStyle::TypeText);
        UHorizontalBoxSlot* NoticeSlot=Row->AddChildToHorizontalBox(Notice);NoticeSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));NoticeSlot->SetVerticalAlignment(VAlign_Center);
        Body->AddChildToVerticalBox(Row)->SetPadding(FMargin(0,10,0,0));
    };
    const auto Push=[this](UVerticalBox* Body){Body->AddChildToVerticalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));};
    auto* Cards=WidgetTree->ConstructWidget<UHorizontalBox>();
    Add(StartPage,Cards,8);
    int32 ListenPort=0;
    bListenPortValid=ConfiguredListenPort(ListenPort);
    {
        // The firewall and port-forwarding note sits behind a "?" on the host card.
        auto* Help=WidgetTree->ConstructWidget<USizeBox>();Help->SetWidthOverride(28);Help->SetHeightOverride(28);
        UTextBlock* Mark=Label(TEXT("?"),LDHUDStyle::TypeLead,LDBroadcast::Orange);Mark->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,Mark->GetFont().Size));
        Mark->SetJustification(ETextJustify::Center);
        Help->SetContent(Painted(WidgetTree,Mark,FMargin(0,1,0,0),[](const LDUIPaint::FContext& Paint)
        {
            const FBox2D Disc(FVector2D::ZeroVector,FVector2D(Paint.Geometry.GetLocalSize()));
            Paint.Shape(Paint.Layer,LDUIPaint::EShape::Circle,Disc,0.f,LDUIPaint::FFill::Solid(FLinearColor(0,0,0,.35f)));
            Paint.Edge(Paint.Layer+1,LDUIPaint::EShape::Circle,Disc,0.f,LDBroadcast::Orange.CopyWithNewOpacity(.8f),1.5f);
        }));
        Help->SetToolTipText(FText::FromString(TEXT("其他玩家用你的 IP 地址和这个端口加入；跨网络需自行开放防火墙并设置端口映射。")));
        Help->SetVisibility(ESlateVisibility::Visible);
        UVerticalBox* Body=nullptr;
        Cards->AddChildToHorizontalBox(Card(TEXT("我开房"),Help,Body))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        // The port is network detail: one small grey line under the button; only a broken configuration reads as a warning.
        if(!bListenPortValid){Add(Body,Label(TEXT("本机端口没配好，开不了房。"),LDHUDStyle::TypeLead),2);}
        Push(Body);
        HostButton=MakeButton(TEXT("创建房间"),TEXT("Host"),[this](){Host();});
        LDWidgets::SetLook(HostButton,LDUIPaint::EButton::Primary);
        Add(Body,HostButton,6);
        if(bListenPortValid){Add(Body,Label(FString::Printf(TEXT("默认 3 个 AI · 端口 %d"),ListenPort),LDHUDStyle::TypeText,LDBroadcast::Grey),4);}
        CardStatus(Body,HostRing,HostFeedback);
    }
    {
        UVerticalBox* Body=nullptr;
        UHorizontalBoxSlot* JoinSlot=Cards->AddChildToHorizontalBox(Card(TEXT("我加入"),nullptr,Body));
        JoinSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));JoinSlot->SetPadding(FMargin(16,0,0,0));
        auto* EndpointRow=WidgetTree->ConstructWidget<UHorizontalBox>();
        Add(Body,EndpointRow,4);
        AddressBox=MakeTextBox(TEXT("房主 IP"),TEXT("JoinAddress"));
        LastAddressInput=Draft?Draft->Address:FString();
        AddressBox->SetText(FText::FromString(LastAddressInput));
        AddressBox->OnTextChanged.AddDynamic(this,&ULDUIRoot::AddressTextChanged);
        AddressBox->OnTextCommitted.AddDynamic(this,&ULDUIRoot::AddressTextCommitted);
        EndpointRow->AddChildToHorizontalBox(AddressBox)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        PortBox=MakeTextBox(TEXT("端口"),TEXT("JoinPort"));
        PortBox->SetText(FText::FromString(Draft&&!Draft->Port.IsEmpty()?Draft->Port:bListenPortValid?FString::FromInt(ListenPort):FString()));
        auto* PortWidth=WidgetTree->ConstructWidget<USizeBox>();
        PortWidth->SetWidthOverride(96);
        PortWidth->SetContent(PortBox);
        EndpointRow->AddChildToHorizontalBox(PortWidth)->SetPadding(FMargin(8,0,0,0));
        Push(Body);
        auto* JoinRow=WidgetTree->ConstructWidget<UHorizontalBox>();
        Add(Body,JoinRow,6);
        JoinButton=MakeButton(TEXT("加入房间"),TEXT("Join"),[this](){Join();});
        LDWidgets::SetLook(JoinButton,LDUIPaint::EButton::Primary);
        JoinRow->AddChildToHorizontalBox(JoinButton)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        CancelJoinButton=MakeButton(TEXT("取消连接"),TEXT("CancelJoin"),[this](){CancelJoin();});
        UHorizontalBoxSlot* CancelSlot=JoinRow->AddChildToHorizontalBox(CancelJoinButton);
        CancelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        CancelSlot->SetPadding(FMargin(8,0,0,0));
        CardStatus(Body,JoinRing,JoinFeedback);
    }

    Feedback=Label(FString(),LDHUDStyle::TypeLabel);
    Add(Content,Feedback,6);
    // The codes behind a failure (engine enums, refusal codes, config keys): one small 详情 switch, then the codes in grey.
    {
        auto* DetailRow=WidgetTree->ConstructWidget<UHorizontalBox>();
        NoticeDetailButton=MakeButton(TEXT("详情"),TEXT("NoticeDetail"),[this](){bNoticeDetailOpen=!bNoticeDetailOpen;},14);
        LDWidgets::SetLook(NoticeDetailButton,LDUIPaint::EButton::Ghost);
        FButtonStyle Style=NoticeDetailButton->GetStyle();Style.NormalPadding=Style.PressedPadding=FMargin(0,4);NoticeDetailButton->SetStyle(Style);
        if(UTextBlock* DetailCaption=Cast<UTextBlock>(NoticeDetailButton->GetContent())){DetailCaption->SetColorAndOpacity(LDBroadcast::Grey);}
        DetailRow->AddChildToHorizontalBox(NoticeDetailButton)->SetVerticalAlignment(VAlign_Center);
        NoticeDetail=Label(FString(),14,LDBroadcast::Grey);
        UHorizontalBoxSlot* DetailSlot=DetailRow->AddChildToHorizontalBox(NoticeDetail);DetailSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        DetailSlot->SetVerticalAlignment(VAlign_Center);DetailSlot->SetPadding(FMargin(14,0,0,0));
        NoticeDetailButton->SetVisibility(ESlateVisibility::Collapsed);NoticeDetail->SetVisibility(ESlateVisibility::Collapsed);
        Add(Content,DetailRow,2);
    }
    // A local settings problem reads at the bottom centre, between the nickname and the version, clear of the menu column.
    SettingsStatus=Label(FString(),16,LDBroadcast::Orange);SettingsStatus->SetWrapTextAt(640.f);
    SettingsStatus->SetJustification(ETextJustify::Center);
    {
        auto* StatusBox=WidgetTree->ConstructWidget<USizeBox>();StatusBox->SetWidthOverride(640.f);StatusBox->SetContent(SettingsStatus);
        StatusBox->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        UCanvasPanelSlot* StatusSlot=Canvas.AddChildToCanvas(StatusBox);StatusSlot->SetAnchors(FAnchors(.5f,1.f));StatusSlot->SetAlignment(FVector2D(.5f,1.f));
        StatusSlot->SetPosition(FVector2D(0.f,-44.f));StatusSlot->SetAutoSize(true);
        FrontendCorners.Add(StatusBox);
    }
    StartBackButton=MakeButton(TEXT("返回"),TEXT("StartBack"),[this](){ShowStartPage(false);});
    Add(Content,StartBackButton,6);
    FString Version,VersionError;
    UTextBlock* VersionLine=LDWidgets::Text(WidgetTree,LDDemoEntry::ReadProductVersion(Version,VersionError)?LDDemoEntry::TitleVersion(Version):TEXT("版本读取失败：")+VersionError,
        DesignPx(24.f),NAME_None,LDUIFonts::ERole::Figure);
    VersionLine->SetColorAndOpacity(LDBroadcast::Grey);VersionLine->SetAutoWrapText(false);
    // The version sits alone in the bottom right corner of the front page.
    {
        VersionLine->SetVisibility(ESlateVisibility::HitTestInvisible);
        UCanvasPanelSlot* VersionSlot=Canvas.AddChildToCanvas(VersionLine);VersionSlot->SetAnchors(FAnchors(1,1,1,1));VersionSlot->SetAlignment(FVector2D(1,1));
        VersionSlot->SetOffsets(FMargin(-64,-56,0,0));VersionSlot->SetAutoSize(true);
        FrontendCorners.Add(VersionLine);
    }
    bMenuOpen=true;
    SetFrontendPage(Draft&&Draft->bStartPage);
}

void ULDUIRoot::BuildWorld(UCanvasPanel& Canvas)
{
    if(ULDStartPageDraft* Draft=StartDraft())
    {
        // Reaching a room world ends the frontend attempt; a later return starts at the main menu.
        Draft->Attempt=ELDFrontendAttempt::None;
        Draft->Endpoint.Reset();
        Draft->Notice.Reset();
        Draft->bStartPage=false;
        if(const auto* Instance=GetGameInstance<ULDGameInstance>()){Draft->SeenConnection=Instance->ConnectionMessage;}
    }
    // Overhead unit names: under every root page and the HUD's higher viewport layer; never hit-tested or focused.
    WorldLabels=CreateWidget<ULDWorldLabels>(GetOwningPlayer());
    if(WorldLabels)
    {
        UCanvasPanelSlot* LabelSlot=Canvas.AddChildToCanvas(WorldLabels);
        LabelSlot->SetAnchors(FAnchors(0,0,1,1));
        LabelSlot->SetOffsets(FMargin(0));
        LabelSlot->SetZOrder(-1);
        WorldLabels->SetVisibility(ESlateVisibility::Collapsed);
    }
    else{UE_LOG(LogLDUI,Error,TEXT("LD_WORLD_LABELS_CREATION_FAILED Overhead unit names are unavailable in this world."));}
    // Floating feedback over the bodies: above the names in the same bottom layer, never hit-tested or focused.
    WorldFeedback=CreateWidget<ULDWorldFeedback>(GetOwningPlayer());
    if(WorldFeedback)
    {
        UCanvasPanelSlot* FeedbackSlot=Canvas.AddChildToCanvas(WorldFeedback);
        FeedbackSlot->SetAnchors(FAnchors(0,0,1,1));
        FeedbackSlot->SetOffsets(FMargin(0));
        FeedbackSlot->SetZOrder(-1);
        WorldFeedback->SetVisibility(ESlateVisibility::Collapsed);
        WorldFeedback->SetLabelLayer(WorldLabels);
    }
    else{UE_LOG(LogLDUI,Error,TEXT("LD_WORLD_FEEDBACK_CREATION_FAILED Floating numbers, rewards and level-up and kill confirmations are unavailable in this world."));}
    // The lobby (approved candidate C, the group photo): the room's players stand together over the dimmed key art, the own
    // body in the middle and the largest, the others fanning out smaller toward the edges; each wears a leaning name plate.
    // A top bar carries the title and the room's links, one bottom bar the rules, the Host's settings, the ready count and
    // the one main action in the bottom-right corner.
    LobbyBackground=AddBackground(Canvas,LDUIBackgrounds::LobbyAsset);
    if(LobbyBackground)
    {
        LobbyBackground->SetVisibility(ESlateVisibility::Collapsed);
        if(UScaleBox* Fill=Cast<UScaleBox>(LobbyBackground)){if(UImage* Picture=Cast<UImage>(Fill->GetContent())){Picture->SetColorAndOpacity(FLinearColor(.36f,.35f,.36f));}}
    }
    LobbyPage=WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),TEXT("LobbyPage"));
    {UCanvasPanelSlot* PageSlot=Canvas.AddChildToCanvas(LobbyPage);PageSlot->SetAnchors(FAnchors(0,0,1,1));PageSlot->SetOffsets(FMargin(0));}
    LobbyPage->SetVisibility(ESlateVisibility::Collapsed);
    auto* Stage=WidgetTree->ConstructWidget<UOverlay>();
    LobbyPage->SetContent(Stage);
    const auto Fill=[Stage](UWidget* Child,const FMargin& Pad=FMargin(0),EVerticalAlignment V=VAlign_Fill)
    {UOverlaySlot* Placed=Stage->AddChildToOverlay(Child);Placed->SetHorizontalAlignment(HAlign_Fill);Placed->SetVerticalAlignment(V);Placed->SetPadding(Pad);return Placed;};
    // A warm light behind the line-up.
    Fill(PaintLayer(WidgetTree,[](const LDUIPaint::FContext& Paint)
    {
        const FVector2D Size(Paint.Geometry.GetLocalSize());
        const FBox2D Spot(FVector2D(Size.X*.5-750.,160.),FVector2D(Size.X*.5+750.,860.));
        Paint.Shape(Paint.Layer,LDUIPaint::EShape::Circle,Spot,0.f,LDUIPaint::FFill::Solid(LDBroadcast::Orange.CopyWithNewOpacity(.07f)));
        Paint.Shape(Paint.Layer,LDUIPaint::EShape::Circle,LDUIPaint::Grow(Spot,-200.f),0.f,LDUIPaint::FFill::Solid(LDBroadcast::Orange.CopyWithNewOpacity(.06f)));
    }));
    // The line-up (RebuildRoster places every figure, its plate and the floor that fades their feet).
    LobbyStage=WidgetTree->ConstructWidget<UCanvasPanel>();
    Fill(LobbyStage);
    {
        // The top bar: LIVE, the title and the room line; on the right the room address (Host) and the links.
        auto* Top=WidgetTree->ConstructWidget<UHorizontalBox>();
        UTextBlock* Live=DesignText(TEXT("LIVE"),34.f,LDBroadcast::White,LDUIFonts::ERole::Figure);
        Top->AddChildToHorizontalBox(Painted(WidgetTree,Live,FMargin(18,6,18,4),[](const LDUIPaint::FContext& Paint)
        {LDBroadcastPaint::FillSlab(Paint,Paint.Layer,BoxOf(Paint),LDBroadcast::LiveRed);}))->SetVerticalAlignment(VAlign_Center);
        UHorizontalBoxSlot* TitleSlot=Top->AddChildToHorizontalBox(DesignText(FString(LDTerms::Winner)+TEXT(" · 混战"),52.f,LDBroadcast::White,LDUIFonts::ERole::Title));
        TitleSlot->SetVerticalAlignment(VAlign_Center);TitleSlot->SetPadding(FMargin(24,0,0,0));
        LobbyRoomLine=DesignText(FString(),22.f,LDBroadcast::Grey,LDUIFonts::ERole::Body);
        // The room line takes what the links leave and ends in "…" rather than pushing them off the screen.
        LobbyRoomLine->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);LobbyRoomLine->SetClipping(EWidgetClipping::ClipToBounds);
        UHorizontalBoxSlot* RoomSlot=Top->AddChildToHorizontalBox(LobbyRoomLine);RoomSlot->SetVerticalAlignment(VAlign_Center);RoomSlot->SetPadding(FMargin(24,6,24,0));
        RoomSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        const auto Link=[this,Top](ULDCommandButton* Button,const FLinearColor& Ink,float Gap)
        {
            LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
            FButtonStyle Style=Button->GetStyle();Style.NormalPadding=Style.PressedPadding=FMargin(4,8);Button->SetStyle(Style);
            if(auto* Caption=Cast<UTextBlock>(Button->GetContent())){Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,DesignPx(24.f)));Caption->SetColorAndOpacity(Ink);}
            UHorizontalBoxSlot* LinkSlot=Top->AddChildToHorizontalBox(Button);LinkSlot->SetVerticalAlignment(VAlign_Center);LinkSlot->SetPadding(FMargin(Gap,0,0,0));
        };
        // The room address with its copy action (Host only; RefreshLobby collapses it for a guest).
        RoomAddressRow=WidgetTree->ConstructWidget<UHorizontalBox>();
        RoomAddressLabel=DesignText(FString(),24.f,LDBroadcast::Grey,LDUIFonts::ERole::Figure);
        RoomAddressRow->AddChildToHorizontalBox(RoomAddressLabel)->SetVerticalAlignment(VAlign_Center);
        UHorizontalBoxSlot* AddressSlot=Top->AddChildToHorizontalBox(RoomAddressRow);AddressSlot->SetVerticalAlignment(VAlign_Center);
        CopyAddressButton=MakeButton(TEXT("复制"),TEXT("CopyRoomAddress"),[this](){CopyRoomAddress();},15);
        {
            LDWidgets::SetLook(CopyAddressButton,LDUIPaint::EButton::Ghost);
            FButtonStyle Style=CopyAddressButton->GetStyle();Style.NormalPadding=Style.PressedPadding=FMargin(4,8);CopyAddressButton->SetStyle(Style);
            if(UTextBlock* CopyCaption=Cast<UTextBlock>(CopyAddressButton->GetContent()))
            {CopyCaption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,DesignPx(24.f)));CopyCaption->SetColorAndOpacity(LDBroadcast::Orange);}
            RoomAddressRow->AddChildToHorizontalBox(CopyAddressButton)->SetPadding(FMargin(16,0,0,0));
        }
        // #198 §10: the own last build blueprint and the read-only import view, outside any match.
        Link(MakeButton(LDTerms::BuildBlueprint,TEXT("LobbyBuildBlueprint"),[this]()
        {
            if(auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer())){if(Owner->BuildBlueprints){Owner->BuildBlueprints->ToggleViewer();}}
        }),LDBroadcast::Grey,28.f);
        Link(MakeButton(TEXT("设置"),TEXT("LobbySettings"),[this](){ToggleMainPanel(ELDUIMainPanel::Settings);}),LDBroadcast::Grey,24.f);
        Link(MakeButton(TEXT("离开房间"),TEXT("LeaveRoom"),[this](){OpenConfirm(ELDRootConfirm::LeaveRoom);}),LDBroadcast::Grey,24.f);
        Fill(Top,FMargin(64.f,40.f,64.f,0.f),VAlign_Top);
    }
    {
        // The bottom bar: the rules (two lines), the Host's settings, the ready count and the one main action.
        auto* Bar=WidgetTree->ConstructWidget<UHorizontalBox>();
        // The rule lines (BuildLobbyRules): field lengths, the final, the win score and the day's draw, all from the content.
        LobbyRules=WidgetTree->ConstructWidget<UVerticalBox>();
        UHorizontalBoxSlot* RulesSlot=Bar->AddChildToHorizontalBox(LobbyRules);RulesSlot->SetVerticalAlignment(VAlign_Center);
        BuildLobbyRules();
        Bar->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        // AI opponents: the Host's − count + stepper; a guest reads the count.
        {
            auto* AIControl=WidgetTree->ConstructWidget<UHorizontalBox>();
            AIControl->AddChildToHorizontalBox(DesignText(TEXT("AI"),24.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong))->SetVerticalAlignment(VAlign_Center);
            const auto Step=[this](const TCHAR* Glyph,const TCHAR* Name,int32 Delta)
            {
                ULDCommandButton* Button=MakeButton(Glyph,Name,[this,Delta]()
                {
                    auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
                    const auto* State=GetWorld()->GetGameState<ALDGameState>();
                    if(Owner&&State){Owner->SetDemoAICount(uint8(FMath::Clamp(int32(State->DemoLobby.AICount)+Delta,0,int32(LDMatchLifecycle::MaxOpponents))));}
                },18);
                if(auto* Figure=Cast<UTextBlock>(Button->GetContent())){Figure->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Figure,DesignPx(30.f)));Figure->SetColorAndOpacity(LDBroadcast::White);}
                FButtonStyle Style=Button->GetStyle();Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
                LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
                TWeakObjectPtr<ULDCommandButton> Weak(Button);
                auto* Cell=WidgetTree->ConstructWidget<USizeBox>();Cell->SetWidthOverride(50.f);Cell->SetHeightOverride(50.f);
                auto* Face=WidgetTree->ConstructWidget<UOverlay>();
                UOverlaySlot* FaceLayer=Face->AddChildToOverlay(PaintLayer(WidgetTree,[Weak](const LDUIPaint::FContext& Paint)
                {
                    const ULDCommandButton* Live=Weak.Get();
                    const FBox2D Box=BoxOf(Paint);
                    LDBroadcastPaint::Block(Paint,Paint.Layer,Box,LDBroadcast::Raised);
                    if(Live&&Live->IsHovered()&&Live->GetIsEnabled()){LDBroadcastPaint::Frame(Paint,Paint.Layer+1,Box,LDBroadcast::White);}
                }));
                FaceLayer->SetHorizontalAlignment(HAlign_Fill);FaceLayer->SetVerticalAlignment(VAlign_Fill);
                UOverlaySlot* ButtonLayer=Face->AddChildToOverlay(Button);ButtonLayer->SetHorizontalAlignment(HAlign_Fill);ButtonLayer->SetVerticalAlignment(VAlign_Fill);
                Cell->SetContent(Face);
                return TPair<ULDCommandButton*,UWidget*>(Button,Cell);
            };
            const TPair<ULDCommandButton*,UWidget*> Fewer=Step(TEXT("−"),TEXT("AIFewer"),-1);
            const TPair<ULDCommandButton*,UWidget*> More=Step(TEXT("+"),TEXT("AIMore"),1);
            AIFewerButton=Fewer.Key;AIMoreButton=More.Key;
            AIControl->AddChildToHorizontalBox(Fewer.Value)->SetPadding(FMargin(14,0,0,0));
            AIFigure=DesignText(FString(),36.f,LDBroadcast::White,LDUIFonts::ERole::Figure);AIFigure->SetJustification(ETextJustify::Center);
            auto* FigureBox=WidgetTree->ConstructWidget<USizeBox>();FigureBox->SetMinDesiredWidth(60.f);FigureBox->SetContent(AIFigure);
            if(auto* FigureSlot=Cast<USizeBoxSlot>(AIFigure->Slot)){FigureSlot->SetHorizontalAlignment(HAlign_Center);FigureSlot->SetVerticalAlignment(VAlign_Center);}
            AIControl->AddChildToHorizontalBox(FigureBox)->SetVerticalAlignment(VAlign_Center);
            AIControl->AddChildToHorizontalBox(More.Value);
            UHorizontalBoxSlot* AISlot=Bar->AddChildToHorizontalBox(AIControl);AISlot->SetVerticalAlignment(VAlign_Center);AISlot->SetPadding(FMargin(36,0,0,0));
            AIRow=AIControl;
        }
        // 特效测试 (APP_SPEC 8): the Host's switch; on, the room enters the test field instead of a match.
        PracticeSwitch=MakeButton(FString(),TEXT("PracticeMode"),[this]()
        {
            auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
            const auto* State=GetWorld()->GetGameState<ALDGameState>();
            if(Owner&&State){Owner->SetPracticeMode(!State->DemoLobby.PracticeSelected);}
        },16);
        LDWidgets::SetLook(PracticeSwitch,LDUIPaint::EButton::Ghost);
        {
            FButtonStyle Style=PracticeSwitch->GetStyle();
            Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
            Style.NormalPadding=Style.PressedPadding=FMargin(0);PracticeSwitch->SetStyle(Style);
            if(UWidget* Unused=PracticeSwitch->GetContent()){Unused->RemoveFromParent();}
            auto* Switch=WidgetTree->ConstructWidget<UHorizontalBox>();
            Switch->AddChildToHorizontalBox(DesignText(TEXT("特效测试"),24.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong))->SetVerticalAlignment(VAlign_Center);
            PracticeState=DesignText(FString(),24.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong);
            Switch->AddChildToHorizontalBox(PracticeState)->SetPadding(FMargin(10,0,0,0));
            TWeakObjectPtr<ULDCommandButton> Weak(PracticeSwitch);
            auto* Track=WidgetTree->ConstructWidget<USizeBox>();Track->SetWidthOverride(64.f);Track->SetHeightOverride(34.f);
            Track->SetContent(PaintLayer(WidgetTree,[Weak](const LDUIPaint::FContext& Paint)
            {
                const ULDCommandButton* Button=Weak.Get();
                const bool bOn=Button&&Button->Tint.A>0.f;
                const bool bHot=Button&&Button->IsHovered()&&Button->GetIsEnabled();
                const FBox2D Box=BoxOf(Paint);
                LDBroadcastPaint::Block(Paint,Paint.Layer,Box,bOn?LDBroadcast::Orange:LDBroadcast::Raised);
                const float Knob=float(Box.GetSize().Y)-10.f;
                const FVector2D At=bOn?FVector2D(Box.Max.X-5.-Knob,Box.Min.Y+5.):FVector2D(Box.Min.X+5.,Box.Min.Y+5.);
                LDBroadcastPaint::Block(Paint,Paint.Layer+1,FBox2D(At,At+FVector2D(Knob,Knob)),bOn?LDBroadcast::Ink:LDBroadcast::Grey);
                if(bHot){LDBroadcastPaint::Frame(Paint,Paint.Layer+2,Box,LDBroadcast::White);}
            }));
            UHorizontalBoxSlot* TrackSlot=Switch->AddChildToHorizontalBox(Track);TrackSlot->SetVerticalAlignment(VAlign_Center);TrackSlot->SetPadding(FMargin(14,0,0,0));
            PracticeSwitch->SetContent(Switch);
        }
        UHorizontalBoxSlot* PracticeSlot=Bar->AddChildToHorizontalBox(PracticeSwitch);PracticeSlot->SetVerticalAlignment(VAlign_Center);PracticeSlot->SetPadding(FMargin(36,0,0,0));
        PracticeRow=PracticeSwitch;
        // The ready count and what still blocks the start.
        {
            auto* Meter=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* Count=WidgetTree->ConstructWidget<UHorizontalBox>();
            LobbyMeterFigure=DesignText(FString(),32.f,LDBroadcast::White,LDUIFonts::ERole::Figure);
            Count->AddChildToHorizontalBox(LobbyMeterFigure)->SetVerticalAlignment(VAlign_Bottom);
            LobbyMeterLabel=DesignText(FString(),22.f,LDBroadcast::White,LDUIFonts::ERole::Strong);
            UHorizontalBoxSlot* LabelSlot=Count->AddChildToHorizontalBox(LobbyMeterLabel);LabelSlot->SetVerticalAlignment(VAlign_Bottom);LabelSlot->SetPadding(FMargin(10,0,0,3));
            Meter->AddChildToVerticalBox(Count)->SetHorizontalAlignment(HAlign_Right);
            LobbyBlocker=DesignText(FString(),22.f,LDBroadcast::Orange,LDUIFonts::ERole::Strong);
            Meter->AddChildToVerticalBox(LobbyBlocker)->SetHorizontalAlignment(HAlign_Right);
            UHorizontalBoxSlot* MeterSlot=Bar->AddChildToHorizontalBox(Meter);MeterSlot->SetVerticalAlignment(VAlign_Center);MeterSlot->SetPadding(FMargin(40,0,0,0));
        }
        const auto Big=[this](ULDCommandButton* Button)
        {
            if(auto* Caption=Cast<UTextBlock>(Button->GetContent())){Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Title,DesignPx(42.f)));}
            auto* Size=WidgetTree->ConstructWidget<USizeBox>();Size->SetWidthOverride(340.f);Size->SetHeightOverride(90.f);Size->SetContent(Button);
            return Size;
        };
        ReadyButton=MakeButton(TEXT("准备"),TEXT("Ready"),[this](){Ready();});
        LDWidgets::SetLook(ReadyButton,LDUIPaint::EButton::Primary);
        UHorizontalBoxSlot* ReadySlot=Bar->AddChildToHorizontalBox(Big(ReadyButton));ReadySlot->SetVerticalAlignment(VAlign_Center);ReadySlot->SetPadding(FMargin(32,0,0,0));
        StartMatchButton=MakeButton(TEXT("开始对局"),TEXT("StartMatch"),[this](){StartMatch();});
        UHorizontalBoxSlot* StartSlot=Bar->AddChildToHorizontalBox(Big(StartMatchButton));StartSlot->SetVerticalAlignment(VAlign_Center);StartSlot->SetPadding(FMargin(32,0,0,0));
        Fill(Bar,FMargin(64.f,0.f,64.f,34.f),VAlign_Bottom);
        // The last intent's answer (or the copied address) under the room's links, clear of the line-up's plates.
        LobbyFeedback=DesignText(FString(),20.f,LDBroadcast::White,LDUIFonts::ERole::Body);LobbyFeedback->SetJustification(ETextJustify::Right);
        UOverlaySlot* FeedbackSlot=Stage->AddChildToOverlay(LobbyFeedback);FeedbackSlot->SetHorizontalAlignment(HAlign_Right);FeedbackSlot->SetVerticalAlignment(VAlign_Top);
        FeedbackSlot->SetPadding(FMargin(64.f,108.f,64.f,0.f));
        // A fresh page starts from what the controller already said (e.g. in the match), so only new answers show here.
        if(const auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer()))
        {SeenLobbyIntentSerial=Owner->FeedbackSerial();SeenLobbyIntent=Owner->IntentFeedback;}
    }
    BuildBumper(Canvas);

    // The in-match menu (on air, UI-01 mock B3): one ink card at the top centre under an orange rule, the match running on
    // around it with the world lightly shaded and the HUD's play corners above that shade. The head row is LIVE with whether
    // the match pauses, then 继续 (the white primary), 设置, 规则速查 and 离开房间 (APP_SPEC 7); the rule reference opens
    // under it in the same card.
    {
        auto* Dim=WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(),TEXT("MenuDim"));
        Dim->SetBrushColor(FLinearColor(0.f,0.f,0.f,.35f));
        UCanvasPanelSlot* DimSlot=Canvas.AddChildToCanvas(Dim);
        DimSlot->SetAnchors(FAnchors(0,0,1,1));DimSlot->SetOffsets(FMargin(0));DimSlot->SetZOrder(3);
        Dim->SetVisibility(ESlateVisibility::Collapsed);
        MenuDim=Dim;
        MenuPage=WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),TEXT("MenuPage"));
        MenuPage->SetWidthOverride(880.f);
        UCanvasPanelSlot* PageSlot=Canvas.AddChildToCanvas(MenuPage);
        PageSlot->SetAnchors(FAnchors(.5f,0));PageSlot->SetAlignment(FVector2D(.5f,0));PageSlot->SetAutoSize(true);
        PageSlot->SetPosition(FVector2D(0,120));PageSlot->SetZOrder(5);
        MenuPage->SetVisibility(ESlateVisibility::Collapsed);
        auto* Column=WidgetTree->ConstructWidget<UVerticalBox>();
        MenuPage->SetContent(Painted(WidgetTree,Column,FMargin(34,31,34,30),[](const LDUIPaint::FContext& Paint)
        {
            const FBox2D Box=BoxOf(Paint);
            LDBroadcastPaint::Block(Paint,Paint.Layer,Box,FLinearColor(FColor(0x0C,0x0E,0x12)).CopyWithNewOpacity(.96f));
            LDBroadcastPaint::Block(Paint,Paint.Layer+1,FBox2D(Box.Min,FVector2D(Box.Max.X,Box.Min.Y+5.)),LDBroadcast::Orange);
        }));
        auto* Head=WidgetTree->ConstructWidget<UHorizontalBox>();
        UTextBlock* Live=LDWidgets::Text(WidgetTree,TEXT("LIVE"),Scaled(18),NAME_None,LDUIFonts::ERole::Figure);Live->SetColorAndOpacity(LDBroadcast::White);
        Head->AddChildToHorizontalBox(Painted(WidgetTree,Live,FMargin(14,3,14,3),[](const LDUIPaint::FContext& Paint)
        {LDBroadcastPaint::FillSlab(Paint,Paint.Layer,BoxOf(Paint),LDBroadcast::LiveRed);}))->SetVerticalAlignment(VAlign_Center);
        // Whether the match runs on under the menu: a solo room pauses (APP_SPEC 8), any other room does not.
        MenuPause=Label(TEXT("对局不会暂停"),17,LDBroadcast::White);MenuPause->SetAutoWrapText(false);
        UHorizontalBoxSlot* PauseSlot=Head->AddChildToHorizontalBox(MenuPause);PauseSlot->SetVerticalAlignment(VAlign_Center);
        PauseSlot->SetPadding(FMargin(14,0,0,0));PauseSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        // The card's buttons are leaning blocks in one row: 继续 white with an ink arrow, the others the panel block (raised
        // under the pointer or focus); 规则速查 takes an orange rim over an orange-tinted block while the rules show.
        const auto CardButton=[this,Head](ULDCommandButton* Button,bool bPrimary,bool bRules)
        {
            LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
            auto* Text=CastChecked<UTextBlock>(Button->GetContent());
            Text->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,Scaled(bPrimary?18:17)));Text->SetAutoWrapText(false);
            Text->SetColorAndOpacity(bPrimary?FSlateColor(LDBroadcast::Ink):FSlateColor(LDBroadcast::White));
            FButtonStyle Style=Button->GetStyle();
            Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
            Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
            Text->RemoveFromParent();
            TWeakObjectPtr<ULDCommandButton> Weak(Button);
            Button->SetContent(Painted(WidgetTree,Text,FMargin(bPrimary?26:20,9,bPrimary?50:20,9),[this,Weak,bPrimary,bRules](const LDUIPaint::FContext& Paint)
            {
                const bool bDown=Weak.IsValid()&&Weak->IsPressed()&&Weak->GetIsEnabled();
                const bool bHot=Weak.IsValid()&&(Weak->IsHovered()||Weak->HasKeyboardFocus());
                const FBox2D Box=BoxOf(Paint).ShiftBy(bDown?FVector2D(2.,2.):FVector2D::ZeroVector);
                if(bPrimary)
                {
                    LDBroadcastPaint::FillSlab(Paint,Paint.Layer,Box,bDown||bHot?LDBroadcast::Grey:LDBroadcast::White);
                    const FVector2D C(Box.Max.X-30.,Box.GetCenter().Y);
                    Paint.Polygon(Paint.Layer+1,{C+FVector2D(-7.,-10.),C+FVector2D(9.,0.),C+FVector2D(-7.,10.)},LDUIPaint::FFill::Solid(LDBroadcast::Ink));
                    return;
                }
                if(bRules&&RulesPanel&&RulesPanel->IsVisible())
                {
                    LDBroadcastPaint::FillSlab(Paint,Paint.Layer,Box,LDBroadcast::Orange);
                    LDBroadcastPaint::FillSlab(Paint,Paint.Layer+1,FBox2D(Box.Min+FVector2D(3.,2.),Box.Max-FVector2D(3.,2.)),FLinearColor(FColor(0x49,0x25,0x14)));
                    return;
                }
                LDBroadcastPaint::FillSlab(Paint,Paint.Layer,Box,bDown?LDBroadcast::Ink:bHot?LDBroadcast::Raised:LDBroadcast::Panel);
            }));
            UHorizontalBoxSlot* ButtonSlot=Head->AddChildToHorizontalBox(Button);
            ButtonSlot->SetVerticalAlignment(VAlign_Center);ButtonSlot->SetPadding(FMargin(10,0,0,0));
        };
        CardButton(MakeButton(TEXT("继续"),TEXT("Resume"),[this](){Resume();}),true,false);
        CardButton(MakeButton(TEXT("设置"),TEXT("MatchSettings"),[this](){ToggleMainPanel(ELDUIMainPanel::Settings);}),false,false);
        CardButton(MakeButton(TEXT("规则速查"),TEXT("MatchRules"),[this](){ToggleRules();}),false,true);
        CardButton(MakeButton(TEXT("离开房间"),TEXT("LeaveMatch"),[this](){OpenConfirm(ELDRootConfirm::LeaveRoom);}),false,false);
        Column->AddChildToVerticalBox(Head);
        MenuFeedback=Label(FString(),16,LDBroadcast::Grey);
        Column->AddChildToVerticalBox(MenuFeedback)->SetPadding(FMargin(0,14,0,0));
        // The rule reference: the card's lower part, its tabs as on-air blocks (the open one orange) and the page's lines,
        // read from the content.
        RulesPanel=WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),TEXT("RulesPanel"));
        RulesPanel->SetVisibility(ESlateVisibility::Collapsed);
        Column->AddChildToVerticalBox(RulesPanel)->SetPadding(FMargin(0,24,0,0));
        auto* Body=WidgetTree->ConstructWidget<UVerticalBox>();
        RulesPanel->SetContent(Body);
        auto* Tabs=WidgetTree->ConstructWidget<UHorizontalBox>();
        for(int32 Tab=0;Tab<int32(LDHUD::ERulesTab::Count);++Tab)
        {
            ULDCommandButton* Button=MakeButton(LDHUD::RulesTabName(LDHUD::ERulesTab(Tab)),FName(*FString::Printf(TEXT("RulesTab%d"),Tab)),[this,Tab](){ShowRulesTab(Tab);},16);
            UTextBlock* Caption=Cast<UTextBlock>(Button->GetContent());
            FButtonStyle Style=Button->GetStyle();
            Style.Normal=FSlateColorBrush(FLinearColor::Transparent);Style.Hovered=Style.Normal;Style.Pressed=Style.Normal;Style.Disabled=Style.Normal;
            Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
            if(Caption)
            {
                Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,Scaled(16)));
                Caption->RemoveFromParent();
                TWeakObjectPtr<ULDCommandButton> Weak(Button);
                RulesTabCaptions.Add(Caption);
                Button->SetContent(Painted(WidgetTree,Caption,FMargin(16,5,16,5),[this,Weak,Tab](const LDUIPaint::FContext& Paint)
                {
                    const FBox2D Box(FVector2D::ZeroVector,FVector2D(Paint.Geometry.GetLocalSize()));
                    const bool bOpen=RulesTab==Tab,bHot=Weak.IsValid()&&Weak->IsHovered();
                    LDBroadcastPaint::FillSlab(Paint,Paint.Layer,Box,bOpen?LDBroadcast::Orange:bHot?LDBroadcast::Raised:LDBroadcast::Panel);
                }));
            }
            Tabs->AddChildToHorizontalBox(Button)->SetPadding(FMargin(0,0,8,0));
        }
        Body->AddChildToVerticalBox(Tabs)->SetPadding(FMargin(0,0,0,16));
        RulesRows=WidgetTree->ConstructWidget<UVerticalBox>();
        Body->AddChildToVerticalBox(RulesRows);
    }
}

void ULDUIRoot::BuildConfirm(UCanvasPanel& Canvas,bool bFrontend)
{
    auto* Dialog=WidgetTree->ConstructWidget<UVerticalBox>();
    ConfirmText=Label(FString(),20,LDBroadcast::White);ConfirmText->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,Scaled(20)));
    Dialog->AddChildToVerticalBox(ConfirmText)->SetPadding(FMargin(0,0,0,16));
    auto AddChoice=[this,Dialog](ELDRootConfirm Kind,const TCHAR* Accept,FName AcceptName,TFunction<void()> Action,FName CancelName)
    {
        auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();
        // Every answer here ends something (the game, the room), so it never takes the orange "recommended" slab: both stay
        // the plain face and 取消 keeps the default focus.
        ULDCommandButton* AcceptButton=MakeButton(Accept,AcceptName,MoveTemp(Action));
        Line->AddChildToHorizontalBox(AcceptButton)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        ULDCommandButton* Cancel=MakeButton(TEXT("取消"),CancelName,[this](){CloseConfirm();});
        UHorizontalBoxSlot* CancelSlot=Line->AddChildToHorizontalBox(Cancel);
        CancelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        CancelSlot->SetPadding(FMargin(12,0,0,0));
        Dialog->AddChildToVerticalBox(Line);
        ConfirmRows[int32(Kind)]=Line;
        ConfirmCancels[int32(Kind)]=Cancel;
    };
    if(bFrontend)
    {
        AddChoice(ELDRootConfirm::Exit,TEXT("退出"),TEXT("ConfirmExit"),[this](){Exit();},TEXT("CancelExit"));
        // Why the room ended or the connection dropped: one 知道了 that closes it (also its Back target).
        ULDCommandButton* Seen=MakeButton(TEXT("知道了"),TEXT("NoticeSeen"),[this](){CloseConfirm();});
        LDWidgets::SetLook(Seen,LDUIPaint::EButton::Primary);
        auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();
        Line->AddChildToHorizontalBox(Seen)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        Dialog->AddChildToVerticalBox(Line);
        ConfirmRows[int32(ELDRootConfirm::Notice)]=Line;
        ConfirmCancels[int32(ELDRootConfirm::Notice)]=Seen;
    }
    else
    {
        AddChoice(ELDRootConfirm::LeaveRoom,TEXT("确认离开"),TEXT("ConfirmLeave"),[this](){LeaveRoom();},TEXT("CancelLeave"));
    }
    auto* DialogWidth=WidgetTree->ConstructWidget<USizeBox>();
    DialogWidth->SetWidthOverride(560);
    // On air: the ink panel under its white rule with the orange heading tab (LDUIPaint::Panel).
    DialogWidth->SetContent(Painted(WidgetTree,Dialog,FMargin(32,30,32,26),[](const LDUIPaint::FContext& Paint)
    {Paint.Panel(Paint.Layer,FBox2D(FVector2D::ZeroVector,FVector2D(Paint.Geometry.GetLocalSize())));}));
    // Full-viewport modal: it disables the page beneath it and PointerOverUI reports every world click as UI.
    ConfirmLayer=WidgetTree->ConstructWidget<UBorder>();
    ConfirmLayer->SetBrushColor(LDBroadcast::Ink.CopyWithNewOpacity(.78f));
    ConfirmLayer->SetHorizontalAlignment(HAlign_Center);
    ConfirmLayer->SetVerticalAlignment(VAlign_Center);
    ConfirmLayer->SetContent(DialogWidth);
    UCanvasPanelSlot* LayerSlot=Canvas.AddChildToCanvas(ConfirmLayer);
    LayerSlot->SetAnchors(FAnchors(0,0,1,1));
    LayerSlot->SetOffsets(FMargin(0));
    LayerSlot->SetZOrder(10);
    ConfirmLayer->SetVisibility(ESlateVisibility::Collapsed);
}

// A menu row (on air): the primary row is the white slab with the orange arrow; the others are plain rows with an orange
// tick that take the raised slab under the pointer. Used by the main menu and the in-match menu.
ULDCommandButton* ULDUIRoot::StyleRow(ULDCommandButton* Button,bool bPrimary)
{
    const auto Whole=[](const LDUIPaint::FContext& Paint){return FBox2D(FVector2D::ZeroVector,FVector2D(Paint.Geometry.GetLocalSize()));};
    // The ghost look paints no face of its own: the row's slab below is the whole surface.
    LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
    auto* Text=CastChecked<UTextBlock>(Button->GetContent());
    Text->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,Scaled(bPrimary?30:26)));Text->SetJustification(ETextJustify::Left);
    FButtonStyle Style=Button->GetStyle();
    Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
    Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
    TWeakObjectPtr<ULDCommandButton> Weak(Button);
    auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();
    Text->RemoveFromParent();
    UHorizontalBoxSlot* TextSlot=Line->AddChildToHorizontalBox(Text);TextSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));TextSlot->SetVerticalAlignment(VAlign_Center);
    auto* Surface=Painted(WidgetTree,Line,FMargin(bPrimary?28:24,6,24,6),[Weak,bPrimary,Whole](const LDUIPaint::FContext& Paint)
    {
        const bool bLit=bPrimary||(Weak.IsValid()&&Weak->IsHovered());
        // A pressed row gives way two units down and right and darkens (the white slab to grey, a plain row to ink with
        // its orange tab grown into a rule around it).
        const bool bDown=Weak.IsValid()&&Weak->IsPressed()&&Weak->GetIsEnabled();
        const FVector2D Push=bDown?FVector2D(2.,2.):FVector2D::ZeroVector;
        if(bPrimary)
        {
            // The primary row: a white slab with the orange arrow at its right end.
            const FBox2D Box=Whole(Paint).ShiftBy(Push);
            LDBroadcastPaint::FillSlab(Paint,Paint.Layer,Box,bDown?LDBroadcast::Grey:LDBroadcast::White);
            const FVector2D C(Box.Max.X-40.,Box.GetCenter().Y);
            Paint.Polygon(Paint.Layer+1,{C+FVector2D(-6.,-9.),C+FVector2D(8.,0.),C+FVector2D(-6.,9.)},LDUIPaint::FFill::Solid(LDBroadcast::Orange));
            return;
        }
        if(bDown)
        {
            const FBox2D Box=Whole(Paint).ShiftBy(Push);
            LDBroadcastPaint::FillSlab(Paint,Paint.Layer,Box,LDBroadcast::Orange);
            LDBroadcastPaint::FillSlab(Paint,Paint.Layer+1,FBox2D(Box.Min+FVector2D(4.,2.),Box.Max-FVector2D(4.,2.)),LDBroadcast::Ink);
            return;
        }
        if(bLit){LDBroadcastPaint::FillSlab(Paint,Paint.Layer,Whole(Paint),LDBroadcast::Raised);}
        LDBroadcastPaint::Block(Paint,Paint.Layer+1,FBox2D(FVector2D(0.,10.),FVector2D(4.,Paint.Geometry.GetLocalSize().Y-10.)),LDBroadcast::Orange);
    });
    auto* Box=WidgetTree->ConstructWidget<USizeBox>();Box->SetWidthOverride(420.f);Box->SetMinDesiredHeight(bPrimary?66.f:54.f);Box->SetContent(Surface);
    Button->SetContent(Box);
    // The caption is ink on the white slab and white on the plain rows; only the primary row carries the arrow.
    Text->SetColorAndOpacity(bPrimary?FSlateColor(LDBroadcast::Ink):FSlateColor(LDBroadcast::White));
    return Button;
}

// A page title (on air): white heavy with the short orange tab before it.
UWidget* ULDUIRoot::PageTitle(const FString& Text)
{
    auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>();
    auto* Tab=WidgetTree->ConstructWidget<USizeBox>();Tab->SetWidthOverride(8.f);Tab->SetHeightOverride(34.f);
    Tab->SetContent(PaintLayer(WidgetTree,[](const LDUIPaint::FContext& Paint)
    {LDBroadcastPaint::Block(Paint,Paint.Layer,FBox2D(FVector2D::ZeroVector,FVector2D(Paint.Geometry.GetLocalSize())),LDBroadcast::Orange);}));
    Row->AddChildToHorizontalBox(Tab)->SetVerticalAlignment(VAlign_Center);
    UTextBlock* Title=LDWidgets::Text(WidgetTree,Text,Scaled(30),NAME_None,LDUIFonts::ERole::Title);
    Title->SetColorAndOpacity(LDBroadcast::White);Title->SetAutoWrapText(false);
    UHorizontalBoxSlot* TitleSlot=Row->AddChildToHorizontalBox(Title);TitleSlot->SetPadding(FMargin(14,0,0,0));TitleSlot->SetVerticalAlignment(VAlign_Center);
    return Row;
}

int32 ULDUIRoot::Scaled(int32 Size) const{return FMath::Max(1,FMath::RoundToInt(Size*AppliedTextScale));}

int32 ULDUIRoot::DesignPx(float Size) const{return FMath::Max(1,FMath::RoundToInt(LDBroadcastPaint::PointsOf(Size)*AppliedTextScale));}

UTextBlock* ULDUIRoot::DesignText(const FString& Value,float Size,const FLinearColor& Ink,LDUIFonts::ERole Role)
{
    UTextBlock* Line=LDWidgets::Text(WidgetTree,Value,DesignPx(Size),NAME_None,Role);
    Line->SetColorAndOpacity(Ink);Line->SetAutoWrapText(false);
    return Line;
}

LDTerms::FHowToKeys ULDUIRoot::HowToKeys() const
{
    // The keys as this computer has bound them; before the settings load, the registered defaults.
    const auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
    const ULDControlSettings* Bound=Owner?Owner->Controls.Get():nullptr;
    const auto KeyOf=[Bound](const TCHAR* Action)
    {
        if(Bound){return Bound->Label(Action);}
        const FLDControlBinding* Default=ULDControlSettings::Definitions().FindByPredicate([Action](const FLDControlBinding& Binding){return Binding.Action==Action;});
        return Default?Default->Key.GetDisplayName().ToString():FString(Action);
    };
    LDTerms::FHowToKeys Keys;
    Keys.Move=KeyOf(TEXT("Navigate"));Keys.Q=KeyOf(TEXT("Skill1"));Keys.W=KeyOf(TEXT("Skill2"));Keys.E=KeyOf(TEXT("SkillE"));
    Keys.Build=KeyOf(TEXT("Workshop"));Keys.Stats=KeyOf(TEXT("Details"));
    return Keys;
}

void ULDUIRoot::RefreshMenuStates()
{
    // Local data only: the chain kinds this computer has found and the blueprint files it keeps.
    if(CodexState)
    {
        const int32 Found=LDChainCodex::Load().Num();
        SetLine(CodexState,Found>0?FString::Printf(TEXT("已发现 %d 种"),Found):FString());
    }
    if(BlueprintState)
    {
        TArray<FString> Files;
        LDBuildBlueprintStore::ListViewable(LDBuildBlueprintStore::UserDirectory(),Files);
        SetLine(BlueprintState,Files.Num()>0?FString::Printf(TEXT("存了 %d 份"),Files.Num()):FString());
    }
}

UTextBlock* ULDUIRoot::Label(const FString& Value,int32 Size,const FLinearColor& Color)
{
    UTextBlock* Text=LDWidgets::Text(WidgetTree,Value,Scaled(Size));
    Text->SetColorAndOpacity(FSlateColor(Color));
    return Text;
}

ULDCommandButton* ULDUIRoot::MakeButton(const FString& Text,FName Name,TFunction<void()> Action,int32 Size)
{
    ULDCommandButton* Button=LDWidgets::Button(WidgetTree,Text,MoveTemp(Action),false,Name);
    auto* Caption=CastChecked<UTextBlock>(Button->GetContent());
    Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Body,Scaled(Size)));
    Caption->SetJustification(ETextJustify::Center);
    CastChecked<UButtonSlot>(Caption->Slot)->SetHorizontalAlignment(HAlign_Fill);
    // 12 px vertical padding keeps every root button at least 44 px tall (VISION_AND_UI readability).
    FButtonStyle Style=Button->GetStyle();
    Style.NormalPadding=Style.PressedPadding=FMargin(16,12);
    Button->SetStyle(Style);
    return Button;
}

UEditableTextBox* ULDUIRoot::MakeTextBox(const FString& Hint,FName Name)
{
    auto* Box=WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(),Name);
    Box->SetHintText(FText::FromString(Hint));
    FEditableTextBoxStyle Style=Box->GetWidgetStyle();
    Style.TextStyle.SetFont(LDUIFonts::Font(LDUIFonts::ERole::Body,Scaled(18)));
    Style.Padding=FMargin(14,10);
    // On air: a square raised field under a white hairline; the focused field takes the 2 px orange rule (typing now).
    Style.BackgroundImageNormal=FSlateRoundedBoxBrush(LDBroadcast::Raised,0.f,LDBroadcast::White.CopyWithNewOpacity(.35f),1.f);
    Style.BackgroundImageHovered=FSlateRoundedBoxBrush(LDBroadcast::Raised,0.f,LDBroadcast::White,1.f);
    Style.BackgroundImageFocused=FSlateRoundedBoxBrush(LDBroadcast::Ink,0.f,LDBroadcast::Orange,LDBroadcast::RuleWidth);
    Style.BackgroundImageReadOnly=FSlateRoundedBoxBrush(LDBroadcast::Panel,0.f,LDBroadcast::Mute,1.f);
    Style.BackgroundColor=FSlateColor(FLinearColor::White);
    Style.ForegroundColor=FSlateColor(LDBroadcast::White);
    Style.FocusedForegroundColor=FSlateColor(LDBroadcast::White);
    Style.ReadOnlyForegroundColor=FSlateColor(LDBroadcast::Grey);
    Box->SetWidgetStyle(Style);
    Box->SetForegroundColor(LDBroadcast::White);
    // Enter ends editing but keeps keyboard focus inside the root, so Esc and Tab keep reaching it.
    Box->SetClearKeyboardFocusOnCommit(false);
    Box->OnTextCommitted.AddDynamic(this,&ULDUIRoot::TextCommitted);
    return Box;
}

UWidget* ULDUIRoot::AddBackground(UCanvasPanel& Canvas,const TCHAR* AssetPath)
{
    UTexture2D* Texture=LoadObject<UTexture2D>(nullptr,AssetPath);
    if(!Texture)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_UI_BACKGROUND_MISSING %s is not imported; run ImportDemoArt.ps1 -Mode ImportUI."),AssetPath);
        return nullptr;
    }
    auto* Picture=WidgetTree->ConstructWidget<UImage>();
    Picture->SetBrushFromTexture(Texture,true);
    // Scale to fill: the picture covers any aspect ratio, cropping the overflow around its centre instead of stretching.
    auto* Fill=WidgetTree->ConstructWidget<UScaleBox>();
    Fill->SetStretch(EStretch::ScaleToFill);
    Fill->SetContent(Picture);
    Fill->SetVisibility(ESlateVisibility::HitTestInvisible);
    UCanvasPanelSlot* FillSlot=Canvas.AddChildToCanvas(Fill);
    FillSlot->SetAnchors(FAnchors(0,0,1,1));
    FillSlot->SetOffsets(FMargin(0));
    // Under the overhead labels and feedback (-1) and every page.
    FillSlot->SetZOrder(-2);
    return Fill;
}

USizeBox* ULDUIRoot::MakePage(UCanvasPanel& Canvas,float Width,UVerticalBox*& Content)
{
    Content=WidgetTree->ConstructWidget<UVerticalBox>();
    auto* Scroll=WidgetTree->ConstructWidget<UScrollBox>();
    Scroll->SetScrollWhenFocusChanges(EScrollWhenFocusChanges::InstantScroll);
    Scroll->AddChild(Content);
    auto* Page=WidgetTree->ConstructWidget<USizeBox>();
    Page->SetWidthOverride(Width);
    Page->SetContent(LDWidgets::Panel(WidgetTree,Scroll,FMargin(28,24)));
    // Auto height, capped to the viewport in NativeTick: long content scrolls instead of clipping at 1280x720.
    UCanvasPanelSlot* PageSlot=Canvas.AddChildToCanvas(Page);
    PageSlot->SetAnchors(FAnchors(.5f,.5f));
    PageSlot->SetAlignment(FVector2D(.5f,.5f));
    PageSlot->SetAutoSize(true);
    Pages.Add(Page);
    return Page;
}

void ULDUIRoot::ApplyTextScale(float Scale)
{
    if(Scale<=0||FMath::IsNearlyEqual(Scale,AppliedTextScale)){return;}
    const float Ratio=Scale/AppliedTextScale;
    WidgetTree->ForEachWidget([Ratio](UWidget* Widget)
    {
        if(auto* Text=Cast<UTextBlock>(Widget))
        {
            if(Text->GetFName().ToString().StartsWith(TEXT("TitleLogo"))){return;}
            FSlateFontInfo Font=Text->GetFont();
            Font.Size=FMath::RoundToFloat(Font.Size*Ratio);
            Text->SetFont(Font);
        }
        // Text boxes keep the size they were built with (MakeTextBox scales it then): restyling a live SEditableTextBox here
        // crashed Slate the next time the start page showed it.
    });
    AppliedTextScale=Scale;
}

ULDStartPageDraft* ULDUIRoot::StartDraft() const
{
    const UGameInstance* Instance=GetGameInstance();
    return Instance?Instance->GetSubsystem<ULDStartPageDraft>():nullptr;
}

FString ULDUIRoot::LocalSettingsProblem(const ALDPlayerController& PC) const
{
    const auto* Instance=GetGameInstance<ULDGameInstance>();
    if(!Instance){return FString();}
    const FLDDisplaySettingsResult& Display=Instance->GetDisplaySettingsResult();
    if(Display.Status==ELDDisplaySettingsStatus::PersistenceFailed
        ||Display.Status==ELDDisplaySettingsStatus::ApplyFailed)
    {return TEXT("显示设置：")+Display.Message;}
    if(!PC.Controls||PC.Controls->NeedsRecovery()){return TEXT("本地设置：")+Instance->GetLocalSettingsMessage();}
    return FString();
}

void ULDUIRoot::NativeTick(const FGeometry& Geometry,float Delta)
{
    Super::NativeTick(Geometry,Delta);
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!ConfirmLayer){return;}
    ApplyTextScale(PC->Controls?PC->Controls->TextScale:1.f);
    const float Height=FMath::Max(240.f,float(Geometry.GetLocalSize().Y)-48.f);
    if(!FMath::IsNearlyEqual(Height,AppliedPageHeight))
    {
        AppliedPageHeight=Height;
        for(USizeBox* Page:Pages){Page->SetMaxDesiredHeight(Height);}
    }
    if(PC->IsFrontend()){TickFrontend(*PC);}else{TickWorld(*PC);}
}

void ULDUIRoot::TickFrontend(ALDPlayerController& PC)
{
    // The title picture pushes in slowly and back, the low fog drifts and the logo's neon buzzes now and then (interface
    // motion only; nothing renders behind it).
    const double Age=FPlatformTime::Seconds()-FrontendShownAt;
    if(FrontendBackground){LDTween::SetScale(FrontendBackground,1.f+.04f*LDTween::PingPong(Age,40.));}
    if(FrontendFog){LDTween::SetTranslation(FrontendFog,FVector2D(40.*FMath::Sin(2.*PI*Age/26.),0.));}
    const double Buzz=FMath::Fmod(Age,7.3);
    const float Neon=Buzz>6.9&&Buzz<6.98?.35f:Buzz>7.06&&Buzz<7.13?.6f:1.f;
    for(UWidget* Glow:FrontendNeon){if(Glow->GetRenderOpacity()!=Neon){Glow->SetRenderOpacity(Neon);}}
    // Settings is the frontend's main panel: the page yields to it and comes back unchanged when it closes.
    const bool bSettings=PanelOpen(PC.ControlsUI.Get());
    if(bSettings&&!bFrontendHidden){DismissMenu();}
    else if(!bSettings&&bFrontendHidden){RestoreFrontendPage(PC);}
    ULDStartPageDraft* Draft=StartDraft();
    const auto* Instance=GetGameInstance<ULDGameInstance>();
    if(Draft&&Instance)
    {
        if(!Instance->ConnectionMessage.Equals(Draft->SeenConnection,ESearchCase::CaseSensitive))
        {
            Draft->SeenConnection=Instance->ConnectionMessage;
            if(!Draft->SeenConnection.IsEmpty())
            {
                // The session domain's text is shown as-is; only the context of the local attempt is added.
                const TCHAR* Prefix=Draft->Attempt==ELDFrontendAttempt::Join?TEXT("连接失败：")
                    :Draft->Attempt==ELDFrontendAttempt::Host?TEXT("无法创建房间："):TEXT("已返回主菜单：");
                Draft->Notice=Prefix+Draft->SeenConnection;
                // A room that ended or a connection that dropped outside an attempt of this page opens as its own notice
                // dialog; the line under the page and its 详情 stay for after it closes.
                if(Draft->Attempt==ELDFrontendAttempt::None)
                {
                    FString Unused;
                    SplitNotice(Draft->Notice,ConfirmNotice,Unused);
                    OpenConfirm(ELDRootConfirm::Notice);
                }
                Draft->NoticeFor=Draft->Attempt;
                Draft->Attempt=ELDFrontendAttempt::None;
                Draft->Endpoint.Reset();
            }
        }
        else if(Draft->Attempt!=ELDFrontendAttempt::None&&!TravelInFlight())
        {
            Draft->Notice=Draft->Attempt==ELDFrontendAttempt::Join?TEXT("连接已结束，没收到原因。核对房主地址。")
                :TEXT("房间没开起来，也没收到原因。反复失败就重启游戏。");
            Draft->NoticeFor=Draft->Attempt;
            Draft->Attempt=ELDFrontendAttempt::None;
            Draft->Endpoint.Reset();
        }
        if(Draft->Attempt!=AppliedAttempt){UpdateStartControls();}
    }
    // A host or join notice stays on its own card, under the typed values; others show under the page. The sentence shows;
    // its codes wait behind 详情.
    FString Notice,Detail;
    SplitNotice(Draft?Draft->Notice:FString(),Notice,Detail);
    const ELDFrontendAttempt NoticeCard=Draft&&bStartPage?Draft->NoticeFor:ELDFrontendAttempt::None;
    SetLine(Feedback,NoticeCard==ELDFrontendAttempt::None?Notice:FString());
    SetLine(HostFeedback,NoticeCard==ELDFrontendAttempt::Host?Notice:FString());
    SetLine(JoinFeedback,NoticeCard==ELDFrontendAttempt::Join?Notice:FString());
    if(NoticeDetailButton&&NoticeDetail)
    {
        if(Detail.IsEmpty()){bNoticeDetailOpen=false;}
        const ESlateVisibility DetailSwitch=Detail.IsEmpty()?ESlateVisibility::Collapsed:ESlateVisibility::Visible;
        if(NoticeDetailButton->GetVisibility()!=DetailSwitch){NoticeDetailButton->SetVisibility(DetailSwitch);}
        SetLine(NoticeDetail,bNoticeDetailOpen?Detail:FString());
    }
    // A hovered or focused plain menu row is the white block: its words turn ink.
    for(int32 Index=0;Index<MenuRowButtons.Num();++Index)
    {
        UTextBlock* Caption=MenuRowCaptions.IsValidIndex(Index)?MenuRowCaptions[Index].Get():nullptr;
        const ULDCommandButton* Button=MenuRowButtons[Index].Get();
        if(!Caption||!Button){continue;}
        const bool bLit=Button->IsHovered()||Button->HasKeyboardFocus();
        const FSlateColor Words(bLit?LDBroadcast::Ink:LDBroadcast::White);
        if(Caption->GetColorAndOpacity()!=Words){Caption->SetColorAndOpacity(Words);}
        if(UTextBlock* State=MenuRowStates.IsValidIndex(Index)?MenuRowStates[Index].Get():nullptr)
        {
            const FSlateColor StateInk(bLit?FLinearColor(FColor(0x4A,0x4D,0x53)):LDBroadcast::Grey);
            if(State->GetColorAndOpacity()!=StateInk){State->SetColorAndOpacity(StateInk);}
        }
    }
    if(NameCornerText)
    {
        const FString Name=PC.Controls&&!PC.Controls->PlayerName.IsEmpty()?PC.Controls->PlayerName:FString(TEXT("还没起名"));
        if(!NameCornerText->GetText().ToString().Equals(Name,ESearchCase::CaseSensitive)){NameCornerText->SetText(FText::FromString(Name));}
    }
    const FSlateColor CardInk(Draft&&Draft->Attempt!=ELDFrontendAttempt::None?LDBroadcast::Grey:FLinearColor(.9f,.94f,.96f));
    for(UTextBlock* CardLine:{HostFeedback.Get(),JoinFeedback.Get()}){if(CardLine->GetColorAndOpacity()!=CardInk){CardLine->SetColorAndOpacity(CardInk);}}
    SetLine(SettingsStatus,LocalSettingsProblem(PC));
}

void ULDUIRoot::TickWorld(ALDPlayerController& PC)
{
    const ALDGameState* Public=GetWorld()->GetGameState<ALDGameState>();
    const FLDPublicMatchView* Match=CurrentMatch(Public);
    const bool bLobbyNow=Match&&Match->Phase==ELDMatchPhase::Lobby;
    const bool bResultsNow=Match&&Match->Phase==ELDMatchPhase::Results;
    const bool bPlaying=Match&&(Match->Phase==ELDMatchPhase::Rest||Match->Phase==ELDMatchPhase::Development
        ||Match->Phase==ELDMatchPhase::CaptureOpen);
    const bool bSettings=PanelOpen(PC.ControlsUI.Get());
    if(bLobbyNow!=bInLobby)
    {
        // A confirmation belongs to the screen that opened it; the lobby and the match never share one.
        CloseConfirm();
        bInLobby=bLobbyNow;
        bRosterBuilt=false;
        if(bInLobby&&bMenuOpen){bMenuOpen=false;MenuPage->SetVisibility(ESlateVisibility::Collapsed);if(RulesPanel){RulesPanel->SetVisibility(ESlateVisibility::Collapsed);}}
        LobbyPage->SetVisibility(bInLobby?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
        if(LobbyBackground){LobbyBackground->SetVisibility(bInLobby?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);}
        if(!bSettings){PC.SetMenuOpen(bInLobby);}
    }
    if(bResultsNow!=bInResults)
    {
        bInResults=bResultsNow;
        // The HUD result screen owns the centre; Back may reopen the menu.
        if(bInResults&&bMenuOpen){CloseMenu();}
    }
    // Closing Settings hands keyboard focus back to the root's own full page, as it was before Settings opened.
    LobbyPage->SetVisibility(bInLobby&&!bSettings?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
    if(bSettingsWasOpen&&!bSettings&&(bInLobby||bMenuOpen)){PC.SetMenuOpen(true);}
    bSettingsWasOpen=bSettings;
    if(WorldLabels||WorldFeedback)
    {
        // Same condition that shows the in-match HUD (ULDHUD::RefreshReadModel): this owner's running match, no Settings over
        // it; the in-match menu card leaves them up (LDHUD::MenuCover). Both world layers themselves draw only the owner's
        // current authorized frame and own facts.
        const bool bLabels=PC.HUDUI&&bPlaying&&PC.OwnerState.Match==Match->Generation&&LDHUD::MenuCover(bSettings,bMenuOpen).bWorldLabels;
        const ESlateVisibility Labels=bLabels?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed;
        if(WorldLabels&&WorldLabels->GetVisibility()!=Labels){WorldLabels->SetVisibility(Labels);}
        if(WorldFeedback&&WorldFeedback->GetVisibility()!=Labels){WorldFeedback->SetVisibility(Labels);}
    }
    RefreshBumper(PC,Public,Match);
    if(!bInLobby){CachedRoomEndpoint.Reset();CachedRoomGeneration=0;CachedRoomPort=-1;}
    if(bInLobby){RefreshLobby(PC,*Public);}
    if(MenuDim)
    {
        // The world's light shade follows the menu card (every path that opens or closes it sets MenuPage).
        const ESlateVisibility Shade=MenuPage&&MenuPage->IsVisible()?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed;
        if(MenuDim->GetVisibility()!=Shade){MenuDim->SetVisibility(Shade);}
    }
    if(!bMenuOpen){return;}
    SetLine(MenuPause,!bPlaying?FString():GetWorld()->IsPaused()?FString(TEXT("单人对局 · 已暂停")):FString(TEXT("对局不会暂停")));
    FString Notes=PC.IntentFeedback;
    const FString Problem=LocalSettingsProblem(PC);
    if(!Problem.IsEmpty()){Notes+=(Notes.IsEmpty()?FString():FString(TEXT("\n")))+Problem;}
    SetLine(MenuFeedback,Notes);
}

void ULDUIRoot::RefreshLobby(const ALDPlayerController& PC,const ALDGameState& Public)
{
    const FLDLobbyView& Lobby=Public.DemoLobby;
    const FLDOwnerState& Mine=PC.OwnerState;
    // Rows belong to the generation PublicMatch reports; until both match the roster is syncing, never a stale room.
    const bool bCurrent=Lobby.Generation==Public.PublicMatch.Generation;
    const bool bOwnerCurrent=bCurrent&&Mine.Match==Lobby.Generation;
    const bool bHost=bOwnerCurrent&&Mine.bLobbyHost;
    if(!bLobbyRulesBuilt){BuildLobbyRules();}
    // Lobby sounds: a member (human or AI) joining or leaving, and the own ready state once the server confirmed it.
    // The first sample of a room only primes.
    if(bCurrent)
    {
        TArray<FGuid> Members;
        for(const FLDLobbyMember& Member:Lobby.Members){Members.Add(Member.ContenderId);}
        if(Lobby.Generation==SoundLobbyGeneration)
        {
            if(Members.ContainsByPredicate([this](const FGuid& Id){return !SoundLobbyMembers.Contains(Id);})){LDWidgets::PlayCue(this,ELDAudioCue::UILobbyJoin);}
            else if(SoundLobbyMembers.ContainsByPredicate([&Members](const FGuid& Id){return !Members.Contains(Id);})){LDWidgets::PlayCue(this,ELDAudioCue::UILobbyLeave);}
            if(bOwnerCurrent&&bSoundLobbyOwner&&!bHost&&Mine.bReady!=bSoundLobbyReady){LDWidgets::PlayCue(this,ELDAudioCue::UIReady);}
        }
        SoundLobbyGeneration=Lobby.Generation;
        SoundLobbyMembers=MoveTemp(Members);
        bSoundLobbyOwner=bOwnerCurrent;
        bSoundLobbyReady=bOwnerCurrent&&Mine.bReady;
    }
    if(!bCurrent)
    {
        if(bRosterBuilt||LobbyStage->GetChildrenCount()==0)
        {
            bRosterBuilt=false;
            LobbyStage->ClearChildren();
            UCanvasPanelSlot* SyncSlot=LobbyStage->AddChildToCanvas(Label(TEXT("正在同步房间名单…"),LDHUDStyle::TypeLead,LDBroadcast::Grey));
            SyncSlot->SetAnchors(FAnchors(.5f,.5f));SyncSlot->SetAlignment(FVector2D(.5f,.5f));SyncSlot->SetAutoSize(true);
        }
    }
    else if(!bRosterBuilt||Lobby.Generation!=SeenLobbyGeneration||Lobby.RosterRevision!=SeenLobbyRoster
        ||Lobby.PublicRevision!=SeenLobbyPublic||Mine.ContenderId!=SeenSelf||bHost!=bSeenHost
        ||Public.MatchResult.ResultId!=SeenLobbyResult||Public.MatchResult.ResultSerial!=SeenLobbyResultSerial)
    {
        bRosterBuilt=true;
        SeenLobbyGeneration=Lobby.Generation;
        SeenLobbyRoster=Lobby.RosterRevision;
        SeenLobbyPublic=Lobby.PublicRevision;
        SeenLobbyResult=Public.MatchResult.ResultId;
        SeenLobbyResultSerial=Public.MatchResult.ResultSerial;
        SeenSelf=Mine.ContenderId;
        bSeenHost=bHost;
        RebuildRoster(Public,Mine.ContenderId,bHost);
        AIFewerButton->SetIsEnabled(Lobby.AICount>0);
        AIMoreButton->SetIsEnabled(Lobby.AICount<LDMatchLifecycle::MaxOpponents&&Lobby.Members.Num()<LDMatchLifecycle::MaxContenders);
    }
    const FLDLobbyMember* HostMember=Lobby.Members.FindByPredicate([](const FLDLobbyMember& Member){return Member.Host;});
    SetLine(LobbyRoomLine,!bCurrent?FString():FString::Printf(TEXT("雾港 · 最多 %d 人%s"),LDMatchLifecycle::MaxContenders,
        HostMember?*FString::Printf(TEXT(" · %s 的房间"),*HostMember->Name):TEXT("")));
    if(RoomAddressRow&&RoomAddressLabel)
    {
        RoomAddressRow->SetVisibility(bHost?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
        if(bHost)
        {
            const UWorld* World=GetWorld();
            const int32 LivePort=(World&&World->URL.Port>0&&World->URL.Port<=65535)?World->URL.Port:0;
            if(CachedRoomEndpoint.IsEmpty()||CachedRoomGeneration!=Lobby.Generation||CachedRoomPort!=LivePort)
            {
                CachedRoomEndpoint=ResolveRoomEndpoint();
                CachedRoomGeneration=Lobby.Generation;
                CachedRoomPort=LivePort;
            }
            SetLine(RoomAddressLabel,CachedRoomEndpoint);
        }
        else if(!CachedRoomEndpoint.IsEmpty())
        {
            CachedRoomEndpoint.Reset();CachedRoomGeneration=0;CachedRoomPort=-1;
        }
    }
    // AI opponents: the Host's counters, a guest's figure; the test field takes real players only, so the row goes away.
    if(AIRow){AIRow->SetVisibility(bCurrent&&!Lobby.PracticeSelected?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);}
    // The stepper's cells (button → face → cell) show for the Host only.
    for(ULDCommandButton* Step:{AIFewerButton.Get(),AIMoreButton.Get()})
    {
        if(UWidget* Cell=Step->GetParent()?Step->GetParent()->GetParent():nullptr){Cell->SetVisibility(bHost?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);}
    }
    SetLine(AIFigure,bCurrent?FString::FromInt(int32(Lobby.AICount)):FString());
    // 特效测试: the Host's switch; a guest sees the row only while it is on.
    if(PracticeRow){PracticeRow->SetVisibility(bCurrent&&(bHost||Lobby.PracticeSelected)?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);}
    const bool bPracticeFits=Lobby.PracticeSelected||Lobby.Members.Num()-Lobby.AICount<=LDMatchLifecycle::VFXMaxPlayers;
    PracticeSwitch->SetIsEnabled(bHost&&bPracticeFits);
    // A switch that cannot be turned says why under the pointer.
    const FString PracticeWhy=!bHost?FString(TEXT("只有房主能切换"))
        :!bPracticeFits?FString::Printf(TEXT("真人超过 %d 个，开不了特效测试"),int32(LDMatchLifecycle::VFXMaxPlayers)):FString();
    if(!PracticeSwitch->GetToolTipText().ToString().Equals(PracticeWhy,ESearchCase::CaseSensitive)){PracticeSwitch->SetToolTipText(FText::FromString(PracticeWhy));}
    PracticeSwitch->Tint=Lobby.PracticeSelected?LDBroadcast::Orange:FLinearColor::Transparent;
    SetLine(PracticeState,Lobby.PracticeSelected?TEXT("开"):TEXT("关"));
    // The one main action: the Host's 开始对局 (orange once the room can start, grey otherwise) or a guest's 准备 (orange) /
    // 取消准备 (white, the taken choice that can be undone). The other button's place collapses.
    const bool bCanStart=bHost&&bCurrent&&Lobby.CanStart;
    if(UWidget* StartBox=StartMatchButton->GetParent()){StartBox->SetVisibility(bHost?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);}
    StartMatchButton->SetIsEnabled(bCanStart);
    if(auto* Caption=Cast<UTextBlock>(StartMatchButton->GetContent())){SetLine(Caption,Lobby.PracticeSelected?TEXT("进入测试场"):TEXT("开始对局"));}
    const LDUIPaint::EButton StartLook=bCanStart?LDUIPaint::EButton::Primary:LDUIPaint::EButton::Normal;
    if(StartMatchButton->Look!=StartLook){LDWidgets::SetLook(StartMatchButton,StartLook);}
    if(UWidget* ReadyBox=ReadyButton->GetParent()){ReadyBox->SetVisibility(!bHost?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);}
    ReadyButton->SetIsEnabled(bOwnerCurrent&&!bHost);
    const LDUIPaint::EButton ReadyLook=Mine.bReady?LDUIPaint::EButton::White:LDUIPaint::EButton::Primary;
    if(ReadyButton->Look!=ReadyLook){LDWidgets::SetLook(ReadyButton,ReadyLook);}
    if(UTextBlock* ReadyCap=Cast<UTextBlock>(ReadyButton->GetContent())){SetLine(ReadyCap,Mine.bReady?TEXT("取消准备"):TEXT("准备"));}
    int32 GuestTotal=0,GuestReady=0;
    TArray<FString> Waiting;
    for(const FLDLobbyMember& Member:Lobby.Members)
    {
        if(Member.Kind==ELDContenderKind::Human&&!Member.Host)
        {
            ++GuestTotal;
            if(Member.Ready){++GuestReady;}else{Waiting.Add(Member.Name);}
        }
    }
    // The ready count over the action: guests only (the Host is exempt). A room without guests says who is in it.
    const bool bAlone=GuestTotal==0&&Lobby.AICount==0;
    SetLine(LobbyMeterFigure,bCurrent&&GuestTotal>0?FString::Printf(TEXT("%d/%d"),GuestReady,GuestTotal):FString());
    SetLine(LobbyMeterLabel,!bCurrent?FString():GuestTotal>0?FString(TEXT("真人已准备")):bAlone?FString(TEXT("没有对手 · 练习模式")):FString());
    // What still blocks the start, named: the guests not ready yet, the server's own reason, or the Host's turn.
    FString ReasonLine;
    FLinearColor ReasonInk=LDBroadcast::Orange;
    if(bCurrent&&!Lobby.CanStart)
    {
        if(!bHost&&!Mine.bReady){ReasonLine=TEXT("就差你准备");}
        else if(!Waiting.IsEmpty())
        {ReasonLine=Waiting.Num()<=2?TEXT("等 ")+FString::Join(Waiting,TEXT("、")):FString::Printf(TEXT("等 %d 人准备"),Waiting.Num());}
        else if(!Lobby.StartBlocker.IsEmpty()){ReasonLine=Lobby.StartBlocker;}
    }
    else if(bCurrent&&!bHost){ReasonLine=TEXT("等房主开局");ReasonInk=LDBroadcast::Grey;}
    SetLine(LobbyBlocker,ReasonLine);
    if(LobbyBlocker){LobbyBlocker->SetColorAndOpacity(ReasonInk);}
    // The last answer (or the copied address) shows for a while: a refusal in orange and longer, an answer in white.
    const double Now=FPlatformTime::Seconds();
    if(PC.FeedbackSerial()!=SeenLobbyIntentSerial||!PC.IntentFeedback.Equals(SeenLobbyIntent,ESearchCase::CaseSensitive))
    {
        bLobbyLineRefused=LDLobbyLine::Refused(SeenLobbyIntentSerial,PC.FeedbackSerial(),PC.RefusedFeedbackSerial());
        SeenLobbyIntentSerial=PC.FeedbackSerial();SeenLobbyIntent=PC.IntentFeedback;
        LobbyLine=SeenLobbyIntent;LobbyLineAt=Now;
    }
    SetLine(LobbyFeedback,LDLobbyLine::Visible(Now-LobbyLineAt,bLobbyLineRefused,PC.IsRoomCommandPending())?LobbyLine:FString());
    const FSlateColor LineInk(bLobbyLineRefused?LDBroadcast::Orange:LDBroadcast::White);
    if(LobbyFeedback&&LobbyFeedback->GetColorAndOpacity()!=LineInk){LobbyFeedback->SetColorAndOpacity(LineInk);}
}

void ULDUIRoot::BuildLobbyRules()
{
    if(!LobbyRules){return;}
    bLobbyRulesBuilt=true;
    LobbyRules->ClearChildren();
    const auto Line=[this](const FString& Value,float Px,const FLinearColor& Ink,LDUIFonts::ERole Role)
    {LobbyRules->AddChildToVerticalBox(DesignText(Value,Px,Ink,Role))->SetPadding(FMargin(0,1,0,1));};
    const FLDDemoContentDefinitions* Content=ResultDefinitions();
    if(!Content)
    {
        Line(TEXT("规则数据没读到 · 重启游戏再试"),24.f,LDBroadcast::Orange,LDUIFonts::ERole::Strong);
        return;
    }
    // Every figure here is the content's own value (MATCH.FieldSegmentSec, SHOWDOWN.DurationSec, TURF.WinScore).
    const auto& Params=Content->Parameters;
    TArray<FString> Lengths;
    for(const int64 Ms:Params.FieldSegmentsMs){Lengths.Add(MinutesText(Ms));}
    Line(FString::Printf(TEXT("%s段野外 · 终局喷满抢章送栈桥 · 交够 %lld 枚徽章赢"),*CountWord(Params.FieldSegmentsMs.Num()),int64(Params.TurfWinScore)),24.f,LDBroadcast::White,LDUIFonts::ERole::Strong);
    Line(FString::Printf(TEXT("野外 %s 分钟 · 终局 %s 分钟无限复活 · 击杀不决定胜负"),*FString::Join(Lengths,TEXT(" / ")),*MinutesText(Params.ShowdownDurationMs)),
        20.f,LDBroadcast::Grey,LDUIFonts::ERole::Body);
}

void ULDUIRoot::BuildBumper(UCanvasPanel& Canvas)
{
    // 进场片花: an ink screen over the world (a loading screen, so it may cover it), its lines centred on the left third.
    auto* Column=WidgetTree->ConstructWidget<UVerticalBox>();
    UOverlay* Face=Painted(WidgetTree,Column,FMargin(120.f,0.f,120.f,0.f),[](const LDUIPaint::FContext& Paint)
    {LDBroadcastPaint::Block(Paint,Paint.Layer,BoxOf(Paint),LDBroadcast::Ink.CopyWithNewOpacity(.97f));});
    if(auto* ColumnSlot=Cast<UOverlaySlot>(Column->Slot)){ColumnSlot->SetVerticalAlignment(VAlign_Center);}
    UTextBlock* Live=DesignText(TEXT("LIVE"),34.f,LDBroadcast::White,LDUIFonts::ERole::Figure);
    Column->AddChildToVerticalBox(Painted(WidgetTree,Live,FMargin(18,6,18,4),[](const LDUIPaint::FContext& Paint)
    {LDBroadcastPaint::FillSlab(Paint,Paint.Layer,BoxOf(Paint),LDBroadcast::LiveRed);}))->SetHorizontalAlignment(HAlign_Left);
    BumperHeadline=DesignText(TEXT("雾港"),96.f,LDBroadcast::White,LDUIFonts::ERole::Title);
    Column->AddChildToVerticalBox(BumperHeadline)->SetPadding(FMargin(0,20,0,0));
    BumperFormat=DesignText(FString(),28.f,LDBroadcast::Grey,LDUIFonts::ERole::Body);
    Column->AddChildToVerticalBox(BumperFormat)->SetPadding(FMargin(0,6,0,0));
    BumperSeats=WidgetTree->ConstructWidget<UHorizontalBox>();
    Column->AddChildToVerticalBox(BumperSeats)->SetPadding(FMargin(0,48,0,0));
    BumperProblem=DesignText(FString(),28.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong);BumperProblem->SetAutoWrapText(true);
    Column->AddChildToVerticalBox(BumperProblem)->SetPadding(FMargin(0,28,0,0));
    BumperHowTo=DesignText(FString(),24.f,LDBroadcast::White,LDUIFonts::ERole::Body);BumperHowTo->SetAutoWrapText(true);
    Column->AddChildToVerticalBox(BumperHowTo)->SetPadding(FMargin(0,64,0,0));
    UCanvasPanelSlot* BumperSlot=Canvas.AddChildToCanvas(Face);BumperSlot->SetAnchors(FAnchors(0,0,1,1));BumperSlot->SetOffsets(FMargin(0));
    // Over the lobby page; under the in-match menu (5), the rule reference (6) and the confirmation (10), so a stopped room
    // can still be left through the menu.
    BumperSlot->SetZOrder(4);
    Face->SetVisibility(ESlateVisibility::Collapsed);
    Bumper=Face;
}

void ULDUIRoot::RefreshBumper(const ALDPlayerController& PC,const ALDGameState* Public,const FLDPublicMatchView* Match)
{
    if(!Bumper){return;}
    const double Now=FPlatformTime::Seconds();
    const ELDMatchPhase Phase=Match?Match->Phase:ELDMatchPhase::Faulted;
    const bool bPlaying=Match&&(Phase==ELDMatchPhase::Rest||Phase==ELDMatchPhase::Development||Phase==ELDMatchPhase::CaptureOpen);
    const bool bOwnLoaded=Match&&PC.OwnerState.Match==Match->Generation;
    // Shown while this client arrives in the room world, while the match starts (also when the start skips straight into
    // R0 between two samples) until this client's own projection is in, while the room returns from the results, and while
    // a room stops; held at least BumperMinHoldSec, then faded.
    const bool bStarted=BumperSeenPhase==uint8(ELDMatchPhase::Lobby)&&(Phase==ELDMatchPhase::Starting||bPlaying);
    BumperSeenPhase=Match?uint8(Phase):MAX_uint8;
    FString Status;
    bool bProblem=false;
    bool bWant=false;
    if(!Match){bWant=true;Status=TEXT("正在进房间…");}
    else if(Phase==ELDMatchPhase::Starting){bWant=true;}
    else if(Phase==ELDMatchPhase::Resetting){bWant=true;Status=TEXT("回房间，下一局马上来");}
    else if(Phase==ELDMatchPhase::Closing){bWant=true;bProblem=true;Status=TEXT("房间关了，马上回主菜单。");}
    else if(Phase==ELDMatchPhase::Faulted)
    {
        bWant=true;bProblem=true;
        const FString Back=PC.Controls?PC.Controls->Label(TEXT("Back")):FString(TEXT("Esc"));
        Status=FString::Printf(TEXT("房间出错停了 · 按 %s 打开菜单离开"),*Back);
    }
    else if(bPlaying&&!bOwnLoaded&&(bStarted||BumperShownAt>=0.)){bWant=true;}
    if(bWant||bStarted)
    {
        if(BumperShownAt<0.){BumperShownAt=Now;BumperSeatsKey=0;}
        BumperReleasedAt=-1.;
    }
    else if(BumperShownAt>=0.&&BumperReleasedAt<0.){BumperReleasedAt=FMath::Max(Now,BumperShownAt+BumperMinHoldSec);}
    float Opacity=0.f;
    if(BumperShownAt>=0.)
    {
        Opacity=BumperReleasedAt<0.||Now<BumperReleasedAt?1.f:1.f-float((Now-BumperReleasedAt)/BumperFadeSec);
        if(Opacity<=0.f){Opacity=0.f;BumperShownAt=-1.;BumperReleasedAt=-1.;}
    }
    const ESlateVisibility Shown=Opacity>0.f?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed;
    if(Bumper->GetVisibility()!=Shown){Bumper->SetVisibility(Shown);}
    if(Opacity<=0.f){return;}
    if(Bumper->GetRenderOpacity()!=Opacity){Bumper->SetRenderOpacity(Opacity);}
    // The roster of this room's current generation: who plays, their seats and kinds.
    const FLDLobbyView* Lobby=Public&&Match&&Public->DemoLobby.Generation==Match->Generation?&Public->DemoLobby:nullptr;
    const int32 Heads=Lobby?Lobby->Members.Num():0;
    const FLDDemoContentDefinitions* Content=ResultDefinitions();
    FString Format=Heads>0?FString::Printf(TEXT("%d 人 · %s · 混战"),Heads,LDTerms::Winner):FString(LDTerms::Winner)+TEXT(" · 混战");
    if(Content&&Content->Parameters.TurfWinScore>0){Format+=FString::Printf(TEXT(" · 交够 %lld 枚徽章赢"),int64(Content->Parameters.TurfWinScore));}
    SetLine(BumperFormat,Format);
    SetLine(BumperProblem,Status);
    if(BumperProblem){BumperProblem->SetColorAndOpacity(bProblem?LDBroadcast::Orange:LDBroadcast::Grey);}
    // Each seat's real state: this client loading until its own projection is in, every other connected human 已连接 (the
    // server sends no per-player load progress), AI ready.
    enum class ESeatState : uint8 {Ready,Loading,Connected};
    TArray<TPair<int32,ESeatState>> Seats;
    uint32 Key=HashCombine(GetTypeHash(Heads),GetTypeHash(uint8(Phase)));
    if(Lobby)
    {
        for(int32 Seat=0;Seat<Lobby->Members.Num();++Seat)
        {
            const FLDLobbyMember& Member=Lobby->Members[Seat];
            const bool bSelf=PC.OwnerState.ContenderId.IsValid()&&Member.ContenderId==PC.OwnerState.ContenderId;
            const ESeatState State=Member.Kind!=ELDContenderKind::Human?ESeatState::Ready
                :bSelf?(bPlaying&&bOwnLoaded?ESeatState::Ready:ESeatState::Loading):ESeatState::Connected;
            Seats.Emplace(Seat,State);
            Key=HashCombine(Key,HashCombine(GetTypeHash(Member.ContenderId),uint32(State)+1u));
        }
    }
    if(Key!=BumperSeatsKey)
    {
        BumperSeatsKey=Key;
        BumperSeats->ClearChildren();
        for(const TPair<int32,ESeatState>& Entry:Seats)
        {
            const int32 Seat=Entry.Key;
            const FLDLobbyMember& Member=Lobby->Members[Seat];
            auto* Tile=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* Plate=WidgetTree->ConstructWidget<USizeBox>();Plate->SetWidthOverride(96.f);Plate->SetHeightOverride(96.f);
            Plate->SetContent(PaintLayer(WidgetTree,[Seat](const LDUIPaint::FContext& Paint){LDBroadcastPaint::SeatPlate(Paint,Paint.Layer,BoxOf(Paint),Seat);}));
            Tile->AddChildToVerticalBox(Plate)->SetHorizontalAlignment(HAlign_Left);
            Tile->AddChildToVerticalBox(LDWidgets::Fit(WidgetTree,DesignText(Member.Name,22.f,LDBroadcast::White,LDUIFonts::ERole::Strong)))->SetPadding(FMargin(0,10,0,0));
            const bool bReady=Entry.Value==ESeatState::Ready;
            Tile->AddChildToVerticalBox(DesignText(bReady?TEXT("就绪"):Entry.Value==ESeatState::Loading?TEXT("载入中"):TEXT("已连接"),18.f,
                bReady?LDBroadcast::SeatInk(uint8(Seat)):LDBroadcast::Grey,LDUIFonts::ERole::Body))->SetPadding(FMargin(0,2,0,0));
            auto* TileWidth=WidgetTree->ConstructWidget<USizeBox>();TileWidth->SetWidthOverride(150.f);TileWidth->SetContent(Tile);
            BumperSeats->AddChildToHorizontalBox(TileWidth)->SetPadding(FMargin(0,0,24,0));
        }
    }
    // One 怎么玩 card per BumperHowToSec, in the keys this computer has bound.
    const int32 Card=int32(FMath::Fmod(FMath::Max(0.,Now-BumperShownAt)/BumperHowToSec,double(LDTerms::HowToCards)));
    SetLine(BumperHowTo,FString::Printf(TEXT("%s · %s：%s"),LDTerms::HowTo,LDTerms::HowToTitle(Card),*LDTerms::HowToBody(Card,HowToKeys())));
}

const FLDDemoContentDefinitions* ULDUIRoot::ResultDefinitions()
{
    if(!bResultContentTried)
    {
        bResultContentTried=true;
        FString Error;
        if(!LDDemoEntry::LoadRuntimeContent(ResultContent,Error)||!ResultContent)
        {
            ResultContent.Reset();
            UE_LOG(LogLDUI,Warning,TEXT("LD_RESULT_BUILD_CONTENT_UNAVAILABLE %s"),*Error);
        }
    }
    return ResultContent?&ResultContent->Get():nullptr;
}

void ULDUIRoot::RebuildRoster(const ALDGameState& Public,const FGuid& Self,bool bHost)
{
    // The group photo (approved candidate C). The own member stands in the middle and the largest; the others alternate right
    // and left of it in seat order, each step out a little smaller and dimmer and further back. The Host also sees up to two
    // dashed 「+ AI」 places at the ends while another opponent fits. Under each figure a leaning plate names it: the seat ink
    // for the Host and a ready guest (已准备), dark for a guest not ready and for AI; the own plate wears the orange rule. A
    // plate whose member or readiness changed wipes its fill in over 200 ms. The floor fades every figure's feet to ink, and
    // a member's last build (when one is public) sits on that floor over the plate.
    LobbyStage->ClearChildren();
    const FLDLobbyView& Lobby=Public.DemoLobby;
    const bool bHasPrevious=Lobby.PreviousResultId.IsValid();
    const bool bPreviousReady=bHasPrevious&&Public.MatchResult.ResultId==Lobby.PreviousResultId
        &&Public.MatchResult.Generation>0&&Public.MatchResult.Generation<Lobby.Generation;
    const int32 Members=FMath::Min(Lobby.Members.Num(),int32(LDMatchLifecycle::MaxContenders));
    const bool bCanAddAI=bHost&&!Lobby.PracticeSelected&&Lobby.AICount<LDMatchLifecycle::MaxOpponents&&Members<LDMatchLifecycle::MaxContenders;
    const double Now=FPlatformTime::Seconds();
    // The line from left to right: seat indices, INDEX_NONE for a 「+ AI」 place.
    int32 Centre=Lobby.Members.IndexOfByPredicate([&Self](const FLDLobbyMember& Member){return Self.IsValid()&&Member.ContenderId==Self;});
    if(Centre==INDEX_NONE||Centre>=Members){Centre=0;}
    TArray<int32> Line;
    if(Members>0){Line.Add(Centre);}
    bool bRight=true;
    for(int32 Seat=0;Seat<Members;++Seat)
    {
        if(Seat==Centre){continue;}
        if(bRight){Line.Add(Seat);}else{Line.Insert(Seat,0);}
        bRight=!bRight;
    }
    const int32 Ghosts=bCanAddAI?FMath::Min(2,int32(LDMatchLifecycle::MaxContenders)-Members):0;
    if(Ghosts>=1){Line.Add(INDEX_NONE);}
    if(Ghosts>=2){Line.Insert(INDEX_NONE,0);}
    const int32 CentreAt=Line.IndexOfByKey(Centre);
    // The feet line and the spread across the stage (fractions of its width).
    constexpr float FeetLift=275.f;
    const float Step=Line.Num()>1?FMath::Min(.14f,.86f/float(Line.Num()-1)):0.f;
    const auto Place=[this](UWidget* Child,float X,float Y,FVector2D Align,int32 Z)
    {
        UCanvasPanelSlot* Placed=LobbyStage->AddChildToCanvas(Child);
        Placed->SetAnchors(FAnchors(X,1.f));Placed->SetAlignment(Align);Placed->SetPosition(FVector2D(0.f,Y));Placed->SetAutoSize(true);Placed->SetZOrder(Z);
        return Placed;
    };
    // The floor: the figures' feet fade into ink a little above the feet line (over the figures, under the plates).
    {
        UCanvasPanelSlot* FloorSlot=LobbyStage->AddChildToCanvas(PaintLayer(WidgetTree,[FeetLift](const LDUIPaint::FContext& Paint)
        {
            const FVector2D Size(Paint.Geometry.GetLocalSize());
            const double Feet=Size.Y-FeetLift;
            Paint.Shape(Paint.Layer,LDUIPaint::EShape::Rounded,FBox2D(FVector2D(0.,Feet-110.),FVector2D(Size.X,Feet)),0.f,
                LDUIPaint::FFill::Linear(180.f,{{0.f,LDBroadcast::Ink.CopyWithNewOpacity(0.f)},{1.f,LDBroadcast::Ink}}));
            Paint.Shape(Paint.Layer,LDUIPaint::EShape::Rounded,FBox2D(FVector2D(0.,Feet),Size),0.f,LDUIPaint::FFill::Solid(LDBroadcast::Ink));
        }));
        FloorSlot->SetAnchors(FAnchors(0,0,1,1));FloorSlot->SetOffsets(FMargin(0));FloorSlot->SetZOrder(100);
    }
    const FLinearColor Dash=FLinearColor(FColor(0x3A,0x3E,0x47));
    for(int32 Index=0;Index<Line.Num();++Index)
    {
        const float X=.5f+(float(Index)-float(Line.Num()-1)*.5f)*Step;
        const int32 Away=FMath::Abs(Index-CentreAt);
        const int32 Seat=Line[Index];
        if(Seat==INDEX_NONE)
        {
            ULDCommandButton* AddAI=MakeButton(TEXT("+ AI"),FName(*FString::Printf(TEXT("SeatAddAI%d"),Index)),[this]()
            {
                auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
                const auto* State=GetWorld()->GetGameState<ALDGameState>();
                if(Owner&&State){Owner->SetDemoAICount(uint8(State->DemoLobby.AICount+1));}
            });
            LDWidgets::SetLook(AddAI,LDUIPaint::EButton::Ghost);
            if(UTextBlock* Caption=Cast<UTextBlock>(AddAI->GetContent())){Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,DesignPx(26.f)));Caption->SetColorAndOpacity(LDBroadcast::Grey);}
            TWeakObjectPtr<ULDCommandButton> Weak(AddAI);
            auto* Ghost=WidgetTree->ConstructWidget<UOverlay>();
            UOverlaySlot* Edge=Ghost->AddChildToOverlay(PaintLayer(WidgetTree,[Weak,Dash](const LDUIPaint::FContext& Paint)
            {
                const bool bHot=Weak.IsValid()&&(Weak->IsHovered()||Weak->HasKeyboardFocus());
                const FBox2D Box=BoxOf(Paint);
                LDBroadcastPaint::Block(Paint,Paint.Layer,Box,LDBroadcast::Ink.CopyWithNewOpacity(.35f));
                Paint.DashedEdge(Paint.Layer+1,LDUIPaint::EShape::Rounded,LDUIPaint::Grow(Box,-2.f),0.f,bHot?LDBroadcast::White:Dash,3.f,10.f,6.f);
            }));
            Edge->SetHorizontalAlignment(HAlign_Fill);Edge->SetVerticalAlignment(VAlign_Fill);
            UOverlaySlot* Press=Ghost->AddChildToOverlay(AddAI);Press->SetHorizontalAlignment(HAlign_Fill);Press->SetVerticalAlignment(VAlign_Fill);
            auto* Size=WidgetTree->ConstructWidget<USizeBox>();Size->SetWidthOverride(150.f);Size->SetHeightOverride(360.f);Size->SetContent(Ghost);
            Place(Size,X,-FeetLift,FVector2D(.5f,1.f),105);
            continue;
        }
        const FLDLobbyMember& Member=Lobby.Members[Seat];
        const bool bMine=Self.IsValid()&&Member.ContenderId==Self;
        const bool bHuman=Member.Kind==ELDContenderKind::Human;
        const FLinearColor Ink=LDBroadcast::SeatInk(uint8(Seat));
        // The stamp of what the plate says: who stands there and whether they are ready.
        const uint32 Key=HashCombine(GetTypeHash(Member.ContenderId),uint32(Member.Ready)+1);
        if(Seat<8&&SeatCardKeys[Seat]!=Key){SeatCardKeys[Seat]=Key;SeatCardAt[Seat]=Now;}
        const double ChangedAt=Seat<8?SeatCardAt[Seat]:Now;
        // The figure: the seat's hooper, taller toward the middle, dimmer toward the edges.
        // The middle head stays well under the top bar and its links. The portrait's cut-out ends about 12% above
        // its bottom edge, so the picture drops by that much to put the cut on the feet line, under the solid floor.
        const float Height=FMath::Max(640.f,760.f-30.f*float(Away));
        const int32 Z=50-Away*5;
        if(UTexture2D* Portrait=LoadObject<UTexture2D>(nullptr,*LDUIBackgrounds::SeatAsset(Seat)))
        {
            // The size goes on the brush: UImage's desired-size override is dropped before its Slate widget exists.
            const FVector2D Native(FMath::Max(1,Portrait->GetSizeX()),FMath::Max(1,Portrait->GetSizeY()));
            FSlateBrush Figure;Figure.SetResourceObject(Portrait);Figure.ImageSize=Native*(Height/Native.Y);
            auto* Picture=WidgetTree->ConstructWidget<UImage>();Picture->SetBrush(Figure);
            const float Light=Away==0?1.f:Away==1?.92f:.8f;
            Picture->SetColorAndOpacity(FLinearColor(Light,Light,Light));
            Place(Picture,X,-FeetLift+Height*.12f,FVector2D(.5f,1.f),Z);
        }
        else{UE_LOG(LogLDUI,Warning,TEXT("LD_LOBBY_SEAT_PORTRAIT_MISSING seat=%d"),Seat);}
        // The last build this member ended the previous match with, on the floor over the plate.
        if(bHasPrevious)
        {
            const FLDResultRow* Row=LDCapture::PreviousLobbyResult(Public.MatchResult,Lobby,Member);
            UWidget* Previous=Row?LDResultBuild::Make(WidgetTree,Row->Build,ResultDefinitions(),180.f,40.f,AppliedTextScale)
                :!bPreviousReady?static_cast<UWidget*>(DesignText(TEXT("上局构筑同步中…"),15.f,LDBroadcast::Grey,LDUIFonts::ERole::Body)):nullptr;
            if(Previous){Place(LDWidgets::Fit(WidgetTree,Previous),X,-FeetLift-8.f,FVector2D(.5f,1.f),110);}
        }
        // The plate: the name and, under it, who this is (你 · 房主, 已准备 ✓, 未准备, AI).
        enum class EPlate : uint8 {Ready,Waiting,Host,AI};
        const EPlate Kind=Member.Host?EPlate::Host:!bHuman?EPlate::AI:Member.Ready?EPlate::Ready:EPlate::Waiting;
        const bool bLit=Kind==EPlate::Ready||Kind==EPlate::Host;
        auto* Words=WidgetTree->ConstructWidget<UVerticalBox>();
        UTextBlock* NameLine=DesignText(bMine?Member.Name+TEXT(" · 你"):Member.Name,Away==0?28.f:24.f,bLit?LDBroadcast::Ink:LDBroadcast::White,LDUIFonts::ERole::Title);
        Words->AddChildToVerticalBox(LDWidgets::Fit(WidgetTree,NameLine))->SetHorizontalAlignment(HAlign_Center);
        const FString State=Kind==EPlate::Host?FString(TEXT("房主")):Kind==EPlate::Ready?FString(TEXT("已准备 ✓")):Kind==EPlate::Waiting?FString(TEXT("未准备")):FString(TEXT("AI"));
        Words->AddChildToVerticalBox(DesignText(State,17.f,bLit?LDBroadcast::Ink.CopyWithNewOpacity(.8f):LDBroadcast::Grey,LDUIFonts::ERole::Strong))->SetHorizontalAlignment(HAlign_Center);
        auto* Plate=Painted(WidgetTree,Words,FMargin(26.f,6.f,26.f,6.f),[Ink,bLit,bMine,ChangedAt](const LDUIPaint::FContext& Paint)
        {
            const FBox2D Box=BoxOf(Paint);
            if(bMine){LDBroadcastPaint::FillSlab(Paint,Paint.Layer,LDUIPaint::Grow(Box,7.f),LDBroadcast::Orange);LDBroadcastPaint::FillSlab(Paint,Paint.Layer+1,LDUIPaint::Grow(Box,3.f),LDBroadcast::Ink);}
            LDBroadcastPaint::FillSlab(Paint,Paint.Layer+2,Box,LDBroadcast::Raised);
            if(bLit)
            {
                const float Wipe=LDTween::Progress(FPlatformTime::Seconds()-ChangedAt,LDBroadcast::SlideIn,LDTween::ECurve::EaseOut);
                LDBroadcastPaint::FillSlab(Paint,Paint.Layer+3,FBox2D(Box.Min,FVector2D(Box.Min.X+(Box.Max.X-Box.Min.X)*Wipe,Box.Max.Y)),Ink);
            }
        });
        if(UOverlaySlot* WordsSlot=Cast<UOverlaySlot>(Words->Slot)){WordsSlot->SetHorizontalAlignment(HAlign_Center);WordsSlot->SetVerticalAlignment(VAlign_Center);}
        // A plate never grows past its share of the line, so neighbours' plates do not overlap (the name shrinks instead).
        auto* PlateWidth=WidgetTree->ConstructWidget<USizeBox>();PlateWidth->SetMaxDesiredWidth(Line.Num()>1?FMath::Max(150.f,1920.f*Step-18.f):600.f);PlateWidth->SetContent(Plate);
        Place(PlateWidth,X,-FeetLift+14.f,FVector2D(.5f,0.f),120);
    }
    LobbyStage->ForceLayoutPrepass();
}

void ULDUIRoot::SetFrontendPage(bool bStart)
{
    bStartPage=bStart;
    // The main menu stands on the ground without a panel; the start page is a centred panel and hides the logo.
    if(UCanvasPanelSlot* PageSlot=FrontendPage?Cast<UCanvasPanelSlot>(FrontendPage->Slot):nullptr)
    {
        PageSlot->SetAnchors(bStart?FAnchors(.5f,.5f):FAnchors(.5f,1.f));PageSlot->SetAlignment(bStart?FVector2D(.5f,.5f):FVector2D(.5f,1.f));
        PageSlot->SetPosition(bStart?FVector2D::ZeroVector:FVector2D(0,-50));
        FrontendPage->SetWidthOverride(bStart?940.f:560.f);
    }
    // The main menu draws no panel at all (not even the rim): its rows live in the left column, so the page would be an empty frame.
    if(FrontendPanel)
    {
        if(bStart){FrontendPanel->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White,0.f,LDBroadcast::White.CopyWithNewOpacity(.16f),1.f));}
        else{FrontendPanel->SetBrush(FSlateNoResource());}
        FrontendPanel->SetBrushColor(LDBroadcast::Ink.CopyWithNewOpacity(.94f));
    }
    if(FrontendLogo){FrontendLogo->SetVisibility(bStart?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);}
    // The start page edits the name itself and states its own problems, so the nickname corner and the settings notice step aside.
    if(!bFrontendHidden)
    {
        for(UWidget* Beside:{NameCorner.Get(),SettingsStatus?static_cast<UWidget*>(SettingsStatus->GetParent()):nullptr})
        {if(Beside){Beside->SetVisibility(bStart?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);}}
    }
    MainMenu->SetVisibility(bStart?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);
    StartPage->SetVisibility(bStart?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
    if(ULDStartPageDraft* Draft=StartDraft()){Draft->bStartPage=bStart;}
    UpdateStartControls();
}

void ULDUIRoot::ShowStartPage(bool bShow)
{
    ULDStartPageDraft* Draft=StartDraft();
    if(!MainMenu||bShow==bStartPage||(Draft&&Draft->Attempt!=ELDFrontendAttempt::None)){return;}
    // Starting a game puts 怎么玩 away (and counts as seen).
    if(bShow){CloseHowTo();}
    if(Draft){Draft->Notice.Reset();Draft->NoticeFor=ELDFrontendAttempt::None;}
    SetFrontendPage(bShow);
    if(!bShow){StartButton->SetKeyboardFocus();return;}
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(NameBox->GetText().IsEmpty()&&PC&&PC->Controls){NameBox->SetText(FText::FromString(PC->Controls->PlayerName));}
    if(NameBox->GetText().IsEmpty()){NameBox->SetKeyboardFocus();}else{HostButton->SetKeyboardFocus();}
}

void ULDUIRoot::OpenCodex()
{
    if(!CodexPage||!FrontendPage||bCodexOpen){return;}
    TArray<FLDChainCodexEntry> Entries=LDChainCodex::Load();
    Entries.Sort([](const FLDChainCodexEntry& A,const FLDChainCodexEntry& B){return A.FirstSeenUnix>B.FirstSeenUnix;});
    CodexRows->ClearChildren();
    // The empty state's own heading already says none is found; the count shows only once there is one.
    CodexCount->SetText(Entries.IsEmpty()?FText::GetEmpty():FText::FromString(LDTerms::ChainCodexCount(Entries.Num())));
    // The saved key keeps the canonical step ids; each row names them like the new-chain line does.
    const FLDDemoContentDefinitions* Content=ResultDefinitions();
    for(const FLDChainCodexEntry& Entry:Entries)
    {
        TArray<FString> Parts;
        Entry.Key.ParseIntoArray(Parts,TEXT(">"));
        TArray<FName> Steps;
        for(const FString& Part:Parts){Steps.Add(FName(*Part));}
        UTextBlock* Row=Label(FString::Printf(TEXT("%s    %s"),*LDHUD::ChainKeyText(Content,Steps),*LDTerms::ChainLongest(Entry.LongestSteps)),
            LDHUDStyle::TypeText,LDBroadcast::White);
        CodexRows->AddChildToVerticalBox(Row)->SetPadding(FMargin(0,3));
    }
    if(Entries.IsEmpty())
    {
        // The empty codex shows what a chain looks like, greyed, and what counts as one.
        CodexRows->AddChildToVerticalBox(Label(TEXT("还没有发现连锁"),LDHUDStyle::TypeLead,LDBroadcast::White))->SetPadding(FMargin(0,6));
        CodexRows->AddChildToVerticalBox(Label(FString::Printf(TEXT("%s → %s → ？"),LDTerms::ElementWater,LDTerms::ElementElectric),
            LDHUDStyle::TypeLead,LDBroadcast::Grey))->SetPadding(FMargin(0,4));
        CodexRows->AddChildToVerticalBox(Label(TEXT("一次攻击接连触发两种以上反应"),LDHUDStyle::TypeText,LDBroadcast::Grey))->SetPadding(FMargin(0,4));
    }
    bCodexOpen=true;
    FrontendPage->SetVisibility(ESlateVisibility::Collapsed);
    if(FrontendLogo){FrontendLogo->SetVisibility(ESlateVisibility::Collapsed);}
    CodexPage->SetVisibility(ESlateVisibility::Visible);
    CodexBack->SetKeyboardFocus();
}

void ULDUIRoot::ShowHowTo(int32 Index)
{
    if(!HowToPage){return;}
    HowToIndex=FMath::Clamp(Index,0,LDTerms::HowToCards-1);
    HowToCount->SetText(FText::FromString(FString::Printf(TEXT("%02d/%02d"),HowToIndex+1,LDTerms::HowToCards)));
    HowToTitle->SetText(FText::FromString(LDTerms::HowToTitle(HowToIndex)));
    HowToBody->SetText(FText::FromString(LDTerms::HowToBody(HowToIndex,HowToKeys())));
}

void ULDUIRoot::OpenHowTo()
{
    if(!HowToPage||!FrontendPage||bHowToOpen||bCodexOpen){return;}
    ShowHowTo(0);
    bHowToOpen=true;
    // The card stands on the right; the title and the menu column stay in view on the left.
    FrontendPage->SetVisibility(ESlateVisibility::Collapsed);
    HowToPage->SetVisibility(ESlateVisibility::Visible);
    HowToBack->SetKeyboardFocus();
}

bool ULDUIRoot::CloseHowTo()
{
    if(!bHowToOpen){return false;}
    bHowToOpen=false;
    if(GConfig)
    {
        GConfig->SetBool(TEXT("Lockdown.HowTo"),TEXT("bSeen"),true,GGameUserSettingsIni);
        GConfig->Flush(false,GGameUserSettingsIni);
    }
    HowToPage->SetVisibility(ESlateVisibility::Collapsed);
    FrontendPage->SetVisibility(ESlateVisibility::Visible);
    if(FrontendLogo&&!bStartPage){FrontendLogo->SetVisibility(ESlateVisibility::SelfHitTestInvisible);}
    if(StartButton){StartButton->SetKeyboardFocus();}
    return true;
}

bool ULDUIRoot::CloseCodex()
{
    if(!bCodexOpen){return false;}
    bCodexOpen=false;
    RefreshMenuStates();
    CodexPage->SetVisibility(ESlateVisibility::Collapsed);
    FrontendPage->SetVisibility(ESlateVisibility::Visible);
    if(FrontendLogo&&!bStartPage){FrontendLogo->SetVisibility(ESlateVisibility::SelfHitTestInvisible);}
    if(StartButton){StartButton->SetKeyboardFocus();}
    return true;
}

bool ULDUIRoot::CloseStartPage()
{
    if(!bStartPage||bFrontendHidden){return false;}
    const ULDStartPageDraft* Draft=StartDraft();
    const ELDFrontendAttempt Attempt=Draft?Draft->Attempt:ELDFrontendAttempt::None;
    // One Back step: a join in flight is cancelled first; a host travel already handed to OpenLevel only consumes Back.
    if(Attempt==ELDFrontendAttempt::Join){CancelJoin();}
    else if(Attempt==ELDFrontendAttempt::None){ShowStartPage(false);}
    return true;
}

void ULDUIRoot::UpdateStartControls()
{
    if(!HostButton){return;}
    const ULDStartPageDraft* Draft=StartDraft();
    AppliedAttempt=Draft?Draft->Attempt:ELDFrontendAttempt::None;
    const bool bBusy=AppliedAttempt!=ELDFrontendAttempt::None;
    const bool bJoining=AppliedAttempt==ELDFrontendAttempt::Join;
    HostButton->SetIsEnabled(!bBusy&&bListenPortValid);
    JoinButton->SetIsEnabled(!bBusy);
    if(!bJoining&&CancelJoinButton->HasKeyboardFocus()){JoinButton->SetKeyboardFocus();}
    CancelJoinButton->SetVisibility(bJoining?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
    // The ring turns on the card whose attempt runs.
    HostRing->SetVisibility(AppliedAttempt==ELDFrontendAttempt::Host?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
    JoinRing->SetVisibility(bJoining?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
    StartBackButton->SetVisibility(bStartPage&&!bBusy?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
    // The typed values stay readable while connecting but cannot change under the attempt.
    for(UEditableTextBox* Box:{NameBox.Get(),AddressBox.Get(),PortBox.Get()}){Box->SetIsReadOnly(bBusy);}
}

void ULDUIRoot::RestoreFrontendPage(ALDPlayerController& PC)
{
    bFrontendHidden=false;
    bMenuOpen=true;
    FrontendPage->SetVisibility(ESlateVisibility::Visible);
    // A corner that is a button (the reconnect card) takes clicks again; the others only let their own buttons take them.
    for(UWidget* Corner:FrontendCorners){Corner->SetVisibility(Cast<UButton>(Corner)?ESlateVisibility::Visible:ESlateVisibility::SelfHitTestInvisible);}
    if(NameCorner&&bStartPage){NameCorner->SetVisibility(ESlateVisibility::Collapsed);}
    if(FrontendLogo&&!bStartPage){FrontendLogo->SetVisibility(ESlateVisibility::SelfHitTestInvisible);}
    RefreshMenuStates();
    PC.SetMenuOpen(true);
}

bool ULDUIRoot::ApplyPlayerName(ALDPlayerController& PC,FString& Name)
{
    ULDStartPageDraft* Draft=StartDraft();
    auto* Instance=GetGameInstance<ULDGameInstance>();
    FString Error;
    Name=NameBox->GetText().ToString();
    if(!ULDControlSettings::ValidatePlayerName(Name,Error)){Draft->Notice=Error;return false;}
    if(!PC.Controls)
    {
        const FString Message=Instance->GetLocalSettingsMessage();
        Draft->Notice=TEXT("本地设置不可用，无法保存名称：")+(Message.IsEmpty()?FString(TEXT("没有已加载的本地设置。")):Message);
        return false;
    }
    if(!PC.Controls->SetAppliedPlayerName(Name,Error)){Draft->Notice=Error;return false;}
    Instance->RequestLocalSettingsFlush();
    // Travel with exactly the applied value that the settings file will hold.
    Name=PC.Controls->PlayerName;
    return true;
}

bool ULDUIRoot::TravelInFlight() const
{
    const FWorldContext* Context=GEngine?GEngine->GetWorldContextFromWorld(GetWorld()):nullptr;
    return Context&&(Context->PendingNetGame!=nullptr||!Context->TravelURL.IsEmpty());
}

void ULDUIRoot::Host()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    auto* Instance=GetGameInstance<ULDGameInstance>();
    ULDStartPageDraft* Draft=StartDraft();
    if(!PC||!Instance||!Draft||Draft->Attempt!=ELDFrontendAttempt::None||!NameBox){return;}
    Draft->NoticeFor=ELDFrontendAttempt::Host;
    FString Name;
    if(!ApplyPlayerName(*PC,Name)){return;}
    // Keep the typed join endpoint too: UE reloads the frontend map when a host travel fails.
    Draft->Address=AddressBox->GetText().ToString().TrimStartAndEnd();
    Draft->Port=PortBox->GetText().ToString().TrimStartAndEnd();
    if(!bListenPortValid){Draft->Notice=TEXT("本机端口没配好，开不了房（[URL] Port）。检查游戏配置里的端口后重启游戏。");return;}
    FString Error;
    if(!LDDemoEntry::VerifyRuntimeFiles(Error)||!LDDemoEntry::VerifyWorldPackages(Error))
    {
        Instance->ConnectionMessage=Error;
        Draft->SeenConnection=Error;
        Draft->Notice=TEXT("无法创建房间：")+Error;
        return;
    }
    Instance->ConnectionMessage.Reset();
    Draft->SeenConnection.Reset();
    Draft->Attempt=ELDFrontendAttempt::Host;
    Draft->Endpoint.Reset();
    Draft->Notice=TEXT("正在创建房间…");
    UpdateStartControls();
    // The engine replaces ?Name= with the online subsystem's nickname; the chosen name travels as ?LDName=. A new room starts
    // with three AI opponents (the Host changes it in the Lobby).
    UGameplayStatics::OpenLevel(this,LDDemoEntry::WorldMap,true,FString::Printf(TEXT("listen?LDName=%s?LDOpponents=3"),*Name));
}

void ULDUIRoot::Join()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    auto* Instance=GetGameInstance<ULDGameInstance>();
    ULDStartPageDraft* Draft=StartDraft();
    if(!PC||!Instance||!Draft||Draft->Attempt!=ELDFrontendAttempt::None||!NameBox){return;}
    Draft->NoticeFor=ELDFrontendAttempt::Join;
    FString Name;
    if(!ApplyPlayerName(*PC,Name)){return;}
    FString HostName=AddressBox->GetText().ToString().TrimStartAndEnd();
    FString PortText=PortBox->GetText().ToString().TrimStartAndEnd();
    FString SplitHost,SplitPort;
    if(LDDemoEntry::SplitPastedEndpoint(HostName,SplitHost,SplitPort))
    {
        HostName=SplitHost;
        PortText=SplitPort;
        bSplittingAddress=true;
        LastAddressInput=HostName;
        AddressBox->SetText(FText::FromString(HostName));
        PortBox->SetText(FText::FromString(PortText));
        bSplittingAddress=false;
    }
    Draft->Address=HostName;
    Draft->Port=PortText;
    int32 Port=0;
    if(HostName.IsEmpty()){Draft->Notice=TEXT("先填房主的 IP 或主机名。");return;}
    if(HostName.Contains(TEXT(":"))){Draft->Notice=TEXT("IP 栏只填地址，端口填在右边那栏。");return;}
    if(!ParsePort(PortText,Port)){Draft->Notice=TEXT("端口得是 1–65535 之间的整数。");return;}
    const FString Address=FString::Printf(TEXT("%s:%d"),*HostName,Port);
    FString Error,Digest,Version;
    if(!LDDemoEntry::ValidateAddress(Address,Error)||!LDDemoEntry::ReadProductVersion(Version,Error)
        ||!LDDemoEntry::VerifyRuntimeFiles(Error,&Digest)||!LDDemoEntry::VerifyWorldPackages(Error))
    {
        Instance->ConnectionMessage=Error;
        Draft->SeenConnection=Error;
        Draft->Notice=TEXT("无法加入：")+Error;
        return;
    }
    Instance->ConnectionMessage.Reset();
    Draft->SeenConnection.Reset();
    Draft->Attempt=ELDFrontendAttempt::Join;
    Draft->Endpoint=Address;
    Draft->Notice=FString::Printf(TEXT("正在连接 %s…"),*Address);
    UpdateStartControls();
    CancelJoinButton->SetKeyboardFocus();
    PC->ClientTravel(Address+FString::Printf(TEXT("?LDWire=%u?LDProduct=%s?LDCatalog=%s?LDName=%s"),
        LDDemoEntry::WireProtocol,*Version,*Digest,*Name),TRAVEL_Absolute);
}

void ULDUIRoot::CancelJoin()
{
    ULDStartPageDraft* Draft=StartDraft();
    if(!Draft||Draft->Attempt!=ELDFrontendAttempt::Join||!GEngine){return;}
    if(FWorldContext* Context=GEngine->GetWorldContextFromWorld(GetWorld()))
    {
        // A client travel the engine has not started yet would still connect after CancelPending; drop only this attempt's URL.
        if(!Draft->Endpoint.IsEmpty()&&Context->TravelURL.StartsWith(Draft->Endpoint)){Context->TravelURL.Reset();}
        GEngine->CancelPending(GetWorld());
    }
    Draft->Attempt=ELDFrontendAttempt::None;
    Draft->Endpoint.Reset();
    Draft->NoticeFor=ELDFrontendAttempt::Join;
    Draft->Notice=TEXT("已取消连接");
    UpdateStartControls();
}

void ULDUIRoot::AddressTextChanged(const FText& Text)
{
    if(bSplittingAddress||!AddressBox||!PortBox){return;}
    const FString Current=Text.ToString();
    const FString Previous=LastAddressInput;
    LastAddressInput=Current;
    // Manual typing inserts at most one character per event: wait for commit/blur or Join instead of splitting on the first digit.
    if(LDDemoEntry::IsSingleCharTypingEdit(Previous,Current)){return;}
    FString SplitHost,SplitPort;
    if(LDDemoEntry::SplitPastedEndpoint(Current,SplitHost,SplitPort))
    {
        bSplittingAddress=true;
        LastAddressInput=SplitHost;
        AddressBox->SetText(FText::FromString(SplitHost));
        PortBox->SetText(FText::FromString(SplitPort));
        if(ULDStartPageDraft* Draft=StartDraft()){Draft->Address=SplitHost;Draft->Port=SplitPort;}
        bSplittingAddress=false;
    }
}

void ULDUIRoot::AddressTextCommitted(const FText& Text,ETextCommit::Type Method)
{
    if(bSplittingAddress||!AddressBox||!PortBox){return;}
    if(Method==ETextCommit::OnCleared){LastAddressInput=Text.ToString();return;}
    FString SplitHost,SplitPort;
    if(LDDemoEntry::SplitPastedEndpoint(Text.ToString(),SplitHost,SplitPort))
    {
        bSplittingAddress=true;
        LastAddressInput=SplitHost;
        AddressBox->SetText(FText::FromString(SplitHost));
        PortBox->SetText(FText::FromString(SplitPort));
        if(ULDStartPageDraft* Draft=StartDraft()){Draft->Address=SplitHost;Draft->Port=SplitPort;}
        bSplittingAddress=false;
    }
    else
    {
        LastAddressInput=Text.ToString();
    }
    // Enter in the address box is the 加入房间 button.
    if(Method==ETextCommit::OnEnter){Join();}
}

FString ULDUIRoot::ResolveRoomEndpoint() const
{
    int32 Port=7777;
    if(const UWorld* World=GetWorld();World&&World->URL.Port>0&&World->URL.Port<=65535)
    {
        Port=World->URL.Port;
    }
    else if(GConfig)
    {
        GConfig->GetInt(TEXT("URL"),TEXT("Port"),Port,GEngineIni);
    }
    FString ChosenIP=TEXT("127.0.0.1");
    if(ISocketSubsystem* Sockets=ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))
    {
        TArray<TSharedPtr<FInternetAddr>> Addresses;
        if(Sockets->GetLocalAdapterAddresses(Addresses))
        {
            int32 BestRank=0;
            for(const TSharedPtr<FInternetAddr>& Addr:Addresses)
            {
                if(!Addr.IsValid()){continue;}
                const FString Text=Addr->ToString(false);
                if(Text.IsEmpty()||Text.Contains(TEXT(":"))||Text==TEXT("0.0.0.0")||Text==TEXT("127.0.0.1")||Text.StartsWith(TEXT("169.254.")))
                {continue;}
                int32 Rank=1;
                if(Text.StartsWith(TEXT("192.168."))||Text.StartsWith(TEXT("10."))){Rank=3;}
                else if(Text.StartsWith(TEXT("172."))){Rank=2;}
                if(Rank>BestRank){BestRank=Rank;ChosenIP=Text;}
            }
        }
    }
    return FString::Printf(TEXT("%s:%d"),*ChosenIP,Port);
}

void ULDUIRoot::CopyRoomAddress()
{
    if(CachedRoomEndpoint.IsEmpty()){CachedRoomEndpoint=ResolveRoomEndpoint();}
    FPlatformApplicationMisc::ClipboardCopy(*CachedRoomEndpoint);
    LobbyLine=FString::Printf(TEXT("已复制 %s"),*CachedRoomEndpoint);
    LobbyLineAt=FPlatformTime::Seconds();
    bLobbyLineRefused=false;
    if(LobbyFeedback){LobbyFeedback->SetText(FText::FromString(LobbyLine));LobbyFeedback->SetColorAndOpacity(LDBroadcast::White);LobbyFeedback->SetVisibility(ESlateVisibility::SelfHitTestInvisible);}
}

void ULDUIRoot::TextCommitted(const FText&,ETextCommit::Type Method)
{
    if(Method==ETextCommit::OnEnter){SetKeyboardFocus();}
}

UUserWidget* ULDUIRoot::TextEditingOwner() const
{
    if(!FSlateApplication::IsInitialized()){return nullptr;}
    static const FName EditableText(TEXT("SEditableText"));
    static const FName MultiLineText(TEXT("SMultiLineEditableText"));
    const TSharedPtr<SWidget> Focused=FSlateApplication::Get().GetKeyboardFocusedWidget();
    if(!Focused.IsValid()||(Focused->GetType()!=EditableText&&Focused->GetType()!=MultiLineText)){return nullptr;}
    TArray<UUserWidget*,TInlineAllocator<8>> Candidates;
    Candidates.Add(const_cast<ULDUIRoot*>(this));
    if(const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()))
    {
        Candidates.Add(PC->ControlsUI.Get());
        Candidates.Add(PC->HUDUI.Get());
    }
    for(const TWeakObjectPtr<ULDPanel>& Panel:MainPanels){Candidates.Add(Panel.Get());}
    for(UUserWidget* Candidate:Candidates)
    {
        if(!Candidate){continue;}
        const TSharedPtr<SWidget> Root=Candidate->GetCachedWidget();
        for(TSharedPtr<SWidget> Ancestor=Focused;Root.IsValid()&&Ancestor.IsValid();Ancestor=Ancestor->GetParentWidget())
        {
            if(Ancestor==Root){return Candidate;}
        }
    }
    return nullptr;
}

bool ULDUIRoot::EndTextEditing()
{
    UUserWidget* Editor=TextEditingOwner();
    if(!Editor){return false;}
    // Focus returns to the owning panel so its own keys keep working; nothing typed is submitted or discarded.
    if(Editor!=this&&Editor->IsFocusable()){Editor->SetKeyboardFocus();}else{SetKeyboardFocus();}
    return true;
}

ULDPanel* ULDUIRoot::OpenMainPanel() const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return nullptr;}
    if(PanelOpen(PC->ControlsUI.Get())){return PC->ControlsUI.Get();}
    for(const TWeakObjectPtr<ULDPanel>& Panel:MainPanels){if(PanelOpen(Panel.Get())){return Panel.Get();}}
    return nullptr;
}

ELDUIMainPanel ULDUIRoot::ActiveMainPanel() const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return ELDUIMainPanel::None;}
    if(PanelOpen(PC->ControlsUI.Get())){return ELDUIMainPanel::Settings;}
    for(int32 Index=0;Index<MainPanelCount;++Index)
    {
        if(PanelOpen(MainPanels[Index].Get())){return static_cast<ELDUIMainPanel>(int32(ELDUIMainPanel::Choices)+Index);}
    }
    // The frontend main menu and the lobby are base pages; the Start page and the in-match menu are closable panels.
    if(PC->IsFrontend()){return bStartPage&&!bFrontendHidden?ELDUIMainPanel::Menu:ELDUIMainPanel::None;}
    return bMenuOpen?ELDUIMainPanel::Menu:ELDUIMainPanel::None;
}

ELDUIInputLayer ULDUIRoot::TopInputLayer() const
{
    if(TextEditingOwner()){return ELDUIInputLayer::TextEditing;}
    const ULDPanel* Open=OpenMainPanel();
    if(Confirm!=ELDRootConfirm::None||(Open&&Open->HasChildConfirmation())){return ELDUIInputLayer::ChildConfirmation;}
    return Open||ActiveMainPanel()!=ELDUIMainPanel::None?ELDUIInputLayer::MainPanel:ELDUIInputLayer::None;
}

ULDPanel* ULDUIRoot::YieldingConfirmation() const
{
    if(TextEditingOwner()||Confirm!=ELDRootConfirm::None){return nullptr;}
    ULDPanel* Open=OpenMainPanel();
    return Open&&Open->HasChildConfirmation()&&Open->ChildConfirmationYields()?Open:nullptr;
}

bool ULDUIRoot::CloseTopModal()
{
    if(EndTextEditing()){return true;}
    if(Confirm!=ELDRootConfirm::None){CloseConfirm();return true;}
    ULDPanel* Open=OpenMainPanel();
    if(!Open||!Open->HasChildConfirmation()){return false;}
    // A prompt that must be answered explicitly (keep or revert a display trial) still consumes Back.
    Open->CloseChildConfirmation();
    return true;
}

bool ULDUIRoot::CloseTopPanel()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return false;}
    if(ULDPanel* Open=OpenMainPanel())
    {
        Open->ClosePanel();
        return true;
    }
    // The read-only blueprint page lies over the menu, the lobby or the results: Back closes it first.
    if(PC->BuildBlueprints&&PC->BuildBlueprints->IsViewerOpen())
    {
        PC->BuildBlueprints->ToggleViewer();
        if(PC->IsFrontend()){RefreshMenuStates();}
        return true;
    }
    if(PC->IsFrontend()){return CloseHowTo()||CloseCodex()||CloseStartPage();}
    if(bMenuOpen){CloseMenu();return true;}
    return false;
}

void ULDUIRoot::ToggleMainPanel(ELDUIMainPanel Panel)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    // The root's own confirmation is modal: Back answers it before any panel may switch.
    if(!PC||!ConfirmLayer||Panel==ELDUIMainPanel::None||Confirm!=ELDRootConfirm::None){return;}
    ULDControlsPanel* SettingsPanel=PC->ControlsUI.Get();
    if(Panel==ELDUIMainPanel::Settings)
    {
        const bool bOpening=!PanelOpen(SettingsPanel);
        if(bOpening&&!CloseMainPanelsExcept(Panel)){return;}
        // Opening a main panel clears the local armed preview only; accepted orders keep running (MOVEMENT_INPUT_AND_CAMERA input ownership).
        if(bOpening){PC->CancelArmedCombat();}
        // One page at a time: the read-only blueprint viewer gives way to Settings instead of lying over it.
        if(bOpening&&PC->BuildBlueprints&&PC->BuildBlueprints->IsViewerOpen()){PC->BuildBlueprints->ToggleViewer();}
        PC->ToggleControlsPanel();
        return;
    }
    if(PC->IsFrontend())
    {
        // The main menu is the frontend's base page: Menu only closes Settings or the Start page and never quits.
        if(Panel!=ELDUIMainPanel::Menu){return;}
        if(PanelOpen(SettingsPanel)){SettingsPanel->ClosePanel();}else if(!CloseHowTo()&&!CloseCodex()){CloseStartPage();}
        return;
    }
    if(bInLobby){return;}
    if(Panel==ELDUIMainPanel::Menu)
    {
        if(bMenuOpen){CloseMenu();}
        else if(CloseMainPanelsExcept(Panel)){PC->CancelArmedCombat();OpenMenu();}
        return;
    }
    const int32 Index=MainPanelIndex(Panel);
    ULDPanel* Target=Index==INDEX_NONE?nullptr:MainPanels[Index].Get();
    if(!Target)
    {
        UE_LOG(LogLDUI,Warning,TEXT("LD_UI_MAIN_PANEL_UNREGISTERED %d"),int32(Panel));
        PC->PostIntentNotice(TEXT("该面板在当前版本尚未接入。"));
        return;
    }
    if(Target->IsPanelOpen()){Target->ClosePanel();}
    else if(CloseMainPanelsExcept(Panel)){PC->CancelArmedCombat();Target->OpenPanel();}
}

bool ULDUIRoot::ShowMainPanel(ELDUIMainPanel Panel)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const int32 Index=MainPanelIndex(Panel);
    ULDPanel* Target=Index==INDEX_NONE?nullptr:MainPanels[Index].Get();
    if(!PC||!Target||PC->IsFrontend()||bInLobby||Confirm!=ELDRootConfirm::None){return false;}
    if(Target->IsPanelOpen()){return true;}
    // A late event never replaces the menu or Settings the player opened afterwards.
    const ELDUIMainPanel Active=ActiveMainPanel();
    if(Active==ELDUIMainPanel::Menu||Active==ELDUIMainPanel::Settings){return false;}
    if(!CloseMainPanelsExcept(Panel)){return false;}
    PC->CancelArmedCombat();
    Target->OpenPanel();
    return Target->IsPanelOpen();
}

bool ULDUIRoot::CloseMainPanelsExcept(ELDUIMainPanel Keep)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return false;}
    // A panel that keeps itself open (its own confirmation, an unapplied draft) blocks the switch.
    if(Keep!=ELDUIMainPanel::Settings&&PanelOpen(PC->ControlsUI.Get())&&!PC->ControlsUI->ClosePanel()){return false;}
    for(int32 Index=0;Index<MainPanelCount;++Index)
    {
        ULDPanel* Other=MainPanels[Index].Get();
        if(Index!=MainPanelIndex(Keep)&&PanelOpen(Other)&&!Other->ClosePanel()){return false;}
    }
    if(!PC->IsFrontend()&&Keep!=ELDUIMainPanel::Menu&&bMenuOpen)
    {
        // ToggleControlsPanel dismisses the menu itself and takes over SetMenuOpen; other panels never suppress the world.
        if(Keep==ELDUIMainPanel::Settings){DismissMenu();}else{CloseMenu();}
    }
    return true;
}

void ULDUIRoot::RegisterMainPanel(ELDUIMainPanel Panel,ULDPanel* Widget)
{
    const int32 Index=MainPanelIndex(Panel);
    if(Index==INDEX_NONE)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_UI_MAIN_PANEL_REGISTRATION_REJECTED %d: only Choices and DevTest are registered panels."),int32(Panel));
        return;
    }
    MainPanels[Index]=Widget;
}

void ULDUIRoot::OpenMenu()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!MenuPage){return;}
    if(!bMenuOpen){LDWidgets::PlayCue(this,ELDAudioCue::UIMenuOpen);}
    bMenuOpen=true;
    MenuPage->SetVisibility(ESlateVisibility::Visible);
    PC->SetMenuOpen(true);
}

void ULDUIRoot::ToggleRules()
{
    if(!RulesPanel){return;}
    if(RulesPanel->IsVisible()){RulesPanel->SetVisibility(ESlateVisibility::Collapsed);return;}
    const FLDPublicMatchView* Match=CurrentMatch(GetWorld()->GetGameState<ALDGameState>());
    const bool bFinal=Match&&Match->Showdown.bStarted;
    ShowRulesTab(int32(LDHUD::RulesTabFor(Match?Match->Phase:ELDMatchPhase::Lobby,bFinal)));
    RulesPanel->SetVisibility(ESlateVisibility::Visible);
}

void ULDUIRoot::ShowRulesTab(int32 Tab)
{
    if(!RulesRows){return;}
    RulesTab=FMath::Clamp(Tab,0,int32(LDHUD::ERulesTab::Count)-1);
    for(int32 Index=0;Index<RulesTabCaptions.Num();++Index)
    {if(RulesTabCaptions[Index]){RulesTabCaptions[Index]->SetColorAndOpacity(Index==RulesTab?LDBroadcast::Ink:LDBroadcast::White);}}
    RulesRows->ClearChildren();
    // A long page (the reactions, the fifteen milestone tiers) uses a smaller line so every tab stays on one screen.
    const TArray<FString> Lines=LDHUD::RulesPage(LDHUD::ERulesTab(RulesTab),ResultDefinitions());
    const int32 Size=Lines.Num()>8?14:17;
    for(const FString& Line:Lines)
    {
        int32 Split=INDEX_NONE;
        UTextBlock* Row=Label(Line,Size,LDBroadcast::White);
        Row->SetAutoWrapText(true);
        // "名称：规则" pages lead with the name in gold.
        if(Line.FindChar(TEXT('：'),Split)&&Split<8)
        {
            auto* Pair=WidgetTree->ConstructWidget<UHorizontalBox>();
            UTextBlock* Name=Label(Line.Left(Split),Size,LDBroadcast::Gold);Name->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,Scaled(Size)));
            Pair->AddChildToHorizontalBox(Name)->SetPadding(FMargin(0,0,10,0));
            Row->SetText(FText::FromString(Line.Mid(Split+1)));
            Pair->AddChildToHorizontalBox(Row)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            RulesRows->AddChildToVerticalBox(Pair)->SetPadding(FMargin(0,2));
        }
        else{RulesRows->AddChildToVerticalBox(Row)->SetPadding(FMargin(0,4));}
    }
}

void ULDUIRoot::CloseMenu()
{
    if(!MenuPage){return;}
    if(RulesPanel){RulesPanel->SetVisibility(ESlateVisibility::Collapsed);}
    if(Confirm==ELDRootConfirm::LeaveRoom){CloseConfirm();}
    bMenuOpen=false;
    MenuPage->SetVisibility(ESlateVisibility::Collapsed);
    if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->SetMenuOpen(false);}
}

void ULDUIRoot::OpenConfirm(ELDRootConfirm Kind)
{
    const int32 Index=int32(Kind);
    if(Confirm!=ELDRootConfirm::None||!ConfirmRows.IsValidIndex(Index)||!ConfirmRows[Index]){return;}
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    // The listen Host's departure ends the whole room for every player (APP_SPEC 9).
    const bool bHost=(PC&&PC->OwnerState.bLobbyHost)||GetWorld()->GetNetMode()==NM_ListenServer;
    const FLDPublicMatchView* Match=CurrentMatch(GetWorld()->GetGameState<ALDGameState>());
    const bool bLobbyPhase=Match&&Match->Phase==ELDMatchPhase::Lobby;
    const bool bResultsPhase=Match&&Match->Phase==ELDMatchPhase::Results;
    FString Message;
    switch(Kind)
    {
    case ELDRootConfirm::Exit: Message=TEXT("确认退出游戏？");break;
    case ELDRootConfirm::Notice: Message=ConfirmNotice;break;
    default:
        Message=bHost?TEXT("你是房主：离开将结束整个房间，所有玩家返回主菜单。")
            :bLobbyPhase?TEXT("离开后将返回主菜单；房间继续运行，其他成员仍留在房间里。")
            :bResultsPhase?TEXT("离开后返回主菜单")
            :TEXT("离开后不能重新加入本局");
        break;
    }
    ConfirmText->SetText(FText::FromString(Message));
    for(int32 Row=0;Row<ConfirmRows.Num();++Row)
    {
        if(ConfirmRows[Row]){ConfirmRows[Row]->SetVisibility(Row==Index?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);}
    }
    Confirm=Kind;
    ConfirmLayer->SetVisibility(ESlateVisibility::Visible);
    for(USizeBox* Page:{FrontendPage.Get(),LobbyPage.Get(),MenuPage.Get()}){if(Page){Page->SetIsEnabled(false);}}
    ConfirmCancels[Index]->SetKeyboardFocus();
}

void ULDUIRoot::CloseConfirm()
{
    if(Confirm==ELDRootConfirm::None){return;}
    Confirm=ELDRootConfirm::None;
    ConfirmLayer->SetVisibility(ESlateVisibility::Collapsed);
    for(USizeBox* Page:{FrontendPage.Get(),LobbyPage.Get(),MenuPage.Get()}){if(Page){Page->SetIsEnabled(true);}}
    SetKeyboardFocus();
}

bool ULDUIRoot::PointerOverUI() const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(PC&&PC->Navigation->Enabled()&&PC->HUDUI&&PC->HUDUI->PointerOverUI()){return true;}
    if(!FSlateApplication::IsInitialized()){return false;}
    if(ConfirmLayer&&ConfirmLayer->IsVisible()){return true;}
    const FVector2D Pointer=FSlateApplication::Get().GetCursorPos();
    const UWidget* Surfaces[]={FrontendPage.Get(),LobbyPage.Get(),MenuPage.Get()};
    for(const UWidget* Surface:Surfaces)
    {
        if(Surface&&Surface->IsVisible()&&Surface->GetCachedGeometry().IsUnderLocation(Pointer)){return true;}
    }
    return false;
}

void ULDUIRoot::ToggleMenu()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return;}
    if(PC->IsFrontend()&&bFrontendHidden)
    {
        if(!PanelOpen(PC->ControlsUI.Get())){RestoreFrontendPage(*PC);}
        return;
    }
    ToggleMainPanel(ELDUIMainPanel::Menu);
}

void ULDUIRoot::DismissMenu()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return;}
    if(PC->IsFrontend())
    {
        // Settings replaces the frontend page; TickFrontend hands the same page back once Settings closes.
        if(FrontendPage&&!bFrontendHidden)
        {
            CloseConfirm();
            bFrontendHidden=true;
            bMenuOpen=false;
            FrontendPage->SetVisibility(ESlateVisibility::Collapsed);
            for(UWidget* Corner:FrontendCorners){Corner->SetVisibility(ESlateVisibility::Collapsed);}
            if(FrontendLogo){FrontendLogo->SetVisibility(ESlateVisibility::Collapsed);}
        }
        return;
    }
    if(Confirm==ELDRootConfirm::LeaveRoom){CloseConfirm();}
    if(bMenuOpen&&MenuPage){bMenuOpen=false;MenuPage->SetVisibility(ESlateVisibility::Collapsed);if(RulesPanel){RulesPanel->SetVisibility(ESlateVisibility::Collapsed);}}
}

FReply ULDUIRoot::NativeOnKeyDown(const FGeometry& Geometry,const FKeyEvent& Event)
{
    if(Event.GetKey()!=EKeys::Escape){return Super::NativeOnKeyDown(Geometry,Event);}
    if(!Event.IsRepeat())
    {
        if(TextEditingOwner()==this){EndTextEditing();}
        else if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()))
        {
            PC->V05Back();
        }
    }
    return FReply::Handled();
}

FReply ULDUIRoot::NativeOnPreviewKeyDown(const FGeometry& Geometry,const FKeyEvent& Event)
{
    if(Event.GetKey()==EKeys::Enter && Event.IsControlDown())
    {
        if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()); PC && !Event.IsRepeat() && PC->ToggleDevTestMenu())
        {return FReply::Handled();}
        if(Event.IsRepeat()) {return FReply::Handled();}
    }
    if(!Event.IsRepeat() && !TextEditingOwner() && ActiveMainPanel()!=ELDUIMainPanel::Settings && Confirm==ELDRootConfirm::None)
    {
        if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
            PC && PC->HandleContextualKeyPress(Event.GetKey(), Event.IsAltDown(), Event.IsControlDown(), Event.IsShiftDown()))
        {
            return FReply::Handled();
        }
    }
    return Super::NativeOnPreviewKeyDown(Geometry,Event);
}

void ULDUIRoot::LeaveRoom()
{
    CloseConfirm();
    if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());PC&&!PC->IsFrontend()&&PC->OwnerState.Match)
    {PC->LeaveDemoRoom();}
    else{UGameplayStatics::OpenLevel(this,LDDemoEntry::FrontendMap);}
}

void ULDUIRoot::Leave(){LeaveRoom();}
void ULDUIRoot::Exit(){UKismetSystemLibrary::QuitGame(this,GetOwningPlayer(),EQuitPreference::Quit,false);}
void ULDUIRoot::Resume(){if(bMenuOpen){CloseMenu();}}
void ULDUIRoot::Ready(){if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->SetDemoReady(!PC->OwnerState.bReady);}}
void ULDUIRoot::StartMatch(){if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->StartDemoMatch();}}
