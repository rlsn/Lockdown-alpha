#include "World/LDObjectiveProps.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "World/LDFieldPacing.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
// Phase 5A objective props: the pure placement and gating rules the world markers and bodies build their props from.
namespace LDObjectivePropsTests
{
FBox Corners(const FBox& Bounds, const FTransform& Placed)
{
    FBox Out(ForceInit);
    for (int32 Corner = 0; Corner < 8; ++Corner)
    {
        const FVector Local((Corner & 1) ? Bounds.Max.X : Bounds.Min.X, (Corner & 2) ? Bounds.Max.Y : Bounds.Min.Y, (Corner & 4) ? Bounds.Max.Z : Bounds.Min.Z);
        Out += Placed.TransformPosition(Local);
    }
    return Out;
}
}

// The delivery gate's turnstile (and the F3 dock) stands on its circle's edge on the approach side, its +X facing the centre.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDObjectivePropsEdgeTest, "Lockdown.Rules.ObjectiveProps.EdgeFacingCentre",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDObjectivePropsEdgeTest::RunTest(const FString&)
{
    const FVector Centre(1200., -800., 40.);
    const FTransform Gate = LDObjectiveProps::EdgeFacingCentre(Centre, 250., Centre + FVector(-3000., -3000., 500.));
    const FVector Facing = Gate.GetRotation().RotateVector(FVector::ForwardVector);
    bool bGood = TestTrue(TEXT("It stands on the edge"), FMath::IsNearlyEqual(FVector::Dist2D(Gate.GetTranslation(), Centre), 250., .01));
    bGood &= TestTrue(TEXT("On the ground plane of the circle"), FMath::IsNearlyEqual(Gate.GetTranslation().Z, Centre.Z, .01));
    bGood &= TestTrue(TEXT("On the side towards the approach"),
        FVector::DotProduct((Gate.GetTranslation() - Centre).GetSafeNormal2D(), FVector(-1., -1., 0.).GetSafeNormal()) > .999);
    bGood &= TestTrue(TEXT("Its +X faces the centre"), FVector::DotProduct(Facing, (Centre - Gate.GetTranslation()).GetSafeNormal2D()) > .999
        && FMath::IsNearlyZero(Facing.Z, 1.e-6));
    const FTransform Fallback = LDObjectiveProps::EdgeFacingCentre(Centre, 250., Centre);
    bGood &= TestTrue(TEXT("Approached from its centre it stands on the +X side, still facing in"),
        Fallback.GetTranslation().Equals(Centre + FVector(250., 0., 0.), .01)
        && Fallback.GetRotation().RotateVector(FVector::ForwardVector).Equals(-FVector::ForwardVector, 1.e-6));
    // A prop modelled off its footprint is brought onto it: its footprint centre lands on the placement.
    const FBox Off(FVector(10., -40., 5.), FVector(50., 40., 105.));
    const FTransform Placed = LDObjectiveProps::OnFootprint(Off, Gate);
    bGood &= TestTrue(TEXT("The footprint centre stands on the placement point"),
        Placed.TransformPosition(LDObjectiveProps::FootprintPivot(Off)).Equals(Gate.GetTranslation(), .01));
    return bGood;
}

