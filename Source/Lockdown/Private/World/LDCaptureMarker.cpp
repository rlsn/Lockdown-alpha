#include "World/LDCaptureMarker.h"
#include "Character/LDImpactFx.h"
#include "Vision/LDViewTypes.h"
#include "World/LDFieldEscort.h"
#include "World/LDFieldPacing.h"
#include "World/LDObjectiveProps.h"
#include "NiagaraComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    // Presentation-only ring dimensions; they do not change the approved capture radius or any rule. The ring is laid inside
    // its radius (P1-C): its painted outer edge is the approved circle itself.
    constexpr int32 LDCaptureMarkerSegments = 48;
    constexpr double LDCaptureMarkerWidthCm = 24.;
    constexpr double LDCaptureMarkerHeightCm = 2.;
    constexpr double LDCaptureMarkerLiftCm = .3;
    constexpr double LDCaptureMarkerJointOverlap = 1.04;
    // The engine cube's half extent (cm) the chords scale from.
    constexpr double LDCaptureMarkerCubeHalfCm = 50.;
    // P3-C: the contested base's tracks are thin and low; the runway's strokes and the fence's posts and rail.
    constexpr double LDCaptureMarkerBaseHeightCm = 1.;
    constexpr double LDCaptureMarkerRunwayEdgeCm = 6.;
    constexpr double LDCaptureMarkerRunwayChevronCm = 10.;
    constexpr double LDCaptureMarkerRunwayLiftCm = 1.5;
    constexpr double LDCaptureMarkerFencePostCm = 4.;
    constexpr double LDCaptureMarkerFenceRailCm = 3.;
    constexpr double LDCaptureMarkerFenceSpacingCm = 45.;

    // Chords of a closed band of WidthCm inside RadiusCm (its painted outer edge RadiusCm), HeightCm tall, lifted LiftCm.
    bool LDCaptureMarkerChords(double RadiusCm, double WidthCm, double HeightCm, double LiftCm, TArray<FTransform>& Out)
    {
        if (!FMath::IsFinite(RadiusCm) || RadiusCm <= WidthCm) { return false; }
        // Each chord's outer face ends on the approved circle (its joints overlap slightly so the line reads as closed), so no
        // painted point lies outside RadiusCm and the band runs inward from it (its centre line about RadiusCm - width / 2).
        const double Step = UE_DOUBLE_TWO_PI / LDCaptureMarkerSegments;
        const double HalfLength = RadiusCm * FMath::Sin(Step * .5) * LDCaptureMarkerJointOverlap;
        const double Outer = FMath::Sqrt(FMath::Max(0., RadiusCm * RadiusCm - HalfLength * HalfLength));
        const double Mid = Outer - WidthCm * .5;
        const FVector Scale(HalfLength * 2. / (2. * LDCaptureMarkerCubeHalfCm), WidthCm / (2. * LDCaptureMarkerCubeHalfCm),
            HeightCm / (2. * LDCaptureMarkerCubeHalfCm));
        Out.Reserve(Out.Num() + LDCaptureMarkerSegments);
        for (int32 Index = 0; Index < LDCaptureMarkerSegments; ++Index)
        {
            const double Angle = Step * (Index + .5);
            const FVector Local(FMath::Cos(Angle) * Mid, FMath::Sin(Angle) * Mid, LiftCm + HeightCm * .5);
            Out.Add(FTransform(FRotator(0., FMath::RadiansToDegrees(Angle) + 90., 0.), Local, Scale));
        }
        return true;
    }
}

bool LDGroundRing::ChordTransforms(double RadiusCm, TArray<FTransform>& Out)
{
    Out.Reset();
    return LDCaptureMarkerChords(RadiusCm, LDCaptureMarkerWidthCm, LDCaptureMarkerHeightCm, LDCaptureMarkerLiftCm, Out);
}

LDGroundRing::EGrammar LDGroundRing::GrammarOfKey(uint32 Key)
{
    const uint32 Class = Key & 0xF0000000u;
    if (Class == 0xB0000000u && (Key & 0x0FFF0000u) == 0) { return EGrammar::Runway; }
    if (Class == 0xD0000000u) { return EGrammar::Plain; }
    return EGrammar::Contested;
}

