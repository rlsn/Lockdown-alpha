#pragma once
#include "CoreMinimal.h"
#include "UI/LDHudBeats.h"

// HUD motion batch 3, item 13 (PO 2026-12-19, the bold tier): the minimap's companion of the emblem handoff. Every beat starts
// from a server-confirmed change of the public emblem (FLDEmblemView Serial and Carrier) through LDHudBeats::FEmblemWatch, in
// local real seconds. Every point it names is a public one: the emblem's sonar point (PositionCm), never the carrier's body or
// route. Local presentation only.
namespace LDMinimapBeats
{
    // A handoff's gather ping starts PingDelay after the new marker arrives, so its closing ring and the outgoing ring never
    // meet at one radius.
    inline constexpr double PingDelay=.16;

    // ---- the new marker arriving at the new public sonar point (a steal or a pickup) ----
    inline constexpr double ArriveSeconds=.86;
    // A white core flash, diameter FlashFrom -> FlashTo.
    inline constexpr double FlashSeconds=.09;
    inline constexpr float FlashFrom=8.f,FlashTo=18.f;
    // A seat-ink ring leaving the point, radius OutFrom -> OutTo.
    inline constexpr double OutRingSeconds=.42;
    inline constexpr float OutFrom=6.f,OutTo=30.f;
    // The seat diamond traced clockwise from the top with a white head, then a diamond burst to BurstScale.
    inline constexpr double TraceAt=.22,TraceSeconds=.26,BurstAt=.48,BurstSeconds=.38;
    inline constexpr float BurstScale=1.7f;
    // The sonar countdown ring grows back clockwise.
    inline constexpr double RegrowAt=.26,RegrowSeconds=.26;
    // The gold core settles from CoreSettleFrom.
    inline constexpr double CoreSettleSeconds=.22;
    inline constexpr float CoreSettleFrom=1.5f;
    // The carried diamond: its half diagonal, the seat-ink line and the ink bed under it.
    inline constexpr float DiamondRadius=12.f,DiamondWidth=2.f,DiamondBedWidth=4.f;
    struct FArrival
    {
        float FlashDiameter=0.f,FlashAlpha=0.f;
        // The share of the seat diamond traced so far (0..1), and its ink bed's share of opacity.
        float Trace=1.f,TraceBed=1.f;
        float BurstScaleNow=1.f,BurstAlpha=0.f;
        float Regrow=1.f;
        float CoreScale=1.f;
    };
    // The seat diamond (half diagonal Radius about Centre) traced from its top clockwise, Fraction (0..1) of the way round, as
    // LDFx::FrameProgress walks a frame: the path so far into OutPath (empty at 0) and its head as the result.
    LOCKDOWN_API FVector2D DiamondTrace(FVector2D Centre,float Radius,float Fraction,TArray<FVector2D>& OutPath);
    // Age since the marker arrived; outside 0..ArriveSeconds the marker is at rest (traced whole, ring whole, nothing flashing).
    LOCKDOWN_API FArrival ArrivalAt(double Age);

    // ---- the old marker dissolving where it stood (its last public sonar point) ----
    // Its four diamond edges drift DissolveDrift px apart, each twisting DissolveTwist rad, and fade; a dropped one also
    // sinks DissolveSink px. Its gold core shrinks to DissolveCoreTo and fades with them.
    inline constexpr double DissolveSeconds=.30;
    inline constexpr float DissolveDrift=6.f,DissolveTwist=.35f,DissolveSink=3.f,DissolveCoreTo=.6f;
    struct FDissolve
    {
        bool bShown=false;
        float Drift=0.f,Twist=0.f,Sink=0.f,Alpha=0.f,CoreScale=1.f;
    };
    LOCKDOWN_API FDissolve DissolveAt(double Age,bool bDropped);
    // Edge Index (0..3, clockwise from the top-right one) of a diamond of half diagonal Radius about Centre, pulled apart.
    LOCKDOWN_API void DissolvedEdge(const FDissolve& Dissolve,int32 Index,FVector2D Centre,float Radius,FVector2D& LineFrom,FVector2D& LineTo);

