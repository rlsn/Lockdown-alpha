#include "UI/LDUIPaint.h"
#include "Algo/Reverse.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDFxPaint.h"
#include "UI/LDHUDStyle.h"

namespace
{
    constexpr int32 PaintArcPoints=9;
    constexpr int32 PaintEdgePoints=4;

    FColor PaintSrgb(const FLinearColor& Color){return Color.ToFColor(true);}
    FLinearColor PaintLerp(const FLinearColor& A,const FLinearColor& B,float T)
    {
        // Like the design source, gradients blend the encoded (sRGB) channels.
        const FColor X=PaintSrgb(A),Y=PaintSrgb(B);
        const auto Mix=[T](uint8 P,uint8 Q){return uint8(FMath::Clamp(FMath::RoundToInt(FMath::Lerp(float(P),float(Q),T)),0,255));};
        FLinearColor Out=FLinearColor::FromSRGBColor(FColor(Mix(X.R,Y.R),Mix(X.G,Y.G),Mix(X.B,Y.B),255));
        Out.A=FMath::Lerp(A.A,B.A,T);
        return Out;
    }
    // Inserts Count points evenly on every edge, so two outlines of the same shape always pair up point for point.
    TArray<FVector2D> PaintSubdivide(const TArray<FVector2D>& Corners,int32 Count)
    {
        TArray<FVector2D> Out;
        for(int32 Index=0;Index<Corners.Num();++Index)
        {
            const FVector2D From=Corners[Index],To=Corners[(Index+1)%Corners.Num()];
            for(int32 Step=0;Step<Count;++Step){Out.Add(FMath::Lerp(From,To,double(Step)/double(Count)));}
        }
        return Out;
    }
    FVector2D PaintCentre(const TArray<FVector2D>& Points)
    {
        FVector2D Sum=FVector2D::ZeroVector;
        for(const FVector2D& Point:Points){Sum+=Point;}
        return Points.IsEmpty()?Sum:Sum/double(Points.Num());
    }
    // The outward normal at each point of a convex outline.
    TArray<FVector2D> PaintNormals(const TArray<FVector2D>& Points)
    {
        TArray<FVector2D> Out;Out.SetNum(Points.Num());
        const FVector2D Centre=PaintCentre(Points);
        for(int32 Index=0;Index<Points.Num();++Index)
        {
            const FVector2D Prev=Points[(Index+Points.Num()-1)%Points.Num()],Next=Points[(Index+1)%Points.Num()];
            const FVector2D Tangent=(Next-Prev).GetSafeNormal();
            FVector2D Normal(Tangent.Y,-Tangent.X);
            if(FVector2D::DotProduct(Normal,Points[Index]-Centre)<0.){Normal=-Normal;}
            Out[Index]=Normal.IsNearlyZero()?(Points[Index]-Centre).GetSafeNormal():Normal;
        }
        return Out;
    }
    // A primitive's vertices and indices. Each primitive is built and drawn before the next one starts (game thread), so
    // they share one scratch pair that keeps its capacity; MakeCustomVerts copies what it is given.
    TArray<FSlateVertex>& PaintScratchVertices(){static TArray<FSlateVertex> Scratch;return Scratch;}
    TArray<SlateIndex>& PaintScratchIndices(){static TArray<SlateIndex> Scratch;return Scratch;}
    struct FPaintMesh
    {
        TArray<FSlateVertex>& Vertices;
        TArray<SlateIndex>& Indices;
        const FSlateRenderTransform* Transform=nullptr;
        FPaintMesh():Vertices(PaintScratchVertices()),Indices(PaintScratchIndices()){Vertices.Reset();Indices.Reset();}
        int32 Add(FVector2D At,const FLinearColor& Color,FVector2D UV=FVector2D(.5,.5))
        {
            Vertices.Add(FSlateVertex::Make(*Transform,FVector2f(At),FVector2f(UV),PaintSrgb(Color)));
            return Vertices.Num()-1;
        }
        void Tri(int32 A,int32 B,int32 C){Indices.Add(SlateIndex(A));Indices.Add(SlateIndex(B));Indices.Add(SlateIndex(C));}
        void Quad(int32 A,int32 B,int32 C,int32 D){Tri(A,B,C);Tri(A,C,D);}
        void Draw(FSlateWindowElementList& Elements,int32 Layer,const FSlateResourceHandle& Handle)
        {
            if(Indices.IsEmpty()){return;}
            FSlateDrawElement::MakeCustomVerts(Elements,Layer,Handle,Vertices,Indices,nullptr,0,0);
        }
    };
    // One local unit is Geometry.Scale pixels; the feather is a pixel wide.
    float PaintPixel(const FGeometry& Geometry){return 1.f/FMath::Max(.1f,Geometry.Scale);}

