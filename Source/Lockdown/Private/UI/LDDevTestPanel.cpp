#include "UI/LDDevTestPanel.h"
#include "Framework/LDPacingTypes.h"
#include "Development/LDBreakoutPresets.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Framework/LDGameState.h"
#include "Development/LDProgressionRules.h"
#include "UI/LDHUD.h"
#include "UI/LDChoicesPanel.h"
#include "Engine/World.h"
#include "UI/LDHUDModel.h"
#include "UI/LDTerms.h"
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
#include "HAL/PlatformApplicationMisc.h"
#include "Styling/CoreStyle.h"
#include "Brushes/SlateColorBrush.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDUIFonts.h"

namespace
{
const TCHAR* const DevPanelSyncing=TEXT("同步中");
const FLinearColor DevPanelBright(.9f,.94f,.96f),DevPanelSecondary(.74f,.81f,.85f),DevPanelDim(.55f,.63f,.68f),
    DevPanelHeading(1,.82f,.4f),DevPanelWarning(1.f,.70f,.45f),DevPanelCard(.045f,.075f,.105f,1);
void DevPanelSetText(UTextBlock* Label,const FString& Value)
{
    if(Label&&!Label->GetText().ToString().Equals(Value,ESearchCase::CaseSensitive)){Label->SetText(FText::FromString(Value));}
}
void DevPanelShow(UWidget* Target,bool bShow,ESlateVisibility Shown)
{
    const ESlateVisibility Wanted=bShow?Shown:ESlateVisibility::Collapsed;
    if(Target&&Target->GetVisibility()!=Wanted){Target->SetVisibility(Wanted);}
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

TSharedRef<SWidget> ULDDevTestPanel::RebuildWidget()
{
    if(!MainPanel)
    {
        auto MakeText=[this](const FString& Value,int32 FontSize,const FLinearColor& TextColor,bool bWrap)
        {
            UTextBlock* Label=LDWidgets::Text(WidgetTree,Value,FontSize);Label->SetColorAndOpacity(TextColor);Label->SetAutoWrapText(bWrap);return Label;
        };
        auto MakeBox=[this](const FString& Hint,FName Name)
        {
            auto* Box=WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(),Name);
            Box->SetHintText(FText::FromString(Hint));
            FEditableTextBoxStyle Style=Box->GetWidgetStyle();Style.TextStyle.SetFont(LDUIFonts::Font(LDUIFonts::ERole::Body,15));Style.Padding=FMargin(8,5);
            Box->SetWidgetStyle(Style);Box->SetForegroundColor(FLinearColor(.04f,.07f,.07f));Box->SetClearKeyboardFocusOnCommit(false);
            auto* Width=WidgetTree->ConstructWidget<USizeBox>();Width->SetWidthOverride(110);Width->SetContent(Box);
            return TPair<UEditableTextBox*,UWidget*>(Box,Width);
        };
        auto* Root=WidgetTree->ConstructWidget<UVerticalBox>();
        auto* Top=WidgetTree->ConstructWidget<UHorizontalBox>();Root->AddChildToVerticalBox(Top);
        Top->AddChildToHorizontalBox(MakeText(TEXT("测试模式"),LDHUDStyle::TypeHeading,DevPanelWarning,false))->SetVerticalAlignment(VAlign_Center);
        UHorizontalBoxSlot* NoteSlot=Top->AddChildToHorizontalBox(MakeText(TEXT("加点、技能和构筑仅对自己生效"),LDHUDStyle::TypeCaption,DevPanelDim,false));
        NoteSlot->SetPadding(FMargin(12,0,0,0));NoteSlot->SetVerticalAlignment(VAlign_Center);NoteSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        Top->AddChildToHorizontalBox(LDWidgets::Button(WidgetTree,TEXT("关闭"),[this](){ClosePanel();},false,TEXT("DevTestClose")));
        StatusText=MakeText(DevPanelSyncing,LDHUDStyle::TypeBody,DevPanelBright,true);
        Root->AddChildToVerticalBox(StatusText)->SetPadding(FMargin(0,8,0,0));
        FeedbackLine=MakeText(TEXT(""),LDHUDStyle::TypeSmall,DevPanelSecondary,true);
        Root->AddChildToVerticalBox(FeedbackLine)->SetPadding(FMargin(0,4,0,0));

        auto* Sections=WidgetTree->ConstructWidget<UVerticalBox>();
        UVerticalBox* Body=Sections;
        auto Heading=[&](const FString& Title){Body->AddChildToVerticalBox(MakeText(Title,LDHUDStyle::TypeText,DevPanelHeading,false))->SetPadding(FMargin(0,10,0,4));};
        auto Row=[&](){auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();Body->AddChildToVerticalBox(Line)->SetPadding(FMargin(0,0,0,4));return Line;};
        auto AddButton=[&](UHorizontalBox* Line,const FString& Label,TFunction<void()> Callback,FName Name)
        {
            auto* Button=LDWidgets::Button(WidgetTree,Label,MoveTemp(Callback),false,Name);
            Line->AddChildToHorizontalBox(Button)->SetPadding(FMargin(6,0,0,0));
            return Button;
        };

        auto MakeVFXPicker=[this](FName Name)
        {
            auto* Picker=WidgetTree->ConstructWidget<ULDDevTestPicker>(ULDDevTestPicker::StaticClass(),Name);
            const FSlateColorBrush Base(LDBroadcast::Grey),Hover(LDBroadcast::White),Selected(LDBroadcast::Orange);
            FComboBoxStyle Combo=Picker->GetWidgetStyle();
            Combo.ComboButtonStyle.ButtonStyle.SetNormal(Base).SetHovered(Hover).SetPressed(Selected);
            Combo.ComboButtonStyle.MenuBorderBrush=Base;
            Picker->SetWidgetStyle(Combo);
            FTableRowStyle Rows=Picker->GetItemStyle();
            Rows.SetEvenRowBackgroundBrush(Base).SetOddRowBackgroundBrush(Base);
            Rows.SetEvenRowBackgroundHoveredBrush(Hover).SetOddRowBackgroundHoveredBrush(Hover);
            Rows.SetActiveBrush(Selected).SetInactiveBrush(Selected);
            Rows.SetActiveHoveredBrush(Selected).SetInactiveHoveredBrush(Selected);
            Rows.SetTextColor(LDBroadcast::Ink).SetSelectedTextColor(LDBroadcast::Ink);
            Picker->SetItemStyle(Rows);
            return Picker;
        };
        VFXSection=WidgetTree->ConstructWidget<UVerticalBox>();
        Body->AddChildToVerticalBox(VFXSection);
        VFXSection->SetVisibility(ESlateVisibility::Collapsed);
        VFXSection->AddChildToVerticalBox(MakeText(TEXT("特效测试场"),LDHUDStyle::TypeText,DevPanelHeading,false));
        auto TestRow=[this]()
        {
            UHorizontalBox* Line=WidgetTree->ConstructWidget<UHorizontalBox>();
            VFXSection->AddChildToVerticalBox(Line)->SetPadding(FMargin(0,4,0,0));
            return Line;
        };
        {
            UHorizontalBox* Line=TestRow();
            const auto Points=MakeBox(TEXT("点数"),TEXT("VFXTestPointAmount"));
            Line->AddChildToHorizontalBox(Points.Value);
            AddButton(Line,TEXT("给予属性点"),[this,Box=Points.Key]()
            {
                SendAmount(ELDDevTestOp::GrantTestPoints,Box->GetText().ToString());
            },TEXT("VFXTestGrantPoints"));
        }
        {
            UHorizontalBox* Line=TestRow();
            SkillPicker=MakeVFXPicker(TEXT("VFXTestSkillPicker"));
            Line->AddChildToHorizontalBox(SkillPicker)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            AddButton(Line,TEXT("装备技能"),[this]()
            {
                const int32 Index=SkillPicker->GetSelectedIndex();
                ALDPlayerController* PC=Cast<ALDPlayerController>(GetOwningPlayer());
                if(!SkillOptions.IsValidIndex(Index)||!PC||!PC->HUDUI||!PC->HUDUI->ChoicesPanel){return;}
                const auto& Skill=SkillOptions[Index];
                if(!PC->HUDUI->ChoicesPanel->SetDelivery(Skill.Key,Skill.Value))
                {
                    ShowFeedback(TEXT("技能未更换，请检查当前技能与请求状态。"));
                }
            },TEXT("VFXTestEquipSkill"));
        }
        {
            UHorizontalBox* Line=TestRow();
            CardPicker=MakeVFXPicker(TEXT("VFXTestCardPicker"));
            Line->AddChildToHorizontalBox(CardPicker)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            AddButton(Line,TEXT("给予一张"),[this]()
            {
                const int32 Index=CardPicker->GetSelectedIndex();
                if(CardOptions.IsValidIndex(Index)){Send(ELDDevTestOp::GrantCard,1,CardOptions[Index]);}
            },TEXT("VFXTestGrantCard"));
            AddButton(Line,TEXT("打开构筑页"),[this]()
            {
                if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()); PC&&PC->HUDUI){PC->HUDUI->ToggleWorkshop();}
            },TEXT("VFXTestOpenBuild"));
        }
        {
            UHorizontalBox* Line=TestRow();
            DummyHealthState=MakeText(TEXT("假人生命"),LDHUDStyle::TypeBody,DevPanelBright,false);
            Line->AddChildToHorizontalBox(DummyHealthState)->SetVerticalAlignment(VAlign_Center);
            DummyHealthButton=AddButton(Line,TEXT("切换无限生命"),[this]()
            {
                const auto* State=GetWorld()->GetGameState<ALDGameState>();
                if(State){Send(ELDDevTestOp::SetDummyInfiniteHealth,State->DemoLobby.bVFXDummyInfiniteHealth?0:1);}
            },TEXT("VFXTestToggleDummyHealth"));
        }

