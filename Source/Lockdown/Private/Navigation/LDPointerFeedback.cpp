#include "Navigation/LDPointerFeedback.h"
#include "Character/LDCharacter.h"
#include "Character/LDCameraSettings.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Framework/LDPlayerController.h"
#include "Vision/LDWorldViewRelay.h"

namespace
{
    const FLinearColor MoveColor(.34f, .95f, .66f);
    const FLinearColor AttackColor(1.f, .35f, .27f);
    const FLinearColor SelectedColor(.82f, .9f, 1.f);
    // P1-A: the clamp's emerald, deeper than the plain move green.
    const FLinearColor SnapColor(.08f, .86f, .52f);

    void Dash(TArray<ALDPointerFeedback::FStroke>& Out, const FVector& Centre, double Yaw,
        double Length, const FLinearColor& Color, float Thickness)
    {
        const FVector Offset = FRotator(0, Yaw, 0).Vector() * (Length * .5);
        const FVector At = Centre + FVector(0, 0, 3);
        Out.Add({At - Offset, At + Offset, Color, Thickness});
    }
}

ALDPointerFeedback::ALDPointerFeedback()
{
    bReplicates = false;
    SetActorEnableCollision(false);
}

void ALDPointerFeedback::Bind(ALDPlayerController& Player)
{
    Viewer = &Player;
}

double ALDPointerFeedback::Now() const
{
    return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.;
}

void ALDPointerFeedback::ShowMove(const FVector& GroundCm, bool bReachable, bool bAttack)
{
    MoveAt = GroundCm;
    MoveFrom = Now();
    bMoveReachable = bReachable;
    bMoveAttack = bAttack;
    bMoveSnap = false;
}

void ALDPointerFeedback::ShowMoveSnap(const FVector& ClickedCm, const FVector& SnappedCm, bool bAttack)
{
    ShowMove(SnappedCm, true, bAttack);
    bMoveSnap = true;
    SnapClicked = ClickedCm;
}

void ALDPointerFeedback::ShowAttack(const FGuid& Handle, uint32 ObservationEpoch)
{
    AttackHandle = Handle;
    AttackEpoch = ObservationEpoch;
    AttackFrom = Now();
}

void ALDPointerFeedback::SetHover(const FGuid& Handle, uint32 ObservationEpoch)
{
    HoverHandle = Handle;
    HoverEpoch = Handle.IsValid() ? ObservationEpoch : 0;
}

void ALDPointerFeedback::SetSelected(const FGuid& Handle, uint32 ObservationEpoch)
{
    SelectedHandle = Handle;
    SelectedEpoch = Handle.IsValid() ? ObservationEpoch : 0;
}

void ALDPointerFeedback::SetQueue(const TArray<FVector>& Waypoints, const TArray<bool>& Attack, const FVector* CurrentGoal)
{
    QueueWaypoints = Waypoints;
    QueueAttackFlags = Attack;
    QueueAttackFlags.SetNumZeroed(QueueWaypoints.Num());
    bQueueGoal = CurrentGoal != nullptr;
    QueueGoal = CurrentGoal ? *CurrentGoal : FVector::ZeroVector;
}

bool ALDPointerFeedback::TargetFeet(const FGuid& Handle, uint32 Epoch, FVector& Out) const
{
    const ALDPlayerController* PC = Viewer.Get();
    const ALDWorldViewRelay* Relay = PC ? PC->LocalView() : nullptr;
    FVector Presented;
    if (!Handle.IsValid() || !Epoch || !Relay || !Relay->ReadPresentedLocation(Handle, Epoch, Presented)) { return false; }
    Out = Presented - FVector(0, 0, GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight());
    return true;
}

bool ALDPointerFeedback::ShowsMove() const
{
    return MoveFrom >= 0. && bMoveReachable && Now() - MoveFrom < MoveSeconds;
}

bool ALDPointerFeedback::ShowsAttack() const
{
    FVector Feet;
    return AttackFrom >= 0. && Now() - AttackFrom < AttackSeconds && TargetFeet(AttackHandle, AttackEpoch, Feet);
}

bool ALDPointerFeedback::ShowsHover() const
{
    FVector Feet;
    return TargetFeet(HoverHandle, HoverEpoch, Feet);
}

bool ALDPointerFeedback::ShowsSelected() const
{
    FVector Feet;
    return TargetFeet(SelectedHandle, SelectedEpoch, Feet);
}