// The arena's banner fence closes the approved circle: neighbouring segments meet on it, none is longer than the modelled
// segment, they turn once round the ring, and the announced stubs only change their height.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDObjectivePropsFenceTest, "Lockdown.Rules.ObjectiveProps.ArenaFenceRing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDObjectivePropsFenceTest::RunTest(const FString&)
{
    constexpr double Radius = 600.;
    const int32 Count = LDObjectiveProps::FenceSegmentCount(Radius, LDObjectiveProps::FenceSegmentCm);
    bool bGood = TestEqual(TEXT("A 6 m ring takes ceil(2 pi R / 240) segments"), Count, 16);
    bGood &= TestEqual(TEXT("A tiny ring still closes with the minimum"), LDObjectiveProps::FenceSegmentCount(50., 240.), LDObjectiveProps::FenceMinSegments);
    bGood &= TestEqual(TEXT("An unusable ring has none"), LDObjectiveProps::FenceSegmentCount(0., 240.), 0);
    for (const bool bAlongY : {false, true})
    {
        TArray<FTransform> Full, Stubs;
        if (!TestTrue(TEXT("The ring is laid"), LDObjectiveProps::FenceSegments(Radius, 240., bAlongY, 1., Full)
            && LDObjectiveProps::FenceSegments(Radius, 240., bAlongY, LDObjectiveProps::FenceStubCm / 115., Stubs))) { return false; }
        bGood &= TestEqual(TEXT("One segment per arc"), Full.Num(), Count);
        const FVector Length = bAlongY ? FVector::RightVector : FVector::ForwardVector;
        double Turned = 0.;
        for (int32 Index = 0; Index < Full.Num(); ++Index)
        {
            const FTransform& Segment = Full[Index];
            const FTransform& Next = Full[(Index + 1) % Full.Num()];
            const FVector Start = Segment.TransformPosition(-Length * 120.), End = Segment.TransformPosition(Length * 120.);
            const FVector NextStart = Next.TransformPosition(-Length * 120.);
            bGood &= TestTrue(TEXT("Both ends lie on the approved circle"), FMath::IsNearlyEqual(Start.Size2D(), Radius, .01)
                && FMath::IsNearlyEqual(End.Size2D(), Radius, .01));
            bGood &= TestTrue(TEXT("It meets its neighbour without a gap"), End.Equals(NextStart, .01));
            bGood &= TestTrue(TEXT("No segment is stretched past its model"), FVector::Dist(Start, End) <= 240. + 1.e-6);
            bGood &= TestTrue(TEXT("Full height while open"), FMath::IsNearlyEqual(Segment.GetScale3D().Z, 1., 1.e-9));
            bGood &= TestTrue(TEXT("The stubs keep the same footprint at 26 cm"), Stubs[Index].GetTranslation().Equals(Segment.GetTranslation(), 1.e-6)
                && FMath::IsNearlyEqual(Stubs[Index].GetScale3D().Z * 115., LDObjectiveProps::FenceStubCm, 1.e-6));
            Turned += FMath::Acos(FMath::Clamp(FVector::DotProduct(Start.GetSafeNormal2D(), End.GetSafeNormal2D()), -1., 1.));
        }
        bGood &= TestTrue(TEXT("The segments turn exactly once round the ring"), FMath::IsNearlyEqual(Turned, UE_DOUBLE_TWO_PI, 1.e-6));
    }
    TArray<FTransform> None;
    bGood &= TestFalse(TEXT("No radius, no fence"), LDObjectiveProps::FenceSegments(0., 240., false, 1., None) || !None.IsEmpty());
    return bGood;
}

