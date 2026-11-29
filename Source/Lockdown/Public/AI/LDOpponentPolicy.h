#pragma once

#include "CoreMinimal.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDCaptureTypes.h"
#include "Vision/LDViewTypes.h"
#include "Development/LDProgressionRules.h"
#include "PK/LDPKRules.h"
#include "World/LDFieldPacing.h"

class FLDDemoContentSnapshot;

// Pure opponent strategy over one already-published, authorized read copy (docs/systems/OPPONENT_AI.md §6).
// It never reads a world, actor, clock or hidden state: the server adapter fills the frame from the
// same owner, observation and public projections a human player receives, then submits each intent to its
// owning domain, which revalidates everything at its own commit point.

enum class ELDOpponentMode : uint8
{
    Stopped, DeadWaiting, Disengage, DefendOrHold, Choose, Engage, Contest, Farm, Explore,
    // D26: going for a 天降外卖; not a contest of the circle, so a stop-loss exit from it never counts against the capture.
    Airdrop,
    // #198 D: the rest PK: signing up, betting, throwing as a spectator or fighting as an entrant.
    PK,
    // P6 spec §10.3: going for a live mini flag or the arena.
    Objective
};

// Bounded diagnostic cause of a decision; never a coordinate or private source.
enum class ELDOpponentReason : uint8
{
    None, Stopped, ProviderUnavailable, DeadWaiting, Recover, PublicCaptureUrgent, HoldCapture, ChooseOffer,
    EngageTarget, ContestCapture, FarmCamp, Explore, NoLegalTarget,
    TargetSuppressed, GuardGraffiti, BesiegeOwner, ContestAirdrop, HuntLeader, AvoidBoss,
    // #198 D: PK sign-up, bet and throw requests, an entrant's fight and its walk back inside the ring.
    PKSignUp, PKBet, PKThrow, PKFight, PKRing,
    // P6 spec §10.3: a live mid-field objective within reach.
    ContestObjective,
    // #305 spec §11.3: a seen, still stocked delivery locker within reach, and the visible second-hand dealer.
    OpenLocker, ChaseDealer,
    // #198 §16.3: a visible shared training dummy engaged in the rest build window once nothing is left to build.
    Train
};

enum class ELDOpponentSourceSlot : uint8 { Q, W, E, Dash };

// One learned Q/W/E active (#198: an active has one level).
struct FLDOpponentActive
{
    FString DefinitionId;
    // 0 = Q, 1 = W, 2 = E.
    uint8 Slot = 0;
    // The skill's branch path; its rank follows from it (None = rank 1).
    ELDSkillBranch Branch = ELDSkillBranch::None;
};

// A visible enemy warning (a ground point, trap, cone or camp telegraph) about to resolve: its footprint and remaining time.
struct FLDOpponentWarning
{
    FGuid Handle;
    FVector CentreCm = FVector::ZeroVector;
    FVector Heading = FVector::ForwardVector;
    double RadiusCm = 0, LengthCm = 0, AngleDegrees = 0;
    int64 RemainingMs = 0;
    // For logs only: the public look of a pending ground or projectile warning, or cast_<ability> for a cast cue.
    FName Source;
};

// One bound active source exactly as the authority's availability read reports it; no second cooldown.
struct FLDOpponentSource
{
    ELDOpponentSourceSlot Slot = ELDOpponentSourceSlot::Q;
    FString DefinitionId;
    bool bReady = false;
    // The authority's current reach of this active (the innate dash distance with held boosts); never recomputed.
    int32 RangeCm = 0;
    // The momentum its release would take now, as the own combat view reports it (a crafted skill's build cards included).
    int64 MomentumCostP2 = 0;
};

// A learned Q/W/E as the own build makes it (LDOpponentPolicy::EffectiveActive): the learned branch's target, windup, element
// and values, and for a crafted skill the blank at the own level with its installed build cards composed in.
struct FLDOpponentActiveTerms
{
    bool bCrafted = false;
    FLDDemoTargetDefinition Target;
    int64 WindupMs = 0;
    ELDDemoSkillElement Element = ELDDemoSkillElement::None;
    uint32 VocabMask = 0;
    FLDDemoAbilityValues Values;
};

// The current active offer (#198): one to three distinct actives that never change until one is chosen.
struct FLDOpponentOffer
{
    FGuid OfferId;
    uint64 OfferRevision = 0;
    uint8 Ordinal = 0;
    TArray<FString> Options;
};

// The points the own build allocated to one catalog stat.
struct FLDOpponentStatPoints
{
    FString StatId;
    int32 Points = 0;
};

// One owned card (copies are separate cards): its serial, definition and, once installed, its target (a learned skill for a
// skill card, Y25's element).
struct FLDOpponentCard
{
    uint16 Serial = 0;
    FString DefinitionId;
    ELDCardTargetKind TargetKind = ELDCardTargetKind::None;
    FString TargetActive;
    ELDDemoElement Element = ELDDemoElement::None;
    // An installed element medal's fusion tier.
    uint8 Tier = 1;
    bool IsInstalled() const { return TargetKind != ELDCardTargetKind::None; }
};

// The current card offer of the own view.
struct FLDOpponentCardOffer
{
    FGuid OfferId;
    uint64 OfferRevision = 0;
    TArray<FString> Options;
};

