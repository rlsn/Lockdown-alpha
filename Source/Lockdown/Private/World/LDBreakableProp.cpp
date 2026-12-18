#include "World/LDBreakableProp.h"
#include "Audio/LDAudioFeel.h"

#include "Character/LDCharacter.h"
#include "Character/LDHitVfx.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDPracticeRoom.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Net/UnrealNetwork.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "NavAreas/NavArea_Null.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDWorldViewRelay.h"
#include "World/LDCaptureMarker.h"
#include "World/LDSceneTags.h"

namespace
{
// P4-D: debris lives 2.5 s after the break, its 0.65 s fade included (the fade starts at 1.85 s); the prop stands again only
// after its former 20 s and the fade, unchanged.
constexpr double DebrisSeconds = 2.5;
constexpr double FadeSeconds = .65;
constexpr double FadeStartSeconds = DebrisSeconds - FadeSeconds;
constexpr double PropRestoreSeconds = 20. + FadeSeconds;
constexpr double SpraySeconds = 5.;
// P4-D presentation: the overload warning ring's crimson and the momentum orb's amber glow.
const FLinearColor PropOverloadRingTint(1.f, .12f, .08f);
const FLinearColor PropOverloadStrobeTint(1.f, .62f, .06f);
const FLinearColor PropMomentumOrbTint(1.f, .72f, .18f);

double PropRationalCm(const FLDDemoRational& Value)
{
    return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.;
}

const TCHAR* const DustEffect = TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_破坏物_烟尘.NS_破坏物_烟尘");
const TCHAR* const SparkEffect = TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_汽车_破坏电火花.NS_汽车_破坏电火花");
const TCHAR* const BlastEffect = TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_汽车_破坏爆炸.NS_汽车_破坏爆炸");
const TCHAR* const JetEffect = TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_消防栓_喷水柱.NS_消防栓_喷水柱");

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
    if (HasAuthority())
    {
        LDPracticeRoom::OnBlockReset().AddWeakLambda(this, [this](UWorld* ResetWorld) { if (ResetWorld == GetWorld()) { RestoreNow(); } });
    }
}

