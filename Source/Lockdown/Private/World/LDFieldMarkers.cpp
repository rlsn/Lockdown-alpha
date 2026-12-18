#include "World/LDFieldMarkers.h"
#include "Framework/LDFieldRewardEvents.h"
#include "Development/LDDemoContentCatalog.h"
#include "Region/LDMapGeometry.h"
#include "World/LDAirdrop.h"
#include "World/LDCampLifecycle.h"
#include "Framework/LDMatchTimeline.h"
#include "Framework/LDPacingTypes.h"

namespace
{
    bool MarkerAdd(int64 A, int64 B, int64& Out)
    {
        if ((B > 0 && A > MAX_int64 - B) || (B < 0 && A < MIN_int64 - B)) { return false; }
        Out = A + B;
        return true;
    }

    // One uniform roll per segment and kind from the server-only seed.
    uint64 MarkerRoll(uint64 Seed, uint8 Segment, ELDFieldMarkerKind Kind)
    {
        return LDAirdrop::Mix(Seed ^ LDAirdrop::Mix(uint64(Segment) << 8 | uint64(Kind)));
    }

    FLDFieldMarker& MarkerOf(FLDFieldMarkerState& State, ELDFieldMarkerKind Kind)
    {
        return Kind == ELDFieldMarkerKind::High ? State.High : State.Elite;
    }

    int32 IndexOfCamp(TConstArrayView<LDFieldMarkers::FCandidate> Camps, FName CampId)
    {
        return CampId.IsNone() ? INDEX_NONE
            : Camps.IndexOfByPredicate([CampId](const LDFieldMarkers::FCandidate& Camp) { return Camp.CampId == CampId; });
    }
}

int32 LDFieldMarkers::Quadrant(const FVector& PositionCm, const FVector& CentreCm)
{
    return (PositionCm.X < CentreCm.X ? 1 : 0) | (PositionCm.Y < CentreCm.Y ? 2 : 0);
}

int32 LDFieldMarkers::PickHigh(uint64 Seed, uint8 Segment, int32 Previous, int32 Count)
{
    if (Count <= 0) { return INDEX_NONE; }
    const uint64 Roll = MarkerRoll(Seed, Segment, ELDFieldMarkerKind::High);
    if (Count == 1 || Previous < 0 || Previous >= Count) { return int32(Roll % uint64(Count)); }
    return int32((uint64(Previous) + 1 + Roll % uint64(Count - 1)) % uint64(Count));
}

int32 LDFieldMarkers::PickElite(uint64 Seed, uint8 Segment, const FVector& HighCm, const FVector& CentreCm,
    TConstArrayView<FCandidate> Elite, int32 Previous)
{
    if (Elite.IsEmpty()) { return INDEX_NONE; }
    const int32 Opposite = Quadrant(HighCm, CentreCm) ^ 3;
    TArray<int32, TInlineAllocator<8>> Legal;
    for (int32 Index = 0; Index < Elite.Num(); ++Index)
    {
        if (Index != Previous && Quadrant(Elite[Index].PositionCm, CentreCm) == Opposite) { Legal.Add(Index); }
    }
    if (Legal.IsEmpty())
    {
        for (int32 Index = 0; Index < Elite.Num(); ++Index)
        {
            if (Index != Previous || Elite.Num() == 1) { Legal.Add(Index); }
        }
    }
    return Legal[int32(MarkerRoll(Seed, Segment, ELDFieldMarkerKind::Elite) % uint64(Legal.Num()))];
}

const TCHAR* LDFieldMarkers::KindName(ELDFieldMarkerKind Kind)
{
    switch (Kind)
    {
    case ELDFieldMarkerKind::High: return TEXT("high");
    case ELDFieldMarkerKind::Elite: return TEXT("elite");
    default: return TEXT("none");
    }
}

FName LDFieldMarkers::RewardEvent(ELDFieldMarkerKind Kind)
{
    switch (Kind)
    {
    case ELDFieldMarkerKind::High: return FName(LDFieldRewardEvent::CampMarkerHigh);
    case ELDFieldMarkerKind::Elite: return FName(LDFieldRewardEvent::CampMarkerElite);
    default: return NAME_None;
    }
}

