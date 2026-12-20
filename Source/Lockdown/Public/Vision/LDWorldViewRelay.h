#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "World/LDWorldQueryTypes.h"
#include "Vision/LDViewTypes.h"
#include "Framework/LDCaptureTypes.h"
#include "UObject/ObjectKey.h"
#include "LDWorldViewRelay.generated.h"
class ULDHumanoidVisualComponent;
class ULDFlightTrailComponent;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UPrimitiveComponent;
class ALDPlayerController;
class ALDRecoveryOrbMarker;
class UTexture2D;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMeshComponent;
class UDecalComponent;
class FLDDemoContentSnapshot;
struct FLDLocalGroundFog;
class FLDSightGeometry;
struct FLDCreationFootprint;
namespace LDFogDistanceField { class FUploadBuffers; }

enum class ELDObservedViewStatus : uint8 { Unavailable, Current, Stale };
enum class ELDObservedClearReason : uint8
{
    Conceal, FullSetRemoved, ObservedDeath, Timeout, ObserverReset, MatchReset, Disconnected, MatchEnded, ProtocolRejected
};

struct FLDObservedClear
{
    FGuid Handle;
    uint32 ObservationEpoch = 0;
    ELDObservedClearReason Reason = ELDObservedClearReason::Conceal;
    // ObservedDeath only: the killing blow's reaction, shown on the falling copy (0 = none).
    uint8 Reaction = 0;
    uint8 ReactionElement = 0;
    float ReactionAgeSeconds = 0.f;
    double ReactionAtServerSec = 0.;
};

struct FLDObservedFrameRead
{
    const FLDWorldView* Frame = nullptr;
    ELDObservedViewStatus Status = ELDObservedViewStatus::Unavailable;
    uint64 LocalSerial = 0;
};

// Approved public definitions that a received unit may reference; unknown references are protocol errors.
struct LOCKDOWN_API FLDObservedCatalog
{
    uint8 MaxLevel = 0;
    double RecoveryPackRadiusCm = 0.;
    TSet<uint8> Creatures;
    // P1-B 空地吸附威胁优先级: the creatures of the 画饼老板 boss row (ELDDemoCampTier::Boss), ranked above other camp members.
    TSet<uint8> BossCreatures;
    // #198: every approved ability is a Q/W/E active, a cast source or a slot a visible contender shows.
    TSet<uint8> Abilities;
    bool Build(const FLDDemoContentSnapshot& Content, FString& Error);
    bool Accepts(const FLDObservedUnitView& Unit, FString& Error) const;
};

// Owner-local acceptance of full views, concealments and terminations under one ordering cursor.
class LOCKDOWN_API FLDObservedFrameReceiver
{
public:
    enum class EResult : uint8 { Applied, Stale, Rejected };
    // Clean-link receive timeout; SetStaleAfter widens it with the measured arrival jitter (LDObservedPresentation::Timing).
    static constexpr double StaleAfterSeconds = 0.25;
    void SetStaleAfter(double Seconds) { StaleAfter = FMath::Max(Seconds, StaleAfterSeconds); }
    double GetStaleAfter() const { return StaleAfter; }
    EResult AcceptFull(const FLDWorldView& View, const FLDWorldRevision& ExpectedWorld, const FLDObservedCatalog& Catalog,
        double NowSeconds, TArray<FLDObservedClear>& Cleared, FString& Error);
    EResult AcceptConceal(const FLDObservedConceal& Notice, TArray<FLDObservedClear>& Cleared, FString& Error);
    EResult AcceptTermination(const FLDObservedTerminationNotice& Notice, TArray<FLDObservedClear>& Cleared, FString& Error);
    bool Tick(double NowSeconds, TArray<FLDObservedClear>& Cleared);
    void Reset(ELDObservedClearReason Reason, TArray<FLDObservedClear>& Cleared);
    FLDObservedFrameRead Read() const;
    bool FindUnit(const FGuid& Handle, uint32 ObservationEpoch, FLDObservedUnitView& Out) const;
    void RemoveConsumedFlight(const FGuid& Handle)
    {
        if (Frame.Projectiles.RemoveAll([&Handle](const FLDObservedProjectileView& Row) { return Row.Handle == Handle; })) { ++Serial; }
    }
    uint32 CursorMatch() const { return Match; }
private:
    bool Advance(uint32 InMatch, uint32 InGeneration, uint32 InRevision, TArray<FLDObservedClear>& Cleared);
    void ClearUnits(ELDObservedClearReason Reason, TArray<FLDObservedClear>& Cleared);
    void ApplyTermination(const FLDObservedUnitTermination& Termination, TArray<FLDObservedClear>& Cleared);
    FLDWorldView Frame;
    ELDObservedViewStatus Status = ELDObservedViewStatus::Unavailable;
    uint32 Match = 0, Generation = 0, Revision = 0, LastTermination = 0;
    double LastFullAt = -1;
    double StaleAfter = StaleAfterSeconds;
    uint64 Serial = 0;
};

