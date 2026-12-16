#include "UI/LDDevTestPanel.h"
#include "Development/LDBreakoutPresets.h"
#include "Development/LDProgressionRules.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDBuildBlueprint.h"
#include "Framework/LDPacingTypes.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Framework/LDGameState.h"
#include "Region/LDMapRegistry.h"
#include "UI/LDHUD.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDHUDModel.h"
#include "UI/LDWorkshop.h"
#include "UI/LDTerms.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDUIFonts.h"
#include "Character/LDHitFeel.h"
#include "Engine/World.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Misc/Paths.h"
#include "Framework/Application/SlateApplication.h"

namespace
{
const FLinearColor Bright(.92f,.95f,.97f), Secondary(.73f,.81f,.86f), DevPanelAccent(1.f,.82f,.4f);
constexpr int32 ResearchCardsPerPage=4;
void SetText(UTextBlock* Label,const FString& Value)
{
    if(Label&&Label->GetText().ToString()!=Value){Label->SetText(FText::FromString(Value));}
}
void ResearchShow(UWidget* Widget,bool bShow)
{
    if(Widget){Widget->SetVisibility(bShow?ESlateVisibility::Visible:ESlateVisibility::Collapsed);}
}
const TCHAR* Unit(const LDDevTest::FStatField& Field)
{
    // Whole-centimetre fields are entered in metres (two decimals); SendStat scales them back to centimetres.
    if(Field.Decimals==0){return TEXT("米");}
    if(Field.Stat==uint8(ELDDemoBonusStat::CritChanceBonusRatio)){return TEXT("百分点");}
    if(Field.Stat==uint8(ELDDemoBonusStat::AttackSpeedBonusRatio)||Field.Stat==uint8(ELDDemoBonusStat::MoveSpeedBonusRatio)){return TEXT("% 基础值");}
    return TEXT("点");
}
FString MapIdentity(const UWorld* World){return World?UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()):FString();}
bool CounterFact(int32 I)
{
    const auto F=ELDBlueprintFact(I);
    return F==ELDBlueprintFact::BasicAttacks||F==ELDBlueprintFact::AbilityCasts||F==ELDBlueprintFact::Triggers||F==ELDBlueprintFact::Rejections;
}
const TCHAR* const FactNames[]={TEXT("造成伤害"),TEXT("对参赛者伤害"),TEXT("承受伤害"),TEXT("护盾吸收"),TEXT("生命损失"),
    TEXT("有效治疗"),TEXT("获得护盾"),TEXT("普攻释放"),TEXT("技能释放"),TEXT("自然恢复"),TEXT("伤害削减"),TEXT("卡牌触发"),TEXT("行动拒绝")};
static_assert(UE_ARRAY_COUNT(FactNames)==int32(ELDBlueprintFact::Count));
FString FactValue(int32 I,int64 Value){return CounterFact(I)?FString::Printf(TEXT("%lld"),Value):FString::Printf(TEXT("%.2f"),double(Value)/100.);}
}

FString LDDevPanel::StatusLine(const FLDProgressionView* P)
{
    return P&&P->bValid?FString::Printf(TEXT("等级 %d · %s %lld · %s"),int32(P->Level),LDTerms::Experience,P->CumulativeXP,*LDTerms::UnspentPoints(P->UnspentPoints)):FString(TEXT("等级 同步中"));
}
FString LDDevPanel::StatLabel(const LDDevTest::FStatField& Field)
{
    FLDCombatAttributeRowView Probe;Probe.Attribute=Field.Attribute;
    return FString::Printf(TEXT("%s（%s）"),*LDHUD::AttributeRow(Probe).Name,Unit(Field));
}
FString LDDevPanel::AttributeLine(const FLDCombatOwnerView* Combat,uint8 Attribute)
{
    const auto* Row=Combat?Combat->Attributes.FindByPredicate([Attribute](const FLDCombatAttributeRowView& R){return R.Attribute==Attribute;}):nullptr;
    if(!Row){return TEXT("同步中");}
    const auto View=LDHUD::AttributeRow(*Row);
    return View.Breakdown.IsEmpty()?TEXT("当前 ")+View.Final:FString::Printf(TEXT("当前 %s（%s）"),*View.Final,*View.Breakdown);
}
FString LDDevPanel::CooldownRemaining(int64 ReadyAtMs,bool bClock,int64 NowMs)
{
    return bClock?FString::Printf(TEXT("%.2fs"),FMath::Max<int64>(0,ReadyAtMs-NowMs)/1000.):FString(TEXT("同步中"));
}
bool LDDevPanel::CaptureDraft(const FLDResearchBuild& Sample,FLDResearchBuild& Draft,FString& Error)
{
    if(!LDResearch::Shape(Sample))
    {
        Error=Sample.Cards.Num()>LDResearch::MaxCards
            ?TEXT("本人背包超过 128 张，无法载入草稿；原草稿未改变。")
            :TEXT("本人构筑不符合草稿格式；原草稿未改变。");
        return false;
    }
    Draft=Sample;Error.Reset();return true;
}
FString LDDevPanel::ResultLine(const FLDDevTestResult& R)
{
    if(R.Status==ELDAdmissionStatus::AdmissionRejected)
    {return FString::Printf(TEXT("请求被拒绝（%s）%s"),LDGrowthWire::ReasonName(LDGrowthWire::Reason(R.Reason)),R.Detail.IsEmpty()?TEXT(""):*(TEXT("：")+R.Detail));}
    if(R.Status!=ELDAdmissionStatus::Final||!R.bHasReceipt){return FString::Printf(TEXT("已受理，等待提交（请求 %llu）"),R.RequestId);}
    if(R.Receipt.Header.Outcome==ELDReceiptOutcome::Applied){return FString::Printf(TEXT("%s 已生效"),LDDevTest::OpLabel(R.Receipt.Op));}
    return FString::Printf(TEXT("%s 被拒绝（%s）%s"),LDDevTest::OpLabel(R.Receipt.Op),LDGrowthWire::ReasonName(LDGrowthWire::Reason(R.Receipt.Header.Reason)),
        R.Receipt.Detail.IsEmpty()?TEXT(""):*(TEXT("：")+R.Receipt.Detail));
}
TSharedRef<SWidget> ULDDevTestPicker::RebuildWidget()
{
    InitFont(LDUIFonts::Font(LDUIFonts::ERole::Body,LDHUDStyle::TypeBody));InitForegroundColor(LDBroadcast::Ink);
    return Super::RebuildWidget();
}

