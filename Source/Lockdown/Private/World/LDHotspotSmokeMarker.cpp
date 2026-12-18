#include "World/LDHotspotSmokeMarker.h"
#include "World/LDCaptureMarker.h"
#include "Character/LDHitVfx.h"
#include "Character/LDImpactFx.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "NiagaraComponent.h"

namespace LDHotspotSmokeDetail
{
    // The rising column over each centre, readable from the street: the pale wisps that lift off a camp member walking back
    // (the generated ReturnState system), stretched from the floor to ColumnHeightCm and laid three layers wide so the
    // column reads as one volume. Their wisps climb from 15% to 120% of that height.
    constexpr double ColumnHeightCm = 420.;
    constexpr float ColumnWidthsCm[] = {26.f, 42.f, 60.f};
    constexpr int32 ColumnLayers = UE_ARRAY_COUNT(ColumnWidthsCm);
}

ALDHotspotSmokeMarker::ALDHotspotSmokeMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
    SetCanBeDamaged(false);
    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    RootComponent = Root;
}

void ALDHotspotSmokeMarker::Show(TConstArrayView<FVector> HotspotsCm, double RadiusCm, bool bColumn)
{
    using namespace LDHotspotSmokeDetail;
    if (!Root) { return; }
    UWorld* World = GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    const int32 ColumnCount = bColumn && Impacts && RadiusCm > 0. ? HotspotsCm.Num() * ColumnLayers : 0;
    const bool bSame = ShownRadiusCm == RadiusCm && ShownCm.Num() == HotspotsCm.Num()
        && Glows.Num() == HotspotsCm.Num() && !Glows.Contains(nullptr)
        && Columns.Num() == ColumnCount && !Columns.Contains(nullptr);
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
    // Review1-B: over the amber band, a vertical column rising off the centre (presentation only, existing systems only).
    for (int32 Index = ColumnCount; Index < Columns.Num(); ++Index)
    {
        if (IsValid(Columns[Index])) { Columns[Index]->DestroyComponent(); }
    }
    Columns.SetNum(ColumnCount);
    for (int32 Index = 0; Index < ColumnCount; ++Index)
    {
        const FVector& Foot = HotspotsCm[Index / ColumnLayers];
        Columns[Index] = Impacts->ShowLoop(*Root, Columns[Index], LDSliceVfx::ESystem::ReturnState, Foot, Foot + FVector(0., 0., ColumnHeightCm),
            Color(), ColumnWidthsCm[Index % ColumnLayers], 2.2f, 1.e4f, true);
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

int32 ALDHotspotSmokeMarker::GetColumnCount() const
{
    int32 Count = 0;
    for (const TObjectPtr<UNiagaraComponent>& Column : Columns) { Count += Column ? 1 : 0; }
    return Count;
}