#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"

// Presentation design system of the "on air" direction: the match is framed as a street-ball broadcast. Black and white
// carry everything; one ball orange marks "me" and "can act now"; live red marks danger only. Shapes are 12 degree
// parallelogram bars and square blocks with 2 px white rules; no rounded corners or soft shadows on HUD chrome. Light on it
// (LDFxPaint: a bar's finish, a burst, a sheen) always answers a game event or state and is never decoration.
// The build ring (ULDWorkshop) keeps its approved street-paint card materials and may use Gold for legendary, milestone and
// selection highlights; every other interface uses these tokens. Combat colours that already have meaning in LDHUDStyle
// (own/enemy health, shield, momentum) stay there.
// Local presentation only; no gameplay value or rule lives here. Sizes are Slate units at the 1080p reference.
namespace LDBroadcast
{
    // Surfaces
    inline const FLinearColor Ink = FLinearColor(FColor(0x0A, 0x0B, 0x0D));
    inline const FLinearColor Panel = FLinearColor(FColor(0x17, 0x19, 0x1E));
    inline const FLinearColor Raised = FLinearColor(FColor(0x22, 0x25, 0x2C));
    inline const FLinearColor Rule = FLinearColor(FColor(0xFF, 0xFF, 0xFF));
    // Text
    inline const FLinearColor White = FLinearColor(FColor(0xFF, 0xFF, 0xFF));
    inline const FLinearColor Grey = FLinearColor(FColor(0x9A, 0xA0, 0xA8));
    inline const FLinearColor Mute = FLinearColor(FColor(0x5C, 0x61, 0x6A));
    // Accents: Orange is the only highlight, kept for what can be pressed now (a rank-up "+", points to spend, a waiting choice, the primary button); LiveRed is low health and danger;
    // Gold is legendary and a reached milestone tier.
    inline const FLinearColor Orange = FLinearColor(FColor(0xFF, 0x6B, 0x1A));
    inline const FLinearColor LiveRed = FLinearColor(FColor(0xE8, 0x00, 0x2E));
    inline const FLinearColor Gold = FLinearColor(FColor(0xFF, 0xD2, 0x3D));
    // Phase 2B F3: the escort's industrial hazard yellow (black-and-yellow box) and its dock's green light, apart from the
    // final's gold emblem.
    inline const FLinearColor HazardYellow = FLinearColor(FColor(0xF2, 0xB8, 0x00));
    inline const FLinearColor DockGreen = FLinearColor(FColor(0x3D, 0xDC, 0x84));

    // Elements (ELDCombatElement order: none, fire, water, shock, chill, rot). Shared by HUD chips, the build ring's
    // reaction table and the combat VFX tint, so one element reads as one colour everywhere.
    inline const FLinearColor Fire = FLinearColor(FColor(0xFF, 0x6A, 0x3D));
    inline const FLinearColor Water = FLinearColor(FColor(0x42, 0xB4, 0xFF));
    inline const FLinearColor Shock = FLinearColor(FColor(0xFF, 0xD2, 0x3D));
    inline const FLinearColor Chill = FLinearColor(FColor(0xA6, 0xEC, 0xFF));
    inline const FLinearColor Rot = FLinearColor(FColor(0xA4, 0xD2, 0x4A));

    // A cool blue accent (the kill feed's assist entries).
    inline const FLinearColor Rare = FLinearColor(FColor(0x4F, 0xB0, 0xFF));

    // HUD motion batch 3: the spray frozen by 画地 (its cold fill and ice-white words), the respawn's warm foot light and the
    // max-level overflow's pale afterglow.
    inline const FLinearColor FrostFill = FLinearColor(FColor(0x8D, 0xA2, 0xB4));
    inline const FLinearColor FrostWords = FLinearColor(FColor(0xE6, 0xF7, 0xFF));
    inline const FLinearColor WarmGlow = FLinearColor(FColor(0xFF, 0xE2, 0xB8));
    inline const FLinearColor OverflowPale = FLinearColor(FColor(0xFF, 0xF4, 0xE6));
    // The own assist plate's label and hairline: linen, one step quieter than the K.O.'s orange.
    inline const FLinearColor Linen = FLinearColor(FColor(0xED, 0xE6, 0xD6));

    // Seat ink: the jersey tint of a roster seat (ULDHumanoidVisualComponent::ContenderTint), lifted for UI legibility,
    // so a number plate, the kill feed, the scoreboard and the minimap name a seat with the colour its body wears.
    LOCKDOWN_API FLinearColor SeatInk(uint8 Slot);
    // Dark or white figure ink that reads on a seat plate.
    LOCKDOWN_API FLinearColor SeatFigure(uint8 Slot);

    // Type scale (1080p px). Body text never goes below Small; at 720p nothing renders below 12 px.
    inline constexpr float TypeSmall = 18.f;
    inline constexpr float TypeBody = 22.f;
    inline constexpr float TypeLabel = 26.f;
    inline constexpr float TypeTitle = 36.f;
    inline constexpr float TypeHeadline = 48.f;
    inline constexpr float TypeHero = 72.f;
    inline constexpr float TypeDisplay = 96.f;

    // Geometry
    inline constexpr float SkewDegrees = 12.f;
    inline constexpr float RuleWidth = 2.f;
    // Safe area: 5 % of the viewport on every edge.
    inline constexpr float SafeAreaFraction = .05f;

    // Motion (seconds). Slides wipe in fast-out slow-stop; numbers roll; a hard cut is two frames. No bounce on HUD chrome.
    inline constexpr float SlideIn = float(LDMotionTokens::Knock);
    inline constexpr float NumberRoll = float(LDMotionTokens::Roll);
    inline constexpr float HardCut = 2.f / 60.f;
}
