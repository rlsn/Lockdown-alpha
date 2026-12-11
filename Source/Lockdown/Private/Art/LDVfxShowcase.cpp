#include "Art/LDVfxShowcase.h"

#include "Animation/AnimSequence.h"
#include "Character/LDImpactFx.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/WidgetComponent.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "UI/LDUIFonts.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

ALDVfxShowcase::ALDVfxShowcase()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickInterval = .04f;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Stage")));

    Performer = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("NPC"));
    Performer->SetupAttachment(RootComponent);
    Performer->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Performer->SetCanEverAffectNavigation(false);
    Performer->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
    Performer->SetAnimationMode(EAnimationMode::AnimationSingleNode);
#if WITH_EDITOR
    Performer->SetUpdateAnimationInEditor(true);
#endif

    Sign = CreateDefaultSubobject<UWidgetComponent>(TEXT("ChineseSign"));
    Sign->SetupAttachment(RootComponent);
    Sign->SetRelativeLocation(FVector(0, 0, 430));
    Sign->SetRelativeScale3D(FVector(.56f));
    Sign->SetDrawSize(FVector2D(560, 220));
    Sign->SetBlendMode(EWidgetBlendMode::Opaque);
    Sign->SetTwoSided(true);
    Sign->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Sign->SetCanEverAffectNavigation(false);
    Sign->SetEditTimeUsable(true);
    Sign->SetTickWhenOffscreen(true);
    Sign->SetManuallyRedraw(true);
    Sign->SetVisibility(false);
}

void ALDVfxShowcase::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    RefreshDisplay();
}

void ALDVfxShowcase::BeginPlay()
{
    Super::BeginPlay();
    RefreshDisplay();
}

void ALDVfxShowcase::RefreshDisplay()
{
    StopPreview();
    if (Sign->GetSlateWidget().IsValid()) { Sign->SetSlateWidget(nullptr); }
    bDisplayInitialized = true;
    Performer->SetSkeletalMeshAsset(Mesh);
    Performer->SetRelativeTransform(BodyTransform);
#if WITH_EDITOR
    Performer->SetUpdateAnimationInEditor(true);
#endif
    if (Idle)
    {
        Performer->PlayAnimation(Idle, true);
#if WITH_EDITOR
        if (GetWorld() && GetWorld()->WorldType == EWorldType::Editor && FApp::CanEverRender())
        {
            Performer->TickAnimation(0.f, false);
            Performer->RefreshBoneTransforms();
        }
#endif
    }
}

void ALDVfxShowcase::RebuildSign()
{
    Sign->SetSlateWidget(
        SNew(SBorder)
        .Padding(FMargin(19, 10))
        .BorderBackgroundColor(FLinearColor(.026f, .040f, .060f, .96f))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock)
                .Text(Title)
                .Font(LDUIFonts::Font(LDUIFonts::ERole::Strong, 30))
                .ColorAndOpacity(Accent)
                .WrapTextAt(520.f)
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 5, 0, 0)
            [
                SNew(STextBlock)
                .Text(Trigger)
                .Font(LDUIFonts::Font(LDUIFonts::ERole::Body, 21))
                .ColorAndOpacity(FLinearColor(.9f, .93f, .98f))
                .WrapTextAt(520.f)
            ]
        ]);
    Sign->RequestRedraw();
}

void ALDVfxShowcase::StopPreview()
{
    for (UNiagaraComponent* Effect : Previews)
    {
        if (IsValid(Effect)) { Effect->DestroyComponent(); }
    }
    Previews.Reset();
    LayerStartedAt.Reset();
    bPreviewing = false;
    Sign->SetVisibility(false);
}

void ALDVfxShowcase::RestartCycle()
{
    for (UNiagaraComponent* Effect : Previews)
    {
        if (IsValid(Effect)) { Effect->DeactivateImmediate(); }
    }
    LayerStartedAt.Init(-1.f, EffectLayers.Num());
    Elapsed = 0.f;
    bPlayingAction = false;
    if (Idle) { Performer->PlayAnimation(Idle, true); }
}

void ALDVfxShowcase::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (GetWorld()) { AdvancePreview(DeltaSeconds, GetWorld()->ViewLocationsRenderedLastFrame); }
}