    // A fan from the centre to the outline, with a feathered rim; colour and UV come per point.
    void PaintFan(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,const TArray<FVector2D>& Points,
        TFunctionRef<FLinearColor(FVector2D)> Color,TFunctionRef<FVector2D(FVector2D)> UV,const FSlateResourceHandle& Handle)
    {
        if(Points.Num()<3){return;}
        FPaintMesh Mesh;Mesh.Transform=&Geometry.GetAccumulatedRenderTransform();
        const FVector2D Centre=PaintCentre(Points);
        const int32 Hub=Mesh.Add(Centre,Color(Centre),UV(Centre));
        const TArray<FVector2D> Normals=PaintNormals(Points);
        const float Pixel=PaintPixel(Geometry);
        const int32 N=Points.Num();
        TArray<int32,TInlineAllocator<64>> Inner,Outer;
        for(int32 Index=0;Index<N;++Index)
        {
            const FVector2D At=Points[Index]-Normals[Index]*(Pixel*.5f);
            Inner.Add(Mesh.Add(At,Color(Points[Index]),UV(At)));
            const FVector2D Out=Points[Index]+Normals[Index]*(Pixel*.5f);
            Outer.Add(Mesh.Add(Out,Color(Points[Index]).CopyWithNewOpacity(0.f),UV(Out)));
        }
        for(int32 Index=0;Index<N;++Index)
        {
            const int32 Next=(Index+1)%N;
            Mesh.Tri(Hub,Inner[Index],Inner[Next]);
            Mesh.Quad(Inner[Index],Outer[Index],Outer[Next],Inner[Next]);
        }
        Mesh.Draw(Elements,Layer,Handle);
    }
    // The band between two outlines that pair up point for point, coloured per outline.
    void PaintBand(FPaintMesh& Mesh,const TArray<FVector2D>& A,const FLinearColor& ColorA,const TArray<FVector2D>& B,const FLinearColor& ColorB)
    {
        const int32 N=FMath::Min(A.Num(),B.Num());
        TArray<int32> First,Second;
        for(int32 Index=0;Index<N;++Index){First.Add(Mesh.Add(A[Index],ColorA));Second.Add(Mesh.Add(B[Index],ColorB));}
        for(int32 Index=0;Index<N;++Index)
        {
            const int32 Next=(Index+1)%N;
            Mesh.Quad(First[Index],Second[Index],Second[Next],First[Next]);
        }
    }
    float PaintFillT(const LDUIPaint::FFill& Fill,const FBox2D& Box,FVector2D At)
    {
        const FVector2D Centre=Box.GetCenter(),Size=Box.GetSize();
        if(Fill.bConic)
        {
            const FVector2D D=At-Centre;
            const float Degrees=FMath::RadiansToDegrees(FMath::Atan2(float(D.X),float(-D.Y)));
            return FMath::Fmod(Degrees-Fill.Angle+720.f,360.f)/360.f;
        }
        const float Radians=FMath::DegreesToRadians(Fill.Angle);
        const FVector2D Direction(FMath::Sin(Radians),-FMath::Cos(Radians));
        const float Length=FMath::Abs(float(Size.X)*FMath::Sin(Radians))+FMath::Abs(float(Size.Y)*FMath::Cos(Radians));
        return Length>0.f?.5f+float(FVector2D::DotProduct(At-Centre,Direction))/Length:.5f;
    }
}

FSlateResourceHandle LDUIPaint::TextureHandle(UTexture2D* Texture)
{
    if(!FSlateApplication::IsInitialized()){return FSlateResourceHandle();}
    FSlateRenderer* Renderer=FSlateApplication::Get().GetRenderer();
    if(!Renderer){return FSlateResourceHandle();}
    if(!Texture){return Renderer->GetResourceHandle(*FCoreStyle::Get().GetBrush(TEXT("GenericWhiteBox")));}
    // One brush per texture for the life of the process: the handle refers to it.
    static TMap<TWeakObjectPtr<UTexture2D>,TSharedPtr<FSlateBrush>> Brushes;
    TSharedPtr<FSlateBrush>& Brush=Brushes.FindOrAdd(Texture);
    if(!Brush.IsValid())
    {
        Brush=MakeShared<FSlateBrush>();Brush->SetResourceObject(Texture);Brush->DrawAs=ESlateBrushDrawType::Image;
        Brush->ImageSize=FVector2D(Texture->GetSizeX(),Texture->GetSizeY());
    }
    return Renderer->GetResourceHandle(*Brush);
}

FLinearColor LDUIPaint::FFill::At(float T) const
{
    if(Stops.IsEmpty()){return FLinearColor::Transparent;}
    T=FMath::Clamp(T,0.f,1.f);
    if(T<=Stops[0].At){return Stops[0].Color;}
    for(int32 Index=1;Index<Stops.Num();++Index)
    {
        if(T<=Stops[Index].At)
        {
            const float Span=Stops[Index].At-Stops[Index-1].At;
            return PaintLerp(Stops[Index-1].Color,Stops[Index].Color,Span>0.f?(T-Stops[Index-1].At)/Span:1.f);
        }
    }
    return Stops.Last().Color;
}

FBox2D LDUIPaint::Grow(const FBox2D& Box,float By){return FBox2D(Box.Min-FVector2D(By,By),Box.Max+FVector2D(By,By));}

