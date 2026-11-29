#include "UI/LDUIIcons.h"
#include "Core/LDLog.h"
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
}

FString LDUIIcons::PackageFor(const FString& IconId)
{
    return IconIdIsWellFormed(IconId) ? FString(Folder) / (TEXT("T_") + IconId) : FString();
}

bool LDUIIcons::IsPendingArt(const FString& IconId)
{
    return IconId.StartsWith(TEXT("icon_craft_")) || IconId.StartsWith(TEXT("icon_build_")) || IconId.StartsWith(TEXT("icon_recipe_"))
        || IconId == TEXT("icon_card_overdraw");
}

UTexture2D* LDUIIcons::Find(const FString& IconId)
{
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
