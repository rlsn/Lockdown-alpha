#include "Development/LDCampGrowth.h"

#include "Development/LDDemoContentDefinitions.h"
#include "Combat/LDAttributeProjection.h"
#include "Framework/LDMatchTimeline.h"
#include "Framework/LDPacingTypes.h"

namespace
{
    // Non-negative operands only; true when the result fits.
    bool CheckedMul(int64 A, int64 B, int64& Out)
    {
        if (A < 0 || B < 0 || (B != 0 && A > MAX_int64 / B)) { return false; }
        Out = A * B;
        return true;
    }

    bool CheckedAdd(int64 A, int64 B, int64& Out)
    {
        if (A < 0 || B < 0 || A > MAX_int64 - B) { return false; }
        Out = A + B;
        return true;
    }

    // Value * (10000 + PerStageBp * Stage) / 10000, floored; false on overflow or a negative input.
    bool Grow(int64 Value, int64 PerStageBp, uint8 Stage, int64& Out)
    {
        Out = 0;
        int64 StepBp = 0, FactorBp = 0, Product = 0;
        if (!CheckedMul(PerStageBp, int64(Stage), StepBp) || !CheckedAdd(10000, StepBp, FactorBp)
            || !CheckedMul(Value, FactorBp, Product))
        {
            return false;
        }
        Out = Product / 10000;
        return true;
    }
}

uint8 LDCampGrowth::FieldSegment(const FLDDemoContentParameters& Parameters, int64 SinceMatchStartMs)
{
    if (SinceMatchStartMs <= 0 || LDPacing::TimedFieldMs(Parameters) <= 0) { return 0; }
    // The timed segments ended by the field progress T; the final field counts as one more.
    uint8 Segment = 0;
    while (Segment < FLDTimelineParameters::TimedSegments && SinceMatchStartMs >= LDPacing::FieldSegmentEndMs(Parameters, int32(Segment)))
    {
        ++Segment;
    }
    return Segment;
}

uint8 LDCampGrowth::Stage(const FLDDemoContentParameters& Parameters, int64 SinceMatchStartMs)
{
    if (SinceMatchStartMs <= 0 || LDPacing::TimedFieldMs(Parameters) <= 0 || Parameters.CampGrowthStagesPerSegment <= 0
        || Parameters.CampGrowthMaxStage <= 0)
    {
        return 0;
    }
    return SegmentStage(Parameters, FieldSegment(Parameters, SinceMatchStartMs));
}

uint8 LDCampGrowth::SegmentStage(const FLDDemoContentParameters& Parameters, uint8 Segment)
{
    if (Parameters.CampGrowthStagesPerSegment <= 0 || Parameters.CampGrowthMaxStage <= 0) { return 0; }
    const int64 Cap = FMath::Min<int64>(Parameters.CampGrowthMaxStage, MAX_uint8);
    const int64 Steps = Parameters.CampGrowthStagesPerSegment;
    const int64 Reached = FMath::Min(int64(Segment), Cap) * FMath::Min(Steps, Cap);
    return uint8(FMath::Min(Reached, Cap));
}

bool LDCampGrowth::TierOpen(const FLDDemoContentParameters& Parameters, ELDDemoCampTier Tier, uint8 Segment)
{
    const int64 Opens = Tier == ELDDemoCampTier::Upper ? Parameters.CampUpperOpenSegment
        : Tier == ELDDemoCampTier::Elite ? Parameters.CampEliteOpenSegment
        : Tier == ELDDemoCampTier::Ancient ? Parameters.CampAncientOpenSegment : 1;
    return int64(Segment) + 1 >= Opens;
}

bool LDCampGrowth::Gated(ELDDemoCampTier Tier)
{
    return Tier == ELDDemoCampTier::Upper || Tier == ELDDemoCampTier::Elite || Tier == ELDDemoCampTier::Ancient;
}

ELDDemoCampTier LDCampGrowth::StandInTier(ELDDemoCampTier Tier)
{
    switch (Tier)
    {
    case ELDDemoCampTier::Upper: return ELDDemoCampTier::Low;
    case ELDDemoCampTier::Elite:
    case ELDDemoCampTier::Ancient: return ELDDemoCampTier::Mid;
    default: return Tier;
    }
}

bool LDCampGrowth::CarriesAffix(ELDDemoCampTier Tier)
{
    return TierRank(Tier) >= TierRank(ELDDemoCampTier::High);
}

bool LDCampGrowth::ValidOpenings(const FLDDemoContentParameters& Parameters)
{
    for (const int64 Opens : {Parameters.CampUpperOpenSegment, Parameters.CampEliteOpenSegment, Parameters.CampAncientOpenSegment})
    {
        if (Opens < 1 || Opens > FLDTimelineParameters::TimedSegments) { return false; }
    }
    return true;
}

