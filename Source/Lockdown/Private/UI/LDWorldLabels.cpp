#include "UI/LDWorldLabels.h"
#include "UI/LDWorkshop.h"
#include "UI/LDWorldProject.h"
#include "UI/LDTerms.h"
#include "Core/LDLog.h"
#include "UI/LDHUD.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDControlSettings.h"
#include "Character/LDCharacter.h"
#include "Character/LDCastLook.h"
#include "Character/LDHitVfx.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Components/CapsuleComponent.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentIds.h"
#include "Development/LDCampGrowth.h"
#include "Region/LDMapRegistry.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameState.h"
#include "Framework/LDMatchTimeline.h"
#include "Framework/LDPlayerController.h"
#include "Vision/LDViewTypes.h"
#include "Vision/LDWorldViewRelay.h"
#include "Navigation/LDNavigationComponent.h"
#include "Navigation/LDOrderRules.h"
#include "Navigation/LDPointerFeedback.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PrimitiveComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UI/LDUIFonts.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDUIIcons.h"
#include "UI/LDBuildRingPaint.h"
#include "Engine/Texture2D.h"

namespace
{
// The Elite and Ancient species (advisor, auditor..property), and the Upper species.
bool EliteOrAncientCreature(uint8 Id)
{return Id==uint8(ELDDemoMonsterId::MonsterAdvisor)||(Id>=uint8(ELDDemoMonsterId::MonsterAuditor)&&Id<=uint8(ELDDemoMonsterId::MonsterProperty));}
bool UpperCreature(uint8 Id)
{return Id==uint8(ELDDemoMonsterId::MonsterCook)||Id==uint8(ELDDemoMonsterId::MonsterDumper)||Id==uint8(ELDDemoMonsterId::MonsterFumigator);}
// Anchor height above the presented body centre, clear of the head and its status markers. The proxy draws the
// high-tier camp body larger, so its label sits higher; the own body's bars sit at a contender label's height.
double WorldLabelHeadroomCm(const LDWorldLabels::FLabel& Label)
{return Label.bContender?120.:Label.CreatureId==uint8(ELDDemoMonsterId::MonsterDean)?175.
    :EliteOrAncientCreature(Label.CreatureId)?160.
    :(Label.CreatureId==uint8(ELDDemoMonsterId::MonsterGuardian)||Label.CreatureId==uint8(ELDDemoMonsterId::MonsterAgent)||Label.CreatureId==uint8(ELDDemoMonsterId::MonsterGuard)
        ||UpperCreature(Label.CreatureId))?150.:120.;}
constexpr double OwnBarsHeadroomCm=120.;
// #328 §1.1: LoL-style overhead bar dimensions & palette at 1080p reference.
constexpr float WorldLabelCullMargin=180.f;
constexpr float ContenderBarWidth=108.f,ContenderBarHeight=12.f,ContenderMomentumHeight=4.f;
constexpr float CampLowHighWidth=74.f,CampLowHighHeight=8.f;
constexpr float CampUpperWidth=89.f,CampUpperHeight=9.f;
constexpr float CampEliteWidth=104.f,CampEliteHeight=10.f;
constexpr float CampBossWidth=156.f,CampBossHeight=14.f;
constexpr float WorldBadgeSide=22.f,WorldBadgeGap=4.f,WorldRowGap=2.f;
constexpr float WorldCCBarHeight=4.f;
constexpr float OwnStatusSide=22.f,OwnStatusGap=3.f;constexpr int32 OwnStatusPerRow=6;

const FSlateBrush* WorldDiscBrush(){static const FSlateRoundedBoxBrush Disc(FLinearColor::White);return &Disc;}

FVector2f WorldBarDimensions(const LDWorldLabels::FLabel& Label)
{
    if(Label.bContender){return FVector2f(ContenderBarWidth,ContenderBarHeight);}
    if(Label.CampTier==int8(ELDDemoCampTier::Boss)||Label.CreatureId==uint8(ELDDemoMonsterId::MonsterDean))
    {return FVector2f(CampBossWidth,CampBossHeight);}
    if(Label.CampTier==int8(ELDDemoCampTier::Elite)||Label.CampTier==int8(ELDDemoCampTier::Ancient)
        ||EliteOrAncientCreature(Label.CreatureId))
    {return FVector2f(CampEliteWidth,CampEliteHeight);}
    if(Label.CampTier==int8(ELDDemoCampTier::Upper)||UpperCreature(Label.CreatureId))
    {return FVector2f(CampUpperWidth,CampUpperHeight);}
    return FVector2f(CampLowHighWidth,CampLowHighHeight);
}

const FLinearColor WorldOuterRim=FLinearColor(FColor(0x0A,0x0C,0x10)).CopyWithNewOpacity(.95f);
const FLinearColor WorldMajorTickInk=FLinearColor(FColor(0x08,0x0A,0x0D));
// On air: the own bar is the ball orange (me), a rival's the live red whether or not it is the current target (the
// target takes a white frame). White is only the brief damage trail behind a bar's real health.
// The own overhead bar is white (orange is kept for what can be pressed now); low health turns it the live red.
const FLinearColor WorldOwnHPFill=FLinearColor(FColor(0xF2,0xF2,0xF2));
const FLinearColor WorldOwnHPColorblind=FLinearColor(FColor(0x38,0xBD,0xF8));
const FLinearColor WorldEnemyHPFill=FLinearColor(FColor(0xE0,0x31,0x31));
const FLinearColor WorldEnemyHPColorblind=FLinearColor(FColor(0xF9,0x73,0x16));
const FLinearColor WorldCampHPFill=FLinearColor(FColor(0xB8,0x3B,0x3B));
const FLinearColor WorldBossFrameInk=FLinearColor(FColor(0xD9,0x77,0x06));
// The Boss's name keeps its own red; camp names are white (their badge carries the own verdict).
const FLinearColor WorldBossNameInk(1.f,.30f,.22f);
const FLinearColor WorldMomentumFill=FLinearColor(FColor(0xF5,0x9E,0x0B));
const FLinearColor WorldShieldFill=FLinearColor(FColor(0x00,0xC7,0xFF));
const FLinearColor WorldShieldRim=FLinearColor(FColor(0x00,0xC7,0xFF));
const FLinearColor WorldHealFlashInk=FLinearColor(FColor(0x86,0xEF,0xAC));
// C-12: the own body is locked by a unit skill in its windup.
const FLinearColor WorldIncomingLockInk=FLinearColor(1.f,.2f,.12f);
const FLinearColor WorldCCBarFill=FLinearColor(FColor(0xF8,0xFA,0xFC));
const FLinearColor WorldLevelBadgeFill=FLinearColor(FColor(0x16,0x18,0x1E));

bool WorldIsHardCC(uint8 StatusId,const TCHAR*& OutShortName)
{
    switch(static_cast<ELDDemoStatusId>(StatusId))
    {
    case ELDDemoStatusId::Stun:    OutShortName=TEXT("眩晕"); return true;
    case ELDDemoStatusId::Root:    OutShortName=TEXT("定身"); return true;
    case ELDDemoStatusId::Taunt:   OutShortName=TEXT("嘲讽"); return true;
    case ELDDemoStatusId::Silence: OutShortName=TEXT("沉默"); return true;
    case ELDDemoStatusId::Disarm:  OutShortName=TEXT("缴械"); return true;
    default: OutShortName=nullptr; return false;
    }
}

bool WorldIsElementDisc(uint8 StatusId,const TCHAR*& OutGlyph,FLinearColor& OutColor)
{
    switch(static_cast<ELDDemoStatusId>(StatusId))
    {
    case ELDDemoStatusId::Wet:         OutGlyph=TEXT("湿"); OutColor=FLinearColor(FColor(0x38,0xBD,0xF8)); return true;
    case ELDDemoStatusId::Electrified: OutGlyph=TEXT("电"); OutColor=FLinearColor(FColor(0xC0,0x84,0xFC)); return true;
    case ELDDemoStatusId::Burn:        OutGlyph=TEXT("烫"); OutColor=FLinearColor(FColor(0xFB,0x92,0x3C)); return true;
    case ELDDemoStatusId::Chilled:     OutGlyph=TEXT("寒"); OutColor=FLinearColor(FColor(0x67,0xE8,0xF9)); return true;
    case ELDDemoStatusId::Rotten:      OutGlyph=TEXT("馊"); OutColor=FLinearColor(FColor(0x84,0xCC,0x16)); return true;
    default: OutGlyph=nullptr; return false;
    }
}
const FLinearColor WorldLabelContenderInk(.96f,.97f,1.f);
const FLinearColor WorldLabelCampInk(1.f,.8f,.42f);
// The interface font at the local text scale, outlined so a label reads over any ground or body.
FSlateFontInfo WorldLabelFont(const FName Typeface,int32 Size,float TextScale,int32 OutlineSize=2)
{
    FFontOutlineSettings Outline;Outline.OutlineSize=OutlineSize;Outline.OutlineColor=LDHUDStyle::Rim;
    return LDUIFonts::Font(Typeface==FName(TEXT("Bold"))?LDUIFonts::ERole::Strong:LDUIFonts::ERole::Body,float(FMath::Max(1,FMath::RoundToInt(Size*TextScale))),Outline);
}
}

LDWorldLabels::FLabel LDWorldLabels::Build(const FLDObservedUnitView& Unit,const FString& RosterName,const FLDDemoContentDefinitions* Content,double SampledAtServerSec)
{
    FLabel Label;
    Label.bContender=Unit.Kind==ELDObservedUnitKind::Contender;
    if(Label.bContender){Label.Name=RosterName;Label.Presentation=Unit.Presentation;Label.Level=Unit.Level;}
    else
    {
        // P6 spec §11.2/§11.3: the dealer goes by its own name; an affixed camp member wears its affix glyph and name.
        Label.Name=Unit.bPeddler?LDHUD::PeddlerName(Content?&Content->Parameters:nullptr):LDHUD::CreatureName(Content,Unit.CreatureId);
        if(!Unit.bPeddler&&Unit.CampAffix!=0)
        {
            const ELDCampAffix Affix=ELDCampAffix(Unit.CampAffix);
            Label.Name=FString::Printf(TEXT("%s%s · %s"),LDTerms::AffixGlyph(Affix),LDTerms::AffixName(Affix),*Label.Name);
        }
        // Camp cards follow the name, an element card with the element it holds.
        TArray<FString> Cards;
        for(const uint16 CardId:Unit.CampCards)
        {
            const FLDDemoCardDefinition* Card=Content?Content->Cards.FindByPredicate([CardId](const FLDDemoCardDefinition& C){return C.NativeId==CardId;}):nullptr;
            FString Name=Card?LDHUD::ContentName(Content,Card->Id):FString::Printf(TEXT("未知牌 #%u"),uint32(CardId));
            if(Card&&!Card->ChooseElements.IsEmpty()&&Unit.CampCardElement!=0){Name+=TEXT("·")+LDHUD::ElementName(ELDDemoElement(Unit.CampCardElement));}
            Cards.Add(MoveTemp(Name));
        }
        if(!Cards.IsEmpty()){Label.Name+=TEXT(" · ")+FString::Join(Cards,TEXT("、"));}
        Label.CreatureId=Unit.CreatureId;
        const FLDDemoMonsterDefinition* Monster=Content&&!Unit.bPeddler?Content->Monsters.FindByPredicate([&Unit](const FLDDemoMonsterDefinition& M)
            {return M.NativeId==Unit.CreatureId;}):nullptr;
        if(Monster)
        {
            Label.CampTier=int8(Monster->Tier);
            // FL-03: a camp that grew since the opening says by how many stages (the rules page gives each stage's numbers).
            const int32 Stage=LDHUD::CampStageOf(Content,*Monster,ELDCampAffix(Unit.CampAffix),Unit.bPeddler,Unit.Health.MaxP2);
            if(Stage>0){Label.Name+=FString::Printf(TEXT(" · 强化 %d 级"),Stage);}
            Label.CampStage=int8(FMath::Clamp(Stage,-1,int32(MAX_int8)));
        }
    }
    // As on the target card (LDHUD::ResourceP2), health without a known maximum or with a malformed current is unknown:
    // no bar rather than an empty one.
    Label.bHealth=Unit.Health.MaxP2>0&&Unit.Health.CurrentP2>=0;
    if(Label.bHealth)
    {
        Label.HealthFraction=float(FMath::Clamp(double(Unit.Health.CurrentP2)/double(Unit.Health.MaxP2),0.,1.));
        Label.MaxHealth=float(double(Unit.Health.MaxP2)/100.);
        Label.ShieldFraction=float(Unit.ShieldBar)/float(LDObservation::ShieldBarFull);
    }
    Label.Handle=Unit.Handle;
    if((Unit.HitFlags&LDObservation::ShieldBroken)!=0&&Unit.RecentHitId.IsValid()){Label.BreakHitId=Unit.RecentHitId;}
    // The same parts as the target card's status line (LDHUD::ObservedCard), so both read alike.
    for(const FLDObservedStatus& Status:Unit.Statuses)
    {
        if(Status.StatusId==uint8(ELDDemoStatusId::Shield)){Label.bShield=true;}
        FString Part=LDHUD::StatusName(Content,Status.StatusId);
        if(Status.Stacks>1){Part+=FString::Printf(TEXT(" ×%d"),Status.Stacks);}
        if(Status.ExpiresAtServerMs>0){Part+=TEXT(" ")+LDHUD::TenthsUp(int64(FMath::RoundToDouble(double(Status.ExpiresAtServerMs)-SampledAtServerSec*1000.)));}
        Label.Status+=(Label.Status.IsEmpty()?TEXT(""):TEXT(" · "))+Part;
        LDWorldLabels::FLabel::FStatusPart& Shown=Label.StatusParts.Add_GetRef({MoveTemp(Part),Status.StatusId});
        Shown.IconId=LDHUD::StatusIconId(Content,Status.StatusId);
        Shown.Glyph=LDHUD::IconGlyph(LDHUD::StatusName(Content,Status.StatusId));
        Shown.bPositive=LDHUD::StatusIsPositive(Status.StatusId);
        Shown.Tone=StatusTone(Status.StatusId);
        Shown.bElement=ElementDisc(Status.StatusId,Shown.Glyph,Shown.ElementInk);
        Shown.Stacks=Status.Stacks;
        if(LDHUD::StatusIsHardControl(Status.StatusId)&&Status.ExpiresAtServerMs>0)
        {
            const int64 Left=int64(FMath::RoundToDouble(double(Status.ExpiresAtServerMs)-SampledAtServerSec*1000.));
            Label.ControlRemainingMs=FMath::Max(Label.ControlRemainingMs,Left);
        }
    }
    // A contender's milestone top tiers are public (the counterplay cue); the lower tiers never reach an observer.
    if(Label.bContender)
    {
        for(int32 Index=0;Index<LDMilestones::StatCount;++Index)
        {
            if((Unit.MilestoneTopMask&(1u<<Index))==0){continue;}
            const FString Name=LDHUD::MilestoneName(ELDMilestoneStat(Index),LDMilestones::TopTier);
            LDWorldLabels::FLabel::FStatusPart& Shown=Label.StatusParts.Add_GetRef({Name,0});
            Shown.StatId=FName(*FString(LDMilestones::StatIdOf(ELDMilestoneStat(Index))));
            Shown.Glyph=LDHUD::IconGlyph(Name);
            Shown.bMilestone=true;
            Shown.Tone=EStatusTone::Milestone;
        }
    }
    return Label;
}

LDWorldLabels::EStatusTone LDWorldLabels::StatusTone(uint8 StatusId)
{
    if(LDHUD::StatusIsHardControl(StatusId)){return EStatusTone::Control;}
    return LDHUD::StatusIsPositive(StatusId)?EStatusTone::Helps:EStatusTone::Hurts;
}

FLinearColor LDWorldLabels::ToneEdge(EStatusTone Tone,bool bColorblind)
{
    switch(Tone)
    {
    case EStatusTone::Control: return WorldCCBarFill;
    case EStatusTone::Hurts: return bColorblind?FLinearColor(1.f,.52f,.10f):LDHUDStyle::StatusNegative;
    case EStatusTone::Helps: return bColorblind?FLinearColor(.25f,.68f,1.f):LDHUDStyle::StatusPositive;
    case EStatusTone::Milestone: return LDBroadcast::Gold;
    default: return LDBroadcast::Grey;
    }
}

bool LDWorldLabels::ElementDisc(uint8 StatusId,FString& OutGlyph,FLinearColor& OutInk)
{
    const TCHAR* Glyph=nullptr;
    if(!WorldIsElementDisc(StatusId,Glyph,OutInk)){return false;}
    OutGlyph=Glyph;
    return true;
}

TArray<LDWorldLabels::FLabel::FStatusPart> LDWorldLabels::CueParts(uint8 CueFlags)
{
    TArray<FLabel::FStatusPart> Parts;
    // Each by the character that says what it does: 急 (enraged), 免 (immune to control), 稳 (steady against pushes).
    const auto Add=[&Parts](const TCHAR* Name,const TCHAR* Glyph)
    {
        FLabel::FStatusPart& Part=Parts.AddDefaulted_GetRef();
        Part.Text=Name;Part.Glyph=Glyph;Part.bPositive=true;Part.Tone=EStatusTone::Helps;
    };
    if(CueFlags&LDObservation::ProtoAgencyGuard){Add(TEXT("急眼了"),TEXT("急"));}
    if(CueFlags&LDObservation::ControlImmune){Add(TEXT("免控"),TEXT("免"));}
    if(CueFlags&LDObservation::PushSteady){Add(TEXT("站稳"),TEXT("稳"));}
    return Parts;
}

TArray<int32> LDWorldLabels::ShownStatusOrder(TConstArrayView<FLabel::FStatusPart> Parts,int32 Max,int32& OutHidden)
{
    TArray<int32> Order;
    for(int32 Index=0;Index<Parts.Num();++Index){Order.Add(Index);}
    Order.StableSort([&Parts](int32 A,int32 B){return uint8(Parts[A].Tone)<uint8(Parts[B].Tone);});
    OutHidden=0;
    if(Max>0&&Order.Num()>Max)
    {
        const int32 Kept=FMath::Max(0,Max-1);
        OutHidden=Order.Num()-Kept;
        Order.SetNum(Kept);
    }
    return Order;
}