bool ALDBreakableProp::RestoreNow()
{
    if (!HasAuthority() || Occupied()) { return false; }
    if (IsBroken()) { return RestoreIfReady(PropRestoreSeconds); }
    if (State.Hits == 0) { return false; }
    State.Hits = 0;
    OnRep_State();
    ForceNetUpdate();
    return true;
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
    for (const TCHAR* Path : {DustEffect, SparkEffect, BlastEffect, JetEffect}) { Paths.Emplace(Path); }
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

bool ALDBreakableProp::AcceptDamage(const FGuid& HitId, bool bDemolish, const FGuid& By)
{
    if (!HasAuthority() || IsBroken() || !HitId.IsValid() || RecentHits.Contains(HitId)) { return false; }
    if (By.IsValid()) { LastStruckBy = By; }
    // At most three accepted hits per life. Keep the last previous life's receipts too, for retried deliveries.
    if (RecentHits.Num() == 12) { RecentHits.RemoveAt(0); }
    RecentHits.Add(HitId);
    // P4-D: demolition blows a tactical prop at once, whatever is left of it.
    if (bDemolish && Tactic() != ELDPropTactic::None && IsTacticalHere()) { return BreakByForce(By); }
    ++State.Hits;
    if (HitsRemaining() <= 0) { Break(false); }
    else { NoteHits(); }
    ForceNetUpdate();
    return true;
}

void ALDBreakableProp::NoteHits()
{
    const bool bNewHit = State.Hits > SeenHits;
    SeenHits = State.Hits;
    if (IsBroken()) { EndWobble(); return; }
    if (!bNewHit || GetNetMode() == NM_DedicatedServer || !FApp::CanEverRender() || !Intact->GetStaticMesh())
    {
        // A state change mid-wobble keeps the copy shown and the tick running until it settles.
        if (WobbleAt >= 0.) { Intact->SetVisibility(false); SetActorTickEnabled(true); }
        return;
    }
    if (!IsValid(Shaker))
    {
        Shaker = NewObject<UStaticMeshComponent>(this, TEXT("Shaker"));
        Shaker->SetMobility(EComponentMobility::Movable);
        Shaker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Shaker->SetCanEverAffectNavigation(false);
        Shaker->SetGenerateOverlapEvents(false);
        Shaker->SetupAttachment(Intact);
        Shaker->SetStaticMesh(Intact->GetStaticMesh());
        for (int32 Index = 0; Index < Intact->GetNumMaterials(); ++Index) { Shaker->SetMaterial(Index, Intact->GetMaterial(Index)); }
        Shaker->RegisterComponent();
    }
    Shaker->SetRelativeRotation(FRotator::ZeroRotator);
    Shaker->SetVisibility(true);
    Intact->SetVisibility(false);
    WobbleAt = GetWorld()->GetTimeSeconds();
    SetActorTickEnabled(true);
}

void ALDBreakableProp::EndWobble()
{
    if (WobbleAt < 0.) { return; }
    WobbleAt = -1.;
    if (IsValid(Shaker)) { Shaker->SetVisibility(false); }
    Intact->SetVisibility(!IsBroken());
    SetActorTickEnabled(IsBroken());
}

void ALDBreakableProp::Break(bool bForced)
{
    State.Hits = uint8(FMath::Clamp(HitsToBreak, 1, 3));
    State.BrokenAt = ServerTime();
    BreakerId = LastStruckBy;
    LastStruckBy.Invalidate();
    State.OverloadAt = State.OverloadUntil = State.OrbUntil = -1.;
    ++State.Serial;
    bForcedBreak = bForced;
    OnRep_State();
    // A tactical vehicle's warning ring replicates with its break (none for a forced one: it bursts at once), so no observer
    // sees a blast at the break and another at the burst. ALDCombatDirector settles the burst itself.
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FString Error;
    if (Tactic() == ELDPropTactic::Overload && IsTacticalHere() && LDDemoEntry::LoadRuntimeContent(Content, Error) && Content)
    {
        const FLDDemoPropParameters& Terms = Content->Get().Parameters.Props;
        ShowOverload(bForced ? 0. : double(Terms.OverloadFuseMs) / 1000., float(PropRationalCm(Terms.OverloadRadiusCm)));
    }
}

bool ALDBreakableProp::BreakByForce(const FGuid& By)
{
    if (!HasAuthority() || IsBroken()) { return false; }
    if (By.IsValid()) { LastStruckBy = By; }
    Break(true);
    ForceNetUpdate();
    return true;
}

bool ALDBreakableProp::TakeForcedBreak()
{
    const bool bForced = bForcedBreak;
    bForcedBreak = false;
    return bForced;
}

ELDPropTactic ALDBreakableProp::Tactic() const
{
    switch (Finish)
    {
    case ELDBreakableFinish::Hydrant: return ELDPropTactic::Hydrant;
    case ELDBreakableFinish::Vehicle: return ELDPropTactic::Overload;
    default: break;
    }
    const UStaticMesh* Mesh = Intact ? Intact->GetStaticMesh() : nullptr;
    return Mesh && Mesh->GetName().Contains(TEXT("PlasticCooler")) ? ELDPropTactic::Cooler : ELDPropTactic::None;
}

bool ALDBreakableProp::IsTacticalHere() const
{
    if (TacticalHere.IsSet()) { return TacticalHere.GetValue(); }
    if (Tactic() == ELDPropTactic::None) { TacticalHere = false; return false; }
    const UWorld* World = GetWorld();
    const ULDMapRegistry* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
    const FLDDemoWorldGeometry* Geometry = Registry && Registry->Enabled() ? Registry->GetGeometry() : nullptr;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FString Error;
    // Without the map or the approved terms the prop is pure debris (not cached: the map may still be binding).
    if (!Geometry || !LDDemoEntry::LoadRuntimeContent(Content, Error) || !Content) { return false; }
    const FLDPropClearance Gate = LDPropClearance::Judge(*World, *Geometry, FootCm(), Content->Get().Parameters.Props);
    TacticalHere = !Gate.Degrades();
    UE_LOG(LogLDWorld, Log, TEXT("LD_PROP_CLEARANCE prop=%s tactical=%d capture_cm=%.0f delivery_cm=%.0f deck_cm=%.0f"), *GetName(),
        TacticalHere.GetValue() ? 1 : 0, Gate.CaptureCm, Gate.DeliveryCm, Gate.DeckWidthCm);
    return TacticalHere.GetValue();
}

FVector ALDBreakableProp::FootCm() const
{
    const FBox Box = Bounds();
    const FVector Centre = Box.GetCenter();
    return FVector(Centre.X, Centre.Y, Box.Min.Z);
}

void ALDBreakableProp::ShowOverload(double FuseSeconds, float RadiusCm)
{
    if (!HasAuthority() || !IsBroken()) { return; }
    State.OverloadAt = ServerTime();
    State.OverloadUntil = State.OverloadAt + FMath::Max(0., FuseSeconds);
    State.OverloadRadiusCm = RadiusCm;
    ForceNetUpdate();
}

void ALDBreakableProp::ShowOrb(double LifeSeconds, float RadiusCm)
{
    if (!HasAuthority() || !IsBroken()) { return; }
    State.OrbUntil = ServerTime() + FMath::Max(0., LifeSeconds);
    State.OrbRadiusCm = RadiusCm;
    ForceNetUpdate();
}

void ALDBreakableProp::TakeOrb()
{
    if (!HasAuthority() || State.OrbUntil < 0.) { return; }
    State.OrbUntil = -1.;
    ForceNetUpdate();
}

bool ALDBreakableProp::HasOrb() const
{
    return IsBroken() && State.OrbUntil >= 0. && ServerTime() < State.OrbUntil;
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
    if (State.Hits < SeenHits) { SeenHits = State.Hits; }
    NoteHits();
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
    if (!HasAuthority() || !IsBroken() || Age < PropRestoreSeconds || Occupied()) { return false; }
    State.Hits = 0;
    State.BrokenAt = -1.;
    State.OverloadAt = State.OverloadUntil = State.OrbUntil = -1.;
    bForcedBreak = false;
    OnRep_State();
    ForceNetUpdate();
    return true;
}

void ALDBreakableProp::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (WobbleAt >= 0.)
    {
        // B1: a damped ±3.5° roll over 140 ms, two swings.
        const double Age = GetWorld()->GetTimeSeconds() - WobbleAt;
        if (Age >= .14 || IsBroken() || !IsValid(Shaker)) { EndWobble(); }
        else { Shaker->SetRelativeRotation(FRotator(0., 0., 3.5 * FMath::Sin(Age * UE_DOUBLE_TWO_PI / .07) * (1. - Age / .14))); }
    }
    if (!IsBroken()) { return; }
    const double Now = ServerTime();
    const double Age = FMath::Max(0., Now - State.BrokenAt);
    if (RestoreIfReady(Age)) { return; }
    if (GetNetMode() == NM_DedicatedServer) { return; }
    if (!bDebrisStarted && Age < DebrisSeconds && CanPresentBreak())
    {
        MakeDebris(Age);
        if (Age < .55) { StartBurst(); }
    }
    if (bDebrisStarted) { UpdateDebris(Age); }
    PresentTactic(Now);
}