bool FLDFieldMarkerSchedule::IsValid() const
{
    int64 Last = 0;
    if (StartedAtMs < 0 || RevealOffsetMs <= 0 || SegmentEndsMs.IsEmpty() || Seed == 0
        || CentreCm.ContainsNaN() || High.Num() != Segments() || Elite.Num() != Segments() || !EndAtMs(Segments(), Last))
    {
        return false;
    }
    for (int32 Index = 0; Index < SegmentEndsMs.Num(); ++Index)
    {
        const int64 Start = Index == 0 ? 0 : SegmentEndsMs[Index - 1];
        // A drawn tier needs a second camp so it can avoid repeating the previous segment's High camp; a lone active Elite
        // camp (Phase 2D rotation) is drawn as it is.
        if (SegmentEndsMs[Index] - Start <= RevealOffsetMs || High[Index].Num() < 2) { return false; }
        for (const TArray<LDFieldMarkers::FCandidate>* Group : {&High[Index], &Elite[Index]})
        {
            for (const LDFieldMarkers::FCandidate& Camp : *Group)
            {
                if (Camp.CampId.IsNone() || Camp.PositionCm.ContainsNaN()) { return false; }
            }
        }
    }
    return true;
}

TConstArrayView<LDFieldMarkers::FCandidate> FLDFieldMarkerSchedule::Candidates(ELDFieldMarkerKind Kind, uint8 Segment) const
{
    const TArray<TArray<LDFieldMarkers::FCandidate>>& Groups = Kind == ELDFieldMarkerKind::High ? High : Elite;
    if (Kind == ELDFieldMarkerKind::None || Segment < 1 || !Groups.IsValidIndex(Segment - 1)) { return {}; }
    return Groups[Segment - 1];
}

bool FLDFieldMarkerSchedule::RevealAtMs(uint8 Segment, int64& Out) const
{
    int64 Start = 0;
    return Segment >= 1 && Segment <= Segments()
        && MarkerAdd(StartedAtMs, Segment == 1 ? 0 : SegmentEndsMs[Segment - 2], Start) && MarkerAdd(Start, RevealOffsetMs, Out);
}

bool FLDFieldMarkerSchedule::EndAtMs(uint8 Segment, int64& Out) const
{
    return Segment >= 1 && Segment <= Segments() && MarkerAdd(StartedAtMs, SegmentEndsMs[Segment - 1], Out);
}

bool FLDFieldMarkerState::Advance(int64 NowMs, TArray<FLDFieldMarker>& OutRevealed, TArray<FLDFieldMarker>& OutExpired)
{
    OutRevealed.Reset();
    OutExpired.Reset();
    if (!Schedule.IsValid()) { return false; }
    bool bChanged = false;
    int64 RevealAt = 0, EndAt = 0;
    while (Segment < Schedule.Segments() && Schedule.RevealAtMs(uint8(Segment + 1), RevealAt) && RevealAt <= NowMs)
    {
        // The previous segment's markers end before the next one is drawn against their camps.
        EndSegment(OutExpired);
        const LDFieldMarkers::FCandidate* PreviousHigh = CampOf(High);
        const LDFieldMarkers::FCandidate* PreviousElite = CampOf(Elite);
        const FName PreviousHighId = PreviousHigh ? PreviousHigh->CampId : NAME_None;
        const FName PreviousEliteId = PreviousElite ? PreviousElite->CampId : NAME_None;
        ++Segment;
        const TConstArrayView<LDFieldMarkers::FCandidate> HighCamps = Schedule.Candidates(ELDFieldMarkerKind::High, Segment);
        const TConstArrayView<LDFieldMarkers::FCandidate> EliteCamps = Schedule.Candidates(ELDFieldMarkerKind::Elite, Segment);
        const int32 HighIndex = LDFieldMarkers::PickHigh(Schedule.Seed, Segment, IndexOfCamp(HighCamps, PreviousHighId), HighCamps.Num());
        High = {ELDFieldMarkerKind::High, HighIndex, ELDFieldMarkerPhase::Revealed};
        OutRevealed.Add(High);
        // App Spec §5: no Elite marker in a segment whose Elite tier has not opened.
        Elite = {};
        if (!EliteCamps.IsEmpty())
        {
            const int32 EliteIndex = LDFieldMarkers::PickElite(Schedule.Seed, Segment, HighCamps[HighIndex].PositionCm,
                Schedule.CentreCm, EliteCamps, IndexOfCamp(EliteCamps, PreviousEliteId));
            Elite = {ELDFieldMarkerKind::Elite, EliteIndex, ELDFieldMarkerPhase::Revealed};
            OutRevealed.Add(Elite);
        }
        bChanged = true;
    }
    if (Segment > 0 && Schedule.EndAtMs(Segment, EndAt) && NowMs >= EndAt)
    {
        const int32 Before = OutExpired.Num();
        EndSegment(OutExpired);
        bChanged |= OutExpired.Num() != Before;
    }
    return bChanged || !OutExpired.IsEmpty();
}

