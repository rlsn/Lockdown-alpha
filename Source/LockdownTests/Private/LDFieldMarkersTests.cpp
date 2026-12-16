#include "World/LDFieldMarkers.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDMatchTimeline.h"
#include "Framework/LDPacingTypes.h"
#include "Misc/AutomationTest.h"
#include "Region/LDMapGeometry.h"
#include "LDTestApprovedFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace LDFieldMarkersTests
{
// Test-only candidates around a centre at the origin, the same in every segment: one High camp per quadrant and Elite
// camps chosen so the opposite quadrant rule has something to prefer. The positions are not the approved world's.
FLDFieldMarkerState MakeState(const FLDDemoContentParameters& P)
{
    FLDFieldMarkerState State;
    FLDFieldMarkerSchedule& S = State.Schedule;
    S.StartedAtMs = 0;
    for (int32 Segment = 0; Segment < FLDTimelineParameters::TimedSegments; ++Segment)
    {
        S.SegmentEndsMs.Add(LDPacing::FieldSegmentEndMs(P, Segment));
    }
    S.RevealOffsetMs = P.CampMarkRevealMs;
    S.Seed = 0x5EED5EEDull;
    S.CentreCm = FVector::ZeroVector;
    const TArray<LDFieldMarkers::FCandidate> High = {{TEXT("h_ne"), FVector(1000, 1000, 0)}, {TEXT("h_nw"), FVector(-1000, 1000, 0)},
        {TEXT("h_sw"), FVector(-1000, -1000, 0)}, {TEXT("h_se"), FVector(1000, -1000, 0)}};
    const TArray<LDFieldMarkers::FCandidate> Elite = {{TEXT("e_ne"), FVector(3000, 3000, 0)}, {TEXT("e_sw1"), FVector(-3000, -2000, 0)},
        {TEXT("e_sw2"), FVector(-2000, -3000, 0)}, {TEXT("e_nw"), FVector(-3000, 3000, 0)}};
    S.High.Init(High, FLDTimelineParameters::TimedSegments);
    S.Elite.Init(Elite, FLDTimelineParameters::TimedSegments);
    return State;
}

FLDPublicMatchView ViewAt(const FLDFieldMarkerState& State, int64 NowMs, ELDMatchStage Stage = ELDMatchStage::FinalField)
{
    FLDPublicMatchView View;
    View.Generation = 1;
    View.PublicRevision = 1;
    View.Phase = Stage == ELDMatchStage::Rest ? ELDMatchPhase::Rest : ELDMatchPhase::Development;
    View.ServerNowMs = NowMs;
    View.OpenAtMs = 10000000;
    // A field running since T=0 at authority 0 makes T equal NowMs; a rest freezes T at NowMs.
    View.Timeline.Generation = View.Generation;
    View.Timeline.Stage = Stage;
    View.Timeline.FieldEndT = -1;
    if (Stage == ELDMatchStage::Rest)
    {
        View.Timeline.Step = ELDRestStep::Build;
        View.Timeline.FieldBaseMs = NowMs;
    }
    State.View(View.Markers);
    return View;
}

FName CampOf(const FLDFieldMarkerState& State, const FLDFieldMarker& Marker)
{
    const LDFieldMarkers::FCandidate* Camp = State.CampOf(Marker);
    return Camp ? Camp->CampId : NAME_None;
}

FLDDemoWorldPoint Point(int64 X, int64 Y)
{
    FLDDemoWorldPoint Out;
    for (FLDDemoRational* Axis : {&Out.X, &Out.Y, &Out.Z}) { Axis->Denominator = 1; }
    Out.X.Numerator = X;
    Out.Y.Numerator = Y;
    return Out;
}

// Every approved camp on a ring around the flagpole at the origin (test positions, not the approved world's), each with
// its approved member count.
FLDDemoWorldGeometry ApprovedCampRing(const FLDDemoContentDefinitions& Content)
{
    FLDDemoWorldGeometry World;
    FLDDemoWorldAnchor Capture;
    Capture.Id = Content.World.CaptureId; Capture.Kind = ELDDemoWorldAnchorKind::Capture; Capture.SurfaceId = TEXT("ground");
    Capture.PositionCm = Point(0, 0);
    World.Anchors.Add(Capture);
    for (int32 Index = 0; Index < Content.Camps.Num(); ++Index)
    {
        const FLDDemoCampPlacement& Placement = Content.Camps[Index];
        const FLDDemoMonsterDefinition* Monster = Content.Monsters.FindByPredicate(
            [&Placement](const FLDDemoMonsterDefinition& Row) { return Row.Id == Placement.MonsterId; });
        const double Angle = UE_DOUBLE_TWO_PI * Index / Content.Camps.Num();
        const int64 X = FMath::RoundToInt64(4000. * FMath::Cos(Angle)), Y = FMath::RoundToInt64(4000. * FMath::Sin(Angle));
        FLDDemoWorldAnchor Anchor;
        Anchor.Id = Placement.AnchorId; Anchor.Kind = ELDDemoWorldAnchorKind::Camp; Anchor.SurfaceId = TEXT("ground");
        Anchor.PositionCm = Point(X, Y);
        for (int32 Slot = 0; Monster && Slot < Monster->CountPerCamp; ++Slot)
        {
            FLDDemoWorldMemberHome Home;
            Home.Id = FString::Printf(TEXT("%s_%d"), *Placement.AnchorId, Slot);
            Home.PositionCm = Point(X + 75 * Slot, Y);
            Anchor.Members.Add(Home);
        }
        World.Anchors.Add(Anchor);
    }
    return World;
}

TSet<FName> CampIds(TConstArrayView<LDFieldMarkers::FCandidate> Camps)
{
    TSet<FName> Out;
    for (const LDFieldMarkers::FCandidate& Camp : Camps) { Out.Add(Camp.CampId); }
    return Out;
}
}