void ALDBreakableProp::PresentTactic(double Now)
{
    UWorld& World = *GetWorld();
    const bool bSeen = CanPresentBreak();
    const bool bWarning = State.OverloadAt >= 0. && Now < State.OverloadUntil && State.OverloadRadiusCm > 0.f;
    const bool bOrb = State.OrbUntil >= 0. && Now < State.OrbUntil && State.OrbRadiusCm > 0.f;
    if ((bWarning || bOrb) && !IsValid(FxAnchor))
    {
        FxAnchor = NewObject<USceneComponent>(this);
        FxAnchor->SetMobility(EComponentMobility::Movable);
        FxAnchor->RegisterComponent();
        FxAnchor->SetWorldLocation(FootCm());
    }
    USceneComponent* FxOwner = IsValid(FxAnchor) ? FxAnchor.Get() : static_cast<USceneComponent*>(Intact.Get());
    // The red warning ring over the overload's reach until its burst; the burst blasts once, as the vehicle's break did before.
    if (FxOwner && (IsValid(FxAnchor) || OverloadRing))
    {
        // B1: the fuse's last 0.65 s strobes the ring orange-yellow and brighter.
        const bool bStrobe = bWarning && State.OverloadUntil - Now < .65 && FMath::Frac(Now * 14.) < .5;
        OverloadRing = LDGroundRing::Glow(*FxOwner, OverloadRing, bWarning && bSeen,
            uint8(LDSliceVfx::ESystem::RingDanger), FootCm() + FVector(0, 0, 3), State.OverloadRadiusCm,
            bStrobe ? PropOverloadStrobeTint : PropOverloadRingTint, bStrobe ? 3.4f : 2.2f);
    }
    if (State.OverloadAt >= 0. && Now >= State.OverloadUntil && BlastShownSerial != State.Serial)
    {
        BlastShownSerial = State.Serial;
        if (bSeen && Now - State.OverloadUntil < .5)
        {
            const FVector Foot = FootCm();
            const float Scale = FMath::Clamp(float(Bounds().GetExtent().Size2D() / 120.), .4f, 1.4f);
            BreakEffect(World, BlastEffect, Foot, Scale);
            LDAudioFeel::WorldCue(*this, ELDAudioCue::PropBlast, Foot);
        }
    }
    if (FxOwner && (IsValid(FxAnchor) || OrbGlow))
    {
        OrbGlow = LDGroundRing::Glow(*FxOwner, OrbGlow, bOrb && bSeen, uint8(LDSliceVfx::ESystem::RingNext),
            FootCm() + FVector(0, 0, 3), State.OrbRadiusCm, PropMomentumOrbTint, 2.6f);
    }
}