// Authorized samples are shown on one delayed clock (SC-07): a pose is interpolated between two received samples at
// most and held at the newest one, never extrapolated; a sample's cue and statuses show when the clock reaches it, so
// actions, flights and hit reactions stay in step with the positions they belong to.
namespace LDObservedPresentation
{
    constexpr double AttackerMarkSeconds = 1.5;
    // The clock trails the authority sample time by one publication interval, a margin and the measured arrival
    // lateness of recent frames (Timing), never less than MinDelaySeconds and never more than MaxDelaySeconds. The floor
    // leaves 10 ms over one 20 Hz interval and the margin, so a clean link (and the Listen Host's own relay) shows other
    // bodies as fresh as interpolation allows; any measured lateness raises the delay above it.
    constexpr double MinDelaySeconds = .09;
    constexpr double MaxDelaySeconds = .6;
    // Samples a proxy keeps: a clock MaxDelaySeconds behind the newest sample still has its bracketing samples at the
    // 20 Hz publish rate, with interpolation headroom (static_assert in LDWorldViewRelay.cpp); a stalled clock still
    // keeps a bounded queue.
    constexpr int32 HistorySamples = 16;
    // A finished flight waits for the presentation clock to pass its last sample, at most this long in local time: the
    // longest presentation delay plus margin. Stale, reset and non-flight ends still clear at once.
    constexpr double FlightEndSeconds = MaxDelaySeconds + .2;
    constexpr double DelayMarginSeconds = .03;
    // The receive timeout keeps this much room over the delay, never below FLDObservedFrameReceiver::StaleAfterSeconds.
    constexpr double StaleOverDelaySeconds = .12;
    // Lateness envelope: a later arrival raises it at once; it then decays toward newer arrivals with this time constant.
    constexpr double LatenessReleaseSeconds = 4.;
    // The applied delay follows its target at most this fast (seconds of delay per second): growth slows the clock,
    // shrinking runs it slightly fast, so no shown pose jumps.
    constexpr double DelayGrowthPerSecond = .5;
    constexpr double DelayShrinkPerSecond = .05;
    // Later arrivals may raise the tracked offset only this fast; a jump beyond ReseedSeconds re-seeds it.
    constexpr double OffsetGrowthPerSecond = .05;
    constexpr double ReseedSeconds = .5;
    // A step longer than this between two samples (respawn, teleport, first sight) is shown as a jump, not a sweep.
    constexpr double SnapCm = 300.;
    struct FPoint
    {
        double At = 0;  // FLDWorldView::SampledAtServerSec of the sample
        FVector Location = FVector::ZeroVector;
        float Yaw = 0;
        bool bSnap = false;
    };
    struct FPose
    {
        FVector Location = FVector::ZeroVector;
        float Yaw = 0;
        FVector Velocity = FVector::ZeroVector;
        int32 Reached = INDEX_NONE;  // newest point the clock has passed; INDEX_NONE before the first
    };
    // The public cue and statuses one unit sample carried.
    struct FFacts
    {
        ELDObservedActionCue Cue = ELDObservedActionCue::None;
        uint16 CueAgeMs = 0;
        uint16 CueImpactDelayMs = 0;
        uint8 ActionAbility = 0;  // the Cast cue's ability, 0 otherwise
        FLDObservedCastView ActionCast;  // the Cast cue's public composition
        uint8 ActionComboStep = 0;  // the Attack cue's combo step, 0 otherwise
        uint8 RecentReaction = 0, RecentReactionElement = 0;
        uint16 RecentReactionAgePlusOneMs = 0;
        ELDObservedHitLook HitLook = ELDObservedHitLook::None;
        uint16 RecentHitAgePlusOneMs = 0;
        FGuid RecentHitId;
        uint8 HitFlags = 0;
        uint16 CueFlags = 0;  // LDObservation::ECueFlags
        uint8 EventCue = 0;  // LDObservation::EBodyEvent
        uint16 EventCueAgePlusOneMs = 0;
        uint16 RecentCleanseAgePlusOneMs = 0;
        TArray<FLDObservedStatus> Statuses;
    };
    // Points ascend by At. Before the first point: the first; between two: linear, yaw along the shorter arc; at or after
    // the newest: the newest with zero velocity. A snap point is reached without sweeping toward it.
    LOCKDOWN_API FPose Sample(TConstArrayView<FPoint> Points, double At);
    // A body's pose: as Sample, but between two points along a cubic (Hermite) whose velocity at each point is the mean of the
    // two neighbouring segments' velocities (the one before the earlier point, when kept, and the one after the later point),
    // zero where the path turns back or stops, and at most 3 x the slower segment, so the curve never overshoots a point. A
    // push's fast start and soft stop show as one smooth motion, not 50 ms straight segments; Velocity is the curve's own.
    LOCKDOWN_API FPose SampleBody(TConstArrayView<FPoint> Points, double At);
    LOCKDOWN_API float HitAgeSeconds(uint16 AgePlusOneMs, double ElapsedSinceSample);
    LOCKDOWN_API bool ImmediateHitAge(const FLDObservedFrameRead& Read, const FLDObservedHitReceipt& Hit,
        double AuthorityNowSeconds, float& OutAgeSeconds);
    // Local-minus-authority clock offset from one arrival: an earlier arrival lowers it at once, later ones raise it by at
    // most OffsetGrowthPerSecond, and a jump beyond ReseedSeconds (another authority clock) re-seeds it.
    LOCKDOWN_API double TrackOffset(bool bHasOffset, double Offset, double SecondsSinceUpdate, double ArrivalLocalSeconds, double SampledAtServerSeconds);
    // Lateness of one accepted arrival is how far it came after the tracked offset (never negative). The envelope keeps
    // the largest recent lateness: a larger one replaces it, otherwise it decays toward the new one.
    LOCKDOWN_API double TrackLateness(double Envelope, double SecondsSinceUpdate, double Lateness);
    struct FTiming
    {
        double DelaySeconds = MinDelaySeconds;
        double StaleAfterSeconds = FLDObservedFrameReceiver::StaleAfterSeconds;
    };
    // Target delay = publish interval + margin + lateness envelope, clamped to [MinDelaySeconds, MaxDelaySeconds];
    // receive timeout = delay + StaleOverDelaySeconds, never below the clean-link timeout. A clean link keeps the floors.
    LOCKDOWN_API FTiming Timing(double LatenessEnvelope, double PublishIntervalSeconds);
    // Moves the applied delay toward the target within the growth and shrink rates.
    LOCKDOWN_API double SlewDelay(double Applied, double Target, double DeltaSeconds);
    // The receive timeout widens to its target at once and narrows only this fast, so a link that spiked once keeps
    // room for the next spike long after the delay has come back down. A wide timeout costs no latency.
    constexpr double TimeoutShrinkPerSecond = .01;
    LOCKDOWN_API double TrackTimeout(double Applied, double Target, double DeltaSeconds);
    // P1-D 迷雾消隐剪影: only a unit leaving sight (a concealment, or a full frame that no longer lists it) leaves its fog
    // silhouette; a death falls, and a timeout, reset, disconnect, match end or refused frame removes the body with nothing.
    LOCKDOWN_API bool LeavesSilhouette(ELDObservedClearReason Reason);
}

