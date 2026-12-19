#include "Misc/AutomationTest.h"
#include "Framework/LDCaptureTypes.h"
#include "UI/LDMinimap.h"
#include "UI/LDMinimapBeats.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    // One HUD minimap tick as ULDMinimap::NativeTick runs it: the alerts observe the public events, then the emblem's beat.
    struct FMinimapEmblemTick
    {
        FLDPublicMatchView Match;
        LDMinimapPing::FQueue Queue;
        LDMinimapBeats::FEmblemBeat Beat;
        FGuid Self=FGuid::NewGuid();
        double Now=10.;
        LDMinimapBeats::EBeat Hear()
        {
            Queue.Observe(Match.Generation,LDMinimapPing::PublicEvents(Match,nullptr),Now);
            const LDMinimapBeats::EBeat Played=LDMinimapPing::HearEmblem(Queue,Beat,Match,Self,Now);
            Queue.Expire(Now);
            return Played;
        }
        // Lets every alert started so far play out.
        void Drain(){Queue.Expire(Now+LDMinimapBeats::PingDelay+LDMinimapPing::AlertSeconds+.01);}
        void Carry(const FGuid& Who,const FVector& Cm){Match.Emblems[0].Carrier=Who;Match.Emblems[0].PositionCm=Cm;}
    };
}