void ALDBreakableProp::StartBurst()
{
    UWorld& World = *GetWorld();
    const FVector Foot = NearestSide(GetActorLocation());
    const float Scale = FMath::Clamp(float(Bounds().GetExtent().Size2D() / 120.), .4f, 1.4f);
    BreakEffect(World, DustEffect, Foot, Scale);
    // The break sounds with its burst whatever the effect strength: a vehicle's blast and its sparks, a hydrant's jet, any
    // other's debris. P4-D: a vehicle whose overload is armed blasts at its burst instead (PresentTactic).
    if (Finish == ELDBreakableFinish::Vehicle)
    {
        BreakEffect(World, SparkEffect, AttackPoint());
        LDAudioFeel::WorldCue(*this, ELDAudioCue::PropSparks, AttackPoint(), LDAudioFeel::OtherGain);
        if (State.OverloadAt < 0.)
        {
            BreakEffect(World, BlastEffect, Foot, Scale);
            LDAudioFeel::WorldCue(*this, ELDAudioCue::PropBlast, Foot);
        }
    }
    else { LDAudioFeel::WorldCue(*this, Finish == ELDBreakableFinish::Hydrant ? ELDAudioCue::HydrantBurst : ELDAudioCue::PropBreak, Foot); }
}

void ALDBreakableProp::MakeDebris(double Age)
{
    bDebrisStarted = true;
    FRandomStream Random(int32(State.Serial) ^ GetTypeHash(GetActorLocation()));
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
    // P4-D: no stain of its own; a tactical hydrant's water is the standard water ground its break lays (ALDCombatDirector).
}

