#include "UI/LDBlueprintPanel.h"
#include "UI/LDHUDModel.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDMotion.h"
#include "UI/LDPopup.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDTerms.h"
#include "UI/LDUIIcons.h"
#include "UI/LDHUD.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDFxPaint.h"
#include "UI/LDTween.h"
#include "Slate/WidgetTransform.h"
#include "Core/LDLog.h"
#include "Development/LDBuildBlueprintStore.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDBuildBlueprintComponent.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDPlayerController.h"
#include "UI/LDControlSettings.h"
#include "UI/LDUIInks.h"
#include "Misc/Paths.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/ScaleBox.h"
#include "Components/Image.h"
#include "Components/WrapBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

static_assert(UE_ARRAY_COUNT(LDTerms::BlueprintFactLabels)==int32(ELDBlueprintFact::Count),"One label per blueprint fact.");

namespace
{
constexpr int32 BlueprintListLimit=50;

void BlueprintText(UTextBlock* Label,const FString& Value)
{
    if(Label&&!Label->GetText().ToString().Equals(Value,ESearchCase::CaseSensitive)){Label->SetText(FText::FromString(Value));}
}
void BlueprintShow(UWidget* Target,bool bShow,ESlateVisibility Shown=ESlateVisibility::Visible)
{
    const ESlateVisibility Wanted=bShow?Shown:ESlateVisibility::Collapsed;
    if(Target&&Target->GetVisibility()!=Wanted){Target->SetVisibility(Wanted);}
}
// Authority ms against the match start (T=0); the opening countdown reads as before the start.
FString BlueprintClock(int64 Ms,int64 StartMs)
{
    if(Ms<StartMs){return TEXT("开局前");}
    const int64 Seconds=(Ms-StartMs)/1000;
    return FString::Printf(TEXT("%lld:%02lld"),Seconds/60,Seconds%60);
}
FString BlueprintPoints(int64 P2){return FString::Printf(TEXT("%lld"),(P2+50)/100);}
FString BlueprintName(const FLDDemoContentDefinitions* Definitions,const FString& Id)
{
    // ContentText leaves the stable id when the local catalog has no display row, so a stale id stays visible.
    return Definitions?LDHUD::ContentName(Definitions,Id):Id;
}
// Where a recorded card sat: a skill's name, 冲刺 or 本体, with Y25's element.
FString BlueprintPlace(const FLDBlueprintCard& Card,const FLDDemoContentDefinitions* Definitions)
{
    FString Where=Card.Target==TEXT("dash")?FString(TEXT("冲刺（D）"))
        :Card.Target==TEXT("skill")?BlueprintName(Definitions,Card.Host):FString(LDTerms::ColumnBody);
    if(!Card.Element.IsEmpty())
    {
        const ELDDemoElement Element=Card.Element==TEXT("fire")?ELDDemoElement::Fire:Card.Element==TEXT("water")
            ?ELDDemoElement::Water:Card.Element==TEXT("electric")?ELDDemoElement::Electric:Card.Element==TEXT("chill")?ELDDemoElement::Chill
            :Card.Element==TEXT("rot")?ELDDemoElement::Rot:ELDDemoElement::None;
        Where+=TEXT(" · ")+(Element==ELDDemoElement::None?Card.Element:LDHUD::ElementName(Element));
    }
    return Where;
}
FString BlueprintStructure(const FLDBlueprintStructure& Structure,const FLDDemoContentDefinitions* Definitions)
{
    TArray<FString> Slots;
    for(const TCHAR* Slot:{TEXT("Q"),TEXT("W"),TEXT("E")})
    {
        const FLDBlueprintActive* Active=Structure.Actives.FindByPredicate([Slot](const FLDBlueprintActive& Row){return Row.Slot==Slot;});
        Slots.Add(FString::Printf(TEXT("%s %s%s"),Slot,Active?*BlueprintName(Definitions,Active->Ability):TEXT("—"),
            Active&&Active->bNonAttack?*(FString(TEXT("（"))+LDTerms::NonAttack+TEXT("）")):TEXT("")));
    }
    TArray<FString> Stats;
    for(const FLDBlueprintStat& Stat:Structure.Stats){Stats.Add(FString::Printf(TEXT("%s %d"),*BlueprintName(Definitions,Stat.Stat),Stat.Points));}
    TArray<FString> Rows;
    for(const FLDBlueprintCard& Card:Structure.Cards){Rows.Add(BlueprintName(Definitions,Card.Card)+TEXT(" → ")+BlueprintPlace(Card,Definitions));}
    const FString Cards=Rows.IsEmpty()?FString(TEXT("无")):FString::Join(Rows,TEXT(" · "));
    return FString::Printf(TEXT("  主动：%s\n  %s：%s\n  牌：%s"),*FString::Join(Slots,TEXT(" · ")),LDTerms::StatPoints,
        Stats.IsEmpty()?TEXT("无"):*FString::Join(Stats,TEXT(" · ")),*Cards);
}
FString BlueprintFacts(const FLDBlueprintVersion& Version)
{
    TArray<FString> Collected,Missing;
    for(int32 Index=0;Index<int32(ELDBlueprintFact::Count);++Index)
    {
        const FLDBlueprintFactValue& Fact=Version.Facts[Index];
        const ELDBlueprintFact Kind=ELDBlueprintFact(Index);
        if(!Fact.bCollected){Missing.Add(LDTerms::BlueprintFactLabels[Index]);continue;}
        const bool bCount=Kind==ELDBlueprintFact::BasicAttacks||Kind==ELDBlueprintFact::AbilityCasts||Kind==ELDBlueprintFact::Triggers
            ||Kind==ELDBlueprintFact::Rejections;
        Collected.Add(FString::Printf(TEXT("%s %s"),LDTerms::BlueprintFactLabels[Index],
            bCount?*FString::Printf(TEXT("%lld"),Fact.Value):*BlueprintPoints(Fact.Value)));
    }
    FString Out=FString::Printf(TEXT("  %s"),*FString::Join(Collected,TEXT(" · ")));
    if(!Missing.IsEmpty()){Out+=FString::Printf(TEXT("\n  %s：%s"),LDTerms::NotCollected,*FString::Join(Missing,TEXT("、")));}
    return Out;
}
FString BlueprintOutcome(const FLDBlueprintRecord& Record)
{
    // A score_reached snapshot records the outcome, not the deciding delivery (DEV can also decide a winner).
    const FString Ending=Record.EndReason==TEXT("host_ended")?FString(TEXT("房主结束了本局"))
        :Record.EndReason==TEXT("score_reached")?FString(TEXT("本局已决胜"))
        :Record.EndReason==TEXT("score_timeout")?FString(TEXT("到时判胜"))
        :Record.EndReason==TEXT("no_champion")?FString(TEXT("无人获胜")):Record.EndReason;
    if(Record.Outcome==TEXT("won")){return Ending+TEXT(" · 你是")+LDTerms::Winner;}
    if(Record.Outcome==TEXT("lost")){return Ending+TEXT(" · 王座归了别人");}
    return Ending;
}
}