TArray<FVector2D> LDUIPaint::Ring(EShape Shape,const FBox2D& Box,float Radius)
{
    TArray<FVector2D> Points;
    const FVector2D Min=Box.Min,Max=Box.Max,Centre=Box.GetCenter(),Half=Box.GetExtent();
    if(Shape==EShape::Circle)
    {
        constexpr int32 Segments=48;
        for(int32 Index=0;Index<Segments;++Index)
        {
            const float Angle=2.f*PI*float(Index)/float(Segments)-PI*.5f;
            Points.Add(Centre+FVector2D(FMath::Cos(Angle)*Half.X,FMath::Sin(Angle)*Half.Y));
        }
        return Points;
    }
    if(Shape==EShape::Octagon)
    {
        const double C=FMath::Min(Box.GetSize().X,Box.GetSize().Y)*.22;
        return PaintSubdivide({FVector2D(Min.X+C,Min.Y),FVector2D(Max.X-C,Min.Y),FVector2D(Max.X,Min.Y+C),FVector2D(Max.X,Max.Y-C),FVector2D(Max.X-C,Max.Y),
            FVector2D(Min.X+C,Max.Y),FVector2D(Min.X,Max.Y-C),FVector2D(Min.X,Min.Y+C)},PaintEdgePoints);
    }
    if(Shape==EShape::Diamond)
    {
        return PaintSubdivide({FVector2D(Centre.X,Min.Y),FVector2D(Max.X,Centre.Y),FVector2D(Centre.X,Max.Y),FVector2D(Min.X,Centre.Y)},PaintEdgePoints);
    }
    if(Shape==EShape::Hexagon)
    {
        const double C=Half.X*.5;
        return PaintSubdivide({FVector2D(Min.X+C,Min.Y),FVector2D(Max.X-C,Min.Y),FVector2D(Max.X,Centre.Y),FVector2D(Max.X-C,Max.Y),
            FVector2D(Min.X+C,Max.Y),FVector2D(Min.X,Centre.Y)},PaintEdgePoints);
    }
    const double R=FMath::Clamp(double(Radius),0.,FMath::Min(Half.X,Half.Y));
    const FVector2D Corners[]={FVector2D(Max.X-R,Min.Y+R),FVector2D(Max.X-R,Max.Y-R),FVector2D(Min.X+R,Max.Y-R),FVector2D(Min.X+R,Min.Y+R)};
    for(int32 Corner=0;Corner<4;++Corner)
    {
        const float Start=-PI*.5f+PI*.5f*float(Corner);
        for(int32 Step=0;Step<PaintArcPoints;++Step)
        {
            const float Angle=Start+PI*.5f*float(Step)/float(PaintArcPoints-1);
            Points.Add(Corners[Corner]+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*R);
        }
        // The straight edge to the next corner, so a long side still carries its gradient.
        const FVector2D From=Points.Last();
        const int32 NextCorner=(Corner+1)%4;
        const float NextAngle=-PI*.5f+PI*.5f*float(NextCorner);
        const FVector2D To=Corners[NextCorner]+FVector2D(FMath::Cos(NextAngle),FMath::Sin(NextAngle))*R;
        for(int32 Step=1;Step<PaintEdgePoints;++Step){Points.Add(FMath::Lerp(From,To,double(Step)/double(PaintEdgePoints)));}
    }
    return Points;
}

void LDUIPaint::Polygon(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,const TArray<FVector2D>& Points,const FFill& Fill,float Opacity)
{
    if(Fill.IsEmpty()||Points.Num()<3||Opacity<=0.f){return;}
    FBox2D Bounds(ForceInit);for(const FVector2D& Point:Points){Bounds+=Point;}
    PaintFan(Elements,Layer,Geometry,Points,[&](FVector2D At){FLinearColor C=Fill.At(PaintFillT(Fill,Bounds,At));C.A*=Opacity;return C;},
        [](FVector2D){return FVector2D(.5,.5);},LDUIPaint::TextureHandle(nullptr));
}

void LDUIPaint::Shape(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,EShape Shape,const FBox2D& Box,float Radius,const FFill& Fill,float Opacity)
{
    if(Fill.IsEmpty()||Opacity<=0.f||Box.GetSize().X<=0.||Box.GetSize().Y<=0.){return;}
    const float Angle=FMath::Fmod(Fill.Angle+360.f,360.f);
    const bool bAxis=!Fill.bConic&&(FMath::IsNearlyEqual(Angle,180.f)||FMath::IsNearlyEqual(Angle,90.f)||FMath::IsNearlyEqual(Angle,0.f)||FMath::IsNearlyEqual(Angle,270.f));
    if(Shape==EShape::Rounded&&bAxis)
    {
        // Slate's own gradient: exact stops and antialiased rounded corners.
        const bool bAcross=FMath::IsNearlyEqual(Angle,90.f)||FMath::IsNearlyEqual(Angle,270.f);
        const bool bReverse=FMath::IsNearlyEqual(Angle,0.f)||FMath::IsNearlyEqual(Angle,270.f);
        const FVector2D Size=Box.GetSize();
        TArray<FSlateGradientStop> Stops;
        for(const FStop& Stop:Fill.Stops)
        {
            const double At=bReverse?1.-Stop.At:Stop.At;
            FLinearColor Color=Stop.Color;Color.A*=Opacity;
            Stops.Add(FSlateGradientStop(bAcross?FVector2D(Size.X*At,0.):FVector2D(0.,Size.Y*At),Color));
        }
        if(bReverse){Algo::Reverse(Stops);}
        const float R=FMath::Clamp(Radius,0.f,float(FMath::Min(Size.X,Size.Y))*.5f);
        FSlateDrawElement::MakeGradient(Elements,Layer,Geometry.ToPaintGeometry(Size,FSlateLayoutTransform(Box.Min)),Stops,
            bAcross?Orient_Vertical:Orient_Horizontal,ESlateDrawEffect::None,FVector4f(R,R,R,R));
        return;
    }
    PaintFan(Elements,Layer,Geometry,Ring(Shape,Box,Radius),[&](FVector2D At){FLinearColor C=Fill.At(PaintFillT(Fill,Box,At));C.A*=Opacity;return C;},
        [](FVector2D){return FVector2D(.5,.5);},LDUIPaint::TextureHandle(nullptr));
}

