#include "UI/LDResultReport.h"
#include "Blueprint/WidgetTree.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDDamageRecap.h"
#include "Components/CanvasPanel.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Engine/Texture2D.h"
#include "Framework/LDMatchTimeline.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBuildRingPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDUIBackgrounds.h"
#include "UI/LDUIIcons.h"
#include "UI/LDUIPaint.h"

namespace
{
constexpr float DesignW=1920.f,DesignH=1080.f;
// The hosts in the order the comparison lists them, and their short keys.
const TCHAR* const HostKeys[5]={TEXT("Q"),TEXT("W"),TEXT("E"),TEXT("D"),TEXT("体")};
FString Whole(double Value){return Value>=10000.?FString::Printf(TEXT("%.1fk"),Value/1000.):FString::Printf(TEXT("%.0f"),Value);}
// The winning gate by its side of the map (north-up: world -Y is north, +X east), from the centre of all gates.
FString GateName(const TArray<FLDDeliveryGateView>& Gates,int32 Index)
{
    if(!Gates.IsValidIndex(Index)||Gates.Num()<2){return TEXT("投递口");}
    FVector2D Centre=FVector2D::ZeroVector;
    for(const FLDDeliveryGateView& Gate:Gates){Centre+=FVector2D(Gate.CentreCm);}
    Centre/=double(Gates.Num());
    const FVector2D Offset=FVector2D(Gates[Index].CentreCm)-Centre;
    if(Offset.IsNearlyZero()){return TEXT("投递口");}
    const TCHAR* Side=FMath::Abs(Offset.Y)>=FMath::Abs(Offset.X)?(Offset.Y<0.?TEXT("北"):TEXT("南")):(Offset.X>0.?TEXT("东"):TEXT("西"));
    return FString(Side)+TEXT("投递口");
}
const FLDResultRow* RowOf(const FLDResultView& Result,const FGuid& Id)
{
    return Id.IsValid()?Result.Rows.FindByPredicate([&Id](const FLDResultRow& Row){return Row.ContenderId==Id;}):nullptr;
}
}

void ULDResultReport::MomentLines(const FLDResultView& Result,const TArray<FLDDeliveryGateView>& Gates,FString& OutTitle,FString& OutName,FString& OutReason)
{
    const FLDResultRow* Champion=RowOf(Result,Result.Winner);
    OutName=Champion?Champion->Name:FString();
    OutReason.Reset();
    if(!Champion){OutTitle=TEXT("无人获胜");return;}
    OutTitle=TEXT("淫人王");
    const int32 Score=Champion->TurfScore;
    switch(Result.Decider)
    {
    case ELDResultDecider::Delivery: OutReason=FString::Printf(TEXT("在%s交付第 %d 枚徽章"),*GateName(Gates,Result.DecidingGate),Result.DecidingEmblem);break;
    case ELDResultDecider::Score: OutReason=FString::Printf(TEXT("时间到 · 交了 %d 枚徽章，没人比他多"),Score);break;
    case ELDResultDecider::EarlierScore: OutReason=FString::Printf(TEXT("时间到 · 同是 %d 枚，他先交到"),Score);break;
    case ELDResultDecider::TurfsHeld: OutReason=TEXT("时间到 · 徽章打平，他手里地盘最多");break;
    case ELDResultDecider::GuardTime: OutReason=TEXT("时间到 · 徽章地盘都打平，他守得最久");break;
    default: OutReason=Result.Reason==ELDMatchEndReason::ScoreTimeout?FString(TEXT("时间到 · 按徽章判他赢")):FString(TEXT("交够了徽章"));break;
    }
}

FString ULDResultReport::VerdictOf(const FLDResultView& Result,const FString& WinnerName,bool& bOutCrowned)
{
    bOutCrowned=Result.Winner.IsValid()&&!WinnerName.IsEmpty();
    if(!bOutCrowned){return Result.Reason==ELDMatchEndReason::HostEnded?FString(TEXT("房主喊停 · 无人获胜")):FString(TEXT("徽章打平 · 无人获胜"));}
    switch(Result.Decider)
    {
    case ELDResultDecider::Score: return WinnerName+TEXT(" 时间到徽章最多 · ");
    case ELDResultDecider::EarlierScore: return WinnerName+TEXT(" 同分先交到 · ");
    case ELDResultDecider::TurfsHeld: return WinnerName+TEXT(" 同分地盘最多 · ");
    case ELDResultDecider::GuardTime: return WinnerName+TEXT(" 同分守得最久 · ");
    default: return WinnerName+(Result.Reason==ELDMatchEndReason::ScoreTimeout?TEXT(" 时间到徽章领先 · "):TEXT(" 交够了徽章 · "));
    }
}

void ULDResultReport::SetMoment(float Age,const TArray<FLDDeliveryGateView>& Gates)
{
    const bool bWas=MomentAge>=0.f;
    MomentAge=Age;
    if(Age>=0.f){MomentLines(ShownView,Gates,MomentTitle,MomentName,MomentReason);}
    if(bWas||Age>=0.f){Invalidate(EInvalidateWidgetReason::Paint);}
}

TSharedRef<SWidget> ULDResultReport::RebuildWidget()
{
    if(!WidgetTree->RootWidget){WidgetTree->RootWidget=WidgetTree->ConstructWidget<UCanvasPanel>();}
    SetVisibility(ESlateVisibility::Visible);
    return Super::RebuildWidget();
}