// Client-only fading of tall props that stand between the gameplay camera and a body the player must see (A4), or that
// run through a body standing in or against them. A prop opts in with the component tag LDFadeable; its material fades
// through the scalar parameter LDFade (0 opaque, 1 most faded) and, while it fades, casts no shadow. Only the own living
// body and units presented right now are tested, so a fade never reveals a hidden unit. Presentation only: collision,
// sight and navigation never read it.
namespace LDPropFade
{
    inline const FName Tag = TEXT("LDFadeable");
    inline const FName Parameter = TEXT("LDFade");
    inline const FName StrengthParameter = TEXT("LDFadeStrength");
    inline const FName WindowParameter = TEXT("LDFadeWindow");
    // Room around the prop's bounds, and the stretch just before the target that the line test skips (a prop right behind
    // the body is not in front of it; one running through the body is caught by PierceRadiusCm).
    constexpr double BoundsSlackCm = 15.;
    constexpr double TargetClearCm = 40.;
    // A target within this horizontal distance of the prop's bounds, inside its height, is pierced by it (a body about
    // 28 cm in capsule radius, plus its arms).
    constexpr double PierceRadiusCm = 45.;
    // Full fade in or out takes 1/FadePerSecond seconds.
    constexpr float FadePerSecond = 6.f;
    // One sweep of the level actors for tagged scene components takes about this long.
    constexpr double SweepSeconds = 2.;
    // The sliced sweep over the level actors: where it stands and whether one whole sweep has finished.
    struct LOCKDOWN_API FSweep
    {
        int32 Level = 0;
        int32 Index = 0;
        bool bComplete = false;
        // Entries to visit this frame: all of them (and the wrap) on the first sweep, afterwards the share of Total
        // that finishes a sweep in SweepSeconds at this frame time, never fewer than a small floor.
        int32 Budget(int32 Total, float DeltaSeconds) const;
        // The next entry among the per-level entry counts. False once a sweep ends: the cursor is back at the start
        // and bComplete is set. Counts may grow or shrink between calls.
        bool Next(TConstArrayView<int32> Counts, int32& OutLevel, int32& OutIndex);
    };
    LOCKDOWN_API bool Occludes(const FBox& Bounds, const FVector& Camera, const FVector& Target);
    // The only space an occluding prop can reach into: bounds that miss this box occlude none of the targets, so the
    // per-target tests are skipped for them. Invalid without targets.
    LOCKDOWN_API FBox Reach(const FVector& Camera, TConstArrayView<FVector> Targets);
    LOCKDOWN_API float Step(float Current, bool bOccluding, float DeltaSeconds);
}

// Client-only presentation of one authorized unit. It never collides, navigates or owns gameplay state.
UCLASS()
class LOCKDOWN_API ALDObservedEntityProxy : public AActor
{
    GENERATED_BODY()
public:
    ALDObservedEntityProxy();
    // Queues one authorized sample; an equal or older sample time is ignored.
    void Apply(const FLDObservedUnitView& Unit, double VisualHalfHeightCm, double SampledAtServerSec);
    // Poses the body at the relay's delayed presentation time; the relay drives every proxy from one clock.
    void Present(double AtServerSec, float Delta);
    bool PresentImmediateHit(float AgeSeconds, ELDObservedHitLook HitLook, uint8 HitFlags, const FGuid& HitId, int64 HitAtMs);
    // An authorized observed death: leaves a client-only falling copy of this body before the proxy is removed.
    void PlayDeathFall(const FLDObservedClear& Clear) const;
    // P1-D: leaving sight: leaves the body's fog silhouette (ULDHumanoidVisualComponent::LeaveFogSilhouette) sliding along its
    // last presented velocity, before the proxy is removed in the same frame.
    void LeaveSilhouette() const;
    bool TracePresentedModel(const FVector& Start, const FVector& End, double& OutFraction) const;
    bool PresentedPickVolume(FVector& OutFoot, FVector& OutTop, double& OutRadiusCm) const;
    const ULDHumanoidVisualComponent* PresentedBody() const { return Body.Get(); }
    // #97 remote clients only: a query-only body capsule that blocks the own predicted body, as the authority body does
    // on the server, so prediction stops where the server will and is not corrected through the presented body.
    void EnableBodyBlocking(float RadiusCm, float HalfHeightCm);
    bool IsBodyBlocking() const;
    FGuid ObservedHandle;
    uint32 ObservedEpoch = 0;
    double AttackerMarkUntil = 0.;
private:
    UPROPERTY() TObjectPtr<ULDHumanoidVisualComponent> Body;
    UPROPERTY() TObjectPtr<class UCapsuleComponent> Blocker;
    // Parallel queues of received samples, oldest first, trimmed as the clock passes them.
    TArray<LDObservedPresentation::FPoint, TInlineAllocator<8>> Points;
    TArray<LDObservedPresentation::FFacts, TInlineAllocator<8>> Facts;
    double ShownAt = -1;
    // The velocity of the pose Present last showed (the fog silhouette's slide).
    FVector ShownVelocity = FVector::ZeroVector;
    uint16 Look = MAX_uint16;
    bool bPlaced = false;
    // Phase 5A 休整弹簧假人: a rest dummy (FLDObservedUnitView::bRestDummy) draws the catalog's wooden dummy prop in place of
    // its camp body (ULDHumanoidVisualComponent::SetStandIn), flashing with the body's hit flash and rocking on its base
    // after a hit; without the prop the camp body shows as before. Presentation only: the authority body, its collision,
    // the push-out ring and picking are unchanged.
    UPROPERTY() TObjectPtr<UStaticMeshComponent> RestDummy;
    bool bRestDummy = false;
    // World time of the last hit the dummy rocks from (negative for none).
    double RestDummyHitAt = -1.;
    void ShowRestDummy(bool bDummy);
    void NoteRestDummyHit(float AgeSeconds);
    void PresentRestDummy();
};