int32 LDCampGrowth::TierRank(ELDDemoCampTier Tier)
{
    switch (Tier)
    {
    case ELDDemoCampTier::Low: return 0;
    case ELDDemoCampTier::Mid: return 1;
    case ELDDemoCampTier::High: return 2;
    case ELDDemoCampTier::Upper: return 3;
    case ELDDemoCampTier::Elite: return 4;
    case ELDDemoCampTier::Ancient: return 5;
    default: return INDEX_NONE;
    }
}

bool LDCampGrowth::ParseTier(const FString& Text, ELDDemoCampTier& Out)
{
    static const TPair<const TCHAR*, ELDDemoCampTier> Names[] = {
        {TEXT("Low"), ELDDemoCampTier::Low}, {TEXT("Mid"), ELDDemoCampTier::Mid}, {TEXT("High"), ELDDemoCampTier::High},
        {TEXT("Upper"), ELDDemoCampTier::Upper}, {TEXT("Elite"), ELDDemoCampTier::Elite}, {TEXT("Ancient"), ELDDemoCampTier::Ancient}};
    for (const auto& Name : Names)
    {
        if (Text.Equals(Name.Key, ESearchCase::CaseSensitive))
        {
            Out = Name.Value;
            return true;
        }
    }
    return false;
}

bool LDCampGrowth::ScaleBody(const FLDDemoContentParameters& Parameters, const FLDDemoMonsterDefinition& Base, uint8 Stage,
    FLDDemoMonsterDefinition& Out, FString& Error)
{
    Out = Base;
    int64 ResistBonusP2 = 0;
    if (Stage > Parameters.CampGrowthMaxStage
        || !Grow(Base.HPP2, Parameters.CampGrowthHPPerStageBp, Stage, Out.HPP2)
        || !Grow(Base.AttackP2, Parameters.CampGrowthAttackPerStageBp, Stage, Out.AttackP2)
        || !CheckedMul(Parameters.CampGrowthResistPerStageP2, int64(Stage), ResistBonusP2)
        || !CheckedAdd(Base.ResistP2, ResistBonusP2, Out.ResistP2)
        || Out.HPP2 <= 0)
    {
        Out = Base;
        Error = FString::Printf(TEXT("Camp growth stage %u of %s is outside the approved curve."), Stage, *Base.Id);
        return false;
    }
    Error.Reset();
    return true;
}

bool LDCampGrowth::RewardXP(const FLDDemoContentParameters& Parameters, const FLDDemoMonsterDefinition& Base, uint8 Stage,
    int64& Out)
{
    Out = 0;
    return Stage <= Parameters.CampGrowthMaxStage && Grow(Base.RewardXP, Parameters.CampGrowthRewardXPPerStageBp, Stage, Out);
}

bool LDCampGrowth::ApplySpawnTerms(const FLDDemoContentParameters& Parameters, ELDCampAffix Affix, bool bPeddler,
    FLDDemoMonsterDefinition& InOut, FString& Error)
{
    const auto Scale = [&Error](int64 Value, int64 Bp, int64& Out)
    {
        if (Value < 0 || Bp < 0 || (Value > 0 && Bp > MAX_int64 / Value))
        {
            Error = TEXT("A camp spawn term overflowed.");
            return false;
        }
        Out = Value * Bp / 10000;
        return true;
    };
    if (Affix == ELDCampAffix::Bonus && !Scale(InOut.HPP2, 10000 + Parameters.Affix.BonusHPBp, InOut.HPP2)) { return false; }
    if (Affix == ELDCampAffix::Overtime)
    {
        // Attack speed is a rational: one attack per AttackIntervalMs; +30% shortens the interval to interval / 1.3.
        const int64 Bp = 10000 + Parameters.Affix.OvertimeAttackSpeedBp;
        int64& N = InOut.AttackSpeed.Numerator;
        int64& D = InOut.AttackSpeed.Denominator;
        if (N <= 0 || D <= 0 || Bp <= 0 || InOut.AttackIntervalMs < 0)
        {
            Error = TEXT("A camp spawn term overflowed.");
            return false;
        }
        // FMath::GreatestCommonDivisor is int32; the exact rationals here are int64.
        const auto Gcd = [](int64 A, int64 B) { while (B != 0) { const int64 T = B; B = A % B; A = T; } return A; };
        // Cross-cancel before the checked products so an exact speed whose reduced result fits never overflows.
        const int64 G1 = Gcd(N, 10000);
        const int64 G2 = Gcd(Bp, D);
        const int64 NA = N / G1, NB = Bp / G2, DA = D / G2, DB = int64(10000) / G1;
        if (NA > MAX_int64 / NB || DA > MAX_int64 / DB)
        {
            Error = TEXT("A camp spawn term overflowed.");
            return false;
        }
        N = NA * NB;
        D = DA * DB;
        const int64 Divisor = Gcd(N, D);
        N /= Divisor;
        D /= Divisor;
        // Interval / (Bp / 10000), rounded up, without forming Interval * 10000.
        const int64 Interval = InOut.AttackIntervalMs;
        const int64 Shortened = Interval / Bp * 10000 + ((Interval % Bp) * 10000 + Bp - 1) / Bp;
        InOut.AttackIntervalMs = FMath::Max<int64>(InOut.AttackWindupMs + 1, Shortened);
    }
    if (bPeddler)
    {
        InOut.HPP2 = Parameters.Explore.PeddlerHPP2;
        InOut.MoveSpeedCmPerSec = Parameters.Explore.PeddlerMoveSpeedCmPerSec;
        InOut.AttackP2 = 0;
    }
    Error.Reset();
    return true;
}

