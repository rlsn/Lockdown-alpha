#pragma once

#include "CoreMinimal.h"
#include "CollisionShape.h"
#include "World/LDWorldQueryTypes.h"

class FLDDemoContentSnapshot;
class ULDMapRegistry;
struct FLDDemoRational;
struct FLDMapBinding;
namespace LDFieldPacing { struct FPoint; }

namespace LDFieldEcology
{
    double Centimeters(const FLDDemoRational& Value);

    // Finds a max-min spread with randomized starts and tie order. Previous feet are indexed by roster order.
    LOCKDOWN_API bool ChooseFieldSpawns(TConstArrayView<FVector> Candidates, TConstArrayView<TOptional<FVector>> Previous,
        double SeparationCm, FRandomStream& Random, TArray<int32>& Chosen);
    // Lattice points SpacingCm apart over the bounds, row by row from Min plus half a spacing; empty for a bad spacing.
    LOCKDOWN_API void GridPoints(const FBox2D& Bounds, double SpacingCm, TArray<FVector2D>& Out);
    LOCKDOWN_API bool NeedsRecovery(int64 HP, int64 MaxHP, int64 Momentum, int64 MaxMomentum);
    LOCKDOWN_API bool ResolveLockerPoints(const ULDMapRegistry& Registry, const FLDDemoContentSnapshot& Content,
        TArray<LDFieldPacing::FPoint>& Out, FString& Error);
    // 3B: a locker_* bind whose ground has no complete route (a saved anchor projected onto a rooftop) moves to the nearest
    // reachable flat street foot: these plan points round Anchor, ring by ring LockerRelocateStepCm apart out to
    // LockerRelocateMaxCm, LockerRelocateDirections per ring (the first due east, then counter-clockwise), nearest first.
    constexpr double LockerRelocateStepCm = 150.;
    constexpr double LockerRelocateMaxCm = 2400.;
    constexpr int32 LockerRelocateDirections = 16;
    constexpr double LockerRelocateFlatCm = 60.;
    constexpr double LockerRelocateSpacingCm = 500.;
    // Candidates whose ground stands more than this over the capture hub's are rooftops, never tried.
    constexpr double LockerRelocateRiseCm = 400.;
    LOCKDOWN_API void LockerRelocationCandidates(const FVector2D& Anchor, TArray<FVector2D>& Out);

    // Uses the authored field's bounds and capture binding, native floor support and complete navigation.
    class LOCKDOWN_API FGroundSampler
    {
    public:
        enum class ERoute { FromCapture, ToCapture };

        bool Initialize(const ULDMapRegistry& InRegistry, const FLDDemoContentSnapshot& Content, FString& Error);
        bool Resolve(FVector2D Point, FLDLegalGround& Out, double FlatClearanceCm = 0.,
            ERoute Route = ERoute::FromCapture) const;
        bool ResolveAnchor(const FLDMapBinding& Anchor, FLDLegalGround& Out, FString& Error) const;
        FVector2D Draw(FRandomStream& Random, double EdgeClearanceCm = 0.) const;
        const FBox2D& GetBounds() const { return Bounds; }
        const FLDLegalGround& Capture() const { return Hub; }

    private:
        bool CheckRoute(const FLDLegalGround& Ground, ERoute Route, FString& Error) const;

        const ULDMapRegistry* Registry = nullptr;
        FCollisionShape Capsule;
        FBox2D Bounds{ForceInit};
        FLDLegalGround Hub;
    };
}
