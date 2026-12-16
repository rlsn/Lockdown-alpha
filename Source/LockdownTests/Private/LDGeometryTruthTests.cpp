#include "Framework/LDCaptureTypes.h"
#include "Character/LDHitVfx.h"
#include "Vision/LDViewTypes.h"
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

// P3-C 四类地面语法: a contested circle's gold double track stays inside its approved edge and lifts over the ground inks; a
// boost pad's runway points its chevrons the way the route runs on from it (towards its gate, from public data only, north
// world -Y), all inside the pickup circle; 画地为牢's fence stands 35-45 cm; another contender's 回春 is an ankle glow, never a
// ground ring, and only its caster sees the dashed ring; the HUD's ring keys pick their grammar.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDGroundGrammarTest, "Lockdown.Rules.World.GroundGrammar",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDGroundGrammarTest::RunTest(const FString& Parameters)
{
    bool bGood = true;
    // The contested base: two tracks, the outer one's edge on the circle, both lifted over the ink.
    TArray<FTransform> Tracks;
    bGood &= TestTrue(TEXT("A 250 cm circle lays its double track"), LDGroundRing::BaseTrackTransforms(250., Tracks) && !Tracks.IsEmpty());
    bGood &= TestTrue(TEXT("The track's outer edge is the approved circle"), FMath::IsNearlyEqual(LDGroundRing::OuterEdgeCm(Tracks), 250., 1e-3));
    bGood &= TestTrue(TEXT("It lifts over the ground ink"), Tracks.Num() > 0 && Tracks[0].GetLocation().Z > LDGroundRing::BaseLiftCm);
    TArray<FTransform> Band;
    LDGroundRing::ChordTransforms(250., Band);
    bGood &= TestTrue(TEXT("Two tracks of the band's chord count"), Tracks.Num() == 2 * Band.Num());
    const auto Ink = [](const FLinearColor& Color, const FColor& Expected)
    {
        const FColor Shown = Color.ToFColor(true);
        return FMath::Abs(int32(Shown.R) - int32(Expected.R)) <= 1 && FMath::Abs(int32(Shown.G) - int32(Expected.G)) <= 1
            && FMath::Abs(int32(Shown.B) - int32(Expected.B)) <= 1;
    };
    bGood &= TestTrue(TEXT("The gold is #FFD23D, the runway #2DD4BF, the skirt #E8002E"), Ink(LDGroundRing::ContestedGold(), FColor(0xFF, 0xD2, 0x3D))
        && Ink(LDGroundRing::RunwayTeal(), FColor(0x2D, 0xD4, 0xBF)) && Ink(LDGroundRing::SkirtRed(), FColor(0xE8, 0x00, 0x2E)));

    // The runway's direction from data: a pad on the north side route between the turf and the north gate points north.
    const FVector Turf(1000., 2000., 0.), North(1200., -3000., 0.), East(6000., 2000., 0.), Pad(1600., -500., 0.);
    const TArray<FVector> Gates = {East, North};
    const FVector2D Forward = LDGroundRing::RunwayForward(Pad, Turf, Gates);
    bGood &= TestTrue(TEXT("The pad leads to the gate it is the smallest detour to (north = world -Y)"),
        FVector2D::DotProduct(Forward, (FVector2D(North) - FVector2D(Pad)).GetSafeNormal()) > .999 && Forward.Y < -.9);
    const FVector Mirror(1600., 4500., 0.);
    bGood &= TestTrue(TEXT("The same rule on a pad south of the turf points south: no direction is fixed"),
        LDGroundRing::RunwayForward(Mirror, Turf, {FVector(1200., 7500., 0.)}).Y > .9);
    bGood &= TestTrue(TEXT("Without a gate it runs on away from the turf"),
        FVector2D::DotProduct(LDGroundRing::RunwayForward(Pad, Turf, {}), (FVector2D(Pad) - FVector2D(Turf)).GetSafeNormal()) > .999);
    TArray<TPair<FVector2D, FVector2D>> Strokes;
    bGood &= TestTrue(TEXT("A 150 cm pad lays its runway"), LDGroundRing::RunwayStrokes(150., Forward, Strokes)
        && Strokes.Num() == LDGroundRing::RunwayOutlineStrokes + 4);
    for (int32 Index = 0; Index < Strokes.Num(); ++Index)
    {
        bGood &= TestTrue(TEXT("Every stroke lies inside the pickup circle"), Strokes[Index].Key.Size() < 150. && Strokes[Index].Value.Size() < 150.);
        if (Index >= LDGroundRing::RunwayOutlineStrokes)
        {
            bGood &= TestTrue(TEXT("Each chevron arm ends on its tip, ahead along the route"),
                FVector2D::DotProduct(Strokes[Index].Value, Forward) > FVector2D::DotProduct(Strokes[Index].Key, Forward)
                && FMath::IsNearlyZero(FVector2D::CrossProduct(Forward, Strokes[Index].Value), 1e-6));
        }
    }
    TArray<FTransform> Runway;
    bGood &= TestTrue(TEXT("Its strokes lay as flat segments"), LDGroundRing::RunwayTransforms(150., Forward, Runway) && Runway.Num() == Strokes.Num());
    // The seated road forward the public match carries wins over the turf-to-gate guess; the plate and its decal lie along it.
    FLDShowdownView Final;
    Final.BoostPadsCm = {Pad};
    Final.BoostPadForwards = {FVector(-3., 0., -1.).GetSafeNormal()};
    const FVector Along = LDGroundRing::RunwayAlong(Pad, Final, Turf, Gates);
    bGood &= TestTrue(TEXT("The pad takes its seated forward, slope and all"), Along.Equals(Final.BoostPadForwards[0], 1e-6));
    bGood &= TestTrue(TEXT("Without one it falls back to the turf-to-gate guess"),
        LDGroundRing::RunwayAlong(Mirror, Final, Turf, Gates).Equals(FVector(LDGroundRing::RunwayForward(Mirror, Turf, Gates), 0.), 1e-6));
    const FRotationMatrix Plate(LDGroundRing::RunwayPlateRotation(Along));
    bGood &= TestTrue(TEXT("The plate's +X runs along the road and its +Z is the road's normal"),
        Plate.GetUnitAxis(EAxis::X).Equals(Along, 1e-4) && FMath::IsNearlyZero(FVector::DotProduct(Plate.GetUnitAxis(EAxis::Z), Along), 1e-4)
        && Plate.GetUnitAxis(EAxis::Z).Z > .9 && FMath::IsNearlyZero(Plate.GetUnitAxis(EAxis::Y).Z, 1e-4));
    const FRotationMatrix Decal(LDGroundRing::RunwayDecalRotation(Along));
    bGood &= TestTrue(TEXT("The decal projects into the road and its chevrons (its -Y) point along it"),
        Decal.GetUnitAxis(EAxis::X).Equals(-Plate.GetUnitAxis(EAxis::Z), 1e-4) && Decal.GetUnitAxis(EAxis::Y).Equals(-Along, 1e-4));
    bGood &= TestTrue(TEXT("A 150 cm pad keeps the plate's plan size and never its height"),
        LDGroundRing::RunwayPlateScale(150.).Equals(FVector::OneVector) && LDGroundRing::RunwayPlateScale(75.).Equals(FVector(.5, .5, 1.)));
    float Low = 10.f, High = 0.f;
    for (int32 Step = 0; Step < 40; ++Step)
    {
        const float Breath = LDGroundRing::RunwayBreath(Step * .05, 1.f);
        Low = FMath::Min(Low, Breath);
        High = FMath::Max(High, Breath);
        bGood &= TestTrue(TEXT("Reduced effects breathe calmer; no effects hold steady"), LDGroundRing::RunwayBreath(Step * .05, .45f) <= Breath + 1e-6f
            && FMath::IsNearlyEqual(LDGroundRing::RunwayBreath(Step * .05, 0.f), 1.f));
    }
    bGood &= TestTrue(FString::Printf(TEXT("The trim breathes between 1 and its peak (%.2f..%.2f)"), Low, High),
        Low >= 1.f - 1e-4f && High <= LDGroundRing::RunwayBreathPeak + 1e-4f && High - Low > .5f);
    bGood &= TestTrue(TEXT("The HUD's ring keys pick the grammar"),
        LDGroundRing::GrammarOfKey(0xB0000000u | 1u) == LDGroundRing::EGrammar::Runway
        && LDGroundRing::GrammarOfKey(0xD0000000u | 7u) == LDGroundRing::EGrammar::Plain
        && LDGroundRing::GrammarOfKey(MAX_uint32) == LDGroundRing::EGrammar::Contested
        && LDGroundRing::GrammarOfKey(uint32(3) << 8 | 1u) == LDGroundRing::EGrammar::Contested);

    // 画地为牢's low fence.
    TArray<FTransform> Fence;
    bGood &= TestTrue(TEXT("A zone's fence stands"), LDGroundRing::FenceTransforms(300., Fence) && !Fence.IsEmpty());
    double Top = 0.;
    for (const FTransform& Part : Fence) { Top = FMath::Max(Top, Part.GetLocation().Z + Part.GetScale3D().Z * 50.); }
    bGood &= TestTrue(FString::Printf(TEXT("It is a low fence (%.1f cm)"), Top), Top >= 35. && Top <= 45.);

    // FFA 回春: the caster's dashed ring; to everyone else an ankle glow, never a ground ring.
    const LDHitVfx::FCardAuraLook Own = LDHitVfx::CardAuraLookOf(LDObservation::MendAura, true);
    const LDHitVfx::FCardAuraLook Other = LDHitVfx::CardAuraLookOf(LDObservation::MendAura, false);
    bGood &= TestTrue(TEXT("Its caster sees the dashed ring"), Own.System == LDSliceVfx::ESystem::RingNext && Own.Width > 0.f);
    bGood &= TestTrue(TEXT("Another contender's 回春 is no ground ring for an observer"),
        Other.System != LDSliceVfx::ESystem::RingBand && Other.System != LDSliceVfx::ESystem::RingNext
        && Other.System != LDSliceVfx::ESystem::RingDanger && Other.System != LDSliceVfx::ESystem::Count
        && Other.Width * 2.f <= LDHitVfx::MendOtherGlowCm + .01f && Other.Intensity < Own.Intensity);
    bGood &= TestTrue(TEXT("Other worn looks are the same for everyone"),
        LDHitVfx::CardAuraLookOf(LDObservation::ChaseRing, false).System == LDHitVfx::CardAuraLookOf(LDObservation::ChaseRing).System);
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