// #198 outer §5 camp markers (approved https://github.com/rlsn/Lockdown-alpha/issues/198#issuecomment-6752601175, comment
// 6752628806: "批准整套方案，按票内参数实施"): one High and one Elite camp marked REST.CampMarkRevealSec into each timed field segment, the Elite camp
// preferred in the quadrant opposite the High camp, never the previous segment's camp, taken once by the first clear
// and gone at the segment's end; none in the final field.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldMarkersTest, "Lockdown.Rules.DemoFieldMarkers",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldMarkersTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldMarkersTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Markers are revealed 11 s into each of the 180/240/300 s field segments"),
        P.CampMarkRevealMs == 11000 && P.FieldSegmentsMs == TArray<int64>({180000, 240000, 300000}));
    FLDFieldMarkerState State = MakeState(P);
    if (!TestTrue(TEXT("The test schedule is valid"), State.IsActive())) { return false; }
    // Every instant below follows from the approved segment length and reveal offset.
    const int64 Reveal = P.CampMarkRevealMs, Seg = LDPacing::FieldSegmentEndMs(P, 0), Seg2 = LDPacing::FieldSegmentEndMs(P, 1);
    int64 At = 0;
    bGood &= TestTrue(TEXT("Reveals at T=11/191/431 s, segment ends at 180/420/720 s, no fourth segment"),
        State.Schedule.RevealAtMs(1, At) && At == 11000 && State.Schedule.RevealAtMs(2, At) && At == 191000
        && State.Schedule.RevealAtMs(3, At) && At == 431000 && State.Schedule.EndAtMs(3, At) && At == 720000
        && !State.Schedule.RevealAtMs(4, At) && !State.Schedule.RevealAtMs(0, At));

    // Quadrants around the centre and the draws.
    const FVector Centre = FVector::ZeroVector;
    bGood &= TestTrue(TEXT("Opposite quadrants flip both signs"),
        (LDFieldMarkers::Quadrant(FVector(1, 1, 0), Centre) ^ 3) == LDFieldMarkers::Quadrant(FVector(-1, -1, 0), Centre)
        && (LDFieldMarkers::Quadrant(FVector(-1, 1, 0), Centre) ^ 3) == LDFieldMarkers::Quadrant(FVector(1, -1, 0), Centre));
    {
        const TArray<LDFieldMarkers::FCandidate>& Elite = State.Schedule.Elite[0];
        bool bOpposite = true, bSaw1 = false, bSaw2 = false, bNotPrevious = true, bFallback = true, bFallbackNotPrevious = true;
        TArray<LDFieldMarkers::FCandidate> NoneOpposite = {Elite[0], Elite[3]};
        for (uint64 Seed = 1; Seed <= 200; ++Seed)
        {
            const int32 Pick = LDFieldMarkers::PickElite(Seed, 1, FVector(1000, 1000, 0), Centre, Elite, INDEX_NONE);
            bOpposite &= Pick == 1 || Pick == 2;
            bSaw1 |= Pick == 1;
            bSaw2 |= Pick == 2;
            bNotPrevious &= LDFieldMarkers::PickElite(Seed, 2, FVector(1000, 1000, 0), Centre, Elite, 1) == 2;
            const int32 Any = LDFieldMarkers::PickElite(Seed, 3, FVector(1000, 1000, 0), Centre, NoneOpposite, 0);
            bFallback &= Any == 0 || Any == 1;
            bFallbackNotPrevious &= Any == 1;
        }
        bGood &= TestTrue(TEXT("The Elite camp is drawn uniformly among the opposite quadrant's camps"), bOpposite && bSaw1 && bSaw2);
        bGood &= TestTrue(TEXT("The previous segment's Elite camp is never drawn again"), bNotPrevious);
        bGood &= TestTrue(TEXT("Without an opposite camp any Elite camp but the previous one is drawn"), bFallback && bFallbackNotPrevious);
        TArray<int32> Uses;
        Uses.Init(0, 4);
        bool bHighNotPrevious = true;
        for (uint64 Seed = 1; Seed <= 400; ++Seed)
        {
            const int32 Previous = int32(Seed % 4);
            const int32 Pick = LDFieldMarkers::PickHigh(Seed, 2, Previous, 4);
            bHighNotPrevious &= Pick >= 0 && Pick < 4 && Pick != Previous;
            if (Pick >= 0 && Pick < 4) { ++Uses[Pick]; }
        }
        bGood &= TestTrue(TEXT("The High camp is never the previous one and every camp is drawn"),
            bHighNotPrevious && !Uses.Contains(0));
    }

    // Segment 1: nothing before the reveal, then both markers at once.
    TArray<FLDFieldMarker> Revealed, Expired;
    bGood &= TestTrue(TEXT("Before the first reveal nothing is public and the reveal is the next instant"),
        State.NextDueMs(0) == Reveal && !State.Advance(Reveal - 1, Revealed, Expired) && State.Segment == 0);
    TArray<FLDFieldMarkerView> Rows;
    State.View(Rows);
    bGood &= TestTrue(TEXT("No marker before the first reveal"), Rows.IsEmpty());
    bGood &= TestTrue(TEXT("At the first reveal one High and one Elite camp are revealed"), State.Advance(Reveal, Revealed, Expired)
        && State.Segment == 1 && Revealed.Num() == 2 && Expired.IsEmpty() && State.High.Phase == ELDFieldMarkerPhase::Revealed
        && State.Elite.Phase == ELDFieldMarkerPhase::Revealed);
    const FName High1 = CampOf(State, State.High), Elite1 = CampOf(State, State.Elite);
    const FLDFieldMarkerState Again = [&P, Reveal]()
    {
        FLDFieldMarkerState Copy = MakeState(P);
        TArray<FLDFieldMarker> R, E;
        Copy.Advance(Reveal, R, E);
        return Copy;
    }();
    bGood &= TestTrue(TEXT("The same server seed draws the same camps"),
        CampOf(Again, Again.High) == High1 && CampOf(Again, Again.Elite) == Elite1);
    State.View(Rows);
    bGood &= TestTrue(TEXT("The public view lists High then Elite with their camp, segment and instants"),
        Rows.Num() == 2 && Rows[0].Kind == ELDFieldMarkerKind::High && Rows[0].CampId == High1 && Rows[1].Kind == ELDFieldMarkerKind::Elite
        && Rows[1].CampId == Elite1 && Rows[0].Segment == 1 && Rows[0].RevealAtMs == Reveal && Rows[0].EndAtMs == Seg);
    FString Error;
    bGood &= TestTrue(TEXT("Revealed markers are a valid public view: ") + Error, LDCapture::ValidatePublicMatchView(ViewAt(State, 20000), Error));
    bGood &= TestFalse(TEXT("A marker cannot be public before its reveal"), LDCapture::ValidatePublicMatchView(ViewAt(State, Reveal - 1), Error));

    // The first clear takes it once; a camp that is not marked takes nothing.
    bGood &= TestTrue(TEXT("Only the marked camps are open, inside their segment"),
        State.OpenMarkerFor(High1, 20000) == &State.High && State.OpenMarkerFor(Elite1, 20000) == &State.Elite
        && !State.OpenMarkerFor(TEXT("h_unmarked"), 20000) && !State.OpenMarkerFor(High1, Seg) && !State.OpenMarkerFor(High1, Reveal - 1));
    const FGuid First(1, 0, 0, 0), Second(2, 0, 0, 0);
    bGood &= TestTrue(TEXT("The first clear claims the High marker"), State.Claim(ELDFieldMarkerKind::High, First, 30000)
        && State.High.Phase == ELDFieldMarkerPhase::Claimed && State.High.ClaimedBy == First);
    bGood &= TestTrue(TEXT("A claimed marker is not offered again in its segment"),
        !State.Claim(ELDFieldMarkerKind::High, Second, 31000) && !State.OpenMarkerFor(High1, 31000) && State.High.ClaimedBy == First);
    State.View(Rows);
    bGood &= TestTrue(TEXT("The public view only says it is taken"), Rows[0].Phase == ELDFieldMarkerPhase::Claimed
        && LDCapture::ValidatePublicMatchView(ViewAt(State, 31000), Error));
    bGood &= TestTrue(TEXT("While the Elite marker is open the segment end is due"), State.NextDueMs(31000) == Seg);

    // Segment end (the rest entry): the unclaimed marker expires without any reward.
    State.EndSegment(Expired);
    bGood &= TestTrue(TEXT("At the segment end the unclaimed marker expires"), Expired.Num() == 1
        && Expired[0].Kind == ELDFieldMarkerKind::Elite && State.Elite.Phase == ELDFieldMarkerPhase::Expired
        && !State.Claim(ELDFieldMarkerKind::Elite, Second, Seg) && !State.OpenMarkerFor(Elite1, Seg - 1));
    bGood &= TestTrue(TEXT("Expired and claimed markers are a valid rest view: ") + Error,
        LDCapture::ValidatePublicMatchView(ViewAt(State, Seg, ELDMatchStage::Rest), Error));
    {
        FLDFieldMarkerState Open = MakeState(P);
        Open.Advance(Reveal, Revealed, Expired);
        bGood &= TestFalse(TEXT("A revealed marker cannot outlive its segment into the rest"),
            LDCapture::ValidatePublicMatchView(ViewAt(Open, Seg, ELDMatchStage::Rest), Error));
        bGood &= TestTrue(TEXT("Reaching the segment end in the field expires both open markers"),
            Open.Advance(Seg, Revealed, Expired) && Expired.Num() == 2 && Open.Segment == 1);
    }

    // Segments 2 and 3: a new draw each, never the previous segment's camps.
    bGood &= TestTrue(TEXT("The next reveal is one offset into segment 2"), State.NextDueMs(Seg) == Seg + Reveal);
    bGood &= TestTrue(TEXT("At that instant segment 2 is revealed"), State.Advance(Seg + Reveal, Revealed, Expired) && State.Segment == 2
        && State.High.Phase == ELDFieldMarkerPhase::Revealed && State.Elite.Phase == ELDFieldMarkerPhase::Revealed);
    const FName High2 = CampOf(State, State.High), Elite2 = CampOf(State, State.Elite);
    bGood &= TestTrue(TEXT("Segment 2 marks other camps than segment 1"), High2 != High1 && Elite2 != Elite1);
    State.EndSegment(Expired);
    bGood &= TestTrue(TEXT("One offset into segment 3 it is revealed"), State.Advance(Seg2 + Reveal, Revealed, Expired) && State.Segment == 3);
    const FName High3 = CampOf(State, State.High), Elite3 = CampOf(State, State.Elite);
    bGood &= TestTrue(TEXT("Segment 3 marks other camps than segment 2"), High3 != High2 && Elite3 != Elite2);
    State.EndSegment(Expired);
    bGood &= TestTrue(TEXT("The final field has no marker: nothing more is due or revealed"),
        State.NextDueMs(LDPacing::TimedFieldMs(P)) == MAX_int64 && !State.Advance(900000, Revealed, Expired) && State.Segment == 3
        && State.High.Phase == ELDFieldMarkerPhase::Expired && State.Elite.Phase == ELDFieldMarkerPhase::Expired);

    FLDFieldMarkerState Invalid = MakeState(P);
    Invalid.Schedule.High[1].SetNum(1);
    bGood &= TestFalse(TEXT("A High tier with a single camp cannot avoid repeating it"), Invalid.IsActive());
    Invalid = MakeState(P);
    Invalid.Schedule.Elite[1].SetNum(1);
    bGood &= TestTrue(TEXT("Phase 2D: a lone active Elite camp is drawn as it is"), Invalid.IsActive());
    Invalid = MakeState(P);
    Invalid.Schedule.RevealOffsetMs = Invalid.Schedule.SegmentEndsMs[0];
    bGood &= TestFalse(TEXT("A reveal outside its segment is not valid"), Invalid.IsActive());
    bGood &= TestTrue(TEXT("The reward events are the growth domain's marker events"),
        LDFieldMarkers::RewardEvent(ELDFieldMarkerKind::High) == FName(TEXT("camp_marker_high"))
        && LDFieldMarkers::RewardEvent(ELDFieldMarkerKind::Elite) == FName(TEXT("camp_marker_elite")));
    return bGood;
}

