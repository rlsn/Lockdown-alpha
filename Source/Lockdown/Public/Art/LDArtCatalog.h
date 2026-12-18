#pragma once
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Art/LDArtTypes.h"
#include "Development/LDDemoContentIds.h"
#include "LDArtCatalog.generated.h"

class UAnimSequence;
class USkeletalMesh;
class UStaticMesh;
class ULDBasketballMotionSet;

namespace LDArt
{
    // The camp looks in art_assets.json order, one distinct body each; FLDArtResolved::ForMonster maps every species onto
    // one of them. Low has two bodies (scavenger, promoter); each other tier one; the Boss its own.
    struct FMonsterLookSlot
    {
        const TCHAR* Creature;
        ELDDemoMonsterId Id;
    };
    inline constexpr FMonsterLookSlot MonsterLooks[] = {
        {TEXT("monster_scavenger"), ELDDemoMonsterId::MonsterScavenger}, {TEXT("monster_guardian"), ELDDemoMonsterId::MonsterGuardian},
        {TEXT("monster_dean"), ELDDemoMonsterId::MonsterDean}, {TEXT("monster_advisor"), ELDDemoMonsterId::MonsterAdvisor},
        {TEXT("monster_promoter"), ELDDemoMonsterId::MonsterPromoter}, {TEXT("monster_rider"), ELDDemoMonsterId::MonsterRider},
        {TEXT("monster_cook"), ELDDemoMonsterId::MonsterCook}, {TEXT("monster_director"), ELDDemoMonsterId::MonsterDirector} };
    inline constexpr int32 MonsterLookCount = UE_ARRAY_COUNT(MonsterLooks);
}

USTRUCT()
struct LOCKDOWN_API FLDArtAnimation
{
    GENERATED_BODY()
    UPROPERTY(VisibleAnywhere) ELDArtAnim State = ELDArtAnim::Count;
    // Hard reference: the cooked catalog carries every clip. In place, no root motion.
    UPROPERTY(VisibleAnywhere) TObjectPtr<UAnimSequence> Sequence;
    // Idle and Run loop; every other state plays once and holds its last pose.
    UPROPERTY(VisibleAnywhere) bool bLoop = false;
    // Authored rate that makes the clip read as intended (Hit ends within 0.3 s); callers may scale it further.
    UPROPERTY(VisibleAnywhere) float PlayRate = 1.f;
    // Attack and Cast only: clip time at rate 1 when the blow or the cast lands; zero otherwise.
    UPROPERTY(VisibleAnywhere) float ImpactSec = 0.f;
    // Provenance: the clip name in the source pack, and why it stands in for a missing exact clip (empty if exact).
    UPROPERTY(VisibleAnywhere) FString SourceClip;
    UPROPERTY(VisibleAnywhere) FString SubstituteNote;
};

// A part worn on a body: a rigid prop on a socket of the body mesh (the Boss's ladle) or a skinned garment on the body
// skeleton that follows the body pose (the Boss's cloth cape). Display only, like the body: no collision, no picking.
USTRUCT()
struct LOCKDOWN_API FLDArtAttachment
{
    GENERATED_BODY()
    UPROPERTY(VisibleAnywhere) FString Id;
    // Exactly one of the two meshes is set.
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMesh> StaticMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMesh> SkinnedMesh;
    // Static parts only: the body mesh socket (or bone) the part hangs from.
    UPROPERTY(VisibleAnywhere) FName Socket;
    // Material slots of this part that take the identity tint, like FLDArtCharacter::TintSlots.
    UPROPERTY(VisibleAnywhere) TArray<FName> TintSlots;
};

USTRUCT()
struct LOCKDOWN_API FLDArtCharacter
{
    GENERATED_BODY()
    UPROPERTY(VisibleAnywhere) FString Id;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMesh> Mesh;
    // Mesh pose relative to the body capsule centre: the yaw that makes the model face the actor's +X, a uniform scale
    // to the displayed height and the feet on the capsule bottom. Display only; capsule and gameplay sizes are unchanged.
    UPROPERTY(VisibleAnywhere) FTransform MeshTransform;
    // Displayed height from the feet to the top of the head after MeshTransform, for overhead labels.
    UPROPERTY(VisibleAnywhere) float HeightCm = 0.f;
    // Material slots that take the identity tint through ULDArtCatalog::TintParameter: the seat palette for contenders,
    // the camp tier tint for NPCs. Every other slot keeps its imported colour. The body or one of its attachments
    // carries at least one tint slot.
    UPROPERTY(VisibleAnywhere) TArray<FName> TintSlots;
    // Parts worn on the body, drawn and flashed with it.
    UPROPERTY(VisibleAnywhere) TArray<FLDArtAttachment> Attachments;
    // Bone in the right hand for hand-anchored effects.
    UPROPERTY(VisibleAnywhere) FName HandBone;
    // Ground speed (cm/s, after MeshTransform) at which Run at rate 1 shows no foot sliding: play rate = speed / this.
    UPROPERTY(VisibleAnywhere) float RunSpeedCmPerSec = 0.f;
    // One entry per state in ELDArtAnim order; Spawn may be absent.
    UPROPERTY(VisibleAnywhere) TArray<FLDArtAnimation> Animations;
    // Optional authored basketball locomotion, actions and non-colliding ball; shared by owned bodies and proxies.
    UPROPERTY(VisibleAnywhere) TObjectPtr<ULDBasketballMotionSet> BasketballMotion;
    // Null when the state has no clip (only Spawn may be missing in a resolved catalog).
    const FLDArtAnimation* Find(ELDArtAnim State) const;
};

