#include "UI/LDStatBar.h"
#include "Combat/LDMilestones.h"
#include "Core/LDLog.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDTerms.h"
#include "UI/LDUIIcons.h"
#include "UI/LDUIInks.h"
#include "UI/LDWidgets.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Framework/LDPlayerController.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Framework/Application/SlateApplication.h"
#include "Engine/World.h"

namespace
{
// Slate units at the 1080p reference, inside the band (which draws at its own scale).
constexpr float StatIconSize=44.f;
constexpr float StatGap=8.f;
constexpr float StatPlusHeight=24.f;
const FLinearColor StatFill(.02f,.03f,.05f,.9f);
const FLinearColor StatEdge(1,1,1,.18f);
const FLinearColor StatPlusFill=LDInk::PromptGold;
const FLinearColor StatPlusHover=LDInk::PromptGoldHot;
const FLinearColor StatPlusPress=LDInk::PromptGoldDown;
const FLinearColor StatPlusIdle(.16f,.17f,.19f);
const FLinearColor StatPlusInk=LDInk::PromptGoldWords;

FSlateRoundedBoxBrush StatRound(float Radius,const FLinearColor& Edge,float Width)
{FSlateRoundedBoxBrush Brush(FLinearColor::White,Radius,Edge,Width);Brush.OutlineSettings.bUseBrushTransparency=true;return Brush;}
void StatText(UTextBlock* Text,const FString& Value)
{if(Text&&!Text->GetText().ToString().Equals(Value,ESearchCase::CaseSensitive)){Text->SetText(FText::FromString(Value));}}
void StatShown(UWidget* Widget,bool bShown,ESlateVisibility Shown,ESlateVisibility Hidden=ESlateVisibility::Collapsed)
{
    if(!Widget){return;}
    const ESlateVisibility Next=bShown?Shown:Hidden;
    if(Widget->GetVisibility()!=Next){Widget->SetVisibility(Next);}
}
void StatBold(UTextBlock* Text,int32 Outline)
{
    auto Font=Text->GetFont();Font.TypefaceFontName=FName(TEXT("Bold"));
    if(Outline>0){Font.OutlineSettings.OutlineSize=Outline;Font.OutlineSettings.OutlineColor=LDHUDStyle::Rim;}
    Text->SetFont(Font);
}
bool StatBarShows(ESlateVisibility Visibility){return Visibility!=ESlateVisibility::Collapsed&&Visibility!=ESlateVisibility::Hidden;}
FModifierKeysState StatBarModifiers()
{return FSlateApplication::IsInitialized()?FSlateApplication::Get().GetModifierKeys():FModifierKeysState();}
}

ULDStatBar::ULDStatBar(const FObjectInitializer& ObjectInitializer):Super(ObjectInitializer)
{
    FLDStatAllocationQueue::FHooks& Hooks=Queue.Hooks;
    Hooks.Now=[this](){return UiNow();};
    Hooks.OwnerCurrent=[this](uint32 Match,uint32 Life,ELDLifePhase LifePhase)
    {
        const auto* PC=GetOwningPlayer<ALDPlayerController>();
        return !PC||(PC->OwnerState.Match==Match&&PC->OwnerState.Life==Life&&PC->OwnerState.LifePhase==LifePhase);
    };
    Hooks.Modifiers=[](bool& bShift,bool& bCtrl){const FModifierKeysState Mods=StatBarModifiers();bShift=Mods.IsShiftDown();bCtrl=Mods.IsControlDown();};
    Hooks.CanSubmit=[this](){return bool(SubmitBuild);};
    Hooks.Submit=[this](const FLDBuildCommand& Command,ELDGrowthReason& Reason){return SubmitBuild(Command,Reason);};
    Hooks.PeekRequestId=[this](uint64& Out){if(!PeekRequestId){return false;}Out=PeekRequestId();return true;};
    Hooks.Refuse=[this](const FString& Text){TellRefusal(Text);};
    Hooks.NoResult=[this](const FString& Why){TellNoResult(Why);};
    Hooks.Notify=[this](const FString& Text){if(Notify){Notify(Text);}};
    Hooks.AppliedCue=[this](ELDBuildCommandKind Kind){LDWidgets::PlayCue(this,LDHUD::BuildAppliedCue(Kind));};
    Hooks.AllocationApplied=[this](const FLDBuildReceipt& Receipt){if(AllocationApplied){AllocationApplied(Receipt);}};
}
void ULDStatBar::SetVisibility(ESlateVisibility InVisibility)
{
    Super::SetVisibility(InVisibility);
    if(StatBarShows(InVisibility)){Wake();}
}
void ULDStatBar::Wake()
{
    if(bLive){return;}
    bLive=true;
    BuildCells();
    Refresh();
}