FString ULDBlueprintPanel::Describe(const FLDBlueprintRecord& Record,const FLDDemoContentDefinitions* Definitions)
{
    TArray<FString> Lines;
    const int64 Seconds=FMath::Max<int64>(0,Record.DurationMs)/1000;
    Lines.Add(FString::Printf(TEXT("结果：%s · 用时 %lld:%02lld · 最终 Lv%u · %s %lld · %s %lld · %s %lld"),*BlueprintOutcome(Record),
        Seconds/60,Seconds%60,uint32(Record.FinalLevel),LDTerms::ResultKills,Record.Kills,LDTerms::ResultDeaths,Record.Deaths,
        LDTerms::ResultAssists,Record.Assists));
    Lines.Add(FString());
    Lines.Add(TEXT("最终构筑"));
    Lines.Add(BlueprintStructure(Record.FinalBuild,Definitions));
    Lines.Add(FString());
    for(int32 Index=0;Index<Record.Versions.Num();++Index)
    {
        const FLDBlueprintVersion& Version=Record.Versions[Index];
        FString Head=FString::Printf(TEXT("版本 %d/%d · %s – %s · Lv%u–%u"),Index+1,Record.Versions.Num(),
            *BlueprintClock(Version.FromMs,Record.StartedAtMs),*BlueprintClock(Version.ToMs,Record.StartedAtMs),
            uint32(Version.LevelFrom),uint32(Version.LevelTo));
        Lines.Add(FString());
        Lines.Add(MoveTemp(Head));
        Lines.Add(BlueprintStructure(Version.Structure,Definitions));
        Lines.Add(BlueprintFacts(Version));
    }
    return FString::Join(Lines,TEXT("\n"));
}

namespace
{
using FBlueprintPainter=TFunction<void(const LDUIPaint::FContext&)>;
FBox2D BlueprintWhole(const LDUIPaint::FContext& P){return FBox2D(FVector2D::ZeroVector,FVector2D(P.Geometry.GetLocalSize()));}
// Child inset over a painted surface that fills the overlay.
UOverlay* BlueprintPainted(UWidgetTree* Tree,UWidget* Child,const FMargin& Inset,FBlueprintPainter Painter)
{
    auto* Surface=Tree->ConstructWidget<UOverlay>();
    auto* Layer=Tree->ConstructWidget<ULDPaintLayer>();Layer->Painter=MoveTemp(Painter);
    UOverlaySlot* LayerSlot=Surface->AddChildToOverlay(Layer);
    LayerSlot->SetHorizontalAlignment(HAlign_Fill);LayerSlot->SetVerticalAlignment(VAlign_Fill);
    UOverlaySlot* ChildSlot=Surface->AddChildToOverlay(Child);
    ChildSlot->SetHorizontalAlignment(HAlign_Fill);ChildSlot->SetVerticalAlignment(VAlign_Fill);ChildSlot->SetPadding(Inset);
    return Surface;
}
// A match of the left column on the tile colour: lighter under the pointer, an orange edge when it is the one shown.
ULDCommandButton* BlueprintRow(UWidgetTree* Tree,const FString& Value,TFunction<void()> Action,FName Name,TFunction<bool()> IsSelected)
{
    ULDCommandButton* Button=LDWidgets::Button(Tree,Value,MoveTemp(Action),false,Name);
    LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
    FButtonStyle Style=Button->GetStyle();
    Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
    Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
    UTextBlock* Words=CastChecked<UTextBlock>(Button->GetContent());Words->RemoveFromParent();
    Words->SetFont(LDPopup::BodyFont(18.f,1.f));Words->SetColorAndOpacity(FSlateColor(LDPopup::TextInk));
    Words->SetAutoWrapText(true);Words->SetJustification(ETextJustify::Left);
    TWeakObjectPtr<ULDCommandButton> Weak(Button);
    Button->SetContent(BlueprintPainted(Tree,Words,FMargin(20.f,16.f),[Weak,IsSelected](const LDUIPaint::FContext& P)
    {
        const bool bHot=Weak.IsValid()&&Weak->IsHovered();
        const bool bFocus=Weak.IsValid()&&Weak->HasKeyboardFocus();
        const bool bSelected=IsSelected&&IsSelected();
        const FBox2D Box=BlueprintWhole(P);
        LDBroadcastPaint::Block(P,P.Layer,Box,bSelected||bHot?LDInk::TileHot:LDPopup::Tile);
        if(bSelected){LDBroadcastPaint::Block(P,P.Layer+1,FBox2D(Box.Min,FVector2D(Box.Min.X+4.,Box.Max.Y)),LDPopup::SlabFill);}
        if(bFocus){LDBroadcastPaint::Frame(P,P.Layer+2,Box,FLinearColor::White,2.f);}
    }));
    return Button;
}
// A state line on the tile colour (本局 before its record exists).
UWidget* BlueprintTile(UWidgetTree* Tree,UTextBlock* Words)
{
    return BlueprintPainted(Tree,Words,FMargin(20.f,18.f),[](const LDUIPaint::FContext& P){LDBroadcastPaint::Block(P,P.Layer,BlueprintWhole(P),LDPopup::Tile);});
}
// 1080p sizes of the mock (menus redesign, Blueprint): the page height and the left column's width and side padding.
constexpr float BlueprintPageHeight=840.f,BlueprintListWidth=420.f,BlueprintListSide=26.f,BlueprintHole=76.f;
}

