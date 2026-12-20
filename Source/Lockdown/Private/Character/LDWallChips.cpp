#include "Character/LDWallChips.h"
#include "Art/LDArtCatalog.h"
#include "Art/LDArtSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/App.h"

int32 LDWallChips::CountFor(float Hard, float EffectScale)
{
    if (!FMath::IsFinite(Hard) || !FMath::IsFinite(EffectScale) || EffectScale <= 0.f) { return 0; }
    const float Strength = FMath::Clamp(Hard, 0.f, 1.f);
    return FMath::Clamp(FMath::RoundToInt((5.f + 5.f * Strength) * FMath::Min(EffectScale, 1.f)), 1, MaxPerSlam);
}

int32 LDWallChips::PickSlot(TConstArrayView<FChip> Pool)
{
    int32 Oldest = INDEX_NONE;
    for (int32 Index = 0; Index < Pool.Num(); ++Index)
    {
        if (!Pool[Index].IsLive()) { return Index; }
        if (Oldest == INDEX_NONE || Pool[Index].Age > Pool[Oldest].Age) { Oldest = Index; }
    }
    return Oldest;
}

void LDWallChips::Launch(FChip& Chip, const FVector& From, const FVector& Off, float Hard, double FloorZ, uint8 Variant, FRandomStream& Random)
{
    const float Strength = FMath::IsFinite(Hard) ? FMath::Clamp(Hard, 0.f, 1.f) : 0.f;
    FVector Away = FVector(Off.X, Off.Y, 0.).GetSafeNormal();
    if (Away.IsNearlyZero()) { Away = FVector::ForwardVector; }
    // A fan off the face: up to 55 degrees either side of straight out, and up between a flat skip and a steep pop.
    const FVector Out = Away.RotateAngleAxis(Random.FRandRange(-55.f, 55.f), FVector::UpVector);
    const FVector Way = (Out + FVector(0., 0., Random.FRandRange(.3f, 1.1f))).GetSafeNormal();
    Chip.At = From;
    Chip.Velocity = Way * Random.FRandRange(260.f, 520.f) * (.7f + .5f * Strength);
    Chip.SpinAxis = Random.GetUnitVector();
    Chip.SpinDegreesPerSecond = float(Random.FRandRange(360.f, 1080.f));
    Chip.Turn = FQuat(Random.GetUnitVector(), Random.FRandRange(0.f, UE_TWO_PI));
    Chip.Scale = float(Random.FRandRange(ScaleMin, ScaleMax));
    Chip.FloorZ = FloorZ;
    Chip.Age = 0.f;
    Chip.Life = LifeSeconds * float(Random.FRandRange(.8f, 1.f));
    Chip.bResting = false;
    Chip.Variant = uint8(Variant % VariantCount);
}

bool LDWallChips::Step(FChip& Chip, float Seconds)
{
    if (!Chip.IsLive()) { return false; }
    const float Dt = FMath::IsFinite(Seconds) ? FMath::Clamp(Seconds, 0.f, .1f) : 0.f;
    if (!Chip.bResting)
    {
        Chip.Velocity.Z -= GravityCm * Dt;
        Chip.At += Chip.Velocity * Dt;
        Chip.Turn = FQuat(Chip.SpinAxis, FMath::DegreesToRadians(Chip.SpinDegreesPerSecond * Dt)) * Chip.Turn;
        const double Rest = Chip.FloorZ + RestLiftCm;
        if (Chip.At.Z <= Rest && Chip.Velocity.Z <= 0.)
        {
            Chip.At.Z = Rest;
            if (-Chip.Velocity.Z > SettleSpeedCm)
            {
                Chip.Velocity.Z = -Chip.Velocity.Z * Restitution;
                Chip.Velocity.X *= 1. - GroundFriction;
                Chip.Velocity.Y *= 1. - GroundFriction;
                Chip.SpinDegreesPerSecond *= .5f;
            }
            else
            {
                Chip.Velocity = FVector::ZeroVector;
                Chip.SpinDegreesPerSecond = 0.f;
                Chip.bResting = true;
            }
        }
    }
    Chip.Age += Dt;
    if (Chip.Age >= Chip.Life)
    {
        Chip.Life = 0.f;
        return false;
    }
    return true;
}

float LDWallChips::DrawnScale(const FChip& Chip)
{
    if (!Chip.IsLive()) { return 0.f; }
    return Chip.Scale * FMath::Clamp((Chip.Life - Chip.Age) / FadeSeconds, 0.f, 1.f);
}

bool ULDWallChipsSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    const UWorld* World = Cast<UWorld>(Outer);
    return World && !IsRunningDedicatedServer() && (World->WorldType == EWorldType::Game || World->WorldType == EWorldType::PIE)
        && Super::ShouldCreateSubsystem(Outer);
}

void ULDWallChipsSubsystem::Deinitialize()
{
    if (IsValid(Host)) { Host->Destroy(); }
    Host = nullptr;
    Pieces.Reset();
    Chips.Reset();
    Live = 0;
    Super::Deinitialize();
}

TStatId ULDWallChipsSubsystem::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(ULDWallChipsSubsystem, STATGROUP_Tickables);
}

