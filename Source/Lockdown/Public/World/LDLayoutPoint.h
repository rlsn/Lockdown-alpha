#pragma once

#include "CoreMinimal.h"
#include "Engine/TargetPoint.h"
#include "Audio/LDAudioTypes.h"
#include "LDLayoutPoint.generated.h"

// A saved layout point with editor-only previews. Its existing LDSceneAnchor/Member identity drives runtime placement.
UCLASS()
class LOCKDOWN_API ALDLayoutPoint : public ATargetPoint
{
    GENERATED_BODY()
public:
    ALDLayoutPoint();
    virtual void OnConstruction(const FTransform& Transform) override;
    // Opt in to the actual saved child roster rather than the template's default count.
    UPROPERTY(EditAnywhere, Category="Camp", meta=(ToolTip="Camp centre: use every attached member slot, preserving authored quantities and per-member approved tiers. Each whole-group spawn draws one species per tier present. The centre's prototype still supplies the whole-group refresh delay."))
    bool bUseAuthoredCampMembers = false;
    UPROPERTY(EditAnywhere, Category="Camp", meta=(ToolTip="Camp member: approved camp prototype providing this member's tier and AI; its species is drawn from that tier on each whole-group spawn. Empty inherits the parent centre's prototype. Layout Preview CharacterId is visual only."))
    FString CampMemberPrototypeId;
    // An optional place name (地名) for the area around this point: a spawn candidate is called after the nearest named point.
    // Presentation only; a point without an LDSceneAnchor/LDSceneMember tag carries no other meaning.
    UPROPERTY(EditAnywhere, Category="Place", meta=(ToolTip="Place name shown for spawn candidates nearest to this point (e.g. 小港). Add, move or delete named points freely; empty = not a place marker."))
    FString PlaceName;
    // The ambience bed of the same area (LDAudio::SelectAmbience): the local listener hears the bed of the nearest point that
    // has a place name or an ambience other than Street. Presentation only, like the place name.
    UPROPERTY(EditAnywhere, Category="Place", meta=(ToolTip="Ambience heard around this point (coast waves, mountain birds, school yard, street). The listener hears the nearest place or ambience point's bed; add points to shape the areas. Street on an unnamed point = not an ambience marker."))
    ELDAmbience Ambience = ELDAmbience::Street;
#if WITH_EDITOR
    virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
    virtual void PostEditImport() override;
private:
    void ConfigureCopy();
public:
#endif
#if WITH_EDITORONLY_DATA
    UPROPERTY(EditAnywhere, Category="Layout Preview", meta=(ToolTip="Editor preview only. Move this actor to change the runtime spawn position."))
    FString CharacterId;
    UPROPERTY(EditAnywhere, Category="Layout Preview") FString PropId;
    UPROPERTY(EditAnywhere, Category="Layout Preview") FString BasicShape;
    UPROPERTY(EditAnywhere, Category="Layout Preview") FVector PropScale = FVector::OneVector;
    UPROPERTY(EditAnywhere, Category="Layout Preview") FVector PropOffset = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, Category="Layout Preview") float RadiusCm = 0;
    UPROPERTY(EditAnywhere, Category="Layout Preview") FLinearColor PreviewTint = FLinearColor::White;
    UPROPERTY() TObjectPtr<class ULDArtCatalog> PreviewCatalog;
    UPROPERTY(VisibleAnywhere, Category="Layout Preview") TObjectPtr<class ULDHumanoidVisualComponent> BodyPreview;
    UPROPERTY(VisibleAnywhere, Category="Layout Preview") TObjectPtr<class UStaticMeshComponent> PropPreview;
    UPROPERTY(VisibleAnywhere, Category="Layout Preview") TObjectPtr<class UInstancedStaticMeshComponent> RangePreview;
#endif
};