// A creation a projectile proxy shows now, in plan (ULDHUD's aim preview reads its own and others' creations from it):
// Centre on the ground; a wall's or a line's centre line runs Centre +- Along * HalfLengthCm (a wall's body capsule: the
// authority's half length without its end caps); RadiusCm a wall's half thickness, a board's or a stake's body reach, a trap's
// trigger ring. Along is a board's face line and a trap's launch.
struct FLDShownCreation
{
    ELDObservedProjectileLook Look = ELDObservedProjectileLook::Chalk;
    uint8 Creation = 0;
    bool bOwn = false;
    // False while a wall still rises (it stops nothing yet).
    bool bStanding = true;
    FVector Centre = FVector::ZeroVector;
    FVector2D Along = FVector2D(1, 0);
    double HalfLengthCm = 0.;
    double RadiusCm = 0.;
};

// Client-only presentation of one visible skill effect. Only a bag or a wall collides, and only on a remote client (its
// prediction meets what the authority's blocker holds); nothing is a target. Flights finish their
// last authorized samples on the presentation clock (bounded by EndSeconds); areas disappear with their authorized
// frame. A stale, reset or foreign view removes it at once.
UCLASS()
class LOCKDOWN_API ALDObservedProjectileProxy : public AActor
{
    GENERATED_BODY()
public:
    static constexpr double EndSeconds = LDObservedPresentation::FlightEndSeconds;
    ALDObservedProjectileProxy();
    void Apply(const FLDObservedProjectileView& Projectile, double SampledAtServerSec);
    // OutSpanSeconds (optional): the whole warning as this proxy first saw it (from its first sample to the landing), 0 unknown.
    bool ReadGroundIndicator(FLDObservedProjectileView& Out, double& RemainingSeconds, FLinearColor& Color, double* OutSpanSeconds = nullptr) const;
    void Present(double AtServerSec);
    // bNaturalEnd: the authority ended it in plain sight (ALDWorldViewRelay checks the observer's coverage); only then
    // does it play its end burst. A visibility removal, reset or stale view never does.
    void End(double LocalSeconds, bool bNaturalEnd = false);
    bool HasNaturalEnd() const { return bNaturalEnd; }
    bool FinishSkillFlightParticles();
    // P3-F: the fading tail's particles finished (OnFlightParticlesFinished); the relay parks it back into its pool.
    bool IsFlightFadeDone() const { return bFlightFadeDone; }
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // The last authorized position and the one its path heads to next (equal for a still effect).
    bool LastPath(FVector& Last, FVector& Next) const;
    // Against the removal frame's authority sample time (not the delayed playback clock).
    bool WarningDue(double SampledAtServerSec) const { return WarningAtServerSec > 0. && SampledAtServerSec >= WarningAtServerSec - .15; }
    bool HasWarning() const { return WarningAtServerSec > 0.; }
    bool IsFinished(double AtServerSec, double LocalSeconds) const;
    // The look's appear burst (a launch, a landing; it lives with this proxy) or, after a natural end, its end burst
    // (a flight's hit, a dropped book), which plays out on its own.
    void PlayBurst(bool bEnd);
    FGuid ObservedHandle;
    // Its owner's own wall (a basic attack on it kicks it, ULDNavigationComponent::OwnBagUnderPointer). An escort board and a
    // link stake show the point Bag look and are never kicked.
    bool IsOwnBag() const { return bShownOwn && ShownLook==ELDObservedProjectileLook::BagWall; }
    // A bag's or a wall's plan (false for every other look): the pointer picks an own wall in it, and a remote client whose
    // prediction collides with it (CollidesLocally) walks round it (LDPathSteering::RouteAroundCreations).
    bool ReadFootprint(FLDCreationFootprint& Out) const;
    // A wall, a bag look (a board, a stake), a spring trap or a tape or link line shown now (false for every other look, a
    // parked or hidden proxy).
    bool ReadShownCreation(FLDShownCreation& Out) const;
    bool CollidesLocally() const { return bCollides; }
    const ULDFlightTrailComponent* GetTrail() const { return Trail; }
    // Its decoration under the relay's budget (LDImpactFx::DecorShown): a flight's wake and dust, an area's interior. False
    // without any (its body, outline and warning always show).
    bool HasDecor(uint8& OutLook, bool& bOutFlight) const;
    void ShowDecor(bool bShow);
    // The relay's idle pool: Park hides it and drops everything of its last effect (bursts, particles, collision, path);
    // Wake shows it again at At, ready for a new effect's first Apply.
    void Park();
    void Wake(const FVector& At);
private:
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Chalk;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Accent;
    UPROPERTY() TObjectPtr<UStaticMesh> BoxMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> EffectTint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> AccentTint;
    // A prop's two inks, body and trim (the outline and plain shapes keep EffectTint, which carries the warning pulse).
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BodyTint;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TrimTint;
    FLinearColor TrimColor=FLinearColor::Black;
    // The outline and straps: one box instance per segment, in EffectTint.
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Shape;
    // P3-C: another contender's zone wears the danger-red dark-flame skirt outside its outline (FFA, LDGroundRing::SkirtRed);
    // a zone holding a contested read (画地为牢, LDGroundRing::HoldsRead) stands its low fence on its edge.
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Skirt;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Fence;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SkirtTint;
    // A plain flight's energy orb (the owner's NS_Electric_Orb) instead of a chalk cylinder, and a look's outline as art decals
    // (its rim, its inner ring or its cone) instead of cube chords (AAA look, PO 2026-12-19).
    UPROPERTY() TObjectPtr<class UNiagaraComponent> CoreOrb;
    UPROPERTY() TObjectPtr<UDecalComponent> OutlineArt;
    UPROPERTY() TObjectPtr<UDecalComponent> InnerArt;
    void ShowCoreOrb(bool bShow);
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FenceTint;
    bool bFenceShown=false;
    float FenceRadius=-1.f;
    void PresentFence();
    UPROPERTY() TObjectPtr<ULDFlightTrailComponent> Trail;
    // The look's particles (LDHitVfx::TrailOf / ZoneOf), rebuilt with the look.
    UPROPERTY() TObjectPtr<class UNiagaraComponent> Particles;
    // The local effect scale the particles were built with; a change of the reduced-effects setting rebuilds them.
    float ParticleScale = -1.f;
    double FlightVisualStartSec = 0.;
    double FlightPresentationOffset = -1.;
    float FlightSimulatedAge = 0.f;
    double FlightCoreSpeedCmPerSec = LDObservation::SkillFlightCoreSpeedCmPerSecond;
    // A directional skill flight's speed look (LDObservation::FlightTierOf, LDSliceVfx::FlightTierLookOf): its golden wake and
    // when its next dust puff drops (heavy).
    UPROPERTY() TObjectPtr<class UNiagaraComponent> FlightWake;
    static constexpr double FlightWakeLengthCm = 160.;
    uint8 ShownFlightTier = 0;
    double NextFlightDustAtSec = -1.;
    void PlayFlightTier(const FLDObservedProjectileView& Projectile, const FVector& At);
    void PresentFlightTier(const FVector& At, double AtServerSec);
    void ClearFlightWake();
    UFUNCTION()
    void OnFlightParticlesFinished(UNiagaraComponent* Component);
    // P3-F 连珠炮: the skill flight's component is parked here when its flight leaves this proxy (a new effect, Park) and
    // reused by the next skill flight of the same system, reset and re-parameterised, instead of a new component per shot;
    // it leaves with the proxy (EndPlay). StashFlightParticles moves Particles there, stopped, hidden and unbound.
    UPROPERTY() TObjectPtr<class UNiagaraComponent> SpareFlight;
    void StashFlightParticles();
    bool bFlightFadeDone = false;
    // The most simulation steps one frame spends catching the flight up to its presentation age (a long frame advances the
    // same time in coarser steps).
    static constexpr int32 MaxFlightCatchUpSteps = 4;
    FRotator ShownHeading = FRotator::ZeroRotator;
    bool bNaturalEnd = false;
    void ApplyLook(const FLDObservedProjectileView& Effect);
    // A wall's segments (body, straps and collision) and a tape's posts, each on the walkable ground under it, and the
    // elements it carries burning, dripping or crackling along it; again whenever it moves.
    void LayLine();
    // Mechanics phase 2 creation props (the project's lockdown-creations pack): a wall's barrier modules, a tape's posts and
    // tiled strip, a link line's tiled rope (PropArt the line, PropArtB the posts). Shape keeps a wall's collision.
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> PropArt;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> PropArtB;
    UInstancedStaticMeshComponent* PropPart(TObjectPtr<UInstancedStaticMeshComponent>& Part, UStaticMesh* Mesh);
    void HidePropArt();
    // The wall's visible body: its barrier modules when the pack is there, else its plain segments.
    UInstancedStaticMeshComponent* WallBody() const;
    bool bWallArt=false;
    // The Accent draws creation_board (Present keeps it turned to its face line).
    bool bBoardArt=false;
    void LayStrings();
    // A spring trap that went off: its sprung plate stands where it snapped for SpringShowSeconds.
    static constexpr double SpringShowSeconds = .6;
    double SpringStartSec=-1.;
    void LayElements(const TArray<FVector>& Feet, double TopCm, float WidthCm);
    // Creation paint (presentation only): one dynamic instance per prop material for this proxy's whole life (SlotPaints, kept
    // across pooled effects, never made per frame). Accent parts (a wall's band, a board's sheeting, a stake's pennant) wear the
    // side ink with a little glow, a rope the link ink; side parts (a tape's posts) carry the side ink as a trim glow.
    UPROPERTY(Transient) TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInstanceDynamic>> SlotPaints;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> AccentPaints;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> SidePaints;
    UMaterialInstanceDynamic* PaintSlot(UMeshComponent& Part, const UStaticMesh& Mesh, const TCHAR* Name, bool bAccent);
    void RefreshPaints();
    void ReleaseGhost();
    FVector LaidAt=FVector(TNumericLimits<double>::Max());
    float LaidYaw=0.f;
    // A laid wall's segment foot heights (ReadFootprint hands them on while it stands where it was laid).
    TArray<double> LaidFeetZ;
    UPROPERTY() TArray<TObjectPtr<class UNiagaraComponent>> ElementLoops;
    // The relay's last decoration verdict (ShowDecor), applied to loops laid after it.
    bool bDecorShown=true;
    // The local body this wall or bag appeared on: it walks out through it, then collides again.
    TWeakObjectPtr<class ACharacter> Ghost;
    bool bCollides=false;
    // A creation cue (LDObservation::ECreationCue) newly seen on this record plays once, at its authority time.
    void PlayCue(const FLDObservedProjectileView& Effect, double SampledAtServerSec);
    uint8 ShownCue=0;
    double ShownCueAtServerSec=-1;
    ELDObservedProjectileLook ShownLook=ELDObservedProjectileLook::Chalk;
    float ShownRadius=-1, ShownInnerRadius=-1, ShownAngle=-1;
    float ShownLength=-1;
    bool bShownOwn=false;
    uint8 ShownElements=0;
    // The creation's kind (LDObservation::ECreationKind): a board or a stake never blocks or steers a body; a flight on its
    // way back (LDObservation::ReturningSkillFlight) trails the return look.
    uint8 ShownCreation=0;
    uint8 ShownHealthQ=0;
    bool bShownReturning=false;
    bool bShownBasicBall=false;
    // A trap's fuse: the last beep's authority time (an accelerating beep and flash while it arms).
    double FuseBeepAtServerSec=-1.;
    void PresentFuse(double AtServerSec);
    // A wall rising and sinking (presentation only): RiseArt, a collision-free copy of its segments, climbs out of the ground
    // over RiseSeconds while the real segments (the blocker the local body predicts against) stand hidden but whole; a wall
    // ending of its own sinks for SinkSeconds with its collision already off.
    // The authority's COMBAT.WallRiseSec (0.3 s): the rise the warning counts down.
    static constexpr double RiseSeconds = .3;
    static constexpr double SinkSeconds = .3;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> RiseArt;
    bool bRiseDue = false;
    double RiseStartSec = -1., SinkStartSec = -1.;
    void CopyRiseArt();
    // A tape or link line unrolling from its middle over UnrollSeconds after it appears (the corridor drawn shorter).
    static constexpr double UnrollSeconds = .28;
    mutable double UnrollStartSec = -1.;
    void PresentRise();
    FLinearColor ShownColor=FLinearColor::White;
    bool bAreaWarning = false;
    double PresentedAtServerSec = -1.;
    double WarningAtServerSec=-1;
    // The warning's whole length when it was first seen (presentation only: the threat's charge sweeps over it).
    double WarningSpanSec=-1;
    TArray<LDObservedPresentation::FPoint, TInlineAllocator<8>> Points;
    double EndedAt = -1;
    bool bPlaced = false;
};

