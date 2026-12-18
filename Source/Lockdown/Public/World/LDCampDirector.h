#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "World/LDCampDecision.h"
#include "World/LDCampLifecycle.h"
#include "World/LDBoss.h"
#include "Development/LDCampGrowth.h"
#include "World/LDWorldQueryTypes.h"
#include "LDCampDirector.generated.h"

struct FLDScoutCampView;

class ALDCampMemberCharacter;
class ALDGameMode;
class FLDDemoContentSnapshot;
struct FLDDemoMonsterDefinition;
struct FLDCombatHostileContact;
struct FLDCommittedDeath;
struct FLDObservedPublicFacts;

// P3-F: per-frame time slicing of one camp transition (the R1-R3 rest entry and the timed rest exits). Its work units run
// in a fixed order; a frame runs at least one (progress never stalls) and then more while the frame's measured cost stays
// inside FrameBudgetSeconds. Begin's own frame runs none (it already carries the phase boundary's contender work), and the
// barrier opens only on a frame after the last unit, so the release never shares a frame with the transition's work: N
// units finish within N frames after Begin and release on the frame after that.
struct FLDCampTransitionSlices
{
    // An engineering frame budget, not a gameplay value.
    static constexpr double FrameBudgetSeconds = .004;

    void Begin(int32 InUnits, uint64 Frame)
    {
        *this = FLDCampTransitionSlices();
        bActive = true;
        Units = FMath::Max(0, InUnits);
        LastFrame = Frame;
        FrameSpentSeconds = FrameBudgetSeconds;
    }
    void End() { *this = FLDCampTransitionSlices(); }
    bool IsActive() const { return bActive; }
    bool IsDone() const { return bActive && Next >= Units; }
    int32 NextUnit() const { return Next; }
    int32 NumUnits() const { return Units; }
    // Frames after Begin that ran at least one unit.
    int32 FramesUsed() const { return Frames; }
    bool MayRun(uint64 Frame) const
    {
        return bActive && Next < Units && (Frame != LastFrame || FrameSpentSeconds < FrameBudgetSeconds);
    }
    void Ran(uint64 Frame, double Seconds)
    {
        if (Frame != LastFrame)
        {
            LastFrame = Frame;
            FrameSpentSeconds = 0;
            ++Frames;
        }
        FrameSpentSeconds += FMath::Max(0., Seconds);
        ++Next;
    }
    bool MayRelease(uint64 Frame) const { return IsDone() && Frame != LastFrame; }
    // P4 A5: a finished transition whose barrier still waits for a blocked group holds it at most this many frames past
    // its first release frame (an engineering bound, not a gameplay value); then the standing groups go together.
    static constexpr int32 MaxBarrierHoldFrames = 120;
    // Frames the finished transition has waited past its first release frame (0 on that frame and before it).
    int32 HeldFrames(uint64 Frame) const
    {
        return IsDone() && Frame > LastFrame ? int32(FMath::Min<uint64>(Frame - LastFrame - 1, uint64(MAX_int32))) : 0;
    }
    bool HoldExpired(uint64 Frame) const { return MayRelease(Frame) && HeldFrames(Frame) >= MaxBarrierHoldFrames; }

private:
    int32 Units = 0;
    int32 Next = 0;
    int32 Frames = 0;
    uint64 LastFrame = MAX_uint64;
    double FrameSpentSeconds = 0;
    bool bActive = false;
};

