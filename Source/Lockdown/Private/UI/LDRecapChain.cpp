#include "UI/LDRecapChain.h"

#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDTween.h"
#include "UI/LDUIIcons.h"
#include "UI/LDUIInks.h"
#include "UI/LDUIPaint.h"
#include "Framework/Application/SlateApplication.h"
#include "Slate/WidgetTransform.h"

namespace
{
// The list's and the block's rows at text scale 1 (1080p px): the title line, an attacker's row, a control source's row.
constexpr double RecapTitleH=20.;
constexpr double RecapRowH=26.;
constexpr double RecapSourceH=24.;
constexpr float RecapNamePx=16.f;
constexpr float RecapTagPx=13.f;
constexpr float RecapTitlePx=14.f;
// The health area runs bright green (full) to red (empty).
const FLinearColor RecapHealthHigh=LDInk::RecapHigh;
const FLinearColor RecapHealthLow=LDInk::RecapLow;

FLinearColor RecapSourceInk(int32 Seat,bool bCamp)
{
    return Seat!=INDEX_NONE?LDBroadcast::SeatInk(uint8(Seat)):bCamp?LDBroadcast::Grey:LDBroadcast::White.CopyWithNewOpacity(.7f);
}

// Words cut to MaxW with a closing "…" (empty when not even that fits).
FString RecapFitWords(const FString& Words,const FSlateFontInfo& Font,double MaxW)
{
    if(MaxW<=0.){return FString();}
    if(LDBroadcastPaint::Measure(Words,Font).X<=MaxW){return Words;}
    FString Cut=Words;
    while(Cut.Len()>0)
    {
        Cut.LeftChopInline(1);
        if(LDBroadcastPaint::Measure(Cut+TEXT("…"),Font).X<=MaxW){return Cut+TEXT("…");}
    }
    return FString();
}

// A smoky glass tag (the HUD's semi-transparent pill) at X, centred on MidY, at most MaxW wide; returns its right edge (X when
// nothing fits).
double RecapGlassTag(const LDUIPaint::FContext& P,int32 Layer,const FString& Words,const FSlateFontInfo& Font,double X,double MidY,double H,
    double MaxW,const FLinearColor& Ink)
{
    const double Pad=H*.35;
    const FString Shown=RecapFitWords(Words,Font,MaxW-2.*Pad);
    if(Shown.IsEmpty()||Shown==TEXT("…")){return X;}
    const double W=LDBroadcastPaint::Measure(Shown,Font).X+2.*Pad;
    P.Pill(Layer,FBox2D(FVector2D(X,MidY-H*.5),FVector2D(X+W,MidY+H*.5)));
    LDBroadcastPaint::Text(P,Layer+1,Shown,Font,FVector2D(X+Pad,MidY),Ink,FVector2D(0.,.5));
    return X+W;
}

void RecapDot(const LDUIPaint::FContext& P,int32 Layer,double MidY,double Side,const FLinearColor& Ink,bool bSquare)
{
    P.Fill(Layer,FBox2D(FVector2D(0.,MidY-Side*.5),FVector2D(Side,MidY+Side*.5)),Ink,bSquare?2.f:float(Side*.5));
}
}

float LDRecapChain::AttackersHeight(int32 Rows,float Scale)
{
    if(Rows<=0){return 0.f;}
    return float((RecapTitleH+Rows*RecapRowH)*FMath::Max(Scale,.5f));
}

float LDRecapChain::ControlSourcesHeight(int32 Rows,float Scale)
{
    return float((RecapTitleH+FMath::Max(Rows,1)*RecapSourceH)*FMath::Max(Scale,.5f));
}

