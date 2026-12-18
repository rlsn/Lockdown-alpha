#include "World/LDObjectiveProps.h"
#include "Art/LDArtCatalog.h"
#include "Art/LDArtSubsystem.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/LDLog.h"
#include "Engine/StaticMesh.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UI/LDBroadcastStyle.h"
#include "World/LDFieldPacing.h"

UStaticMesh* LDObjectiveProps::FindMesh(const UObject& WorldContext, const TCHAR* Id, const TCHAR* Use)
{
    const FLDArtResolved* Art = ULDArtSubsystem::Get(&WorldContext);
    const FLDArtProp* Prop = Art ? Art->FindProp(FString(Id)) : nullptr;
    if (Prop && Prop->Mesh) { return Prop->Mesh.Get(); }
    // One line per prop per process: a missing prop is a pipeline state, not a per-frame event.
    static TSet<FString> Told;
    bool bAlready = false;
    Told.Add(FString(Id), &bAlready);
    if (!bAlready)
    {
        UE_LOG(LogLDContent, Display, TEXT("LD_OBJECTIVE_PROP_MISSING prop=%s reason=%s; %s keeps its previous look."), Id,
            Art ? TEXT("not_in_catalog") : TEXT("no_resolved_catalog"), Use);
    }
    return nullptr;
}

void LDObjectiveProps::MakePresentationOnly(UPrimitiveComponent& Component)
{
    Component.SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Component.SetCollisionResponseToAllChannels(ECR_Ignore);
    Component.SetGenerateOverlapEvents(false);
    Component.SetCanEverAffectNavigation(false);
    Component.SetCastShadow(false);
    Component.SetReceivesDecals(false);
}

UStaticMeshComponent* LDObjectiveProps::CreateFixture(AActor& Owner, FName Name)
{
    UStaticMeshComponent* Fixture = Owner.CreateDefaultSubobject<UStaticMeshComponent>(Name);
    Fixture->SetMobility(EComponentMobility::Movable);
    MakePresentationOnly(*Fixture);
    Fixture->SetVisibility(false);
    return Fixture;
}

UStaticMeshComponent* LDObjectiveProps::NewFixture(UObject& Outer, USceneComponent& Parent)
{
    UStaticMeshComponent* Fixture = NewObject<UStaticMeshComponent>(&Outer, NAME_None, RF_Transient);
    Fixture->SetMobility(EComponentMobility::Movable);
    MakePresentationOnly(*Fixture);
    Fixture->SetupAttachment(&Parent);
    Fixture->RegisterComponent();
    return Fixture;
}

bool LDObjectiveProps::Dress(UStaticMeshComponent& Component, UStaticMesh* Mesh)
{
    if (!Mesh) { return false; }
    if (Component.GetStaticMesh() != Mesh) { Component.SetStaticMesh(Mesh); }
    Component.EmptyOverrideMaterials();
    for (int32 Index = 0; Index < Component.GetNumMaterials(); ++Index) { Component.CreateDynamicMaterialInstance(Index); }
    return true;
}

void LDObjectiveProps::Paints(const UStaticMeshComponent& Component, TArray<UMaterialInstanceDynamic*>& Out)
{
    Out.Reset();
    for (int32 Index = 0; Index < Component.GetNumMaterials(); ++Index)
    {
        if (auto* Paint = Cast<UMaterialInstanceDynamic>(Component.GetMaterial(Index))) { Out.Add(Paint); }
    }
}

void LDObjectiveProps::SetGlow(const UStaticMeshComponent& Component, const FLinearColor& Emissive)
{
    TArray<UMaterialInstanceDynamic*> All;
    Paints(Component, All);
    for (UMaterialInstanceDynamic* Paint : All) { Paint->SetVectorParameterValue(ULDArtCatalog::FlashParameter, Emissive); }
}

bool LDObjectiveProps::IsTintSlotName(const FString& SlotName)
{
    return SlotName.Contains(TEXT("cloth")) || SlotName.Contains(TEXT("banner")) || SlotName.Contains(TEXT("tint"));
}

FVector LDObjectiveProps::FootprintPivot(const FBox& Bounds)
{
    if (!Bounds.IsValid) { return FVector::ZeroVector; }
    const FVector Centre = Bounds.GetCenter();
    return FVector(Centre.X, Centre.Y, Bounds.Min.Z);
}

FTransform LDObjectiveProps::OnFootprint(const FBox& Bounds, const FTransform& Placement)
{
    return FTransform(-FootprintPivot(Bounds)) * Placement;
}

FTransform LDObjectiveProps::EdgeFacingCentre(const FVector& CentreCm, double RadiusCm, const FVector& TowardCm)
{
    FVector2D Dir(TowardCm.X - CentreCm.X, TowardCm.Y - CentreCm.Y);
    Dir = Dir.IsNearlyZero() ? FVector2D(1., 0.) : Dir.GetSafeNormal();
    const double Reach = FMath::IsFinite(RadiusCm) ? FMath::Max(RadiusCm, 0.) : 0.;
    const FVector At = CentreCm + FVector(Dir.X, Dir.Y, 0.) * Reach;
    return FTransform(FRotator(0., FMath::RadiansToDegrees(FMath::Atan2(-Dir.Y, -Dir.X)), 0.), At);
}