// Server-only owner of the five Demo camps: whole-group spawn and refresh, retaliation brains,
// native-motion steering and home resets. It also owns the D26 (#79) 画饼老板 Boss, the one roaming monster body: it
// appears once per match, patrols the public waypoints and attacks through the same Combat entries as a camp member. The Camps match provider spawns it during Starting and
// destroys it on MatchReset; every write entry runs inside the Combat-driven phase named on it.
UCLASS(NotBlueprintable)
class LOCKDOWN_API ALDCampDirector : public AActor
{
    GENERATED_BODY()
public:
    ALDCampDirector();
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    // Provider Prepare (Starting, no permit): approved roster, per-match member identities and the Boss schedule.
    bool BeginMatch(const FLDMatchContext& Match, int64 StartedAtMs, FString& Error);
    // RespawnsAndWorld (Starting initialization), after the contenders spawned: the first InitialGroupsPerFrame camps in
    // roster order. The match opens in the R0 rest, where every camp stands frozen, so the rest follow at the same count
    // per frame (SpawnPendingInitialCamps, each frozen as it appears) instead of stalling the start frame for every body
    // at once; the rest's end spawns whatever is still missing before anything thaws. The bound is per frame, not per
    // authority step: a long frame runs several steps, and spawning in each would make that frame longer still.
    static constexpr int32 InitialGroupsPerFrame = 3;
    bool SpawnInitialCamps(const FLDGameplayWritePermit& Permit, FString& Error);
    // RespawnsAndWorld, every step: the next initial camps in roster order, at most once per frame; nothing once all stand.
    bool SpawnPendingInitialCamps(const FLDGameplayWritePermit& Permit, FString& Error);
    bool HasPendingInitialCamps() const { return NextInitialCamp < State.NumCamps(); }
    // Motion: exactly one native integration for one registered living camp body.
    bool AdvanceMemberMotion(const FLDAuthorityStep& Step, const FLDCombatBodyRef& Body,
        const FLDGameplayWritePermit& Permit, FString& Error);
    // Actions: evaluate every living member and submit basic attacks through Combat.
    bool ProcessAuthorityIntents(const FLDGameplayWritePermit& Permit, FString& Error);
    // Effects: one committed hostile contact against a camp member. False only for a broken invariant.
    bool OnCombatHostileContact(const FLDCombatHostileContact& Fact, const FLDGameplayWritePermit& Permit, FString& Error);
    // DeathsAndRewards, after the core ended the life: bookkeeping only; rewards use the single growth sink. A death that
    // clears a camp reaches the camp markers (#198 outer §5).
    bool ConsumeMemberDeath(const FLDCommittedDeath& Fact, const FLDGameplayWritePermit& Permit, FString& Error);
    // RespawnsAndWorld: the Boss leaves when due, then home resets, due whole-group refreshes and the Boss's appearance.
    bool AdvanceCamps(const FLDGameplayWritePermit& Permit, FString& Error);
    // Driver step planning: the earliest pending refresh, Boss appearance or Boss departure, converted from field progress
    // T to authority ms (#198); MAX_int64 when none or while a rest pauses the field.
    int64 NextRefreshDueMs() const;
    // #198 rest: freezes the world (Combat suspends a body; no motion, intent or contact) and, at the return, drops
    // targets and paths so members choose again. RespawnsAndWorld permit. A Boss whose leave instant the rest entry
    // reached leaves first (#198 outer §5: never into the final field). #406 rest training: in a mid rest (bTraining)
    // the camp members are not frozen but join the rest group: they can be hit and fight back, never below 1 HP and
    // without rewards; the Boss and the dealer stay frozen. The next field's reset stands every group anew (full, at
    // home). The opening rest freezes everything: its camps are still standing up and no field reset follows it.
    // P3-F: the mid rest's camp work is time-sliced (FLDCampTransitionSlices): every body freezes at the entry, then each
    // camp in roster order retires its field members and stands its training group up suspended; once every camp is through,
    // all training groups join the rest group together (AdvanceRestTraining), so none trains before the others. P4 A5: a
    // group whose stand is blocked holds that barrier (every group stays frozen) and retries once per frame; only after
    // FLDCampTransitionSlices::MaxBarrierHoldFrames do the standing groups go together, and the late group then trains from
    // its own later stand.
    bool FreezeForRest(bool bTraining, const FLDGameplayWritePermit& Permit, FString& Error);
    bool ThawAfterRest(const FLDGameplayWritePermit& Permit, FString& Error);
    // RespawnsAndWorld in a rest: the sliced rest entry, then a training member that walked home resets there, as in the
    // field. Nothing trains while the rest entry or a rest exit is under way.
    bool AdvanceRestTraining(const FLDGameplayWritePermit& Permit, FString& Error);
    // Whether a sliced rest entry still holds the training groups (frozen) behind its barrier.
    bool IsRestEntryPending() const { return RestEntry.IsActive(); }
    // The final field runs on the field streets with none of the field's monsters (App Spec §2.2): at its entry
    // (RespawnsAndWorld) every camp body, the Boss and the dealer leave, and no camp stands again this match.
    bool ClearForFinal(const FLDGameplayWritePermit& Permit, FString& Error);
    // The field entry (RespawnsAndWorld): retires every camp body of the ending segment, then stands each group of
    // SegmentIndex up suspended. bReady stays false while a group is blocked; the entry holds until every group stands.
    // P3-F: from a mid rest the work is time-sliced across the held entry (every training member freezes first, then all
    // camps retire in roster order, then the segment's groups stand in roster order); bReady turns true on a frame after
    // the last slice, and nothing thaws before ThawAfterRest.
    bool ResetForFieldSegment(uint8 SegmentIndex, const FLDGameplayWritePermit& Permit, bool& bReady, FString& Error);
    // Spec §11.3 second-hand dealer (RespawnsAndWorld): appears beside CampAnchor at OffsetCm in direction AngleRad, else on
    // the next clear spot of FLDPeddlerPlan::Spots (bBlocked: none is clear, try again later), and leaves unkilled.
    bool SpawnPeddler(FName CampAnchor, double AngleRad, double OffsetCm, const FLDGameplayWritePermit& Permit, bool& bBlocked,
        FString& Error);
    bool RetirePeddler(const FLDGameplayWritePermit& Permit, FString& Error);
    bool IsPeddlerAlive() const { return PeddlerBody.IsValid(); }
    const FLDCombatBodyRef& GetPeddlerBody() const { return PeddlerBody; }
    // Phase 2B 弹簧假人 (RespawnsAndWorld, in a rest): Owner's own graffiti sandbag at Ground, the first Low-tier body that
    // never acts or moves on its own (Combat marks it Owner's: rest group, full health, Owner's effects only); springing it
    // back home (a relocation, like a stranded member's); retiring it with the rest. False only on an authority fault: a
    // sandbag that cannot settle on Ground (bOutRefused) is cleaned up uncommitted and the rest goes on (Phase 4R).
    bool SpawnRestDummy(const FGuid& Holder, const FLDLegalGround& Ground, const FLDGameplayWritePermit& Permit, FLDCombatBodyRef& Out,
        bool& bOutRefused, FString& Error);
    bool SpringRestDummy(const FLDCombatBodyRef& Body, const FLDLegalGround& Home, const FLDGameplayWritePermit& Permit, FString& Error);
    bool RetireRestDummy(const FLDCombatBodyRef& Body, const FLDGameplayWritePermit& Permit, FString& Error);
    bool IsRestDummy(const FLDCombatBodyRef& Body) const { return RestDummyBodies.Contains(Body); }
    // The dummy's current foot (false without its body).
    bool ReadRestDummyFoot(const FLDCombatBodyRef& Body, FVector& OutFootCm) const;
    // Spec §11.2: the affix of a camp's current spawn (None while it waits).
    ELDCampAffix CampAffixOf(FName CampId) const { return CampAffixes.FindRef(CampId); }
    // D26: the public Boss view and state (read-only).
    FLDBossView BossView() const { return Boss.View(); }
    // An acoustic-only projection for one living listener, even through fog; empty beyond 30 m or while silent.
    FLDBossMusicView BossMusicView(int64 NowMs, const FVector& Listener) const;
    const FLDBossState& GetBoss() const { return Boss; }
    // Provider MatchReset: removes every camp body and forgets the match.
    void EndMatch();
#if WITH_DEV_AUTOMATION_TESTS
    // DEV test session (Transactions permit): FLDCampMatchState::DevRefreshNow at the permit boundary; the next
    // RespawnsAndWorld refreshes them through AdvanceCamps. OutWaiting is the number of cleared camps.
    bool DevRefreshCleared(const FLDGameplayWritePermit& Permit, int32& OutWaiting, FString& Error);
    // Build evaluation (duel_site clear_camps, no player route): once every initial camp stands, the next AdvanceCamps
    // retires every camp group without a death or reward and holds it empty until the next field segment's reset.
    void RequestEvaluationClear() { bEvaluationClearPending = true; }
#endif

