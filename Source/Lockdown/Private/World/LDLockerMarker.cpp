#include "World/LDLockerMarker.h"
#include "Art/LDArtCatalog.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDMatchTimeline.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/LDBroadcastStyle.h"
#include "World/LDCaptureMarker.h"
#include "World/LDObjectiveProps.h"

namespace
{
    // An opened locker reads dark and knocked ajar: its paints at this share of their authored colour, turned and dropped a little.
    constexpr float LDLockerOpenedShade = .5f;
    constexpr double LDLockerOpenedYawDeg = 7.;
    constexpr double LDLockerOpenedSinkCm = 1.5;
}

ALDLockerMarker::ALDLockerMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    SetCanBeDamaged(false);
    Origin = CreateDefaultSubobject<USceneComponent>(TEXT("Origin"));
    RootComponent = Origin;
    FieldReach = LDGroundRing::Create(*this, TEXT("FieldReach"));
    FieldReach->SetupAttachment(Origin);
    ColdReach = LDGroundRing::Create(*this, TEXT("ColdReach"));
    ColdReach->SetupAttachment(Origin);
}

void ALDLockerMarker::LayReach()
{
    TArray<TPair<FName, bool>> Want;
    for (const FSlot& Slot : Slots) { if (!Slot.bOpened) { Want.Emplace(Slot.Last.AnchorId, Slot.Last.bCold); } }
    if (Want == Laid) { return; }
    Laid = Want;
    TArray<FTransform> Chords;
    const bool bDrawable = ReachCm > 0. && LDGroundRing::ChordTransforms(ReachCm, Chords);
    for (const bool bCold : {false, true})
    {
        UInstancedStaticMeshComponent* Ring = bCold ? ColdReach : FieldReach;
        if (!Ring || !Ring->GetStaticMesh()) { continue; }
        Ring->ClearInstances();
        TObjectPtr<UMaterialInstanceDynamic>& Paint = bCold ? ColdReachPaint : FieldReachPaint;
        if (bDrawable && !Paint)
        {
            FString Error;
            UMaterialInstanceDynamic* NewPaint = nullptr;
            if (LDGroundRing::Paint(*this, *Ring, NewPaint, Error))
            {
                Paint = NewPaint;
                Paint->SetVectorParameterValue(TEXT("Tint"), bCold ? ColdGlow() : FieldGlow());
            }
        }
        for (int32 Index = 0; bDrawable && Paint && Index < Slots.Num(); ++Index)
        {
            const FSlot& Slot = Slots[Index];
            if (Slot.bOpened || Slot.Last.bCold != bCold) { continue; }
            for (const FTransform& Chord : Chords)
            {
                FTransform Placed = Chord;
                Placed.AddToTranslation(Slot.Last.PositionCm);
                Ring->AddInstance(Placed);
            }
        }
        Ring->SetVisibility(Ring->GetInstanceCount() > 0);
    }
}

int32 ALDLockerMarker::GetReachChordCount() const
{
    return (FieldReach ? FieldReach->GetInstanceCount() : 0) + (ColdReach ? ColdReach->GetInstanceCount() : 0);
}

FLinearColor ALDLockerMarker::FieldGlow()
{
    // The locker plate's orange (LDBroadcast::Orange, the 柜 mark).
    return LDBroadcast::Orange;
}

FLinearColor ALDLockerMarker::ColdGlow()
{
    // Ice blue, apart from every field locker: the cold zone's armoured locker.
    return FLinearColor(.38f, .78f, 1.f);
}

int32 ALDLockerMarker::Find(const FLDLockerView& Row) const
{
    return Slots.IndexOfByPredicate([&Row](const FSlot& Slot) { return Slot.Last.AnchorId == Row.AnchorId && Slot.Last.bCold == Row.bCold; });
}

bool ALDLockerMarker::Add(const FLDLockerView& Row, const FVector& FaceTowardCm)
{
    if (!Origin || Row.PositionCm.ContainsNaN()) { return false; }
    bool bStandIn = false;
    UStaticMesh* Mesh = nullptr;
    if (Row.bCold)
    {
        Mesh = LDObjectiveProps::FindMesh(*this, LDObjectiveProps::ColdLocker, TEXT("the cold locker (field locker body in ice light)"));
        bStandIn = Mesh == nullptr;
    }
    if (!Mesh) { Mesh = LDObjectiveProps::FindMesh(*this, LDObjectiveProps::LockerSmart, TEXT("the delivery locker (world plate only)")); }
    if (!Mesh) { return false; }
    UStaticMeshComponent* Body = LDObjectiveProps::NewFixture(*this, *Origin);
    if (!Body || !LDObjectiveProps::Dress(*Body, Mesh))
    {
        if (Body) { Body->DestroyComponent(); }
        return false;
    }
    FSlot& Slot = Slots.AddDefaulted_GetRef();
    Slot.Last = Row;
    Slot.Bounds = Mesh->GetBoundingBox();
    Slot.bColdStandIn = bStandIn;
    // Its front (+X) towards the flagpole on the ground plane; no authored facing is public.
    const FVector2D Face(FaceTowardCm.X - Row.PositionCm.X, FaceTowardCm.Y - Row.PositionCm.Y);
    const double Yaw = Face.IsNearlyZero() ? 0. : FMath::RadiansToDegrees(FMath::Atan2(Face.Y, Face.X));
    Slot.Rest = FTransform(FRotator(0., Yaw, 0.), Row.PositionCm);
    Body->SetRelativeTransform(LDObjectiveProps::OnFootprint(Slot.Bounds, Slot.Rest));
    Body->SetVisibility(true);
    Bodies.Add(Body);
    return true;
}

