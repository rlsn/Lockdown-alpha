#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDArenaFenceMarker.generated.h"

struct FLDObjectiveView;
class UInstancedStaticMeshComponent;
class UStaticMesh;

// Local scenery built from the public F2 circle; it does not participate in movement, navigation or hit queries.
// Phase 5A: a ring of the catalog's banner fence segments (LDObjectiveProps::ArenaFence) closing the approved circle — 26 cm stubs
// while the arena is announced, rising to the full banner fence when it opens — with bright caps on their joints; without the prop
// the earlier posts and rails stand instead. The ring radius and every rule stay the authority's.
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDArenaFenceMarker : public AActor
{
    GENERATED_BODY()
public:
    ALDArenaFenceMarker();
    virtual void Tick(float DeltaSeconds) override;
    bool Show(const FLDObjectiveView& View, FString& Error);
    // The banner segments shown (0 while the posts and rails stand in), and whether they stand at full height.
    int32 GetBannerSegmentCount() const;
    bool IsRaised() const { return bRaised; }
    static constexpr float RiseSeconds = .6f;
private:
    // Lays the banner ring at HeightCm (updating the shown instances in place when bUpdate and their count matches).
    void LayBanners(double HeightCm, bool bUpdate);
    // Posts: the banner segments (or the stand-in posts); Rails: the joints' caps (or the stand-in rails and caps).
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Posts;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rails;
    UPROPERTY() TObjectPtr<UStaticMesh> Banner;
    FBox BannerBounds = FBox(ForceInit);
    double BannerLengthCm = 0;
    double BannerHeightCm = 0;
    bool bBannerAlongY = false;
    // Ground lift (cm, relative to the centre) under each segment's middle and each joint.
    TArray<double> SegmentLift;
    TArray<double> JointLift;
    double RiseFrom = -1;
    double ShownRadius = 0;
    bool bRaised = false;
};
