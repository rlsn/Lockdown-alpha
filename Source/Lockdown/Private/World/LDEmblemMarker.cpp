#include "World/LDEmblemMarker.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "World/LDCaptureMarker.h"
#include "World/LDObjectiveProps.h"

ALDEmblemMarker::ALDEmblemMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    SetCanBeDamaged(false);
    Spot = CreateDefaultSubobject<USceneComponent>(TEXT("Spot"));
    RootComponent = Spot;
    Emblem = LDObjectiveProps::CreateFixture(*this, TEXT("Emblem"));
    Emblem->SetupAttachment(Spot);
}

bool ALDEmblemMarker::Build(const FVector& SpotCm, uint32 InGeneration, uint64 InSerial, FString& Error)
{
    UStaticMesh* Mesh = Emblem ? LDObjectiveProps::FindMesh(*this, LDObjectiveProps::EmblemSpraycan, TEXT("the ground emblem")) : nullptr;
    if (!InGeneration || !InSerial || SpotCm.ContainsNaN() || !Mesh || !LDObjectiveProps::Dress(*Emblem, Mesh))
    {
        Error = TEXT("The ground emblem needs the match generation, a public emblem on the ground and the catalog's spray-can emblem.");
        return false;
    }
    MeshBounds = Mesh->GetBoundingBox();
    Generation = InGeneration;
    Serial = InSerial;
    Seconds = 0;
    SetActorLocationAndRotation(SpotCm, FRotator::ZeroRotator);
    Emblem->SetRelativeTransform(LDObjectiveProps::OnFootprint(MeshBounds, LDObjectiveProps::EmblemHover(0.)));
    LDObjectiveProps::SetGlow(*Emblem, LDObjectiveProps::EmblemGlow(0.));
    Emblem->SetVisibility(true);
    SetActorTickEnabled(true);
    Error.Reset();
    return true;
}

void ALDEmblemMarker::MoveTo(const FVector& SpotCm)
{
    if (!SpotCm.ContainsNaN() && !SpotCm.Equals(GetActorLocation(), .5)) { SetActorLocation(SpotCm); }
}

void ALDEmblemMarker::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Emblem || !Emblem->IsVisible()) { return; }
    Seconds += FMath::Max(DeltaSeconds, 0.f);
    Emblem->SetRelativeTransform(LDObjectiveProps::OnFootprint(MeshBounds, LDObjectiveProps::EmblemHover(Seconds)));
    LDObjectiveProps::SetGlow(*Emblem, LDObjectiveProps::EmblemGlow(Seconds));
}

bool ALDEmblemMarker::IsEmblemShown() const
{
    return Emblem && Emblem->IsVisible() && Emblem->GetStaticMesh() != nullptr;
}

bool ALDEmblemMarker::IsPresentationOnly() const
{
    return LDGroundRing::IsPresentationOnly(Emblem) && Emblem && !Emblem->CastShadow;
}