void LDUIPaint::Edge(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,EShape Shape,const FBox2D& Box,float Radius,const FLinearColor& Color,float Width)
{
    if(Width<=0.f||Color.A<=0.f){return;}
    const float Pixel=PaintPixel(Geometry);
    const TArray<FVector2D> Outside=Ring(Shape,Grow(Box,Pixel*.5f),Radius+Pixel*.5f);
    const TArray<FVector2D> Outer=Ring(Shape,Box,Radius);
    const TArray<FVector2D> Inner=Ring(Shape,Grow(Box,-Width),FMath::Max(0.f,Radius-Width));
    const TArray<FVector2D> Inside=Ring(Shape,Grow(Box,-Width-Pixel*.5f),FMath::Max(0.f,Radius-Width-Pixel*.5f));
    FPaintMesh Mesh;Mesh.Transform=&Geometry.GetAccumulatedRenderTransform();
    PaintBand(Mesh,Outside,Color.CopyWithNewOpacity(0.f),Outer,Color);
    PaintBand(Mesh,Outer,Color,Inner,Color);
    PaintBand(Mesh,Inner,Color,Inside,Color.CopyWithNewOpacity(0.f));
    Mesh.Draw(Elements,Layer,LDUIPaint::TextureHandle(nullptr));
}

void LDUIPaint::Halo(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,EShape Shape,const FBox2D& Box,float Radius,const FLinearColor& Color,float Reach,FVector2D Offset)
{
    if(Reach<=0.f||Color.A<=0.f){return;}
    const FBox2D Core(Box.Min+Offset,Box.Max+Offset);
    // A blur's falloff in four rings; the core under the shape is filled so a translucent surface still sits on its shadow.
    constexpr float Steps[]={0.f,.22f,.5f,1.f};
    constexpr float Alphas[]={1.f,.55f,.18f,0.f};
    FPaintMesh Mesh;Mesh.Transform=&Geometry.GetAccumulatedRenderTransform();
    TArray<TArray<FVector2D>> Rings;
    for(const float Step:Steps){Rings.Add(Ring(Shape,Grow(Core,Reach*Step),Radius+Reach*Step));}
    for(int32 Index=0;Index+1<Rings.Num();++Index)
    {PaintBand(Mesh,Rings[Index],Color.CopyWithNewOpacity(Color.A*Alphas[Index]),Rings[Index+1],Color.CopyWithNewOpacity(Color.A*Alphas[Index+1]));}
    const int32 Hub=Mesh.Add(Core.GetCenter(),Color);
    TArray<int32> Rim;for(const FVector2D& Point:Rings[0]){Rim.Add(Mesh.Add(Point,Color));}
    for(int32 Index=0;Index<Rim.Num();++Index){Mesh.Tri(Hub,Rim[Index],Rim[(Index+1)%Rim.Num()]);}
    Mesh.Draw(Elements,Layer,LDUIPaint::TextureHandle(nullptr));
}

void LDUIPaint::InnerHalo(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,EShape Shape,const FBox2D& Box,float Radius,const FLinearColor& Color,float Reach)
{
    if(Reach<=0.f||Color.A<=0.f){return;}
    const float Most=float(FMath::Min(Box.GetSize().X,Box.GetSize().Y))*.5f-1.f;
    const float Depth=FMath::Min(Reach,Most);
    const TArray<FVector2D> Mid=Ring(Shape,Grow(Box,-Depth*.4f),FMath::Max(0.f,Radius-Depth*.4f));
    FPaintMesh Mesh;Mesh.Transform=&Geometry.GetAccumulatedRenderTransform();
    PaintBand(Mesh,Ring(Shape,Box,Radius),Color,Mid,Color.CopyWithNewOpacity(Color.A*.35f));
    PaintBand(Mesh,Mid,Color.CopyWithNewOpacity(Color.A*.35f),Ring(Shape,Grow(Box,-Depth),FMath::Max(0.f,Radius-Depth)),Color.CopyWithNewOpacity(0.f));
    Mesh.Draw(Elements,Layer,LDUIPaint::TextureHandle(nullptr));
}

