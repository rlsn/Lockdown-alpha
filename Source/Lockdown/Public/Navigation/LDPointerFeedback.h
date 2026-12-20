#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDPointerFeedback.generated.h"

class ALDPlayerController;

// The owning player's pointer feedback (control feel): the ground marker of an own move order (green, or a red cross
// where the local route check already fails) and of an own attack-move (the same marker in red), the attack marker on the own attack order's target, the hover ring
// under the visible unit a right click would attack and the selection ring under the inspected unit. Local presentation only: never replicated, no collision, no
// navigation, and a target is placed only from the owner's authorized observation (ALDWorldViewRelay).
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDPointerFeedback : public AActor
{
    GENERATED_BODY()
public:
    ALDPointerFeedback();
    void Bind(ALDPlayerController& Player);
    // bAttack draws the attack-move's red ring instead of the move's green one; an unreachable point is the same red cross.
    void ShowMove(const FVector& GroundCm, bool bReachable, bool bAttack = false);
    // P1-A 界外磁吸贴边: a click the route clamps to the reachable shore or wall foot (the sea, a roof, a wall): the clicked
    // point flashes for SnapFlashSeconds, a thin dashed tether runs from it to the clamped point and an emerald ring with
    // clasp brackets (red for an attack-move) settles there for MoveSeconds.
    void ShowMoveSnap(const FVector& ClickedCm, const FVector& SnappedCm, bool bAttack = false);
    // How far the planned end must lie from the clicked point (in plan) to show as a clamp rather than a plain marker.
    static constexpr double SnapMinCm = 30.;
    static constexpr float SnapFlashSeconds = .14f;
    void ShowAttack(const FGuid& Handle, uint32 ObservationEpoch);
    // An invalid handle clears the ring.
    void SetHover(const FGuid& Handle, uint32 ObservationEpoch);
    // The inspected unit: a still, dense, pale dotted ring inside the turning red hover ring. An invalid handle clears it.
    void SetSelected(const FGuid& Handle, uint32 ObservationEpoch);
    // Shift queue: a small ring at each waiting ground step (red for an attack-move), joined by a dashed line from the
    // own body through the current order's ground goal (when it has one) and the waypoints in turn. Empty hides them.
    void SetQueue(const TArray<FVector>& Waypoints, const TArray<bool>& Attack, const FVector* CurrentGoal);
    // Seconds the click markers show.
    static constexpr float MoveSeconds = .45f;
    static constexpr float CrossSeconds = .6f;
    static constexpr float AttackSeconds = .5f;
    struct FStroke
    {
        FVector Start, End;
        FLinearColor Color;
        float Thickness;
    };
    struct FRing
    {
        FVector Centre;
        double Radius;
        FLinearColor Color;
        float Thickness;
        bool bUnderBodies = false;
        bool bBrackets = false;
        // The unit a hover or attack clasp stands under (invalid for a ground marker).
        FGuid Unit;
    };
    void ReadMarks(TArray<FStroke>& Strokes, TArray<FRing>& Rings) const;
    bool ShowsMove() const;
    bool ShowsAttack() const;
    bool ShowsHover() const;
    bool ShowsSelected() const;
    int32 ShownWaypoints() const { return QueueWaypoints.Num(); }
private:
    bool TargetFeet(const FGuid& Handle, uint32 Epoch, FVector& Out) const;
    void ReadQueueMarks(TArray<FStroke>& Strokes, TArray<FRing>& Rings) const;
    double Now() const;
    TArray<FVector> QueueWaypoints;
    TArray<bool> QueueAttackFlags;
    FVector QueueGoal = FVector::ZeroVector;
    bool bQueueGoal = false;
    TWeakObjectPtr<ALDPlayerController> Viewer;
    FVector MoveAt = FVector::ZeroVector;
    FGuid AttackHandle, HoverHandle, SelectedHandle;
    uint32 AttackEpoch = 0, HoverEpoch = 0, SelectedEpoch = 0;
    double MoveFrom = -1, AttackFrom = -1;
    bool bMoveReachable = true;
    bool bMoveAttack = false;
    bool bMoveSnap = false;
    FVector SnapClicked = FVector::ZeroVector;
};