int32 ULDWallChipsSubsystem::LiveChipCount() const
{
    return Live;
}

bool ULDWallChipsSubsystem::EnsurePool()
{
    if (IsValid(Host) && Pieces.Num() == LDWallChips::PoolSize) { return true; }
    UWorld* World = GetWorld();
    if (!World || !FApp::CanEverRender()) { return false; }
    FActorSpawnParameters Parameters;
    Parameters.ObjectFlags |= RF_Transient;
    Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Host = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Parameters);
    if (!Host) { return false; }
    Host->SetActorEnableCollision(false);
    Pieces.Reset(LDWallChips::PoolSize);
    Chips.SetNum(LDWallChips::PoolSize);
    for (int32 Slot = 0; Slot < LDWallChips::PoolSize; ++Slot)
    {
        auto* Piece = NewObject<UStaticMeshComponent>(Host, NAME_None, RF_Transient);
        Piece->SetMobility(EComponentMobility::Movable);
        Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Piece->SetGenerateOverlapEvents(false);
        Piece->SetCanEverAffectNavigation(false);
        Piece->SetCastShadow(false);
        Piece->bReceivesDecals = false;
        Piece->SetUsingAbsoluteLocation(true);
        Piece->SetUsingAbsoluteRotation(true);
        Piece->SetUsingAbsoluteScale(true);
        Piece->SetHiddenInGame(true);
        Piece->RegisterComponent();
        Pieces.Add(Piece);
        Chips[Slot] = LDWallChips::FChip();
    }
    Live = 0;
    return true;
}

void ULDWallChipsSubsystem::Hide(int32 Slot)
{
    if (UStaticMeshComponent* Piece = Pieces.IsValidIndex(Slot) ? Pieces[Slot].Get() : nullptr) { Piece->SetHiddenInGame(true); }
}

bool ULDWallChipsSubsystem::Burst(const FVector& Contact, const FVector& Off, float Hard, float EffectScale, double FloorZ)
{
    const int32 Count = LDWallChips::CountFor(Hard, EffectScale);
    if (Count <= 0 || Contact.ContainsNaN() || Off.ContainsNaN() || !FMath::IsFinite(FloorZ)) { return false; }
    // The chip meshes come with the art catalog (Scripts\ImportDemoArt.ps1 -Mode ImportProps); none yet: no chips.
    UStaticMesh* Meshes[LDWallChips::VariantCount] = {};
    int32 Found = 0;
    if (const FLDArtResolved* Art = ULDArtSubsystem::Get(this))
    {
        for (int32 Variant = 0; Variant < LDWallChips::VariantCount; ++Variant)
        {
            const FLDArtProp* Prop = Art->FindProp(LDWallChips::VariantIds[Variant]);
            if (Prop && Prop->Mesh) { Meshes[Found++] = Prop->Mesh.Get(); }
        }
    }
    if (Found == 0 || !EnsurePool()) { return false; }
    const FVector Away = FVector(Off.X, Off.Y, 0.).GetSafeNormal();
    const FVector Along = FVector::CrossProduct(FVector::UpVector, Away.IsNearlyZero() ? FVector::ForwardVector : Away);
    FRandomStream Random(int32(HashCombineFast(GetTypeHash(Contact), ++Bursts)));
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const int32 Slot = LDWallChips::PickSlot(Chips);
        UStaticMeshComponent* Piece = Pieces.IsValidIndex(Slot) ? Pieces[Slot].Get() : nullptr;
        if (!Piece) { continue; }
        if (!Chips[Slot].IsLive()) { ++Live; }
        // Out of the face round the body: across it, from the knees to the shoulders.
        const FVector From = FVector(Contact.X, Contact.Y, FloorZ) + Along * Random.FRandRange(-40.f, 40.f) + Away * 6.
            + FVector(0., 0., Random.FRandRange(40.f, 120.f));
        const int32 Variant = Random.RandHelper(Found);
        LDWallChips::Launch(Chips[Slot], From, Away, Hard, FloorZ, uint8(Variant), Random);
        if (Piece->GetStaticMesh() != Meshes[Variant]) { Piece->SetStaticMesh(Meshes[Variant]); }
        Piece->SetWorldTransform(FTransform(Chips[Slot].Turn, Chips[Slot].At, FVector(LDWallChips::DrawnScale(Chips[Slot]))));
        Piece->SetHiddenInGame(false);
    }
    return true;
}

void ULDWallChipsSubsystem::Tick(float DeltaTime)
{
    if (Live <= 0) { return; }
    for (int32 Slot = 0; Slot < Chips.Num(); ++Slot)
    {
        LDWallChips::FChip& Chip = Chips[Slot];
        if (!Chip.IsLive()) { continue; }
        if (!LDWallChips::Step(Chip, DeltaTime))
        {
            Hide(Slot);
            --Live;
            continue;
        }
        if (UStaticMeshComponent* Piece = Pieces.IsValidIndex(Slot) ? Pieces[Slot].Get() : nullptr)
        {
            Piece->SetWorldTransform(FTransform(Chip.Turn, Chip.At, FVector(LDWallChips::DrawnScale(Chip))));
        }
    }
}
