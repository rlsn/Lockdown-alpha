#include "UI/LDWorkshopModel.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDSkillCraft.h"
#include "Development/LDProgressionRules.h"
#include "UI/LDTerms.h"
#include "UI/LDUIIcons.h"

namespace
{
const FLDDemoAbilityDefinition* WorkshopAbility(const FLDDemoContentDefinitions* Content,FName Id)
{
    if(!Content||Id.IsNone()){return nullptr;}
    const FString Text=Id.ToString();
    return Content->Abilities.FindByPredicate([&Text](const FLDDemoAbilityDefinition& D){return D.Id==Text;});
}
ELDDemoElement WorkshopEffectElement(const FLDDemoEffectDefinition& Effect)
{
    switch(Effect.GetOp())
    {
    case ELDDemoEffectOp::Burn: case ELDDemoEffectOp::ZoneBurn: return ELDDemoElement::Fire;
    case ELDDemoEffectOp::Wet: case ELDDemoEffectOp::ZoneWet: return ELDDemoElement::Water;
    case ELDDemoEffectOp::Electrify: return ELDDemoElement::Electric;
    case ELDDemoEffectOp::Chill: return ELDDemoElement::Chill;
    case ELDDemoEffectOp::Rot: return ELDDemoElement::Rot;
    case ELDDemoEffectOp::BasicElement: case ELDDemoEffectOp::SkillElement:
        return Effect.Element;
    default: return ELDDemoElement::None;
    }
}
void WorkshopAddElement(TArray<ELDDemoElement>& Out,ELDDemoElement Element)
{
    if(Element!=ELDDemoElement::None){Out.AddUnique(Element);}
}
void WorkshopSortElements(TArray<ELDDemoElement>& Elements)
{
    Elements.Sort([](ELDDemoElement A,ELDDemoElement B){return uint8(A)<uint8(B);});
}
FString WorkshopWhole(int64 P2)
{
    return P2%100==0?FString::Printf(TEXT("%lld"),P2/100):FString::Printf(TEXT("%.1f"),double(P2)/100.);
}
FString WorkshopSeconds(int64 Ms)
{
    return Ms%1000==0?FString::Printf(TEXT("%lld 秒"),Ms/1000):FString::Printf(TEXT("%.1f 秒"),double(Ms)/1000.);
}
}

LDWorkshop::FCardFacts LDWorkshop::CardFacts(FName Card,const FLDDemoContentDefinitions* Content)
{
    FCardFacts Facts;
    if(const FLDDemoCardDefinition* Definition=LDHUD::CardDefinitionOf(Content,Card))
    {
        Facts.bKnown=true;Facts.Form=Definition->Form;Facts.Type=Definition->Type;
    }
    return Facts;
}
LDWorkshop::FColumnHead LDWorkshop::ColumnHead(LDHUD::EStorageColumn Column,FName Active,const FString& HolderName,
    const FLDDemoContentDefinitions* Content)
{
    FColumnHead Head;
    if(Column==LDHUD::EStorageColumn::Body)
    {
        Head.Name=LDTerms::ColumnBody;Head.Glyph=HolderName.IsEmpty()?FString(TEXT("?")):HolderName.Left(1);
        return Head;
    }
    if(Column==LDHUD::EStorageColumn::Dash)
    {
        Head.Name=LDTerms::Dash;Head.IconId=LDUIIcons::Dash;Head.Glyph=LDHUD::IconGlyph(Head.Name);
        if(Content)
        {
            const FLDDemoAbilityValues& Values=Content->Character.Dash.Values;
            if(Values.MomentumCostP2>0){Head.Momentum=WorkshopWhole(Values.MomentumCostP2);}
            if(Values.CooldownMs>0){Head.Cooldown=WorkshopSeconds(Values.CooldownMs);}
        }
        return Head;
    }
    if(Active.IsNone()){Head.bEmpty=true;Head.Name=LDTerms::ColumnEmptySlot;return Head;}
    Head.Name=LDHUD::ContentName(Content,Active.ToString());
    Head.IconId=LDHUD::ContentIconId(Content,Active.ToString());
    Head.Glyph=LDHUD::IconGlyph(Head.Name);
    if(const FLDDemoAbilityDefinition* Ability=WorkshopAbility(Content,Active))
    {
        const FLDDemoAbilityValues& Values=Ability->Values;
        Head.Momentum=WorkshopWhole(Values.MomentumCostP2);
        Head.Cooldown=WorkshopSeconds(Values.CooldownMs);
        for(const FLDDemoEffectDefinition& Effect:Values.Effects){WorkshopAddElement(Head.Elements,WorkshopEffectElement(Effect));}
        WorkshopSortElements(Head.Elements);
    }
    return Head;
}

