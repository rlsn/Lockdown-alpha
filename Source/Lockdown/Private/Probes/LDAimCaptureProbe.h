#pragma once
#include "CoreMinimal.h"

class ALDPlayerController;

#if WITH_DEV_AUTOMATION_TESTS
namespace LDDemoTests
{
    // DEV-only rendered capture of the aim indicators, cast effects and the room after a match (docs/systems/VISION_AND_UI.md,
    // aim preview; Scripts/CaptureAimPreview.ps1) in a solo DEV room on L_Demo: Q ground 天女散花 aimed near and far, E's flight
    // corridor, the attack-move ring, the feet at rest (no ring), Q and W cast frames, then the scoreboard pinned over a shield
    // and the match decided, the result and the room it returns to. Each aim shot checks the decals render. Inert unless
    // -LDAimCaptureProbe is present; -LDAimCaptureOutput names the evidence folder. -LDAimCaptureReview hides the NoAI props
    // and the local-only Fab effects and plays no local-only motion (THIRD_PARTY_ASSETS.md §2), for a review an agent may look at.
    void StartAimCaptureProbe(ALDPlayerController& Controller);
}
#endif
