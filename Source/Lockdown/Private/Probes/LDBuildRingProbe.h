#pragma once
#include "CoreMinimal.h"

class ALDPlayerController;

#if WITH_DEV_AUTOMATION_TESTS
namespace LDDemoTests
{
    // DEV-only rendered capture of the build page (构筑页, the approved two-wing table) in a solo Listen Host room: the opening
    // rest is skipped, a DEV XP grant banks card batches and points, then the probe shoots the field HUD (the chip, then the
    // stat rows), the death wait's page (DEV fire and miasma at the feet until the body falls) and, in the first mid-match rest
    // (reached by DEV countdown skips), the batches page with a hovered option and the stats and shop page with an open
    // delivery strip, at 1920x1080 and 1280x720. Every shot checks the page's layout faults. Inert unless -LDBuildRingProbe is
    // present; -LDBuildRingOutput names the evidence folder.
    void StartBuildRingProbe(ALDPlayerController& Controller);
}
#endif