// SC-06: a carried emblem or black box is worn only on a body the local observer already sees (his own, or one his relay presents
// now), never on an unobserved body; who carries what comes from the public match only.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDObjectivePropsCarriedTest, "Lockdown.Rules.ObjectiveProps.CarriedVisibility",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDObjectivePropsCarriedTest::RunTest(const FString&)
{
    using LDObjectiveProps::ECarried;
    const FGuid Runner = FGuid::NewGuid(), Courier = FGuid::NewGuid(), Bystander = FGuid::NewGuid();
    FLDPublicMatchView Public;
    FLDEmblemView& Emblem = Public.Emblems.AddDefaulted_GetRef();
    Emblem.Serial = 7;
    Emblem.Carrier = Runner;
    FLDObjectiveView& Box = Public.Objectives.AddDefaulted_GetRef();
    Box.Kind = ELDObjectiveKind::Escort;
    Box.Phase = ELDObjectivePhase::Open;
    Box.Carrier = Courier;
    bool bGood = TestTrue(TEXT("The emblem's carrier carries the emblem"), LDObjectiveProps::CarriedBy(Public, Runner) == ECarried::Emblem);
    bGood &= TestTrue(TEXT("The box's carrier carries the box"), LDObjectiveProps::CarriedBy(Public, Courier) == ECarried::EscortBox);
    bGood &= TestTrue(TEXT("Anyone else carries nothing"), LDObjectiveProps::CarriedBy(Public, Bystander) == ECarried::None
        && LDObjectiveProps::CarriedBy(Public, FGuid()) == ECarried::None);
    Public.Objectives[0].Phase = ELDObjectivePhase::Won;
    bGood &= TestTrue(TEXT("A delivered box is worn by nobody"), LDObjectiveProps::CarriedBy(Public, Courier) == ECarried::None);

    bGood &= TestFalse(TEXT("An unobserved body never wears it"), LDObjectiveProps::WearsCarried(ECarried::Emblem, false, false, true));
    bGood &= TestFalse(TEXT("Nor a presented body that is not shown"), LDObjectiveProps::WearsCarried(ECarried::EscortBox, false, true, false));
    bGood &= TestFalse(TEXT("Nor the own body while hidden"), LDObjectiveProps::WearsCarried(ECarried::Emblem, true, false, false));
    bGood &= TestTrue(TEXT("A body presented from the current frame wears it"), LDObjectiveProps::WearsCarried(ECarried::EscortBox, false, true, true));
    bGood &= TestTrue(TEXT("The own shown body wears it"), LDObjectiveProps::WearsCarried(ECarried::Emblem, true, false, true));
    bGood &= TestFalse(TEXT("Nothing carried, nothing worn"), LDObjectiveProps::WearsCarried(ECarried::None, true, true, true));

    // The 88 x 70 x 36 cm case rides as a ~52 cm box behind the back, its thin side against it.
    const FBox Case(FVector(-44., -18., 0.), FVector(44., 18., 70.));
    const FTransform Mount = LDObjectiveProps::BackMount(ECarried::EscortBox, Case, 90., 175.);
    const FBox Worn = LDObjectivePropsTests::Corners(Case, Mount);
    bGood &= TestTrue(TEXT("It is scaled to 52 cm on its longest side"), FMath::IsNearlyEqual(Worn.GetSize().GetMax(), LDObjectiveProps::CarriedBoxCm, .01));
    bGood &= TestTrue(TEXT("It stays behind the back"), Worn.Max.X <= -LDObjectiveProps::BackClearanceCm + .01);
    bGood &= TestTrue(TEXT("Its thin side lies along the body's forward"), Worn.GetSize().X < Worn.GetSize().Y);
    bGood &= TestTrue(TEXT("It rides above the feet and under the head"), Worn.Min.Z > -90. && Worn.Max.Z < -90. + 175.);
    return bGood;
}

