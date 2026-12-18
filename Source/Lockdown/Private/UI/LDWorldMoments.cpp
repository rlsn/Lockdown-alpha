#include "UI/LDWorldMoments.h"
#include "Character/LDCameraMotion.h"
#include "Character/LDCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDPracticeRoom.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Navigation/LDNavigationComponent.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDTerms.h"
#include "UI/LDWorldProject.h"

void LDWorldMoments::PaintKiller(const LDUIPaint::FContext& Paint,const ALDPlayerController& PC)
{
    if(!PC.Navigation||!PC.Navigation->DeathGlide().IsRunning()){return;}
    const LDCameraMotion::FGlide Now=PC.Navigation->DeathGlideNow();
    if(Now.bDone||Now.Mark<=0.f){return;}
    int32 Width=0,Height=0;
    PC.GetViewportSize(Width,Height);
    const FVector2D Size(Paint.Geometry.GetLocalSize());
    const FLDWorldProjector View(&PC);
    if(Width<=0||Height<=0||Size.X<=0.||Size.Y<=0.){return;}
    const FVector2D Pixels(Width,Height);
    const double HalfHeight=GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector Foot=PC.Navigation->DeathGlide().AtCm-FVector(0.,0.,HalfHeight);
    // The ring lies on the ground and breathes; it pops in from a wider one.
    constexpr double RadiusCm=82.;
    constexpr int32 Steps=48;
    const double Radius=RadiusCm*Now.MarkScale*(1.+.05*FMath::Sin(FPlatformTime::Seconds()*UE_DOUBLE_TWO_PI/.9));
    TArray<FVector2D> Ring;
    Ring.Reserve(Steps+1);
    double Top=TNumericLimits<double>::Max();
    FVector2D Middle=FVector2D::ZeroVector;
    if(!View.Project(Foot,Middle)){return;}
    Middle=Middle/Pixels*Size;
    for(int32 Step=0;Step<=Steps;++Step)
    {
        const double Angle=UE_DOUBLE_TWO_PI*Step/Steps;
        FVector2D At=FVector2D::ZeroVector;
        if(!View.Project(Foot+FVector(FMath::Cos(Angle),FMath::Sin(Angle),0.)*Radius,At)){return;}
        Ring.Add(At/Pixels*Size);
        Top=FMath::Min(Top,Ring.Last().Y);
    }
    const LDUIPaint::FContext P=Paint.WithOpacity(Now.Mark);
    P.Stroke(P.Layer,Ring,LDBroadcast::Ink.CopyWithNewOpacity(.7f),9.f);
    P.Stroke(P.Layer+1,Ring,LDBroadcast::LiveRed,5.f);
    const FString Words=LDTerms::KilledYou;
    const FSlateFontInfo Font=LDBroadcastPaint::LabelFont(24.f,true);
    const FVector2D Text=LDBroadcastPaint::Measure(Words,Font);
    constexpr double PlateHeight=46.,PortraitWidth=54.,Pad=14.;
    const double PlateWidth=PortraitWidth+Pad+Text.X+Pad+4.;
    const FVector2D At(Middle.X-PlateWidth*.5,Top-PlateHeight-HalfHeight*2.*.9);
    const FBox2D Plate(At,At+FVector2D(PlateWidth,PlateHeight));
    LDBroadcastPaint::FillSlab(P,P.Layer+2,Plate,LDBroadcast::Ink.CopyWithNewOpacity(.92f));
    LDBroadcastPaint::SeatPlate(P,P.Layer+3,FBox2D(At,At+FVector2D(PortraitWidth,PlateHeight)),PC.Navigation->DeathGlide().Seat);
    LDBroadcastPaint::Text(P,P.Layer+5,Words,Font,FVector2D(At.X+PortraitWidth+Pad,Plate.GetCenter().Y),LDBroadcast::White,FVector2D(0.,.5));
    LDBroadcastPaint::Rule(P,P.Layer+5,FVector2D(Plate.Min.X,Plate.Max.Y),FVector2D(Plate.Max.X,Plate.Max.Y),LDBroadcast::LiveRed,3.f);
}

void LDWorldMoments::PaintPractice(const LDUIPaint::FContext& Paint,const ALDPlayerController& PC)
{
    if(!ALDVFXTestGameMode::IsTestWorld(PC.GetWorld())){return;}
    const ALDPracticeRoomState* Room=ALDPracticeRoomState::Find(PC.GetWorld());
    if(!Room||Room->TurfRadiusCm<=0.f||Room->DeliveryRadiusCm<=0.f){return;}
    int32 Width=0,Height=0;
    PC.GetViewportSize(Width,Height);
    const FVector2D Size(Paint.Geometry.GetLocalSize());
    const FLDWorldProjector View(&PC);
    if(Width<=0||Height<=0||Size.X<=0.||Size.Y<=0.){return;}
    const FLDPracticeCourseRow* Row=Room->FindCourse(PC.OwnerState.ContenderId);
    const auto Plate=[&](const FVector& Centre,const TCHAR* Name,bool bNow)
    {
        FVector2D At=FVector2D::ZeroVector;
        if(!View.Project(Centre+FVector(0.,0.,60.),At)){return;}
        At=At/FVector2D(Width,Height)*Size;
        if(At.X<0.||At.Y<0.||At.X>Size.X||At.Y>Size.Y){return;}
        const LDUIPaint::FContext P=Paint.WithOpacity(bNow?1.f:.6f);
        const FSlateFontInfo Font=LDBroadcastPaint::LabelFont(22.f,true);
        const FVector2D Half((LDBroadcastPaint::Measure(Name,Font).X+32.)*.5,18.);
        const FBox2D Box(At-Half,At+Half);
        LDBroadcastPaint::FillSlab(P,P.Layer,Box,LDBroadcast::Ink.CopyWithNewOpacity(.86f));
        LDBroadcastPaint::Text(P,P.Layer+2,Name,Font,At,bNow?LDBroadcast::White:LDBroadcast::Grey,FVector2D(.5,.5));
        if(!bNow||!Row||Row->ProgressBp<=0){return;}
        const FBox2D Bar(FVector2D(Box.Min.X,Box.Max.Y+4.),FVector2D(Box.Max.X,Box.Max.Y+11.));
        LDBroadcastPaint::Block(P,P.Layer,Bar,LDBroadcast::Ink.CopyWithNewOpacity(.86f));
        LDBroadcastPaint::Block(P,P.Layer+1,FBox2D(Bar.Min,FVector2D(FMath::Lerp(Bar.Min.X,Bar.Max.X,Row->ProgressBp/10000.),Bar.Max.Y)),LDBroadcast::Orange);
    };
    const bool bCarries=Row&&Row->bHoldsBadge;
    Plate(Room->TurfCentreCm,LDTerms::CapturePoint,!bCarries);
    Plate(Room->DeliveryCentreCm,LDTerms::PracticeGate,bCarries);
}
