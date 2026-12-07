#include "UI/LDControlsPanel.h"
#include "Audio/LDAudioSubsystem.h"
#include "Character/LDCameraSettings.h"
#include "Character/LDHitFeel.h"
#include "UI/LDControlSettings.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDWidgets.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDGameState.h"
#include "UI/LDUIRoot.h"
#include "UI/LDHUD.h"
#include "UI/LDFirstMatchGuide.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Slider.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "CoreGlobals.h"
#include "GameFramework/GameUserSettings.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

namespace
{
    using ECategory=ULDControlsPanel::ECategory;

    // Local presentation of the settings page only (on-air tokens, LDBroadcastStyle); no rule or value lives here. Square
    // faces, 2 px white rules for the chosen option, orange only for what is on and actionable.
    const FLinearColor ScrimColor=LDBroadcast::Ink.CopyWithNewOpacity(.72f);
    const FLinearColor HairlineColor(1.f,1.f,1.f,.14f);
    const FLinearColor ChosenFill=LDBroadcast::Raised;
    const FLinearColor ChosenHover=LDBroadcast::Raised;
    const FLinearColor ChosenEdge=LDBroadcast::White;
    const FLinearColor TabChosen=LDBroadcast::Raised;
    const FLinearColor FlatHover=LDBroadcast::Raised;
    const FLinearColor SwitchOnTrack=LDBroadcast::Orange;
    const FLinearColor SwitchOffTrack=LDBroadcast::Ink;
    const FLinearColor SwitchOffEdge=LDBroadcast::Mute;
    const FLinearColor SwitchOffKnob=LDBroadcast::Grey;
    const FLinearColor BarFill=LDBroadcast::Ink;
    const FLinearColor BarPendingFill=LDBroadcast::Raised;
    const FLinearColor CardFill=LDBroadcast::Panel;
    constexpr int32 TitleSize=26,TabSize=19,LabelSize=18,NoteSize=15,ValueSize=17,SectionSize=16,ActionSize=16;
    // Slate units at the 1080p reference; the control column and value widths leave room for 125% text.
    constexpr float PanelWidth=1280,ControlColumn=520,ValueWidth=170,KeyWidth=210;
    // One press of the camera pan speed arrows; the legal domain itself belongs to ULDControlSettings.
    constexpr float PanStepCmPerSec=300;
    constexpr int32 QualityLevels=5;
    // How long an applied window mode or resolution waits to be kept before it reverts by itself (a local UI timing).
    constexpr double DisplayTrialSeconds=15.;
    const TCHAR* const QualityNames[QualityLevels]={TEXT("低"),TEXT("中"),TEXT("高"),TEXT("极高"),TEXT("电影级")};
    constexpr ELDMinimapOrientation Orientations[]={ELDMinimapOrientation::Camera,ELDMinimapOrientation::Facing,ELDMinimapOrientation::North};
    const TCHAR* const VSyncHint=TEXT("与显示器刷新同步，消除画面撕裂；帧率最高等于刷新率。一帧来不及画完就要等下一次刷新，显卡吃紧时帧率会明显下降并增加操作延迟，可降低画质缓解。");
    // What each preset changes: the engine scalability groups (Engine\Config\BaseScalability.ini) and the fixed preset
    // render scales of PerfIndexValues_ResolutionQuality (50/71/87/100/100).
    const TCHAR* const QualityHints[QualityLevels]={
        TEXT("按 50% 分辨率渲染再放大；关闭实时全局光照与反射、环境光遮蔽和体积雾，阴影、材质、特效与视距都最简。最省显卡，画面明显变糊变平。"),
        TEXT("按 71% 分辨率渲染；简化的实时全局光照，屏幕空间反射，无体积雾，阴影与视距降低。"),
        TEXT("按 87% 分辨率渲染；实时全局光照与反射、体积雾和较精细的阴影。"),
        TEXT("按 100% 原生分辨率渲染；完整的实时全局光照与反射、更精细的阴影与特效。对显卡要求最高的常规档。"),
        TEXT("在极高基础上再提高阴影、光照、视距与纹理预算，面向截图与录像，不建议对局使用。")};
    // The unapplied-draft prompt names what Back does next, so it never just toggles the prompt away and back.
    const TCHAR* const CloseDraftText=TEXT("画面更改尚未应用；其他页已生效的更改会保留。再按“返回”或 Esc 将放弃画面更改并返回。");
    struct FWindowModeOption { EWindowMode::Type Mode; const TCHAR* Name; const TCHAR* Button; };
    constexpr FWindowModeOption WindowModes[] = {
        { EWindowMode::WindowedFullscreen, TEXT("无边框全屏"), TEXT("WindowModeBorderless") },
        { EWindowMode::Fullscreen, TEXT("独占全屏"), TEXT("WindowModeFullscreen") },
        { EWindowMode::Windowed, TEXT("窗口化"), TEXT("WindowModeWindowed") }
    };
    const TCHAR* WindowModeName(EWindowMode::Type Mode)
    {
        for (const auto& Entry : WindowModes) { if (Entry.Mode == Mode) { return Entry.Name; } }
        return TEXT("无边框全屏");
    }
    struct FFrameRateOption { float Value; const TCHAR* Label; const TCHAR* Button; };
    constexpr FFrameRateOption FrameRateOptions[] = {
        { 60.f, TEXT("60"), TEXT("FPSLimit60") },
        { 120.f, TEXT("120"), TEXT("FPSLimit120") },
        { 144.f, TEXT("144"), TEXT("FPSLimit144") },
        { 240.f, TEXT("240"), TEXT("FPSLimit240") },
        { 0.f, TEXT("无限制"), TEXT("FPSLimitUnlimited") }
    };
    FString FrameRateLabel(float Limit)
    {
        if (Limit <= 0.f) { return TEXT("无限制"); }
        for (const auto& Opt : FrameRateOptions)
        {
            if (Opt.Value > 0.f && FMath::IsNearlyEqual(Limit, Opt.Value, .5f)) { return Opt.Label; }
        }
        return FString::Printf(TEXT("%.0f"), Limit);
    }

    // Tab names are stable automation handles; titles are player-facing copy only.
    struct FCategoryInfo {const TCHAR* Title;const TCHAR* Tab;};
    const FCategoryInfo Categories[ULDControlsPanel::CategoryCount]={
        {TEXT("画面"),TEXT("TabDisplay")},{TEXT("音频"),TEXT("TabAudio")},{TEXT("操作"),TEXT("TabControls")},
        {TEXT("镜头"),TEXT("TabCamera")},{TEXT("界面"),TEXT("TabInterface")},{TEXT("特效"),TEXT("TabEffects")}};
    const TCHAR* CategoryTitle(ECategory Category){return Categories[int32(Category)].Title;}
    // The automation name of one effects row: "Feel" plus the console name after "ld.Feel.", then Lower/Higher/Value.
    FName EffectPart(int32 Field,const TCHAR* Suffix)
    {return FName(*(FString(TEXT("Feel"))+FString(LDHitFeel::Fields()[Field].ConsoleName).RightChop(8)+Suffix));}

    FName Part(FName Base,const TCHAR* Suffix){return FName(*(Base.ToString()+Suffix));}
    const TCHAR* OnOff(bool Value){return Value?TEXT("开"):TEXT("关");}
    FString QualityName(const Scalability::FQualityLevels& Quality)
    {const int32 Level=Quality.GetSingleQualityLevel();return Level>=0&&Level<QualityLevels?QualityNames[Level]:TEXT("自定义");}
    FString QualityHint(const Scalability::FQualityLevels& Quality)
    {
        const int32 Level=Quality.GetSingleQualityLevel();
        if(Level>=0&&Level<QualityLevels){return QualityHints[Level];}
        // The engine default (a fresh profile or restored defaults) is one preset's groups at render scale 0, which the
        // engine resolves from the display resolution; it matches no preset, so it reads as custom.
        const int32 Min=Quality.GetMinQualityLevel();
        if(Min>=0&&Min<QualityLevels)
        {
            Scalability::FQualityLevels Uniform=Quality;Uniform.SetFromSingleQualityLevel(Min);Uniform.ResolutionQuality=0.f;
            if(Uniform==Quality)
            {return FString::Printf(TEXT("默认：%s档效果，渲染分辨率由引擎按显示器分辨率自动选择（分辨率越高比例越低）；改选预设会改用该档的固定渲染比例。"),QualityNames[Min]);}
        }
        return TEXT("各项画质不属于同一预设；用箭头改选一个预设。");
    }
    FName OrientationButton(ELDMinimapOrientation Value)
    {return Value==ELDMinimapOrientation::Facing?FName(TEXT("MinimapFacing")):Value==ELDMinimapOrientation::North?FName(TEXT("MinimapNorth")):FName(TEXT("MinimapCamera"));}

    FSlateRoundedBoxBrush Face(const FLinearColor& Fill,const FLinearColor& Edge,float Radius=0.f,float EdgeWidth=1.f)
    {FSlateRoundedBoxBrush Brush(Fill,Radius,Edge,EdgeWidth);Brush.OutlineSettings.bUseBrushTransparency=true;return Brush;}
    UTextBlock* Text(UWidgetTree* Tree,const FString& Value,int32 Size,const FLinearColor& Color,FName Name=NAME_None)
    {auto* Label=LDWidgets::Text(Tree,Value,Size,Name);Label->SetColorAndOpacity(Color);return Label;}
    UButton* Find(UWidgetTree* Tree,FName Name){return CastChecked<UButton>(Tree->FindWidget(Name));}
    UTextBlock* Caption(UButton* Button){return CastChecked<UTextBlock>(Button->GetContent());}
    void Show(UWidget* Widget,bool bShown,ESlateVisibility Visible=ESlateVisibility::Visible)
    {Widget->SetVisibility(bShown?Visible:ESlateVisibility::Collapsed);}
    void SetNote(UTextBlock* Note,const FString& Value,const FLinearColor& Color)
    {Note->SetText(FText::FromString(Value));Note->SetColorAndOpacity(Color);Show(Note,!Value.IsEmpty(),ESlateVisibility::HitTestInvisible);}

    ULDCommandButton* MakeButton(UWidgetTree* Tree,const FString& Label,TFunction<void()> Action,FName Name,int32 Size)
    {
        auto* Result=LDWidgets::Button(Tree,Label,MoveTemp(Action),false,Name);auto* Words=Caption(Result);
        auto Font=Words->GetFont();Font.Size=Size;Words->SetFont(Font);Words->SetJustification(ETextJustify::Center);
        CastChecked<UButtonSlot>(Words->Slot)->SetHorizontalAlignment(HAlign_Center);
        return Result;
    }
    // Switches and tabs drop the button face at rest; hover and press still show where the pointer acts.
    void Flatten(UButton* Button,const FMargin& Spacing)
    {
        auto Style=Button->GetStyle();const auto None=Face(FLinearColor::Transparent,FLinearColor::Transparent);
        Style.Normal=None;Style.Disabled=None;Style.Hovered=Face(FlatHover,FLinearColor(1.f,1.f,1.f,.35f));
        Style.Pressed=Face(LDBroadcast::Panel,LDBroadcast::White);
        Style.NormalPadding=Spacing;Style.PressedPadding=Spacing;Button->SetStyle(Style);
    }
    // A chosen option, the capturing key and an available Apply take an amber face with a heavier edge, so the state reads
    // from the outline as well as the colour; the caption names the choice itself.
    void MarkChosen(UButton* Button,bool bChosen,const FButtonStyle& Rest)
    {
        FButtonStyle Style=Rest;
        if(bChosen){Style.Normal=Face(ChosenFill,ChosenEdge,0.f,2.f);Style.Hovered=Face(ChosenHover,ChosenEdge,0.f,2.f);Style.Pressed=Style.Hovered;}
        Button->SetStyle(Style);
    }
    // A flat strip: hairlines between rows and the underline of the shown tab.
    USizeBox* Strip(UWidgetTree* Tree,float Height,const FLinearColor& Color,FName Name=NAME_None)
    {
        auto* Line=Tree->ConstructWidget<UBorder>(UBorder::StaticClass(),Name);Line->SetBrush(FSlateColorBrush(FLinearColor::White));
        Line->SetBrushColor(Color);Line->SetPadding(FMargin(0));Line->SetVisibility(ESlateVisibility::HitTestInvisible);
        auto* Box=Tree->ConstructWidget<USizeBox>();Box->SetHeightOverride(Height);Box->SetContent(Line);return Box;
    }

