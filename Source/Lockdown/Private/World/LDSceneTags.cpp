#include "World/LDSceneTags.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

namespace
{
bool HasModelTag(const UPrimitiveComponent& Component, FName Tag)
{
    if (Component.ComponentHasTag(Tag)) { return true; }
    for (const AActor* Actor = Component.GetOwner(); Actor; Actor = Actor->GetAttachParentActor())
    { if (Actor->ActorHasTag(Tag)) { return true; } }
    return false;
}
}

bool LDSceneTags::NoCollision(const UPrimitiveComponent& Component)
{
    static const FName Tag(TEXT("Nocollision"));
    return HasModelTag(Component, Tag);
}

bool LDSceneTags::NoViewBlock(const UPrimitiveComponent& Component)
{
    static const FName Tag(TEXT("NoViewBlock"));
    return HasModelTag(Component, Tag);
}

bool LDSceneTags::NoWalk(const UPrimitiveComponent& Component)
{
    static const FName Tag(TEXT("NoWalk"));
    return HasModelTag(Component, Tag);
}

void LDSceneTags::ApplyRuntimePolicy(AActor& Actor)
{
    TInlineComponentArray<UPrimitiveComponent*> Parts(&Actor);
    for (auto* Part : Parts)
    {
        if (NoCollision(*Part))
        {
            Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Part->SetGenerateOverlapEvents(false);
            Part->SetCanEverAffectNavigation(false);
        }
        else if (NoViewBlock(*Part))
        { Part->SetCollisionResponseToChannel(ECC_GameTraceChannel2, ECR_Ignore); }
    }
}

void LDSceneTags::ApplyRuntimePolicy(UWorld& World)
{
    if (!World.IsGameWorld()) { return; }
    for (TActorIterator<AActor> It(&World); It; ++It) { ApplyRuntimePolicy(**It); }
}

void LDSceneTags::PrepareEditorNavigation(UWorld& World)
{
#if WITH_EDITOR
    if (World.IsGameWorld()) { return; }
    for (TActorIterator<AActor> It(&World); It; ++It)
    {
        TInlineComponentArray<UPrimitiveComponent*> Parts(*It);
        for (auto* Part : Parts)
        {
            auto* Previous = Cast<ULDSceneTagNavigationState>(
                Part->GetAssetUserDataOfClass(ULDSceneTagNavigationState::StaticClass()));
            if (NoCollision(*Part))
            {
                if (!Previous && Part->CanEverAffectNavigation())
                {
                    Part->Modify();
                    Previous = NewObject<ULDSceneTagNavigationState>(Part, NAME_None, RF_Transactional);
                    Previous->bWasNavigationRelevant = Part->CanEverAffectNavigation();
                    Part->AddAssetUserData(Previous);
                }
                if (Part->CanEverAffectNavigation()) { Part->SetCanEverAffectNavigation(false); }
            }
            else if (Previous)
            {
                const bool bRestore = Previous->bWasNavigationRelevant;
                Part->Modify();
                Part->RemoveUserDataOfClass(ULDSceneTagNavigationState::StaticClass());
                Part->SetCanEverAffectNavigation(bRestore);
            }
        }
        // NoWalk: a collision-free obstacle box over each tagged mesh's local bounds (the default obstacle area has no
        // walkable polygons), added once and kept with the map.
        static const FName ObstacleTag(TEXT("LDNoWalkObstacle"));
        // An obstacle whose mesh lost its NoWalk tag (or its mesh) is removed, so a rebake gives the ground back.
        TInlineComponentArray<UBoxComponent*> Obstacles(*It);
        for (UBoxComponent* Obstacle : Obstacles)
        {
            if (!Obstacle->ComponentHasTag(ObstacleTag)) { continue; }
            const auto* Owner = Cast<UStaticMeshComponent>(Obstacle->GetAttachParent());
            if (Owner && Owner->GetStaticMesh() && NoWalk(*Owner)) { continue; }
            It->Modify();
            It->RemoveInstanceComponent(Obstacle);
            Obstacle->DestroyComponent();
        }
        for (auto* Part : Parts)
        {
            auto* Mesh = Cast<UStaticMeshComponent>(Part);
            if (!Mesh || !Mesh->GetStaticMesh() || !NoWalk(*Mesh)) { continue; }
            const bool bHas = Mesh->GetAttachChildren().ContainsByPredicate([](const USceneComponent* Child)
            { return Child && Child->ComponentHasTag(ObstacleTag); });
            if (bHas) { continue; }
            const FBox Local = Mesh->GetStaticMesh()->GetBoundingBox();
            It->Modify();
            auto* Box = NewObject<UBoxComponent>(*It, NAME_None, RF_Transactional);
            Box->ComponentTags.Add(ObstacleTag);
            Box->SetupAttachment(Mesh);
            Box->SetMobility(EComponentMobility::Static);
            Box->SetRelativeLocation(Local.GetCenter());
            Box->SetBoxExtent(Local.GetExtent(), false);
            Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Box->SetCanEverAffectNavigation(true);
            Box->bDynamicObstacle = true;
            It->AddInstanceComponent(Box);
            Box->RegisterComponent();
        }
    }
#endif
}