// The AI's own authorized projection: owner life, progression and source readiness.
struct FLDOpponentSelf
{
    FGuid ContenderId;
    ELDLifePhase Phase = ELDLifePhase::Unspawned;
    uint32 Life = 0;
    FVector FootCm = FVector::ZeroVector;
    // The own roster seat (its ground states are its own; 255 = unknown).
    uint8 Seat = 255;
    int64 HpP2 = 0;
    int64 MaxHpP2 = 0;
    int64 MomentumP2 = 0;
    int64 MaxMomentumP2 = 0;
    // M-12 auto-empower, from the own combat view (the bar's mark and host the owner's HUD shows): the bar an empowered
    // action needs (0 while the experiment is off) and the host entry it applies to.
    int64 EmpowerThresholdP2 = 0;
    ELDCombatEntry EmpowerHost = ELDCombatEntry::None;
    FLDProjectedAttributes Attributes;
    // Authority ms at which the next basic AttackStart may begin; at or before now when ready.
    int64 BasicReadyAtMs = 0;
    // Authority ms until which authorized control blocks voluntary movement; at or before now when free.
    int64 MoveBlockedUntilMs = 0;
    bool bChanneling = false;
    uint64 BuildRevision = 0;
    uint8 Level = 1;
    TArray<FLDOpponentActive> Actives;
    // Chosen actives waiting for an empty slot (待学图纸), sorted by id.
    TArray<FString> Blueprints;
    // One row per stat, in the stats' design order (FLDDemoContentDefinitions::StatsInDesignOrder).
    TArray<FLDOpponentStatPoints> StatPoints;
    int64 UnspentPoints = 0;
    // Active opportunities consumed so far, the opening one included.
    uint8 OffersConsumed = 0;
    // Active opportunities earned and not chosen yet, the current offer's included.
    uint8 QueuedOpportunities = 0;
    // Spec §3.13: the own rest shop (paid from UnspentPoints).
    FLDShopView Shop;
    // Owned cards by serial, the level's card capacity and the current card offer.
    TArray<FLDOpponentCard> Cards;
    int32 CardCapacity = 0;
    TOptional<FLDOpponentCardOffer> CardOffer;
    TArray<FLDOpponentSource> Sources;
    TOptional<FLDOpponentOffer> Offer;
    // Phase 9: the untaken final mod three-choice (an invalid id when none is open) and whether the build is locked.
    FGuid FinalModOfferId;
    TArray<FString> FinalModOptions;
    // #153: this adapter's own server-random opening timing (drawn once per match, never a hidden fact): the authority
    // ms from which it makes its countdown build decisions.
    int64 OpeningPickAtMs = 0;
};

// Guarded: only the graffiti owner stands in the spray zone.
enum class ELDOpponentCircle : uint8 { Empty, Solo, Contested, Guarded };

// Public match state shared with every participant; a sprayer or graffiti owner never carries a position.
struct FLDOpponentPublicMatch
{
    ELDMatchPhase Phase = ELDMatchPhase::Faulted;
    int64 NowMs = 0;
    // The public match start (FLDPublicMatchView::StartedAtMs, the opening rest R0 begins).
    int64 StartedAtMs = 0;
    // #198: the public timeline (its build stage is LDProgression::StageForPublic(Phase, Timeline)) and the field
    // progress T at NowMs; #97 camp growth stages count T.
    FLDTimelineView Timeline;
    int64 FieldNowMs = 0;
    LDProgression::EMatchStage BuildStage() const { return LDProgression::StageForPublic(Phase, Timeline); }
    ELDOpponentCircle Circle = ELDOpponentCircle::Empty;
    // The contender holding spray progress: the sole sprayer, or the holder a contest only paused.
    // Invalid when nobody holds progress.
    FGuid Occupier;
    // Real instant the sole sprayer's graffiti lands while Solo; zero otherwise.
    int64 DueAtMs = 0;
    // The contender whose graffiti the flagpole shows; invalid while it is bare.
    FGuid Owner;
    // Real instant the owner's running guard wins; zero without an owner, while the owner is away from an empty zone
    // (paused) or while anyone else in the zone (a sole sprayer or a contest) freezes it: only Guarded runs it.
    int64 GuardDueAtMs = 0;
    // D26: the public point of the current airdrop while it is announced or on the ground; None otherwise.
    FName AirdropPOI;
    bool bAirdropLanded = false;
    // #198 outer §5: the camps whose public marker is open (revealed and not yet taken) now.
    TArray<FName> MarkedCamps;
    // D27: the public 上热搜 notice; Leader invalid when nobody is named.
    FGuid Leader;
    uint8 LeaderLevel = 0;
    FVector LeaderCircleCentreCm = FVector::ZeroVector;
    // #198 D: the current rest's public PK (Serial 0: none), exactly as every participant's public view shows it.
    FLDPKView PK;
    // P6 spec §10.3: the public mid-field objective (Serial 0: none yet this segment).
    FLDObjectiveView Objective;
    // The final field's public final mods (App Spec §2.1), exactly as every participant's HUD reads them: each holder's card,
    // the main zone's current radius, a fading graffiti, the standing fence, the private flagpoles and the arena's safe ring.
    TArray<FLDFinalModHolderView> FinalMods;
    float PoleRadiusCm = 0;
    int64 FadeAtMs = 0;
    int64 CageUntilMs = 0;
    FVector CageCentreCm = FVector::ZeroVector;
    float CageRadiusCm = 0;
    TArray<FLDPrivatePoleView> PrivatePoles;
    FVector ArenaCentreCm = FVector::ZeroVector;
    float SafeRadiusCm = 0;
    // B01 T04-03: the final street ring's current radius (LDShowdown::StreetRadiusCm) and when its closure starts; outside
    // it after the start a contender loses health. 0 outside the final field.
    float StreetRadiusCm = 0;
    int64 ClosureAtMs = 0;
    FName FinalModOf(const FGuid& Contender) const
    {
        const FLDFinalModHolderView* Row = FinalMods.FindByPredicate([&Contender](const FLDFinalModHolderView& Each)
        { return Each.Contender == Contender; });
        return Row ? Row->Mod : NAME_None;
    }
    // The public room roster's contender ids (FLDLobbyView members), as every participant's HUD reads them; the adapter reads
    // it in a rest, where visible contender units outside it are shared training dummies (LDHUD::ObservedContenderName).
    TArray<FGuid> Roster;
};

enum class ELDOpponentUnitKind : uint8 { Contender, CampMember };

