#include "World/LDArenaFenceMarker.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Region/LDMapRegistry.h"
#include "World/LDCaptureMarker.h"
#include "World/LDFieldPacing.h"
#include "World/LDObjectiveProps.h"

ALDArenaFenceMarker::ALDArenaFenceMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    SetCanBeDamaged(false);
    Posts = LDGroundRing::Create(*this, TEXT("Posts"));
    RootComponent = Posts;
    Rails = LDGroundRing::Create(*this, TEXT("Rails"));
    Rails->SetupAttachment(Posts);
}

bool ALDArenaFenceMarker::Show(const FLDObjectiveView& View, FString& Error)
{
    if (ShownRadius == View.RadiusCm && bRaised == View.IsOpenArena() && GetActorLocation().Equals(View.CentreCm, .01)) { return true; }
    if (ShownRadius == 0.)
    {
        UMaterialInstanceDynamic *PostPaint = nullptr, *RailPaint = nullptr;
        if (!Posts->GetStaticMesh() || !Rails->GetStaticMesh()
            || !LDGroundRing::Paint(*this, *Posts, PostPaint, Error) || !LDGroundRing::Paint(*this, *Rails, RailPaint, Error))
        {
            if (Error.IsEmpty()) { Error = TEXT("Missing arena fence mesh."); }
            return false;
        }
        PostPaint->SetVectorParameterValue(TEXT("Tint"), FLinearColor(.24f, .12f, .055f));
        RailPaint->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, .61f, .045f));
        // Phase 5A: the banner segments in their own art materials replace the posts; the caps keep the bright rail paint.
        UStaticMesh* Segment = LDObjectiveProps::FindMesh(*this, LDObjectiveProps::ArenaFence, TEXT("the arena fence (posts and rails)"));
        const FBox Bounds = Segment ? Segment->GetBoundingBox() : FBox(ForceInit);
        const FVector Size = Bounds.IsValid ? Bounds.GetSize() : FVector::ZeroVector;
        if (Segment && FMath::Max(Size.X, Size.Y) > 1. && Size.Z > 1.)
        {
            Banner = Segment;
            BannerBounds = Bounds;
            bBannerAlongY = Size.Y > Size.X;
            BannerLengthCm = FMath::Max(Size.X, Size.Y);
            BannerHeightCm = Size.Z;
            Posts->SetStaticMesh(Banner);
            Posts->EmptyOverrideMaterials();
        }
    }
    const bool bWasStub = ShownRadius > 0. && !bRaised;
    const bool bSameRing = ShownRadius == View.RadiusCm && GetActorLocation().Equals(View.CentreCm, .01);
    SetActorLocation(View.CentreCm);
    ShownRadius = View.RadiusCm;
    bRaised = View.IsOpenArena();
    const ULDMapRegistry* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    const auto Lift = [&View, Registry](const FVector& Local)
    {
        FVector Surface;
        return Registry && Registry->ResolveWalkableGround(FVector2D(View.CentreCm + Local), Surface) ? Surface.Z - View.CentreCm.Z : 0.;
    };
    if (Banner)
    {
        // The ring of segments closes the approved circle: each spans the chord between two neighbouring joints on it.
        const int32 Count = LDObjectiveProps::FenceSegmentCount(ShownRadius, BannerLengthCm);
        SegmentLift.SetNum(Count);
        JointLift.SetNum(Count);
        const double Step = Count > 0 ? UE_DOUBLE_TWO_PI / Count : 0.;
        for (int32 I = 0; I < Count; ++I)
        {
            const double Middle = Step * (I + .5), Joint = Step * I;
            SegmentLift[I] = Lift(FVector(FMath::Cos(Middle), FMath::Sin(Middle), 0.) * ShownRadius * FMath::Cos(Step * .5));
            JointLift[I] = Lift(FVector(FMath::Cos(Joint), FMath::Sin(Joint), 0.) * ShownRadius);
        }
        // At announcement low stubs mark the perimeter; at opening the banners rise to full height over RiseSeconds.
        const bool bRise = bRaised && bWasStub && bSameRing;
        RiseFrom = bRise ? GetWorld()->GetTimeSeconds() : -1.;
        LayBanners(bRaised && !bRise ? BannerHeightCm : LDObjectiveProps::FenceStubCm, false);
        SetActorTickEnabled(bRise);
        return true;
    }
    Posts->ClearInstances();
    Rails->ClearInstances();
    constexpr int32 Count = 32;
    FVector Feet[Count];
    for (int32 I = 0; I < Count; ++I)
    {
        const double Angle = UE_DOUBLE_TWO_PI * I / Count;
        Feet[I] = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * ShownRadius;
        Feet[I].Z = Lift(Feet[I]);
    }
    // At announcement only the short, bright bollard caps mark the perimeter. At opening two rails rise between
    // the same posts, leaving the combatants' silhouettes unobscured. The HUD's painted circle remains at their feet.
    const double Height = bRaised ? 115. : 26.;
    for (int32 I = 0; I < Count; ++I)
    {
        const FVector& Foot = Feet[I];
        Posts->AddInstance(FTransform(FQuat::Identity, Foot + FVector(0,0,Height * .5), FVector(.15,.15,Height / 100.)));
        Rails->AddInstance(FTransform(FQuat::Identity, Foot + FVector(0,0,Height), FVector(.23,.23,.09)));
        if (!bRaised) { continue; }
        const FVector& Next = Feet[(I + 1) % Count];
        const FVector Along = Next - Foot;
        for (const double Z : {45., 98.})
        {
            Rails->AddInstance(FTransform(Along.Rotation(), (Foot + Next) * .5 + FVector(0,0,Z), FVector(Along.Size() / 100.,.095,.075)));
        }
    }
    return true;
}

