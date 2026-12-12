#include "World/LDBreakableProp.h"
#include "Audio/LDAudioFeel.h"

#include "Character/LDHitVfx.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDPlayerController.h"
#include "GameFramework/GameStateBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "NavAreas/NavArea_Null.h"
#include "Vision/LDWorldViewRelay.h"
#include "World/LDSceneTags.h"

namespace
{
constexpr double DebrisSeconds = 20.;
constexpr double FadeSeconds = .65;
constexpr double SpraySeconds = 5.;

const TCHAR* const DustEffect = TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_破坏物_烟尘.NS_破坏物_烟尘");
const TCHAR* const SparkEffect = TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_汽车_破坏电火花.NS_汽车_破坏电火花");
const TCHAR* const BlastEffect = TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_汽车_破坏爆炸.NS_汽车_破坏爆炸");
const TCHAR* const JetEffect = TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_消防栓_喷水柱.NS_消防栓_喷水柱");
const TCHAR* const PuddleEffect = TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_消防栓_破坏水渍.NS_消防栓_破坏水渍");

UNiagaraComponent* BreakEffect(UWorld& World, const TCHAR* Path, const FVector& Position, float Scale = 1.f, bool bAutoDestroy = true)
{
    if (!FApp::CanEverRender()) { return nullptr; }
    // Loaded in the background at world start (ULDBreakablePropSet); this resolves at once unless that load is unfinished.
    const TSoftObjectPtr<UNiagaraSystem> System{FSoftObjectPath(Path)};
    if (UNiagaraSystem* Asset = System.LoadSynchronous())
    {
        return UNiagaraFunctionLibrary::SpawnSystemAtLocation(&World, Asset, Position, FRotator::ZeroRotator,
            FVector(Scale), bAutoDestroy, bAutoDestroy, ENCPoolMethod::None, bAutoDestroy);
    }
    return nullptr;
}

const TArray<TWeakObjectPtr<ALDBreakableProp>>& PropsOf(UWorld& World)
{
    static const TArray<TWeakObjectPtr<ALDBreakableProp>> None;
    const auto* Set = World.GetSubsystem<ULDBreakablePropSet>();
    return Set ? Set->Get() : None;
}

UStaticMeshComponent* CosmeticMesh(AActor& Owner, UStaticMesh& Mesh)
{
    auto* Part = NewObject<UStaticMeshComponent>(&Owner);
    Part->SetStaticMesh(&Mesh);
    Part->SetMobility(EComponentMobility::Movable);
    Part->SetCanEverAffectNavigation(false);
    Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Part->SetGenerateOverlapEvents(false);
    Part->SetCastShadow(false);
    Part->RegisterComponent();
    return Part;
}

bool SegmentBox(const FVector& From, const FVector& To, const FBox& Box, double& Entry)
{
    Entry = 0.;
    double Exit = 1.;
    const FVector Delta = To - From;
    for (int32 Axis = 0; Axis < 3; ++Axis)
    {
        if (FMath::IsNearlyZero(Delta[Axis]))
        {
            if (From[Axis] < Box.Min[Axis] || From[Axis] > Box.Max[Axis]) { return false; }
            continue;
        }
        const double A = (Box.Min[Axis] - From[Axis]) / Delta[Axis];
        const double B = (Box.Max[Axis] - From[Axis]) / Delta[Axis];
        Entry = FMath::Max(Entry, FMath::Min(A, B));
        Exit = FMath::Min(Exit, FMath::Max(A, B));
        if (Entry > Exit) { return false; }
    }
    return true;
}
}

ALDBreakableProp::ALDBreakableProp()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    SetReplicatingMovement(false);
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    Intact = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Intact"));
    SetRootComponent(Intact);
    Intact->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Intact->SetCanEverAffectNavigation(false);
    Solid = CreateDefaultSubobject<UBoxComponent>(TEXT("Solid"));
    Solid->SetupAttachment(Intact);
    Solid->SetCollisionObjectType(ECC_WorldDynamic);
    Solid->SetCollisionResponseToAllChannels(ECR_Ignore);
    Solid->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Solid->SetGenerateOverlapEvents(false);
    Solid->bDynamicObstacle = true;
    Solid->SetAreaClassOverride(UNavArea_Null::StaticClass());
    Solid->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
}