    // A switch: track and knob plus the state word, so on and off never rely on colour alone.
    ULDCommandButton* Switch(UWidgetTree* Tree,FName Name,TFunction<void()> Action)
    {
        auto* Result=LDWidgets::Button(Tree,TEXT(""),MoveTemp(Action),false,Name);Flatten(Result,FMargin(6,6,12,6));
        auto* Row=Tree->ConstructWidget<UHorizontalBox>();Row->SetVisibility(ESlateVisibility::HitTestInvisible);
        auto* Track=Tree->ConstructWidget<UBorder>(UBorder::StaticClass(),Part(Name,TEXT("Track")));
        Track->SetPadding(FMargin(3));Track->SetVerticalAlignment(VAlign_Center);
        auto* Knob=Tree->ConstructWidget<UBorder>(UBorder::StaticClass(),Part(Name,TEXT("Knob")));
        auto* KnobBox=Tree->ConstructWidget<USizeBox>();KnobBox->SetWidthOverride(20);KnobBox->SetHeightOverride(20);KnobBox->SetContent(Knob);
        Track->SetContent(KnobBox);
        auto* TrackBox=Tree->ConstructWidget<USizeBox>();TrackBox->SetWidthOverride(50);TrackBox->SetHeightOverride(26);TrackBox->SetContent(Track);
        Row->AddChildToHorizontalBox(TrackBox)->SetVerticalAlignment(VAlign_Center);
        auto* State=Text(Tree,TEXT(""),ValueSize,LDHUDStyle::TextPrimary,Part(Name,TEXT("State")));State->SetAutoWrapText(false);
        auto* StateSlot=Row->AddChildToHorizontalBox(State);StateSlot->SetPadding(FMargin(12,0,0,0));StateSlot->SetVerticalAlignment(VAlign_Center);
        Result->SetContent(Row);
        return Result;
    }
    void SetSwitch(UWidgetTree* Tree,FName Name,bool bOn)
    {
        auto* Track=CastChecked<UBorder>(Tree->FindWidget(Part(Name,TEXT("Track"))));
        Track->SetBrush(Face(bOn?SwitchOnTrack:SwitchOffTrack,bOn?SwitchOnTrack:SwitchOffEdge,0.f,2.f));
        Track->SetHorizontalAlignment(bOn?HAlign_Right:HAlign_Left);
        CastChecked<UBorder>(Tree->FindWidget(Part(Name,TEXT("Knob"))))->SetBrush(Face(bOn?LDBroadcast::Ink:SwitchOffKnob,FLinearColor::Transparent,0.f));
        auto* State=CastChecked<UTextBlock>(Tree->FindWidget(Part(Name,TEXT("State"))));
        State->SetText(FText::FromString(OnOff(bOn)));State->SetColorAndOpacity(bOn?LDHUDStyle::TextPrimary:LDHUDStyle::TextSecondary);
    }
    // An ordered value between two arrows; an arrow at the end of the range is disabled instead of wrapping around.
    UHorizontalBox* Stepper(UWidgetTree* Tree,FName Lower,FName Higher,FName Value,TFunction<void()> OnLower,TFunction<void()> OnHigher)
    {
        auto* Row=Tree->ConstructWidget<UHorizontalBox>();
        auto Arrow=[Tree,Row](FName Name,const TCHAR* Glyph,TFunction<void()> Action)
        {
            auto* Box=Tree->ConstructWidget<USizeBox>();Box->SetWidthOverride(48);Box->SetContent(MakeButton(Tree,Glyph,MoveTemp(Action),Name,LabelSize));
            Row->AddChildToHorizontalBox(Box)->SetVerticalAlignment(VAlign_Center);
        };
        Arrow(Lower,TEXT("‹"),MoveTemp(OnLower));
        auto* Shown=Text(Tree,TEXT(""),ValueSize,LDHUDStyle::TextPrimary,Value);Shown->SetAutoWrapText(false);Shown->SetJustification(ETextJustify::Center);
        auto* ValueBox=Tree->ConstructWidget<USizeBox>();ValueBox->SetWidthOverride(ValueWidth);
        CastChecked<USizeBoxSlot>(ValueBox->SetContent(Shown))->SetVerticalAlignment(VAlign_Center);
        Row->AddChildToHorizontalBox(ValueBox)->SetVerticalAlignment(VAlign_Center);
        Arrow(Higher,TEXT("›"),MoveTemp(OnHigher));
        return Row;
    }
    void SetStepper(UWidgetTree* Tree,FName Lower,FName Higher,FName Value,const FString& Shown,bool bCanLower,bool bCanRaise)
    {
        CastChecked<UTextBlock>(Tree->FindWidget(Value))->SetText(FText::FromString(Shown));
        Find(Tree,Lower)->SetIsEnabled(bCanLower);Find(Tree,Higher)->SetIsEnabled(bCanRaise);
    }
    void AddSegment(UWidgetTree* Tree,UHorizontalBox* Row,FName Name,const FString& Label,TFunction<void()> Action)
    {Row->AddChildToHorizontalBox(MakeButton(Tree,Label,MoveTemp(Action),Name,ValueSize))->SetPadding(FMargin(0,0,6,0));}

    // One setting: its name and a one-line note on the left, its control in a fixed right column so every control starts on
    // the same edge. Returns the note, which a row may later rewrite with its current state.
    UTextBlock* AddRow(UWidgetTree* Tree,UVerticalBox* Page,const FString& Name,const FString& Note,UWidget* Control,bool bCompact=false)
    {
        auto* Row=Tree->ConstructWidget<UHorizontalBox>();
        auto* Words=Tree->ConstructWidget<UVerticalBox>();
        Words->AddChildToVerticalBox(Text(Tree,Name,LabelSize,LDHUDStyle::TextPrimary));
        auto* NoteText=Text(Tree,Note,NoteSize,LDHUDStyle::TextSecondary);
        Words->AddChildToVerticalBox(NoteText)->SetPadding(FMargin(0,4,0,0));
        Show(NoteText,!Note.IsEmpty(),ESlateVisibility::HitTestInvisible);
        auto* WordsSlot=Row->AddChildToHorizontalBox(Words);WordsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        WordsSlot->SetVerticalAlignment(VAlign_Center);WordsSlot->SetPadding(FMargin(0,0,24,0));
        auto* Column=Tree->ConstructWidget<USizeBox>();Column->SetWidthOverride(ControlColumn);
        auto* ControlSlot=CastChecked<USizeBoxSlot>(Column->SetContent(Control));
        ControlSlot->SetHorizontalAlignment(HAlign_Left);ControlSlot->SetVerticalAlignment(VAlign_Center);
        Row->AddChildToHorizontalBox(Column)->SetVerticalAlignment(VAlign_Center);
        Page->AddChildToVerticalBox(Row)->SetPadding(bCompact?FMargin(6,7):FMargin(6,14));
        Page->AddChildToVerticalBox(Strip(Tree,1,HairlineColor));
        return NoteText;
    }
    void AddSection(UWidgetTree* Tree,UVerticalBox* Page,const TCHAR* Title)
    {Page->AddChildToVerticalBox(Text(Tree,Title,SectionSize,LDHUDStyle::TextSecondary))->SetPadding(FMargin(6,24,6,4));}

    // A confirmation: its question, then its answers in one row.
    UVerticalBox* ChildRows(UWidgetTree* Tree,const FString& Prompt,TObjectPtr<UTextBlock>* OutPrompt=nullptr)
    {
        auto* Box=Tree->ConstructWidget<UVerticalBox>();Box->SetVisibility(ESlateVisibility::Collapsed);
        auto* Words=Text(Tree,Prompt,LabelSize-1,LDHUDStyle::TextPrimary);Box->AddChildToVerticalBox(Words);
        Box->AddChildToVerticalBox(Tree->ConstructWidget<UHorizontalBox>())->SetPadding(FMargin(0,12,0,0));
        if(OutPrompt){*OutPrompt=Words;}
        return Box;
    }
    void AddChoice(UWidgetTree* Tree,UVerticalBox* Rows,const TCHAR* Label,FName Name,TFunction<void()> Action)
    {CastChecked<UHorizontalBox>(Rows->GetChildAt(1))->AddChildToHorizontalBox(MakeButton(Tree,Label,MoveTemp(Action),Name,ActionSize))->SetPadding(FMargin(0,0,10,0));}
    // Keeps a whole row (its control and its result line) in view, also at the bottom edge of a page.
    UWidget* RowOf(UWidget* Note){return Note&&Note->GetParent()?Note->GetParent()->GetParent():nullptr;}
    void RevealRow(UWidget* Row)
    {
        for(UWidget* Parent=Row?Row->GetParent():nullptr;Parent;Parent=Parent->GetParent())
        {if(auto* List=Cast<UScrollBox>(Parent)){List->ScrollWidgetIntoView(Row,false,EDescendantScrollDestination::IntoView,8);return;}}
    }
    int32 BindingIndex(FName Action)
    {return ULDControlSettings::Definitions().IndexOfByPredicate([Action](const FLDControlBinding& B){return B.Action==Action;});}
}