// The other public reads the props mirror: an opened locker (it left before its close), the mini flag's faction tint, and the
// final gate's read only when one gate leaves no doubt which gate reads.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDObjectivePropsReadsTest, "Lockdown.Rules.ObjectiveProps.PublicReads",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDObjectivePropsReadsTest::RunTest(const FString&)
{
    using LDObjectiveProps::ERead;
    FLDLockerView Locker;
    Locker.ClosesAtT = 90000;
    bool bGood = TestTrue(TEXT("Gone before its close: opened"), LDObjectiveProps::LockerOpened(Locker, 89999));
    bGood &= TestFalse(TEXT("Gone at its close: expired"), LDObjectiveProps::LockerOpened(Locker, 90000));

    FLDLobbyView Lobby;
    const FGuid First = FGuid::NewGuid(), Second = FGuid::NewGuid();
    Lobby.Members.AddDefaulted_GetRef().ContenderId = First;
    Lobby.Members.AddDefaulted_GetRef().ContenderId = Second;
    FLDObjectiveView Flag;
    Flag.Kind = ELDObjectiveKind::MiniFlag;
    Flag.Phase = ELDObjectivePhase::Open;
    bGood &= TestTrue(TEXT("Nobody spraying: neutral"), LDObjectiveProps::FlagTint(Flag, Lobby).Equals(LDObjectiveProps::FlagNeutral()));
    Flag.Sprayer = Second;
    bGood &= TestTrue(TEXT("The sprayer's seat tint"), LDObjectiveProps::FlagTint(Flag, Lobby).Equals(ULDHumanoidVisualComponent::ContenderTint(1)));
    Flag.Sprayer.Invalidate();
    Flag.Winner = First;
    bGood &= TestTrue(TEXT("Then its winner's"), LDObjectiveProps::FlagTint(Flag, Lobby).Equals(ULDHumanoidVisualComponent::ContenderTint(0)));

    FLDPublicMatchView Public;
    Public.Gates.AddDefaulted();
    FLDEmblemView& Emblem = Public.Emblems.AddDefaulted_GetRef();
    Emblem.Carrier = First;
    bGood &= TestTrue(TEXT("Carried but not reading: idle"), LDObjectiveProps::GateRead(Public) == ERead::Idle);
    Emblem.DeliverDueAtMs = 5000;
    bGood &= TestTrue(TEXT("Reading: running"), LDObjectiveProps::GateRead(Public) == ERead::Running);
    Public.Emblems[0].bDeliverHeld = true;
    bGood &= TestTrue(TEXT("Held by a rival in the gate"), LDObjectiveProps::GateRead(Public) == ERead::Held);
    Public.Gates.AddDefaulted();
    bGood &= TestTrue(TEXT("Two gates: no gate is lit (no gate id is public)"), LDObjectiveProps::GateRead(Public) == ERead::Idle);
    bGood &= TestTrue(TEXT("An idle read glows nothing"), LDObjectiveProps::ReadGlow(ERead::Idle, 1., FLinearColor::White).Equals(FLinearColor::Black));
    return bGood;
}
// A1/A3: the gate's match-point breath and kill-push burst, and the carried item's jostle.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDObjectivePropsShowcaseTest, "Lockdown.Rules.ObjectiveProps.Showcase",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDObjectivePropsShowcaseTest::RunTest(const FString&)
{
    using LDObjectiveProps::ERead;
    const auto Sum = [](const FLinearColor& C) { return C.R + C.G + C.B; };
    TestTrue(TEXT("An idle gate without a match point stays dark"), LDObjectiveProps::GateGlow(ERead::Idle, 1., false, -1.).Equals(FLinearColor::Black));
    TestTrue(TEXT("An idle gate at match point throbs"), Sum(LDObjectiveProps::GateGlow(ERead::Idle, 1., true, -1.)) > 0.f);
    TestTrue(TEXT("A pushed read bursts brighter"), Sum(LDObjectiveProps::GateGlow(ERead::Running, 1., false, 0.)) > Sum(LDObjectiveProps::GateGlow(ERead::Running, 1., false, -1.)));
    TestTrue(TEXT("and the burst is gone after its time"), LDObjectiveProps::GateGlow(ERead::Running, 1., false, LDObjectiveProps::GateBurstSeconds)
        .Equals(LDObjectiveProps::GateGlow(ERead::Running, 1., false, -1.)));
    TestTrue(TEXT("A due pulled forward by a kill is a push"), LDObjectiveProps::IsReadPushed(10000, 9200));
    TestFalse(TEXT("Clock jitter is no push"), LDObjectiveProps::IsReadPushed(10000, 9900));
    TestFalse(TEXT("A first sight is no push"), LDObjectiveProps::IsReadPushed(0, 9200));
    TestFalse(TEXT("A later due is no push"), LDObjectiveProps::IsReadPushed(9200, 10000));

    const LDObjectiveProps::FCarryJostle Still = LDObjectiveProps::CarryJostle(1.3, 0., false, -1.);
    TestTrue(TEXT("A still carrier's item does not move"), Still.ZCm == 0. && Still.PitchDeg == 0. && Still.RollDeg == 0.);
    double MaxZ = 0.;
    for (int32 Step = 0; Step < 200; ++Step)
    {
        const double Z = LDObjectiveProps::CarryJostle(Step * .01, 600., false, -1.).ZCm;
        TestTrue(TEXT("The stride bounce stays within its height"), Z >= 0. && Z <= LDObjectiveProps::CarryBounceCm + 1e-6);
        MaxZ = FMath::Max(MaxZ, Z);
    }
    TestTrue(TEXT("A running carrier's item bounces"), MaxZ > 1.);
    TestTrue(TEXT("A pickpocket jolt tilts it"), FMath::Abs(LDObjectiveProps::CarryJostle(1., 0., false, 0.).RollDeg) > 10.);
    TestEqual(TEXT("and the jolt fades out"), LDObjectiveProps::CarryJostle(1., 0., false, LDObjectiveProps::CarryJoltSeconds).RollDeg, 0.);
    const FLinearColor Hot = LDObjectiveProps::CarriedGlow(.0, true);
    TestTrue(TEXT("An overheated emblem glows red"), Hot.R > Hot.G * 2.f && Hot.R > 0.f);
    return true;
}
#endif