        {
            UHorizontalBox* Line=Row();
            auto* Toggle=AddButton(Line,TEXT("无限技能：关"),[this]()
            {
                if(const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())) {Send(ELDDevTestOp::SetNoCooldown,PC->CombatView.bUnlimitedSkills?0:1);}
            },TEXT("DevTestNoCooldown"));
            NoCooldownLabel=CastChecked<UTextBlock>(Toggle->GetContent());
            ReturnFromPracticeButton=AddButton(Line,TEXT("全员返回大厅"),[this]()
            {
                if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->ReturnFromPractice();}
            },TEXT("VFXTestReturnToLobby"));
        }
        DeveloperSection=WidgetTree->ConstructWidget<UVerticalBox>();
        Sections->AddChildToVerticalBox(DeveloperSection);
        Body=DeveloperSection;
        Heading(TEXT("场景测试"));
        {
            UHorizontalBox* Line = Row();
            AddButton(Line,TEXT("自由镜头 / 传送（T）"),[this]()
            {if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())) {ClosePanel();PC->ToggleDevFreeCamera();}},TEXT("DevTestFreeCamera"));
            AddButton(Line,TEXT("开启和平模式"),[this](){Send(ELDDevTestOp::SetPeaceful,1);},TEXT("DevTestPeaceOn"));
            AddButton(Line,TEXT("关闭和平模式"),[this](){Send(ELDDevTestOp::SetPeaceful,0);},TEXT("DevTestPeaceOff"));
        }
        {
            UHorizontalBox* Line = Row();
            AddButton(Line,TEXT("开启生命不减"),[this](){Send(ELDDevTestOp::SetInvulnerable,1);},TEXT("DevTestInvulnerableOn"));
            AddButton(Line,TEXT("关闭生命不减"),[this](){Send(ELDDevTestOp::SetInvulnerable,0);},TEXT("DevTestInvulnerableOff"));
        }
        Body->AddChildToVerticalBox(MakeText(TEXT("T 切换镜头与传送 · WASD 移动 · Q/E 升降 · 右键转向 · Shift 加速 · Ctrl+回车 打开/关闭"),13,DevPanelDim,true));

        Heading(TEXT("资源与重复试验"));
        {
            UHorizontalBox* Line=Row();
            const auto XP=MakeBox(LDTerms::Experience,TEXT("DevTestXPAmount"));XPBox=XP.Key;Line->AddChildToHorizontalBox(XP.Value)->SetVerticalAlignment(VAlign_Center);
            AddButton(Line,LDDevTest::OpLabel(ELDDevTestOp::GrantExperience),[this](){SendAmount(ELDDevTestOp::GrantExperience,XPBox->GetText().ToString());},TEXT("DevTestXP"));
        }
        {
            UHorizontalBox* Line=Row();
            AddButton(Line,LDDevTest::OpLabel(ELDDevTestOp::RefillResources),[this](){Send(ELDDevTestOp::RefillResources);},TEXT("DevTestRefill"));
            AddButton(Line,TEXT("重置冷却"),[this](){Send(ELDDevTestOp::ResetCooldowns);},TEXT("DevTestCooldowns"));
            AddButton(Line,TEXT("重置到开局"),[this](){Send(ELDDevTestOp::ResetToMatchStart);},TEXT("DevTestReset"));
        }
        {
            UHorizontalBox* Line=Row();
            const auto Momentum=MakeBox(LDTerms::Momentum,TEXT("DevTestMomentumAmount"));MomentumBox=Momentum.Key;Line->AddChildToHorizontalBox(Momentum.Value)->SetVerticalAlignment(VAlign_Center);
            AddButton(Line,LDDevTest::OpLabel(ELDDevTestOp::SetMomentum),[this]()
            {
                // Zero is a valid momentum, so this box takes any whole number from 0, not only a positive one.
                int64 Points=0;
                if(LDDevTest::ParseScaled(MomentumBox->GetText().ToString(),0,Points)){Send(ELDDevTestOp::SetMomentum,Points);}
                else{ShowFeedback(FString::Printf(TEXT("%s：请输入不小于 0 的整数"),LDDevTest::OpLabel(ELDDevTestOp::SetMomentum)));}
            },TEXT("DevTestMomentum"));
        }

        // Spec §7.6: one click puts the own contender into a P2 breakout sample (reset, max level, its skills, points and cards).
        Heading(TEXT("质变样板（重置后一键配好满级构筑）"));
        {
            UHorizontalBox* Line=nullptr;
            int32 Count=0;
            for(const FLDBreakoutPreset& Preset:LDBreakoutPresets::All())
            {
                if(Count++%3==0){Line=Row();}
                const FName Id(Preset.Id);
                AddButton(Line,Preset.Label,[this,Id](){Send(ELDDevTestOp::ApplyBreakoutPreset,0,Id);},FName(*(FString(TEXT("DevTestBreakout_"))+Preset.Id)));
            }
        }

        // Spec §12: an ownerless ground state at the own foot (it acts on everyone, the own body included).
        Heading(TEXT("地面状态（脚下生成，无主，对所有人生效）"));
        {
            UHorizontalBox* Line=Row();
            static const TCHAR* const Names[]={TEXT("水洼"),TEXT("冰面"),TEXT("火场"),TEXT("毒雾"),TEXT("电场"),TEXT("风雪区")};
            for(int32 Kind=1;Kind<=6;++Kind)
            {
                if(Kind==4){Line=Row();}
                AddButton(Line,Names[Kind-1],[this,Kind](){Send(ELDDevTestOp::SpawnGroundState,Kind);},FName(*FString::Printf(TEXT("DevTestGround%d"),Kind)));
            }
        }

        Heading(TEXT("测试属性（叠加在构筑之上，0 去掉该项）"));
        StatBoxes.Reset();StatLines.Reset();
        const TConstArrayView<LDDevTest::FStatField> Fields=LDDevTest::StatFields();
        for(int32 Index=0;Index<Fields.Num();++Index)
        {
            const LDDevTest::FStatField& Field=Fields[Index];
            auto* Lines=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* Head=WidgetTree->ConstructWidget<UHorizontalBox>();Lines->AddChildToVerticalBox(Head);
            Head->AddChildToHorizontalBox(MakeText(LDDevPanel::StatLabel(Field),LDHUDStyle::TypeBody,DevPanelBright,false))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            const auto Box=MakeBox(Field.Decimals?TEXT("两位小数"):TEXT("整数"),FName(*FString::Printf(TEXT("DevTestAttrValue%s"),Field.ConsoleName)));
            Head->AddChildToHorizontalBox(Box.Value)->SetVerticalAlignment(VAlign_Center);
            Head->AddChildToHorizontalBox(LDWidgets::Button(WidgetTree,TEXT("设置"),[this,Index](){SendStat(Index,StatBoxes[Index]->GetText().ToString());},
                false,FName(*FString::Printf(TEXT("DevTestAttr%s"),Field.ConsoleName))))->SetPadding(FMargin(6,0,0,0));
            UTextBlock* Current=MakeText(DevPanelSyncing,LDHUDStyle::TypeCaption,DevPanelSecondary,true);
            Lines->AddChildToVerticalBox(Current)->SetPadding(FMargin(0,2,0,0));
            UBorder* Card=LDWidgets::Panel(WidgetTree,Lines,FMargin(10,6));Card->SetBrushColor(DevPanelCard);
            Body->AddChildToVerticalBox(Card)->SetPadding(FMargin(0,0,0,4));
            StatBoxes.Add(Box.Key);StatLines.Add(Current);
        }
        {
            UHorizontalBox* Line=Row();
            AddButton(Line,TEXT("清除全部测试属性"),[this](){Send(ELDDevTestOp::ClearAttributes);},TEXT("DevTestClearAttr"));
        }

        Heading(TEXT("五维加点（用自己的未分配点数，不需要安全窗）"));
        PointList=WidgetTree->ConstructWidget<UVerticalBox>();Body->AddChildToVerticalBox(PointList);

        // Local presentation tunables (ld.Feel.*), stepped on this client for this run; they send nothing to the server.
        Heading(TEXT("打击感与特效（只在本机、本次运行；试玩初值，不是批准值）"));
        FeelValues.Reset();
        const TConstArrayView<LDHitFeel::FField> Feel=LDHitFeel::Fields();
        for(int32 Index=0;Index<Feel.Num();++Index)
        {
            UHorizontalBox* Line=Row();
            Line->AddChildToHorizontalBox(MakeText(FString::Printf(TEXT("%s · %s"),Feel[Index].Section,Feel[Index].Label),LDHUDStyle::TypeBody,DevPanelBright,false))
                ->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            UTextBlock* Value=MakeText(LDHitFeel::Current(Index),LDHUDStyle::TypeBody,DevPanelSecondary,false);
            UHorizontalBoxSlot* ValueSlot=Line->AddChildToHorizontalBox(Value);ValueSlot->SetPadding(FMargin(10,0,0,0));ValueSlot->SetVerticalAlignment(VAlign_Center);
            AddButton(Line,TEXT("-"),[this,Index](){LDHitFeel::Step(Index,-1);PresentFeel();},FName(*FString::Printf(TEXT("DevTestFeel_%d_Down"),Index)));
            AddButton(Line,TEXT("+"),[this,Index](){LDHitFeel::Step(Index,1);PresentFeel();},FName(*FString::Printf(TEXT("DevTestFeel_%d_Up"),Index)));
            FeelValues.Add(Value);
        }
        {
            UHorizontalBox* Line=Row();
            AddButton(Line,TEXT("全部恢复初值"),[this](){LDHitFeel::ResetAll();PresentFeel();},TEXT("DevTestFeelReset"));
            AddButton(Line,TEXT("复制当前调参"),[this]()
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
                if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()))
                {
                    PC->PostIntentNotice(TEXT("已复制打击感当前调参到剪贴板"));
                }
            },TEXT("DevTestFeelCopy"));
        }

        auto* Host=WidgetTree->ConstructWidget<UVerticalBox>();
        Host->AddChildToVerticalBox(MakeText(TEXT("整局（只限房主）"),LDHUDStyle::TypeText,DevPanelHeading,false))->SetPadding(FMargin(0,10,0,4));
        auto* HostLine=WidgetTree->ConstructWidget<UHorizontalBox>();Host->AddChildToVerticalBox(HostLine);
        Host->AddChildToVerticalBox(LDWidgets::Button(WidgetTree,TEXT("跳过准备，进入场景"),[this](){Send(ELDDevTestOp::SkipPreparation);},false,TEXT("DevTestSkipPreparation")));
        HostLine->AddChildToHorizontalBox(LDWidgets::Button(WidgetTree,TEXT("刷新已清空营地"),[this](){Send(ELDDevTestOp::RefreshCamps);},false,TEXT("DevTestRefreshCamps")));
        HostLine->AddChildToHorizontalBox(LDWidgets::Button(WidgetTree,TEXT("提前开圈"),[this](){Send(ELDDevTestOp::OpenCapture);},false,TEXT("DevTestOpenCapture")))->SetPadding(FMargin(6,0,0,0));
        {
            // P6 spec §11.1: the next match's two daily modifiers (pick the first, then the second), or the ordinary draw.
            Host->AddChildToVerticalBox(MakeText(TEXT("下一局热点（选两个）"),LDHUDStyle::TypeBody,DevPanelSecondary,false))->SetPadding(FMargin(0,8,0,2));
            UHorizontalBox* DailyLine=nullptr;
            for(int32 Id=1;Id<=LDPacing::DailyModifiers;++Id)
            {
                if((Id-1)%6==0){DailyLine=WidgetTree->ConstructWidget<UHorizontalBox>();Host->AddChildToVerticalBox(DailyLine)->SetPadding(FMargin(0,2,0,0));}
                const ELDDailyModifier Modifier=ELDDailyModifier(Id);
                AddButton(DailyLine,LDTerms::DailyName(Modifier),[this,Id]()
                {
                    if(DailyPick==0||DailyPick==Id){DailyPick=Id;return;}
                    const int64 Amount=int64(DailyPick)+16*int64(Id);DailyPick=0;
                    Send(ELDDevTestOp::SetDailyPreset,Amount);
                },FName(*FString::Printf(TEXT("DevTestDaily_%d"),Id)));
            }
            UHorizontalBox* DrawLine=WidgetTree->ConstructWidget<UHorizontalBox>();Host->AddChildToVerticalBox(DrawLine)->SetPadding(FMargin(0,2,0,0));
            AddButton(DrawLine,TEXT("恢复随机"),[this](){DailyPick=0;Send(ELDDevTestOp::SetDailyPreset,0);},TEXT("DevTestDailyDraw"));
        }
        auto* ClockLine=WidgetTree->ConstructWidget<UHorizontalBox>();Host->AddChildToVerticalBox(ClockLine);
        AddButton(ClockLine,TEXT("暂停倒计时"),[this](){Send(ELDDevTestOp::SetCountdownPaused,1);},TEXT("DevTestPauseCountdown"));
        AddButton(ClockLine,TEXT("恢复倒计时"),[this](){Send(ELDDevTestOp::SetCountdownPaused,0);},TEXT("DevTestResumeCountdown"));
        AddButton(ClockLine,TEXT("跳到阶段末"),[this](){Send(ELDDevTestOp::AdvanceCountdown,3600);},TEXT("DevTestAdvanceCountdown"));
        AddButton(ClockLine,TEXT("直接结算"),[this](){Send(ELDDevTestOp::DecideMatch,0);},TEXT("DevTestDecideMatch"));
        HostSection=Host;Body->AddChildToVerticalBox(Host);Host->SetVisibility(ESlateVisibility::Collapsed);

        auto* Scroll=WidgetTree->ConstructWidget<UScrollBox>();Scroll->SetClipping(EWidgetClipping::ClipToBounds);Scroll->AddChild(Sections);
        auto* HeightBox=WidgetTree->ConstructWidget<USizeBox>();HeightBox->SetMaxDesiredHeight(560);HeightBox->SetContent(Scroll);
        Root->AddChildToVerticalBox(HeightBox)->SetPadding(FMargin(0,8,0,0));
        Root->AddChildToVerticalBox(MakeText(TEXT("测试结果不算无作弊对局；数值只用于试验，不是批准的平衡值。"),LDHUDStyle::TypeCaption,DevPanelDim,true))->SetPadding(FMargin(0,8,0,0));
        MainPanel=LDWidgets::Panel(WidgetTree,Root,FMargin(20));
        auto* WidthBox=WidgetTree->ConstructWidget<USizeBox>();WidthBox->SetWidthOverride(760);WidthBox->SetContent(MainPanel);
        auto* Frame=WidgetTree->ConstructWidget<UBorder>();Frame->SetBrushColor(FLinearColor::Transparent);Frame->SetHorizontalAlignment(HAlign_Center);Frame->SetVerticalAlignment(VAlign_Top);
        Frame->SetPadding(FMargin(0,110,0,0));Frame->SetVisibility(ESlateVisibility::SelfHitTestInvisible);Frame->SetContent(WidthBox);
        WidgetTree->RootWidget=Frame;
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