    // Vision publication of a currently registered camp member; see FLDCampMatchState::AppendObservedFacts.
    bool AppendObservedFacts(const FLDMatchContext& Match, const FLDCombatBodyRef& Body,
        FLDObservedPublicFacts& InOut, FString& Error) const;
    TArray<FLDCampPublicView> PublicViews() const { return State.BuildPublicViews(); }
    const FLDCampMatchState& GetState() const { return State; }
    // 摸底: every camp of the match with its living members' remaining HP share and whether any of them is engaged.
    void ReadScoutCamps(TArray<FLDScoutCampView>& Out) const;

private:
    friend class FLDGroundBossBodyTest;
    struct FMotion
    {
        TArray<FVector> Points;
        int32 Index = 0;
        FVector Goal = FVector::ZeroVector;
        bool bActive = false;
        FLDCampPathProgress Progress;
        // A stalled walk tries one short detour round what blocks it before it gives up (LDPathSteering::TryBlockerDetour).
        bool bDetoured = false;
        // A chase ends beside the crowd that already holds its target's spot (LDPathSteering::BlockedAtHeldGoal).
        bool bChase = false;
        // P1-A: a wall raised on the walk's end moved that end out beside the wall (LDPathSteering::RouteAroundCreations): the
        // walk arrives at the moved end; Goal keeps the intent's goal, so the walk is not planned again for it.
        bool bEndMoved = false;
    };
    struct FMemberRead
    {
        ALDCampMemberCharacter* Body = nullptr;
        FVector FootCm = FVector::ZeroVector;
        bool bGrounded = false;
        FName SurfaceId;
    };