TSharedRef<SWidget> ULDStatBar::RebuildWidget()
{
    // The HUD keeps the bar collapsed (the build page draws allocation): only a default-visible bar becomes hit-through.
    if(GetVisibility()==ESlateVisibility::Visible){SetVisibility(ESlateVisibility::SelfHitTestInvisible);}
    if(StatBarShows(GetVisibility())){bLive=true;}
    if(!Row)
    {
        auto* Root=WidgetTree->ConstructWidget<UVerticalBox>();Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);WidgetTree->RootWidget=Root;
        Row=WidgetTree->ConstructWidget<UHorizontalBox>();Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        Root->AddChildToVerticalBox(Row);
        // Until the catalog and the own view arrive the block says so instead of showing empty stats.
        Syncing=LDWidgets::Text(WidgetTree,TEXT("属性同步中"),LDHUDStyle::TypeSmall);Syncing->SetAutoWrapText(false);Syncing->SetColorAndOpacity(LDHUDStyle::TextSecondary);
        Syncing->SetVisibility(ESlateVisibility::Collapsed);
        Root->AddChildToVerticalBox(Syncing)->SetPadding(FMargin(0,StatPlusHeight,0,0));
    }
    return Super::RebuildWidget();
}
void ULDStatBar::BuildCells()
{
    // Cells are built once from the catalog this process plays; a hot reload changes numbers only, never the ids.
    const FLDDemoContentDefinitions* Content=Queue.PresentedContent();
    if(!bLive||!Content||!Row||!Cells.IsEmpty()){return;}
    const TArray<const FLDDemoStatDefinition*> StatOrder=Content->StatsInDesignOrder();
    for(int32 Index=0;Index<StatOrder.Num()&&Index<Queue.StatCount();++Index)
    {
        FCell& Cell=Cells.AddDefaulted_GetRef();
        Cell.StatId=Queue.StatId(Index);
        // The "+" sits right above the icon in a reserved strip, so moving the pointer up to it never leaves the cell.
        Cell.Plus=LDWidgets::Button(WidgetTree,TEXT("+"),[this,Index](){Allocate(Index);},true,FName(*(TEXT("HUDStatPlus_")+StatOrder[Index]->Id)));
        // Held, it keeps adding a point at a time until the points run out.
        Cell.Plus->EnableRepeat([this,Index](){return CanAllocate(Index)&&Allocate(Index);});
        {
            FButtonStyle Style=Cell.Plus->GetStyle();
            Style.Normal=StatRound(5.f,LDHUDStyle::Rim,1.f);Style.Normal.TintColor=FSlateColor(StatPlusFill);
            Style.Hovered=StatRound(5.f,LDHUDStyle::Rim,1.f);Style.Hovered.TintColor=FSlateColor(StatPlusHover);
            Style.Pressed=StatRound(5.f,LDHUDStyle::Rim,1.f);Style.Pressed.TintColor=FSlateColor(StatPlusPress);
            Style.Disabled=StatRound(5.f,LDHUDStyle::Rim,1.f);Style.Disabled.TintColor=FSlateColor(StatPlusIdle);
            Style.NormalPadding=FMargin(0);Style.PressedPadding=FMargin(0);
            Cell.Plus->SetStyle(Style);
        }
        if(UTextBlock* Caption=Cast<UTextBlock>(Cell.Plus->GetContent()))
        {
            Caption->SetColorAndOpacity(StatPlusInk);StatBold(Caption,0);Caption->SetJustification(ETextJustify::Center);
            auto Font=Caption->GetFont();Font.Size=LDHUDStyle::TypeLead;Caption->SetFont(Font);
            if(UButtonSlot* CaptionSlot=Cast<UButtonSlot>(Caption->Slot)){CaptionSlot->SetPadding(FMargin(0));CaptionSlot->SetHorizontalAlignment(HAlign_Center);CaptionSlot->SetVerticalAlignment(VAlign_Center);}
        }
        Cell.Plus->SetVisibility(ESlateVisibility::Hidden);Built.Add(Cell.Plus);
        auto* PlusBox=WidgetTree->ConstructWidget<USizeBox>();PlusBox->SetWidthOverride(StatIconSize);PlusBox->SetHeightOverride(StatPlusHeight-2.f);
        PlusBox->SetContent(Cell.Plus);Built.Add(PlusBox);
        // The icon (the name's first character without its texture) and the allocated points on the corner.
        Cell.Picture=WidgetTree->ConstructWidget<UImage>();Cell.Picture->SetVisibility(ESlateVisibility::Collapsed);Built.Add(Cell.Picture);
        Cell.Glyph=LDWidgets::Text(WidgetTree,TEXT(""),LDHUDStyle::TypeLead);Cell.Glyph->SetAutoWrapText(false);Cell.Glyph->SetJustification(ETextJustify::Center);StatBold(Cell.Glyph,1);Built.Add(Cell.Glyph);
        Cell.Points=LDWidgets::Text(WidgetTree,TEXT(""),LDHUDStyle::TypeCaption);Cell.Points->SetAutoWrapText(false);StatBold(Cell.Points,2);Built.Add(Cell.Points);
        auto* Face=WidgetTree->ConstructWidget<UOverlay>();Built.Add(Face);
        auto* PictureSlot=Face->AddChildToOverlay(Cell.Picture);PictureSlot->SetHorizontalAlignment(HAlign_Fill);PictureSlot->SetVerticalAlignment(VAlign_Fill);
        auto* GlyphSlot=Face->AddChildToOverlay(Cell.Glyph);GlyphSlot->SetHorizontalAlignment(HAlign_Center);GlyphSlot->SetVerticalAlignment(VAlign_Center);
        auto* PointsSlot=Face->AddChildToOverlay(Cell.Points);PointsSlot->SetHorizontalAlignment(HAlign_Right);PointsSlot->SetVerticalAlignment(VAlign_Bottom);
        PointsSlot->SetPadding(FMargin(0,0,3,0));
        Cell.Face=WidgetTree->ConstructWidget<UBorder>();Cell.Face->SetBrush(StatRound(5.f,StatEdge,1.f));Cell.Face->SetBrushColor(StatFill);
        Cell.Face->SetPadding(FMargin(2));Cell.Face->SetContent(Face);Cell.Face->SetVisibility(ESlateVisibility::Visible);Built.Add(Cell.Face);
        auto* IconBox=WidgetTree->ConstructWidget<USizeBox>();IconBox->SetWidthOverride(StatIconSize);IconBox->SetHeightOverride(StatIconSize);
        IconBox->SetContent(Cell.Face);Built.Add(IconBox);
        auto* Column=WidgetTree->ConstructWidget<UVerticalBox>();Column->SetVisibility(ESlateVisibility::SelfHitTestInvisible);Built.Add(Column);
        Column->AddChildToVerticalBox(PlusBox)->SetPadding(FMargin(0,0,0,2));
        Column->AddChildToVerticalBox(IconBox);
        Cell.Box=Column;
        Row->AddChildToHorizontalBox(Column)->SetPadding(FMargin(Index?StatGap:0.f,0,0,0));
    }
}
double ULDStatBar::UiNow() const{const UWorld* World=GetWorld();return World?World->GetRealTimeSeconds():0.;}
ULDCommandButton* ULDStatBar::PlusButton(int32 Index) const
{
    const_cast<ULDStatBar*>(this)->Wake();
    return Cells.IsValidIndex(Index)?Cells[Index].Plus:nullptr;
}
const UWidget* ULDStatBar::CellBox(int32 Index) const
{
    const_cast<ULDStatBar*>(this)->Wake();
    return Cells.IsValidIndex(Index)?Cells[Index].Box:nullptr;
}