// The minimap reads a steal, the own loss, a pickup and a drop from the public emblem alone: a steal pings gold at the new
// public sonar point a beat after the marker arrives (red when the own contender lost it), a pickup never pings, a drop pings
// where it fell at once; the first sample of a match and a serial ending play nothing.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMinimapEmblemChangesTest,"Lockdown.Rules.Minimap.EmblemChanges",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDMinimapEmblemChangesTest::RunTest(const FString& Parameters)
{
    using namespace LDMinimapBeats;
    FMinimapEmblemTick Map;Map.Match.Generation=5;
    const FGuid Rival=FGuid::NewGuid(),Thief=FGuid::NewGuid();
    {FLDEmblemView& Emblem=Map.Match.Emblems.AddDefaulted_GetRef();Emblem.Serial=3;}
    Map.Carry(Rival,FVector(100.,0.,0.));
    TestTrue(TEXT("The first sample of a match only primes"),Map.Hear()==EBeat::None&&Map.Queue.Live().IsEmpty()&&Map.Beat.Beat==EBeat::None);

    Map.Now=11.;Map.Carry(Thief,FVector(200.,0.,0.));
    TestTrue(TEXT("Another contender's steal is a handoff from the old carrier's last public point"),Map.Hear()==EBeat::Handoff
        &&Map.Beat.OldCarrier==Rival&&Map.Beat.NewCarrier==Thief&&Map.Beat.OldCm==FVector(100.,0.,0.)&&Map.Beat.NewCm==FVector(200.,0.,0.)
        &&!Map.Beat.bOwnLoss&&!Map.Beat.bCut&&FMath::IsNearlyEqual(Map.Beat.OldAt,11.,1e-9));
    TestTrue(TEXT("A steal pings gold at the new sonar point, PingDelay after the marker arrives"),Map.Queue.Live().Num()==1
        &&Map.Queue.Live()[0].Cm==FVector(200.,0.,0.)&&Map.Queue.Live()[0].Tint==LDMinimapPing::ETint::Gold
        &&FMath::IsNearlyEqual(Map.Queue.Live()[0].StartedAt,11.+PingDelay,1e-9));
    TestTrue(TEXT("The steal's ping waits for the outgoing ring"),Map.Queue.Live().Num()==1&&!LDMinimapPing::WaveAt(Map.Now-Map.Queue.Live()[0].StartedAt).bShown);
    Map.Drain();

    Map.Now=12.;Map.Carry(Map.Self,FVector(210.,0.,0.));
    TestTrue(TEXT("Taking it from someone else is no own loss"),Map.Hear()==EBeat::Handoff&&!Map.Beat.bOwnLoss
        &&Map.Queue.Live().Num()==1&&Map.Queue.Live()[0].Tint==LDMinimapPing::ETint::Gold);
    Map.Drain();
    Map.Now=15.;Map.Carry(Rival,FVector(260.,0.,0.));
    TestTrue(TEXT("The own loss is a handoff the minimap marks as the own"),Map.Hear()==EBeat::Handoff&&Map.Beat.bOwnLoss&&Map.Beat.OldCarrier==Map.Self);
    TestTrue(TEXT("The own loss pings red"),Map.Queue.Live().Num()==1&&Map.Queue.Live()[0].Tint==LDMinimapPing::ETint::Red);
    Map.Drain();

    Map.Now=16.;Map.Carry(FGuid(),FVector(270.,0.,0.));
    TestTrue(TEXT("A drop plays at once, its old marker at the last carried point"),Map.Hear()==EBeat::Drop
        &&FMath::IsNearlyEqual(Map.Beat.At,16.,1e-9)&&Map.Beat.OldCm==FVector(260.,0.,0.)&&Map.Beat.OldCarrier==Rival);
    TestTrue(TEXT("A drop pings gold where it fell at once"),Map.Queue.Live().Num()==1&&Map.Queue.Live()[0].Cm==FVector(270.,0.,0.)
        &&Map.Queue.Live()[0].Tint==LDMinimapPing::ETint::Gold&&FMath::IsNearlyEqual(Map.Queue.Live()[0].StartedAt,16.,1e-9));
    TestTrue(TEXT("The ground pulse waits for the drop's ping to play out"),FMath::IsNearlyEqual(Map.Beat.GroundAt,16.+LDMinimapPing::AlertSeconds,1e-9));
    TestTrue(TEXT("The drop beat moves until its ground ring is over"),Map.Beat.IsMoving(16.+LDHudBeats::StealMergeSeconds*.5)
        &&!Map.Beat.IsMoving(16.+GroundRingAt+GroundRingSeconds+.01));

    Map.Now=16.+LDHudBeats::StealMergeSeconds+.2;Map.Carry(Thief,FVector(280.,0.,0.));
    TestTrue(TEXT("A pickup after the merge window is a pickup"),Map.Hear()==EBeat::Pickup&&!Map.Beat.OldCarrier.IsValid()&&Map.Beat.GroundAt<0.);
    TestTrue(TEXT("A pickup never pings and keeps the drop's ping"),Map.Queue.Live().Num()==1&&Map.Queue.Live()[0].Cm==FVector(270.,0.,0.));
    Map.Drain();

    Map.Now=20.;Map.Match.Emblems.Reset();
    TestTrue(TEXT("A delivery (the serial ends) plays nothing"),Map.Hear()==EBeat::None&&Map.Beat.Beat==EBeat::None&&Map.Queue.Live().IsEmpty());
    Map.Now=21.;
    {FLDEmblemView& Emblem=Map.Match.Emblems.AddDefaulted_GetRef();Emblem.Serial=4;Emblem.PositionCm=FVector(400.,0.,0.);}
    TestTrue(TEXT("A newly minted emblem plays no beat, pings once and pulses after its ping"),Map.Hear()==EBeat::None
        &&Map.Queue.Live().Num()==1&&FMath::IsNearlyEqual(Map.Beat.GroundAt,21.+LDMinimapPing::AlertSeconds,1e-9));
    Map.Drain();

    Map.Now=22.;Map.Match.Generation=6;Map.Carry(Thief,FVector(410.,0.,0.));
    TestTrue(TEXT("A new match only primes"),Map.Hear()==EBeat::None&&Map.Queue.Live().IsEmpty());
    return true;
}

