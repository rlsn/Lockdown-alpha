#pragma once
#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "LDBodyReductionCommandlet.generated.h"

// -run=LDBodyReduction halves the player bodies' triangles (playtest 2026-12-20: 玩家角色面数减半，自动优化). Every authored
// body a seat wears (art_assets.json "seats", today the hooper) gets the engine's own skeletal mesh reduction on its LOD0
// (ReductionSettings: triangles to -Percent of the source, default 0.5, skinning, UVs and bones kept; the source geometry stays
// in the asset, so the reduction can be undone in the mesh editor or by -Percent=1). Bodies listed in -Bodies=a,b replace the
// seat list. Idempotent: a body already reduced to that share is left as it is. -Dump only logs each body's LOD0 triangles
// and current reduction (LD_BODY_REDUCTION_DUMP). Run ImportDemoArt's checks afterwards (the measured height must hold).
UCLASS()
class ULDBodyReductionCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    ULDBodyReductionCommandlet();
    virtual int32 Main(const FString& Params) override;
};