// One currently authorized visible unit. Handles are observer-local and fresh per visibility interval.
struct FLDOpponentUnit
{
    FGuid Handle;
    uint32 Epoch = 0;
    ELDOpponentUnitKind Kind = ELDOpponentUnitKind::Contender;
    FGuid ContenderId;
    FString MonsterId;
    FVector FootCm = FVector::ZeroVector;
    // The support height sight measures it at; unset falls back to FootCm.Z.
    TOptional<double> SightGroundZ;
    // Unset when the field is not authorized or not applicable; never a guessed zero.
    TOptional<int64> HpP2;
    TOptional<int64> MaxHpP2;
    bool bReturning = false;
    bool bProtected = false;
    // The element it visibly holds (ELDCombatElement from its public statuses; 0 = none or not authorized).
    uint8 HeldElement = 0;
    // Spec §11.3: the visible second-hand dealer (its public look).
    bool bPeddler = false;
    // #198 D: the PK shows an entrant more than its own orders may target: a living teammate's sight or an exposure. Such a
    // unit is seen but not yet targetable (an attack on it is refused as unavailable); false only for those.
    bool bTargetable = true;
};


// A public ground state in sight (spec §13): its kind (ELDGroundStateKind), footprint and whether an enemy owns it.
struct FLDOpponentGround
{
    uint8 Kind = 0;
    FLDObservedGroundState View;
    bool bEnemy = false;
};

// Sign-up and service places are carried only by rest frames, not the field POI list.
// Locker (#305): a delivery locker that is out now (the public match view); never a static place.
// RecoveryOrb (B01 T04-03): a camp-clear recovery orb in sight (FLDWorldView::RecoveryOrbs); never a static place.
enum class ELDOpponentPOIKind : uint8 { Spawn, Camp, Capture, Dorm, Airdrop, MiniFlag, Locker, PKSignup, RecoveryOrb };

// Static public place from the approved world and content; never a live occupancy fact.
struct FLDOpponentPOI
{
    FName Id;
    ELDOpponentPOIKind Kind = ELDOpponentPOIKind::Spawn;
    FName SurfaceId;
    FVector FootCm = FVector::ZeroVector;
    // The support height sight measures it at; unset falls back to FootCm.Z.
    TOptional<double> SightGroundZ;
    // Camps only.
    FString MonsterId;
    ELDDemoCampTier Tier = ELDDemoCampTier::Low;
};

enum class ELDOpponentOrderKind : uint8 { None, MoveGround, AttackUnit, Action };
enum class ELDOpponentOrderStatus : uint8 { None, Pending, Active, Completed, Failed, Cancelled };

// The AI's own latest spatial order as its order receipts report it.
struct FLDOpponentOrder
{
    ELDOpponentOrderKind Kind = ELDOpponentOrderKind::None;
    ELDOpponentOrderStatus Status = ELDOpponentOrderStatus::None;
    FName POI;
    FGuid Handle;
    uint32 Epoch = 0;
    bool IsLive() const { return Status == ELDOpponentOrderStatus::Pending || Status == ELDOpponentOrderStatus::Active; }
};

struct FLDOpponentDecisionFrame
{
    uint32 Generation = 0;
    uint32 ViewRevision = 0;
    FLDOpponentSelf Self;
    FLDOpponentPublicMatch Public;
    TArray<FLDOpponentUnit> Units;
    // Visible enemy warnings (issue #287 spec §13 dodging).
    TArray<FLDOpponentWarning> Warnings;
    // Public ground states in sight (spec §13: never stand in an enemy's).
    TArray<FLDOpponentGround> Grounds;
    TArray<FLDOpponentPOI> POIs;
    FLDOpponentOrder Order;
    // Complete-path length from the current pose to the capture entry, when the world answered.
    TOptional<double> CapturePathCm;
    // A build request awaits its final receipt; no second build change is proposed meanwhile.
    bool bBuildChangeInFlight = false;
    // #198 D: when this contender may throw again in the current PK, from its own latest throw answer (0 when none).
    int64 PKThrowReadyAtMs = 0;
    // #198 站圈报名 (user decision A on issue #198): in a rest, the own PK sign-up disk (its roster slot's public anchor);
    // unset outside a rest. Never part of POIs, so no field decision ever walks there.
    TOptional<FLDOpponentPOI> SignupPOI;
    // B01 T03-02: a visible camp member that walls off the own kept walk with no way round it (its handle and epoch);
    // invalid otherwise. The policy fights through it.
    FGuid WallingHandle;
    uint32 WallingEpoch = 0;
};

// Walk: the body's own walking, refused for its ground or path from where it stands (#160); fingerprinted by that spot.
// Build: one build command (#198 active choice, blueprint learn, point allocation, opening base pick, component install or
// uninstall, component choice, or a rest service: gap fill, dismantle, NPC purchase, respec, active replacement), keyed by
// its kind and subject.
enum class ELDOpponentFailure : uint8 { Path, Engagement, Activation, Build, Walk };

struct FLDOpponentRetryKey
{
    ELDOpponentFailure Category = ELDOpponentFailure::Path;
    FName POI;
    FGuid Target;
    uint8 Slot = 0;
    bool operator==(const FLDOpponentRetryKey& Other) const
    {
        return Category == Other.Category && POI == Other.POI && Target == Other.Target && Slot == Other.Slot;
    }
};

enum class ELDOpponentBodyKind : uint8 { None, Keep, Stop, MoveGround, AttackUnit, Activate };

struct FLDOpponentBodyIntent
{
    ELDOpponentBodyKind Kind = ELDOpponentBodyKind::None;
    FName POI;
    FGuid Handle;
    uint32 Epoch = 0;
    ELDOpponentSourceSlot Source = ELDOpponentSourceSlot::Q;
    ELDDemoTargetMode TargetMode = ELDDemoTargetMode::Self;
    FVector Direction = FVector::ZeroVector;
    // GroundPoint activations: the requested zone centre (#147 active_quick_meeting). A MoveGround without a POI: the
    // ground point clicked, on Surface.
    FVector Point = FVector::ZeroVector;
    // A MoveGround to Point: the walkable surface it is on (the surface of a registered public place); None otherwise.
    FName Surface;
    // Failure memory of MoveGround, AttackUnit and Activate; the final receipt settles against it.
    FLDOpponentRetryKey Key;
};

