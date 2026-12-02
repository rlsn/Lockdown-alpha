#include "UI/LDArtPerformance.h"

#include "ConvexVolume.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "NiagaraComponent.h"
#include "NiagaraEmitterInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "RHIStats.h"
#include "SceneView.h"
#include "UObject/UObjectIterator.h"

namespace
{
    int64 CountVisibleParticles(const UWorld& World,const FConvexVolume& Frustum)
    {
        // LastRenderTimeOnScreen uses world time and may be a frame or two behind the camera.
        const double RecentTime=World.GetTimeSeconds()-.25;
        int64 Count=0;
        for (TObjectIterator<UNiagaraComponent> It; It; ++It)
        {
            const UNiagaraComponent& Component=**It;
            if (Component.GetWorld()!=&World || !Component.IsRegistered() || !Component.ShouldRender()
                || Component.GetLastRenderTimeOnScreen()<RecentTime
                || !Frustum.IntersectBox(Component.Bounds.Origin,Component.Bounds.BoxExtent))
            {
                continue;
            }
            const auto Controller=Component.GetSystemInstanceController();
            const auto* Instance=Controller?Controller->GetSystemInstance_Unsafe():nullptr;
            if (!Instance || Instance->IsComplete()) { continue; }
            // Sample on the game thread after world tick, using the same emitter counts as Niagara's debug HUD.
            for (const auto& Emitter:Instance->GetEmitters())
            {
                if (Emitter->IsComplete()) { continue; }
                bool bHasRenderer=false;
                Emitter->ForEachEnabledRenderer([&bHasRenderer](const auto*){bHasRenderer=true;});
                if (bHasRenderer) { Count+=Emitter->GetNumParticles(); }
            }
        }
        return Count;
    }
}

FString LDArtPerformance::ReadText(const ULocalPlayer* Player)
{
    const UGameViewportClient* ViewportClient=Player?Player->ViewportClient.Get():nullptr;
    const UWorld* World=Player?Player->GetWorld():nullptr;
    FSceneViewProjectionData Projection;
    if (GUsingNullRHI || !World || !ViewportClient || !ViewportClient->Viewport || ViewportClient->bDisableWorldRendering
        || !Player->GetProjectionData(ViewportClient->Viewport,Projection))
    {
        return TEXT("当前同屏 DP  —\n当前同屏面数  —\n当前同屏粒子数量  —");
    }

    FConvexVolume Frustum;
    GetViewFrustumBounds(Frustum,Projection.ComputeViewProjectionMatrix(),true);
    const int32 DrawCalls=GNumDrawCallsRHI[0];
    const int32 Primitives=GNumPrimitivesDrawnRHI[0];
    const int64 Particles=CountVisibleParticles(*World,Frustum);
    // These are the engine's submitted frame counters, including extra passes and other PIE views in the process.
    const TCHAR* Scope=World->WorldType==EWorldType::PIE?TEXT("（进程）"):TEXT("");
    return FString::Printf(TEXT("当前同屏 DP%s  %s\n当前同屏面数%s  ≈%s\n当前同屏粒子数量  ≈%s"),
        Scope,*FText::AsNumber(DrawCalls).ToString(),Scope,*FText::AsNumber(Primitives).ToString(),*FText::AsNumber(Particles).ToString());
}