void ALDBreakableProp::UpdateDebris(double Age)
{
    // The fountain outlives the debris: it ends at SpraySeconds on its own.
    if (WaterJet && Age >= SpraySeconds)
    {
        WaterJet->DestroyComponent();
        WaterJet = nullptr;
    }
    // The whole debris life ends at DebrisSeconds exactly (no rounding of the fade ratio keeps a piece a frame longer).
    if (Age >= DebrisSeconds) { ClearFragments(); return; }
    const float Fade = float(FMath::Clamp((Age - FadeStartSeconds) / FadeSeconds, 0., 1.));
    if (Fade >= 1.) { ClearFragments(); return; }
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
}

void ALDBreakableProp::ClearFragments()
{
    for (const FFragment& Bit : Fragments)
    { if (UStaticMeshComponent* Part = Bit.Part.Get()) { Part->SetVisibility(false); } }
    Fragments.Reset();
}

void ALDBreakableProp::ClearDebris()
{
    ClearFragments();
    if (WaterJet) { WaterJet->DestroyComponent(); WaterJet = nullptr; }
    if (OverloadRing) { OverloadRing->DestroyComponent(); OverloadRing = nullptr; }
    if (OrbGlow) { OrbGlow->DestroyComponent(); OrbGlow = nullptr; }
    bDebrisStarted = false;
    bSettled = false;
}

double LDPropClearance::DeckWidthCm(const UWorld& World, const FVector& FootCm, double LimitCm)
{
    const UCharacterMovementComponent* Walk = GetDefault<ALDCharacter>()->GetCharacterMovement();
    if (!Walk || !FMath::IsFinite(LimitCm) || LimitCm <= 0. || FootCm.ContainsNaN()) { return -1.; }
    const double Step = Walk->MaxStepHeight, WalkableZ = Walk->GetWalkableFloorZ();
    const FCollisionObjectQueryParams StaticOnly(ECC_WorldStatic);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(LDPropDeck), true);
    // The first static face under At from a step above Z down to Below under it; false when there is none.
    const auto Under = [&](const FVector2D& At, double Z, double Below, FHitResult& Out)
    {
        return World.LineTraceSingleByObjectType(Out, FVector(At, Z + Step), FVector(At, Z - Below), StaticOnly, Query);
    };
    FHitResult Deck;
    if (!Under(FVector2D(FootCm), FootCm.Z, Step + 1., Deck) || Deck.ImpactNormal.Z < WalkableZ) { return -1.; }
    // One side of a chord from the foot: how far walkable support goes, and whether it ends open (a drop, or a thin rail with
    // a drop behind it) rather than against a wall or ground that goes on at deck height.
    const auto Side = [&](const FVector2D& Heading, double& OutCm)
    {
        FVector2D Last(FootCm);
        double LastZ = Deck.ImpactPoint.Z;
        for (double Along = SampleCm; Along <= LimitCm + SampleCm; Along += SampleCm)
        {
            const FVector2D At = FVector2D(FootCm) + Heading * Along;
            const double Waist = LastZ + Step + 40.;
            FHitResult Wall;
            if (World.LineTraceSingleByObjectType(Wall, FVector(Last, Waist), FVector(At, Waist), StaticOnly, Query)
                && Wall.ImpactNormal.Z < WalkableZ)
            {
                OutCm = Along - SampleCm + double(Wall.Time) * SampleCm;
                FHitResult Past;
                return !Under(FVector2D(Wall.ImpactPoint) + Heading * EdgeProbeCm, LastZ, DropCm, Past);
            }
            FHitResult Support;
            if (!Under(At, LastZ, Step + 1., Support) || Support.ImpactNormal.Z < WalkableZ)
            {
                // The support edge lies between the last supported sample and this one: bisect it to EdgePrecisionCm and keep
                // the supported end (never past the real edge), then read the deck's side face just under its top inside that
                // bracket for the exact edge when there is one.
                double Held = Along - SampleCm, Lost = Along;
                while (Lost - Held > EdgePrecisionCm)
                {
                    const double Mid = (Held + Lost) * .5;
                    FHitResult Probe;
                    if (Under(FVector2D(FootCm) + Heading * Mid, LastZ, Step + 1., Probe) && Probe.ImpactNormal.Z >= WalkableZ)
                    { Held = Mid; }
                    else { Lost = Mid; }
                }
                OutCm = Held;
                FHitResult Face;
                const double FaceZ = LastZ - 1.;
                if (World.LineTraceSingleByObjectType(Face, FVector(FVector2D(FootCm) + Heading * (Lost + 1.), FaceZ),
                    FVector(FVector2D(FootCm) + Heading * Held, FaceZ), StaticOnly, Query) && !Face.bStartPenetrating
                    && Face.Distance > UE_KINDA_SMALL_NUMBER && FVector2D::DotProduct(FVector2D(Face.ImpactNormal), Heading) > .5)
                {
                    OutCm = FMath::Clamp(FVector2D::DotProduct(FVector2D(Face.ImpactPoint) - FVector2D(FootCm), Heading), Held, Lost);
                }
                FHitResult Drop;
                return !Under(At, LastZ, DropCm, Drop);
            }
            Last = At;
            LastZ = Support.ImpactPoint.Z;
        }
        OutCm = LimitCm + SampleCm;
        return false;
    };
    double Narrowest = -1.;
    for (int32 Index = 0; Index < Directions; ++Index)
    {
        const double Angle = UE_DOUBLE_PI * double(Index) / double(Directions);
        const FVector2D Heading(FMath::Cos(Angle), FMath::Sin(Angle));
        double Ahead = 0., Behind = 0.;
        if (!Side(Heading, Ahead) || Ahead >= LimitCm || !Side(-Heading, Behind)) { continue; }
        // Read to a tenth of a centimetre, so a deck exactly at the limit is not narrow by a float residue.
        const double Width = FMath::RoundToDouble((Ahead + Behind) * 10.) / 10.;
        if (Width < LimitCm && (Narrowest < 0. || Width < Narrowest)) { Narrowest = Width; }
    }
    return Narrowest;
}