TSharedRef<SWidget> ULDControlsPanel::RebuildWidget()
{
    SetIsFocusable(true);
    if(!Feedback)
    {
        // Every interactive control is built once under a stable name (automation and Back routing find it by name, never by
        // copy); later refreshes only change text, faces, enablement and visibility.
        UWidgetTree* Tree=WidgetTree;
        auto* Canvas=Tree->ConstructWidget<UCanvasPanel>();Tree->RootWidget=Canvas;
        // The world keeps running under Settings (MOVEMENT_INPUT_AND_CAMERA input ownership); the scrim only separates the page from it.
        auto* Scrim=Tree->ConstructWidget<UBorder>();Scrim->SetBrush(FSlateColorBrush(FLinearColor::White));Scrim->SetBrushColor(ScrimColor);
        Scrim->SetVisibility(ESlateVisibility::HitTestInvisible);
        auto* ScrimSlot=Canvas->AddChildToCanvas(Scrim);ScrimSlot->SetAnchors(FAnchors(0,0,1,1));ScrimSlot->SetOffsets(FMargin(0));
        auto* Main=Tree->ConstructWidget<UVerticalBox>();
        // A fixed reading width centred on any desktop aspect; the height follows the window and each page scrolls.
        auto* Frame=Canvas->AddChildToCanvas(LDWidgets::Panel(Tree,Main,FMargin(32,24,32,20)));
        Frame->SetAnchors(FAnchors(.5f,.05f,.5f,.95f));Frame->SetAlignment(FVector2D(.5f,0));Frame->SetOffsets(FMargin(0,0,PanelWidth,0));

        auto* Header=Tree->ConstructWidget<UHorizontalBox>();Main->AddChildToVerticalBox(Header);
        auto* Title=Text(Tree,TEXT("设置"),TitleSize,LDHUDStyle::TextPrimary);Title->SetAutoWrapText(false);
        Header->AddChildToHorizontalBox(Title)->SetVerticalAlignment(VAlign_Bottom);
        Header->AddChildToHorizontalBox(Tree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        MatchNote=Text(Tree,TEXT("对局不会暂停，角色仍在场上"),NoteSize,LDHUDStyle::TextWarning,TEXT("MatchNote"));MatchNote->SetAutoWrapText(false);
        Header->AddChildToHorizontalBox(MatchNote)->SetVerticalAlignment(VAlign_Bottom);

        auto* Tabs=Tree->ConstructWidget<UHorizontalBox>();Main->AddChildToVerticalBox(Tabs)->SetPadding(FMargin(0,18,0,0));
        for(int32 Index=0;Index<CategoryCount;++Index)
        {
            const ECategory Target=static_cast<ECategory>(Index);
            auto* Tab=MakeButton(Tree,Categories[Index].Title,[this,Target](){ShowCategory(Target);},Categories[Index].Tab,TabSize);
            Flatten(Tab,FMargin(24,9));
            auto* Column=Tree->ConstructWidget<UVerticalBox>();Column->AddChildToVerticalBox(Tab);
            Column->AddChildToVerticalBox(Strip(Tree,3,FLinearColor::Transparent,Part(Categories[Index].Tab,TEXT("Line"))));
            Tabs->AddChildToHorizontalBox(Column)->SetPadding(FMargin(0,0,4,0));
        }
        Main->AddChildToVerticalBox(Strip(Tree,1,HairlineColor));

        auto* Body=Tree->ConstructWidget<UVerticalBox>();Main->AddChildToVerticalBox(Body)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        auto AddPage=[this,Body](UWidget* Page){Pages.Add(Page);Body->AddChildToVerticalBox(Page)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));};
        auto NewPage=[Tree](UScrollBox*& Scroll)
        {
            Scroll=Tree->ConstructWidget<UScrollBox>();Scroll->SetScrollBarVisibility(ESlateVisibility::Visible);
            auto* Content=Tree->ConstructWidget<UVerticalBox>();
            CastChecked<UScrollBoxSlot>(Scroll->AddChild(Content))->SetPadding(FMargin(0,4,18,16));return Content;
        };

        // Display: the draft rows, and the apply bar that stays in view below the page's own scroll.
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            auto* Page=Tree->ConstructWidget<UVerticalBox>();Page->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            Content->AddChildToVerticalBox(Text(Tree,TEXT("调整窗口模式、分辨率、帧率上限、垂直同步与整体画质；本页更改点击“应用”后生效。"),NoteSize,LDHUDStyle::TextSecondary))
                ->SetPadding(FMargin(6,16,6,4));
            DisplayUnavailable=Text(Tree,TEXT(""),LabelSize,LDHUDStyle::TextWarning);DisplayUnavailable->SetVisibility(ESlateVisibility::Collapsed);
            Content->AddChildToVerticalBox(DisplayUnavailable)->SetPadding(FMargin(6,12));
            DisplayRows=Tree->ConstructWidget<UVerticalBox>();Content->AddChildToVerticalBox(DisplayRows);
            // Every draft edit is a new request, so an apply the instance refused may be tried again.
            auto* ModeSegs=Tree->ConstructWidget<UHorizontalBox>();
            for(const auto& Opt:WindowModes)
            {
                const EWindowMode::Type Mode=Opt.Mode;
                AddSegment(Tree,ModeSegs,Opt.Button,Opt.Name,[this,Mode]()
                {
                    DisplayDraft.WindowMode=Mode;
                    if(Mode==EWindowMode::WindowedFullscreen)
                    {
                        if(const auto* Live=GEngine?GEngine->GetGameUserSettings():nullptr)
                        {
                            const FIntPoint Desktop=Live->GetDesktopResolution();
                            if(Desktop.X>=640&&Desktop.Y>=360){DisplayDraft.Resolution=Desktop;}
                        }
                    }
                    EditDisplayDraft();
                });
            }
            WindowModeNote=AddRow(Tree,DisplayRows,TEXT("窗口模式"),TEXT("无边框全屏切换窗口最快；独占全屏与窗口化可自由改选分辨率。"),ModeSegs);
            ResolutionNote=AddRow(Tree,DisplayRows,TEXT("分辨率"),TEXT("窗口化与独占全屏下可选本机支持的分辨率；无边框全屏固定使用桌面分辨率。"),
                Stepper(Tree,TEXT("ResolutionDraftLower"),TEXT("ResolutionDraftHigher"),TEXT("ResolutionDraftValue"),
                    [this](){StepResolution(-1);},[this](){StepResolution(1);}));
            auto* FpsSegs=Tree->ConstructWidget<UHorizontalBox>();
            for(const auto& Opt:FrameRateOptions)
            {
                const float Limit=Opt.Value;
                AddSegment(Tree,FpsSegs,Opt.Button,Opt.Label,[this,Limit](){DisplayDraft.FrameRateLimit=Limit;EditDisplayDraft();});
            }
            FrameRateNote=AddRow(Tree,DisplayRows,TEXT("帧率上限"),TEXT("限制最高帧率以稳定帧耗时与显卡负载；无限制则不主动限帧。"),FpsSegs);
            VSyncNote=AddRow(Tree,DisplayRows,TEXT("垂直同步"),VSyncHint,
                Switch(Tree,TEXT("VSyncDraft"),[this](){DisplayDraft.bVSync=!DisplayDraft.bVSync;EditDisplayDraft();}));
            QualityNote=AddRow(Tree,DisplayRows,TEXT("画质"),QualityHint(DisplayDraft.Quality),Stepper(Tree,TEXT("QualityDraftLower"),TEXT("QualityDraftHigher"),
                TEXT("QualityDraftValue"),[this](){StepQuality(-1);},[this](){StepQuality(1);}));
            DisplayBar=Tree->ConstructWidget<UBorder>();DisplayBar->SetPadding(FMargin(18,10,10,10));
            auto* Bar=Tree->ConstructWidget<UHorizontalBox>();DisplayBar->SetContent(Bar);
            DisplayFeedback=Text(Tree,TEXT(""),NoteSize+1,LDHUDStyle::TextSecondary);
            auto* FeedbackSlot=Bar->AddChildToHorizontalBox(DisplayFeedback);FeedbackSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            FeedbackSlot->SetVerticalAlignment(VAlign_Center);FeedbackSlot->SetPadding(FMargin(0,0,16,0));
            auto BarButton=[Tree,Bar](const TCHAR* Label,FName Name,TFunction<void()> Action)
            {auto* Placed=Bar->AddChildToHorizontalBox(MakeButton(Tree,Label,MoveTemp(Action),Name,ActionSize));Placed->SetVerticalAlignment(VAlign_Center);Placed->SetPadding(FMargin(8,0,0,0));};
            BarButton(TEXT("重试保存"),TEXT("RetryDisplaySave"),[this]()
            {
                if(auto* Owner=SettingsInstance.Get())
                {
                    SetDisplayMessage(Owner->RetryDisplaySave());SeenDisplayStatus=Owner->GetDisplaySettingsResult().Status;
                    AdoptVerifiedDisplay();PopulateDisplay();
                }
            });
            BarButton(TEXT("撤销更改"),TEXT("RevertDisplayDraft"),[this]()
            {
                // A save that still failed keeps its own message beside its retry; otherwise the bar confirms the revert.
                RefreshDisplayDraft();
                if(bDisplayAvailable&&DisplayMessage.IsEmpty()){DisplayMessage=TEXT("已撤销未应用的画面更改。");bDisplayMessageProblem=false;PopulateDisplay();}
            });
            BarButton(TEXT("应用"),TEXT("ApplyDisplayDraft"),[this](){ApplyDisplay();});
            Page->AddChildToVerticalBox(DisplayBar)->SetPadding(FMargin(0,8,0,0));
            AddPage(Page);
        }
        // Audio
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            // The five buses (AUDIO_AND_FEEL): one 0–100% slider each with its percentage beside it. Master scales the
            // other four. Releasing a slider (or a keyboard step) plays that bus's own sample; music and ambience are heard as
            // they play.
            struct FBusRow{ELDAudioBus Bus;const TCHAR* Widget;const TCHAR* Label;const TCHAR* Note;};
            static const FBusRow Rows[]={
                {ELDAudioBus::Master,TEXT("MasterVolume"),TEXT("总音量"),TEXT("全部声音。")},
                {ELDAudioBus::Music,TEXT("MusicVolume"),TEXT("音乐"),TEXT("背景音乐。")},
                {ELDAudioBus::Sfx,TEXT("SfxVolume"),TEXT("音效"),TEXT("出手、命中、技能与场景事件。")},
                {ELDAudioBus::UI,TEXT("UiVolume"),TEXT("界面"),TEXT("按钮、提示与播报。")},
                {ELDAudioBus::Ambience,TEXT("AmbienceVolume"),TEXT("环境"),TEXT("街道、海浪、山鸟与校园背景声。")}};
            for(const FBusRow& Bus:Rows)
            {
                const int32 Index=int32(Bus.Bus);
                auto* Slider=Tree->ConstructWidget<USlider>(USlider::StaticClass(),Bus.Widget);
                Slider->SetMinValue(0);Slider->SetMaxValue(1);Slider->SetStepSize(.05f);Slider->IsFocusable=true;
                Slider->SetSliderBarColor(LDBroadcast::Mute);Slider->SetSliderHandleColor(LDBroadcast::Orange);
                FSliderStyle SliderStyle=Slider->GetWidgetStyle();SliderStyle.BarThickness=4;Slider->SetWidgetStyle(SliderStyle);
                auto* Row=Tree->ConstructWidget<UHorizontalBox>();
                auto* SliderBox=Tree->ConstructWidget<USizeBox>();SliderBox->SetWidthOverride(320);SliderBox->SetHeightOverride(32);SliderBox->SetContent(Slider);
                Row->AddChildToHorizontalBox(SliderBox)->SetVerticalAlignment(VAlign_Center);
                auto* Value=Text(Tree,TEXT(""),ValueSize,LDHUDStyle::TextPrimary);Value->SetAutoWrapText(false);
                auto* ValueSlot=Row->AddChildToHorizontalBox(Value);ValueSlot->SetPadding(FMargin(16,0,0,0));ValueSlot->SetVerticalAlignment(VAlign_Center);
                BusSliders[Index]=Slider;BusValues[Index]=Value;
                switch(Bus.Bus)
                {
                case ELDAudioBus::Master:Slider->OnValueChanged.AddDynamic(this,&ULDControlsPanel::HandleMasterVolumeChanged);break;
                case ELDAudioBus::Music:Slider->OnValueChanged.AddDynamic(this,&ULDControlsPanel::HandleMusicVolumeChanged);break;
                case ELDAudioBus::Sfx:Slider->OnValueChanged.AddDynamic(this,&ULDControlsPanel::HandleSfxVolumeChanged);break;
                case ELDAudioBus::Ambience:Slider->OnValueChanged.AddDynamic(this,&ULDControlsPanel::HandleAmbienceVolumeChanged);break;
                default:Slider->OnValueChanged.AddDynamic(this,&ULDControlsPanel::HandleUiVolumeChanged);break;
                }
                Slider->OnMouseCaptureBegin.AddDynamic(this,&ULDControlsPanel::HandleVolumeMouseCaptureBegin);Slider->OnMouseCaptureEnd.AddDynamic(this,&ULDControlsPanel::HandleVolumeMouseCaptureEnd);
                Slider->OnControllerCaptureBegin.AddDynamic(this,&ULDControlsPanel::HandleVolumeControllerCaptureBegin);Slider->OnControllerCaptureEnd.AddDynamic(this,&ULDControlsPanel::HandleVolumeControllerCaptureEnd);
                AddRow(Tree,Content,Bus.Label,Bus.Note,Row);
            }
            AddPage(Scroll);
        }
        // Controls: quick cast, then one row per registered action with its key in the right column.
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            AddSection(Tree,Content,TEXT("施法"));
            // Quick cast (on by default): < 0.18s tap casts immediately toward the pointer; >= 0.18s hold shows preview and casts on release.
            AddRow(Tree,Content,TEXT("快速施法"),TEXT("短按不足 0.18 秒立即朝指针施放；按住满 0.18 秒显示瞄准预览并在松开时施放。"),
                Switch(Tree,TEXT("ToggleQuickCast"),[this](){ChangePreference([](auto& S){S.bQuickCast=!S.bQuickCast;});}));
            // Auto attack after cast (on by default): a completed Q/W cast order continues with an ordinary attack order.
            AddRow(Tree,Content,TEXT("施法后自动攻击"),TEXT("技能施放完成后继续攻击：对单位技能攻击其目标；对地面/方向技能恢复攻击施法前的可见目标。"),
                Switch(Tree,TEXT("ToggleAutoAttackAfterCast"),[this](){ChangePreference([](auto& S){S.bAutoAttackAfterCast=!S.bAutoAttackAfterCast;});}));
            AddSection(Tree,Content,TEXT("按键"));
            Content->AddChildToVerticalBox(Text(Tree,TEXT("点击右侧按键框，再按下新的键盘按键或鼠标按键即可更改；Esc 取消。"),NoteSize,LDHUDStyle::TextSecondary))
                ->SetPadding(FMargin(6,0,6,6));
            for(const FLDControlBinding& Binding:ULDControlSettings::Definitions())
            {
                const FName Id=Binding.Action;
                auto* Key=MakeButton(Tree,TEXT(""),[this,Id](){BeginCapture(Id);},Part(TEXT("Bind"),*Id.ToString()),ValueSize);
                auto* KeyBox=Tree->ConstructWidget<USizeBox>();KeyBox->SetMinDesiredWidth(KeyWidth);KeyBox->SetContent(Key);
                BindingKeys.Add(Key);
                BindingNotes.Add(AddRow(Tree,Content,Binding.Label,TEXT(""),KeyBox,true));
            }
            AddPage(Scroll);
        }
        // Camera
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            auto* Distance=Tree->ConstructWidget<UHorizontalBox>();
            ZoomValue=Text(Tree,TEXT(""),ValueSize,LDHUDStyle::TextPrimary);ZoomValue->SetAutoWrapText(false);
            auto* ZoomBox=Tree->ConstructWidget<USizeBox>();ZoomBox->SetWidthOverride(ValueWidth);
            CastChecked<USizeBoxSlot>(ZoomBox->SetContent(ZoomValue))->SetVerticalAlignment(VAlign_Center);
            Distance->AddChildToHorizontalBox(ZoomBox)->SetVerticalAlignment(VAlign_Center);
            Distance->AddChildToHorizontalBox(MakeButton(Tree,TEXT("采用推荐镜头"),[this](){ChangePreference([](auto& S){S.UseRecommendedCameraZoom();});},
                TEXT("UseRecommendedCameraZoom"),ActionSize))->SetVerticalAlignment(VAlign_Center);
            AddRow(Tree,Content,TEXT("镜头距离"),FString::Printf(TEXT("推荐 %.1f 米，只修改距离；对局中用鼠标滚轮随时缩放。"),LDCamera::DefaultArmLength/100.f),Distance);
            AddRow(Tree,Content,TEXT("边缘平移"),TEXT("鼠标移到屏幕边缘时平移镜头。"),
                Switch(Tree,TEXT("ToggleEdgePan"),[this](){ChangePreference([](auto& S){S.bEdgePan=!S.bEdgePan;});}));
            FollowNote=AddRow(Tree,Content,TEXT("开局镜头跟随"),TEXT(""),
                Switch(Tree,TEXT("ToggleStartFollow"),[this](){ChangePreference([](auto& S){S.bStartFollowing=!S.bStartFollowing;});}));
            AddRow(Tree,Content,TEXT("镜头平移速度"),TEXT("键盘与边缘平移时镜头移动的速度，只影响镜头。"),Stepper(Tree,TEXT("SlowerCameraPan"),TEXT("FasterCameraPan"),TEXT("CameraPanValue"),
                [this](){ChangePreference([](auto& S){S.CameraPanCmPerSec=FMath::Max(S.CameraPanCmPerSec-PanStepCmPerSec,ULDControlSettings::MinCameraPanCmPerSec);});},
                [this](){ChangePreference([](auto& S){S.CameraPanCmPerSec=FMath::Min(S.CameraPanCmPerSec+PanStepCmPerSec,ULDControlSettings::MaxCameraPanCmPerSec);});}));
            AddPage(Scroll);
        }
        // Interface: text size and minimap, then the two diagnostic overlays.
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            AddSection(Tree,Content,TEXT("战斗反馈"));
            auto* EffectsScale=Tree->ConstructWidget<UHorizontalBox>();
            AddSegment(Tree,EffectsScale,TEXT("CombatEffectsFull"),TEXT("标准"),[this](){ChangePreference([](auto& S){S.bReduceCombatEffects=false;});});
            AddSegment(Tree,EffectsScale,TEXT("CombatEffectsReduced"),TEXT("降低"),[this](){ChangePreference([](auto& S){S.bReduceCombatEffects=true;});});
            AddRow(Tree,Content,TEXT("战斗特效强度"),TEXT("降低临时冲击闪光、命中火花和施法光效；不影响角色动作、状态标记或战斗结果。"),EffectsScale);
            AddRow(Tree,Content,TEXT("镜头震动"),TEXT("自己打中目标时镜头沿出手方向轻顿，只影响本地画面。"),
                Switch(Tree,TEXT("ToggleCameraShake"),[this](){ChangePreference([](auto& S){S.bCameraShake=!S.bCameraShake;});}));
            AddSection(Tree,Content,TEXT("界面"));
            auto* Sizes=Tree->ConstructWidget<UHorizontalBox>();
            AddSegment(Tree,Sizes,TEXT("TextScale100"),TEXT("100%"),[this](){ChangePreference([](auto& S){S.TextScale=1;});});
            AddSegment(Tree,Sizes,TEXT("TextScale125"),TEXT("125%"),[this](){ChangePreference([](auto& S){S.TextScale=1.25f;});});
            AddRow(Tree,Content,TEXT("文字大小"),TEXT("设置、菜单与 HUD 的文字大小。"),Sizes);
            auto* Orientation=Tree->ConstructWidget<UHorizontalBox>();
            for(const ELDMinimapOrientation Option:Orientations)
            {
                AddSegment(Tree,Orientation,OrientationButton(Option),ULDControlSettings::MinimapOrientationLabel(Option),
                    [this,Option](){ChangePreference([Option](auto& S){S.MinimapOrientation=Option;});});
            }
            AddRow(Tree,Content,TEXT("小地图朝向"),TEXT("小地图的上方朝向；只旋转显示，不改变能看到的内容。"),Orientation);
            AddRow(Tree,Content,TEXT("色盲友好血条（红绿色弱）"),TEXT("将己方/友方血条改为高对比度蓝色，敌方血条改为琥珀橙色（Okabe-Ito 配色）。"),
                Switch(Tree,TEXT("ToggleColorblind"),[this](){ChangePreference([](auto& S){S.bColorblindMode=!S.bColorblindMode;});}));
            AddRow(Tree,Content,TEXT("首局引导"),TEXT("打完第一局就不再提示；重置后下一局再提示一次。"),
                MakeButton(Tree,TEXT("重置首局引导"),[this]()
                {
                    LDFirstMatchGuide::Reset();
                    SetFeedback(TEXT("首局引导已重置，下一局再提示一次。"),false);
                },TEXT("ResetFirstMatchGuide"),ActionSize));
            AddSection(Tree,Content,TEXT("诊断"));
            AddRow(Tree,Content,TEXT("网络诊断"),TEXT("在右上角显示延迟、抖动、丢包与移动校正。"),
                Switch(Tree,TEXT("ToggleNetworkDiagnostics"),[this](){ChangePreference([](auto& S){S.bShowNetworkDiagnostics=!S.bShowNetworkDiagnostics;});}));
            AddRow(Tree,Content,TEXT("FPS 显示"),TEXT("在右上角显示帧率与帧耗时。"),
                Switch(Tree,TEXT("ToggleFPS"),[this](){ChangePreference([](auto& S){S.bShowFPS=!S.bShowFPS;});}));
            // Off in every new world and never saved; only a match world has the HUD that draws it.
            ArtPerformanceRow=RowOf(AddRow(Tree,Content,TEXT("美术性能检测"),
                TEXT("右上角显示本机每帧 DP、面数估算和视野内粒子数；编辑器里是整个进程的总量，GPU 粒子读数有延迟。不保存。"),
                Switch(Tree,TEXT("ToggleArtPerformance"),[this](){ToggleArtPerformance();})));
            AddPage(Scroll);
        }
        // Effects: one stepper per hit-feel tunable, grouped by its section; a change shows on the next hit.
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            Content->AddChildToVerticalBox(Text(Tree,TEXT("调整出手轨迹、命中停顿、推镜、闪光、粒子、音效与拟声字，下一次出手或命中即可看到或听到。数值只在本次运行有效，不写入设置文件。"),
                NoteSize,LDHUDStyle::TextSecondary))->SetPadding(FMargin(6,16,6,4));
            const TConstArrayView<LDHitFeel::FField> Fields=LDHitFeel::Fields();
            const TCHAR* Section=nullptr;
            for(int32 Field=0;Field<Fields.Num();++Field)
            {
                if(!Section||FCString::Strcmp(Section,Fields[Field].Section)!=0){Section=Fields[Field].Section;AddSection(Tree,Content,Section);}
                AddRow(Tree,Content,Fields[Field].Label,TEXT(""),Stepper(Tree,EffectPart(Field,TEXT("Lower")),EffectPart(Field,TEXT("Higher")),
                    EffectPart(Field,TEXT("Value")),[this,Field](){StepEffect(Field,-1);},[this,Field](){StepEffect(Field,1);}),true);
            }
            AddPage(Scroll);
        }

        // Confirmations open right above the footer buttons that ask for them.
        auto* Card=Tree->ConstructWidget<UBorder>();Card->SetBrush(Face(CardFill,ChosenEdge));Card->SetPadding(FMargin(20,14));
        Card->SetVisibility(ESlateVisibility::Collapsed);ConfirmCard=Card;
        auto* CardRows=Tree->ConstructWidget<UVerticalBox>();Card->SetContent(CardRows);
        ResetRows=ChildRows(Tree,TEXT(""),&ResetPrompt);CardRows->AddChildToVerticalBox(ResetRows);
        AddChoice(Tree,ResetRows,TEXT("恢复默认"),TEXT("ConfirmLocalReset"),[this](){ConfirmResetDefaults();});
        AddChoice(Tree,ResetRows,TEXT("取消"),TEXT("KeepLocalPreferences"),[this](){ShowChild(EChildConfirmation::None);});
        RecoveryRows=ChildRows(Tree,TEXT("用当前生效的名称、按键、镜头、文字、小地图、诊断、战斗反馈与音量偏好替换无法读取或不兼容的设置文件？确认前旧文件保持不变。"));
        CardRows->AddChildToVerticalBox(RecoveryRows);
        AddChoice(Tree,RecoveryRows,TEXT("替换设置文件"),TEXT("ConfirmRecovery"),[this]()
        {
            ShowChild(EChildConfirmation::None);
            if(auto* Instance=SettingsInstance.Get()){const auto Result=Instance->ConfirmLocalSettingsRecovery();SetFeedback(Result.Message,!Result.IsSaved());}
            Populate();
        });
        AddChoice(Tree,RecoveryRows,TEXT("保持文件不变"),TEXT("KeepSettingsFile"),[this](){ShowChild(EChildConfirmation::None);});
        CloseRows=ChildRows(Tree,CloseDraftText,&CloseDraftPrompt);CardRows->AddChildToVerticalBox(CloseRows);
        AddChoice(Tree,CloseRows,TEXT("应用并返回"),TEXT("ApplyDisplayAndReturn"),[this](){ApplyDisplayAndReturn();});
        AddChoice(Tree,CloseRows,TEXT("放弃更改并返回"),TEXT("DiscardDisplayDraft"),[this](){ForceClose();});
        AddChoice(Tree,CloseRows,TEXT("继续编辑"),TEXT("ContinueEditing"),[this](){ShowChild(EChildConfirmation::None);});
        TrialRows=ChildRows(Tree,TEXT(""),&TrialPrompt);CardRows->AddChildToVerticalBox(TrialRows);
        AddChoice(Tree,TrialRows,TEXT("保留"),TEXT("KeepDisplayChange"),[this](){KeepDisplayTrial();});
        AddChoice(Tree,TrialRows,TEXT("恢复"),TEXT("RevertDisplayChange"),[this](){RevertDisplayTrial();});
        Main->AddChildToVerticalBox(Card)->SetPadding(FMargin(0,12,0,0));

        Main->AddChildToVerticalBox(Strip(Tree,1,HairlineColor))->SetPadding(FMargin(0,12,0,0));
        auto* Footer=Tree->ConstructWidget<UHorizontalBox>();Main->AddChildToVerticalBox(Footer)->SetPadding(FMargin(0,14,0,0));
        auto FooterButton=[Tree,Footer](const TCHAR* Label,FName Name,TFunction<void()> Action,const FMargin& Spacing)
        {auto* Placed=Footer->AddChildToHorizontalBox(MakeButton(Tree,Label,MoveTemp(Action),Name,ActionSize));Placed->SetVerticalAlignment(VAlign_Center);Placed->SetPadding(Spacing);};
        FooterButton(TEXT("恢复本页默认"),TEXT("ResetCategoryDefaults"),[this](){AskReset();},FMargin(0));
        Feedback=Text(Tree,TEXT(""),NoteSize,LDHUDStyle::TextSecondary);
        auto* FeedbackSlot=Footer->AddChildToHorizontalBox(Feedback);FeedbackSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        FeedbackSlot->SetVerticalAlignment(VAlign_Center);FeedbackSlot->SetPadding(FMargin(18,0));
        FooterButton(TEXT("立即保存"),TEXT("RetryLocalSave"),[this]()
        {
            if(auto* Instance=SettingsInstance.Get()){const auto Result=Instance->FlushLocalSettings(true);SetFeedback(Result.Message,!Result.IsSaved());}
            Populate();
        },FMargin(0,0,8,0));
        FooterButton(TEXT("恢复设置文件"),TEXT("RecoverLocalSettings"),[this](){ShowRecoveryConfirmation();},FMargin(0,0,8,0));
        FooterButton(TEXT("返回（Esc）"),TEXT("Close"),[this](){Close();},FMargin(0));
        RestStyle=Find(Tree,TEXT("Close"))->GetStyle();
        ShowCategory(Category);
    }
    Populate();return Super::RebuildWidget();
}

