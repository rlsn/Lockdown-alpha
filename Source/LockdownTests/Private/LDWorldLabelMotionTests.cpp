#include "Misc/AutomationTest.h"
#include "UI/LDWorldLabels.h"

#if WITH_DEV_AUTOMATION_TESTS
// HUD motion batch 3 (加强): a unit coming into sight rises into place, overshoots a little, lands and fills its bar from
// empty after a short wait; before it was seen and once it has landed the label stands at rest.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelMotionEnterTest,"Lockdown.Rules.UIMotion.WorldLabelEnter",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelMotionEnterTest::RunTest(const FString& Parameters)
{
    using namespace LDWorldLabels;
    const FLabelEnter Unseen=LabelEnter(-1.);
    TestTrue(TEXT("A label with no arrival stands at rest"),Unseen.Opacity==1.f&&Unseen.DropPx==0.f&&Unseen.Fill==1.f);
    const FLabelEnter First=LabelEnter(0.);
    TestTrue(TEXT("It starts the full rise under its place, unseen and empty"),First.Opacity==0.f&&FMath::IsNearlyEqual(First.DropPx,LabelRisePx)&&First.Fill==0.f);
    TestEqual(TEXT("The bar waits before it fills"),LabelEnter(LabelFillDelaySeconds*.5).Fill,0.f);
    TestTrue(TEXT("It shows before it lands"),LabelEnter(LabelEnterSeconds*.65).Opacity==1.f);
    bool bOvershoot=false;
    for(double Age=0.;Age<LabelEnterSeconds;Age+=.01){bOvershoot|=LabelEnter(Age).DropPx<-1.f;}
    TestTrue(TEXT("It passes its place on the way up and comes back"),bOvershoot);
    const FLabelEnter Landed=LabelEnter(LabelEnterSeconds);
    TestTrue(TEXT("It has landed after LabelEnterSeconds, its bar still filling"),Landed.Opacity==1.f&&Landed.DropPx==0.f&&Landed.Fill<1.f&&Landed.Fill>.9f);
    TestEqual(TEXT("The bar is full once its fill is over"),LabelEnter(LabelFillDelaySeconds+LabelFillSeconds).Fill,1.f);
    TestTrue(TEXT("The bold tier's numbers"),LabelRisePx==22.f&&FMath::IsNearlyEqual(LabelFillDelaySeconds,.06)&&FMath::IsNearlyEqual(LabelFillSeconds,.26));
    return true;
}

// A unit that leaves sight (not killed) leaves its bar sinking, shrinking to LabelLeaveScale and fading; nothing remains after
// LabelLeaveSeconds.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelMotionLeaveTest,"Lockdown.Rules.UIMotion.WorldLabelLeave",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelMotionLeaveTest::RunTest(const FString& Parameters)
{
    using namespace LDWorldLabels;
    const FLabelLeave Start=LabelLeave(0.);
    TestTrue(TEXT("It starts where it stood"),Start.Opacity==1.f&&Start.SinkPx==0.f&&Start.Scale==1.f);
    const FLabelLeave Mid=LabelLeave(LabelLeaveSeconds*.5);
    TestTrue(TEXT("Half way it sinks, shrinks and fades"),Mid.Opacity<1.f&&Mid.Opacity>0.f&&Mid.SinkPx>0.f&&Mid.SinkPx<LabelSinkPx&&Mid.Scale<1.f&&Mid.Scale>LabelLeaveScale);
    TestTrue(TEXT("It eases in: slow at first"),Mid.SinkPx<LabelSinkPx*.5f);
    const FLabelLeave Gone=LabelLeave(LabelLeaveSeconds);
    TestTrue(TEXT("Nothing shows once it is over"),Gone.Opacity==0.f&&FMath::IsNearlyEqual(Gone.Scale,LabelLeaveScale));
    TestTrue(TEXT("The bold tier's numbers"),LabelSinkPx==14.f&&FMath::IsNearlyEqual(LabelLeaveScale,.92f));
    return true;
}

