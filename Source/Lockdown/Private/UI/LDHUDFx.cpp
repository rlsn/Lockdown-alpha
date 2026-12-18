#include "UI/LDHUDFx.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDTween.h"
#include "UI/LDWidgets.h"

LDHudFx::FOwnAnswer LDHudFx::FOwnWatch::Observe(const FOwnSample& Now,double Seconds)
{
    FOwnAnswer Out;
    const bool bSameLife=bPrimed&&Last.Match==Now.Match&&Last.Life==Now.Life;
    if(!bPrimed||Last.Match!=Now.Match){*this=FOwnWatch();}
    if(!Now.bAlive){bWasDown=true;}
    else if(bWasDown){bWasDown=false;RespawnAt=Seconds;Out.bRespawned=true;}
    if(bSameLife&&Now.bAlive&&Last.bAlive)
    {
        if(Now.Health>=0.f&&Last.Health>=0.f)
        {
            if(Now.bStruck||Now.Health<Last.Health-.002f){HitAt=Seconds;Out.bHit=true;}
            else if(Now.Health>Last.Health+HealStep){HealAt=Seconds;}
        }
        if(Now.Shield>Last.Shield+.005f){ShieldAt=Seconds;}
        else if(Last.Shield>.002f&&Now.Shield<=.002f&&Now.bStruck)
        {BreakAt=Seconds;BreakEnd=FMath::Clamp(Last.Health+Last.Shield,0.f,1.f);}
        if(Now.Momentum>=0.f&&Last.Momentum>=0.f)
        {
            if(Now.Momentum<Last.Momentum-SpendStep){SpendAt=Seconds;SpendFrom=Last.Momentum;Out.bSpent=true;}
            else if(Now.Momentum>Last.Momentum+GainStep){GainAt=Seconds;}
        }
        if(Now.Combo>0&&Now.Combo!=Last.Combo){ComboAt=Seconds;}
    }
    Last=Now;bPrimed=true;
    return Out;
}
FString LDHudFx::FFigure::Advance(double Now)
{
    if(!bKnown){return Exact;}
    // At rest nobody advances it, so the pause before a change is not a gap that would make it jump.
    if(bRested&&Roll.LastAt>=0.){Roll.LastAt=FMath::Max(Roll.LastAt,Now-.016);}
    const double Shown=Roll.Advance(Value,Now);
    // Whole numbers are shown, so the last fraction is nothing to wait for (a body at 0 read 1 for half a second).
    if(FMath::Abs(Shown-Value)<1.){Roll.Shown=Value;}
    bRested=!Roll.IsMoving(Value);
    return !bRested?FString::Printf(TEXT("%lld"),(long long)FMath::CeilToDouble(Shown)):Exact;
}
void LDHudFx::FRollingText::Show(const FString& Next,double Now,double NotBefore)
{
    if(Next.Equals(Text,ESearchCase::CaseSensitive)){return;}
    if(Text.IsEmpty()||Next.IsEmpty()){Text=Next;Was.Reset();At=-1.;return;}
    bUp=FCString::Atod(*Next)>=FCString::Atod(*Text);
    Was=Text;Text=Next;At=FMath::Max(Now,NotBefore);
}
float LDHudFx::FRollingText::Turn(double Now) const
{
    return At<0.||Was.IsEmpty()?1.f:LDTween::Progress(Now-At,RollOverSeconds,LDTween::ECurve::EaseOut);
}
void LDHudFx::PaintRolling(const LDUIPaint::FContext& P,int32 Layer,const FRollingText& Figure,const FSlateFontInfo& Font,FVector2D At,
    const FLinearColor& Ink,FVector2D Align,double Now)
{
    const float Turn=Figure.Turn(Now);
    if(Turn>=1.f){LDBroadcastPaint::Text(P,Layer,Figure.Text,Font,At,Ink,Align);return;}
    const double Way=Figure.bUp?1.:-1.,Step=FMath::Max(12.,LDBroadcastPaint::Measure(Figure.Text,Font).Y*.8);
    LDBroadcastPaint::Text(P.WithOpacity(FMath::Square(1.f-Turn)),Layer,Figure.Was,Font,At-FVector2D(0.,Way*Step*double(Turn)),Ink,Align);
    LDBroadcastPaint::Text(P.WithOpacity(Turn),Layer,Figure.Text,Font,At+FVector2D(0.,Way*Step*double(1.f-Turn)),Ink,Align);
}
UOverlay* LDHudFx::RollingFace(UWidgetTree* Tree,UTextBlock* Text)
{
    auto* Face=Tree->ConstructWidget<UOverlay>();Face->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    // The block still gives the size and is what is read and set; only its drawing moves to the layer over it.
    Text->SetRenderOpacity(0.f);
    Face->AddChildToOverlay(Text);
    auto* Layer=Tree->ConstructWidget<ULDPaintLayer>();Layer->SetVisibility(ESlateVisibility::HitTestInvisible);
    Layer->Painter=[Weak=TWeakObjectPtr<UTextBlock>(Text),Figure=MakeShared<FRollingText>()](const LDUIPaint::FContext& P)
    {
        const UTextBlock* Block=Weak.Get();
        if(!Block){return;}
        const double Now=FPlatformTime::Seconds();
        Figure->Show(Block->GetText().ToString(),Now);
        PaintRolling(P,P.Layer,*Figure,Block->GetFont(),FVector2D(P.Geometry.GetLocalSize())*.5,Block->GetColorAndOpacity().GetSpecifiedColor(),FVector2D(.5,.5),Now);
    };
    if(auto* Over=Face->AddChildToOverlay(Layer)){Over->SetHorizontalAlignment(HAlign_Fill);Over->SetVerticalAlignment(VAlign_Fill);}
    return Face;
}
float LDHudFx::BearingOf(FVector2D Body,FVector2D From)
{
    const FVector2D Way=From-Body;
    if(Way.IsNearlyZero()){return 0.f;}
    const float Degrees=float(FMath::RadiansToDegrees(FMath::Atan2(Way.X,-Way.Y)));
    return Degrees<0.f?Degrees+360.f:Degrees;
}
void LDHudFx::PaintHitArc(const LDUIPaint::FContext& P,int32 Layer,FVector2D Body,float Bearing,double Age)
{
    if(Age<0.||Age>=HitArcSeconds){return;}
    // It lands tight on the body and drifts a little towards the one who struck as it fades.
    const float Out=LDTween::Progress(Age,HitArcSeconds,LDTween::ECurve::EaseOut),Left=1.f-LDTween::Progress(Age-.25,HitArcSeconds-.25,LDTween::ECurve::EaseIn);
    const auto Run=[&](float Radius,float Half)
    {
        TArray<FVector2D> Points;
        for(int32 Step=0;Step<=14;++Step)
        {
            const double Angle=FMath::DegreesToRadians(double(Bearing)+double(Half)*(double(Step)/7.-1.));
            Points.Add(Body+FVector2D(FMath::Sin(Angle),-FMath::Cos(Angle))*double(Radius));
        }
        return Points;
    };
    const float Radius=FMath::Lerp(84.f,98.f,Out);
    P.Stroke(Layer,Run(Radius,32.f),LDBroadcast::Ink.CopyWithNewOpacity(.6f*Left),13.f);
    P.Stroke(Layer+1,Run(Radius,30.f),LDBroadcast::LiveRed.CopyWithNewOpacity(Left),8.f);
    P.Stroke(Layer+2,Run(Radius,14.f),LDBroadcast::White.CopyWithNewOpacity(.9f*Left*(1.f-Out)),4.f);
    // A short barb at its middle points at the striker.
    const double Angle=FMath::DegreesToRadians(double(Bearing));
    const FVector2D Way(FMath::Sin(Angle),-FMath::Cos(Angle)),Side(-Way.Y,Way.X),Root=Body+Way*double(Radius+6.f);
    P.Polygon(Layer+1,{Root+Way*16.,Root-Side*11.,Root+Side*11.},LDUIPaint::FFill::Solid(LDBroadcast::LiveRed.CopyWithNewOpacity(Left)));
}
float LDHudFx::Arrive(double Age,double Duration)
{
    if(Age<0.){return 0.f;}
    if(Duration<=0.||Age>=Duration){return 1.f;}
    const float T=float(Age/Duration);
    return T<.6f?1.22f*LDTween::Ease(LDTween::ECurve::EaseOut,T/.6f):FMath::Lerp(1.22f,1.f,LDTween::Ease(LDTween::ECurve::EaseOut,(T-.6f)/.4f));
}
float LDHudFx::Settle(double Age,float From,double Duration)
{
    return Age<0.||Age>=Duration?1.f:FMath::Lerp(From,1.f,LDTween::Progress(Age,Duration,LDTween::ECurve::EaseOut));
}
float LDHudFx::LastCall(double SecondsLeft)
{
    if(SecondsLeft<=0.||SecondsLeft>=2.){return 1.f;}
    const double Hz=SecondsLeft<1.?4.:2.;
    return .62f+.38f*float(FMath::Cos(SecondsLeft*Hz*UE_DOUBLE_TWO_PI));
}
FBox2D LDHudFx::Scaled(const FBox2D& Box,float Scale)
{
    const FVector2D Half=Box.GetExtent()*double(Scale);
    return FBox2D(Box.GetCenter()-Half,Box.GetCenter()+Half);
}
void LDHudFx::Shards(const LDUIPaint::FContext& P,int32 Layer,FVector2D At,const FLinearColor& Ink,double Age,double Duration)
{
    if(Age<0.||Age>=Duration){return;}
    const float T=float(Age/Duration),Out=LDTween::Ease(LDTween::ECurve::EaseOut,T);
    static const FVector2D Ways[]={{-46.,-30.},{-20.,-44.},{12.,-40.},{40.,-26.},{30.,-6.},{-34.,-8.}};
    int32 Index=0;
    for(const FVector2D& Way:Ways)
    {
        const FVector2D C=At+Way*double(Out)+FVector2D(0.,46.*double(T)*double(T));
        const double Spin=double(Index)*1.1+double(T)*5.,Size=7.-double(Index%3)*1.6;
        const FVector2D A(FMath::Cos(Spin)*Size,FMath::Sin(Spin)*Size);
        P.Polygon(Layer,{C+A,C+FVector2D(-A.Y,A.X)*.7,C-A*.6},LDUIPaint::FFill::Solid(Ink.CopyWithNewOpacity(Ink.A*(1.f-T))));
        ++Index;
    }
}