void LDUIPaint::Vignette(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,const FVector2D& Size,const FLinearColor& Color)
{
    if(Color.A<=0.f||Size.X<=0.||Size.Y<=0.){return;}
    // Ellipses that pass the screen's corners at 1; the part beyond the edges falls outside the window.
    constexpr float Steps[]={.56f,.70f,.82f,1.04f};
    constexpr float Alphas[]={0.f,.14f,.42f,1.f};
    const auto Oval=[&Size](float Step)
    {
        const FVector2D Half(Size.X*.72*Step,Size.Y*.66*Step);
        return Ring(EShape::Circle,FBox2D(Size*.5-Half,Size*.5+Half),0.f);
    };
    FPaintMesh Mesh;Mesh.Transform=&Geometry.GetAccumulatedRenderTransform();
    for(int32 Index=0;Index+1<int32(UE_ARRAY_COUNT(Steps));++Index)
    {PaintBand(Mesh,Oval(Steps[Index]),Color.CopyWithNewOpacity(Color.A*Alphas[Index]),Oval(Steps[Index+1]),Color.CopyWithNewOpacity(Color.A*Alphas[Index+1]));}
    Mesh.Draw(Elements,Layer,LDUIPaint::TextureHandle(nullptr));
}

void LDUIPaint::Picture(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,EShape Shape,const FBox2D& Box,float Radius,UTexture2D* Texture,const FLinearColor& Tint)
{
    PicturePolygon(Elements,Layer,Geometry,Ring(Shape,Box,Radius),Box,Texture,Tint);
}

void LDUIPaint::PicturePolygon(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,const TArray<FVector2D>& Points,const FBox2D& Box,UTexture2D* Texture,const FLinearColor& Tint)
{
    if(!Texture||Tint.A<=0.f){return;}
    const FVector2D Size=Box.GetSize();
    if(Size.X<=0.||Size.Y<=0.){return;}
    // Cover: the texture's shorter side fills the box, the longer one is cropped evenly.
    const double Aspect=double(Texture->GetSizeX())/FMath::Max(1.,double(Texture->GetSizeY()));
    const double BoxAspect=Size.X/Size.Y;
    FVector2D Span(1,1);
    if(Aspect>BoxAspect){Span.X=BoxAspect/Aspect;}else{Span.Y=Aspect/BoxAspect;}
    const FVector2D Start=(FVector2D(1,1)-Span)*.5;
    PaintFan(Elements,Layer,Geometry,Points,[&](FVector2D){return Tint;},
        [&](FVector2D At){const FVector2D Unit=(At-Box.Min)/Size;return Start+Unit*Span;},LDUIPaint::TextureHandle(Texture));
}

void LDUIPaint::Line(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,FVector2D From,FVector2D To,const FLinearColor& Color,float Width,const FLinearColor& EndColor)
{
    const FVector2D Along=(To-From).GetSafeNormal();
    if(Along.IsNearlyZero()){return;}
    const FLinearColor End=EndColor.A<0.f?Color:EndColor;
    const FVector2D Side(-Along.Y,Along.X);
    const float Pixel=PaintPixel(Geometry);
    const float Half=Width*.5f;
    FPaintMesh Mesh;Mesh.Transform=&Geometry.GetAccumulatedRenderTransform();
    const int32 A0=Mesh.Add(From-Side*(Half+Pixel*.5f),Color.CopyWithNewOpacity(0.f)),A1=Mesh.Add(From-Side*Half,Color),A2=Mesh.Add(From+Side*Half,Color),
        A3=Mesh.Add(From+Side*(Half+Pixel*.5f),Color.CopyWithNewOpacity(0.f));
    const int32 B0=Mesh.Add(To-Side*(Half+Pixel*.5f),End.CopyWithNewOpacity(0.f)),B1=Mesh.Add(To-Side*Half,End),B2=Mesh.Add(To+Side*Half,End),
        B3=Mesh.Add(To+Side*(Half+Pixel*.5f),End.CopyWithNewOpacity(0.f));
    Mesh.Quad(A0,B0,B1,A1);Mesh.Quad(A1,B1,B2,A2);Mesh.Quad(A2,B2,B3,A3);
    Mesh.Draw(Elements,Layer,LDUIPaint::TextureHandle(nullptr));
}

void LDUIPaint::DashedEdge(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,EShape Shape,const FBox2D& Box,float Radius,const FLinearColor& Color,float Width,float Dash,float Gap)
{
    if(!ensureMsgf(FMath::IsFinite(Box.Min.X)&&FMath::IsFinite(Box.Min.Y)&&FMath::IsFinite(Box.Max.X)&&FMath::IsFinite(Box.Max.Y),
        TEXT("Dashed UI outline requires finite layout bounds."))){return;}
    if(Box.GetSize().X<=Width||Box.GetSize().Y<=Width){return;}
    TArray<FVector2D> Points=Ring(Shape,Grow(Box,-Width*.5f),FMath::Max(0.f,Radius-Width*.5f));
    if(Points.Num()<2){return;}
    const FVector2D First=Points[0];
    Points.Add(First);
    float Carry=0.f;bool bOn=true;
    for(int32 Index=0;Index+1<Points.Num();++Index)
    {
        FVector2D From=Points[Index];const FVector2D To=Points[Index+1];
        float Left=float(FVector2D::Distance(From,To));
        const FVector2D Step=(To-From).GetSafeNormal();
        while(Left>KINDA_SMALL_NUMBER)
        {
            const float Need=(bOn?Dash:Gap)-Carry;
            const float Take=FMath::Min(Need,Left);
            const FVector2D Next=From+Step*Take;
            if(bOn){Line(Elements,Layer,Geometry,From,Next,Color,Width);}
            From=Next;Left-=Take;Carry+=Take;
            if(Carry>=(bOn?Dash:Gap)-KINDA_SMALL_NUMBER){Carry=0.f;bOn=!bOn;}
        }
    }
}

