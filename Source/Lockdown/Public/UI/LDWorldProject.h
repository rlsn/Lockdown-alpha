#pragma once
#include "CoreMinimal.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Rendering/DrawElements.h"
#include "SceneView.h"

namespace LDWorldIndicatorStyle
{
    inline constexpr float StrokeScale = 2.f;

    inline FLinearColor Ink(const FLinearColor& Color)
    {
        FLinearColor HSV = Color.LinearRGBToHSV();
        HSV.G = FMath::Min(1.f, HSV.G * 1.25f);
        return HSV.HSVToLinearRGB().CopyWithNewOpacity(Color.A);
    }

    // VFX.md §1 aim and cast indicators read like a banded distance-field edge (the multi-layer SDF stroke RTMSDF-style
    // decals draw) on sunlit asphalt: a soft low-contrast halo of the ink, a thin dark backing hugging the line (never a heavy
    // black outline), and a sharp bright core.
    inline constexpr float HaloScale = 2.3f, HaloAlpha = .2f;
    inline constexpr float BackingPad = 1.4f, BackingAlpha = .5f;
    inline constexpr float CoreLift = .14f;
    inline const FLinearColor Backing(.025f, .032f, .047f, 1.f);

    inline FLinearColor CoreInk(const FLinearColor& Color)
    {
        const FLinearColor Base = Ink(Color);
        return FMath::Lerp(Base, FLinearColor::White, CoreLift).CopyWithNewOpacity(Color.A);
    }

    // The three bands of one projected polyline: halo and backing on Layer, the core above them on Layer + 1.
    template <typename PointArray>
    void BandedLines(FSlateWindowElementList& Elements, int32 Layer, const FPaintGeometry& Paint, const PointArray& Points,
        const FLinearColor& Color, float Thickness)
    {
        if (Points.Num() < 2 || Color.A <= 0.f) { return; }
        const float Core = Thickness * StrokeScale;
        FSlateDrawElement::MakeLines(Elements, Layer, Paint, Points, ESlateDrawEffect::None,
            Ink(Color).CopyWithNewOpacity(Color.A * HaloAlpha), true, Core * HaloScale);
        FSlateDrawElement::MakeLines(Elements, Layer, Paint, Points, ESlateDrawEffect::None,
            Backing.CopyWithNewOpacity(Color.A * BackingAlpha), true, Core + BackingPad * StrokeScale);
        FSlateDrawElement::MakeLines(Elements, Layer + 1, Paint, Points, ESlateDrawEffect::None, CoreInk(Color), true, Core);
    }

    // An ordinary ground line that is no aim indicator (a goal arrow, a rim warning, a sweet-spot tick): its own thickness, a
    // one-pixel dark backing under it and no halo, so it never reads as heavy as the aim marks.
    template <typename PointArray>
    void PlainLines(FSlateWindowElementList& Elements, int32 Layer, const FPaintGeometry& Paint, const PointArray& Points,
        const FLinearColor& Color, float Thickness)
    {
        if (Points.Num() < 2 || Color.A <= 0.f) { return; }
        FSlateDrawElement::MakeLines(Elements, Layer, Paint, Points, ESlateDrawEffect::None,
            Backing.CopyWithNewOpacity(Color.A * BackingAlpha * .7f), true, Thickness + 1.f);
        FSlateDrawElement::MakeLines(Elements, Layer + 1, Paint, Points, ESlateDrawEffect::None, Ink(Color), true, Thickness);
    }
}

// World to screen for a paint pass that projects many points: the same pixels as
// APlayerController::ProjectWorldLocationToScreen, with the player's view projection read once instead of once per point.
// Made and used inside one paint; it holds no reference to the controller.
struct FLDWorldProjector
{
    explicit FLDWorldProjector(const APlayerController* PC)
    {
        const ULocalPlayer* Player=PC?PC->GetLocalPlayer():nullptr;
        FSceneViewProjectionData Data;
        if(Player&&Player->ViewportClient&&Player->GetProjectionData(Player->ViewportClient->Viewport,Data))
        {
            ViewProjection=Data.ComputeViewProjectionMatrix();
            Rect=Data.GetConstrainedViewRect();
            bValid=true;
        }
    }
    bool Project(const FVector& World,FVector2D& Screen) const
    {
        if(!bValid){Screen=FVector2D::ZeroVector;return false;}
        return FSceneView::ProjectWorldToScreen(World,Rect,ViewProjection,Screen);
    }
private:
    FMatrix ViewProjection=FMatrix::Identity;
    FIntRect Rect;
    bool bValid=false;
};
