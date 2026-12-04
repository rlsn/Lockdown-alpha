#include "UI/LDDevTestPanel.h"
#include "Framework/LDPacingTypes.h"
#include "Development/LDBreakoutPresets.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Framework/LDGameState.h"
#include "Development/LDProgressionRules.h"
#include "UI/LDHUD.h"
#include "Engine/World.h"
#include "UI/LDHUDModel.h"
#include "UI/LDTerms.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDGrowthProtocol.h"
#include "Character/LDHitFeel.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Misc/ConfigCacheIni.h"
#include "Algo/Count.h"
#include "Styling/CoreStyle.h"
#include "Brushes/SlateColorBrush.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDUIFonts.h"

namespace
{
const TCHAR* const DevPanelSyncing=TEXT("同步中");
const TCHAR* const DevPanelConfigSection=TEXT("/Script/Lockdown.LDDevTestPanel");
const TCHAR* const DevPanelConfigFavorites=TEXT("Favorites");
const FLinearColor DevPanelBright(.9f,.94f,.96f),DevPanelSecondary(.74f,.81f,.85f),DevPanelDim(.55f,.63f,.68f),
    DevPanelHeading(.62f,.65f,.69f),DevPanelWarning(1.f,.70f,.45f),DevPanelApplied(.64f,.82f,.29f),DevPanelCard(.045f,.075f,.105f,1);
// The live switch chips, in the order RebuildWidget adds them.
enum EDevPanelChip : int32 { ChipPeace, ChipInvulnerable, ChipNoCooldown, ChipCountdown, ChipDummy };
void DevPanelSetText(UTextBlock* Label,const FString& Value)
{
    if(Label&&!Label->GetText().ToString().Equals(Value,ESearchCase::CaseSensitive)){Label->SetText(FText::FromString(Value));}
}
void DevPanelShow(UWidget* Target,bool bShow,ESlateVisibility Shown)
{
    const ESlateVisibility Wanted=bShow?Shown:ESlateVisibility::Collapsed;
    if(Target&&Target->GetVisibility()!=Wanted){Target->SetVisibility(Wanted);}
}
void DevPanelLook(ULDCommandButton* Target,LDUIPaint::EButton Look)
{
    if(Target&&Target->Look!=Look){LDWidgets::SetLook(Target,Look);}
}
const TCHAR* DevPanelUnit(const LDDevTest::FStatField& Field)
{
    if(Field.Decimals==0){return TEXT("厘米");}
    if(Field.Stat==uint8(ELDDemoBonusStat::CritChanceBonusRatio)){return TEXT("百分点");}
    if(Field.Stat==uint8(ELDDemoBonusStat::AttackSpeedBonusRatio)||Field.Stat==uint8(ELDDemoBonusStat::MoveSpeedBonusRatio)){return TEXT("% 基础值");}
    return TEXT("点");
}
}

FString LDDevPanel::StatusLine(const FLDProgressionView* Progression)
{
    return Progression&&Progression->bValid?FString::Printf(TEXT("等级 %d · %s %lld · %s"),
        int32(Progression->Level),LDTerms::Experience,Progression->CumulativeXP,*LDTerms::UnspentPoints(Progression->UnspentPoints))
        :FString(TEXT("等级 同步中"));
}

FString LDDevPanel::StatLabel(const LDDevTest::FStatField& Field)
{
    FLDCombatAttributeRowView Probe;Probe.Attribute=Field.Attribute;
    return FString::Printf(TEXT("%s（%s）"),*LDHUD::AttributeRow(Probe).Name,DevPanelUnit(Field));
}

FString LDDevPanel::AttributeLine(const FLDCombatOwnerView* Combat,uint8 Attribute)
{
    const FLDCombatAttributeRowView* Row=Combat?Combat->Attributes.FindByPredicate([Attribute](const FLDCombatAttributeRowView& R){return R.Attribute==Attribute;}):nullptr;
    if(!Row){return DevPanelSyncing;}
    const LDHUD::FAttributeRowView Shown=LDHUD::AttributeRow(*Row);
    return Shown.Breakdown.IsEmpty()?TEXT("当前 ")+Shown.Final:FString::Printf(TEXT("当前 %s（%s）"),*Shown.Final,*Shown.Breakdown);
}

FString LDDevPanel::ResultLine(const FLDDevTestResult& Result)
{
    const ELDDevTestOp Op=Result.bHasReceipt?Result.Receipt.Op:ELDDevTestOp::None;
    if(Result.Status==ELDAdmissionStatus::AdmissionRejected)
    {
        return FString::Printf(TEXT("请求被拒绝（%s）%s"),LDGrowthWire::ReasonName(LDGrowthWire::Reason(Result.Reason)),
            Result.Detail.IsEmpty()?TEXT(""):*(TEXT("：")+Result.Detail));
    }
    if(Result.Status!=ELDAdmissionStatus::Final||!Result.bHasReceipt){return FString::Printf(TEXT("已受理，等待提交（请求 %llu）"),Result.RequestId);}
    if(Result.Receipt.Header.Outcome==ELDReceiptOutcome::Applied){return FString::Printf(TEXT("%s 已生效"),LDDevTest::OpLabel(Op));}
    return FString::Printf(TEXT("%s 被拒绝（%s）%s"),LDDevTest::OpLabel(Op),
        LDGrowthWire::ReasonName(LDGrowthWire::Reason(Result.Receipt.Header.Reason)),
        Result.Receipt.Detail.IsEmpty()?TEXT(""):*(TEXT("：")+Result.Receipt.Detail));
}

bool LDDevPanel::Shows(EScope Scope,bool bHostOnly,bool bTestField,bool bHost)
{
    if(bHostOnly&&!bHost){return false;}
    switch(Scope)
    {
    case EScope::Practice:
    case EScope::Local: return true;
    case EScope::Developer: return !bTestField;
    case EScope::Field: return bTestField;
    }
    return false;
}

bool LDDevPanel::Matches(const FString& InQuery,const FString& Text)
{
    TArray<FString> Terms;
    InQuery.ParseIntoArrayWS(Terms);
    if(Terms.IsEmpty()){return false;}
    for(const FString& Term:Terms)
    {
        if(!Text.Contains(Term,ESearchCase::IgnoreCase)){return false;}
    }
    return true;
}

bool LDDevPanel::LevelXPNeeded(TConstArrayView<int64> Thresholds,int64 CumulativeXP,int32 Level,int64& OutXP)
{
    OutXP=0;
    if(Level<1||Level>Thresholds.Num()){return false;}
    OutXP=Thresholds[Level-1]-CumulativeXP;
    return OutXP>0;
}

LDDevPanel::FSavedBuild LDDevPanel::CaptureBuild(const FLDProgressionView& View,int64 EarnedPoints)
{
    FSavedBuild Build;
    Build.XP=View.CumulativeXP;
    int64 Allocated=0;
    for(const FLDStatPointsView& Stat:View.StatPoints){Allocated+=FMath::Max(0,Stat.Points);}
    Build.ExtraPoints=View.UnspentPoints+Allocated-EarnedPoints;
    auto SlotOf=[&View](FName Active)
    {
        const FLDActiveSlotView* On=View.Actives.FindByPredicate([Active](const FLDActiveSlotView& A){return A.DefinitionId==Active;});
        return On&&On->Slot<=2?int32(On->Slot):INDEX_NONE;
    };
    for(const FLDActiveSlotView& Active:View.Actives)
    {
        if(Active.DefinitionId.IsNone()||Active.Slot>2){continue;}
        FSavedBuild::FSkill Skill;Skill.Slot=Active.Slot;Skill.Id=Active.DefinitionId;Skill.bNonAttack=Active.bNonAttack;
        Build.Skills.Add(Skill);
    }
    for(const FLDCardInstanceView& Card:View.Cards)
    {
        int32 Place=INDEX_NONE;
        switch(Card.Target.Kind)
        {
        case ELDCardTargetKind::Skill: Place=SlotOf(Card.Target.Active); break;
        case ELDCardTargetKind::Dash: Place=3; break;
        case ELDCardTargetKind::Body: Place=4; break;
        default: break;
        }
        if(Place==INDEX_NONE){Build.Library.Add(Card.DefinitionId);continue;}
        FSavedBuild::FCard Installed;Installed.Id=Card.DefinitionId;Installed.Place=uint8(Place);Installed.Element=uint8(Card.Target.Element);
        // A dash or body card that picks a skill keeps its pick.
        if(Place>=3&&!Card.Target.Active.IsNone()){Installed.Pick=uint8(SlotOf(Card.Target.Active)+1);}
        Build.Installed.Add(Installed);
    }
    for(const FLDStatPointsView& Stat:View.StatPoints)
    {
        if(Stat.Points>0){Build.Stats.Emplace(Stat.StatId,Stat.Points);}
    }
    return Build;
}

FString LDDevPanel::EncodeBuild(const FSavedBuild& Build)
{
    TArray<FString> Skills,Installed,Library,Stats;
    for(const auto& Skill:Build.Skills){Skills.Add(FString::Printf(TEXT("%d:%s:%d"),int32(Skill.Slot),*Skill.Id.ToString(),Skill.bNonAttack?1:0));}
    for(const auto& Card:Build.Installed){Installed.Add(FString::Printf(TEXT("%s:%d:%d:%d"),*Card.Id.ToString(),int32(Card.Place),int32(Card.Element),int32(Card.Pick)));}
    for(const FName& Card:Build.Library){Library.Add(Card.ToString());}
    for(const auto& Stat:Build.Stats){Stats.Add(FString::Printf(TEXT("%s:%d"),*Stat.Key.ToString(),Stat.Value));}
    return FString::Printf(TEXT("xp=%lld;a=%lld;s=%s;c=%s;l=%s;p=%s"),Build.XP,Build.ExtraPoints,*FString::Join(Skills,TEXT(",")),
        *FString::Join(Installed,TEXT(",")),*FString::Join(Library,TEXT(",")),*FString::Join(Stats,TEXT(",")));
}

