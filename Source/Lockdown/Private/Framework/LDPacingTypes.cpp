#include "Framework/LDPacingTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "World/LDAirdrop.h"
#include "Framework/LDMatchTimeline.h"

namespace LDPacingDetail
{
const TCHAR* const DailyIds[] = {TEXT("none"), TEXT("dm_ice"), TEXT("dm_fog"), TEXT("dm_typhoon"), TEXT("dm_bumper"),
    TEXT("dm_pinball"), TEXT("dm_swap"), TEXT("dm_livestream"), TEXT("dm_contagion"), TEXT("dm_littering"), TEXT("dm_overtime"),
    TEXT("dm_patrol")};
const TCHAR* const AffixIds[] = {TEXT("none"), TEXT("ca_overtime"), TEXT("ca_teambuild"), TEXT("ca_fridge"), TEXT("ca_bonus"),
    TEXT("ca_layoff"), TEXT("ca_audit")};
static_assert(UE_ARRAY_COUNT(DailyIds) == LDPacing::DailyModifiers + 1, "one id per daily modifier");
static_assert(UE_ARRAY_COUNT(AffixIds) == LDPacing::CampAffixes + 1, "one id per camp affix");
}

const TCHAR* LDPacing::DailyId(ELDDailyModifier Modifier)
{
    const int32 Index = int32(Modifier);
    return Index >= 0 && Index <= DailyModifiers ? LDPacingDetail::DailyIds[Index] : TEXT("none");
}

const TCHAR* LDPacing::AffixId(ELDCampAffix Affix)
{
    const int32 Index = int32(Affix);
    return Index >= 0 && Index <= CampAffixes ? LDPacingDetail::AffixIds[Index] : TEXT("none");
}

ELDDailyModifier LDPacing::DailyFromId(const FString& Id)
{
    for (int32 Index = 1; Index <= DailyModifiers; ++Index)
    {
        if (Id.Equals(LDPacingDetail::DailyIds[Index], ESearchCase::CaseSensitive)) { return ELDDailyModifier(Index); }
    }
    return ELDDailyModifier::None;
}

bool LDPacing::DailyAllowed(ELDDailyModifier Modifier, int32 Segment)
{
    if (Segment < 0 || Segment >= DailySegments) { return false; }
    const bool bFinal = Segment == DailySegments - 1;
    switch (Modifier)
    {
    case ELDDailyModifier::Ice: case ELDDailyModifier::Fog: case ELDDailyModifier::Bumper: case ELDDailyModifier::Pinball:
    case ELDDailyModifier::Contagion: case ELDDailyModifier::Littering:
        return true;
    case ELDDailyModifier::Typhoon: case ELDDailyModifier::Swap: case ELDDailyModifier::Overtime:
        return !bFinal;
    case ELDDailyModifier::Livestream:
        return Segment == 1 || Segment == 2;
    // The Boss walks the second and third segments; patrol day sends him out at the start of the second.
    case ELDDailyModifier::Patrol:
        return Segment == 1;
    default:
        return false;
    }
}

void LDPacing::DrawDailyCandidates(uint64 Seed, int32 Segment, int32 Count, const TArray<ELDDailyModifier>& Used,
    TArray<ELDDailyModifier>& Out)
{
    Out.Reset();
    TArray<ELDDailyModifier> Pool;
    for (int32 Index = 1; Index <= DailyModifiers; ++Index)
    {
        const ELDDailyModifier Modifier = ELDDailyModifier(Index);
        if (DailyAllowed(Modifier, Segment) && !Used.Contains(Modifier)) { Pool.Add(Modifier); }
    }
    // Fisher-Yates prefix over the seeded stream: every ordered subset of Count is equally likely.
    uint64 State = Seed;
    const int32 Take = FMath::Clamp(Count, 0, FMath::Min(Pool.Num(), MaxDailyCandidates));
    for (int32 Index = 0; Index < Take; ++Index)
    {
        State = LDAirdrop::Mix(State + 0x9E3779B97F4A7C15ull);
        const int32 Pick = Index + int32(State % uint64(Pool.Num() - Index));
        Pool.Swap(Index, Pick);
        Out.Add(Pool[Index]);
    }
}