// A crowd folds and unfolds over FoldSeconds, each label FoldStepSeconds after the one nearer the focus; a reversal starts
// from where the share stands; a snap is at once; the seat diamond's ring comes once, a little after the fold starts.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorldLabelMotionFoldTest,"Lockdown.Rules.UIMotion.WorldLabelFold",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDWorldLabelMotionFoldTest::RunTest(const FString& Parameters)
{
    using namespace LDWorldLabels;
    FLabelFold Fold;
    TestEqual(TEXT("A new label is open"),Fold.Share(5.),0.f);
    TestFalse(TEXT("Aiming where it is changes nothing"),Fold.Aim(false,5.,0.));
    TestTrue(TEXT("Folding is a change"),Fold.Aim(true,10.,FoldStepSeconds*2.));
    TestEqual(TEXT("It waits its turn in the stagger"),Fold.Share(10.+FoldStepSeconds*2.-.001),0.f);
    const float Half=Fold.Share(10.+FoldStepSeconds*2.+FoldSeconds*.5);
    TestTrue(TEXT("Half way through it is half folded (ease in-out)"),FMath::IsNearlyEqual(Half,.5f,.01f));
    TestTrue(TEXT("Early on it moves slowly"),Fold.Share(10.+FoldStepSeconds*2.+FoldSeconds*.2)<.1f);
    TestEqual(TEXT("It is folded after FoldSeconds"),Fold.Share(10.+FoldStepSeconds*2.+FoldSeconds),1.f);
    const double Start=10.+FoldStepSeconds*2.;
    TestTrue(TEXT("No ring before its delay"),Fold.BurstAge(Start+FoldBurstDelaySeconds-.01)<0.);
    TestTrue(TEXT("The ring is out after its delay"),FMath::IsNearlyEqual(Fold.BurstAge(Start+FoldBurstDelaySeconds+.1),.1,1e-6));
    TestTrue(TEXT("The ring is gone after FoldBurstSeconds"),Fold.BurstAge(Start+FoldBurstDelaySeconds+FoldBurstSeconds+.001)<0.);
    // Reversal mid-way: it starts back from where it stands.
    FLabelFold Back;
    Back.Aim(true,0.,0.);
    const float At=Back.Share(FoldSeconds*.5);
    Back.Aim(false,FoldSeconds*.5,0.);
    TestTrue(TEXT("A reversal does not jump"),FMath::IsNearlyEqual(Back.Share(FoldSeconds*.5),At,1e-4f));
    TestEqual(TEXT("An unfold ends open"),Back.Share(FoldSeconds*1.5),0.f);
    TestTrue(TEXT("An unfold has no ring"),Back.BurstAge(FoldSeconds*.5+FoldBurstDelaySeconds+.05)<0.);
    FLabelFold Snapped;
    Snapped.Snap(true);
    TestEqual(TEXT("A snap is at once"),Snapped.Share(0.),1.f);
    TestTrue(TEXT("A snap rings nothing"),Snapped.BurstAge(0.)<0.);
    TestTrue(TEXT("The bold tier's numbers"),FMath::IsNearlyEqual(FoldSeconds,.26)&&FMath::IsNearlyEqual(FoldStepSeconds,.045)&&FMath::IsNearlyEqual(FoldBurstSeconds,.36));

    // The stagger's order: nearest the focus first; ties keep their order; without a focus from the middle out.
    const TArray<FVector2f> Anchors{FVector2f(300.f,0.f),FVector2f(100.f,0.f),FVector2f(200.f,0.f),FVector2f(100.f,0.f)};
    const TArray<int32> Ranks=FoldRanks(Anchors,{FVector2f(0.f,0.f)});
    TestTrue(TEXT("Nearest the focus first"),Ranks[1]==0&&Ranks[3]==1&&Ranks[2]==2&&Ranks[0]==3);
    const TArray<int32> Near=FoldRanks(Anchors,{FVector2f(0.f,0.f),FVector2f(310.f,0.f)});
    TestTrue(TEXT("By the nearest of several focus anchors"),Near[0]==0);
    const TArray<int32> Middle=FoldRanks({FVector2f(0.f,0.f),FVector2f(100.f,0.f),FVector2f(200.f,0.f)},{});
    TestTrue(TEXT("Without a focus the middle goes first"),Middle[1]==0);
    TestTrue(TEXT("No labels, no ranks"),FoldRanks({},{FVector2f::ZeroVector}).IsEmpty());
    return true;
}
#endif
