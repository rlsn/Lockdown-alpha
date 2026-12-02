#include "Navigation/LDRecastNavMesh.h"

#if WITH_RECAST
#include "NavMesh/RecastNavMeshGenerator.h"

namespace
{
class FLDRecastNavMeshGenerator final : public FRecastNavMeshGenerator
{
public:
    explicit FLDRecastNavMeshGenerator(ARecastNavMesh& NavMesh) : FRecastNavMeshGenerator(NavMesh) {}

    virtual void ConfigureBuildProperties(FRecastBuildConfig& OutConfig) override
    {
        FRecastNavMeshGenerator::ConfigureBuildProperties(OutConfig);
        // Both are world units (DetourTileCacheDetail samples the layer heightfield at this spacing).
        OutConfig.detailSampleDist = OutConfig.cs * ALDRecastNavMesh::DetailSampleCells;
        OutConfig.detailSampleMaxError = OutConfig.ch;
    }
};
}

FRecastNavMeshGenerator* ALDRecastNavMesh::CreateGeneratorInstance()
{
    return new FLDRecastNavMeshGenerator(*this);
}
#endif