int64 FLDFieldMarkerState::NextDueMs(int64 NowMs) const
{
    int64 Due = MAX_int64, At = 0;
    if (!Schedule.IsValid()) { return Due; }
    if (Segment < Schedule.Segments() && Schedule.RevealAtMs(uint8(Segment + 1), At) && At > NowMs) { Due = At; }
    const bool bOpen = High.Phase == ELDFieldMarkerPhase::Revealed || Elite.Phase == ELDFieldMarkerPhase::Revealed;
    if (Segment > 0 && bOpen && Schedule.EndAtMs(Segment, At) && At > NowMs) { Due = FMath::Min(Due, At); }
    return Due;
}

const FLDFieldMarker* FLDFieldMarkerState::OpenMarkerFor(FName CampId, int64 NowMs) const
{
    int64 RevealAt = 0, EndAt = 0;
    if (CampId.IsNone() || Segment == 0 || !Schedule.RevealAtMs(Segment, RevealAt) || !Schedule.EndAtMs(Segment, EndAt)
        || NowMs < RevealAt || NowMs >= EndAt)
    {
        return nullptr;
    }
    for (const FLDFieldMarker* Marker : {&High, &Elite})
    {
        const LDFieldMarkers::FCandidate* Camp = CampOf(*Marker);
        if (Marker->Phase == ELDFieldMarkerPhase::Revealed && Camp && Camp->CampId == CampId) { return Marker; }
    }
    return nullptr;
}

bool FLDFieldMarkerState::Claim(ELDFieldMarkerKind Kind, const FGuid& Contender, int64 NowMs)
{
    if (Kind != ELDFieldMarkerKind::High && Kind != ELDFieldMarkerKind::Elite) { return false; }
    FLDFieldMarker& Marker = MarkerOf(*this, Kind);
    if (Marker.Phase != ELDFieldMarkerPhase::Revealed || !Contender.IsValid()) { return false; }
    Marker.Phase = ELDFieldMarkerPhase::Claimed;
    Marker.ClaimedBy = Contender;
    Marker.ClaimedAtMs = NowMs;
    return true;
}

bool FLDFieldMarkerState::Void(ELDFieldMarkerKind Kind)
{
    if (Kind != ELDFieldMarkerKind::High && Kind != ELDFieldMarkerKind::Elite) { return false; }
    FLDFieldMarker& Marker = MarkerOf(*this, Kind);
    if (Marker.Phase != ELDFieldMarkerPhase::Revealed) { return false; }
    Marker.Phase = ELDFieldMarkerPhase::Expired;
    return true;
}

void FLDFieldMarkerState::EndSegment(TArray<FLDFieldMarker>& OutExpired)
{
    for (FLDFieldMarker* Marker : {&High, &Elite})
    {
        if (Marker->Phase != ELDFieldMarkerPhase::Revealed) { continue; }
        Marker->Phase = ELDFieldMarkerPhase::Expired;
        OutExpired.Add(*Marker);
    }
}

const LDFieldMarkers::FCandidate* FLDFieldMarkerState::CampOf(const FLDFieldMarker& Marker) const
{
    const TConstArrayView<LDFieldMarkers::FCandidate> Group = Schedule.Candidates(Marker.Kind, Segment);
    return Group.IsValidIndex(Marker.Candidate) ? &Group[Marker.Candidate] : nullptr;
}