// The server steals as a drop then a pickup: the drop plays and pings at once, and a pickup within StealMergeSeconds cuts it
// over into one handoff from the dropper, taking the drop's ping and ground pulse back; the old marker keeps dissolving
// from the drop.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMinimapEmblemMergedStealTest,"Lockdown.Rules.Minimap.EmblemMergedSteal",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDMinimapEmblemMergedStealTest::RunTest(const FString& Parameters)
{
    using namespace LDMinimapBeats;
    FMinimapEmblemTick Map;Map.Match.Generation=9;
    const FGuid Thief=FGuid::NewGuid();
    {FLDEmblemView& Emblem=Map.Match.Emblems.AddDefaulted_GetRef();Emblem.Serial=7;}
    Map.Carry(Map.Self,FVector(100.,0.,0.));
    Map.Hear();
    Map.Now=10.05;Map.Carry(FGuid(),FVector(110.,0.,0.));
    TestTrue(TEXT("A drop alone starts at once"),Map.Hear()==EBeat::Drop&&Map.Queue.Live().Num()==1
        &&Map.Queue.Live()[0].Cm==FVector(110.,0.,0.)&&FMath::IsNearlyEqual(Map.Queue.Live()[0].StartedAt,10.05,1e-9));
    Map.Now=10.2;Map.Carry(Thief,FVector(130.,0.,0.));
    TestTrue(TEXT("A pickup within the merge window is one handoff from the dropper"),Map.Hear()==EBeat::Handoff
        &&Map.Beat.bCut&&Map.Beat.OldCarrier==Map.Self&&Map.Beat.NewCarrier==Thief&&Map.Beat.OldCm==FVector(100.,0.,0.));
    TestTrue(TEXT("The old marker keeps dissolving from the drop"),FMath::IsNearlyEqual(Map.Beat.OldAt,10.05,1e-9)
        &&FMath::IsNearlyEqual(Map.Beat.At,10.2,1e-9));
    TestTrue(TEXT("The drop's ping is taken back; only the steal's red ping remains at the new point"),Map.Queue.Live().Num()==1
        &&Map.Queue.Live()[0].Cm==FVector(130.,0.,0.)&&Map.Queue.Live()[0].Tint==LDMinimapPing::ETint::Red
        &&FMath::IsNearlyEqual(Map.Queue.Live()[0].StartedAt,10.2+PingDelay,1e-9));
    TestTrue(TEXT("The drop's ground pulse stops"),Map.Beat.GroundAt<0.);

    // Another contender's drop and pickup by a third stays gold.
    const FGuid Rival=FGuid::NewGuid();
    Map.Drain();
    Map.Now=14.;Map.Carry(Rival,FVector(150.,0.,0.));Map.Hear();Map.Drain();
    Map.Now=15.;Map.Carry(FGuid(),FVector(155.,0.,0.));Map.Hear();
    Map.Now=15.+LDHudBeats::StealMergeSeconds*.5;Map.Carry(Thief,FVector(160.,0.,0.));
    TestTrue(TEXT("A bystander's merged steal is gold"),Map.Hear()==EBeat::Handoff&&Map.Beat.bCut&&!Map.Beat.bOwnLoss
        &&Map.Queue.Live().Num()==1&&Map.Queue.Live()[0].Tint==LDMinimapPing::ETint::Gold);
    return true;
}