void LDRecapChain::PaintAttackers(const LDUIPaint::FContext& P,TConstArrayView<LDHUD::FDeathAttackerRow> Rows,float Scale)
{
    if(Rows.IsEmpty()){return;}
    const double S=FMath::Max(Scale,.5f);
    const double W=P.Geometry.GetLocalSize().X;
    const int32 Layer=P.Layer;
    const FSlateFontInfo TitleFont=LDBroadcastPaint::LabelFont(RecapTitlePx,false,Scale);
    const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(RecapNamePx,true,Scale);
    const FSlateFontInfo AmountFont=LDBroadcastPaint::FigureFont(RecapNamePx,Scale);
    const FSlateFontInfo TagFont=LDBroadcastPaint::LabelFont(RecapTagPx,false,Scale);
    LDBroadcastPaint::Text(P,Layer,TEXT("伤害来源"),TitleFont,FVector2D(0.,RecapTitleH*S*.5),LDBroadcast::Grey,FVector2D(0.,.5));
    // One row each: the dot, the name, the bar of its share (health lost red, shield broken cyan), amount · share, then its
    // largest moves as tags (a composition row: the skill and its cards) up to the kill tag standing right-aligned.
    const double NameX=16.*S,NameW=FMath::Min(120.*S,W*.22),BarX=NameX+NameW+8.*S,BarW=FMath::Min(90.*S,W*.16),AmountX=BarX+BarW+8.*S;
    double Top=RecapTitleH*S;
    for(const LDHUD::FDeathAttackerRow& Row:Rows)
    {
        const double Mid=Top+RecapRowH*S*.5;
        RecapDot(P,Layer,Mid,10.*S,Row.bComposition?LDHUDStyle::RecapFatal:RecapSourceInk(Row.Seat,Row.bCamp),Row.bComposition);
        // Right: ◆ for the last hit's attacker, then its 击杀 / 助攻 (a composition row: ◆致命).
        double RightX=W;
        if(!Row.Tag.IsEmpty())
        {
            const FLinearColor TagInk=Row.bComposition?LDHUDStyle::RecapFatal:Row.Tag==TEXT("击杀")?LDHUDStyle::UIAction:LDHUDStyle::TextSecondary;
            RightX-=LDBroadcastPaint::Measure(Row.Tag,NameFont).X;
            LDBroadcastPaint::Text(P,Layer+1,Row.Tag,NameFont,FVector2D(RightX,Mid),TagInk,FVector2D(0.,.5));
        }
        if(Row.bFatal)
        {
            const FString Diamond=Row.Tag.IsEmpty()?FString(TEXT("◆致命")):FString(TEXT("◆"));
            RightX-=LDBroadcastPaint::Measure(Diamond,NameFont).X+2.*S;
            LDBroadcastPaint::Text(P,Layer+1,Diamond,NameFont,FVector2D(RightX,Mid),LDHUDStyle::RecapFatal,FVector2D(0.,.5));
        }
        const FString Name=RecapFitWords(Row.Name,NameFont,Row.bComposition?FMath::Min(160.*S,RightX-NameX-8.*S):NameW);
        LDBroadcastPaint::Text(P,Layer+1,Name,NameFont,FVector2D(NameX,Mid),LDHUDStyle::UIText,FVector2D(0.,.5));
        double TagX=NameX+LDBroadcastPaint::Measure(Name,NameFont).X+10.*S;
        if(!Row.bComposition)
        {
            const double BarH=8.*S;
            const FBox2D Track(FVector2D(BarX,Mid-BarH*.5),FVector2D(BarX+BarW,Mid+BarH*.5));
            LDBroadcastPaint::Block(P,Layer,Track,LDHUDStyle::BarTrack);
            const double HealthW=BarW*FMath::Clamp(double(Row.HealthShare),0.,1.);
            const double ShieldW=FMath::Min(BarW-HealthW,BarW*FMath::Clamp(double(Row.ShieldShare),0.,1.));
            LDBroadcastPaint::Block(P,Layer+1,FBox2D(Track.Min,FVector2D(BarX+HealthW,Track.Max.Y)),LDHUDStyle::DamageTaken);
            LDBroadcastPaint::Block(P,Layer+1,FBox2D(FVector2D(BarX+HealthW,Track.Min.Y),FVector2D(BarX+HealthW+ShieldW,Track.Max.Y)),LDHUDStyle::Shield);
            const FString Amount=RecapFitWords(Row.Share.IsEmpty()?Row.Amount:Row.Amount+TEXT(" · ")+Row.Share,AmountFont,RightX-AmountX-6.*S);
            LDBroadcastPaint::Text(P,Layer+1,Amount,AmountFont,FVector2D(AmountX,Mid),LDHUDStyle::UIText,FVector2D(0.,.5));
            TagX=AmountX+LDBroadcastPaint::Measure(Amount,AmountFont).X+10.*S;
        }
        // As many moves as fit before the right tag.
        for(const FString& Move:Row.Moves)
        {
            const double Next=RecapGlassTag(P,Layer,Move,TagFont,TagX,Mid,(RecapRowH-8.)*S,FMath::Min(120.*S,RightX-6.*S-TagX),LDHUDStyle::TextSecondary);
            if(Next<=TagX){break;}
            TagX=Next+5.*S;
        }
        Top+=RecapRowH*S;
    }
    // B4: the hovered row's callout (its composition's recipe and cards, each card's picture before its name). A fatal row
    // without one of its own shows the composition row's.
    if(!FSlateApplication::IsInitialized()){return;}
    const FVector2D Cursor=P.Geometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
    if(Cursor.X<0.||Cursor.X>W){return;}
    const int32 Hovered=AttackerRowAt(Cursor.Y,Rows.Num(),Scale);
    const int32 Shown=CalloutRowOf(Rows,Hovered);
    if(Shown==INDEX_NONE){return;}
    const LDHUD::FDeathAttackerRow& Composed=Rows[Shown];
    const FString Title=FString(TEXT("★ "))+(Composed.CalloutRecipe.IsEmpty()?FString(TEXT("未成配方 · "))+Composed.CalloutSkill:Composed.CalloutRecipe);
    const FSlateFontInfo TitleFontB=LDBroadcastPaint::LabelFont(17.f,true,Scale);
    const FSlateFontInfo CardFont=LDBroadcastPaint::LabelFont(RecapTagPx,false,Scale);
    const FVector2D TitleSize=LDBroadcastPaint::Measure(Title,TitleFontB);
    const double Icon=22.*S,Gap=4.*S,Spacing=12.*S;
    double CardsW=0.;
    for(int32 Index=0;Index<Composed.CalloutCards.Num();++Index)
    {
        UTexture2D* Picture=Composed.CalloutIcons.IsValidIndex(Index)&&!Composed.CalloutIcons[Index].IsEmpty()?LDUIIcons::Find(Composed.CalloutIcons[Index]):nullptr;
        CardsW+=(Index>0?Spacing:0.)+(Picture?Icon+Gap:0.)+LDBroadcastPaint::Measure(Composed.CalloutCards[Index],CardFont).X;
    }
    const double CardsH=Composed.CalloutCards.IsEmpty()?0.:FMath::Max(Icon,LDBroadcastPaint::Measure(TEXT("牌"),CardFont).Y);
    const double PadX=12.*S,PadY=6.*S,BoxW=FMath::Max(TitleSize.X,CardsW)+2.*PadX,BoxH=TitleSize.Y+CardsH+3.*PadY;
    const double RowTop=(RecapTitleH+Hovered*RecapRowH)*S;
    const FVector2D Min(FMath::Clamp(Cursor.X+14.*S,0.,FMath::Max(0.,W-BoxW)),FMath::Max(0.,RowTop-BoxH-4.*S));
    const FBox2D Box(Min,Min+FVector2D(BoxW,BoxH));
    const int32 Top2=Layer+20;
    LDBroadcastPaint::FillSlab(P,Top2,Box,LDBroadcast::Ink.CopyWithNewOpacity(.92f));
    LDBroadcastPaint::Frame(P,Top2+1,Box,LDBroadcast::Gold,2.f);
    // The recipe name leans like the build's 配方 plates.
    const FVector2D TitleAt=Min+FVector2D(PadX,PadY);
    const FVector2f LocalSize(P.Geometry.GetLocalSize());
    const FVector2f Pivot(float((TitleAt.X+TitleSize.X*.5)/FMath::Max(1.f,LocalSize.X)),float((TitleAt.Y+TitleSize.Y*.5)/FMath::Max(1.f,LocalSize.Y)));
    const FGeometry Leaned=P.Geometry.MakeChild(LocalSize,FSlateLayoutTransform(),
        FWidgetTransform(FVector2D::ZeroVector,FVector2D(1.,1.),FVector2D(-12.,0.),0.f).ToSlateRenderTransform(),Pivot);
    const LDUIPaint::FContext Lean(P.Elements,P.Layer,Leaned,P.Opacity);
    LDBroadcastPaint::Text(Lean,Top2+2,Title,TitleFontB,TitleAt,Composed.CalloutRecipe.IsEmpty()?LDHUDStyle::TextSecondary:LDBroadcast::Gold,FVector2D::ZeroVector);
    double X=TitleAt.X;
    const double MidY=TitleAt.Y+TitleSize.Y+PadY+CardsH*.5;
    for(int32 Index=0;Index<Composed.CalloutCards.Num();++Index)
    {
        if(Index>0){X+=Spacing;}
        if(UTexture2D* Picture=Composed.CalloutIcons.IsValidIndex(Index)&&!Composed.CalloutIcons[Index].IsEmpty()?LDUIIcons::Find(Composed.CalloutIcons[Index]):nullptr)
        {
            const FBox2D Frame(FVector2D(X,MidY-Icon*.5),FVector2D(X+Icon,MidY+Icon*.5));
            P.PicturePolygon(Top2+2,{Frame.Min,FVector2D(Frame.Max.X,Frame.Min.Y),Frame.Max,FVector2D(Frame.Min.X,Frame.Max.Y)},Frame,Picture);
            X+=Icon+Gap;
        }
        LDBroadcastPaint::Text(P,Top2+2,Composed.CalloutCards[Index],CardFont,FVector2D(X,MidY),LDHUDStyle::UIText,FVector2D(0.,.5));
        X+=LDBroadcastPaint::Measure(Composed.CalloutCards[Index],CardFont).X;
    }
}