USTRUCT()
struct LOCKDOWN_API FLDArtSeatLook
{
    GENERATED_BODY()
    UPROPERTY(VisibleAnywhere) uint8 Seat = 0;
    UPROPERTY(VisibleAnywhere) FString Character;
};

USTRUCT()
struct LOCKDOWN_API FLDArtMonsterLook
{
    GENERATED_BODY()
    // ELDDemoMonsterId of the camp tier.
    UPROPERTY(VisibleAnywhere) uint8 CreatureId = 0;
    UPROPERTY(VisibleAnywhere) FString Character;
};

USTRUCT()
struct LOCKDOWN_API FLDArtProp
{
    GENERATED_BODY()
    UPROPERTY(VisibleAnywhere) FString Id;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMesh> Mesh;
    // A prop that may stand between the camera and a body: its own tagged component, materials with FadeParameter.
    UPROPERTY(VisibleAnywhere) bool bFadeable = false;
};

USTRUCT()
struct LOCKDOWN_API FLDArtDecoration
{
    GENERATED_BODY()
    UPROPERTY(VisibleAnywhere) FString Prop;
    UPROPERTY(VisibleAnywhere) ELDArtZone Zone = ELDArtZone::Count;
    // Blocker zone only: the world blocker this prop draws in place of its generated block; empty for every other zone.
    UPROPERTY(VisibleAnywhere) FString Blocker;
    // Derived from the saved Demo scene (cm). The visual itself never collides or affects navigation.
    UPROPERTY(VisibleAnywhere) FTransform Transform;
};

// Lookups into a resolved catalog; valid while that catalog is alive.
struct LOCKDOWN_API FLDArtResolved
{
    const FLDArtCharacter* Seats[LDArt::SeatCount] = {};
    TMap<uint8, const FLDArtCharacter*> Monsters;
    // The airdrop crate and its transform relative to the drop point (footprint centre on the ground).
    const FLDArtProp* AirdropCrate = nullptr;
    FTransform AirdropTransform;
    // Every catalog prop by id (Phase 5A objective and thrown props look theirs up; null when absent).
    TMap<FString, const FLDArtProp*> PropsById;
    const FLDArtProp* FindProp(const FString& Id) const;
    // Null for a seat outside the roster or an unknown camp tier.
    const FLDArtCharacter* ForSeat(uint8 Seat) const;
    const FLDArtCharacter* ForMonster(uint8 CreatureId) const;
};

// Typed Demo art table imported from SourceData\Art\art_assets.json by Scripts\ImportDemoArt.ps1: the body of every
// seat and camp tier (imported glTF packs, or authored bodies kept as finished assets in their body folder), their clips per
// presentation state and worn parts. Decoration placements are a derived index of the saved Demo map.
// The game resolves it once at startup; any missing entry is an explicit error, never a silent default.
UCLASS()
class LOCKDOWN_API ULDArtCatalog : public UDataAsset
{
    GENERATED_BODY()
public:
    static constexpr const TCHAR* AssetPath = TEXT("/Game/Lockdown/Art/DA_DemoArt.DA_DemoArt");
    // Vector parameters of every art material: the identity tint (tint slots) and an additive emissive hit flash.
    static constexpr const TCHAR* TintParameter = TEXT("Tint");
    static constexpr const TCHAR* FlashParameter = TEXT("Flash");
    // Fadeable props: scalar 0 opaque .. 1 faintest (dithered, no translucency sorting), on components tagged FadeableTag.
    // At LDFade 1 a pixel survives with probability 1 - LDFadeStrength (default 0.9, i.e. about one pixel in ten).
    static constexpr const TCHAR* FadeParameter = TEXT("LDFade");
    static constexpr const TCHAR* FadeStrengthParameter = TEXT("LDFadeStrength");
    static constexpr const TCHAR* FadeableTag = TEXT("LDFadeable");
    UPROPERTY(VisibleAnywhere) TArray<FLDArtCharacter> Characters;
    // Exactly one entry per seat 0..7, in seat order.
    UPROPERTY(VisibleAnywhere) TArray<FLDArtSeatLook> Seats;
    // Exactly one entry per camp tier; NPC bodies differ from every seat body and from each other.
    UPROPERTY(VisibleAnywhere) TArray<FLDArtMonsterLook> Monsters;
    UPROPERTY(VisibleAnywhere) TArray<FLDArtProp> Props;
    UPROPERTY(VisibleAnywhere) TArray<FLDArtDecoration> Decorations;
    // Blockers wholly off the arena floor (the boundary walls) that Outside decorations draw instead of their block.
    UPROPERTY(VisibleAnywhere) TArray<FString> HiddenBlockers;
    // The airdrop crate prop and its transform relative to the drop point.
    UPROPERTY(VisibleAnywhere) FString AirdropProp;
    UPROPERTY(VisibleAnywhere) FTransform AirdropTransform;
    bool Resolve(FLDArtResolved& Out, FString& Error) const;
};