LDWorldLabels::FOwnBars LDWorldLabels::OwnBars(const FLDOwnerState& Own,uint32 PublicGeneration,const FLDCombatOwnerView& Combat)
{
    FOwnBars Bars;
    // The HUD band's gate (ULDHUD::RefreshReadModel): the own combat projection of the current public match and this
    // life, alive with a body. Unknown or malformed health shows no bars rather than empty ones.
    if(PublicGeneration==0||PublicGeneration!=Own.Match||Own.Life==0||Own.LifePhase!=ELDLifePhase::Alive||Combat.Generation!=Own.Match
        ||Combat.Life!=Own.Life||!Combat.bHasBody||Combat.MaxHPP2<=0||Combat.HPP2<0){return Bars;}
    Bars.bVisible=true;
    const double MaxHealth=double(Combat.MaxHPP2);
    double Health=FMath::Clamp(double(Combat.HPP2)/MaxHealth,0.,1.),Shield=FMath::Max(double(Combat.ShieldP2),0.)/MaxHealth;
    if(Health+Shield>1.){const double Total=Health+Shield;Health/=Total;Shield/=Total;}
    Bars.Health=float(Health);Bars.Shield=float(Shield);
    Bars.bMomentum=Combat.MaxMomentumP2>0&&Combat.MomentumP2>=0;
    if(Bars.bMomentum){Bars.Momentum=float(FMath::Clamp(double(Combat.MomentumP2)/double(Combat.MaxMomentumP2),0.,1.));}
    return Bars;
}

TArray<FSlateRect> LDWorldLabels::OwnStatusIconRects(int32 Count,float CentreX,float Bottom,float Side,float Gap,int32 PerRow)
{
    TArray<FSlateRect> Rects;
    if(Count<=0||PerRow<=0||Side<=0.f){return Rects;}
    Rects.Reserve(Count);
    for(int32 Index=0;Index<Count;++Index)
    {
        const int32 Row=Index/PerRow,Col=Index%PerRow;
        const int32 InRow=FMath::Min(PerRow,Count-Row*PerRow);
        const float RowWidth=InRow*Side+(InRow-1)*Gap;
        const float Left=CentreX-RowWidth*.5f+Col*(Side+Gap);
        const float RowBottom=Bottom-Row*(Side+Gap);
        Rects.Add(FSlateRect(Left,RowBottom-Side,Left+Side,RowBottom));
    }
    return Rects;
}

void LDWorldLabels::BuildHealthTicks(int64 MaxHPP2,int64 CurrentHPP2,int64 ShieldP2,float BarWidth,TArray<FBarTick>& OutTicks)
{
    OutTicks.Reset();
    if(MaxHPP2<=0||!(BarWidth>4.f)){return;}
    const int64 SpanP2=FMath::Max(MaxHPP2,FMath::Max<int64>(0,CurrentHPP2)+FMath::Max<int64>(0,ShieldP2));
    const double SpanHP=double(SpanP2)/100.;
    if(SpanHP<=100.){return;}
    // #328 §1.2: 100 HP minor ticks below 3500 HP span, switching to 250 HP at >= 3500 HP to avoid moire; 1000 HP major ticks.
    const int32 MinorStepHP=SpanHP>=3500.?250:100;
    for(int32 HP=MinorStepHP;double(HP)<SpanHP-.5;HP+=MinorStepHP)
    {
        const float X=float(double(HP)/SpanHP)*BarWidth;
        if(X<=1.f||X>=BarWidth-1.f){continue;}
        OutTicks.Add({X,(HP%1000)==0});
    }
}

void LDWorldLabels::AdvanceBarTrail(FBarTrailState& State,int64 CurrentHPP2,int64 MaxHPP2,int64 CurrentShieldP2,
    uint8 HitFlags,const FGuid& HitId,double NowSec)
{
    CurrentHPP2=FMath::Max<int64>(0,CurrentHPP2);
    CurrentShieldP2=FMath::Max<int64>(0,CurrentShieldP2);
    if(!State.bPrimed||MaxHPP2<=0||NowSec<State.LastUpdateSec)
    {
        State=FBarTrailState();
        State.bPrimed=MaxHPP2>0;
        State.PreviousHPP2=CurrentHPP2;
        State.TrailHPP2=double(CurrentHPP2);
        State.PreviousShieldP2=CurrentShieldP2;
        State.LastUpdateSec=NowSec;
        State.LastHitId=HitId;
        return;
    }
    const double DeltaSec=FMath::Clamp(NowSec-State.LastUpdateSec,0.,0.25);
    State.LastUpdateSec=NowSec;
    const bool bNewHit=HitId.IsValid()&&HitId!=State.LastHitId;
    if(bNewHit){State.LastHitId=HitId;}

    if(CurrentHPP2<State.PreviousHPP2)
    {
        const int64 DropP2=State.PreviousHPP2-CurrentHPP2;
        State.TrailHPP2=FMath::Max(State.TrailHPP2,double(State.PreviousHPP2));
        State.LastDamagedAtSec=NowSec;
        if(DropP2*100>=MaxHPP2*18||(HitFlags&LDObservation::Critical)!=0)
        {
            State.LastShakeAtSec=NowSec;
        }
    }
    else if(CurrentHPP2>State.PreviousHPP2)
    {
        if(double(CurrentHPP2)>State.TrailHPP2){State.TrailHPP2=double(CurrentHPP2);}
        State.HealFromHPP2=State.PreviousHPP2;
        State.HealToHPP2=CurrentHPP2;
        State.LastHealedAtSec=NowSec;
    }
    if(bNewHit&&(HitFlags&LDObservation::Critical)!=0)
    {
        State.LastShakeAtSec=NowSec;
    }
    if((State.PreviousShieldP2>0&&CurrentShieldP2==0&&CurrentHPP2<State.PreviousHPP2)
        ||(bNewHit&&(HitFlags&LDObservation::ShieldBroken)!=0))
    {
        State.LastShieldBreakAtSec=NowSec;
        const double Span=double(FMath::Max(MaxHPP2,CurrentHPP2+State.PreviousShieldP2));
        State.ShieldBreakFraction=Span>0.?float(FMath::Clamp(double(CurrentHPP2+.5*State.PreviousShieldP2)/Span,0.05,0.98)):.85f;
    }
    const double HeldUntil=State.LastDamagedAtSec+0.12;
    const double DecaySec=FMath::Clamp(FMath::Min(DeltaSec,NowSec-HeldUntil),0.,0.25);
    if(State.TrailHPP2>double(CurrentHPP2)&&DecaySec>0.)
    {
        State.TrailHPP2=FMath::Max(double(CurrentHPP2),State.TrailHPP2-2.4*double(MaxHPP2)*DecaySec);
    }
    else if(State.TrailHPP2<double(CurrentHPP2))
    {
        State.TrailHPP2=double(CurrentHPP2);
    }
    State.PreviousHPP2=CurrentHPP2;
    State.PreviousShieldP2=CurrentShieldP2;
}

bool LDWorldLabels::ShouldRefreshOcclusion(double LastCheckedSec,double NowSec,double IntervalSec)
{
    if(!FMath::IsFinite(LastCheckedSec)||!FMath::IsFinite(NowSec)){return false;}
    return LastCheckedSec<0.||NowSec<LastCheckedSec||(NowSec-LastCheckedSec)>=FMath::Max(0.01,IntervalSec);
}

bool LDWorldLabels::ComputeSilhouetteBounds(const FVector2f& HeadPx,const FVector2f& FootPx,float HalfWidthPx,FSlateRect& OutRect)
{
    if(!FMath::IsFinite(HeadPx.X)||!FMath::IsFinite(HeadPx.Y)||!FMath::IsFinite(FootPx.X)||!FMath::IsFinite(FootPx.Y)
        ||!FMath::IsFinite(HalfWidthPx)){return false;}
    const float Top=FMath::Min(HeadPx.Y,FootPx.Y);
    const float Bottom=FMath::Max(HeadPx.Y,FootPx.Y);
    const float Height=Bottom-Top;
    if(Height<6.f||Height>900.f){return false;}
    const float CentreX=(HeadPx.X+FootPx.X)*.5f;
    const float SafeHalfW=FMath::Clamp(HalfWidthPx,FMath::Max(6.f,Height*.18f),Height*.55f);
    OutRect=FSlateRect(CentreX-SafeHalfW,Top,CentreX+SafeHalfW,Bottom);
    return true;
}

bool LDWorldLabels::IsChestOccludedByStaticWorld(const UWorld& World,const FVector& CameraLocation,
    const FVector& PresentedFeet,const AActor* IgnoredBody)
{
    FCollisionQueryParams Params(SCENE_QUERY_STAT(LDWorldLabelsOcclusion),false);
    Params.AddIgnoredActor(World.GetDefaultBrush());
    if(IsValid(IgnoredBody)){Params.AddIgnoredActor(IgnoredBody);}
    const FVector Chest=PresentedFeet+FVector(0.,0.,90.);
    for(int32 Attempt=0;Attempt<16;++Attempt)
    {
        FHitResult Hit;
        if(!World.LineTraceSingleByChannel(Hit,CameraLocation,Chest,ECC_Visibility,Params)||!Hit.bBlockingHit)
        {
            return false;
        }
        const AActor* HitActor=Hit.GetActor();
        const UPrimitiveComponent* Comp=Hit.GetComponent();
        if(!Comp||Comp->Mobility==EComponentMobility::Movable||Cast<APawn>(HitActor))
        {
            if(Comp){Params.AddIgnoredComponent(Comp);}
            if(HitActor&&Cast<APawn>(HitActor)){Params.AddIgnoredActor(HitActor);}
            else if(!Comp&&HitActor){Params.AddIgnoredActor(HitActor);}
            if(!Comp&&!HitActor){return false;}
            continue;
        }
        return true;
    }
    return false;
}

namespace
{
    struct FGroundOccluder
    {
        const ULDHumanoidVisualComponent* Body;
        FBox Bounds;
    };

    // A camp's leash on the ground in the own verdict's colour (LDCampThreat): a dashed ring over a faint fill.
    struct FCampRingMark
    {
        FVector Centre = FVector::ZeroVector;
        double Radius = 0.;
        FLinearColor Color = FLinearColor::White;
    };

    // Keep continuous strokes batched and break them at the viewport edge or the edge of observed sight.
    struct FGroundInk
    {
        const FGeometry& Geometry;
        FSlateWindowElementList& Elements;
        const FLDWorldProjector& Projector;
        const ALDWorldViewRelay* Relay;
        const FLDWorldView* Frame;
        FBox2D CoverageBounds;
        FVector2D Scale;
        int32 Layer;
        FVector Camera = FVector::ZeroVector;
        TConstArrayView<FGroundOccluder> Occluders;

        void Path(TArrayView<const FVector> Points, const FLinearColor& Color, float Thickness, bool bClipToSight = false) const
        {
            const FLinearColor LineInk = LDWorldIndicatorStyle::Ink(Color);
            TArray<FVector2f> Run;
            if (Points.Num() > 2) { Run.Reserve(Points.Num()); }
            const FVector2D Min(-6., -6.), Max = Geometry.GetLocalSize() + FVector2D(6., 6.);
            const auto Flush = [&]()
            {
                if (Run.Num() > 1)
                {
                    const FLinearColor Edge(.025f, .032f, .047f, Color.A * .66f);
                    FSlateDrawElement::MakeLines(Elements, Layer, Geometry.ToPaintGeometry(), Run, ESlateDrawEffect::None, Edge, true,
                        (Thickness + 1.55f) * LDWorldIndicatorStyle::StrokeScale);
                    FSlateDrawElement::MakeLines(Elements, Layer + 1, Geometry.ToPaintGeometry(), Run, ESlateDrawEffect::None, LineInk, true,
                        Thickness * LDWorldIndicatorStyle::StrokeScale);
                }
                Run.Reset();
            };
            const auto Segment = [&](const FVector& A, const FVector& B)
            {
                FVector2D P, Q;
                if (bClipToSight && Relay && Frame)
                {
                    const int32 Index = LDObservation::CoverageIndex(CoverageBounds, FVector2D((A + B) * .5));
                    if (!LDObservation::CoverageBit(Frame->Footprint.CurrentBits, Index)) { Flush(); return; }
                }
                if (!Projector.Project(A, P) || !Projector.Project(B, Q)) { Flush(); return; }
                P *= Scale;
                Q *= Scale;
                if (P.ContainsNaN() || Q.ContainsNaN() || !LDOrderRules::ClipViewportSegment(P, Q, Min, Max)) { Flush(); return; }
                if (Run.IsEmpty() || FVector2D::DistSquared(FVector2D(Run.Last()), P) > 1.)
                {
                    Flush();
                    Run.Add(FVector2f(P));
                }
                Run.Add(FVector2f(Q));
            };
            for (int32 Index = 1; Index < Points.Num(); ++Index)
            {
                const FVector& A = Points[Index - 1];
                const FVector& B = Points[Index];
                const int32 Steps = FMath::Clamp(FMath::CeilToInt32(FVector::Dist(A, B) / 70.), 1, 64);
                for (int32 Step = 0; Step < Steps; ++Step)
                {
                    Segment(FMath::Lerp(A, B, double(Step) / Steps), FMath::Lerp(A, B, double(Step + 1) / Steps));
                }
            }
            Flush();
        }

        bool IsGroundPointVisible(const FVector& Point) const
        {
            const FVector Ray = Point - Camera;
            for (const FGroundOccluder& Occluder : Occluders)
            {
                if (!FMath::LineBoxIntersection(Occluder.Bounds, Camera, Point, Ray)) { continue; }
                double HitFraction;
                if (Occluder.Body->TracePresentedModel(Camera, Point, HitFraction) && HitFraction < 1.) { return false; }
            }
            return true;
        }

        void Arc(const FVector& Centre, double Radius, double Heading, double HalfAngle, const FLinearColor& Color,
            float Thickness, bool bClipToSight = false, bool bUnderBodies = false) const
        {
            if (Radius <= 1. || HalfAngle <= 0.) { return; }
            const int32 Steps = FMath::Clamp(FMath::CeilToInt32(2. * HalfAngle * Radius / (bUnderBodies ? 6. : 18.)), 8, 96);
            TArray<FVector, TInlineAllocator<97>> Points;
            for (int32 Index = 0; Index <= Steps; ++Index)
            {
                const double Angle = Heading + HalfAngle * (2. * Index / Steps - 1.);
                Points.Add(Centre + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * Radius);
            }
            if (!bUnderBodies || Occluders.IsEmpty())
            {
                Path(Points, Color, Thickness, bClipToSight);
                return;
            }

            TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldGroundRingOcclusion);
            // A ray ends on the ground stroke, so a body further away cannot cut its nearer arc. Refine
            // crossings in world space to avoid a whole segment popping on and off during locomotion.
            TArray<FVector, TInlineAllocator<97>> VisibleRun;
            bool bPreviousVisible = IsGroundPointVisible(Points[0]);
            if (bPreviousVisible) { VisibleRun.Add(Points[0]); }
            for (int32 Index = 1; Index < Points.Num(); ++Index)
            {
                const FVector& Point = Points[Index];
                const bool bVisible = IsGroundPointVisible(Point);
                if (bVisible != bPreviousVisible)
                {
                    FVector Visible = bVisible ? Point : Points[Index - 1];
                    FVector Hidden = bVisible ? Points[Index - 1] : Point;
                    for (int32 Refine = 0; Refine < 4; ++Refine)
                    {
                        const FVector Between = (Visible + Hidden) * .5;
                        if (IsGroundPointVisible(Between)) { Visible = Between; }
                        else { Hidden = Between; }
                    }
                    if (bPreviousVisible)
                    {
                        VisibleRun.Add(Visible);
                        Path(VisibleRun, Color, Thickness, bClipToSight);
                        VisibleRun.Reset();
                    }
                    else { VisibleRun.Add(Visible); }
                }
                if (bVisible) { VisibleRun.Add(Point); }
                bPreviousVisible = bVisible;
            }
            if (VisibleRun.Num() > 1) { Path(VisibleRun, Color, Thickness, bClipToSight); }
        }

        void Ring(const ALDPointerFeedback::FRing& Mark) const
        {
            if (Mark.bBrackets)
            {
                for (int32 Edge = 0; Edge < 4; ++Edge)
                {
                    Arc(Mark.Centre, Mark.Radius, (Edge + .5) * UE_DOUBLE_HALF_PI, UE_DOUBLE_PI / 7.,
                        Mark.Color, Mark.Thickness, false, Mark.bUnderBodies);
                }
                return;
            }
            Arc(Mark.Centre, Mark.Radius, 0., UE_DOUBLE_PI, Mark.Color, Mark.Thickness, false, Mark.bUnderBodies);
        }

        // A flat disc on the ground, filled; nothing when any rim point leaves the view.
        void Fill(const FVector& Centre, double Radius, const FLinearColor& Color) const
        {
            TArray<FVector2D> Points;
            for (int32 Step = 0; Step < 48; ++Step)
            {
                const double Angle = UE_DOUBLE_TWO_PI * Step / 48.;
                FVector2D Screen;
                if (!Projector.Project(Centre + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * Radius, Screen) || Screen.ContainsNaN()) { return; }
                Points.Add(Screen * Scale);
            }
            LDUIPaint::Polygon(Elements, Layer, Geometry, Points, LDUIPaint::FFill::Solid(Color));
        }

        void CampRing(const FCampRingMark& Mark) const
        {
            Fill(Mark.Centre, Mark.Radius, Mark.Color.CopyWithNewOpacity(.09f));
            constexpr int32 Dashes = 36;
            for (int32 Dash = 0; Dash < Dashes; ++Dash)
            {
                Arc(Mark.Centre, Mark.Radius, UE_DOUBLE_TWO_PI * Dash / Dashes, UE_DOUBLE_PI / Dashes * .55, Mark.Color.CopyWithNewOpacity(.85f), 2.2f);
            }
        }