int32 LDRecapChain::CalloutRowOf(TConstArrayView<LDHUD::FDeathAttackerRow> Rows,int32 Hovered)
{
    if(!Rows.IsValidIndex(Hovered)){return INDEX_NONE;}
    if(Rows[Hovered].bCallout){return Hovered;}
    if(!Rows[Hovered].bFatal){return INDEX_NONE;}
    return Rows.IndexOfByPredicate([](const LDHUD::FDeathAttackerRow& Row){return Row.bComposition&&Row.bCallout;});
}
int32 LDRecapChain::AttackerRowAt(double Y,int32 Rows,float Scale)
{
    const double S=FMath::Max(Scale,.5f);
    const double Local=Y/S-RecapTitleH;
    if(Rows<=0||Local<0.){return INDEX_NONE;}
    const int32 Row=FMath::FloorToInt32(Local/RecapRowH);
    return Row<Rows?Row:INDEX_NONE;
}

void LDRecapChain::PaintControlSources(const LDUIPaint::FContext& P,TConstArrayView<LDHUD::FDeathControlSource> Sources,float Scale)
{
    const double S=FMath::Max(Scale,.5f);
    const double W=P.Geometry.GetLocalSize().X;
    const int32 Layer=P.Layer;
    const FSlateFontInfo TitleFont=LDBroadcastPaint::LabelFont(RecapTitlePx,false,Scale);
    const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(RecapNamePx,true,Scale);
    const FSlateFontInfo SecondsFont=LDBroadcastPaint::FigureFont(RecapNamePx,Scale);
    const FSlateFontInfo TagFont=LDBroadcastPaint::LabelFont(RecapTagPx,false,Scale);
    LDBroadcastPaint::Text(P,Layer,TEXT("控制来源"),TitleFont,FVector2D(0.,RecapTitleH*S*.5),LDBroadcast::Grey,FVector2D(0.,.5));
    if(Sources.IsEmpty())
    {
        LDBroadcastPaint::Text(P,Layer,TEXT("这段时间没有被控制"),TagFont,FVector2D(16.*S,(RecapTitleH+RecapSourceH*.5)*S),LDHUDStyle::TextSecondary,FVector2D(0.,.5));
        return;
    }
    // Columns: the dot, the name, its control kinds, then the bar of its seconds against the longest and X.X秒 at the right.
    const double NameX=16.*S,NameW=FMath::Min(130.*S,W*.24),KindsX=NameX+NameW+8.*S,KindsW=W*.24;
    const double SecondsW=64.*S,BarX=KindsX+KindsW+8.*S,BarW=FMath::Max(W-BarX-SecondsW-8.*S,20.);
    double Top=RecapTitleH*S;
    for(const LDHUD::FDeathControlSource& Source:Sources)
    {
        const double Mid=Top+RecapSourceH*S*.5;
        const FLinearColor Ink=RecapSourceInk(Source.Seat,Source.bCamp);
        RecapDot(P,Layer,Mid,10.*S,Ink,false);
        LDBroadcastPaint::Text(P,Layer+1,RecapFitWords(Source.Name,NameFont,NameW),NameFont,FVector2D(NameX,Mid),LDHUDStyle::UIText,FVector2D(0.,.5));
        double TagX=KindsX;
        for(const FString& Kind:Source.Kinds)
        {
            const double Next=RecapGlassTag(P,Layer,Kind,TagFont,TagX,Mid,(RecapSourceH-6.)*S,KindsX+KindsW-TagX,LDHUDStyle::TextSecondary);
            if(Next<=TagX){break;}
            TagX=Next+4.*S;
        }
        const double BarH=8.*S;
        const FBox2D Track(FVector2D(BarX,Mid-BarH*.5),FVector2D(BarX+BarW,Mid+BarH*.5));
        LDBroadcastPaint::Block(P,Layer,Track,LDHUDStyle::BarTrack);
        LDBroadcastPaint::Block(P,Layer+1,FBox2D(Track.Min,FVector2D(BarX+BarW*FMath::Clamp(double(Source.Share),0.,1.),Track.Max.Y)),Ink);
        LDBroadcastPaint::Text(P,Layer+1,Source.Seconds,SecondsFont,FVector2D(W,Mid),LDHUDStyle::UIText,FVector2D(1.,.5));
        Top+=RecapSourceH*S;
    }
}

