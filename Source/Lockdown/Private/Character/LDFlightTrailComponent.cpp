#include "Character/LDFlightTrailComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace LDFlightTrailDetail
{
    // The streak's ink (additive, over-bright): dust white, a return's violet.
    const FLinearColor Dust(2.2f, 2.3f, 2.5f), ReturnDust(1.8f, .5f, 3.2f);
    // SM_LDAimRibbon is 100 x 100 cm, centred on its origin, U along +X.
    constexpr float RibbonCm = 100.f;
    // The streak is a little wider than the chalk's own thickness: its edges fade to nothing.
    constexpr float StreakWidthScale = 1.6f;
}

float LDFlightTrail::SpacingCm(float SpeedCmPerSec)
{
    return FMath::Min(FMath::Max(SpeedCmPerSec, 0.f) * SpacingPerSpeed, MaxSpacingCm);
}

void LDFlightTrail::Layout(float SpeedCmPerSec, TArray<FPuff>& Out)
{
    Out.Reset();
    const float Spacing = SpacingCm(SpeedCmPerSec);
    if (Spacing < MinSpacingCm) { return; }
    for (int32 Index = 0; Index < PuffCount; ++Index)
    {
        const float Along = float(Index) / float(PuffCount - 1);
        FPuff& Puff = Out.AddDefaulted_GetRef();
        Puff.DiameterCm = FMath::Lerp(HeadDiameterCm, TailDiameterCm, Along);
        Puff.OffsetCm = Spacing * (float(Index) + .5f);
    }
}

ULDFlightTrailComponent::ULDFlightTrailComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    static ConstructorHelpers::FObjectFinder<UStaticMesh> RibbonMesh(TEXT("/Game/Lockdown/Art/VFX/Aim/SM_LDAimRibbon"));
    Streak = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TrailStreak"));
    Streak->SetStaticMesh(RibbonMesh.Object);
    Streak->SetupAttachment(this);
    Streak->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Streak->SetCanEverAffectNavigation(false);
    Streak->SetCastShadow(false);
    Streak->SetReceivesDecals(false);
    Streak->SetHiddenInGame(true);
}

void ULDFlightTrailComponent::OnRegister()
{
    Super::OnRegister();
    if (!GetWorld()) { return; }
    if (!Streak->IsRegistered()) { Streak->RegisterComponent(); }
    if (StreakPaint) { return; }
    UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Art/VFX/Aim/M_LDAimWall.M_LDAimWall"));
    if (!ensureMsgf(Material, TEXT("The aim wall material is missing; rerun Scripts/ImportAimDecal.ps1"))) { return; }
    StreakPaint = UMaterialInstanceDynamic::Create(Material, this);
    StreakPaint->SetScalarParameterValue(TEXT("Mode"), 1.f);
    // The flow runs back from the head (U 1, at the chalk) toward the tail.
    StreakPaint->SetScalarParameterValue(TEXT("Pan"), -2.f);
    StreakPaint->SetScalarParameterValue(TEXT("TileU"), 2.f);
    Streak->SetMaterial(0, StreakPaint);
    PaintStreak();
}

void ULDFlightTrailComponent::PaintStreak()
{
    using namespace LDFlightTrailDetail;
    if (StreakPaint) { StreakPaint->SetVectorParameterValue(TEXT("MainColor"), bReturning ? ReturnDust : Dust); }
}

void ULDFlightTrailComponent::SetReturning(bool bReturn)
{
    if (bReturning == bReturn) { return; }
    bReturning = bReturn;
    PaintStreak();
}

void ULDFlightTrailComponent::Restart(bool bRun)
{
    bHasLast = false;
    SpeedCmPerSec = 0;
    Shown = 0;
    ShownLengthCm = 0;
    Streak->SetHiddenInGame(true);
    SetComponentTickEnabled(bRun);
}

void ULDFlightTrailComponent::TickComponent(float Delta, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    using namespace LDFlightTrailDetail;
    Super::TickComponent(Delta, TickType, ThisTickFunction);
    const FVector Here = GetComponentLocation();
    if (bHasLast && Delta > 0.f)
    {
        const float Instant = FVector::Dist(Here, LastWorld) / Delta;
        SpeedCmPerSec = FMath::Lerp(SpeedCmPerSec, Instant, 1.f - FMath::Exp(-20.f * Delta));
    }
    LastWorld = Here;
    bHasLast = true;
    TArray<LDFlightTrail::FPuff> Layout;
    LDFlightTrail::Layout(SpeedCmPerSec, Layout);
    Shown = Layout.Num();
    ShownLengthCm = Layout.IsEmpty() ? 0.f : Layout.Last().OffsetCm + Layout.Last().DiameterCm * .5f;
    Streak->SetHiddenInGame(Layout.IsEmpty() || !StreakPaint);
    if (Layout.IsEmpty()) { return; }
    // One streak over the puffs' whole length, backward along the host's facing, as wide as the head puff.
    Streak->SetRelativeLocation(FVector(-ShownLengthCm * .5f, 0, 0));
    Streak->SetRelativeScale3D(FVector(ShownLengthCm / RibbonCm, Layout[0].DiameterCm * StreakWidthScale / RibbonCm, 1.f));
}