// The new marker's arrival (white core flash, trace, burst, ring regrowing, core settling) and the old marker's dissolve run
// on the mock's timings.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMinimapEmblemArrivalTest,"Lockdown.Rules.Minimap.EmblemArrival",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDMinimapEmblemArrivalTest::RunTest(const FString& Parameters)
{
    using namespace LDMinimapBeats;
    const FArrival Start=ArrivalAt(0.);
    TestTrue(TEXT("The white core flash starts small and bright"),FMath::IsNearlyEqual(Start.FlashDiameter,FlashFrom,1e-3f)&&Start.FlashAlpha>.8f);
    TestTrue(TEXT("The flash is over after FlashSeconds"),ArrivalAt(FlashSeconds+.01).FlashAlpha<=0.f);
    TestTrue(TEXT("Nothing of the new diamond is traced before TraceAt"),ArrivalAt(TraceAt-.01).Trace<=0.f);
    const float Mid=ArrivalAt(TraceAt+TraceSeconds*.5).Trace;
    TestTrue(TEXT("The trace runs between TraceAt and its end"),Mid>.1f&&Mid<.99f);
    TestTrue(TEXT("The diamond is whole once traced"),ArrivalAt(TraceAt+TraceSeconds+.01).Trace>=1.f);
    TestTrue(TEXT("No burst before the trace closes"),ArrivalAt(BurstAt-.01).BurstAlpha<=0.f);
    const FArrival Burst=ArrivalAt(BurstAt+BurstSeconds*.5);
    TestTrue(TEXT("The diamond bursts outwards towards BurstScale"),Burst.BurstAlpha>0.f&&Burst.BurstScaleNow>1.f&&Burst.BurstScaleNow<BurstScale+1e-3f);
    TestTrue(TEXT("The countdown ring is empty until RegrowAt and whole after it regrew"),ArrivalAt(RegrowAt-.01).Regrow<=0.f
        &&ArrivalAt(RegrowAt+RegrowSeconds+.01).Regrow>=1.f);
    TestTrue(TEXT("The core settles from CoreSettleFrom"),FMath::IsNearlyEqual(Start.CoreScale,CoreSettleFrom,1e-3f)
        &&FMath::IsNearlyEqual(ArrivalAt(CoreSettleSeconds+.01).CoreScale,1.f,1e-3f));
    const FArrival Rest=ArrivalAt(ArriveSeconds+.01);
    TestTrue(TEXT("After ArriveSeconds the marker is at rest"),Rest.Trace>=1.f&&Rest.Regrow>=1.f&&Rest.BurstAlpha<=0.f&&Rest.FlashAlpha<=0.f
        &&FMath::IsNearlyEqual(Rest.CoreScale,1.f,1e-4f));

    TArray<FVector2D> Path;
    TestTrue(TEXT("A quarter of the trace ends at the right corner"),DiamondTrace(FVector2D::ZeroVector,12.f,.25f,Path).Equals(FVector2D(12.,0.),1e-4)&&Path.Num()==2);
    TestTrue(TEXT("Half of it ends at the bottom, clockwise from the top"),DiamondTrace(FVector2D::ZeroVector,12.f,.5f,Path).Equals(FVector2D(0.,12.),1e-4)
        &&Path[0].Equals(FVector2D(0.,-12.),1e-4));
    TestTrue(TEXT("The whole trace closes at the top"),DiamondTrace(FVector2D::ZeroVector,12.f,1.f,Path).Equals(FVector2D(0.,-12.),1e-4)&&Path.Num()==5);
    DiamondTrace(FVector2D::ZeroVector,12.f,0.f,Path);
    TestTrue(TEXT("Nothing is traced at 0"),Path.IsEmpty());

    const FDissolve Fresh=DissolveAt(0.,false);
    TestTrue(TEXT("The old marker starts whole"),Fresh.bShown&&FMath::IsNearlyEqual(Fresh.Alpha,1.f,1e-4f)&&FMath::IsNearlyEqual(Fresh.Drift,0.f,1e-4f));
    FVector2D From,To;DissolvedEdge(Fresh,0,FVector2D(50.,50.),12.f,From,To);
    TestTrue(TEXT("Undissolved, an edge runs corner to corner"),From.Equals(FVector2D(50.,38.),1e-4)&&To.Equals(FVector2D(62.,50.),1e-4));
    const FDissolve Half=DissolveAt(DissolveSeconds*.5,false);
    DissolvedEdge(Half,0,FVector2D::ZeroVector,12.f,From,To);
    const FVector2D Middle=(From+To)*.5;
    TestTrue(TEXT("Its edges drift apart outwards and fade"),Half.Alpha<1.f&&Half.Alpha>0.f&&Half.Drift>0.f&&Half.Drift<=DissolveDrift
        &&Middle.Size()>FVector2D(6.,-6.).Size()+1.);
    TestTrue(TEXT("Only a dropped marker sinks"),DissolveAt(DissolveSeconds*.5,true).Sink>0.f&&Half.Sink<=0.f);
    TestFalse(TEXT("It is gone after DissolveSeconds"),DissolveAt(DissolveSeconds+.01,false).bShown);
    return true;
}