void ULDStatBar::Present(const FLDProgressionView* View,uint32 Match,uint32 Life,LDProgression::EMatchStage Stage,ELDLifePhase LifePhase,
    const FLDDemoContentDefinitions* Content,const TArray<FLDCombatAttributeRowView>& Attributes,bool bShown,
    const FLDDemoContentSnapshot* ContentSnapshot,const FLDCombatOwnerView* Combat)
{
    // The same inputs as the last sample, with no point waiting to change: the cells (or, while the bar was never shown,
    // its stats) already show them.
    const bool bSame=bPresented&&Match==Queue.PresentedMatch()&&Life==Queue.PresentedLife()&&Stage==Queue.PresentedStage()
        &&LifePhase==Queue.PresentedPhase()&&Content==Queue.PresentedContent()
        &&ContentSnapshot==LatestSnapshot&&Combat==LatestCombat&&bShown==bShownNow&&bLatestView==(View!=nullptr)
        &&(bLive?!Cells.IsEmpty():Queue.StatCount()>0)
        &&(!View||LDHUD::SameProgression(Queue.PresentedView(),*View))&&LDHUD::SameAttributes(LatestAttributes,Attributes);
    if(bSame&&Queue.IsIdle()){return;}
    if(!bSame){LatestAttributes=Attributes;}
    bPresented=true;bLatestView=View!=nullptr;
    LatestSnapshot=ContentSnapshot;LatestCombat=Combat;
    Queue.Accept(View,bSame,Match,Life,Stage,LifePhase,Content,bShown);
    BuildCells();
    bShownNow=bShown;
    Queue.Settle();
    Refresh();
}
void ULDStatBar::Refresh()
{
    if(!bLive){return;}
    const bool bStats=Queue.Usable()&&!Cells.IsEmpty();
    StatShown(Syncing,!bStats,ESlateVisibility::HitTestInvisible);
    StatShown(Row,bStats,ESlateVisibility::SelfHitTestInvisible);
    if(!bStats){return;}
    const FLDDemoContentDefinitions* LatestContent=Queue.PresentedContent();
    const LDHUD::FBuildGateView& Gate=Queue.GetGate();
    const TArray<const FLDDemoStatDefinition*> StatOrder=LatestContent->StatsInDesignOrder();
    const bool bCanSpend=Queue.Available()>0;
    for(int32 Index=0;Index<Cells.Num()&&Index<StatOrder.Num();++Index)
    {
        FCell& Cell=Cells[Index];
        const LDHUD::FStatRowView View=LDHUD::StatRow(*StatOrder[Index],LDHUD::StatPointsOf(Queue.PresentedView(),Cell.StatId),LatestContent);
        if(Cell.AppliedIcon!=View.IconId)
        {
            Cell.AppliedIcon=View.IconId;
            StatShown(Cell.Glyph,!LDUIIcons::Apply(Cell.Picture,View.IconId,4.f),ESlateVisibility::HitTestInvisible);
        }
        StatText(Cell.Glyph,View.Glyph);
        const int32 Pending=Queue.PendingAt(Index);
        const int32 Optimistic=FMath::Max(0,View.Points+Pending);
        StatText(Cell.Points,FString::FromInt(Optimistic));
        Cell.Points->SetColorAndOpacity(Pending!=0?LDHUDStyle::TextAccent:Queue.MilestonePoints(Index,Optimistic)>=LatestContent->Parameters.Milestone.Tier1Points?LDHUDStyle::UIAction:LDHUDStyle::TextPrimary);
        // The "+" stays accessible on the permanently visible 5-stat row (#331).
        const bool bPlus=bShownNow&&bCanSpend&&Index==HoveredIndex;
        StatShown(Cell.Plus,bPlus,ESlateVisibility::Visible,ESlateVisibility::Hidden);
        if(Cell.Plus->GetIsEnabled()!=Gate.bCanAllocate){Cell.Plus->SetIsEnabled(Gate.bCanAllocate);}
        const bool bHover=Index==HoveredIndex;
        if(Cell.AppliedHover!=int32(bHover))
        {
            Cell.AppliedHover=int32(bHover);
            Cell.Face->SetBrush(StatRound(5.f,bHover?LDHUDStyle::TextAccent:StatEdge,bHover?2.f:1.f));Cell.Face->SetBrushColor(StatFill);
        }
    }
}
void ULDStatBar::NativeTick(const FGeometry& Geometry,float DeltaSeconds)
{
    Super::NativeTick(Geometry,DeltaSeconds);
    Wake();
    Queue.Flush();
    int32 Next=INDEX_NONE;
    if(bShownNow&&FSlateApplication::IsInitialized())
    {
        const FVector2D Pointer=FSlateApplication::Get().GetCursorPos();
        for(int32 Index=0;Index<Cells.Num();++Index)
        {if(Cells[Index].Box&&Cells[Index].Box->IsVisible()&&Cells[Index].Box->GetCachedGeometry().IsUnderLocation(Pointer)){Next=Index;break;}}
        if(Next==INDEX_NONE&&Cells.IsValidIndex(PinnedHover)){Next=PinnedHover;}
    }
    if(Next!=HoveredIndex){HoveredIndex=Next;Refresh();}
}
const UWidget* ULDStatBar::Hovered(LDHUD::FActionDetailView& Out) const
{
    if(!bShownNow||!Queue.Usable()||!Cells.IsValidIndex(HoveredIndex)){return nullptr;}
    const FLDDemoContentDefinitions* LatestContent=Queue.PresentedContent();
    const LDHUD::FBuildGateView& Gate=Queue.GetGate();
    const TArray<const FLDDemoStatDefinition*> StatOrder=LatestContent->StatsInDesignOrder();
    if(!StatOrder.IsValidIndex(HoveredIndex)){return nullptr;}
    const FCell& Cell=Cells[HoveredIndex];
    const int32 CurrentPts=EffectivePoints(HoveredIndex);
    const LDHUD::FStatRowView View=LDHUD::StatRow(*StatOrder[HoveredIndex],CurrentPts,LatestContent);
    const int32 AddStep=Queue.ResolveAllocateStep(HoveredIndex,CurrentPts,Queue.Available());
    const int32 RefundPoints=FMath::Max(1,Queue.ResolveRefundStep(HoveredIndex));
    const FLDProgressionView EffectiveProg=EffectiveView();
    const LDHUD::FStatHoverPreview Preview=LDHUD::StatHoverPreview(*StatOrder[HoveredIndex],CurrentPts,AddStep,RefundPoints,
        Gate.bCanRespec,LatestAttributes,*LatestContent,LatestSnapshot,&EffectiveProg,LatestCombat);
    Out.Name=View.Name;
    // "力道 3 → 4" only: the gains are listed line by line below.
    FString DeltaHead=Preview.DeltaSummary;
    Preview.DeltaSummary.Split(TEXT("（"),&DeltaHead,nullptr);
    Out.Summary=DeltaHead+TEXT(" · ")+LDTerms::UnspentPoints(FMath::Max<int64>(0,Queue.Available()));
    TArray<FString> Lines=Preview.AttributeLines;
    if(!Preview.MilestoneProgress.IsEmpty()){Lines.Add(Preview.MilestoneProgress);}
    if(!Preview.MilestoneRule.IsEmpty()){Lines.Add(Preview.MilestoneRule);}
    if(!Preview.UnlockNotice.IsEmpty()&&Queue.Available()>0){Lines.Add(Preview.UnlockNotice);}
    Lines.Add(TEXT("Shift+点击：±5 属性点 · Ctrl+点击：补到下一档"));
    if(Preview.bMilestoneLossWarning&&!Preview.RefundWarning.IsEmpty()){Lines.Add(Preview.RefundWarning);}
    Out.Body=FString::Join(Lines,TEXT("\n"));
    if(Queue.Available()>0&&!Gate.bCanAllocate){Out.Body+=TEXT("\n\n现在不能加点：")+Gate.AllocateBlocked;}
    return Cell.Box;
}