TSharedRef<SWidget> ULDBlueprintPanel::RebuildWidget()
{
    if(!MainPanel)
    {
        // The popup kit's full page: the matches on the left (本局, then the saved files), the chosen match's build on the
        // right, the file actions in the foot. Built at text scale 1; NativeTick rescales it to the player's text size.
        UWidgetTree* Tree=WidgetTree;
        LDPopup::FFrameArgs Args;
        Args.Title=LDTerms::BuildBlueprint;Args.Sub=TEXT("本机记录 · 只读");Args.Width=LDPopup::PageWidth;Args.Height=BlueprintPageHeight;Args.BodyPad=FMargin(0);
        Args.Surface=LDPopup::FFrameArgs::ESurface::Guide;
        Args.OnClose=[this](){ClosePanel();};Args.CloseName=TEXT("BlueprintClose");
        const LDPopup::FFrame Dialog=LDPopup::Frame(Tree,Args,1.f);
        // Esc itself closes; keyboard order starts in the page.
PRAGMA_DISABLE_DEPRECATION_WARNINGS
        Dialog.Close->IsFocusable=false;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
        MainPanel=Dialog.Root;
        auto* Columns=Tree->ConstructWidget<UHorizontalBox>();
        Dialog.Body->AddChildToVerticalBox(Columns)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

        // Left: 本局 (not on the main menu, where no match exists), then the saved files or dashed holes while there are none.
        auto* Matches=Tree->ConstructWidget<UVerticalBox>();
        auto* MatchesBox=Tree->ConstructWidget<USizeBox>();MatchesBox->SetWidthOverride(BlueprintListWidth);
        CastChecked<USizeBoxSlot>(MatchesBox->SetContent(Matches))->SetPadding(FMargin(BlueprintListSide,0.f));
        Columns->AddChildToHorizontalBox(MatchesBox);
        auto* ThisMatch=Tree->ConstructWidget<UVerticalBox>();MatchSection=ThisMatch;
        ThisMatch->AddChildToVerticalBox(LDPopup::Section(Tree,TEXT("本局"),1.f))->SetPadding(FMargin(0,6,0,8));
        MatchTile=Tree->ConstructWidget<UVerticalBox>();ThisMatch->AddChildToVerticalBox(MatchTile);
        Matches->AddChildToVerticalBox(ThisMatch)->SetPadding(FMargin(0,0,0,18));
        // P4-C Build Pin C1: the five built-in street templates, one per stat, and the current pin; any of them, this match's
        // build or a saved file's can be pinned as the next match's 路标 (local settings only).
        Matches->AddChildToVerticalBox(LDPopup::Section(Tree,TEXT("街头样板 · 下局路标"),1.f))->SetPadding(FMargin(0,0,0,8));
        TemplateList=Tree->ConstructWidget<UVerticalBox>();
        for(int32 Index=0;Index<LDBuildPin::StreetTemplates().Num();++Index)
        {
            FLDBuildPin Named;
            const FString Caption=LDBuildPin::FromTemplate(Index,Definitions(),Named)?Named.Name:FString(LDBuildPin::StreetTemplates()[Index].Flavour);
            ULDCommandButton* Row=BlueprintRow(Tree,Caption,[this,Index](){ShowTemplate(Index);},FName(*FString::Printf(TEXT("BlueprintTemplate%d"),Index)),
                [this,Index](){return Mode==EMode::Template&&SelectedTemplate==Index;});
            UTextBlock* RowCaption=LDPopup::CaptionOf(Row);RowCaption->SetAutoWrapText(false);RowCaption->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
            TemplateList->AddChildToVerticalBox(Row)->SetPadding(FMargin(0,0,0,6));
        }
        Matches->AddChildToVerticalBox(TemplateList);
        PinText=LDPopup::Line(Tree,TEXT(""),16.f,LDPopup::Sub,1.f,LDUIFonts::ERole::Body,true);
        Matches->AddChildToVerticalBox(PinText)->SetPadding(FMargin(0,4,0,14));
        PastSection=LDPopup::Section(Tree,TEXT("以前的对局"),1.f);
        Matches->AddChildToVerticalBox(PastSection)->SetPadding(FMargin(0,8,0,8));
        FileList=Tree->ConstructWidget<UVerticalBox>();
        FileScroll=Tree->ConstructWidget<UScrollBox>();FileScroll->SetClipping(EWidgetClipping::ClipToBounds);FileScroll->AddChild(FileList);
        UVerticalBoxSlot* FilesSlot=Matches->AddChildToVerticalBox(FileScroll);FilesSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));FilesSlot->SetPadding(FMargin(0,0,0,16));
        auto* Edge=Tree->ConstructWidget<USizeBox>();Edge->SetWidthOverride(1.f);Edge->SetVisibility(ESlateVisibility::HitTestInvisible);
        auto* EdgeLayer=Tree->ConstructWidget<ULDPaintLayer>();
        EdgeLayer->Painter=[](const LDUIPaint::FContext& P){LDBroadcastPaint::Block(P,P.Layer,BlueprintWhole(P),LDPopup::Divider);};
        Edge->SetContent(EdgeLayer);
        Columns->AddChildToHorizontalBox(Edge);

        // Right: the chosen match's build (today's display), or the prompt to choose one.
        auto* Right=Tree->ConstructWidget<UOverlay>();
        Columns->AddChildToHorizontalBox(Right)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        UTextBlock* Prompt=LDPopup::Line(Tree,TEXT("选一局查看它的构筑"),22.f,LDPopup::Faint,1.f);Placeholder=Prompt;
        UOverlaySlot* PromptSlot=Right->AddChildToOverlay(Prompt);PromptSlot->SetHorizontalAlignment(HAlign_Center);PromptSlot->SetVerticalAlignment(VAlign_Center);
        auto* Root=Tree->ConstructWidget<UVerticalBox>();DetailColumn=Root;
        UOverlaySlot* DetailSlot=Right->AddChildToOverlay(Root);DetailSlot->SetHorizontalAlignment(HAlign_Fill);DetailSlot->SetVerticalAlignment(VAlign_Fill);
        DetailSlot->SetPadding(FMargin(32,6,32,0));
        SourceText=LDPopup::Line(Tree,TEXT(""),22.f,LDPopup::TextInk,1.f,LDUIFonts::ERole::Strong,true);Root->AddChildToVerticalBox(SourceText);
        StatusText=LDPopup::Line(Tree,TEXT(""),16.f,LDPopup::Sub,1.f,LDUIFonts::ERole::Body,true);Root->AddChildToVerticalBox(StatusText)->SetPadding(FMargin(0,6,0,0));
        NoticeText=LDPopup::Line(Tree,TEXT(""),16.f,LDHUDStyle::TextWarning,1.f,LDUIFonts::ERole::Body,true);Root->AddChildToVerticalBox(NoticeText)->SetPadding(FMargin(0,4,0,0));
        NoticeText->SetVisibility(ESlateVisibility::Collapsed);
        // B5: the shown build drawn as five slot lanes of card faces linked by bolts, its name an italic gold stamp, and the
        // 路标 seal dropping onto it when pinned.
        {
            auto* StripSize=Tree->ConstructWidget<USizeBox>();StripSize->SetHeightOverride(128.f);
            auto* StripLayer=Tree->ConstructWidget<ULDPaintLayer>();
            TWeakObjectPtr<ULDBlueprintPanel> WeakPanel(this);
            StripLayer->Painter=[WeakPanel](const LDUIPaint::FContext& P){if(WeakPanel.IsValid()){WeakPanel->PaintStrip(P);}};
            StripSize->SetContent(StripLayer);StripSize->SetVisibility(ESlateVisibility::Collapsed);
            PinStrip=StripSize;
            Root->AddChildToVerticalBox(StripSize)->SetPadding(FMargin(0,10,0,0));
        }
        auto* Body=Tree->ConstructWidget<UVerticalBox>();
        StructureList=Tree->ConstructWidget<UVerticalBox>();Body->AddChildToVerticalBox(StructureList);
        PreviewText=LDPopup::Line(Tree,TEXT(""),16.f,LDPopup::Soft,1.f);
        PreviewText->SetWrapTextAt(230);
        HistoryButton=LDPopup::Ghost(Tree,TEXT("展开对局数据与版本记录"),[this]()
        {bHistory=!bHistory;BlueprintShow(BodyText,bHistory,ESlateVisibility::HitTestInvisible);
        BlueprintText(LDPopup::CaptionOf(HistoryButton),bHistory?TEXT("收起对局数据与版本记录"):TEXT("展开对局数据与版本记录"));},TEXT("BlueprintHistory"),1.f,18.f,FMargin(22.f,8.f));
        Body->AddChildToVerticalBox(HistoryButton)->SetPadding(FMargin(0,8,0,8));
        BodyText=LDPopup::Line(Tree,TEXT(""),16.f,LDPopup::Soft,1.f,LDUIFonts::ERole::Body,true);Body->AddChildToVerticalBox(BodyText);BlueprintShow(BodyText,false);
        Scroll=Tree->ConstructWidget<UScrollBox>();Scroll->SetClipping(EWidgetClipping::ClipToBounds);Scroll->AddChild(Body);
        auto* PreviewScroll=Tree->ConstructWidget<UScrollBox>();PreviewScroll->SetClipping(EWidgetClipping::ClipToBounds);PreviewScroll->AddChild(PreviewText);
        auto* PreviewSize=Tree->ConstructWidget<USizeBox>();PreviewSize->SetWidthOverride(250);PreviewSize->SetContent(PreviewScroll);
        auto* Split=Tree->ConstructWidget<UHorizontalBox>();
        Split->AddChildToHorizontalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        Split->AddChildToHorizontalBox(PreviewSize)->SetPadding(FMargin(20,0,0,0));
        UVerticalBoxSlot* SplitSlot=Root->AddChildToVerticalBox(Split);SplitSlot->SetPadding(FMargin(0,12,0,0));SplitSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

        // Foot, left: the file actions as ghosts, then the last action's result.
        auto AddAction=[&Dialog](UWidget* Action){Dialog.FootLeft->AddChildToHorizontalBox(Action)->SetPadding(FMargin(0,0,14,0));};
        ExportButton=LDPopup::Ghost(Tree,LDTerms::BlueprintExport,[this]()
        {
            if(ULDBuildBlueprintComponent* Owner=Channel()){SetAction(Owner->ExportCurrent());}
        },TEXT("BlueprintExport"),1.f);
        AddAction(ExportButton);
        ULDCommandButton* OpenFolderButton=LDPopup::Ghost(Tree,LDTerms::BlueprintOpenFolder,[this]()
        {
            if(ULDBuildBlueprintComponent* Owner=Channel()){SetAction(Owner->OpenFolder());}
        },TEXT("BlueprintOpenFolder"),1.f);
        AddAction(OpenFolderButton);
        // The saved files are always listed on the left; 导入查看 reads the folder again (a file just dropped into Imports).
        ImportButton=LDPopup::Ghost(Tree,LDTerms::BlueprintImport,[this](){ShowList();},TEXT("BlueprintImport"),1.f);
        AddAction(ImportButton);
        PinButton=LDPopup::Ghost(Tree,TEXT("钉为下局路标"),[this](){PinShown();},TEXT("BlueprintPin"),1.f);
        AddAction(PinButton);
        // Opening the folder and the import view are development tools: a shipping build offers neither.
