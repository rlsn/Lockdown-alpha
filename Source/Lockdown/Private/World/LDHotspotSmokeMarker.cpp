#include "World/LDHotspotSmokeMarker.h"
#include "World/LDCaptureMarker.h"
#include "Character/LDHitVfx.h"
#include "Components/SceneComponent.h"
#include "NiagaraComponent.h"

ALDHotspotSmokeMarker::ALDHotspotSmokeMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
    SetCanBeDamaged(false);
    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    RootComponent = Root;
}

void ALDHotspotSmokeMarker::Show(TConstArrayView<FVector> HotspotsCm, double RadiusCm)
{
    if (!Root) { return; }
    const bool bSame = ShownRadiusCm == RadiusCm && ShownCm.Num() == HotspotsCm.Num()
        && Glows.Num() == HotspotsCm.Num() && !Glows.Contains(nullptr);
    if (bSame)
    {
        bool bMoved = false;
        for (int32 Index = 0; Index < HotspotsCm.Num(); ++Index) { bMoved |= !ShownCm[Index].Equals(HotspotsCm[Index], 1.); }
        if (!bMoved) { return; }
    }
    for (int32 Index = HotspotsCm.Num(); Index < Glows.Num(); ++Index)
    {
        LDGroundRing::Glow(*Root, Glows[Index], false, uint8(LDSliceVfx::ESystem::RingBand), FVector::ZeroVector, 0., Color());
    }
    Glows.SetNum(HotspotsCm.Num());
    for (int32 Index = 0; Index < HotspotsCm.Num(); ++Index)
    {
        Glows[Index] = LDGroundRing::Glow(*Root, Glows[Index], true, uint8(LDSliceVfx::ESystem::RingBand), HotspotsCm[Index], RadiusCm, Color(), 2.6f);
    }
    ShownCm = TArray<FVector>(HotspotsCm.GetData(), HotspotsCm.Num());
    ShownRadiusCm = RadiusCm;
}

FLinearColor ALDHotspotSmokeMarker::Color()
{
    // The minimap's amber hot-zone wash, at full strength.
    return FLinearColor(1.f, .70f, .25f);
}

int32 ALDHotspotSmokeMarker::GetShownCount() const
{
    int32 Count = 0;
    for (const TObjectPtr<UNiagaraComponent>& Glow : Glows) { Count += Glow ? 1 : 0; }
    return Count;
}