UWidget* ULDStatBar::MilestoneCell(int32 MilestoneIndex) const
{
    for(const FCell& Cell:Cells)
    {
        ELDMilestoneStat Stat=ELDMilestoneStat::Count;
        if(LDMilestones::StatOf(Cell.StatId.ToString(),Stat)&&int32(Stat)==MilestoneIndex){return Cell.Box;}
    }
    return nullptr;
}

void ULDStatBar::TellNoResult(const FString& Why) const
{
    if(!Notify){return;}
    Notify(Queue.PendingPrefix()+Why);
    LDWidgets::PlayCue(this,ELDAudioCue::UIReject);
}

void ULDStatBar::TellRefusal(const FString& Text) const
{
    if(NotifyRefusal){NotifyRefusal(Text);}else if(Notify){Notify(Text);}
    LDWidgets::PlayCue(this,ELDAudioCue::UIReject);
}
bool ULDStatBar::CanAllocate(int32 Index) const
{
    return Queue.CanAllocate(Index);
}
bool ULDStatBar::Allocate(int32 Index,int32 RequestedCount)
{
    return AddAllocation(Index,RequestedCount,false);
}
bool ULDStatBar::StageAllocation(int32 Index,int32 RequestedCount)
{
    return AddAllocation(Index,RequestedCount,true);
}
bool ULDStatBar::AddAllocation(int32 Index,int32 RequestedCount,bool bStage)
{
    if(!Queue.AddAllocation(Index,RequestedCount,bStage)){return false;}
    if(!bStage){Refresh();}
    return true;
}
bool ULDStatBar::UndoStagedAllocation(int32 Index,int32 RequestedCount)
{
    return Queue.UndoStagedAllocation(Index,RequestedCount);
}
void ULDStatBar::FinishAllocationDraft(bool bCommit)
{
    if(Queue.FinishAllocationDraft(bCommit)){Refresh();}
}
bool ULDStatBar::Refund(int32 Index,int32 RequestedCount)
{
    if(!Queue.Refund(Index,RequestedCount)){return false;}
    Refresh();
    return true;
}
FReply ULDStatBar::NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event)
{
    if(Event.GetEffectingButton()==EKeys::RightMouseButton&&bShownNow)
    {
        for(int32 Index=0;Index<Cells.Num();++Index)
        {
            if(Cells[Index].Box&&Cells[Index].Box->IsVisible()&&Cells[Index].Box->GetCachedGeometry().IsUnderLocation(Event.GetScreenSpacePosition()))
            {
                Refund(Index);
                return FReply::Handled();
            }
        }
    }
    return Super::NativeOnMouseButtonDown(Geometry,Event);
}
FReply ULDStatBar::NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event)
{
    // The wheel over a stat icon: up adds points, down takes points back (rest only); elsewhere the bar lets it pass.
    int32 Under=INDEX_NONE;
    if(bShownNow)
    {
        for(int32 Index=0;Index<Cells.Num();++Index)
        {
            if(Cells[Index].Box&&Cells[Index].Box->IsVisible()&&Cells[Index].Box->GetCachedGeometry().IsUnderLocation(Event.GetScreenSpacePosition()))
            {Under=Index;break;}
        }
    }
    if(Under==INDEX_NONE||Event.GetWheelDelta()==0.f){return Super::NativeOnMouseWheel(Geometry,Event);}
    if(Event.GetWheelDelta()>0.f){Allocate(Under);}else{Refund(Under);}
    return FReply::Handled();
}
void ULDStatBar::FlushNow()
{
    Queue.Flush(true);
}
void ULDStatBar::HandleSubmit(const FLDSubmitResult& Result)
{
    Queue.HandleSubmit(Result);
}
void ULDStatBar::HandleReceipt(const FLDBuildReceiptQueryResult& Result)
{
    Queue.HandleReceipt(Result);
}
