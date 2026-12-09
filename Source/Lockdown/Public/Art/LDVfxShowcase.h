#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDVfxShowcase.generated.h"

class UAnimSequence;
class UNiagaraComponent;
class UNiagaraSystem;
class USkeletalMesh;
class USkeletalMeshComponent;
class UWidgetComponent;

UENUM(BlueprintType)
enum class ELDVfxShowcasePlacement : uint8
{
    Ground, Body, Surface, Incoming, Cast, Travel
};

USTRUCT(BlueprintType)
struct FLDVfxShowcaseLayer
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preview") TObjectPtr<UNiagaraSystem> System;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preview") TObjectPtr<UNiagaraComponent> SourceOverrides;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preview") ELDVfxShowcasePlacement Placement = ELDVfxShowcasePlacement::Ground;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preview", meta=(ClampMin="1")) float WidthCm = 180.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preview", meta=(ClampMin="0.01")) float Scale = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preview") FLinearColor Tint = FLinearColor::White;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preview") bool bUseTint = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preview") bool bAfterFirstLayer = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preview") bool bDrainAfterEffect = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Preview", meta=(ClampMin="0")) float DelaySeconds = 0.f;
};

/** Idle or animated character and repeated Niagara samples for the effect display level. */
UCLASS()
class LOCKDOWN_API ALDVfxShowcase : public AActor
{
    GENERATED_BODY()

public:
    ALDVfxShowcase();
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void BeginPlay() override;
#if WITH_EDITOR
    void TickEditorPreview(float DeltaSeconds, TConstArrayView<FVector> Views);
#endif

    UPROPERTY(EditAnywhere, Category="Showcase") FText Title;
    UPROPERTY(EditAnywhere, Category="Showcase") FText Trigger;
    UPROPERTY(EditAnywhere, Category="Showcase") FLinearColor Accent = FLinearColor(.35f, .76f, .94f);
    UPROPERTY(EditAnywhere, Category="Showcase") TArray<FLDVfxShowcaseLayer> EffectLayers;
    UPROPERTY(EditAnywhere, Category="Showcase", meta=(ClampMin="1")) float RepeatSeconds = 4.f;
    UPROPERTY(EditAnywhere, Category="Showcase", meta=(ClampMin="0.1")) float EffectSeconds = .7f;
    UPROPERTY(EditAnywhere, Category="Showcase", meta=(ClampMin="0")) float ActionLeadSeconds = 0.f;
    UPROPERTY(EditAnywhere, Category="Showcase") bool bContinuous = false;
    UPROPERTY(EditAnywhere, Category="Showcase", meta=(ClampMin="100")) float PreviewDistanceCm = 2900.f;
    UPROPERTY(EditAnywhere, Category="Showcase|Actor") TObjectPtr<USkeletalMesh> Mesh;
    UPROPERTY(EditAnywhere, Category="Showcase|Actor") FTransform BodyTransform;
    UPROPERTY(EditAnywhere, Category="Showcase|Actor", meta=(ClampMin="20")) float BodyHeightCm = 170.f;
    UPROPERTY(EditAnywhere, Category="Showcase|Actor") TObjectPtr<UAnimSequence> Idle;
    UPROPERTY(EditAnywhere, Category="Showcase|Actor") TObjectPtr<UAnimSequence> Action;
    UPROPERTY(EditAnywhere, Category="Showcase|Actor") FName HandBone;

private:
    void RefreshDisplay();
    void RebuildSign();
    void AdvancePreview(float DeltaSeconds, TConstArrayView<FVector> Views);
    void StopPreview();
    void RestartCycle();
    void StartLayer(int32 Index);
    void ConfigureLayer(UNiagaraComponent& Component, const FLDVfxShowcaseLayer& Layer) const;

    UPROPERTY(VisibleAnywhere, Category="Showcase") TObjectPtr<USkeletalMeshComponent> Performer;
    UPROPERTY(VisibleAnywhere, Category="Showcase") TObjectPtr<UWidgetComponent> Sign;
    UPROPERTY(Transient) TArray<TObjectPtr<UNiagaraComponent>> Previews;
    TArray<float> LayerStartedAt;
    bool bPreviewing = false;
    bool bPlayingAction = false;
    bool bDisplayInitialized = false;
    float Elapsed = 0.f;
};
