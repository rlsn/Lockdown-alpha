#include "UI/LDUIIcons.h"
#include "Core/LDLog.h"
#include "Framework/LDPacingTypes.h"
#include "Components/Image.h"
#include "Engine/Texture2D.h"
#include "Misc/PackageName.h"
#include "Styling/SlateBrush.h"

namespace
{
    bool IconIdIsWellFormed(const FString& IconId)
    {
        if (!IconId.StartsWith(TEXT("icon_"))) { return false; }
        for (const TCHAR Char : IconId)
        {
            if (!((Char >= 'a' && Char <= 'z') || (Char >= '0' && Char <= '9') || Char == '_')) { return false; }
        }
        return true;
    }
    FString CanonicalIconId(const FString& IconId)
    {
        for (const TCHAR* Slot : {TEXT("icon_craft_q_"), TEXT("icon_craft_w_"), TEXT("icon_craft_e_")})
        {
            const FString Prefix(Slot);
            if (IconId.StartsWith(Prefix))
            {
                const FString Suffix = IconId.Mid(Prefix.Len());
                if (Suffix == TEXT("ground") || Suffix == TEXT("directional") || Suffix == TEXT("targeted") || Suffix == TEXT("self"))
                {
                    return TEXT("icon_craft_") + Suffix;
                }
            }
        }
        return IconId;
    }
}

FString LDUIIcons::PackageFor(const FString& IconId)
{
    return IconIdIsWellFormed(IconId) ? FString(Folder) / (TEXT("T_") + CanonicalIconId(IconId)) : FString();
}

FString LDUIIcons::ElementIcon(uint8 Element)
{
    switch (Element)
    {
    case 1: return TEXT("icon_element_fire");
    case 2: return TEXT("icon_element_water");
    case 3: return TEXT("icon_element_electric");
    case 4: return TEXT("icon_element_ice");
    case 5: return TEXT("icon_element_rot");
    default: return FString();
    }
}

FString LDUIIcons::DailyIcon(ELDDailyModifier Modifier)
{
    if (!LDPacing::DailyLive(Modifier)) { return FString(); }
    const FString Id(LDPacing::DailyId(Modifier));
    return Id.IsEmpty() ? FString() : TEXT("icon_") + Id;
}

bool LDUIIcons::IsPendingArt(const FString& IconId)
{
    (void)IconId;
    return false;
}

FString LDUIIcons::PaintedSkillIcon(uint8 TargetMode, uint8 Element)
{
    // Element: none, fire, water, electric, ice, rot.
    static const TCHAR* const Ground[6] = {TEXT("ICO_Void_Black_Hole_Eclipse"), TEXT("ICO_Fire_Meteor_Classic"), TEXT("ICO_Water_Tsunami_Moonlit"),
        TEXT("ICO_Lightning_Lightning_Strike_Storm"), TEXT("ICO_Water_Tsunami_Lagoon"), TEXT("ICO_Nature_Thorn_Explosion_Toxic")};
    static const TCHAR* const Self[6] = {TEXT("ICO_Holy_Holy_Nova_Radiant"), TEXT("ICO_Fire_Fiery_Impact_Classic"), TEXT("ICO_Holy_Healing_Aura_Radiant"),
        TEXT("ICO_Lightning_Lightning_Strike_Gilded"), TEXT("ICO_Holy_Holy_Nova_Seraph"), TEXT("ICO_Nature_Thorn_Explosion_Bloom")};
    static const TCHAR* const Flight[6] = {TEXT("ICO_Arcane_Arcane_Missiles_Arcane"), TEXT("ICO_Fire_Fireball_Classic"), TEXT("ICO_Arcane_Arcane_Missiles_Ethereal"),
        TEXT("ICO_Lightning_Chain_Lightning_Storm"), TEXT("ICO_Fire_Fireball_Azure"), TEXT("ICO_Nature_Thorn_Volley_Toxic")};
    static const TCHAR* const Targeted[6] = {TEXT("ICO_Earth_Boulder_Amethyst"), TEXT("ICO_Fire_Meteor_Impact_Classic"), TEXT("ICO_Earth_Boulder_Jade"),
        TEXT("ICO_Lightning_Lightning_Strike_Tempest"), TEXT("ICO_Earth_Boulder_Granite"), TEXT("ICO_Nature_Thorn_Volley_Bloom")};
    // ELDDemoTargetMode: Self, Unit, DirectionProjectile, DirectionDash, GroundPoint, DirectionCone, DirectionLine.
    const TCHAR* const* Row = TargetMode == 0 ? Self : TargetMode == 1 ? Targeted : TargetMode == 2 || TargetMode == 6 ? Flight
        : TargetMode == 4 ? Ground : nullptr;
    return Row ? FString(LocalArtPrefix) + Row[Element < 6 ? Element : 0] : FString();
}