    // ---- a drop: the gold core lifts, falls back with an overshoot and rings the ground ----
    inline constexpr double LiftSeconds=.12,FallSeconds=.26,GroundRingAt=.38,GroundRingSeconds=.48;
    inline constexpr float LiftScale=1.3f,LiftPx=2.f,GroundRingFrom=6.f,GroundRingTo=24.f;
    struct FDrop
    {
        float CoreScale=1.f,CoreLift=0.f;
        bool bRing=false;
        float RingRadius=0.f,RingAlpha=0.f,RingBed=0.f;
    };
    LOCKDOWN_API FDrop DropAt(double Age);

    // ---- an emblem lying on the ground: two staggered slow rings and a breathing gold glow under the core ----
    inline constexpr double PulsePeriod=1.8,PulseStagger=.9,GlowInSeconds=.3;
    inline constexpr float PulseFrom=7.f,PulseTo=22.f,GlowLow=.25f,GlowHigh=.40f,GlowReach=13.f;
    struct FGroundPulse
    {
        bool bShown=false;
        // Ring 1 joins PulseStagger after ring 0.
        bool bRing[2]={false,false};
        float Radius[2]={0.f,0.f};
        float Alpha[2]={0.f,0.f};
        float Glow=0.f;
    };
    // Since: seconds since the pulse's clock started (nothing before 0).
    LOCKDOWN_API FGroundPulse GroundPulseAt(double Since);

    // ---- the own loss (the previous carrier was the own contender) ----
    // The own ring beats red twice (LDFx::Heartbeat) over OwnLossSeconds, its last OwnLossFadeSeconds fading out; the
    // minimap's frame turns live red and fades over FrameFlashSeconds, shaking FrameShakePx sideways for FrameShakeSeconds.
    inline constexpr double OwnLossSeconds=.75,OwnLossFadeSeconds=.19,FrameFlashSeconds=.52,FrameShakeSeconds=.24;
    inline constexpr float FrameShakePx=2.f,FrameFlashWidth=3.f,OwnRingWidth=3.f;
    LOCKDOWN_API float OwnLossRing(double Age);
    LOCKDOWN_API float FrameFlash(double Age);
    // Zero once FrameShakeSeconds have passed (and before 0).
    LOCKDOWN_API float FrameShake(double Age);

    enum class EBeat : uint8 { None, Handoff, Pickup, Drop };
    // The public emblem's minimap beat. Observe every frame with the public emblem (Serial 0: none out); Self is the own
    // contender, read only to colour the own loss. A steal, a pickup and a drop play from the sample the server confirmed;
    // a drop picked up again within LDHudBeats::StealMergeSeconds cuts over into one steal from the dropper (bCut: the drop's
    // ping is to be withdrawn, its ground ring and pulse stop, the old marker keeps dissolving from the drop). The first
    // sample of a match only primes; a serial ending (delivery, expiry) plays nothing.
    struct LOCKDOWN_API FEmblemBeat
    {
        EBeat Beat=EBeat::None;
        // The new marker's beat (arrival or drop) and the old marker's dissolve start here.
        double At=-1.,OldAt=-1.;
        // The last public sonar point of the carrier before (the old marker), and the public point of the change.
        FVector OldCm=FVector::ZeroVector,NewCm=FVector::ZeroVector;
        FGuid OldCarrier,NewCarrier;
        bool bOwnLoss=false;
        bool bCut=false;
        // The clock of the ground pulse (-1 while carried or with no emblem out): it starts once a drop's or a mint's gather
        // ping (LDMinimapPing::AlertSeconds) has played.
        double GroundAt=-1.;
        EBeat Observe(uint32 Match,uint64 Serial,const FGuid& Carrier,const FVector& PositionCm,const FGuid& Self,double Now);
        // Whether anything of the beat still moves at Now (the arrival, the dissolve, the drop, the own loss).
        bool IsMoving(double Now) const;
        void Reset(){*this=FEmblemBeat();}
    private:
        LDHudBeats::FEmblemWatch Watch;
        uint32 SeenMatch=0;
        uint64 SeenSerial=0;
        bool bSeen=false;
        FVector CarriedCm=FVector::ZeroVector;
    };
}
