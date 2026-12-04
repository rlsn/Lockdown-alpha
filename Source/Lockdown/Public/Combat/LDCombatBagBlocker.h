#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDCombatBagBlocker.generated.h"

class UBoxComponent;

// The plan of a placed bag or wall: a box HalfLengthCm along Along and HalfWidthCm across it, standing round Centre. Path
// steering walks round it (LDPathSteering::RouteAroundCreations) and a body it was placed on walks out of it.
struct LOCKDOWN_API FLDCreationFootprint
{
    FVector Centre = FVector::ZeroVector;
    FVector2D Along = FVector2D(1, 0);
    double HalfLengthCm = 0, HalfWidthCm = 0;
    // A ground-following wall's segment foot heights end to end (LDCreationGround::LineFeet); empty for a box on one foot.
    TArray<double> FeetZ;
    // Whether a foot lies within MarginCm of the box in plan, on its level: the level of the segment it stands by for a
    // wall on a slope (FeetZ), else of the centre.
    bool Holds(const FVector& Foot, double MarginCm) const;
};

namespace LDCreationGround
{
    // A wall lies in segments of about this length, each standing on the ground under it.
    constexpr double SegmentCm = 50.;
    LOCKDOWN_API int32 SegmentsFor(double HalfLengthCm);
    // The walkable ground at Point's XY nearest Point's height (a step up or down a slope, never a bridge high above or a
    // floor far below); false without the map registry or ground there.
    LOCKDOWN_API bool GroundNear(const UWorld& World, const FVector& Point, FVector& OutGround);
    // The feet of a line's Segments equal parts, from the middle outwards, each on the ground near its neighbour's height, so
    // the line follows a slope and stays on its own level. Without ground a foot keeps its neighbour's height.
    LOCKDOWN_API void LineFeet(const UWorld& World, const FVector& Centre, const FVector2D& Along, double HalfLengthCm, int32 Segments,
        TArray<FVector>& OutFeet);
}

// Spec §5 N4: the server's collision of a placed school bag or wall. It blocks bodies (the Pawn channel) and nothing else:
// no sight, camera, navigation or rendering. It never replicates; remote owning clients collide with the observation proxy
// of the same bag while they see it (ALDObservedProjectileProxy, Bag and BagWall looks).
UCLASS(NotBlueprintable)
class LOCKDOWN_API ALDCombatBagBlocker : public AActor
{
    GENERATED_BODY()
public:
    ALDCombatBagBlocker();
    // A box of HalfLengthCm along Heading, HalfWidthCm across it and Height tall, standing on Foot. bFollowGround (a wall):
    // one box per segment, each standing SinkCm into the walkable ground under it (LDCreationGround::LineFeet).
    void Shape(const FVector& Foot, const FVector2D& Heading, double HalfLengthCm, double HalfWidthCm, double Height,
        bool bFollowGround = false);
    const FLDCreationFootprint& Footprint() const { return Print; }
    static constexpr double HeightCm = 120.;
    // How deep a wall segment stands in the ground, so an uneven step leaves no gap under it.
    static constexpr double SinkCm = 10.;

private:
    UPROPERTY() TObjectPtr<UBoxComponent> Box;
    UPROPERTY() TArray<TObjectPtr<UBoxComponent>> Segments;
    FLDCreationFootprint Print;
};