const FSlateBrush* ULDResultReport::Brush(const FString& Key,const FString& Asset)
{
    if(Key.IsEmpty()){return nullptr;}
    if(const TSharedPtr<FSlateBrush>* Known=Brushes.Find(Key)){return Known->Get();}
    UTexture2D* Texture=Asset.IsEmpty()?LDUIIcons::Find(Key):LoadObject<UTexture2D>(nullptr,*Asset);
    if(!Texture){Brushes.Add(Key,nullptr);return nullptr;}
    Textures.Add(Key,Texture);
    TSharedPtr<FSlateBrush> Made=MakeShared<FSlateBrush>();
    Made->SetResourceObject(Texture);Made->ImageSize=FVector2D(Texture->GetSizeX(),Texture->GetSizeY());Made->DrawAs=ESlateBrushDrawType::Image;
    Brushes.Add(Key,Made);
    return Made.Get();
}

const ULDResultReport::FSeat* ULDResultReport::SeatOf(const FGuid& Id) const
{
    return Seats.FindByPredicate([&Id](const FSeat& Seat){return Seat.Id==Id;});
}

int32 ULDResultReport::RankOf(TFunctionRef<double(const FSeat&)> Value,int32 Index) const
{
    int32 Rank=1;
    for(const FSeat& Other:Seats){if(Value(Other)>Value(Seats[Index])){++Rank;}}
    return Rank;
}