void ALDLockerMarker::ShowOpened(int32 Index, bool bOpened)
{
    if (!Bodies.IsValidIndex(Index) || !Slots.IsValidIndex(Index) || !Bodies[Index]) { return; }
    FSlot& Slot = Slots[Index];
    UStaticMeshComponent* Body = Bodies[Index];
    Slot.bOpened = bOpened;
    TArray<UMaterialInstanceDynamic*> BodyPaints;
    LDObjectiveProps::Paints(*Body, BodyPaints);
    for (UMaterialInstanceDynamic* Paint : BodyPaints)
    {
        FLinearColor Authored = FLinearColor::White;
        if (Paint->Parent) { Paint->Parent->GetVectorParameterValue(FHashedMaterialParameterInfo(ULDArtCatalog::TintParameter), Authored); }
        const FLinearColor Shown = bOpened ? FLinearColor(Authored.R * LDLockerOpenedShade, Authored.G * LDLockerOpenedShade, Authored.B * LDLockerOpenedShade, Authored.A)
            : Authored;
        Paint->SetVectorParameterValue(ULDArtCatalog::TintParameter, Shown);
    }
    FTransform Pose = Slot.Rest;
    if (bOpened)
    {
        Pose.SetRotation(Pose.GetRotation() * FRotator(0., LDLockerOpenedYawDeg, 0.).Quaternion());
        Pose.AddToTranslation(FVector(0., 0., -LDLockerOpenedSinkCm));
    }
    Body->SetRelativeTransform(LDObjectiveProps::OnFootprint(Slot.Bounds, Pose));
    Slot.ShownGlow = FLinearColor(-1.f, -1.f, -1.f, -1.f);
}

void ALDLockerMarker::Clear()
{
    for (UStaticMeshComponent* Body : Bodies) { if (IsValid(Body)) { Body->DestroyComponent(); } }
    Bodies.Reset();
    Slots.Reset();
    LayReach();
}

void ALDLockerMarker::Sync(const FLDPublicMatchView& Public, const FVector& FaceTowardCm)
{
    // A new match or field segment never keeps the last one's lockers, opened or not.
    if (Public.Generation != Generation || Public.Timeline.FieldSegment != Segment)
    {
        Clear();
        Generation = Public.Generation;
        Segment = Public.Timeline.FieldSegment;
    }
    const int64 FieldNowT = LDMatchTimeline::FieldNowFromView(Public.Timeline, Public.ServerNowMs);
    for (int32 Index = Slots.Num() - 1; Index >= 0; --Index)
    {
        FSlot& Slot = Slots[Index];
        if (Slot.bOpened || Public.Lockers.ContainsByPredicate([&Slot](const FLDLockerView& Row)
            { return Row.AnchorId == Slot.Last.AnchorId && Row.bCold == Slot.Last.bCold; }))
        { continue; }
        if (LDObjectiveProps::LockerOpened(Slot.Last, FieldNowT))
        {
            ShowOpened(Index, true);
            continue;
        }
        if (IsValid(Bodies[Index])) { Bodies[Index]->DestroyComponent(); }
        Bodies.RemoveAt(Index);
        Slots.RemoveAt(Index);
    }
    for (const FLDLockerView& Row : Public.Lockers)
    {
        const int32 Index = Find(Row);
        if (Index == INDEX_NONE) { Add(Row, FaceTowardCm); continue; }
        Slots[Index].Last = Row;
        // Stocked again at the same point: it stands closed and lit once more.
        if (Slots[Index].bOpened) { ShowOpened(Index, false); }
    }
    LayReach();
    SetActorTickEnabled(!Slots.IsEmpty());
}

void ALDLockerMarker::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const UWorld* World = GetWorld();
    const double Seconds = World ? World->GetTimeSeconds() : 0.;
    for (int32 Index = 0; Index < Slots.Num() && Index < Bodies.Num(); ++Index)
    {
        FSlot& Slot = Slots[Index];
        if (!Bodies[Index]) { continue; }
        const FLinearColor Ink = Slot.Last.bCold ? ColdGlow() : FieldGlow();
        // Unopened: a steady door light (the stand-in cold locker brighter, so it never reads as a field one); opening: a quick throb.
        const float Level = Slot.bOpened ? 0.f
            : Slot.Last.bChanneling ? .6f + 2.2f * LDObjectiveProps::Pulse(Seconds, 2.5)
            : Slot.bColdStandIn ? 1.1f : Slot.Last.bCold ? .7f : .35f;
        const FLinearColor Glow = Ink * Level;
        if (!Glow.Equals(Slot.ShownGlow, 1.e-3f))
        {
            Slot.ShownGlow = Glow;
            LDObjectiveProps::SetGlow(*Bodies[Index], Glow);
        }
    }
}

int32 ALDLockerMarker::GetOpenedCount() const
{
    int32 Count = 0;
    for (const FSlot& Slot : Slots) { Count += Slot.bOpened ? 1 : 0; }
    return Count;
}

bool ALDLockerMarker::IsPresentationOnly() const
{
    if (!LDGroundRing::IsPresentationOnly(FieldReach) || !LDGroundRing::IsPresentationOnly(ColdReach)) { return false; }
    for (const UStaticMeshComponent* Body : Bodies)
    {
        if (!LDGroundRing::IsPresentationOnly(Body) || Body->CastShadow) { return false; }
    }
    return true;
}