bool LDDevPanel::DecodeBuild(const FString& Text,FSavedBuild& Out)
{
    Out=FSavedBuild();
    auto Id=[](const FString& Part,FName& Name)
    {
        if(Part.IsEmpty()||Part.Contains(TEXT(" "))){return false;}
        Name=FName(*Part);
        return true;
    };
    auto Int=[](const FString& Part,int64 Min,int64 Max,int64& Value)
    {
        return !Part.IsEmpty()&&Part.IsNumeric()&&LexTryParseString(Value,*Part)&&Value>=Min&&Value<=Max;
    };
    TArray<FString> Fields;
    Text.ParseIntoArray(Fields,TEXT(";"),false);
    static const TCHAR* const Keys[]={TEXT("xp="),TEXT("a="),TEXT("s="),TEXT("c="),TEXT("l="),TEXT("p=")};
    if(Fields.Num()!=UE_ARRAY_COUNT(Keys)){return false;}
    for(int32 Index=0;Index<UE_ARRAY_COUNT(Keys);++Index)
    {
        if(!Fields[Index].StartsWith(Keys[Index],ESearchCase::CaseSensitive)){return false;}
        Fields[Index].RightChopInline(FCString::Strlen(Keys[Index]));
    }
    if(!Int(Fields[0],0,MAX_int64,Out.XP)||!Int(Fields[1],MIN_int64+1,MAX_int64,Out.ExtraPoints)){return false;}
    TArray<FString> Items,Parts;
    Fields[2].ParseIntoArray(Items,TEXT(","));
    for(const FString& Item:Items)
    {
        int64 Slot=0,Mode=0;FSavedBuild::FSkill Skill;
        if(Item.ParseIntoArray(Parts,TEXT(":"),false)!=3||!Int(Parts[0],0,2,Slot)||!Id(Parts[1],Skill.Id)||!Int(Parts[2],0,1,Mode)){return false;}
        Skill.Slot=uint8(Slot);Skill.bNonAttack=Mode==1;
        Out.Skills.Add(Skill);
    }
    Fields[3].ParseIntoArray(Items,TEXT(","));
    for(const FString& Item:Items)
    {
        int64 Place=0,Element=0,Pick=0;FSavedBuild::FCard Card;
        if(Item.ParseIntoArray(Parts,TEXT(":"),false)!=4||!Id(Parts[0],Card.Id)||!Int(Parts[1],0,4,Place)
            ||!Int(Parts[2],0,int64(ELDDemoElement::Rot),Element)||!Int(Parts[3],0,3,Pick)){return false;}
        Card.Place=uint8(Place);Card.Element=uint8(Element);Card.Pick=uint8(Pick);
        Out.Installed.Add(Card);
    }
    Fields[4].ParseIntoArray(Items,TEXT(","));
    for(const FString& Item:Items)
    {
        FName Name;
        if(!Id(Item,Name)){return false;}
        Out.Library.Add(Name);
    }
    Fields[5].ParseIntoArray(Items,TEXT(","));
    for(const FString& Item:Items)
    {
        int64 Points=0;FName Name;
        if(Item.ParseIntoArray(Parts,TEXT(":"),false)!=2||!Id(Parts[0],Name)||!Int(Parts[1],1,MAX_int32,Points)){return false;}
        Out.Stats.Emplace(Name,int32(Points));
    }
    return true;
}