TSharedRef<SWidget> ULDDevTestPanel::RebuildWidget()
{
    if(MainPanel){return Super::RebuildWidget();}
    auto Text=[this](const FString& Value,int32 Size=16,bool Wrap=false)
    {
        auto* W=LDWidgets::Text(WidgetTree,Value,Size);W->SetColorAndOpacity(Secondary);W->SetAutoWrapText(Wrap);return W;
    };
    auto Row=[this](UVerticalBox* Parent)
    {
        auto* W=WidgetTree->ConstructWidget<UHorizontalBox>();Parent->AddChildToVerticalBox(W)->SetPadding(FMargin(0,0,0,5));return W;
    };
    auto Button=[this](UHorizontalBox* Parent,const FString& Label,TFunction<void()> Action,FName Name=NAME_None)
    {
        auto* W=LDWidgets::Button(WidgetTree,Label,MoveTemp(Action),false,Name);
        auto Style=W->GetStyle();Style.NormalPadding=FMargin(12,6);Style.PressedPadding=Style.NormalPadding;W->SetStyle(Style);
        auto* S=Parent->AddChildToHorizontalBox(W);S->SetPadding(FMargin(0,0,8,0));S->SetVerticalAlignment(VAlign_Center);return W;
    };
    auto Picker=[this]()
    {
        auto* W=WidgetTree->ConstructWidget<ULDDevTestPicker>();
        const FSlateColorBrush Base(LDBroadcast::Grey),Hover(LDBroadcast::White),Selected(LDBroadcast::Orange);
        auto Style=W->GetWidgetStyle();Style.ComboButtonStyle.ButtonStyle.SetNormal(Base).SetHovered(Hover).SetPressed(Selected);
        Style.ComboButtonStyle.MenuBorderBrush=Base;W->SetWidgetStyle(Style);
        auto Items=W->GetItemStyle();Items.SetEvenRowBackgroundBrush(Base).SetOddRowBackgroundBrush(Base);
        Items.SetEvenRowBackgroundHoveredBrush(Hover).SetOddRowBackgroundHoveredBrush(Hover);
        Items.SetActiveBrush(Selected).SetInactiveBrush(Selected).SetActiveHoveredBrush(Selected).SetInactiveHoveredBrush(Selected);
        Items.SetTextColor(LDBroadcast::Ink).SetSelectedTextColor(LDBroadcast::Ink);W->SetItemStyle(Items);return W;
    };
    auto Field=[this](const FString& Initial,FName Name=NAME_None)
    {
        auto* W=WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(),Name);
        W->SetText(FText::FromString(Initial));W->SetClearKeyboardFocusOnCommit(false);
        auto Style=W->GetWidgetStyle();Style.TextStyle.SetFont(LDUIFonts::Font(LDUIFonts::ERole::Body,16));Style.Padding=FMargin(8,5);
        W->SetWidgetStyle(Style);W->SetForegroundColor(LDBroadcast::Ink);W->SetMinDesiredWidth(90);return W;
    };
    auto Heading=[&](UVerticalBox* Parent,const FString& Value)
    {
        auto* W=Text(Value,17);W->SetColorAndOpacity(DevPanelAccent);Parent->AddChildToVerticalBox(W)->SetPadding(FMargin(0,6,0,6));
    };
    auto Note=[&](UVerticalBox* Parent,const FString& Value)
    {Parent->AddChildToVerticalBox(Text(Value,14,true))->SetPadding(FMargin(0,4,0,8));};
    auto FeelControls=[&](UVerticalBox* Parent,bool bPractice)
    {
        Heading(Parent,TEXT("本机打击感 · 不写入游戏数值"));
        auto* Pick=Picker();Pick->Rename(bPractice?TEXT("PracticeFeelPicker"):TEXT("ResearchFeelPicker"),WidgetTree);
        for(const auto& F:LDHitFeel::Fields()){Pick->AddOption(FString(F.Section)+TEXT(" · ")+F.Label);}
        Pick->SetSelectedIndex(0);Parent->AddChildToVerticalBox(Pick);
        auto* Line=Row(Parent);auto* Value=Text(TEXT(""));Line->AddChildToHorizontalBox(Value)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        if(bPractice){PracticeFeelPicker=Pick;PracticeFeelValue=Value;}else{FeelPicker=Pick;FeelValue=Value;}
        Button(Line,TEXT("−"),[this,Pick](){LDHitFeel::Step(Pick->GetSelectedIndex(),-1);PresentFeel();},
            bPractice?FName(TEXT("PracticeFeelDecrease")):NAME_None);
        Button(Line,TEXT("+"),[this,Pick](){LDHitFeel::Step(Pick->GetSelectedIndex(),1);PresentFeel();},
            bPractice?FName(TEXT("PracticeFeelIncrease")):NAME_None);
        Line=Row(Parent);
        Button(Line,TEXT("恢复打击感初值"),[this](){LDHitFeel::ResetAll();PresentFeel();},bPractice?FName(TEXT("PracticeFeelReset")):NAME_None);
        Button(Line,TEXT("复制调参"),[]()
        {
            FString Out;const auto Fields=LDHitFeel::Fields();
            for(int32 I=0;I<Fields.Num();++I){Out+=FString::Printf(TEXT("%s = %.4g\n"),Fields[I].ConsoleName,LDHitFeel::Value(I));}
            FPlatformApplicationMisc::ClipboardCopy(*Out);
        },bPractice?FName(TEXT("PracticeFeelCopy")):NAME_None);
    };

    auto* Root=WidgetTree->ConstructWidget<UVerticalBox>();
    auto* Top=Row(Root);
    auto* Title=Text(TEXT("研究工作台"),25);Title->SetColorAndOpacity(Bright);
    auto* Scope=Text(TEXT("仅测试房间"),16);Scope->SetColorAndOpacity(LDBroadcast::Orange);
    auto* ScopeSlot=Top->AddChildToHorizontalBox(Scope);ScopeSlot->SetVerticalAlignment(VAlign_Center);ScopeSlot->SetPadding(FMargin(0,0,18,0));
    Top->AddChildToHorizontalBox(Title)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    Button(Top,TEXT("关闭 · Ctrl+回车"),[this](){ClosePanel();},TEXT("DevTestClose"));
    StatusText=Text(TEXT("等级 同步中"));Root->AddChildToVerticalBox(StatusText);
    auto* Quick=Row(Root);
    auto* Unlimited=Button(Quick,TEXT("无限技能：关"),[this]()
    {
        if(const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){Send(ELDDevTestOp::SetNoCooldown,PC->CombatView.bUnlimitedSkills?0:1);}
    },TEXT("DevTestNoCooldown"));
    NoCooldownLabel=CastChecked<UTextBlock>(Unlimited->GetContent());
    ReturnFromPracticeButton=Button(Quick,TEXT("全员返回房间"),[this]()
    {if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->ReturnFromPractice();}},TEXT("VFXTestReturnToLobby"));

    VFXSection=WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(),TEXT("VFXPracticeSection"));Root->AddChildToVerticalBox(VFXSection);
    Heading(VFXSection,TEXT("后街练功场 · 更多练习控制（三个常用开关在屏幕顶部）"));
    {
        auto* Line=Row(VFXSection);auto* Points=Field(TEXT("1"),TEXT("VFXTestPointAmount"));Line->AddChildToHorizontalBox(Points);
        Button(Line,TEXT("给予属性点"),[this,Points](){SendAmount(ELDDevTestOp::GrantTestPoints,Points->GetText().ToString());},TEXT("VFXTestGrantPoints"));
        SkillPicker=Picker();SkillPicker->Rename(TEXT("VFXTestSkillPicker"),WidgetTree);
        Line->AddChildToHorizontalBox(SkillPicker)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        auto* AttackMode=Picker();
        for(const TCHAR* T:{TEXT("保留模式"),TEXT("攻击"),TEXT("非攻击")}){AttackMode->AddOption(T);}
        AttackMode->SetSelectedIndex(0);Line->AddChildToHorizontalBox(AttackMode);
        Button(Line,TEXT("装备技能"),[this,AttackMode]()
        {
            const int32 I=SkillPicker->GetSelectedIndex();
            if(!SkillOptions.IsValidIndex(I)){ShowFeedback(TEXT("先选择技能。"));return;}
            Send(ELDDevTestOp::SetSkill,AttackMode->GetSelectedIndex(),SkillOptions[I].Value,SkillOptions[I].Key);
        },TEXT("VFXTestEquipSkill"));
        Line=Row(VFXSection);CardPicker=Picker();CardPicker->Rename(TEXT("VFXTestCardPicker"),WidgetTree);
        Line->AddChildToHorizontalBox(CardPicker)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        Button(Line,TEXT("给予一张"),[this]()
        {const int32 I=CardPicker->GetSelectedIndex();if(CardOptions.IsValidIndex(I)){Send(ELDDevTestOp::GrantCard,1,CardOptions[I]);}},TEXT("VFXTestGrantCard"));
        Button(Line,TEXT("打开构筑页"),[this]()
        {if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());PC&&PC->HUDUI){PC->HUDUI->ToggleWorkshop();}},TEXT("VFXTestOpenBuild"));
        Line=Row(VFXSection);auto* Place=Picker();auto* Element=Picker();auto* PickSkill=Picker();
        for(const TCHAR* T:{TEXT("Q"),TEXT("W"),TEXT("E"),TEXT("冲刺"),TEXT("身体")}){Place->AddOption(T);}
        for(const TCHAR* T:{TEXT("默认元素"),TEXT("火"),TEXT("水"),TEXT("电"),TEXT("冰"),TEXT("腐")}){Element->AddOption(T);}
        for(const TCHAR* T:{TEXT("默认技能"),TEXT("选 Q"),TEXT("选 W"),TEXT("选 E")}){PickSkill->AddOption(T);}
        for(auto* W:{Place,Element,PickSkill}){W->SetSelectedIndex(0);Line->AddChildToHorizontalBox(W);}
        Button(Line,TEXT("直接装卡"),[this,Place,Element,PickSkill]()
        {
            const int32 I=CardPicker->GetSelectedIndex();
            if(!CardOptions.IsValidIndex(I)){ShowFeedback(TEXT("先选择卡牌。"));return;}
            Send(ELDDevTestOp::InstallCard,Element->GetSelectedIndex()+8*PickSkill->GetSelectedIndex(),CardOptions[I],uint8(Place->GetSelectedIndex()));
        },TEXT("VFXTestInstallCard"));
        Button(Line,TEXT("清空卡牌"),[this](){Send(ELDDevTestOp::ClearCards);},TEXT("VFXTestClearCards"));
        Line=Row(VFXSection);DummyHealthState=Text(TEXT("假人生命"));Line->AddChildToHorizontalBox(DummyHealthState);
        DummyHealthButton=Button(Line,TEXT("切换无限生命"),[this]()
        {if(const auto* S=GetWorld()->GetGameState<ALDGameState>()){Send(ELDDevTestOp::SetDummyInfiniteHealth,S->DemoLobby.bVFXDummyInfiniteHealth?0:1);}},TEXT("VFXTestToggleDummyHealth"));
        FeelControls(VFXSection,true);
    }