FLinearColor LDGroundRing::ContestedGold() { return FLinearColor(FColor(0xFF, 0xD2, 0x3D)); }
FLinearColor LDGroundRing::RunwayTeal() { return FLinearColor(FColor(0x2D, 0xD4, 0xBF)); }
FLinearColor LDGroundRing::SkirtRed() { return FLinearColor(FColor(0xE8, 0x00, 0x2E)); }

bool LDGroundRing::BaseTrackTransforms(double RadiusCm, TArray<FTransform>& Out)
{
    Out.Reset();
    const double Inner = RadiusCm - BaseTrackWidthCm - BaseTrackGapCm;
    return LDCaptureMarkerChords(RadiusCm, BaseTrackWidthCm, LDCaptureMarkerBaseHeightCm, BaseLiftCm, Out)
        && LDCaptureMarkerChords(Inner, BaseTrackWidthCm, LDCaptureMarkerBaseHeightCm, BaseLiftCm, Out);
}

FTransform LDGroundRing::StrokeTransform(const FVector& A, const FVector& B, double WidthCm, double HeightCm, double LiftCm)
{
    const FVector Flat(B.X - A.X, B.Y - A.Y, 0.);
    const double Length = FMath::Max(Flat.Size(), 1.);
    const FVector Mid((A.X + B.X) * .5, (A.Y + B.Y) * .5, LiftCm + HeightCm * .5);
    return FTransform(FRotator(0., FMath::RadiansToDegrees(FMath::Atan2(Flat.Y, Flat.X)), 0.), Mid,
        FVector(Length / (2. * LDCaptureMarkerCubeHalfCm), WidthCm / (2. * LDCaptureMarkerCubeHalfCm), HeightCm / (2. * LDCaptureMarkerCubeHalfCm)));
}

FVector2D LDGroundRing::RunwayForward(const FVector& PadCm, const FVector& TurfCm, TConstArrayView<FVector> GatesCm)
{
    const FVector2D Pad(PadCm), Turf(TurfCm);
    double Best = TNumericLimits<double>::Max();
    TOptional<FVector2D> Goal;
    for (const FVector& Gate : GatesCm)
    {
        const FVector2D At(Gate);
        if (FVector2D::Distance(Pad, At) <= 1.) { continue; }
        const double Detour = FVector2D::Distance(Turf, Pad) + FVector2D::Distance(Pad, At) - FVector2D::Distance(Turf, At);
        if (Detour < Best) { Best = Detour; Goal = At; }
    }
    FVector2D Along = Goal.IsSet() ? Goal.GetValue() - Pad : Pad - Turf;
    if (Along.IsNearlyZero()) { Along = Pad - Turf; }
    return Along.IsNearlyZero() ? FVector2D(1., 0.) : Along.GetSafeNormal();
}

FVector LDGroundRing::RunwayAlong(const FVector& PadCm, const FLDShowdownView& Final, const FVector& TurfCm, TConstArrayView<FVector> GatesCm)
{
    for (int32 Index = 0; Index < Final.BoostPadsCm.Num(); ++Index)
    {
        if (!Final.BoostPadForwards.IsValidIndex(Index) || FVector::Dist2D(Final.BoostPadsCm[Index], PadCm) > 1.) { continue; }
        const FVector& Seated = Final.BoostPadForwards[Index];
        if (!Seated.ContainsNaN() && !FVector2D(Seated).IsNearlyZero()) { return Seated.GetSafeNormal(); }
    }
    return FVector(RunwayForward(PadCm, TurfCm, GatesCm), 0.);
}

const TCHAR* LDGroundRing::RunwayDecalMaterialPath()
{
    return TEXT("/Game/__AoeVFX/_GenericSource/Material/MI/MI_Vfx_Decal_Simple_Circle4.MI_Vfx_Decal_Simple_Circle4");
}

const TCHAR* LDGroundRing::RunwayChevronTexturePath()
{
    return TEXT("/Game/_LevelUpSpawn/_GenericSource/Texture/T_Vfx_Mark_Arrow01.T_Vfx_Mark_Arrow01");
}