void ULDDevTestPanel::BuildCatalog(const FLDDemoContentDefinitions& Content)
{
    // Rows are built once from the catalog this process plays. A hot reload changes numbers only, never the ids, so
    // later presents refresh the texts in place and every stable button name keeps naming one widget.
    if(bCatalogBuilt||!PointList){return;}
    bCatalogBuilt=true;
    auto MakeText=[this](const FString& Value,int32 FontSize,const FLinearColor& TextColor)
    {
        UTextBlock* Label=LDWidgets::Text(WidgetTree,Value,FontSize);Label->SetColorAndOpacity(TextColor);ScaleNewText(Label);return Label;
    };
    auto MakeButton=[this](const FString& Label,TFunction<void()> Callback,const FString& Name)
    {
        ULDCommandButton* Button=LDWidgets::Button(WidgetTree,Label,MoveTemp(Callback),false,FName(*Name));
        ScaleNewText(Cast<UTextBlock>(Button->GetContent()));return Button;
    };
    for(const FLDDemoStatDefinition* StatRow:Content.StatsInDesignOrder())
    {
        const FLDDemoStatDefinition& Stat=*StatRow;
        const FName Id(*Stat.Id);
        ShownStats.Add(Id);
        auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();PointList->AddChildToVerticalBox(Line)->SetPadding(FMargin(0,0,0,3));
        UTextBlock* Name=MakeText(TEXT(""),LDHUDStyle::TypeBody,DevPanelBright);Line->AddChildToHorizontalBox(Name)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        UTextBlock* Held=MakeText(TEXT(""),LDHUDStyle::TypeCaption,DevPanelDim);
        UHorizontalBoxSlot* HeldSlot=Line->AddChildToHorizontalBox(Held);HeldSlot->SetPadding(FMargin(10,0,0,0));HeldSlot->SetVerticalAlignment(VAlign_Center);
        Line->AddChildToHorizontalBox(MakeButton(TEXT("+1"),[this,Id](){Send(ELDDevTestOp::AllocatePoints,1,Id);},TEXT("DevTestPoint_")+Stat.Id))
            ->SetPadding(FMargin(8,0,0,0));
        Line->AddChildToHorizontalBox(MakeButton(TEXT("全部"),[this,Id](){Send(ELDDevTestOp::AllocatePoints,ShownUnspent,Id);},TEXT("DevTestPointsAll_")+Stat.Id))
            ->SetPadding(FMargin(6,0,0,0));
        PointNames.Add(Name);PointHeld.Add(Held);
    }
}