// #198 build commands, as a player sends them: choose an active of the current offer (always asking to learn it now),
// learn a pending blueprint into an empty slot, allocate unspent points, pick the opening base component (always asking to
// enable it now) or install an owned component that is not installed (a first install, or in a rest window a move of a
// once-installed one). #198 G: resolve a pending component choice (an option, or the empty-pool points once every option
// is owned). The rest services: fill a gap, dismantle common components, uninstall an installed component (with what sits
// on it), buy the NPC active offer, respec the allocated points, or replace a learned active with a pending blueprint (the
// attachments of the old one return to the inventory in the same commit).
enum class ELDOpponentBuildKind : uint8
{
    // ShopBuy: spec §13 rest shop purchase of shelf slot Slot (or the build-card offer) of stock OfferRevision.
    None, ChooseActive, LearnBlueprint, AllocatePoints, ShopBuy, Respec, ReplaceActive, FinalMod,
    // Spec §13: a card of the current card offer (installed on its default place when one is free), and an owned card into a
    // free slot. DEV build evaluation also skips offers and takes cards off.
    PickCard, InstallCard, SkipCards, UninstallCard,
    // A pending blueprint sold (Blueprint) when every slot is learned and no learned active ranks below it.
    SellBlueprint,
    // Modular skill crafting: the current active offer skipped (OfferId/OfferRevision; the server places the default
    // delivery in the lowest empty unlocked slot), and the crafted delivery row Option put into Slot (SetDelivery).
    SkipActive, SetDelivery
};

struct FLDOpponentBuildIntent
{
    ELDOpponentBuildKind Kind = ELDOpponentBuildKind::None;
    // ChooseActive: the offer and its chosen active.
    FGuid OfferId;
    uint64 OfferRevision = 0;
    FString Option;
    // FinalMod uses OfferId/Option and TargetKind/TargetId, independently of active slots.
    // LearnBlueprint: the blueprint and the empty slot 0..2; ReplaceActive: the blueprint and the learned slot 0..2.
    FString Blueprint;
    uint8 Slot = 0;
    // AllocatePoints: one count per stat, in the stats' design order.
    TArray<uint8> PointCounts;
    // PickCard: the offer (OfferId/OfferRevision) and the card (Option); InstallCard: the owned card. Both carry the target.
    uint16 CardSerial = 0;
    ELDCardTargetKind CardTarget = ELDCardTargetKind::None;
    FString TargetId;
    ELDDemoElement Element = ELDDemoElement::None;
    FLDOpponentRetryKey Key;
};

// #198 D: one PK request, as a player sends it through the same server entries: bet on one side, or throw at a ground
// point of the running arena. The sign-up is no request: the body walks into its own sign-up disk (站圈报名).
enum class ELDOpponentPKKind : uint8 { None, Bet, Throw };

struct FLDOpponentPKIntent
{
    ELDOpponentPKKind Kind = ELDOpponentPKKind::None;
    // Bet / Throw: the public PK serial the request is for.
    uint32 Serial = 0;
    // Bet: the side 1..SideCount.
    uint8 Side = 0;
    // Throw: the current foot of the chosen visible entrant.
    FVector TargetCm = FVector::ZeroVector;
};

struct FLDOpponentDecision
{
    ELDOpponentMode Mode = ELDOpponentMode::Stopped;
    ELDOpponentReason Reason = ELDOpponentReason::None;
    FLDOpponentBodyIntent Body;
    FLDOpponentBuildIntent Build;
    FLDOpponentPKIntent PK;
};

// What a domain's final answer to one intent teaches the failure memory (OPPONENT_AI.md §3.3).
// TargetLost covers TargetUnavailable/TargetDied: the unit is dropped, never chased to its last position.
enum class ELDOpponentOutcome : uint8 { Succeeded, Failed, TargetLost };

// Bounded failure memory (§6.5): attempts include the first, the wait doubles up to the cap, and an
// exhausted key stays suppressed until the caller's condition fingerprint changes. Ordinary frames,
// revisions caused by the AI itself and cache expiry never refund attempts.
class LOCKDOWN_API FLDOpponentRetryLedger
{
public:
    // #97: path and engagement keys for every public place of the larger world.
    static constexpr int32 Capacity = LDObservation::MaxUnits;
    bool CanAttempt(const FLDOpponentRetryKey& Key, uint64 Fingerprint, int64 NowMs) const;
    bool IsSuppressed(const FLDOpponentRetryKey& Key, uint64 Fingerprint) const;
    void RecordFailure(const FLDOpponentRetryKey& Key, uint64 Fingerprint, int64 NowMs, const FLDDemoAIParameters& AI);
    void Suppress(const FLDOpponentRetryKey& Key, uint64 Fingerprint);
    void RecordSuccess(const FLDOpponentRetryKey& Key);
    void Reset() { Entries.Reset(); }
    int32 Num() const { return Entries.Num(); }

private:
    struct FEntry
    {
        FLDOpponentRetryKey Key;
        uint64 Fingerprint = 0;
        int64 Attempts = 0;
        int64 RetryAtMs = 0;
        bool bSuppressed = false;
        uint64 Order = 0;
    };
    const FEntry* Find(const FLDOpponentRetryKey& Key) const;
    FEntry& FindOrAdd(const FLDOpponentRetryKey& Key, uint64 Fingerprint);
    TArray<FEntry> Entries;
    uint64 NextOrder = 0;
};

struct FLDOpponentVisit
{
    FName POI;
    int64 VisitedAtMs = 0;
};

