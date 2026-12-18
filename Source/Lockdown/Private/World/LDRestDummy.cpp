#include "World/LDRestDummy.h"

void LDRestDummy::CandidateAims(const FVector& FootCm, const FVector& AwayFromCm, double MinCm, double MaxCm, double StepCm,
    int32 Directions, TArray<FVector>& Out)
{
    Out.Reset();
    if (!(MinCm > 0.) || MaxCm < MinCm || !(StepCm > 0.) || Directions <= 0) { return; }
    FVector Away = (FootCm - AwayFromCm).GetSafeNormal2D();
    if (Away.IsNearlyZero()) { Away = FVector(1., 0., 0.); }
    const double Start = FMath::Atan2(Away.Y, Away.X);
    for (double Radius = MinCm; Radius <= MaxCm + .5; Radius += StepCm)
    {
        for (int32 Index = 0; Index < Directions; ++Index)
        {
            // Away first, then alternating either side of it.
            const int32 Turn = (Index + 1) / 2 * (Index % 2 == 0 ? -1 : 1);
            const double Angle = Start + 2. * UE_DOUBLE_PI * double(Turn) / double(Directions);
            Out.Add(FootCm + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * FMath::Min(Radius, MaxCm));
        }
    }
}

bool LDRestDummy::ClearOfAggro(const FVector& SpotCm, double RingCm, TConstArrayView<FCircle> Circles)
{
    for (const FCircle& Circle : Circles)
    {
        if (FVector::Dist2D(SpotCm, Circle.CentreCm) <= Circle.RadiusCm + RingCm) { return false; }
    }
    return true;
}

bool LDRestDummy::PushedOut(const FVector& HomeCm, const FVector& RestCm, double RingCm, double& OutDistanceCm)
{
    OutDistanceCm = FVector::Dist2D(HomeCm, RestCm);
    return OutDistanceCm > RingCm;
}

FLDRestDummyState::EStep FLDRestDummyState::Step(int64 NowMs, const FVector& FootCm, bool bSkillHit, double RingCm, int64 ResetMs,
    int64 SettleMs)
{
    const FVector Previous = LastFootCm;
    const int64 PreviousAt = SampledAtMs;
    LastFootCm = FootCm;
    SampledAtMs = NowMs;
    switch (View.Phase)
    {
    case ELDRestDummyPhase::Standing:
        if (!bSkillHit) { return EStep::None; }
        View.Phase = ELDRestDummyPhase::Ring;
        View.DistanceCm = 0.f;
        HitAtMs = NowMs;
        bLifted = false;
        return EStep::Lit;
    case ELDRestDummyPhase::Ring:
    {
        // Still flying while its foot moved since the last sample (the push or a later hit); judged once it stops.
        const bool bMoved = PreviousAt > 0 && FVector::DistSquared2D(Previous, FootCm) > 1.;
        bLifted |= bMoved;
        const bool bAwaitingLift = !bLifted && NowMs < HitAtMs + LDRestDummy::LiftGraceMs;
        if ((bMoved || bAwaitingLift || NowMs <= HitAtMs) && NowMs < HitAtMs + SettleMs) { return EStep::None; }
        double Distance = 0.;
        View.Phase = LDRestDummy::PushedOut(View.HomeCm, FootCm, RingCm, Distance) ? ELDRestDummyPhase::PushedOut : ELDRestDummyPhase::Short;
        View.DistanceCm = float(Distance);
        View.ResetAtMs = NowMs + FMath::Max<int64>(0, ResetMs);
        ++View.Serial;
        return EStep::Judged;
    }
    case ELDRestDummyPhase::PushedOut:
    case ELDRestDummyPhase::Short:
        return NowMs >= View.ResetAtMs ? EStep::ResetDue : EStep::None;
    default:
        return EStep::None;
    }
}

void FLDRestDummyState::Reset(const FVector& HomeCm, double RingCm)
{
    View.Phase = ELDRestDummyPhase::Standing;
    View.HomeCm = HomeCm;
    View.RingRadiusCm = float(RingCm);
    View.DistanceCm = 0.f;
    View.ResetAtMs = 0;
    HitAtMs = 0;
    SampledAtMs = 0;
    bLifted = false;
    LastFootCm = HomeCm;
}
