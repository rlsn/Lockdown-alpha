#include "UI/LDMinimapBeats.h"
#include "UI/LDMinimap.h"
#include "UI/LDFxPaint.h"
#include "UI/LDHUDFx.h"
#include "UI/LDMotion.h"
#include "UI/LDTween.h"

FVector2D LDMinimapBeats::DiamondTrace(FVector2D Centre,float Radius,float Fraction,TArray<FVector2D>& OutPath)
{
    OutPath.Reset();
    const double R=double(Radius);
    const FVector2D Corners[5]={FVector2D(0.,-R),FVector2D(R,0.),FVector2D(0.,R),FVector2D(-R,0.),FVector2D(0.,-R)};
    const float Share=FMath::Clamp(Fraction,0.f,1.f);
    if(Share<=0.f){return Centre+Corners[0];}
    OutPath.Add(Centre+Corners[0]);
    const float Walked=Share*4.f;
    FVector2D Head=Centre+Corners[0];
    for(int32 Side=0;Side<4;++Side)
    {
        const float Part=FMath::Clamp(Walked-float(Side),0.f,1.f);
        if(Part<=0.f){break;}
        Head=Centre+FMath::Lerp(Corners[Side],Corners[Side+1],double(Part));
        OutPath.Add(Head);
    }
    return Head;
}

LDMinimapBeats::FArrival LDMinimapBeats::ArrivalAt(double Age)
{
    FArrival Out;
    if(Age<0.||Age>=ArriveSeconds){return Out;}
    if(Age<FlashSeconds)
    {
        const float T=float(Age/FlashSeconds);
        Out.FlashDiameter=FMath::Lerp(FlashFrom,FlashTo,LDTween::Ease(LDTween::ECurve::EaseOut,T));
        Out.FlashAlpha=.9f*(1.f-T);
    }
    Out.Trace=LDTween::Progress(Age-TraceAt,TraceSeconds,LDTween::ECurve::EaseOut);
    Out.TraceBed=FMath::Min(1.f,Out.Trace*3.f);
    const double Burst=Age-BurstAt;
    if(Burst>=0.&&Burst<BurstSeconds)
    {
        Out.BurstScaleNow=FMath::Lerp(1.f,BurstScale,LDTween::Progress(Burst,BurstSeconds,LDTween::ECurve::EaseOut));
        Out.BurstAlpha=1.f-float(Burst/BurstSeconds);
    }
    Out.Regrow=LDTween::Progress(Age-RegrowAt,RegrowSeconds,LDTween::ECurve::EaseOut);
    Out.CoreScale=LDHudFx::Settle(Age,CoreSettleFrom,CoreSettleSeconds);
    return Out;
}

LDMinimapBeats::FDissolve LDMinimapBeats::DissolveAt(double Age,bool bDropped)
{
    FDissolve Out;
    if(Age<0.||Age>=DissolveSeconds){return Out;}
    const float T=float(Age/DissolveSeconds),Away=LDTween::Ease(LDTween::ECurve::EaseOut,T),Heavy=T*T;
    Out.bShown=true;
    Out.Drift=DissolveDrift*Away;
    Out.Twist=DissolveTwist*Away;
    Out.Sink=bDropped?DissolveSink*Heavy:0.f;
    Out.Alpha=1.f-Heavy;
    Out.CoreScale=FMath::Lerp(1.f,DissolveCoreTo,Away);
    return Out;
}

void LDMinimapBeats::DissolvedEdge(const FDissolve& Dissolve,int32 Index,FVector2D Centre,float Radius,FVector2D& LineFrom,FVector2D& LineTo)
{
    const double R=double(Radius);
    const FVector2D Corners[4]={FVector2D(0.,-R),FVector2D(R,0.),FVector2D(0.,R),FVector2D(-R,0.)};
    const int32 Edge=((Index%4)+4)%4;
    const FVector2D A=Corners[Edge],B=Corners[(Edge+1)%4],Mid=(A+B)*.5;
    const FVector2D Away=Mid.GetSafeNormal()*double(Dissolve.Drift)+FVector2D(0.,double(Dissolve.Sink));
    const double Turn=double(Edge%2?Dissolve.Twist:-Dissolve.Twist),Cos=FMath::Cos(Turn),Sin=FMath::Sin(Turn);
    const auto Turned=[Cos,Sin](const FVector2D& V){return FVector2D(V.X*Cos-V.Y*Sin,V.X*Sin+V.Y*Cos);};
    LineFrom=Centre+Mid+Away+Turned(A-Mid);
    LineTo=Centre+Mid+Away+Turned(B-Mid);
}

LDMinimapBeats::FDrop LDMinimapBeats::DropAt(double Age)
{
    FDrop Out;
    if(Age<0.){return Out;}
    if(Age<LiftSeconds)
    {
        const float T=LDTween::Progress(Age,LiftSeconds,LDTween::ECurve::EaseOut);
        Out.CoreScale=FMath::Lerp(1.f,LiftScale,T);
        Out.CoreLift=LiftPx*T;
    }
    else
    {
        // LDHudFx::Arrive runs 0 -> 1.22 -> 1, so the core passes its own size once on the way down.
        const float Landed=LDHudFx::Arrive(Age-LiftSeconds,FallSeconds);
        Out.CoreScale=FMath::Lerp(LiftScale,1.f,Landed);
        Out.CoreLift=LiftPx*(1.f-FMath::Clamp(Landed,0.f,1.f));
    }
    const double Ring=Age-GroundRingAt;
    if(Ring>=0.&&Ring<GroundRingSeconds)
    {
        const float T=float(Ring/GroundRingSeconds);
        Out.bRing=true;
        Out.RingRadius=FMath::Lerp(GroundRingFrom,GroundRingTo,LDTween::Ease(LDTween::ECurve::EaseOut,T));
        Out.RingBed=.5f*(1.f-T);
        Out.RingAlpha=.9f*(1.f-T*T);
    }
    return Out;
}

