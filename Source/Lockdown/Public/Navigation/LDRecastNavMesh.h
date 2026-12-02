#pragma once

#include "NavMesh/RecastNavMesh.h"
#include "LDRecastNavMesh.generated.h"

// Demo navigation data. The engine samples a polygon's interior height every 6 m, so on uneven ground the navmesh floats or
// sinks up to ~2 m from the walking surface while path endpoints are validated against the native step height. This generator
// samples the detail mesh every two cells to one cell height of error, so navigation heights follow the walking surface.
UCLASS()
class LOCKDOWN_API ALDRecastNavMesh : public ARecastNavMesh
{
    GENERATED_BODY()

public:
    static constexpr float DetailSampleCells = 2.f;

#if WITH_RECAST
    virtual FRecastNavMeshGenerator* CreateGeneratorInstance() override;
#endif
};