#if UE_BUILD_SHIPPING
        OpenFolderButton->SetVisibility(ESlateVisibility::Collapsed);
        ImportButton->SetVisibility(ESlateVisibility::Collapsed);
#endif
        ActionText=LDPopup::Line(Tree,TEXT(""),16.f,LDPopup::Sub,1.f,LDUIFonts::ERole::Body,true);
        UHorizontalBoxSlot* ActionSlot=Dialog.FootLeft->AddChildToHorizontalBox(ActionText);ActionSlot->SetVerticalAlignment(VAlign_Center);
        ActionText->SetWrapTextAt(560);

        // The 1400x840 page shrinks to fit a smaller window; pointer input beside it still reaches what is under the shade.
        auto* FitBox=Tree->ConstructWidget<UScaleBox>();FitBox->SetStretch(EStretch::ScaleToFit);FitBox->SetStretchDirection(EStretchDirection::DownOnly);
        FitBox->SetContent(Dialog.Root);
        UBorder* Shade=LDPopup::ShadeLayer(Tree);Shade->SetPadding(FMargin(24));Shade->SetVisibility(ESlateVisibility::SelfHitTestInvisible);Shade->SetContent(FitBox);
        WidgetTree->RootWidget=Shade;DialogFace=Dialog.Root;
        SetVisibility(bOpen?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
    }
    return Super::RebuildWidget();
}
UWidget* ULDBlueprintPanel::FocusScope() const{return MainPanel;}
UWidget* ULDBlueprintPanel::HitArea() const{return MainPanel;}
void ULDBlueprintPanel::OpenPanel()
{
    if(const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());PC&&PC->HUDUI)
    {
        if(PC->HUDUI->ChoicesPanel){PC->HUDUI->ChoicesPanel->ClosePanel();}
    }
    if(!bOpen)
    {
        LDMotion::FPresence Dim;Dim.From=LDMotion::EFrom::Nowhere;Dim.In=.12;
        LDMotion::Present(this,true,Dim);
        LDMotion::FPresence Grow;Grow.From=LDMotion::EFrom::Small;Grow.Shown=ESlateVisibility::Visible;
        LDMotion::Enter(DialogFace,Grow);
        LDWidgets::PlayCue(this,ELDAudioCue::UIMenuOpen);
    }
    bOpen=true;
    SetAction(FString());
    // On the main menu there is no match record: the page is the read-only list of saved files.
    const auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
    bListOnly=Owner&&Owner->IsFrontend();
    if(!MainPanel){return;}
    BlueprintShow(MatchSection,!bListOnly);
    // Export belongs to this match's record; RefreshMatch shows it once that record is there.
    BlueprintShow(ExportButton,false);
    ShowList();
    if(bListOnly){Mode=EMode::List;SelectedPath.Reset();ShowDetail(false);}else{ShowMatch();}
    RefreshPin();
}
bool ULDBlueprintPanel::ClosePanel()
{
    if(bOpen){LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopClose);}
    bOpen=false;
    LDMotion::FPresence Dim;Dim.From=LDMotion::EFrom::Nowhere;
    LDMotion::Present(this,false,Dim);
    return true;
}
ULDBuildBlueprintComponent* ULDBlueprintPanel::Channel() const
{
    const ALDPlayerController* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    return PC?PC->BuildBlueprints.Get():nullptr;
}
const FLDDemoContentDefinitions* ULDBlueprintPanel::Definitions()
{
    if(!bContentTried)
    {
        bContentTried=true;FString Error;
        if(!LDDemoEntry::LoadRuntimeContent(Content,Error)||!Content){Content.Reset();UE_LOG(LogLDUI,Warning,TEXT("LD_BUILD_BLUEPRINT_CONTENT_UNAVAILABLE %s"),*Error);}
        if(!LDDemoEntry::ReadProductVersion(LocalProduct,Error)){LocalProduct.Reset();}
    }
    return Content?&Content->Get():nullptr;
}
void ULDBlueprintPanel::SetAction(const FString& Text)
{
    BlueprintText(ActionText,Text);BlueprintShow(ActionText,!Text.IsEmpty(),ESlateVisibility::HitTestInvisible);
}
void ULDBlueprintPanel::ShowDetail(bool bShown)
{
    BlueprintShow(DetailColumn,bShown);BlueprintShow(Placeholder,!bShown,ESlateVisibility::HitTestInvisible);
    if(!bShown){TilePreviews.Reset();PinnedDetail.Reset();StructureList->ClearChildren();BlueprintText(BodyText,FString());ShownPin.Reset();RefreshPin();}
}
void ULDBlueprintPanel::ShowRecord(const FLDBlueprintRecord& Record,const FLDDemoContentDefinitions* Local)
{
    DisplayRecord=Record;
    ShowVersion(INDEX_NONE,Local);
    LDMotion::FPresence How;How.From=LDMotion::EFrom::Right;How.Travel=40.f;How.Shown=DetailColumn->GetVisibility();
    LDMotion::Enter(DetailColumn,How);
}
void ULDBlueprintPanel::ShowVersion(int32 Index,const FLDDemoContentDefinitions* Local)
{
    const auto& Record=DisplayRecord;
    const auto* Version=Record.Versions.IsValidIndex(Index)?&Record.Versions[Index]:nullptr;
    const auto& Build=Version?Version->Structure:Record.FinalBuild;
    StructureList->ClearChildren();TilePreviews.Reset();PinnedDetail.Reset();bHistory=false;
    BlueprintShow(StructureList,true);BlueprintShow(PreviewText,true);BlueprintShow(HistoryButton,true);
    BlueprintShow(BodyText,false);BlueprintText(BodyText,Describe(Record,Local));
    BlueprintText(LDPopup::CaptionOf(HistoryButton),TEXT("展开对局数据与版本记录"));
    BlueprintText(PreviewText,FString());
    const ALDPlayerController* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const FLDProgressionView* Own=PC?PC->ReadOwnProgression():nullptr;
    LDHUD::FCardStats CardStats;
    CardStats.Level=Version?Version->LevelTo:Record.FinalLevel;
    CardStats.bShowScalingFormula=true;
    if(!Record.Versions.IsEmpty())
    {
        auto* History=WidgetTree->ConstructWidget<UHorizontalBox>();
        const auto Change=[this,History](const TCHAR* Label,int32 Target,bool bEnabled)
        {
            auto* Choice=LDWidgets::Button(WidgetTree,Label,[this,Target](){ShowVersion(Target,Definitions());});
            Choice->SetIsEnabled(bEnabled);History->AddChildToHorizontalBox(Choice)->SetPadding(FMargin(0,0,8,0));
        };
        Change(TEXT("上一版"),Version?Index-1:Record.Versions.Num()-1,!Version||Index>0);
        Change(TEXT("下一版"),Index+1,Version&&Index+1<Record.Versions.Num());
        Change(TEXT("最终构筑"),INDEX_NONE,Version!=nullptr);
        StructureList->AddChildToVerticalBox(History)->SetPadding(FMargin(0,0,0,12));
        if(Version)
        {
            const FString Time=FString::Printf(TEXT("版本 %d / %d    %s – %s    Lv%u"),Index+1,Record.Versions.Num(),
                *BlueprintClock(Version->FromMs,Record.StartedAtMs),*BlueprintClock(Version->ToMs,Record.StartedAtMs),uint32(Version->LevelTo));
            StructureList->AddChildToVerticalBox(LDWidgets::Text(WidgetTree,Time,18))->SetPadding(FMargin(0,0,0,14));
        }
    }
    auto* Slots=WidgetTree->ConstructWidget<UHorizontalBox>();
    StructureList->AddChildToVerticalBox(Slots)->SetPadding(FMargin(0,0,0,12));
    auto Tile=[this,Local](const FString& Id,const FString& Caption,const FString& State,const FString& Detail,float Width)
    {
        auto* Face=WidgetTree->ConstructWidget<UVerticalBox>();
        auto* Picture=WidgetTree->ConstructWidget<UImage>();LDUIIcons::Apply(Picture,LDHUD::ContentIconId(Local,Id),0);
        auto* ImageSize=WidgetTree->ConstructWidget<USizeBox>();ImageSize->SetWidthOverride(44);ImageSize->SetHeightOverride(44);ImageSize->SetContent(Picture);
        Face->AddChildToVerticalBox(ImageSize)->SetHorizontalAlignment(HAlign_Center);
        auto* Name=LDWidgets::Text(WidgetTree,Caption,LDHUDStyle::TypeSmall);Name->SetAutoWrapText(false);Name->SetWrapTextAt(Width-24);
        Face->AddChildToVerticalBox(Name)->SetPadding(FMargin(0,6,0,4));ScaleNewText(Name);
        auto* Held=LDWidgets::Text(WidgetTree,State,LDHUDStyle::TypeTiny);Held->SetAutoWrapText(false);Held->SetWrapTextAt(Width-24);Held->SetColorAndOpacity(LDHUDStyle::TextSecondary);
        Face->AddChildToVerticalBox(Held);ScaleNewText(Held);
        auto* Button=LDWidgets::Button(WidgetTree,TEXT(""),[this,Detail](){PinnedDetail=Detail;BlueprintText(PreviewText,Detail);});
        Button->SetContent(Face);TilePreviews.Add({Button,Detail});
        auto* Size=WidgetTree->ConstructWidget<USizeBox>();Size->SetWidthOverride(Width);Size->SetContent(Button);return Size;
    };
    for(uint8 Key=0;Key<3;++Key)
    {
        const FString KeyName=LDHUD::SlotKey(Key);
        const FLDBlueprintActive* Active=Build.Actives.FindByPredicate([&KeyName](const FLDBlueprintActive& Row){return Row.Slot==KeyName;});
        const FString Id=Active?Active->Ability:FString();
        const FString Name=Active?BlueprintName(Local,Id):FString(TEXT("空槽"));
        const bool bHeld=Own&&(LDHUD::ActiveInSlot(*Own,Key)==FName(*Id)
            ||Own->Actives.ContainsByPredicate([&Id](const FLDActiveSlotView& Row){return Row.DefinitionId==FName(*Id);}));
        FString Description;
        if(Active)
        {
            const LDHUD::FActiveCardView Card=LDHUD::ActiveCard(FName(*Id),Local,CardStats);
            Description=Card.SentencePlain;
            if(Card.bKnown){Description+=TEXT("\n")+Card.Target+TEXT("\n")+Card.Cost;}
        }
        Slots->AddChildToHorizontalBox(Tile(Id,KeyName+TEXT(" · ")+Name,!Active?TEXT("未配置"):!Own?(bListOnly?TEXT(""):TEXT("本局持有状态不可用")):bHeld?TEXT("本局已有"):TEXT("本局缺少"),
            Name+TEXT("\n")+Description,200))->SetPadding(FMargin(0,0,8,0));
    }
    TArray<FString> Stats;
    for(const FLDBlueprintStat& Stat:Build.Stats){Stats.Add(BlueprintName(Local,Stat.Stat)+FString::Printf(TEXT(" %d 属性点"),Stat.Points));}
    auto* Points=LDWidgets::Text(WidgetTree,TEXT("属性分配：")+FString::Join(Stats,TEXT(" · ")),LDHUDStyle::TypeSmall);
    Points->SetAutoWrapText(false);Points->SetWrapTextAt(600);ScaleNewText(Points);StructureList->AddChildToVerticalBox(Points)->SetPadding(FMargin(0,0,0,12));
    auto* Components=WidgetTree->ConstructWidget<UWrapBox>();Components->SetExplicitWrapSize(true);Components->SetWrapSize(620);Components->SetInnerSlotPadding(FVector2D(8,8));
    StructureList->AddChildToVerticalBox(Components);
    for(const FLDBlueprintCard& Recorded:Build.Cards)
    {
        const FString Name=BlueprintName(Local,Recorded.Card);
        const bool bHeld=Own&&LDHUD::OwnedCopies(*Own,FName(*Recorded.Card))>0;
        const LDHUD::FCardFaceView Card=LDHUD::CardFace(FName(*Recorded.Card),Local,CardStats);
        // The hover tip names the card's numbers and costs too (LDHUD::CardFormula), as the build page's hover card does.
        FString CardTip=Name+TEXT("\n安装位置：")+BlueprintPlace(Recorded,Local)+TEXT("\n")+Card.SentencePlain;
        // P3-D: the face's foot and supplementary line, so no rule the short sentence leaves out is lost here.
        for(const FString* Each:{&Card.Foot,&Card.Detail}){if(!Each->IsEmpty()){CardTip+=TEXT("\n")+*Each;}}
        const LDHUD::FCardFormula CardNumbers=LDHUD::CardFormula(Local,FName(*Recorded.Card),CardStats,1);
        for(const FString& Each:CardNumbers.Lines){CardTip+=TEXT("\n")+Each;}
        for(const FString& Each:CardNumbers.FlatCosts){CardTip+=TEXT("\n代价：")+Each;}
        for(const FString& Each:CardNumbers.Costs){CardTip+=TEXT("\n代价：")+Each;}
        Components->AddChildToWrapBox(Tile(Recorded.Card,Name,!Own?(bListOnly?TEXT(""):TEXT("本局持有状态不可用")):bHeld?TEXT("本局已有"):TEXT("本局缺少"),
            CardTip,138));
    }
}
void ULDBlueprintPanel::ShowMatch()
{
    Mode=EMode::Match;SelectedPath.Reset();SelectedTemplate=INDEX_NONE;
    ShownState=MAX_uint8;
    RefreshMatch();
}
void ULDBlueprintPanel::RefreshMatch()
{
    if(!MainPanel||bListOnly){return;}
    const ULDBuildBlueprintComponent* Owner=Channel();
    const ELDBlueprintDelivery State=Owner?Owner->Delivery():ELDBlueprintDelivery::None;
    const FGuid Result=Owner?Owner->DeliveredResult():FGuid();
    const bool bSaved=Owner&&Owner->IsSaved();
    const FString Problem=Owner?Owner->Problem():FString();
    if(ShownState==uint8(State)&&ShownResult==Result&&bShownSaved==bSaved&&ShownProblem==Problem){return;}
    ShownState=uint8(State);ShownResult=Result;bShownSaved=bSaved;ShownProblem=Problem;
    BlueprintShow(ExportButton,State==ELDBlueprintDelivery::Received);
    // The 本局 tile: the record once it exists (choosing it shows it on the right), its state before that.
    MatchTile->ClearChildren();
    if(State==ELDBlueprintDelivery::Received)
    {
        const FLDBlueprintRecord& Record=Owner->Record();
        const int64 Seconds=FMath::Max<int64>(0,Record.DurationMs)/1000;
        ULDCommandButton* Row=BlueprintRow(WidgetTree,FString::Printf(TEXT("%s\n用时 %lld:%02lld · Lv%u"),*BlueprintOutcome(Record),Seconds/60,Seconds%60,uint32(Record.FinalLevel)),
            [this](){ShowMatch();},NAME_None,[this](){return Mode==EMode::Match;});
        ScaleNewText(LDPopup::CaptionOf(Row));
        MatchTile->AddChildToVerticalBox(Row);
    }
    else
    {
        const FString Line=State==ELDBlueprintDelivery::Receiving?FString(TEXT("正在接收本局的构筑蓝图…"))
            :State==ELDBlueprintDelivery::Failed?FString(TEXT("本局没有构筑蓝图："))+Problem:FString(TEXT("本局结束后生成"));
        UTextBlock* Words=LDPopup::Line(WidgetTree,Line,19.f,LDPopup::Sub,1.f,LDUIFonts::ERole::Body,true);ScaleNewText(Words);
        MatchTile->AddChildToVerticalBox(BlueprintTile(WidgetTree,Words));
    }
    if(Mode!=EMode::Match){return;}
    if(State!=ELDBlueprintDelivery::Received){ShowDetail(false);return;}
    ShowDetail(true);
    const FLDBlueprintRecord& Record=Owner->Record();
    BlueprintText(SourceText,TEXT("本局"));BlueprintShow(StatusText,true,ESlateVisibility::HitTestInvisible);
    BlueprintText(StatusText,bSaved
        ?FString::Printf(TEXT("已自动保存：%s%s"),*LDBuildBlueprintStore::DisplayPath(Owner->SavedPath()),
            Problem.IsEmpty()?TEXT(""):*(FString(TEXT(" · "))+Problem))
        :FString(TEXT("自动保存失败："))+Problem);
    const FLDDemoContentDefinitions* Local=Definitions();
    TArray<FString> Notices;
    LDBuildBlueprint::Notices(Record,Local,LocalProduct,Notices);
    ShowRecord(Record,Local);
    if(!LDBuildPin::FromStructure(Record.FinalBuild,FString::Printf(TEXT("本局构筑 · Lv%u"),uint32(Record.FinalLevel)),TEXT("blueprint:match"),ShownPin)){ShownPin.Reset();}
    RefreshPin();
    BlueprintText(NoticeText,FString::Join(Notices,TEXT("\n")));BlueprintShow(NoticeText,!Notices.IsEmpty(),ESlateVisibility::HitTestInvisible);
    Scroll->ScrollToStart();
}
void ULDBlueprintPanel::ShowList()
{
    if(!MainPanel){return;}
    // The saved files (Saved/Blueprints), newest listing as the store gives it; dashed holes while there are none.
    const FString Directory=LDBuildBlueprintStore::UserDirectory();
    TArray<FString> Files;LDBuildBlueprintStore::ListViewable(Directory,Files);
    BlueprintText(CastChecked<UTextBlock>(Placeholder),Files.IsEmpty()?TEXT("还没有历史蓝图。完成对局后可在这里回看构筑。"):TEXT("选一局查看它的构筑"));
    FileList->ClearChildren();
    for(int32 Index=0;Index<Files.Num()&&Index<BlueprintListLimit;++Index)
    {
        const FString Path=Files[Index];
        FString Filename=FPaths::GetCleanFilename(Path);
        Filename.RemoveFromEnd(TEXT(".ldbuild.json"));
        if(Filename.StartsWith(TEXT("match-"))&&Filename.Len()==38)
        {Filename=Filename.Left(14)+TEXT("…")+Filename.Right(4);}
        ULDCommandButton* Row=BlueprintRow(WidgetTree,Filename,[this,Path](){ShowImported(Path);},NAME_None,
            [this,Path](){return Mode==EMode::Imported&&SelectedPath==Path;});
        LDWidgets::SetTip(Row,LDBuildBlueprintStore::DisplayPath(Path));
        UTextBlock* Caption=LDPopup::CaptionOf(Row);
        Caption->SetAutoWrapText(false);Caption->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
        ScaleNewText(Caption);
        FileList->AddChildToVerticalBox(Row)->SetPadding(FMargin(0,0,0,10));
    }
    if(Files.IsEmpty())
    {
        FileList->AddChildToVerticalBox(LDPopup::DashedHole(WidgetTree,BlueprintHole));
        FileList->AddChildToVerticalBox(LDPopup::DashedHole(WidgetTree,BlueprintHole))->SetPadding(FMargin(0,10,0,0));
    }
    FileScroll->ScrollToStart();
}
void ULDBlueprintPanel::ShowImported(const FString& Path)
{
    if(!MainPanel){return;}
    Mode=EMode::Imported;SelectedPath=Path;SelectedTemplate=INDEX_NONE;ShownPin.Reset();
    ShowDetail(true);
    TilePreviews.Reset();PinnedDetail.Reset();StructureList->ClearChildren();
    BlueprintShow(BodyText,false);BlueprintShow(StructureList,false);BlueprintShow(PreviewText,false);BlueprintShow(HistoryButton,false);
    BlueprintText(SourceText,FString::Printf(TEXT("导入：%s"),*LDBuildBlueprintStore::DisplayPath(Path)));BlueprintShow(StatusText,true,ESlateVisibility::HitTestInvisible);
    FLDBlueprintRecord Record;FString Detail;
    const ELDBlueprintParseError Error=LDBuildBlueprintStore::ReadFile(Path,Record,Detail);
    TArray<FString> Notices;
    if(Error!=ELDBlueprintParseError::None)
    {
        BlueprintText(StatusText,FString(TEXT("无法导入查看："))+LDBuildBlueprint::DescribeError(Error,Detail));
        BlueprintText(BodyText,FString());
        UE_LOG(LogLDUI,Log,TEXT("LD_BUILD_BLUEPRINT_IMPORT_REFUSED file=%s reason=%s"),*FPaths::GetCleanFilename(Path),*LDLog::Quote(Detail));
    }
    else
    {
        BlueprintText(StatusText,Record.Origin==LDBuildBlueprint::OriginExport?TEXT("导出的蓝图"):TEXT("自动保存的蓝图"));
        const FLDDemoContentDefinitions* Local=Definitions();
        LDBuildBlueprint::Notices(Record,Local,LocalProduct,Notices);
        ShowRecord(Record,Local);
        FString Clean=FPaths::GetCleanFilename(Path);Clean.RemoveFromEnd(TEXT(".ldbuild.json"));
        if(!LDBuildPin::FromStructure(Record.FinalBuild,Clean,TEXT("blueprint:")+Clean,ShownPin)){ShownPin.Reset();}
    }
    RefreshPin();
    BlueprintText(NoticeText,FString::Join(Notices,TEXT("\n")));BlueprintShow(NoticeText,!Notices.IsEmpty(),ESlateVisibility::HitTestInvisible);
    Scroll->ScrollToStart();
}
void ULDBlueprintPanel::NativeTick(const FGeometry& Geometry,float DeltaSeconds)
{
    Super::NativeTick(Geometry,DeltaSeconds);
    // The 本局 tile follows the delivery whichever match is shown on the right.
    if(bOpen){RefreshMatch();}
    if(bOpen&&!TilePreviews.IsEmpty())
    {
        FString Detail=PinnedDetail;
        for(const FTilePreview& Tile:TilePreviews)
        {if(Tile.Button&&(Tile.Button->IsHovered()||Tile.Button->HasKeyboardFocus())){Detail=Tile.Detail;break;}}
        BlueprintText(PreviewText,Detail);
    }
    const ALDPlayerController* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(PC&&PC->Controls){ApplyTextScale(PC->Controls->TextScale);}
}
void ULDBlueprintPanel::ShowTemplate(int32 Index)
{
    if(!MainPanel){return;}
    const FLDDemoContentDefinitions* Local=Definitions();
    FLDBuildPin Pin;
    if(!LDBuildPin::FromTemplate(Index,Local,Pin)){return;}
    Mode=EMode::Template;SelectedTemplate=Index;SelectedPath.Reset();
    ShowDetail(true);
    TilePreviews.Reset();PinnedDetail.Reset();StructureList->ClearChildren();
    BlueprintShow(StructureList,false);BlueprintShow(PreviewText,false);BlueprintShow(HistoryButton,false);
    BlueprintText(SourceText,Pin.Name);BlueprintShow(StatusText,true,ESlateVisibility::HitTestInvisible);
    BlueprintText(StatusText,TEXT("街头样板 · 只读"));
    // The template's cards by their suggested place, then what pinning it does (and does not do).
    TArray<FString> Lines;
    const TCHAR* const Places[]={TEXT("Q"),TEXT("W"),TEXT("E"),TEXT("冲刺（D）"),LDTerms::ColumnBody};
    for(uint8 Place=0;Place<=LDBuildPin::BodySlot;++Place)
    {
        TArray<FString> Names;
        for(const FLDBuildPinCard& Card:Pin.Cards){if(Card.Slot==Place){Names.Add(BlueprintName(Local,Card.CardId.ToString()));}}
        if(!Names.IsEmpty()){Lines.Add(FString::Printf(TEXT("%s：%s"),Places[Place],*FString::Join(Names,TEXT(" · "))));}
    }
    Lines.Add(FString());
    Lines.Add(TEXT("钉为下局路标后：下局悬停这些牌会多一行「路标核心 · 左键直装推荐槽」，左键或数字键拿牌时直接装到推荐槽（那个槽装不下时照常装到默认位置）。"));
    Lines.Add(TEXT("路标只存在本机设置里：服务器不知道，发牌概率不变。"));
    BlueprintText(BodyText,FString::Join(Lines,TEXT("\n")));BlueprintShow(BodyText,true,ESlateVisibility::HitTestInvisible);
    BlueprintText(NoticeText,FString());BlueprintShow(NoticeText,false);
    ShownPin=MoveTemp(Pin);
    RefreshPin();
    Scroll->ScrollToStart();
}
void ULDBlueprintPanel::RefreshPin()
{
    if(!MainPanel){return;}
    const ALDPlayerController* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const ULDControlSettings* Settings=PC?PC->Controls.Get():nullptr;
    const FLDBuildPin* Current=Settings&&Settings->GetBuildPin().IsSet()?&Settings->GetBuildPin():nullptr;
    BlueprintText(PinText,Current?FString(TEXT("当前路标：")+Current->Name):FString(TEXT("还没有下局路标")));
    BlueprintShow(PinButton,ShownPin.IsSet());
    BlueprintShow(PinStrip,ShownPin.IsSet(),ESlateVisibility::HitTestInvisible);
    if(PinButton){BlueprintText(LDPopup::CaptionOf(PinButton),Current&&*Current==ShownPin?TEXT("取消下局路标"):TEXT("钉为下局路标"));}
}
void ULDBlueprintPanel::PinShown()
{
    const ALDPlayerController* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    ULDControlSettings* Settings=PC?PC->Controls.Get():nullptr;
    if(!Settings||!ShownPin.IsSet()){SetAction(TEXT("本机设置未就绪，没有钉上路标。"));return;}
    const bool bClear=Settings->GetBuildPin()==ShownPin;
    FString Error;
    if(!Settings->SetAppliedBuildPin(bClear?FLDBuildPin():ShownPin,Error)){SetAction(TEXT("没有钉上路标：")+Error);return;}
    FString Saved;
    if(ULDGameInstance* Instance=Cast<ULDGameInstance>(GetGameInstance());Instance&&Instance->GetLocalControlSettings()==Settings)
    {
        const FLDLocalSettingsSaveResult Result=Instance->FlushLocalSettings();
        if(!Result.IsSaved()&&Result.Status!=ELDLocalSettingsSaveStatus::NoChanges){Saved=TEXT("（本次运行已生效，保存失败：")+Result.Message+TEXT("）");}
    }
    SetAction((bClear?FString(TEXT("已取消下局路标。")):TEXT("已钉为下局路标：")+ShownPin.Name)+Saved);
    if(!bClear){PinnedAt=FPlatformTime::Seconds();LDWidgets::PlayCue(this,ELDAudioCue::UIGain);}else{PinnedAt=-1.;}
    RefreshPin();
}