#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    FullControls.Add(Button(Quick,TEXT("补满资源"),[this](){Send(ELDDevTestOp::RefillResources);},TEXT("DevTestRefill")));
    FullControls.Add(Button(Quick,TEXT("重置冷却"),[this](){Send(ELDDevTestOp::ResetCooldowns);},TEXT("DevTestCooldowns")));
    FullControls.Add(Button(Quick,TEXT("停止当前动作"),[this]()
    {
        if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()))
        {
            FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::Cleared);
            PC->StopCombatAndOrders();ShowFeedback(TEXT("已发送停止意图；已释放效果继续结算。"));
        }
    },TEXT("ResearchStopAction")));
    auto* Breakouts=Picker();Breakouts->Rename(TEXT("ResearchBreakoutPicker"),WidgetTree);
    for(const auto& P:LDBreakoutPresets::All()){Breakouts->AddOption(P.Label);}
    Breakouts->SetSelectedIndex(0);Quick->AddChildToHorizontalBox(Breakouts)->SetPadding(FMargin(8,0));
    FullControls.Add(Breakouts);
    auto* ApplyBreakout=Button(Quick,TEXT("替换为样板"),[this,Breakouts]()
    {
        const auto Presets=LDBreakoutPresets::All();const int32 I=Breakouts->GetSelectedIndex();
        if(Presets.IsValidIndex(I)){Send(ELDDevTestOp::ApplyBreakoutPreset,0,FName(Presets[I].Id));}
        else{ShowFeedback(TEXT("先选择质变样板。"));}
    },TEXT("ResearchApplyBreakout"));
    ApplyBreakout->SetToolTipText(FText::FromString(TEXT("用所选质变样板替换本人构筑；原子草稿仍在构筑页。")));
    FullControls.Add(ApplyBreakout);
    auto* Research=WidgetTree->ConstructWidget<UVerticalBox>();ResearchBody=Research;Root->AddChildToVerticalBox(Research);
    auto* Nav=Row(Research);
    const TCHAR* Names[]={TEXT("战斗"),TEXT("构筑"),TEXT("场景"),TEXT("节奏"),TEXT("AI 对手"),TEXT("遥测")};
    for(int32 I=0;I<6;++I)
    {
        auto* Tab=Button(Nav,Names[I],[this,I](){ShowPage(I);},FName(*FString::Printf(TEXT("ResearchTab%d"),I)));
        Tabs.Add(Tab);
    }
    PageTitle=Text(TEXT(""));PageTitle->SetColorAndOpacity(DevPanelAccent);Research->AddChildToVerticalBox(PageTitle)->SetPadding(FMargin(0,0,0,8));
    Pages=WidgetTree->ConstructWidget<UWidgetSwitcher>(UWidgetSwitcher::StaticClass(),TEXT("ResearchPages"));
    auto* PageSize=WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),TEXT("ResearchPageArea"));
    PageSize->SetHeightOverride(680);PageSize->SetClipping(EWidgetClipping::ClipToBounds);
    PageSize->SetContent(Pages);Research->AddChildToVerticalBox(PageSize);
    TArray<UVerticalBox*> Left,Right;
    for(int32 I=0;I<6;++I)
    {
        auto* Columns=WidgetTree->ConstructWidget<UHorizontalBox>();Pages->AddChild(Columns);
        for(int32 C=0;C<2;++C)
        {
            auto* Column=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* S=Columns->AddChildToHorizontalBox(Column);S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));S->SetPadding(FMargin(C?18:0,0,C?0:18,0));
            (C?Right:Left).Add(Column);
        }
    }
    {
        auto* L=Left[0];auto* R=Right[0];Heading(L,TEXT("本人战斗状态"));
        CombatDetails=Text(TEXT("等待本人战斗投影"),15);CombatDetails->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);L->AddChildToVerticalBox(CombatDetails);
        auto* Line=Row(L);
        Button(Line,TEXT("和平：开"),[this](){Send(ELDDevTestOp::SetPeaceful,1);});
        Button(Line,TEXT("和平：关"),[this](){Send(ELDDevTestOp::SetPeaceful,0);});
        Button(Line,TEXT("生命不减：开"),[this](){Send(ELDDevTestOp::SetInvulnerable,1);});
        Button(Line,TEXT("生命不减：关"),[this](){Send(ELDDevTestOp::SetInvulnerable,0);});
        Line=Row(L);
        Button(Line,TEXT("立即阵亡"),[this](){Send(ELDDevTestOp::KillSelf);});
        Button(Line,TEXT("立即复活"),[this](){Send(ELDDevTestOp::Revive);});
        Button(Line,TEXT("生命 25%"),[this](){Send(ELDDevTestOp::SetHealthPercent,25);});
        Button(Line,TEXT("生命 100%"),[this](){Send(ELDDevTestOp::SetHealthPercent,100);});
        Line=Row(L);auto* SelfElement=Picker();
        for(const TCHAR* T:{TEXT("火"),TEXT("水"),TEXT("电"),TEXT("冰"),TEXT("腐")}){SelfElement->AddOption(T);}
        SelfElement->SetSelectedIndex(0);Line->AddChildToHorizontalBox(SelfElement);
        Button(Line,TEXT("给本人附着"),[this,SelfElement](){Send(ELDDevTestOp::ApplyElement,SelfElement->GetSelectedIndex()+1);});
        Heading(L,TEXT("脚下地面状态"));
        const TCHAR* Ground[]={TEXT("水洼"),TEXT("冰面"),TEXT("火场"),TEXT("毒雾"),TEXT("电场")};
        for(int32 I=0;I<UE_ARRAY_COUNT(Ground);++I)
        {
            if(I%3==0){Line=Row(L);}
            Button(Line,Ground[I],[this,I](){Send(ELDDevTestOp::SpawnGroundState,I+1);},FName(*FString::Printf(TEXT("DevTestGround%d"),I+1)));
        }
        HostControls.Add(Button(Line,TEXT("清除全部地面"),[this](){Send(ELDDevTestOp::ClearGroundStates);}));
        Heading(R,TEXT("测试属性 · 在构筑之上叠加"));
        AttributePicker=Picker();
        for(const auto& F:LDDevTest::StatFields()){AttributePicker->AddOption(LDDevPanel::StatLabel(F));}
        AttributePicker->SetSelectedIndex(0);R->AddChildToVerticalBox(AttributePicker);
        Line=Row(R);AttributeValue=Field(TEXT("0"));Line->AddChildToHorizontalBox(AttributeValue);
        Button(Line,TEXT("设置所选属性"),[this](){SendStat(AttributePicker->GetSelectedIndex(),AttributeValue->GetText().ToString());});
        Button(Line,TEXT("清除全部"),[this](){Send(ELDDevTestOp::ClearAttributes);});
        AttributeDetails=Text(TEXT("同步中"),14,true);R->AddChildToVerticalBox(AttributeDetails);
        Note(R,TEXT("输入 0 移除该项；百分比和米按所选字段的单位输入。"));
        FeelControls(R,false);
        Note(R,TEXT("停止前摇后再应用构筑；已释放的投射物和持续效果不会被构筑切换取消。"));
    }
    {
        auto* L=Left[1];auto* R=Right[1];Heading(L,TEXT("构筑草稿 · 编辑不会立即改变角色"));
        auto* Line=Row(L);
        Button(Line,TEXT("读取本人"),[this](){Sample(true);},TEXT("ResearchReadBuild"));
        Button(Line,TEXT("空白草稿"),[this]()
        {if(Catalog){FLDProgressionState P;Draft=LDResearch::Capture(LDProgression::StartBuild(*Catalog),P);CardPage=0;RefreshDraft();}});
        Line=Row(L);Line->AddChildToHorizontalBox(Text(TEXT("等级")));
        LevelBox=Field(TEXT("1"),TEXT("ResearchLevel"));Line->AddChildToHorizontalBox(LevelBox);
        Line->AddChildToHorizontalBox(Text(TEXT(" 额外点数")));
        ExtraPointsBox=Field(TEXT("0"),TEXT("ResearchExtraPoints"));Line->AddChildToHorizontalBox(ExtraPointsBox);
        Line=Row(L);
        for(int32 I=0;I<5;++I)
        {
            auto* Stat=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* S=Line->AddChildToHorizontalBox(Stat);S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));S->SetPadding(FMargin(0,0,6,0));
            auto* Label=Text(TEXT(""),14);Label->Rename(*FString::Printf(TEXT("ResearchStat%d"),I),WidgetTree);
            Stat->AddChildToVerticalBox(Label);
            auto* Box=Field(TEXT("0"));AllocationBoxes.Add(Box);Stat->AddChildToVerticalBox(Box);
        }
        Line=Row(L);Line->AddChildToHorizontalBox(Text(TEXT("开放技能槽 ")));
        SlotCountPicker=Picker();for(int32 I=1;I<=3;++I){SlotCountPicker->AddOption(FString::FromInt(I));}
        SlotCountPicker->SetSelectedIndex(0);Line->AddChildToHorizontalBox(SlotCountPicker);
        for(int32 I=0;I<3;++I)
        {
            Line=Row(L);const TCHAR* SlotNames[]={TEXT("Q"),TEXT("W"),TEXT("E")};Line->AddChildToHorizontalBox(Text(SlotNames[I]));
            auto* Delivery=Picker();DeliveryPickers.Add(Delivery);Line->AddChildToHorizontalBox(Delivery)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            auto* Mode=Picker();Mode->AddOption(TEXT("攻击"));Mode->AddOption(TEXT("非攻击"));Mode->SetSelectedIndex(0);
            NonAttackPickers.Add(Mode);Line->AddChildToHorizontalBox(Mode);
        }
        Line=Row(L);
        Button(Line,TEXT("原子应用到本人"),[this](){ApplyDraft(false);},TEXT("ResearchApplyBuild"));
        Button(Line,TEXT("重置到开局"),[this](){Send(ELDDevTestOp::ResetToMatchStart);},TEXT("DevTestReset"));
        Line=Row(L);PresetPicker=Picker();PresetPicker->Rename(TEXT("ResearchPresetPicker"),WidgetTree);
        for(int32 I=0;I<LDResearch::PresetSlots;++I){PresetPicker->AddOption(FString::Printf(TEXT("预设 %d"),I+1));}
        PresetPicker->SetSelectedIndex(0);Line->AddChildToHorizontalBox(PresetPicker);
        Button(Line,TEXT("保存草稿＋地点"),[this](){Preset(true);},TEXT("ResearchSavePreset"));
        Button(Line,TEXT("加载到草稿"),[this](){Preset(false);},TEXT("ResearchLoadPreset"));
        Heading(R,TEXT("背包与安装目标"));
        Line=Row(R);CardSearch=Field(TEXT(""),TEXT("ResearchCardSearch"));CardSearch->SetHintText(FText::FromString(TEXT("名称或 ID")));
        Line->AddChildToHorizontalBox(CardSearch)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        Button(Line,TEXT("筛选"),[this](){FilterCards();});
        // The practice picker keeps its stable identity; a separate picker edits the research recipe.
        auto* ResearchCards=Picker();ResearchCards->Rename(TEXT("ResearchCardPicker"),WidgetTree);R->AddChildToVerticalBox(ResearchCards);
        Line=Row(R);TargetPicker=Picker();TargetPicker->Rename(TEXT("ResearchCardTarget"),WidgetTree);
        for(const TCHAR* T:{TEXT("仅入库"),TEXT("本体"),TEXT("D 位移"),TEXT("Q"),TEXT("W"),TEXT("E")}){TargetPicker->AddOption(T);}
        TargetPicker->SetSelectedIndex(0);Line->AddChildToHorizontalBox(TargetPicker);
        ElementPicker=Picker();ElementPicker->Rename(TEXT("ResearchCardElement"),WidgetTree);
        for(const TCHAR* T:{TEXT("无元素选择"),TEXT("火"),TEXT("水"),TEXT("电"),TEXT("冰"),TEXT("腐")}){ElementPicker->AddOption(T);}
        ElementPicker->SetSelectedIndex(0);Line->AddChildToHorizontalBox(ElementPicker);
        Button(Line,TEXT("加入草稿"),[this](){AddDraftCard();},TEXT("ResearchAddCard"));
        Line=Row(R);Line->AddChildToHorizontalBox(Text(TEXT("卡牌所选技能")));
        CardSkillPicker=Picker();
        for(const TCHAR* T:{TEXT("未指定"),TEXT("Q"),TEXT("W"),TEXT("E")}){CardSkillPicker->AddOption(T);}
        CardSkillPicker->SetSelectedIndex(0);Line->AddChildToHorizontalBox(CardSkillPicker);
        for(int32 I=0;I<ResearchCardsPerPage;++I)
        {
            Line=Row(R);DraftCardRows.Add(Line);auto* Label=Text(TEXT(""),14);Label->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);DraftCardLabels.Add(Label);
            Line->AddChildToHorizontalBox(Label)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            Button(Line,TEXT("移除"),[this,I]()
            {if(ReadDraft()&&Draft.Cards.IsValidIndex(CardPage*ResearchCardsPerPage+I)){Draft.Cards.RemoveAt(CardPage*ResearchCardsPerPage+I);RefreshDraft();}},
                FName(*FString::Printf(TEXT("ResearchRemoveCard%d"),I)));
        }
        Line=Row(R);
        Button(Line,TEXT("上一页"),[this](){if(ReadDraft()){CardPage=FMath::Max(0,CardPage-1);RefreshDraft();}});
        CardPageLabel=Text(TEXT(""));CardPageLabel->Rename(TEXT("ResearchCardPage"),WidgetTree);Line->AddChildToHorizontalBox(CardPageLabel);
        Button(Line,TEXT("下一页"),[this](){if(ReadDraft()){CardPage=FMath::Min(CardPage+1,FMath::Max(0,(Draft.Cards.Num()-1)/ResearchCardsPerPage));RefreshDraft();}});
        DraftDetails=Text(TEXT(""),14,true);R->AddChildToVerticalBox(DraftDetails);
        Note(R,TEXT("保留原有技能、卡牌兼容、容量与点数规则。无效组合整体拒绝，不会部分安装。"));
    }
    {
        auto* L=Left[2];auto* R=Right[2];Heading(L,TEXT("地点与快速复测"));
        SitePicker=Picker();L->AddChildToVerticalBox(SitePicker);auto* Line=Row(L);
        Button(Line,TEXT("传送到所选地点"),[this]()
        {const int32 I=SitePicker->GetSelectedIndex();if(Sites.IsValidIndex(I)){Teleport(Sites[I]);}else{ShowFeedback(TEXT("地图地点尚未注册。"));}},TEXT("ResearchTeleportSite"));
        Line=Row(L);
        Button(Line,TEXT("记忆当前位置"),[this]()
        {if(const auto* PC=GetOwningPlayer();PC&&PC->GetPawn()){Bookmark=PC->GetPawn()->GetActorLocation();bHasBookmark=true;ShowFeedback(TEXT("已记忆地点；保存预设可跨运行复用。"));}else{ShowFeedback(TEXT("本人角色尚未生成。"));}},TEXT("ResearchRememberPlace"));
        Button(Line,TEXT("返回记忆地点"),[this](){if(bHasBookmark){Teleport(Bookmark);}else{ShowFeedback(TEXT("先记忆地点或加载预设。"));}},TEXT("ResearchReturnBookmark"));
        BookmarkDetails=Text(TEXT("尚未记忆地点"),16,true);L->AddChildToVerticalBox(BookmarkDetails);
        Line=Row(L);
        Button(Line,TEXT("自由镜头 / 落地传送 · T"),[this]()
        {if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){ClosePanel();PC->ToggleDevFreeCamera();}},TEXT("DevTestFreeCamera"));
        Note(L,TEXT("WASD 平移，Q/E 升降，右键转向，Shift 加速；T 在镜头下方寻找可站立表面。传送拒绝穿墙与无支撑落点。"));
        Heading(R,TEXT("地图原生测试对象"));
        Line=Row(R);HostControls.Add(Button(Line,TEXT("刷新已清空营地"),[this](){Send(ELDDevTestOp::RefreshCamps);},TEXT("DevTestRefreshCamps")));
        Note(R,TEXT("野怪沿地图注册营地刷新；对手使用 AI 页的已注册席位。脚下水、火、冰等测试效果在战斗页。"));
        Heading(R,TEXT("场景预设的边界"));
        Note(R,TEXT("预设保存构筑配方和地点书签，加载只替换草稿；应用构筑、返回地点分别显式执行。不会声称还原随机数、野怪生命、事件或已释放效果。"));
        Note(R,TEXT("地图切换和 AI 数量沿房间开局流程配置；不在进行中的对局替换世界，不直接生成没有权威身份的参赛者。"));
    }
    {
        auto* L=Left[3];auto* R=Right[3];Heading(L,TEXT("等级、流量与阶段"));
        PacingDetails=Text(TEXT("等待公开对局时钟"),15,true);L->AddChildToVerticalBox(PacingDetails);
        auto* Line=Row(L);XPBox=Field(TEXT("1"),TEXT("DevTestXPAmount"));Line->AddChildToHorizontalBox(XPBox);
        Button(Line,TEXT("给予流量"),[this](){SendAmount(ELDDevTestOp::GrantExperience,XPBox->GetText().ToString());},TEXT("DevTestXP"));
        Line=Row(L);MomentumBox=Field(TEXT("0"),TEXT("DevTestMomentumAmount"));Line->AddChildToHorizontalBox(MomentumBox);
        Button(Line,TEXT("设置劲"),[this]()
        {int64 N=0;if(LDDevTest::ParseScaled(MomentumBox->GetText().ToString(),0,N)){Send(ELDDevTestOp::SetMomentum,N);}else{ShowFeedback(TEXT("劲需要不小于 0 的整数。"));}});
        Line=Row(L);
        HostControls.Add(Button(Line,TEXT("跳过准备"),[this](){Send(ELDDevTestOp::SkipPreparation);},TEXT("DevTestSkipPreparation")));
        HostControls.Add(Button(Line,TEXT("提前开圈"),[this](){Send(ELDDevTestOp::OpenCapture);},TEXT("DevTestOpenCapture")));
        Line=Row(L);
        HostControls.Add(Button(Line,TEXT("暂停阶段倒计时"),[this](){Send(ELDDevTestOp::SetCountdownPaused,1);},TEXT("DevTestPauseCountdown")));
        HostControls.Add(Button(Line,TEXT("恢复"),[this](){Send(ELDDevTestOp::SetCountdownPaused,0);},TEXT("DevTestResumeCountdown")));
        Line=Row(L);
        HostControls.Add(Button(Line,TEXT("前进 30 秒"),[this](){Send(ELDDevTestOp::AdvanceCountdown,30);}));
        HostControls.Add(Button(Line,TEXT("跳到阶段末"),[this](){Send(ELDDevTestOp::AdvanceCountdown,3600);},TEXT("DevTestAdvanceCountdown")));
        HostControls.Add(Button(Line,TEXT("直接结算"),[this](){Send(ELDDevTestOp::DecideMatch);},TEXT("DevTestDecideMatch")));
        Heading(R,TEXT("整局模拟速度 · 只限房主"));
        Line=Row(R);
        for(int64 Speed:{25,50,100,200})
        {HostControls.Add(Button(Line,FString::Printf(TEXT("%.2f×"),double(Speed)/100.),[this,Speed](){ResearchCommand(ELDDevTestOp::SetResearchSpeed,Speed);}));}
        Note(R,TEXT("模拟速度同时影响角色、战斗、冷却与权威时钟；暂停阶段倒计时不暂停战斗。没有 0×，避免无法恢复。"));
        Heading(R,TEXT("热点 · 固定一个，不投票"));
        int32 I=0;
        for(int32 Id=1;Id<=LDPacing::DailyModifiers;++Id)
        {
            if(!LDPacing::DailyLive(ELDDailyModifier(Id))){continue;}
            if(I++%3==0){Line=Row(R);}
            HostControls.Add(Button(Line,LDTerms::DailyName(ELDDailyModifier(Id)),[this,Id](){Send(ELDDevTestOp::SetDailyPreset,Id);}));
        }
        Line=Row(R);HostControls.Add(Button(Line,TEXT("恢复投票"),[this](){Send(ELDDevTestOp::SetDailyPreset,0);}));
    }
    {
        auto* L=Left[4];auto* R=Right[4];Heading(L,TEXT("本局已注册 AI"));
        AIPicker=Picker();L->AddChildToVerticalBox(AIPicker);auto* Line=Row(L);
        HostControls.Add(Button(Line,TEXT("暂停决策与订单"),[this](){ResearchCommand(ELDDevTestOp::SetResearchAIPaused,1,SelectedAI());},TEXT("ResearchPauseAI")));
        HostControls.Add(Button(Line,TEXT("恢复策略"),[this](){ResearchCommand(ELDDevTestOp::SetResearchAIPaused,0,SelectedAI());},TEXT("ResearchResumeAI")));
        Line=Row(L);
        HostControls.Add(Button(Line,TEXT("召到本人附近"),[this](){ResearchCommand(ELDDevTestOp::BringResearchAI,0,SelectedAI());},TEXT("ResearchBringAI")));
        HostControls.Add(Button(Line,TEXT("应用构筑页草稿"),[this](){ApplyDraft(true);},TEXT("ResearchApplyAI")));
        Note(L,TEXT("席位来自公开名单，服务器再次验证 AI 身份与房主权限。暂停停止决策、移动和前摇，不撤销已释放效果。"));
        Heading(R,TEXT("受控对手实验"));
        Note(R,TEXT("暂停对手 → 应用构筑 → 召到附近 → 复测。恢复时继续使用原有公平策略，不读取玩家隐藏构筑与视野外坐标。"));
        Note(R,TEXT("AI 数量在房间设置，开局冻结；不支持中途新增参赛者。此页不伪造运行时人格、策略树或确定性回放开关。"));
    }
    {
        auto* L=Left[5];auto* R=Right[5];Heading(L,TEXT("本人权威遥测 · 每秒采样"));
        auto* Line=Row(L);
        Button(Line,TEXT("现在采样"),[this](){Sample();},TEXT("ResearchSample"));
        Button(Line,TEXT("设为测量起点"),[this](){Sample(false,1);},TEXT("ResearchBaseline"));
        Button(Line,TEXT("记录 A"),[this](){Sample(false,2);},TEXT("ResearchTrialA"));
        Button(Line,TEXT("记录 B"),[this](){Sample(false,3);},TEXT("ResearchTrialB"));
        TelemetryDetails=Text(TEXT("等待权威样本"),14);TelemetryDetails->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
        TelemetryDetails->SetToolTipText(FText::FromString(TEXT("复用正式 Combat ledger：不计休息训练与隔离组。DPS 按真实模拟时间，包含所选区间内的等待；切换构筑不会清除已释放效果。")));
        L->AddChildToVerticalBox(TelemetryDetails);
        Heading(R,TEXT("伤害来源 · 本次测量区间"));
        SourceDetails=Text(TEXT("尚无伤害"),15,true);R->AddChildToVerticalBox(SourceDetails);
        Line=Row(R);Button(Line,TEXT("上一页"),[this](){SourcePage=FMath::Max(0,SourcePage-1);RefreshSources();});
        SourcePageLabel=Text(TEXT(""));Line->AddChildToHorizontalBox(SourcePageLabel);
        Button(Line,TEXT("下一页"),[this](){++SourcePage;RefreshSources();});
        Heading(R,TEXT("A / B 区间比较"));
        ComparisonDetails=Text(TEXT("先设起点，再记录 A；重新设起点后记录 B。"),15,true);R->AddChildToVerticalBox(ComparisonDetails);
        Line=Row(R);Button(Line,TEXT("复制 CSV 数据"),[this](){ExportTelemetry();},TEXT("ResearchExport"));
        Heading(R,TEXT("本机诊断 · 当前进程"));
        Line=Row(R);
        Button(Line,TEXT("帧率"),[this](){if(auto* PC=GetOwningPlayer()){PC->ConsoleCommand(TEXT("stat fps"));}});
        Button(Line,TEXT("帧耗时"),[this](){if(auto* PC=GetOwningPlayer()){PC->ConsoleCommand(TEXT("stat unit"));}});
        Line=Row(R);auto* Network=Picker();
        for(const TCHAR* T:{TEXT("正常网络"),TEXT("延迟 100ms"),TEXT("200ms ＋ 丢包 5%")}){Network->AddOption(T);}
        Network->SetToolTipText(FText::FromString(TEXT("只设置本进程；房主网络驱动的模拟可能影响所有相连客户端。")));
        Network->SetSelectedIndex(0);Line->AddChildToHorizontalBox(Network);
        Button(Line,TEXT("应用到本机"),[this,Network]()
        {
            auto* PC=GetOwningPlayer();
            if(!PC){ShowFeedback(TEXT("本机控制器未就绪。"));return;}
            const int32 Pick=Network->GetSelectedIndex();
            const int32 Lag[]={0,100,200},Loss[]={0,0,5};
            if(Pick<0||Pick>2){ShowFeedback(TEXT("先选择网络模拟参数。"));return;}
            PC->ConsoleCommand(FString::Printf(TEXT("NetEmulation.PktLag %d"),Lag[Pick]));
            PC->ConsoleCommand(FString::Printf(TEXT("NetEmulation.PktLoss %d"),Loss[Pick]));
            ShowFeedback(TEXT("已向本进程应用网络模拟：")+Network->GetSelectedOption());
        });
        Note(R,TEXT("A/B 保留测量起点的构筑与区间计数；跨局清除。混合构筑区间明确标注，不把差异自动解释成因果或平衡结论。"));
    }
    ShowPage(0);