TSharedRef<SWidget> ULDDevTestPanel::RebuildWidget()
{
    if(!MainPanel)
    {
        auto MakeText=[this](const FString& Value,int32 FontSize,const FLinearColor& TextColor,bool bWrap)
        {
            UTextBlock* Label=LDWidgets::Text(WidgetTree,Value,FontSize);Label->SetColorAndOpacity(TextColor);Label->SetAutoWrapText(bWrap);return Label;
        };
        auto MakeBox=[this](const FString& Hint,FName Name,float Width)
        {
            auto* Box=WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(),Name);
            Box->SetHintText(FText::FromString(Hint));
            FEditableTextBoxStyle Style=Box->GetWidgetStyle();Style.TextStyle.SetFont(LDUIFonts::Font(LDUIFonts::ERole::Body,15));Style.Padding=FMargin(8,5);
            Box->SetWidgetStyle(Style);Box->SetForegroundColor(FLinearColor(.04f,.07f,.07f));Box->SetClearKeyboardFocusOnCommit(false);
            auto* Sized=WidgetTree->ConstructWidget<USizeBox>();Sized->SetWidthOverride(Width);Sized->SetContent(Box);
            return TPair<UEditableTextBox*,UWidget*>(Box,Sized);
        };
        auto MakePicker=[this](FName Name)
        {
            auto* Picker=WidgetTree->ConstructWidget<ULDDevTestPicker>(ULDDevTestPicker::StaticClass(),Name);
            const FSlateColorBrush Base(LDBroadcast::Grey),Hover(LDBroadcast::White),Selected(LDBroadcast::Orange);
            FComboBoxStyle Combo=Picker->GetWidgetStyle();
            Combo.ComboButtonStyle.ButtonStyle.SetNormal(Base).SetHovered(Hover).SetPressed(Selected);
            Combo.ComboButtonStyle.MenuBorderBrush=Base;
            Picker->SetWidgetStyle(Combo);
            FTableRowStyle RowStyle=Picker->GetItemStyle();
            RowStyle.SetEvenRowBackgroundBrush(Base).SetOddRowBackgroundBrush(Base);
            RowStyle.SetEvenRowBackgroundHoveredBrush(Hover).SetOddRowBackgroundHoveredBrush(Hover);
            RowStyle.SetActiveBrush(Selected).SetInactiveBrush(Selected);
            RowStyle.SetActiveHoveredBrush(Selected).SetInactiveHoveredBrush(Selected);
            RowStyle.SetTextColor(LDBroadcast::Ink).SetSelectedTextColor(LDBroadcast::Ink);
            Picker->SetItemStyle(RowStyle);
            return Picker;
        };

        auto* Root=WidgetTree->ConstructWidget<UVerticalBox>();

        // Header: the test tag, which room this is, close.
        {
            auto* Top=WidgetTree->ConstructWidget<UHorizontalBox>();Root->AddChildToVerticalBox(Top);
            auto* Tag=WidgetTree->ConstructWidget<UBorder>();Tag->SetBrushColor(LDBroadcast::Orange);Tag->SetPadding(FMargin(12,1));
            Tag->SetContent(MakeText(TEXT("测试"),LDHUDStyle::TypeHeading,LDBroadcast::Ink,false));
            Top->AddChildToHorizontalBox(Tag)->SetVerticalAlignment(VAlign_Center);
            RoomText=MakeText(TEXT("开发房间"),LDHUDStyle::TypeText,DevPanelBright,false);
            UHorizontalBoxSlot* RoomSlot=Top->AddChildToHorizontalBox(RoomText);
            RoomSlot->SetPadding(FMargin(10,0,0,0));RoomSlot->SetVerticalAlignment(VAlign_Center);RoomSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            ULDCommandButton* Close=LDWidgets::Button(WidgetTree,TEXT("Ctrl+回车 关闭"),[this](){ClosePanel();},false,TEXT("DevTestClose"));
            LDWidgets::SetLook(Close,LDUIPaint::EButton::Ghost);
            Top->AddChildToHorizontalBox(Close)->SetVerticalAlignment(VAlign_Center);
        }
        StatusText=MakeText(DevPanelSyncing,LDHUDStyle::TypeBody,DevPanelSecondary,true);
        Root->AddChildToVerticalBox(StatusText)->SetPadding(FMargin(0,6,0,0));

        // Search across every tab, the catalog's cards included.
        {
            SearchBox=WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(),TEXT("DevTestSearch"));
            SearchBox->SetHintText(FText::FromString(TEXT("搜索命令、卡、技能或 ld.Dev 名")));
            FEditableTextBoxStyle Style=SearchBox->GetWidgetStyle();Style.TextStyle.SetFont(LDUIFonts::Font(LDUIFonts::ERole::Body,16));Style.Padding=FMargin(10,7);
            SearchBox->SetWidgetStyle(Style);SearchBox->SetForegroundColor(FLinearColor(.04f,.07f,.07f));SearchBox->SetClearKeyboardFocusOnCommit(false);
            SearchBox->OnTextChanged.AddDynamic(this,&ULDDevTestPanel::HandleSearch);
            Root->AddChildToVerticalBox(SearchBox)->SetPadding(FMargin(0,8,0,0));
        }

        // The live switches: each shows the state the authority committed and flips it on click.
        ChipBox=WidgetTree->ConstructWidget<UWrapBox>();ChipBox->SetInnerSlotPadding(FVector2D(6,6));
        Root->AddChildToVerticalBox(ChipBox)->SetPadding(FMargin(0,8,0,0));
        auto AddChip=[this](FName Name,const TCHAR* Caption,LDDevPanel::EScope InScope,bool bInHost,TFunction<void()> Toggle)
        {
            const FString Remembered=FString::Printf(TEXT("切换%s"),Caption);
            ULDCommandButton* Chip=LDWidgets::Button(WidgetTree,Caption,[this,Toggle,Remembered]()
            {
                Remember(Remembered,Toggle);Toggle();
            },false,Name);
            ChipBox->AddChildToWrapBox(Chip);
            FChip Entry;Entry.Button=Chip;Entry.Scope=InScope;Entry.bHostOnly=bInHost;Chips.Add(Entry);
        };
        auto OwnPC=[this](){return Cast<ALDPlayerController>(GetOwningPlayer());};
        AddChip(TEXT("DevTestPeace"),TEXT("和平"),LDDevPanel::EScope::Developer,false,[this,OwnPC]()
        {if(const auto* PC=OwnPC()){Send(ELDDevTestOp::SetPeaceful,PC->bDevPeaceful?0:1);}});
        AddChip(TEXT("DevTestInvulnerable"),TEXT("生命不减"),LDDevPanel::EScope::Developer,false,[this,OwnPC]()
        {if(const auto* PC=OwnPC()){Send(ELDDevTestOp::SetInvulnerable,PC->bDevInvulnerable?0:1);}});
        AddChip(TEXT("DevTestNoCooldown"),TEXT("无限技能"),LDDevPanel::EScope::Practice,false,[this,OwnPC]()
        {if(const auto* PC=OwnPC()){Send(ELDDevTestOp::SetNoCooldown,PC->CombatView.bUnlimitedSkills?0:1);}});
        AddChip(TEXT("DevTestCountdown"),TEXT("倒计时"),LDDevPanel::EScope::Developer,true,[this]()
        {
            const auto* State=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
            if(State){Send(ELDDevTestOp::SetCountdownPaused,State->PublicMatch.Timeline.bCountdownPaused?0:1);}
        });
        AddChip(TEXT("VFXTestToggleDummyHealth"),TEXT("假人无限生命"),LDDevPanel::EScope::Field,true,[this]()
        {
            const auto* State=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
            if(State){Send(ELDDevTestOp::SetDummyInfiniteHealth,State->DemoLobby.bVFXDummyInfiniteHealth?0:1);}
        });

        // Favourites: Ctrl+click any action button to pin it here.
        {
            auto* FavLine=WidgetTree->ConstructWidget<UHorizontalBox>();
            FavLine->AddChildToHorizontalBox(MakeText(TEXT("收藏"),LDHUDStyle::TypeCaption,DevPanelHeading,false))->SetVerticalAlignment(VAlign_Center);
            FavoriteBox=WidgetTree->ConstructWidget<UWrapBox>();FavoriteBox->SetInnerSlotPadding(FVector2D(6,6));
            UHorizontalBoxSlot* FavSlot=FavLine->AddChildToHorizontalBox(FavoriteBox);FavSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));FavSlot->SetPadding(FMargin(10,0,0,0));
            Root->AddChildToVerticalBox(FavLine)->SetPadding(FMargin(0,8,0,0));
        }

        // Body: the tab rail and the scrolling rows.
        auto* BodyLine=WidgetTree->ConstructWidget<UHorizontalBox>();
        UVerticalBoxSlot* BodySlot=Root->AddChildToVerticalBox(BodyLine);BodySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));BodySlot->SetPadding(FMargin(0,10,0,0));
        auto* Rail=WidgetTree->ConstructWidget<UVerticalBox>();
        BodyLine->AddChildToHorizontalBox(Rail)->SetPadding(FMargin(0,0,10,0));
        static const TCHAR* const TabNames[]={TEXT("自己"),TEXT("构筑"),TEXT("世界"),TEXT("整局"),TEXT("本机"),TEXT("手感")};
        static_assert(UE_ARRAY_COUNT(TabNames)==int32(ETab::Count));
        TabButtons.Reset();
        for(int32 Index=0;Index<int32(ETab::Count);++Index)
        {
            ULDCommandButton* TabButton=LDWidgets::Button(WidgetTree,TabNames[Index],[this,Index](){SelectTab(ETab(Index));},false,FName(*FString::Printf(TEXT("DevTestTab_%d"),Index)));
            Rail->AddChildToVerticalBox(TabButton)->SetPadding(FMargin(0,0,0,4));
            TabButtons.Add(TabButton);
        }
        auto* Contents=WidgetTree->ConstructWidget<UVerticalBox>();
        EmptySearch=MakeText(TEXT("没有匹配的命令"),LDHUDStyle::TypeBody,DevPanelDim,false);
        Contents->AddChildToVerticalBox(EmptySearch);EmptySearch->SetVisibility(ESlateVisibility::Collapsed);
        CardResults=WidgetTree->ConstructWidget<UVerticalBox>();Contents->AddChildToVerticalBox(CardResults);
        RowList=WidgetTree->ConstructWidget<UVerticalBox>();Contents->AddChildToVerticalBox(RowList);
        auto* Scroll=WidgetTree->ConstructWidget<UScrollBox>();Scroll->SetClipping(EWidgetClipping::ClipToBounds);Scroll->AddChild(Contents);
        BodyLine->AddChildToHorizontalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

        // Row registration: every row belongs to the tab and scope of the heading above it.
        ETab CurTab=ETab::Self;
        LDDevPanel::EScope CurScope=LDDevPanel::EScope::Practice;
        bool bCurHost=false;
        auto Heading=[&](ETab InTab,LDDevPanel::EScope InScope,bool bInHost,const FString& Title)
        {
            CurTab=InTab;CurScope=InScope;bCurHost=bInHost;
            UTextBlock* Head=MakeText(Title,LDHUDStyle::TypeText,DevPanelHeading,true);
            RowList->AddChildToVerticalBox(Head)->SetPadding(FMargin(0,10,0,4));
            FRow Entry;Entry.Widget=Head;Entry.Tab=CurTab;Entry.Scope=CurScope;Entry.bHostOnly=bCurHost;Entry.bHeading=true;Entry.Search=Title;Rows.Add(Entry);
        };
        auto AddRow=[&](UWidget* Content,const FString& SearchText)
        {
            RowList->AddChildToVerticalBox(Content)->SetPadding(FMargin(0,0,0,5));
            FRow Entry;Entry.Widget=Content;Entry.Tab=CurTab;Entry.Scope=CurScope;Entry.bHostOnly=bCurHost;Entry.Search=SearchText;Rows.Add(Entry);
        };
        auto Row=[&](const FString& SearchText)
        {
            auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();AddRow(Line,SearchText);return Line;
        };
        auto AddButton=[&](UHorizontalBox* Line,const FString& Caption,TFunction<void()> Callback,FName Name)
        {
            auto* Made=LDWidgets::Button(WidgetTree,Caption,MoveTemp(Callback),false,Name);
            Line->AddChildToHorizontalBox(Made)->SetPadding(FMargin(0,0,6,0));
            return Made;
        };
        // A named action: runs through RunAction (repeat, favourites); the widget name is its stable id.
        auto Action=[&](UHorizontalBox* Line,FName Id,const FString& Caption,TFunction<void()> Callback)
        {
            FAction Entry;Entry.Label=Caption;Entry.Run=MoveTemp(Callback);Entry.Scope=CurScope;Entry.bHostOnly=bCurHost;Entry.Available=Rows.Last().Available;
            Actions.Add(Id,MoveTemp(Entry));
            return AddButton(Line,Caption,[this,Id](){RunAction(Id);},Id);
        };
        auto Spacer=[&](UHorizontalBox* Line)
        {
            Line->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USizeBox>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        };
        // The last added row shows only while When holds (re-read on every present).
        auto Gate=[&](TFunction<bool()> When){Rows.Last().Available=MoveTemp(When);};
        auto IsAlive=[this](){return ShownView.bValid&&ShownView.LifePhase==ELDLifePhase::Alive;};
        auto Stage=[this]()->const FLDTimelineView*
        {
            const auto* State=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
            return State?&State->PublicMatch.Timeline:nullptr;
        };

        // ---- 自己
        Heading(ETab::Self,LDDevPanel::EScope::Developer,false,TEXT("资源与重复试验"));
        {
            UHorizontalBox* Line=Row(FString(TEXT("给经验 加经验 xp ld.Dev.XP "))+LDTerms::Experience);
            const auto XP=MakeBox(LDTerms::Experience,TEXT("DevTestXPAmount"),110);XPBox=XP.Key;
            Line->AddChildToHorizontalBox(XP.Value)->SetPadding(FMargin(0,0,6,0));
            Action(Line,TEXT("DevTestXP"),LDDevTest::OpLabel(ELDDevTestOp::GrantExperience),[this](){SendAmount(ELDDevTestOp::GrantExperience,XPBox->GetText().ToString());});
        }
        {
            UHorizontalBox* Line=Row(FString(TEXT("设气势 momentum "))+LDTerms::Momentum);
            const auto Momentum=MakeBox(LDTerms::Momentum,TEXT("DevTestMomentumAmount"),110);MomentumBox=Momentum.Key;
            Line->AddChildToHorizontalBox(Momentum.Value)->SetPadding(FMargin(0,0,6,0));
            Action(Line,TEXT("DevTestMomentum"),LDDevTest::OpLabel(ELDDevTestOp::SetMomentum),[this]()
            {
                // Zero is a valid momentum, so this box takes any whole number from 0, not only a positive one.
                int64 Points=0;
                if(LDDevTest::ParseScaled(MomentumBox->GetText().ToString(),0,Points)){Send(ELDDevTestOp::SetMomentum,Points);}
                else{ShowFeedback(FString::Printf(TEXT("%s：请输入不小于 0 的整数"),LDDevTest::OpLabel(ELDDevTestOp::SetMomentum)),DevPanelWarning);}
            });
        }
        {
            UHorizontalBox* Line=Row(TEXT("回满 重置冷却 重置到开局 refill cooldown reset ld.Dev.Refill ld.Dev.ResetCooldowns ld.Dev.Reset"));
            Action(Line,TEXT("DevTestRefill"),LDDevTest::OpLabel(ELDDevTestOp::RefillResources),[this](){Send(ELDDevTestOp::RefillResources);});
            Action(Line,TEXT("DevTestCooldowns"),TEXT("重置冷却"),[this](){Send(ELDDevTestOp::ResetCooldowns);});
            Action(Line,TEXT("DevTestReset"),TEXT("重置到开局"),[this](){Send(ELDDevTestOp::ResetToMatchStart);});
        }
        Heading(ETab::Self,LDDevPanel::EScope::Developer,false,TEXT("生死与状态"));
        {
            UHorizontalBox* Line=Row(TEXT("立即阵亡 自杀 死亡 kill die"));Gate(IsAlive);
            Action(Line,TEXT("DevTestKillSelf"),LDDevTest::OpLabel(ELDDevTestOp::KillSelf),[this](){Send(ELDDevTestOp::KillSelf);});
        }
        {
            UHorizontalBox* Line=Row(TEXT("立即复活 复活 revive respawn"));
            // A field death waiting for its timer; a stage change retires bodies as Dead without one.
            Gate([this,Stage]()
            {
                const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
                const FLDTimelineView* T=Stage();
                return PC&&PC->OwnerState.LifePhase==ELDLifePhase::Dead&&PC->OwnerState.RespawnAtMs>0
                    &&T&&(T->Stage==ELDMatchStage::Field||T->Stage==ELDMatchStage::FinalField);
            });
            Action(Line,TEXT("DevTestRevive"),LDDevTest::OpLabel(ELDDevTestOp::Revive),[this](){Send(ELDDevTestOp::Revive);});
        }
        {
            UHorizontalBox* Line=Row(FString(TEXT("设置生命 百分比 残血 hp health "))+LDTerms::Health);Gate(IsAlive);
            const auto Health=MakeBox(TEXT("1-100 %"),TEXT("DevTestHealthAmount"),110);HealthBox=Health.Key;
            Line->AddChildToHorizontalBox(Health.Value)->SetPadding(FMargin(0,0,6,0));
            Action(Line,TEXT("DevTestHealth"),LDDevTest::OpLabel(ELDDevTestOp::SetHealthPercent),[this](){SendAmount(ELDDevTestOp::SetHealthPercent,HealthBox->GetText().ToString());});
        }
        {
            // ELDCombatElement 1..5; a different held element would react, which the server refuses.
            static const TCHAR* const Elements[]={TEXT("火"),TEXT("水"),TEXT("电"),TEXT("冰"),TEXT("腐")};
            UHorizontalBox* Line=Row(TEXT("给自己上元素 元素 状态 火 水 电 冰 腐 element"));Gate(IsAlive);
            for(int32 Kind=1;Kind<=5;++Kind)
            {
                Action(Line,FName(*FString::Printf(TEXT("DevTestElement%d"),Kind)),FString(TEXT("元素 · "))+Elements[Kind-1],[this,Kind](){Send(ELDDevTestOp::ApplyElement,Kind);});
            }
        }
        Heading(ETab::Self,LDDevPanel::EScope::Developer,false,TEXT("测试属性（叠加在构筑之上，0 去掉该项）"));
        StatBoxes.Reset();StatLines.Reset();
        const TConstArrayView<LDDevTest::FStatField> Fields=LDDevTest::StatFields();
        for(int32 Index=0;Index<Fields.Num();++Index)
        {
            const LDDevTest::FStatField& Field=Fields[Index];
            const FString Name=LDDevPanel::StatLabel(Field);
            auto* Lines=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* Head=WidgetTree->ConstructWidget<UHorizontalBox>();Lines->AddChildToVerticalBox(Head);
            Head->AddChildToHorizontalBox(MakeText(Name,LDHUDStyle::TypeBody,DevPanelBright,false))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            const auto Box=MakeBox(Field.Decimals?TEXT("两位小数"):TEXT("整数"),FName(*FString::Printf(TEXT("DevTestAttrValue%s"),Field.ConsoleName)),96);
            Head->AddChildToHorizontalBox(Box.Value)->SetVerticalAlignment(VAlign_Center);
            const FName Id(*FString::Printf(TEXT("DevTestAttr%s"),Field.ConsoleName));
            FAction Entry;Entry.Label=TEXT("设置 ")+Name;Entry.Run=[this,Index](){SendStat(Index,StatBoxes[Index]->GetText().ToString());};
            Entry.Scope=CurScope;Entry.bHostOnly=bCurHost;Actions.Add(Id,MoveTemp(Entry));
            Head->AddChildToHorizontalBox(LDWidgets::Button(WidgetTree,TEXT("设置"),[this,Id](){RunAction(Id);},false,Id))->SetPadding(FMargin(6,0,0,0));
            UTextBlock* Current=MakeText(DevPanelSyncing,LDHUDStyle::TypeCaption,DevPanelSecondary,true);
            Lines->AddChildToVerticalBox(Current)->SetPadding(FMargin(0,2,0,0));
            UBorder* Card=LDWidgets::Panel(WidgetTree,Lines,FMargin(10,6));Card->SetBrushColor(DevPanelCard);
            AddRow(Card,FString::Printf(TEXT("测试属性 属性 %s %s ld.Dev.Attr"),*Name,Field.ConsoleName));
            StatBoxes.Add(Box.Key);StatLines.Add(Current);
        }
        {
            UHorizontalBox* Line=Row(TEXT("清除全部测试属性 clear attr ld.Dev.ClearAttr"));
            Action(Line,TEXT("DevTestClearAttr"),TEXT("清除全部测试属性"),[this](){Send(ELDDevTestOp::ClearAttributes);});
        }

        // ---- 构筑
        Heading(ETab::Build,LDDevPanel::EScope::Practice,false,TEXT("技能与构筑卡"));
        {
            UHorizontalBox* Line=Row(TEXT("装备技能 换技能 skill"));
            SkillPicker=MakePicker(TEXT("VFXTestSkillPicker"));
            Line->AddChildToHorizontalBox(SkillPicker)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            Line->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USizeBox>())->SetPadding(FMargin(3,0));
            // Any time, into its own slot; a locked slot opens first.
            Action(Line,TEXT("VFXTestEquipSkill"),TEXT("装备技能"),[this]()
            {
                const int32 Index=SkillPicker->GetSelectedIndex();
                if(SkillOptions.IsValidIndex(Index)){Send(ELDDevTestOp::SetSkill,0,SkillOptions[Index].Value,SkillOptions[Index].Key);}
            });
        }
        {
            UHorizontalBox* Line=Row(TEXT("给卡 给牌 构筑卡 被动卡 card ld.Dev.Card"));
            CardPicker=MakePicker(TEXT("VFXTestCardPicker"));
            Line->AddChildToHorizontalBox(CardPicker)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        }
        {
            UHorizontalBox* Line=Row(TEXT("给卡 给牌 数量 打开构筑页 card build"));
            AddButton(Line,TEXT("-"),[this](){CardCount=FMath::Max(1,CardCount-1);RebuildCardResults();},TEXT("DevTestCardCountDown"));
            CardCountText=MakeText(TEXT("×1"),LDHUDStyle::TypeBody,DevPanelBright,false);
            UHorizontalBoxSlot* CountSlot=Line->AddChildToHorizontalBox(CardCountText);CountSlot->SetVerticalAlignment(VAlign_Center);CountSlot->SetPadding(FMargin(0,0,6,0));
            AddButton(Line,TEXT("+"),[this](){CardCount=FMath::Min(20,CardCount+1);RebuildCardResults();},TEXT("DevTestCardCountUp"));
            Line->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USizeBox>())->SetPadding(FMargin(3,0));
            Action(Line,TEXT("VFXTestGrantCard"),TEXT("放入牌库"),[this]()
            {
                const int32 Index=CardPicker->GetSelectedIndex();
                if(CardOptions.IsValidIndex(Index)){Send(ELDDevTestOp::GrantCard,CardCount,CardOptions[Index]);}
            });
            Spacer(Line);
            Action(Line,TEXT("VFXTestOpenBuild"),TEXT("打开构筑页"),[this]()
            {
                if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()); PC&&PC->HUDUI){PC->HUDUI->ToggleWorkshop();}
            });
        }
        {
            UHorizontalBox* Line=Row(TEXT("装卡 装上卡牌 元素 install card element"));
            ElementPicker=MakePicker(TEXT("DevTestElementPicker"));
            static const TCHAR* const Choices[]={TEXT("元素：卡的第一选择"),TEXT("火"),TEXT("水"),TEXT("电"),TEXT("冰"),TEXT("腐")};
            for(const TCHAR* Choice:Choices){ElementPicker->AddOption(Choice);}
            ElementPicker->SetSelectedIndex(0);
            Line->AddChildToHorizontalBox(ElementPicker)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        }
        {
            // The picked card straight onto a place: 0..2 the skill slots, 3 the dash, 4 the body.
            static const TCHAR* const Places[]={TEXT("Q"),TEXT("W"),TEXT("E"),TEXT("冲刺"),TEXT("身体")};
            UHorizontalBox* Line=Row(TEXT("装卡 装上卡牌 装到 Q W E 冲刺 身体 install card"));
            Line->AddChildToHorizontalBox(MakeText(TEXT("装到"),LDHUDStyle::TypeCaption,DevPanelHeading,false))->SetVerticalAlignment(VAlign_Center);
            Line->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USizeBox>())->SetPadding(FMargin(3,0));
            for(int32 Place=0;Place<5;++Place)
            {
                Action(Line,FName(*FString::Printf(TEXT("DevTestInstall%d"),Place)),FString(TEXT("装到 "))+Places[Place],[this,Place]()
                {
                    const int32 Index=CardPicker->GetSelectedIndex();
                    const int32 Element=FMath::Max(0,ElementPicker->GetSelectedIndex());
                    if(CardOptions.IsValidIndex(Index)){Send(ELDDevTestOp::InstallCard,Element,CardOptions[Index],uint8(Place));}
                });
            }
        }
        {
            UHorizontalBox* Line=Row(TEXT("清空卡牌 清卡 牌库 clear cards"));
            Action(Line,TEXT("DevTestClearCards"),LDDevTest::OpLabel(ELDDevTestOp::ClearCards),[this](){Send(ELDDevTestOp::ClearCards);});
        }
        Heading(ETab::Build,LDDevPanel::EScope::Field,false,TEXT("属性点"));
        {
            UHorizontalBox* Line=Row(TEXT("给予属性点 加点 points"));
            const auto Points=MakeBox(TEXT("点数"),TEXT("VFXTestPointAmount"),110);PointsBox=Points.Key;
            Line->AddChildToHorizontalBox(Points.Value)->SetPadding(FMargin(0,0,6,0));
            Action(Line,TEXT("VFXTestGrantPoints"),TEXT("给予属性点"),[this](){SendAmount(ELDDevTestOp::GrantTestPoints,PointsBox->GetText().ToString());});
        }
        Heading(ETab::Build,LDDevPanel::EScope::Developer,false,TEXT("等级与技能槽"));
        {
            UHorizontalBox* Line=Row(TEXT("设置等级 升级 等级 level"));
            const auto Level=MakeBox(TEXT("目标等级"),TEXT("DevTestLevelAmount"),110);LevelBox=Level.Key;
            Line->AddChildToHorizontalBox(Level.Value)->SetPadding(FMargin(0,0,6,0));
            Action(Line,TEXT("DevTestLevel"),TEXT("升到该级"),[this](){SetLevel(LevelBox->GetText().ToString());});
            Action(Line,TEXT("DevTestUnlockSlots"),TEXT("解锁全部技能槽"),[this](){Send(ELDDevTestOp::UnlockSlots,FMath::Clamp(ActiveSlots,1,3));});
        }
        Heading(ETab::Build,LDDevPanel::EScope::Developer,false,TEXT("构筑存档（存在本机，读取会先重置到开局）"));
        SavedBuildTexts.Reset();
        for(int32 Index=0;Index<3;++Index)
        {
            UHorizontalBox* Line=Row(FString::Printf(TEXT("构筑存档 保存 读取 存档%d save load build"),Index+1));
            UTextBlock* Summary=MakeText(TEXT(""),LDHUDStyle::TypeBody,DevPanelSecondary,false);
            UHorizontalBoxSlot* SummarySlot=Line->AddChildToHorizontalBox(Summary);SummarySlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));SummarySlot->SetVerticalAlignment(VAlign_Center);
            SavedBuildTexts.Add(Summary);
            Action(Line,FName(*FString::Printf(TEXT("DevTestSaveBuild%d"),Index)),FString::Printf(TEXT("保存到存档 %d"),Index+1),[this,Index](){SaveBuild(Index);});
            Action(Line,FName(*FString::Printf(TEXT("DevTestLoadBuild%d"),Index)),FString::Printf(TEXT("读取存档 %d"),Index+1),[this,Index](){LoadBuild(Index);});
        }
        RefreshSavedBuilds();
        Heading(ETab::Build,LDDevPanel::EScope::Developer,false,TEXT("五维加点（用自己的未分配点数，不需要安全窗）"));
        PointList=WidgetTree->ConstructWidget<UVerticalBox>();
        AddRow(PointList,TEXT("五维 加点 分配 ld.Dev.Points"));
        // Spec §7.6: one click puts the own contender into a P2 breakout sample (reset, max level, its skills, points and cards);
        // the DEV build styles (no AI goal) the same way under their own heading.
        for(const bool bStyles:{false,true})
        {
            Heading(ETab::Build,LDDevPanel::EScope::Developer,false,bStyles?TEXT("流派预设（重置后一键配好满级构筑，测试地形与构筑规则）")
                :TEXT("质变样板（重置后一键配好满级构筑）"));
            UHorizontalBox* Line=nullptr;
            int32 Count=0;
            for(const FLDBreakoutPreset& Preset:LDBreakoutPresets::All())
            {
                if(Preset.bAIGoal==bStyles){continue;}
                if(Count++%3==0){Line=Row(bStyles?TEXT("流派 预设 满级 style breakout ld.Dev.Breakout"):TEXT("质变样板 样板 满级 breakout ld.Dev.Breakout"));}
                Rows.Last().Search+=FString(TEXT(" "))+Preset.Label+TEXT(" ")+Preset.Id;
                const FName Id(Preset.Id);
                Action(Line,FName(*(FString(TEXT("DevTestBreakout_"))+Preset.Id)),FString(bStyles?TEXT("流派 · "):TEXT("样板 · "))+Preset.Label,
                    [this,Id](){Send(ELDDevTestOp::ApplyBreakoutPreset,0,Id);});
            }
        }

        // ---- 世界
        Heading(ETab::World,LDDevPanel::EScope::Developer,false,TEXT("镜头与位置"));
        {
            UHorizontalBox* Line=Row(TEXT("自由镜头 传送 camera teleport"));
            Action(Line,TEXT("DevTestFreeCamera"),TEXT("自由镜头 / 传送（T）"),[this]()
            {if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){ClosePanel();PC->ToggleDevFreeCamera();}});
        }
        RowList->AddChildToVerticalBox(MakeText(TEXT("T 切换镜头与传送 · WASD 移动 · Q/E 升降 · 右键转向 · Shift 加速"),LDHUDStyle::TypeCaption,DevPanelDim,true));
        {
            FRow Entry;Entry.Widget=RowList->GetChildAt(RowList->GetChildrenCount()-1);Entry.Tab=CurTab;Entry.Scope=CurScope;Entry.bHeading=true;Rows.Add(Entry);
        }
        // Spec §12: an ownerless ground state at the own foot (it acts on everyone, the own body included).
        Heading(ETab::World,LDDevPanel::EScope::Developer,false,TEXT("地面状态（脚下生成，无主，对所有人生效）"));
        {
            // ELDGroundStateKind 1..5.
            static const TCHAR* const Names[]={TEXT("水洼"),TEXT("冰面"),TEXT("火场"),TEXT("毒雾"),TEXT("电场")};
            static_assert(UE_ARRAY_COUNT(Names)==LDGroundStateKindCount-1);
            UHorizontalBox* Line=nullptr;
            for(int32 Kind=1;Kind<LDGroundStateKindCount;++Kind)
            {
                if(Kind%3==1){Line=Row(TEXT("地面状态 ground ld.Dev.Ground"));Gate(IsAlive);}
                Rows.Last().Search+=FString(TEXT(" "))+Names[Kind-1];
                Action(Line,FName(*FString::Printf(TEXT("DevTestGround%d"),Kind)),FString(TEXT("地面 · "))+Names[Kind-1],[this,Kind](){Send(ELDDevTestOp::SpawnGroundState,Kind);});
            }
        }

        Heading(ETab::World,LDDevPanel::EScope::Developer,true,TEXT("清理（只限房主）"));
        {
            UHorizontalBox* Line=Row(TEXT("清除地面状态 清地面 clear ground"));
            Action(Line,TEXT("DevTestClearGround"),LDDevTest::OpLabel(ELDDevTestOp::ClearGroundStates),[this](){Send(ELDDevTestOp::ClearGroundStates);});
        }

        // ---- 整局（只限房主）
        Heading(ETab::Match,LDDevPanel::EScope::Developer,true,TEXT("阶段与结算（只限房主）"));
        // Each stage control shows only in the stage its server check accepts.
        {
            UHorizontalBox* Line=Row(TEXT("跳过准备 skip preparation"));
            Gate([Stage](){const FLDTimelineView* T=Stage();return T&&T->Stage==ELDMatchStage::Rest&&T->RestIndex==0&&T->Step==ELDRestStep::Build&&!T->bCountdownPaused;});
            Action(Line,TEXT("DevTestSkipPreparation"),TEXT("跳过准备"),[this](){Send(ELDDevTestOp::SkipPreparation);});
        }
        {
            UHorizontalBox* Line=Row(TEXT("提前开圈 open capture ld.Dev.OpenCapture"));
            Gate([Stage](){const FLDTimelineView* T=Stage();return T&&T->Stage==ELDMatchStage::Field;});
            Action(Line,TEXT("DevTestOpenCapture"),TEXT("提前开圈"),[this](){Send(ELDDevTestOp::OpenCapture);});
        }
        {
            UHorizontalBox* Line=Row(TEXT("跳到阶段末 倒计时 advance countdown"));
            Gate([Stage](){const FLDTimelineView* T=Stage();return T&&T->Stage!=ELDMatchStage::None&&!T->bCountdownPaused;});
            Action(Line,TEXT("DevTestAdvanceCountdown"),TEXT("跳到阶段末"),[this](){Send(ELDDevTestOp::AdvanceCountdown,3600);});
        }
        {
            UHorizontalBox* Line=Row(TEXT("直接结算 decide result"));
            Gate([Stage](){const FLDTimelineView* T=Stage();return T&&(T->Stage==ELDMatchStage::Field||T->Stage==ELDMatchStage::FinalField);});
            Action(Line,TEXT("DevTestDecideMatch"),TEXT("直接结算"),[this](){Send(ELDDevTestOp::DecideMatch,0);});
        }
        {
            UHorizontalBox* Line=Row(TEXT("刷新营地 camps ld.Dev.RefreshCamps"));
            Action(Line,TEXT("DevTestRefreshCamps"),TEXT("刷新已清空营地"),[this](){Send(ELDDevTestOp::RefreshCamps);});
        }
        // P6 spec §11.1: the next match's two daily modifiers (pick the first, then the second), or the ordinary draw.
        Heading(ETab::Match,LDDevPanel::EScope::Developer,true,TEXT("下一局热点（选两个）"));
        {
            DailyPickText=MakeText(TEXT(""),LDHUDStyle::TypeCaption,DevPanelSecondary,false);
            AddRow(DailyPickText,TEXT("热点 daily"));
            UHorizontalBox* Line=nullptr;
            for(int32 Id=1;Id<=LDPacing::DailyModifiers;++Id)
            {
                if((Id-1)%4==0){Line=Row(TEXT("热点 下一局 daily"));}
                const TCHAR* DailyName=LDTerms::DailyName(ELDDailyModifier(Id));
                Rows.Last().Search+=FString(TEXT(" "))+DailyName;
                AddButton(Line,DailyName,[this,Id]()
                {
                    if(DailyPick==0||DailyPick==Id){DailyPick=Id;return;}
                    const int64 Amount=int64(DailyPick)+16*int64(Id);DailyPick=0;
                    Send(ELDDevTestOp::SetDailyPreset,Amount);
                },FName(*FString::Printf(TEXT("DevTestDaily_%d"),Id)));
            }
            UHorizontalBox* DrawLine=Row(TEXT("热点 恢复随机 daily"));
            Action(DrawLine,TEXT("DevTestDailyDraw"),TEXT("热点恢复随机"),[this](){DailyPick=0;Send(ELDDevTestOp::SetDailyPreset,0);});
        }
        Heading(ETab::Match,LDDevPanel::EScope::Field,true,TEXT("测试场（只限房主）"));
        {
            UHorizontalBox* Line=Row(TEXT("全员返回大厅 大厅 lobby"));
            Action(Line,TEXT("VFXTestReturnToLobby"),TEXT("全员返回大厅"),[this]()
            {if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->ReturnFromPractice();}});
        }

        // ---- 本机：this client only, nothing goes to the server.
        Heading(ETab::Local,LDDevPanel::EScope::Local,false,TEXT("试玩日志"));
        {
            UHorizontalBox* Line=Row(TEXT("标记 F9 日志 mark"));
            Action(Line,TEXT("DevTestMark"),TEXT("标记此刻（F9）"),[this]()
            {if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->PlaytestMark();}});
        }
