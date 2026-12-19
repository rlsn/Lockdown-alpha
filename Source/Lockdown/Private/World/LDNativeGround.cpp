#include "World/LDNativeGround.h"
#include "World/LDSceneTags.h"

#include "Components/PrimitiveComponent.h"
#include "Engine/Brush.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "PhysicsEngine/BodyInstance.h"
#include "UObject/ObjectKey.h"

namespace
{
const FCollisionResponseParams& StaticResponse()
{
    static const FCollisionResponseParams Response = []
    {
        FCollisionResponseParams Result(ECR_Ignore);
        Result.CollisionResponse.SetResponse(ECC_WorldStatic, ECR_Block);
        return Result;
    }();
    return Response;
}
}

int32 LDNativeGround::RetireLegacyCliffGuards(UWorld& World)
{
    TArray<AActor*> Guards;
    for (TActorIterator<AActor> It(&World); It; ++It)
    { if (It->ActorHasTag(TEXT("LDDemoCliffGuard"))) { Guards.Add(*It); } }
    for (auto* Guard : Guards)
    {
        Guard->SetActorEnableCollision(false);
#if WITH_EDITOR
        if (!World.IsGameWorld()) { World.EditorDestroyActor(Guard, true); continue; }
#endif
        Guard->Destroy();
    }
    return Guards.Num();
}

bool LDNativeGround::IsSupport(const UPrimitiveComponent& Component)
{
    const auto* Body = Component.GetBodyInstance();
    return !LDSceneTags::NoCollision(Component) && Component.GetCollisionObjectType() == ECC_WorldStatic && Component.IsQueryCollisionEnabled()
        && Component.GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block
        && Component.GetOwner() && !Component.GetOwner()->ActorHasTag(TEXT("LDDemoCliffGuard"))
        && Body && Body->IsValidBodyInstance();
}

FCollisionQueryParams LDNativeGround::Query(const UWorld& World)
{
    FCollisionQueryParams Result(SCENE_QUERY_STAT(DemoNativeGround), false);
    Result.AddIgnoredActor(World.GetDefaultBrush());
    // Old saved maps may still contain template fences before their editor navigation bake.
    for (TActorIterator<AActor> It(&World); It; ++It)
    {
        if (It->ActorHasTag(TEXT("LDDemoCliffGuard"))) { Result.AddIgnoredActor(*It); }
        TInlineComponentArray<UPrimitiveComponent*> Parts(*It);
        for (const auto* Part : Parts)
        { if (LDSceneTags::NoCollision(*Part)) { Result.AddIgnoredComponent(Part); } }
    }
    return Result;
}

namespace
{
struct FSceneWatch
{
    uint64 Joins = 0;
    TOptional<FCollisionQueryParams> Query;
    LDNativeGround::FSceneStamp QueryStamp;
};

TMap<TObjectKey<UWorld>, FSceneWatch>& SceneWatches()
{
    static TMap<TObjectKey<UWorld>, FSceneWatch> Watches;
    return Watches;
}

uint64& LevelChanges()
{
    static uint64 Changes = 0;
    return Changes;
}

FSceneWatch& WatchOf(const UWorld& World)
{
    check(IsInGameThread());
    static bool bLevelHooks = false;
    if (!bLevelHooks)
    {
        bLevelHooks = true;
        FWorldDelegates::LevelAddedToWorld.AddLambda([](ULevel*, UWorld*) { ++LevelChanges(); });
        FWorldDelegates::LevelRemovedFromWorld.AddLambda([](ULevel*, UWorld*) { ++LevelChanges(); });
    }
    TMap<TObjectKey<UWorld>, FSceneWatch>& Watches = SceneWatches();
    const TObjectKey<UWorld> Key(&World);
    if (FSceneWatch* Watch = Watches.Find(Key)) { return *Watch; }
    // A world gone is dropped (its own delegate list went with it).
    for (auto It = Watches.CreateIterator(); It; ++It) { if (!It.Key().ResolveObjectPtr()) { It.RemoveCurrent(); } }
    FSceneWatch& Watch = Watches.Add(Key);
    // Before its construction, so a deferred spawn counts from the moment an actor iteration can find it.
    World.AddOnActorPreSpawnInitialization(FOnActorSpawned::FDelegate::CreateLambda([Key](AActor*)
    {
        if (FSceneWatch* Found = SceneWatches().Find(Key)) { ++Found->Joins; }
    }));
    return Watch;
}
}

LDNativeGround::FSceneStamp LDNativeGround::SceneStamp(const UWorld& World)
{
    const FSceneWatch& Watch = WatchOf(World);
    FSceneStamp Stamp;
    Stamp.Joins = Watch.Joins;
    Stamp.Levels = LevelChanges();
    return Stamp;
}

FCollisionQueryParams LDNativeGround::SharedQuery(const UWorld& World)
{
    // Editor worlds retag and reparent their parts while authoring: they read the scene afresh.
    if (!World.IsGameWorld()) { return Query(World); }
    const FSceneStamp Stamp = SceneStamp(World);
    FSceneWatch& Watch = WatchOf(World);
    if (!Watch.Query || !(Watch.QueryStamp == Stamp))
    {
        Watch.Query.Emplace(Query(World));
        Watch.QueryStamp = Stamp;
    }
    return *Watch.Query;
}

bool LDNativeGround::Trace(const UWorld& World, FHitResult& Hit, const FVector& Start, const FVector& End,
    const FCollisionQueryParams& Params)
{
    return World.LineTraceSingleByChannel(Hit, Start, End, ECC_Pawn, Params, StaticResponse());
}

bool LDNativeGround::Sweep(const UWorld& World, FHitResult& Hit, const FVector& Start, const FVector& End,
    const FCollisionShape& Shape, const FCollisionQueryParams& Params)
{
    return World.SweepSingleByChannel(Hit, Start, End, FQuat::Identity, ECC_Pawn, Shape, Params, StaticResponse());
}

bool LDNativeGround::Overlaps(const UWorld& World, const FVector& Centre, const FCollisionShape& Shape,
    const FCollisionQueryParams& Params)
{
    return World.OverlapBlockingTestByChannel(Centre, FQuat::Identity, ECC_Pawn, Shape, Params, StaticResponse());
}