void LDUIPaint::Panel(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,const FBox2D& Box,bool bFolds,float Opacity)
{
    // On air: a square ink panel under a 2 px white rule along its top; bFolds adds the short orange tab at the rule's left
    // end that marks the panel's heading. No rounded corners, shadow or glow.
    Shape(Elements,Layer,Geometry,EShape::Rounded,Box,0.f,FFill::Solid(LDBroadcast::Ink.CopyWithNewOpacity(.94f)),Opacity);
    const float Rule=LDBroadcast::RuleWidth;
    Shape(Elements,Layer+1,Geometry,EShape::Rounded,FBox2D(Box.Min,FVector2D(Box.Max.X,Box.Min.Y+Rule)),0.f,FFill::Solid(LDBroadcast::White),Opacity);
    if(bFolds)
    {
        Shape(Elements,Layer+2,Geometry,EShape::Rounded,FBox2D(Box.Min,FVector2D(Box.Min.X+48.f,Box.Min.Y+Rule*3.f)),0.f,FFill::Solid(LDBroadcast::Orange),Opacity);
    }
}

namespace
{
    // A 12 degree broadcast slab inside Box: its lean is taken from the box's own width so it never paints past it.
    TArray<FVector2D> InnerSlab(const FBox2D& Box)
    {
        const double Half=LDBroadcastPaint::Lean(float(Box.Max.Y-Box.Min.Y))*.5;
        return {FVector2D(Box.Min.X+Half*2.,Box.Min.Y),FVector2D(Box.Max.X,Box.Min.Y),FVector2D(Box.Max.X-Half*2.,Box.Max.Y),FVector2D(Box.Min.X,Box.Max.Y)};
    }
}

void LDUIPaint::Button(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,const FBox2D& Box,EButton Look,const FButtonState& State)
{
    const float Opacity=(State.bEnabled?1.f:.42f)*FMath::Clamp(State.Fade,0.f,1.f);
    const bool bHot=State.bEnabled&&State.bHovered;
    const bool bDown=State.bEnabled&&State.bPressed;
    const FLinearColor Accent=LDBroadcast::Orange;
    // A press pushes the slab two units down and right, as if it gave way under the finger.
    const FBox2D Face=bDown?Box.ShiftBy(FVector2D(2.,2.)):Box;
    // Keyboard focus: a white ring just outside the face, so it never covers the face's own hover or press rule.
    if(State.bEnabled&&State.bFocused){Edge(Elements,Layer+1,Geometry,EShape::Rounded,Box.ExpandBy(4.),0.f,LDBroadcast::White.CopyWithNewOpacity(Opacity),2.f);}
    // Pressed, the face leaves its own dark bed behind; hovered, one band of light crosses it.
    if(bDown&&Look!=EButton::Key&&Look!=EButton::TagOn&&Look!=EButton::Ghost)
    {Polygon(Elements,Layer,Geometry,InnerSlab(Box),FFill::Solid(LDBroadcast::Ink),Opacity*.8f);}
    const auto Glint=[&](const FLinearColor& Ink)
    {
        if(!bHot||bDown){return;}
        // InnerSlab keeps its lean inside the box; the painted band leans about its middle.
        const double Half=LDBroadcastPaint::Lean(float(Face.GetSize().Y))*.5;
        LDFx::Sheen(FContext(Elements,Layer+1,Geometry,Opacity),Layer+1,FBox2D(Face.Min+FVector2D(Half,0.),Face.Max-FVector2D(Half,0.)),State.HoverAge,Ink,.34,true);
    };
    const auto Slab=[&](const FLinearColor& Fill,int32 At)
    {Polygon(Elements,At,Geometry,InnerSlab(Face),FFill::Solid(Fill),Opacity);};
    const auto Ruled=[&](const FLinearColor& Fill,const FLinearColor& Rule,float Width)
    {
        // A slab with a rule of Width inside its edge: the rule colour first, the fill inset by Width over it.
        Slab(Rule,Layer);
        const FBox2D Inner(Face.Min+FVector2D(Width*1.6f,Width),Face.Max-FVector2D(Width*1.6f,Width));
        if(Inner.GetSize().X>2.f&&Inner.GetSize().Y>2.f){Polygon(Elements,Layer+1,Geometry,InnerSlab(Inner),FFill::Solid(Fill),Opacity);}
    };
    switch(Look)
    {
    case EButton::Primary:
    {
        // On air: the one orange slab (what you can do now); hover lifts it to white, a press dips it to a deep orange.
        Slab(bDown?Accent*FLinearColor(.62f,.62f,.62f,1.f):bHot?LDBroadcast::White:Accent,Layer);
        Glint(Accent.CopyWithNewOpacity(.75f));
        return;
    }
    case EButton::White:
    {
        Slab(bDown?LDBroadcast::Grey:bHot?LDBroadcast::Orange:LDBroadcast::White,Layer);
        Glint(LDBroadcast::White.CopyWithNewOpacity(.6f));
        return;
    }
    case EButton::Key:
    {
        Shape(Elements,Layer,Geometry,EShape::Rounded,Box,0.f,FFill::Solid(LDBroadcast::Ink.CopyWithNewOpacity(.8f)),Opacity);
        Edge(Elements,Layer,Geometry,EShape::Rounded,Box,0.f,FLinearColor(1,1,1,(bHot?1.f:.45f)*Opacity),bHot?2.f:1.f);
        return;
    }
    case EButton::TagOn:
    {
        Shape(Elements,Layer,Geometry,EShape::Rounded,Box,0.f,FFill::Solid(Accent),Opacity);
        return;
    }
    case EButton::Ghost:
    {
        if(bHot){Shape(Elements,Layer,Geometry,EShape::Rounded,Box,0.f,FFill::Solid(FLinearColor(1,1,1,.08f)),Opacity);}
        return;
    }
    default:
    {
        // The plain command: a panel slab; hovering draws the 2 px white rule, a press darkens it to ink inside an orange rule.
        if(bHot&&!bDown){Ruled(LDBroadcast::Raised,LDBroadcast::White,LDBroadcast::RuleWidth);Glint(LDBroadcast::White.CopyWithNewOpacity(.28f));return;}
        if(bDown){Ruled(LDBroadcast::Ink,Accent,LDBroadcast::RuleWidth);return;}
        Slab(LDBroadcast::Panel,Layer);
        return;
    }
    }
}

