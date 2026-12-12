#pragma once

#include "CoreMinimal.h"
#include "Engine/GameEngine.h"
#include "LDGameEngine.generated.h"

UCLASS()
class LOCKDOWN_API ULDGameEngine : public UGameEngine
{
    GENERATED_BODY()
public:
    virtual EBrowseReturnVal::Type Browse(FWorldContext& Context, FURL URL, FString& Error) override;
    // Frame cap outside play (PO 2026-12-12): 60 fps on the title page, the lobby and the results, 30 fps while the window is
    // unfocused or minimised. The player's own lower limit still wins; a focused match keeps the player's setting
    // (uncapped by default). Hands off when t.MaxFPS was set from the command line or the console (probes, -ExecCmds), when
    // rendering off screen or unattended, and the unfocused cap skips a listen host with connected guests (the host's
    // frame is its server tick: replication and guest commands would drop to 30 Hz).
    virtual float GetMaxTickRate(float DeltaTime, bool bAllowFrameRateSmoothing = true) const override;
};
