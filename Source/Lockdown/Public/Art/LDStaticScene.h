#pragma once
#include "CoreMinimal.h"
#include "Art/LDArtCatalog.h"

class AStaticMeshActor;
class UStaticMeshComponent;
class UWorld;
struct FLDDemoWorldGeometry;

// Saved standard actors are the authoring source. The art catalog carries a derived, read-only scene index.
namespace LDStaticScene
{
    inline const FName VisualTag(TEXT("LDSceneVisual"));
    inline const FName CollisionTag(TEXT("LDSceneCollision"));
    inline const FName HiddenTag(TEXT("LDSceneHiddenGeometry"));
    LOCKDOWN_API FString Value(const AActor& Actor, const TCHAR* Prefix);
    LOCKDOWN_API UStaticMeshComponent* Collision(AStaticMeshActor& Actor);
    LOCKDOWN_API UStaticMeshComponent* Collision(const AStaticMeshActor& Actor);
    LOCKDOWN_API TArray<UStaticMeshComponent*> Visuals(const UWorld& World);
    LOCKDOWN_API bool Read(const UWorld& World, const ULDArtCatalog& Assets,
        TArray<FLDArtDecoration>& Placements, TArray<FString>& Hidden, FString& Error);
    LOCKDOWN_API bool Validate(const UWorld& World, const ULDArtCatalog& Index, FString& Error);
    // Applies saved standard object transforms to the typed base. Does not approve or commit edited geometry.
    LOCKDOWN_API bool ProjectGeometry(const UWorld& World, const FLDDemoWorldGeometry& Base,
        FLDDemoWorldGeometry& Out, FString& Error, bool bForPlay = false);
    // Build the current level's layout without requiring an imported visual index or an identical baked layout.
    // Native collision remains authoritative for added meshes and transformed collision components.
    LOCKDOWN_API bool ProjectRuntimeGeometry(const UWorld& World, const FLDDemoWorldGeometry& Base,
        FLDDemoWorldGeometry& Out, FString& Error);
    // The definition id of a copied mini flag or locker point (its tag repeats the original id), derived from the
    // saved object name; the projection and the layout-point refresh both use it.
    LOCKDOWN_API FString OptionalCopyId(const FString& Id, const FString& ObjectName);
    // The identity of a camp member home: "<camp>_<slot>" of the camp centre it is attached to, so a copied camp's
    // members never repeat the original's ids whatever their saved LDSceneMember tag says; the saved tag otherwise.
    // OutSlot is the slot when the id derives from the camp, INDEX_NONE otherwise. False only for an authored camp
    // member without a nonnegative integer slot. The projection and the layout-point refresh both use it.
    LOCKDOWN_API bool CampMemberId(const AActor& Member, const FLDDemoWorldGeometry& Base, FString& OutId, int32& OutSlot, FString& Error);
    LOCKDOWN_API bool ValidateGeometry(const UWorld& World, const FLDDemoWorldGeometry& Base, FString& Error);
}