void ULDControlsPanel::ShowCategory(ECategory Next)
{
    if(!Feedback){return;}
    // Switching pages answers an open confirmation with its "keep" choice and ends a key capture unchanged; edits, the
    // display draft and each page's scroll position stay.
    if(!Capture.IsNone()){EndCapture();}
    // A display trial waits for its own answer (or its countdown) on any page.
    if(Child!=EChildConfirmation::None&&Child!=EChildConfirmation::DisplayTrial){ShowChild(EChildConfirmation::None);}
    Category=Next;
    for(int32 Index=0;Index<CategoryCount;++Index)
    {
        const bool bShown=Index==int32(Next);
        Show(Pages[Index],bShown);
        auto* Tab=Find(WidgetTree,Categories[Index].Tab);
        auto Style=Tab->GetStyle();Style.Normal=bShown?Face(TabChosen,FLinearColor::Transparent):Face(FLinearColor::Transparent,FLinearColor::Transparent);Tab->SetStyle(Style);
        Caption(Tab)->SetColorAndOpacity(bShown?LDHUDStyle::TextPrimary:LDHUDStyle::TextSecondary);
        CastChecked<UBorder>(WidgetTree->FindWidget(Part(Categories[Index].Tab,TEXT("Line"))))->SetBrushColor(bShown?LDBroadcast::Orange:FLinearColor::Transparent);
    }
    if(!bFeedbackProblem){ShowPageHint();}
    PopulateFooter();
}

void ULDControlsPanel::ShowPageHint()
{
    SetFeedback(Category==ECategory::Display?TEXT("本页更改点击“应用”后生效。")
        :Category==ECategory::Effects?TEXT("本页更改立即生效，只在本次运行有效，不会保存。"):TEXT("本页更改立即生效并自动保存。"),false);
}