FLinearColor LDGroundRing::RunwayGold() { return FLinearColor(FColor(0xE8, 0xB0, 0x4A)); }

FRotator LDGroundRing::RunwayDecalRotation(const FVector& Along)
{
    FVector Forward = Along.ContainsNaN() ? FVector::ZeroVector : Along.GetSafeNormal();
    if (FVector2D(Forward).IsNearlyZero()) { Forward = FVector::ForwardVector; }
    const FVector Side = FVector(-Forward.Y, Forward.X, 0.).GetSafeNormal();
    FVector Up = FVector::CrossProduct(Forward, Side).GetSafeNormal();
    if (Up.Z < 0.) { Up = -Up; }
    return FRotationMatrix::MakeFromXY(-Up, -Forward).Rotator();
}

FVector LDGroundRing::RunwayDecalSize(double RadiusCm)
{
    return FVector(RunwayDecalDepthCm, LDFieldEscort::PadHalfLengthOfRadius * RadiusCm, LDFieldEscort::PadHalfWidthOfRadius * RadiusCm);
}

UMaterialInstanceDynamic* LDGroundRing::RunwayDecalPaint(UObject& Outer, const FLinearColor& Ink, const FLinearColor& Under, FString& Error)
{
    UMaterialInterface* Decal = LoadObject<UMaterialInterface>(nullptr, RunwayDecalMaterialPath());
    UTexture* Chevron = LoadObject<UTexture>(nullptr, RunwayChevronTexturePath());
    const UMaterial* Base = Decal ? Decal->GetMaterial() : nullptr;
    if (!Base || Base->MaterialDomain != MD_DeferredDecal || !Chevron)
    {
        Error = FString::Printf(TEXT("The runway decal %s or its chevrons %s are missing or not a deferred decal."), RunwayDecalMaterialPath(),
            RunwayChevronTexturePath());
        return nullptr;
    }
    UMaterialInstanceDynamic* Paint = UMaterialInstanceDynamic::Create(Decal, &Outer);
    if (!Paint)
    {
        Error = TEXT("The runway decal paint could not be made.");
        return nullptr;
    }
    // M_Vfx_Decal_Simple's parameters: the stamped texture, its spin (none: the chevrons hold the road's direction), the ink of
    // its strokes and of its dark ground.
    Paint->SetTextureParameterValue(TEXT("RingTex"), Chevron);
    Paint->SetScalarParameterValue(TEXT("RotateSpeed"), 0.f);
    Paint->SetVectorParameterValue(TEXT("MainColor"), Ink);
    Paint->SetVectorParameterValue(TEXT("BlackColor"), Under);
    return Paint;
}

FLinearColor LDGroundRing::RunwayIron() { return FLinearColor(FColor(0x1E, 0x22, 0x28)); }

FRotator LDGroundRing::RunwayPlateRotation(const FVector& Along)
{
    FVector Forward = Along.ContainsNaN() ? FVector::ZeroVector : Along.GetSafeNormal();
    if (FVector2D(Forward).IsNearlyZero()) { Forward = FVector::ForwardVector; }
    const FVector Side = FVector(-Forward.Y, Forward.X, 0.).GetSafeNormal();
    FVector Up = FVector::CrossProduct(Forward, Side).GetSafeNormal();
    if (Up.Z < 0.) { Up = -Up; }
    return FRotationMatrix::MakeFromXZ(Forward, Up).Rotator();
}

FVector LDGroundRing::RunwayPlateScale(double RadiusCm)
{
    const double Plan = FMath::IsFinite(RadiusCm) && RadiusCm > 0. ? RadiusCm / RunwayPlateRadiusCm : 1.;
    return FVector(Plan, Plan, 1.);
}

float LDGroundRing::RunwayBreath(double Seconds, float EffectScale)
{
    const float Swell = .5f + .5f * float(FMath::Sin(UE_DOUBLE_TWO_PI * RunwayBreathHz * (FMath::IsFinite(Seconds) ? Seconds : 0.)));
    return 1.f + (RunwayBreathPeak - 1.f) * Swell * FMath::Clamp(EffectScale, 0.f, 1.f);
}