void ULDResultReport::Present(const FLDResultView& Result,const FGuid& SelfId,const FLDDamageSummaryView& Summary,const FLDDemoContentDefinitions* Content,const FLDDemoContentSnapshot* Snapshot)
{
    const uint64 SummaryKey=HashCombine(GetTypeHash(Summary.ResultId),GetTypeHash(Summary.Lines.Num()));
    if(Result.ResultId==ShownResult&&Result.ResultSerial==ShownSerial&&SelfId==ShownSelf&&SummaryKey==ShownSummary&&Content==ShownContent){return;}
    const bool bNewResult=Result.ResultId!=ShownResult||Result.ResultSerial!=ShownSerial;
    ShownResult=Result.ResultId;ShownSerial=Result.ResultSerial;ShownSelf=SelfId;ShownSummary=SummaryKey;ShownContent=Content;
    if(bNewResult){ShownView=Result;}
    Seats.Reset();Self=INDEX_NONE;WinnerSeat=INDEX_NONE;Sources.Reset();Phases.Reset();StatNames.Reset();
    const TArray<const FLDDemoStatDefinition*> Stats=Content?Content->StatsInDesignOrder():TArray<const FLDDemoStatDefinition*>();
    for(const FLDDemoStatDefinition* Stat:Stats){StatNames.Add(LDHUD::ContentName(Content,Stat->Id));}
    for(int32 Tier=1;Tier<=LDMilestones::TopTier;++Tier)
    {
        TierPoints[Tier-1]=Content?int32(LDMilestones::Threshold(Content->Parameters.Milestone,Tier)):0;
    }
    Catalog=Content;
    int32 SeatNow=INDEX_NONE;
    const auto Icon=[this,Content,&SeatNow](FName Id,EItem Kind,uint8 Level)
    {
        FItem Item;Item.Id=Id;Item.Kind=Id.IsNone()?EItem::None:Kind;Item.Level=FMath::Max<uint8>(1,Level);Item.Seat=SeatNow;
        Item.IconId=Id.IsNone()?FString():LDHUD::ContentIconId(Content,Id.ToString());
        Brush(Item.IconId,FString());
        return Item;
    };
    // Rows follow the locked start roster: a row's index is its seat.
    for(int32 Index=0;Index<Result.Rows.Num();++Index)
    {
        const FLDResultRow& Row=Result.Rows[Index];
        FSeat& Seat=Seats.AddDefaulted_GetRef();
        Seat.Id=Row.ContenderId;Seat.Seat=Index;Seat.Name=Row.Name;Seat.bLeft=Row.bLeft;
        Seat.bWinner=Result.Winner.IsValid()&&Row.ContenderId==Result.Winner;Seat.bSelf=SelfId.IsValid()&&Row.ContenderId==SelfId;
        Seat.GuardSeconds=double(Row.BankedGuardMs)/1000.;
        Seat.Kills=int64(Row.Kills);Seat.Deaths=int64(Row.Deaths);Seat.Assists=int64(Row.Assists);Seat.Level=Row.FinalLevel;
        Seat.bCombat=Row.Combat.bAvailable;
        Seat.Damage=double(Row.Combat.HitToPlayersP2+Row.Combat.ReactionToPlayersP2)/100.;
        Seat.Taken=double(Row.Combat.DamageTakenP2)/100.;
        Seat.bBuild=Row.Build.bAvailable;
        SeatNow=Index;
        // The frozen final attributes; the bonus terms are the final minus the character's base and level growth.
        if(Row.Combat.bAvailable&&!Row.Combat.Attributes.IsEmpty())
        {
            const auto P2=[&Row](ELDProjectedAttribute Attribute)
            {
                const FLDResultAttribute* Found=Row.Combat.Attributes.FindByPredicate([Attribute](const FLDResultAttribute& Each){return Each.Attribute==uint8(Attribute);});
                return Found&&Found->Value.Denominator>0?Found->Value.Numerator*100/Found->Value.Denominator:int64(0);
            };
            Seat.Stats.Level=FMath::Max<uint8>(1,Row.FinalLevel);
            Seat.Stats.ADP2=P2(ELDProjectedAttribute::AD);Seat.Stats.APP2=P2(ELDProjectedAttribute::AP);Seat.Stats.MaxHPP2=P2(ELDProjectedAttribute::MaxHP);
            Seat.Stats.ResistP2=P2(ELDProjectedAttribute::Resist);
            if(Snapshot)
            {
                const FLDAttributeProjectionResult Bare=LDAttributeProjection::Project(FLDAttributeBuildValues(Seat.Stats.Level,{}),*Snapshot);
                if(Bare.IsSuccess())
                {
                    Seat.Stats.BonusMaxHPP2=FMath::Max<int64>(0,Seat.Stats.MaxHPP2-Bare.Value->Final.MaxHPP2);
                }
            }
            Seat.bStats=true;
        }
        for(const FLDResultBuildActive& Active:Row.Build.Actives){if(Active.Slot<3){Seat.HostActive[Active.Slot]=Icon(Active.DefinitionId,EItem::Active,Row.FinalLevel);}}
        for(const FLDResultBuildCard& Card:Row.Build.Cards)
        {
            int32 Host=4;
            if(Card.Target==ELDResultBuildTarget::Dash){Host=3;}
            else if(Card.Target==ELDResultBuildTarget::Active)
            {
                const FLDResultBuildActive* On=Row.Build.Actives.FindByPredicate([&Card](const FLDResultBuildActive& A){return A.DefinitionId==Card.TargetId;});
                Host=On&&On->Slot<3?On->Slot:4;
            }
            Seat.HostCards[Host].Add(Icon(Card.DefinitionId,EItem::Card,Row.FinalLevel));
        }
        Seat.TurfScore=Row.TurfScore;
        Seat.Points=Row.Build.StatPoints;
        if(Seat.bWinner){WinnerSeat=Index;}
        if(Seat.bSelf)
        {
            Self=Index;
            for(int32 Beat=0;Beat<Row.Growth.Num();++Beat)
            {
                const FLDResultGrowthPhase& Growth=Row.Growth[Beat];
                FPhase& Phase=Phases.AddDefaulted_GetRef();
                // Opening and R1–R3 include the following field; the last entry is the final field.
                Phase.Label=Beat==0?FString(TEXT("开局")):Beat>FLDTimelineParameters::TimedSegments?FString(TEXT("终局")):FString::Printf(TEXT("R%d"),Beat);
                for(const FLDResultBuildActive& Skill:Growth.Skills){Phase.Icons.Add(Icon(Skill.DefinitionId,EItem::Active,Row.FinalLevel));}
                for(FName Card:Growth.AcquiredCards){Phase.Icons.Add(Icon(Card,EItem::Card,Row.FinalLevel));}
            }
        }
        Brush(FString::Printf(TEXT("seat_%d"),Index),LDUIBackgrounds::SeatAsset(Index));
    }
    const FSeat* Winner=WinnerSeat!=INDEX_NONE?&Seats[WinnerSeat]:nullptr;
    Verdict=VerdictOf(Result,Winner?Winner->Name:FString(),bCrowned);
    const int64 Seconds=FMath::Max<int64>(0,Result.DurationMs)/1000;
    Duration=FString::Printf(TEXT("本局 %lld:%02lld · 击杀不决定胜负"),Seconds/60,Seconds%60);
    // Where the own damage came from: the own summary of exactly this result (its top three sources).
    const LDHUD::FDamageListView Damage=LDHUD::DamageSummary(Summary,Result,Content);
    bSources=Damage.bAvailable;
    for(int32 Index=0;Index<Damage.Shares.Num()&&Sources.Num()<3;++Index)
    {
        const LDHUD::FDamageShareRow& Share=Damage.Shares[Index];
        Sources.Add({Share.IconId,Share.Glyph,Share.Name,Share.ValueText});
        Brush(Share.IconId,FString());
    }
    // The comparison starts on the winner (on the own win: the next best holder of the flag).
    if(bNewResult||!SeatOf(CompareWith)||(Self!=INDEX_NONE&&CompareWith==Seats[Self].Id))
    {
        int32 Pick=WinnerSeat!=INDEX_NONE&&WinnerSeat!=Self?WinnerSeat:INDEX_NONE;
        for(int32 Index=0;Pick==INDEX_NONE&&Index<Seats.Num();++Index)
        {
            if(Index==Self){continue;}
            int32 Best=INDEX_NONE;
            for(int32 Other=0;Other<Seats.Num();++Other){if(Other!=Self&&(Best==INDEX_NONE||Seats[Other].GuardSeconds>Seats[Best].GuardSeconds)){Best=Other;}}
            Pick=Best;
        }
        CompareWith=Pick!=INDEX_NONE?Seats[Pick].Id:FGuid();
    }
    Invalidate(EInvalidateWidgetReason::Paint);
}

void ULDResultReport::Compare(const FGuid& Contender)
{
    if(!SeatOf(Contender)||(Self!=INDEX_NONE&&Seats[Self].Id==Contender)){return;}
    CompareWith=Contender;
    Invalidate(EInvalidateWidgetReason::Paint);
}

FReply ULDResultReport::NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event)
{
    const FVector2D At=(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition())-Origin)/FMath::Max(Scale,.01f);
    for(const TPair<FBox2D,FGuid>& Pick:PickRects){if(Pick.Key.IsInside(At)){Compare(Pick.Value);return FReply::Handled();}}
    return Super::NativeOnMouseButtonDown(Geometry,Event);
}