void LDUIPaint::Pill(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,const FBox2D& Box,const FLinearColor& Border,const FLinearColor& Fill)
{
    const float Radius=float(Box.GetSize().Y)*.5f;
    Shape(Elements,Layer,Geometry,EShape::Rounded,Box,Radius,FFill::Solid(Fill));
    Edge(Elements,Layer,Geometry,EShape::Rounded,Box,Radius,Border,1.f);
}

void LDUIPaint::Tile(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,const FBox2D& Box,uint8 Kind,ETileState State,UTexture2D* Icon,float Opacity,double Time)
{
    const float Size=float(FMath::Min(Box.GetSize().X,Box.GetSize().Y));
    if(Size<4.f||Opacity<=0.f){return;}
    const EShape Form=LDUIShapes::KindShape(Kind);
    const float Radius=Kind==4?Size*.5f:Kind==0?Size*.14f:0.f;
    const FLinearColor KindColor=LDUIShapes::KindColor(Kind);
    if(State==ETileState::Hole)
    {
        Shape(Elements,Layer,Geometry,Form,Box,Radius,FFill::Solid(FLinearColor(1,1,1,.03f)),Opacity);
        DashedEdge(Elements,Layer,Geometry,Form,Box,Radius,FLinearColor(1,1,1,.22f*Opacity),2.f);
        Picture(Elements,Layer+1,Geometry,Form,Grow(Box,-3.f),FMath::Max(0.f,Radius-3.f),Icon,FLinearColor(.6f,.6f,.6f,.16f*Opacity));
        return;
    }
    const float Fade=State==ETileState::Dim?.28f*Opacity:Opacity;
    // A card icon carries its type's own outline (circle, plug square or shield): it is shown whole, with no frame, face or
    // square behind it; only a state draws its glow.
    if(Icon&&State!=ETileState::Hole)
    {
        FLinearColor Lit=FLinearColor::Transparent;
        switch(State)
        {
        case ETileState::Selected: case ETileState::Hovered: Lit=LDHUDStyle::UIAction;break;
        case ETileState::Legal: Lit=LDHUDStyle::UILegal;break;
        case ETileState::Replace: Lit=LDHUDStyle::UIReplace;break;
        case ETileState::Rejected: Lit=LDHUDStyle::UIReject;break;
        default: break;
        }
        if(Lit.A>0.f){Halo(Elements,Layer,Geometry,EShape::Rounded,Grow(Box,-Size*.12f),Size*.3f,Lit.CopyWithNewOpacity(.6f*Fade),12.f);}
        const FLinearColor Shown=State==ETileState::Dim?FLinearColor(.55f,.55f,.6f,Fade):FLinearColor(1,1,1,Fade*(State==ETileState::Replace?.55f:1.f));
        Picture(Elements,Layer+3,Geometry,EShape::Rounded,Box,0.f,Icon,Shown);
        return;
    }
    // filter: drop-shadow(0 4px 8px rgba(0,0,0,.55)), and the state glow.
    Halo(Elements,Layer,Geometry,Form,Box,Radius,FLinearColor(0,0,0,.5f*Fade),8.f,FVector2D(0,4));
    FLinearColor Glow=FLinearColor::Transparent;float Reach=0.f;
    switch(State)
    {
    case ETileState::Selected: Glow=LDHUDStyle::UIAction.CopyWithNewOpacity(.85f);Reach=14.f;break;
    case ETileState::Hovered: Glow=LDHUDStyle::UIAction.CopyWithNewOpacity(.45f);Reach=12.f;break;
    case ETileState::Legal: Glow=LDHUDStyle::UILegal.CopyWithNewOpacity(.7f);Reach=12.f;break;
    case ETileState::Replace: Glow=LDHUDStyle::UIReplace.CopyWithNewOpacity(.7f);Reach=10.f;break;
    case ETileState::Rejected: Glow=LDHUDStyle::UIReject.CopyWithNewOpacity(.8f);Reach=12.f;break;
    default: break;
    }
    if(Reach>0.f){Halo(Elements,Layer,Geometry,Form,Box,Radius,Glow.CopyWithNewOpacity(Glow.A*Fade),Reach);}
    // The frame: a solid state colour or the type's lit gradient.
    FFill Frame;
    if(State==ETileState::Selected||State==ETileState::Hovered){Frame=FFill::Solid(LDHUDStyle::UIAction);}
    else if(State==ETileState::Legal){Frame=FFill::Solid(LDHUDStyle::UILegal);}
    else if(State==ETileState::Replace){Frame=FFill::Solid(LDHUDStyle::UIReplace);}
    else if(State==ETileState::Rejected){Frame=FFill::Solid(LDHUDStyle::UIReject);}
    else
    {
        const FLinearColor Dark=PaintLerp(KindColor,FLinearColor::Black,.55f);
        Frame=FFill::Linear(150.f,{{0.f,FLinearColor::White},{.3f,KindColor},{1.f,Dark}});
    }
    Shape(Elements,Layer+1,Geometry,Form,Box,Radius,Frame,Fade);
    const float Border=Size>=80.f?4.f:3.f;
    const FBox2D Face=Grow(Box,-Border);
    const float FaceSize=float(Face.GetSize().X);
    const float FaceRadius=Kind==4?FaceSize*.5f:Kind==0?FaceSize*.10f:0.f;
    Shape(Elements,Layer+2,Geometry,Form,Face,FaceRadius,FFill::Solid(Hex(0x0A1220)),Fade);
    const float IconAlpha=State==ETileState::Replace?.55f:1.f;
    const FLinearColor Tint=State==ETileState::Dim?FLinearColor(.55f,.55f,.6f,Fade):FLinearColor(1,1,1,Fade*IconAlpha);
    Picture(Elements,Layer+3,Geometry,Form,Face,FaceRadius,Icon,Tint);
}

