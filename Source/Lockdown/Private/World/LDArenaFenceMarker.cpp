#include "World/LDArenaFenceMarker.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Region/LDMapRegistry.h"
#include "World/LDCaptureMarker.h"
#include "World/LDFieldPacing.h"

ALDArenaFenceMarker::ALDArenaFenceMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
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
    }
    SetActorLocation(View.CentreCm);
    ShownRadius = View.RadiusCm;
    bRaised = View.IsOpenArena();
    Posts->ClearInstances();
    Rails->ClearInstances();
    constexpr int32 Count = 32;
    FVector Feet[Count];
    const ULDMapRegistry* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    for (int32 I = 0; I < Count; ++I)
    {
        const double Angle = UE_DOUBLE_TWO_PI * I / Count;
        Feet[I] = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * ShownRadius;
        FVector Surface;
        if (Registry && Registry->ResolveWalkableGround(FVector2D(View.CentreCm + Feet[I]), Surface))
        { Feet[I].Z = Surface.Z - View.CentreCm.Z; }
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