#else
    Title->SetText(FText::FromString(TEXT("练习控制")));
#endif
    FeedbackLine=Text(TEXT(""),15,true);FeedbackLine->SetColorAndOpacity(DevPanelAccent);
    auto* FeedbackHeight=WidgetTree->ConstructWidget<USizeBox>();FeedbackHeight->SetMinDesiredHeight(44);FeedbackHeight->SetContent(FeedbackLine);
    Root->AddChildToVerticalBox(FeedbackHeight)->SetPadding(FMargin(0,6,0,0));
    Root->AddChildToVerticalBox(Text(TEXT("试验房间不计无作弊对局。仅改变本人；整局和 AI 控制限房主。"),13,true));
    MainPanel=LDWidgets::Panel(WidgetTree,Root,FMargin(28,20));
    MainPanel->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White,10.f,Bright.CopyWithNewOpacity(.22f),1.f));
    MainPanel->SetBrushColor(FLinearColor(FColor(10,15,21,222)));
    auto* Width=WidgetTree->ConstructWidget<USizeBox>();Width->SetWidthOverride(1600);Width->SetContent(MainPanel);
    auto* Fit=LDWidgets::Fit(WidgetTree,Width);
    auto* Frame=WidgetTree->ConstructWidget<UBorder>();Frame->SetBrushColor(FLinearColor::Transparent);
    Frame->SetPadding(FMargin(16));Frame->SetHorizontalAlignment(HAlign_Center);Frame->SetVerticalAlignment(VAlign_Center);Frame->SetContent(Fit);
    // P4-C: the drawer and, over it at the top centre, the practice strip; each shows on its own (ApplyVisibility).
    MainFrame=Frame;
    auto* Layers=WidgetTree->ConstructWidget<UOverlay>();
    UOverlaySlot* FrameLayer=Layers->AddChildToOverlay(Frame);FrameLayer->SetHorizontalAlignment(HAlign_Fill);FrameLayer->SetVerticalAlignment(VAlign_Fill);
    PracticeStrip=BuildStrip();
    UOverlaySlot* StripLayer=Layers->AddChildToOverlay(PracticeStrip);StripLayer->SetHorizontalAlignment(HAlign_Center);StripLayer->SetVerticalAlignment(VAlign_Top);
    StripLayer->SetPadding(FMargin(0,LDDevPanel::StripTop,0,0));
    WidgetTree->RootWidget=Layers;ApplyVisibility();
    return Super::RebuildWidget();
}