bool LDGroundRing::RunwayStrokes(double RadiusCm, const FVector2D& Forward, TArray<TPair<FVector2D, FVector2D>>& Out)
{
    Out.Reset();
    if (!FMath::IsFinite(RadiusCm) || RadiusCm <= 40. || Forward.ContainsNaN()) { return false; }
    const FVector2D F = Forward.IsNearlyZero() ? FVector2D(1., 0.) : Forward.GetSafeNormal();
    const FVector2D S(-F.Y, F.X);
    const auto At = [&F, &S](double Along, double Side) { return F * Along + S * Side; };
    // A cut-corner pad (half length H, half width W, corners cut C) inside the pickup circle: the seated footprint.
    const double H = LDFieldEscort::PadHalfLengthOfRadius * RadiusCm, W = LDFieldEscort::PadHalfWidthOfRadius * RadiusCm, C = .25 * RadiusCm;
    const FVector2D Outline[] = {At(-H + C, -W), At(H - C, -W), At(H, -W + C), At(H, W - C), At(H - C, W), At(-H + C, W), At(-H, W - C), At(-H, -W + C)};
    for (int32 Index = 0; Index < RunwayOutlineStrokes; ++Index) { Out.Emplace(Outline[Index], Outline[(Index + 1) % RunwayOutlineStrokes]); }
    // Two chevrons (») ahead along the route: each arm runs from its back corner to the chevron's tip.
    const double Depth = .5 * W, Spread = .6 * W;
    for (const double Tip : {-.05 * H, .55 * H})
    {
        Out.Emplace(At(Tip - Depth, -Spread), At(Tip, 0.));
        Out.Emplace(At(Tip - Depth, Spread), At(Tip, 0.));
    }
    return true;
}

bool LDGroundRing::RunwayTransforms(double RadiusCm, const FVector2D& Forward, TArray<FTransform>& Out)
{
    Out.Reset();
    TArray<TPair<FVector2D, FVector2D>> Strokes;
    if (!RunwayStrokes(RadiusCm, Forward, Strokes)) { return false; }
    for (int32 Index = 0; Index < Strokes.Num(); ++Index)
    {
        const double Width = Index < RunwayOutlineStrokes ? LDCaptureMarkerRunwayEdgeCm : LDCaptureMarkerRunwayChevronCm;
        Out.Add(StrokeTransform(FVector(Strokes[Index].Key, 0.), FVector(Strokes[Index].Value, 0.), Width, LDCaptureMarkerBaseHeightCm,
            LDCaptureMarkerRunwayLiftCm));
    }
    return true;
}

bool LDGroundRing::IsEnemyField(uint8 OwnerSeat, uint8 OwnSeat)
{
    return OwnerSeat < LDObservation::MaxPresentations && OwnerSeat != OwnSeat;
}

void LDGroundRing::SkirtOutline(TConstArrayView<FVector> Outline, TArray<FVector>& Out)
{
    Out.Reset();
    for (const FVector& Point : Outline)
    {
        const double Distance = FVector2D(Point).Size();
        Out.Add(Distance > 1. ? Point + FVector(FVector2D(Point) / Distance * (SkirtGapCm + SkirtWidthCm), 0.) : Point);
    }
}