LDMinimapBeats::FGroundPulse LDMinimapBeats::GroundPulseAt(double Since)
{
    FGroundPulse Out;
    if(!(Since>=0.)){return Out;}
    Out.bShown=true;
    for(int32 Ring=0;Ring<2;++Ring)
    {
        const double Local=Since-PulseStagger*double(Ring);
        if(Local<0.){continue;}
        const float Q=float(FMath::Fmod(Local,PulsePeriod)/PulsePeriod);
        Out.bRing[Ring]=true;
        Out.Radius[Ring]=FMath::Lerp(PulseFrom,PulseTo,LDTween::Ease(LDTween::ECurve::EaseOut,Q));
        Out.Alpha[Ring]=.75f*FMath::Pow(1.f-Q,1.5f);
    }
    const float Breath=float(.5-.5*FMath::Cos(UE_DOUBLE_TWO_PI*Since/PulsePeriod));
    Out.Glow=FMath::Lerp(GlowLow,GlowHigh,Breath)*float(FMath::Min(1.,Since/GlowInSeconds));
    return Out;
}

float LDMinimapBeats::OwnLossRing(double Age)
{
    if(Age<0.||Age>=OwnLossSeconds){return 0.f;}
    const double FadeFrom=OwnLossSeconds-OwnLossFadeSeconds;
    return LDFx::Heartbeat(Age,OwnLossSeconds)*(1.f-float(FMath::Clamp((Age-FadeFrom)/OwnLossFadeSeconds,0.,1.)));
}

float LDMinimapBeats::FrameFlash(double Age)
{
    return Age<0.||Age>=FrameFlashSeconds?0.f:1.f-float(Age/FrameFlashSeconds);
}

float LDMinimapBeats::FrameShake(double Age)
{
    return LDMotion::ShakeOffset(Age,FrameShakeSeconds,FrameShakePx);
}

LDMinimapBeats::EBeat LDMinimapBeats::FEmblemBeat::Observe(uint32 Match,uint64 Serial,const FGuid& Carrier,const FVector& PositionCm,const FGuid& Self,double Now)
{
    if(Match!=SeenMatch){Reset();SeenMatch=Match;}
    const EBeat Before=Beat;const double DropStarted=OldAt;
    const LDHudBeats::EEmblemChange Change=Watch.Observe(Match,Serial,Carrier,Self,Now);
    EBeat Out=EBeat::None;
    if(Serial==0)
    {
        Beat=EBeat::None;At=OldAt=GroundAt=-1.;bOwnLoss=bCut=false;
    }
    else if(!bSeen||Serial!=SeenSerial)
    {
        // A new emblem plays no beat: the first sample of a match primes (a ground emblem pulses at once); a newly minted one
        // on the ground pulses once its mint ping has played.
        Beat=EBeat::None;At=OldAt=-1.;bOwnLoss=bCut=false;
        GroundAt=Carrier.IsValid()?-1.:bSeen?Now+LDMinimapPing::AlertSeconds:Now;
    }
    else if(Change==LDHudBeats::EEmblemChange::Steal)
    {
        Beat=Out=EBeat::Handoff;At=Now;
        OldCarrier=Watch.From;NewCarrier=Carrier;OldCm=CarriedCm;NewCm=PositionCm;
        bOwnLoss=Watch.bOwnLoss;bCut=Watch.bFromDrop;
        // A drop cut over into the steal: the old marker keeps dissolving from the drop instead of popping back.
        OldAt=bCut&&Before==EBeat::Drop&&DropStarted>=0.?DropStarted:Now;
        GroundAt=-1.;
    }
    else if(Change==LDHudBeats::EEmblemChange::Pickup)
    {
        Beat=Out=EBeat::Pickup;At=Now;OldAt=-1.;
        OldCarrier.Invalidate();NewCarrier=Carrier;NewCm=PositionCm;
        bOwnLoss=bCut=false;GroundAt=-1.;
    }
    else if(Change==LDHudBeats::EEmblemChange::Drop)
    {
        Beat=Out=EBeat::Drop;At=OldAt=Now;
        OldCarrier=Watch.From;NewCarrier.Invalidate();OldCm=CarriedCm;NewCm=PositionCm;
        bOwnLoss=Watch.bOwnLoss;bCut=false;
        GroundAt=Now+LDMinimapPing::AlertSeconds;
    }
    if(Serial!=0&&Carrier.IsValid()){CarriedCm=PositionCm;}
    SeenSerial=Serial;bSeen=true;
    return Out;
}

bool LDMinimapBeats::FEmblemBeat::IsMoving(double Now) const
{
    if(At<0.){return false;}
    switch(Beat)
    {
    case EBeat::Handoff:
    case EBeat::Pickup: return Now-At<ArriveSeconds||(OldAt>=0.&&Now-OldAt<DissolveSeconds);
    case EBeat::Drop: return Now-At<GroundRingAt+GroundRingSeconds||Watch.IsPending(Now);
    default: return false;
    }
}