void ALDBreakableProp::BeginPlay()
{
    Super::BeginPlay();
    OnRep_State();
}

void ALDBreakableProp::PostRegisterAllComponents()
{
    Super::PostRegisterAllComponents();
    if (auto* Set = GetWorld() ? GetWorld()->GetSubsystem<ULDBreakablePropSet>() : nullptr) { Set->Add(*this); }
}

void ALDBreakableProp::PostUnregisterAllComponents()
{
    if (auto* Set = GetWorld() ? GetWorld()->GetSubsystem<ULDBreakablePropSet>() : nullptr) { Set->Remove(*this); }
    Super::PostUnregisterAllComponents();
}

void ULDBreakablePropSet::OnWorldBeginPlay(UWorld& World)
{
    Super::OnWorldBeginPlay(World);
    if (!FApp::CanEverRender() || !World.IsGameWorld() || !UAssetManager::IsInitialized()
        || UWorld::RemovePIEPrefix(World.GetOutermost()->GetName()) == LDDemoEntry::FrontendMap) { return; }
    TArray<FSoftObjectPath> Paths;
    for (const TCHAR* Path : {DustEffect, SparkEffect, BlastEffect, JetEffect, PuddleEffect}) { Paths.Emplace(Path); }
    EffectLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths), FStreamableDelegate(),
        FStreamableManager::DefaultAsyncLoadPriority);
}

void ULDBreakablePropSet::Deinitialize()
{
    if (EffectLoad.IsValid()) { EffectLoad->CancelHandle(); }
    EffectLoad.Reset();
    Super::Deinitialize();
}

void ALDBreakableProp::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ALDBreakableProp, State);
}

double ALDBreakableProp::ServerTime() const
{
    const auto* GameState = GetWorld()->GetGameState();
    return GameState ? GameState->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
}

int32 ALDBreakableProp::HitsRemaining() const
{
    return IsBroken() ? 0 : FMath::Clamp(HitsToBreak, 1, 3) - State.Hits;
}

bool ALDBreakableProp::AcceptDamage(const FGuid& HitId)
{
    if (!HasAuthority() || IsBroken() || !HitId.IsValid() || RecentHits.Contains(HitId)) { return false; }
    // At most three accepted hits per life. Keep the last previous life's receipts too, for retried deliveries.
    if (RecentHits.Num() == 12) { RecentHits.RemoveAt(0); }
    RecentHits.Add(HitId);
    ++State.Hits;
    if (HitsRemaining() <= 0)
    {
        State.BrokenAt = ServerTime();
        ++State.Serial;
        OnRep_State();
    }
    ForceNetUpdate();
    return true;
}

bool ALDBreakableProp::StopsShots() const
{
    return bSolidWhenIntact && !LDSceneTags::NoCollision(*Solid);
}

void ALDBreakableProp::ConfigureCollision()
{
    const auto BlocksSight = [this]()
    {
        return Solid->GetCollisionEnabled() != ECollisionEnabled::NoCollision
            && Solid->GetCollisionResponseToChannel(ECC_GameTraceChannel2) == ECR_Block;
    };
    const bool bBlockedSight = BlocksSight();
    const bool bSolid = StopsShots() && !IsBroken();
    Solid->SetCollisionEnabled(bSolid ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
    Solid->SetCollisionResponseToChannel(ECC_GameTraceChannel2,
        bSolid && bBlocksSight && !LDSceneTags::NoViewBlock(*Solid) ? ECR_Block : ECR_Ignore);
    if (BlocksSight() != bBlockedSight)
    {
        if (auto* Set = GetWorld() ? GetWorld()->GetSubsystem<ULDBreakablePropSet>() : nullptr) { Set->NoteSightChange(); }
    }
}

void ALDBreakableProp::OnRep_State()
{
    ConfigureCollision();
    Intact->SetVisibility(!IsBroken());
    SetActorTickEnabled(IsBroken());
    if (!IsBroken()) { ClearDebris(); }
}

FBox ALDBreakableProp::Bounds() const
{
    return Intact->Bounds.GetBox();
}

FVector ALDBreakableProp::AttackPoint() const
{
    return Bounds().GetCenter();
}

FVector ALDBreakableProp::NearestSide(const FVector& From) const
{
    const FBox Box = Bounds();
    const FVector Nearest = Box.GetClosestPointTo(From);
    return FVector(Nearest.X, Nearest.Y, Box.Min.Z);
}

bool ALDBreakableProp::HasClearAttack(const FVector& From) const
{
    const FVector Eye = From + FVector(0, 0, 120);
    const FVector Aim = NearestSide(Eye) + FVector(0, 0, FMath::Min(95., Bounds().GetExtent().Z));
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDBreakableSight), true, this);
    return !GetWorld()->LineTraceTestByChannel(Eye, Aim, ECC_GameTraceChannel2, Query);
}