TArray<TArray<FName>> ULDBlueprintPanel::PinLanes(const FLDBuildPin& Pin)
{
    TArray<TArray<FName>> Lanes;Lanes.SetNum(LDBuildPin::BodySlot+1);
    for(const FLDBuildPinCard& Card:Pin.Cards){if(Card.Slot<=LDBuildPin::BodySlot){Lanes[Card.Slot].Add(Card.CardId);}}
    return Lanes;
}

float ULDBlueprintPanel::PinStampScale(double Age)
{
    if(Age<0.||Age>=StampStay){return 0.f;}
    const float Landed=LDTween::Progress(Age,StampLand,LDTween::ECurve::EaseOut);
    return FMath::Lerp(StampFrom,1.f,Landed);
}

void ULDBlueprintPanel::PaintStrip(const LDUIPaint::FContext& P)
{
    if(!ShownPin.IsSet()){return;}
    const FLDDemoContentDefinitions* Local=Definitions();
    const FVector2D Size(P.Geometry.GetLocalSize());
    const TArray<TArray<FName>> Lanes=PinLanes(ShownPin);
    const TCHAR* const Keys[]={TEXT("Q"),TEXT("W"),TEXT("E"),TEXT("D"),TEXT("体")};
    const float LaneW=float(Size.X)/float(Lanes.Num());
    constexpr float Face=40.f,Gap=10.f,Top=34.f;
    for(int32 Lane=0;Lane<Lanes.Num();++Lane)
    {
        const float X0=LaneW*float(Lane)+4.f;
        const FBox2D Cell(FVector2D(X0,Top-6.f),FVector2D(X0+LaneW-8.f,Size.Y-4.f));
        LDBroadcastPaint::Block(P,P.Layer,Cell,LDPopup::Tile);
        LDBroadcastPaint::Text(P,P.Layer+1,Keys[Lane],LDBroadcastPaint::LabelFont(16.f,true,1.f),FVector2D(X0+10.f,Top+8.f),LDBroadcast::White,FVector2D(0.,.5));
        const TArray<FName>& Cards=Lanes[Lane];
        if(Cards.IsEmpty()){LDBroadcastPaint::Text(P,P.Layer+1,TEXT("—"),LDBroadcastPaint::LabelFont(16.f,false,1.f),FVector2D(X0+LaneW*.5f,Top+48.f),LDBroadcast::Mute,FVector2D(.5,.5));continue;}
        // At most three faces fit a lane; more read as +N.
        const int32 Drawn=FMath::Min(Cards.Num(),3);
        FVector2D Prev=FVector2D::ZeroVector;
        for(int32 Index=0;Index<Drawn;++Index)
        {
            const FVector2D Min(X0+10.f+float(Index)*(Face+Gap),Top+26.f);
            const FBox2D Card(Min,Min+FVector2D(Face,Face));
            LDBroadcastPaint::Block(P,P.Layer+1,Card,LDBroadcast::Raised);
            if(UTexture2D* Icon=LDUIIcons::Find(LDHUD::ContentIconId(Local,Cards[Index].ToString())))
            {P.PicturePolygon(P.Layer+2,{Card.Min,FVector2D(Card.Max.X,Card.Min.Y),Card.Max,FVector2D(Card.Min.X,Card.Max.Y)},Card,Icon);}
            LDBroadcastPaint::Frame(P,P.Layer+3,Card,LDBroadcast::Gold.CopyWithNewOpacity(.55f),1.5f);
            // The bolt from the last face: a short zigzag in gold across the gap.
            if(Index>0)
            {
                const FVector2D From(Prev.X,Card.GetCenter().Y),To(Card.Min.X,Card.GetCenter().Y);
                const float Mid=float(From.X+To.X)*.5f;
                P.Stroke(P.Layer+3,{From,FVector2D(Mid-1.f,From.Y-6.f),FVector2D(Mid+1.f,From.Y+6.f),To},LDBroadcast::Gold,2.f);
            }
            Prev=FVector2D(Card.Max.X,Card.Min.Y);
        }
        if(Cards.Num()>Drawn)
        {LDBroadcastPaint::Text(P,P.Layer+1,FString::Printf(TEXT("+%d"),Cards.Num()-Drawn),LDBroadcastPaint::LabelFont(14.f,true,1.f),FVector2D(Cell.Max.X-8.f,Top+8.f),LDBroadcast::Grey,FVector2D(1.,.5));}
    }
    // The build's name, an italic gold stamp over the lanes' top right.
    const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(18.f,true,1.f);
    const FGeometry Leaning=P.Geometry.MakeChild(FVector2f(Size),FSlateLayoutTransform(),
        FWidgetTransform(FVector2D::ZeroVector,FVector2D(1.,1.),FVector2D(-12.,0.),0.f).ToSlateRenderTransform(),FVector2f(1.f,.1f));
    const LDUIPaint::FContext Lean(P.Elements,P.Layer,Leaning,P.Opacity);
    LDBroadcastPaint::Text(Lean,P.Layer+4,TEXT("★ ")+ShownPin.Name,NameFont,FVector2D(Size.X-6.,12.),LDBroadcast::Gold,FVector2D(1.,.5));
    // 钉为下局路标: the seal drops onto the strip's right end (Arrive), sweeps once and fades.
    const double Age=PinnedAt<0.?-1.:FPlatformTime::Seconds()-PinnedAt;
    const float Stamp=PinStampScale(Age);
    if(Stamp>0.f)
    {
        const float Fade=1.f-LDTween::Progress(Age-(StampStay-.4),.4,LDTween::ECurve::EaseOut);
        const FVector2D Center(Size.X-70.,Size.Y*.6);
        const FVector2D Half=FVector2D(58.,22.)*Stamp;
        const FBox2D Seal(Center-Half,Center+Half);
        const LDUIPaint::FContext Faded=P.WithOpacity(Fade);
        LDBroadcastPaint::Block(Faded,P.Layer+5,Seal,LDBroadcast::Gold.CopyWithNewOpacity(.92f));
        LDBroadcastPaint::Frame(Faded,P.Layer+6,Seal,LDBroadcast::Ink,2.f);
        LDBroadcastPaint::Text(Faded,P.Layer+7,TEXT("已钉路标"),LDBroadcastPaint::LabelFont(20.f*Stamp,true,1.f),Center,LDBroadcast::Ink,FVector2D(.5,.5));
        LDFx::Burst(Faded,P.Layer+5,Seal,LDBroadcast::Gold,Age-StampLand,1.3f);
        LDFx::Sheen(Faded,P.Layer+7,Seal,Age-StampLand,LDBroadcast::White.CopyWithNewOpacity(.6f));
    }
}