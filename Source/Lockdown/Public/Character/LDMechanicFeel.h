#pragma once

#include "CoreMinimal.h"

// Presentation of the push, wall, bounce, reflect and chain mechanics (ELDMechanicFx, ALDPlayerController::ClientMechanicFx):
// hit-stop, camera kicks, effects and sounds made of the project's existing systems and cues. Never a rule, never a position.
namespace LDMechanicFeel
{
    // ld.Feel.Legacy 1 (non-shipping only): the presentation as it was before this pass, for side-by-side captures.
    LOCKDOWN_API bool Legacy();
    // A pushed body's hold when it meets a wall or a body, by what the push had left (cm): a light bump barely stops, a hard
    // slam holds a beat. Seconds.
    LOCKDOWN_API float ImpactStopSeconds(float LeftCm, bool bWall);
    // The camera kick of the local player who pushed or was pushed into it, by what the push had left (cm).
    LOCKDOWN_API float ImpactKickCm(float LeftCm);
    // The camera kick of the local body at its own launch, by its launch speed (cm/s).
    LOCKDOWN_API float LaunchKickCm(float PlanarSpeed);
    // Strength on the wire (left cm / 4, 1..255) back to cm.
    inline float LeftCmOf(uint8 Strength) { return float(Strength) * 4.f; }
    // A chain hop's link: how long it shows (s), and its ink by the hop's main element (ELDCombatElement; 0 none), the aim
    // indicator's own colours: none white, fire orange, water blue, shock yellow, chill pale cyan, rot green.
    inline constexpr double LinkSeconds = .8;
    LOCKDOWN_API FLinearColor LinkInk(uint8 Element);
}