bool LDGroundRing::HoldsRead(const FVector& ZoneCm, double ZoneRadiusCm, const FLDPublicMatchView& Public)
{
    if (!FMath::IsFinite(ZoneRadiusCm) || ZoneRadiusCm <= 0.) { return false; }
    const auto Covers = [&ZoneCm, ZoneRadiusCm](const FVector& CentreCm, double RadiusCm)
    { return FVector::Dist2D(ZoneCm, CentreCm) <= ZoneRadiusCm + FMath::Max(RadiusCm, 0.); };
    for (const FLDEmblemView& Emblem : Public.Emblems)
    {
        if (!Emblem.Carrier.IsValid() || !Emblem.bDeliverHeld || !Emblem.Ping.bZoneHeld) { continue; }
        for (const FLDDeliveryGateView& Gate : Public.Gates)
        {
            if (FVector::Dist2D(Gate.CentreCm, Emblem.PositionCm) <= Gate.RadiusCm + BaseTrackGapCm && Covers(Gate.CentreCm, Gate.RadiusCm)) { return true; }
        }
    }
    for (const FLDObjectiveView& Objective : Public.Objectives)
    {
        if (Objective.Kind == ELDObjectiveKind::Escort && Objective.bDeliverHeld && Objective.Ping.bZoneHeld
            && Covers(Objective.CentreCm, Objective.RadiusCm)) { return true; }
    }
    const bool bFrozen = Public.CircleState == ELDCircleState::Spraying
        && Public.Sprays.ContainsByPredicate([](const FLDSprayView& Spray) { return !Spray.bRunning && Spray.KeptMs > 0; });
    return bFrozen && Public.TurfRadiusCm > 0.f && Covers(Public.TurfCentreCm, Public.TurfRadiusCm);
}

bool LDGroundRing::FenceTransforms(double RadiusCm, TArray<FTransform>& Out)
{
    Out.Reset();
    if (!FMath::IsFinite(RadiusCm) || RadiusCm <= 20.) { return false; }
    const int32 Posts = FMath::Clamp(FMath::RoundToInt32(UE_DOUBLE_TWO_PI * RadiusCm / LDCaptureMarkerFenceSpacingCm), 8, 64);
    const FVector PostScale(LDCaptureMarkerFencePostCm / (2. * LDCaptureMarkerCubeHalfCm), LDCaptureMarkerFencePostCm / (2. * LDCaptureMarkerCubeHalfCm),
        FenceHeightCm / (2. * LDCaptureMarkerCubeHalfCm));
    const auto Rim = [RadiusCm, Posts](int32 Index)
    {
        const double Angle = UE_DOUBLE_TWO_PI * Index / Posts;
        return FVector(FMath::Cos(Angle) * RadiusCm, FMath::Sin(Angle) * RadiusCm, 0.);
    };
    for (int32 Index = 0; Index < Posts; ++Index)
    {
        Out.Add(FTransform(FRotator::ZeroRotator, Rim(Index) + FVector(0., 0., FenceHeightCm * .5), PostScale));
        Out.Add(StrokeTransform(Rim(Index), Rim(Index + 1), LDCaptureMarkerFenceRailCm, LDCaptureMarkerFenceRailCm,
            FenceHeightCm - LDCaptureMarkerFenceRailCm));
    }
    return true;
}

double LDGroundRing::OuterEdgeCm(TConstArrayView<FTransform> Chords)
{
    double Farthest = 0.;
    for (const FTransform& Chord : Chords)
    {
        for (const double X : {-LDCaptureMarkerCubeHalfCm, LDCaptureMarkerCubeHalfCm})
        {
            for (const double Y : {-LDCaptureMarkerCubeHalfCm, LDCaptureMarkerCubeHalfCm})
            {
                Farthest = FMath::Max(Farthest, FVector(Chord.TransformPosition(FVector(X, Y, 0.))).Size2D());
            }
        }
    }
    return Farthest;
}

double LDGroundRing::BandCentreCm(double RadiusCm)
{
    return FMath::Max(0., RadiusCm - LDCaptureMarkerWidthCm * .5);
}

UInstancedStaticMeshComponent* LDGroundRing::Create(AActor& Owner, FName Name)
{
    // The cooked engine cube the generated world and the humanoid visuals already use.
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube"));
    UInstancedStaticMeshComponent* Ring = Owner.CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
    Ring->SetMobility(EComponentMobility::Movable);
    Ring->SetStaticMesh(Cube.Object);
    Ring->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Ring->SetCollisionResponseToAllChannels(ECR_Ignore);
    Ring->SetGenerateOverlapEvents(false);
    Ring->SetCanEverAffectNavigation(false);
    Ring->SetCastShadow(false);
    return Ring;
}

