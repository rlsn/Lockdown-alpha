#include "UI/LDFxPaint.h"
#include "Rendering/DrawElements.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"

namespace
{
    // The quad between From and To (units along the box's middle), leaning with the box.
    TArray<FVector2D> FxStrip(const FBox2D& Box,double From,double To,bool bLean)
    {
        const double Half=bLean?LDBroadcastPaint::Lean(float(Box.GetSize().Y))*.5:0.;
        return {FVector2D(From+Half,Box.Min.Y),FVector2D(To+Half,Box.Min.Y),FVector2D(To-Half,Box.Max.Y),FVector2D(From-Half,Box.Max.Y)};
    }
    // Ink fading from FromA to ToA between two places, cut to the box.
    void FxRamp(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,double From,double To,float FromA,float ToA,const FLinearColor& Ink,bool bLean)
    {
        const double A=FMath::Max(From,Box.Min.X),B=FMath::Min(To,Box.Max.X);
        if(B-A<.5||To<=From){return;}
        const auto Alpha=[&](double X){return Ink.A*FMath::Lerp(FromA,ToA,float((X-From)/(To-From)));};
        P.Polygon(Layer,FxStrip(Box,A,B,bLean),
            LDUIPaint::FFill::Linear(90.f,{{0.f,Ink.CopyWithNewOpacity(Alpha(A))},{1.f,Ink.CopyWithNewOpacity(Alpha(B))}}));
    }
}
void LDFx::Band(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float At,float HalfWidth,const FLinearColor& Ink,bool bLean)
{
    if(Ink.A<=0.f||HalfWidth<=0.f||Box.GetSize().X<=1.||Box.GetSize().Y<=1.){return;}
    const double X=FMath::Lerp(Box.Min.X,Box.Max.X,double(At));
    FxRamp(P,Layer,Box,X-HalfWidth,X,0.f,1.f,Ink,bLean);
    FxRamp(P,Layer,Box,X,X+HalfWidth,1.f,0.f,Ink,bLean);
}
void LDFx::Gloss(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Fill,double Time,bool bLean,float Strength)
{
    const FVector2D Size=Fill.GetSize();
    if(Size.X<=1.||Size.Y<=1.||Strength<=0.f){return;}
    P.Polygon(Layer,FxStrip(Fill,Fill.Min.X,Fill.Max.X,bLean),LDUIPaint::FFill::Linear(180.f,
        {{0.f,FLinearColor(1,1,1,.38f*Strength)},{.5f,FLinearColor(1,1,1,.04f*Strength)},{.5f,FLinearColor(0,0,0,.02f*Strength)},
            {1.f,FLinearColor(0,0,0,.30f*Strength)}}));
    // Bands keep one spacing and speed whatever the fill's length, so a falling bar does not slow its light down.
    constexpr double Spacing=120.,Speed=52.;
    for(double X=FMath::Fmod(Time*Speed,Spacing)-Spacing*.5;X<Size.X+Spacing*.5;X+=Spacing)
    {Band(P,Layer,Fill,float(X/Size.X),26.f,FLinearColor(1,1,1,.20f*Strength),bLean);}
}
void LDFx::Sheen(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,double Age,const FLinearColor& Ink,double Duration,bool bLean)
{
    if(Age<0.||Age>=Duration){return;}
    const float Width=FMath::Max(10.f,float(Box.GetSize().X)*.28f);
    const float Reach=Width/FMath::Max(1.f,float(Box.GetSize().X));
    Band(P,Layer,Box,FMath::Lerp(-Reach,1.f+Reach,LDTween::Progress(Age,Duration,LDTween::ECurve::EaseOut)),Width,Ink,bLean);
}
void LDFx::Burst(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,const FLinearColor& Ink,double Age,float Scale,double Duration,float Width,bool bRound)
{
    if(Age<0.||Age>=Duration){return;}
    const float T=LDTween::Progress(Age,Duration,LDTween::ECurve::EaseOut);
    const FVector2D Centre=Box.GetCenter(),Half=Box.GetExtent()*double(FMath::Lerp(1.f,Scale,T));
    const FBox2D Now(Centre-Half,Centre+Half);
    const LDUIPaint::EShape Form=bRound?LDUIPaint::EShape::Circle:LDUIPaint::EShape::Rounded;
    const FLinearColor Colour=Ink.CopyWithNewOpacity(Ink.A*(1.f-T));
    P.Edge(Layer,Form,Now,0.f,Colour,Width);
    P.Edge(Layer,Form,LDUIPaint::Grow(Now,Width*1.6f),0.f,Colour.CopyWithNewOpacity(Colour.A*.35f),Width*1.6f);
}
void LDFx::Cut(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Fraction,double Age,double Duration)
{
    if(Age<0.||Age>=Duration){return;}
    const float A=1.f-LDTween::Progress(Age,Duration,LDTween::ECurve::EaseOut);
    const double X=FMath::Lerp(Box.Min.X,Box.Max.X,double(FMath::Clamp(Fraction,0.f,1.f)));
    const FBox2D Tall(FVector2D(X-12.,Box.Min.Y-2.),FVector2D(X+12.,Box.Max.Y+2.));
    Band(P,Layer,Tall,.5f,12.f,FLinearColor(1,1,1,.7f*A));
    const double Half=LDBroadcastPaint::Lean(float(Box.GetSize().Y))*.5;
    P.Line(Layer,FVector2D(X+Half,Box.Min.Y-3.),FVector2D(X-Half,Box.Max.Y+3.),FLinearColor(1,1,1,A),3.f);
}
void LDFx::Hand(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Fraction,const FLinearColor& Ink)
{
    const double Angle=double(Fraction)*UE_DOUBLE_TWO_PI;
    const FVector2D Way(FMath::Sin(Angle),-FMath::Cos(Angle)),Half=Box.GetExtent();
    const double Reach=FMath::Min(Half.X/FMath::Max(1e-4,FMath::Abs(Way.X)),Half.Y/FMath::Max(1e-4,FMath::Abs(Way.Y)));
    const FVector2D From=Box.GetCenter(),To=From+Way*Reach;
    const FLinearColor Core=FMath::Lerp(Ink,FLinearColor::White,.55f);
    P.Line(Layer,From,To,Ink.CopyWithNewOpacity(Ink.A*.10f),12.f,Ink.CopyWithNewOpacity(Ink.A*.30f));
    P.Line(Layer,From,To,Ink.CopyWithNewOpacity(Ink.A*.25f),6.f,Ink.CopyWithNewOpacity(Ink.A*.55f));
    P.Line(Layer,From,To,Core.CopyWithNewOpacity(Ink.A*.4f),2.5f,Core.CopyWithNewOpacity(Ink.A));
}
void LDFx::FrameProgress(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Fraction,const FLinearColor& Ink,float Width)
{
    const FBox2D In=LDUIPaint::Grow(Box,-Width*.5f);
    const FVector2D Size=In.GetSize();
    if(Size.X<=0.||Size.Y<=0.){return;}
    const FVector2D Top(In.GetCenter().X,In.Min.Y);
    const FVector2D Path[]={Top,FVector2D(In.Max.X,In.Min.Y),In.Max,FVector2D(In.Min.X,In.Max.Y),In.Min,Top};
    double Left=(Size.X+Size.Y)*2.*double(FMath::Clamp(Fraction,0.f,1.f));
    for(int32 Index=0;Index+1<int32(UE_ARRAY_COUNT(Path))&&Left>.5;++Index)
    {
        const double Length=FVector2D::Distance(Path[Index],Path[Index+1]),Take=FMath::Min(Length,Left);
        P.Line(Layer,Path[Index],FMath::Lerp(Path[Index],Path[Index+1],Take/Length),Ink,Width);
        Left-=Take;
    }
}
void LDFx::Brackets(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Gap,const FLinearColor& Ink,float Arm,float Width)
{
    const FBox2D Out=LDUIPaint::Grow(Box,Gap);
    for(int32 Corner=0;Corner<4;++Corner)
    {
        const bool bRight=(Corner&1)!=0,bDown=(Corner&2)!=0;
        const FVector2D At(bRight?Out.Max.X:Out.Min.X,bDown?Out.Max.Y:Out.Min.Y);
        const FVector2D Across=At+FVector2D(bRight?-Arm:Arm,0.),Along=At+FVector2D(0.,bDown?-Arm:Arm);
        // A dark line under each arm keeps it readable on bright ground.
        const FLinearColor Under=LDBroadcast::Ink.CopyWithNewOpacity(.6f*Ink.A);
        P.Line(Layer,At,Across,Under,Width+2.f);P.Line(Layer,At,Along,Under,Width+2.f);
        P.Line(Layer+1,At,Across,Ink,Width);P.Line(Layer+1,At,Along,Ink,Width);
    }
}
void LDFx::Vignette(const LDUIPaint::FContext& P,int32 Layer,const FVector2D& Size,const FLinearColor& Ink)
{LDUIPaint::Vignette(P.Elements,Layer,P.Geometry,Size,P.Fade(Ink));}
float LDFx::Heartbeat(double Time,double Period)
{
    const double At=FMath::Fmod(FMath::Max(0.,Time),Period);
    const double Second=At>.24?.7*FMath::Exp(-(At-.24)*8.):0.;
    return float(FMath::Min(1.,FMath::Exp(-At*8.)+Second));
}
void LDFx::Orb(const LDUIPaint::FContext& P,int32 Layer,FVector2D At,const FLinearColor& Ink,float Radius)
{
    const FBox2D Core(At-FVector2D(Radius,Radius),At+FVector2D(Radius,Radius));
    P.Halo(Layer,LDUIPaint::EShape::Circle,Core,Radius,Ink.CopyWithNewOpacity(Ink.A*.6f),Radius*2.4f);
    P.Shape(Layer+1,LDUIPaint::EShape::Circle,Core,Radius,LDUIPaint::FFill::Solid(FMath::Lerp(Ink,FLinearColor::White,.6f).CopyWithNewOpacity(Ink.A)));
}
FVector2D LDFx::Flight(FVector2D From,FVector2D To,float T,float Lift,float Side)
{
    const double K=FMath::Clamp(T,0.f,1.f);
    const FVector2D Bend=(From+To)*.5+FVector2D(Side,-Lift);
    return FMath::Lerp(FMath::Lerp(From,Bend,K),FMath::Lerp(Bend,To,K),K);
}
void LDFx::Waiting(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,double Time)
{
    LDBroadcastPaint::Block(P,Layer,Box,LDBroadcast::White.CopyWithNewOpacity(.07f));
    Band(P,Layer,Box,float(FMath::Fmod(Time,1.6)/1.6)*1.6f-.3f,FMath::Max(30.f,float(Box.GetSize().X)*.25f),FLinearColor(1,1,1,.10f),false);
}
void LDFx::Blur(const LDUIPaint::FContext& P,int32 Layer,const FVector2D& Size,float Strength)
{
    Strength*=P.Opacity;
    if(Strength<=.05f||Size.X<=0.||Size.Y<=0.){return;}
    // The kernel SBackgroundBlur picks for its strength, always on a half-size target.
    const FSlateRect Bounds=P.Geometry.GetRenderBoundingRect();
    const int32 Width=FMath::DivideAndRoundUp(FMath::RoundToInt32(Bounds.GetSize().X),2),Height=FMath::DivideAndRoundUp(FMath::RoundToInt32(Bounds.GetSize().Y),2);
    if(Width<=0||Height<=0){return;}
    const int32 Kernel=FMath::Clamp((FMath::RoundToInt32(Strength*3.f)/2)|1,3,63);
    const FPaintGeometry Area(Bounds.GetTopLeft(),Bounds.GetSize(),P.Geometry.GetAccumulatedLayoutTransform().GetScale());
    P.Elements.PushClip(FSlateClippingZone(P.Geometry));
    FSlateDrawElement::MakePostProcessBlur(P.Elements,Layer,Area,FVector4f(float(Kernel),FMath::Max(.5f,Strength)*.5f,float(Width),float(Height)),2);
    P.Elements.PopClip();
}