void FLDFieldMarkerState::View(TArray<FLDFieldMarkerView>& Out) const
{
    Out.Reset();
    int64 RevealAt = 0, EndAt = 0;
    if (!Schedule.IsValid() || Segment == 0 || !Schedule.RevealAtMs(Segment, RevealAt) || !Schedule.EndAtMs(Segment, EndAt)) { return; }
    for (const FLDFieldMarker* Marker : {&High, &Elite})
    {
        const LDFieldMarkers::FCandidate* Camp = CampOf(*Marker);
        if (!Camp || Marker->Phase == ELDFieldMarkerPhase::None) { continue; }
        FLDFieldMarkerView& Row = Out.AddDefaulted_GetRef();
        Row.Segment = Segment;
        Row.Kind = Marker->Kind;
        Row.CampId = Camp->CampId;
        Row.PositionCm = Camp->PositionCm;
        Row.Phase = Marker->Phase;
        Row.RevealAtMs = RevealAt;
        Row.EndAtMs = EndAt;
    }
}

bool LDFieldMarkers::Resolve(const FLDDemoContentSnapshot& Content, const FLDDemoWorldGeometry& Geometry, int64 StartedAtMs,
    uint64 AirdropSeed, FLDFieldMarkerState& Out, FString& Error, const TArray<TArray<FName>>* ActiveBySegment)
{
    Out = {};
    const FLDDemoContentDefinitions& D = Content.Get();
    FLDCampRoster Roster;
    if (!LDCamp::BuildRoster(D, Geometry, Roster, Error)) { return false; }
    FLDFieldMarkerState Candidate;
    FLDFieldMarkerSchedule& S = Candidate.Schedule;
    // Draws index a fixed, id-ordered candidate list per segment, independent of the content row order.
    const auto ById = [](const FCandidate& A, const FCandidate& B) { return A.CampId.LexicalLess(B.CampId); };
    for (uint8 Segment = 0; Segment < FLDTimelineParameters::TimedSegments; ++Segment)
    {
        const TArray<FName>* Active = ActiveBySegment && ActiveBySegment->IsValidIndex(Segment) ? &(*ActiveBySegment)[Segment] : nullptr;
        TArray<FCandidate> High, Elite;
        for (int32 Camp = 0; Camp < Roster.Camps.Num(); ++Camp)
        {
            const FLDCampSpec& Lineup = Roster.Lineup(Camp, Segment);
            if (Active && !Active->Contains(Lineup.CampId)) { continue; }
            if (Lineup.Tier == ELDDemoCampTier::High) { High.Add({Lineup.CampId, Lineup.AnchorCm}); }
            else if (Lineup.Tier == ELDDemoCampTier::Elite) { Elite.Add({Lineup.CampId, Lineup.AnchorCm}); }
        }
        High.Sort(ById);
        Elite.Sort(ById);
        S.High.Add(MoveTemp(High));
        S.Elite.Add(MoveTemp(Elite));
    }
    const FLDDemoWorldAnchor* Centre = Geometry.Anchors.FindByPredicate([&D](const FLDDemoWorldAnchor& Anchor)
        { return Anchor.Kind == ELDDemoWorldAnchorKind::Capture && Anchor.Id == D.World.CaptureId; });
    if (!Centre)
    {
        Error = TEXT("Camp markers need the compiled flagpole anchor as the map centre.");
        return false;
    }
    if (!Centre->PositionCm.ToVector(S.CentreCm, Error)) { return false; }
    S.StartedAtMs = StartedAtMs;
    for (int32 Segment = 0; Segment < FLDTimelineParameters::TimedSegments; ++Segment)
    {
        S.SegmentEndsMs.Add(LDPacing::FieldSegmentEndMs(D.Parameters, Segment));
    }
    S.RevealOffsetMs = D.Parameters.CampMarkRevealMs;
    S.Seed = LDAirdrop::Mix(AirdropSeed ^ 0x43414D50'4D41524Bull);
    S.Seed = S.Seed ? S.Seed : 1;
    if (!S.IsValid())
    {
        Error = TEXT("The approved camp marker parameters or camps are invalid (each timed segment needs two High camps).");
        return false;
    }
    Out = MoveTemp(Candidate);
    Error.Reset();
    return true;
}
