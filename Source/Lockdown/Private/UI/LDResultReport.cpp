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
const FLDResultRow* RowOf(const FLDResultView& Result,const FGuid& Id)
{
    return Id.IsValid()?Result.Rows.FindByPredicate([&Id](const FLDResultRow& Row){return Row.ContenderId==Id;}):nullptr;
}
}

void ULDResultReport::MomentLines(const FLDResultView& Result,FString& OutTitle,FString& OutName,FString& OutReason)
{
    const FLDResultRow* Champion=RowOf(Result,Result.Winner);
    OutName=Champion?Champion->Name:FString();
    OutReason.Reset();
    if(!Champion)
    {
        OutTitle=TEXT("无人获胜");
        if(Result.Reason==ELDMatchEndReason::HostEnded){OutReason=TEXT("房主结束了对局");}
        else if(Result.Reason==ELDMatchEndReason::NoChampion&&!Result.Rows.IsEmpty())
        {
            OutReason=Result.Rows.ContainsByPredicate([](const FLDResultRow& Row){return Row.TurfScore>0;})
                ?TEXT("时间到，未能分出胜负"):TEXT("时间到，没人交成徽章");
        }
        return;
    }
    OutTitle=TEXT("淫人王");
    const int32 Score=Champion->TurfScore;
    switch(Result.Decider)
    {
    case ELDResultDecider::Delivery: OutReason=FString::Printf(TEXT("交了第 %d 枚徽章"),Result.DecidingEmblem);break;
    case ELDResultDecider::Score: OutReason=FString::Printf(TEXT("时间到 · 徽章最多（%d 枚）"),Score);break;
    case ELDResultDecider::EarlierScore: OutReason=FString::Printf(TEXT("同为 %d 枚，%s 最先交到第 %d 枚"),Score,*Champion->Name,Score);break;
    case ELDResultDecider::Sprays: OutReason=FString::Printf(TEXT("时间到 · 交章打平 · 喷满最多（%u 次）"),Champion->CompletedSprays);break;
    default: OutReason=Result.Reason==ELDMatchEndReason::ScoreTimeout?FString(TEXT("时间到，按终局排名获胜")):FString(TEXT("本局未记录决胜过程"));break;
    }
}

FString ULDResultReport::VerdictOf(const FLDResultView& Result,const FString& WinnerName,bool& bOutCrowned)
{
    bOutCrowned=Result.Winner.IsValid()&&!WinnerName.IsEmpty();
    if(!bOutCrowned){FString Title,Name,Reason;MomentLines(Result,Title,Name,Reason);return Reason.IsEmpty()?Title:Reason+TEXT(" · ")+Title;}
    switch(Result.Decider)
    {
    case ELDResultDecider::Score: return WinnerName+TEXT(" 时间到徽章最多 · ");
    case ELDResultDecider::EarlierScore: return WinnerName+TEXT(" 同分先交到 · ");
    case ELDResultDecider::Sprays: return WinnerName+TEXT(" 同分喷成最多 · ");
    default: return WinnerName+(Result.Decider==ELDResultDecider::Delivery?TEXT(" 交够了徽章 · "):TEXT(" · "));
    }
}