bool LDCampGrowth::CampCardOp(ELDDemoEffectOp Op)
{
    switch (Op)
    {
    case ELDDemoEffectOp::LastStand: case ELDDemoEffectOp::Lifesteal: case ELDDemoEffectOp::ElementAura:
    case ELDDemoEffectOp::Thorns: case ELDDemoEffectOp::IronHedgehog: case ELDDemoEffectOp::IdleCharge:
    case ELDDemoEffectOp::EagleStance: case ELDDemoEffectOp::FocusAttackSpeed: case ELDDemoEffectOp::ChaseSteal:
        return true;
    default:
        return false;
    }
}

int32 LDCampGrowth::CardCount(const FLDDemoContentParameters& Parameters, ELDDemoCampTier Tier)
{
    switch (Tier)
    {
    case ELDDemoCampTier::Mid: return int32(Parameters.CampMidCards);
    case ELDDemoCampTier::High: return int32(Parameters.CampHighCards);
    case ELDDemoCampTier::Upper: return int32(Parameters.CampUpperCards);
    case ELDDemoCampTier::Elite: return int32(Parameters.CampEliteCards);
    case ELDDemoCampTier::Ancient: return int32(Parameters.CampAncientCards);
    default: return 0;
    }
}

uint8 LDCampGrowth::CardLevel(const FLDDemoContentParameters& Parameters, uint8 Stage)
{
    return uint8(FMath::Clamp<int64>(Parameters.CampCardBaseLevel + Parameters.CampCardLevelsPerStage * Stage, 1, MaxCardLevel));
}

bool LDCampGrowth::RollCards(const FLDDemoContentDefinitions& Content, ELDDemoCampTier Tier, FRandomStream& Random,
    TArray<FLDCampCard>& Out, FString& Error)
{
    Out.Reset();
    const int32 Count = CardCount(Content.Parameters, Tier);
    TArray<const FLDDemoCardDefinition*> Undrawn;
    for (const FLDDemoCardDefinition& Card : Content.Cards) { if (Card.bCamp) { Undrawn.Add(&Card); } }
    if (Count > Undrawn.Num())
    {
        Error = FString::Printf(TEXT("A camp spawn draws %d camp cards from %d."), Count, Undrawn.Num());
        return false;
    }
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const FLDDemoCardDefinition* Card = Undrawn[Random.RandRange(0, Undrawn.Num() - 1)];
        Undrawn.Remove(Card);
        FLDCampCard& Row = Out.AddDefaulted_GetRef();
        Row.CardId = FName(*Card->Id);
        if (!Card->ChooseElements.IsEmpty())
        {
            Row.Element = Card->ChooseElements[Random.RandRange(0, Card->ChooseElements.Num() - 1)];
        }
    }
    Error.Reset();
    return true;
}

TArray<FLDInstalledCardTerm> LDCampGrowth::CardTerms(const FLDDemoContentParameters& Parameters, const TArray<FLDCampCard>& Cards,
    uint8 Stage)
{
    TArray<FLDInstalledCardTerm> Terms;
    for (int32 Index = 0; Index < Cards.Num(); ++Index)
    {
        FLDInstalledCardTerm& Term = Terms.AddDefaulted_GetRef();
        Term.CardId = Cards[Index].CardId;
        Term.Serial = uint16(Index + 1);
        Term.TargetKind = ELDCardTargetKind::Body;
        Term.Element = Cards[Index].Element;
        Term.Level = CardLevel(Parameters, Stage);
    }
    return Terms;
}
