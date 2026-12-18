#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDTetherRope.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UStaticMesh;

// 连体婴's rope as drawn between two bodies: a pure function of its two ends and its length, so it can be checked without a
// world. A slack rope hangs in a parabola (its sag from the rope it has to spare) and reads thick and dark; within the last
// stretch before its length it straightens, thins and pales, so a viewer sees at a glance whether the next step pulls.
namespace LDTetherRope
{
    // Three laid strands of cylinders, one segment about every StepCm along the rope, each strand turning TwistDeg per segment.
    inline constexpr int32 Strands = 3;
    inline constexpr double StepCm = 12.;
    inline constexpr int32 MinSegments = 6, MaxSegments = 48;
    inline constexpr double TwistDeg = 60.;
    // The whole rope's thickness slack and at full length; the hang is capped so it never reaches the ground between two bodies.
    inline constexpr double SlackThicknessCm = 6., TautThicknessCm = 4.;
    // Ends hang at the hip, about 75 cm up: 55 cm keeps the lowest point clear of a kerb or a rise between them.
    inline constexpr double MaxSagCm = 55.;
    // The taut look starts at this share of the length and is complete at the length.
    inline constexpr double TautFromShare = .85;
    // Hemp: dark and dull while slack, pale under strain (linear colour).
    inline const FLinearColor SlackInk(.20f, .12f, .055f);
    inline const FLinearColor TautInk(.62f, .46f, .24f);

    // Phase 5A caution tape (LDLocalArt::CautionTapeMesh) in place of the strands: pieces of exactly the mesh's own length
    // laid end to end along the hang and never stretched, so the print keeps one repeat per piece length at any distance.
    // The arc over the piece length, rounded, gives the count (at least one, at most MaxTapePieces); the run is centred on
    // the arc, so it stops short of or runs past each end by at most a quarter piece, inside the bodies at the hips.
    inline constexpr int32 MaxTapePieces = 32;

    struct FShape
    {
        // World-space transforms: cylinders (the engine's 100 cm basic cylinder) strand by strand, or tape pieces (TapeLayout).
        TArray<FTransform> Segments;
        // 0 slack .. 1 at (or past) its length; the hang below the straight line at the middle.
        double Taut = 0;
        double SagCm = 0;
        double ThicknessCm = 0;
        FLinearColor Ink = FLinearColor::Black;
    };
    // The rope's centre line at Along (0 at A, 1 at B).
    LOCKDOWN_API FVector Centre(const FVector& A, const FVector& B, double SagCm, double Along);
    // Empty for ends closer than a centimetre or a non-positive length.
    LOCKDOWN_API void Layout(const FVector& A, const FVector& B, double LengthCm, FShape& Out);
    // The hang's length along its centre line (0 for ends closer than a centimetre or a non-positive length).
    LOCKDOWN_API double ArcCm(const FVector& A, const FVector& B, double LengthCm);
    // Tape pieces of PieceCm over an arc of Arc cm (0 for a non-positive piece or arc).
    LOCKDOWN_API int32 TapePieces(double Arc, double PieceCm);
    // Layout's hang drawn as tape: one unscaled transform per piece for a mesh lying along +X, PieceCm long, whose length
    // is centred at CentreXCm on its X axis; its face looks up (+Z) and its width lies across the rope, level.
    LOCKDOWN_API void TapeLayout(const FVector& A, const FVector& B, double LengthCm, double PieceCm, double CentreXCm, FShape& Out);
}

// The local viewer's ropes: one instanced set per rope, laid out every frame from the presented bodies (ALDWorldViewRelay):
// the local store's caution tape with its own materials, or without it the tinted cylinder strands. Nothing here decides
// who is tied; it draws what the public view says, only between two bodies this viewer sees.
UCLASS(NotPlaceable)
class LOCKDOWN_API ALDTetherRopeView : public AActor
{
    GENERATED_BODY()
public:
    ALDTetherRopeView();
    struct FEnds { FVector A = FVector::ZeroVector, B = FVector::ZeroVector; double LengthCm = 0; };
    // Draws exactly these ropes; the rest of the pool hides.
    void Show(TConstArrayView<FEnds> Ropes);
    int32 ShownRopes() const { return Shown; }
private:
    UPROPERTY() TObjectPtr<UStaticMesh> Cylinder;
    // Resolved on the first Show; null keeps the cylinder strands. Its piece length and the centre of that length on X.
    UPROPERTY() TObjectPtr<UStaticMesh> Tape;
    bool bTapeResolved = false;
    double TapePieceCm = 0, TapeCentreXCm = 0;
    UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Ropes;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Inks;
    int32 Shown = 0;
};