bool LDGroundRing::Lay(UInstancedStaticMeshComponent* Ring, double RadiusCm)
{
    TArray<FTransform> Chords;
    if (!Ring || !Ring->GetStaticMesh() || !ChordTransforms(RadiusCm, Chords)) { return false; }
    Ring->ClearInstances();
    for (const FTransform& Chord : Chords) { Ring->AddInstance(Chord); }
    return true;
}

bool LDGroundRing::Paint(AActor& Owner, UInstancedStaticMeshComponent& Ring, UMaterialInstanceDynamic*& OutPaint, FString& Error)
{
    UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character"));
    if (!Base)
    {
        Error = TEXT("The generated tint material is missing; rerun asset bootstrap.");
        return false;
    }
    OutPaint = UMaterialInstanceDynamic::Create(Base, &Owner);
    Ring.SetMaterial(0, OutPaint);
    return true;
}

bool LDGroundRing::IsPresentationOnly(const UPrimitiveComponent* Component)
{
    return Component && Component->GetCollisionEnabled() == ECollisionEnabled::NoCollision
        && !Component->GetGenerateOverlapEvents() && !Component->CanEverAffectNavigation();
}

UNiagaraComponent* LDGroundRing::Glow(USceneComponent& Owner, UNiagaraComponent* Existing, bool bShow, uint8 System, const FVector& Centre, double RadiusCm,
    const FLinearColor& Tint, float Intensity)
{
    UWorld* World = Owner.GetWorld();
    ULDImpactFxSubsystem* Impacts = World ? World->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    if (!bShow || !Impacts || Centre.ContainsNaN() || !FMath::IsFinite(RadiusCm) || RadiusCm <= 0.)
    {
        if (IsValid(Existing)) { Existing->DestroyComponent(); }
        return nullptr;
    }
    return Impacts->ShowLoop(Owner, Existing, LDSliceVfx::ESystem(System), Centre, Centre + FVector(100., 0., 0.), Tint, float(RadiusCm), Intensity, 1.e4f, true);
}

void ALDCaptureMarker::ShowBand()
{
    // A circle not yet open keeps a quiet band; an open one glows in its state's ink, on the band laid inside the radius.
    if (Ring) { Band = LDGroundRing::Glow(*Ring, Band, Generation != 0, uint8(LDSliceVfx::ESystem::RingBand), Center, LDGroundRing::BandCentreCm(Radius), ColorFor(Shown), Shown == ELDCircleState::NotOpen ? 1.f : 2.2f); }
}

ALDCaptureMarker::ALDCaptureMarker()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
    SetCanBeDamaged(false);
    Ring = LDGroundRing::Create(*this, TEXT("Ring"));
    RootComponent = Ring;
    Base = LDGroundRing::Create(*this, TEXT("Base"));
    Base->SetupAttachment(Ring);
    TargetPost = LDObjectiveProps::CreateFixture(*this, TEXT("SprayTargetPost"));
    TargetPost->SetupAttachment(Ring);
    TargetCan = LDObjectiveProps::CreateFixture(*this, TEXT("SprayTargetCan"));
    TargetCan->SetupAttachment(Ring);
}

void ALDCaptureMarker::ShowSprayTarget()
{
    // 3E: the spray target on the centre, so a spray never paints thin air; the can lies at the post's foot, off its side.
    constexpr double CanOffsetCm = 55.;
    for (UStaticMeshComponent* Part : {TargetPost.Get(), TargetCan.Get()})
    {
        if (!Part) { continue; }
        const bool bPost = Part == TargetPost.Get();
        UStaticMesh* Mesh = Generation ? LDObjectiveProps::FindMesh(*this, bPost ? LDObjectiveProps::MiniflagBanner : LDObjectiveProps::EmblemSpraycan,
            TEXT("the capture circle's spray target (none)")) : nullptr;
        if (!Mesh || !LDObjectiveProps::Dress(*Part, Mesh)) { Part->SetVisibility(false); continue; }
        const FTransform Placement = bPost ? FTransform::Identity : FTransform(FRotator(0., 35., 0.), FVector(CanOffsetCm, CanOffsetCm * .4, 0.));
        Part->SetRelativeTransform(LDObjectiveProps::OnFootprint(Mesh->GetBoundingBox(), Placement));
        Part->SetVisibility(true);
    }
}