TSharedRef<SWidget> ULDDevTestPicker::RebuildWidget()
{
    InitFont(LDUIFonts::Font(LDUIFonts::ERole::Body,LDHUDStyle::TypeBody));
    InitForegroundColor(LDBroadcast::Ink);
    return Super::RebuildWidget();
}

void ULDDevTestPanel::BuildVFXCatalog(const FLDDemoContentDefinitions& Content)
{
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
        CardPicker->AddOption(FString::Printf(TEXT("%s · %s  (%s)"),Kind,*LDHUD::ContentName(&Content,Card.Id),*Card.Id));
        CardOptions.Add(FName(*Card.Id));
    }
    if(!SkillOptions.IsEmpty()){SkillPicker->SetSelectedIndex(0);}
    if(!CardOptions.IsEmpty()){CardPicker->SetSelectedIndex(0);}
}

void ULDDevTestPanel::PresentFeel()
{
    for(int32 Index=0;Index<FeelValues.Num();++Index){DevPanelSetText(FeelValues[Index],LDHitFeel::Current(Index));}
}

void ULDDevTestPanel::Present(const FLDProgressionView* Progression,const FLDCombatOwnerView* Combat,const FLDDemoContentDefinitions* Content,bool bHost)
{
    if(!MainPanel){return;}
    if(Content){BuildCatalog(*Content);}
    PresentFeel();
    const auto* PC = Cast<ALDPlayerController>(GetOwningPlayer());
    DevPanelSetText(NoCooldownLabel,PC && PC->CombatView.bUnlimitedSkills ? TEXT("无限技能：开") : TEXT("无限技能：关"));
    const bool bTestMap=ALDVFXTestGameMode::IsTestWorld(GetWorld());
    DevPanelSetText(StatusText,bTestMap?LDDevPanel::StatusLine(Progression):LDDevPanel::StatusLine(Progression)
        + (PC && PC->bDevPeaceful ? TEXT(" · 和平模式：开") : TEXT(" · 和平模式：关")));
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
    if(bTestMap&&Content&&SkillOptions.IsEmpty()){BuildVFXCatalog(*Content);}
    DevPanelShow(VFXSection,bTestMap,ESlateVisibility::SelfHitTestInvisible);
    DevPanelShow(DeveloperSection,!bTestMap,ESlateVisibility::SelfHitTestInvisible);
    DevPanelShow(DummyHealthButton,bHost&&bTestMap,ESlateVisibility::Visible);
    DevPanelShow(ReturnFromPracticeButton,bHost&&bTestMap,ESlateVisibility::Visible);
    if(bTestMap)
    {
        if(const auto* State=GetWorld()->GetGameState<ALDGameState>())
        {
            DevPanelSetText(DummyHealthState,State->DemoLobby.bVFXDummyInfiniteHealth?TEXT("假人无限生命：开"):TEXT("假人无限生命：关"));
        }
    }
    DevPanelShow(HostSection,bHost,ESlateVisibility::SelfHitTestInvisible);
}