FString LDWorkshop::ReactionName(ELDDemoElement First,ELDDemoElement Second)
{
    // The workshop names unordered pairs.
    return LDTerms::ReactionTerm(uint8(LDCombatElements::ReactionOf(LDCombatElements::FromDemo(First),LDCombatElements::FromDemo(Second))));
}
bool LDWorkshop::FullScreen(bool bRest,ELDRestStep Step,bool bDeadWait)
{
    if(bRest){return Step==ELDRestStep::Build||Step==ELDRestStep::Return;}
    return bDeadWait;
}

LDMilestones::FStatPoints LDWorkshop::BuildMilestonePoints(const FLDGrowthBuild& Build,const FLDDemoContentDefinitions& Content)
{
    LDMilestones::FStatPoints Out;
    const TArray<const FLDDemoStatDefinition*> Order=Content.StatsInDesignOrder();
    for(int32 Index=0;Index<Order.Num()&&Index<Build.StatPoints.Num();++Index){LDMilestones::AddAllocated(Out,Order[Index]->Id,Build.StatPoints[Index]);}
    for(const FLDCardInstance& Card:Build.Cards){if(Card.IsInstalled()){LDMilestones::AddCard(Out,Content,Card.Id);}}
    return Out;
}
LDWorkshop::FBuildChange LDWorkshop::JudgeChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,uint16 Moved,
    TFunctionRef<ELDGrowthReason(const FLDGrowthBuild&,FLDGrowthBuild&)> Apply)
{
    FBuildChange Out;
    if(!View.bValid){return Out;}
    const FLDGrowthBuild Current=LDProgression::BuildFromView(Content,View);
    FLDGrowthBuild After=Current;
    if(Apply(Current,After)!=ELDGrowthReason::None){return Out;}
    Out.bApplies=true;
    Out.Lost=LDHUD::MilestoneShift(Content.Parameters.Milestone,BuildMilestonePoints(Current,Content),BuildMilestonePoints(After,Content),false);
    for(const FLDCardInstance& Card:Current.Cards)
    {
        if(!Card.IsInstalled()||Card.Serial==Moved){continue;}
        const FLDCardInstance* Now=After.FindCard(Card.Serial);
        Out.Returned+=(!Now||!Now->IsInstalled())?1:0;
    }
    return Out;
}
LDWorkshop::FBuildChange LDWorkshop::UninstallChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,
    const LDProgression::FBuildContext& Context,uint16 Serial)
{
    return JudgeChange(View,Content,Serial,[&](const FLDGrowthBuild& Current,FLDGrowthBuild& Out)
        {return LDProgression::ApplyUninstallCard(Content,Current,Serial,Context,Out);});
}
LDWorkshop::FBuildChange LDWorkshop::InstallChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,
    const LDProgression::FBuildContext& Context,uint16 Serial,const FLDCardTarget& Target,uint16 Replacing)
{
    return JudgeChange(View,Content,Serial,[&](const FLDGrowthBuild& Current,FLDGrowthBuild& Out)
        {return LDProgression::ApplyInstallCard(Content,Current,Serial,Target,Context,Out,Replacing);});
}
LDWorkshop::FBuildChange LDWorkshop::DeliveryChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,
    const LDProgression::FBuildContext& Context,uint8 Slot,FName Delivery)
{
    return JudgeChange(View,Content,0,[&](const FLDGrowthBuild& Current,FLDGrowthBuild& Out)
    {
        FName Replaced;TArray<uint16> Reclaimed;
        return LDProgression::ApplySetDelivery(Content,Current,Slot,Delivery,Context,Out,Replaced,Reclaimed);
    });
}
LDWorkshop::FBuildChange LDWorkshop::NonAttackChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,
    const LDProgression::FBuildContext& Context,uint8 Slot,bool bNonAttack)
{
    return JudgeChange(View,Content,0,[&](const FLDGrowthBuild& Current,FLDGrowthBuild& Out)
    {
        TArray<uint16> Reclaimed;
        return LDProgression::ApplySetNonAttack(Content,Current,Slot,bNonAttack,Context,Out,Reclaimed);
    });
}
LDWorkshop::FBuildChange LDWorkshop::RefundChange(const FLDProgressionView& View,const FLDDemoContentDefinitions& Content,FName StatId,int32 Count)
{
    // A single-point refund takes points off that stat only; no card moves.
    const int32 Index=Content.StatDesignIndex(StatId.ToString());
    return JudgeChange(View,Content,0,[&](const FLDGrowthBuild& Current,FLDGrowthBuild& Out)
    {
        if(!Current.StatPoints.IsValidIndex(Index)||Count<=0||Current.StatPoints[Index]<Count){return ELDGrowthReason::NothingToRespec;}
        Out.StatPoints[Index]-=Count;
        return ELDGrowthReason::None;
    });
}
FString LDWorkshop::ReturnedTail(int32 Returned)
{
    return Returned>0?FString::Printf(TEXT(" · 连带卸下 %d 张牌"),Returned):FString();
}
namespace
{
// A copy's effects without its cost row (the cost is said apart).
TArray<FLDDemoEffectDefinition> WorkshopEffectsOf(const FLDDemoAbilityValues& Values)
{
    TArray<FLDDemoEffectDefinition> Out;
    for(const FLDDemoEffectDefinition& Effect:Values.Effects){if(Effect.GetOp()!=ELDDemoEffectOp::CraftCost){Out.Add(Effect);}}
    return Out;
}
int32 WorkshopCount(const TArray<FLDDemoEffectDefinition>& Effects,ELDDemoEffectOp Op)
{
    const FLDDemoEffectDefinition* Row=Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Each){return Each.GetOp()==Op;});
    return Row?Row->Count:0;
}
}
FString LDWorkshop::CopyStackNote(const FLDDemoContentDefinitions& Content,ELDDemoTargetMode Mode,FName Card,int32 CopiesAfter)
{
    const FString Id=Card.ToString();
    const FLDDemoCardDefinition* Definition=Content.Cards.FindByPredicate([&Id](const FLDDemoCardDefinition& Row){return Row.Id==Id;});
    if(!Definition||Definition->Form!=ELDCardForm::Build||CopiesAfter<2){return FString();}
    // A modifier (reshape, hp_cost …) is read by its own handler, not folded by the merge: no claim about the payload then.
    // The skill's element (skill_element) is one per skill, so a second copy's element row adds nothing.
    TArray<FLDDemoEffectDefinition> Folded;
    bool bModifier=false,bElement=false;
    for(const FLDDemoEffectDefinition& Effect:Definition->Effects)
    {
        const ELDDemoEffectOp Op=Effect.GetOp();
        if(Op==ELDDemoEffectOp::SkillElement){bElement=true;}
        else if(Op==ELDDemoEffectOp::CraftCost||LDSkillCraft::IsPayloadOp(Op)){Folded.Add(Effect);}
        else{bModifier=true;}
    }
    TArray<FString> Lines;
    if(bElement){Lines.Add(TEXT("再装一份元素不叠加"));}
    if(bModifier){return FString::Join(Lines,TEXT(" · "));}
    FLDDemoAbilityValues Before,After;
    int64 WindupBefore=0,WindupAfter=0;
    FString Error;
    for(int32 Copy=0;Copy<CopiesAfter;++Copy)
    {
        if((Copy<CopiesAfter-1&&!LDSkillCraft::AddCopy(Mode,Folded,Before,WindupBefore,Error,Definition->NativeId))
            ||!LDSkillCraft::AddCopy(Mode,Folded,After,WindupAfter,Error,Definition->NativeId)){return FString::Join(Lines,TEXT(" · "));}
    }
    const TArray<FLDDemoEffectDefinition> From=WorkshopEffectsOf(Before),To=WorkshopEffectsOf(After);
    bool bSame=From.Num()==To.Num();
    for(int32 Index=0;bSame&&Index<From.Num();++Index)
    {
        bSame=FLDDemoEffectDefinition::StaticStruct()->CompareScriptStruct(&From[Index],&To[Index],PPF_None);
    }
    if(bSame)
    {
        // Only the skill terms stop stacking: every copy still adds a point of its card's stat (LDAttributeProjection).
        const FLDDemoStatDefinition* Stat=Content.Stats.FindByPredicate([Definition](const FLDDemoStatDefinition& Row)
            {return Row.GetNativeId()==Definition->GetStat();});
        const TCHAR* What=bElement?TEXT("再装一份元素和技能效果都不叠加"):TEXT("再装一份技能效果不叠加");
        return Stat?FString::Printf(TEXT("%s，只多 1 点%s"),What,*LDHUD::ContentName(&Content,Stat->Id)):FString(What);
    }
    // A row the merge leaves as it was (AddCopy's "present once" ops, or one whose terms only keep the strongest): that part of
    // the card does not stack. The element rows are already covered by the element line above.
    TArray<FString> Unstacked;
    for(const FLDDemoEffectDefinition& Row:To)
    {
        const ELDDemoEffectOp Op=Row.GetOp();
        const FLDDemoEffectDefinition* Was=From.FindByPredicate([&Row,Op](const FLDDemoEffectDefinition& Each)
            {return Each.GetOp()==Op&&Each.Layer==Row.Layer;});
        if(!Was||!FLDDemoEffectDefinition::StaticStruct()->CompareScriptStruct(Was,&Row,PPF_None)){continue;}
        const TCHAR* Part=nullptr;
        switch(Op)
        {
        case ELDDemoEffectOp::Swap: Part=TEXT("换位置");break;
        case ELDDemoEffectOp::Cleanse: Part=TEXT("解控");break;
        case ELDDemoEffectOp::DispelSlow: Part=TEXT("解除减速");break;
        case ELDDemoEffectOp::ZoneSlow: Part=TEXT("区域减速");break;
        case ELDDemoEffectOp::LockBreak: Part=TEXT("甩掉锁定");break;
        case ELDDemoEffectOp::Tether: Part=TEXT("拴人");break;
        case ELDDemoEffectOp::Wet: case ELDDemoEffectOp::ZoneWet: if(!bElement){Part=TEXT("弄湿");}break;
        case ELDDemoEffectOp::Electrify: if(!bElement){Part=TEXT("带电");}break;
        case ELDDemoEffectOp::Chill: if(!bElement){Part=TEXT("寒冷");}break;
        case ELDDemoEffectOp::Rot: if(!bElement){Part=LDTerms::ElementRot;}break;
        default: break;
        }
        if(Part){Unstacked.AddUnique(Part);}
    }
    if(!Unstacked.IsEmpty()){Lines.Add(FString::Printf(TEXT("再装一份%s不叠加"),*FString::Join(Unstacked,TEXT("、"))));}
    // Per-hit layers stop at the target's cap (LDCombatKeywords): the copy adds only what is left under it.
    const FLDDemoContentParameters& P=Content.Parameters;
    const auto Capped=[&](ELDDemoEffectOp Op,int64 Cap,const TCHAR* Word,const TCHAR* Extra)
    {
        const int32 A=WorkshopCount(From,Op),B=WorkshopCount(To,Op);
        if(Cap<=0||B<=Cap||B<=A){return;}
        const int64 Added=FMath::Min<int64>(B,Cap)-FMath::Min<int64>(A,Cap);
        Lines.Add(FString::Printf(TEXT("%s每次命中最多上 %lld 层%s：这一份只多 %lld 层"),Word,Cap,Extra,Added));
    };
    Capped(ELDDemoEffectOp::Breach,P.BreachMaxStacks,LDTerms::Breach,TEXT(""));
    Capped(ELDDemoEffectOp::Burn,P.BurnMaxStacks,LDTerms::Burn,TEXT("（加上限的牌另算）"));
    return FString::Join(Lines,TEXT(" · "));
}
TArray<FString> LDWorkshop::CardTargetNotes(const FLDDemoContentDefinitions& Content,FName Card)
{
    TArray<FString> Out;
    const FString Id=Card.ToString();
    const FLDDemoCardDefinition* Definition=Content.Cards.FindByPredicate([&Id](const FLDDemoCardDefinition& Row){return Row.Id==Id;});
    if(!Definition){return Out;}
    for(const FLDDemoEffectDefinition& Effect:Definition->Effects)
    {
        switch(Effect.GetOp())
        {
        case ELDDemoEffectOp::SkillGrowth:
            Out.AddUnique(TEXT("只在这个技能命中玩家时成长，打野怪不涨"));break;
        case ELDDemoEffectOp::HitGrowth:
            if(Effect.Trigger==ELDDemoEffectTrigger::BasicHit)
            {
                Out.AddUnique(FString::Printf(TEXT("普攻命中玩家记 %d 点成长进度，命中野怪记 %d 点；休息时的练习不算"),
                    Content.Parameters.Cards.HitGrowthContenderProgress,Content.Parameters.Cards.HitGrowthMonsterProgress));
            }
            break;
        case ELDDemoEffectOp::KillGrowth:
            Out.AddUnique(TEXT("只算玩家的击杀和助攻，打死野怪不算"));break;
        case ELDDemoEffectOp::TakedownReset:
            Out.AddUnique(TEXT("只在击杀或助攻玩家时触发，打死野怪不算"));break;
        default: break;
        }
    }
    return Out;
}
FString LDWorkshop::UndoLapsedLine(const FLDProgressionView& Before,const FLDProgressionView& After,const FLDDemoContentDefinitions* Content)
{
    if(!Before.bValid||!After.bValid||Before.UndoKind==ELDBuildCommandKind::None||Before.Generation!=After.Generation
        ||Before.Life!=After.Life||After.BuildRevision<=Before.BuildRevision){return FString();}
    // The same undo still offered (the view moved for another reason): nothing lapsed.
    if(After.UndoKind==Before.UndoKind&&After.UndoSerial==Before.UndoSerial&&After.UndoPoints==Before.UndoPoints
        &&After.UndoCards==Before.UndoCards){return FString();}
    const FString First=Before.UndoCards.IsEmpty()?FString():LDHUD::ContentName(Content,Before.UndoCards[0].ToString());
    const FString What=Before.UndoKind==ELDBuildCommandKind::ShopBuy?FString::Printf(TEXT("购买「%s」"),*First)
        :Before.UndoCards.Num()==1?FString::Printf(TEXT("出售「%s」"),*First):FString::Printf(TEXT("出售 %d 张牌"),Before.UndoCards.Num());
    return LDTerms::UndoLapsed(What);
}