#if !UE_BUILD_SHIPPING
        Heading(ETab::Local,LDDevPanel::EScope::Local,false,TEXT("性能与调试显示（本机）"));
        {
            auto Console=[this](const TCHAR* Command)
            {
                if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->ConsoleCommand(Command);ShowFeedback(FString::Printf(TEXT("已执行 %s"),Command),DevPanelSecondary);}
            };
            UHorizontalBox* Line=Row(TEXT("帧率 耗时 stat fps unit"));
            Action(Line,TEXT("DevTestStatFPS"),TEXT("stat fps"),[Console](){Console(TEXT("stat fps"));});
            Action(Line,TEXT("DevTestStatUnit"),TEXT("stat unit"),[Console](){Console(TEXT("stat unit"));});
            Action(Line,TEXT("DevTestShowCollision"),TEXT("显示碰撞"),[Console](){Console(TEXT("show collision"));});
        }
        Heading(ETab::Local,LDDevPanel::EScope::Local,false,TEXT("网络模拟（本机发出的包；房主上对所有客户端生效）"));
        {
            NetEmulationText=MakeText(TEXT("当前：关"),LDHUDStyle::TypeCaption,DevPanelSecondary,false);
            AddRow(NetEmulationText,TEXT("网络 延迟 丢包 net lag loss"));
            UHorizontalBox* Line=Row(TEXT("网络 延迟 丢包 net lag loss PktLag PktLoss"));
            Action(Line,TEXT("DevTestNetOff"),TEXT("网络模拟：关"),[this](){SetNetEmulation(0);});
            Action(Line,TEXT("DevTestNet100"),TEXT("延迟 100ms"),[this](){SetNetEmulation(1);});
            Action(Line,TEXT("DevTestNet200"),TEXT("200ms + 丢包 5%"),[this](){SetNetEmulation(2);});
        }