void ULDDevTestPanel::ShowFeedback(const FString& Text)
{
    Feedback=Text;
    DevPanelSetText(FeedbackLine,Text);
}

bool ULDDevTestPanel::Send(ELDDevTestOp Op,int64 Amount,FName Definition,uint8 SlotIndex,uint8 Stat)
{
    if(!Submit){ShowFeedback(TEXT("测试命令通道不可用"));return false;}
    // A Listen Host answers inside Submit, so "sent" is shown first and the authority's answer replaces it.
    ShowFeedback(FString::Printf(TEXT("%s 已发送"),LDDevTest::OpLabel(Op)));
    ELDGrowthReason Reason=ELDGrowthReason::None;
    if(Submit(Op,Amount,Reason,Definition,SlotIndex,Stat)==0)
    {
        ShowFeedback(FString::Printf(TEXT("%s 没有发送（%s）"),LDDevTest::OpLabel(Op),LDGrowthWire::ReasonName(Reason)));
        return false;
    }
    return true;
}

bool ULDDevTestPanel::SendAmount(ELDDevTestOp Op,const FString& Text)
{
    int64 Amount=0;
    if(!LDDevTest::ParseAmount(Text,Amount))
    {
        ShowFeedback(FString::Printf(TEXT("%s：请输入正整数（最多 18 位）"),LDDevTest::OpLabel(Op)));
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
        ShowFeedback(FString::Printf(TEXT("%s：请输入不小于 0 的数%s"),*LDDevPanel::StatLabel(Field),Field.Decimals?TEXT("，最多两位小数"):TEXT("，只能是整数")));
        return false;
    }
    return Send(ELDDevTestOp::SetAttribute,Amount,NAME_None,0,Field.Stat);
}

void ULDDevTestPanel::HandleResult(const FLDDevTestResult& Result)
{
    ShowFeedback(LDDevPanel::ResultLine(Result));
}