// App Spec §5 tier opening: a marker draws among the camps standing as its tier in the segment, so F1 (no Elite camp open)
// marks only a High camp, drawn among the High anchors alone (camp rebalance v2: an unopened Upper anchor stands as Low and an
// unopened Elite or Ancient anchor as Mid); Review1-C 错峰解锁: F2 still marks only a High camp (its Elite anchors stand as Mid),
// from F3 the Elite marker draws among the Elite anchors only, and the open Upper anchors are never marked.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldMarkersTierOpeningTest, "Lockdown.Rules.DemoFieldMarkersTierOpening",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldMarkersTierOpeningTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldMarkersTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    FLDFieldMarkerState State;
    FString Error;
    if (!TestTrue(TEXT("Markers resolve from the approved camps: ") + Error,
        LDFieldMarkers::Resolve(*Catalog, ApprovedCampRing(Catalog->Get()), 0, 0x5EED, State, Error))) { return false; }
    const FLDFieldMarkerSchedule& S = State.Schedule;
    const TSet<FName> High1 = CampIds(S.Candidates(ELDFieldMarkerKind::High, 1)), Elite1 = CampIds(S.Candidates(ELDFieldMarkerKind::Elite, 1));
    const TSet<FName> High2 = CampIds(S.Candidates(ELDFieldMarkerKind::High, 2)), Elite2 = CampIds(S.Candidates(ELDFieldMarkerKind::Elite, 2));
    const TSet<FName> High3 = CampIds(S.Candidates(ELDFieldMarkerKind::High, 3)), Elite3 = CampIds(S.Candidates(ELDFieldMarkerKind::Elite, 3));
    const FName EliteAnchor(TEXT("e01")), AncientAnchor(TEXT("h09")), HighAnchor(TEXT("h05")), UpperAnchor(TEXT("h01"));
    bool bGood = TestTrue(TEXT("F1 has no Elite candidate; its High candidates are the High anchors, no stand-in"),
        Elite1.IsEmpty() && High1.Contains(HighAnchor) && !High1.Contains(UpperAnchor) && !High1.Contains(EliteAnchor) && !High1.Contains(AncientAnchor));
    bGood &= TestTrue(TEXT("From F2 an open Upper camp is never a marker candidate"),
        !High2.Contains(UpperAnchor) && !Elite2.Contains(UpperAnchor) && !High3.Contains(UpperAnchor) && !Elite3.Contains(UpperAnchor));
    bGood &= TestTrue(TEXT("F2 has no Elite candidate yet; the Elite and Ancient anchors, standing as Mid, are no High candidate"),
        Elite2.IsEmpty() && !High2.Contains(EliteAnchor) && !High2.Contains(AncientAnchor) && High2.Contains(HighAnchor));
    bGood &= TestTrue(TEXT("F3 draws Elite among the Elite anchors only and marks only camps of their own tier"),
        Elite3.Num() == 4 && Elite3.Contains(EliteAnchor) && !High3.Contains(AncientAnchor) && !High3.Contains(EliteAnchor) && High3.Contains(HighAnchor));

    TArray<FLDFieldMarker> Revealed, Expired;
    const int64 Reveal = P.CampMarkRevealMs, Seg = LDPacing::FieldSegmentEndMs(P, 0);
    bGood &= TestTrue(TEXT("At the F1 reveal only a High camp is marked"), State.Advance(Reveal, Revealed, Expired)
        && Revealed.Num() == 1 && Revealed[0].Kind == ELDFieldMarkerKind::High && High1.Contains(CampOf(State, State.High))
        && State.Elite.Kind == ELDFieldMarkerKind::None && State.Elite.Phase == ELDFieldMarkerPhase::None);
    TArray<FLDFieldMarkerView> Rows;
    State.View(Rows);
    bGood &= TestTrue(TEXT("The F1 public view lists the High marker alone and is valid: ") + Error,
        Rows.Num() == 1 && Rows[0].Kind == ELDFieldMarkerKind::High && LDCapture::ValidatePublicMatchView(ViewAt(State, Reveal + 1000), Error));
    bGood &= TestFalse(TEXT("No Elite marker can be taken in F1"), State.Claim(ELDFieldMarkerKind::Elite, FGuid(1, 0, 0, 0), Reveal + 1000));
    State.EndSegment(Expired);
    bGood &= TestTrue(TEXT("At the F2 reveal only the High marker appears"),
        State.Advance(Seg + Reveal, Revealed, Expired) && State.Segment == 2 && Revealed.Num() == 1
        && Revealed[0].Kind == ELDFieldMarkerKind::High && State.Elite.Kind == ELDFieldMarkerKind::None
        && High2.Contains(CampOf(State, State.High)));
    State.EndSegment(Expired);
    const int64 Seg2 = LDPacing::FieldSegmentEndMs(P, 1);
    bGood &= TestTrue(TEXT("At the F3 reveal both markers appear, the Elite one on an Elite anchor"),
        State.Advance(Seg2 + Reveal, Revealed, Expired) && State.Segment == 3 && Revealed.Num() == 2
        && State.Elite.Phase == ELDFieldMarkerPhase::Revealed && Elite3.Contains(CampOf(State, State.Elite))
        && High3.Contains(CampOf(State, State.High)));
    // FL-06 B-3: a marked camp cleared with no contender to credit voids its marker at once; the other stays open.
    bGood &= TestTrue(TEXT("An uncredited clear voids the marker at once"), State.Void(ELDFieldMarkerKind::Elite)
        && State.Elite.Phase == ELDFieldMarkerPhase::Expired && State.High.Phase == ELDFieldMarkerPhase::Revealed);
    bGood &= TestTrue(TEXT("A voided marker can no longer be taken or found open"),
        !State.Claim(ELDFieldMarkerKind::Elite, FGuid(1, 0, 0, 0), Seg2 + Reveal + 1000)
        && !State.OpenMarkerFor(CampOf(State, State.Elite), Seg2 + Reveal + 1000) && !State.Void(ELDFieldMarkerKind::Elite));
    State.View(Rows);
    bGood &= TestTrue(TEXT("The public view shows the voided marker as expired before the segment ends"),
        Rows.ContainsByPredicate([](const FLDFieldMarkerView& Row) { return Row.Kind == ELDFieldMarkerKind::Elite
            && Row.Phase == ELDFieldMarkerPhase::Expired; }));
    Expired.Reset();
    State.EndSegment(Expired);
    bGood &= TestTrue(TEXT("The segment end expires only the marker still open"), Expired.Num() == 1
        && Expired[0].Kind == ELDFieldMarkerKind::High);
    return bGood;
}
#endif