// Client-only presentation of one public ground state (spec §12): the kind's own designed effect (each element its own
// surface and motion, never colour alone; ULDImpactFxSubsystem::ShowGround) and the owner's seat-coloured outline, which
// drains around the footprint as its life runs out. It never collides, blocks or hides anything.
UCLASS()
class LOCKDOWN_API ALDObservedGroundProxy : public AActor
{
    GENERATED_BODY()
public:
    ALDObservedGroundProxy();
    void Apply(const FLDObservedGroundState& Ground, double SampledAtServerSec);
    void Present(double AtServerSec);
    // The footprint outline (closed, local space) for a state of this shape; the kind shows through its designed
    // effect (ULDImpactFxSubsystem::ShowGround).
    static void Outline(const FLDObservedGroundState& Ground, TArray<FVector>& Out);
    int32 OutlineShown() const { return ShownOutline; }
    int32 SkirtShown() const;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    const class UNiagaraComponent* GetParticles() const { return Particles; }
    // The relay's idle pool, as for ALDObservedProjectileProxy: Park hides and silences it; Wake shows it again.
    void Park(bool bFinishGround = false);
    bool ExpiredAt(double ServerSec) const { return bShown && ServerSec >= ExpiresAtServerSec; }
    void Wake();
    // Leaving the view: a state whose last sample had at most ExpiryWindowMs left ran out in sight and sounds its end.
    void SoundExpiry();
    static constexpr uint32 ExpiryWindowMs = 300;
private:
    // The kind's looping particles (LDHitVfx::GroundZoneOf) where it has no designed effect, rebuilt with the shape or the
    // effect scale.
    UPROPERTY() TObjectPtr<class UNiagaraComponent> Particles;
    float ParticleScale = -1.f;
    void ShowParticles();
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Rim;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SeatTint;
    // P3-C: another contender's field wears the danger-red dark-flame skirt outside its rim (FFA); a fire floor stands its
    // sparse half-body rim jets (LDImpactFx::FireRimFlames) round its ankle-high interior.
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Skirt;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SkirtTint;
    UPROPERTY() TArray<TObjectPtr<class UNiagaraComponent>> RimFlames;
    void LaySkirt();
    void ShowRimFlames();
    FLDObservedGroundState Shown;
    bool bShown=false;
    double ExpiresAtServerSec=0, LifeSeconds=1;
    TArray<FVector> RimPoints;
    int32 ShownOutline=-1;
    static FTransform SegmentTransform(const FVector& A, const FVector& B, double Thickness);
};