ALDBreakableProp* ALDBreakableProp::FindAt(UWorld& World, const FVector& Point)
{
    ALDBreakableProp* Best = nullptr;
    double Distance = 2.; // Both wire forms round the authored mesh centre by less than one centimetre.
    for (const TWeakObjectPtr<ALDBreakableProp>& Weak : PropsOf(World))
    {
        ALDBreakableProp* It = Weak.Get();
        if (!It) { continue; }
        const double Delta = FVector::Dist(It->AttackPoint(), Point);
        if (!It->IsBroken() && Delta < Distance) { Best = It; Distance = Delta; }
    }
    return Best;
}

ALDBreakableProp* ALDBreakableProp::FirstOnSegment(UWorld& World, const FVector& Start, const FVector& End,
    double Padding, double& Fraction, bool bTraceHeight, const TSet<TWeakObjectPtr<ALDBreakableProp>>* Ignore, bool bPlanar)
{
    Fraction = 1.;
    ALDBreakableProp* Best = nullptr;
    for (const TWeakObjectPtr<ALDBreakableProp>& Weak : PropsOf(World))
    {
        ALDBreakableProp* It = Weak.Get();
        if (!It || It->IsBroken() || (Ignore && Ignore->Contains(It))) { continue; }
        FBox Box = It->Bounds().ExpandBy(Padding);
        if (bPlanar && !bTraceHeight)
        {
            Box.Min.Z = -UE_BIG_NUMBER;
            Box.Max.Z = UE_BIG_NUMBER;
        }
        else if (!bTraceHeight)
        {
            Box.Min.Z -= 45.;
            Box.Max.Z += 35.;
        }
        double Entry = 0.;
        if (SegmentBox(Start, End, Box, Entry) && (!Best || Entry < Fraction)) { Best = It; Fraction = Entry; }
    }
    return Best;
}

bool ALDBreakableProp::Occupied() const
{
    if (!StopsShots()) { return false; }
    const FCollisionObjectQueryParams Objects(ECC_Pawn);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDBreakableRestore), false, this);
    return GetWorld()->OverlapAnyTestByObjectType(Solid->GetComponentLocation(), Solid->GetComponentQuat(), Objects,
        FCollisionShape::MakeBox(Solid->GetScaledBoxExtent()), Query);
}

bool ALDBreakableProp::CanPresentBreak() const
{
    const auto* PC = Cast<ALDPlayerController>(GetWorld()->GetFirstPlayerController());
    const auto* View = PC && PC->IsLocalController() ? PC->LocalView() : nullptr;
    if (!View || !PC->GetPawn()) { return false; }
    const FVector Pawn = PC->GetPawn()->GetActorLocation();
    const FVector Edge = NearestSide(Pawn);
    return View->CoversAuthoredPoint(Edge + (Pawn-Edge).GetSafeNormal2D()*30.);
}

bool ALDBreakableProp::RestoreIfReady(double Age)
{
    if (!HasAuthority() || !IsBroken() || Age < DebrisSeconds + FadeSeconds || Occupied()) { return false; }
    State.Hits = 0;
    State.BrokenAt = -1.;
    OnRep_State();
    ForceNetUpdate();
    return true;
}