ELDDailyModifier LDPacing::TallyDailyVote(const TArray<ELDDailyModifier>& Candidates, const TArray<FDailyBallot>& Ballots, uint64 Seed)
{
    if (Candidates.IsEmpty()) { return ELDDailyModifier::None; }
    TArray<int32> Votes;
    Votes.SetNumZeroed(Candidates.Num());
    int32 Most = 0;
    for (const FDailyBallot& Ballot : Ballots)
    {
        if (!Votes.IsValidIndex(Ballot.Choice)) { continue; }
        Most = FMath::Max(Most, ++Votes[Ballot.Choice]);
    }
    if (Most == 0) { return Candidates[int32(LDAirdrop::Mix(Seed) % uint64(Candidates.Num()))]; }
    // Among the ballots for a most-voted candidate, the lowest level decides, then the earlier roster seat.
    const FDailyBallot* Decider = nullptr;
    for (const FDailyBallot& Ballot : Ballots)
    {
        if (!Votes.IsValidIndex(Ballot.Choice) || Votes[Ballot.Choice] != Most) { continue; }
        if (!Decider || Ballot.Level < Decider->Level || (Ballot.Level == Decider->Level && Ballot.Order < Decider->Order)) { Decider = &Ballot; }
    }
    return Candidates[Decider->Choice];
}

namespace LDPacingDetail
{
// The cumulative ends of the timed segments, or false when the lengths are not the approved three positive values.
bool SegmentEnds(const FLDDemoContentParameters& Parameters, int64 (&Out)[FLDTimelineParameters::TimedSegments])
{
    if (Parameters.FieldSegmentsMs.Num() != FLDTimelineParameters::TimedSegments) { return false; }
    int64 Sum = 0;
    for (int32 Index = 0; Index < FLDTimelineParameters::TimedSegments; ++Index)
    {
        const int64 Length = Parameters.FieldSegmentsMs[Index];
        if (Length <= 0 || Length > int64(MAX_int32) * 1000) { return false; }
        Sum += Length;
        Out[Index] = Sum;
    }
    return true;
}
}

int64 LDPacing::FieldSegmentStartMs(const FLDDemoContentParameters& Parameters, int32 Segment)
{
    int64 Ends[FLDTimelineParameters::TimedSegments] = {};
    if (Segment < 0 || Segment >= FLDTimelineParameters::TimedSegments || !LDPacingDetail::SegmentEnds(Parameters, Ends)) { return 0; }
    return Segment == 0 ? 0 : Ends[Segment - 1];
}

int64 LDPacing::FieldSegmentEndMs(const FLDDemoContentParameters& Parameters, int32 Segment)
{
    int64 Ends[FLDTimelineParameters::TimedSegments] = {};
    if (Segment < 0 || Segment >= FLDTimelineParameters::TimedSegments || !LDPacingDetail::SegmentEnds(Parameters, Ends)) { return 0; }
    return Ends[Segment];
}

int64 LDPacing::TimedFieldMs(const FLDDemoContentParameters& Parameters)
{
    return FieldSegmentEndMs(Parameters, FLDTimelineParameters::TimedSegments - 1);
}

int64 LDPacing::ShortestFieldSegmentMs(const FLDDemoContentParameters& Parameters)
{
    int64 Ends[FLDTimelineParameters::TimedSegments] = {};
    if (!LDPacingDetail::SegmentEnds(Parameters, Ends)) { return 0; }
    int64 Shortest = MAX_int64;
    for (const int64 Length : Parameters.FieldSegmentsMs) { Shortest = FMath::Min(Shortest, Length); }
    return Shortest;
}

int64 LDPacing::FieldRespawnWaitMs(const FLDDemoContentParameters& Parameters, int32 Level)
{
    return Parameters.RespawnBaseMs + Parameters.RespawnPerLevelMs * FMath::Max(Level, 0);
}

ELDCampAffix LDPacing::RollAffix(const FLDDemoContentParameters& Parameters, bool bLowTier, int64 Roll, int32 Pick)
{
    if (bLowTier) { return ELDCampAffix::None; }
    if (Roll < 0 || Roll >= Parameters.Affix.ChanceBp || Pick < 0 || Pick >= CampAffixes) { return ELDCampAffix::None; }
    return ELDCampAffix(Pick + 1);
}