namespace
{
// The first number of a figure text and the words around it.
struct FWorkshopFigure
{
    FString Before,After;
    double Value=0.;
    int32 Decimals=0;
    bool bValid=false;
};
FWorkshopFigure WorkshopFigureOf(const FString& Text)
{
    FWorkshopFigure Out;
    int32 Start=0;
    while(Start<Text.Len()&&!FChar::IsDigit(Text[Start])){++Start;}
    if(Start==Text.Len()){return Out;}
    int32 End=Start,Point=INDEX_NONE;
    for(;End<Text.Len();++End)
    {
        if(FChar::IsDigit(Text[End])){continue;}
        if(Text[End]!=TEXT('.')||Point!=INDEX_NONE||End+1>=Text.Len()||!FChar::IsDigit(Text[End+1])){break;}
        Point=End;
    }
    Out.Before=Text.Left(Start);Out.After=Text.Mid(End);Out.Value=FCString::Atod(*Text.Mid(Start,End-Start));
    Out.Decimals=Point==INDEX_NONE?0:FMath::Min(2,End-Point-1);
    Out.bValid=true;
    return Out;
}
FString WorkshopFigureText(double Value,int32 Decimals)
{
    return Decimals<=0?FString::Printf(TEXT("%.0f"),Value):Decimals==1?FString::Printf(TEXT("%.1f"),Value):FString::Printf(TEXT("%.2f"),Value);
}
bool WorkshopFiguresMatch(const FWorkshopFigure& A,const FWorkshopFigure& B){return A.bValid&&B.bValid&&A.Before==B.Before&&A.After==B.After;}
}
FString LDWorkshop::RollFigure(const FString& From,const FString& To,float K)
{
    const FWorkshopFigure A=WorkshopFigureOf(From),B=WorkshopFigureOf(To);
    if(K>=1.f||!WorkshopFiguresMatch(A,B)){return To;}
    return B.Before+WorkshopFigureText(FMath::Lerp(A.Value,B.Value,double(FMath::Max(0.f,K))),FMath::Max(A.Decimals,B.Decimals))+B.After;
}
FString LDWorkshop::FigureDelta(const FString& From,const FString& To)
{
    const FWorkshopFigure A=WorkshopFigureOf(From),B=WorkshopFigureOf(To);
    if(!WorkshopFiguresMatch(A,B)||FMath::IsNearlyEqual(A.Value,B.Value,1e-6)){return FString();}
    FString Amount=WorkshopFigureText(FMath::Abs(B.Value-A.Value),FMath::Max(A.Decimals,B.Decimals));
    if(Amount.Contains(TEXT("."))){while(Amount.EndsWith(TEXT("0"))){Amount.LeftChopInline(1);}Amount.RemoveFromEnd(TEXT("."));}
    // A figure after a minus sign falls as its number grows.
    const bool bRises=(B.Value>A.Value)!=(B.Before.EndsWith(TEXT("-"))||B.Before.EndsWith(TEXT("−")));
    return (bRises?TEXT("+"):TEXT("−"))+Amount+(B.After.StartsWith(TEXT("%"))?TEXT("%"):TEXT(""));
}
