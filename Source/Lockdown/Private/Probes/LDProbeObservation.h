#pragma once

#include "CoreMinimal.h"
#include "Framework/LDPlayerController.h"
#include "Vision/LDWorldViewRelay.h"

namespace LDProbeReport
{
// The relay's current authorized frame, or null while it is missing, unavailable or stale.
inline const FLDWorldView* CurrentObservedFrame(const ALDWorldViewRelay* ObservedRelay)
{
    if (!ObservedRelay) { return nullptr; }
    const FLDObservedFrameRead ObservedRead = ObservedRelay->ReadObservedFrame();
    return ObservedRead.Status == ELDObservedViewStatus::Current ? ObservedRead.Frame : nullptr;
}

inline const FLDWorldView* CurrentObservedFrame(const ALDPlayerController& ObservingController)
{
    return CurrentObservedFrame(ObservingController.LocalView());
}
}