#if WITH_EDITOR
void ALDVfxShowcase::TickEditorPreview(float DeltaSeconds, TConstArrayView<FVector> Views)
{
    if (!bDisplayInitialized) { RefreshDisplay(); }
    const float Step = FMath::Clamp(DeltaSeconds, 0.f, .35f);
    if (bPreviewing && Step > 0.f)
    {
        Performer->TickAnimation(Step, false);
        Performer->RefreshBoneTransforms();
        const int32 Ticks = FMath::Max(1, FMath::CeilToInt(Step * 30.f));
        for (UNiagaraComponent* Effect : Previews)
        {
            if (IsValid(Effect) && Effect->IsActive()) { Effect->AdvanceSimulation(Ticks, Step / float(Ticks)); }
        }
    }
    AdvancePreview(Step, Views);
    if (bPreviewing)
    {
        if (!Sign->GetRenderTarget()) { Sign->UpdateWidget(); }
        Sign->TickComponent(Step, LEVELTICK_ViewportsOnly, &Sign->PrimaryComponentTick);
    }
}
#endif

void ALDVfxShowcase::AdvancePreview(float DeltaSeconds, TConstArrayView<FVector> Views)
{
    if (!FApp::CanEverRender() || EffectLayers.IsEmpty() || !GetWorld()) { return; }

    const FVector Origin = GetActorLocation();
    TOptional<FVector> Closest;
    double DistanceSq = FMath::Square(double(PreviewDistanceCm));
    const auto ConsiderView = [&Closest, &DistanceSq, &Origin](const FVector& View)
    {
        const double Candidate = FVector::DistSquared(View, Origin);
        if (Candidate < DistanceSq)
        {
            Closest = View;
            DistanceSq = Candidate;
        }
    };
    for (const FVector& View : Views)
    {
        ConsiderView(View);
    }
    if (!Closest.IsSet())
    {
        if (bPreviewing) { StopPreview(); }
        return;
    }

    // Level streaming can release the widget while the exhibit actor stays loaded.
    if (!Sign->GetSlateWidget().IsValid()) { RebuildSign(); }
    FVector SignFacing = Closest.GetValue() - Sign->GetComponentLocation();
    SignFacing.Z *= .48;
    if (!SignFacing.IsNearlyZero()) { Sign->SetWorldRotation(SignFacing.Rotation()); }
    if (!bPreviewing)
    {
        bPreviewing = true;
        Sign->SetVisibility(true);
        Sign->RequestRedraw();
        Previews.SetNum(EffectLayers.Num());
        RestartCycle();
    }

    Elapsed += DeltaSeconds;
    if (!bContinuous && Elapsed >= RepeatSeconds) { RestartCycle(); }
    if (Action && !bPlayingAction && Elapsed >= ActionLeadSeconds)
    {
        Performer->PlayAnimation(Action, false);
        bPlayingAction = true;
    }
    for (int32 Index = 0; Index < EffectLayers.Num(); ++Index)
    {
        const FLDVfxShowcaseLayer& Layer = EffectLayers[Index];
        UNiagaraComponent* Effect = Previews[Index];
        const bool bFirstFinished = Index == 0 || (Previews[0] && Previews[0]->IsComplete());
        if (LayerStartedAt[Index] < 0.f && Elapsed >= Layer.DelaySeconds && (!Layer.bAfterFirstLayer || bFirstFinished))
        {
            StartLayer(Index);
        }
        else if (Effect && Layer.bDrainAfterEffect && Effect->IsActive() && Elapsed >= LayerStartedAt[Index] + EffectSeconds)
        {
            Effect->Deactivate();
        }
        else if (Effect && bContinuous && Effect->IsComplete())
        {
            Effect->Activate(true);
        }
        else if (Effect && Layer.Placement == ELDVfxShowcasePlacement::Travel)
        {
            ConfigureLayer(*Effect, Layer);
        }
    }
}

void ALDVfxShowcase::StartLayer(int32 Index)
{
    const FLDVfxShowcaseLayer& Layer = EffectLayers[Index];
    if (!Layer.System) { return; }
#if WITH_EDITOR
    if (!Layer.System->IsReadyToRun() && !Layer.System->PollForCompilationComplete()) { return; }
#endif

    UNiagaraComponent* Effect = Previews[Index];
    if (!Effect)
    {
        Effect = NewObject<UNiagaraComponent>(this, NAME_None, RF_Transient);
        Effect->SetAutoActivate(false);
        Effect->SetAsset(Layer.System);
        Effect->SetForceSolo(true);
        if (Layer.SourceOverrides)
        {
            Layer.SourceOverrides->GetOverrideParameters().CopyParametersTo(Effect->GetOverrideParameters(), false);
        }
        Effect->SetupAttachment(Layer.Placement == ELDVfxShowcasePlacement::Surface
            ? static_cast<USceneComponent*>(Performer) : RootComponent.Get());
        Effect->SetAbsolute(false, true, true);
        Effect->RegisterComponent();
        Previews[Index] = Effect;
    }
    ConfigureLayer(*Effect, Layer);
    Effect->Activate(true);
    if (Effect->IsActive()) { LayerStartedAt[Index] = Elapsed; }
#if WITH_EDITOR
    if (GetWorld() && GetWorld()->WorldType == EWorldType::Editor) { Effect->SetComponentTickEnabled(false); }
#endif
}