#endif

        // ---- 手感：local presentation tunables (ld.Feel.*), stepped on this client for this run.
        Heading(ETab::Feel,LDDevPanel::EScope::Local,false,TEXT("打击感与特效（只在本机、本次运行；试玩初值，不是批准值）"));
        FeelValues.Reset();
        const TConstArrayView<LDHitFeel::FField> Feel=LDHitFeel::Fields();
        for(int32 Index=0;Index<Feel.Num();++Index)
        {
            UHorizontalBox* Line=Row(FString::Printf(TEXT("手感 打击感 %s %s %s"),Feel[Index].Section,Feel[Index].Label,Feel[Index].ConsoleName));
            Line->AddChildToHorizontalBox(MakeText(FString::Printf(TEXT("%s · %s"),Feel[Index].Section,Feel[Index].Label),LDHUDStyle::TypeBody,DevPanelBright,false))
                ->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            UTextBlock* Value=MakeText(LDHitFeel::Current(Index),LDHUDStyle::TypeBody,DevPanelSecondary,false);
            UHorizontalBoxSlot* ValueSlot=Line->AddChildToHorizontalBox(Value);ValueSlot->SetPadding(FMargin(10,0,6,0));ValueSlot->SetVerticalAlignment(VAlign_Center);
            AddButton(Line,TEXT("-"),[this,Index](){LDHitFeel::Step(Index,-1);PresentFeel();},FName(*FString::Printf(TEXT("DevTestFeel_%d_Down"),Index)));
            AddButton(Line,TEXT("+"),[this,Index](){LDHitFeel::Step(Index,1);PresentFeel();},FName(*FString::Printf(TEXT("DevTestFeel_%d_Up"),Index)));
            FeelValues.Add(Value);
        }
        {
            UHorizontalBox* Line=Row(TEXT("手感 打击感 恢复初值 复制调参 feel reset copy"));
            Action(Line,TEXT("DevTestFeelReset"),TEXT("手感全部恢复初值"),[this](){LDHitFeel::ResetAll();PresentFeel();});
            Action(Line,TEXT("DevTestFeelCopy"),TEXT("复制当前调参"),[this]()
            {
                FString Export;
                const TConstArrayView<LDHitFeel::FField> All=LDHitFeel::Fields();
                for(int32 Idx=0;Idx<All.Num();++Idx)
                {
                    if(!Export.IsEmpty()){Export+=TEXT("\n");}
                    Export+=FString::Printf(TEXT("%s = %.4g // %s · %s (%s)"),
                        All[Idx].ConsoleName,LDHitFeel::Value(Idx),All[Idx].Section,All[Idx].Label,*LDHitFeel::Current(Idx));
                }
                FPlatformApplicationMisc::ClipboardCopy(*Export);
                ShowFeedback(TEXT("已复制打击感当前调参到剪贴板"),DevPanelApplied);
            });
        }

        // Footer: the last answer and repeat.
        {
            auto* Foot=WidgetTree->ConstructWidget<UHorizontalBox>();
            FeedbackLine=MakeText(TEXT(""),LDHUDStyle::TypeSmall,DevPanelSecondary,true);
            UHorizontalBoxSlot* FeedSlot=Foot->AddChildToHorizontalBox(FeedbackLine);FeedSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));FeedSlot->SetVerticalAlignment(VAlign_Center);
            RepeatButton=LDWidgets::Button(WidgetTree,TEXT("重复（Ctrl+R）"),[this](){RepeatLast();},false,TEXT("DevTestRepeat"));
            RepeatButton->SetIsEnabled(false);
            Foot->AddChildToHorizontalBox(RepeatButton)->SetPadding(FMargin(8,0,0,0));
            Root->AddChildToVerticalBox(Foot)->SetPadding(FMargin(0,10,0,0));
            Root->AddChildToVerticalBox(MakeText(TEXT("Ctrl+点击按钮加入或移出收藏 · 测试结果不算无作弊对局，数值只用于试验"),LDHUDStyle::TypeCaption,DevPanelDim,true))
                ->SetPadding(FMargin(0,6,0,0));
        }

        MainPanel=LDWidgets::Panel(WidgetTree,Root,FMargin(16));
        MainPanel->SetBrushColor(LDBroadcast::Panel.CopyWithNewOpacity(.97f));
        auto* WidthBox=WidgetTree->ConstructWidget<USizeBox>();WidthBox->SetWidthOverride(560);WidthBox->SetContent(MainPanel);
        // Docked on the right between the top bar and the action bar, so the field on the left stays visible and playable.
        auto* Frame=WidgetTree->ConstructWidget<UBorder>();Frame->SetBrushColor(FLinearColor::Transparent);Frame->SetHorizontalAlignment(HAlign_Right);Frame->SetVerticalAlignment(VAlign_Fill);
        Frame->SetPadding(FMargin(0,96,96,150));Frame->SetVisibility(ESlateVisibility::SelfHitTestInvisible);Frame->SetContent(WidthBox);
        WidgetTree->RootWidget=Frame;

        TArray<FString> Saved;
        if(GConfig&&GConfig->GetArray(DevPanelConfigSection,DevPanelConfigFavorites,Saved,GGameIni)>0)
        {
            for(const FString& Id:Saved){if(!Id.IsEmpty()){Favorites.AddUnique(FName(*Id));}}
        }
        else
        {
            Favorites={TEXT("DevTestRefill"),TEXT("DevTestCooldowns"),TEXT("DevTestAdvanceCountdown"),TEXT("VFXTestOpenBuild")};
        }
        ApplyVisibility();
        SetVisibility(bOpen?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
    }
    return Super::RebuildWidget();
}