bool ALDCaptureMarker::IsSprayTargetShown() const
{
    return TargetPost && TargetPost->IsVisible() && TargetPost->GetStaticMesh();
}

bool ALDCaptureMarker::Build(const FVector& CenterCm, double RadiusCm, uint32 InGeneration, FString& Error)
{
    if (!Ring || !Ring->GetStaticMesh() || !InGeneration || CenterCm.ContainsNaN()
        || !FMath::IsFinite(RadiusCm) || RadiusCm <= LDCaptureMarkerWidthCm)
    {
        Error = TEXT("The flagpole boundary needs the cooked ring mesh, the match generation and a positive approved radius.");
        return false;
    }
    UMaterialInstanceDynamic* NewPaint = nullptr;
    UMaterialInstanceDynamic* NewBase = nullptr;
    if (!LDGroundRing::Paint(*this, *Ring, NewPaint, Error) || (Base && !LDGroundRing::Paint(*this, *Base, NewBase, Error))) { return false; }
    Paint = NewPaint;
    BasePaint = NewBase;
    Center = CenterCm;
    Radius = RadiusCm;
    Generation = InGeneration;
    SetActorLocationAndRotation(CenterCm, FRotator::ZeroRotator);
    LDGroundRing::Lay(Ring, RadiusCm);
    // P3-C: the contested turf's static gold double track, over the state band and every ground ink (never swallowed by fire).
    if (Base)
    {
        Base->ClearInstances();
        TArray<FTransform> Tracks;
        if (LDGroundRing::BaseTrackTransforms(RadiusCm, Tracks)) { for (const FTransform& Track : Tracks) { Base->AddInstance(Track); } }
        if (BasePaint) { BasePaint->SetVectorParameterValue(TEXT("Tint"), LDGroundRing::ContestedGold()); }
    }
    ShowSprayTarget();
    ShowState(ELDCircleState::NotOpen);
    Error.Reset();
    return true;
}

void ALDCaptureMarker::ShowState(ELDCircleState State)
{
    Shown = State;
    if (Paint) { Paint->SetVectorParameterValue(TEXT("Tint"), ViewerTint.IsSet() ? ViewerTint.GetValue() : ColorFor(State)); }
    ShowBand();
    if (TargetPost && TargetPost->IsVisible()) { LDObjectiveProps::SetGlow(*TargetPost, ColorFor(State) * (State == ELDCircleState::NotOpen ? .05f : .3f)); }
}

void ALDCaptureMarker::ShowViewerTint(const FLinearColor* Ink)
{
    const TOptional<FLinearColor> Next = Ink ? TOptional<FLinearColor>(*Ink) : TOptional<FLinearColor>();
    if (Next == ViewerTint) { return; }
    ViewerTint = Next;
    if (Paint) { Paint->SetVectorParameterValue(TEXT("Tint"), ViewerTint.IsSet() ? ViewerTint.GetValue() : ColorFor(Shown)); }
}

FLinearColor ALDCaptureMarker::ColorFor(ELDCircleState State)
{
    switch (State)
    {
    // Open and waiting gold, being sprayed green; a closed turf (this wave's emblem is out) reads as shut.
    case ELDCircleState::Empty: return FLinearColor(1.f, .82f, .1f);
    case ELDCircleState::Spraying: return FLinearColor(.12f, .78f, .3f);
    default: return FLinearColor(.55f, .58f, .62f);
    }
}

int32 ALDCaptureMarker::GetSegmentCount() const
{
    return Ring ? Ring->GetInstanceCount() : 0;
}

int32 ALDCaptureMarker::GetBaseSegmentCount() const
{
    return Base ? Base->GetInstanceCount() : 0;
}

bool ALDCaptureMarker::IsPresentationOnly() const
{
    return LDGroundRing::IsPresentationOnly(Ring) && LDGroundRing::IsPresentationOnly(Base)
        && LDGroundRing::IsPresentationOnly(TargetPost) && LDGroundRing::IsPresentationOnly(TargetCan);
}
