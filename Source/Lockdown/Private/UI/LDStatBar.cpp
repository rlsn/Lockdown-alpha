#include "UI/LDStatBar.h"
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
constexpr double StatCoalesceSeconds=.12;
// An applied allocation that never shows in the own view stops holding the next one back after this long.
constexpr double StatAwaitTimeout=5.;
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
int32 StatSum(const TArray<int32>& Counts){int32 Total=0;for(const int32 Count:Counts){Total+=Count;}return Total;}
int32 StatAbsSum(const TArray<int32>& Counts){int32 Total=0;for(const int32 Count:Counts){Total+=FMath::Abs(Count);}return Total;}
bool StatLive(ESlateVisibility Visibility){return Visibility!=ESlateVisibility::Collapsed&&Visibility!=ESlateVisibility::Hidden;}
}

int32 LDStatSteps::ModifierStep(bool bShift,int64 Limit)
{
    if(Limit<=0){return 0;}
    return bShift?int32(FMath::Min<int64>(Limit,ShiftBurst)):1;
}

TSharedRef<SWidget> ULDStatBar::RebuildWidget()
{
    // The HUD keeps the bar collapsed (the build page draws allocation): only a default-visible bar becomes hit-through.
    if(GetVisibility()==ESlateVisibility::Visible){SetVisibility(ESlateVisibility::SelfHitTestInvisible);}
    bLive|=StatLive(GetVisibility());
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
    Refresh();
    return Super::RebuildWidget();
}
void ULDStatBar::SetVisibility(ESlateVisibility InVisibility){Super::SetVisibility(InVisibility);if(StatLive(InVisibility)){Wake();}}
void ULDStatBar::Wake(){if(!bLive||(!Cells.IsEmpty()&&!Cells[0].Box)){bLive=true;Refresh();}}
void ULDStatBar::BuildCells()
{
    // Cells are built once from the catalog this process plays; a hot reload changes numbers only, never the ids. Their
    // widgets wait for a live bar (shown, or reached by a probe): the HUD keeps it collapsed and only queues points.
    if(LatestContent&&Cells.IsEmpty()){for(const FLDDemoStatDefinition* Stat:LatestContent->StatsInDesignOrder()){Cells.AddDefaulted_GetRef().StatId=FName(*Stat->Id);}}
    if(!bLive||!Row||Cells.IsEmpty()||Cells[0].Box){return;}
    const TArray<const FLDDemoStatDefinition*> StatOrder=LatestContent->StatsInDesignOrder();
    for(int32 Index=0;Index<Cells.Num()&&Index<StatOrder.Num();++Index)
    {
        FCell& Cell=Cells[Index];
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
bool ULDStatBar::Usable() const
{
    const auto* PC=GetOwningPlayer<ALDPlayerController>();
    if(PC&&(PC->OwnerState.Match!=LatestMatch||PC->OwnerState.Life!=LatestLife||PC->OwnerState.LifePhase!=LatestLifePhase)){return false;}
    return Latest.bValid&&LatestMatch!=0&&Latest.Generation==LatestMatch&&Latest.Life==LatestLife&&LatestContent
        &&!Cells.IsEmpty()&&Latest.StatPoints.Num()==Cells.Num();
}
int64 ULDStatBar::Available() const
{
    return FMath::Max<int64>(0,Latest.UnspentPoints-StatSum(Queued)-StatSum(InFlight));
}
int32 ULDStatBar::EffectivePoints(int32 Index) const
{
    if(!Cells.IsValidIndex(Index)){return 0;}
    const int32 Base=LDHUD::StatPointsOf(Latest,Cells[Index].StatId);
    const int32 Pending=(Queued.IsValidIndex(Index)?Queued[Index]:0)+(InFlight.IsValidIndex(Index)?InFlight[Index]:0);
    return FMath::Max(0,Base+Pending);
}
FLDProgressionView ULDStatBar::EffectiveView() const
{
    FLDProgressionView Out=Latest;
    Out.StatPoints.Reset();
    for(int32 Idx=0;Idx<Cells.Num();++Idx)
    {
        const int32 Eff=EffectivePoints(Idx);
        if(Eff>0){Out.StatPoints.Add({Cells[Idx].StatId,Eff});}
    }
    return Out;
}
int32 ULDStatBar::Waiting() const{return StatAbsSum(Queued)+StatAbsSum(InFlight);}
int32 ULDStatBar::StagedTotal() const{return StatSum(Draft);}
ULDCommandButton* ULDStatBar::PlusButton(int32 Index) const{const_cast<ULDStatBar*>(this)->Wake();return Cells.IsValidIndex(Index)?Cells[Index].Plus:nullptr;}

void ULDStatBar::Present(const FLDProgressionView* View,uint32 Match,uint32 Life,LDProgression::EMatchStage Stage,ELDLifePhase LifePhase,
    const FLDDemoContentDefinitions* Content,const TArray<FLDCombatAttributeRowView>& Attributes,bool bShown,
    const FLDDemoContentSnapshot* ContentSnapshot,const FLDCombatOwnerView* Combat)
{
    // Another match's answers never reach this one: its waiting points end with it.
    // The same inputs as the last sample, with no point waiting to change: the cells already show them.
    const bool bSame=bPresented&&Match==LatestMatch&&Life==LatestLife&&Stage==LatestStage&&LifePhase==LatestLifePhase&&Content==LatestContent
        &&ContentSnapshot==LatestSnapshot&&Combat==LatestCombat&&bShown==bShownNow&&bLatestView==(View!=nullptr)&&!Cells.IsEmpty()&&(!bLive||Cells[0].Box)
        &&(!View||LDHUD::SameProgression(Latest,*View))&&LDHUD::SameAttributes(LatestAttributes,Attributes);
    if(bSame&&PendingRequest==0&&AwaitRevision==0&&StatAbsSum(Queued)==0){return;}
    if(Match!=LatestMatch){PendingRequest=0;AwaitRevision=0;LastBatchSentAt=-1.;Queued.Reset();InFlight.Reset();}
    if(Match!=LatestMatch||Life!=LatestLife||LifePhase!=LatestLifePhase){Draft.Reset();Queued.Reset();}
    LatestMatch=Match;LatestLife=Life;
    if(!bSame)
    {
        Latest=View?*View:FLDProgressionView();
        LatestAttributes=Attributes;
    }
    bPresented=true;bLatestView=View!=nullptr;LatestStage=Stage;LatestLifePhase=LifePhase;
    LatestContent=Content;LatestSnapshot=ContentSnapshot;LatestCombat=Combat;
    BuildCells();
    Queued.SetNumZeroed(Cells.Num());InFlight.SetNumZeroed(Cells.Num());
    Gate=Usable()?LDHUD::BuildGate(Stage,LifePhase):LDHUD::FBuildGateView();
    if(!bShown||!Gate.bCanAllocate){Draft.Reset();}
    bShownNow=bShown;
    // The last applied allocation is in the view (or never arrived): its points stop counting as waiting.
    bool bJustAcknowledged=false;
    if(AwaitRevision!=0&&(Latest.BuildRevision>=AwaitRevision||UiNow()-AwaitSince>StatAwaitTimeout))
    {
        if(Latest.BuildRevision<AwaitRevision){UE_LOG(LogLDUI,Warning,TEXT("LD_HUD_STAT_VIEW_LATE The own view did not carry the applied allocation within %.0f s."),StatAwaitTimeout);}
        else{bJustAcknowledged=true;}
        AwaitRevision=0;for(int32& Count:InFlight){Count=0;}
    }
    Flush(bJustAcknowledged);
    Refresh();
}
void ULDStatBar::Refresh()
{
    BuildCells();
    if(!bLive||!Row){return;}
    const bool bStats=Usable();
    StatShown(Syncing,!bStats,ESlateVisibility::HitTestInvisible);
    StatShown(Row,bStats,ESlateVisibility::SelfHitTestInvisible);
    if(!bStats){return;}
    const TArray<const FLDDemoStatDefinition*> StatOrder=LatestContent->StatsInDesignOrder();
    const bool bCanSpend=Available()>0;
    for(int32 Index=0;Index<Cells.Num()&&Index<StatOrder.Num();++Index)
    {
        FCell& Cell=Cells[Index];
        const LDHUD::FStatRowView View=LDHUD::StatRow(*StatOrder[Index],LDHUD::StatPointsOf(Latest,Cell.StatId),LatestContent);
        if(Cell.AppliedIcon!=View.IconId)
        {
            Cell.AppliedIcon=View.IconId;
            StatShown(Cell.Glyph,!LDUIIcons::Apply(Cell.Picture,View.IconId,4.f),ESlateVisibility::HitTestInvisible);
        }
        StatText(Cell.Glyph,View.Glyph);
        const int32 Pending=Queued[Index]+InFlight[Index];
        const int32 Optimistic=FMath::Max(0,View.Points+Pending);
        StatText(Cell.Points,FString::FromInt(Optimistic));
        Cell.Points->SetColorAndOpacity(Pending!=0?LDHUDStyle::TextAccent:MilestonePoints(Index,Optimistic)>=LatestContent->Parameters.Milestone.Tier1Points?LDHUDStyle::UIAction:LDHUDStyle::TextPrimary);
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
    Flush();
    int32 Next=INDEX_NONE;
    if(bShownNow&&FSlateApplication::IsInitialized())
    {
        Next=CellAt(FSlateApplication::Get().GetCursorPos());
        if(Next==INDEX_NONE&&Cells.IsValidIndex(PinnedHover)){Next=PinnedHover;}
    }
    if(Next!=HoveredIndex){HoveredIndex=Next;Refresh();}
}
const UWidget* ULDStatBar::Hovered(LDHUD::FActionDetailView& Out) const
{
    if(!bShownNow||!Usable()||!Cells.IsValidIndex(HoveredIndex)){return nullptr;}
    const TArray<const FLDDemoStatDefinition*> StatOrder=LatestContent->StatsInDesignOrder();
    if(!StatOrder.IsValidIndex(HoveredIndex)){return nullptr;}
    const FCell& Cell=Cells[HoveredIndex];
    const int32 CurrentPts=EffectivePoints(HoveredIndex);
    const LDHUD::FStatRowView View=LDHUD::StatRow(*StatOrder[HoveredIndex],CurrentPts,LatestContent);
    const int32 AddStep=ResolveAllocateStep(HoveredIndex,CurrentPts,Available());
    const int32 RefundStep=FMath::Max(1,ResolveRefundStep(HoveredIndex));
    const FLDProgressionView EffectiveProg=EffectiveView();
    const LDHUD::FStatHoverPreview Preview=LDHUD::StatHoverPreview(*StatOrder[HoveredIndex],CurrentPts,AddStep,RefundStep,
        Gate.bCanRespec,LatestAttributes,*LatestContent,LatestSnapshot,&EffectiveProg,LatestCombat);
    Out.Name=View.Name;
    // "力道 3 → 4" only: the gains are listed line by line below.
    FString DeltaHead=Preview.DeltaSummary;
    Preview.DeltaSummary.Split(TEXT("（"),&DeltaHead,nullptr);
    Out.Summary=DeltaHead+TEXT(" · ")+LDTerms::UnspentPoints(FMath::Max<int64>(0,Available()));
    TArray<FString> Lines=Preview.AttributeLines;
    if(!Preview.MilestoneProgress.IsEmpty()){Lines.Add(Preview.MilestoneProgress);}
    if(!Preview.MilestoneRule.IsEmpty()){Lines.Add(Preview.MilestoneRule);}
    if(!Preview.UnlockNotice.IsEmpty()&&Available()>0){Lines.Add(Preview.UnlockNotice);}
    Lines.Add(TEXT("Shift+点击：±5 属性点 · Ctrl+点击：补到下一档"));
    if(Preview.bMilestoneLossWarning&&!Preview.RefundWarning.IsEmpty()){Lines.Add(Preview.RefundWarning);}
    Out.Body=FString::Join(Lines,TEXT("\n"));
    if(Available()>0&&!Gate.bCanAllocate){Out.Body+=TEXT("\n\n现在不能加点：")+Gate.AllocateBlocked;}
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

int32 ULDStatBar::MilestonePoints(int32 Index,int32 Allocated) const
{
    if(!Cells.IsValidIndex(Index)||!LatestContent){return Allocated;}
    ELDMilestoneStat Stat=ELDMilestoneStat::Count;
    if(!LDMilestones::StatOf(Cells[Index].StatId.ToString(),Stat)){return Allocated;}
    int32 Cards=0;
    for(const FLDCardInstanceView& Card:Latest.Cards)
    {
        LDMilestones::FStatPoints One;
        if(Card.IsInstalled()&&LDMilestones::AddCard(One,*LatestContent,Card.DefinitionId)){Cards+=One.Of(Stat);}
    }
    return Allocated+Cards;
}

int32 ULDStatBar::ResolveAllocateStep(int32 Index,int32 Points,int64 Free) const
{
    if(!Cells.IsValidIndex(Index)||!LatestContent){return 1;}
    if(Free<=0){return 1;}
    const FModifierKeysState Mods=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetModifierKeys():FModifierKeysState();
    if(Mods.IsControlDown())
    {
        // Up to the stat's next milestone tier (installed cards' points count).
        const FLDDemoMilestoneParameters& M=LatestContent->Parameters.Milestone;
        const int32 Total=MilestonePoints(Index,Points);
        const int64 Next=LDMilestones::Threshold(M,FMath::Min(LDMilestones::TierFor(M,Total)+1,LDMilestones::TopTier));
        const int64 Needed=Next>Total?Next-Total:1;
        return int32(FMath::Min<int64>(Free,Needed));
    }
    if(Mods.IsShiftDown())
    {
        return LDStatSteps::ModifierStep(true,Free);
    }
    return 1;
}

int32 ULDStatBar::ResolveRefundStep(int32 Index) const
{
    if(!Cells.IsValidIndex(Index)){return 1;}
    const int32 Current=EffectivePoints(Index);
    if(Current<=0){return 1;}
    const FModifierKeysState Mods=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetModifierKeys():FModifierKeysState();
    return LDStatSteps::ModifierStep(Mods.IsShiftDown(),Current);
}

void ULDStatBar::TellNoResult(const FString& Why) const
{
    if(!Notify){return;}
    Notify(PendingPrefix()+Why);
    LDWidgets::PlayCue(this,ELDAudioCue::UIReject);
}

void ULDStatBar::TellRefusal(const FString& Text) const
{
    if(NotifyRefusal){NotifyRefusal(Text);}else if(Notify){Notify(Text);}
    LDWidgets::PlayCue(this,ELDAudioCue::UIReject);
}
bool ULDStatBar::CanAllocate(int32 Index) const
{
    return Usable()&&Cells.IsValidIndex(Index)&&Gate.bCanAllocate&&Available()>0
        &&EffectivePoints(Index)<MAX_uint8;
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
    const auto Refuse=[this](const FString& Why){TellRefusal(FString(TEXT("加点："))+Why);return false;};
    if(!Usable()){return Refuse(TEXT("属性数据同步中。"));}
    if(!Cells.IsValidIndex(Index)){return false;}
    if(!Gate.bCanAllocate){return Refuse(Gate.AllocateBlocked);}
    const int64 Free=Available()-(bStage?StagedTotal():0);
    if(Free<=0){return Refuse(TEXT("没有属性点了。"));}
    const int32 Points=EffectivePoints(Index)+(bStage?StagedPoints(Index):0);
    const int32 Room=MAX_uint8-Points;
    if(Room<=0){return Refuse(TEXT("这一项加不下了。"));}
    const int32 Step=FMath::Clamp(RequestedCount>0?RequestedCount:ResolveAllocateStep(Index,Points,Free),1,int32(FMath::Min<int64>(Free,Room)));
    if(bStage)
    {
        Draft.SetNumZeroed(Cells.Num());
        Draft[Index]+=Step;
        return true;
    }
    Queued[Index]+=Step;
    Flush();
    Refresh();
    return true;
}
bool ULDStatBar::UndoStagedAllocation(int32 Index,int32 RequestedCount)
{
    const int32 Staged=StagedPoints(Index);
    if(!Usable()||Staged<=0){return false;}
    const FModifierKeysState Mods=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetModifierKeys():FModifierKeysState();
    Draft[Index]-=RequestedCount>0?FMath::Min(RequestedCount,Staged):LDStatSteps::ModifierStep(Mods.IsShiftDown(),Staged);
    return true;
}
void ULDStatBar::FinishAllocationDraft(bool bCommit)
{
    const TArray<int32> Points=MoveTemp(Draft);
    const int32 Total=StatSum(Points);
    if(!bCommit||Total==0||!Usable()||!Gate.bCanAllocate){return;}
    bool bFits=Total<=Available();
    for(int32 Index=0;bFits&&Index<Points.Num();++Index)
    {
        bFits=Points[Index]==0||EffectivePoints(Index)+Points[Index]<=MAX_uint8;
    }
    if(!bFits)
    {
        TellRefusal(TEXT("加点：没有提交：属性点已变化。"));
        return;
    }
    for(int32 Index=0;Index<Points.Num();++Index){Queued[Index]+=Points[Index];}
    FlushNow();
    Refresh();
}
bool ULDStatBar::Refund(int32 Index,int32 RequestedCount)
{
    const auto Refuse=[this](const FString& Why){TellRefusal(FString(TEXT("退点："))+Why);return false;};
    if(!Usable()){return Refuse(TEXT("属性数据同步中。"));}
    if(!Cells.IsValidIndex(Index)){return false;}
    if(!Gate.bCanRespec){return Refuse(Gate.RespecBlocked);}
    const int32 Current=EffectivePoints(Index);
    if(Current<=0){return Refuse(LDHUD::GrowthReasonText(ELDGrowthReason::NothingToRespec));}
    const int32 Step=FMath::Clamp(RequestedCount>0?RequestedCount:ResolveRefundStep(Index),1,Current);
    Queued[Index]-=Step;
    Flush();
    Refresh();
    return true;
}
int32 ULDStatBar::CellAt(const FVector2D& Position) const
{return Cells.IndexOfByPredicate([&Position](const FCell& Cell){return Cell.Box&&Cell.Box->IsVisible()&&Cell.Box->GetCachedGeometry().IsUnderLocation(Position);});}
FReply ULDStatBar::NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event)
{
    const int32 Under=Event.GetEffectingButton()==EKeys::RightMouseButton&&bShownNow?CellAt(Event.GetScreenSpacePosition()):INDEX_NONE;
    if(Under!=INDEX_NONE){Refund(Under);return FReply::Handled();}
    return Super::NativeOnMouseButtonDown(Geometry,Event);
}
FReply ULDStatBar::NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event)
{
    // The wheel over a stat icon: up adds points, down takes points back (rest only); elsewhere the bar lets it pass.
    const int32 Under=bShownNow?CellAt(Event.GetScreenSpacePosition()):INDEX_NONE;
    if(Under==INDEX_NONE||Event.GetWheelDelta()==0.f){return Super::NativeOnMouseWheel(Geometry,Event);}
    if(Event.GetWheelDelta()>0.f){Allocate(Under);}else{Refund(Under);}
    return FReply::Handled();
}
void ULDStatBar::FlushNow()
{
    Flush(true);
}
void ULDStatBar::Flush(bool bIgnoreWindow)
{
    // Leading-edge + 120ms trailing coalescing: first click sends immediately; rapid bursts within 120ms or while a request
    // is in flight coalesce locally with optimistic UI and send as one authoritative batch.
    if(PendingRequest||AwaitRevision!=0||StatAbsSum(Queued)==0||!Usable()){return;}
    if(PeekRequestId&&PeekRequestId()==0){return;}
    const double Now=UiNow();
    if(!bIgnoreWindow&&Now>0.&&LastBatchSentAt>=0.&&Now-LastBatchSentAt<StatCoalesceSeconds){return;}
    bool bHasPositive=false,bHasNegative=false;
    for(const int32 Delta:Queued){if(Delta>0){bHasPositive=true;}else if(Delta<0){bHasNegative=true;}}
    const TArray<const FLDDemoStatDefinition*> StatOrder=LatestContent->StatsInDesignOrder();
    // Dispatch refunds BEFORE allocations so pending refunds raise UnspentPoints and BuildRevision before any allocation
    // funded by those refunded points goes out; cap each refund batch at MAX_uint8 (255) and retain any owned remainder.
    if(bHasNegative)
    {
        if(!Gate.bCanRespec){TellRefusal(FString(TEXT("退点："))+Gate.RespecBlocked);DropWaiting();return;}
        FLDBuildCommand Command;Command.Kind=ELDBuildCommandKind::Respec;
        for(int32 Index=0;Index<Cells.Num();++Index)
        {
            if(!StatOrder.IsValidIndex(Index)||Latest.StatPoints[Index].StatId!=FName(*StatOrder[Index]->Id))
            {
                TellRefusal(TEXT("退点：没有提交：属性数据与内容目录不一致。"));
                DropWaiting();return;
            }
            const int32 MaxOwned=LDHUD::StatPointsOf(Latest,Cells[Index].StatId);
            Queued[Index]=FMath::Max(Queued[Index],-MaxOwned);
            const int32 RefundCount=FMath::Clamp(-Queued[Index],0,FMath::Min(MaxOwned,int32(MAX_uint8)));
            Command.PointCounts.Add(uint8(RefundCount));
        }
        bool bAny=false;
        for(const uint8 C:Command.PointCounts){bAny|=C>0;}
        if(!bAny)
        {
            for(int32& Delta:Queued){if(Delta<0){Delta=0;}}
            if(!bHasPositive){return;}
        }
        else
        {
            for(int32 Index=0;Index<Cells.Num();++Index)
            {
                const int32 RefundCount=int32(Command.PointCounts[Index]);
                if(RefundCount>0)
                {
                    InFlight[Index]-=RefundCount;
                    Queued[Index]+=RefundCount;
                }
            }
            LastBatchSentAt=Now;
            Send(Command);
            return;
        }
    }
    if(bHasPositive)
    {
        if(!Gate.bCanAllocate){TellRefusal(FString(TEXT("加点："))+Gate.AllocateBlocked);DropWaiting();return;}
        FLDBuildCommand Command;Command.Kind=ELDBuildCommandKind::AllocatePoints;
        for(int32 Index=0;Index<Cells.Num();++Index)
        {
            if(!StatOrder.IsValidIndex(Index)||Latest.StatPoints[Index].StatId!=FName(*StatOrder[Index]->Id))
            {
                TellRefusal(TEXT("加点：没有提交：属性数据与内容目录不一致。"));
                DropWaiting();return;
            }
            const int32 SendCount=FMath::Clamp(Queued[Index],0,int32(MAX_uint8));
            Command.PointCounts.Add(uint8(SendCount));
        }
        for(int32 Index=0;Index<Cells.Num();++Index)
        {
            if(Queued[Index]>0){const int32 SentCount=FMath::Min(Queued[Index],int32(MAX_uint8));InFlight[Index]+=SentCount;Queued[Index]-=SentCount;}
        }
        LastBatchSentAt=Now;
        Send(Command);
        return;
    }
}
void ULDStatBar::DropWaiting()
{
    for(int32& Count:Queued){Count=0;}
    for(int32& Count:InFlight){Count=0;}
    AwaitRevision=0;
}
bool ULDStatBar::Send(FLDBuildCommand Command)
{
    if(!SubmitBuild)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_STAT_SUBMIT_UNAVAILABLE The growth build entry is not connected to the stat bar."));
        DropWaiting();
        TellRefusal(TEXT("没有提交：成长入口不可用。"));
        return false;
    }
    Command.ExpectedBuildRevision=Latest.BuildRevision;Command.CatalogDigest=Latest.CatalogDigest;
    PendingKind=Command.Kind;
    // A Listen Host answers inside the submit call, so the pending entry is keyed to the id it will receive first.
    const uint64 Expected=PeekRequestId?PeekRequestId():0;
    const uint32 Before=Answers;PendingRequest=Expected;
    ELDGrowthReason Reason=ELDGrowthReason::None;
    const uint64 Request=SubmitBuild(Command,Reason);
    if(!Request)
    {
        if(PendingRequest==Expected){PendingRequest=0;}
        DropWaiting();
        const FString Why=LDHUD::GrowthReasonText(Reason);
        TellRefusal(PendingPrefix()+TEXT("没有提交：")+(Why.IsEmpty()?FString(TEXT("原因未知")):Why));
        return false;
    }
    if(Answers==Before){PendingRequest=Request;}
    return true;
}
void ULDStatBar::ShowFinal(const FLDBuildReceipt& Receipt)
{
    const uint64 Request=PendingRequest;
    PendingRequest=0;
    if(Receipt.Header.Outcome==ELDReceiptOutcome::Applied)
    {
        // Applied points count as waiting until the own view carries them; then the queued ones follow.
        AwaitRevision=Receipt.Header.Revisions.bHasBuild?Receipt.Header.Revisions.BuildRevision:Latest.BuildRevision+1;
        AwaitSince=UiNow();
        if(AllocationApplied&&LDHUD::AppliedStatFeedback(Receipt,LatestMatch,LatestLife,Request,Cells.Num()))
        {AllocationApplied(Receipt);}
        // A single-stat refund names what came back (a respec's own line, FB-04).
        if(Receipt.Kind==ELDBuildCommandKind::Respec&&Receipt.PointsRefunded>0){LDWidgets::PlayCue(this,LDHUD::BuildAppliedCue(Receipt.Kind));}
        if(Receipt.Kind==ELDBuildCommandKind::Respec&&Receipt.PointsRefunded>0&&Notify)
        {Notify(LDTerms::StatRefunded(Receipt.PointsRefunded,Receipt.UnspentPointsAfter));}
        // An allocation names each stat it raised and what is left, like the refund's line.
        if(Receipt.Kind==ELDBuildCommandKind::AllocatePoints&&Notify&&LatestContent)
        {
            const TArray<const FLDDemoStatDefinition*> Design=LatestContent->StatsInDesignOrder();
            TArray<FString> Gains;
            for(int32 Index=0;Index<Receipt.PointsSpent.Num()&&Index<Design.Num();++Index)
            {
                if(Receipt.PointsSpent[Index]==0||!Design[Index]){continue;}
                const FString StatTitle=LDHUD::StatRow(*Design[Index],0,LatestContent).Name;
                Gains.Add(FString::Printf(TEXT("%s +%d"),StatTitle.IsEmpty()?*Design[Index]->Id:*StatTitle,int32(Receipt.PointsSpent[Index])));
            }
            if(!Gains.IsEmpty())
            {Notify(FString::Printf(TEXT("加点了 · %s，手上 %lld 属性点"),*FString::Join(Gains,TEXT("、")),Receipt.UnspentPointsAfter));}
        }
        return;
    }
    DropWaiting();
    TellRefusal((Receipt.Kind==ELDBuildCommandKind::Respec?FString(TEXT("退点：")):FString(TEXT("加点：")))+LDHUD::BuildReceiptText(Receipt,LatestContent));
}
// The pending entry clears exactly when the controller releases its in-flight request (like the storage's).
void ULDStatBar::HandleSubmit(const FLDSubmitResult& Result)
{
    if(Result.Family!=ELDGrowthFamily::Build||!PendingRequest||Result.RequestId!=PendingRequest||Result.Generation!=LatestMatch){return;}
    ++Answers;
    switch(Result.Status)
    {
    case ELDAdmissionStatus::AcceptedPending: return;
    case ELDAdmissionStatus::AdmissionRejected:
        if(Result.bSequenceReserved){return;}
        PendingRequest=0;DropWaiting();
        TellRefusal(PendingPrefix()+TEXT("没有受理：")+LDHUD::GrowthReasonText(LDGrowthWire::Reason(Result.Reason)));
        return;
    case ELDAdmissionStatus::Final:
        if(Result.bHasBuildReceipt){ShowFinal(Result.BuildReceipt);return;}
        PendingRequest=0;DropWaiting();
        TellNoResult(TEXT("请求已结束。"));
        return;
    default:
        TellNoResult(TEXT("无法识别服务器的答复。"));
        return;
    }
}
void ULDStatBar::HandleReceipt(const FLDBuildReceiptQueryResult& Result)
{
    if(Result.Query.Family!=ELDGrowthFamily::Build||!PendingRequest||Result.Query.RequestId!=PendingRequest||Result.Query.Generation!=LatestMatch){return;}
    ++Answers;
    switch(Result.Lookup)
    {
    case ELDReceiptLookup::Pending: return;
    case ELDReceiptLookup::Final:
        if(Result.bHasReceipt){ShowFinal(Result.Receipt);return;}
        PendingRequest=0;DropWaiting();
        TellNoResult(TEXT("回执缺少结果。"));
        return;
    case ELDReceiptLookup::ReceiptExpired:
        PendingRequest=0;DropWaiting();
        TellNoResult(TEXT("回执已过期。"));
        return;
    case ELDReceiptLookup::NotFound:
        TellNoResult(TEXT("服务器没有找到这次请求。"));
        return;
    default:
        TellNoResult(TEXT("回执查询无效。"));
        return;
    }
}
