#pragma once
#include "CoreMinimal.h"

class UImage;
class UTexture2D;
enum class ELDDailyModifier : uint8;

// Skill, attribute, build card, final mod and status icons. The PNGs in SourceData\UI\Icons are listed with their
// SHA-256 in SourceData\UI\ui_icons.json and imported by Scripts\ImportDemoArt.ps1 -Mode ImportUI (LDDemoUIImageImport) into
// /Game/Lockdown/Art/UI/Icons/T_<IconId>, which is always cooked. A content display row names its icon by IconId
// (icon_<contentId>); the dash and the two recoveries have no display row and use the ids below.
// An id without an imported texture is logged once as LD_UI_ICON_MISSING; the widget then shows the name's first character
// on a plain square, so a missing import is visible instead of a blank slot. The crafted skills' icon_craft_* and
// icon_build_* have no art yet and take the same stand-in with a warning (LD_UI_ICON_PENDING) instead of the error.
namespace LDUIIcons
{
    inline constexpr TCHAR Folder[] = TEXT("/Game/Lockdown/Art/UI/Icons");
    inline constexpr TCHAR Dash[] = TEXT("icon_dash");
    inline constexpr TCHAR OutOfCombatRegen[] = TEXT("icon_out_of_combat_regen");
    inline constexpr TCHAR DormRegen[] = TEXT("icon_dorm_regen");

    // The texture package of an icon id ("" for an id that is not a lower-case identifier).
    LOCKDOWN_API FString PackageFor(const FString& IconId);
    // The element corner badge icon id (ELDCombatElement / ELDDemoElement 1..5: fire, water, electric, ice, rot; "" otherwise).
    LOCKDOWN_API FString ElementIcon(uint8 Element);
    // A hotspot's icon id: "icon_" and its stable id (LDPacing::DailyId, e.g. icon_dm_airdrop), one per library hotspot; ""
    // for None or a retired number. Hotspots have no content display row, so this is their only icon mapping.
    LOCKDOWN_API FString DailyIcon(ELDDailyModifier Modifier);
    // The imported texture of IconId; null (logged once per id) when the id is malformed or the texture is not imported.
    LOCKDOWN_API UTexture2D* Find(const FString& IconId);
    // Whether IconId belongs to a category whose art is still pending (none once all crafted skill icons are imported).
    LOCKDOWN_API bool IsPendingArt(const FString& IconId);
    // A crafted skill's painted icon from the local Fab store's Cobalt VFX Starter (Fab Standard, local-only: never committed):
    // an id LocalArtPrefix + the icon's asset name, chosen by the skill's delivery (ELDDemoTargetMode) and its main element
    // (1..5 as ElementIcon). "" for a delivery without one. Find resolves it under LocalArtFolder and, without the store,
    // returns null quietly (logged once): the slot keeps its tracked icon.
    inline constexpr TCHAR LocalArtPrefix[] = TEXT("fab_cobalt:");
    inline constexpr TCHAR LocalArtFolder[] = TEXT("/Game/ThirdParty/Fab/CobaltVFXStarter/Icons");
    LOCKDOWN_API FString PaintedSkillIcon(uint8 TargetMode, uint8 Element);
    // Shows IconId's texture on Image with rounded corners and returns true; collapses Image and returns false for an
    // empty id or a missing texture. Tint multiplies the picture (greys a blocked slot).
    LOCKDOWN_API bool Apply(UImage* Image, const FString& IconId, float CornerRadius, const FLinearColor& Tint = FLinearColor::White);
}
