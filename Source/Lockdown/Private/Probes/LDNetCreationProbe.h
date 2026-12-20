#pragma once
#include "CoreMinimal.h"

class ALDPlayerController;

#if WITH_DEV_AUTOMATION_TESTS
namespace LDDemoTests
{
    // DEV-only two-process proof of the creations over a real connection (Scripts/CaptureNetCreations.ps1): a participating
    // Listen Host (with -LDDevGrowthFixture) raises a wall, a spring trap, a board, a tape and a stake beside its one owning
    // client and knocks the client onto the trap and into a wall; the client records what its own connection shows of each
    // (the proxy, its tint side, its pose, the rise and laying warnings, the sprung plate, its own body's samples, flags and
    // health) with rendered stills, and both write a role report. Inert unless
    // -LDNetCreationProbe -LDNetCreationRole=Host|Client1 -LDNetCreationOutput=<dir under Artifacts> are present.
    void StartNetCreationProbe(ALDPlayerController& Controller);
}
#endif