UWidget* ULDDevTestPanel::FocusScope() const{return MainPanel;}
UWidget* ULDDevTestPanel::HitArea() const{return MainPanel;}

void ULDDevTestPanel::OpenPanel()
{
    // Like the other own panels, opening never takes keyboard focus; a text field takes it only when clicked.
    bOpen=true;SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

bool ULDDevTestPanel::ClosePanel()
{
    bOpen=false;SetVisibility(ESlateVisibility::Collapsed);return true;
}

void ULDDevTestPanel::HandleSearch(const FText& Text)
{
    Query=Text.ToString().TrimStartAndEnd();
    RebuildCardResults();
    ApplyVisibility();
}

void ULDDevTestPanel::SelectTab(ETab Next)
{
    Tab=Next;
    if(!Query.IsEmpty())
    {
        Query.Reset();
        if(SearchBox){SearchBox->SetText(FText::GetEmpty());}
        RebuildCardResults();
    }
    ApplyVisibility();
}

void ULDDevTestPanel::ApplyVisibility()
{
    if(!RowList){return;}
    const bool bSearching=!Query.IsEmpty();
    bool TabHasRows[int32(ETab::Count)]={};
    for(const FRow& Entry:Rows)
    {
        if(!Entry.bHeading&&LDDevPanel::Shows(Entry.Scope,Entry.bHostOnly,bTestField,bHost)){TabHasRows[int32(Entry.Tab)]=true;}
    }
    if(!TabHasRows[int32(Tab)])
    {
        for(int32 Index=0;Index<int32(ETab::Count);++Index){if(TabHasRows[Index]){Tab=ETab(Index);break;}}
    }
    int32 Matched=0;
    for(const FRow& Entry:Rows)
    {
        const bool bAllowed=LDDevPanel::Shows(Entry.Scope,Entry.bHostOnly,bTestField,bHost)&&(!Entry.Available||Entry.Available());
        const bool bShow=bAllowed&&(bSearching?!Entry.bHeading&&LDDevPanel::Matches(Query,Entry.Search):Entry.Tab==Tab);
        Matched+=bShow&&bSearching;
        DevPanelShow(Entry.Widget.Get(),bShow,ESlateVisibility::SelfHitTestInvisible);
    }
    for(int32 Index=0;Index<TabButtons.Num();++Index)
    {
        DevPanelShow(TabButtons[Index],TabHasRows[Index],ESlateVisibility::Visible);
        DevPanelLook(TabButtons[Index],!bSearching&&Index==int32(Tab)?LDUIPaint::EButton::White:LDUIPaint::EButton::Ghost);
    }
    for(const FChip& Chip:Chips)
    {
        DevPanelShow(Chip.Button.Get(),LDDevPanel::Shows(Chip.Scope,Chip.bHostOnly,bTestField,bHost),ESlateVisibility::Visible);
    }
    DevPanelShow(EmptySearch,bSearching&&Matched==0&&CardResults&&CardResults->GetChildrenCount()==0,ESlateVisibility::HitTestInvisible);
    DevPanelSetText(RoomText,FString(bTestField?TEXT("特效测试场"):TEXT("开发房间"))+(bHost?TEXT(" · 房主"):TEXT("")));
    RebuildFavorites();
}

void ULDDevTestPanel::RunAction(FName Id)
{
    const FAction* Found=Actions.Find(Id);
    if(!Found){return;}
    if(FSlateApplication::IsInitialized()&&FSlateApplication::Get().GetModifierKeys().IsControlDown())
    {
        ToggleFavorite(Id);
        return;
    }
    // Repeat runs the action by id, so it meets the same availability check later.
    TFunction<void()> Callback=[this,Id]()
    {
        const FAction* Action=Actions.Find(Id);
        if(!Action){return;}
        if(Action->Available&&!Action->Available()){ShowFeedback(FString::Printf(TEXT("%s：当前阶段不可用"),*Action->Label),DevPanelWarning);return;}
        TFunction<void()> Run=Action->Run;
        Run();
    };
    Remember(Found->Label,Callback);
    Callback();
}

void ULDDevTestPanel::Remember(const FString& Label,TFunction<void()> Callback)
{
    LastLabel=Label;
    LastRun=MoveTemp(Callback);
    if(RepeatButton)
    {
        RepeatButton->SetIsEnabled(true);
        DevPanelSetText(Cast<UTextBlock>(RepeatButton->GetContent()),FString::Printf(TEXT("重复：%s（Ctrl+R）"),*LastLabel));
    }
}

void ULDDevTestPanel::RepeatLast()
{
    if(!LastRun){ShowFeedback(TEXT("还没有可重复的操作"),DevPanelDim);return;}
    TFunction<void()> Again=LastRun;
    Again();
}

void ULDDevTestPanel::ToggleFavorite(FName Id)
{
    const FAction* Found=Actions.Find(Id);
    if(!Found){return;}
    const bool bRemoved=Favorites.Remove(Id)>0;
    if(!bRemoved){Favorites.Add(Id);}
    if(GConfig)
    {
        TArray<FString> Saved;
        for(const FName& Each:Favorites){Saved.Add(Each.ToString());}
        GConfig->SetArray(DevPanelConfigSection,DevPanelConfigFavorites,Saved,GGameIni);
        GConfig->Flush(false,GGameIni);
    }
    ShowFeedback(FString::Printf(TEXT("%s：%s"),bRemoved?TEXT("已移出收藏"):TEXT("已加入收藏"),*Found->Label),DevPanelSecondary);
    RebuildFavorites();
}

void ULDDevTestPanel::RebuildFavorites()
{
    if(!FavoriteBox){return;}
    FavoriteBox->ClearChildren();
    int32 Shown=0;
    for(const FName& Id:Favorites)
    {
        const FAction* Found=Actions.Find(Id);
        if(!Found||!LDDevPanel::Shows(Found->Scope,Found->bHostOnly,bTestField,bHost)||(Found->Available&&!Found->Available())){continue;}
        ULDCommandButton* Pin=LDWidgets::Button(WidgetTree,Found->Label,[this,Id](){RunAction(Id);},false,FName(*(TEXT("DevTestFav_")+Id.ToString())));
        ScaleNewText(Cast<UTextBlock>(Pin->GetContent()));
        FavoriteBox->AddChildToWrapBox(Pin);
        ++Shown;
    }
    if(Shown==0)
    {
        UTextBlock* Hint=LDWidgets::Text(WidgetTree,TEXT("Ctrl+点击按钮加入收藏"),LDHUDStyle::TypeCaption);
        Hint->SetColorAndOpacity(DevPanelDim);ScaleNewText(Hint);
        FavoriteBox->AddChildToWrapBox(Hint);
    }
}

void ULDDevTestPanel::RebuildCardResults()
{
    DevPanelSetText(CardCountText,FString::Printf(TEXT("×%d"),CardCount));
    if(!CardResults){return;}
    CardResults->ClearChildren();
    if(Query.IsEmpty()){return;}
    int32 Shown=0;
    for(int32 Index=0;Index<CardOptions.Num()&&Shown<6;++Index)
    {
        if(!CardSearch.IsValidIndex(Index)||!LDDevPanel::Matches(Query,CardSearch[Index])){continue;}
        const FName Id=CardOptions[Index];
        const FString Name=CardSearch[Index];
        auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();
        UTextBlock* Caption=LDWidgets::Text(WidgetTree,Name,LDHUDStyle::TypeBody);Caption->SetColorAndOpacity(DevPanelBright);ScaleNewText(Caption);
        UHorizontalBoxSlot* CaptionSlot=Line->AddChildToHorizontalBox(Caption);CaptionSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));CaptionSlot->SetVerticalAlignment(VAlign_Center);
        ULDCommandButton* Give=LDWidgets::Button(WidgetTree,FString::Printf(TEXT("放入牌库 ×%d"),CardCount),[this,Id,Name]()
        {
            const int32 Copies=CardCount;
            TFunction<void()> Grant=[this,Id,Copies](){Send(ELDDevTestOp::GrantCard,Copies,Id);};
            Remember(FString::Printf(TEXT("给卡 %s ×%d"),*Name,Copies),Grant);
            Grant();
        },false,FName(*(TEXT("DevTestCardResult_")+Id.ToString())));
        LDWidgets::SetLook(Give,LDUIPaint::EButton::Primary);
        ScaleNewText(Cast<UTextBlock>(Give->GetContent()));
        Line->AddChildToHorizontalBox(Give)->SetPadding(FMargin(8,0,0,0));
        CardResults->AddChildToVerticalBox(Line)->SetPadding(FMargin(0,0,0,5));
        ++Shown;
    }
}