    ALDGameMode* AuthorityMode() const;
    bool CheckPermit(const FLDGameplayWritePermit& Permit, ELDCommitPhase Phase, FString& Error) const;
    bool ReadMember(const FLDCampSpec& Spec, const FLDCombatBodyRef& Ref, FMemberRead& Out, FString& Error) const;
    bool ReadBody(FName SurfaceId, const FLDCombatBodyRef& Ref, FMemberRead& Out, FString& Error) const;
    bool BuildCandidates(const FLDCampMemberState& Member, const FMemberRead& Self, double NowSeconds,
        TArray<FLDAuthorityTargetSample>& Out, FString& Error) const;
    bool PlanPath(const FMemberRead& Self, FName SurfaceId, const FVector& Goal, double NowSeconds,
        FMotion& Out, FString& Error) const;
    void StopMotion(const FGuid& EntityId);
    bool FindPlacement(const FLDCampSpec& Spec, int32 Slot, const TArray<FVector>& Reserved,
        FLDLegalGround& Out, bool& bBlocked, FString& Error, bool bFallback = false) const;
    // bFallback: the deterministic wider ring (FallbackOffsetScales times the local placement offsets, in order) a rest entry
    // tries once its barrier hold expired with the ordinary offsets still blocked.
    bool FindGround(const FVector& HomeCm, FName SurfaceId, const FString& Label, const TArray<FVector>& Reserved,
        FLDLegalGround& Out, bool& bBlocked, FString& Error, bool bFallback = false) const;
    // A hidden, tick-disabled monster body resting on Ground; the caller reveals it once the core committed its life.
    // OutUnstable (optional): set when the native body does not settle on Ground's registered support (an edge it slides off);
    // the call still returns false and the caller destroys the prepared body.
    bool CreateBody(const FLDLegalGround& Ground, const FLDDemoMonsterDefinition& Monster, const FString& Label,
        ALDCampMemberCharacter*& Out, FString& Error, bool* OutUnstable = nullptr);
    bool SpawnGroup(int32 Camp, const FLDGameplayWritePermit& Permit, bool& bBlocked, FString& Error, bool bFallback = false);
    // Spawns up to Count more initial camps (MAX_int32: all that are left); a camp that appears during a rest is frozen.
    bool SpawnInitialBatch(int32 Count, const FLDGameplayWritePermit& Permit, FString& Error);
    // D26 Boss: appearance (RespawnsAndWorld), one decision (Actions), the build reward for the last hit
    // (DeathsAndRewards) and the departure at its leave instant (RespawnsAndWorld, #198 outer §5).
    bool SpawnBoss(const FLDGameplayWritePermit& Permit, bool& bBlocked, FString& Error);
    bool ProcessBoss(const FLDGameplayWritePermit& Permit, FString& Error);
    bool RewardBossKill(const FGuid& Killer, const FLDGameplayWritePermit& Permit, FString& Error);
    bool LeaveBossIfDue(const FLDGameplayWritePermit& Permit, FString& Error);
    bool TryReset(int32 Camp, int32 Slot, const FLDGameplayWritePermit& Permit, FString& Error);
    // A dead-ended return (#28) whose member is only stuck (on a prop, wedged off the navmesh): the member moves to the
    // nearest legal ground on its camp's surface that has a complete path home (LDBodyUnstuck::ChooseDestination) and walks
    // home from there. bOutMoved false: no such ground, and the in-place reset stands.
    bool RelocateStranded(const FLDCampSpec& Spec, int32 Slot, const FLDCombatBodyRef& Ref, const FMemberRead& Self,
        const FLDGameplayWritePermit& Permit, bool& bOutMoved, FString& Error);
    // Actions: the dealer runs from the nearest contender it sees (it never attacks).
    bool ProcessPeddler(const FLDGameplayWritePermit& Permit, FString& Error);
    // DeathsAndRewards: the dealer's last hit takes a five-card offer and a pick ticket.
    bool RewardPeddlerKill(const FGuid& Killer, const FLDGameplayWritePermit& Permit, FString& Error);
    // DeathsAndRewards: a cleared camp's affix reward (spec §11.2) to its clear owner.
    bool PayAffixClear(ELDCampAffix Affix, ELDDemoCampTier Tier, FName CampId, const FGuid& Clearer, const FLDGameplayWritePermit& Permit,
        FString& Error);

