#include "Framework/LDCaptureTypes.h"
#include "UI/LDHUDModel.h"
#include "World/LDCaptureMarker.h"
#include "Development/LDDemoContentCatalog.h"
#include "LDTestApprovedFixture.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
// P1-C 250 cm 交章光环内切: every ground ring is laid inside its approved radius; its painted outer edge is that radius exactly
// (the final's delivery gate, TURF.DeliveryRadiusCm, and the capture circle, CAPTURE.RadiusCm), the band running 24 cm inward.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundRingInscribedTest, "Lockdown.Rules.World.GroundRingInscribed",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGroundRingInscribedTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    const auto Cm = [](const FLDDemoRational& V) { return double(V.Numerator) / double(FMath::Max<int64>(V.Denominator, 1)); };
    bool bGood = true;
    for (const double RadiusCm : {Cm(P.TurfDeliveryRadiusCm), Cm(P.CaptureRadiusCm)})
    {
        TArray<FTransform> Chords;
        if (!TestTrue(FString::Printf(TEXT("A %.1f cm ring lays"), RadiusCm), RadiusCm > 24. && LDGroundRing::ChordTransforms(RadiusCm, Chords)))
        { return false; }
        // The band's two faces at each chord's middle: 24 cm apart, the inner one inside RadiusCm - 24.
        double Inner = TNumericLimits<double>::Max(), OuterFace = 0.;
        for (const FTransform& Chord : Chords)
        {
            const double A = FVector(Chord.TransformPosition(FVector(0., -50., 0.))).Size2D();
            const double B = FVector(Chord.TransformPosition(FVector(0., 50., 0.))).Size2D();
            Inner = FMath::Min(Inner, FMath::Min(A, B));
            OuterFace = FMath::Max(OuterFace, FMath::Max(A, B));
        }
        const double Outer = LDGroundRing::OuterEdgeCm(Chords);
        bGood &= TestTrue(FString::Printf(TEXT("The glowing outer edge is the approved %.2f cm (laid %.4f)"), RadiusCm, Outer),
            FMath::IsNearlyEqual(Outer, RadiusCm, 1e-3));
        bGood &= TestTrue(FString::Printf(TEXT("The band runs 24 cm inward (faces %.2f-%.2f) and its glow sits on its centre line"), Inner, OuterFace),
            FMath::IsNearlyEqual(OuterFace - Inner, 24., 1e-6) && OuterFace <= RadiusCm && Inner < RadiusCm - 24.
            && FMath::IsNearlyEqual(LDGroundRing::BandCentreCm(RadiusCm), RadiusCm - 12., 1e-9));
    }
    TArray<FTransform> None;
    bGood &= TestFalse(TEXT("A radius within the band's width lays nothing"), LDGroundRing::ChordTransforms(20., None) || !None.IsEmpty());
    return bGood;
}

// P1-C 圈界预警 (own body only): the line from the own feet to the delivery circle shows while he carries in it (a final gate
// with the emblem, the open F3 dock with the black box); within 35 cm of the edge it warns, the arc facing him centred on his
// heading from the centre; stepping out while still carrying snaps it once, a delivery or a drop never does.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDHUDRimTetherTest, "Lockdown.Rules.HUDRimTether",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDHUDRimTetherTest::RunTest(const FString& Parameters)
{
    const FGuid Self = FGuid::NewGuid(), Rival = FGuid::NewGuid();
    constexpr double WarnCm = 35.;
    FLDPublicMatchView Public;
    Public.Showdown.bStarted = true;
    FLDDeliveryGateView& Gate = Public.Gates.AddDefaulted_GetRef();
    Gate.CentreCm = FVector(1000., 2000., 50.);
    Gate.RadiusCm = 250.f;
    FLDEmblemView& Emblem = Public.Emblems.AddDefaulted_GetRef();
    Emblem.Serial = 1;
    Emblem.Carrier = Self;
    const auto At = [&Gate](double X, double Y) { return Gate.CentreCm + FVector(X, Y, 0.); };
    LDHUD::FRimTether Deep = LDHUD::RimTether(Public, Self, At(100., 0.), WarnCm);
    bool bGood = TestTrue(TEXT("Deep inside: the line shows without a warning"), Deep.bShown && !Deep.bWarn
        && FMath::IsNearlyEqual(Deep.ToEdgeCm, 150., 1e-6) && Deep.CentreCm.Equals(Gate.CentreCm));
    // -Y is north: the own feet north of the centre face the north arc.
    const LDHUD::FRimTether Edge = LDHUD::RimTether(Public, Self, At(0., -230.), WarnCm);
    bGood &= TestTrue(TEXT("20 cm from the edge: it warns, facing north (-Y)"), Edge.bShown && Edge.bWarn
        && FMath::IsNearlyEqual(Edge.ToEdgeCm, 20., 1e-6) && FMath::IsNearlyEqual(Edge.FacingRad, -UE_DOUBLE_HALF_PI, 1e-5));
    bGood &= TestFalse(TEXT("35 cm from the edge does not warn yet"), LDHUD::RimTether(Public, Self, At(215., 0.), WarnCm).bWarn);
    bGood &= TestFalse(TEXT("Outside the circle: no line"), LDHUD::RimTether(Public, Self, At(260., 0.), WarnCm).bShown);
    bGood &= TestFalse(TEXT("Another carrier's gate draws nothing for me"), LDHUD::RimTether(Public, Rival, At(100., 0.), WarnCm).bShown);

    LDHUD::FRimTetherWatch Watch;
    bGood &= TestFalse(TEXT("Standing in it never snaps"), Watch.Observe(Edge, Public, Self, At(0., -230.)));
    const LDHUD::FRimTether Out = LDHUD::RimTether(Public, Self, At(0., -260.), WarnCm);
    bGood &= TestTrue(TEXT("Stepping out while carrying snaps the line once"), Watch.Observe(Out, Public, Self, At(0., -260.)));
    bGood &= TestFalse(TEXT("and only once"), Watch.Observe(Out, Public, Self, At(0., -270.)));
    Watch.Observe(Deep, Public, Self, At(100., 0.));
    Public.Emblems[0].Carrier.Invalidate();
    bGood &= TestFalse(TEXT("A delivery or a drop clears it without a snap"),
        Watch.Observe(LDHUD::RimTether(Public, Self, At(100., 0.), WarnCm), Public, Self, At(100., 0.)));

    // F3 违禁黑箱: the green-lit dock while the own body carries the box.
    FLDPublicMatchView Escort;
    FLDObjectiveView& Dock = Escort.Objectives.AddDefaulted_GetRef();
    Dock.Kind = ELDObjectiveKind::Escort;
    Dock.Phase = ELDObjectivePhase::Open;
    Dock.CentreCm = FVector(-500., 300., 0.);
    Dock.RadiusCm = 250.f;
    Dock.Carrier = Self;
    const LDHUD::FRimTether Box = LDHUD::RimTether(Escort, Self, Dock.CentreCm + FVector(225., 0., 0.), WarnCm);
    bGood &= TestTrue(TEXT("The F3 dock: shown and warning 25 cm from its edge, facing east (+X)"), Box.bShown && Box.bWarn
        && FMath::IsNearlyEqual(Box.FacingRad, 0., 1e-5) && FMath::IsNearlyEqual(double(Box.RadiusCm), 250., 1e-6));
    Dock.Carrier = Rival;
    bGood &= TestFalse(TEXT("A rival's box draws nothing for me"), LDHUD::RimTether(Escort, Self, Dock.CentreCm, WarnCm).bShown);
    return bGood;
}
#endif