int32 LDObjectiveProps::FenceSegmentCount(double RadiusCm, double SegmentCm)
{
    if (!FMath::IsFinite(RadiusCm) || RadiusCm <= 0. || !FMath::IsFinite(SegmentCm) || SegmentCm <= 1.) { return 0; }
    // A chord is shorter than its arc, so a ring of arcs no longer than SegmentCm has no chord longer than it either.
    const double Arcs = FMath::CeilToDouble(UE_DOUBLE_TWO_PI * RadiusCm / SegmentCm);
    return FMath::Clamp(int32(Arcs), FenceMinSegments, 512);
}

bool LDObjectiveProps::FenceSegments(double RadiusCm, double MeshLengthCm, bool bLengthAlongY, double HeightScale, TArray<FTransform>& Out)
{
    Out.Reset();
    const int32 Count = FenceSegmentCount(RadiusCm, MeshLengthCm);
    if (Count <= 0 || !FMath::IsFinite(HeightScale) || HeightScale <= 0.) { return false; }
    const double Step = UE_DOUBLE_TWO_PI / Count;
    // Each segment spans the chord between the circle's points at Index * Step and (Index + 1) * Step, so neighbours meet on
    // the approved circle and the ring closes without a gap or an overlap.
    const double Chord = 2. * RadiusCm * FMath::Sin(Step * .5);
    const double Mid = RadiusCm * FMath::Cos(Step * .5);
    const double Along = Chord / MeshLengthCm;
    const FVector Scale = bLengthAlongY ? FVector(1., Along, HeightScale) : FVector(Along, 1., HeightScale);
    Out.Reserve(Count);
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const double Angle = Step * (Index + .5);
        const double Yaw = FMath::RadiansToDegrees(Angle) + (bLengthAlongY ? 0. : 90.);
        Out.Add(FTransform(FRotator(0., Yaw, 0.), FVector(FMath::Cos(Angle) * Mid, FMath::Sin(Angle) * Mid, 0.), Scale));
    }
    return true;
}

FTransform LDObjectiveProps::EmblemHover(double Seconds)
{
    const double Lift = EmblemLiftCm + EmblemBobCm * FMath::Sin(UE_DOUBLE_TWO_PI * EmblemBobHz * Seconds);
    return FTransform(FRotator(0., FMath::Fmod(Seconds * EmblemSpinDegPerSec, 360.), 0.), FVector(0., 0., Lift));
}

float LDObjectiveProps::Pulse(double Seconds, double Hz)
{
    return float(.5 + .5 * FMath::Sin(UE_DOUBLE_TWO_PI * Hz * Seconds));
}

FLinearColor LDObjectiveProps::EmblemGlow(double Seconds)
{
    // The emblem's warm gold (LDBroadcast::Gold), swelling slowly so it reads lying in a crowd. HDR emissive.
    return LDBroadcast::Gold * (1.1f + 1.4f * Pulse(Seconds, .7));
}

LDObjectiveProps::ECarried LDObjectiveProps::CarriedBy(const FLDPublicMatchView& Public, const FGuid& Contender)
{
    if (!Contender.IsValid()) { return ECarried::None; }
    for (const FLDEmblemView& Emblem : Public.Emblems)
    {
        if (Emblem.Carrier == Contender) { return ECarried::Emblem; }
    }
    for (const FLDObjectiveView& Goal : Public.Objectives)
    {
        if (Goal.Kind == ELDObjectiveKind::Escort && Goal.Phase == ELDObjectivePhase::Open && Goal.Carrier == Contender) { return ECarried::EscortBox; }
    }
    return ECarried::None;
}

bool LDObjectiveProps::WearsCarried(ECarried Item, bool bOwnBody, bool bPresentedNow, bool bBodyShown)
{
    return Item != ECarried::None && bBodyShown && (bOwnBody || bPresentedNow);
}

FTransform LDObjectiveProps::BackMount(ECarried Item, const FBox& Bounds, double HalfHeightCm, double HeightCm)
{
    const FVector Size = Bounds.IsValid ? Bounds.GetSize() : FVector(1.);
    const double Longest = FMath::Max3(Size.X, Size.Y, Size.Z);
    const bool bBox = Item == ECarried::EscortBox;
    const double Scale = Longest > 1. ? (bBox ? CarriedBoxCm : CarriedEmblemCm) / Longest : 1.;
    // The thin horizontal side lies against the back: the mesh's X when it is the thinner one, else its Y turned onto X.
    const bool bThinX = Size.X <= Size.Y;
    const double Depth = (bThinX ? Size.X : Size.Y) * Scale;
    const double Bottom = bBox ? .36 : .46;
    const FVector At(-(BackClearanceCm + Depth * .5), 0., -HalfHeightCm + FMath::Max(HeightCm, 0.) * Bottom);
    // The can hangs slanted like a holstered spray; the box sits square.
    const FRotator Turn(0., bThinX ? 0. : 90., bBox ? 0. : 18.);
    return OnFootprint(Bounds, FTransform(Turn, At, FVector(Scale)));
}