void ULDControlsPanel::SetFeedback(const FString& Message,bool bProblem)
{
    if(!Feedback){return;}
    bFeedbackProblem=bProblem;bFeedbackFromDisplay=false;Feedback->SetText(FText::FromString(Message));
    Feedback->SetColorAndOpacity(bProblem?LDHUDStyle::TextWarning:LDHUDStyle::TextSecondary);
}

void ULDControlsPanel::Populate()
{
    if(!Feedback){return;}
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->Controls){return;}
    const auto& Applied=*PC->Controls;
    // Text size (VISION_AND_UI readability) rescales every label once per change; the fixed control columns already leave room for 125%.
    ApplyTextScale(Applied.TextScale);
    PopulatePreferences();
    PopulateBindings();
    PopulateEffects();
    bSyncingVolume=true;
    for(int32 Bus=0;Bus<int32(ELDAudioBus::Count);++Bus){BusSliders[Bus]->SetValue(Applied.BusVolume(ELDAudioBus(Bus)));}
    bSyncingVolume=false;
    PopulateFooter();
}

void ULDControlsPanel::PopulatePreferences()
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->Controls){return;}
    const auto& Applied=*PC->Controls;
    SetSwitch(WidgetTree,TEXT("ToggleQuickCast"),Applied.GetQuickCast());
    SetSwitch(WidgetTree,TEXT("ToggleAutoAttackAfterCast"),Applied.GetAutoAttackAfterCast());
    SetSwitch(WidgetTree,TEXT("ToggleEdgePan"),Applied.bEdgePan);
    SetSwitch(WidgetTree,TEXT("ToggleStartFollow"),Applied.bStartFollowing);
    SetSwitch(WidgetTree,TEXT("ToggleNetworkDiagnostics"),Applied.bShowNetworkDiagnostics);
    SetSwitch(WidgetTree,TEXT("ToggleFPS"),Applied.bShowFPS);
    SetSwitch(WidgetTree,TEXT("ToggleArtPerformance"),bArtPerformance);
    if(ArtPerformanceRow){Show(ArtPerformanceRow,PC->HUDUI&&!PC->HUDUI->IsFrozenForTeardown());}
    SetSwitch(WidgetTree,TEXT("ToggleCameraShake"),Applied.bCameraShake);
    SetSwitch(WidgetTree,TEXT("ToggleColorblind"),Applied.bColorblindMode);
    for(int32 Bus=0;Bus<int32(ELDAudioBus::Count);++Bus)
    {BusValues[Bus]->SetText(FText::FromString(FString::Printf(TEXT("%d%%"),FMath::RoundToInt(100*Applied.BusVolume(ELDAudioBus(Bus))))));}
    ZoomValue->SetText(FText::FromString(FString::Printf(TEXT("%.1f 米"),Applied.Zoom/100.f)));
    Find(WidgetTree,TEXT("UseRecommendedCameraZoom"))->SetIsEnabled(Applied.Zoom!=LDCamera::DefaultArmLength);
    SetNote(FollowNote,FString::Printf(TEXT("进入对局时镜头跟随自己的角色；对局中按 %s 随时切换。"),*Applied.Label(TEXT("Follow"))),LDHUDStyle::TextSecondary);
    const float Pan=Applied.GetCameraPanCmPerSec();
    SetStepper(WidgetTree,TEXT("SlowerCameraPan"),TEXT("FasterCameraPan"),TEXT("CameraPanValue"),FString::Printf(TEXT("%.0f cm/s"),Pan),
        Pan>ULDControlSettings::MinCameraPanCmPerSec,Pan<ULDControlSettings::MaxCameraPanCmPerSec);
    MarkChosen(Find(WidgetTree,TEXT("TextScale100")),Applied.TextScale<=1,RestStyle);
    MarkChosen(Find(WidgetTree,TEXT("TextScale125")),Applied.TextScale>1,RestStyle);
    for(const ELDMinimapOrientation Option:Orientations)
    {MarkChosen(Find(WidgetTree,OrientationButton(Option)),Option==Applied.GetMinimapOrientation(),RestStyle);}
    MarkChosen(Find(WidgetTree,TEXT("CombatEffectsFull")),!Applied.bReduceCombatEffects,RestStyle);
    MarkChosen(Find(WidgetTree,TEXT("CombatEffectsReduced")),Applied.bReduceCombatEffects,RestStyle);
}

void ULDControlsPanel::PopulateEffects()
{
    const TConstArrayView<LDHitFeel::FField> Fields=LDHitFeel::Fields();
    for(int32 Field=0;Field<Fields.Num();++Field)
    {
        const float Value=LDHitFeel::Value(Field);
        SetStepper(WidgetTree,EffectPart(Field,TEXT("Lower")),EffectPart(Field,TEXT("Higher")),EffectPart(Field,TEXT("Value")),
            LDHitFeel::Current(Field),Value>0.f,Value<Fields[Field].Max);
    }
}

void ULDControlsPanel::StepEffect(int32 Field,int32 Direction)
{
    if(LDHitFeel::Step(Field,Direction))
    {SetFeedback(FString::Printf(TEXT("%s：%s，下一次出手或命中生效。"),LDHitFeel::Fields()[Field].Label,*LDHitFeel::Current(Field)),false);}
    PopulateEffects();PopulateFooter();
}

void ULDControlsPanel::PopulateBindings()
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->Controls){return;}
    const auto& Applied=*PC->Controls;
    const auto& Definitions=ULDControlSettings::Definitions();
    for(int32 Index=0;Index<Definitions.Num()&&Index<BindingKeys.Num();++Index)
    {
        const FName Id=Definitions[Index].Action;
        const bool bCapturing=Capture==Id,bReserved=Id==TEXT("Back");
        UButton* Key=BindingKeys[Index];
        Caption(Key)->SetText(FText::FromString(bCapturing?FString(TEXT("按下新键…")):Applied.Label(Id)));
        MarkChosen(Key,bCapturing,RestStyle);
        Key->SetIsEnabled(!bReserved);
        // The row being captured, or the one that just ended a capture, states the result in place.
        if(bCapturing)
        {
            SetNote(BindingNotes[Index],bCaptureProblem?CaptureResult:FString(TEXT("按下新的键盘按键或鼠标按键；Esc 取消。")),
                bCaptureProblem?LDHUDStyle::TextWarning:LDHUDStyle::TextAccent);
        }
        else if(Id==LastCapture&&!CaptureResult.IsEmpty())
        {SetNote(BindingNotes[Index],CaptureResult,bCaptureProblem?LDHUDStyle::TextWarning:LDHUDStyle::TextSecondary);}
        else{SetNote(BindingNotes[Index],bReserved?FString(TEXT("Esc 保留给返回与取消，不能更改。")):FString(),LDHUDStyle::TextSecondary);}
    }
}

void ULDControlsPanel::FooterActions(bool& bRetrySave,bool& bRecover) const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const ULDControlSettings* Applied=PC?PC->Controls.Get():nullptr;
    const auto* Instance=SettingsInstance.Get();
    // Unconfirmed values offer an explicit save only once no automatic flush is still on its way; a file that needs
    // recovery offers the recovery instead, because saving waits for that confirmation.
    bRecover=Applied&&Applied->NeedsRecovery();
    bRetrySave=Instance&&Applied&&!bRecover&&Applied->IsDirty()&&!Instance->IsLocalSettingsFlushPending();
}

void ULDControlsPanel::PopulateFooter()
{
    if(!Feedback){return;}
    FooterActions(bShownRetrySave,bShownRecover);
    Show(Find(WidgetTree,TEXT("RetryLocalSave")),bShownRetrySave);
    Show(Find(WidgetTree,TEXT("RecoverLocalSettings")),bShownRecover);
    Find(WidgetTree,TEXT("ResetCategoryDefaults"))->SetIsEnabled(Category==ECategory::Effects?!LDHitFeel::IsAllDefault()
        :SettingsInstance.Get()&&(Category!=ECategory::Display||bDisplayAvailable));
}

void ULDControlsPanel::ChangePreference(TFunction<void(ULDControlSettings&)> Change)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    auto* Instance=SettingsInstance.Get();
    if(!Instance||!PC||!PC->Controls){SetFeedback(TEXT("本地设置的所有者不可用，没有应用任何更改。"),true);return;}
    auto* Draft=PC->Controls->CreateDraft();
    Change(*Draft);
    const auto Result=Instance->ApplyLocalSettings(*Draft);
    SetFeedback(Result.Message,!Result.IsSaved()&&Result.Status!=ELDLocalSettingsSaveStatus::NoChanges);
    Populate();
}

void ULDControlsPanel::HandleMasterVolumeChanged(float Value){ApplyBusVolume(ELDAudioBus::Master,Value);}
void ULDControlsPanel::HandleMusicVolumeChanged(float Value){ApplyBusVolume(ELDAudioBus::Music,Value);}
void ULDControlsPanel::HandleSfxVolumeChanged(float Value){ApplyBusVolume(ELDAudioBus::Sfx,Value);}
void ULDControlsPanel::HandleUiVolumeChanged(float Value){ApplyBusVolume(ELDAudioBus::UI,Value);}
void ULDControlsPanel::HandleAmbienceVolumeChanged(float Value){ApplyBusVolume(ELDAudioBus::Ambience,Value);}
void ULDControlsPanel::ApplyBusVolume(ELDAudioBus Bus,float Value)
{
    auto* Instance=SettingsInstance.Get();auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(bSyncingVolume||!Instance||!PC||!PC->Controls){return;}
    // A drag reports many sub-percent values; only a changed whole percent is applied, and the instance saves it later.
    const float Linear=FMath::RoundToFloat(Value*100)/100;
    if(Linear==PC->Controls->BusVolume(Bus)){return;}
    const auto Result=Instance->SetAppliedBusVolume(Bus,Linear);
    SetFeedback(Result.Message,Result.Status==ELDLocalSettingsSaveStatus::Invalid);PopulatePreferences();PopulateFooter();
    if(Result.Status==ELDLocalSettingsSaveStatus::Invalid){return;}
    bVolumeSavePending=true;PreviewBus=Bus;
    if(!bVolumeMouseCapture&&!bVolumeControllerCapture){PreviewBusVolume();}
}
void ULDControlsPanel::HandleVolumeMouseCaptureBegin(){bVolumeMouseCapture=true;}
void ULDControlsPanel::HandleVolumeMouseCaptureEnd(){EndVolumeCapture(bVolumeMouseCapture);}
void ULDControlsPanel::HandleVolumeControllerCaptureBegin(){bVolumeControllerCapture=true;}
void ULDControlsPanel::HandleVolumeControllerCaptureEnd(){EndVolumeCapture(bVolumeControllerCapture);}
void ULDControlsPanel::EndVolumeCapture(bool& bCaptured)
{
    // A capture can report its end twice (touch release, lost capture); the preview plays once, after the last capture ends.
    if(!bCaptured){return;}bCaptured=false;
    if(!bVolumeMouseCapture&&!bVolumeControllerCapture){PreviewBusVolume();}
}
void ULDControlsPanel::PreviewBusVolume()
{if(auto* Instance=SettingsInstance.Get()){if(auto* AudioOutput=Instance->GetSubsystem<ULDAudioSubsystem>()){AudioOutput->PlayBusPreview(PreviewBus);}}}

void ULDControlsPanel::ShowChild(EChildConfirmation Which)
{
    // Showing or dismissing a child confirmation never applies or discards a value; the close prompt starts from its own text.
    if(!CloseRows){Child=Which;return;}
    if(Which==EChildConfirmation::None&&bOpen&&ConfirmCard->HasFocusedDescendants()){SetKeyboardFocus();}
    Child=Which;
    auto Toggle=[Which](UWidget* Box,EChildConfirmation Kind){Show(Box,Which==Kind);};
    CloseDraftPrompt->SetText(FText::FromString(CloseDraftText));
    Toggle(ResetRows,EChildConfirmation::LocalReset);Toggle(RecoveryRows,EChildConfirmation::Recovery);Toggle(CloseRows,EChildConfirmation::CloseDraft);
    Toggle(TrialRows,EChildConfirmation::DisplayTrial);
    Show(ConfirmCard,Which!=EChildConfirmation::None);
    // The safe answer takes keyboard focus once the card is arranged: keep for a reset or a recovery, apply for the close
    // prompt while the draft can still be applied.
    PendingFocus=Which==EChildConfirmation::LocalReset?FName(TEXT("KeepLocalPreferences"))
        :Which==EChildConfirmation::Recovery?FName(TEXT("KeepSettingsFile"))
        :Which==EChildConfirmation::CloseDraft?FName(Find(WidgetTree,TEXT("ApplyDisplayAndReturn"))->GetIsEnabled()?TEXT("ApplyDisplayAndReturn"):TEXT("DiscardDisplayDraft"))
        :Which==EChildConfirmation::DisplayTrial?FName(TEXT("RevertDisplayChange"))
        :FName();
    PendingFocusFrame=GFrameCounter;
}

