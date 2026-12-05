#pragma once

#include "CoreMinimal.h"

// APP_SPEC §7 首局引导: while this machine has never finished a match, the HUD shows its three one-line hints once each in
// that match (ULDHUD, through the personal lane). The flag lives in GameUserSettings ([Lockdown.FirstMatch] bFinished); the
// settings page resets it.
namespace LDFirstMatchGuide
{
// True while no match has been finished on this machine.
LOCKDOWN_API bool IsActive();
// The local client saw a match reach its results: the guide stops for good.
LOCKDOWN_API void MarkMatchFinished();
// Shows the guide again in the next match.
LOCKDOWN_API void Reset();
}