FReply ULDResultReport::NativeOnMouseMove(const FGeometry& Geometry,const FPointerEvent& Event)
{
    const FVector2D At=(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition())-Origin)/FMath::Max(Scale,.01f);
    if(!At.Equals(Pointer,.5)){Pointer=At;Invalidate(EInvalidateWidgetReason::Paint);}
    return Super::NativeOnMouseMove(Geometry,Event);
}
void ULDResultReport::NativeOnMouseLeave(const FPointerEvent& Event)
{
    Pointer=FVector2D(-1.,-1.);Invalidate(EInvalidateWidgetReason::Paint);
    Super::NativeOnMouseLeave(Event);
}

int32 ULDResultReport::NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const
{
    Layer=Super::NativePaint(Args,Geometry,Culling,Elements,Layer,Style,bEnabled);
    if(Seats.IsEmpty()){return Layer;}
    const FVector2D Size(Geometry.GetLocalSize());
    Scale=FMath::Min(float(Size.X)/DesignW,float(Size.Y)/DesignH);
    Origin=(Size-FVector2D(DesignW,DesignH)*Scale)*.5;
    const float S=Scale;
    const float Alpha=Reveal<0.f?1.f:FMath::Clamp(Reveal/.25f,0.f,1.f);
    const LDUIPaint::FContext P(Elements,Layer,Geometry,Alpha);
    // Design space to local.
    const auto At=[this](float X,float Y){return Origin+FVector2D(X,Y)*Scale;};
    const auto Box=[&At](float X0,float Y0,float X1,float Y1){return FBox2D(At(X0,Y0),At(X1,Y1));};
    const auto Label=[S](float Px,bool bHeavy=true){return LDBroadcastPaint::LabelFont(Px,bHeavy,S);};
    const auto Figure=[S](float Px){return LDBroadcastPaint::FigureFont(Px,S);};
    const auto Text=[&P](int32 L,const FString& Value,const FSlateFontInfo& Font,FVector2D Where,const FLinearColor& Ink,FVector2D Align=FVector2D(0.,.5))
    {return LDBroadcastPaint::Text(P,L,Value,Font,Where,Ink,Align);};
    const auto Picture=[&P,this](int32 L,const FString& Key,const FBox2D& Where,float Opacity=1.f)
    {
        const TSharedPtr<FSlateBrush>* Found=Brushes.Find(Key);
        if(!Found||!Found->IsValid()){LDBroadcastPaint::Block(P,L,Where,LDBroadcast::Raised);return;}
        FSlateDrawElement::MakeBox(P.Elements,L,P.Geometry.ToPaintGeometry(FVector2f(Where.GetSize()),FSlateLayoutTransform(FVector2f(Where.Min))),Found->Get(),
            ESlateDrawEffect::None,FLinearColor::White.CopyWithNewOpacity(P.Opacity*Opacity));
    };
    ItemRects.Reset();
    const auto Tile=[&](int32 L,const FItem& Item,float X,float Y,float Side)
    {
        const FBox2D Where=Box(X,Y,X+Side,Y+Side);
        const FBox2D Design(FVector2D(X,Y),FVector2D(X+Side,Y+Side));
        const bool bHot=Design.IsInside(Pointer);
        LDBroadcastPaint::Block(P,L,Where,LDBroadcast::Panel);
        Picture(L+1,Item.IconId,Where);
        LDBroadcastPaint::Frame(P,L+2,Where,bHot?LDBroadcast::White:LDBroadcast::White.CopyWithNewOpacity(.28f),(bHot?3.f:2.f)*S);
        if(Item.Kind!=EItem::None){ItemRects.Add(TPair<FBox2D,FItem>(Design,Item));}
    };
    const auto Plate=[&](int32 L,float X,float Y,float H,int32 Seat){LDBroadcastPaint::SeatPlate(P,L,Box(X,Y,X+H*1.15f,Y+H),Seat);};
    const FSeat* Own=Self!=INDEX_NONE?&Seats[Self]:nullptr;

    // ---- the winner moment: only its banner over the world, before the page ---------------------------------------------
    if(MomentAge>=0.f)
    {
        // The band slides in over 0.3 s; the name lands a beat later.
        const float In=FMath::InterpEaseOut(0.f,1.f,FMath::Clamp(MomentAge/.3f,0.f,1.f),2.f);
        const float NameIn=FMath::InterpEaseOut(0.f,1.f,FMath::Clamp((MomentAge-.15f)/.3f,0.f,1.f),2.f);
        const LDUIPaint::FContext Band=P.WithOpacity(In);
        const float Y0=700.f,Y1=Y0+(MomentName.IsEmpty()?150.f:250.f);
        LDBroadcastPaint::Block(Band,Layer+1,Box(0.f,Y0,DesignW,Y1),LDBroadcast::Ink.CopyWithNewOpacity(.86f));
        LDBroadcastPaint::Block(Band,Layer+2,Box(0.f,Y0,DesignW,Y0+6.f),MomentName.IsEmpty()?LDBroadcast::White:LDBroadcast::Gold);
        if(MomentName.IsEmpty())
        {
            Text(Layer+3,MomentTitle,Label(84.f),At(DesignW*.5f,Y0+78.f),LDBroadcast::White.CopyWithNewOpacity(In),FVector2D(.5,.5));
            return Layer+4;
        }
        const FSeat* Champion=WinnerSeat!=INDEX_NONE?&Seats[WinnerSeat]:nullptr;
        const FSlateFontInfo TitleFont=Label(56.f),NameFont=Label(104.f);
        const float TitleW=float(LDBroadcastPaint::Measure(MomentTitle,TitleFont).X)/FMath::Max(S,.01f);
        const float NameW=float(LDBroadcastPaint::Measure(MomentName,NameFont).X)/FMath::Max(S,.01f);
        const float Gap=28.f,PlateH=96.f,PlateW=Champion?PlateH*1.15f+Gap:0.f;
        float X=DesignW*.5f-(PlateW+TitleW+Gap+NameW)*.5f;
        const LDUIPaint::FContext Lifted=P.WithOpacity(NameIn);
        if(Champion){LDBroadcastPaint::SeatPlate(Lifted,Layer+3,Box(X,Y0+30.f,X+PlateH*1.15f,Y0+30.f+PlateH),Champion->Seat);X+=PlateW;}
        Text(Layer+3,MomentTitle,TitleFont,At(X,Y0+82.f),LDBroadcast::Gold.CopyWithNewOpacity(NameIn));
        X+=TitleW+Gap;
        Text(Layer+3,MomentName,NameFont,At(X,Y0+76.f),(Champion?LDBroadcast::SeatInk(uint8(Champion->Seat)):LDBroadcast::White).CopyWithNewOpacity(NameIn));
        if(!MomentReason.IsEmpty())
        {Text(Layer+3,MomentReason,Label(36.f,false),At(DesignW*.5f,Y0+190.f),LDBroadcast::White.CopyWithNewOpacity(NameIn),FVector2D(.5,.5));}
        return Layer+4;
    }

    // ---- header: FINAL, the champion's plate, the verdict (the gold 淫人王), the match's length --------------------------
    LDBroadcastPaint::FillSlab(P,Layer+1,Box(72.f,40.f,170.f,84.f),LDBroadcast::LiveRed);
    Text(Layer+2,TEXT("FINAL"),Figure(30.f),At(121.f,62.f),LDBroadcast::White,FVector2D(.5,.5));
    float HeadX=192.f;
    if(WinnerSeat!=INDEX_NONE){Plate(Layer+1,HeadX,42.f,40.f,WinnerSeat);HeadX+=60.f;}
    {
        const FSlateFontInfo HeadFont=Label(34.f);
        Text(Layer+2,Verdict,HeadFont,At(HeadX,62.f),LDBroadcast::White);
        if(bCrowned)
        {
            const float VerdictW=float(LDBroadcastPaint::Measure(Verdict,HeadFont).X)/FMath::Max(S,.01f);
            Text(Layer+2,TEXT("淫人王"),HeadFont,At(HeadX+VerdictW,62.f),LDBroadcast::Gold);
        }
    }
    Text(Layer+2,Duration,Label(22.f,false),At(1848.f,62.f),LDBroadcast::Grey,FVector2D(1.,.5));

    // ---- left: the own seat (the page's first read) ---------------------------------------------------------------------
    if(Own)
    {
        const FBox2D Card=Box(72.f,120.f,542.f,940.f);
        LDBroadcastPaint::Block(P,Layer+1,Card,LDBroadcast::Raised);
        Picture(Layer+2,FString::Printf(TEXT("seat_%d"),Own->Seat),Box(72.f,120.f,542.f,640.f));
        // The portrait fades into the card under it.
        for(int32 Step=0;Step<12;++Step)
        {
            const float Y0=460.f+Step*15.f;
            LDBroadcastPaint::Block(P,Layer+3,Box(72.f,Y0,542.f,Y0+15.f),LDBroadcast::Raised.CopyWithNewOpacity(float(Step+1)/12.f));
        }
        // The standing is the match's own order: delivered emblems decide, the guard time only separates equal scores; the
        // authoritative winner is always first (a timeout tie goes to whoever reached the score first).
        const bool bChampion=Own->bWinner;
        int32 Place=1;
        for(const FSeat& Other:Seats)
        {
            if(bChampion||&Other==Own){continue;}
            if(Other.bWinner||Other.TurfScore>Own->TurfScore||(Other.TurfScore==Own->TurfScore&&Other.GuardSeconds>Own->GuardSeconds)){++Place;}
        }
        const FString Standing=bChampion?FString(TEXT("冠军")):FString::Printf(TEXT("第 %d 名"),Place);
        Text(Layer+4,Standing,Label(bChampion?88.f:72.f),At(96.f,560.f),bChampion?LDBroadcast::Gold:LDBroadcast::White);
        // The own name (「名字 · 你」) in the seat ink, shrunk to fit the card.
        {
            const FString OwnLine=Own->Name+TEXT(" · 你");
            const FSlateFontInfo Big=Label(36.f);
            const float Room=430.f*S,NameW=float(LDBroadcastPaint::Measure(OwnLine,Big).X);
            Text(Layer+4,OwnLine,NameW>Room?Label(36.f*Room/NameW):Big,At(98.f,626.f),LDBroadcast::SeatInk(uint8(Own->Seat)));
        }
        // The three figures and their ranks among every seat.
        const struct{const TCHAR* Name;FString Value;int32 Rank;} Figures[3]={
            {TEXT("交付徽章"),FString::FromInt(Own->TurfScore),Own->TurfScore>0?Place:0},
            {TEXT("对选手伤害"),Own->bCombat?Whole(Own->Damage):FString(TEXT("—")),Own->Damage>0.?RankOf([](const FSeat& Seat){return Seat.Damage;},Self):0},
            {TEXT("击杀阵亡助攻"),FString::Printf(TEXT("%lld/%lld/%lld"),Own->Kills,Own->Deaths,Own->Assists),
                Own->Kills+Own->Assists>0?RankOf([](const FSeat& Seat){return double(Seat.Kills+Seat.Assists);},Self):0}};
        for(int32 Index=0;Index<3;++Index)
        {
            const float X0=96.f+Index*146.f;
            LDBroadcastPaint::Block(P,Layer+4,Box(X0,664.f,X0+136.f,780.f),LDBroadcast::Ink);
            LDBroadcastPaint::Block(P,Layer+5,Box(X0,664.f,X0+136.f,667.f),LDBroadcast::White);
            if(Figures[Index].Rank>0){Text(Layer+5,FString::Printf(TEXT("#%d"),Figures[Index].Rank),Figure(24.f),At(X0+126.f,690.f),LDBroadcast::Orange,FVector2D(1.,.5));}
            Text(Layer+5,Figures[Index].Value,Figure(Index==2?38.f:46.f),At(X0+12.f,724.f),LDBroadcast::White);
            Text(Layer+5,Figures[Index].Name,Label(17.f,false),At(X0+12.f,762.f),LDBroadcast::Grey);
        }
        Text(Layer+4,TEXT("伤害来源（含打野怪）"),Label(20.f),At(96.f,812.f),LDBroadcast::Grey);
        if(!bSources){Text(Layer+4,TEXT("伤害统计不可用"),Label(20.f,false),At(96.f,850.f),LDBroadcast::Mute);}
        else if(Sources.IsEmpty()){Text(Layer+4,TEXT("本局没有造成伤害"),Label(20.f,false),At(96.f,850.f),LDBroadcast::Mute);}
        for(int32 Index=0;Index<Sources.Num();++Index)
        {
            const float Y=834.f+Index*34.f;
            if(Brushes.Contains(Sources[Index].IconId)){FItem Source;Source.IconId=Sources[Index].IconId;Tile(Layer+4,Source,96.f,Y,30.f);}
            else{LDBroadcastPaint::Block(P,Layer+4,Box(96.f,Y,126.f,Y+30.f),LDBroadcast::Panel);Text(Layer+5,Sources[Index].Glyph,Label(18.f),At(111.f,Y+15.f),LDBroadcast::White,FVector2D(.5,.5));}
            Text(Layer+5,Sources[Index].Name,Label(20.f,false),At(138.f,Y+15.f),LDBroadcast::White);
            Text(Layer+5,Sources[Index].Value,Figure(24.f),At(518.f,Y+15.f),LDBroadcast::White,FVector2D(1.,.5));
        }
    }

    // ---- middle: four rankings, every seat (lighter than the own card) ---------------------------------------------------
    {
        const struct{const TCHAR* Name;TFunction<double(const FSeat&)> Value;bool bTenths;} Charts[4]={
            {TEXT("交付徽章"),[](const FSeat& Seat){return double(Seat.TurfScore);},false},
            {TEXT("对选手伤害"),[](const FSeat& Seat){return Seat.Damage;},false},
            {TEXT("承伤"),[](const FSeat& Seat){return Seat.Taken;},false},
            {TEXT("击杀 + 助攻"),[](const FSeat& Seat){return double(Seat.Kills+Seat.Assists);},false}};
        for(int32 Chart=0;Chart<4;++Chart)
        {
            const float X0=570.f+(Chart%2)*326.f,Y0=120.f+(Chart/2)*410.f;
            LDBroadcastPaint::Block(P,Layer+1,Box(X0,Y0,X0+314.f,Y0+398.f),LDBroadcast::Panel.CopyWithNewOpacity(.9f));
            Text(Layer+2,Charts[Chart].Name,Label(22.f),At(X0+16.f,Y0+30.f),LDBroadcast::Grey);
            if(Self!=INDEX_NONE&&Charts[Chart].Value(Seats[Self])>0.){Text(Layer+2,FString::Printf(TEXT("#%d"),RankOf(Charts[Chart].Value,Self)),Figure(28.f),At(X0+298.f,Y0+30.f),LDBroadcast::Orange,FVector2D(1.,.5));}
            TArray<int32> Order;for(int32 Index=0;Index<Seats.Num();++Index){Order.Add(Index);}
            Order.StableSort([&](int32 A,int32 B){return Charts[Chart].Value(Seats[A])>Charts[Chart].Value(Seats[B]);});
            double Top=0.;for(const FSeat& Seat:Seats){Top=FMath::Max(Top,Charts[Chart].Value(Seat));}
            for(int32 Row=0;Row<Order.Num()&&Row<8;++Row)
            {
                const FSeat& Seat=Seats[Order[Row]];
                const float Y=Y0+58.f+Row*41.f;
                Plate(Layer+2,X0+16.f,Y,28.f,Seat.Seat);
                const double Value=Charts[Chart].Value(Seat);
                const FBox2D Track=Box(X0+56.f,Y+7.f,X0+226.f,Y+21.f);
                LDBroadcastPaint::Block(P,Layer+2,Track,LDBroadcast::Ink);
                const FLinearColor Ink=Seat.bSelf?LDBroadcast::Orange:Seat.bWinner?LDBroadcast::Gold:LDBroadcast::Mute;
                if(Top>0.&&Value>0.){LDBroadcastPaint::Block(P,Layer+3,FBox2D(Track.Min,FVector2D(LDBroadcastPaint::BarX(Track,float(Value/Top)),Track.Max.Y)),Ink);}
                Text(Layer+3,Charts[Chart].bTenths?FString::Printf(TEXT("%.1f"),Value):Whole(Value),Figure(24.f),At(X0+298.f,Y+14.f),
                    Seat.bSelf?LDBroadcast::Orange:Value>0.?LDBroadcast::White:LDBroadcast::Mute,FVector2D(1.,.5));
            }
        }
    }

    // ---- right: the own build beside another seat's ----------------------------------------------------------------------
    PickRects.Reset();
    const FSeat* Other=SeatOf(CompareWith);
    {
        LDBroadcastPaint::Block(P,Layer+1,Box(1238.f,120.f,1848.f,940.f),LDBroadcast::Panel.CopyWithNewOpacity(.9f));
        Text(Layer+2,TEXT("构筑对比"),Label(24.f),At(1256.f,152.f),LDBroadcast::White);
        // The other seats' plates: the compared one lit, a click picks another.
        float PickX=1840.f;
        for(int32 Index=Seats.Num()-1;Index>=0;--Index)
        {
            if(Index==Self){continue;}
            PickX-=40.f;
            const bool bOn=Other&&Seats[Index].Id==Other->Id;
            const FBox2D Where(FVector2D(PickX,136.f),FVector2D(PickX+34.f,166.f));
            LDBroadcastPaint::SeatPlate(bOn?P:P.WithOpacity(.38f),Layer+2,Box(PickX,136.f,PickX+34.f,166.f),Seats[Index].Seat);
            if(bOn){LDBroadcastPaint::Frame(P,Layer+3,Box(PickX-3.f,133.f,PickX+37.f,169.f),LDBroadcast::White,2.f*S);}
            PickRects.Add({Where,Seats[Index].Id});
        }
        const float ColA=1316.f,ColB=1590.f;
        const auto Head=[&](float X,const FSeat* Seat,bool bSelfColumn)
        {
            if(!Seat){return;}
            Plate(Layer+2,X,190.f,26.f,Seat->Seat);
            Text(Layer+2,bSelfColumn?FString(TEXT("你")):Seat->Name,Label(20.f),At(X+38.f,203.f),LDBroadcast::White);
            if(Seat->bWinner&&!bSelfColumn)
            {
                LDBroadcastPaint::FillSlab(P,Layer+2,Box(X+188.f,192.f,X+250.f,216.f),LDBroadcast::Gold);
                Text(Layer+3,TEXT("冠军"),Label(16.f),At(X+219.f,204.f),LDBroadcast::Ink,FVector2D(.5,.5));
            }
            LDBroadcastPaint::Block(P,Layer+2,Box(X,224.f,X+250.f,226.f),LDBroadcast::White.CopyWithNewOpacity(.2f));
        };
        Head(ColA,Own,true);Head(ColB,Other,false);
        const auto HostRow=[&](float X,const FSeat* Seat,int32 Host,float Y)
        {
            if(!Seat){return;}
            if(!Seat->bBuild){if(Host==0){Text(Layer+2,TEXT("构筑不可用"),Label(18.f,false),At(X,Y+24.f),LDBroadcast::Mute);}return;}
            float TX=X;
            if(Host<3&&!Seat->HostActive[Host].IconId.IsEmpty()){Tile(Layer+2,Seat->HostActive[Host],TX,Y,50.f);TX+=56.f;}
            for(int32 Card=0;Card<Seat->HostCards[Host].Num()&&TX<X+250.f;++Card){Tile(Layer+2,Seat->HostCards[Host][Card],TX,Y+(Host<3?6.f:0.f),Host<3?38.f:50.f);TX+=Host<3?42.f:56.f;}
        };
        for(int32 Host=0;Host<5;++Host)
        {
            const float Y=242.f+Host*62.f;
            Text(Layer+2,HostKeys[Host],Host<4?Figure(28.f):Label(24.f),At(1262.f,Y+25.f),LDBroadcast::Grey);
            HostRow(ColA,Own,Host,Y);HostRow(ColB,Other,Host,Y);
        }
        const float ModY=242.f+5*62.f;
        Text(Layer+2,TEXT("徽"),Label(24.f),At(1262.f,ModY+25.f),LDBroadcast::Grey);
        for(const TPair<float,const FSeat*>& Column:{TPair<float,const FSeat*>(ColA,Own),TPair<float,const FSeat*>(ColB,Other)})
        {
            if(!Column.Value){continue;}
            Text(Layer+2,FString::Printf(TEXT("交付 %d"),Column.Value->TurfScore),Label(18.f,false),At(Column.Key,ModY+25.f),
                Column.Value->TurfScore>0?LDBroadcast::White:LDBroadcast::Mute);
        }
        // The allocated stat points: the own (orange) over the other's (gold or white), against the three milestone lines.
        for(int32 Stat=0;Stat<StatNames.Num();++Stat)
        {
            const float Y=640.f+Stat*40.f;
            Text(Layer+2,StatNames[Stat],Label(20.f,false),At(1262.f,Y+12.f),LDBroadcast::White);
            const FBox2D Track=Box(1350.f,Y+2.f,1730.f,Y+22.f);
            LDBroadcastPaint::Block(P,Layer+2,Track,LDBroadcast::Ink);
            const float TopPoints=float(FMath::Max(1,TierPoints[LDMilestones::TopTier-1]));
            for(const int32 Need:TierPoints)
            {
                if(Need<=0){continue;}
                const float Mark=LDBroadcastPaint::BarX(Track,float(Need)/TopPoints);
                LDBroadcastPaint::Block(P,Layer+3,FBox2D(FVector2D(Mark-1.f*S,Track.Min.Y),FVector2D(Mark+1.f*S,Track.Max.Y)),LDBroadcast::White.CopyWithNewOpacity(.35f));
            }
            const int32 Mine=Own&&Own->Points.IsValidIndex(Stat)?Own->Points[Stat]:0;
            const int32 Theirs=Other&&Other->Points.IsValidIndex(Stat)?Other->Points[Stat]:0;
            const float Mid=float(Track.GetCenter().Y);
            LDBroadcastPaint::Block(P,Layer+3,FBox2D(Track.Min,FVector2D(LDBroadcastPaint::BarX(Track,FMath::Min(1.f,Mine/TopPoints)),Mid-1.f*S)),LDBroadcast::Orange);
            LDBroadcastPaint::Block(P,Layer+3,FBox2D(FVector2D(Track.Min.X,Mid+1.f*S),FVector2D(LDBroadcastPaint::BarX(Track,FMath::Min(1.f,Theirs/TopPoints)),Track.Max.Y)),
                Other&&Other->bWinner?LDBroadcast::Gold:LDBroadcast::White);
            Text(Layer+3,FString::FromInt(Mine),Figure(26.f),At(1790.f,Y+12.f),LDBroadcast::Orange,FVector2D(1.,.5));
            Text(Layer+3,FString::FromInt(Theirs),Figure(26.f),At(1836.f,Y+12.f),Other&&Other->bWinner?LDBroadcast::Gold:LDBroadcast::White,FVector2D(1.,.5));
        }
    }

    // ---- bottom: the own growth over the five beats ----------------------------------------------------------------------
    for(int32 Beat=0;Beat<Phases.Num()&&Beat<5;++Beat)
    {
        const float X0=72.f+Beat*218.f;
        LDBroadcastPaint::Block(P,Layer+1,Box(X0,960.f,X0+210.f,1056.f),LDBroadcast::Panel.CopyWithNewOpacity(.9f));
        Text(Layer+2,Phases[Beat].Label,Label(18.f),At(X0+10.f,976.f),Beat==Phases.Num()-1?LDBroadcast::White:LDBroadcast::Grey);
        float TX=X0+10.f;
        for(int32 Index=0;Index<Phases[Beat].Icons.Num()&&TX+44.f<=X0+206.f;++Index){Tile(Layer+2,Phases[Beat].Icons[Index],TX,994.f,44.f);TX+=48.f;}
        if(Phases[Beat].Icons.IsEmpty()){Text(Layer+2,TEXT("—"),Label(20.f,false),At(X0+12.f,1016.f),LDBroadcast::Mute);}
    }
    // The hover card of the tile under the pointer: the same text the match's cards show (name, kind, the rule), with the
    // seat's numbers from its frozen final attributes, beside the tile and kept on the page.
    for(const TPair<FBox2D,FItem>& Hit:ItemRects)
    {
        if(!Hit.Key.IsInside(Pointer)){continue;}
        const FItem& Item=Hit.Value;
        // The seat's own final numbers when the result holds them; the coefficients otherwise.
        LDHUD::FCardStats Stats;Stats.Level=Item.Level;Stats.bShowScalingFormula=true;
        if(Seats.IsValidIndex(Item.Seat)&&Seats[Item.Seat].bStats){Stats=Seats[Item.Seat].Stats;}
        FString Name,Meta,Body;
        if(Item.Kind==EItem::Card)
        {
            const LDHUD::FCardFaceView Face=LDHUD::CardFace(Item.Id,Catalog,Stats);
            Name=Face.Name;Meta=Face.KindLine;Body=Face.SentencePlain;
        }
        else if(Item.Kind==EItem::Active)
        {
            const LDHUD::FActiveCardView Face=LDHUD::ActiveCard(Item.Id,Catalog,Stats);
            Name=Face.Name;Meta=Face.Cost.IsEmpty()?FString(TEXT("主动技能")):FString(TEXT("主动技能 · "))+Face.Cost;Body=Face.SentencePlain;
        }
        const FSlateFontInfo BodyFont=Label(20.f,false);
        const float W=460.f;
        const TArray<FString> Lines=LDRingPaint::Wrap(Body,BodyFont,(W-32.f)*S,5);
        const float H=24.f+34.f+26.f+Lines.Num()*28.f+14.f;
        float X0=float(Hit.Key.Max.X)+12.f,Y0=float(Hit.Key.Min.Y);
        if(X0+W>DesignW-16.f){X0=float(Hit.Key.Min.X)-12.f-W;}
        Y0=FMath::Clamp(Y0,16.f,DesignH-16.f-H);
        LDBroadcastPaint::FillSlab(P,Layer+10,Box(X0,Y0,X0+W,Y0+H),LDBroadcast::Ink.CopyWithNewOpacity(.97f));
        LDBroadcastPaint::Block(P,Layer+11,Box(X0,Y0,X0+4.f,Y0+H),LDBroadcast::White);
        Text(Layer+11,Name,Label(26.f),At(X0+16.f,Y0+28.f),LDBroadcast::White);
        Text(Layer+11,Meta,Label(18.f,false),At(X0+16.f,Y0+58.f),LDBroadcast::Grey);
        for(int32 Line=0;Line<Lines.Num();++Line){Text(Layer+11,Lines[Line],BodyFont,At(X0+16.f,Y0+88.f+Line*28.f),LDBroadcast::White);}
        break;
    }
    return Layer+12;
}