void ULDControlsPanel::AskReset()
{
    if(Child==EChildConfirmation::DisplayTrial){return;}
    if(!Capture.IsNone()){EndCapture();}
    ResetCategory=Category;
    const auto* Defaults=GetDefault<ULDControlSettings>();
    FString Scope;
    switch(Category)
    {
    case ECategory::Display:
    {
        FLDDisplaySettings Product;FString Error;const auto* Live=GEngine?GEngine->GetGameUserSettings():nullptr;
        Scope=Live&&FLDDisplaySettings::ProductDefaults(*Live,Product,Error)
            ?FString::Printf(TEXT("窗口模式 %s、分辨率 %dx%d、帧率上限 %s、垂直同步 %s、画质 %s，确认后立即应用；未应用的画面更改会被替换。"),
                WindowModeName(Product.WindowMode),Product.Resolution.X,Product.Resolution.Y,*FrameRateLabel(Product.FrameRateLimit),
                OnOff(Product.bVSync),*QualityName(Product.Quality))
            :FString(TEXT("画面与画质恢复为产品默认值，确认后立即应用；未应用的画面更改会被替换。"));
        break;
    }
    case ECategory::Audio:
        Scope=FString::Printf(TEXT("总音量 %d%%、音乐 %d%%、音效 %d%%、界面 %d%%、环境 %d%%。"),FMath::RoundToInt(100*Defaults->MasterVolume),FMath::RoundToInt(100*Defaults->MusicVolume),
            FMath::RoundToInt(100*Defaults->SfxVolume),FMath::RoundToInt(100*Defaults->UiVolume),FMath::RoundToInt(100*Defaults->AmbienceVolume));break;
    case ECategory::Controls:
        Scope=FString::Printf(TEXT("全部按键恢复为默认键，快速施法 %s，施法后自动攻击 %s。"),OnOff(Defaults->bQuickCast),OnOff(Defaults->bAutoAttackAfterCast));break;
    case ECategory::Camera:
        Scope=FString::Printf(TEXT("镜头距离 %.1f 米、边缘平移 %s、开局镜头跟随 %s、镜头平移速度 %.1f 米/秒。"),
            Defaults->Zoom/100.f,OnOff(Defaults->bEdgePan),OnOff(Defaults->bStartFollowing),Defaults->CameraPanCmPerSec/100.f);break;
    case ECategory::Interface:
        Scope=FString::Printf(TEXT("战斗特效降低 %s、镜头震动 %s、色盲友好血条 %s、文字大小 %.0f%%、小地图朝向 %s、网络诊断 %s、FPS 显示 %s。"),
            OnOff(Defaults->bReduceCombatEffects),OnOff(Defaults->bCameraShake),OnOff(Defaults->bColorblindMode),100*Defaults->TextScale,
            *ULDControlSettings::MinimapOrientationLabel(Defaults->MinimapOrientation),OnOff(Defaults->bShowNetworkDiagnostics),OnOff(Defaults->bShowFPS));break;
    case ECategory::Effects:
        Scope=TEXT("全部特效调参恢复试玩初值。");break;
    }
    ResetPrompt->SetText(FText::FromString(FString::Printf(TEXT("恢复“%s”页的默认值？%s\n其他页、名称与本局进度不变。"),CategoryTitle(Category),*Scope)));
    ShowChild(EChildConfirmation::LocalReset);
}

void ULDControlsPanel::ShowRecoveryConfirmation()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(Child==EChildConfirmation::DisplayTrial){return;}
    if(!PC||!PC->Controls||!PC->Controls->NeedsRecovery())
    {ShowChild(EChildConfirmation::None);SetFeedback(TEXT("没有需要替换的无法读取或不兼容的设置文件。"),false);PopulateFooter();return;}
    ShowChild(EChildConfirmation::Recovery);
}

void ULDControlsPanel::SetDisplayMessage(const FLDDisplaySettingsResult& Result)
{
    DisplayMessage=Result.Message;
    bDisplayMessageProblem=Result.Status!=ELDDisplaySettingsStatus::Loaded&&Result.Status!=ELDDisplaySettingsStatus::PersistenceVerified;
}

void ULDControlsPanel::RefreshDisplayDraft()
{
    auto* Instance=SettingsInstance.Get();
    bDisplayAvailable=false;bDisplayDraftDirty=false;bDisplayDraftRejected=false;
    if(!Instance){DisplayMessage=TEXT("画面设置不可用：找不到本地设置的所有者。");bDisplayMessageProblem=true;PopulateDisplay();return;}
    FLDDisplaySettings Live;
    const auto Result=Instance->ReadDisplaySettings(Live);
    bDisplayAvailable=Result.Status==ELDDisplaySettingsStatus::Loaded;
    if(!bDisplayAvailable){SetDisplayMessage(Result);PopulateDisplay();return;}
    // After a failed apply the settings fields hold the refused request, so they are not taken as the live values: the draft
    // restarts from the last verified values and stays pending until an apply or a retry succeeds.
    const bool bUnresolved=DisplayApplyUnresolved();
    if(!bUnresolved||!bAppliedDisplayKnown){AppliedDisplay=Live;bAppliedDisplayKnown=true;}
    DisplayDraft=AppliedDisplay;
    bDisplayDraftDirty=bUnresolved;
    // A plain read is not news; an unresolved apply, or an applied value whose save still failed, keeps its failure in view.
    if(bUnresolved||Instance->AreDisplaySettingsDirty()){SetDisplayMessage(Instance->GetDisplaySettingsResult());}
    else{DisplayMessage.Reset();bDisplayMessageProblem=false;}
    PopulateDisplay();
}

bool ULDControlsPanel::DisplayApplyUnresolved() const
{
    const auto* Instance=SettingsInstance.Get();
    return Instance&&Instance->GetDisplaySettingsResult().Status==ELDDisplaySettingsStatus::ApplyFailed;
}

void ULDControlsPanel::AdoptVerifiedDisplay()
{
    auto* Instance=SettingsInstance.Get();FLDDisplaySettings Live;
    if(!bDisplayAvailable||!Instance||DisplayApplyUnresolved()||Instance->ReadDisplaySettings(Live).Status!=ELDDisplaySettingsStatus::Loaded){return;}
    AppliedDisplay=Live;bAppliedDisplayKnown=true;
    bDisplayDraftDirty=!(DisplayDraft==AppliedDisplay);
}

void ULDControlsPanel::EditDisplayDraft()
{
    // A draft edited back to the verified values leaves nothing to apply or to confirm on Back, unless a failed apply is
    // still unresolved: then even the verified values have to be applied again.
    bDisplayDraftDirty=!bAppliedDisplayKnown||DisplayApplyUnresolved()||!(DisplayDraft==AppliedDisplay);
    bDisplayDraftRejected=false;DisplayMessage.Reset();bDisplayMessageProblem=false;
    PopulateDisplay();
}

void ULDControlsPanel::RebuildResolutionChoices()
{
    SupportedResolutions.Reset();
    auto AddUnique=[this](const FIntPoint& Res)
    {
        if(Res.X<640||Res.Y<360){return;}
        SupportedResolutions.AddUnique(Res);
    };
    TArray<FIntPoint> Hardware;
    if(UKismetSystemLibrary::GetSupportedFullscreenResolutions(Hardware))
    {
        for(const FIntPoint& Res:Hardware){AddUnique(Res);}
    }
    TArray<FIntPoint> Windowed;
    if(UKismetSystemLibrary::GetConvenientWindowedResolutions(Windowed))
    {
        for(const FIntPoint& Res:Windowed){AddUnique(Res);}
    }
    FIntPoint Desktop(1920,1080);
    if(const auto* Live=GEngine?GEngine->GetGameUserSettings():nullptr)
    {
        const FIntPoint D=Live->GetDesktopResolution();
        if(D.X>=640&&D.Y>=360){Desktop=D;}
    }
    for(const FIntPoint Preset:{FIntPoint(1280,720),FIntPoint(1600,900),FIntPoint(1920,1080),FIntPoint(2560,1440),FIntPoint(3840,2160)})
    {
        if(Preset.X<=Desktop.X&&Preset.Y<=Desktop.Y){AddUnique(Preset);}
    }
    AddUnique(Desktop);
    AddUnique(AppliedDisplay.Resolution);
    AddUnique(DisplayDraft.Resolution);
    SupportedResolutions.Sort([](const FIntPoint& A,const FIntPoint& B)
    {
        return A.X!=B.X?A.X<B.X:A.Y<B.Y;
    });
}

void ULDControlsPanel::StepResolution(int32 Direction)
{
    if(DisplayDraft.WindowMode==EWindowMode::WindowedFullscreen){return;}
    RebuildResolutionChoices();
    if(SupportedResolutions.IsEmpty()){return;}
    int32 Index=SupportedResolutions.IndexOfByKey(DisplayDraft.Resolution);
    if(Index==INDEX_NONE)
    {
        Index=0;
        for(int32 i=0;i<SupportedResolutions.Num();++i)
        {
            if(SupportedResolutions[i].X<=DisplayDraft.Resolution.X){Index=i;}
        }
    }
    const int32 Next=FMath::Clamp(Index+Direction,0,SupportedResolutions.Num()-1);
    if(SupportedResolutions.IsValidIndex(Next))
    {
        DisplayDraft.Resolution=SupportedResolutions[Next];
        EditDisplayDraft();
    }
}

void ULDControlsPanel::StepQuality(int32 Direction)
{
    const int32 Level=DisplayDraft.Quality.GetSingleQualityLevel();
    // A custom mix steps from its lowest group, so neither arrow skips past a preset the player has not seen.
    const int32 From=Level>=0?Level:DisplayDraft.Quality.GetMinQualityLevel();
    DisplayDraft.Quality.SetFromSingleQualityLevel(FMath::Clamp(From+Direction,0,QualityLevels-1));
    EditDisplayDraft();
}