// A drop lifts the core, drops it back past its size, rings the ground once; the ground pulse then beats two staggered rings
// every PulsePeriod over a breathing glow. The own loss beats the own ring and lights and shakes the frame briefly.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMinimapEmblemGroundTest,"Lockdown.Rules.Minimap.EmblemGround",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDMinimapEmblemGroundTest::RunTest(const FString& Parameters)
{
    using namespace LDMinimapBeats;
    TestTrue(TEXT("The core lifts to LiftScale"),FMath::IsNearlyEqual(DropAt(LiftSeconds-1e-4).CoreScale,LiftScale,.01f)&&DropAt(LiftSeconds-1e-4).CoreLift>1.f);
    TestTrue(TEXT("It falls back past its own size"),DropAt(LiftSeconds+FallSeconds*.6).CoreScale<1.f);
    TestTrue(TEXT("Then it rests"),FMath::IsNearlyEqual(DropAt(LiftSeconds+FallSeconds+.01).CoreScale,1.f,1e-4f)
        &&FMath::IsNearlyEqual(DropAt(LiftSeconds+FallSeconds+.01).CoreLift,0.f,1e-4f));
    TestTrue(TEXT("The ground ring starts at GroundRingAt from GroundRingFrom"),!DropAt(GroundRingAt-.01).bRing
        &&DropAt(GroundRingAt+1e-4).bRing&&FMath::IsNearlyEqual(DropAt(GroundRingAt+1e-4).RingRadius,GroundRingFrom,.1f));
    TestFalse(TEXT("It is gone after GroundRingSeconds"),DropAt(GroundRingAt+GroundRingSeconds+.01).bRing);

    TestFalse(TEXT("No ground pulse before its clock"),GroundPulseAt(-.01).bShown);
    const FGroundPulse First=GroundPulseAt(0.);
    TestTrue(TEXT("The first ring starts at PulseFrom, the second waits half a beat"),First.bRing[0]&&!First.bRing[1]
        &&FMath::IsNearlyEqual(First.Radius[0],PulseFrom,1e-3f)&&First.Glow<=0.f);
    const FGroundPulse Second=GroundPulseAt(PulseStagger+1e-4);
    TestTrue(TEXT("The second ring joins after PulseStagger"),Second.bRing[1]&&FMath::IsNearlyEqual(Second.Radius[1],PulseFrom,.05f)
        &&Second.Radius[0]>PulseFrom&&Second.Radius[0]<=PulseTo);
    TestTrue(TEXT("The rings repeat every PulsePeriod"),FMath::IsNearlyEqual(GroundPulseAt(PulsePeriod+.2).Radius[0],GroundPulseAt(.2).Radius[0],1e-3f));
    TestTrue(TEXT("The glow breathes between GlowLow and GlowHigh"),FMath::IsNearlyEqual(GroundPulseAt(PulsePeriod*.5).Glow,GlowHigh,.01f)
        &&FMath::IsNearlyEqual(GroundPulseAt(PulsePeriod).Glow,GlowLow,.01f));

    TestTrue(TEXT("The own ring beats at once and is gone after OwnLossSeconds"),OwnLossRing(0.)>.9f&&OwnLossRing(OwnLossSeconds)<=0.f);
    TestTrue(TEXT("The frame's red fades over FrameFlashSeconds"),FrameFlash(0.)>.99f&&FrameFlash(FrameFlashSeconds*.5)<.6f&&FrameFlash(FrameFlashSeconds)<=0.f);
    bool bWithin=true,bMoves=false;
    for(int32 Step=0;Step<=24;++Step){const float Px=FrameShake(FrameShakeSeconds*Step/24.);bWithin&=FMath::Abs(Px)<=FrameShakePx+1e-4f;bMoves|=FMath::Abs(Px)>.5f;}
    TestTrue(TEXT("The frame shakes at most FrameShakePx sideways"),bWithin&&bMoves);
    TestTrue(TEXT("The shake is over after FrameShakeSeconds"),FrameShake(FrameShakeSeconds+.01)==0.f);
    return true;
}
#endif