UWidget* ULDDevTestPanel::FocusScope() const{return MainPanel;}
UWidget* ULDDevTestPanel::HitArea() const{return MainPanel;}
void ULDDevTestPanel::OpenPanel(){bOpen=true;ApplyVisibility();}
bool ULDDevTestPanel::ClosePanel(){bOpen=false;ApplyVisibility();return true;}
void ULDDevTestPanel::ShowPage(int32 I)
{
    if(!Pages||I<0||I>=Pages->GetNumWidgets()){return;}
    Pages->SetActiveWidgetIndex(I);
    for(int32 T=0;T<Tabs.Num();++T){LDWidgets::SetLook(Tabs[T],T==I?LDUIPaint::EButton::TagOn:LDUIPaint::EButton::Normal);}
    const TCHAR* Titles[]={TEXT("战斗 / 连续试打与实时投影"),TEXT("构筑 / 草稿、校验、一次提交"),TEXT("场景 / 地点、书签与原生营地"),
        TEXT("节奏 / 个人成长与整局时钟"),TEXT("AI / 受控对手与构筑实验"),TEXT("遥测 / 测量区间、来源与比较")};
    SetText(PageTitle,Titles[I]);
}
void ULDDevTestPanel::NativeTick(const FGeometry& G,float Delta)
{
    Super::NativeTick(G,Delta);
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    if(bOpen&&Pages&&Pages->GetActiveWidgetIndex()==5&&ResearchBody->IsVisible()&&FPlatformTime::Seconds()>=NextSampleAt)
    {NextSampleAt=FPlatformTime::Seconds()+1.;if(!bReading){Sample();}}
#endif
}
void ULDDevTestPanel::BuildVFXCatalog(const FLDDemoContentDefinitions& Content)
{
    for(const auto& A:Content.Abilities)
    {
        const int32 SkillSlot=LDProgression::CraftedSlot(A);if(SkillSlot==INDEX_NONE){continue;}
        SkillPicker->AddOption(LDHUD::ContentName(&Content,A.Id));SkillOptions.Emplace(uint8(SkillSlot),FName(*A.Id));
    }
    for(const auto& C:Content.Cards){CardPicker->AddOption(LDHUD::ContentName(&Content,C.Id)+TEXT(" · ")+C.Id);CardOptions.Add(FName(*C.Id));}
    if(!SkillOptions.IsEmpty()){SkillPicker->SetSelectedIndex(0);}if(!CardOptions.IsEmpty()){CardPicker->SetSelectedIndex(0);}
}
void ULDDevTestPanel::BuildCatalog(const FLDDemoContentDefinitions& Content)
{
    if(bCatalogBuilt){return;}bCatalogBuilt=true;Catalog=&Content;BuildVFXCatalog(Content);
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    if(!Pages){return;}
    DeliveryIds.SetNum(3);
    for(const auto& A:Content.Abilities)
    {
        const int32 SkillSlot=LDProgression::CraftedSlot(A);if(!DeliveryIds.IsValidIndex(SkillSlot)){continue;}
        DeliveryIds[SkillSlot].Add(FName(*A.Id));DeliveryPickers[SkillSlot]->AddOption(LDHUD::ContentName(&Content,A.Id));
    }
    const auto Stats=Content.StatsInDesignOrder();
    for(int32 I=0;I<Stats.Num();++I){SetText(Cast<UTextBlock>(GetWidgetFromName(FName(*FString::Printf(TEXT("ResearchStat%d"),I)))),LDHUD::ContentName(&Content,Stats[I]->Id));}
    if(const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>())
    {
        for(const auto& Site:Registry->Sites()){SitePicker->AddOption(Site.Id.ToString());Sites.Add(Site.Position);}
        if(!Sites.IsEmpty()){SitePicker->SetSelectedIndex(0);}
    }
    FLDProgressionState State;Draft=LDResearch::Capture(LDProgression::StartBuild(Content),State);RefreshDraft();FilterCards();
#endif
}
void ULDDevTestPanel::PresentFeel()
{
    if(FeelPicker&&LDHitFeel::Fields().IsValidIndex(FeelPicker->GetSelectedIndex())){SetText(FeelValue,LDHitFeel::Current(FeelPicker->GetSelectedIndex()));}
    if(PracticeFeelPicker&&LDHitFeel::Fields().IsValidIndex(PracticeFeelPicker->GetSelectedIndex())){SetText(PracticeFeelValue,LDHitFeel::Current(PracticeFeelPicker->GetSelectedIndex()));}
}
void ULDDevTestPanel::Present(const FLDProgressionView* P,const FLDCombatOwnerView* C,const FLDDemoContentDefinitions* Content,bool Host)
{
    if(!MainPanel){return;}Catalog=Content;if(Content){BuildCatalog(*Content);}
    const bool Practice=ALDVFXTestGameMode::IsTestWorld(GetWorld());
    {
        const auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
        const ULDWorkshop* Page=Owner&&Owner->HUDUI?Owner->HUDUI->Workshop.Get():nullptr;
        const bool bBuildUp=Page&&(Page->IsOpen()||Page->IsOpening()||Page->IsRingActive());
        const bool bShow=LDDevPanel::StripShown(Practice,bBuildUp,bOpen);
        if(bShow!=bStripShown){bStripShown=bShow;ApplyVisibility();}
        if(bStripShown){PresentStrip(P,C,Host);}
    }
    ResearchShow(VFXSection,Practice);ResearchShow(ResearchBody,!Practice);
    for(const auto& W:FullControls){ResearchShow(W,!Practice);}
    if(DummyHealthButton){DummyHealthButton->SetIsEnabled(Host);}
    ResearchShow(ReturnFromPracticeButton,Practice&&Host);
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    SetText(StatusText,LDDevPanel::StatusLine(P));
    SetText(NoCooldownLabel,C&&C->bUnlimitedSkills?TEXT("无限技能：开"):TEXT("无限技能：关"));
    const auto* State=GetWorld()->GetGameState<ALDGameState>();
    if(State){SetText(DummyHealthState,State->DemoLobby.bVFXDummyInfiniteHealth?TEXT("假人无限生命：开"):TEXT("假人无限生命：关"));}
    const bool NewMatch=P&&P->bValid&&P->Generation!=ShownMatch;
    if(NewMatch){ShownMatch=P->Generation;LastAction={};}
    PresentFeel();
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    for(const auto& W:HostControls){W->SetIsEnabled(Host);}
    if(NewMatch)
    {
        LatestSample={};Baseline={};TrialA={};TrialB={};bReading=false;SampleRequest=0;
        bCaptureDraft=false;bSampleBaseline=false;CaptureTrial=0;PresentTelemetry();
    }
    if(C&&C->bHasBody)
    {
        int64 NowMs=0;const bool bClock=PC&&PC->ReadDemoAuthorityTimeMs(NowMs);
        FString Value=FString::Printf(TEXT("生命 %.2f / %.2f    护盾 %.2f\n劲 %.2f / %.2f    移速 %.2f 米/秒\n"),
            C->HPP2/100.,C->MaxHPP2/100.,C->ShieldP2/100.,C->MomentumP2/100.,C->MaxMomentumP2/100.,C->MoveSpeedCmPerSec/100.);
        for(const auto& E:C->Entries)
        {
            FLDCombatSourceRef Source;
            Source.Kind=E.SourceKind;Source.DefinitionId=E.DefinitionId;
            const FString Name=Source.Kind==ELDCombatSourceKind::None?TEXT("未装技能"):LDHUD::DamageSourceName(Content,Source);
            Value+=FString::Printf(TEXT("%s  冷却 %s  劲 %.2f  距离 %.2f 米\n"),
                *Name,*LDDevPanel::CooldownRemaining(E.ReadyAtMs,bClock,NowMs),E.MomentumCostP2/100.,E.RangeCm/100.);
        }
        Value+=FString::Printf(TEXT("状态 %d 项 · 行动阶段 %u · 和平 %s"),C->Statuses.Num(),uint32(C->ActionPhase),PC&&PC->bDevPeaceful?TEXT("开"):TEXT("关"));
        SetText(CombatDetails,Value);
    }
    else{SetText(CombatDetails,TEXT("本人角色未就绪；死亡、换场时不能传送或试打。"));}
    const int32 Field=AttributePicker?AttributePicker->GetSelectedIndex():INDEX_NONE;
    if(LDDevTest::StatFields().IsValidIndex(Field)){SetText(AttributeDetails,LDDevPanel::AttributeLine(C,LDDevTest::StatFields()[Field].Attribute));}
    if(State)
    {
        const auto Timeline=LDHUD::TimelineBanner(State->PublicMatch,PC?PC->OwnerState.ContenderId:FGuid(),State->DemoClock.IsValid(),State->DemoClock.NowMs);
        SetText(PacingDetails,FString::Printf(TEXT("对局 %u · %s\n%s\n%s\n权威模拟时间 %.2fs"),State->DemoLobby.Generation,
            *LDHUD::PhaseLine(State->DemoLobby.Phase),*Timeline.Headline,*Timeline.Detail,State->DemoClock.NowMs/1000.));
        FString Key;
        for(const auto& Member:State->DemoLobby.Members){Key+=Member.ContenderId.ToString()+Member.Name;}
        if(AIPicker&&Key!=RosterKey)
        {
            const bool First=RosterKey.IsEmpty();const FGuid Previous=SelectedAI();
            RosterKey=Key;AIPicker->ClearOptions();AIIds.Reset();
            for(int32 I=0;I<State->DemoLobby.Members.Num();++I)
            {
                const auto& M=State->DemoLobby.Members[I];
                if(M.Kind==ELDContenderKind::OpponentAI){AIPicker->AddOption(FString::Printf(TEXT("席位 %d · %s"),I+1,*M.Name));AIIds.Add(M.ContenderId);}
            }
            if(AIIds.IsEmpty()){AIPicker->AddOption(TEXT("本局没有 AI，请在房间配置"));AIPicker->SetSelectedIndex(0);}
            else if(First){AIPicker->SetSelectedIndex(0);}
            else if(const int32 I=AIIds.IndexOfByKey(Previous);I!=INDEX_NONE){AIPicker->SetSelectedIndex(I);}
            else{AIPicker->ClearSelection();}
        }
    }
    SetText(BookmarkDetails,bHasBookmark?FString::Printf(TEXT("地点书签  X %.0f · Y %.0f · Z %.0f"),Bookmark.X,Bookmark.Y,Bookmark.Z):TEXT("尚未记忆地点"));
#endif
}
void ULDDevTestPanel::ShowFeedback(const FString& Value){Feedback=Value;SetText(FeedbackLine,Value);}
bool ULDDevTestPanel::Send(ELDDevTestOp Op,int64 Amount,FName Definition,uint8 SlotIndex,uint8 Stat)
{
    if(!Submit){ShowFeedback(TEXT("测试命令通道不可用"));return false;}
    ShowFeedback(FString::Printf(TEXT("%s 已发送"),LDDevTest::OpLabel(Op)));
    ELDGrowthReason Reason=ELDGrowthReason::None;
    if(!Submit(Op,Amount,Reason,Definition,SlotIndex,Stat))
    {ShowFeedback(FString::Printf(TEXT("%s 没有发送（%s）"),LDDevTest::OpLabel(Op),LDGrowthWire::ReasonName(Reason)));return false;}
    LastAction=[this,Op,Amount,Definition,SlotIndex,Stat](){Send(Op,Amount,Definition,SlotIndex,Stat);};
    return true;
}
void ULDDevTestPanel::RepeatLast()
{
    const auto Action=LastAction;
    if(Action){Action();}else{ShowFeedback(TEXT("本局还没有可重复的权威命令。"));}
}
bool ULDDevTestPanel::SendAmount(ELDDevTestOp Op,const FString& Text)
{
    int64 N=0;if(!LDDevTest::ParseAmount(Text,N)){ShowFeedback(TEXT("请输入正整数（最多 18 位）。"));return false;}return Send(Op,N);
}
bool ULDDevTestPanel::SendStat(int32 I,const FString& Text)
{
    const auto Fields=LDDevTest::StatFields();
    if(!Fields.IsValidIndex(I)){ShowFeedback(TEXT("先选择测试属性。"));return false;}
    // A whole-centimetre field is typed in metres with up to two decimals, so it parses straight to centimetres.
    int64 N=0;if(!LDDevTest::ParseScaled(Text,Fields[I].Decimals==0?2:Fields[I].Decimals,N)){ShowFeedback(TEXT("属性值无效，按字段单位输入非负数。"));return false;}
    return Send(ELDDevTestOp::SetAttribute,N,NAME_None,0,Fields[I].Stat);
}
bool ULDDevTestPanel::ResearchCommand(ELDDevTestOp Op,int64 Amount,FGuid Target,const FLDResearchBuild& Recipe)
{
#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){ShowFeedback(TEXT("本人控制器未就绪。"));return false;}
    if((Op==ELDDevTestOp::SetResearchAIPaused||Op==ELDDevTestOp::BringResearchAI)&&!Target.IsValid()){ShowFeedback(TEXT("先选择本局 AI。"));return false;}
    ELDGrowthReason Reason=ELDGrowthReason::None;
    ShowFeedback(FString::Printf(TEXT("%s 已发送"),LDDevTest::OpLabel(Op)));
    if(!PC->SubmitDevTest(Op,Amount,Reason,NAME_None,0,0,FVector::ZeroVector,Recipe,Target))
    {ShowFeedback(FString::Printf(TEXT("请求未发送（%s），等待当前回执后重试。"),LDGrowthWire::ReasonName(Reason)));return false;}
    LastAction=[this,Op,Amount,Target,Recipe](){ResearchCommand(Op,Amount,Target,Recipe);};
    return true;
#else
    ShowFeedback(TEXT("发行版本不支持研究命令。"));return false;
#endif
}
FGuid ULDDevTestPanel::SelectedAI() const
{
    const int32 I=AIPicker?AIPicker->GetSelectedIndex():INDEX_NONE;return AIIds.IsValidIndex(I)?AIIds[I]:FGuid();
}
bool ULDDevTestPanel::ReadDraft()
{
    if(!Catalog||!LevelBox){ShowFeedback(TEXT("内容目录未就绪。"));return false;}
    int64 N=0;FLDResearchBuild Read=Draft;
    if(!LDDevTest::ParseScaled(LevelBox->GetText().ToString(),0,N)||N<1||N>255||!Catalog->Progression.XPThresholds.IsValidIndex(int32(N)-1))
    {ShowFeedback(TEXT("等级必须在当前内容目录的范围内。"));return false;}
    Read.Level=uint8(N);
    if(Read.Level!=Draft.Level){Read.XP=Catalog->Progression.XPThresholds[int32(N)-1];}
    if(!LDDevTest::ParseScaled(ExtraPointsBox->GetText().ToString(),0,N)||N>MAX_int32){ShowFeedback(TEXT("额外点数需要有效非负整数。"));return false;}Read.ExtraPoints=N;
    Read.Points.Reset();
    for(const auto& Box:AllocationBoxes)
    {
        if(!LDDevTest::ParseScaled(Box->GetText().ToString(),0,N)||N>10000){ShowFeedback(TEXT("每维点数需要 0～10000 的整数。"));return false;}
        Read.Points.Add(int32(N));
    }
    Read.Actives.Reset();
    const int32 Count=SlotCountPicker->GetSelectedIndex()+1;
    for(int32 I=0;I<Count;++I)
    {
        const int32 Pick=DeliveryPickers[I]->GetSelectedIndex();
        if(!DeliveryIds[I].IsValidIndex(Pick)){ShowFeedback(TEXT("先为每个开放槽选择投送方式。"));return false;}
        auto& A=Read.Actives.AddDefaulted_GetRef();A.Slot=uint8(I);A.DefinitionId=DeliveryIds[I][Pick];A.bNonAttack=NonAttackPickers[I]->GetSelectedIndex()==1;
    }
    if(!LDResearch::Shape(Read)){ShowFeedback(TEXT("构筑草稿形状无效，未替换已有草稿。"));return false;}
    Draft=MoveTemp(Read);return true;
}
void ULDDevTestPanel::RefreshDraft()
{
    if(!LevelBox||!Catalog){return;}
    LevelBox->SetText(FText::AsNumber(Draft.Level));ExtraPointsBox->SetText(FText::FromString(FString::Printf(TEXT("%lld"),Draft.ExtraPoints)));
    for(int32 I=0;I<AllocationBoxes.Num();++I){AllocationBoxes[I]->SetText(FText::FromString(FString::FromInt(Draft.Points.IsValidIndex(I)?Draft.Points[I]:0)));}
    SlotCountPicker->SetSelectedIndex(Draft.Actives.Num()-1);
    for(int32 I=0;I<3;++I)
    {
        const bool Open=Draft.Actives.IsValidIndex(I);
        DeliveryPickers[I]->SetSelectedIndex(Open?DeliveryIds[I].IndexOfByKey(Draft.Actives[I].DefinitionId):0);
        NonAttackPickers[I]->SetSelectedIndex(Open&&Draft.Actives[I].bNonAttack?1:0);
    }
    CardPage=FMath::Clamp(CardPage,0,FMath::Max(0,(Draft.Cards.Num()-1)/ResearchCardsPerPage));
    for(int32 I=0;I<DraftCardLabels.Num();++I)
    {
        const int32 Index=CardPage*ResearchCardsPerPage+I;const bool Exists=Draft.Cards.IsValidIndex(Index);ResearchShow(DraftCardRows[I],Exists);
        if(!Exists){continue;}const auto& Card=Draft.Cards[Index];
        FString Target=TEXT("库");
        if(Card.Target.Kind==ELDCardTargetKind::Body){Target=TEXT("本体");}
        if(Card.Target.Kind==ELDCardTargetKind::Dash){Target=TEXT("D");}
        if(Card.Target.Kind==ELDCardTargetKind::Skill){Target=LDHUD::ContentName(Catalog,Card.Target.Active.ToString());}
        const TCHAR* Elements[]={TEXT("—"),TEXT("火"),TEXT("水"),TEXT("电"),TEXT("冰"),TEXT("腐")};
        const FString Pick=Card.Target.Kind!=ELDCardTargetKind::Skill&&!Card.Target.Active.IsNone()
            ?TEXT(" → ")+LDHUD::ContentName(Catalog,Card.Target.Active.ToString()):FString();
        const FString Label=FString::Printf(TEXT("%d · %s · %s%s · %s"),Index+1,*LDHUD::ContentName(Catalog,Card.DefinitionId.ToString()),
            *Target,*Pick,Elements[uint8(Card.Target.Element)]);
        SetText(DraftCardLabels[I],Label);DraftCardLabels[I]->SetToolTipText(FText::FromString(Label+TEXT("\n")+Card.DefinitionId.ToString()));
    }
    SetText(CardPageLabel,FString::Printf(TEXT(" %d / %d · %d 张 "),CardPage+1,FMath::Max(1,FMath::DivideAndRoundUp(Draft.Cards.Num(),ResearchCardsPerPage)),Draft.Cards.Num()));
    FLDGrowthBuild Preview;FString Error;const auto Reason=LDResearch::Compile(*Catalog,Draft,1,Preview,Error);
    int64 Points=0;
    if(Reason==ELDGrowthReason::None){LDProgression::UnspentPoints(*Catalog,Preview,Draft.XP,Points);}
    SetText(DraftDetails,Reason==ELDGrowthReason::None?FString::Printf(TEXT("配方校验通过 · 未分配 %lld 点 · 商店已花费 %lld\n尚未应用；权威提交时再次验证。"),Points,Draft.ShopSpentPoints):TEXT("待修正：")+Error);
}
void ULDDevTestPanel::FilterCards()
{
    auto* Picker=Cast<UComboBoxString>(GetWidgetFromName(TEXT("ResearchCardPicker")));
    if(!Catalog||!Picker){return;}Picker->ClearOptions();FilteredCards.Reset();
    const FString Query=CardSearch->GetText().ToString().TrimStartAndEnd();
    for(const auto& C:Catalog->Cards)
    {
        const FString Name=LDHUD::ContentName(Catalog,C.Id);
        if(!Query.IsEmpty()&&!C.Id.Contains(Query)&&!Name.Contains(Query)){continue;}
        FilteredCards.Add(FName(*C.Id));Picker->AddOption(Name+TEXT(" · ")+C.Id);
    }
    if(!FilteredCards.IsEmpty()){Picker->SetSelectedIndex(0);}else{ShowFeedback(TEXT("没有匹配的卡牌。"));}
}
void ULDDevTestPanel::AddDraftCard()
{
    if(!ReadDraft()){return;}
    auto* Picker=Cast<UComboBoxString>(GetWidgetFromName(TEXT("ResearchCardPicker")));
    const int32 I=Picker?Picker->GetSelectedIndex():INDEX_NONE;
    if(!FilteredCards.IsValidIndex(I)||Draft.Cards.Num()>=LDResearch::MaxCards){ShowFeedback(TEXT("先选择卡牌；草稿最多 128 张。"));return;}
    FLDCardInstanceView Card;Card.DefinitionId=FilteredCards[I];
    const int32 Target=TargetPicker->GetSelectedIndex();
    if(Target==1){Card.Target.Kind=ELDCardTargetKind::Body;}
    else if(Target==2){Card.Target.Kind=ELDCardTargetKind::Dash;}
    else if(Target>=3)
    {
        if(!Draft.Actives.IsValidIndex(Target-3)){ShowFeedback(TEXT("先开放目标技能槽。"));return;}
        Card.Target.Kind=ELDCardTargetKind::Skill;Card.Target.Active=Draft.Actives[Target-3].DefinitionId;
    }
    if(Target==1||Target==2)
    {
        const int32 Pick=CardSkillPicker->GetSelectedIndex()-1;
        if(Pick>=0)
        {
            if(!Draft.Actives.IsValidIndex(Pick)){ShowFeedback(TEXT("先开放卡牌所选技能槽。"));return;}
            Card.Target.Active=Draft.Actives[Pick].DefinitionId;
        }
    }
    if(Card.Target.Kind!=ELDCardTargetKind::None)
    {Card.Target.Element=ELDDemoElement(FMath::Max(0,ElementPicker->GetSelectedIndex()));}
    Draft.Cards.Add(Card);CardPage=(Draft.Cards.Num()-1)/ResearchCardsPerPage;RefreshDraft();
}
void ULDDevTestPanel::ApplyDraft(bool AI)
{
    if(!ReadDraft()){return;}FLDGrowthBuild Checked;FString Error;
    if(LDResearch::Compile(*Catalog,Draft,1,Checked,Error)!=ELDGrowthReason::None){ShowFeedback(TEXT("未发送：")+Error);return;}
    const FGuid Target=AI?SelectedAI():FGuid();if(AI&&!Target.IsValid()){ShowFeedback(TEXT("先在 AI 页选择本局对手。"));return;}
    ResearchCommand(ELDDevTestOp::ApplyResearchBuild,0,Target,Draft);
}
void ULDDevTestPanel::Teleport(const FVector& Position)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());ELDGrowthReason Reason=ELDGrowthReason::None;
    if(!PC){ShowFeedback(TEXT("本人控制器未就绪。"));return;}
    ShowFeedback(TEXT("正在验证传送落点。"));
    if(!PC->SubmitDevTest(ELDDevTestOp::TeleportToCamera,0,Reason,NAME_None,0,0,Position))
    {ShowFeedback(FString::Printf(TEXT("传送未发送（%s）"),LDGrowthWire::ReasonName(Reason)));}
}
void ULDDevTestPanel::Preset(bool Save)
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const auto* Progression=PC?PC->ReadOwnProgression():nullptr;
    if(!Progression||!Catalog){ShowFeedback(TEXT("本人内容投影未就绪。"));return;}
    FString Error;bool OK=false;
    if(Save)
    {
        if(!ReadDraft()){return;}
        FLDGrowthBuild Checked;
        if(LDResearch::Compile(*Catalog,Draft,1,Checked,Error)!=ELDGrowthReason::None){ShowFeedback(TEXT("预设未保存：")+Error);return;}
        if(!bHasBookmark){ShowFeedback(TEXT("先在场景页记忆地点，再保存构筑＋地点预设。"));return;}
        OK=LDResearch::Save(PresetPicker->GetSelectedIndex(),Progression->CatalogDigest.ToHex(),MapIdentity(GetWorld()),Draft,Bookmark,Error);
    }
    else
    {
        FLDResearchBuild Loaded;FVector Position;
        OK=LDResearch::Load(PresetPicker->GetSelectedIndex(),Progression->CatalogDigest.ToHex(),MapIdentity(GetWorld()),Loaded,Position,Error);
        FLDGrowthBuild Checked;
        if(OK&&LDResearch::Compile(*Catalog,Loaded,1,Checked,Error)!=ELDGrowthReason::None){OK=false;}
        if(OK){Draft=MoveTemp(Loaded);Bookmark=Position;bHasBookmark=true;CardPage=0;RefreshDraft();}
    }
    ShowFeedback(OK?(Save?TEXT("已保存构筑与地点到 Saved/ResearchWorkbench。"):TEXT("已加载到草稿；角色与世界未改变。")):Error);
}
void ULDDevTestPanel::Sample(bool Capture,int32 Purpose)
{
    if(bReading){ShowFeedback(TEXT("正在等权威样本，请稍后重试。"));return;}
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){ShowFeedback(TEXT("本人控制器未就绪。"));return;}
    bReading=true;bCaptureDraft=Capture;bSampleSubmitted=true;
    bSampleBaseline=Purpose==1;CaptureTrial=Purpose>=2?Purpose-1:0;SampleGeneration=PC->OwnerState.Match;
    // Admission may answer synchronously; latch before Submit, then bind the returned request identity.
    ELDGrowthReason Reason=ELDGrowthReason::None;
    const uint64 Sent=PC->SubmitDevTest(ELDDevTestOp::ReadResearch,0,Reason);
    bSampleSubmitted=false;
    if(!Sent){bReading=false;bCaptureDraft=false;bSampleBaseline=false;CaptureTrial=0;ShowFeedback(TEXT("采样未发送：")+FString(LDGrowthWire::ReasonName(Reason)));return;}
    if(bReading){SampleRequest=Sent;}
}
void ULDDevTestPanel::HandleResult(const FLDDevTestResult& R)
{
    const bool OurSample=bReading&&R.Generation==SampleGeneration&&(bSampleSubmitted||R.RequestId==SampleRequest);
    if(OurSample&&(R.Status==ELDAdmissionStatus::AdmissionRejected||R.Status==ELDAdmissionStatus::Final))
    {
        bReading=false;SampleRequest=0;
        const bool OK=R.Status==ELDAdmissionStatus::Final&&R.bHasReceipt&&R.Receipt.Op==ELDDevTestOp::ReadResearch&&R.Receipt.Header.Outcome==ELDReceiptOutcome::Applied;
        if(OK)
        {
            LatestSample=R.Receipt.Research;
            if(Baseline.Match!=LatestSample.Match){Baseline=LatestSample;}
            if(bCaptureDraft)
            {
                FString Error;
                if(LDDevPanel::CaptureDraft(LatestSample.Build,Draft,Error)){CardPage=0;RefreshDraft();}
                else{ShowFeedback(Error);}
            }
            if(bSampleBaseline){Baseline=LatestSample;SourcePage=0;}
            if(CaptureTrial&&LatestSample.AtMs>Baseline.AtMs)
            {
                auto& Trial=CaptureTrial==1?TrialA:TrialB;Trial=LatestSample;Trial.Build=Baseline.Build;
                Trial.AtMs-=Baseline.AtMs;
                for(int32 I=0;I<Trial.Facts.Num();++I){Trial.Facts[I]-=Baseline.Facts[I];}
                // Revision 0 marks an observed build change during this interval.
                if(LatestSample.BuildRevision!=Baseline.BuildRevision){Trial.BuildRevision=0;}
            }
            PresentTelemetry();
        }
        bCaptureDraft=false;bSampleBaseline=false;CaptureTrial=0;
        if(!OK){ShowFeedback(LDDevPanel::ResultLine(R));}
        return;
    }
    if(!OurSample){ShowFeedback(LDDevPanel::ResultLine(R));}
}
void ULDDevTestPanel::PresentTelemetry()
{
    if(!LatestSample.Match||LatestSample.Facts.Num()!=int32(ELDBlueprintFact::Count))
    {
        SetText(TelemetryDetails,TEXT("等待权威样本"));SetText(SourceDetails,TEXT("此区间尚无伤害。"));
        SetText(SourcePageLabel,TEXT(""));SetText(ComparisonDetails,TEXT("先设起点，再记录 A；重新设起点后记录 B。"));return;
    }
    FString Value=FString::Printf(TEXT("对局 %u · 修订 %llu · 区间 %.2fs%s\n"),
        LatestSample.Match,LatestSample.BuildRevision,(LatestSample.AtMs-Baseline.AtMs)/1000.,
        LatestSample.BuildRevision==Baseline.BuildRevision?TEXT(""):TEXT(" · 混合构筑"));
    for(int32 I=0;I<LatestSample.Facts.Num();++I)
    {
        const int64 Delta=LatestSample.Facts[I]-Baseline.Facts[I];
        Value+=FString::Printf(TEXT("%s   %s   / 累计 %s\n"),FactNames[I],*FactValue(I,Delta),*FactValue(I,LatestSample.Facts[I]));
    }
    const int64 Duration=LatestSample.AtMs-Baseline.AtMs;
    Value+=Duration>0?FString::Printf(TEXT("区间 DPS %.2f"),double(LatestSample.Facts[0]-Baseline.Facts[0])*10./Duration):TEXT("区间 DPS — 等待模拟时间前进");
    SetText(TelemetryDetails,Value);
    auto Describe=[](const FLDResearchSample& Trial,const TCHAR* Name)
    {
        if(!Trial.Match){return FString::Printf(TEXT("%s  尚未记录"),Name);}
        return FString::Printf(TEXT("%s  %.2fs · 伤害 %s · DPS %.2f\n等级 %u · %d 张牌 · %s"),Name,Trial.AtMs/1000.,
            *FactValue(0,Trial.Facts[0]),Trial.AtMs>0?double(Trial.Facts[0])*10./Trial.AtMs:0.,uint32(Trial.Build.Level),Trial.Build.Cards.Num(),
            Trial.BuildRevision?TEXT("期间未改构筑"):TEXT("期间构筑有变"));
    };
    SetText(ComparisonDetails,Describe(TrialA,TEXT("A"))+TEXT("\n")+Describe(TrialB,TEXT("B")));RefreshSources();
}
void ULDDevTestPanel::RefreshSources()
{
    if(!SourceDetails){return;}
    TArray<TPair<FString,int64>> Rows;
    for(const auto& S:LatestSample.Sources)
    {
        const auto* Old=Baseline.Sources.FindByPredicate([&](const FLDDamageLine& B){return B.SameKey(S);});
        const int64 Damage=S.DamageP2-(Old?Old->DamageP2:0);if(Damage<=0){continue;}
        const FString Name=LDHUD::DamageSourceName(Catalog,S.Source);
        Rows.Emplace(Name,Damage);
    }
    Rows.StableSort([](const auto& A,const auto& B){return A.Value>B.Value;});
    const int32 Total=FMath::Max(1,(Rows.Num()+5)/6);SourcePage=FMath::Clamp(SourcePage,0,Total-1);
    FString Value;
    for(int32 I=SourcePage*6;I<FMath::Min(Rows.Num(),SourcePage*6+6);++I){Value+=FString::Printf(TEXT("%s   %.2f\n"),*Rows[I].Key,Rows[I].Value/100.);}
    SetText(SourceDetails,Rows.IsEmpty()?TEXT("此区间尚无计入 ledger 的伤害。"):Value);
    SetText(SourcePageLabel,FString::Printf(TEXT(" %d / %d "),SourcePage+1,Total));
}
void ULDDevTestPanel::ExportTelemetry()
{
    if(!LatestSample.Match){ShowFeedback(TEXT("先获取权威样本。"));return;}
    FString CSV=TEXT("scope,match,revision,duration_ms,fact,value,unit\n");
    auto Append=[&](const TCHAR* Name,const FLDResearchSample& S)
    {
        if(!S.Match){return;}
        for(int32 I=0;I<S.Facts.Num();++I){CSV+=FString::Printf(TEXT("%s,%u,%llu,%lld,%s,%lld,%s\n"),
            Name,S.Match,S.BuildRevision,S.AtMs,LDBuildBlueprint::FactKey(ELDBlueprintFact(I)),S.Facts[I],CounterFact(I)?TEXT("count"):TEXT("P2"));}
        auto Field=[&](const FString& Key,FString Value)
        {
            Value.ReplaceInline(TEXT("\""),TEXT("\"\""));
            CSV+=FString::Printf(TEXT("%s,%u,%llu,%lld,%s,\"%s\",text\n"),Name,S.Match,S.BuildRevision,S.AtMs,*Key,*Value);
        };
        if(const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()))
        {if(const auto* Own=PC->ReadOwnProgression()){Field(TEXT("catalog_digest"),Own->CatalogDigest.ToHex());}}
        Field(TEXT("map"),MapIdentity(GetWorld()));
        Field(TEXT("build_level"),FString::FromInt(S.Build.Level));Field(TEXT("build_xp"),FString::Printf(TEXT("%lld"),S.Build.XP));
        Field(TEXT("build_extra_points"),FString::Printf(TEXT("%lld"),S.Build.ExtraPoints));
        Field(TEXT("build_shop_spent_points"),FString::Printf(TEXT("%lld"),S.Build.ShopSpentPoints));
        for(int32 I=0;I<S.Build.Points.Num();++I){Field(FString::Printf(TEXT("stat_%d"),I),FString::FromInt(S.Build.Points[I]));}
        for(const auto& A:S.Build.Actives)
        {Field(FString::Printf(TEXT("active_%u"),uint32(A.Slot)),A.DefinitionId.ToString()+(A.bNonAttack?TEXT(":non_attack"):TEXT(":attack")));}
        for(int32 I=0;I<S.Build.Cards.Num();++I)
        {
            const auto& C=S.Build.Cards[I];
            Field(FString::Printf(TEXT("card_%d"),I),FString::Printf(TEXT("%s:%u:%s:%u"),*C.DefinitionId.ToString(),uint32(C.Target.Kind),*C.Target.Active.ToString(),uint32(C.Target.Element)));
        }
    };
    auto Interval=LatestSample;Interval.AtMs-=Baseline.AtMs;Interval.Build=Baseline.Build;
    if(LatestSample.BuildRevision!=Baseline.BuildRevision){Interval.BuildRevision=0;}
    for(int32 I=0;I<Interval.Facts.Num();++I){Interval.Facts[I]-=Baseline.Facts[I];}
    Append(TEXT("interval"),Interval);Append(TEXT("A"),TrialA);Append(TEXT("B"),TrialB);
    FPlatformApplicationMisc::ClipboardCopy(*CSV);ShowFeedback(TEXT("已复制 CSV；金额列保留 P2，计数列为整数。"));
}
int32 LDDevPanel::BudgetSegment(bool bUnlimited,int32 Level)
{
    if(bUnlimited){return 0;}
    // The highest real-check level at or below the player's level lights (a real check sets exactly its level).
    for(int32 Index=int32(UE_ARRAY_COUNT(LDPracticeRoom::BudgetLevels))-1;Index>=0;--Index)
    {
        if(Level>=LDPracticeRoom::BudgetLevels[Index]){return Index+1;}
    }
    return INDEX_NONE;
}
bool LDDevPanel::StripShown(bool bPractice,bool bBuildPageUp,bool bDrawerOpen)
{
    return bPractice&&!bBuildPageUp&&!bDrawerOpen;
}
UWidget* ULDDevTestPanel::BuildStrip()
{
    // Three toggles on the dark glass of the drawer: world buttons, so a click never takes keyboard focus from the game.
    auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>();
    const auto Segment=[this,Row](const FString& Label,TFunction<void()> Action,FName Name,float Gap)
    {
        ULDCommandButton* Button=LDWidgets::Button(WidgetTree,Label,MoveTemp(Action),true,Name);
        auto Style=Button->GetStyle();Style.NormalPadding=FMargin(12,6);Style.PressedPadding=Style.NormalPadding;Button->SetStyle(Style);
        UHorizontalBoxSlot* Place=Row->AddChildToHorizontalBox(Button);Place->SetPadding(FMargin(0,0,Gap,0));Place->SetVerticalAlignment(VAlign_Center);
        return Button;
    };
    const auto Caption=[this,Row](const FString& Label,float Left)
    {
        UTextBlock* Words=LDWidgets::Text(WidgetTree,Label,15);Words->SetColorAndOpacity(DevPanelAccent);
        UHorizontalBoxSlot* Place=Row->AddChildToHorizontalBox(Words);Place->SetPadding(FMargin(Left,0,8,0));Place->SetVerticalAlignment(VAlign_Center);
    };
    Caption(TEXT("连招"),0.f);
    const int64 Budgets[]={LDPracticeRoom::UnlimitedBudget,LDPracticeRoom::BudgetLevels[0],LDPracticeRoom::BudgetLevels[1]};
    for(int32 Index=0;Index<int32(UE_ARRAY_COUNT(Budgets));++Index)
    {
        const int64 Amount=Budgets[Index];
        BudgetButtons.Add(Segment(LDPracticeRoom::BudgetLabel(Amount),[this,Amount](){Send(ELDDevTestOp::SetPracticeBudget,Amount);},
            FName(*FString::Printf(TEXT("PracticeBudget%d"),Index)),Index+1<int32(UE_ARRAY_COUNT(Budgets))?4.f:0.f));
    }
    Caption(TEXT("陪练"),22.f);
    for(int32 Index=0;Index<=int32(ELDPracticeSparring::EmblemRunner);++Index)
    {
        const ELDPracticeSparring Mode=ELDPracticeSparring(Index);
        ULDCommandButton* Button=Segment(LDPracticeRoom::SparringLabel(Mode),[this,Index](){Send(ELDDevTestOp::SetPracticeSparring,Index);},
            FName(*FString::Printf(TEXT("PracticeSparring%d"),Index)),Index<int32(ELDPracticeSparring::EmblemRunner)?4.f:0.f);
        SparringButtons.Add(Button);
    }
    Caption(TEXT("街区"),22.f);
    ResetButton=Segment(TEXT("一键复原街区"),[this](){Send(ELDDevTestOp::ResetPracticeBlock);},TEXT("PracticeReset"),4.f);
    DuelButton=Segment(TEXT("好友斗牛 PK：关"),[this]()
    {
        const ALDPracticeRoomState* Room=ALDPracticeRoomState::Find(GetWorld());
        Send(ELDDevTestOp::SetPracticeDuel,Room&&Room->bDuel?0:1);
    },TEXT("PracticeDuel"),0.f);
    auto* StripGlass=WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(),TEXT("PracticeStrip"));
    StripGlass->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White,10.f,Bright.CopyWithNewOpacity(.22f),1.f));
    StripGlass->SetBrushColor(FLinearColor(FColor(10,15,21,222)));
    StripGlass->SetPadding(FMargin(18,8));StripGlass->SetContent(Row);
    return StripGlass;
}
void ULDDevTestPanel::PresentStrip(const FLDProgressionView* P,const FLDCombatOwnerView* C,bool bHost)
{
    const int32 Lit=LDDevPanel::BudgetSegment(C&&C->bUnlimitedSkills,P&&P->bValid?int32(P->Level):0);
    for(int32 Index=0;Index<BudgetButtons.Num();++Index)
    {
        if(BudgetButtons[Index]){LDWidgets::SetLook(BudgetButtons[Index],Index==Lit?LDUIPaint::EButton::TagOn:LDUIPaint::EButton::Normal);}
    }
    const ALDPracticeRoomState* Room=ALDPracticeRoomState::Find(GetWorld());
    for(int32 Index=0;Index<SparringButtons.Num();++Index)
    {
        ULDCommandButton* Button=SparringButtons[Index];
        if(!Button){continue;}
        const ELDPracticeSparring Mode=ELDPracticeSparring(Index);
        const bool bAvailable=LDPracticeRoom::IsSparringAvailable(Mode);
        LDWidgets::SetLook(Button,Room&&Room->Sparring==Mode?LDUIPaint::EButton::TagOn:LDUIPaint::EButton::Normal);
        if(Button->GetIsEnabled()!=(bHost&&bAvailable)){Button->SetIsEnabled(bHost&&bAvailable);}
        if(!bAvailable){Button->SetToolTipText(FText::FromString(TEXT("这块练功场暂时开不了这个陪练")));}
        else if(!bHost){Button->SetToolTipText(FText::FromString(TEXT("陪练由房主切换")));}
    }
    for(ULDCommandButton* Button:{ResetButton.Get(),DuelButton.Get()})
    {
        if(Button&&Button->GetIsEnabled()!=bHost){Button->SetIsEnabled(bHost);if(!bHost){Button->SetToolTipText(FText::FromString(TEXT("由房主操作")));}}
    }
    if(DuelButton)
    {
        const bool bDuel=Room&&Room->bDuel;
        LDWidgets::SetLook(DuelButton,bDuel?LDUIPaint::EButton::TagOn:LDUIPaint::EButton::Normal);
        SetText(Cast<UTextBlock>(DuelButton->GetContent()),bDuel?TEXT("好友斗牛 PK：开"):TEXT("好友斗牛 PK：关"));
    }
}
void ULDDevTestPanel::ApplyVisibility()
{
    const auto Show=[](UWidget* Widget,bool bShow)
    {
        const ESlateVisibility Wanted=bShow?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed;
        if(Widget&&Widget->GetVisibility()!=Wanted){Widget->SetVisibility(Wanted);}
    };
    Show(MainFrame,bOpen);
    Show(PracticeStrip,bStripShown);
    const ESlateVisibility Whole=bOpen||bStripShown?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed;
    if(GetVisibility()!=Whole){SetVisibility(Whole);}
}bool ULDDevTestPanel::IsStripHit(FVector2D Absolute) const
{
    return bStripShown&&PracticeStrip&&PracticeStrip->IsVisible()&&PracticeStrip->GetCachedGeometry().IsUnderLocation(Absolute);
}