void LDUIPaint::SkillArt(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,const FBox2D& Box,bool bSilver,bool bEmpty,UTexture2D* Icon,const FLinearColor& Glow,float Opacity)
{
    if(bEmpty)
    {
        Shape(Elements,Layer,Geometry,EShape::Rounded,Box,10.f,FFill::Solid(FLinearColor(1,1,1,.03f)),Opacity);
        DashedEdge(Elements,Layer,Geometry,EShape::Rounded,Box,10.f,FLinearColor(1,1,1,.25f*Opacity),2.f,7.f,5.f);
        return;
    }
    Halo(Elements,Layer,Geometry,EShape::Rounded,Box,10.f,FLinearColor(0,0,0,.6f*Opacity),24.f,FVector2D(0,10));
    if(Glow.A>0.f){Halo(Elements,Layer,Geometry,EShape::Rounded,Box,10.f,Glow.CopyWithNewOpacity(Glow.A*Opacity),18.f);}
    Halo(Elements,Layer,Geometry,EShape::Rounded,Box,10.f,FLinearColor(0,0,0,.6f*Opacity),1.5f);
    const FFill Frame=bSilver?FFill::Linear(160.f,{{0.f,FLinearColor::White},{.3f,Hex(0x9AA6BD)},{1.f,Hex(0x39435A)}})
        :FFill::Linear(160.f,{{0.f,Hex(0xFFF7C9)},{.28f,LDHUDStyle::UIAction},{1.f,Hex(0x8A5A06)}});
    Shape(Elements,Layer+1,Geometry,EShape::Rounded,Box,10.f,Frame,Opacity);
    const FBox2D Face=Grow(Box,-3.f);
    Shape(Elements,Layer+2,Geometry,EShape::Rounded,Face,7.f,FFill::Solid(Hex(0x0A1220)),Opacity);
    Picture(Elements,Layer+3,Geometry,EShape::Rounded,Face,7.f,Icon,FLinearColor(1,1,1,Opacity));
}

void LDUIPaint::ElementDisc(FSlateWindowElementList& Elements,int32 Layer,const FGeometry& Geometry,const FBox2D& Box,const FLinearColor& Color,float Opacity)
{
    const float Radius=float(Box.GetSize().X)*.5f;
    Shape(Elements,Layer,Geometry,EShape::Circle,Box,Radius,FFill::Solid(Hex(0x10141D)),Opacity);
    Shape(Elements,Layer+1,Geometry,EShape::Circle,Grow(Box,-2.f),Radius-2.f,FFill::Solid(Color),Opacity);
}