UCLASS()
class LOCKDOWN_API ALDWorldViewRelay : public AActor
{
    GENERATED_BODY()
public:
    ALDWorldViewRelay();
    void FreezeForWorldTeardown();
    virtual void Tick(float Delta) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    // Server publishes only to this relay's owner after a hearing-range check; never authorizes a visible unit.
    void PublishBossMusic(const FLDBossMusicView& View);
    const FLDBossMusicView& ReadBossMusic() const { return BossMusic; }
    UFUNCTION(Client,Unreliable) void ClientFullView(const FLDWorldView& View);
    UFUNCTION(Client,Reliable) void ClientConsumedImpact(const FGuid& Flight, FVector_NetQuantize Centre, const FGuid& Body, uint32 Epoch, uint32 OwnLife);
    UFUNCTION(Client,Unreliable) void ClientPresentedHit(const FLDObservedHitReceipt& Hit);
    UFUNCTION(Client,Reliable) void ClientConceal(const FLDObservedConceal& Notice);
    UFUNCTION(Client,Reliable) void ClientTermination(const FLDObservedTerminationNotice& Notice);
    FLDObservedFrameRead ReadObservedFrame() const { return Receiver.Read(); }
    bool CoversAuthoredPoint(const FVector& Point) const;
    // Static ground presentation only. This bitmap never authorizes an entity, ground effect or projectile.
    const TArray<uint8>* ReadGroundFog(uint64& OutSerial) const;
    // The registered sight this client built for its ground fog (null until built): the aim preview runs the authority's
    // skill-reach query (FLDSightGeometry::TraceReach) on it, presentation only.
    const FLDSightGeometry* ReadLocalSight() const;
    bool ReadUnit(const FGuid& Handle, uint32 ObservationEpoch, FLDObservedUnitView& Out) const
    { return Receiver.FindUnit(Handle, ObservationEpoch, Out); }
    const TArray<FLDObservedClear>& RecentClears() const { return LastClears; }
    int32 ProxyCount() const { return Proxies.Num(); }
    uint32 ImmediateHitCount() const { return AcceptedImmediateHits; }
    int32 ProjectileProxyCount() const { return ProjectileProxies.Num(); }
    int32 GroundProxyCount() const { return GroundProxies.Num(); }
    int32 RecoveryOrbProxyCount() const { return RecoveryOrbProxies.Num(); }
    // 连体婴 ropes drawn on the last frame.
    int32 TetherRopeCount() const;
    // Display location (body centre) of a unit presented right now: its proxy's interpolated pose. False unless the
    // current frame lists this handle and epoch and its proxy is placed, so callers never label a hidden or stale unit.
    bool ReadPresentedLocation(const FGuid& Handle, uint32 ObservationEpoch, FVector& OutWorld, bool* bRecentAttacker = nullptr) const;
    const ULDHumanoidVisualComponent* ReadPresentedBody(const FGuid& Handle, uint32 ObservationEpoch) const;
    // The blows this body just took from units it sees, one per unit (its latest): when, in local seconds, and where that
    // unit stood. A blow out of the dark never gets here (ALDVisionDirector::SendVisibleHit), so nothing hidden is told.
    struct FIncomingBlow
    {
        FGuid Handle;
        double AtSeconds = 0.;
        FVector FromCm = FVector::ZeroVector;
    };
    TConstArrayView<FIncomingBlow> ReadIncomingBlows() const { return IncomingBlows; }
    bool ReadGroundIndicator(const FGuid& Handle, FLDObservedProjectileView& Out, double& RemainingSeconds, FLinearColor& Color, double* OutSpanSeconds = nullptr) const;
    // The unit whose shown model the ray hits first; failing any surface hit, the unit whose pick volume (model height,
    // root ring footprint) passes closest to the ray within AngleTolerance radians. Sight blockers stop both.
    bool PickPresentedUnit(const FVector& RayStart, const FVector& RayDirection, double AngleTolerance,
        FGuid& OutHandle, uint32& OutEpoch) const;
    // The delayed authority time (FLDWorldView::SampledAtServerSec scale) at which proxies and flights are posed now,
    // so overlays can show a sample's facts when its pose shows. False before the first accepted frame.
    bool ReadPresentationTime(double& OutAtServerSec) const;
    // This client's applied presentation delay, arrival lateness envelope and receive timeout, for the playtest log.
    double PresentationDelaySeconds() const { return ShownDelay; }
    double ArrivalLatenessSeconds() const { return Lateness; }
    double ReceiveTimeoutSeconds() const { return Receiver.GetStaleAfter(); }
    // Receive timeouts (every unit cleared for lack of frames) since this relay began.
    uint32 TimeoutCount() const { return Timeouts; }
    // The largest view a connection delivered to this relay since the last call, in bytes; then starts over.
    int32 TakePeakViewWireBytes() { const int32 Peak = PeakViewWireBytes; PeakViewWireBytes = 0; return Peak; }
private:
    int32 PeakViewWireBytes = 0;
    UPROPERTY(Replicated) FLDBossMusicView BossMusic;
    bool bFrozenForTeardown = false;
    bool IsShuttingDown() const;
    uint32 Timeouts = 0;
    uint32 AcceptedImmediateHits = 0;
    TArray<FIncomingBlow> IncomingBlows;
    void Present(const TArray<FLDObservedClear>& Cleared);
    void Refuse(const FString& Error);
    bool EnsureCatalog(FString& Error);
    bool ExpectedWorld(FLDWorldRevision& Out) const;
    void SyncProxies();
    // Projectile and ground proxies leave sight often: the relay parks finished ones and wakes them for the next effect
    // instead of spawning and destroying actors (and their components and materials) each time.
    static constexpr int32 IdleProxyCap = 32;
    ALDObservedProjectileProxy* TakeProjectileProxy(const FVector& At);
    void ParkProjectileProxy(ALDObservedProjectileProxy* Proxy, bool bFinishParticles = false);
    ALDObservedGroundProxy* TakeGroundProxy(const FVector& At);
    void ParkGroundProxy(ALDObservedGroundProxy* Proxy, bool bFinishGround);
    // Marks this viewer's own living body with a local ring; hides it while dead or bodiless.
    void AttachFog();
    void UpdateGroundFog(const ALDPlayerController& Owning, double Now);
    // P4-B: a bench spectator's fog is its followed focus's coverage in the current frame (no local scan: it has no body).
    void UpdateBenchFog();
    void UploadFog();
    void BlendFog(float Delta);
    // Delayed authority time at which proxies and flights are posed.
    double PresentationAt(double LocalSeconds) const { return LocalSeconds - ClockOffset - ShownDelay; }
    void PresentProxies(float Delta);
    // Whether the frame's current coverage (the observer's sight) holds the ground cell under Point.
    bool CoversPoint(const FLDWorldView& Frame, const FVector& Point) const;
    // Fades the portions of tagged props that hide the local player's body.
    void FadeOccludingProps(const ALDPlayerController& Owning, float Delta);
    struct FFadeableProp
    {
        TWeakObjectPtr<UPrimitiveComponent> Primitive;
        TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Materials;
        float Fade = 0;
        // Instanced props with a per-instance fade: each instance's world bounds and fade.
        TArray<FBox> InstanceBounds;
        TArray<float> InstanceFades;
        FBox InstanceUnion = FBox(ForceInit);
        // Instances not at full opacity; while none is and the union misses the reach, the prop is skipped whole.
        int32 InstancesFaded = 0;
        bool bPerInstance = false;
        bool bResolved = false;
        bool bParameter = false;
    };
    TArray<FFadeableProp> FadeableProps;
    // The primitives already in FadeableProps, so the sweep finds a known one without a list scan.
    TSet<FObjectKey> FadeableKnown;
    // Props by the map cells their (fixed) bounds cover; movable ones in FadeMovable. A frame visits only the props in the
    // cells its reach touches, the movable ones and those still faded (FadeActive): every other prop would stay unfaded.
    static constexpr double FadeGridCellCm = 2000.;
    TMap<FIntPoint, TArray<int32>> FadeGrid;
    TArray<int32> FadeMovable;
    TArray<int32> FadeActive;
    bool bFadeGridDirty = true;
    void RebuildFadeGrid();
    void AddToFadeGrid(int32 Index);
    FLinearColor FadeWindow = FLinearColor::Transparent;
    double FadeablesScannedAt = -1;
    LDPropFade::FSweep FadeSweep;
    FLDObservedFrameReceiver Receiver;
    FLDObservedCatalog Catalog;
    bool bCatalogReady = false;
    TArray<FLDObservedClear> LastClears;
    UPROPERTY() TMap<FGuid,TObjectPtr<ALDObservedEntityProxy>> Proxies;
    UPROPERTY() TMap<FGuid,TObjectPtr<ALDObservedProjectileProxy>> ProjectileProxies;
    // Public ground states of the current frame, by their observed id.
    UPROPERTY() TMap<uint8,TObjectPtr<ALDObservedGroundProxy>> GroundProxies;
    UPROPERTY() TArray<TObjectPtr<ALDObservedProjectileProxy>> IdleProjectileProxies;
    TArray<TWeakObjectPtr<ALDObservedProjectileProxy>> FadingFlights;
    UPROPERTY() TArray<TObjectPtr<ALDObservedGroundProxy>> IdleGroundProxies;
    // Sight-authorized camp-clear recovery orbs of the current frame, by their serial.
    UPROPERTY() TMap<uint64,TObjectPtr<ALDRecoveryOrbMarker>> RecoveryOrbProxies;
    // 连体婴: the ropes of the public view drawn between the two bodies this viewer sees (PresentTetherRopes).
    UPROPERTY() TObjectPtr<class ALDTetherRopeView> TetherRopes;
    void PresentTetherRopes(const ALDPlayerController& Owning);
    UPROPERTY() TObjectPtr<UTexture2D> FogTexture;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FogMaterial;
    TWeakObjectPtr<AActor> CameraOwner;
    TSharedPtr<FLDLocalGroundFog> GroundFog;
    uint64 GroundFogSerial = 0;
    uint64 FogUploadSerial = MAX_uint64;
    TArray<float> FogTarget;
    TArray<float> FogShown;
    // The cells whose shown value is still short of its target: the only ones a blend step recomputes and uploads.
    FIntRect FogBlendRegion;
    TSharedPtr<LDFogDistanceField::FUploadBuffers, ESPMode::ThreadSafe> FogUploads;
    bool bFogBlending = false;
    bool bClock = false;
    double ClockOffset = 0;
    double ClockUpdatedAt = 0;
    // Adaptive presentation timing of this client (LDObservedPresentation::Timing).
    double Lateness = 0;
    double TargetDelay = LDObservedPresentation::MinDelaySeconds;
    double ShownDelay = LDObservedPresentation::MinDelaySeconds;
    double DelaySlewedAt = -1;
};
