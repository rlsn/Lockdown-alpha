#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDHotspotSmokeMarker.generated.h"

class UNiagaraComponent;
class USceneComponent;

// Review1-B 街口预告烟柱: local presentation of the street-corner warning before a segment's hotspot opens (CAMP.HotspotSmokeLeadSec,
// LDCapture::HotspotSmokeLive): over each public hotspot centre an amber ring band with motes rising off it (LDGroundRing::Glow)
// at the hot zone's radius, and a vertical column of pale wisps rising off the centre to about 5 m (the generated ReturnState
// system, three layers wide), seen from the street. ALDGameState owns one on each machine that draws the world; it is never
// replicated and has no collision, navigation, sight or height effect.
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDHotspotSmokeMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDHotspotSmokeMarker();
    // One glow per hotspot centre at RadiusCm; an empty list clears them. bColumn raises the warning column (the smoke lead only);
    // 3E: without it the amber ground band alone marks the open hot zone.
    void Show(TConstArrayView<FVector> HotspotsCm, double RadiusCm, bool bColumn = true);
    static FLinearColor Color();
    int32 GetShownCount() const;
    // The rising column's layers shown (three per hotspot where the process draws effects).
    int32 GetColumnCount() const;
private:
    UPROPERTY() TObjectPtr<USceneComponent> Root;
    UPROPERTY() TArray<TObjectPtr<UNiagaraComponent>> Glows;
    UPROPERTY() TArray<TObjectPtr<UNiagaraComponent>> Columns;
    TArray<FVector> ShownCm;
    double ShownRadiusCm = 0.;
};
