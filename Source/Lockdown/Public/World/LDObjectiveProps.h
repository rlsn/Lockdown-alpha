#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"

class AActor;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;
struct FLDLobbyView;
struct FLDLockerView;
struct FLDObjectiveView;
struct FLDPublicMatchView;

// Phase 5A objective props (docs/systems/VFX.md §目标道具): the art catalog's finished props (FLDArtResolved::FindProp) standing
// for the public objectives — the final's emblem and delivery gate, the airdrop, the field and cold lockers, the F3 black box and
// dock, the F1 mini flags and the F2 arena fence. Pure presentation: every prop component never collides, overlaps, affects
// navigation or casts a shadow, and is placed from public views only. A missing prop keeps the look that stood before it (logged
// once per prop) and changes no rule.
namespace LDObjectiveProps
{
    inline constexpr const TCHAR* EmblemSpraycan = TEXT("p5a_emblem_spraycan");
    inline constexpr const TCHAR* GateTurnstile = TEXT("p5a_gate_turnstile");
    inline constexpr const TCHAR* AirdropBag = TEXT("p5a_airdrop_bag");
    inline constexpr const TCHAR* LockerSmart = TEXT("p5a_locker_smart");
    inline constexpr const TCHAR* ColdLocker = TEXT("p5a_cold_locker");
    inline constexpr const TCHAR* EscortCase = TEXT("p5a_escort_case");
    inline constexpr const TCHAR* EscortDock = TEXT("p5a_escort_dock");
    inline constexpr const TCHAR* MiniflagBanner = TEXT("p5a_miniflag_banner");
    inline constexpr const TCHAR* ArenaFence = TEXT("p5a_arena_fence");

    // The catalog prop's mesh, or null when this game instance has no resolved catalog or the catalog lacks the prop; the first
    // miss of each prop logs LD_OBJECTIVE_PROP_MISSING with Use (what keeps its previous look).
    LOCKDOWN_API UStaticMesh* FindMesh(const UObject& WorldContext, const TCHAR* Id, const TCHAR* Use);
    // No collision, overlap, navigation, shadow or decals.
    LOCKDOWN_API void MakePresentationOnly(UPrimitiveComponent& Component);
    // Constructor-time: a hidden movable presentation-only static mesh component of Owner.
    LOCKDOWN_API UStaticMeshComponent* CreateFixture(AActor& Owner, FName Name);
    // Runtime: the same, attached to Parent and registered (Outer owns it).
    LOCKDOWN_API UStaticMeshComponent* NewFixture(UObject& Outer, USceneComponent& Parent);
    // Puts Mesh on Component in its own art materials, one dynamic paint per slot (their Flash is the additive emissive glow,
    // their Tint the slot's base colour); false when Mesh is null.
    LOCKDOWN_API bool Dress(UStaticMeshComponent& Component, UStaticMesh* Mesh);
    // Every dynamic paint on Component.
    LOCKDOWN_API void Paints(const UStaticMeshComponent& Component, TArray<UMaterialInstanceDynamic*>& Out);
    LOCKDOWN_API void SetGlow(const UStaticMeshComponent& Component, const FLinearColor& Emissive);
    // Slots whose name reads as cloth, banner or tint (case-insensitive): the parts a faction colour may repaint.
    LOCKDOWN_API bool IsTintSlotName(const FString& SlotName);

    // The mesh-space point of a prop's footprint centre on its lowest face (the catalog's props are modelled origin-bottom-centred;
    // this keeps one that is not standing on its footprint).
    LOCKDOWN_API FVector FootprintPivot(const FBox& Bounds);
    // A prop's component transform for a placement of its footprint (Placement: its footprint centre, rotation and scale).
    LOCKDOWN_API FTransform OnFootprint(const FBox& Bounds, const FTransform& Placement);
    // A prop standing on the edge of the circle (CentreCm, RadiusCm) on the side towards TowardCm (the +X side when Toward is the
    // centre), its +X facing the centre; on the ground plane of CentreCm. Identity scale.
    LOCKDOWN_API FTransform EdgeFacingCentre(const FVector& CentreCm, double RadiusCm, const FVector& TowardCm);

    // F2 arena fence: banner segments SegmentCm long (the modelled ~240 cm) closing the approved circle; full height while the
    // arena is open, FenceStubCm stubs while it is only announced.
    constexpr double FenceSegmentCm = 240.;
    constexpr double FenceStubCm = 26.;
    constexpr int32 FenceMinSegments = 6;
    // Segments a closed ring of RadiusCm needs so none is longer than SegmentCm; 0 when the ring cannot be drawn.
    LOCKDOWN_API int32 FenceSegmentCount(double RadiusCm, double SegmentCm);
    // Each segment's footprint placement round the origin (ground plane): the chord between two neighbouring points of the circle,
    // its length along the mesh's long axis (LengthAlongY: the mesh's +Y, else +X) scaled to the chord, and its height scaled by
    // HeightScale. False (none) when the ring cannot be drawn.
    LOCKDOWN_API bool FenceSegments(double RadiusCm, double MeshLengthCm, bool bLengthAlongY, double HeightScale, TArray<FTransform>& Out);

