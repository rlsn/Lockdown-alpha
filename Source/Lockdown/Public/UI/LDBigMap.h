#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "LDBigMap.generated.h"

class ALDPlayerController;
class ULDMinimap;
class USizeBox;

// Motion of the enlarged map: it grows out of the minimap's corner and goes back into it.
namespace LDBigMapMotion
{
    inline constexpr double OpenSeconds=.2;
    inline constexpr double CloseSeconds=.16;
    inline constexpr float SmallScale=.42f;
    // The linear progress 0 (at the minimap) .. 1 (open) one frame later.
    LOCKDOWN_API float Advance(float Progress,bool bHeld,float DeltaSeconds);
    struct FPose
    {
        float Scale=1.f;
        // Offset of the panel's centre from the screen's centre.
        FVector2D Offset=FVector2D::ZeroVector;
    };
    // Corner: the minimap's centre relative to the screen's centre.
    LOCKDOWN_API FPose PoseAt(float Progress,const FVector2D& Corner);
}

// 按住放大小地图: the same map at the screen's centre while the key is held. It is a second ULDMinimap, so every mark, the fog
// and the pan and move gestures are the minimap's own; scaled in layout, not in pixels, it stays sharp. It shows nothing the
// minimap may not show, and adds the place names and the contests' public countdowns.
UCLASS()
class LOCKDOWN_API ULDBigMap : public UUserWidget
{
    GENERATED_BODY()
public:
    // Once a frame from the root, also while hidden: bHeld is the key over a playable view.
    void Step(bool bHeld,float DeltaSeconds);
    // The pointer is over the open map (world clicks stay off it).
    bool IsHit(const FVector2D& Absolute) const;
    void FreezeForWorldTeardown();
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
private:
    UPROPERTY() TObjectPtr<ULDMinimap> Map;
    UPROPERTY() TObjectPtr<USizeBox> Panel;
    float Progress=0.f;
    bool bWasHeld=false;
    int32 PrepareWait=0;
    bool bFrozen=false;
};