FLDPropClearance LDPropClearance::Judge(const UWorld& World, const FLDDemoWorldGeometry& Geometry, const FVector& FootCm,
    const FLDDemoPropParameters& Terms)
{
    FLDPropClearance Out;
    for (const FLDDemoWorldAnchor& Anchor : Geometry.Anchors)
    {
        const bool bCapture = Anchor.Kind == ELDDemoWorldAnchorKind::Capture;
        const bool bDelivery = Anchor.Kind == ELDDemoWorldAnchorKind::FinalDelivery || Anchor.Id.StartsWith(TEXT("final_delivery_"));
        FVector At;
        FString Ignored;
        if ((!bCapture && !bDelivery) || !Anchor.PositionCm.ToVector(At, Ignored)) { continue; }
        double& Nearest = bCapture ? Out.CaptureCm : Out.DeliveryCm;
        const double Cm = FVector::Dist2D(At, FootCm);
        if (Nearest < 0. || Cm < Nearest) { Nearest = Cm; }
    }
    Out.bNearCapture = Out.CaptureCm >= 0. && Out.CaptureCm < PropRationalCm(Terms.CaptureClearCm);
    Out.bNearDelivery = Out.DeliveryCm >= 0. && Out.DeliveryCm < PropRationalCm(Terms.DeliveryClearCm);
    Out.DeckWidthCm = DeckWidthCm(World, FootCm, PropRationalCm(Terms.BridgeClearWidthCm));
    Out.bNarrowBridge = Out.DeckWidthCm >= 0.;
    return Out;
}