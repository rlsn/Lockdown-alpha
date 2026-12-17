#include "UI/LDHUDFx.h"
#include "UI/LDTween.h"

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