void ALDBreakableProp::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!IsBroken()) { return; }
    const double Age = FMath::Max(0., ServerTime() - State.BrokenAt);
    if (RestoreIfReady(Age)) { return; }
    if (GetNetMode() == NM_DedicatedServer) { return; }
    if (!bDebrisStarted && Age < DebrisSeconds + FadeSeconds && CanPresentBreak())
    {
        MakeDebris(Age);
        if (Age < .55) { StartBurst(); }
    }
    if (bDebrisStarted) { UpdateDebris(Age); }
}

void ALDBreakableProp::StartBurst()
{
    UWorld& World = *GetWorld();
    const FVector Foot = NearestSide(GetActorLocation());
    const float Scale = FMath::Clamp(float(Bounds().GetExtent().Size2D() / 120.), .4f, 1.4f);
    BreakEffect(World, DustEffect, Foot, Scale);
    // The break sounds with its burst whatever the effect strength: a vehicle's blast and its sparks, a hydrant's jet, any
    // other's debris.
    if (Finish == ELDBreakableFinish::Vehicle)
    {
        BreakEffect(World, SparkEffect, AttackPoint());
        BreakEffect(World, BlastEffect, Foot, Scale);
        LDAudioFeel::WorldCue(*this, ELDAudioCue::PropBlast, Foot);
        LDAudioFeel::WorldCue(*this, ELDAudioCue::PropSparks, AttackPoint(), LDAudioFeel::OtherGain);
    }
    else { LDAudioFeel::WorldCue(*this, Finish == ELDBreakableFinish::Hydrant ? ELDAudioCue::HydrantBurst : ELDAudioCue::PropBreak, Foot); }
}

void ALDBreakableProp::MakeDebris(double Age)
{
    bDebrisStarted = true;
    FRandomStream Random(int32(State.Serial) ^ GetTypeHash(GetActorLocation()));
    const FVector Origin = GetActorLocation();
    const FTransform Transform = Intact->GetComponentTransform();
    const FBox Whole = Bounds();
    int32 Piece = 0;
    for (UStaticMesh* Fragment : FragmentMeshes)
    {
        if (!Fragment) { continue; }
        UStaticMeshComponent* Part = nullptr;
        UMaterialInstanceDynamic* Material = nullptr;
        if (PooledParts.IsValidIndex(Piece) && IsValid(PooledParts[Piece]) && PooledParts[Piece]->GetStaticMesh() == Fragment
            && PooledMaterials.IsValidIndex(Piece) && IsValid(PooledMaterials[Piece]))
        {
            Part = PooledParts[Piece];
            Material = PooledMaterials[Piece];
            Material->ClearParameterValues();
            Part->SetVisibility(true);
        }
        else
        {
            Part = CosmeticMesh(*this, *Fragment);
            Material = Part->CreateDynamicMaterialInstance(0);
            PooledParts.SetNum(FMath::Max(PooledParts.Num(), Piece + 1));
            PooledMaterials.SetNum(PooledParts.Num());
            if (IsValid(PooledParts[Piece])) { PooledParts[Piece]->DestroyComponent(); }
            PooledParts[Piece] = Part;
            PooledMaterials[Piece] = Material;
        }
        ++Piece;
        FFragment& Bit = Fragments.AddDefaulted_GetRef();
        Bit.Part = Part;
        Bit.Material = Material;
        Bit.Centre = Fragment->GetBoundingBox().GetCenter() * Transform.GetScale3D();
        Bit.Start = Transform.TransformPosition(Fragment->GetBoundingBox().GetCenter());
        const FVector Rim = (Bit.Start - Whole.GetCenter()).GetSafeNormal2D();
        const FVector Scatter = (Rim + Random.VRand().GetSafeNormal2D() * .55).GetSafeNormal2D();
        const bool bVehicle = Finish == ELDBreakableFinish::Vehicle;
        Bit.End = Bit.Start + Scatter * Random.FRandRange(bVehicle ? 95.f : 35.f, bVehicle ? 240.f : 125.f);
        Bit.End.Z = Whole.Min.Z + FMath::Max(7., Fragment->GetBoundingBox().GetExtent().GetMin() * Transform.GetScale3D().GetAbsMin());
        FHitResult Support;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(LDBreakableDebris), true, this);
        if (GetWorld()->LineTraceSingleByObjectType(Support, Bit.End + FVector(0,0,45), Bit.End - FVector(0,0,100),
            FCollisionObjectQueryParams(ECC_WorldStatic), Query)) { Bit.End.Z += Support.ImpactPoint.Z - Whole.Min.Z; }
        Bit.Hop = Random.FRandRange(28.f, bVehicle ? 162.f : 77.f);
        Bit.Flight = Random.FRandRange(.48f, 1.06f);
        Bit.Turn = FRotator(Random.FRandRange(55.f,145.f), Random.FRandRange(-130.f,130.f), Random.FRandRange(-100.f,100.f));
        Part->SetWorldScale3D(Transform.GetScale3D());
    }
    if (Finish != ELDBreakableFinish::Hydrant) { return; }
    if (Age < SpraySeconds)
    {
        const FVector Nozzle = AttackPoint() + FVector(0, 0, 22);
        WaterJet = BreakEffect(*GetWorld(), JetEffect,
            Nozzle, .55f, false);
        if (WaterJet) { WaterJet->Activate(true); }
    }
    const FVector Wet = FVector(Origin.X, Origin.Y, Whole.Min.Z + 2.);
    Puddle = BreakEffect(*GetWorld(), PuddleEffect,
        Wet, 1.f, false);
    if (Puddle)
    {
        Puddle->SetVariableVec3(LDSliceVfx::ChainStart, Wet);
        Puddle->SetVariableVec3(LDSliceVfx::ChainEnd, Wet);
        Puddle->SetVariableLinearColor(LDSliceVfx::ChainTint, FLinearColor(.3f, .55f, .65f));
        Puddle->SetVariableFloat(LDSliceVfx::ChainDuration, float(DebrisSeconds + FadeSeconds - Age));
        Puddle->Activate(true);
    }
}