    // The final's emblem lying on the ground: it hovers EmblemLiftCm (bobbing EmblemBobCm) over its public spot and turns slowly.
    constexpr double EmblemLiftCm = 38.;
    constexpr double EmblemBobCm = 7.;
    constexpr double EmblemBobHz = .55;
    constexpr double EmblemSpinDegPerSec = 55.;
    LOCKDOWN_API FTransform EmblemHover(double Seconds);
    // A breathing 0..1 swell at Hz.
    LOCKDOWN_API float Pulse(double Seconds, double Hz);
    LOCKDOWN_API FLinearColor EmblemGlow(double Seconds);

    // The public objective a contender carries now (the final's emblem, the F3 black box), from the public match only.
    enum class ECarried : uint8 { None, Emblem, EscortBox };
    LOCKDOWN_API ECarried CarriedBy(const FLDPublicMatchView& Public, const FGuid& Contender);
    // SC-06: a body wears what its contender carries only where the local observer already sees it — its own body, or a body
    // the local relay presents from its current observed frame — and only while that body is shown; never through fog.
    LOCKDOWN_API bool WearsCarried(ECarried Item, bool bOwnBody, bool bPresentedNow, bool bBodyShown);
    // The carried item's displayed size (its longest side) on the back: the emblem a little smaller than lying, the box ~52 cm.
    constexpr double CarriedEmblemCm = 34.;
    constexpr double CarriedBoxCm = 52.;
    constexpr double BackClearanceCm = 15.;
    // Its transform in the body pivot space (the capsule centre, +X the body's forward, feet at -HalfHeightCm) for a mesh of Bounds:
    // its thin horizontal side against the back, its footprint at a share of the body's height (the box lower, the can higher and
    // slanted), BackClearanceCm behind the body's centre line.
    LOCKDOWN_API FTransform BackMount(ECarried Item, const FBox& Bounds, double HalfHeightCm, double HeightCm);

    // F1 mini flag: the seat tint of whoever sprays it (else its winner); neutral when nobody does.
    LOCKDOWN_API FLinearColor FlagNeutral();
    LOCKDOWN_API FLinearColor FlagTint(const FLDObjectiveView& Flag, const FLDLobbyView& Lobby);

    // A delivery read on a gate or the F3 dock: none, running, or held by someone else in the circle.
    enum class ERead : uint8 { Idle, Running, Held };
    // The final's read: only with exactly one gate (no gate id is published with the read, never inferred from a marker).
    LOCKDOWN_API ERead GateRead(const FLDPublicMatchView& Public);
    LOCKDOWN_API ERead DockRead(const FLDObjectiveView& Escort);
    // The fixture's emissive feedback for a read: black when idle, a quick swell of RunningInk (the gate's gold, the dock's green)
    // while it runs, a slow live-red throb while it is held.
    LOCKDOWN_API FLinearColor ReadGlow(ERead Read, double Seconds, const FLinearColor& RunningInk);
    // A1: the gate's glow: its read's (ReadGlow, gold), breathing faster while a match-point contender carries the emblem
    // (an idle gate then throbs faint gold), plus a bright gold burst fading over GateBurstSeconds after a kill pushed the read
    // on (FlashAge seconds since; negative = none).
    constexpr double GateBurstSeconds = .5;
    constexpr double MatchPointBreathScale = 1.6;
    LOCKDOWN_API FLinearColor GateGlow(ERead Read, double Seconds, bool bMatchPoint, double FlashAge);
    // A1: a read's due time moving earlier by more than this (same read serial) is a kill's push.
    constexpr int64 GateBurstLeadMs = 200;
    LOCKDOWN_API bool IsReadPushed(int64 SeenDueAtMs, int64 DueAtMs);

    // A3: the carried item's motion on the back, on top of BackMount: a stride bounce (±CarryBounceCm at full run, scaled by
    // the body's ground speed over CarryRunCmPerSec), a fast fine shiver while it overheats, and one sharp tilt fading over
    // CarryJoltSeconds after a pickpocket stack (JoltAge seconds since; negative = none).
    constexpr double CarryBounceCm = 3.;
    constexpr double CarryRunCmPerSec = 600.;
    constexpr double CarryJoltSeconds = .45;
    struct FCarryJostle { double ZCm = 0.; double PitchDeg = 0.; double RollDeg = 0.; };
    LOCKDOWN_API FCarryJostle CarryJostle(double Seconds, double SpeedCmPerSec, bool bOverheated, double JoltAge);
    // The overheated emblem's glow on the back: a live-red shimmer instead of its gold.
    LOCKDOWN_API FLinearColor CarriedGlow(double Seconds, bool bOverheated);

    // A locker that left the public view before its close (field progress T) was opened; one leaving at its close expired.
    LOCKDOWN_API bool LockerOpened(const FLDLockerView& LastSeen, int64 FieldNowT);
}