void ALDVfxShowcase::ConfigureLayer(UNiagaraComponent& Component, const FLDVfxShowcaseLayer& Layer) const
{
    const FVector Foot = GetActorLocation();
    const FVector Forward = GetActorForwardVector();
    const FVector Chest = Foot + FVector::UpVector * (.6f * BodyHeightCm);
    FVector Start = Foot, End = Foot + Forward * Layer.WidthCm, At = Foot;
    switch (Layer.Placement)
    {
    case ELDVfxShowcasePlacement::Body:
    case ELDVfxShowcasePlacement::Surface:
        End = Chest;
        At = Chest;
        break;
    case ELDVfxShowcasePlacement::Incoming:
        Start = Chest + Forward * FMath::Max(Layer.WidthCm, 100.f);
        End = At = Chest;
        break;
    case ELDVfxShowcasePlacement::Cast:
        Start = At = !HandBone.IsNone() && Performer->DoesSocketExist(HandBone) ? Performer->GetSocketLocation(HandBone) : Chest;
        End = Start + Forward * Layer.WidthCm;
        break;
    case ELDVfxShowcasePlacement::Travel:
        At = Chest + Forward * FMath::Lerp(-.8f, 1.f, FMath::Clamp(Elapsed / FMath::Max(EffectSeconds, .1f), 0.f, 1.f)) * Layer.WidthCm;
        Start = At;
        End = At + Forward * 100.f;
        break;
    default:
        break;
    }

    const FRotator Orientation = Layer.SourceOverrides ? Layer.SourceOverrides->GetComponentRotation() : GetActorRotation();
    const FVector Scale = Layer.SourceOverrides ? Layer.SourceOverrides->GetComponentScale() : FVector::OneVector;
    Component.SetWorldLocationAndRotation(At, Orientation);
    Component.SetWorldScale3D(Scale * Layer.Scale);
    if (Layer.System->GetOutermost()->GetName().StartsWith(TEXT("/Game/Lockdown/Art/VFX/Niagara/ReactionScale80/")))
    {
        ULDImpactFxSubsystem::ApplyFogAndFreezeVisualSize(Component);
    }
    if (Layer.SourceOverrides) { return; }
    const FNiagaraUserRedirectionParameterStore& Parameters = Layer.System->GetExposedParameters();
    const auto Has = [&Parameters](const FNiagaraTypeDefinition& Type, const TCHAR* Name)
    {
        return Parameters.IndexOf(FNiagaraVariable(Type, FName(Name))) != INDEX_NONE;
    };
    const auto Float = [&Component, &Has](const TCHAR* Name, float Value)
    {
        if (Has(FNiagaraTypeDefinition::GetFloatDef(), Name)) { Component.SetVariableFloat(FName(Name), Value); }
    };
    const auto Vec3 = [&Component, &Has](const TCHAR* Name, const FVector& Value)
    {
        if (Has(FNiagaraTypeDefinition::GetVec3Def(), Name)) { Component.SetVariableVec3(FName(Name), Value); }
    };
    Vec3(TEXT("User.Start"), Start);
    Vec3(TEXT("User.End"), End);
    Float(TEXT("User.Width"), Layer.WidthCm);
    Float(TEXT("User.Duration"), (bContinuous || Layer.bDrainAfterEffect) ? 10000.f : EffectSeconds);
    Float(TEXT("User.Intensity"), 2.2f);
    Float(TEXT("User.Focus"), 1.f);
    if (Has(FNiagaraTypeDefinition::GetVec4Def(), TEXT("User.GroundLayout")))
    {
        Component.SetVariableVec4(TEXT("User.GroundLayout"), FVector4(0, 0, 0, 0));
    }
    if (Layer.bUseTint && Has(FNiagaraTypeDefinition::GetColorDef(), TEXT("User.Tint")))
    {
        Component.SetVariableLinearColor(TEXT("User.Tint"), Layer.Tint);
    }
}
