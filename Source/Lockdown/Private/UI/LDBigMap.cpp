#include "UI/LDBigMap.h"
#include "Audio/LDAudioTypes.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Framework/LDPlayerController.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDHUD.h"
#include "UI/LDMinimap.h"
#include "UI/LDUIPaint.h"
#include "UI/LDWidgets.h"

namespace LDBigMapLayout
{
// The map's own units and how much the panel enlarges them: marks, names and figures grow with it.
constexpr float MapUnits=430.f;
constexpr float Enlarge=1.5f;
constexpr float Pad=12.f;
}

float LDBigMapMotion::Advance(float Progress,bool bHeld,float DeltaSeconds)
{
    const float Delta=FMath::IsFinite(DeltaSeconds)?FMath::Max(DeltaSeconds,0.f):0.f;
    return FMath::Clamp(Progress+(bHeld?Delta/float(OpenSeconds):-Delta/float(CloseSeconds)),0.f,1.f);
}

LDBigMapMotion::FPose LDBigMapMotion::PoseAt(float Progress,const FVector2D& Corner)
{
    const float At=FMath::Clamp(Progress,0.f,1.f);
    const float Eased=1.f-FMath::Cube(1.f-At);
    FPose Out;
    Out.Scale=FMath::Lerp(SmallScale,1.f,Eased);
    Out.Offset=Corner*double(1.f-Eased);
    return Out;
}

TSharedRef<SWidget> ULDBigMap::RebuildWidget()
{
    if(WidgetTree&&!WidgetTree->RootWidget)
    {
        using namespace LDBigMapLayout;
        auto* Canvas=WidgetTree->ConstructWidget<UCanvasPanel>();
        Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        WidgetTree->RootWidget=Canvas;
        Map=CreateWidget<ULDMinimap>(GetOwningPlayer());
        Map->SetEnlarged();
        auto* Units=WidgetTree->ConstructWidget<USizeBox>();Units->SetWidthOverride(MapUnits);Units->SetHeightOverride(MapUnits);Units->SetContent(Map);
        auto* Larger=WidgetTree->ConstructWidget<UScaleBox>();Larger->SetStretch(EStretch::UserSpecified);Larger->SetUserSpecifiedScale(Enlarge);Larger->SetContent(Units);
        auto* Plate=WidgetTree->ConstructWidget<ULDPaintLayer>();
        Plate->SetVisibility(ESlateVisibility::HitTestInvisible);
        Plate->Painter=[](const LDUIPaint::FContext& Paint)
        {
            const FBox2D Box(FVector2D::ZeroVector,FVector2D(Paint.Geometry.GetLocalSize()));
            Paint.Halo(Paint.Layer,LDUIPaint::EShape::Rounded,Box,8.f,FLinearColor::Black.CopyWithNewOpacity(.55f),30.f,FVector2D(0.,12.));
            Paint.Shape(Paint.Layer+1,LDUIPaint::EShape::Rounded,Box,8.f,LDUIPaint::FFill::Solid(LDBroadcast::Ink.CopyWithNewOpacity(.86f)));
            Paint.Edge(Paint.Layer+2,LDUIPaint::EShape::Rounded,Box,8.f,LDBroadcast::White.CopyWithNewOpacity(.16f),1.5f);
        };
        auto* Stack=WidgetTree->ConstructWidget<UOverlay>();
        UOverlaySlot* PlateSlot=Stack->AddChildToOverlay(Plate);
        PlateSlot->SetHorizontalAlignment(HAlign_Fill);PlateSlot->SetVerticalAlignment(VAlign_Fill);
        UOverlaySlot* MapSlot=Stack->AddChildToOverlay(Larger);
        MapSlot->SetHorizontalAlignment(HAlign_Center);MapSlot->SetVerticalAlignment(VAlign_Center);
        Panel=WidgetTree->ConstructWidget<USizeBox>();
        Panel->SetWidthOverride(MapUnits*Enlarge+Pad*2.f);Panel->SetHeightOverride(MapUnits*Enlarge+Pad*2.f);
        Panel->SetContent(Stack);
        // Only the panel comes and goes; the page around it stays arranged and lets everything through.
        Panel->SetVisibility(ESlateVisibility::Collapsed);
        SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        Panel->SetRenderTransformPivot(FVector2D(.5,.5));
        UCanvasPanelSlot* PanelSlot=Canvas->AddChildToCanvas(Panel);
        PanelSlot->SetAnchors(FAnchors(.5f,.5f));PanelSlot->SetAlignment(FVector2D(.5,.5));
        PanelSlot->SetPosition(FVector2D::ZeroVector);PanelSlot->SetAutoSize(true);
    }
    return Super::RebuildWidget();
}

void ULDBigMap::Step(bool bHeld,float DeltaSeconds)
{
    if(!Map||!Panel||bFrozen){return;}
    // The artwork is captured once, a moment after the world is on screen and before the key is first held.
    constexpr int32 PrepareFrames=90;
    if(PrepareWait<PrepareFrames&&++PrepareWait==PrepareFrames){Map->Prepare();}
    if(bHeld!=bWasHeld)
    {
        if(bHeld){Map->Prepare();}else{Map->EndGesture();}
        LDWidgets::PlayCue(this,bHeld?ELDAudioCue::UIMenuOpen:ELDAudioCue::UIWorkshopClose);
        bWasHeld=bHeld;
    }
    Progress=LDBigMapMotion::Advance(Progress,bHeld,DeltaSeconds);
    const ESlateVisibility Wanted=Progress<=0.f?ESlateVisibility::Collapsed:bHeld?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::HitTestInvisible;
    if(Panel->GetVisibility()!=Wanted){Panel->SetVisibility(Wanted);}
    if(Progress<=0.f){return;}
    // From the minimap's own place, wherever the interface size puts it.
    const FGeometry& Screen=GetCachedGeometry();
    const FVector2D Size(Screen.GetLocalSize());
    FVector2D Corner(-.5*Size.X+140.,.5*Size.Y-140.);
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(const ULDMinimap* Small=PC&&PC->HUDUI?PC->HUDUI->Minimap.Get():nullptr;Small&&Size.X>0.&&Small->GetCachedGeometry().GetLocalSize().X>0.f)
    {
        const FGeometry& Place=Small->GetCachedGeometry();
        Corner=FVector2D(Screen.AbsoluteToLocal(Place.LocalToAbsolute(FVector2D(Place.GetLocalSize())*.5)))-Size*.5;
    }
    const LDBigMapMotion::FPose Pose=LDBigMapMotion::PoseAt(Progress,Corner);
    Panel->SetRenderScale(FVector2D(Pose.Scale,Pose.Scale));
    Panel->SetRenderTranslation(Pose.Offset);
}

bool ULDBigMap::IsHit(const FVector2D& Absolute) const
{
    if(!bWasHeld||!Panel||Progress<=0.f){return false;}
    return (Map&&Map->IsDragging())||Panel->GetCachedGeometry().IsUnderLocation(Absolute);
}

void ULDBigMap::FreezeForWorldTeardown()
{
    bFrozen=true;
    if(Map){Map->FreezeForWorldTeardown();}
    SetVisibility(ESlateVisibility::Collapsed);
}
