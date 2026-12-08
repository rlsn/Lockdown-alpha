#include "Navigation/LDBodyUnstuck.h"

namespace LDBodyUnstuck
{
    ERoute ClassifyProbe(bool bPlanned, ELDWorldQueryFailure Failure)
    {
        if (bPlanned) { return ERoute::Connected; }
        switch (Failure)
        {
        case ELDWorldQueryFailure::NotGrounded:
        case ELDWorldQueryFailure::WrongSurface:
        case ELDWorldQueryFailure::Blocked:
        case ELDWorldQueryFailure::Unreachable:
        case ELDWorldQueryFailure::IncompletePath:
            return ERoute::None;
        default:
            return ERoute::Unknown;
        }
    }

    const TCHAR* FailureName(ELDWorldQueryFailure Failure)
    {
        switch (Failure)
        {
        case ELDWorldQueryFailure::None: return TEXT("None");
        case ELDWorldQueryFailure::MissingWorld: return TEXT("MissingWorld");
        case ELDWorldQueryFailure::StaleWorld: return TEXT("StaleWorld");
        case ELDWorldQueryFailure::InvalidPosition: return TEXT("InvalidPosition");
        case ELDWorldQueryFailure::InvalidCapsule: return TEXT("InvalidCapsule");
        case ELDWorldQueryFailure::InvalidSurface: return TEXT("InvalidSurface");
        case ELDWorldQueryFailure::WrongSurface: return TEXT("WrongSurface");
        case ELDWorldQueryFailure::NotGrounded: return TEXT("NotGrounded");
        case ELDWorldQueryFailure::Blocked: return TEXT("Blocked");
        case ELDWorldQueryFailure::MissingNavigation: return TEXT("MissingNavigation");
        case ELDWorldQueryFailure::IncompletePath: return TEXT("IncompletePath");
        case ELDWorldQueryFailure::Unreachable: return TEXT("Unreachable");
        case ELDWorldQueryFailure::SearchLimit: return TEXT("SearchLimit");
        }
        return TEXT("Unknown");
    }

    bool ProbeDue(const FTracker& Tracker, const FLDCombatBodyRef& Body, int64 NowMs)
    {
        return Tracker.Body != Body || NowMs >= Tracker.NextProbeAtMs;
    }

    bool Observe(FTracker& Tracker, const FLDCombatBodyRef& Body, ERoute Route, int64 NowMs)
    {
        if (Tracker.Body != Body)
        {
            Tracker = {};
            Tracker.Body = Body;
        }
        Tracker.NextProbeAtMs = NowMs + ProbeIntervalMs;
        if (Route != ERoute::None)
        {
            Tracker.NoRouteSinceMs = -1;
            return false;
        }
        if (Tracker.NoRouteSinceMs < 0) { Tracker.NoRouteSinceMs = NowMs; }
        return NowMs - Tracker.NoRouteSinceMs >= NoRouteRelocateMs;
    }

    void Reset(FTracker& Tracker)
    {
        Tracker.NoRouteSinceMs = -1;
    }

    bool ChooseDestination(const FVector& FromFoot, TConstArrayView<FVector> OtherBodies,
        TConstArrayView<FVector> Fallbacks, FMainGround MainGround, FLDLegalGround& Out)
    {
        const auto Nearest = [&](const FVector& Foot)
        {
            double Best = TNumericLimits<double>::Max();
            for (const FVector& Other : OtherBodies) { Best = FMath::Min(Best, FVector::Dist2D(Foot, Other)); }
            return Best;
        };
        bool bCrowded = false;
        FLDLegalGround Crowded;
        // True when a clear destination was found.
        const auto Consider = [&](const FVector& Hint)
        {
            FLDLegalGround Ground;
            if (!MainGround(Hint, Ground)) { return false; }
            const double Gap = Nearest(Ground.FootCm);
            if (Gap < BodyClearanceCm) { return false; }
            if (Gap >= CrowdRadiusCm) { Out = Ground; return true; }
            if (!bCrowded) { bCrowded = true; Crowded = Ground; }
            return false;
        };
        const int32 Rings = FMath::FloorToInt32(MaxRingRadiusCm / RingStepCm);
        for (int32 Ring = 1; Ring <= Rings; ++Ring)
        {
            const double Radius = Ring * RingStepCm;
            // Alternate rings are turned by half a step so consecutive rings do not sample the same bearings.
            const double Turn = (Ring % 2) * PI / RingDirections;
            for (int32 Direction = 0; Direction < RingDirections; ++Direction)
            {
                const double Angle = Turn + 2. * PI * Direction / RingDirections;
                if (Consider(FromFoot + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.))) { return true; }
            }
            // A crowded spot is kept while a clear one is searched one crowd radius further out.
            if (bCrowded && FVector::Dist2D(Crowded.FootCm, FromFoot) + CrowdRadiusCm <= Radius) { break; }
        }
        if (!bCrowded)
        {
            TArray<FVector> Ordered(Fallbacks.GetData(), Fallbacks.Num());
            Ordered.Sort([&](const FVector& A, const FVector& B)
                { return FVector::DistSquared(A, FromFoot) < FVector::DistSquared(B, FromFoot); });
            for (const FVector& Anchor : Ordered)
            {
                if (Consider(Anchor)) { return true; }
            }
        }
        if (!bCrowded) { return false; }
        Out = Crowded;
        return true;
    }
}