// Strategy-only memory: never a second body, cooldown or camp table.
struct FLDOpponentPolicyState
{
    uint32 Generation = 0;
    uint32 Life = 0;
    ELDOpponentMode Mode = ELDOpponentMode::Stopped;
    bool bRecovering = false;
    // The public place this recovery escapes toward; kept while it still leads away from visible threats.
    FName RetreatPOI;
    // D26 (#160): the walk to RetreatPOI steps away from the Boss and continues while the Boss stays in sight, so the
    // body does not turn back at the edge of the Boss's band and flip between the escape and its errand.
    bool bEscapingBoss = false;
    // B01 M-12: since when a ready auto-empower host has been kept below the threshold (-1: not kept).
    int64 EmpowerHoldSinceMs = -1;
    // #160: the goal of the last walk navigation refused for its ground or path; a different refused goal from the
    // same standing point counts against the body's own walking.
    FLDOpponentRetryKey LastRefusedWalk;
    bool bHasRefusedWalk = false;
    FName VisitPOI;
    int64 VisitEngagedAtMs = 0;
    FName ExplorePOI;
    FGuid TargetHandle;
    uint32 TargetEpoch = 0;
    int64 TargetEngagedAtMs = 0;
    TArray<FLDOpponentVisit> Visits;
    FLDOpponentRetryLedger Failures;
    // #198 D: a bet is sent once per PK whatever its answer (no retry storm): the PK serial whose bet this adapter sent.
    uint32 PKBetSerial = 0;
    // Spec §13 breakout goal: the breakout preset (LDBreakoutPresets) this AI chases this match, None for none; drawn once.
    FName BreakoutGoal;
    bool bBreakoutDrawn = false;
    // Modular skill crafting: the window in which a held delivery was last changed (a rest: 1 + RestIndex; a field segment
    // alive: 10 + FieldSegment); one change per window.
    uint8 DeliverySwapRest = 0;
};

enum class ELDCampCostStatus : uint8 { Ok, NotFeasible, EstimateUnavailable };

struct FLDCampCostInput
{
    int64 CurrentHpP2 = 0;
    int64 MaxHpP2 = 0;
    FLDProjectedAttributes Attributes;
    // Wait before the AI's next basic AttackStart may begin; zero when ready.
    int64 BasicReadyInMs = 0;
    int64 EngagementBudgetMs = 0;
};

// Conservative stand-still model of one full public camp template (§6.2, CONTENT_AND_BALANCE §7.2):
// no crit, ability, shield, lifesteal, cleave or regeneration credit; retaliation starts at the first
// confirmed hit and a retaliation landing at a member's death time still counts.
struct FLDCampCostEstimate
{
    ELDCampCostStatus Status = ELDCampCostStatus::EstimateUnavailable;
    int64 ClearMs = 0;
    int64 DamageTakenP2 = 0;
    int64 RemainingHpP2 = 0;
    int64 PlayerHits = 0;
    int64 RetaliationHits = 0;
    FString Error;
};

struct FLDOpponentUsage
{
    bool bEngage = false;
    bool bSelfProtect = false;
    bool bMobility = false;
};

struct FLDCaptureUrgencyInput
{
    int64 NowMs = 0;
    int64 DueAtMs = 0;
    bool bInside = false;
    TOptional<double> PathCm;
    FLDDemoRational MoveSpeedCmPerSec;
    int64 MoveBlockedUntilMs = 0;
    int64 ReactionBudgetMs = 0;
};