        void Corridor(const FVector& Start, const FVector& Direction, double Length, double Width,
            const FLinearColor& Color, float Thickness, bool bClipToSight) const
        {
            if (Length <= 1. || Width <= 0.) { return; }
            const FVector End = Start + Direction * Length;
            const FVector Side(-Direction.Y * Width, Direction.X * Width, 0.);
            const FVector Outline[] = {Start - Side, End - Side, End + Side, Start + Side, Start - Side};
            const FVector Spine[] = {Start, End};
            Path(Outline, Color, Thickness, bClipToSight);
            Path(Spine, Color.CopyWithNewOpacity(Color.A * .36f), 1.1f, bClipToSight);
        }
    };

    void PaintWindup(const FGroundInk& Ink, const ULDHumanoidVisualComponent* Body, bool bOwn)
    {
        ULDHumanoidVisualComponent::FGroundWindup Tell;
        if (!Body || !Body->ReadGroundWindup(Tell)) { return; }
        const FVector Feet = Tell.Feet + FVector(0, 0, 3);
        const float Opacity = .58f + .37f * Tell.Progress;
        if (Tell.ComboStep != 0)
        {
            // This is a targeted strike. A short chevron shows the windup's direction without advertising an area hit.
            const FLinearColor Color = (bOwn ? FLinearColor(1.f, .79f, .47f) : FLinearColor(1.f, .39f, .26f)).CopyWithNewOpacity(Opacity);
            const FVector Side(-Tell.Forward.Y, Tell.Forward.X, 0.);
            const FVector Root = Feet + Tell.Forward * 65.;
            const FVector Arrow[] = {Root - Side * 27., Root + Tell.Forward * 28., Root + Side * 27.};
            Ink.Path(Arrow, Color, Tell.ComboStep == 3 ? 2.7f : 2.05f);
            return;
        }
        const bool bHeavy = LDCastLook::TierOf(Tell.Cast) == LDCastLook::ETier::Heavy;
        for (const LDSliceVfx::FCastLayer& Layer : LDSliceVfx::CastLayers(Tell.Cast, LDSliceVfx::ECastPhase::Telegraph, bOwn))
        {
            const FLinearColor Color = LDSliceVfx::CastInkOf(Layer.Ink, Tell.Cast, LDSliceVfx::FLook()).CopyWithNewOpacity(Opacity);
            if (Layer.bAlong)
            {
                Ink.Corridor(Feet, Tell.Forward, Tell.Cast.ReachCm, Layer.Width, Color, bHeavy ? 3.f : 2.f, !bOwn);
            }
            else if (Layer.Anchor == LDSliceVfx::ECastAnchor::Hand)
            {
                const FVector Side(-Tell.Forward.Y, Tell.Forward.X, 0.);
                const FVector Front = Feet + Tell.Forward * 75.;
                const FVector Aim[] = {Front - Side * 25., Front + Tell.Forward * 26., Front + Side * 25.};
                Ink.Path(Aim, Color, 2.f);
            }
            else
            {
                Ink.Arc(Feet, Layer.Width, 0., UE_DOUBLE_PI, Color, bHeavy ? 2.4f : 1.7f, !bOwn);
            }
        }
        if (Tell.bCommit && !bHeavy)
        {
            Ink.Arc(Feet, 150., 0., UE_DOUBLE_PI, FLinearColor(1.f, .38f, .04f, Opacity), 2.6f, !bOwn);
        }
    }

    void PaintObservedGround(const FGroundInk& Ink, const FLDObservedProjectileView& Effect, FLinearColor Color, double Remaining)
    {
        using ELook = ELDObservedProjectileLook;
        const FVector Centre = FVector(Effect.PositionCm);
        const double Heading = FMath::DegreesToRadians(double(Effect.Heading) * 360. / 65536.);
        const FVector Forward(FMath::Cos(Heading), FMath::Sin(Heading), 0.);
        const double TimeLeft = FMath::Clamp(Remaining, 0., 1.);
        Color.A = Remaining > 0. ? .92f : .80f;
        if (Remaining > 0.)
        {
            Color = FMath::Lerp(Color, FLinearColor(1.f, .84f, .62f, .98f), float(.18 + .46 * (1. - TimeLeft)));
        }
        const bool bClipToSight = !Effect.bOwn;
        const float Thickness = Remaining > 0. ? 2.3f : 1.75f;
        if (Effect.Look == ELook::LineWarning || Effect.Look == ELook::Road || Effect.Look == ELook::CordonTape)
        {
            const FVector Start = Effect.Look == ELook::LineWarning ? Centre : Centre - Forward * (Effect.LengthCm * .5);
            Ink.Corridor(Start, Forward, Effect.LengthCm, Effect.RadiusCm, Color, Thickness, bClipToSight);
            return;
        }
        if (Effect.Look == ELook::ConeWarning)
        {
            const double HalfAngle = FMath::DegreesToRadians(Effect.AngleDegrees * .5);
            const auto Rim = [&](double Angle) { return Centre + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * Effect.RadiusCm; };
            const FVector Sides[] = {Rim(Heading - HalfAngle), Centre, Rim(Heading + HalfAngle)};
            Ink.Path(Sides, Color, Thickness, bClipToSight);
            Ink.Arc(Centre, Effect.RadiusCm, Heading, HalfAngle, Color, Thickness, bClipToSight);
            return;
        }

        Ink.Arc(Centre, Effect.RadiusCm, 0., UE_DOUBLE_PI, Color, Thickness, bClipToSight);
        Ink.Arc(Centre, Effect.InnerRadiusCm, 0., UE_DOUBLE_PI, Color.CopyWithNewOpacity(.72f), 1.6f, bClipToSight);
        if (Remaining <= 0. || Effect.RadiusCm <= 1.f) { return; }
        // The outer rim is the threat's footprint. The inner pulse and the descending chevron mark touchdown.
        const double CountdownRadius = Effect.RadiusCm * FMath::Lerp(.18, .82, TimeLeft);
        Ink.Arc(Centre, CountdownRadius, 0., UE_DOUBLE_PI, Color.CopyWithNewOpacity(.56f), 1.4f, bClipToSight);
        const FVector ToCamera = (Ink.Camera - Centre).GetSafeNormal2D();
        const FVector Side(-ToCamera.Y, ToCamera.X, 0.);
        const FVector Tip = Centre + FVector(0, 0, 6. + 64. * FMath::Square(TimeLeft));
        const FVector Crown = Tip + FVector(0, 0, 21.);
        const FVector Drop[] = {Crown - Side * 12., Tip, Crown + Side * 12.};
        Ink.Path(Drop, Color, 1.9f, bClipToSight);
    }

    void PaintGroundIndicators(FGroundInk Ink, const ALDPlayerController& PC, const ALDCharacter* OwnBody,
        TConstArrayView<FCampRingMark> CampRings)
    {
        FRotator ViewRotation;
        PC.GetPlayerViewPoint(Ink.Camera, ViewRotation);
        for (const FCampRingMark& Ring : CampRings) { Ink.CampRing(Ring); }
        TArray<FGroundOccluder, TInlineAllocator<16>> Occluders;
        const auto PaintBody = [&](const ULDHumanoidVisualComponent* Body, bool bOwn)
        {
            FBox Bounds;
            if (Body && Body->ReadGroundIndicatorOccluder(Bounds)) { Occluders.Add({Body, Bounds}); }
            PaintWindup(Ink, Body, bOwn);
        };

        if (OwnBody) { PaintBody(OwnBody->Body, true); }
        if (Ink.Relay && Ink.Frame)
        {
            for (const FLDObservedUnitView& Unit : Ink.Frame->Units)
            {
                PaintBody(Ink.Relay->ReadPresentedBody(Unit.Handle, Unit.ObservationEpoch), false);
            }
            for (const FLDObservedProjectileView& Projectile : Ink.Frame->Projectiles)
            {
                FLDObservedProjectileView Indicator;
                double Remaining;
                FLinearColor Color;
                if (Ink.Relay->ReadGroundIndicator(Projectile.Handle, Indicator, Remaining, Color))
                {
                    PaintObservedGround(Ink, Indicator, Color, Remaining);
                }
            }
        }

        Ink.Occluders = Occluders;
        if (OwnBody && OwnBody->Body && OwnBody->Body->CanShowImpact())
        {
            FVector Feet = OwnBody->PresentedLocation() - FVector(0, 0, OwnBody->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
            FVector Floor;
            if (LDCreationGround::GroundNear(*OwnBody->GetWorld(), Feet, Floor)) { Feet.Z = Floor.Z; }
            const FLinearColor Roster = ULDHumanoidVisualComponent::ContenderTint(OwnBody->PresentationKey);
            const FLinearColor Tint = FMath::Lerp(Roster, FLinearColor(.68f, .76f, .88f), .28f).CopyWithNewOpacity(.91f);
            Ink.Ring({Feet + FVector(0, 0, 2), 62., Tint, 2.f, true});
        }
        if (const ALDPointerFeedback* Pointer = PC.Navigation ? PC.Navigation->PointerFeedback() : nullptr)
        {
            TArray<ALDPointerFeedback::FStroke> Strokes;
            TArray<ALDPointerFeedback::FRing> Rings;
            Pointer->ReadMarks(Strokes, Rings);
            for (const ALDPointerFeedback::FStroke& Stroke : Strokes)
            {
                const FVector Points[] = {Stroke.Start, Stroke.End};
                Ink.Path(Points, Stroke.Color, Stroke.Thickness);
            }
            for (const ALDPointerFeedback::FRing& Mark : Rings) { Ink.Ring(Mark); }
        }
    }
}

void ULDWorldLabels::NativeTick(const FGeometry& Geometry,float Delta)
{
    Super::NativeTick(Geometry,Delta);
    if(bDisplayContentTried){return;}
    // Missing content stays visible: names then read as the HUD reports them (未知野怪 #n, stable status ids).
    bDisplayContentTried=true;FString Error;
    if(!LDDemoEntry::LoadRuntimeContent(DisplayContent,Error)||!DisplayContent){DisplayContent.Reset();UE_LOG(LogLDUI,Error,TEXT("LD_WORLD_LABELS_CONTENT_UNAVAILABLE %s"),*Error);}
}