void ALDPointerFeedback::ReadQueueMarks(TArray<FStroke>& Strokes, TArray<FRing>& Rings) const
{
    if (QueueWaypoints.IsEmpty()) { return; }
    constexpr double StepCm = 45.;
    TArray<FVector> Path;
    const ALDCharacter* Character = Viewer.IsValid() ? Cast<ALDCharacter>(Viewer->GetPawn()) : nullptr;
    if (Character)
    {
        Path.Add(Character->PresentedLocation() - FVector(0, 0, Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
    }
    if (bQueueGoal) { Path.Add(QueueGoal); }
    const int32 Lead = Path.Num();
    Path.Append(QueueWaypoints);
    for (int32 Index = 1; Index < Path.Num(); ++Index)
    {
        const FVector& From = Path[Index - 1];
        const FVector Span = Path[Index] - From;
        const double Length = Span.Size2D();
        if (Length < StepCm) { continue; }
        const double Yaw = Span.Rotation().Yaw;
        const int32 Waypoint = Index - Lead;
        const FLinearColor& Color = Waypoint >= 0 && QueueAttackFlags[Waypoint] ? AttackColor : MoveColor;
        for (double Along = StepCm; Along <= Length - StepCm * .5; Along += StepCm)
        {
            Dash(Strokes, From + Span * (Along / Length), Yaw, 14., Color.CopyWithNewOpacity(.55f), 1.25f);
        }
    }
    for (int32 Index = 0; Index < QueueWaypoints.Num(); ++Index)
    {
        const FLinearColor& Color = QueueAttackFlags[Index] ? AttackColor : MoveColor;
        Rings.Add({QueueWaypoints[Index] + FVector(0, 0, 3), 20., Color.CopyWithNewOpacity(.74f), 1.5f});
    }
}

void ALDPointerFeedback::ReadMarks(TArray<FStroke>& Strokes, TArray<FRing>& Rings) const
{
    ReadQueueMarks(Strokes, Rings);
    const double Time = Now();
    const float MoveAge = float(Time - MoveFrom);
    if (ShowsMove())
    {
        const float Progress = MoveAge / MoveSeconds;
        const float Fade = 1.f - FMath::Square(Progress);
        if (bMoveSnap)
        {
            // P1-A clamp: the clicked point's brief flash, the thin dashed tether from it to the clamped point and the clasp
            // ring settling in on the shore (shrinking where the plain marker grows).
            const FLinearColor Color = bMoveAttack ? AttackColor : SnapColor;
            if (MoveAge < SnapFlashSeconds)
            {
                const float Flash = 1.f - MoveAge / SnapFlashSeconds;
                Rings.Add({SnapClicked + FVector(0, 0, 3), 14., FLinearColor::White.CopyWithNewOpacity(.85f * Flash), 1.6f});
                Rings.Add({SnapClicked + FVector(0, 0, 3), 4., Color.CopyWithNewOpacity(.9f * Flash), 1.2f});
            }
            const FVector Span = MoveAt - SnapClicked;
            const double Length = Span.Size2D();
            constexpr double TetherStepCm = 28.;
            if (Length > TetherStepCm)
            {
                const double Yaw = Span.Rotation().Yaw;
                for (double Along = TetherStepCm * .5; Along <= Length - TetherStepCm * .5; Along += TetherStepCm)
                {
                    Dash(Strokes, SnapClicked + Span * (Along / Length), Yaw, 10., Color.CopyWithNewOpacity(.5f * Fade), 1.05f);
                }
            }
            const float Radius = FMath::Lerp(46.f, 30.f, 1.f - FMath::Square(1.f - Progress));
            Rings.Add({MoveAt + FVector(0, 0, 3), Radius, Color.CopyWithNewOpacity(.92f * Fade), 2.f, false, true});
            Rings.Add({MoveAt + FVector(0, 0, 3), 6., Color.CopyWithNewOpacity(.7f * Fade), 1.4f});
        }
        else
        {
            const float Radius = FMath::Lerp(23.f, 46.f, 1.f - FMath::Square(1.f - Progress));
            const FLinearColor Color = bMoveAttack ? AttackColor : MoveColor;
            Rings.Add({MoveAt + FVector(0, 0, 3), Radius, Color.CopyWithNewOpacity(.88f * Fade), 1.8f});
            Rings.Add({MoveAt + FVector(0, 0, 3), 6., Color.CopyWithNewOpacity(.65f * Fade), 1.4f});
        }
    }
    else if (MoveFrom >= 0. && !bMoveReachable && MoveAge < CrossSeconds)
    {
        const float Fade = 1.f - FMath::Square(MoveAge / CrossSeconds);
        const FLinearColor Color = AttackColor.CopyWithNewOpacity(Fade);
        Dash(Strokes, MoveAt, LDCamera::Yaw + 45., 36., Color, 2.1f);
        Dash(Strokes, MoveAt, LDCamera::Yaw + 135., 36., Color, 2.1f);
    }
    FVector Feet;
    const float AttackAge = float(Time - AttackFrom);
    const bool bAttacking = AttackFrom >= 0. && AttackAge < AttackSeconds && TargetFeet(AttackHandle, AttackEpoch, Feet);
    if (bAttacking)
    {
        const float Progress = AttackAge / AttackSeconds;
        const float Fade = 1.f - FMath::Square(Progress);
        const float Radius = FMath::Lerp(92.f, 62.f, 1.f - FMath::Square(1.f - Progress));
        Rings.Add({Feet + FVector(0, 0, 3), Radius, AttackColor.CopyWithNewOpacity(Fade), 2.f, true, true, AttackHandle});
    }
    if ((!bAttacking || AttackHandle != HoverHandle || AttackEpoch != HoverEpoch) && TargetFeet(HoverHandle, HoverEpoch, Feet))
    {
        Rings.Add({Feet + FVector(0, 0, 3), 74., AttackColor.CopyWithNewOpacity(.78f), 1.7f, true, true, HoverHandle});
    }
    if (TargetFeet(SelectedHandle, SelectedEpoch, Feet))
    {
        Rings.Add({Feet + FVector(0, 0, 3), 58., SelectedColor.CopyWithNewOpacity(.77f), 1.45f, true});
    }
}