void ULDControlsPanel::PopulateDisplay()
{
    if(!DisplayRows){return;}
    auto* Instance=SettingsInstance.Get();
    const bool Available=bDisplayAvailable&&Instance;
    // A refused draft is not offered again, from the page or from the close prompt, until it is edited.
    const bool CanApply=Available&&bDisplayDraftDirty&&!bDisplayDraftRejected;
    Find(WidgetTree,TEXT("ApplyDisplayAndReturn"))->SetIsEnabled(CanApply);
    // The display tab carries a marker while its page holds changes that are not applied yet.
    Caption(Find(WidgetTree,Categories[int32(ECategory::Display)].Tab))->SetText(FText::FromString(
        Available&&bDisplayDraftDirty?FString(TEXT("画面 ●")):FString(Categories[int32(ECategory::Display)].Title)));
    Show(DisplayRows,Available);Show(DisplayBar,Available);
    SetNote(DisplayUnavailable,Available?FString():DisplayMessage,LDHUDStyle::TextWarning);
    PopulateFooter();
    if(!Available){return;}
    const bool bUnresolved=DisplayApplyUnresolved();
    RebuildResolutionChoices();
    for(const auto& Opt:WindowModes)
    {
        MarkChosen(Find(WidgetTree,Opt.Button),DisplayDraft.WindowMode==Opt.Mode,RestStyle);
    }
    const bool bBorderless=DisplayDraft.WindowMode==EWindowMode::WindowedFullscreen;
    const int32 ResIdx=SupportedResolutions.IndexOfByKey(DisplayDraft.Resolution);
    SetStepper(WidgetTree,TEXT("ResolutionDraftLower"),TEXT("ResolutionDraftHigher"),TEXT("ResolutionDraftValue"),
        FString::Printf(TEXT("%d × %d"),DisplayDraft.Resolution.X,DisplayDraft.Resolution.Y),
        !bBorderless&&ResIdx>0,!bBorderless&&ResIdx!=INDEX_NONE&&ResIdx<SupportedResolutions.Num()-1);
    for(const auto& Opt:FrameRateOptions)
    {
        const bool bMatch=(Opt.Value<=0.f&&DisplayDraft.FrameRateLimit<=0.f)
            ||(Opt.Value>0.f&&FMath::IsNearlyEqual(DisplayDraft.FrameRateLimit,Opt.Value,.5f));
        MarkChosen(Find(WidgetTree,Opt.Button),bMatch,RestStyle);
    }
    SetSwitch(WidgetTree,TEXT("VSyncDraft"),DisplayDraft.bVSync);
    const int32 Level=DisplayDraft.Quality.GetSingleQualityLevel();
    SetStepper(WidgetTree,TEXT("QualityDraftLower"),TEXT("QualityDraftHigher"),TEXT("QualityDraftValue"),QualityName(DisplayDraft.Quality),
        Level!=0,Level<QualityLevels-1);
    const bool bModeChanged=AppliedDisplay.WindowMode!=DisplayDraft.WindowMode;
    const bool bResChanged=AppliedDisplay.Resolution!=DisplayDraft.Resolution;
    const bool bFpsChanged=!FMath::IsNearlyEqual(AppliedDisplay.FrameRateLimit,DisplayDraft.FrameRateLimit,.01f);
    const bool bVSyncChanged=AppliedDisplay.bVSync!=DisplayDraft.bVSync;
    const bool bQualityChanged=!(AppliedDisplay.Quality==DisplayDraft.Quality);
    SetNote(WindowModeNote,bModeChanged?FString::Printf(TEXT("已更改，尚未应用（当前生效：%s）"),WindowModeName(AppliedDisplay.WindowMode))
        :FString(TEXT("无边框全屏切换窗口最快；独占全屏与窗口化可自由改选分辨率。")),
        bModeChanged?LDHUDStyle::TextAccent:LDHUDStyle::TextSecondary);
    SetNote(ResolutionNote,bResChanged?FString::Printf(TEXT("已更改，尚未应用（当前生效：%d × %d）"),AppliedDisplay.Resolution.X,AppliedDisplay.Resolution.Y)
        :FString(bBorderless?TEXT("无边框全屏固定使用桌面分辨率；切到窗口化或独占全屏即可更改。"):TEXT("窗口化与独占全屏下可选本机支持的分辨率。")),
        bResChanged?LDHUDStyle::TextAccent:LDHUDStyle::TextSecondary);
    SetNote(FrameRateNote,bFpsChanged?FString::Printf(TEXT("已更改，尚未应用（当前生效：%s）"),*FrameRateLabel(AppliedDisplay.FrameRateLimit))
        :FString(TEXT("限制最高帧率以稳定帧耗时与显卡负载；无限制则不主动限帧。")),
        bFpsChanged?LDHUDStyle::TextAccent:LDHUDStyle::TextSecondary);
    SetNote(VSyncNote,bVSyncChanged?FString::Printf(TEXT("已更改，尚未应用（当前生效：%s）"),OnOff(AppliedDisplay.bVSync)):FString(VSyncHint),
        bVSyncChanged?LDHUDStyle::TextAccent:LDHUDStyle::TextSecondary);
    SetNote(QualityNote,bQualityChanged?FString::Printf(TEXT("已更改，尚未应用（当前生效：%s）\n%s"),*QualityName(AppliedDisplay.Quality),*QualityHint(DisplayDraft.Quality))
        :QualityHint(DisplayDraft.Quality),
        bQualityChanged?LDHUDStyle::TextAccent:LDHUDStyle::TextSecondary);
    auto* Apply=Find(WidgetTree,TEXT("ApplyDisplayDraft"));Apply->SetIsEnabled(CanApply);MarkChosen(Apply,CanApply,RestStyle);
    Find(WidgetTree,TEXT("RevertDisplayDraft"))->SetIsEnabled(bDisplayDraftDirty);
    Show(Find(WidgetTree,TEXT("RetryDisplaySave")),Instance->AreDisplaySettingsDirty());
    FString Line;FLinearColor Color=LDHUDStyle::TextSecondary;
    if(bDisplayDraftRejected){Line=DisplayMessage+TEXT("\n修改后才能再次应用；也可以撤销更改。");Color=LDHUDStyle::TextWarning;}
    else if(bDisplayDraftDirty)
    {
        TArray<FString> Changes;
        if(bModeChanged){Changes.Add(FString::Printf(TEXT("窗口模式 %s → %s"),WindowModeName(AppliedDisplay.WindowMode),WindowModeName(DisplayDraft.WindowMode)));}
        if(bResChanged){Changes.Add(FString::Printf(TEXT("分辨率 %dx%d → %dx%d"),AppliedDisplay.Resolution.X,AppliedDisplay.Resolution.Y,DisplayDraft.Resolution.X,DisplayDraft.Resolution.Y));}
        if(bFpsChanged){Changes.Add(FString::Printf(TEXT("帧率上限 %s → %s"),*FrameRateLabel(AppliedDisplay.FrameRateLimit),*FrameRateLabel(DisplayDraft.FrameRateLimit)));}
        if(bVSyncChanged){Changes.Add(FString::Printf(TEXT("垂直同步 %s → %s"),OnOff(AppliedDisplay.bVSync),OnOff(DisplayDraft.bVSync)));}
        if(bQualityChanged){Changes.Add(FString::Printf(TEXT("画质 %s → %s"),*QualityName(AppliedDisplay.Quality),*QualityName(DisplayDraft.Quality)));}
        Line=Changes.IsEmpty()?FString(TEXT("有未应用的画面更改。")):TEXT("未应用：")+FString::Join(Changes,TEXT(" · "));
        if(bUnresolved){Line+=TEXT("\n上次应用没有完全生效，需要再次应用。");}
        Color=LDHUDStyle::TextAccent;
    }
    else if(!DisplayMessage.IsEmpty()){Line=DisplayMessage;Color=bDisplayMessageProblem?LDHUDStyle::TextWarning:LDHUDStyle::TextSecondary;}
    else{Line=TEXT("没有未应用的更改。");}
    DisplayFeedback->SetText(FText::FromString(Line));DisplayFeedback->SetColorAndOpacity(Color);
    DisplayBar->SetBrush(Face(bDisplayDraftDirty?BarPendingFill:BarFill,bDisplayDraftDirty?ChosenEdge:HairlineColor));
    // A display reset's failure in the footer is answered once the bar no longer reports a display problem.
    if(bFeedbackFromDisplay&&bFeedbackProblem&&!bDisplayMessageProblem&&!bDisplayDraftRejected){ShowPageHint();}
}

bool ULDControlsPanel::ApplyDisplay(FString& Message)
{
    auto* Instance=SettingsInstance.Get();
    if(!Instance){Message=TEXT("画面设置不可用：找不到本地设置的所有者。");bDisplayDraftRejected=true;}
    else
    {
        const FLDDisplaySettings Before=AppliedDisplay;
        const bool bBeforeKnown=bAppliedDisplayKnown;
        const auto Result=Instance->ApplyDisplaySettings(DisplayDraft);
        SeenDisplayStatus=Result.Status;Message=Result.Message;
        // A new window mode or resolution may leave a picture the player cannot read or reach: it stays only when kept.
        // The resolution goes in before the later checks, so a failed apply may already have changed it and is on trial too.
        // A trial already running keeps its first rollback target: applying A, B, C unkept still returns to A.
        const bool bTrial=!bRevertingTrial&&bBeforeKnown&&(Before.WindowMode!=DisplayDraft.WindowMode||Before.Resolution!=DisplayDraft.Resolution);
        const auto StartTrial=[this,&Before](bool bFailed)
        {
            if(Child!=EChildConfirmation::DisplayTrial){TrialPrevious=Before;}
            TrialEndsAt=FPlatformTime::Seconds()+DisplayTrialSeconds;
            if(!Capture.IsNone()){EndCapture();}
            ShowChild(EChildConfirmation::DisplayTrial);
            const int32 Seconds=FMath::CeilToInt(DisplayTrialSeconds);
            TrialPrompt->SetText(FText::FromString(bFailed
                ?FString::Printf(TEXT("没有完全应用，画面可能已经变了。保留现在的画面？%d 秒后恢复"),Seconds)
                :FString::Printf(TEXT("保留这些设置？%d 秒后恢复"),Seconds)));
        };
        // Applied means saved, or applied with only the save left to retry ("重试保存").
        if(Result.Status==ELDDisplaySettingsStatus::PersistenceVerified||Result.Status==ELDDisplaySettingsStatus::PersistenceFailed)
        {
            AppliedDisplay=DisplayDraft;bAppliedDisplayKnown=true;
            bDisplayDraftDirty=false;bDisplayDraftRejected=false;SetDisplayMessage(Result);PopulateDisplay();
            if(bTrial){StartTrial(false);}
            return true;
        }
        bDisplayDraftRejected=true;
        if(bTrial){StartTrial(true);}
    }
    DisplayMessage=Message;bDisplayMessageProblem=true;
    PopulateDisplay();
    return false;
}
void ULDControlsPanel::ApplyDisplay(){FString Message;ApplyDisplay(Message);}
void ULDControlsPanel::ApplyDisplayAndReturn()
{
    FString Message;
    if(ApplyDisplay(Message))
    {
        // A change on trial is answered first; keeping it then closes the page.
        if(Child==EChildConfirmation::DisplayTrial){bCloseAfterTrial=true;return;}
        ForceClose();return;
    }
    // A failed apply that may have changed the picture is answered on its trial first; the page stays open.
    if(Child==EChildConfirmation::DisplayTrial){return;}
    // The failure is stated on the confirmation itself, whose default choice becomes leaving without the draft.
    ShowChild(EChildConfirmation::CloseDraft);
    CloseDraftPrompt->SetText(FText::FromString(FString::Printf(TEXT("画面更改没有应用：%s\n可以放弃更改并返回（再按“返回”或 Esc 也会放弃），或继续编辑。"),*Message)));
    PendingFocus=TEXT("DiscardDisplayDraft");
}

void ULDControlsPanel::KeepDisplayTrial()
{
    if(Child!=EChildConfirmation::DisplayTrial){return;}
    TrialEndsAt=0;ShowChild(EChildConfirmation::None);
    DisplayMessage=TEXT("新的画面设置已保留。");bDisplayMessageProblem=false;PopulateDisplay();
    if(bCloseAfterTrial){bCloseAfterTrial=false;ForceClose();}
}
void ULDControlsPanel::RevertDisplayTrial()
{
    if(Child!=EChildConfirmation::DisplayTrial){return;}
    TrialEndsAt=0;bCloseAfterTrial=false;ShowChild(EChildConfirmation::None);
    DisplayDraft=TrialPrevious;bDisplayDraftDirty=true;bDisplayDraftRejected=false;
    bRevertingTrial=true;
    FString Message;
    const bool bApplied=ApplyDisplay(Message);
    bRevertingTrial=false;
    if(bApplied){DisplayMessage=TEXT("已换回之前的画面设置。");bDisplayMessageProblem=false;PopulateDisplay();}
}
void ULDControlsPanel::ToggleArtPerformance()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(PC&&PC->HUDUI){bArtPerformance=PC->HUDUI->ToggleArtPerformance();}
    SetSwitch(WidgetTree,TEXT("ToggleArtPerformance"),bArtPerformance);
}

void ULDControlsPanel::ConfirmResetDefaults()
{
    ShowChild(EChildConfirmation::None);
    if(ResetCategory==ECategory::Effects)
    {
        LDHitFeel::ResetAll();
        SetFeedback(TEXT("恢复“特效”页默认值：已恢复试玩初值。"),false);
        PopulateEffects();PopulateFooter();
        return;
    }
    auto* Instance=SettingsInstance.Get();
    if(!Instance){SetFeedback(TEXT("本地设置的所有者不可用，没有恢复任何默认值。"),true);return;}
    const FString Prefix=FString::Printf(TEXT("恢复“%s”页默认值："),CategoryTitle(ResetCategory));
    if(ResetCategory==ECategory::Display)
    {
        RestoreDisplayDefaults(*Instance);
        SetFeedback(Prefix+DisplayMessage,bDisplayMessageProblem);
        bFeedbackFromDisplay=true;
        return;
    }
    const ELDPreferenceGroup Group=ResetCategory==ECategory::Audio?ELDPreferenceGroup::Audio
        :ResetCategory==ECategory::Controls?ELDPreferenceGroup::Controls
        :ResetCategory==ECategory::Camera?ELDPreferenceGroup::Camera:ELDPreferenceGroup::Interface;
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->Controls){return;}
    auto* Draft=PC->Controls->CreateDraft();
    Draft->ResetPreferenceGroup(Group);
    const auto Result=Instance->ApplyLocalSettings(*Draft);
    if(Group==ELDPreferenceGroup::Controls){LastCapture=NAME_None;CaptureResult.Reset();bCaptureProblem=false;}
    SetFeedback(Prefix+Result.Message,!Result.IsSaved()&&Result.Status!=ELDLocalSettingsSaveStatus::NoChanges);
    Populate();
}

void ULDControlsPanel::RestoreDisplayDefaults(ULDGameInstance& Instance)
{
    auto* LiveSettings=GEngine?GEngine->GetGameUserSettings():nullptr;
    FLDDisplaySettings Current,Defaults;FString Error;
    const auto Read=Instance.ReadDisplaySettings(Current);
    if(Read.Status!=ELDDisplaySettingsStatus::Loaded||!LiveSettings)
    {DisplayMessage=TEXT("画面没有恢复默认：")+Read.Message;bDisplayMessageProblem=true;PopulateDisplay();return;}
    if(!FLDDisplaySettings::ProductDefaults(*LiveSettings,Defaults,Error))
    {DisplayMessage=Error;bDisplayMessageProblem=true;PopulateDisplay();return;}
    // The confirmed reset replaces any unapplied draft; after a failed apply the defaults are applied even when they equal
    // the verified values, because the engine's current values are not known.
    RefreshDisplayDraft();
    if(!DisplayApplyUnresolved()&&Defaults==AppliedDisplay)
    {DisplayMessage=TEXT("垂直同步与画质已是默认值。");bDisplayMessageProblem=false;PopulateDisplay();return;}
    DisplayDraft=Defaults;bDisplayDraftDirty=true;
    ApplyDisplay();
}