int32 ULDWorldLabels::NativePaint(const FPaintArgs& A,const FGeometry& G,const FSlateRect& C,FSlateWindowElementList& E,int32 L,const FWidgetStyle& S,bool Enabled) const
{
    const int32 Base=Super::NativePaint(A,G,C,E,L,S,Enabled);
    SitePlates.Reset();
    UWorld* World=GetWorld();
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const ALDGameState* Public=World&&!World->bIsTearingDown?World->GetGameState<ALDGameState>():nullptr;
    FSlateRenderer* Renderer=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetRenderer():nullptr;
    if(!bDisplayContentTried||!PC||!Public||!Renderer||(PC->HUDUI&&PC->HUDUI->IsFrozenForTeardown()))
    {
        UnitTrails.Reset();
        UnitOcclusions.Reset();
        return Base;
    }
    if(PC->HUDUI){TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Previews);PC->HUDUI->PaintWorldPreviews(G,E,Base+1);}
    const double UiNow=FPlatformTime::Seconds();
    const FLDOwnerState& Own=PC->OwnerState;
    const ALDWorldViewRelay* Relay=Own.LifePhase==ELDLifePhase::Alive?PC->LocalView():nullptr;
    const FLDObservedFrameRead Read=Relay?Relay->ReadObservedFrame():FLDObservedFrameRead();
    const FLDWorldView* Frame=Read.Frame&&Read.Status==ELDObservedViewStatus::Current&&Read.Frame->MatchGeneration==Own.Match&&Read.Frame->ObserverLife==Own.Life?Read.Frame:nullptr;
    const LDWorldLabels::FOwnBars SelfBars=LDWorldLabels::OwnBars(Own,Public->PublicMatch.Generation,PC->CombatView);
    const ALDCharacter* OwnBody=SelfBars.bVisible?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    const FString OwnNotice=PC->HUDUI?PC->HUDUI->GetOwnStatusNotice():FString();
    const ALDCharacter* NoticeBody=!OwnBody&&!OwnNotice.IsEmpty()&&Own.LifePhase==ELDLifePhase::Alive?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    int32 ViewW=0,ViewH=0;PC->GetViewportSize(ViewW,ViewH);
    if((!Frame&&!IsValid(OwnBody)&&!IsValid(NoticeBody))||ViewW<=0||ViewH<=0)
    {
        UnitTrails.Reset();
        UnitOcclusions.Reset();
        if(PC->HUDUI){PC->HUDUI->ReportOwnStatusRects({});}
        return Base+1;
    }
    const FVector2f Size=G.GetLocalSize();const float ToLocalX=Size.X/float(ViewW),ToLocalY=Size.Y/float(ViewH);
    const FLDWorldProjector Projector(PC);
    const ALDCharacter* MarkerBody = Own.LifePhase==ELDLifePhase::Alive && Own.BodyRef.IsValid() ? Cast<ALDCharacter>(PC->GetPawn()) : nullptr;
    const FGroundInk GroundInk{G, E, Projector, Relay, Frame, LDObservation::MapCoverageBounds(World), FVector2D(ToLocalX, ToLocalY), Base+1};
    // Camp rings (LDCampThreat): each standing camp near the own body, its leash in the own verdict's colour; hidden while the
    // own body fights inside it.
    TArray<FCampRingMark> CampRings;
    if(Frame&&IsValid(OwnBody)&&DisplayContent)
    {
        const FLDProgressionView* RingProgression=PC->ReadOwnProgression();
        const auto* Registry=World?World->GetSubsystem<ULDMapRegistry>():nullptr;
        const FLDDemoWorldGeometry* Geometry=Registry?Registry->GetGeometry():nullptr;
        if(RingProgression&&Geometry&&PC->CombatView.Generation==Own.Match&&CampThreat.Observe(*RingProgression,PC->CombatView,*DisplayContent))
        {
            const FLDDemoContentDefinitions& Approved=DisplayContent->Get();
            const uint8 RingStage=uint8(FMath::Max(0,LDHUD::StandingCampStage(&Approved.Parameters,Public->PublicMatch.Timeline)));
            const FVector OwnFeet=OwnBody->PresentedLocation();
            int64 RingNowMs=0;
            const bool bFighting=PC->ReadDemoAuthorityTimeMs(RingNowMs)&&PC->CombatView.BuildSafeAtMs>RingNowMs;
            for(const FLDDemoWorldAnchor& Anchor:Geometry->Anchors)
            {
                if(Anchor.Kind!=ELDDemoWorldAnchorKind::Camp||Frame->WitnessedEmptyCamps.Contains(FName(*Anchor.Id))){continue;}
                const FString& DefinitionId=Anchor.PrototypeId.IsEmpty()?Anchor.Id:Anchor.PrototypeId;
                const FLDDemoCampPlacement* Placement=Approved.Camps.FindByPredicate([&DefinitionId](const FLDDemoCampPlacement& Row){return Row.AnchorId.Equals(DefinitionId,ESearchCase::CaseSensitive);});
                const FLDDemoMonsterDefinition* Placed=Placement?Approved.Monsters.FindByPredicate([Placement](const FLDDemoMonsterDefinition& M){return M.Id.Equals(Placement->MonsterId,ESearchCase::CaseSensitive);}):nullptr;
                FVector Centre;FString AnchorError;
                if(!Placed||!Anchor.PositionCm.ToVector(Centre,AnchorError)){continue;}
                const FLDDemoRational& Leash=Placed->LeashRadiusCm;
                const double Radius=Leash.Denominator>0?double(Leash.Numerator)/double(Leash.Denominator):0.;
                const double Apart=FVector::Dist2D(OwnFeet,Centre);
                if(Radius<=0.||Apart>2.*Radius||(bFighting&&Apart<=Radius)){continue;}
                // An unopened tier stands as its stand-in (LDCampGrowth::StandInTier); a member in sight names the species.
                ELDDemoCampTier Tier=Placed->Tier;
                if(LDCampGrowth::Gated(Tier)&&!LDCampGrowth::TierOpen(Approved.Parameters,Tier,Public->PublicMatch.Timeline.FieldSegment)){Tier=LDCampGrowth::StandInTier(Tier);}
                ELDCampThreat Verdict=ELDCampThreat::Unknown;
                for(const FLDObservedUnitView& Unit:Frame->Units)
                {
                    const FLDDemoMonsterDefinition* Seen=Unit.CreatureId==0?nullptr:Approved.Monsters.FindByPredicate([&Unit](const FLDDemoMonsterDefinition& M){return M.NativeId==Unit.CreatureId;});
                    if(Seen&&Seen->Tier==Tier&&FVector::Dist2D(FVector(Unit.FeetCm),Centre)<=Radius){Verdict=CampThreat.Verdict(*Seen,RingStage);break;}
                }
                if(Verdict==ELDCampThreat::Unknown){Verdict=CampThreat.TierVerdict(Tier,RingStage);}
                if(Verdict==ELDCampThreat::Unknown){continue;}
                CampRings.Add({Centre+FVector(0,0,2),Radius,LDCampThreat::Ink(Verdict)});
            }
        }
    }
    PaintGroundIndicators(GroundInk, *PC, MarkerBody, CampRings);
    auto Culled=[&Size](float X,float Y)
    {
        return X<-WorldLabelCullMargin||X>Size.X+WorldLabelCullMargin||Y<0.f||Y>Size.Y+WorldLabelCullMargin;
    };
    const float TextScale=PC->Controls?PC->Controls->TextScale:1.f;
    const bool bColorblind=PC->Controls&&PC->Controls->bColorblindMode;
    const FSlateFontInfo ContenderFont=WorldLabelFont(TEXT("Bold"),LDHUDStyle::TypeText,TextScale),CampFont=WorldLabelFont(TEXT("Regular"),LDHUDStyle::TypeText,TextScale),StatusFont=WorldLabelFont(TEXT("Regular"),LDHUDStyle::TypeSmall,TextScale);
    const FSlateFontInfo TinyBoldFont=WorldLabelFont(TEXT("Bold"),LDHUDStyle::TypeTiny,TextScale,1);
    const float BadgeSide=FMath::RoundToFloat(WorldBadgeSide*TextScale),BadgeRim=BadgeSide+3.f;
    const float ContenderNameMax=FMath::RoundToFloat(140.f*TextScale);
    const FSlateBrush* White=FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
    const FLDDemoContentDefinitions* Content=DisplayContent?&DisplayContent->Get():nullptr;
    // 补刀: for a holder of the strength first tier (the own tiers only), a camp member's bar turns gold below the share of
    // its maximum where the basic attack is certain to crit. 掏兜: the own live stacks on a carrier ride over his bar.
    // A camp's stage: its own read from its health, else the stage every camp of this field segment has.
    const int32 StandingStage=Public?LDHUD::StandingCampStage(Content?&Content->Parameters:nullptr,Public->PublicMatch.Timeline):INDEX_NONE;
    int64 FinisherBp=0;
    if(const FLDProgressionView* Progression=Content?PC->ReadOwnProgression():nullptr;Progression&&Progression->bValid
        &&LDMilestones::TiersOf(Content->Parameters.Milestone,LDHUD::OwnMilestonePoints(*Progression,*Content)).Has(ELDMilestoneStat::Strength,1))
    {FinisherBp=Content->Parameters.Milestone.FinisherHPBp;}
    int64 LabelNowMs=0;
    const bool bLabelClock=PC->ReadDemoAuthorityTimeMs(LabelNowMs);
    const FLDCombatOwnerView& OwnCombatView=PC->CombatView;
    // The own camp read: recomputed only when the own build, level or max HP changed (FLDCampThreatCache).
    const FLDProgressionView* ThreatProgression=DisplayContent?PC->ReadOwnProgression():nullptr;
    const bool bThreat=ThreatProgression&&OwnCombatView.Generation==Own.Match
        &&CampThreat.Observe(*ThreatProgression,OwnCombatView,*DisplayContent);
    const bool bPickpocket=bLabelClock&&Content&&OwnCombatView.PickpocketStacks>0&&OwnCombatView.PickpocketUntilMs>LabelNowMs
        &&OwnCombatView.Generation==Own.Match&&OwnCombatView.Life==Own.Life;

    auto Box=[&](int32 Layer,const FVector2f& At,const FVector2f& Extent,const FLinearColor& Tint)
    {FSlateDrawElement::MakeBox(E,Base+Layer,G.ToPaintGeometry(Extent,FSlateLayoutTransform(At)),White,ESlateDrawEffect::None,Tint);};
    auto Disc=[&](int32 Layer,const FVector2f& At,float Diameter,const FLinearColor& Tint)
    {FSlateDrawElement::MakeBox(E,Base+Layer,G.ToPaintGeometry(FVector2f(Diameter,Diameter),FSlateLayoutTransform(At-FVector2f(Diameter*.5f,Diameter*.5f))),WorldDiscBrush(),ESlateDrawEffect::None,Tint);};
    auto Diamond=[&](int32 Layer,const FVector2f& At,float Edge,const FLinearColor& Tint)
    {FSlateDrawElement::MakeRotatedBox(E,Base+Layer,G.ToPaintGeometry(FVector2f(Edge,Edge),FSlateLayoutTransform(At-FVector2f(Edge*.5f,Edge*.5f))),White,ESlateDrawEffect::None,UE_PI*.25f,TOptional<FVector2f>(),FSlateDrawElement::RelativeToElement,Tint);};
    auto DrawSegmentedBar=[&](float BarLeft,float BarTop,float BarW,float BarH,int64 CurrentHPP2,int64 MaxHPP2,int64 ShieldP2,
        const FLinearColor& HPFill,const LDWorldLabels::FBarTrailState& Trail,bool bHasMomentum,float MomentumFrac,
        const FLinearColor* AccentFrame,bool bEmpowerReady=false,float AccentWidth=1.f,const FLinearColor& AccentGlow=FLinearColor::Transparent)
    {
        const float ShakeAge=float(UiNow-Trail.LastShakeAtSec);
        const float ShakeOffset=(ShakeAge>=0.f&&ShakeAge<.14f)?3.5f*(1.f-ShakeAge/.14f)*FMath::Sin(ShakeAge*95.f):0.f;
        const bool bRimFlash=ShakeAge>=0.f&&ShakeAge<.09f;
        const float X0=BarLeft+ShakeOffset;
        const float TotalInnerH=BarH+(bHasMomentum?ContenderMomentumHeight+1.f:0.f);
        if(AccentFrame)
        {
            // The accent shows AccentWidth outside the dark rim; a camp's top band also glows (LDHUDStyle::CampBandGlow).
            const float AccentOut=1.5f+AccentWidth;
            if(AccentGlow.A>0.f)
            {
                LDUIPaint::Halo(E,Base,G,LDUIPaint::EShape::Rounded,FBox2D(FVector2D(X0-AccentOut,BarTop-AccentOut),FVector2D(X0+BarW+AccentOut,BarTop+TotalInnerH+AccentOut)),1.f,AccentGlow,10.f);
            }
            Box(1,FVector2f(X0-AccentOut,BarTop-AccentOut),FVector2f(BarW+2.f*AccentOut,TotalInnerH+2.f*AccentOut),*AccentFrame);
        }
        Box(1,FVector2f(X0-1.5f,BarTop-1.5f),FVector2f(BarW+3.f,TotalInnerH+3.f),bRimFlash?FLinearColor::White:WorldOuterRim);
        Box(2,FVector2f(X0,BarTop),FVector2f(BarW,BarH),LDHUDStyle::BarTrack);

        const int64 SafeCur=FMath::Max<int64>(0,CurrentHPP2);
        const int64 SafeShield=FMath::Max<int64>(0,ShieldP2);
        const int64 SpanP2=FMath::Max<int64>(FMath::Max<int64>(1,MaxHPP2),SafeCur+SafeShield);
        const float HPFrac=FMath::Clamp(float(double(SafeCur)/double(SpanP2)),0.f,1.f);
        const float TrailFrac=FMath::Clamp(float(Trail.TrailHPP2/double(SpanP2)),HPFrac,1.f);
        const float ShieldFrac=FMath::Clamp(float(double(SafeShield)/double(SpanP2)),0.f,1.f-HPFrac);

        if(TrailFrac>HPFrac+.002f)
        {
            Box(3,FVector2f(X0+BarW*HPFrac,BarTop),FVector2f(BarW*(TrailFrac-HPFrac),BarH),FLinearColor::White);
        }
        if(HPFrac>0.f)
        {
            Box(3,FVector2f(X0,BarTop),FVector2f(BarW*HPFrac,BarH),HPFill);
        }
        const float HealAge=float(UiNow-Trail.LastHealedAtSec);
        if(HealAge>=0.f&&HealAge<.18f&&Trail.HealToHPP2>Trail.HealFromHPP2)
        {
            const float H0=FMath::Clamp(float(double(Trail.HealFromHPP2)/double(SpanP2)),0.f,HPFrac);
            const float H1=FMath::Clamp(float(double(Trail.HealToHPP2)/double(SpanP2)),H0,HPFrac);
            if(H1>H0+.002f)
            {
                Box(4,FVector2f(X0+BarW*H0,BarTop),FVector2f(BarW*(H1-H0),BarH),WorldHealFlashInk.CopyWithNewOpacity(1.f-HealAge/.18f));
            }
        }
        if(ShieldFrac>.002f)
        {
            const float SX=X0+BarW*HPFrac,SW=BarW*ShieldFrac;
            Box(3,FVector2f(SX,BarTop),FVector2f(SW,BarH),WorldShieldFill);
            // A dark cut where health ends, so the shield never reads as more health.
            if(HPFrac>.002f){Box(4,FVector2f(SX-1.f,BarTop),FVector2f(2.f,BarH),WorldOuterRim);}
        }
        TArray<LDWorldLabels::FBarTick> Ticks;
        LDWorldLabels::BuildHealthTicks(MaxHPP2,SafeCur,SafeShield,BarW,Ticks);
        for(const LDWorldLabels::FBarTick& Tick:Ticks)
        {
            if(Tick.bMajor)
            {
                Box(4,FVector2f(X0+Tick.X-1.5f,BarTop),FVector2f(.5f,BarH),FLinearColor(1.f,1.f,1.f,.22f));
                Box(4,FVector2f(X0+Tick.X-1.f,BarTop),FVector2f(2.f,BarH),WorldMajorTickInk);
                Box(4,FVector2f(X0+Tick.X+1.f,BarTop),FVector2f(.5f,BarH),FLinearColor(1.f,1.f,1.f,.22f));
            }
            else
            {
                Box(4,FVector2f(X0+Tick.X-.5f,BarTop),FVector2f(1.f,BarH*.5f),FLinearColor(0.f,0.f,0.f,.55f));
            }
        }
        const float BreakAge=float(UiNow-Trail.LastShieldBreakAtSec);
        if(BreakAge>=0.f&&BreakAge<.24f)
        {
            const float P=BreakAge/.24f;
            const FVector2f Origin(X0+BarW*FMath::Clamp(Trail.ShieldBreakFraction,.1f,.95f),BarTop+BarH*.5f);
            for(int32 Shard=0;Shard<6;++Shard)
            {
                const float Ang=float(Shard)*(UE_TWO_PI/6.f)+.35f;
                const FVector2f Offset(FMath::Cos(Ang)*(4.f+18.f*P),FMath::Sin(Ang)*(3.f+14.f*P));
                Diamond(5,Origin+Offset,4.8f*(1.f-.55f*P),WorldShieldRim.CopyWithNewOpacity(1.f-P));
            }
        }
        if(bHasMomentum)
        {
            const float MomTop=BarTop+BarH+1.f;
            Box(2,FVector2f(X0,MomTop),FVector2f(BarW,ContenderMomentumHeight),LDHUDStyle::BarTrack);
            if(MomentumFrac>0.f)
            {
                // Auto-empower: a contender whose next host action is empowered shows a gold bar.
                Box(3,FVector2f(X0,MomTop),FVector2f(BarW*FMath::Clamp(MomentumFrac,0.f,1.f),ContenderMomentumHeight),
                    bEmpowerReady?LDBroadcast::Gold:WorldMomentumFill);
            }
        }
    };

    auto RowLeft=[&Size](float CentreX,float Width)
    {
        constexpr float Edge=4.f;
        return Width+Edge*2.f>=Size.X?Edge:FMath::Clamp(CentreX-Width*.5f,Edge,Size.X-Width-Edge);
    };
    auto Line=[&](const FString& Text,const FSlateFontInfo& Font,const FLinearColor& Ink,float CentreX,float& Bottom)
    {
        const FVector2f Extent=LDRingPaint::MeasureKept(Text,Font);const FVector2f At(RowLeft(CentreX,Extent.X),Bottom-Extent.Y);
        FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(Extent,FSlateLayoutTransform(At)),Text,Font,ESlateDrawEffect::None,Ink);
        Bottom=At.Y;
    };
    // Words that are not a unit's name sit on a chip (LDWorldLabels: bare text is only ever a name). At is the chip's top
    // left; returns its size.
    auto Chip=[&](const FString& Text,const FSlateFontInfo& Font,const FLinearColor& Fill,const FLinearColor& Ink,const FVector2f& At)
    {
        const FVector2f Extent=LDRingPaint::MeasureKept(Text,Font);
        const FVector2f Size2(Extent.X+8.f,Extent.Y+2.f);
        Box(1,At-FVector2f(1.5f,1.5f),Size2+FVector2f(3.f,3.f),WorldOuterRim);
        Box(2,At,Size2,Fill);
        FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(Extent,FSlateLayoutTransform(At+FVector2f(4.f,1.f))),Text,Font,ESlateDrawEffect::None,Ink);
        return Size2;
    };
    // A chip centred on CentreX whose bottom rests on Bottom; Bottom moves to its top.
    auto ChipLine=[&](const FString& Text,const FSlateFontInfo& Font,const FLinearColor& Fill,const FLinearColor& Ink,float CentreX,float& Bottom)
    {
        const FVector2f Extent=LDRingPaint::MeasureKept(Text,Font);
        const float W=Extent.X+8.f,H=Extent.Y+2.f;
        Chip(Text,Font,Fill,Ink,FVector2f(RowLeft(CentreX,W),Bottom-H));
        Bottom-=H+1.5f;
    };
    // Status marks keep a readable size on small screens: never under these many physical pixels.
    const float PixelUnits=1.f/FMath::Max(G.GetAccumulatedLayoutTransform().GetScale(),.01f);
    const float OwnMarkSide=FMath::Max(FMath::RoundToFloat(OwnStatusSide*TextScale),FMath::RoundToFloat(18.f*PixelUnits));
    const float OtherMarkSide=FMath::Max(FMath::RoundToFloat(OwnStatusSide*.8f*TextScale),FMath::RoundToFloat(16.f*PixelUnits));
    // One status mark (LDWorldLabels' language): a dark tile with its tone's edge (a control's edge doubled), its picture or
    // the first character of its name, its stacks over 1 and, when Remaining >= 0, its time left along the bottom; an
    // element held is a disc in its ink with its character. Overflow paints "+N" (Glyph) on a grey-edged tile.
    auto PaintMark=[&](const FVector2f& At,float Side,LDWorldLabels::EStatusTone Tone,bool bElement,const FLinearColor& ElementInk,
        const FSlateBrush* Picture,const FString& Glyph,uint8 Stacks,float Remaining,FName StatId)
    {
        using ETone=LDWorldLabels::EStatusTone;
        const FLinearColor Edge=LDWorldLabels::ToneEdge(Tone,bColorblind);
        const FSlateFontInfo GlyphFont=WorldLabelFont(TEXT("Bold"),FMath::Max(8,FMath::RoundToInt(Side*.56f)),1.f,1);
        const FVector2f Centre=At+FVector2f(Side*.5f,Side*.5f);
        if(bElement)
        {
            Disc(1,Centre,Side+3.f,WorldOuterRim);
            Disc(2,Centre,Side,ElementInk);
            const FVector2f GE=LDRingPaint::MeasureKept(Glyph,GlyphFont);
            FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(GE,FSlateLayoutTransform(Centre-GE*.5f)),Glyph,GlyphFont,ESlateDrawEffect::None,WorldOuterRim);
        }
        else
        {
            const float Rim=Tone==ETone::Control?2.f:1.f;
            Box(1,At-FVector2f(Rim,Rim),FVector2f(Side+2.f*Rim,Side+2.f*Rim),Edge);
            Box(2,At,FVector2f(Side,Side),FLinearColor(.02f,.03f,.05f,.92f));
            if(!StatId.IsNone())
            {
                LDRingPaint::FPainter Painter(E,G,Base+3);
                LDRingPaint::StatGlyph(Painter,StatId,0,FVector2D(Centre),Side*.82f,LDBroadcast::Gold);
            }
            else if(Picture)
            {FSlateDrawElement::MakeBox(E,Base+3,G.ToPaintGeometry(FVector2f(Side,Side),FSlateLayoutTransform(At)),Picture,ESlateDrawEffect::None,FLinearColor::White);}
            else
            {
                const FSlateFontInfo& Font=Tone==ETone::Overflow?TinyBoldFont:GlyphFont;
                const FVector2f GE=LDRingPaint::MeasureKept(Glyph,Font);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(GE,FSlateLayoutTransform(Centre-GE*.5f)),Glyph,Font,ESlateDrawEffect::None,
                    Tone==ETone::Overflow?FLinearColor::White:Edge);
            }
        }
        if(Stacks>1)
        {
            const FString StackText=FString::FromInt(Stacks);const FVector2f StackExtent=LDRingPaint::MeasureKept(StackText,TinyBoldFont);
            const FVector2f StackAt(At.X+Side-StackExtent.X+1.f,At.Y+Side-StackExtent.Y+1.f);
            FSlateDrawElement::MakeText(E,Base+6,G.ToPaintGeometry(StackExtent,FSlateLayoutTransform(StackAt)),StackText,TinyBoldFont,ESlateDrawEffect::None,FLinearColor::White);
        }
        if(Remaining>=0.f)
        {
            Box(4,FVector2f(At.X,At.Y+Side-2.f),FVector2f(Side,2.f),FLinearColor(0.f,0.f,0.f,.7f));
            if(Remaining>0.f){Box(5,FVector2f(At.X,At.Y+Side-2.f),FVector2f(Side*FMath::Clamp(Remaining,0.f,1.f),2.f),bElement?ElementInk:Edge);}
        }
    };
    // The own active runes; runes lying in the world are colored cross models (ALDRecoveryOrbMarker), not icons.
    const auto PaintRune = [&](ELDFieldPickupKind Kind, const FVector2f& At, float Side)
    {
        static const TCHAR* Icons[] =
        {
            TEXT(""), TEXT("icon_dash"), TEXT("icon_stat_brains"), TEXT("icon_active_stare_down"),
            TEXT("icon_shield"), TEXT("icon_stat_strength")
        };
        const uint8 KindIndex = uint8(Kind);
        if (KindIndex == 0 || KindIndex >= UE_ARRAY_COUNT(Icons)) { return; }
        const FString Icon = Icons[KindIndex];
        FSlateBrush* Brush = StatusBrushes.Find(Icon);
        if (!Brush)
        {
            UTexture2D* Texture = LDUIIcons::Find(Icon);
            if (!Texture) { return; }
            StatusTextures.Add(Icon, Texture);
            Brush = &StatusBrushes.Add(Icon);
            Brush->SetResourceObject(Texture);
            Brush->ImageSize = FVector2D(64,64);
            Brush->DrawAs = ESlateBrushDrawType::Image;
        }
        Box(4, At - FVector2f(1.f,1.f), FVector2f(Side+2.f,Side+2.f), LDBroadcast::Gold);
        Box(5, At, FVector2f(Side,Side), WorldOuterRim);
        FSlateDrawElement::MakeBox(E, Base+6, G.ToPaintGeometry(FVector2f(Side,Side), FSlateLayoutTransform(At)),
            Brush, ESlateDrawEffect::None, FLinearColor::White);
    };
    if (Frame && Content)
    {
        for (const auto& Effect : Frame->Projectiles)
        {
            // A laid trap is named over its plate (its look alone reads as floor decoration); a landing's ring and a zone
            // are their own warning.
            if (Effect.Look!=ELDObservedProjectileLook::FlyerArmed && Effect.Look!=ELDObservedProjectileLook::FlyerArming) { continue; }
            const FVector Point=FVector(Effect.PositionCm)+FVector(0,0,35);
            FVector2D Screen;
            if (!Projector.Project(Point,Screen)) { continue; }
            const float X=float(Screen.X)*ToLocalX;
            float Bottom=float(Screen.Y)*ToLocalY;
            if (Culled(X,Bottom)) { continue; }
            ChipLine(TEXT("陷阱"),WorldLabelFont(TEXT("Bold"),LDHUDStyle::TypeSmall,TextScale),FLinearColor(.02f,.03f,.05f,.92f),FLinearColor(1.f,.72f,.28f),X,Bottom);
        }
    }
    TArray<FSlateRect> Placed;
    TArray<FSlateRect> OwnMarkRects;
    const TArray<FSlateRect> HudReserved=PC->HUDUI?PC->HUDUI->WorldLabelReservedAreas(G):TArray<FSlateRect>();
    const ULDWorkshop* Ring=PC->HUDUI?PC->HUDUI->Workshop.Get():nullptr;
    int64 NowServerMs=0;
    const bool bHasServerMs=PC->ReadDemoAuthorityTimeMs(NowServerMs);
    const double FrameServerSec=Frame?Frame->SampledAtServerSec:(bHasServerMs?double(NowServerMs)/1000.:0.);

    const FLinearColor OwnSilhouetteTint=FLinearColor(FColor(0x7D,0xD3,0xFC));
    const FLinearColor EnemySilhouetteTint=FLinearColor(FColor(0xF8,0x71,0x71));
    const FLinearColor HoverHighlightTint=FLinearColor(FColor(0xFF,0x4D,0x4F)).CopyWithNewOpacity(.92f);
    const bool bHasCamera=PC->PlayerCameraManager!=nullptr;
    const FVector CamLocation=bHasCamera?PC->PlayerCameraManager->GetCameraLocation():FVector::ZeroVector;
    const FVector CamRight=bHasCamera?FRotationMatrix(PC->PlayerCameraManager->GetCameraRotation()).GetScaledAxis(EAxis::Y):FVector(1.,0.,0.);
    auto SampleChestOccluded=[&](LDWorldLabels::FOcclusionSample& Sample,const FVector& PresentedFeet)->bool
    {
        if(!bHasCamera){return false;}
        if(LDWorldLabels::ShouldRefreshOcclusion(Sample.LastCheckedSec,UiNow))
        {
            Sample.LastCheckedSec=UiNow;
            Sample.bOccluded=LDWorldLabels::IsChestOccludedByStaticWorld(*World,CamLocation,PresentedFeet,OwnBody);
        }
        return Sample.bOccluded;
    };
    auto ProjectUnitCapsule=[&](const FVector& PresentedFeet,double HeightCm,double RadiusCm,FSlateRect& OutRect)->bool
    {
        FVector2D FootScreen,HeadScreen,SideScreen;
        if(!Projector.Project(PresentedFeet,FootScreen)
            ||!Projector.Project(PresentedFeet+FVector(0.,0.,HeightCm),HeadScreen)){return false;}
        const FVector2f FootPx(float(FootScreen.X)*ToLocalX,float(FootScreen.Y)*ToLocalY);
        const FVector2f HeadPx(float(HeadScreen.X)*ToLocalX,float(HeadScreen.Y)*ToLocalY);
        float HalfWidthPx=(FootPx.Y-HeadPx.Y)*.26f;
        if(Projector.Project(PresentedFeet+FVector(0.,0.,HeightCm*.5)+CamRight*RadiusCm,SideScreen))
        {
            HalfWidthPx=FMath::Abs(float(SideScreen.X)*ToLocalX-(FootPx.X+HeadPx.X)*.5f);
        }
        if(!LDWorldLabels::ComputeSilhouetteBounds(HeadPx,FootPx,HalfWidthPx,OutRect)){return false;}
        return !Culled((OutRect.Left+OutRect.Right)*.5f,OutRect.Bottom);
    };
    auto DrawCapsuleSilhouette=[&](const FSlateRect& Bounds,const FLinearColor& BaseTint)
    {
        const float W=Bounds.Right-Bounds.Left,H=Bounds.Bottom-Bounds.Top;
        const float Cx=(Bounds.Left+Bounds.Right)*.5f;
        const FLinearColor Fill=BaseTint.CopyWithNewOpacity(.25f);
        const FLinearColor Rim=BaseTint.CopyWithNewOpacity(.42f);
        const float HeadDiam=FMath::Clamp(W*.62f,8.f,H*.30f);
        Disc(1,FVector2f(Cx,Bounds.Top+HeadDiam*.5f),HeadDiam,Fill);
        const float TorsoTop=Bounds.Top+HeadDiam*.88f;
        const float TorsoH=FMath::Max(4.f,Bounds.Bottom-TorsoTop);
        const float R=FMath::Min(W*.5f,TorsoH*.45f);
        TArray<FVector2f> Poly;Poly.Reserve(26);
        for(int32 Step=0;Step<=12;++Step)
        {
            const float Ang=UE_PI+float(Step)*(UE_PI/12.f);
            Poly.Add(FVector2f(Cx+FMath::Cos(Ang)*R,TorsoTop+R+FMath::Sin(Ang)*R));
        }
        for(int32 Step=0;Step<=12;++Step)
        {
            const float Ang=float(Step)*(UE_PI/12.f);
            Poly.Add(FVector2f(Cx+FMath::Cos(Ang)*(R*.82f),Bounds.Bottom-R*.82f+FMath::Sin(Ang)*(R*.82f)));
        }
        const int32 TopRow=FMath::FloorToInt(TorsoTop),BotRow=FMath::CeilToInt(Bounds.Bottom);
        for(int32 Row=TopRow;Row<BotRow;++Row)
        {
            const float Mid=float(Row)+.5f;
            float MinX=1e6f,MaxX=-1e6f;int32 Crossings=0;
            for(int32 I=0,J=Poly.Num()-1;I<Poly.Num();J=I++)
            {
                if((Poly[J].Y>Mid)!=(Poly[I].Y>Mid))
                {
                    const float X=Poly[J].X+(Mid-Poly[J].Y)*(Poly[I].X-Poly[J].X)/(Poly[I].Y-Poly[J].Y);
                    MinX=FMath::Min(MinX,X);MaxX=FMath::Max(MaxX,X);++Crossings;
                }
            }
            if(Crossings>=2&&MaxX>MinX){Box(1,FVector2f(MinX,float(Row)),FVector2f(MaxX-MinX,1.f),Fill);}
        }
        const FVector2f First=Poly[0];Poly.Add(First);
        FSlateDrawElement::MakeLines(E,Base+1,G.ToPaintGeometry(),Poly,ESlateDrawEffect::None,Rim,true,1.5f);
    };
    auto DrawBodyOutline=[&](const FSlateRect& Bounds,const FLinearColor& Tint)
    {
        const FSlateRect Pad(Bounds.Left-3.f,Bounds.Top-3.f,Bounds.Right+3.f,Bounds.Bottom+3.f);
        const float W=Pad.Right-Pad.Left,H=Pad.Bottom-Pad.Top;
        const float Arm=FMath::Clamp(FMath::Min(W,H)*.28f,6.f,16.f);
        const auto CornerBracket=[&](const FVector2f& Corner,float SX,float SY)
        {
            FSlateDrawElement::MakeLines(E,Base+1,G.ToPaintGeometry(),
                {Corner+FVector2f(SX*Arm,0.f),Corner,Corner+FVector2f(0.f,SY*Arm)},
                ESlateDrawEffect::None,Tint,true,1.5f);
        };
        CornerBracket(FVector2f(Pad.Left,Pad.Top),1.f,1.f);
        CornerBracket(FVector2f(Pad.Right,Pad.Top),-1.f,1.f);
        CornerBracket(FVector2f(Pad.Right,Pad.Bottom),-1.f,-1.f);
        CornerBracket(FVector2f(Pad.Left,Pad.Bottom),1.f,-1.f);
    };
    FGuid HoveredHandle;uint32 HoveredEpoch=0;
    const bool bHasHovered=PC->Navigation&&PC->Navigation->ReadHovered(HoveredHandle,HoveredEpoch);
    // On air, a contender's overhead label is its level badge, its bar and, always over the bar, its name in its seat ink
    // (the own body has no name). A camp member's name shows only while it is the current target or under the pointer.
    FLDObservedUnitView Inspected;
    const bool bHasInspected=PC->ReadInspected(Inspected);
    // The level badge left of a bar: a dark hexagon on a rim in the seat ink with the level in white ("?" while unknown);
    // returns its left edge. It is centred on the bar block (BarTop, BarH), so it reaches LevelRadius above and below that
    // centre: layout and the text rows over it use those edges.
    const float LevelRadius=FMath::RoundToFloat(BadgeRim*.56f);
    const FSlateFontInfo LevelFigureFont=LDBroadcastPaint::FigureFont(LevelRadius*1.1f);
    auto DrawHexBadge=[&](float BarLeft,float BarTop,float BarH,const FLinearColor& Rim,const FString& Figure,const FLinearColor& FigureInk)
    {
        const float HalfW=LevelRadius*.866f;
        const FVector2D Centre(BarLeft-3.f-HalfW,BarTop+BarH*.5f);
        const auto Hex=[&Centre](float Radius)
        {
            TArray<FVector2D> Points;
            for(int32 Corner=0;Corner<6;++Corner)
            {const double Angle=FMath::DegreesToRadians(30.+60.*Corner);Points.Add(Centre+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*Radius);}
            return Points;
        };
        LDUIPaint::Polygon(E,Base+2,G,Hex(LevelRadius),LDUIPaint::FFill::Solid(Rim));
        LDUIPaint::Polygon(E,Base+3,G,Hex(LevelRadius-3.f),LDUIPaint::FFill::Solid(WorldLevelBadgeFill));
        const FVector2f Extent=LDRingPaint::MeasureKept(Figure,LevelFigureFont);
        FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(Extent,FSlateLayoutTransform(FVector2f(Centre)-Extent*.5f)),Figure,LevelFigureFont,
            ESlateDrawEffect::None,FigureInk);
        return float(Centre.X)-HalfW;
    };
    auto DrawLevelBadge=[&](float BarLeft,float BarTop,float BarH,int32 Seat,uint8 Level)
    {
        return DrawHexBadge(BarLeft,BarTop,BarH,Seat>=0&&Seat<8?LDBroadcast::SeatInk(uint8(Seat)):LDBroadcast::Raised,
            Level>0?FString::FromInt(Level):FString(TEXT("?")),FLinearColor::White);
    };

    // Own body segmented LoL bar (108x12 + 108x4 momentum + hex level badge).
    if(OwnTrailMatch!=Own.Match||OwnTrailLife!=Own.Life)
    {
        OwnTrail=LDWorldLabels::FBarTrailState();
        OwnOcclusion=LDWorldLabels::FOcclusionSample();
        OwnTrailMatch=Own.Match;
        OwnTrailLife=Own.Life;
    }
    if(IsValid(OwnBody))
    {
        const FVector OwnFeet=OwnBody->PresentedLocation()-FVector(0.,0.,88.);
        FSlateRect OwnBounds;
        if(SampleChestOccluded(OwnOcclusion,OwnFeet)&&ProjectUnitCapsule(OwnFeet,176.,38.,OwnBounds))
        {
            DrawCapsuleSilhouette(OwnBounds,OwnSilhouetteTint);
        }
    }
    FVector2D OwnScreen;
    // The open build ring grows around the own body: its overhead plate steps aside so the element ring stays readable.
    const bool bBuildRingOpen=PC->HUDUI&&PC->HUDUI->Workshop&&PC->HUDUI->Workshop->IsOpen();
    if(!bBuildRingOpen&&IsValid(OwnBody)&&Projector.Project(OwnBody->PresentedLocation()+FVector(0,0,OwnBarsHeadroomCm),OwnScreen))
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Own);
        const float OwnX=float(OwnScreen.X)*ToLocalX,OwnBottom=float(OwnScreen.Y)*ToLocalY;
        if(!Culled(OwnX,OwnBottom))
        {
            const FLDCombatOwnerView& Combat=PC->CombatView;
            LDWorldLabels::AdvanceBarTrail(OwnTrail,Combat.HPP2,Combat.MaxHPP2,Combat.ShieldP2,0,FGuid(),UiNow);
            const float TotalInnerH=ContenderBarHeight+(SelfBars.bMomentum?ContenderMomentumHeight+1.f:0.f);
            const float BarLeft=OwnX-ContenderBarWidth*.5f,BarTop=OwnBottom-TotalInnerH-1.5f;
            // On air: the own bar is the ball orange (colour blind: the own blue), behind the own seat plate; no name.
            DrawSegmentedBar(BarLeft,BarTop,ContenderBarWidth,ContenderBarHeight,Combat.HPP2,Combat.MaxHPP2,Combat.ShieldP2,
                // Low, the own overhead bar takes the strip's low ink (live red; colour blind: gold).
                PC->HUDUI&&PC->HUDUI->IsOwnHealthLow()?(bColorblind?LDBroadcast::Gold:LDBroadcast::LiveRed):bColorblind?WorldOwnHPColorblind:WorldOwnHPFill,
                OwnTrail,SelfBars.bMomentum,SelfBars.Momentum,nullptr);

            const ALDCharacter* OwnCharacter=Cast<ALDCharacter>(OwnBody);
            float ReachLeft=BarLeft-2.f,ReachRight=BarLeft+ContenderBarWidth+2.f;
            float ReachTop=BarTop-2.f,ReachBottom=OwnBottom;
            if(OwnCharacter)
            {
                int32 Seat=LDHUD::SeatOf(Public->DemoLobby,Own.ContenderId);
                if(Seat==INDEX_NONE){Seat=OwnCharacter->PresentationKey;}
                const FLDProgressionView* OwnProgression=PC->ReadOwnProgression();
                const uint8 OwnLevel=OwnProgression&&OwnProgression->bValid?OwnProgression->Level:0;
                const float PlateLeft=DrawLevelBadge(BarLeft,BarTop,TotalInnerH,Seat,OwnLevel);
                ReachLeft=FMath::Min(ReachLeft,PlateLeft);
                ReachTop=FMath::Min(ReachTop,FMath::Min(BarTop-3.f,BarTop+TotalInnerH*.5f-LevelRadius-1.f));
                ReachBottom=FMath::Max(ReachBottom,BarTop+TotalInnerH*.5f+LevelRadius);
            }
            float BestCCFrac=0.f;FString BestCCName;
            for(const FLDCombatStatusView& St:Combat.Statuses)
            {
                const TCHAR* CCName=nullptr;
                if(WorldIsHardCC(St.StatusId,CCName)&&bHasServerMs&&St.ExpiresAtMs>NowServerMs)
                {
                    const float RemSec=float(St.ExpiresAtMs-NowServerMs)/1000.f;
                    const float Frac=FMath::Clamp(RemSec/2.5f,.08f,1.f);
                    if(Frac>BestCCFrac){BestCCFrac=Frac;BestCCName=CCName;}
                }
            }
            if(BestCCFrac>0.f)
            {
                // A hard control: the white bar of its time over the health bar and its name on a white chip.
                const float CCTop=ReachTop-WorldCCBarHeight-2.f;
                Box(2,FVector2f(BarLeft-1.f,CCTop-1.f),FVector2f(ContenderBarWidth+2.f,WorldCCBarHeight+2.f),WorldOuterRim);
                Box(3,FVector2f(BarLeft,CCTop),FVector2f(ContenderBarWidth*BestCCFrac,WorldCCBarHeight),WorldCCBarFill);
                const FVector2f CCE=LDRingPaint::MeasureKept(BestCCName,TinyBoldFont);
                const FVector2f ChipSize=Chip(BestCCName,TinyBoldFont,WorldCCBarFill,LDBroadcast::Ink,FVector2f(BarLeft,CCTop-3.5f-CCE.Y-2.f));
                ReachTop=CCTop-3.5f-ChipSize.Y;
            }
            const TArray<FLDOwnStatusMark>* Marks=PC->HUDUI?&PC->HUDUI->GetOwnStatusMarks():nullptr;
            if (Frame && Frame->OwnRuneFlags)
            {
                const float Side = FMath::RoundToFloat(OwnStatusSide * TextScale);
                TArray<ELDFieldPickupKind, TInlineAllocator<5>> Runes;
                for (uint8 Index = uint8(ELDFieldPickupKind::Speed); Index <= uint8(ELDFieldPickupKind::Damage); ++Index)
                {
                    if (Frame->OwnRuneFlags & (1U << Index)) { Runes.Add(ELDFieldPickupKind(Index)); }
                }
                const auto Squares = LDWorldLabels::OwnStatusIconRects(Runes.Num(), OwnX, ReachTop - WorldRowGap - 1.f,
                    Side, OwnStatusGap, OwnStatusPerRow);
                for (int32 Index = 0; Index < Squares.Num(); ++Index)
                {
                    const FSlateRect& Square = Squares[Index];
                    PaintRune(Runes[Index], FVector2f(Square.Left,Square.Top), Side);
                    ReachTop = FMath::Min(ReachTop, Square.Top - WorldRowGap);
                    ReachLeft = FMath::Min(ReachLeft, Square.Left);
                    ReachRight = FMath::Max(ReachRight, Square.Right);
                }
            }
            // The own marks in the HUD's order (control, hurts, helps), then the own short windows (免控, 站稳).
            const TArray<LDWorldLabels::FLabel::FStatusPart> OwnCues=LDWorldLabels::CueParts(Frame?Frame->OwnProtoFlags:0);
            const int32 MarkCount=Marks?Marks->Num():0;
            if(MarkCount+OwnCues.Num()>0)
            {
                const float Side=OwnMarkSide;
                const TArray<FSlateRect> Squares=LDWorldLabels::OwnStatusIconRects(MarkCount+OwnCues.Num(),OwnX,ReachTop-WorldRowGap-1.f,Side,OwnStatusGap,OwnStatusPerRow);
                for(int32 Index=0;Index<Squares.Num();++Index)
                {
                    const FSlateRect& Square=Squares[Index];
                    const FVector2f At(Square.Left,Square.Top);
                    if(Index<MarkCount)
                    {
                        const FLDOwnStatusMark& Mark=(*Marks)[Index];
                        FString ElementGlyph;FLinearColor ElementInk;
                        const bool bElement=Mark.StatusId!=0&&LDWorldLabels::ElementDisc(Mark.StatusId,ElementGlyph,ElementInk);
                        const LDWorldLabels::EStatusTone Tone=Mark.StatusId!=0?LDWorldLabels::StatusTone(Mark.StatusId)
                            :Mark.bPositive?LDWorldLabels::EStatusTone::Helps:LDWorldLabels::EStatusTone::Hurts;
                        PaintMark(At,Side,Tone,bElement,ElementInk,bElement?nullptr:PC->HUDUI->OwnStatusBrush(Mark.ViewIndex),
                            bElement?ElementGlyph:Mark.Glyph,Mark.Stacks,Mark.Remaining,NAME_None);
                        OwnMarkRects.Add(FSlateRect(FVector2D(G.LocalToAbsolute(FVector2f(Square.Left,Square.Top))),FVector2D(G.LocalToAbsolute(FVector2f(Square.Right,Square.Bottom)))));
                    }
                    else
                    {
                        const LDWorldLabels::FLabel::FStatusPart& Cue=OwnCues[Index-MarkCount];
                        PaintMark(At,Side,Cue.Tone,false,FLinearColor::White,nullptr,Cue.Glyph,1,-1.f,NAME_None);
                    }
                    ReachTop=FMath::Min(ReachTop,Square.Top-2.f);ReachLeft=FMath::Min(ReachLeft,Square.Left-2.f);ReachRight=FMath::Max(ReachRight,Square.Right+2.f);
                }
            }
            else if(!OwnNotice.IsEmpty())
            {
                const float NoticeHalf=LDRingPaint::MeasureKept(OwnNotice,StatusFont).X*.5f+4.f;
                float NoticeBottom=ReachTop-WorldRowGap;
                ChipLine(OwnNotice,StatusFont,FLinearColor(.02f,.03f,.05f,.92f),LDHUDStyle::TextSecondary,OwnX,NoticeBottom);
                ReachTop=NoticeBottom;ReachLeft=FMath::Min(ReachLeft,OwnX-NoticeHalf);ReachRight=FMath::Max(ReachRight,OwnX+NoticeHalf);
            }
            Placed.Add(FSlateRect(ReachLeft,ReachTop,ReachRight,ReachBottom));
        }
    }
    else if(IsValid(NoticeBody)&&Projector.Project(NoticeBody->PresentedLocation()+FVector(0,0,OwnBarsHeadroomCm),OwnScreen))
    {
        const float OwnX=float(OwnScreen.X)*ToLocalX,OwnBottom=float(OwnScreen.Y)*ToLocalY;
        if(!Culled(OwnX,OwnBottom))
        {
            const float NoticeHalf=LDRingPaint::MeasureKept(OwnNotice,StatusFont).X*.5f+4.f;
            float NoticeTop=OwnBottom;
            ChipLine(OwnNotice,StatusFont,FLinearColor(.02f,.03f,.05f,.92f),LDHUDStyle::TextSecondary,OwnX,NoticeTop);
            Placed.Add(FSlateRect(OwnX-NoticeHalf,NoticeTop,OwnX+NoticeHalf,OwnBottom));
        }
    }
    if(PC->HUDUI){PC->HUDUI->ReportOwnStatusRects(MoveTemp(OwnMarkRects));}
    // C-12: while a shown caster's unit skill locks the own body, a red mark over the own head points toward that caster.
    FVector2D LockScreen;
    if(Frame&&IsValid(OwnBody)&&!Frame->IncomingLocks.IsEmpty()
        &&Projector.Project(OwnBody->PresentedLocation()+FVector(0,0,OwnBarsHeadroomCm+60.),LockScreen))
    {
        const FVector2f Head(float(LockScreen.X)*ToLocalX,float(LockScreen.Y)*ToLocalY);
        const FLinearColor LockInk=LDWorldIndicatorStyle::Ink(WorldIncomingLockInk);
        Diamond(12,Head,BadgeSide,LockInk);
        for(const FLDObservedIncomingLock& Lock:Frame->IncomingLocks)
        {
            const FLDObservedUnitView* Caster=Frame->Units.FindByPredicate([&Lock](const FLDObservedUnitView& Unit){return Unit.Handle==Lock.SourceHandle;});
            FVector2D CasterScreen;
            if(!Caster||!Projector.Project(FVector(Caster->FeetCm)+FVector(0,0,OwnBarsHeadroomCm),CasterScreen)){continue;}
            const FVector2f Toward=FVector2f(float(CasterScreen.X)*ToLocalX,float(CasterScreen.Y)*ToLocalY)-Head;
            if(Toward.IsNearlyZero()){continue;}
            FSlateDrawElement::MakeLines(E,Base+12,G.ToPaintGeometry(),{Head,Head+Toward.GetSafeNormal()*(BadgeSide*2.2f)},
                ESlateDrawEffect::None,LockInk,true,2.f*LDWorldIndicatorStyle::StrokeScale);
        }
    }

    // C-10 prototype (-LDProtoAgency) 急眼了 and ST-01 免控 / 站稳 are marks in each body's status row (LDWorldLabels::CueParts).

    // Prune unit damage-trail and occlusion caches strictly to handles visible in this exact frame (no cross-visibility memory).
    TSet<FGuid> SeenHandles;
    if(Frame){for(const FLDObservedUnitView& Unit:Frame->Units){SeenHandles.Add(Unit.Handle);}}
    for(auto It=UnitTrails.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}
    for(auto It=UnitOcclusions.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}

    struct FPending
    {
        LDWorldLabels::FLabel Label;
        int64 CurrentHPP2=0,MaxHPP2=0,ShieldP2=0;
        bool bHasMomentum=false;
        float MomentumFrac=0.f;
        bool bEmpowerReady=false;
        float CCFrac=0.f;
        FString CCName;
        // The status row's marks in priority order and how many a "+N" mark stands for (LDWorldLabels::ShownStatusOrder).
        TArray<int32> MarkOrder;
        int32 HiddenMarks=0;
        LDWorldLabels::FBarTrailState TrailSnapshot;
        float CentreX=0.f,Bottom=0.f,LeftReach=0.f,RightReach=0.f,TextWidth=0.f,Height=0.f,Row=0.f;
        float Below=0.f;  // how far the level badge reaches under Bottom
        bool bPublicService=false;
        // The current target (inspected) or the unit under the pointer: its name shows and a contender's bar turns live red.
        bool bFocused=false;
        // 掏兜: the own stacks on this carrier ("2/3"); empty otherwise.
        FString Pickpocket;
        // The emblem carrier (public): his bar is framed in gold with the emblem's seconds left ("章 42").
        FString Carrier;
    };
    TArray<FPending> Pending;
    {
    TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Gather);
    if(Public->PublicMatch.Generation==Own.Match&&Public->PublicMatch.Phase==ELDMatchPhase::Rest)
    {
        const auto PublicLabel=[&](const FVector& Position,const FString& Name)
        {
            FVector2D Screen;
            if(!Projector.Project(Position,Screen)){return;}
            FPending Entry;Entry.Label.Name=Name;Entry.bPublicService=true;
            Entry.CentreX=float(Screen.X)*ToLocalX;Entry.Bottom=float(Screen.Y)*ToLocalY;
            if(Culled(Entry.CentreX,Entry.Bottom)){return;}
            const FVector2f Extent=LDRingPaint::MeasureKept(Name,CampFont);
            Entry.TextWidth=Extent.X;Entry.Height=Extent.Y;
            Pending.Add(MoveTemp(Entry));
        };
    }
    if(Frame)
    {
        for(const FLDObservedUnitView& Unit:Frame->Units)
        {
            FVector Centre;
            bool bRecentAttacker=false;
            if(!Relay->ReadPresentedLocation(Unit.Handle,Unit.ObservationEpoch,Centre,&bRecentAttacker)){continue;}
            const bool bContender=Unit.Kind==ELDObservedUnitKind::Contender;
            FPending Entry;
            Entry.Label=LDWorldLabels::Build(Unit,bContender?LDHUD::ObservedContenderName(Public->DemoLobby,Unit.ContenderId)
                :FString(),Content,Frame->SampledAtServerSec);
            Entry.CurrentHPP2=Unit.Health.CurrentP2;
            Entry.MaxHPP2=Unit.Health.MaxP2;
            Entry.ShieldP2=Entry.MaxHPP2>0?FMath::RoundToInt64(double(Entry.Label.ShieldFraction)*double(Entry.MaxHPP2)):0;
            if(bContender&&(Unit.AuthorizedFieldMask&LDObservation::Momentum)!=0)
            {
                Entry.bHasMomentum=true;
                Entry.MomentumFrac=float(Unit.MomentumBar)/float(LDObservation::MomentumBarFull);
                Entry.bEmpowerReady=Unit.EmpowerReady!=0;
            }
            for(const FLDObservedStatus& St:Unit.Statuses)
            {
                const TCHAR* CCName=nullptr;
                if(WorldIsHardCC(St.StatusId,CCName)&&St.ExpiresAtServerMs>0)
                {
                    const double RemSec=(double(St.ExpiresAtServerMs)-FrameServerSec*1000.)/1000.;
                    if(RemSec>0.)
                    {
                        const float Frac=float(FMath::Clamp(RemSec/2.5,.08,1.));
                        if(Frac>Entry.CCFrac){Entry.CCFrac=Frac;Entry.CCName=CCName;}
                    }
                }
            }
            Entry.Label.StatusParts.Append(LDWorldLabels::CueParts(Unit.CueFlags));
            if(Entry.Label.bHealth)
            {
                LDWorldLabels::FBarTrailState& Trail=UnitTrails.FindOrAdd(Unit.Handle);
                LDWorldLabels::AdvanceBarTrail(Trail,Entry.CurrentHPP2,Entry.MaxHPP2,Entry.ShieldP2,
                    Unit.RecentHitAgePlusOneMs!=0?Unit.HitFlags:0,Unit.RecentHitId,UiNow);
                Entry.TrailSnapshot=Trail;
            }
            if(bContender)
            {
                // Nobody can be attacked in a rest.
                Entry.Label.bPeaceful=Public->PublicMatch.Phase==ELDMatchPhase::Rest;
                if(bPickpocket&&Unit.ContenderId==OwnCombatView.PickpocketTarget)
                {Entry.Pickpocket=FString::Printf(TEXT("%d/%lld"),OwnCombatView.PickpocketStacks,Content->Parameters.Milestone.PickpocketStacks);}
                if(const FLDEmblemView* Carried=Public->PublicMatch.Emblems.FindByPredicate([&Unit](const FLDEmblemView& Emblem)
                    {return Emblem.Carrier.IsValid()&&Emblem.Carrier==Unit.ContenderId;}))
                {
                    Entry.Carrier=bLabelClock?FString::Printf(TEXT("章 %lld"),FMath::Max<int64>(0,(Carried->ExpireAtMs-LabelNowMs+999)/1000)):FString(TEXT("章"));
                }
            }
            Entry.bFocused=(bHasHovered&&Unit.Handle==HoveredHandle&&Unit.ObservationEpoch==HoveredEpoch)||(bHasInspected&&Unit.Handle==Inspected.Handle);
            // Progressive disclosure in a crowd: the focused unit shows every mark, the others their most urgent ones.
            Entry.MarkOrder=LDWorldLabels::ShownStatusOrder(Entry.Label.StatusParts,Entry.bFocused?0:LDWorldLabels::UnfocusedStatusMax,Entry.HiddenMarks);
            // A camp member keeps its tier in its bar's size and accent; the Boss keeps its name.
            const bool bBossLabel=Entry.Label.CampTier==int8(ELDDemoCampTier::Boss)||Entry.Label.CreatureId==uint8(ELDDemoMonsterId::MonsterDean);
            if(!bContender&&!Entry.bFocused&&!bBossLabel&&!Unit.bPeddler){Entry.Label.Name.Reset();}
            // A contender's name stays within its bar block: a longer one ends in "…".
            if(bContender&&LDRingPaint::MeasureKept(Entry.Label.Name,ContenderFont).X>ContenderNameMax)
            {
                FString& Name=Entry.Label.Name;
                while(Name.Len()>1&&LDRingPaint::MeasureKept(Name+TEXT("…"),ContenderFont).X>ContenderNameMax)
                {
                    // One whole character at a time: a surrogate pair leaves together.
                    Name.LeftChopInline(1);
                    if(Name.Len()>1&&StringConv::IsHighSurrogate(uint32(Name[Name.Len()-1]))){Name.LeftChopInline(1);}
                }
                Name+=TEXT("…");
            }
            const LDWorldLabels::FLabel& Label=Entry.Label;
            {
                const FVector UnitFeet=Centre-FVector(0.,0.,88.);
                const double UnitHeightCm=bContender?176.:WorldLabelHeadroomCm(Label)+48.;
                const double UnitRadiusCm=bContender?38.:44.;
                if(bContender&&!Label.bPeaceful)
                {
                    LDWorldLabels::FOcclusionSample& Occ=UnitOcclusions.FindOrAdd(Unit.Handle);
                    FSlateRect SilBounds;
                    if(SampleChestOccluded(Occ,UnitFeet)&&ProjectUnitCapsule(UnitFeet,UnitHeightCm,UnitRadiusCm,SilBounds))
                    {
                        DrawCapsuleSilhouette(SilBounds,EnemySilhouetteTint);
                    }
                }
                if(!Label.bPeaceful&&(bRecentAttacker||(bHasHovered&&Unit.Handle==HoveredHandle&&Unit.ObservationEpoch==HoveredEpoch)))
                {
                    FSlateRect HoverBounds;
                    if(ProjectUnitCapsule(UnitFeet,UnitHeightCm,UnitRadiusCm,HoverBounds))
                    {
                        DrawBodyOutline(HoverBounds,bRecentAttacker?LDBroadcast::Orange:HoverHighlightTint);
                    }
                }
            }
            FVector2D Screen;
            if((Label.Name.IsEmpty()&&Label.StatusParts.IsEmpty()&&!Label.bHealth)||!Projector.Project(Centre+FVector(0,0,WorldLabelHeadroomCm(Label)),Screen)){continue;}
            Entry.CentreX=float(Screen.X)*ToLocalX;Entry.Bottom=float(Screen.Y)*ToLocalY;
            if(Culled(Entry.CentreX,Entry.Bottom)){continue;}
            if(Label.bHealth)
            {
                const FVector2f Dim=WorldBarDimensions(Label);
                const float BarRimW=Dim.X+3.f;
                const float TotalInnerH=Dim.Y+(Entry.bHasMomentum?ContenderMomentumHeight+1.f:0.f);
                const float TotalBarH=TotalInnerH+3.f;
                const bool bBadge=Label.bContender;
                const float ExtraTop=Entry.CCFrac>0.f?WorldCCBarHeight+LDRingPaint::MeasureKept(Entry.CCName,TinyBoldFont).Y+9.f:0.f;
                // The badge is centred on the bar block, whose bottom rim sits on Bottom: its top and bottom edges around it.
                Entry.Row=FMath::Max(TotalBarH,bBadge?TotalInnerH*.5f+1.5f+LevelRadius+1.f:0.f)+ExtraTop;
                Entry.Below=bBadge?FMath::Max(0.f,LevelRadius-TotalInnerH*.5f-1.5f):0.f;
                Entry.LeftReach=BarRimW*.5f+(bBadge?WorldBadgeGap+BadgeRim:0.f);
                Entry.RightReach=BarRimW*.5f;
                if(!Entry.Pickpocket.IsEmpty()){Entry.RightReach+=LDRingPaint::MeasureKept(Entry.Pickpocket,TinyBoldFont).X+12.f;}
                if(!Entry.Carrier.IsEmpty()){Entry.RightReach+=LDRingPaint::MeasureKept(Entry.Carrier,TinyBoldFont).X+14.f;}
            }
            float Lines=0.f;
            if(!Label.Name.IsEmpty())
            {
                const FVector2f Name=LDRingPaint::MeasureKept(Label.Name,Label.bContender?ContenderFont:CampFont);
                Entry.TextWidth=FMath::Max(Entry.TextWidth,Name.X);Lines+=Name.Y;
            }
            if(const int32 Count=Entry.MarkOrder.Num()+(Entry.HiddenMarks>0?1:0);Count>0)
            {
                // The status marks' rows (as painted below).
                const float Side=OtherMarkSide;
                const int32 Rows=(Count+OwnStatusPerRow-1)/OwnStatusPerRow;
                Entry.TextWidth=FMath::Max(Entry.TextWidth,float(FMath::Min(Count,OwnStatusPerRow))*(Side+OwnStatusGap));
                Lines+=float(Rows)*(Side+OwnStatusGap)+3.f;
            }
            Entry.Height=Entry.Row+(Entry.Row>0.f&&Lines>0.f?WorldRowGap:0.f)+Lines;
            Pending.Add(MoveTemp(Entry));
        }
    }
    }
    TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Draw);
    Pending.Sort([](const FPending& A,const FPending& B){return A.Bottom>B.Bottom;});
    for(FPending& Entry:Pending)
    {
        float Bottom=Entry.Bottom;
        // The space the label really draws in: its bar row around the unit and its text rows where RowLeft puts them.
        const bool bBar=Entry.LeftReach>0.f||Entry.RightReach>0.f;
        const float TextLeft=RowLeft(Entry.CentreX,Entry.TextWidth);
        const float Left=bBar?FMath::Min(Entry.CentreX-Entry.LeftReach,TextLeft):TextLeft;
        const float Right=bBar?FMath::Max(Entry.CentreX+Entry.RightReach,TextLeft+Entry.TextWidth):TextLeft+Entry.TextWidth;
        // HUD chrome wins: a label whose rect meets the strip, score bug, target card, minimap or another HUD block is not
        // drawn (presentation only; the unit and its data are untouched). Labels only step up past each other.
        const auto OnChrome=[&](float AtBottom)
        {
            for(const FSlateRect& Other:HudReserved)
            {if(Left-4.f<Other.Right&&Right+4.f>Other.Left&&AtBottom-Entry.Height-4.f<Other.Bottom&&AtBottom+Entry.Below>Other.Top){return true;}}
            // The open build ring wins too: a label that would sit on a ring part (band, host, card, table) is not drawn,
            // sampled at the label's corners and centre.
            if(Ring&&Ring->IsOpen())
            {
                const float Top=AtBottom-Entry.Height;
                const float Foot=AtBottom+Entry.Below;
                const FVector2D Samples[]={{Left,Top},{Right,Top},{Left,Foot},{Right,Foot},{(Left+Right)*.5f,(Top+Foot)*.5f}};
                for(const FVector2D& Sample:Samples){if(Ring->IsHit(G.LocalToAbsolute(Sample))){return true;}}
            }
            return false;
        };
        // The current target and the emblem carrier are never dropped for HUD chrome: they step to the nearest clear spot
        // within a short reach of the body, else keep their own place under the HUD.
        const bool bKeep=Entry.bFocused||!Entry.Carrier.IsEmpty();
        if(OnChrome(Bottom))
        {
            if(!bKeep){continue;}
            const float Reach=FMath::Max(120.f,Entry.Height*2.f);
            for(float Step=8.f;Step<=Reach;Step+=8.f)
            {
                if(Bottom-Step>=Entry.Height&&!OnChrome(Bottom-Step)){Bottom-=Step;break;}
                if(Bottom+Step<=Size.Y&&!OnChrome(Bottom+Step)){Bottom+=Step;break;}
            }
        }
        for(bool bMoved=true;bMoved;)
        {
            bMoved=false;
            for(const FSlateRect& Other:Placed)
            {
                if(Left<Other.Right&&Right>Other.Left&&Bottom-Entry.Height<Other.Bottom&&Bottom+Entry.Below>Other.Top){Bottom=Other.Top-2.f-Entry.Below;bMoved=true;}
            }
        }
        if(Entry.bPublicService&&Bottom<Entry.Height)
        {
            Bottom=Entry.Bottom+Entry.Height+2.f;
            for(bool bMoved=true;bMoved;)
            {
                bMoved=false;
                for(const FSlateRect& Other:Placed)
                {
                    if(Left<Other.Right&&Right>Other.Left&&Bottom-Entry.Height<Other.Bottom&&Bottom>Other.Top)
                    {Bottom=Other.Bottom+Entry.Height+2.f;bMoved=true;}
                }
            }
            if(!bKeep&&Bottom>Size.Y){continue;}
        }
        if(!bKeep&&OnChrome(Bottom)){continue;}
        // A kept label pushed off the top by the labels above stays on screen, over them if need be.
        if(bKeep){Bottom=FMath::Clamp(Bottom,Entry.Height,FMath::Max(Entry.Height,float(Size.Y)));}
        if(Bottom<Entry.Height){continue;}
        Placed.Add(FSlateRect(Left,Bottom-Entry.Height,Right,Bottom+Entry.Below));
        const LDWorldLabels::FLabel& Label=Entry.Label;
        const float CentreX=Entry.CentreX;
        if(Label.bHealth)
        {
            const FVector2f Dim=WorldBarDimensions(Label);
            const float TotalInnerH=Dim.Y+(Entry.bHasMomentum?ContenderMomentumHeight+1.f:0.f);
            const float BarLeft=CentreX-Dim.X*.5f;
            const float BarTop=Bottom-TotalInnerH-1.5f;
            const bool bBoss=Label.CampTier==int8(ELDDemoCampTier::Boss)||Label.CreatureId==uint8(ELDDemoMonsterId::MonsterDean);
            const FLinearColor TierAccent=WorldBossFrameInk;
            const bool bFinisher=!Label.bContender&&FinisherBp>0&&Entry.MaxHPP2>0&&Entry.CurrentHPP2>0
                &&Entry.CurrentHPP2<LDMilestones::ShareP2(Entry.MaxHPP2,FinisherBp);
            const FLinearColor HPFill=!Label.bContender?(bFinisher?LDBroadcast::Gold:WorldCampHPFill):Label.bPeaceful?LDHUDStyle::PeacefulHealth
                :(bColorblind?WorldEnemyHPColorblind:WorldEnemyHPFill);
            const bool bTargetFrame=Label.bContender&&!Label.bPeaceful&&(Entry.bFocused||!Entry.Carrier.IsEmpty());
            const FLinearColor TargetFrame=Entry.Carrier.IsEmpty()?FLinearColor::White:LDBroadcast::Gold;
            DrawSegmentedBar(BarLeft,BarTop,Dim.X,Dim.Y,Entry.CurrentHPP2,Entry.MaxHPP2,Entry.ShieldP2,
                HPFill,Entry.TrailSnapshot,Entry.bHasMomentum,Entry.MomentumFrac,
                bBoss?&TierAccent:bTargetFrame?&TargetFrame:nullptr,Entry.bEmpowerReady,1.f,FLinearColor::Transparent);
            float RightTag=BarLeft+Dim.X+8.f;
            if(!Entry.Carrier.IsEmpty())
            {
                // The carrier tag: gold plate, dark figures, right of the bar.
                const FVector2f CE=LDRingPaint::MeasureKept(Entry.Carrier,TinyBoldFont);
                const FVector2f At(RightTag+1.f,BarTop+TotalInnerH*.5f-CE.Y*.5f);
                Box(1,At-FVector2f(4.f,2.f),CE+FVector2f(8.f,4.f),WorldOuterRim);
                Box(2,At-FVector2f(3.f,1.f),CE+FVector2f(6.f,2.f),LDBroadcast::Gold);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(CE,FSlateLayoutTransform(At)),Entry.Carrier,TinyBoldFont,
                    ESlateDrawEffect::None,LDBroadcast::Ink);
                RightTag+=CE.X+14.f;
            }
            if(!Entry.Pickpocket.IsEmpty())
            {
                const FVector2f PE=LDRingPaint::MeasureKept(Entry.Pickpocket,TinyBoldFont);
                const FVector2f At(RightTag,BarTop+TotalInnerH*.5f-PE.Y*.5f);
                Box(1,At-FVector2f(3.f,1.f),PE+FVector2f(6.f,2.f),WorldOuterRim);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(PE,FSlateLayoutTransform(At)),Entry.Pickpocket,TinyBoldFont,
                    ESlateDrawEffect::None,LDBroadcast::Gold);
            }

            float UpperY=BarTop-2.f;
            // A training dummy is nobody's seat: it keeps its name and bar only.
            if(Label.bContender)
            {
                DrawLevelBadge(BarLeft,BarTop,TotalInnerH,Label.Presentation,Label.Level);
                UpperY=FMath::Min(UpperY,FMath::Min(BarTop-3.f,BarTop+TotalInnerH*.5f-LevelRadius-1.f));
            }
            else if(!bBoss&&Label.CampTier>=0&&DisplayContent)
            {
                // A camp member: the level the camp is recommended for, rimmed and figured in the own verdict's colour.
                const FLDDemoMonsterDefinition* Species=Content->Monsters.FindByPredicate([&Label](const FLDDemoMonsterDefinition& M)
                    {return M.NativeId==Label.CreatureId;});
                if(Species)
                {
                    const uint8 Stage=uint8(FMath::Clamp(Label.CampStage>=0?int32(Label.CampStage):StandingStage,0,int32(MAX_uint8)));
                    const FLinearColor Verdict=LDCampThreat::Ink(bThreat?CampThreat.Verdict(*Species,Stage):ELDCampThreat::Unknown);
                    DrawHexBadge(BarLeft,BarTop,TotalInnerH,Verdict,
                        LDCampThreat::LevelText(LDCampThreat::CachedRecommendedLevel(*Species,Stage,*DisplayContent),*DisplayContent),Verdict);
                    UpperY=FMath::Min(UpperY,FMath::Min(BarTop-3.f,BarTop+TotalInnerH*.5f-LevelRadius-1.f));
                }
            }
            if(Entry.CCFrac>0.f)
            {
                // A hard control: the white bar of its time and its name on a white chip.
                const float CCTop=UpperY-WorldCCBarHeight-1.f;
                Box(2,FVector2f(BarLeft-1.f,CCTop-1.f),FVector2f(Dim.X+2.f,WorldCCBarHeight+2.f),WorldOuterRim);
                Box(3,FVector2f(BarLeft,CCTop),FVector2f(Dim.X*Entry.CCFrac,WorldCCBarHeight),WorldCCBarFill);
                const FVector2f CCE=LDRingPaint::MeasureKept(Entry.CCName,TinyBoldFont);
                const FVector2f ChipSize=Chip(Entry.CCName,TinyBoldFont,WorldCCBarFill,LDBroadcast::Ink,FVector2f(BarLeft,CCTop-3.5f-CCE.Y-2.f));
                UpperY=CCTop-3.5f-ChipSize.Y-1.f;
            }
            Bottom=UpperY-WorldRowGap;
        }
        if(!Label.Name.IsEmpty())
        {
            const FLinearColor Ink=Label.bContender?(Label.Presentation<8?LDBroadcast::SeatInk(Label.Presentation):WorldLabelContenderInk)
                :Label.CampTier==int8(ELDDemoCampTier::Boss)?WorldBossNameInk
                :Label.CampTier>=0?FLinearColor::White:WorldLabelCampInk;
            Line(Label.Name,Label.bContender?ContenderFont:CampFont,Ink,CentreX,Bottom);
        }
        if(const int32 Count=Entry.MarkOrder.Num()+(Entry.HiddenMarks>0?1:0);Count>0)
        {
            // The status row over the name (LDWorldLabels' language), in priority order, a "+N" mark for the rest.
            const float Side=OtherMarkSide;
            const TArray<FSlateRect> Squares=LDWorldLabels::OwnStatusIconRects(Count,CentreX,Bottom-2.f,Side,OwnStatusGap,OwnStatusPerRow);
            float Top=Bottom;
            for(int32 Index=0;Index<Squares.Num();++Index)
            {
                const FSlateRect& Square=Squares[Index];
                const FVector2f At(Square.Left,Square.Top);
                if(!Entry.MarkOrder.IsValidIndex(Index))
                {
                    PaintMark(At,Side,LDWorldLabels::EStatusTone::Overflow,false,FLinearColor::White,nullptr,
                        FString::Printf(TEXT("+%d"),Entry.HiddenMarks),1,-1.f,NAME_None);
                }
                else
                {
                    const LDWorldLabels::FLabel::FStatusPart& Part=Label.StatusParts[Entry.MarkOrder[Index]];
                    const FSlateBrush* Picture=nullptr;
                    if(!Part.IconId.IsEmpty()&&!Part.bElement)
                    {
                        if(FSlateBrush* Known=StatusBrushes.Find(Part.IconId)){Picture=Known;}
                        else if(UTexture2D* Texture=LDUIIcons::Find(Part.IconId))
                        {
                            StatusTextures.Add(Part.IconId,Texture);
                            FSlateBrush& Brush=StatusBrushes.Add(Part.IconId);
                            Brush.SetResourceObject(Texture);Brush.ImageSize=FVector2D(64,64);Brush.DrawAs=ESlateBrushDrawType::Image;
                            Picture=&Brush;
                        }
                    }
                    PaintMark(At,Side,Part.Tone,Part.bElement,Part.ElementInk,Picture,Part.Glyph,Part.Stacks,-1.f,Part.StatId);
                }
                Top=FMath::Min(Top,Square.Top-2.f);
            }
            Bottom=Top;
        }
    }
    // Field sites (the airdrop, the mid-field objective, the delivery lockers out now): one plate over each, so a ring on
    // the ground says what it is and how long it lasts. A one-character block in the site's state colour (white: coming,
    // orange: open to take, gold: the airdrop), its name, the seconds left as a figure. A mini flag carries its spray under
    // the plate in the sprayer's seat colour (live red while contested); a locker someone is opening shows its channel's
    // progress (FL-06: the own channel reads 你在开). Each name carries the points the site pays, or instead the state the
    // player cannot see (LDHUD::ObjectivePlateName and its kin).
    {
        const FLDPublicMatchView& Match=Public->PublicMatch;
        int64 NowMs=0;
        const bool bField=Match.Generation!=0&&Match.Generation==Own.Match&&(Match.Phase==ELDMatchPhase::Development||Match.Phase==ELDMatchPhase::CaptureOpen);
        if(bField&&!bBuildRingOpen&&PC->ReadDemoAuthorityTimeMs(NowMs))
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Sites);
            const int64 T=LDMatchTimeline::FieldNowFromView(Match.Timeline,NowMs);
            const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(18.f,true,TextScale),GlyphFont=LDBroadcastPaint::LabelFont(20.f,true,TextScale);
            const FSlateFontInfo FigureFont=LDBroadcastPaint::FigureFont(24.f,TextScale);
            const float Side=FMath::RoundToFloat(32.f*TextScale);
            // Progress < 0: no bar; Progress > 1: the running bar.
            // A goal off screen: an arrow on the screen's edge towards it, with its glyph block, the seconds it has left and how
            // far it is from the own body (the final's flag and the mid-field objective only).
            const FVector OwnAt=IsValid(OwnBody)?OwnBody->PresentedLocation():(PC->GetPawn()?PC->GetPawn()->GetActorLocation():FVector::ZeroVector);
            TArray<FBox2D> EdgeAvoid;
            for(const FSlateRect& Area:HudReserved){EdgeAvoid.Emplace(FVector2D(Area.Left,Area.Top),FVector2D(Area.Right,Area.Bottom));}
            const auto EdgeMark=[&](const FVector& SiteCm,const TCHAR* Glyph,const FLinearColor& Ink,int64 LeftMs,const FLinearColor* GlyphFill=nullptr,const FLinearColor* Rim=nullptr)
            {
                FVector2D Screen;
                const bool bFront=Projector.Project(SiteCm,Screen);
                FVector2f To(float(Screen.X)*ToLocalX-Size.X*.5f,float(Screen.Y)*ToLocalY-Size.Y*.5f);
                if(!bFront){To=-To;}
                if(To.IsNearlyZero()){return;}
                const FString Far=FString::Printf(TEXT("%.0f 米"),FVector::Dist2D(OwnAt,SiteCm)/100.);
                // m:ss, so the time never reads as a second distance next to the metres.
                const FString Seconds=LeftMs>0?LDHUD::Clock(LeftMs):FString();
                const FVector2f FarExt=LDRingPaint::MeasureKept(Far,FigureFont),SecExt=LDRingPaint::MeasureKept(Seconds,FigureFont),GlyphExt=LDRingPaint::MeasureKept(Glyph,GlyphFont);
                const float Side=FMath::RoundToFloat(32.f*TextScale);
                const float W=Side+10.f+(Seconds.IsEmpty()?0.f:SecExt.X+12.f)+FarExt.X+12.f;
                // The chip sits inward of the arrow, both moved off the HUD chrome (LDHUD::EdgeMarkPlace).
                const LDHUD::FEdgeMarkPlace Place=LDHUD::EdgeMarkPlace(FVector2D(To),FVector2D(Size),FVector2D(W,Side),EdgeAvoid,46.f,30.f);
                const FVector2f Dir(Place.Dir),Tip(Place.Tip),Centre(Place.ChipCentre);
                const FVector2f Across(-Dir.Y,Dir.X);
                FSlateDrawElement::MakeLines(E,Base+4,G.ToPaintGeometry(),{Tip+Dir*14.f,Tip-Dir*10.f+Across*14.f,Tip-Dir*10.f-Across*14.f,Tip+Dir*14.f},
                    ESlateDrawEffect::None,LDBroadcast::Orange,true,4.f);
                const FVector2f At(FMath::RoundToFloat(Centre.X-W*.5f),FMath::RoundToFloat(Centre.Y-Side*.5f));
                SitePlates.Emplace(FVector2D(At)-FVector2D(3.5,3.5),FVector2D(At)+FVector2D(W+3.5f,Side+3.5f));
                if(Rim){Box(1,At-FVector2f(3.5f,3.5f),FVector2f(W+7.f,Side+7.f),*Rim);}
                Box(1,At-FVector2f(1.5f,1.5f),FVector2f(W+3.f,Side+3.f),WorldOuterRim);
                Box(2,At,FVector2f(W,Side),FLinearColor(.02f,.035f,.055f,.92f));
                Box(3,At,FVector2f(Side,Side),GlyphFill?*GlyphFill:Ink);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(GlyphExt,FSlateLayoutTransform(At+FVector2f((Side-GlyphExt.X)*.5f,(Side-GlyphExt.Y)*.5f))),Glyph,GlyphFont,
                    ESlateDrawEffect::None,FLinearColor(FColor(0x0A,0x0C,0x10)));
                float TX=At.X+Side+10.f;
                if(!Seconds.IsEmpty())
                {
                    FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(SecExt,FSlateLayoutTransform(FVector2f(TX,At.Y+(Side-SecExt.Y)*.5f))),Seconds,FigureFont,ESlateDrawEffect::None,Ink);
                    TX+=SecExt.X+12.f;
                }
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(FarExt,FSlateLayoutTransform(FVector2f(TX,At.Y+(Side-FarExt.Y)*.5f))),Far,FigureFont,ESlateDrawEffect::None,FLinearColor::White);
            };
            const auto OnScreen=[&](const FVector& SiteCm)
            {
                FVector2D Screen;
                if(!Projector.Project(SiteCm,Screen)){return false;}
                const float X=float(Screen.X)*ToLocalX,Y=float(Screen.Y)*ToLocalY;
                return X>=0.f&&Y>=0.f&&X<=Size.X&&Y<=Size.Y;
            };
            const auto Plate=[&](const FVector& SiteCm,const TCHAR* Glyph,const TCHAR* Name,const FLinearColor& Ink,int64 LeftMs,float Progress,const FLinearColor& ProgressInk,
                LDHUD::EChannelShield Hold=LDHUD::EChannelShield::None,const FLinearColor* ZoneRim=nullptr,const FLinearColor* GlyphFill=nullptr,
                const FLinearColor& Glow=FLinearColor::Transparent)
            {
                FVector2D Screen;
                // High enough to clear the own bars and status row when the own body stands on the site.
                if(!Projector.Project(SiteCm+FVector(0.,0.,520.),Screen)){return;}
                const float X=float(Screen.X)*ToLocalX,Y=float(Screen.Y)*ToLocalY;
                if(Culled(X,Y)){return;}
                const FString Seconds=LeftMs>0?FString::Printf(TEXT("%lld"),(LeftMs+999)/1000):FString();
                const FVector2f NameExt=LDRingPaint::MeasureKept(Name,NameFont),GlyphExt=LDRingPaint::MeasureKept(Glyph,GlyphFont),SecondsExt=LDRingPaint::MeasureKept(Seconds,FigureFont);
                const float W=Side+10.f+NameExt.X+(Seconds.IsEmpty()?0.f:12.f+SecondsExt.X)+12.f;
                const FVector2f At(FMath::RoundToFloat(X-W*.5f),FMath::RoundToFloat(Y-Side));
                // The plate with its rims and, when shown, the progress bar under it.
                SitePlates.Emplace(FVector2D(At)-FVector2D(3.5,3.5),FVector2D(At)+FVector2D(W+3.5f,Side+(Progress>=0.f?12.f:3.5f)));
                // 画地: the own zone counts on this circle, so its plate is ruled in the own seat ink.
                if(Glow.A>0.f){LDUIPaint::Halo(E,Base,G,LDUIPaint::EShape::Rounded,FBox2D(FVector2D(At)-FVector2D(3.5,3.5),FVector2D(At)+FVector2D(W+3.5f,Side+3.5f)),1.f,Glow,12.f);}
                if(ZoneRim){Box(1,At-FVector2f(3.5f,3.5f),FVector2f(W+7.f,Side+7.f),*ZoneRim);}
                Box(1,At-FVector2f(1.5f,1.5f),FVector2f(W+3.f,Side+3.f),WorldOuterRim);
                Box(2,At,FVector2f(W,Side),FLinearColor(.02f,.035f,.055f,.92f));
                Box(3,At,FVector2f(Side,Side),GlyphFill?*GlyphFill:Ink);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(GlyphExt,FSlateLayoutTransform(At+FVector2f((Side-GlyphExt.X)*.5f,(Side-GlyphExt.Y)*.5f))),Glyph,GlyphFont,
                    ESlateDrawEffect::None,FLinearColor(FColor(0x0A,0x0C,0x10)));
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(NameExt,FSlateLayoutTransform(At+FVector2f(Side+10.f,(Side-NameExt.Y)*.5f))),Name,NameFont,
                    ESlateDrawEffect::None,FLinearColor::White);
                if(!Seconds.IsEmpty())
                {
                    FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(SecondsExt,FSlateLayoutTransform(At+FVector2f(W-12.f-SecondsExt.X,(Side-SecondsExt.Y)*.5f))),Seconds,FigureFont,
                        ESlateDrawEffect::None,Ink);
                }
                if(Progress>=0.f)
                {
                    const FVector2f BarAt=At+FVector2f(0.f,Side+3.f);
                    Box(1,BarAt-FVector2f(1.5f,1.5f),FVector2f(W+3.f,9.f),WorldOuterRim);
                    Box(2,BarAt,FVector2f(W,6.f),LDHUDStyle::BarTrack);
                    if(Progress>1.f)
                    {
                        const float Run=float(FMath::Fmod(UiNow,1.2)/1.2),Piece=W*.3f;
                        const float From=FMath::Clamp(-Piece+(W+Piece)*Run,0.f,W),To=FMath::Clamp((W+Piece)*Run,0.f,W);
                        if(To>From){Box(3,BarAt+FVector2f(From,0.f),FVector2f(To-From,6.f),ProgressInk);}
                    }
                    else if(Progress>0.f){Box(3,BarAt,FVector2f(W*FMath::Min(Progress,1.f),6.f),ProgressInk);}
                    // 盾在人在: the own channel holds against control (a shield at the bar's end), cracked once the shield ran short.
                    if(Hold!=LDHUD::EChannelShield::None)
                    {
                        const FVector2D C(BarAt.X+W+12.f,BarAt.Y+3.f);
                        const auto Pt=[&C](float DX,float DY){return C+FVector2D(DX,DY);};
                        const TArray<FVector2D> Outline{Pt(0,-8),Pt(7,-5),Pt(7,.5f),Pt(0,8),Pt(-7,.5f),Pt(-7,-5)};
                        LDUIPaint::Polygon(E,Base+3,G,Outline,LDUIPaint::FFill::Solid(Hold==LDHUD::EChannelShield::Held?WorldShieldRim:LDBroadcast::Grey));
                        if(Hold==LDHUD::EChannelShield::Broken)
                        {
                            FSlateDrawElement::MakeLines(E,Base+4,G.ToPaintGeometry(),{FVector2f(Pt(-2,-9)),FVector2f(Pt(2,-3)),FVector2f(Pt(-2,2)),FVector2f(Pt(2,9))},
                                ESlateDrawEffect::None,LDBroadcast::LiveRed,true,2.f);
                        }
                    }
                }
            };
            const FLDDemoContentParameters* Params=Content?&Content->Parameters:nullptr;
            // Some sites exclude a protected foot; the arena still enrolls it.
            const bool bOwnProtected=LDHUD::OwnProtected(Own,true,NowMs);
            const auto OwnInside=[&](const FVector& CentreCm,double RadiusCm)
            {return bOwnProtected&&RadiusCm>0.&&FVector::DistSquared2D(CentreCm,OwnAt)<=RadiusCm*RadiusCm;};
            const auto RationalCm=[](const FLDDemoRational& Value){return Value.Denominator>0?double(Value.Numerator)/double(Value.Denominator):0.;};
            const FLDAirdropView& Drop=Match.Airdrop;
            if(Drop.Phase==ELDAirdropPhase::Announced||Drop.Phase==ELDAirdropPhase::Landed)
            {
                const bool bLanded=Drop.Phase==ELDAirdropPhase::Landed;
                const FString Name=LDHUD::AirdropPlateName(Drop,Params,bLanded&&Params&&OwnInside(Drop.PositionCm,RationalCm(Params->AirdropPickupRadiusCm)));
                const FLinearColor Ink=bLanded?LDBroadcast::Gold:LDBroadcast::White;
                Plate(Drop.PositionCm,TEXT("外"),*Name,Ink,(bLanded?Drop.ExpireAtMs:Drop.LandAtMs)-T,-1.f,Ink);
            }
            const FLDObjectiveView& Goal=Match.Objective;
            const int32 OwnSeat=LDHUD::SeatOf(Public->DemoLobby,Own.ContenderId);
            const FLinearColor OwnZoneInk=OwnSeat!=INDEX_NONE?LDBroadcast::SeatInk(uint8(OwnSeat)):LDBroadcast::Orange;
            const uint8 ZoneMask=Own.Pacing.ZoneContestMask;
            const bool bOwnCombat=OwnCombatView.Generation==Own.Match&&OwnCombatView.Life==Own.Life;
            if(Goal.Phase==ELDObjectivePhase::Announced||Goal.Phase==ELDObjectivePhase::Open)
            {
                const bool bFlag=Goal.Kind==ELDObjectiveKind::MiniFlag,bOpen=Goal.Phase==ELDObjectivePhase::Open;
                const int32 Seat=Goal.Sprayer.IsValid()?LDHUD::SeatOf(Public->DemoLobby,Goal.Sprayer):INDEX_NONE;
                const float Spray=bFlag&&bOpen&&Goal.SprayNeedMs>0?FMath::Clamp(float(double(Goal.SprayMs)/double(Goal.SprayNeedMs)),0.f,1.f):-1.f;
                const LDHUD::EChannelShield Hold=bFlag&&bOpen&&bOwnCombat&&Goal.Sprayer==Own.ContenderId&&!Goal.bContested
                    ?LDHUD::ChannelShield(&OwnCombatView):LDHUD::EChannelShield::None;
                const FString Name=LDHUD::ObjectivePlateName(Goal,Params,bOpen&&OwnInside(Goal.CentreCm,Goal.RadiusCm));
                Plate(Goal.CentreCm,bFlag?TEXT("旗"):TEXT("擂"),*Name,bOpen?LDBroadcast::Orange:LDBroadcast::White,
                    (bOpen?Goal.ClosesAtT:Goal.OpensAtT)-T,Spray,Goal.bContested?LDBroadcast::LiveRed:Seat>=0?LDBroadcast::SeatInk(uint8(Seat)):LDBroadcast::White,
                    Hold,(ZoneMask&FLDOwnerPacingView::ZoneObjectiveBit)!=0?&OwnZoneInk:nullptr);
                if(!OnScreen(Goal.CentreCm)){EdgeMark(Goal.CentreCm,bFlag?TEXT("旗"):TEXT("擂"),bOpen?LDBroadcast::Orange:LDBroadcast::White,(bOpen?Goal.ClosesAtT:Goal.OpensAtT)-T);}
            }
            const int32 OwnLocker=LDHUD::OwnOpeningLocker(Match.Lockers,Own.Pacing.bLockerOpening,OwnAt);
            for(int32 Index=0;Index<Match.Lockers.Num();++Index)
            {
                const FLDLockerView& Locker=Match.Lockers[Index];
                const LDHUD::FSitePlate Site=LDHUD::LockerPlate(Locker,Params,T,Index==OwnLocker,
                    Params&&OwnInside(Locker.PositionCm,RationalCm(Params->Explore.LockerRadiusCm)));
                // Without content the channel's length is unknown: the bar only runs.
                const float Progress=Site.Progress>=0.f?Site.Progress:Locker.bChanneling?2.f:-1.f;
                Plate(Locker.PositionCm,TEXT("柜"),*Site.Name,LDBroadcast::Orange,Locker.ClosesAtT-T,Progress,LDBroadcast::Orange);
            }
            // FL-06: a revealed camp marker gets a plate over its camp (no seconds: the segment's clock already shows them).
            for(const FLDFieldMarkerView& Marker:Match.Markers)
            {
                const FString Name=LDHUD::MarkerPlateName(Marker,Params);
                if(!Name.IsEmpty()){Plate(Marker.PositionCm,TEXT("牌"),*Name,LDHUD::MarkerColor(),0,-1.f,LDHUD::MarkerColor());}
            }
            // D3 personal commission (owner view only): a teal 委 plate over each camp still to clear, and the nearest one off
            // screen gets the edge arrow.
            if(Own.Pacing.Commission.IsOpen())
            {
                const FLDCommissionView& Commission=Own.Pacing.Commission;
                const FLinearColor Ink=LDHUD::CommissionColor();
                // The glyph square takes the camps' growth band; the teal rim and time stay the commission's.
                const int32 CommissionBand=LDHUDStyle::CampBand(StandingStage);
                const FLinearColor BandInk=LDHUDStyle::CampBandInk(CommissionBand);
                const FLDCommissionCampView* Nearest=nullptr;
                for(const FLDCommissionCampView& Camp:Commission.Camps)
                {
                    if(Camp.bDone||Camp.bVoid){continue;}
                    Plate(Camp.PositionCm,LDTerms::CommissionGlyph,Camp.bElite?LDTerms::CommissionEliteCamp:LDTerms::CommissionMidCamp,Ink,Commission.EndsAtT-T,-1.f,Ink,
                        LDHUD::EChannelShield::None,&Ink,&BandInk,LDHUDStyle::CampBandGlow(CommissionBand));
                    if(!OnScreen(Camp.PositionCm)&&(!Nearest||FVector::DistSquared2D(OwnAt,Camp.PositionCm)<FVector::DistSquared2D(OwnAt,Nearest->PositionCm))){Nearest=&Camp;}
                }
                if(Nearest){EdgeMark(Nearest->PositionCm,LDTerms::CommissionGlyph,Ink,Commission.EndsAtT-T,&BandInk,&Ink);}
            }
            // Turf Rush (App Spec §2.2): the turf's block (orange while it is the goal) with the own spray bar in the own seat
            // ink and, while it is shut, the seconds until it opens; the gate's block, gold while the player carries; every
            // emblem out as a gold diamond at its public position, ringed in its carrier's seat ink, or struck with its
            // seconds left on the ground. The one goal of the guidance (LDHUD::TurfBar) off screen gets the edge arrow.
            const FVector OwnFeetCm=OwnAt;
            const LDHUD::FTurfBarView Turf=LDHUD::TurfBar(Match,Own.ContenderId,[&](const FGuid& Id){return LDHUD::SeatOf(Public->DemoLobby,Id);},true,NowMs,&OwnFeetCm);
            if(Turf.bShown)
            {
                const bool bTurfGoal=Turf.Goal==LDHUD::ETurfGoal::Spray||Turf.Goal==LDHUD::ETurfGoal::Wait;
                if(Match.TurfRadiusCm>0.f)
                {
                    const int64 ShutMs=Match.CircleState==ELDCircleState::NotOpen?Match.OpenAtMs-NowMs
                        :Match.CircleState==ELDCircleState::Closed&&Match.ReopenAtMs>0?Match.ReopenAtMs-NowMs:0;
                    const bool bTurfOpen=Match.CircleState==ELDCircleState::Empty||Match.CircleState==ELDCircleState::Spraying;
                    Plate(Match.TurfCentreCm,TEXT("喷"),bTurfOpen&&OwnInside(Match.TurfCentreCm,Match.TurfRadiusCm)?LDTerms::SiteProtected:TEXT(""),
                        Turf.Goal==LDHUD::ETurfGoal::Spray?LDBroadcast::Orange:LDBroadcast::White,ShutMs,
                        Turf.Goal==LDHUD::ETurfGoal::Spray?Turf.OwnProgress:-1.f,Turf.bOwnFrozen?LDBroadcast::Grey:OwnZoneInk,
                        Turf.Goal==LDHUD::ETurfGoal::Spray&&Turf.bOwnChannel&&bOwnCombat?LDHUD::ChannelShield(&OwnCombatView):LDHUD::EChannelShield::None,
                        (ZoneMask&1u)!=0?&OwnZoneInk:nullptr);
                    if(bTurfGoal&&!OnScreen(Match.TurfCentreCm)){EdgeMark(Match.TurfCentreCm,TEXT("喷"),LDBroadcast::Orange,ShutMs);}
                }
                for(const FLDDeliveryGateView& Gate:Match.Gates)
                {
                    Plate(Gate.CentreCm,TEXT("交"),TEXT(""),Turf.bCarrying?LDBroadcast::Gold:LDBroadcast::White,0,Turf.bDelivering?Turf.OwnProgress:-1.f,LDBroadcast::Gold);
                    if(Turf.bCarrying&&!OnScreen(Gate.CentreCm)){EdgeMark(Gate.CentreCm,TEXT("交"),LDBroadcast::Gold,0);}
                }
                if((Turf.Goal==LDHUD::ETurfGoal::Intercept||Turf.Goal==LDHUD::ETurfGoal::Pickup)&&!OnScreen(Turf.GoalCm))
                {
                    const int64 LifeMs=Match.Emblems.IsEmpty()?0:Match.Emblems[0].ExpireAtMs-NowMs;
                    EdgeMark(Turf.GoalCm,TEXT("章"),LDBroadcast::Gold,LifeMs);
                }
                for(const FLDEmblemView& Emblem:Match.Emblems)
                {
                    if(Emblem.Carrier.IsValid()&&Emblem.Carrier==Own.ContenderId){continue;}
                    FVector2D Screen;
                    if(!Projector.Project(Emblem.PositionCm+FVector(0.,0.,Emblem.Carrier.IsValid()?300.:60.),Screen)){continue;}
                    const FVector2D Spot(Screen.X*ToLocalX,Screen.Y*ToLocalY);
                    if(Culled(float(Spot.X),float(Spot.Y))){continue;}
                    const int32 CarrierSeat=Emblem.Carrier.IsValid()?LDHUD::SeatOf(Public->DemoLobby,Emblem.Carrier):INDEX_NONE;
                    const float Radius=FMath::RoundToFloat((Emblem.Carrier.IsValid()?22.f:16.f)*TextScale);
                    // A carried emblem hangs on a gold beam from the carrier's public spot, so it reads in a crowd.
                    if(FVector2D GroundScreen;Emblem.Carrier.IsValid()&&Projector.Project(Emblem.PositionCm,GroundScreen))
                    {
                        const FVector2D Ground(GroundScreen.X*ToLocalX,GroundScreen.Y*ToLocalY);
                        FSlateDrawElement::MakeLines(E,Base+1,G.ToPaintGeometry(),{FVector2f(Ground),FVector2f(Spot+FVector2D(0.,Radius))},
                            ESlateDrawEffect::None,WorldOuterRim,true,5.f);
                        FSlateDrawElement::MakeLines(E,Base+2,G.ToPaintGeometry(),{FVector2f(Ground),FVector2f(Spot+FVector2D(0.,Radius))},
                            ESlateDrawEffect::None,LDBroadcast::Gold,true,2.5f);
                    }
                    const auto Rhomb=[&](float Rim,int32 Layer,const FLinearColor& Color)
                    {
                        LDUIPaint::Polygon(E,Base+Layer,G,{Spot+FVector2D(0.,-Rim),Spot+FVector2D(Rim,0.),Spot+FVector2D(0.,Rim),Spot+FVector2D(-Rim,0.)},LDUIPaint::FFill::Solid(Color));
                    };
                    Rhomb(Radius+2.f,1,WorldOuterRim);
                    Rhomb(Radius,2,CarrierSeat!=INDEX_NONE?LDBroadcast::SeatInk(uint8(CarrierSeat)):LDBroadcast::Ink);
                    Rhomb(Radius-4.f,3,LDBroadcast::Gold);
                    if(!Emblem.Carrier.IsValid())
                    {
                        FSlateDrawElement::MakeLines(E,Base+4,G.ToPaintGeometry(),{FVector2f(Spot+FVector2D(-Radius*.6,Radius*.6)),FVector2f(Spot+FVector2D(Radius*.6,-Radius*.6))},
                            ESlateDrawEffect::None,LDBroadcast::LiveRed,true,3.f);
                    }
                    {
                        const FString Seconds=FString::Printf(TEXT("%lld"),FMath::Max<int64>(0,(Emblem.ExpireAtMs-NowMs+999)/1000));
                        const FVector2f Ext=LDRingPaint::MeasureKept(Seconds,FigureFont);
                        FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(Ext,FSlateLayoutTransform(FVector2f(float(Spot.X)+Radius+6.f,float(Spot.Y)-Ext.Y*.5f))),Seconds,FigureFont,
                            ESlateDrawEffect::None,LDBroadcast::Gold);
                    }
                }
            }
        }
    }
    return Base+5;
}