void ULDDevTestPanel::SetNetEmulation(int32 Preset)
{
#if !UE_BUILD_SHIPPING
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return;}
    static const int32 Lag[]={0,100,200};
    static const int32 Loss[]={0,0,5};
    NetPreset=FMath::Clamp(Preset,0,2);
    PC->ConsoleCommand(FString::Printf(TEXT("NetEmulation.PktLag %d"),Lag[NetPreset]));
    PC->ConsoleCommand(FString::Printf(TEXT("NetEmulation.PktLoss %d"),Loss[NetPreset]));
    static const TCHAR* const Names[]={TEXT("关"),TEXT("延迟 100ms"),TEXT("延迟 200ms + 丢包 5%")};
    DevPanelSetText(NetEmulationText,FString::Printf(TEXT("当前：%s"),Names[NetPreset]));
    ShowFeedback(FString::Printf(TEXT("网络模拟：%s"),Names[NetPreset]),DevPanelSecondary);
#endif
}

void ULDDevTestPanel::BuildCatalog(const FLDDemoContentDefinitions& Content)
{
    // Rows are built once from the catalog this process plays. A hot reload changes numbers only, never the ids, so
    // later presents refresh the texts in place and every stable button name keeps naming one widget.
    if(bCatalogBuilt||!PointList){return;}
    bCatalogBuilt=true;
    XPThresholds=Content.Progression.XPThresholds;
    ActiveSlots=Content.Progression.ActiveSlots;
    auto MakeText=[this](const FString& Value,int32 FontSize,const FLinearColor& TextColor)
    {
        UTextBlock* Label=LDWidgets::Text(WidgetTree,Value,FontSize);Label->SetColorAndOpacity(TextColor);ScaleNewText(Label);return Label;
    };
    // Action is the repeat and favourite label; Face the short caption on the row.
    auto MakeButton=[this](const FString& Action,const TCHAR* Face,FName Id,TFunction<void()> Callback)
    {
        FAction Entry;Entry.Label=Action;Entry.Run=MoveTemp(Callback);Entry.Scope=LDDevPanel::EScope::Developer;Actions.Add(Id,MoveTemp(Entry));
        ULDCommandButton* Made=LDWidgets::Button(WidgetTree,Face,[this,Id](){RunAction(Id);},false,Id);
        ScaleNewText(Cast<UTextBlock>(Made->GetContent()));return Made;
    };
    FRow* PointRow=Rows.FindByPredicate([this](const FRow& Entry){return Entry.Widget.Get()==PointList;});
    for(const FLDDemoStatDefinition* StatRow:Content.StatsInDesignOrder())
    {
        const FLDDemoStatDefinition& Stat=*StatRow;
        const FName Id(*Stat.Id);
        const FString Name=LDHUD::ContentName(&Content,Stat.Id);
        ShownStats.Add(Id);
        if(PointRow){PointRow->Search+=TEXT(" ")+Name;}
        auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();PointList->AddChildToVerticalBox(Line)->SetPadding(FMargin(0,0,0,3));
        UTextBlock* NameText=MakeText(Name,LDHUDStyle::TypeBody,DevPanelBright);Line->AddChildToHorizontalBox(NameText)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        UTextBlock* Held=MakeText(TEXT(""),LDHUDStyle::TypeCaption,DevPanelDim);
        UHorizontalBoxSlot* HeldSlot=Line->AddChildToHorizontalBox(Held);HeldSlot->SetPadding(FMargin(10,0,0,0));HeldSlot->SetVerticalAlignment(VAlign_Center);
        Line->AddChildToHorizontalBox(MakeButton(FString::Printf(TEXT("%s +1"),*Name),TEXT("+1"),FName(*(TEXT("DevTestPoint_")+Stat.Id)),[this,Id](){Send(ELDDevTestOp::AllocatePoints,1,Id);}))
            ->SetPadding(FMargin(8,0,0,0));
        Line->AddChildToHorizontalBox(MakeButton(FString::Printf(TEXT("%s 全部"),*Name),TEXT("全部"),FName(*(TEXT("DevTestPointsAll_")+Stat.Id)),[this,Id](){Send(ELDDevTestOp::AllocatePoints,ShownUnspent,Id);}))
            ->SetPadding(FMargin(6,0,0,0));
        PointNames.Add(NameText);PointHeld.Add(Held);
    }
    for(const FLDDemoAbilityDefinition& Ability:Content.Abilities)
    {
        const int32 SkillSlot=LDProgression::CraftedSlot(Ability);
        if(SkillSlot==INDEX_NONE){continue;}
        SkillPicker->AddOption(LDHUD::ContentName(&Content,Ability.Id));
        SkillOptions.Emplace(uint8(SkillSlot),FName(*Ability.Id));
    }
    for(const FLDDemoCardDefinition& Card:Content.Cards)
    {
        const TCHAR* Kind=Card.Form==ELDCardForm::Build?TEXT("构筑"):TEXT("被动");
        const FString Name=LDHUD::ContentName(&Content,Card.Id);
        CardPicker->AddOption(FString::Printf(TEXT("%s · %s  (%s)"),Kind,*Name,*Card.Id));
        CardOptions.Add(FName(*Card.Id));
        CardSearch.Add(FString::Printf(TEXT("%s · %s  %s"),Kind,*Name,*Card.Id));
    }
    if(!SkillOptions.IsEmpty()){SkillPicker->SetSelectedIndex(0);}
    if(!CardOptions.IsEmpty()){CardPicker->SetSelectedIndex(0);}
    RebuildCardResults();
    ApplyVisibility();
}

TSharedRef<SWidget> ULDDevTestPicker::RebuildWidget()
{
    InitFont(LDUIFonts::Font(LDUIFonts::ERole::Body,LDHUDStyle::TypeBody));
    InitForegroundColor(LDBroadcast::Ink);
    return Super::RebuildWidget();
}

void ULDDevTestPanel::PresentFeel()
{
    for(int32 Index=0;Index<FeelValues.Num();++Index){DevPanelSetText(FeelValues[Index],LDHitFeel::Current(Index));}
}

void ULDDevTestPanel::Present(const FLDProgressionView* Progression,const FLDCombatOwnerView* Combat,const FLDDemoContentDefinitions* Content,bool bInHost)
{
    if(!MainPanel){return;}
    const bool bField=ALDVFXTestGameMode::IsTestWorld(GetWorld());
    if(!bScopeKnown||bField!=bTestField||bInHost!=bHost)
    {
        bScopeKnown=true;bTestField=bField;bHost=bInHost;
        ApplyVisibility();
    }
    if(Content){BuildCatalog(*Content);}
    ShownContent=Content;
    if(!Progression){ShownView=FLDProgressionView();}
    else if(Progression->bValid!=ShownView.bValid||Progression->Generation!=ShownView.Generation||Progression->Life!=ShownView.Life
        ||Progression->LifePhase!=ShownView.LifePhase||Progression->ProgressionRevision!=ShownView.ProgressionRevision
        ||Progression->BuildRevision!=ShownView.BuildRevision||Progression->CumulativeXP!=ShownView.CumulativeXP
        ||Progression->UnspentPoints!=ShownView.UnspentPoints)
    {
        ShownView=*Progression;
    }
    if(const uint64 Mask=ComputeAvailable(); Mask!=AvailableMask){AvailableMask=Mask;ApplyVisibility();}
    if((LoadSent>0||bLoadStepDue)&&(!ShownView.bValid||ShownView.Generation!=LoadGeneration||ShownView.Life!=LoadLife))
    {
        StopLoad(TEXT("对局或生命已变化"));
    }
    if(bLoadStepDue&&!LoadSteps.IsEmpty())
    {
        bLoadStepDue=false;
        LoadCurrent=LoadSteps[0];
        LoadSteps.RemoveAt(0);
        ++LoadSent;
        LastRequest=0;
        bLoadSending=true;
        const bool bSent=LoadCurrent.Run();
        bLoadSending=false;
        TArray<FLDDevTestResult> Early=MoveTemp(LoadEarly);
        LoadEarly.Reset();
        if(!bSent){StopLoad(TEXT("命令没有发送"));}
        else
        {
            LoadRequest=LastRequest;
            for(const FLDDevTestResult& Answer:Early){HandleResult(Answer);}
        }
    }
    PresentFeel();
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const auto* State=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
    DevPanelSetText(StatusText,LDDevPanel::StatusLine(Progression));
    auto SetChip=[this](int32 Index,const TCHAR* Name,bool bOn,const TCHAR* OnText,const TCHAR* OffText)
    {
        if(!Chips.IsValidIndex(Index)){return;}
        ULDCommandButton* Chip=Chips[Index].Button.Get();
        if(!Chip){return;}
        DevPanelSetText(Cast<UTextBlock>(Chip->GetContent()),FString::Printf(TEXT("%s：%s"),Name,bOn?OnText:OffText));
        DevPanelLook(Chip,bOn?LDUIPaint::EButton::TagOn:LDUIPaint::EButton::Normal);
    };
    SetChip(ChipPeace,TEXT("和平"),PC&&PC->bDevPeaceful,TEXT("开"),TEXT("关"));
    SetChip(ChipInvulnerable,TEXT("生命不减"),PC&&PC->bDevInvulnerable,TEXT("开"),TEXT("关"));
    SetChip(ChipNoCooldown,TEXT("无限技能"),PC&&PC->CombatView.bUnlimitedSkills,TEXT("开"),TEXT("关"));
    SetChip(ChipCountdown,TEXT("倒计时"),State&&State->PublicMatch.Timeline.bCountdownPaused,TEXT("已暂停"),TEXT("走"));
    SetChip(ChipDummy,TEXT("假人无限生命"),State&&State->DemoLobby.bVFXDummyInfiniteHealth,TEXT("开"),TEXT("关"));
    const TConstArrayView<LDDevTest::FStatField> Fields=LDDevTest::StatFields();
    for(int32 Index=0;Index<Fields.Num()&&Index<StatLines.Num();++Index)
    {
        DevPanelSetText(StatLines[Index],LDDevPanel::AttributeLine(Combat,Fields[Index].Attribute));
    }
    const bool bProjected=Progression&&Progression->bValid;
    ShownUnspent=bProjected?FMath::Max<int64>(0,Progression->UnspentPoints):0;
    for(int32 Index=0;Index<ShownStats.Num()&&Index<PointHeld.Num()&&Content;++Index)
    {
        DevPanelSetText(PointNames[Index],LDHUD::ContentName(Content,ShownStats[Index].ToString()));
        DevPanelSetText(PointHeld[Index],bProjected?FString::Printf(TEXT("%d 点"),LDHUD::StatPointsOf(*Progression,ShownStats[Index])):FString(DevPanelSyncing));
    }
    DevPanelSetText(DailyPickText,DailyPick>0
        ?FString::Printf(TEXT("已选 %s，再选一个"),LDTerms::DailyName(ELDDailyModifier(DailyPick)))
        :FString(TEXT("先点第一个，再点第二个")));
}

void ULDDevTestPanel::ShowFeedback(const FString& Text,const FLinearColor& Color)
{
    Feedback=Text;
    DevPanelSetText(FeedbackLine,Text);
    if(FeedbackLine){FeedbackLine->SetColorAndOpacity(Color);}
}

