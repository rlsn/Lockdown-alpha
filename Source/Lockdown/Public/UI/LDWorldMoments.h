#pragma once
#include "CoreMinimal.h"
#include "UI/LDUIPaint.h"

class ALDPlayerController;

// Short marks over the world that belong to a camera move rather than to a unit (ULDUIRoot's bottom layer, under the HUD).
namespace LDWorldMoments
{
    // The glide after the own death (LDCameraMotion::FDeathGlide): a red ring on the ground where the killer was last seen
    // and a plate with the killer's portrait over it. Paints nothing while no glide shows its mark.
    LOCKDOWN_API void PaintKiller(const LDUIPaint::FContext& Paint,const ALDPlayerController& PC);
    // 练功场's turf and delivery ring (ALDPracticeRoomState): their names over them, the one the player needs now in white with
    // his own progress. Nothing outside the practice field.
    LOCKDOWN_API void PaintPractice(const LDUIPaint::FContext& Paint,const ALDPlayerController& PC);
}