void ALDBreakableProp::UpdateDebris(double Age)
{
    const float Fade = float(FMath::Clamp((Age - DebrisSeconds) / FadeSeconds, 0., 1.));
    if (Fade >= 1.) { ClearDebris(); bDebrisStarted = true; return; }
    if (!bSettled || Fade > 0.f)
    {
        for (const FFragment& Bit : Fragments)
        {
            if (!bSettled)
            {
                if (auto* Part = Bit.Part.Get())
                {
                    const double Phase = FMath::Clamp(Age / Bit.Flight, 0., 1.);
                    const FQuat Spin = FQuat::Slerp(FQuat::Identity, Bit.Turn.Quaternion(), Phase) * GetActorQuat();
                    const FVector Centre = FMath::Lerp(Bit.Start, Bit.End, Phase) + FVector(0, 0, 4.*Phase*(1.-Phase)*Bit.Hop);
                    Part->SetWorldLocationAndRotation(Centre - Spin.RotateVector(Bit.Centre), Spin);
                }
            }
            if (Fade > 0.f)
            {
                if (auto* Dynamic = Bit.Material.Get()) { Dynamic->SetScalarParameterValue(TEXT("DebrisFade"), Fade); }
            }
        }
        bSettled = Age > 1.1;
    }
    if (Puddle)
    {
        Puddle->SetVariableFloat(LDSliceVfx::ChainWidth, 55.f * float(FMath::Clamp(Age / 3., .06, 1.)));
        Puddle->SetVariableFloat(LDSliceVfx::ChainIntensity, 1.2f * (1.f - Fade));
    }
    if (WaterJet && Age >= SpraySeconds)
    {
        WaterJet->DestroyComponent();
        WaterJet = nullptr;
    }
}

void ALDBreakableProp::ClearDebris()
{
    for (const FFragment& Bit : Fragments)
    { if (UStaticMeshComponent* Part = Bit.Part.Get()) { Part->SetVisibility(false); } }
    Fragments.Reset();
    if (Puddle) { Puddle->DestroyComponent(); Puddle = nullptr; }
    if (WaterJet) { WaterJet->DestroyComponent(); WaterJet = nullptr; }
    bDebrisStarted = false;
    bSettled = false;
}