void ALDArenaFenceMarker::LayBanners(double HeightCm, bool bUpdate)
{
    TArray<FTransform> Segments;
    if (!Banner || !LDObjectiveProps::FenceSegments(ShownRadius, BannerLengthCm, bBannerAlongY, HeightCm / BannerHeightCm, Segments)
        || Segments.Num() != SegmentLift.Num() || Segments.Num() != JointLift.Num())
    {
        Posts->ClearInstances();
        Rails->ClearInstances();
        return;
    }
    const double Step = UE_DOUBLE_TWO_PI / Segments.Num();
    TArray<FTransform> Placed, Caps;
    Placed.Reserve(Segments.Num());
    Caps.Reserve(Segments.Num());
    for (int32 I = 0; I < Segments.Num(); ++I)
    {
        FTransform Segment = Segments[I];
        Segment.AddToTranslation(FVector(0., 0., SegmentLift[I]));
        Placed.Add(LDObjectiveProps::OnFootprint(BannerBounds, Segment));
        const FVector Joint(FMath::Cos(Step * I) * ShownRadius, FMath::Sin(Step * I) * ShownRadius, JointLift[I] + HeightCm);
        Caps.Add(FTransform(FQuat::Identity, Joint, FVector(.23, .23, .09)));
    }
    if (bUpdate && Posts->GetInstanceCount() == Placed.Num() && Rails->GetInstanceCount() == Caps.Num())
    {
        Posts->BatchUpdateInstancesTransforms(0, Placed, false, true);
        Rails->BatchUpdateInstancesTransforms(0, Caps, false, true);
        return;
    }
    Posts->ClearInstances();
    Rails->ClearInstances();
    for (const FTransform& Each : Placed) { Posts->AddInstance(Each); }
    for (const FTransform& Each : Caps) { Rails->AddInstance(Each); }
}

void ALDArenaFenceMarker::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Banner || RiseFrom < 0. || !GetWorld())
    {
        SetActorTickEnabled(false);
        return;
    }
    const double Alpha = FMath::Clamp((GetWorld()->GetTimeSeconds() - RiseFrom) / RiseSeconds, 0., 1.);
    LayBanners(FMath::Lerp(LDObjectiveProps::FenceStubCm, BannerHeightCm, FMath::InterpEaseOut(0., 1., float(Alpha), 2.f)), true);
    if (Alpha >= 1.)
    {
        RiseFrom = -1.;
        SetActorTickEnabled(false);
    }
}

int32 ALDArenaFenceMarker::GetBannerSegmentCount() const
{
    return Banner && Posts ? Posts->GetInstanceCount() : 0;
}