FLinearColor LDObjectiveProps::FlagNeutral()
{
    return FLinearColor(.86f, .84f, .78f);
}

FLinearColor LDObjectiveProps::FlagTint(const FLDObjectiveView& Flag, const FLDLobbyView& Lobby)
{
    const FGuid Who = Flag.Sprayer.IsValid() ? Flag.Sprayer : Flag.Winner;
    if (!Who.IsValid()) { return FlagNeutral(); }
    for (int32 Seat = 0; Seat < Lobby.Members.Num() && Seat <= MAX_uint8; ++Seat)
    {
        if (Lobby.Members[Seat].ContenderId == Who) { return ULDHumanoidVisualComponent::ContenderTint(uint8(Seat)); }
    }
    return FlagNeutral();
}

LDObjectiveProps::ERead LDObjectiveProps::GateRead(const FLDPublicMatchView& Public)
{
    if (Public.Gates.Num() != 1) { return ERead::Idle; }
    for (const FLDEmblemView& Emblem : Public.Emblems)
    {
        if (!Emblem.Carrier.IsValid()) { continue; }
        if (Emblem.bDeliverHeld) { return ERead::Held; }
        if (Emblem.DeliverDueAtMs > 0) { return ERead::Running; }
    }
    return ERead::Idle;
}

LDObjectiveProps::ERead LDObjectiveProps::DockRead(const FLDObjectiveView& Escort)
{
    if (Escort.Kind != ELDObjectiveKind::Escort || Escort.Phase != ELDObjectivePhase::Open || !Escort.Carrier.IsValid()) { return ERead::Idle; }
    if (Escort.bDeliverHeld) { return ERead::Held; }
    return Escort.DeliverDueAtMs > 0 ? ERead::Running : ERead::Idle;
}

FLinearColor LDObjectiveProps::ReadGlow(ERead Read, double Seconds, const FLinearColor& RunningInk)
{
    switch (Read)
    {
    case ERead::Running: return RunningInk * (1.6f + 2.6f * Pulse(Seconds, 2.2));
    case ERead::Held: return LDBroadcast::LiveRed * (1.f + 1.2f * Pulse(Seconds, .9));
    default: return FLinearColor::Black;
    }
}

FLinearColor LDObjectiveProps::GateGlow(ERead Read, double Seconds, bool bMatchPoint, double FlashAge)
{
    const double Time = bMatchPoint ? Seconds * MatchPointBreathScale : Seconds;
    FLinearColor Glow = ReadGlow(Read, Time, LDBroadcast::Gold);
    if (bMatchPoint && Read == ERead::Idle) { Glow = LDBroadcast::Gold * (.4f + .9f * Pulse(Time, 1.2)); }
    if (FlashAge >= 0. && FlashAge < GateBurstSeconds)
    {
        Glow += LDBroadcast::Gold * (6.f * float(1. - FlashAge / GateBurstSeconds));
    }
    return Glow;
}

bool LDObjectiveProps::IsReadPushed(int64 SeenDueAtMs, int64 DueAtMs)
{
    return SeenDueAtMs > 0 && DueAtMs > 0 && SeenDueAtMs - DueAtMs > GateBurstLeadMs;
}

LDObjectiveProps::FCarryJostle LDObjectiveProps::CarryJostle(double Seconds, double SpeedCmPerSec, bool bOverheated, double JoltAge)
{
    FCarryJostle Out;
    const double Run = FMath::Clamp(SpeedCmPerSec / CarryRunCmPerSec, 0., 1.);
    if (Run > 0.)
    {
        // Two bounces a stride; the stride quickens with speed (about 2.6 strides a second at a full run).
        const double Stride = UE_DOUBLE_TWO_PI * (1.6 + 1.0 * Run) * Seconds;
        Out.ZCm = CarryBounceCm * Run * FMath::Abs(FMath::Sin(Stride));
        Out.PitchDeg = 3. * Run * FMath::Sin(Stride * 2.);
    }
    if (bOverheated)
    {
        Out.RollDeg += 1.6 * FMath::Sin(UE_DOUBLE_TWO_PI * 17. * Seconds);
        Out.ZCm += .6 * FMath::Sin(UE_DOUBLE_TWO_PI * 23. * Seconds);
    }
    if (JoltAge >= 0. && JoltAge < CarryJoltSeconds)
    {
        const double Fade = 1. - JoltAge / CarryJoltSeconds;
        Out.RollDeg += 18. * Fade * FMath::Cos(UE_DOUBLE_TWO_PI * 3. * JoltAge);
    }
    return Out;
}

FLinearColor LDObjectiveProps::CarriedGlow(double Seconds, bool bOverheated)
{
    return bOverheated ? LDBroadcast::LiveRed * (1.4f + 1.6f * Pulse(Seconds, 9.)) : EmblemGlow(Seconds) * .45f;
}

bool LDObjectiveProps::LockerOpened(const FLDLockerView& LastSeen, int64 FieldNowT)
{
    return FieldNowT < LastSeen.ClosesAtT;
}
