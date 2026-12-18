#include "Framework/LDPacingTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "World/LDAirdrop.h"
#include "Framework/LDMatchTimeline.h"

namespace LDPacingDetail
{
// Retired numbers (2 dm_fog, 7 dm_livestream, 9 dm_littering) keep an empty id: nothing parses to them again.
const TCHAR* const DailyIds[] = {TEXT("none"), TEXT("dm_ice"), TEXT(""), TEXT("dm_typhoon"), TEXT("dm_bumper"),
    TEXT("dm_pinball"), TEXT("dm_swap"), TEXT(""), TEXT("dm_contagion"), TEXT(""), TEXT("dm_overtime"),
    TEXT("dm_patrol"), TEXT("dm_hide"), TEXT("dm_bounty"), TEXT("dm_potato"), TEXT("dm_tether"), TEXT("dm_freeskill"),
    TEXT("dm_airdrop"), TEXT("dm_grow")};
const TCHAR* const AffixIds[] = {TEXT("none"), TEXT("ca_overtime"), TEXT("ca_teambuild"), TEXT("ca_fridge"), TEXT("ca_bonus"),
    TEXT("ca_layoff"), TEXT("ca_audit")};
static_assert(UE_ARRAY_COUNT(DailyIds) == LDPacing::DailyModifiers + 1, "one id per daily modifier");
static_assert(UE_ARRAY_COUNT(AffixIds) == LDPacing::CampAffixes + 1, "one id per camp affix");
}

const TCHAR* LDPacing::DailyId(ELDDailyModifier Modifier)
{
    const int32 Index = int32(Modifier);
    return Index >= 0 && Index <= DailyModifiers && *LDPacingDetail::DailyIds[Index] ? LDPacingDetail::DailyIds[Index] : TEXT("none");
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
        if (*LDPacingDetail::DailyIds[Index] && Id.Equals(LDPacingDetail::DailyIds[Index], ESearchCase::CaseSensitive)) { return ELDDailyModifier(Index); }
    }
    return ELDDailyModifier::None;
}

bool LDPacing::DailyLive(ELDDailyModifier Modifier)
{
    const int32 Index = int32(Modifier);
    return Index >= 1 && Index <= DailyModifiers && *LDPacingDetail::DailyIds[Index];
}

