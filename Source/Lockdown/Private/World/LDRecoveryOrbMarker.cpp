#include "World/LDRecoveryOrbMarker.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
    const FName CrossComponent(TEXT("HealthCross"));
    const FName CrossColorParameter(TEXT("CrossColor"));
    const FName CrossGlowParameter(TEXT("CrossGlow"));
}

ALDRecoveryOrbMarker::ALDRecoveryOrbMarker()
{
    PrimaryActorTick.bCanEverTick = false;
    SetCanBeDamaged(false);
    SetActorEnableCollision(false);
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Presentation")));
}

FSoftObjectPath ALDRecoveryOrbMarker::PresentationPath()
{
    return FSoftObjectPath(TEXT("/Game/Lockdown/Art/Pickups/BP_HealthPack.BP_HealthPack_C"));
}

TSubclassOf<ALDRecoveryOrbMarker> ALDRecoveryOrbMarker::PresentationClass()
{
    const TSoftClassPtr<ALDRecoveryOrbMarker> Class(PresentationPath());
    return Class.LoadSynchronous();
}

bool ALDRecoveryOrbMarker::Build(const FVector& CenterCm, ELDFieldPickupKind InKind, uint64 InSerial, uint32 InGeneration, FString& Error)
{
    if (!InSerial || !InGeneration || CenterCm.ContainsNaN() || uint8(InKind) > uint8(ELDFieldPickupKind::PointOrb))
    {
        Error = TEXT("The pickup presentation needs an authorized pickup of a known kind, a valid location and a match generation.");
        return false;
    }
    Kind = InKind;
    if (Kind != ELDFieldPickupKind::Recovery && !Tint(Error)) { return false; }
    Serial = InSerial;
    Generation = InGeneration;
    SetActorLocation(CenterCm);
    Error.Reset();
    return true;
}

bool ALDRecoveryOrbMarker::Tint(FString& Error)
{
    UStaticMeshComponent* Cross = nullptr;
    for (UActorComponent* Component : GetComponents())
    {
        if (Component && Component->GetFName() == CrossComponent) { Cross = Cast<UStaticMeshComponent>(Component); break; }
    }
    UMaterialInstanceDynamic* Material = Cross ? Cross->CreateAndSetMaterialInstanceDynamic(0) : nullptr;
    FLinearColor Probe;
    if (!Material || !Material->GetVectorParameterValue(FMaterialParameterInfo(CrossColorParameter), Probe)
        || !Material->GetVectorParameterValue(FMaterialParameterInfo(CrossGlowParameter), Probe))
    {
        Error = FString::Printf(TEXT("%s needs a %s static mesh whose material has the %s and %s parameters to show a rune."),
            *GetClass()->GetName(), *CrossComponent.ToString(), *CrossColorParameter.ToString(), *CrossGlowParameter.ToString());
        return false;
    }
    const FLinearColor Color = Kind == ELDFieldPickupKind::PointOrb ? PointOrbColor
        : Kind == ELDFieldPickupKind::Speed ? SpeedColor
        : Kind == ELDFieldPickupKind::Damage ? DamageColor
        : Kind == ELDFieldPickupKind::Shield ? ShieldColor
        : Kind == ELDFieldPickupKind::Stealth ? StealthColor
        : ArcaneColor;
    Material->SetVectorParameterValue(CrossColorParameter, Color);
    Material->SetVectorParameterValue(CrossGlowParameter, FLinearColor(Color.R * GlowScale, Color.G * GlowScale, Color.B * GlowScale, 1.f));
    return true;
}