void ULDControlsPanel::Open()
{
    // Reopening an open panel only refocuses it; it must not silently discard an unapplied display draft.
    if(bOpen){SetKeyboardFocus();return;}
    bOpen=true;Capture=NAME_None;LastCapture=NAME_None;CaptureResult.Reset();bCaptureProblem=false;bFeedbackProblem=false;
    SettingsInstance=GetGameInstance<ULDGameInstance>();
    SetVisibility(ESlateVisibility::Visible);
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return;}
    PC->SetMenuOpen(true);
    ShowChild(EChildConfirmation::None);PendingFocus=NAME_None;
    auto* Instance=SettingsInstance.Get();
    // Only results that arrive while the panel is open are news; the last apply of an earlier visit is not shown again. A
    // debounced save already on its way is followed until it ends.
    if(Instance){SeenDisplayStatus=Instance->GetDisplaySettingsResult().Status;bSeenFlushPending=Instance->IsLocalSettingsFlushPending();}
    SetKeyboardFocus();Populate();RefreshDisplayDraft();
    // The panel reopens on the page it was left on.
    ShowCategory(Category);
    // A recovery or not-yet-saved values (migration, a failed save) are stated in the footer beside their action.
    const ULDControlSettings* Applied=PC->Controls.Get();
    if(Instance&&Applied&&(Applied->NeedsRecovery()||Applied->IsDirty())){SetFeedback(Instance->GetLocalSettingsMessage(),Applied->NeedsRecovery());}
}
void ULDControlsPanel::BeginCapture(FName Action)
{
    if(Child==EChildConfirmation::DisplayTrial){return;}
    if(Child!=EChildConfirmation::None){ShowChild(EChildConfirmation::None);}
    Capture=Action;LastCapture=Action;CaptureResult.Reset();bCaptureProblem=false;
    PopulateBindings();
    const int32 Index=BindingIndex(Action);
    if(BindingNotes.IsValidIndex(Index)){PendingRevealRow=RowOf(BindingNotes[Index]);PendingRevealFrame=GFrameCounter;RevealRow(PendingRevealRow);}
}
void ULDControlsPanel::EndCapture()
{
    LastCapture=Capture;Capture=NAME_None;CaptureResult=TEXT("按键未更改。");bCaptureProblem=false;
    PopulateBindings();
}
bool ULDControlsPanel::Close()
{
    if(!bOpen){return true;}
    if(!Capture.IsNone()){EndCapture();return false;}
    // Back while a display change is on trial takes the safe answer: the previous values come back and the page stays.
    if(Child==EChildConfirmation::DisplayTrial){RevertDisplayTrial();return false;}
    // Back while the unapplied-draft prompt shows leaves without the draft, as the prompt says.
    if(Child==EChildConfirmation::CloseDraft){ForceClose();return true;}
    if(Child!=EChildConfirmation::None){ShowChild(EChildConfirmation::None);return false;}
    // The prompt opens over the display page, so the pending changes it names are in view.
    if(bDisplayDraftDirty){ShowCategory(ECategory::Display);ShowChild(EChildConfirmation::CloseDraft);return false;}
    ForceClose();return true;
}
bool ULDControlsPanel::HasChildConfirmation() const
{return bOpen&&(!Capture.IsNone()||Child!=EChildConfirmation::None);}
bool ULDControlsPanel::CloseChildConfirmation()
{
    if(!bOpen){return false;}
    if(!Capture.IsNone()){EndCapture();return true;}
    if(Child==EChildConfirmation::DisplayTrial){RevertDisplayTrial();return true;}
    // Back on the unapplied-draft prompt is the same as its "discard and return" choice, so it can never loop.
    if(Child==EChildConfirmation::CloseDraft){ForceClose();return true;}
    // Same as the visible "keep unchanged" choices: nothing is applied or discarded.
    if(Child!=EChildConfirmation::None){ShowChild(EChildConfirmation::None);return true;}
    return false;
}
void ULDControlsPanel::ForceClose()
{
    // A change still on trial was never kept.
    if(bOpen&&Child==EChildConfirmation::DisplayTrial){RevertDisplayTrial();}
    bCloseAfterTrial=false;
    if(auto* Instance=SettingsInstance.Get()){Instance->FlushLocalSettings();}
    Capture=NAME_None;bOpen=false;bDisplayDraftDirty=false;bDisplayDraftRejected=false;ShowChild(EChildConfirmation::None);PendingFocus=NAME_None;PendingRevealRow=nullptr;
    // The flush above already settled any pending volume save; a capture still open on the hidden slider ends silently.
    bVolumeSavePending=false;bVolumeMouseCapture=false;bVolumeControllerCapture=false;
    SetVisibility(ESlateVisibility::Collapsed);
    if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()))
    {
        PC->SetMenuOpen(false);
        if(PC->IsFrontend()&&PC->RootUI&&!PC->RootUI->IsMenuOpen()){PC->RootUI->ToggleMenu();}
    }
}
void ULDControlsPanel::NativeDestruct()
{
    if(auto* Instance=SettingsInstance.Get()){Instance->FlushLocalSettings();}
    bOpen=false;
    Super::NativeDestruct();
}
void ULDControlsPanel::NativeTick(const FGeometry& Geometry,float Delta)
{
    Super::NativeTick(Geometry,Delta);
    auto* Instance=SettingsInstance.Get();
    if(!bOpen||!Instance){return;}
    const auto* Public=GetWorld()->GetGameState<ALDGameState>();
    const bool bPlaying=Public&&(Public->PublicMatch.Phase==ELDMatchPhase::Rest
        ||Public->PublicMatch.Phase==ELDMatchPhase::Development||Public->PublicMatch.Phase==ELDMatchPhase::CaptureOpen);
    Show(MatchNote,bPlaying,ESlateVisibility::HitTestInvisible);
    {
        // The solo room pauses under Settings (ALDPlayerController::SetMenuOpen); any other room runs on.
        const FString Note=GetWorld()->IsPaused()?TEXT("单人对局 · 已暂停"):TEXT("对局不会暂停，角色仍在场上");
        if(MatchNote&&MatchNote->GetText().ToString()!=Note){MatchNote->SetText(FText::FromString(Note));}
    }
    if(Child==EChildConfirmation::DisplayTrial)
    {
        const double Left=TrialEndsAt-FPlatformTime::Seconds();
        if(Left<=0.){RevertDisplayTrial();}
        else
        {
            const FString Prompt=FString::Printf(TEXT("保留这些设置？%d 秒后恢复"),FMath::CeilToInt(Left));
            if(TrialPrompt&&!TrialPrompt->GetText().ToString().Equals(Prompt)){TrialPrompt->SetText(FText::FromString(Prompt));}
        }
    }
    if(!PendingFocus.IsNone()&&GFrameCounter>PendingFocusFrame)
    {
        UWidget* Target=WidgetTree->FindWidget(PendingFocus);
        if(Target&&Target->IsVisible()&&Target->GetIsEnabled()){Target->SetKeyboardFocus();}
        PendingFocus=NAME_None;
    }
    // A wrapped result line changes the row height only after layout, so the row is revealed a frame later.
    if(PendingRevealRow&&GFrameCounter>PendingRevealFrame+1){RevealRow(PendingRevealRow);PendingRevealRow=nullptr;}
    // A save retried elsewhere (travel, exit) reports here; the panel's own applies already recorded their status.
    const auto& Result=Instance->GetDisplaySettingsResult();
    if(Result.Status!=SeenDisplayStatus){SetDisplayMessage(Result);AdoptVerifiedDisplay();PopulateDisplay();}
    SeenDisplayStatus=Result.Status;
    // Whoever requested the debounced save (the volume slider, a zoom or a follow change made before Settings opened), its
    // end is reported here; a failure stays in the footer beside the action that answers it.
    const bool bFlushPending=Instance->IsLocalSettingsFlushPending();
    if((bSeenFlushPending||bVolumeSavePending)&&!bFlushPending)
    {
        const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
        const ULDControlSettings* Applied=PC?PC->Controls.Get():nullptr;
        const bool bProblem=Applied&&(Applied->IsDirty()||Applied->NeedsRecovery());
        if(bProblem||bVolumeSavePending||!bFeedbackProblem){SetFeedback(Instance->GetLocalSettingsMessage(),bProblem);}
        bVolumeSavePending=false;
        PopulatePreferences();
    }
    bSeenFlushPending=bFlushPending;
    // The offered save actions follow the settings state itself, not only the panel's own actions.
    bool bRetrySave=false,bRecover=false;FooterActions(bRetrySave,bRecover);
    if(bRetrySave!=bShownRetrySave||bRecover!=bShownRecover){PopulateFooter();}
}
FReply ULDControlsPanel::CaptureKey(FKey Key)
{
    if(Key==EKeys::Escape){EndCapture();return FReply::Handled();}
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->Controls){return FReply::Handled();}
    FString Error,SwappedLabel;auto* Draft=PC->Controls->CreateDraft();
    if(!Draft->Rebind(Capture,Key,Error,&SwappedLabel))
    {
        // A refused key (reserved, wrong device or unswappable axis) is named on the row and the capture keeps waiting.
        CaptureResult=Error;bCaptureProblem=true;PopulateBindings();
        const int32 Index=BindingIndex(Capture);
        if(BindingNotes.IsValidIndex(Index)){PendingRevealRow=RowOf(BindingNotes[Index]);PendingRevealFrame=GFrameCounter;}
        return FReply::Handled();
    }
    const FName Action=Capture;
    LastCapture=Action;Capture=NAME_None;
    auto* Instance=SettingsInstance.Get();
    const FLDLocalSettingsSaveResult Result=Instance?Instance->ApplyLocalSettings(*Draft)
        :FLDLocalSettingsSaveResult{ELDLocalSettingsSaveStatus::Invalid,TEXT("本地设置的所有者不可用。")};
    const bool bApplied=PC->Controls->Key(Action)==Key;
    bCaptureProblem=!bApplied;
    if(bApplied)
    {
        CaptureResult=SwappedLabel.IsEmpty()
            ?FString::Printf(TEXT("已改为 %s。"),*PC->Controls->Label(Action))
            :FString::Printf(TEXT("已改为 %s（已与 [%s] 互换键位）。"),*PC->Controls->Label(Action),*SwappedLabel);
    }
    else
    {
        CaptureResult=TEXT("按键未更改：")+Result.Message;
    }
    const FString FooterText=(!SwappedLabel.IsEmpty()&&bApplied&&Result.IsSaved())
        ?FString::Printf(TEXT("已与 [%s] 互换键位 · %s"),*SwappedLabel,*Result.Message)
        :Result.Message;
    SetFeedback(FooterText,!Result.IsSaved()&&Result.Status!=ELDLocalSettingsSaveStatus::NoChanges);
    Populate();
    return FReply::Handled();
}
FReply ULDControlsPanel::NativeOnKeyDown(const FGeometry& G,const FKeyEvent& E)
{if(!Capture.IsNone()&&!E.IsRepeat()){return CaptureKey(E.GetKey());}if(E.GetKey()==EKeys::Escape){if(!E.IsRepeat()){Close();}return FReply::Handled();}return Super::NativeOnKeyDown(G,E);}
FReply ULDControlsPanel::NativeOnPreviewKeyDown(const FGeometry& G,const FKeyEvent& E)
{if(!Capture.IsNone()){return E.IsRepeat()?FReply::Handled():CaptureKey(E.GetKey());}if(E.GetKey()==EKeys::Escape){if(!E.IsRepeat()){Close();}return FReply::Handled();}return Super::NativeOnPreviewKeyDown(G,E);}
FReply ULDControlsPanel::NativeOnPreviewMouseButtonDown(const FGeometry& G,const FPointerEvent& E)
{
    if(!Capture.IsNone())
    {
        // A category tab stays a page switch during a capture: the capture ends with the key unchanged and the tab below
        // takes the click. Any other press is the new binding.
        if(IsCategoryTabAt(E.GetScreenSpacePosition())){EndCapture();return Super::NativeOnPreviewMouseButtonDown(G,E);}
        return CaptureKey(E.GetEffectingButton());
    }
    return Super::NativeOnPreviewMouseButtonDown(G,E);
}
bool ULDControlsPanel::IsCategoryTabAt(const FVector2D& Point) const
{
    for(const FCategoryInfo& Info:Categories)
    {
        const UWidget* Tab=WidgetTree?WidgetTree->FindWidget(Info.Tab):nullptr;
        if(Tab&&Tab->IsVisible()&&Tab->GetCachedGeometry().IsUnderLocation(Point)){return true;}
    }
    return false;
}
FReply ULDControlsPanel::NativeOnMouseButtonDown(const FGeometry& G,const FPointerEvent& E)
{if(!Capture.IsNone()){return CaptureKey(E.GetEffectingButton());}return FReply::Handled();}
FReply ULDControlsPanel::NativeOnMouseWheel(const FGeometry& G,const FPointerEvent& E)
{if(!Capture.IsNone()){return CaptureKey(EKeys::MouseWheelAxis);}return Super::NativeOnMouseWheel(G,E);}
