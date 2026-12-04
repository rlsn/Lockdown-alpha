#include "Combat/LDCombatBagBlocker.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Region/LDMapRegistry.h"

namespace LDCombatBagBlockerDetail
{
    // A wall foot looks this far up and down for its ground: a step or a slope, never another level.
    constexpr double GroundUpCm = 150., GroundDownCm = 250.;

    void Configure(UBoxComponent& Part)
    {
        Part.SetCollisionObjectType(ECC_WorldDynamic);
        Part.SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Part.SetCollisionResponseToAllChannels(ECR_Ignore);
        Part.SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
        Part.SetCanEverAffectNavigation(false);
        Part.SetGenerateOverlapEvents(false);
        Part.SetHiddenInGame(true);
    }
}

bool FLDCreationFootprint::Holds(const FVector& Foot, double MarginCm) const
{
    const FVector2D Off(Foot.X - Centre.X, Foot.Y - Centre.Y);
    const FVector2D Across(-Along.Y, Along.X);
    const double AlongCm = FVector2D::DotProduct(Off, Along);
    if (FMath::Abs(AlongCm) > HalfLengthCm + MarginCm || FMath::Abs(FVector2D::DotProduct(Off, Across)) > HalfWidthCm + MarginCm) { return false; }
    if (FeetZ.Num() > 0)
    {
        const int32 Index = FMath::Clamp(FMath::FloorToInt32((AlongCm + HalfLengthCm) / (HalfLengthCm * 2.) * FeetZ.Num()), 0, FeetZ.Num() - 1);
        return FMath::Abs(Foot.Z - FeetZ[Index]) <= LDCombatBagBlockerDetail::GroundDownCm;
    }
    return FMath::Abs(Foot.Z - Centre.Z) <= LDCombatBagBlockerDetail::GroundDownCm + HalfLengthCm * .6;
}

int32 LDCreationGround::SegmentsFor(double HalfLengthCm)
{
    return FMath::Clamp(FMath::CeilToInt32(HalfLengthCm * 2. / SegmentCm), 1, 24);
}

bool LDCreationGround::GroundNear(const UWorld& World, const FVector& Point, FVector& OutGround)
{
    const ULDMapRegistry* Registry = World.GetSubsystem<ULDMapRegistry>();
    FHitResult Hit;
    if (!Registry || !Registry->TraceGround(Point + FVector(0, 0, LDCombatBagBlockerDetail::GroundUpCm),
        Point - FVector(0, 0, LDCombatBagBlockerDetail::GroundDownCm), Hit)) { return false; }
    OutGround = Hit.ImpactPoint;
    return true;
}

void LDCreationGround::LineFeet(const UWorld& World, const FVector& Centre, const FVector2D& Along, double HalfLengthCm, int32 Segments,
    TArray<FVector>& OutFeet)
{
    const int32 Count = FMath::Max(Segments, 1);
    const FVector Way = FVector(Along.X, Along.Y, 0.).GetSafeNormal();
    const double Part = HalfLengthCm * 2. / Count;
    OutFeet.SetNum(Count);
    const auto Place = [&](int32 Index, double NearZ)
    {
        const FVector At = FVector(Centre.X, Centre.Y, NearZ) + Way * (-HalfLengthCm + Part * (Index + .5));
        FVector Ground;
        OutFeet[Index] = GroundNear(World, At, Ground) ? Ground : At;
    };
    const int32 Middle = Count / 2;
    Place(Middle, Centre.Z);
    for (int32 Index = Middle + 1; Index < Count; ++Index) { Place(Index, OutFeet[Index - 1].Z); }
    for (int32 Index = Middle - 1; Index >= 0; --Index) { Place(Index, OutFeet[Index + 1].Z); }
}

ALDCombatBagBlocker::ALDCombatBagBlocker()
{
    PrimaryActorTick.bCanEverTick = false;
    bReplicates = false;
    SetHidden(true);
    Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
    RootComponent = Box;
    LDCombatBagBlockerDetail::Configure(*Box);
}

void ALDCombatBagBlocker::Shape(const FVector& Foot, const FVector2D& Heading, double HalfLengthCm, double HalfWidthCm, double Height,
    bool bFollowGround)
{
    const FVector2D Along = Heading.IsNearlyZero() ? FVector2D(1, 0) : Heading.GetSafeNormal();
    Print.Centre = Foot;
    Print.Along = Along;
    Print.HalfLengthCm = FMath::Max(HalfLengthCm, 1.);
    Print.HalfWidthCm = FMath::Max(HalfWidthCm, 1.);
    TArray<FVector> Feet;
    const UWorld* World = GetWorld();
    if (bFollowGround && World)
    {
        LDCreationGround::LineFeet(*World, Foot, Along, Print.HalfLengthCm, LDCreationGround::SegmentsFor(Print.HalfLengthCm), Feet);
    }
    else { Feet.Add(Foot); }
    Print.FeetZ.Reset();
    if (bFollowGround) { for (const FVector& Each : Feet) { Print.FeetZ.Add(Each.Z); } }
    const double Sink = bFollowGround ? SinkCm : 0.;
    // Neighbouring segments overlap a little, so a body never slips between two of them on a slope.
    const double Half = Print.HalfLengthCm / Feet.Num() + (Feet.Num() > 1 ? 4. : 0.);
    const FRotator Turn(0, FMath::RadiansToDegrees(FMath::Atan2(Along.Y, Along.X)), 0);
    while (Segments.Num() < Feet.Num() - 1)
    {
        UBoxComponent* Part = NewObject<UBoxComponent>(this, NAME_None, RF_Transient);
        LDCombatBagBlockerDetail::Configure(*Part);
        Part->SetupAttachment(Box);
        Part->SetAbsolute(true, true, true);
        Part->RegisterComponent();
        Segments.Add(Part);
    }
    while (Segments.Num() > Feet.Num() - 1)
    {
        if (UBoxComponent* Part = Segments.Pop()) { Part->DestroyComponent(); }
    }
    for (int32 Index = 0; Index < Feet.Num(); ++Index)
    {
        UBoxComponent* Part = Index == 0 ? Box.Get() : Segments[Index - 1].Get();
        if (!Part) { continue; }
        Part->SetBoxExtent(FVector(Half, Print.HalfWidthCm, (Height + Sink) * .5));
        Part->SetWorldLocationAndRotation(Feet[Index] + FVector(0, 0, (Height - Sink) * .5), Turn);
    }
}