namespace LDOpponentPolicy
{
    // Retaliation swings starting at RetaliateFromMs that land at or before DeathMs.
    LOCKDOWN_API int64 RetaliationHits(int64 RetaliateFromMs, int64 DeathMs, int64 IntervalMs, int64 WindupMs);
    LOCKDOWN_API FLDCampCostEstimate EstimateCampCost(const FLDCampCostInput& Input,
        const FLDDemoMonsterDefinition& Monster, const FLDDemoContentSnapshot& Catalog);
    LOCKDOWN_API FLDOpponentUsage AbilityUsage(const FLDDemoAbilityDefinition& Ability);
    // The terms Active releases with as the own build makes them, compiled like Combat's ActiveOf: the learned branch's target
    // and windup with the values grown for Self.Level, then LDCombatSourceRules::CompileCardActive over every installed card of
    // Self.Cards (a crafted host's build cards through LDSkillCraft::Compose, then the workshop modifiers such as reshape and
    // cooldown_cost). A pull the compiler keeps outside the value set is appended to Values. A crafted skill without an element
    // of its own takes its first composed element payload (fire, water, shock, chill, rot). The authority's momentum cost now
    // is FLDOpponentSource::MomentumCostP2. False with Error when the active, its branch, its values or a card is not in the
    // catalog or the compiler refuses.
    LOCKDOWN_API bool EffectiveActive(const FLDOpponentSelf& Self, const FLDOpponentActive& Active,
        const FLDDemoContentSnapshot& Catalog, FLDOpponentActiveTerms& Out, FString& Error);
    // What one more copy of build card Card adds to the best learned crafted skill it may go on: the hosts are those
    // LDProgression::CardTargetReason accepts (crafted, LDSkillCraft::Fits) whose composed momentum cost with the card stays
    // within MOMENTUM.Max (ApplyInstallCard's rule). OutScore is AI.CardVocabScore x (the payload operations the card
    // brings that the host lacks, an area, bag, trap, shield or heal counting two, plus one when it strengthens one the host already has) less AI.CardVocabScore x its bound
    // cost's share (added momentum over MOMENTUM.Max, added cooldown and windup over the host's composed cooldown); the
    // highest score wins, Q/W/E order on ties. IgnoreSerial (an installed copy) is taken off the own build first, so an
    // installed build card scores like a stored one. False for a card that is no build card or has no such host.
    LOCKDOWN_API bool BuildCardGain(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card,
        FLDCardTarget& OutHost, double& OutScore, uint16 IgnoreSerial = 0);
    // Whether the catalog has a crafted delivery row for every Q/W/E slot (LDProgression::DefaultDelivery). Then the production
    // AI skips active offers, sells blueprints and builds its skills from deliveries and build cards.
    LOCKDOWN_API bool HasCraftedDeliveries(const FLDDemoContentSnapshot& Catalog);
    // How well delivery Mode suits Slot for the own build cards: +2 per build card on the slot's skill that Mode carries, -2
    // per one it would send back to the library, +1 per stored build card it carries that another learned skill could take now
    // and +2 per one no learned skill can take (BuildCardGain finds no host), +0.5 for the slot's default delivery and -0.25
    // per other slot already holding a crafted skill of Mode.
    // What build card Card would add (BuildCardGain, at least 0) on the best crafted slot after changing that slot to another
    // delivery that carries it (its cards that delivery cannot carry back in the library); -1 when no change would host it.
    LOCKDOWN_API double SwapHostGain(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card);
    LOCKDOWN_API double DeliveryScore(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, uint8 Slot,
        ELDDemoTargetMode Mode);
    // The SetDelivery to send: with bAllowFill the lowest empty unlocked slot (LDProgression::UnlockedSlots) and its best
    // delivery; otherwise, with bAllowSwap, the first slot holding a crafted skill whose best other delivery scores at least
    // 1 above its own. Ties go Unit, GroundPoint, DirectionProjectile, Self. OutRow is the crafted row of that slot. False
    // when nothing is to change or the catalog has no crafted deliveries.
    LOCKDOWN_API bool SelectDelivery(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, bool bAllowFill,
        bool bAllowSwap, uint8& OutSlot, FString& OutRow);
    // #198 active preference (OPPONENT_AI.md §6.4): an active that brings a role (engagement or self-protection) the learned
    // actives and blueprints lack comes first; then the fixed target-mode order Unit > GroundPoint > DirectionCone =
    // DirectionLine > DirectionProjectile > Self > DirectionDash; then catalog order. Picks among the current offer's options.
    // With a breakout Goal, a goal skill comes before every other preference (here, for blueprints and for replacements).
    LOCKDOWN_API bool SelectActive(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FString& Out, FString& Error,
        FName Goal = NAME_None);
    // The pending blueprint to learn first by the same preference and the lowest empty Q/W/E slot; false when either is missing.
    LOCKDOWN_API bool SelectBlueprint(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FString& OutBlueprint,
        uint8& OutSlot, FString& Error, FName Goal = NAME_None);
    // #198 rest replacement (rule-based, no tunable numbers): with Q, W and E all learned, the learned active the same
    // preference ranks lowest against the roles of the other two, and the pending blueprint it ranks highest against those
    // two; that blueprint and the low active's slot only when the blueprint ranks strictly higher, false otherwise. A
    // replacement forgets the old active (it never becomes a blueprint again), so each one spends a blueprint and they end.
    LOCKDOWN_API bool SelectReplacement(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FString& OutBlueprint,
        uint8& OutSlot, FString& Error, FName Goal = NAME_None);
    // Every unspent point (at most 255 per stat in one command), each to the stat with the fewest points among the relevant
    // set: physique and thick skin always; strength when a learned active or the basic attack scales with AD; brains when a
    // learned active scales with AP. Ties go to the stats' design order, which also orders the counts; false without unspent points.
    // A breakout Goal naming a stat makes it relevant and the primary keystone.
    LOCKDOWN_API bool AllocatePoints(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, TArray<uint8>& Out,
        FString& Error, FName Goal = NAME_None);
    // #198 rest respec: some allocated point sits in a stat outside AllocatePoints' relevant set (after a replacement took the
    // last AP or AD active away, say). After the respec AllocatePoints spends only into that set, so it does not repeat
    // until the learned actives change. False with Error when the stat rows are not the catalog's.
    LOCKDOWN_API bool WantsRespec(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FString& Error,
        FName Goal = NAME_None);
    // Spec §13 rest shop: with at least the skill point's price in vouchers and points left to buy this match, the skill point
    // (OutSlot FLDBuildCommand::ShopSkillPointSlot); then the random medal the same way (ShopMedalSlot); otherwise the
    // affordable, unsold shelf card scoring highest like a card
    // pick (SelectCard's score). The AI never buys skills and never sells. False when nothing qualifies.
    LOCKDOWN_API bool SelectShopBuy(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, uint8& OutSlot);
    // Rest shop funded by a respec (B02 A13): when the shop holds the skill point, the random medal or a shelf card sharing
    // a vocabulary key with the build (or in the breakout goal), in SelectShopBuy's order, that the unspent points miss but
    // the spare allocated points cover, the single points back that close the gap (Out: one count per stat in design
    // order). Spare points never break a keystone: a stat keeps its threshold once it reaches it and the primary and
    // secondary keystone stats keep every point toward it; the other stats give first, the largest first. False when
    // something is affordable already (SelectShopBuy buys it) or nothing qualifies.
    LOCKDOWN_API bool ShopRespecPoints(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal,
        TArray<uint8>& Out, FString& Error);
    // Spec §13: an offer none of whose cards shares a vocabulary key with the build is skipped for vouchers with
    // AI.CardSkipChance (a deterministic draw of the offer).
    LOCKDOWN_API bool WantsCardSkip(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog);
    // Spec §13 breakout goal: with AI.BreakoutChance an AI takes one breakout preset (LDBreakoutPresets) as its goal for the
    // match; None otherwise. The generation rotates the presets and each Roster seat takes the next, so the room's AIs take
    // different goals; a contender off the Roster draws from its id and the generation.
    LOCKDOWN_API FName DrawBreakoutGoal(const FGuid& Contender, uint32 Generation, const TArray<FGuid>& Roster,
        const FLDDemoAIParameters& AI);
    // How far the build has come toward Goal: its skills learned at their goal branch, and its cards installed (each copy).
    LOCKDOWN_API void BreakoutProgress(const FLDOpponentSelf& Self, FName Goal, int32& OutSkills, int32& OutSkillsTotal,
        int32& OutCards, int32& OutCardsTotal);
    // Spec §13 card pick: each option scores AI.CardVocabScore per vocabulary key it shares with the installed cards and
    // learned skills, AI.BreakoutCardScore more when it belongs to Goal, plus a jitter in [0, 1) drawn from the offer and the
    // card; the highest score wins (WantsCardSkip decides a skip first). A build card scores its BuildCardGain instead of
    // shared keys (below every other option without a crafted host). False without an offer.
    LOCKDOWN_API bool SelectCard(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, FString& OutCard,
        FString& Error);
    // The place the AI puts a card (LDProgression::DefaultCardTarget over the own build; a build card's BuildCardGain host);
    // false when none exists now.
    // The installed cards that count against CardCapacity (element medals do not).
    LOCKDOWN_API int32 InstalledCards(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog);
    LOCKDOWN_API bool CardTarget(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card,
        FLDCardTarget& Out);
    // The stored card with a place that goes in next: first an element medal, which takes no capacity slot, onto a host whose
    // same medal can still fuse, else onto the first empty element slot (Q/W/E, then the body); otherwise, while a capacity
    // slot is free, the card that fits the build best (OpponentCardFit: shared skill vocabulary, the Goal's cards), serial
    // order on a tie.
    LOCKDOWN_API bool SelectCardInstall(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, uint16& OutSerial,
        FLDCardTarget& OutTarget, FName Goal = NAME_None);
    // B01 T04-04: with every capacity slot taken, the installed card (OutSerial) to take off because a stored card with a
    // place fits the build strictly better; SelectCardInstall then puts the better card in. False when nothing fits better.
    LOCKDOWN_API bool SelectCardSwap(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, uint16& OutSerial);
    // True when the public solo deadline leaves no more than travel, control and reaction budget.
    // An unknown path or zero speed is conservatively urgent; it never divides by zero.
    LOCKDOWN_API bool IsCaptureDefenseUrgent(const FLDCaptureUrgencyInput& Input);
    // True when the own foot is inside the public capture circle of the frame's static capture POI.
    LOCKDOWN_API bool InsideCircle(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog);
    // ---- #198 D rest PK (OPPONENT_AI.md §6.6; issue #198 comment 6752601175 §2-§6): deterministic, public reads only ----
    // The PK sign-up window of a build step is open at Public.NowMs (from SignupOpensAtMs until before StepEndsAtMs) and
    // Self does not stand in the public sign-up yet. Every AI signs up, walking into its own sign-up disk; there is no
    // chance.
    LOCKDOWN_API bool WantsPKSignUp(const FLDOpponentPublicMatch& Public, const FGuid& Self);
    // Self's public bet side in this PK; 0 without one.
    LOCKDOWN_API uint8 PKOwnBetSide(const FLDPKView& PK, const FGuid& Self);
    // The side to bet on in the betting step: the lowest-seat entrant's side, for an eligible bettor without a public bet; 0
    // otherwise.
    LOCKDOWN_API uint8 PKBetSide(const FLDOpponentPublicMatch& Public, const FGuid& Self);
    // The visible contender unit of the lowest seat among the living entrants whose side is not BetSide and whose foot lies
    // within ThrowRangeCm (XY) of the public throw anchor; nullptr when none of them is in this observation frame.
    LOCKDOWN_API const FLDOpponentUnit* PKThrowTarget(const FLDPKView& PK, uint8 BetSide, const TArray<FLDOpponentUnit>& Units,
        double ThrowRangeCm);
    // Other is a locked entrant on Self's side (only the team format shares a side); never Self itself.
    LOCKDOWN_API bool IsPKTeammate(const FLDPKView& PK, const FGuid& Self, const FGuid& Other);
    // An entrant at FootCm must walk back toward the arena centre at NowMs: outside the current safe radius, or outside the
    // previewed next radius while one is shown (LDPKRules on the approved ring parameters). False before the fight starts.
    LOCKDOWN_API bool PKRingRetreat(const FLDPKParameters& Params, const FLDPKView& PK, const FVector& FootCm, int64 NowMs);
    // The owner's visible training target by the HUD's roster rule: lowest handle first; nullptr
    // outside a rest, without one, or when the own id is not on the roster (an unread roster names nothing).
    LOCKDOWN_API const FLDOpponentUnit* TrainingDummy(const FLDOpponentDecisionFrame& Frame);
    LOCKDOWN_API uint64 Fingerprint(ELDOpponentFailure Category, const FLDOpponentSelf& Self);
    LOCKDOWN_API FLDOpponentDecision Decide(const FLDOpponentDecisionFrame& Frame,
        const FLDDemoContentSnapshot& Catalog, FLDOpponentPolicyState& State);
    // Consumes a domain's final result for an intent; success clears, failure backs off or suppresses, and a
    // lost unit target is suppressed for this visibility interval and released as the current target.
    LOCKDOWN_API void RecordOutcome(FLDOpponentPolicyState& State, const FLDOpponentRetryKey& Key,
        ELDOpponentOutcome Outcome, const FLDOpponentSelf& Self, int64 NowMs, const FLDDemoAIParameters& AI);
    // #160: the admission answer to a walk (a ground move or attack chase). A refusal for its ground
    // or path that names a different goal than the last one counts once against the body's own walking from where it
    // stands; within the retry policy every new walk waits, and once it is spent none is sent until the body has moved
    // or respawned. Any admitted walk clears it.
    LOCKDOWN_API void RecordWalkAdmission(FLDOpponentPolicyState& State, const FLDOpponentRetryKey& Goal, bool bRefusedForGround,
        const FLDOpponentSelf& Self, int64 NowMs, const FLDDemoAIParameters& AI);
    // The build step after any offer choice, exactly as Decide makes it (OPPONENT_AI.md §6.4): the card offer's pick
    // (SelectCard), the preferred blueprint into the lowest empty slot when learning is allowed; in a rest build window then
    // the replacement (SelectReplacement); a stored card into a free slot (SelectCardInstall); a respec (WantsRespec, then
    // ShopRespecPoints' single points back for a purchase); then
    // every unspent point when allocating is allowed (a rest build window, dead, or alive inside the window). It leaves offers to its caller: it never chooses one and never buys the
    // NPC's (Decide does, before the points). False when nothing applies, a build request is in flight or failure memory
    // holds the step back.
    LOCKDOWN_API bool DecideFollowUpBuild(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
        FLDOpponentPolicyState& State, FLDOpponentBuildIntent& Out);
    // Issue #287 spec §13 path cost: the length of a walked ground polyline, its part inside a visible enemy ground state
    // weighed by CostBp (AI.EnemyGroundPathCost; 10000 = 1). Sampled every GroundPathSampleCm along each segment.
    LOCKDOWN_API double GroundWeightedCm(TConstArrayView<FVector> Points, TConstArrayView<FLDOpponentGround> Grounds, int64 CostBp);
    // Detour waypoints for a walk From -> To: for each visible enemy ground state the straight walk passes through or
    // near, one point on either side of it just outside its footprint. Empty when no enemy ground state is in the way.
    LOCKDOWN_API void GroundDetours(const FVector& From, const FVector& To, TConstArrayView<FLDOpponentGround> Grounds,
        TArray<FVector>& Out);
    constexpr double GroundPathSampleCm = 25.;
    constexpr double GroundDetourMarginCm = 120.;
    // A visible body that does not step aside for a walk (a camp member at its home), as a disc of its collision radius.
    struct FBodyDisc
    {
        FVector CentreCm = FVector::ZeroVector;
        double RadiusCm = 0;
    };
    // The first body (index into Bodies) a walked polyline runs into within its first LookaheadCm, for a walker of
    // WalkerRadiusCm: its path passes closer to the body's centre than the two radii. A body within that clearance of
    // the polyline's end is the walk's destination, not an obstacle, and a first leg that comes no more than BodyGrazeCm
    // closer to a body than the walker already stands (it slides past a body it touches) is not blocked by it.
    // INDEX_NONE when nothing is in the way. OutAlong is the direction of the segment that meets the body.
    LOCKDOWN_API int32 BlockingBody(TConstArrayView<FVector> Points, TConstArrayView<FBodyDisc> Bodies, double WalkerRadiusCm,
        double LookaheadCm, FVector& OutAlong);
    // Detour waypoints around one blocking body for a walk heading Along: on either side, at the walker's clearance plus one
    // to three GroundDetourMarginCm (a wider step clears a group of bodies), nearest first.
    LOCKDOWN_API void BodyDetours(const FBodyDisc& Body, const FVector& Along, double WalkerRadiusCm, TArray<FVector>& Out);
    // The visible camp member the frame names as walling off the own walk (FLDOpponentDecisionFrame::WallingHandle), or null.
    LOCKDOWN_API const FLDOpponentUnit* WallingUnit(const FLDOpponentDecisionFrame& Frame);
    constexpr double BodyLookaheadCm = 1200.;
    constexpr double BodyGrazeCm = 25.;
    constexpr int64 BodyRerouteIntervalMs = 1000;
    // A walker this much beyond touching distance of a walling body counts as pressed against it.
    constexpr double BodyPressedCm = 30.;
    // B01 T04-03: how far inside the final street ring a body keeps; one outside Radius - margin walks back to Radius - 2 x margin.
    constexpr double StreetRingMarginCm = 150.;
    // Issue #287 spec §13: an enemy warning on the own foot is dashed out of once it lands within this many ms.
    constexpr int64 DodgeLeadMs = 450;
    // B01: a ready damaging cast at least CloseInMinRangeCm long whose target stands beyond it but within basic-attack reach
    // plus CloseInSlackCm is stepped into, to CloseInMarginCm inside its reach.
    constexpr double CloseInMinRangeCm = 120.;
    constexpr double CloseInSlackCm = 50.;
    constexpr double CloseInMarginCm = 40.;
    // B01 M-12: the longest a ready Q/W/E auto-empower host is kept for the threshold before it is cast unempowered.
    constexpr int64 EmpowerHoldMaxMs = 3000;
    // A dodge clears the outline by this much, and passes no visible body's foot closer than this (two capsules).
    constexpr double DodgeClearanceCm = 90.;
    // True when FootCm stands in Warning's public outline (a disc, a line of half-width RadiusCm, or a cone of LengthCm);
    // OutAway is the unit way out (sideways from a line or cone, outward from a disc).
    LOCKDOWN_API bool WarningCovers(const FLDOpponentWarning& Warning, const FVector& FootCm, FVector* OutAway = nullptr);
#if WITH_DEV_AUTOMATION_TESTS
    // DEV build evaluation (docs/systems/BUILD_EVALUATION.md): the production engagement of one visible unit exactly as
    // Decide engages it (activation order §6.3, dash chase, then the basic attack, with the same failure memory). A fixed
    // evaluation strategy chooses only whom to engage; how to fight stays this policy's. None when the frame cannot
    // initialize the policy context.
    LOCKDOWN_API FLDOpponentBodyIntent EngageUnit(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
        FLDOpponentPolicyState& State, const FLDOpponentUnit& Target);
    // The production walk to one public place (keeps a live walk there and honours refused-walk memory). None when the
    // place is unknown or the context cannot initialize.
    LOCKDOWN_API FLDOpponentBodyIntent WalkTo(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
        FLDOpponentPolicyState& State, FName POI);
    // The production warning dodge (Decide's first body step) without its AI.DodgeChance roll: every frame warning due
    // within its window on the own foot is dashed out of with the ready D. Unset when none applies.
    LOCKDOWN_API TOptional<FLDOpponentBodyIntent> DodgeWarning(const FLDOpponentDecisionFrame& Frame,
        const FLDDemoContentSnapshot& Catalog, FLDOpponentPolicyState& State);
#endif
}