void ULDDevTestPanel::ShowFeedback(const FString& Text)
{
    ShowFeedback(Text,DevPanelSecondary);
}

bool ULDDevTestPanel::Send(ELDDevTestOp Op,int64 Amount,FName Definition,uint8 SlotIndex,uint8 Stat)
{
    if(!Submit){ShowFeedback(TEXT("测试命令通道不可用"),DevPanelWarning);return false;}
    // A Listen Host answers inside Submit, so "sent" is shown first and the authority's answer replaces it.
    ShowFeedback(FString::Printf(TEXT("%s 已发送"),LDDevTest::OpLabel(Op)));
    ELDGrowthReason Reason=ELDGrowthReason::None;
    const uint64 Request=Submit(Op,Amount,Reason,Definition,SlotIndex,Stat);
    LastRequest=Request;
    if(Request==0)
    {
        ShowFeedback(FString::Printf(TEXT("%s 没有发送（%s）"),LDDevTest::OpLabel(Op),LDGrowthWire::ReasonName(Reason)),DevPanelWarning);
        return false;
    }
    return true;
}

bool ULDDevTestPanel::SendAmount(ELDDevTestOp Op,const FString& Text)
{
    int64 Amount=0;
    if(!LDDevTest::ParseAmount(Text,Amount))
    {
        ShowFeedback(FString::Printf(TEXT("%s：请输入正整数（最多 18 位）"),LDDevTest::OpLabel(Op)),DevPanelWarning);
        return false;
    }
    return Send(Op,Amount);
}

bool ULDDevTestPanel::SendStat(int32 FieldIndex,const FString& Text)
{
    const TConstArrayView<LDDevTest::FStatField> Fields=LDDevTest::StatFields();
    if(!Fields.IsValidIndex(FieldIndex)){return false;}
    const LDDevTest::FStatField& Field=Fields[FieldIndex];
    int64 Amount=0;
    if(!LDDevTest::ParseScaled(Text,Field.Decimals,Amount))
    {
        ShowFeedback(FString::Printf(TEXT("%s：请输入不小于 0 的数%s"),*LDDevPanel::StatLabel(Field),Field.Decimals?TEXT("，最多两位小数"):TEXT("，只能是整数")),DevPanelWarning);
        return false;
    }
    return Send(ELDDevTestOp::SetAttribute,Amount,NAME_None,0,Field.Stat);
}

void ULDDevTestPanel::HandleResult(const FLDDevTestResult& Result)
{
    const bool bApplied=Result.Status==ELDAdmissionStatus::Final&&Result.bHasReceipt&&Result.Receipt.Header.Outcome==ELDReceiptOutcome::Applied;
    const bool bRefused=Result.Status==ELDAdmissionStatus::AdmissionRejected
        ||(Result.Status==ELDAdmissionStatus::Final&&Result.bHasReceipt&&!bApplied);
    ShowFeedback(LDDevPanel::ResultLine(Result),bApplied?DevPanelApplied:bRefused?DevPanelWarning:DevPanelSecondary);
    if(bLoadSending){LoadEarly.Add(Result);return;}
    // Only the replay's own request, in its final or refused state, moves the replay.
    if(LoadSent==0||LoadRequest==0||Result.RequestId!=LoadRequest||(!bApplied&&!bRefused)){return;}
    LoadRequest=0;
    if(bRefused)
    {
        // An install may wait for a card later in the list; stop once every waiting install was refused in a row.
        const int32 Waiting=1+Algo::CountIf(LoadSteps,[](const FLoadStep& Step){return Step.bRetry;});
        if(!LoadCurrent.bRetry||LoadDeferred>=Waiting){StopLoad(LDDevPanel::ResultLine(Result));return;}
        ++LoadDeferred;
        LoadSteps.Add(LoadCurrent);
        bLoadStepDue=true;
        return;
    }
    if(!bApplied){return;}
    LoadDeferred=0;
    if(LoadSteps.IsEmpty())
    {
        ShowFeedback(FString::Printf(TEXT("构筑已读取（%d 步）"),LoadSent),DevPanelApplied);
        LoadSent=0;
        return;
    }
    ShowFeedback(FString::Printf(TEXT("读取构筑 %d/%d"),LoadSent,LoadSent+LoadSteps.Num()),DevPanelSecondary);
    bLoadStepDue=true;
}

uint64 ULDDevTestPanel::ComputeAvailable() const
{
    uint64 Mask=0;
    int32 Bit=0;
    for(const FRow& Entry:Rows)
    {
        if(!Entry.Available){continue;}
        if(Bit<64&&Entry.Available()){Mask|=uint64(1)<<Bit;}
        ++Bit;
    }
    return Mask;
}

void ULDDevTestPanel::SetLevel(const FString& Text)
{
    int64 Level=0;
    if(!LDDevTest::ParseAmount(Text,Level)){ShowFeedback(TEXT("设置等级：请输入目标等级"),DevPanelWarning);return;}
    if(!ShownView.bValid){ShowFeedback(TEXT("设置等级：等级同步中"),DevPanelWarning);return;}
    int64 XP=0;
    if(!LDDevPanel::LevelXPNeeded(XPThresholds,ShownView.CumulativeXP,int32(FMath::Min<int64>(Level,MAX_int32)),XP))
    {
        ShowFeedback(FString::Printf(TEXT("设置等级：只能升到当前等级以上、最高 %d 级（降级先重置到开局）"),XPThresholds.Num()),DevPanelWarning);
        return;
    }
    Send(ELDDevTestOp::GrantExperience,XP);
}

void ULDDevTestPanel::SaveBuild(int32 Index)
{
    if(!ShownView.bValid){ShowFeedback(TEXT("保存构筑：构筑同步中"),DevPanelWarning);return;}
    if(!GConfig){ShowFeedback(TEXT("保存构筑：本机配置不可用"),DevPanelWarning);return;}
    int64 Earned=0;
    if(!ShownContent||LDProgression::EarnedPoints(*ShownContent,ShownView.Level,ShownView.CumulativeXP,Earned)!=ELDGrowthReason::None)
    {
        ShowFeedback(TEXT("保存构筑：无法计算等级点数"),DevPanelWarning);
        return;
    }
    GConfig->SetString(DevPanelConfigSection,*FString::Printf(TEXT("Build%d"),Index),*LDDevPanel::EncodeBuild(LDDevPanel::CaptureBuild(ShownView,Earned)),GGameIni);
    GConfig->Flush(false,GGameIni);
    RefreshSavedBuilds();
    ShowFeedback(FString::Printf(TEXT("构筑已保存到存档 %d"),Index+1),DevPanelApplied);
}

void ULDDevTestPanel::LoadBuild(int32 Index)
{
    if(LoadSent>0||!LoadSteps.IsEmpty()){ShowFeedback(TEXT("读取构筑：上一次读取还没完成"),DevPanelWarning);return;}
    if(!ShownView.bValid){ShowFeedback(TEXT("读取构筑：构筑同步中"),DevPanelWarning);return;}
    FString Saved;
    LDDevPanel::FSavedBuild Build;
    if(!GConfig||!GConfig->GetString(DevPanelConfigSection,*FString::Printf(TEXT("Build%d"),Index),Saved,GGameIni)||Saved.IsEmpty())
    {
        ShowFeedback(FString::Printf(TEXT("存档 %d 是空的"),Index+1),DevPanelWarning);
        return;
    }
    if(!LDDevPanel::DecodeBuild(Saved,Build)){ShowFeedback(FString::Printf(TEXT("存档 %d 无法读取，请重新保存"),Index+1),DevPanelWarning);return;}
    // Reset first, then the same commands a tester would click, one applied result at a time.
    auto Add=[this](TFunction<bool()> Run,bool bRetry=false){FLoadStep Step;Step.Run=MoveTemp(Run);Step.bRetry=bRetry;LoadSteps.Add(MoveTemp(Step));};
    Add([this](){return Send(ELDDevTestOp::ResetToMatchStart);});
    if(Build.XP>0){Add([this,XP=Build.XP](){return Send(ELDDevTestOp::GrantExperience,XP);});}
    // The net points beyond the level's (a reset clears awards and shop spending) before the allocations.
    if(Build.ExtraPoints!=0){Add([this,Points=Build.ExtraPoints](){return Send(ELDDevTestOp::GrantTestPoints,Points);});}
    for(const auto& Skill:Build.Skills){Add([this,Skill](){return Send(ELDDevTestOp::SetSkill,Skill.bNonAttack?2:1,Skill.Id,Skill.Slot);});}
    for(const auto& Card:Build.Installed)
    {
        Add([this,Card](){return Send(ELDDevTestOp::InstallCard,int64(Card.Element)+8*int64(Card.Pick),Card.Id,Card.Place);},true);
    }
    TMap<FName,int32> Library;
    for(const FName& Card:Build.Library){++Library.FindOrAdd(Card);}
    for(const auto& Card:Library)
    {
        // DevGrantCard takes at most 20 copies a command.
        for(int32 Left=Card.Value;Left>0;Left-=20){Add([this,Id=Card.Key,Copies=FMath::Min(20,Left)](){return Send(ELDDevTestOp::GrantCard,Copies,Id);});}
    }
    for(const auto& Stat:Build.Stats){Add([this,Stat](){return Send(ELDDevTestOp::AllocatePoints,Stat.Value,Stat.Key);});}
    LoadSent=0;
    LoadDeferred=0;
    LoadRequest=0;
    LoadGeneration=ShownView.Generation;
    LoadLife=ShownView.Life;
    bLoadStepDue=true;
    ShowFeedback(FString::Printf(TEXT("读取存档 %d：共 %d 步"),Index+1,LoadSteps.Num()),DevPanelSecondary);
}

void ULDDevTestPanel::StopLoad(const FString& Why)
{
    const int32 Total=LoadSent+LoadSteps.Num();
    ShowFeedback(FString::Printf(TEXT("读取构筑停在第 %d/%d 步：%s"),LoadSent,Total,*Why),DevPanelWarning);
    LoadSteps.Reset();
    LoadSent=0;
    LoadDeferred=0;
    LoadRequest=0;
    bLoadStepDue=false;
}

void ULDDevTestPanel::RefreshSavedBuilds()
{
    for(int32 Index=0;Index<SavedBuildTexts.Num();++Index)
    {
        FString Saved;
        LDDevPanel::FSavedBuild Build;
        FString Line=FString::Printf(TEXT("存档 %d · 空"),Index+1);
        if(GConfig&&GConfig->GetString(DevPanelConfigSection,*FString::Printf(TEXT("Build%d"),Index),Saved,GGameIni)&&!Saved.IsEmpty())
        {
            Line=LDDevPanel::DecodeBuild(Saved,Build)
                ?FString::Printf(TEXT("存档 %d · %s %lld · 技能 %d · 卡 %d"),Index+1,LDTerms::Experience,Build.XP,Build.Skills.Num(),Build.Installed.Num()+Build.Library.Num())
                :FString::Printf(TEXT("存档 %d · 无法读取"),Index+1);
        }
        DevPanelSetText(SavedBuildTexts[Index].Get(),Line);
    }
}