UTexture2D* LDUIIcons::Find(const FString& IconId)
{
    if (IconId.StartsWith(LocalArtPrefix))
    {
        // The local store's painted icons: cached like the rest, quiet when the store is absent.
        static TMap<FString, TWeakObjectPtr<UTexture2D>> Painted;
        if (UTexture2D* Kept = Painted.FindRef(IconId).Get()) { return Kept; }
        const FString Name = IconId.RightChop(FCString::Strlen(LocalArtPrefix));
        const FString Package = FString(LocalArtFolder) / Name;
        UTexture2D* Texture = !Name.IsEmpty() && FPackageName::DoesPackageExist(Package)
            ? LoadObject<UTexture2D>(nullptr, *(Package + TEXT(".") + Name)) : nullptr;
        if (!Texture)
        {
            static bool bLogged = false;
            if (!bLogged)
            {
                bLogged = true;
                UE_LOG(LogLDUI, Display, TEXT("LD_UI_ICON_LOCAL_ONLY %s is not installed (Fab local store); crafted skills keep their tracked icons."), *Package);
            }
            return nullptr;
        }
        Painted.Add(IconId, Texture);
        Texture->AddToRoot();
        return Texture;
    }
    // Painted faces ask every frame: a found texture is remembered by id and kept loaded. A painted face holds no reference,
    // so a collected icon was loaded again synchronously in the middle of a match.
    static TMap<FString, TWeakObjectPtr<UTexture2D>> Known;
    if (const TWeakObjectPtr<UTexture2D>* Seen = Known.Find(IconId))
    {
        if (UTexture2D* Kept = Seen->Get()) { return Kept; }
    }
    const FString Package = PackageFor(IconId);
    UTexture2D* Texture = nullptr;
    if (!Package.IsEmpty())
    {
        const FString Path = Package + TEXT(".") + FPackageName::GetShortName(Package);
        Texture = FindObject<UTexture2D>(nullptr, *Path);
        if (!Texture && FPackageName::DoesPackageExist(Package)) { Texture = LoadObject<UTexture2D>(nullptr, *Path); }
    }
    if (!Texture)
    {
        static TSet<FString> Reported;
        bool bReported = false;
        Reported.Add(IconId, &bReported);
        // The crafted skills' delivery and build card icons have no art yet: they show the name's first character, warned once.
        const bool bPending = IsPendingArt(IconId);
        if (!bReported && bPending)
        {
            UE_LOG(LogLDUI, Warning, TEXT("LD_UI_ICON_PENDING '%s' has no art yet; the name's first character stands in."), *IconId);
        }
        else if (!bReported)
        {
            UE_LOG(LogLDUI, Error, TEXT("LD_UI_ICON_MISSING '%s' has no imported icon texture; run ImportDemoArt.ps1 -Mode ImportUI."), *IconId);
        }
    }
    else
    {
        Known.Add(IconId, Texture);
        Texture->AddToRoot();
    }
    return Texture;
}

bool LDUIIcons::Apply(UImage* Image, const FString& IconId, float CornerRadius, const FLinearColor& Tint)
{
    if (!Image) { return false; }
    UTexture2D* Texture = IconId.IsEmpty() ? nullptr : Find(IconId);
    if (!Texture)
    {
        Image->SetVisibility(ESlateVisibility::Collapsed);
        return false;
    }
    if (Image->GetBrush().GetResourceObject() != Texture || !Image->GetColorAndOpacity().Equals(Tint))
    {
        FSlateBrush Brush;
        Brush.SetResourceObject(Texture);
        Brush.ImageSize = FVector2D(Texture->GetSizeX(), Texture->GetSizeY());
        Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
        Brush.OutlineSettings = FSlateBrushOutlineSettings(CornerRadius);
        Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
        Image->SetBrush(Brush);
        Image->SetColorAndOpacity(Tint);
    }
    Image->SetVisibility(ESlateVisibility::HitTestInvisible);
    return true;
}