    FLDCampMatchState State;
    FRandomStream SpeciesRandom;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    TMap<FGuid, TWeakObjectPtr<ALDCampMemberCharacter>> Bodies;
    TMap<FGuid, FMotion> Motion;
    TMap<FGuid, FLDCampReturnWatch> Returns;
    // An engaged member's last chase progress (path progress, an attack, or a wait held up at its goal): past
    // CAMP.ReturnDeadEndSec without any it gives the chase up (FLDCampDecisionInput::bChaseStalled).
    TMap<FGuid, double> ChaseProgressAt;
    // #28: members whose current life was last reset in place, not at home (they hold their ground beyond the leash).
    TSet<FGuid> Stranded;
    TSet<int32> BlockedRefresh;
    FLDBossState Boss;
    // Spec §11.2: the affix each camp's current spawn rolled, and each member entity's (for its observed label).
    TMap<FName, ELDCampAffix> CampAffixes;
    TMap<FGuid, ELDCampAffix> MemberAffixes;
    // The camp cards each living member carries, for its public facts.
    TMap<FGuid, TArray<FLDCampCard>> MemberCards;
    // Spec §11.3: the dealer's identity and its living body (invalid when none stands).
    FGuid PeddlerEntity;
    FLDCombatBodyRef PeddlerBody;
    // Phase 2B: the rest dummies standing now.
    TArray<FLDCombatBodyRef> RestDummyBodies;
    FName PeddlerSurface;
    // Contenders already paid the audit affix's build-card offer this match (AFFIX.AuditSkillPointsMax each).
    TMap<FGuid, int32> AuditPointsPaid;
    bool bBossBlockedLogged = false;
    // The Boss's last refused walk (logged once until it changes or a plan succeeds) and when it may plan again.
    FString BossPathRefusal;
    double BossPathRetryAt = 0;
    uint64 BossSequence = 0;
    // Roster index of the next initial camp to spawn; NumCamps once every camp stood up (MAX_int32 before the match).
    int32 NextInitialCamp = MAX_int32;
    // Between FreezeForRest and ThawAfterRest.
    bool bRestFrozen = false;
    bool bRestTraining = false;
    // #406: the camp members training in the current rest (only they decide and act until the thaw).
    TSet<FGuid> RestTrainees;
    // Set by ClearForFinal: no camp refreshes and no Boss step for the rest of the match.
    bool bFinalCleared = false;
    // The field segment whose old camp bodies have been retired.
    uint8 PreparedFieldSegment = 0;
    // GFrameCounter of the last initial batch.
    uint64 InitialBatchFrame = MAX_uint64;
    // RequestEvaluationClear: the clear waits for the initial camps.
    bool bEvaluationClearPending = false;
    // App Spec §8 effects test field: the camps are its monster dummies (LDCamp::BuildTestFieldRoster). Each stands at stage
    // 0 without affix or cards, pays nothing when it dies and stands again ALDVFXTestGameMode::DummyRespawnWaitMs later;
    // there is no Boss.
    bool bTestField = false;
    bool RetireCampForReset(int32 Camp, const FLDGameplayWritePermit& Permit, FString& Error);
    // Phase 2D: the dormant mask of timed field segment Segment from the match's camp plan (every camp active without one).
    void ApplyCampPlan(uint8 Segment);
    // Stands one pending group of the reset up suspended; bBlocked when its placement must wait. bFallback: the rest entry's
    // expired hold places it on the deterministic fallback ring (FindGround) instead, ignoring the rules test's hold.
    bool StandResetGroup(int32 Camp, const FLDGameplayWritePermit& Permit, bool& bBlocked, FString& Error, bool bTraining = false,
        bool bFallback = false);
    // P3-F: the slices of the rest entry that fit this frame, then (once all ran, on a later frame) the training release.
    bool AdvanceRestEntry(const FLDGameplayWritePermit& Permit, FString& Error);
    // The frame the transition budget counts (GFrameCounter; rules tests step it inside one authority phase).
    uint64 TransitionFrame() const;
    // P3-F: the rest entry's camps (one unit per camp: retire, then stand the training group suspended) and the rest exit's
    // (NumCamps retirements, then NumCamps stands).
    FLDCampTransitionSlices RestEntry;
    FLDCampTransitionSlices FieldExit;
    // The rest exit's barrier opened (logged once; the entry may still hold for a contender).
    bool bFieldExitReady = false;
    // The training groups the rest entry stood up, frozen until its barrier opens.
    TArray<FLDCombatBodyRef> PendingTrainees;
    // Rules tests step TransitionFrame inside one authority phase; always 0 in a match.
    uint64 DevTransitionFrameOffset = 0;
    // P4 A5: the frame the held rest entry last retried its blocked groups (once per frame, not per authority step).
    uint64 RestEntryRetryFrame = MAX_uint64;
    // Rules tests: camps whose reset stand reports a blocked placement; always empty in a match.
    TSet<int32> DevBlockedStands;
    // Rules tests: the rest entry's 2x and 3x fallback rings count as taken; always false in a match.
    bool DevBlockedFallbackRings = false;
    // The offset scale of the last fallback stand (FindGround with bFallback; 0 for the body-sharing last stage).
    mutable double DevLastFallbackScale = 0.;
    // The living members of Camp join the rest entry's held training groups.
    void HoldTrainees(int32 Camp);
};