void LDRecapChain::PaintTimeline(const LDUIPaint::FContext& P,const LDHUD::FDeathTimelineView& View,float Reveal)
{
    if(!View.bAvailable){return;}
    const FVector2D Size(P.Geometry.GetLocalSize());
    const int32 Layer=P.Layer;
    // Rows from the top: the control band, the heavy hits' amounts, the plot; the axis marks under it. The left margin holds
    // the band's and the reference lines' words.
    constexpr double BandH=10.,LabelRowH=17.,AxisH=20.,Left=34.;
    const double Right=Size.X-4.,LabelBottom=BandH+3.+LabelRowH,Top=LabelBottom+5.,Bottom=Size.Y-AxisH,Height=Bottom-Top;
    if(Right<=Left||Height<=0.){return;}
    const auto At=[Left,Right](float X){return Left+(Right-Left)*double(FMath::Clamp(X,0.f,1.f));};
    // How far the line has run, and the killing hit's landing after it (0 before, 1 at rest).
    const float Sweep=FMath::Clamp(Reveal/RevealSweep,0.f,1.f);
    const float Landing=FMath::Clamp((Reveal-RevealSweep)/(1.f-RevealSweep),0.f,1.f);
    const bool bRunning=Sweep<1.f;
    const double Head=At(Sweep);
    const FSlateFontInfo MarginFont=LDBroadcastPaint::FigureFont(12.f);
    // The merged control band: one row, each piece in its source's colour, no words over it.
    LDBroadcastPaint::Block(P,Layer,FBox2D(FVector2D(Left,0.),FVector2D(Right,BandH)),LDHUDStyle::BarTrack);
    for(const LDHUD::FDeathTimelineSpan& Piece:View.Band)
    {
        const double X0=At(Piece.X),X1=FMath::Max(At(Piece.X+Piece.Width),X0+2.);
        if(bRunning&&X0>=Head){continue;}
        LDBroadcastPaint::Block(P,Layer+1,FBox2D(FVector2D(X0,0.),FVector2D(bRunning?FMath::Min(X1,Head):X1,BandH)),RecapSourceInk(Piece.Seat,Piece.bCamp));
    }
    LDBroadcastPaint::Text(P,Layer,TEXT("控制"),MarginFont,FVector2D(Left-4.,BandH*.5),LDBroadcast::Grey,FVector2D(1.,.5));
    // The plot and its 100% / 50% reference lines.
    LDBroadcastPaint::Block(P,Layer,FBox2D(FVector2D(Left,Top),FVector2D(Right,Bottom)),LDInk::Light(.04f));
    for(const float Level:{1.f,.5f})
    {
        const double Y=Bottom-Height*double(Level);
        LDBroadcastPaint::Rule(P,Layer+1,FVector2D(Left,Y),FVector2D(Right,Y),LDInk::Light(.16f),1.f);
        LDBroadcastPaint::Text(P,Layer+1,Level>=1.f?FString(TEXT("100%")):FString(TEXT("50%")),MarginFont,FVector2D(Left-4.,Y),LDBroadcast::Grey,FVector2D(1.,.5));
    }
    // Health (green to red with what is left) and shield (cyan) as steps: each holds its pools until the next hit.
    for(int32 Index=0;Index<View.Steps.Num();++Index)
    {
        const LDHUD::FDeathTimelineStep& Step=View.Steps[Index];
        const double Health=FMath::Clamp(double(Step.Health),0.,1.);
        const double X0=At(Step.X),Until=View.Steps.IsValidIndex(Index+1)?At(View.Steps[Index+1].X):Right;
        if(bRunning&&X0>=Head){break;}
        const double X1=bRunning?FMath::Min(Until,Head):Until;
        const double HealthY=Bottom-Height*Health,ShieldY=FMath::Max(Top,HealthY-Height*FMath::Clamp(double(Step.Shield),0.,1.));
        const FLinearColor Life=FLinearColor::LerpUsingHSV(RecapHealthLow,RecapHealthHigh,float(Health));
        if(X1>X0)
        {
            LDBroadcastPaint::Block(P,Layer+2,FBox2D(FVector2D(X0,HealthY),FVector2D(X1,Bottom)),Life.CopyWithNewOpacity(.42f));
            if(ShieldY<HealthY)
            {
                LDBroadcastPaint::Block(P,Layer+2,FBox2D(FVector2D(X0,ShieldY),FVector2D(X1,HealthY)),LDHUDStyle::Shield.CopyWithNewOpacity(.75f));
                LDBroadcastPaint::Rule(P,Layer+3,FVector2D(X0,ShieldY),FVector2D(X1,ShieldY),LDHUDStyle::Shield,1.5f);
            }
            LDBroadcastPaint::Rule(P,Layer+4,FVector2D(X0,HealthY),FVector2D(X1,HealthY),Life,2.5f);
        }
        if(Index>0)
        {
            const double PrevY=Bottom-Height*FMath::Clamp(double(View.Steps[Index-1].Health),0.,1.);
            LDBroadcastPaint::Rule(P,Layer+4,FVector2D(X0,PrevY),FVector2D(X0,HealthY),Life,2.5f);
        }
    }
    if(bRunning){LDBroadcastPaint::Rule(P,Layer+5,FVector2D(Head,Top),FVector2D(Head,Bottom),LDBroadcast::White.CopyWithNewOpacity(.6f),2.f);}
    // The heavy hits: a diamond in the attacker's colour on the line it left, a short tick at the plot's top and its amount
    // above, skipped when it would touch the previous amount.
    const FSlateFontInfo HitFont=LDBroadcastPaint::FigureFont(14.f);
    double LabelEnd=-1e9;
    for(int32 Index=0;Index<View.Ticks.Num();++Index)
    {
        const LDHUD::FDeathTimelineTick& Tick=View.Ticks[Index];
        if(!Tick.bHeavy){continue;}
        const double X=At(Tick.X);
        const bool bKilling=Index==View.Ticks.Num()-1;
        if(bRunning&&X>Head){break;}
        if(bKilling&&Landing<=0.f){break;}
        const FLinearColor Ink=RecapSourceInk(Tick.Seat,Tick.bCamp);
        const double CurveY=View.Steps.IsValidIndex(Index+1)?Bottom-Height*FMath::Clamp(double(View.Steps[Index+1].Health),0.,1.):Bottom;
        constexpr double Radius=5.;
        // The killing hit lands from 1.6 times its size about its own point; its text keeps one rasterised size.
        const float Grow=bKilling&&Landing<1.f?FMath::Lerp(1.6f,1.f,LDTween::Ease(LDTween::ECurve::EaseOut,Landing)):1.f;
        const FGeometry Landed=P.Geometry.MakeChild(FVector2f(Size),FSlateLayoutTransform(),FSlateRenderTransform(Grow),FVector2f(float(X/Size.X),float(CurveY/Size.Y)));
        const LDUIPaint::FContext Mark(P.Elements,P.Layer,Grow==1.f?P.Geometry:Landed,P.Opacity*(Grow==1.f?1.f:FMath::Min(1.f,Landing*3.f)));
        Mark.Polygon(Layer+6,{FVector2D(X,CurveY-Radius),FVector2D(X+Radius,CurveY),FVector2D(X,CurveY+Radius),FVector2D(X-Radius,CurveY)},
            LDUIPaint::FFill::Solid(Ink));
        LDBroadcastPaint::Rule(Mark,Layer+5,FVector2D(X,Top-3.),FVector2D(X,Top+5.),Ink,2.f);
        if(Tick.Label.IsEmpty()){continue;}
        const FVector2D LabelSize=LDBroadcastPaint::Measure(Tick.Label,HitFont);
        const double LabelX=FMath::Clamp(X-LabelSize.X*.5,Left,FMath::Max(Left,Right-LabelSize.X));
        if(LabelX<LabelEnd+4.){continue;}
        LabelEnd=LabelX+LabelSize.X;
        LDBroadcastPaint::Text(Mark,Layer+6,Tick.Label,HitFont,FVector2D(LabelX,LabelBottom),Ink,FVector2D(0.,1.));
    }
    // The axis: -15秒, -10秒, -5秒 and 阵亡 (live red) only.
    LDBroadcastPaint::Rule(P,Layer+5,FVector2D(Left,Bottom),FVector2D(Right,Bottom),LDInk::Light(.3f),2.f);
    const FSlateFontInfo AxisFont=LDBroadcastPaint::FigureFont(13.f);
    for(const LDHUD::FDeathTimelineMark& Mark:View.Axis)
    {
        const double X=At(Mark.X);
        LDBroadcastPaint::Rule(P,Layer+5,FVector2D(X,Bottom),FVector2D(X,Bottom+4.),LDInk::Light(.4f),1.5f);
        const double Align=Mark.X<=0.f?0.:Mark.X>=1.f?1.:.5;
        LDBroadcastPaint::Text(P,Layer+5,Mark.Label,AxisFont,FVector2D(X,Size.Y),Mark.X>=1.f?LDBroadcast::LiveRed:LDBroadcast::Grey,FVector2D(Align,1.));
    }
}
