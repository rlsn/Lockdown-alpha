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
    virtual void Tick(float DeltaSeconds, bool bIdleMode) override;
    // Frame cap (PO 2026-12-12): 30 fps while the window is unfocused or minimised. The player's own lower limit still wins;
    // a focused window keeps the player's setting (uncapped by default). Hands off when t.MaxFPS was set from the command
    // line or the console (probes, -ExecCmds), when rendering off screen or unattended, and the unfocused cap skips a listen
    // host with connected guests (the host's frame is its server tick: replication and guest commands would drop to 30 Hz).
    virtual float GetMaxTickRate(float DeltaTime, bool bAllowFrameRateSmoothing = true) const override;
    // The menus' frame limit is vsync (PO 2026-12-12): the title page, the lobby and the results turn r.VSync on, and in a
    // match r.VSync is the player's own setting again. Only the cvar changes, never the saved user setting (bUseVSync).
    // Hands off like the frame cap, and when t.MaxFPS or r.VSync was set above the game-setting priority.
    void SyncMenuVSync();
    // r.VSync is on only because a menu page holds it (the player's saved setting is off).
    bool IsMenuVSyncHeld() const { return bMenuVSyncHeld; }
private:
    bool bMenuVSyncHeld = false;
};