void ULDResultReport::SetMoment(float Age)
{
    const bool bWas=MomentAge>=0.f;
    MomentAge=Age;
    if(Age>=0.f){MomentLines(ShownView,MomentTitle,MomentName,MomentReason);}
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

void ULDResultReport::Present(const FLDResultView& Result,const FGuid& SelfId,const FLDDamageSummaryView& Summary,const FLDDemoContentDefinitions* Content,const FLDDemoContentSnapshot* Snapshot)
{
    const uint64 SummaryKey=HashCombine(HashCombine(GetTypeHash(Summary.ResultId),GetTypeHash(Summary.Lines.Num())),GetTypeHash(Summary.Seats.Num()));
    if(Result.ResultId==ShownResult&&Result.ResultSerial==ShownSerial&&SelfId==ShownSelf&&SummaryKey==ShownSummary&&Content==ShownContent){return;}
    const bool bNewResult=Result.ResultId!=ShownResult||Result.ResultSerial!=ShownSerial;
    ShownResult=Result.ResultId;ShownSerial=Result.ResultSerial;ShownSelf=SelfId;ShownSummary=SummaryKey;ShownContent=Content;
    if(bNewResult){ShownView=Result;}
    Seats.Reset();Order.Reset();Places.Reset();Self=INDEX_NONE;WinnerSeat=INDEX_NONE;StatNames.Reset();
    WinScore=Content?int32(Content->Parameters.TurfWinScore):0;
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
        Seat.Sprays=int64(Row.CompletedSprays);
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
        if(Seat.bSelf){Self=Index;}
        Order.Add(Index);
    }
    // The match's own order: delivered emblems decide, completed sprays only separate equal scores; the authoritative winner
    // is always first (a timeout tie goes to whoever reached the score first). FL-05: tied seats list by damage dealt, then seat.
    const auto KeyOf=[this](int32 Index)
    {
        const FSeat& Each=Seats[Index];
        return LDHUD::FStandingKey{Each.bWinner,Each.TurfScore,Each.Sprays,Each.Damage,Each.Seat};
    };
    Order.StableSort([&KeyOf](int32 A,int32 B){return LDHUD::StandsBefore(KeyOf(A),KeyOf(B));});
    // FL-05: seats equal on every key share their place.
    {
        TArray<LDHUD::FStandingKey> Keys;
        for(const int32 Index:Order){Keys.Add(KeyOf(Index));}
        Places=LDHUD::StandingPlaces(Keys);
    }
    const FSeat* Winner=WinnerSeat!=INDEX_NONE?&Seats[WinnerSeat]:nullptr;
    Verdict=VerdictOf(Result,Winner?Winner->Name:FString(),bCrowned);
    const int64 Seconds=FMath::Max<int64>(0,Result.DurationMs)/1000;
    Duration=FString::Printf(TEXT("本局 %lld:%02lld"),Seconds/60,Seconds%60);
    // Where each seat's damage came from (its top four sources): the own full summary for the own seat, the seats' list of
    // exactly this result for the others.
    for(FSeat& Seat:Seats)
    {
        const LDHUD::FDamageListView Damage=Seat.bSelf?LDHUD::DamageSummary(Summary,Result,Content):LDHUD::SeatDamageSummary(Summary,Result,Seat.Id,Content);
        Seat.bSources=Damage.bAvailable;
        for(int32 Index=0;Index<Damage.Shares.Num()&&Seat.Sources.Num()<4;++Index)
        {
            const LDHUD::FDamageShareRow& Share=Damage.Shares[Index];
            Seat.Sources.Add({Share.IconId,Share.Glyph,Share.Name,Share.PercentText,SourceTrack*Share.Share});
            Brush(Share.IconId,FString());
        }
    }
    // The comparison starts on the winner (on the own win: the next seat in the match's own order).
    if(bNewResult||!SeatOf(CompareWith)||(Self!=INDEX_NONE&&CompareWith==Seats[Self].Id))
    {
        int32 Pick=WinnerSeat!=INDEX_NONE&&WinnerSeat!=Self?WinnerSeat:INDEX_NONE;
        for(int32 Index=0;Pick==INDEX_NONE&&Index<Order.Num();++Index){if(Order[Index]!=Self){Pick=Order[Index];}}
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

bool ULDResultReport::SourcesOf(const FGuid& Contender,TArray<FString>& OutNames,TArray<FString>& OutPercents,TArray<float>* OutWidths) const
{
    OutNames.Reset();OutPercents.Reset();
    if(OutWidths){OutWidths->Reset();}
    const FSeat* Seat=SeatOf(Contender);
    if(!Seat||!Seat->bSources){return false;}
    for(const FSource& Source:Seat->Sources)
    {
        OutNames.Add(Source.Name);OutPercents.Add(Source.Percent);
        if(OutWidths){OutWidths->Add(Source.Width);}
    }
    return true;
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
        const FSlateFontInfo TitleFont=Label(56.f);
        const float TitleW=float(LDBroadcastPaint::Measure(MomentTitle,TitleFont).X)/FMath::Max(S,.01f);
        const float Gap=28.f,PlateH=96.f,PlateW=Champion?PlateH*1.15f+Gap:0.f;
        // The name takes what the plate, the title and the page margins leave: a long nickname shrinks instead of running off.
        const float NameRoom=DesignW-2.f*72.f-PlateW-TitleW-Gap;
        const float FullW=float(LDBroadcastPaint::Measure(MomentName,Label(104.f)).X)/FMath::Max(S,.01f);
        const float NamePx=FullW>NameRoom&&FullW>0.f?FMath::Max(40.f,104.f*NameRoom/FullW):104.f;
        const FSlateFontInfo NameFont=Label(NamePx);
        const float NameW=float(LDBroadcastPaint::Measure(MomentName,NameFont).X)/FMath::Max(S,.01f);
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

    // ---- header: FINAL, the verdict (the gold 淫人王), the own standing and the match's length --------------------------
    LDBroadcastPaint::FillSlab(P,Layer+1,Box(64.f,40.f,204.f,104.f),LDBroadcast::LiveRed);
    Text(Layer+2,TEXT("FINAL"),Figure(40.f),At(134.f,72.f),LDBroadcast::White,FVector2D(.5,.5));
    {
        const FSlateFontInfo HeadFont=Label(44.f);
        Text(Layer+2,Verdict,HeadFont,At(228.f,72.f),LDBroadcast::White);
        if(bCrowned)
        {
            const float VerdictW=float(LDBroadcastPaint::Measure(Verdict,HeadFont).X)/FMath::Max(S,.01f);
            Text(Layer+2,TEXT("淫人王"),HeadFont,At(228.f+VerdictW,72.f),LDBroadcast::Gold);
        }
    }
    const FBox2D DurationBox=Text(Layer+2,Duration,Label(22.f,false),At(1856.f,72.f),LDBroadcast::Grey,FVector2D(1.,.5));
    const int32 OwnRow=Self!=INDEX_NONE?Order.IndexOfByKey(Self):INDEX_NONE;
    const int32 OwnPlace=Places.IsValidIndex(OwnRow)?Places[OwnRow]:0;
    const bool bOwnTied=OwnPlace>0&&Places.FilterByPredicate([OwnPlace](int32 Each){return Each==OwnPlace;}).Num()>1;
    if(Own)
    {
        const FString Standing=Own->bWinner?FString(TEXT("你 淫人王"))
            :bOwnTied?FString::Printf(TEXT("你 并列第 %d 名"),OwnPlace):FString::Printf(TEXT("你 第 %d 名"),OwnPlace);
        const float Right=float((DurationBox.Min.X-Origin.X)/FMath::Max(S,.01f))-24.f;
        Text(Layer+2,Standing,Label(30.f),At(Right,72.f),Own->bWinner?LDBroadcast::Gold:LDBroadcast::White,FVector2D(1.,.5));
    }

    // ---- the standings: every seat in the match's own order ---------------------------------------------------------------
    PickRects.Reset();
    const FSeat* Other=SeatOf(CompareWith);
    {
        const FLinearColor Rule=FLinearColor(FColor(0x3A,0x3E,0x47)),Hair=FLinearColor(FColor(0x22,0x25,0x2C));
        // Right edges of the figure columns; the emblem diamonds end at the first.
        const float Cols[5]={1135.f,1282.f,1472.f,1632.f,1832.f};
        const TCHAR* const Heads[5]={TEXT("交付徽章"),TEXT("喷满次数"),TEXT("对选手伤害"),TEXT("承伤"),TEXT("击杀/阵亡/助攻")};
        Text(Layer+2,TEXT("名次"),Label(19.f),At(88.f,152.f),LDBroadcast::Grey);
        Text(Layer+2,TEXT("选手"),Label(19.f),At(252.f,152.f),LDBroadcast::Grey);
        for(int32 Col=0;Col<5;++Col){Text(Layer+2,Heads[Col],Label(19.f),At(Cols[Col],152.f),LDBroadcast::Grey,FVector2D(1.,.5));}
        LDBroadcastPaint::Block(P,Layer+1,Box(64.f,172.f,1856.f,174.f),Rule);
        constexpr float Top=176.f,Bottom=630.f;
        const float RowH=FMath::Min(76.f,(Bottom-Top)/float(FMath::Max(1,Order.Num())));
        const float RankPx=FMath::Min(44.f,RowH*.62f),NamePx=FMath::Min(30.f,RowH*.44f),ValuePx=FMath::Min(32.f,RowH*.46f);
        const float Avatar=FMath::Min(54.f,RowH-14.f),Diamond=FMath::Min(24.f,RowH*.34f);
        for(int32 Place=0;Place<Order.Num();++Place)
        {
            const FSeat& Seat=Seats[Order[Place]];
            const float Y0=Top+Place*RowH,Y1=Y0+RowH,Mid=Y0+RowH*.5f;
            const FBox2D Design(FVector2D(64.f,Y0),FVector2D(1856.f,Y1));
            const FBox2D Row=Box(64.f,Y0,1856.f,Y1);
            const bool bPicked=Other&&Seat.Id==Other->Id;
            if(Seat.bWinner)
            {
                P.Shape(Layer+1,LDUIPaint::EShape::Rounded,Row,0.f,LDUIPaint::FFill::Linear(90.f,{{0.f,LDBroadcast::Gold.CopyWithNewOpacity(.22f)},
                    {.7f,LDBroadcast::Gold.CopyWithNewOpacity(0.f)},{1.f,LDBroadcast::Gold.CopyWithNewOpacity(0.f)}}));
            }
            if(Seat.bSelf)
            {
                LDBroadcastPaint::Block(P,Layer+1,Row,LDBroadcast::Orange.CopyWithNewOpacity(.08f));
                LDBroadcastPaint::Frame(P,Layer+3,Row,LDBroadcast::Orange,3.f*S);
            }
            else
            {
                // Any other row picks the comparison; the picked one keeps a white edge, the one under the pointer lifts.
                if(Design.IsInside(Pointer)){LDBroadcastPaint::Block(P,Layer+1,Row,LDBroadcast::White.CopyWithNewOpacity(.05f));}
                if(bPicked){LDBroadcastPaint::Block(P,Layer+3,Box(64.f,Y0,70.f,Y1),LDBroadcast::White);}
                PickRects.Add({Design,Seat.Id});
            }
            LDBroadcastPaint::Block(P,Layer+1,Box(64.f,Y1-1.f,1856.f,Y1),Hair);
            Text(Layer+2,FString::FromInt(Places.IsValidIndex(Place)?Places[Place]:Place+1),Figure(RankPx),At(88.f,Mid),Seat.bWinner?LDBroadcast::Gold:LDBroadcast::Grey);
            LDBroadcastPaint::SeatPlate(P,Layer+2,Box(178.f,Mid-Avatar*.5f,178.f+Avatar*1.15f,Mid+Avatar*.5f),Seat.Seat);
            const FBox2D NameBox=Text(Layer+2,Seat.Name,Label(NamePx),At(252.f,Mid),LDBroadcast::SeatInk(uint8(Seat.Seat)));
            const float AfterName=float((NameBox.Max.X-Origin.X)/FMath::Max(S,.01f))+12.f;
            if(Seat.bSelf){Text(Layer+2,TEXT("你"),Label(FMath::Min(20.f,NamePx*.7f)),At(AfterName,Mid+2.f),LDBroadcast::Orange);}
            else if(Seat.bLeft){Text(Layer+2,TEXT("已离开"),Label(FMath::Min(20.f,NamePx*.7f),false),At(AfterName,Mid+2.f),LDBroadcast::Grey);}
            // One diamond per emblem that wins, gold for each delivered.
            const int32 Marks=FMath::Clamp(WinScore,0,6);
            for(int32 Mark=0;Mark<Marks;++Mark)
            {
                const float CX=Cols[0]-Diamond*.75f-(Marks-1-Mark)*Diamond*1.4f;
                const FVector2D C=At(CX,Mid);const float R=Diamond*.75f*S;
                P.Polygon(Layer+2,{C+FVector2D(0.,-R),C+FVector2D(R,0.),C+FVector2D(0.,R),C+FVector2D(-R,0.)},
                    LDUIPaint::FFill::Solid(Mark<Seat.TurfScore?LDBroadcast::Gold:FLinearColor(FColor(0x2B,0x2F,0x37))));
            }
            if(Seat.TurfScore>Marks){Text(Layer+2,FString::Printf(TEXT("×%d"),Seat.TurfScore),Figure(ValuePx*.7f),At(Cols[0]-Marks*Diamond*1.4f-8.f,Mid),LDBroadcast::Gold,FVector2D(1.,.5));}
            const FString Figures[4]={FString::Printf(TEXT("%lld"),Seat.Sprays),Seat.bCombat?Whole(Seat.Damage):FString(TEXT("—")),
                Seat.bCombat?Whole(Seat.Taken):FString(TEXT("—")),FString::Printf(TEXT("%lld/%lld/%lld"),Seat.Kills,Seat.Deaths,Seat.Assists)};
            for(int32 Col=0;Col<4;++Col){Text(Layer+2,Figures[Col],Figure(ValuePx),At(Cols[Col+1],Mid),LDBroadcast::White,FVector2D(1.,.5));}
        }
    }

    // ---- lower left: where the own damage came from, beside the picked seat's ------------------------------------------
    {
        LDBroadcastPaint::Block(P,Layer+1,Box(64.f,640.f,624.f,922.f),LDBroadcast::Panel);
        Text(Layer+2,TEXT("伤害来源前四项 · 占各自总伤害"),Label(26.f),At(90.f,676.f),LDBroadcast::White);
        // A name that would run into the percent shrinks to what fits, ending in …
        const auto Fit=[S](const FString& Value,const FSlateFontInfo& Font,float Room)
        {
            const auto Width=[&Font,S](const FString& Each){return float(LDBroadcastPaint::Measure(Each,Font).X)/FMath::Max(S,.01f);};
            if(Width(Value)<=Room){return Value;}
            FString Cut=Value;
            while(Cut.Len()>1&&Width(Cut+TEXT("…"))>Room){Cut.LeftChopInline(1);}
            return Cut+TEXT("…");
        };
        const auto Column=[&](float X,const FSeat* Seat,bool bSelfColumn)
        {
            constexpr float W=250.f;
            if(!Seat){Text(Layer+2,TEXT("点上面任一行对比"),Label(18.f,false),At(X,712.f),LDBroadcast::Mute);return;}
            Text(Layer+2,Fit(bSelfColumn?FString(TEXT("你")):Seat->Name,Label(20.f),W),Label(20.f),At(X,712.f),LDBroadcast::SeatInk(uint8(Seat->Seat)));
            if(!Seat->bSources){Text(Layer+2,TEXT("伤害统计不可用"),Label(18.f,false),At(X,758.f),LDBroadcast::Mute);return;}
            if(Seat->Sources.IsEmpty()){Text(Layer+2,TEXT("本局没有造成伤害"),Label(18.f,false),At(X,758.f),LDBroadcast::Mute);return;}
            for(int32 Index=0;Index<Seat->Sources.Num();++Index)
            {
                const FSource& Source=Seat->Sources[Index];
                const float Y=736.f+Index*46.f;
                if(Brushes.Contains(Source.IconId)){FItem Icon;Icon.IconId=Source.IconId;Tile(Layer+2,Icon,X,Y,34.f);}
                else{LDBroadcastPaint::Block(P,Layer+2,Box(X,Y,X+34.f,Y+34.f),LDBroadcast::Raised);Text(Layer+3,Source.Glyph,Label(16.f),At(X+17.f,Y+17.f),LDBroadcast::White,FVector2D(.5,.5));}
                const FSlateFontInfo NameFont=Label(18.f,false);
                Text(Layer+3,Fit(Source.Name,NameFont,SourceTrack),NameFont,At(X+44.f,Y+13.f),LDBroadcast::White);
                LDBroadcastPaint::Block(P,Layer+2,Box(X+44.f,Y+28.f,X+44.f+SourceTrack,Y+32.f),LDBroadcast::Raised);
                if(Source.Width>0.f){LDBroadcastPaint::Block(P,Layer+3,Box(X+44.f,Y+28.f,X+44.f+Source.Width,Y+32.f),LDBroadcast::SeatInk(uint8(Seat->Seat)));}
                Text(Layer+3,Source.Percent,Figure(22.f),At(X+W,Y+17.f),LDBroadcast::White,FVector2D(1.,.5));
            }
        };
        Column(90.f,Own,true);
        LDBroadcastPaint::Block(P,Layer+1,Box(353.f,700.f,355.f,912.f),LDBroadcast::White.CopyWithNewOpacity(.12f));
        Column(368.f,Other,false);
    }

    // ---- lower right: the own build beside another seat's, and the stat points -------------------------------------------
    {
        LDBroadcastPaint::Block(P,Layer+1,Box(642.f,640.f,1856.f,922.f),LDBroadcast::Panel);
        const float ColA=668.f,ColB=1100.f;
        const auto Head=[&](float X,const FSeat* Seat,bool bSelfColumn)
        {
            if(!Seat){Text(Layer+2,TEXT("没有可对比的席位"),Label(20.f,false),At(X,680.f),LDBroadcast::Mute);return;}
            const FBox2D Named=Text(Layer+2,bSelfColumn?FString(TEXT("你")):Seat->Name,Label(22.f),At(X,680.f),LDBroadcast::SeatInk(uint8(Seat->Seat)));
            if(bSelfColumn){return;}
            const float After=float((Named.Max.X-Origin.X)/FMath::Max(S,.01f))+10.f;
            if(Seat->bWinner){Text(Layer+2,TEXT("· 淫人王"),Label(22.f),At(After,680.f),LDBroadcast::Gold);}
        };
        Head(ColA,Own,true);Head(ColB,Other,false);
        const auto HostRow=[&](float X,const FSeat* Seat,int32 Host,float Y)
        {
            Text(Layer+2,HostKeys[Host],Host<4?Figure(28.f):Label(24.f),At(X,Y+20.f),LDBroadcast::Grey);
            if(!Seat){return;}
            if(!Seat->bBuild){if(Host==0){Text(Layer+2,TEXT("构筑不可用"),Label(18.f,false),At(X+40.f,Y+20.f),LDBroadcast::Mute);}return;}
            float TX=X+40.f;
            // A slot with nothing on it says so instead of standing blank beside its key.
            if((Host>=3||Seat->HostActive[Host].IconId.IsEmpty())&&Seat->HostCards[Host].IsEmpty())
            {Text(Layer+2,TEXT("没装"),Label(18.f,false),At(TX,Y+20.f),LDBroadcast::Mute);return;}
            if(Host<3&&!Seat->HostActive[Host].IconId.IsEmpty()){Tile(Layer+2,Seat->HostActive[Host],TX,Y,40.f);TX+=50.f;}
            for(int32 Card=0;Card<Seat->HostCards[Host].Num()&&TX+40.f<=X+410.f;++Card){Tile(Layer+2,Seat->HostCards[Host][Card],TX,Y,40.f);TX+=46.f;}
        };
        for(int32 Host=0;Host<5;++Host)
        {
            const float Y=700.f+Host*43.f;
            HostRow(ColA,Own,Host,Y);HostRow(ColB,Other,Host,Y);
        }
        // The allocated stat points, the own in its seat ink beside the compared seat's.
        for(int32 Stat=0;Stat<StatNames.Num();++Stat)
        {
            const float Y=708.f+Stat*38.f;
            Text(Layer+2,StatNames[Stat],Label(19.f,false),At(1560.f,Y),LDBroadcast::White);
            const int32 Mine=Own&&Own->Points.IsValidIndex(Stat)?Own->Points[Stat]:0;
            const int32 Theirs=Other&&Other->Points.IsValidIndex(Stat)?Other->Points[Stat]:0;
            if(Own){Text(Layer+2,FString::FromInt(Mine),Figure(24.f),At(1690.f,Y),LDBroadcast::SeatInk(uint8(Own->Seat)),FVector2D(1.,.5));}
            if(Other){Text(Layer+2,FString::FromInt(Theirs),Figure(24.f),At(1800.f,Y),LDBroadcast::SeatInk(uint8(Other->Seat)),FVector2D(1.,.5));}
        }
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
