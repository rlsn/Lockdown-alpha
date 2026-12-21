#include "Character/LDBodyMotion.h"
#include "Audio/LDAudioFeel.h"
#include "Character/LDCharacter.h"
#include "Character/LDHitFeel.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDHitVfx.h"
#include "Combat/LDCombatElements.h"
#include "Framework/LDDemoEntry.h"
#include "Development/LDDemoContentCatalog.h"
#include "Character/LDImpactFx.h"
#include "Combat/LDCombatCues.h"
#include "Combat/LDCombatEvaluationTypes.h"
#include "Development/LDDemoContentIds.h"
#include "Vision/LDViewTypes.h"
#include "Vision/LDThrownProps.h"
#include "Vision/LDTetherRope.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Character/LDCastLook.h"
#include "Engine/Engine.h"
#include "Engine/PrimaryAssetLabel.h"
#include "LDTestWorld.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Art/LDArtCatalog.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBodyMotionTimelinesTest, "Lockdown.Rules.DemoBodyMotion.Timelines",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBodyMotionTimelinesTest::RunTest(const FString& Parameters)
{
    using namespace LDBodyMotion;
    const auto AtRest = [](const FChannels& C) { return C.Lunge == 0.f && C.Charge == 0.f && C.Burst == 0.f && C.Flash == 0.f; };
    const float NaN = std::numeric_limits<float>::quiet_NaN();
    TestTrue(TEXT("No action, a negative age or a non-finite age is the rest pose"),
        AtRest(Evaluate(EAction::None, .2f)) && AtRest(Evaluate(EAction::Attack, -.1f)) && AtRest(Evaluate(EAction::Cast, NaN)));

    const FChannels Struck = Evaluate(EAction::Attack, StrikeAt + .02f), Settled = Evaluate(EAction::Attack, .6f);
    TestTrue(TEXT("The strike steps the body into the blow"), Struck.Lunge > 13.f);
    TestTrue(TEXT("The impact spark peaks at the strike and follows faster attack timing"),
        FMath::IsNearlyEqual(Evaluate(EAction::Attack, StrikeAt).Burst, 1.f)
        && FMath::IsNearlyEqual(Evaluate(EAction::Attack, .15f, .15f).Burst, 1.f));
    TestTrue(TEXT("After the swing the body stands where it started"), AtRest(Settled));

    const FChannels Charging = Evaluate(EAction::Cast, .15f), Released = Evaluate(EAction::Cast, .3f);
    TestTrue(TEXT("A cast grows an orb at the hand over its windup"), Charging.Charge > .9f && Charging.Burst == 0.f);
    TestTrue(TEXT("The release spends the orb in a burst"), Released.Charge == 0.f && Released.Burst > 0.f);
    TestTrue(TEXT("The cast burst peaks at the server release age"),
        FMath::IsNearlyEqual(Evaluate(EAction::Cast, .3f, .3f).Burst, 1.f));
    TestTrue(TEXT("After the cast the body stands where it started"), AtRest(Evaluate(EAction::Cast, .6f)));

    const FChannels Impact = HitOverlay(0.f), Flash = HitOverlay(.03f);
    TestTrue(TEXT("A hit flashes at full strength the moment it lands and never moves the body"),
        Impact.Flash == 1.f && Impact.Lunge == 0.f && Flash.Lunge == 0.f && Flash.Flash > 0.f);
    TestTrue(TEXT("The flash is short and leaves nothing behind"),
        HitOverlay(HitOverlaySeconds).Flash == 0.f && AtRest(HitOverlay(.3f)));
    const FChannels CastingHit=WithHit(EAction::Cast,.15f,.03f);
    TestTrue(TEXT("Being hit during a cast preserves charging and adds a flash"),
        CastingHit.Charge>0.f && CastingHit.Flash>0.f);
    const FChannels PlainCast=WithHit(EAction::Cast,.15f,-1.f);
    TestTrue(TEXT("No observed hit adds no flash"),PlainCast.Flash==0.f);
    TestTrue(TEXT("Being hit never interrupts or bends the own swing"),
        WithHit(EAction::Attack,StrikeAt,.02f).Lunge==Evaluate(EAction::Attack,StrikeAt).Lunge);

    TestEqual(TEXT("Without a confirmation the pose runs at action age"),HitStopPoseAge(.2f,-1.f,.06f),.2f);
    TestTrue(TEXT("A confirmation holds the striking pose for its stop"),
        FMath::IsNearlyEqual(HitStopPoseAge(.15f,.0f,.06f),.15f,1e-5f)
        && FMath::IsNearlyEqual(HitStopPoseAge(.19f,.04f,.06f),.15f,1e-5f));
    TestTrue(TEXT("Then the pose catches up over twice the stop and never extends the action"),
        FMath::IsNearlyEqual(HitStopPoseAge(.27f,.12f,.06f),.24f,1e-5f) && HitStopPoseAge(.40f,.25f,.06f)==.40f);
    TestTrue(TEXT("A zero or non-finite stop never holds the pose"),
        HitStopPoseAge(.2f,.01f,0.f)==.2f && HitStopPoseAge(.2f,NaN,.06f)==.2f);
    TestTrue(TEXT("The camera kick rises fast, ends at its duration and scales with its distance"),
        FMath::IsNearlyEqual(KickOffset(.03f,6.f,.12f),6.f,1e-4f) && KickOffset(.12f,6.f,.12f)==0.f
        && KickOffset(-.01f,6.f,.12f)==0.f && KickOffset(.03f,0.f,.12f)==0.f);
    TestTrue(TEXT("The hand flare of a confirmation is short"),ConfirmSpark(.025f)>.99f && ConfirmSpark(ConfirmSparkSeconds)==0.f);

    TestTrue(TEXT("An attack clip reaches its impact frame at the server release age"),
        FMath::IsNearlyEqual(ClipTime(EAction::Attack,.3f,.565f,.3f,1.f),.565f));
    TestTrue(TEXT("An attack clip tracks faster attack speed"), FMath::IsNearlyEqual(ClipTime(EAction::Attack,.15f,.565f,.15f,1.f),.565f));
    TestTrue(TEXT("A cast clip reaches its release frame at the server release age"),
        FMath::IsNearlyEqual(ClipTime(EAction::Cast,.2f,.635f,.2f,1.f),.635f));
    TestTrue(TEXT("An instant release presents its impact frame immediately"),
        FMath::IsNearlyEqual(ClipTime(EAction::Cast,.01f,.635f,0.f,1.f),.635f));
    TestTrue(TEXT("A clip without an impact frame plays at its authored rate"), FMath::IsNearlyEqual(ClipTime(EAction::Attack,.1f,0.f,.2f,2.f),.2f));
    TestTrue(TEXT("No action, a negative age or a non-finite input poses the first frame"),
        ClipTime(EAction::None,.5f,.5f,.2f,1.f)==0.f && ClipTime(EAction::Attack,-.1f,.5f,.2f,1.f)==0.f
        && ClipTime(EAction::Cast,NaN,0.f,-1.f,1.f)==0.f && ClipTime(EAction::Cast,.1f,0.f,-1.f,NaN)==0.f);

    TestTrue(TEXT("A different action kind is a new instance"), IsNewInstance(EAction::Attack, 1.0, EAction::Cast, 1.0, true));
    TestTrue(TEXT("A later start of the same kind restarts it"), IsNewInstance(EAction::Cast, 1.0, EAction::Cast, 1.2, true));
    TestFalse(TEXT("Report jitter of one instance does not restart it"), IsNewInstance(EAction::Cast, 1.0, EAction::Cast, 1.05, true));
    TestFalse(TEXT("Without a known age a continuing kind is never restarted"), IsNewInstance(EAction::Attack, 1.0, EAction::Attack, 9.0, false));
    TestFalse(TEXT("An ended action starts nothing"), IsNewInstance(EAction::Attack, 1.0, EAction::None, 2.0, true));

    ULDHumanoidVisualComponent* Visual=NewObject<ULDHumanoidVisualComponent>();
    Visual->Clock=1.0;
    Visual->SetHitReaction(0.f,ELDObservedHitLook::None,LDObservation::ShieldAbsorbed);
    Visual->Clock=1.04;
    Visual->SetHitReaction(0.f,ELDObservedHitLook::None,LDObservation::ShieldAbsorbed|LDObservation::ShieldBroken);
    TestTrue(TEXT("A shield break following an absorbed hit within the jitter window starts its own reaction"),
        Visual->HitFlags==(LDObservation::ShieldAbsorbed|LDObservation::ShieldBroken)
        && FMath::IsNearlyEqual(Visual->HitOnset,1.04));
    Visual->Clock=1.06;
    Visual->SetHitReaction(.02f,ELDObservedHitLook::None,LDObservation::ShieldAbsorbed|LDObservation::ShieldBroken);
    TestTrue(TEXT("A repeated report of the break does not restart its reaction"),FMath::IsNearlyEqual(Visual->HitOnset,1.04));
    const FGuid FirstHit=FGuid::NewGuid(), SecondHit=FGuid::NewGuid();
    Visual->Clock=2.;
    Visual->PendingImpacts.Reset();
    Visual->SetHitReaction(0.f,ELDObservedHitLook::None,0,FirstHit,2000);
    Visual->SetHitReaction(.01f,ELDObservedHitLook::None,0,FirstHit,2000);
    TestEqual(TEXT("The delayed observation of an immediate hit does not burst twice"),Visual->PendingImpacts.Num(),1);
    Visual->SetHitReaction(0.f,ELDObservedHitLook::None,0,SecondHit,2000);
    TestEqual(TEXT("Distinct hits at the same timestamp each queue a reaction"),Visual->PendingImpacts.Num(),2);
    Visual->Clock=2.1;
    Visual->SetHitReaction(0.f,ELDObservedHitLook::Fire,0,FGuid::NewGuid(),1960);
    TestEqual(TEXT("An older out-of-order hit does not replace the newer reaction"),Visual->PendingImpacts.Num(),2);
    Visual->SetHitReaction(.01f,ELDObservedHitLook::None,0,FirstHit,2000);
    TestEqual(TEXT("An out-of-order duplicate cannot restart the first hit"),Visual->PendingImpacts.Num(),2);

    const FRotator ForwardPush=KnockbackLean(FVector(300,0,0));
    const FRotator SidePush=KnockbackLean(FVector(0,-300,0));
    TestTrue(TEXT("The push leans opposite its direction in the body's local space"),
        ForwardPush.Quaternion().RotateVector(FVector::UpVector).X<0
        && SidePush.Quaternion().RotateVector(FVector::UpVector).Y>0);
    const FQuat MeshFacing=FRotator(0,90,0).Quaternion();
    const FVector Velocity(300,0,0);
    const FRotator MeshLean=KnockbackLean(MeshFacing.Inverse().RotateVector(Velocity));
    const FVector WorldLean=MeshFacing.RotateVector(MeshLean.Quaternion().RotateVector(FVector::UpVector));
    TestTrue(TEXT("An asset's corrective facing does not rotate the push response away from its direction"),
        FVector::DotProduct(WorldLean,Velocity)<0);
    const FQuat TurningFacing=MeshFacing*FRotator(0,45,0).Quaternion();
    const FRotator TurningLean=KnockbackLean(TurningFacing.Inverse().RotateVector(Velocity));
    const FVector TurningUp=(MeshFacing*FRotator(TurningLean.Pitch,45,TurningLean.Roll).Quaternion()).RotateVector(FVector::UpVector);
    TestTrue(TEXT("A body still turning leans against the push in world space"),
        FVector::DotProduct(TurningUp,Velocity)<0);
    // The feel pass (2026-12-20): the lean no longer saturates at a walk's 300 cm/s (it read as on/off); it keeps growing with
    // the push's speed and stays bounded by KnockbackLeanMaxDeg.
    TestTrue(TEXT("Push lean grows with speed, is bounded and ignores a stationary or non-finite velocity"),
        FMath::Abs(KnockbackLean(FVector(3000,0,0)).Pitch)>FMath::Abs(ForwardPush.Pitch)
        && FMath::Abs(KnockbackLean(FVector(1.e7,0,0)).Pitch)<=LDBodyMotion::KnockbackLeanMaxDeg+1.e-6
        && KnockbackLean(FVector::ZeroVector).IsZero()
        && KnockbackLean(FVector(NaN,0,0)).IsZero());
    TestTrue(TEXT("A pushed body's lift: none at a walk, higher for a harder launch, never past its cap"),
        LDBodyMotion::LaunchLiftCm(240.f)==0.f && LDBodyMotion::LaunchLiftCm(1500.f)>0.f
        && LDBodyMotion::LaunchLiftCm(5000.f)>LDBodyMotion::LaunchLiftCm(1500.f)
        && LDBodyMotion::LaunchLiftCm(1.e7f)<=LDBodyMotion::LaunchLiftMaxCm && LDBodyMotion::LaunchLiftCm(float(NaN))==0.f);
    TArray<FLDObservedStatus> Statuses;
    TestFalse(TEXT("No public knockback status produces no pushed pose"),ALDCharacter::PresentationKnockback(Statuses));
    Statuses.Add({uint8(ELDDemoStatusId::Knockback),1,2000});
    TestTrue(TEXT("The authorized knockback status selects the pushed pose"),ALDCharacter::PresentationKnockback(Statuses));
    Visual->Clock=2.0;
    Visual->SetCue(0,-1.f,-1.f,true);
    Visual->Clock=2.2;
    Visual->SetCue(0,-1.f,-1.f,true);
    TestTrue(TEXT("Repeated knockback samples keep the same hit animation onset"),
        Visual->bKnockback && Visual->KnockbackAt==2.0);
    Visual->SetCue(0);
    TestFalse(TEXT("Losing the status ends the pushed pose"),Visual->bKnockback);
    Visual->Clock=3.0;
    Visual->SetConfirm(.02f,.06f,1.4f);
    TestTrue(TEXT("A confirmation dates its onset back by the receipt's age"),
        FMath::IsNearlyEqual(Visual->ConfirmOnset,2.98) && Visual->ConfirmStopSeconds==.06f && Visual->ConfirmSparkScale==1.4f);

    const FLife Born = Appear(0.f), Grown = Appear(AppearSeconds);
    TestTrue(TEXT("A respawned body grows in from small inside a bright column"), Born.Scale < .3f && Born.Column == 1.f && Born.Glow == 1.f);
    TestTrue(TEXT("The appear effect ends at full size"), Grown.Scale == 1.f && Grown.Column == 0.f && Grown.Glow == 0.f);
    const float Lie = 1.067f;
    const FLife Lying = Fall(Lie, Lie), Gone = Fall(Lie + FadeSeconds, Lie);
    TestTrue(TEXT("A dead body lies down through its death clip at full size"), Lying.Scale == 1.f && Lying.Sink == 0.f && !Lying.bGone);
    TestTrue(TEXT("Then it sinks and shrinks away"), Gone.bGone && Gone.Scale == 0.f && Gone.Sink > 0.f);
    TestTrue(TEXT("A non-finite fall age has already vanished"), Fall(NaN, Lie).bGone);

    int64 SeenReceipt=0;
    TestTrue(TEXT("A new receipt confirms once while fresh"), LDHitFeel::TakeFreshReceipt(SeenReceipt,1000,1100));
    TestFalse(TEXT("The same or an older receipt cannot replay"), LDHitFeel::TakeFreshReceipt(SeenReceipt,1000,1100)
        || LDHitFeel::TakeFreshReceipt(SeenReceipt,900,1100));
    TestTrue(TEXT("An older receipt cannot lower the watermark"), SeenReceipt==1000);
    TestFalse(TEXT("A future receipt waits for the authority clock"), LDHitFeel::TakeFreshReceipt(SeenReceipt,1200,1100));
    TestTrue(TEXT("The future receipt can confirm once the clock catches up"), LDHitFeel::TakeFreshReceipt(SeenReceipt,1200,1200));
    TestFalse(TEXT("An old first-seen receipt is primed without playback"), LDHitFeel::TakeFreshReceipt(SeenReceipt,1400,1400+LDHitFeel::FreshMs));
    TestTrue(TEXT("A stale receipt still advances its watermark"), SeenReceipt==1400);
    LDHitFeel::FTuning Tuning;
    Tuning.StopSeconds=.06f;Tuning.CritStopSeconds=.1f;Tuning.KillStopSeconds=.16f;Tuning.BreakStopSeconds=.09f;
    Tuning.KickCm=6.f;Tuning.KillPushShare=.04f;Tuning.SparkScale=1.4f;Tuning.CritSparkScale=2.2f;
    const LDHitFeel::FConfirm Plain=LDHitFeel::ConfirmOf(Tuning,0), Crit=LDHitFeel::ConfirmOf(Tuning,LDObservation::Critical),
        Break=LDHitFeel::ConfirmOf(Tuning,LDObservation::ShieldBroken),
        Kill=LDHitFeel::ConfirmOf(Tuning,LDObservation::Critical|LDCombatCues::DealtLethal);
    TestTrue(TEXT("A critical hit holds, flares and kicks harder"),
        Plain.Tier==LDHitFeel::ETier::Normal && Plain.StopSeconds==.06f && Plain.KickCm==6.f
        && Crit.Tier==LDHitFeel::ETier::Critical && Crit.StopSeconds==.1f && Crit.SparkScale==2.2f && Crit.KickCm==9.f);
    TestTrue(TEXT("A kill outweighs a critical hit, pushes in instead of kicking, and a broken shield sits between"),
        Kill.Tier==LDHitFeel::ETier::Kill && Kill.StopSeconds==.16f && Kill.KickCm==0.f && Kill.PushShare==.04f && Crit.PushShare==0.f
        && Break.Tier==LDHitFeel::ETier::ShieldBreak && Break.StopSeconds==.09f);
    // A supersonic skill flight's hit holds like a critical hit and kicks the camera twice the base (12 cm at 6 cm).
    const LDHitFeel::FConfirm Sonic=LDHitFeel::ConfirmOf(Tuning,0,true), SonicKill=LDHitFeel::ConfirmOf(Tuning,LDCombatCues::DealtLethal,true);
    TestTrue(TEXT("A supersonic hit holds 100 ms and kicks 12 cm; a kill keeps its own longer hold and its push-in"),
        Sonic.StopSeconds==.1f && Sonic.SparkScale==2.2f && Sonic.KickCm==12.f && SonicKill.StopSeconds==.16f
        && SonicKill.KickCm==0.f && SonicKill.PushShare==.04f
        && LDHitFeel::ConfirmOf(Tuning,0,false).KickCm==Plain.KickCm);
    // The 王牌·E unlock rite: a new match primes; the third slot opening plays once; the first E release after it kicks back
    // once; a Q release in between and a later E release do nothing.
    {
        LDHitFeel::FAceRite Rite;
        using EStep=LDHitFeel::EAceRiteStep;
        const bool bPrimed=LDHitFeel::AdvanceAceRite(Rite,7,2,1000,false)==EStep::None;
        const bool bUnlocked=LDHitFeel::AdvanceAceRite(Rite,7,3,1000,false)==EStep::Unlocked
            &&LDHitFeel::AdvanceAceRite(Rite,7,3,1000,false)==EStep::None;
        const bool bQFirst=LDHitFeel::AdvanceAceRite(Rite,7,3,2000,false)==EStep::None;
        const bool bShot=LDHitFeel::AdvanceAceRite(Rite,7,3,3000,true)==EStep::FirstShot
            &&LDHitFeel::AdvanceAceRite(Rite,7,3,4000,true)==EStep::None;
        const bool bJoined=LDHitFeel::AdvanceAceRite(Rite,8,3,0,false)==EStep::None&&LDHitFeel::AdvanceAceRite(Rite,8,3,500,true)==EStep::None;
        TestTrue(TEXT("The ace rite plays its unlock once and its recoil on the first E release only"),
            bPrimed&&bUnlocked&&bQFirst&&bShot&&bJoined&&LDHitFeel::AceRecoilKickCm==-10.f);
        float Pitch=1.f;
        TestTrue(TEXT("The rite's voices are the lowered toggle click and prop blast"),
            LDAudioFeel::AceRiteCue(false,Pitch)==ELDAudioCue::UIToggleAttack&&Pitch<1.f
            &&LDAudioFeel::AceRiteCue(true,Pitch)==ELDAudioCue::PropBlast&&Pitch<1.f);
    }
    // 战术专精: the release of a slot set to it carries the Tactical mark, and every observer tints it the shield's cyan-white
    // (its element moves to the accent).
    {
        FLDDemoTargetDefinition Target;
        Target.Mode=ELDDemoTargetMode::Self;
        FLDDemoAbilityValues Values;
        const FLDObservedCastView Loud=LDCastLook::Compose(Target,Values,10000,{},LDCastLook::FThreatTerms());
        const FLDObservedCastView Quiet=LDCastLook::Compose(Target,Values,10000,{},LDCastLook::FThreatTerms(),{},true);
        const LDHitVfx::FSkillLook LoudLook=LDHitVfx::CastLookOf(Loud),QuietLook=LDHitVfx::CastLookOf(Quiet);
        TestTrue(TEXT("A 战术专精 cast is marked and tinted cyan-white"),!LDCastLook::Marks(Loud,LDCastLook::Tactical)
            &&LDCastLook::Marks(Quiet,LDCastLook::Tactical)&&QuietLook.bElement&&QuietLook.Tint.Equals(LDHitVfx::TacticalTint)
            &&!LoudLook.Tint.Equals(LDHitVfx::TacticalTint));
    }
    // The speed look of a directional flight (LDSliceVfx::FlightTierLookOf): heavy is fatter and drops dust, fast and
    // supersonic trail a wake, only supersonic bursts its ring.
    {
        const LDSliceVfx::FFlightTierLook Standard=LDSliceVfx::FlightTierLookOf(0),Heavy=LDSliceVfx::FlightTierLookOf(1),
            Fast=LDSliceVfx::FlightTierLookOf(2),Supersonic=LDSliceVfx::FlightTierLookOf(3);
        TestTrue(TEXT("The standard flight is the authored one"),Standard.WidthScale==1.f&&Standard.DustEverySeconds==0.f
            &&Standard.WakeWidth==0.f&&Standard.BoomRingScale==0.f);
        TestTrue(TEXT("A heavy flight is fatter and rolls dust"),Heavy.WidthScale>1.f&&Heavy.DustEverySeconds>0.f&&Heavy.DustScale>0.f
            &&Heavy.WakeWidth==0.f&&Heavy.BoomRingScale==0.f);
        TestTrue(TEXT("A fast flight is thinner in a wake, without a ring"),Fast.WidthScale<1.f&&Fast.WakeWidth>0.f&&Fast.BoomRingScale==0.f);
        TestTrue(TEXT("A supersonic flight is thinnest, its wake widest, and it rings"),Supersonic.WidthScale<Fast.WidthScale
            &&Supersonic.WakeWidth>Fast.WakeWidth&&Supersonic.BoomRingScale>0.f);
    }
    TestTrue(TEXT("The authority keeps the strongest receipt of one instant: kill, critical, broken shield, then any hit"),
        LDCombatCues::DealtRank(LDCombatCues::DealtLethal)>LDCombatCues::DealtRank(LDObservation::Critical|LDObservation::ShieldBroken)
        && LDCombatCues::DealtRank(LDObservation::Critical)>LDCombatCues::DealtRank(LDObservation::ShieldBroken)
        && LDCombatCues::DealtRank(LDObservation::ShieldBroken)>LDCombatCues::DealtRank(LDObservation::ShieldAbsorbed)
        && LDCombatCues::DealtRank(LDObservation::ShieldAbsorbed)==LDCombatCues::DealtRank(0));
    // A confirmed prediction hands over to the authority's start even within the jitter window of a repeated report.
    ULDHumanoidVisualComponent* Handover=NewObject<ULDHumanoidVisualComponent>();
    Handover->Clock=2.1;
    Handover->SetCue(1,0.f,.3f);
    Handover->SetCue(1,.1f,.3f);
    TestTrue(TEXT("An earlier report of the same swing is jitter"),FMath::IsNearlyEqual(Handover->ActionOnset,2.1));
    Handover->SetCue(1,.1f,.3f,false,true);
    TestTrue(TEXT("The handover adopts the authority's earlier start"),FMath::IsNearlyEqual(Handover->ActionOnset,2.0));
    TestTrue(TEXT("Each receipt names its own onomatopoeia"),
        LDHitFeel::Word(0)==TEXT("啪！") && LDHitFeel::Word(LDObservation::ShieldAbsorbed)==TEXT("铛！")
        && LDHitFeel::Word(LDObservation::Critical|LDObservation::ShieldAbsorbed)==TEXT("暴击！")
        && LDHitFeel::Word(LDObservation::ShieldBroken)==TEXT("破盾！")
        && LDHitFeel::Word(LDCombatCues::DealtLethal)==TEXT("终结！")
        && LDHitFeel::Word(LDCombatCues::DealtLethal|LDObservation::Critical)==TEXT("终结！"));
    TestTrue(TEXT("A lethal blow outranks a critical one in the same instant"),
        LDCombatCues::DealtRank(LDCombatCues::DealtLethal)>LDCombatCues::DealtRank(LDObservation::Critical));
    FLDDamageEvaluation Dealt, Absorbed;
    Dealt.DamageP2=100;
    TestTrue(TEXT("The lethal receipt bit only marks a blow that dealt damage"),
        (LDCombatCues::ClassifyDealt(false,0,Dealt,true) & LDCombatCues::DealtLethal)!=0
        && (LDCombatCues::ClassifyDealt(false,0,Absorbed,true) & LDCombatCues::DealtLethal)==0
        && (LDCombatCues::ClassifyDealt(false,0,Dealt,false) & LDCombatCues::DealtLethal)==0);
    LDHitFeel::ResetAll();
    TestTrue(TEXT("Stepping moves one step and stops at the ends of the range"),
        LDHitFeel::Step(0,1) && FMath::IsNearlyEqual(LDHitFeel::Read().StopSeconds,.07f) && !LDHitFeel::IsAllDefault());
    int32 Guard=0;
    while(LDHitFeel::Step(0,-1) && ++Guard<100){}
    TestTrue(TEXT("The bottom of the range is zero and refuses another step"), LDHitFeel::Value(0)==0.f && !LDHitFeel::Step(0,-1));
    const TConstArrayView<LDHitFeel::FField> FeelFields=LDHitFeel::Fields();
    const int32 Words=FeelFields.IndexOfByPredicate([](const LDHitFeel::FField& F){ return FCString::Strcmp(F.ConsoleName,TEXT("ld.Feel.Words"))==0; });
    TestTrue(TEXT("A switch flips between on and off"),
        Words!=INDEX_NONE && LDHitFeel::Step(Words,-1) && !LDHitFeel::Read().bWords && LDHitFeel::Current(Words)==TEXT("关"));
    const int32 CastScale=FeelFields.IndexOfByPredicate([](const LDHitFeel::FField& F){ return FCString::Strcmp(F.ConsoleName,TEXT("ld.Feel.CastScale"))==0; });
    const float BeforeCastScale=LDHitFeel::Read().CastScale;
    TestTrue(TEXT("Stepping cast charge size changes its live visual setting"),
        CastScale!=INDEX_NONE && LDHitFeel::Step(CastScale,1) && LDHitFeel::Read().CastScale>BeforeCastScale);
    const int32 ConfirmVolume=FeelFields.IndexOfByPredicate([](const LDHitFeel::FField& F){ return FCString::Strcmp(F.ConsoleName,TEXT("ld.Feel.ConfirmVolume"))==0; });
    const float BeforeConfirmVolume=LDHitFeel::Read().ConfirmVolume;
    TestTrue(TEXT("Stepping the hit confirmation volume changes the live audio setting"),
        ConfirmVolume!=INDEX_NONE && LDHitFeel::Step(ConfirmVolume,-1) && LDHitFeel::Read().ConfirmVolume<BeforeConfirmVolume);
    LDHitFeel::ResetAll();
    TestTrue(TEXT("Reset returns every field to its starting value"), LDHitFeel::IsAllDefault() && LDHitFeel::Read().bWords
        && LDHitFeel::Read().bPredictSwing && LDHitFeel::Read().PredictGraceMs==150);

    // The own swing prediction: starts when due and engaged, confirms on the authority's start, else withdraws.
    using LDHitFeel::ESwingStep;
    LDHitFeel::FSwingFacts Due;
    Due.bEnabled=Due.bCurrent=Due.bEngaged=true;
    Due.NowMs=1000; Due.NextAttackAtMs=1000; Due.GraceMs=200;
    LDHitFeel::FSwingPrediction Swing;
    LDHitFeel::FSwingFacts NotDue=Due; NotDue.NowMs=999;
    TestTrue(TEXT("No swing is predicted before the cadence is due"), LDHitFeel::AdvanceSwing(Swing,NotDue)==ESwingStep::None && !Swing.bActive);
    LDHitFeel::FSwingFacts SwingOff=Due; SwingOff.bEnabled=false;
    TestTrue(TEXT("The switch off predicts nothing"), LDHitFeel::AdvanceSwing(Swing,SwingOff)==ESwingStep::None && !Swing.bActive);
    TestTrue(TEXT("A due, engaged swing starts at once"),
        LDHitFeel::AdvanceSwing(Swing,Due)==ESwingStep::Started && Swing.bActive && Swing.KeyAtMs==1000 && Swing.StartedAtMs==1000);
    LDHitFeel::FSwingFacts Holding=Due; Holding.NowMs=1150;
    TestTrue(TEXT("A started swing waits within its grace"), LDHitFeel::AdvanceSwing(Swing,Holding)==ESwingStep::None && Swing.bActive);
    LDHitFeel::FSwingFacts Started=Holding; Started.LastBasicStartMs=1040; Started.NextAttackAtMs=1840;
    TestTrue(TEXT("The authority's start at or after the key confirms it"),
        LDHitFeel::AdvanceSwing(Swing,Started)==ESwingStep::Confirmed && !Swing.bActive && Swing.SpentKeyAtMs==1000);
    LDHitFeel::FSwingPrediction Lapsed;
    LDHitFeel::AdvanceSwing(Lapsed,Due);
    LDHitFeel::FSwingFacts Timeout=Due; Timeout.NowMs=1201;
    TestTrue(TEXT("No authority start within the grace withdraws it and never predicts that key again while engaged"),
        LDHitFeel::AdvanceSwing(Lapsed,Timeout)==ESwingStep::Withdrawn && !Lapsed.bActive
        && LDHitFeel::AdvanceSwing(Lapsed,Timeout)==ESwingStep::None && !Lapsed.bActive);
    LDHitFeel::FSwingFacts Apart=Timeout; Apart.bEngaged=false;
    LDHitFeel::AdvanceSwing(Lapsed,Apart);
    TestTrue(TEXT("Engaging again may predict the same due swing again"), LDHitFeel::AdvanceSwing(Lapsed,Timeout)==ESwingStep::Started);
    for (int32 Case=0; Case<3; ++Case)
    {
        LDHitFeel::FSwingPrediction Cut;
        LDHitFeel::AdvanceSwing(Cut,Due);
        LDHitFeel::FSwingFacts Next=Due;
        Next.NowMs=1050;
        if (Case==0) { Next.bBusy=true; } else if (Case==1) { Next.bBlocked=true; } else { Next.bEngaged=false; }
        TestTrue(FString::Printf(TEXT("A cast or dash, a basic block or a disengaged order withdraws it (case %d)"),Case),
            LDHitFeel::AdvanceSwing(Cut,Next)==ESwingStep::Withdrawn && !Cut.bActive);
    }
    LDHitFeel::FSwingPrediction First;
    LDHitFeel::FSwingFacts Fresh=Due; Fresh.NextAttackAtMs=0;
    TestTrue(TEXT("A life's first swing (no cadence, no start yet) is predicted"),
        LDHitFeel::AdvanceSwing(First,Fresh)==ESwingStep::Started && First.StartedAtMs==1000);
    TestTrue(TEXT("The predicted pose holds short of the release flash"),
        FMath::IsNearlyEqual(LDHitFeel::SwingHoldSeconds(400),.3f) && LDHitFeel::SwingHoldSeconds(400)<.4f*.8f && LDHitFeel::SwingHoldSeconds(-5)==0.f);

    TestTrue(TEXT("A withdrawn swing rewinds to rest and then ends"),
        FMath::IsNearlyEqual(LDBodyMotion::RetractAge(.3f,0.f),.3f) && LDBodyMotion::RetractAge(.3f,LDBodyMotion::RetractSeconds*.5f)<.3f
        && LDBodyMotion::RetractAge(.3f,LDBodyMotion::RetractSeconds)<0.f && LDBodyMotion::RetractAge(.3f,-.01f)<0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDChargeWindupVisualTest, "Lockdown.Rules.DemoBodyMotion.ChargeWindupFX",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDChargeWindupVisualTest::RunTest(const FString&)
{
    const bool bRendering = FApp::CanEverRender() && !FParse::Param(FCommandLine::Get(), TEXT("nullrhi"));
    FLDTestWorld ChargeWorld(true, LDTestWorld::Bare().RequiresHitProxies(false).CreatePhysicsScene(true).CreateFXSystem(bRendering));
    UWorld* World = ChargeWorld.World;
    if (!TestNotNull(TEXT("Charge presentation test world"), World)) { return false; }

    ULDImpactFxSubsystem* Fx = World->GetSubsystem<ULDImpactFxSubsystem>();
    if (!TestNotNull(TEXT("Charge presentation subsystem"), Fx)) { return false; }
    UPrimaryAssetLabel* Label = LoadObject<UPrimaryAssetLabel>(nullptr,
        TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/特效_玩家蓄力.特效_玩家蓄力"));
    if (!TestNotNull(TEXT("Charge catalog label resolves"), Label)
        || !TestEqual(TEXT("Charge label holds one system"), Label->ExplicitAssets.Num(), 1)) { return false; }
    UNiagaraSystem* System = Cast<UNiagaraSystem>(Label->ExplicitAssets[0].LoadSynchronous());
    if (!TestNotNull(TEXT("Charge system resolves from the real game catalog"), System)) { return false; }
    TestEqual(TEXT("Charge uses the player's selected Niagara asset"), System->GetPathName(),
        FString(TEXT("/Game/Gunsmith_VFX_Pack/VFX/Perfect_Shot_VFX/NS_Perfect_Shot_Start1.NS_Perfect_Shot_Start1")));
    if (!bRendering)
    {
        AddInfo(TEXT("The Niagara lifecycle assertions require a rendering RHI; use -RenderOffscreen to run them."));
        return true;
    }

    TestTrue(TEXT("The renderer resolves the same charge system"), Fx->GetChargeSystem() == System);
    ALDCharacter* Player = World->SpawnActor<ALDCharacter>();
    if (!TestNotNull(TEXT("Charge fixture player"), Player)) { return false; }
    ULDHumanoidVisualComponent* Visual = Player->Body;
    Visual->SetVisibility(true, true);
    Visual->SetHiddenInGame(false, true);
    Visual->HeightCm = 200.f;
    Visual->HalfHeight = 90.f;
    FLDObservedCastView Cast;
    Cast.Delivery = uint8(ELDDemoTargetMode::DirectionProjectile) + 1;
    Visual->SetCast(Cast);
    Visual->Clock = 5.;
    Visual->SetCue(2, 0.f, 1.f);
    Visual->UpdateCharge(1.f);
    TestNull(TEXT("An ordinary projectile windup has no Charge effect"), Visual->ChargeEffect.Get());

    Cast.Threat = LDCastLook::ChargeWindup;
    Visual->SetCast(Cast);
    Visual->UpdateCharge(1.f);
    UNiagaraComponent* Charge = Visual->ChargeEffect.Get();
    if (!TestNotNull(TEXT("A marked contender starts charging"), Charge)) { return false; }
    TestTrue(TEXT("The charge plays at the centre of the visible body"), Charge->IsActive()
        && Charge->GetAsset() == System && Charge->GetAttachParent() == Visual->Pivot
        && Charge->GetRelativeLocation().Equals(FVector(0,0,10)));
    Visual->Clock = 5.75;
    Visual->SetCue(2, .75f, 1.f);
    Visual->UpdateCharge(1.f);
    TestTrue(TEXT("Repeated observations retain one playing effect"), Visual->ChargeEffect == Charge && Charge->IsActive());
    Visual->Clock = 6.;
    Visual->UpdateCharge(1.f);
    TestFalse(TEXT("The release boundary ends the particle system"), Charge->IsActive());

    Visual->Clock = 8.;
    Visual->SetCue(2, 0.f, 1.f);
    Visual->UpdateCharge(1.f);
    TestTrue(TEXT("A later cast restarts the charge"), Charge->IsActive());
    Visual->SetCue(0);
    Visual->UpdateCharge(1.f);
    TestFalse(TEXT("Cancel before release cuts charge"), Charge->IsActive());
    Visual->SetCue(2, 0.f, 1.f);
    Visual->UpdateCharge(1.f);
    TestTrue(TEXT("Casting after cancellation can charge again"), Charge->IsActive());
    Visual->SetVisibility(false, true);
    TestFalse(TEXT("Hiding the visual clears a live charge immediately"), Charge->IsActive());
    Visual->UpdateCharge(1.f);
    TestFalse(TEXT("A hidden cast cannot restart the effect"), Charge->IsActive());
    Visual->SetCampBody(true);
    Visual->SetVisibility(true, true);
    Visual->UpdateCharge(1.f);
    TestFalse(TEXT("A camp creature never plays the player Charge effect"), Charge->IsActive());
    Visual->UnregisterComponent();
    TestNull(TEXT("Unregister releases the body-owned Niagara component"), Visual->ChargeEffect.Get());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMeltSequenceTest, "Lockdown.Rules.DemoBodyMotion.MeltSequence",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDMeltSequenceTest::RunTest(const FString&)
{
    if (!FApp::CanEverRender() || FParse::Param(FCommandLine::Get(), TEXT("nullrhi")))
    {
        AddInfo(TEXT("Use -RenderOffscreen to exercise the live Niagara instances."));
        return true;
    }
    UWorld::InitializationValues Init;
    Init.AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(true);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Init);
    if (!TestNotNull(TEXT("Melt test world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ALDCharacter* Player = World->SpawnActor<ALDCharacter>();
    if (!TestNotNull(TEXT("Melt target"), Player))
    {
        World->DestroyWorld(false);
        GEngine->DestroyWorldContext(World);
        return false;
    }
    ULDHumanoidVisualComponent* Body = Player->Body;
    static const FLDArtCharacter Look;
    Body->Art = &Look;
    Body->HalfHeight = 90.f;
    Body->HeightCm = 180.f;
    Body->SetVisibility(true, true);
    Body->SetHiddenInGame(false, true);
    const FVector Start(100, 200, 300);
    const FVector Moved(800, 200, 300);
    Body->SetWorldLocation(Start);

    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(([this, World, Body, Start, Moved, Step = 0, Frame = MAX_uint64]() mutable
    {
        if (Frame == GFrameCounter) { return false; }
        Frame = GFrameCounter;
        const auto Count = [World](FName Name, FVector Location)
        {
            int32 Matches = 0;
            for (TObjectIterator<UNiagaraComponent> It; It; ++It)
            {
                if (IsValid(*It) && It->GetWorld() == World && It->IsRegistered() && It->GetAsset()
                    && It->GetAsset()->GetFName() == Name && It->GetComponentLocation().Equals(Location, .1f)) { ++Matches; }
            }
            return Matches;
        };
        const FName Hail(TEXT("NS_AOE_Hail1")), Meteor(TEXT("NS_AOE_Meteoroid_lite2"));
        const FVector Feet = Start - FVector(0,0,90), MovedFeet = Moved - FVector(0,0,90);
        const float Delta[] = {.85f, .79f, .011f, 3.18f, .021f};
        World->GetTimerManager().Tick(Delta[Step]);
        if (Step == 0 || Step == 1)
        {
            Body->SetReaction(uint8(ELDCombatReaction::Melt), uint8(ELDCombatElement::Fire), Step == 0 ? 0.f : .1f, 10.);
        }
        if (Step == 1) { Body->SetWorldLocation(Moved); }
        Body->Animate(FVector::ZeroVector, Delta[Step]);
        if (Step == 0)
        {
            TestEqual(TEXT("Hail starts at the original feet"), Count(Hail, Feet), 1);
            TestEqual(TEXT("Meteor does not start with hail"), Count(Meteor, Feet), 0);
        }
        if (Step == 1)
        {
            TestEqual(TEXT("Repeat report does not restart hail"), Count(Hail, MovedFeet), 0);
            TestEqual(TEXT("No meteor before 0.8 seconds"), Count(Meteor, MovedFeet), 0);
        }
        if (Step == 2)
        {
            TestEqual(TEXT("Meteor starts at the moving target's current feet"), Count(Meteor, MovedFeet), 1);
            TestEqual(TEXT("Meteor does not use the original impact point"), Count(Meteor, Feet), 0);
            Body->SetReaction(uint8(ELDCombatReaction::Melt), uint8(ELDCombatElement::Chill), 0.f, 10.801);
            Body->Animate(FVector::ZeroVector, 0.f);
            TestEqual(TEXT("A second reaction has its own hail"), Count(Hail, MovedFeet), 1);
        }
        if (Step == 4)
        {
            TestEqual(TEXT("First hail is gone at four seconds"), Count(Hail, Feet), 0);
            TestEqual(TEXT("Only the second meteor survives the first reaction's deadline"), Count(Meteor, MovedFeet), 1);
            TestEqual(TEXT("The second hail keeps its own deadline"), Count(Hail, MovedFeet), 1);
            World->DestroyWorld(false);
            GEngine->DestroyWorldContext(World);
            return true;
        }
        ++Step;
        return false;
    })));
    return true;
}



IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBodyMotionSliceLayersTest, "Lockdown.Rules.DemoBodyMotion.SliceLayers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBodyMotionSliceLayersTest::RunTest(const FString& Parameters)
{
    using namespace LDSliceVfx;
    const FVector Chest(0,0,120), Feet(0,0,0), Dir(1,0,0), From(-300,0,120);
    FLook Own; Own.bOwn=Own.bFocus=true;
    FLook Other;
    const auto Find=[](const FRecipe& Recipe, ETex Tex, EPlace Place)
    { return Recipe.Layers.FindByPredicate([Tex,Place](const FLayer& Layer){ return Layer.Tex==Tex && Layer.Place==Place; }); };
    TestTrue(TEXT("The slice shows unflagged plain, water, electric and fire hits; any outcome flag or other look keeps the hit layers"),
        ShowsHit(ELDObservedHitLook::None,0) && ShowsHit(ELDObservedHitLook::Water,0) && ShowsHit(ELDObservedHitLook::Electric,0)
        && ShowsHit(ELDObservedHitLook::Fire,0) && !ShowsHit(ELDObservedHitLook::Magic,0) && !ShowsHit(ELDObservedHitLook::None,LDObservation::Critical)
        && !ShowsHit(ELDObservedHitLook::Water,LDObservation::ShieldAbsorbed) && !ShowsHit(ELDObservedHitLook::Electric,LDObservation::Parried));
    // The basic and finisher hits and the swing are generated Niagara systems; the slice keeps the skill burst, water's
    // follow-through and the ground contact lights.
    const FRecipe Basic=Impact(EStrike::Basic,Chest,Feet,Dir,From,false,Own), Finisher=Impact(EStrike::Finisher,Chest,Feet,Dir,From,false,Own);
    const FRecipe Skill=Impact(EStrike::Skill,Chest,Feet,Dir,From,false,Own);
    const FLayer* SkillHit=Find(Skill,ETex::HitSkill,EPlace::Facing);
    TestTrue(TEXT("Basic and finisher hits leave no slice layer (they are the Niagara Hit)"), Basic.Layers.IsEmpty() && Finisher.Layers.IsEmpty());
    TestTrue(TEXT("Physical strikes are the soft orange for the local player's own and a pale ivory for others'"),
        StrikeTint(Own).B<StrikeTint(Own).R*.5f && StrikeTint(Other).B>StrikeTint(Other).R*.8f);
    TestTrue(TEXT("The skill burst points along the strike with its hit point at the sheet's pivot"),
        SkillHit && SkillHit->Dir.Equals(Dir) && FMath::IsNearlyEqual(SkillHit->Pivot,.3f) && SkillHit->bTop);
    TestTrue(TEXT("A water hit leaves no slice layer (it is the Niagara WaterHit)"), Impact(EStrike::Hose,Chest,Feet,Dir,From,false,Own).Layers.IsEmpty());
    const FRecipe Zap=Impact(EStrike::Zap,Chest,Feet,Dir,From,false,Own), Bounce=Impact(EStrike::Zap,Chest,Feet,Dir,From,true,Own);
    TestTrue(TEXT("A zap lights the ground under its target over a faint scorch, a bounce target's a little smaller; the link, burst and sparks are the Niagara Chain"),
        !Find(Zap,ETex::HitSkill,EPlace::Facing) && Find(Zap,ETex::ChainAGroundGlow,EPlace::Flat) && Find(Zap,ETex::ChainBScorchDash,EPlace::Flat)
        && Find(Bounce,ETex::ChainAGroundGlow,EPlace::Flat) && Find(Bounce,ETex::ChainAGroundGlow,EPlace::Flat)->SizeCm<Find(Zap,ETex::ChainAGroundGlow,EPlace::Flat)->SizeCm);
    FLook Reduced=Own; Reduced.EffectScale=.45f;
    TestTrue(TEXT("Reduced effects drop the optional contact lights"), Impact(EStrike::Zap,Chest,Feet,Dir,From,false,Reduced).Layers.IsEmpty());
    FLook Off=Own; Off.Size=0.f;
    TestTrue(TEXT("A zero tuning or no strike shows nothing"), Impact(EStrike::Zap,Chest,Feet,Dir,From,false,Off).Layers.IsEmpty()
        && Impact(EStrike::None,Chest,Feet,Dir,From,false,Own).Layers.IsEmpty());
    const FLayer& Spark=*SkillHit;
    TestTrue(TEXT("Flipbooks step at their authored rate and hold their last frame"),
        Evaluate(Spark,0.f).Frame==0.f && Evaluate(Spark,.1f).Frame==2.f && Evaluate(Spark,Spark.Seconds-.01f).Frame==15.f
        && IsOver(Spark,Spark.Seconds) && !IsOver(Spark,0.f));
    TestTrue(TEXT("Every generated system has its package under the generated folder"),
        SystemPackage(ESystem::Chain)==FString(GeneratedFolder)/TEXT("NS_LDChain") && SystemPackage(ESystem::Field).StartsWith(GeneratedFolder)
        && FCString::Strlen(SystemName(ESystem::Count))==0);
    TestTrue(TEXT("The effects' element inks are their own tokens; shock keeps the approved chain's value"),
        ElementInk(uint8(ELDCombatElement::Shock))==FLinearColor(FColor(0xFF,0xD2,0x3D)) && LDHitVfx::ElementTint(uint8(ELDCombatElement::Water))==ElementInk(uint8(ELDCombatElement::Water))
        && ElementInk(uint8(ELDCombatElement::Water)).B>ElementInk(uint8(ELDCombatElement::Water)).R);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBodyMotionHitLayersTest, "Lockdown.Rules.DemoBodyMotion.HitLayers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBodyMotionHitLayersTest::RunTest(const FString& Parameters)
{
    using namespace LDHitVfx;
    auto Has=[](const FRecipe& Recipe, EMask Mask, EPlace Place)
    { return Recipe.Layers.ContainsByPredicate([Mask,Place](const FLayer& Layer){ return Layer.Mask==Mask && Layer.Place==Place; }); };
    // The shaped layers are checked on a reaction's recipe (LDHitVfx::ForReaction), the one the game still draws.
    const FRecipe React=ForReaction(uint8(ELDCombatElement::Fire),1.f);
    const float NaN=std::numeric_limits<float>::quiet_NaN();
    TestTrue(TEXT("A zero or invalid effect scale shows nothing"),
        ForReaction(uint8(ELDCombatElement::Fire),0.f).Layers.IsEmpty() && ForReaction(uint8(ELDCombatElement::Fire),NaN).Layers.IsEmpty());
    for (uint8 ElementId=1; ElementId<LDCombatElementCount; ++ElementId)
    {
        TestTrue(TEXT("Every reaction fits the fixed layer budget"), ForReaction(ElementId,1.f).Layers.Num()<=MaxLayers);
    }
    const FLayer* PlainStar=React.Layers.FindByPredicate([](const FLayer& L){ return L.Place==EPlace::Sprite; });
    if (!TestNotNull(TEXT("A reaction flashes a sprite"), PlainStar)) { return false; }
    const FLayer& Star=*PlainStar;
    TestTrue(TEXT("Brightness rises to its peak, fades and ends at its duration; scale grows towards its end"),
        Brightness(Star,-.01f)==0.f && FMath::IsNearlyEqual(Brightness(Star,Star.PeakAt*Star.Seconds),1.f,.01f)
        && Brightness(Star,.8f*Star.Seconds)<Brightness(Star,.4f*Star.Seconds) && Brightness(Star,Star.Seconds)==0.f
        && ScaleAt(Star,0.f)<ScaleAt(Star,Star.Seconds) && FMath::IsNearlyEqual(ScaleAt(Star,Star.Seconds),Star.ToScale));
    const FLayer* Echo=React.Layers.FindByPredicate([](const FLayer& L){ return L.bOptional; });
    TestTrue(TEXT("A delayed layer stays dark until its delay"), Echo && Brightness(*Echo,Echo->DelaySeconds*.5f)==0.f && Brightness(*Echo,Echo->DelaySeconds+.02f)>0.f);
    // Distance compensation is one factor for every sprite: far away the flash holds 60 px of 1080 lines; up close nothing
    // grows.
    const float Far=SpriteCompensation(2000.f,90.f);
    const float PlainFar=PlainStar->SizeCm*PlainStar->ToScale*Far;
    const float ViewCm=2.f*2000.f*FMath::Tan(FMath::DegreesToRadians(45.f));
    TestTrue(TEXT("Far away a sprite grows to hold its least size on screen"), Far>1.f && PlainFar/ViewCm*1080.f>=MinSpritePx-.5f);
    TestTrue(TEXT("Up close or with an invalid view nothing is compensated"), SpriteCompensation(100.f,90.f)==1.f
        && SpriteCompensation(NaN,90.f)==1.f && SpriteCompensation(2000.f,0.f)==1.f);
    // Saved and live tuning reach the layers; an impact size or duration of zero turns them off.
    LDHitFeel::ResetAll();
    const LDHitFeel::FTuning Start=LDHitFeel::Read();
    const FLayerTuning Neutral=TuningOf(Start,1.f,1.f,1.f);
    TestTrue(TEXT("At the starting controls and neutral asset values the layers are unchanged"), FMath::IsNearlyEqual(Neutral.Size,1.f)
        && FMath::IsNearlyEqual(Neutral.Seconds,1.f) && FMath::IsNearlyEqual(Neutral.Glow,1.f)
        && FMath::IsNearlyEqual(ForReaction(uint8(ELDCombatElement::Fire),1.f,Neutral).Layers[0].SizeCm,React.Layers[0].SizeCm));
    LDHitFeel::FTuning Bigger=Start; Bigger.ImpactScale*=2.f; Bigger.ImpactSeconds*=2.f;
    const FRecipe Tuned=ForReaction(uint8(ELDCombatElement::Fire),1.f,TuningOf(Bigger,1.f,1.f,.5f));
    TestTrue(TEXT("Live size and duration and the saved glow scale every layer, delays included"),
        Tuned.Layers.Num()==React.Layers.Num() && React.Layers.Num()>=3
        && FMath::IsNearlyEqual(Tuned.Layers[0].SizeCm,2.f*React.Layers[0].SizeCm) && FMath::IsNearlyEqual(Tuned.Layers[0].Seconds,2.f*React.Layers[0].Seconds)
        && FMath::IsNearlyEqual(Tuned.Layers[2].DelaySeconds,2.f*React.Layers[2].DelaySeconds) && Tuned.Layers[0].Glow.R<React.Layers[0].Glow.R);
    LDHitFeel::FTuning NoSize=Start; NoSize.ImpactScale=0.f;
    LDHitFeel::FTuning NoTime=Start; NoTime.ImpactSeconds=0.f;
    TestTrue(TEXT("An impact size or duration of zero, or a zero asset value, shows no layers"),
        ForReaction(uint8(ELDCombatElement::Fire),1.f,TuningOf(NoSize,1.f,1.f,1.f)).Layers.IsEmpty()
        && ForReaction(uint8(ELDCombatElement::Fire),1.f,TuningOf(NoTime,1.f,1.f,1.f)).Layers.IsEmpty()
        && ForReaction(uint8(ELDCombatElement::Fire),1.f,TuningOf(Start,0.f,1.f,1.f)).Layers.IsEmpty());
    const FScreenFlash KillFlash=ScreenFlashOf(LDCombatCues::DealtLethal|LDObservation::Critical,false);
    const FScreenFlash CritFlash=ScreenFlashOf(LDObservation::Critical,false);
    TestTrue(TEXT("A kill flashes red over a critical hit's gold, a broken shield cyan, an ordinary hit nothing"),
        KillFlash.Colour.R>KillFlash.Colour.G*4.f && CritFlash.Colour.G>CritFlash.Colour.B && ScreenFlashOf(LDObservation::ShieldBroken,false).Colour.B>.5f
        && ScreenFlashOf(0,false).Seconds==0.f && KillFlash.Fringe>CritFlash.Fringe);
    TestTrue(TEXT("Reduced effects turn the screen flash off; the flash fades out over its duration"),
        ScreenFlashOf(LDCombatCues::DealtLethal,true).Seconds==0.f && ScreenFlashAlpha(KillFlash,0.f)==KillFlash.Colour.A
        && ScreenFlashAlpha(KillFlash,KillFlash.Seconds*.5f)<KillFlash.Colour.A && ScreenFlashAlpha(KillFlash,KillFlash.Seconds)==0.f);
    // The particle kit: every delivery's cast look bursts, element hits and effects have presets, dashes are detected.
    for (const ELDDemoTargetMode Mode : {ELDDemoTargetMode::Self, ELDDemoTargetMode::Unit, ELDDemoTargetMode::DirectionProjectile, ELDDemoTargetMode::GroundPoint})
    {
        FLDObservedCastView ModeCast; ModeCast.Delivery = uint8(Mode) + 1;
        const FSkillLook Skill = CastLookOf(ModeCast);
        TestTrue(FString::Printf(TEXT("Delivery %d has a look that bursts"), int32(Mode)), !Skill.bElement && !BurstOf(Skill.Release, Skill.Tint, 1.f).IsEmpty());
    }
    for (int32 Kind = 0; Kind < int32(EBurst::Count); ++Kind)
    {
        const FBurst Full = BurstOf(EBurst(Kind), FLinearColor::White, 1.f);
        const FBurst Thin = BurstOf(EBurst(Kind), FLinearColor::White, .45f);
        TestTrue(TEXT("Every burst preset shows particles and reduced effects only thin them"), !Full.IsEmpty()
            && Thin.Sparks <= Full.Sparks && Thin.Smoke <= Full.Smoke && Thin.Sparks + Thin.Smoke < Full.Sparks + Full.Smoke
            && Thin.Scale == Full.Scale && Thin.SparkColour == Full.SparkColour);
    }
    TestTrue(TEXT("Embers rise, droplets fall, arcs float"), BurstOf(EBurst::Flame, FLinearColor::White, 1.f).Gravity.Z > 0.
        && BurstOf(EBurst::Splash, FLinearColor::White, 1.f).Gravity.Z < -980. && BurstOf(EBurst::Zap, FLinearColor::White, 1.f).Gravity.IsZero()
        && BurstOf(EBurst::Strike, FLinearColor::White, NaN).IsEmpty());
    EBurst Element;
    FLinearColor ElementTint;
    const FZone Small = ZoneOf(ELDObservedProjectileLook::AreaFire, 150.f, 1.f);
    const FZone Wide = ZoneOf(ELDObservedProjectileLook::AreaFire, 300.f, 1.f);
    TestTrue(TEXT("A ground zone loops particles at a density that follows its area; a flight has a trail instead"),
        Small.bShow && Wide.Rate > 3.f * Small.Rate && ZoneOf(ELDObservedProjectileLook::AreaFire, 150.f, .45f).Rate < Small.Rate
        && !ZoneOf(ELDObservedProjectileLook::Chalk, 150.f, 1.f).bShow && TrailOf(ELDObservedProjectileLook::Chalk, 1.f).bShow
        && !TrailOf(ELDObservedProjectileLook::AreaFire, 1.f).bShow && !ZoneOf(ELDObservedProjectileLook::AreaFire, NaN, 1.f).bShow);
    TestTrue(TEXT("Launches, landings and flight ends have bursts"), AppearBurstOf(ELDObservedProjectileLook::Chalk, Element, ElementTint)
        && Element == EBurst::Muzzle && EndBurstOf(ELDObservedProjectileLook::BookShadow, Element, ElementTint) && Element == EBurst::Slam
        && !EndBurstOf(ELDObservedProjectileLook::AreaFire, Element, ElementTint));
    TestTrue(TEXT("A dash streaks; a run, a knock-back or a fall does not"), IsDashing(1500.f, false, false) && !IsDashing(675.f, false, false)
        && !IsDashing(1500.f, true, false) && !IsDashing(1500.f, false, true));
    TestTrue(TEXT("Taking a hit tints the edge faintly; reduced effects turn it off"), HurtFlashOf(false).Seconds > 0.f
        && HurtFlashOf(false).Colour.A < ScreenFlashOf(LDObservation::Critical, false).Colour.A && HurtFlashOf(true).Seconds == 0.f);
    {
        const FScreenFlash CritEdge = ScreenFlashOf(LDObservation::Critical, false), KillEdge = ScreenFlashOf(LDCombatCues::DealtLethal, false);
        TestTrue(TEXT("Screen flashes keep a gap: inside it only a stronger flash replaces the last one"),
            ScreenFlashReplaces(FScreenFlash(), 0.f, CritEdge) && !ScreenFlashReplaces(CritEdge, .1f, CritEdge) && !ScreenFlashReplaces(CritEdge, .1f, HurtFlashOf(false))
            && ScreenFlashReplaces(CritEdge, .1f, KillEdge) && !ScreenFlashReplaces(KillEdge, .3f, CritEdge)
            && ScreenFlashReplaces(CritEdge, ScreenFlashGapSeconds, CritEdge) && !ScreenFlashReplaces(FScreenFlash(), 0.f, HurtFlashOf(true)));
        TestEqual(TEXT("A critical hit's edge has no lens fringe"), CritEdge.Fringe, 0.f);
    }
    // Element reactions and public ground states use the particle kit in their own colours.
    TestTrue(TEXT("A reaction flashes a cross and rings in its element's colour; reduced effects drop the echo"),
        Has(React,EMask::Cross,EPlace::Sprite) && Has(React,EMask::Ring,EPlace::Ground) && React.Layers[0].Glow.R>React.Layers[0].Glow.B
        && ForReaction(uint8(ELDCombatElement::Water),1.f).Layers[0].Glow.B>ForReaction(uint8(ELDCombatElement::Water),1.f).Layers[0].Glow.R
        && ForReaction(uint8(ELDCombatElement::Fire),.45f).Layers.Num()==React.Layers.Num()-1 && ForReaction(1,NaN).Layers.IsEmpty());
    for (uint8 ElementId=1; ElementId<LDCombatElementCount; ++ElementId)
    {
        TestTrue(TEXT("Every element has its own burst and tint"), ElementBurst(ElementId)!=EBurst::Strike
            && !BurstOf(ElementBurst(ElementId),LDHitVfx::ElementTint(ElementId),1.f).IsEmpty());
    }
    for (uint8 GroundKind=1; GroundKind<LDGroundStateKindCount; ++GroundKind)
    {
        EBurst Appear; FLinearColor AppearTint;
        const FZone Patch=GroundZoneOf(GroundKind,150.f,1.f);
        if (GroundKind==uint8(ELDGroundStateKind::Field))
        {
            TestTrue(TEXT("The electric field has no particles or burst: its crackle is the slice's ground field"),
                !Patch.bShow && !GroundAppearBurstOf(GroundKind,Appear,AppearTint));
            continue;
        }
        TestTrue(TEXT("Every ground state loops particles by area, thins with reduced effects and appears with a burst"),
            Patch.bShow && GroundZoneOf(GroundKind,300.f,1.f).Rate>3.f*Patch.Rate && GroundZoneOf(GroundKind,150.f,.45f).Rate<Patch.Rate
            && GroundAppearBurstOf(GroundKind,Appear,AppearTint));
    }
    TestTrue(TEXT("No ground state, no particles"), !GroundZoneOf(0,150.f,1.f).bShow && !GroundZoneOf(1,NaN,1.f).bShow);
    // Afterimages.
    const FGhosts Ghosts=GhostsOf(FLinearColor::White,1.f), FewGhosts=GhostsOf(FLinearColor::White,.45f);
    TestTrue(TEXT("A dash leaves afterimages that fade out; reduced effects leave half as many"), Ghosts.bShow
        && FewGhosts.IntervalSeconds>=2.f*Ghosts.IntervalSeconds-.001f && GhostFade(Ghosts,0.f)>GhostFade(Ghosts,Ghosts.Seconds*.5f)
        && GhostFade(Ghosts,Ghosts.Seconds)==0.f && GhostFade(Ghosts,-.1f)==0.f && !GhostsOf(FLinearColor::White,0.f).bShow);
    TestTrue(TEXT("Every mask has a manifest id and a texture package"), [](){
        for (int32 Mask=0; Mask<int32(EMask::Count); ++Mask)
        { if (FCString::Strlen(MaskId(EMask(Mask)))==0 || !TexturePackage(MaskId(EMask(Mask))).StartsWith(Folder)) { return false; } }
        return true; }());
    return true;
}

// P1-D: the fog silhouette a unit leaving sight leaves, and the control-immunity stance's shell, plate and resist sparks.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBodyMotionFogAndImmuneLooksTest, "Lockdown.Rules.DemoBodyMotion.FogAndImmuneLooks",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBodyMotionFogAndImmuneLooksTest::RunTest(const FString& Parameters)
{
    using namespace LDHitVfx;
    const float NaN=std::numeric_limits<float>::quiet_NaN();
    const FGhosts Fog=FogSilhouetteOf(1.f), DimFog=FogSilhouetteOf(.45f);
    TestTrue(TEXT("The fog silhouette is a rim shell gone after its quarter second"), Fog.bShow && Fog.bShell
        && FMath::IsNearlyEqual(Fog.Seconds,.25f) && GhostFade(Fog,0.f)>GhostFade(Fog,.2f) && GhostFade(Fog,.25f)==0.f);
    TestTrue(TEXT("It is cold grey-blue, never hidden by reduced effects, only dimmer"), Fog.Glow.B>Fog.Glow.G && Fog.Glow.G>Fog.Glow.R
        && DimFog.bShow && DimFog.Glow.B<Fog.Glow.B && FogSilhouetteOf(0.f).bShow);
    TestTrue(TEXT("It slides along the last presented velocity, capped, and stands still for a broken one"),
        FogSilhouetteDrift(FVector(300,0,0)).Equals(FVector(300,0,0))
        && FMath::IsNearlyEqual(FogSilhouetteDrift(FVector(0,5000,0)).Size(),FogSilhouetteMaxSpeedCmPerSec)
        && FogSilhouetteDrift(FVector(NaN,0,0)).IsZero());
    const FImmuneLook Own=ImmuneLookOf(true,1.f), Other=ImmuneLookOf(false,1.f);
    TestTrue(TEXT("The immunity stance wears an amber shell that never gaps and a hexagon plate"), Own.bShow && Own.Shell.bShow
        && Own.Shell.bShell && Own.Shell.Seconds>Own.PulseSeconds && Own.PulseSeconds>0.f && Own.BaseMask==EMask::Hex && Own.BaseSizeCm>0.f
        && Own.Shell.Glow.R>Own.Shell.Glow.G && Own.Shell.Glow.G>Own.Shell.Glow.B && Own.BaseFade>0.f);
    TestTrue(TEXT("Another body's stance is dimmer; zero effect strength shows none"), Other.bShow && Other.Shell.Glow.R<Own.Shell.Glow.R
        && Other.BaseFade<Own.BaseFade && !ImmuneLookOf(true,0.f).bShow && !ImmuneLookOf(true,NaN).bShow);
    const FBurst Sparks=ImmuneSparksOf(1.f), FewSparks=ImmuneSparksOf(.45f);
    TestTrue(TEXT("A resisted control bursts falling gold sparks without smoke; reduced effects thin them"), !Sparks.IsEmpty()
        && Sparks.Smoke==0 && Sparks.Gravity.Z<0. && Sparks.SparkColour.R>=Sparks.SparkColour.G && Sparks.SparkColour.G>Sparks.SparkColour.B
        && FewSparks.Sparks<Sparks.Sparks && FewSparks.Sparks>0 && ImmuneSparksOf(0.f).IsEmpty());
    TestTrue(TEXT("急眼了 and the budget immunity hold control immunity; a steady stance or a commit tell does not"),
        LDObservation::HoldsControlImmunity(LDObservation::ProtoAgencyGuard) && LDObservation::HoldsControlImmunity(LDObservation::ControlImmune)
        && !LDObservation::HoldsControlImmunity(LDObservation::PushSteady|LDObservation::CommitWindup|LDObservation::CardAuraMask));
    const LDAudioFeel::FBodyEventVoice Clang=LDAudioFeel::BodyEventVoiceOf(LDObservation::EventResisted);
    TestTrue(TEXT("A resist and a nullified hit clang alike: the parry's ring and the finisher's thud, both lowered"),
        Clang.Ring==ELDAudioCue::SelfParry && Clang.RingPitch<1.f && Clang.RingGain>0.f && Clang.Thud==ELDAudioCue::HitFinisher
        && Clang.ThudPitch<1.f && Clang.ThudGain>0.f && Clang.ThudGain<Clang.RingGain
        && LDAudioFeel::BodyEventVoiceOf(LDObservation::EventImmune).Ring==Clang.Ring);
    TestTrue(TEXT("Every other body event keeps its own sound"), LDAudioFeel::BodyEventVoiceOf(LDObservation::EventRebound).Ring==ELDAudioCue::None
        && LDAudioFeel::BodyEventVoiceOf(LDObservation::EventAttached).Thud==ELDAudioCue::None
        && LDAudioFeel::BodyEventVoiceOf(LDObservation::EventRelocated).Ring==ELDAudioCue::None);
    return true;
}

// P1-E: the directional flight's authored core runs at the approved native flight speed (gameplay data, never a Niagara or
// label default), and a label's runtime layers come from the asset registry with the label itself left out (loading a label
// object in a game process re-registers its rules: "Duplicate Rule overrides found for asset PrimaryAssetLabel:...").
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDImpactFxRuntimeLabelLayersTest, "Lockdown.Rules.DemoBodyMotion.RuntimeLabelLayers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDImpactFxRuntimeLabelLayersTest::RunTest(const FString&)
{
    FLDDemoContentDefinitions Fixture;
    FLDDemoAbilityDefinition& Blank = Fixture.Abilities.AddDefaulted_GetRef();
    Blank.Id = TEXT("craft_q_directional");
    Blank.NativeId = uint8(ELDDemoAbilityId::CraftQDirectional);
    Blank.Target.Mode = ELDDemoTargetMode::DirectionProjectile;
    Blank.Target.ProjectileSpeedCmPerSec = {9000, 2};
    TestEqual(TEXT("The native flight speed is the Q directional blank's projectile speed"),
        ULDImpactFxSubsystem::NativeFlightSpeedCmPerSec(&Fixture), 4500.);
    FLDDemoContentDefinitions Other = Fixture;
    Other.Abilities[0].NativeId = uint8(ELDDemoAbilityId::CraftWDirectional);
    TestTrue(TEXT("Without that row (or without content) the observation contract's core speed stands in"),
        ULDImpactFxSubsystem::NativeFlightSpeedCmPerSec(&Other) == LDObservation::SkillFlightCoreSpeedCmPerSecond
        && ULDImpactFxSubsystem::NativeFlightSpeedCmPerSec(nullptr) == LDObservation::SkillFlightCoreSpeedCmPerSecond);
    TSharedPtr<const FLDDemoContentSnapshot> Approved;
    FString Error;
    const FLDDemoAbilityDefinition* Approval = nullptr;
    if (TestTrue(TEXT("The approved content and its Q directional blank are readable: ") + Error,
        LDDemoEntry::LoadRuntimeContent(Approved, Error) && Approved && Approved->FindAbility(TEXT("craft_q_directional"), Approval, Error)
        && Approval && Approval->Target.ProjectileSpeedCmPerSec.Denominator > 0))
    {
        const FLDDemoRational& Speed = Approval->Target.ProjectileSpeedCmPerSec;
        TestEqual(TEXT("The game reads the approved projectile_speed as the native flight"),
            ULDImpactFxSubsystem::NativeFlightSpeedCmPerSec(&Approved->Get()), double(Speed.Numerator) / double(Speed.Denominator));
    }

    TArray<FSoftObjectPath> LabelLayers;
    ULDImpactFxSubsystem::RuntimeLabelLayers(TEXT("特效_方向技能_飞行"), LabelLayers);
    TestTrue(TEXT("The flight label's one layer comes from the registry, the label left out"), LabelLayers.Num() == 1
        && LabelLayers[0] == FSoftObjectPath(TEXT("/Game/Gunsmith_VFX_Pack/VFX/Perfect_Shot_VFX/NS_Perfect_Projectile1.NS_Perfect_Projectile1")));
    ULDImpactFxSubsystem::RuntimeLabelLayers(TEXT("特效_玩家阵亡"), LabelLayers);
    TestTrue(TEXT("The death splat label's one layer"), LabelLayers.Num() == 1
        && LabelLayers[0] == FSoftObjectPath(TEXT("/Game/Gunsmith_VFX_Pack/VFX/Global_Gun_VFX/NS_Blood_Hit1.NS_Blood_Hit1")));
    ULDImpactFxSubsystem::RuntimeLabelLayers(TEXT("特效_不存在的标签"), LabelLayers);
    TestTrue(TEXT("An unknown label has no layers"), LabelLayers.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDThrownPropLookTest, "Lockdown.Rules.DemoBodyMotion.ThrownProps",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDThrownPropLookTest::RunTest(const FString& Parameters)
{
    using ELook = ELDObservedProjectileLook;
    const UEnum* Looks = StaticEnum<ELook>();
    if (!TestNotNull(TEXT("The projectile look enum is reflected"), Looks)) { return true; }
    // Phase 5A contract: the prop each thrown flight shows by its main element (ELDDemoElement 0..5).
    const TCHAR* const ChalkByElement[] = {LDThrownProps::Chalk, LDThrownProps::Thermos, LDThrownProps::Boba, LDThrownProps::Stool,
        LDThrownProps::Boba, LDThrownProps::Sock};
    TSet<FString> Used;
    int32 Checked = 0, Wrong = 0;
    for (int32 Entry = 0; Entry < Looks->NumEnums() - 1; ++Entry)
    {
        const ELook Look = static_cast<ELook>(Looks->GetValueByIndex(Entry));
        const bool bSock = Look == ELook::Sock || Look == ELook::SockReturn;
        const bool bChalk = Look == ELook::Chalk || Look == ELook::ChalkReturn;
        for (int32 Packed = 0; Packed <= MAX_uint8; ++Packed)
        {
            if (!LDObservation::IsElementsByte(uint8(Packed))) { continue; }
            const TCHAR* Prop = LDThrownProps::PropOf(Look, uint8(Packed));
            const TCHAR* Expected = bSock ? LDThrownProps::Sock : bChalk ? ChalkByElement[LDObservation::MainElementOf(uint8(Packed))] : nullptr;
            ++Checked;
            if ((Prop == nullptr) != (Expected == nullptr) || (Prop && FCString::Strcmp(Prop, Expected) != 0))
            {
                if (++Wrong <= 3) { AddError(FString::Printf(TEXT("Look %s with elements %d shows %s"), *Looks->GetNameStringByIndex(Entry), Packed, Prop ? Prop : TEXT("nothing"))); }
            }
            if (Prop) { Used.Add(Prop); }
        }
    }
    TestTrue(TEXT("Every look with every legal element byte was checked"), Checked > 0 && Wrong == 0);
    TestEqual(TEXT("Every contract thrown prop is shown by some flight"), Used.Num(), 5);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDTetherTapeTilingTest, "Lockdown.Rules.DemoBodyMotion.TetherTapeTiling",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDTetherTapeTilingTest::RunTest(const FString& Parameters)
{
    constexpr double Piece = 100.;
    // A piece's two ends in world space for a mesh whose length is centred at CentreX on its X axis.
    const auto Ends = [Piece](const FTransform& Each, double CentreX, FVector& Start, FVector& Finish)
    {
        Start = Each.TransformPosition(FVector(CentreX - Piece * .5, 0, 0));
        Finish = Each.TransformPosition(FVector(CentreX + Piece * .5, 0, 0));
    };
    int32 Cases = 0, Wrong = 0;
    const auto Fail = [&](const FString& What) { if (++Wrong <= 3) { AddError(What); } };
    for (double Apart = 60.; Apart <= 1500.; Apart += 35.)
    {
        for (const double Slack : {1., 1.25, 2.})
        {
            ++Cases;
            const FVector A(120, -40, 75), B = A + FVector(Apart * .8, Apart * .6, 0);
            const double Length = Apart * Slack;
            const double Arc = LDTetherRope::ArcCm(A, B, Length);
            const int32 Count = LDTetherRope::TapePieces(Arc, Piece);
            LDTetherRope::FShape Centred, FromZero;
            LDTetherRope::TapeLayout(A, B, Length, Piece, 0., Centred);
            LDTetherRope::TapeLayout(A, B, Length, Piece, 50., FromZero);
            const FString Case = FString::Printf(TEXT("apart %.0f cm, slack %.2f"), Apart, Slack);
            if (Centred.Segments.Num() != Count || FromZero.Segments.Num() != Count || Count < 1)
            { Fail(Case + TEXT(": the piece count is not the arc over the piece length")); continue; }
            if (Count < LDTetherRope::MaxTapePieces && FMath::Abs(Count * Piece - Arc) > Piece * .5 + .01)
            { Fail(Case + TEXT(": the pieces do not cover the arc within half a piece")); }
            const bool bStraight = Slack == 1.;
            FVector PreviousEnd = FVector::ZeroVector, PreviousWay = FVector::ZeroVector;
            for (int32 Index = 0; Index < Count; ++Index)
            {
                const FTransform& Each = Centred.Segments[Index];
                FVector Start, Finish, OtherStart, OtherFinish;
                Ends(Each, 0., Start, Finish);
                Ends(FromZero.Segments[Index], 50., OtherStart, OtherFinish);
                if (!Each.GetScale3D().Equals(FVector::OneVector, 1.e-6)) { Fail(Case + TEXT(": a piece is stretched")); }
                if (!Start.Equals(OtherStart, .01) || !Finish.Equals(OtherFinish, .01)) { Fail(Case + TEXT(": the pivot convention moves the tape")); }
                // Straight, the pieces meet end to end; hanging, each overlaps the last at its bend and never opens a gap.
                if (Index > 0 && (bStraight ? !Start.Equals(PreviousEnd, .01) : FVector::DotProduct(Start - PreviousEnd, PreviousWay) > .01))
                { Fail(Case + TEXT(": consecutive pieces leave a gap")); }
                if (Each.GetRotation().GetUpVector().Z <= 0. || FMath::Abs(Each.GetRotation().GetRightVector().Z) > 1.e-6)
                { Fail(Case + TEXT(": a piece's face does not look up with its width level")); }
                PreviousEnd = Finish;
                PreviousWay = Each.GetRotation().GetForwardVector();
            }
            FVector First, Unused;
            Ends(Centred.Segments[0], 0., First, Unused);
            if (bStraight && Count < LDTetherRope::MaxTapePieces
                && (FVector::Dist(First, A) > Piece * .25 + .01 || FVector::Dist(PreviousEnd, B) > Piece * .25 + .01))
            { Fail(Case + TEXT(": the run is not centred within a quarter piece of each end")); }
        }
    }
    TestTrue(TEXT("Tape pieces keep one print repeat per piece at every distance and slack"), Cases > 0 && Wrong == 0);
    TestEqual(TEXT("A very long rope stops at the piece cap"), LDTetherRope::TapePieces(1.e6, Piece), LDTetherRope::MaxTapePieces);
    TestEqual(TEXT("A short rope still shows one piece"), LDTetherRope::TapePieces(20., Piece), 1);
    LDTetherRope::FShape None;
    LDTetherRope::TapeLayout(FVector::ZeroVector, FVector(.5, 0, 0), 300., Piece, 0., None);
    TestTrue(TEXT("Ends closer than a centimetre draw nothing"), None.Segments.IsEmpty());
    LDTetherRope::TapeLayout(FVector::ZeroVector, FVector(300, 0, 0), 300., 0., 0., None);
    TestTrue(TEXT("A tape without length draws nothing"), None.Segments.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDashLeanEchoTest, "Lockdown.Rules.DemoBodyMotion.DashLeanEchoes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDashLeanEchoTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("A body at rest does not lean"), LDBodyMotion::DashLean(false, 9000.f).IsNearlyZero());
    const FRotator Straight = LDBodyMotion::DashLean(true, 0.f), Hard = LDBodyMotion::DashLean(true, 1.e6f), Left = LDBodyMotion::DashLean(true, -2000.f);
    TestTrue(TEXT("A dash leans forward into the run"), Straight.Pitch == LDBodyMotion::DashPitchDeg && Straight.Roll == 0.f);
    TestTrue(TEXT("and banks at most its roll into a turn, to the turn's side"), Hard.Roll == LDBodyMotion::DashRollDeg && Left.Roll < 0.f && Left.Roll > -LDBodyMotion::DashRollDeg);
    TestEqual(TEXT("No echo before the first beat"), LDBodyMotion::DashEchoesDue(.02f, 0), 0);
    TestEqual(TEXT("The first echo at 35 ms"), LDBodyMotion::DashEchoesDue(.04f, 0), 1);
    TestEqual(TEXT("Both by 95 ms"), LDBodyMotion::DashEchoesDue(.1f, 0), 2);
    TestEqual(TEXT("An echo already left is not left again"), LDBodyMotion::DashEchoesDue(.1f, 1), 1);
    TestEqual(TEXT("Never more than two"), LDBodyMotion::DashEchoesDue(5.f, 2), 0);
    return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMovingFacingTest, "Lockdown.Rules.DemoBodyMotion.MovingFacing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDMovingFacingTest::RunTest(const FString& Parameters)
{
    using namespace LDBodyMotion;
    // 太空步: running east (yaw 0) while the facing points west is shown at most MoveTwistDegrees off the run.
    const float Back = MovingFacingYaw(180.f, FVector(300, 0, 0), true);
    TestTrue(TEXT("A body running against its facing turns to within the twist of the run"), FMath::Abs(FMath::FindDeltaAngleDegrees(0.f, Back)) <= MoveTwistDegrees + .01f);
    TestEqual(TEXT("A facing inside the twist is kept"), MovingFacingYaw(30.f, FVector(300, 0, 0), true), 30.f);
    TestTrue(TEXT("Running north with the facing south-east keeps the near side"),
        FMath::IsNearlyEqual(FMath::FindDeltaAngleDegrees(MovingFacingYaw(-45.f, FVector(0, 300, 0), true), 90.f - MoveTwistDegrees), 0.f, .01f));
    TestEqual(TEXT("A standing body keeps its facing"), MovingFacingYaw(180.f, FVector(MoveFacingFromCmPerSec - 1.f, 0, 0), true), 180.f);
    TestEqual(TEXT("A knocked-back body keeps its facing"), MovingFacingYaw(180.f, FVector(900, 0, 0), false), 180.f);
    return true;
}
#endif