bool LDPacing::DailyAllowed(ELDDailyModifier Modifier, int32 Segment)
{
    if (Segment < 0 || Segment >= DailySegments) { return false; }
    const bool bFinal = Segment == DailySegments - 1;
    switch (Modifier)
    {
    case ELDDailyModifier::Ice: case ELDDailyModifier::Bumper: case ELDDailyModifier::Pinball: case ELDDailyModifier::Contagion:
    case ELDDailyModifier::HideAndSeek: case ELDDailyModifier::FreeSkills: case ELDDailyModifier::GrowOnKill:
        return true;
    // The timed hotspots run on the timed field's clock, which the final does not have.
    case ELDDailyModifier::Typhoon: case ELDDailyModifier::Swap: case ELDDailyModifier::Overtime: case ELDDailyModifier::Tether:
    case ELDDailyModifier::AirdropRain: case ELDDailyModifier::HotPotato:
        return !bFinal;
    case ELDDailyModifier::Bounty:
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

bool LDPacing::DailyHas(ELDDailyModifier Active, ELDDailyModifier Secondary, ELDDailyModifier Modifier)
{
    return Modifier != ELDDailyModifier::None && (Active == Modifier || Secondary == Modifier);
}

ELDDailyModifier LDPacing::PickOvertimeDaily(uint64 Seed, ELDDailyModifier Active, const TArray<ELDDailyModifier>& Used)
{
    TArray<ELDDailyModifier> Fresh, Every;
    for (int32 Index = 1; Index <= DailyModifiers; ++Index)
    {
        const ELDDailyModifier Candidate = ELDDailyModifier(Index);
        if (Candidate == Active || !DailyAllowed(Candidate, DailySegments - 1)) { continue; }
        Every.Add(Candidate);
        if (!Used.Contains(Candidate)) { Fresh.Add(Candidate); }
    }
    const TArray<ELDDailyModifier>& Pool = Fresh.IsEmpty() ? Every : Fresh;
    return Pool.IsEmpty() ? ELDDailyModifier::None : Pool[int32(LDAirdrop::Mix(Seed) % uint64(Pool.Num()))];
}

bool LDPacing::StepOvertimeDaily(int64 NowMs, int64 EndsAtMs, int64 RemainingMs, uint64 Seed, ELDDailyModifier Active,
    const TArray<ELDDailyModifier>& Used, ELDDailyModifier& InOutSecondary)
{
    if (InOutSecondary != ELDDailyModifier::None || RemainingMs <= 0 || EndsAtMs <= 0 || NowMs >= EndsAtMs
        || EndsAtMs - NowMs > RemainingMs) { return false; }
    InOutSecondary = PickOvertimeDaily(Seed, Active, Used);
    return InOutSecondary != ELDDailyModifier::None;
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

bool LDPacing::DailyHidden(int64 NowMs, int64 MovedAtMs, int64 ReleasedAtMs, int64 HitAtMs, int64 StillMs, int64 RevealMs)
{
    const int64 ShownUntil = FMath::Max3(MovedAtMs + FMath::Max(StillMs, RevealMs), ReleasedAtMs + RevealMs,
        HitAtMs >= 0 ? HitAtMs + RevealMs : MIN_int64);
    return NowMs >= ShownUntil;
}

FGuid LDPacing::PickBounty(TConstArrayView<FBountyCandidate> Candidates)
{
    const FBountyCandidate* Best = nullptr;
    for (const FBountyCandidate& One : Candidates)
    {
        if (!One.Contender.IsValid()) { continue; }
        if (!Best || One.Kills > Best->Kills || (One.Kills == Best->Kills && (One.Level > Best->Level
            || (One.Level == Best->Level && One.Seat < Best->Seat))))
        {
            Best = &One;
        }
    }
    return Best ? Best->Contender : FGuid();
}

uint64 LDPacing::KillScore(bool bBounty, int64 ScaleBp)
{
    return bBounty ? FMath::Max<uint64>(1, uint64(FMath::Max<int64>(0, ScaleBp + 5000) / 10000)) : 1;
}

bool LDPacing::PotatoPasses(const FGuid& Holder, const FGuid& Attacker, const FGuid& Victim, const FGuid& Passer, int64 NowMs,
    int64 PasserUntilMs)
{
    return Holder.IsValid() && Attacker == Holder && Victim.IsValid() && Victim != Attacker
        && !(Victim == Passer && NowMs < PasserUntilMs);
}

int64 LDPacing::ShareBp(int64 Amount, int64 Bp)
{
    return Amount / 10000 * Bp + Amount % 10000 * Bp / 10000;
}

int64 LDPacing::CutCooldownMs(int64 DurationMs, int64 CutBp)
{
    return FMath::Max<int64>(1, ShareBp(DurationMs, 10000 - FMath::Clamp<int64>(CutBp, 0, 10000)));
}

int64 LDPacing::HasteCooldownMs(int64 DurationMs, int64 HasteBp)
{
    if (DurationMs <= 0 || HasteBp <= 0) { return DurationMs; }
    const int64 Divisor = 10000 + FMath::Min<int64>(HasteBp, 1000000);
    // DurationMs stays far below MAX_int64 / 10000 (a cooldown is at most a match long).
    return FMath::Max<int64>(1, (DurationMs * 10000 + Divisor - 1) / Divisor);
}

void LDPacing::RainLandOffsets(int64 SegmentMs, int64 IntervalMs, TArray<int64>& Out)
{
    Out.Reset();
    if (IntervalMs <= 0) { return; }
    for (int64 Land = IntervalMs; Land < SegmentMs; Land += IntervalMs) { Out.Add(Land); }
}

int32 LDPacing::GrowStacksAfterKill(int32 Stacks, int32 MaxStacks)
{
    return FMath::Clamp(Stacks + 1, 0, FMath::Max(0, MaxStacks));
}

int64 LDPacing::GrowBp(int32 Stacks, int64 PerKillBp)
{
    return int64(FMath::Max(0, Stacks)) * FMath::Max<int64>(0, PerKillBp);
}

FVector LDPacing::TyphoonBend(const FVector& Heading, const FVector2D& Wind, int64 TurnBp)
{
    const FVector Ground = FVector(Heading.X, Heading.Y, 0.).GetSafeNormal2D();
    const FVector Push = FVector(Wind.X, Wind.Y, 0.).GetSafeNormal2D();
    const double Turn = double(FMath::Clamp<int64>(TurnBp, 0, 10000)) / 10000.;
    if (Ground.IsNearlyZero() || Push.IsNearlyZero() || Turn <= 0) { return Ground; }
    const FVector Bend = Ground * (1. - Turn) + Push * Turn;
    return Bend.IsNearlyZero() ? Push : Bend.GetSafeNormal2D();
}
