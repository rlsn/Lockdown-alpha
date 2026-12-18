#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Combat/LDCombatTypes.h"
#include "Navigation/LDOrderTypes.h"
#include "Navigation/LDOrderRules.h"
#include "Navigation/LDPathSteering.h"
#include "World/LDWorldQueryTypes.h"
#include "Core/LDLog.h"
#include "Character/LDCameraMotion.h"
#include "Vision/LDSightMemory.h"
#include "Character/LDBodyOutline.h"
#include "LDNavigationComponent.generated.h"

class ALDPlayerController;
class ALDCharacter;
class ALDGameMode;
class ALDPointerFeedback;
class ULDHumanoidVisualComponent;
class UMaterialInstanceDynamic;
class FLDDemoContentSnapshot;
struct FLDAuthorityTargetSample;
struct FLDWorldView;
struct FCollisionShape;

// The only writer of a contender body's current order. The owning client sends typed intents and predicts
// its own accepted order; the server queues, admits and advances it inside the core Actions/Motion permits.
UCLASS()
class LOCKDOWN_API ULDNavigationComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    ULDNavigationComponent();
    virtual void TickComponent(float Delta,ELevelTick TickType,FActorComponentTickFunction* ThisTickFunction) override;
    bool Enabled() const;
    // ---- Owning client intents; each takes a fresh local identity. bQueue (Shift) appends the order to the server's
    // shift queue instead of replacing the current order and the queue (LDOrderRules::MaxQueuedSteps).
    void Navigate(const FVector& Surface, bool bQueue=false);
    void NavigateGround(const FVector& Surface, FName SurfaceHint, bool bQueue=false);
    void AttackUnit(const FGuid& Observed, uint32 ObservationEpoch, bool bQueue=false);
    void AttackMove(const FVector& Surface, FName SurfaceHint, bool bQueue=false);
    void Stop();
    void ResetLife();
    // Right click: visible unit under the pointer, else the public shop, else ground. One class per click. A ground
    // click keeps walking toward the pointer while its button is held (LDOrderRules::ShouldRepeatHeldMove); a Shift
    // click is one queued step and never repeats.
    void ClickMove(bool bQueue=false);
    // Owning client: a Shift Q/W/D request goes to the server's shift queue rather than straight to Combat. A
    // direction aim also carries the ground point it was aimed at, so the server re-aims it when its turn comes.
    void QueueCombatAction(const FLDCombatActionRequest& Request, const FVector* AimCm);
    // Owning client: a unit-target Q/W becomes a CastUnit order that replaces the current one (or queues with Shift):
    // the body approaches the target until the skill is in reach and casts.
    void CastAtUnit(const FLDCombatActionRequest& Cast, bool bQueue=false);
    // Owning client: a ground-point or projectile Q/W aimed at PointCm becomes a CastPoint order: the body walks toward
    // the point until it lies within the skill's reach, then casts at it from there (2026-11-06 decision).
    void CastAtPoint(const FLDCombatActionRequest& Cast, const FVector& PointCm, bool bQueue=false);
    // Owning client: own queued spatial steps still waiting (their markers and the path line), newest last.
    int32 QueuedMarkCount() const { return QueuedMarks.Num(); }
    // The pointer in viewport pixels for world clicks and hover: the mouse, or a DEV scenario's pointer while one is set.
    bool PointerPosition(FVector2D& Out) const;
    // The ground under the pointer on the world-click channel.
    bool GroundUnderPointer(FHitResult& Out) const;
    class ALDBreakableProp* BreakableUnderPointer() const;
    // Its own bag or wall under the pointer (the point the pointer meets it at); a right click there kicks it.
    bool OwnBagUnderPointer(FVector& OutPoint) const;
    // Skill aim: the walkable ground under the cursor (ULDMapRegistry::TraceGround passes walls, roofs and foliage); without
    // one, the cursor ray meets Z = FallbackPlaneZ (e.g. CasterFeet.Z).
    bool AimPoint(double FallbackPlaneZ, FVector& OutWorldPoint) const;
    // The visible unit a right click would attack now (the hover ring and attack cursor); false when none.
    bool ReadHovered(FGuid& OutHandle, uint32& OutEpoch) const;
    // The unit this life's latest own attack order went for (a right-click attack, or the unit an attack-move engaged),
    // while this owner still sees it. A ground move after it keeps it; Stop and a new life forget it. A unit skill cast with
    // no unit near the pointer falls back to it (2026-12-15 decision).
    bool ReadRecentAttackTarget(FGuid& OutHandle, uint32& OutEpoch) const;
    // DEV scenarios (WITH_DEV_AUTOMATION_TESTS) stand in for the mouse; an empty value restores it. Inert otherwise.
    void DevSetPointer(const TOptional<FVector2D>& Pointer);
    void DevSetAimRay(const TOptional<TPair<FVector, FVector>>& Ray);
    ALDPointerFeedback* PointerFeedback() const;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // Registered id of the single Demo ground surface; None when the world is unavailable.
    FName GroundSurfaceHint() const;
    void PanCamera(const FVector2D& Axis,float Delta);
    void Recenter(bool Held);
    void ToggleFollow();
    void PanTo(const FVector& Point);
    // Called after movement/replay, immediately before the local camera is evaluated.
    void UpdateLocalCamera(float Delta);
    bool bFollowCamera=true,bEdgePan=true;
    // The owner camera's arm length factor while the own delivery reads (LDCameraMotion::DeliveryFactor); 1 at rest.
    float DeliveryArm() const {return LDCameraMotion::DeliveryFactor(DeliveryProgress);}
    // What this player's own authorized frames last showed of the other contenders (the minimap's ghosts).
    const LDSight::FMemory& SightMemory() const {return Sight;}
    // The running glide to where the killer was last seen, and its state now; nothing is shown while it is not running.
    const LDCameraMotion::FDeathGlide& DeathGlide() const {return Glide;}
    LDCameraMotion::FGlide DeathGlideNow() const;
    bool IsFollowing() const {return bFollowing;}
    bool HasMoveOrder() const {return bLocalActive;}
    // Owning client: heartbeats sent so far by this controller (monotonic).
    uint32 HeartbeatsSent() const {return HeartbeatSequence;}
    bool IsAuthorityActive() const {return ActiveOrder.IsSet();}
    FLDMoveIdentity LocalIdentity() const {return Local;}
    // LDOrderRules::PredictedMoveIdentity of this owner's orders.
    FLDMoveIdentity PredictedIdentity() const
    {return LDOrderRules::PredictedMoveIdentity(Local,ClientActive,EarlyOrder,bLocalStop,RevokedOrder);}
    // Latest owner receipt applied by the owning client (Serial 0 before the first one).
    const FLDOrderReceipt& LatestReceipt() const {return LastReceipt;}
    // Owning client: the newest own order is an accepted attack that stands in reach now, so the server swings as soon as
    // the cadence allows: an attack-unit order within RangeCm of its presented target (the server's engaged receipt
    // while the target is not presented), or an engaged attack-move. Presentation only (LDHitFeel::AdvanceSwing).
    bool ReadBasicEngagement(const FVector& OwnFootCm, float RangeCm) const;
    // ---- Server entries shared by the owning RPCs and the registered opponent AI.
    // Receives and queues only; protection removal, admission and replacement happen in the Actions phase.
    FLDOrderReceipt SubmitOrder(const FLDOrderCaller& Caller, const FLDSpatialOrderRequest& Request);
    // A CastUnit/CastPoint order with its Direct request: the request must name the order's aim, a Q/W entry and a
    // sequence Combat has not seen. A non-Shift cast whose entry is not ready (LDOrderRules::SkillRequestReady) is refused
    // at receipt and leaves the current order, the pending request and the shift queue alone (2026-11-07 decision);
    // readiness is judged again at activation, where an admitted cast replaces the order and drops the steps queued
    // before it. Combat judges the cast once in reach.
    FLDOrderReceipt SubmitCast(const FLDOrderCaller& Caller, const FLDSpatialOrderRequest& Request, const FLDCombatActionRequest& Cast);
    // Stop semantics: Identity must advance both the order and the cancellation epoch.
    FLDOrderReceipt CancelOrder(const FLDOrderCaller& Caller, const FLDMoveIdentity& Identity, ELDOrderCancelReason Reason);
    FLDOrderReceipt QueryOrder(const FLDOrderCaller& Caller, const FLDMoveIdentity& Identity) const;
    // Shift queue: appends one Q/W/D request behind the current order and the queued steps. Only checks the caller,
    // the request shape, its freshness against Combat's Direct window and the queue bound; Combat judges the action when
    // its turn comes (ALDCombatDirector::SubmitAction). AimCm re-aims a direction request from the body at that time.
    FLDCombatActionReceipt QueueAction(const FLDOrderCaller& Caller, const FLDCombatActionRequest& Request, const FVector* AimCm);
    // Drops the queued steps that have not started (a non-Shift command, S, death, a lost life or match, a takeover): every
    // step, or with BeforeStep only those queued before that step serial (a non-Shift skill drops what was sent before it).
    // Spatial steps answer Cancelled with Failure; action steps answer a Combat Cancelled refusal.
    void ClearQueue(ELDOrderFailure Failure, uint64 BeforeStep=MAX_uint64);
    // Server: queued steps still waiting (not the current order nor a running queued action).
    int32 QueuedSteps() const { return Queue.Num(); }
    // A non-Shift Direct Q/W/D request from the owner (2026-11-07 decision: a refused skill keeps the shift queue).
    // While steps wait, an entry that is not ready (LDOrderRules::SkillRequestReady) is refused here before Combat sees
    // it: true with Out holding the refusal; a Q/W still ends protection in the next Actions phase. False lets
    // Combat judge it.
    bool RefuseUnreadyDirect(const FLDCombatActionRequest& Request, FLDCombatActionReceipt& Out);
    // A non-Shift Direct request Combat took: once Combat admitted it (any verdict but a refusal) the steps queued
    // before it are dropped; a refusal leaves the queue as it was.
    void AwaitDirectVerdict(uint64 DirectSequence);
    // Death, leave or match close: ends pending and active orders without any new movement.
    void EndLifeOrders(ELDOrderCancelReason Reason=ELDOrderCancelReason::LifeEnded);
    void TransferReconnectLedgerTo(ULDNavigationComponent& Next);
    FLDMoveIdentity ReconnectOrderWatermark() const { return Book.Received; }
    void RestoreLocalOrderCursor(uint32 Order, uint32 CancelEpoch);
    // Combat's MatchReset: the controller outlives the match, its orders and order book do not. Ends the retired
    // match's orders and drops the whole book (idempotency window, request watermark, activation throttle) and the
    // content cache. The receipt serial stays: it is the owning connection's monotonic order, not match state.
    void ResetMatch();
    bool AuthorizesMove(const FLDMoveIdentity& Identity) const;
    // Server playtest heartbeat: the current authority order as "<kind>#<order>[:engaged][:forced][:lure]" with its fixed
    // destination or pinned target foot, "none" without one; a queued replacement adds "+pending".
    FString DescribeAuthorityOrder(FVector& OutPoint, bool& bOutHasPoint) const;
    bool AdvanceAuthorityMotion(const FLDAuthorityStep& Step, const FLDCombatBodyRef& Body,
        const FLDGameplayWritePermit& Permit, FString& Error);
    bool ProcessAuthorityOrders(const FLDGameplayWritePermit& Permit, FString& Error);
    bool ActivateBufferedCast(const FLDSpatialOrderRequest& Request, const FLDCombatActionRequest& Cast,
        const FLDGameplayWritePermit& Permit, FString& Error);
    void ReplyBufferedCastCancelled(const FLDSpatialOrderRequest& Request, const FLDCombatActionRequest& Cast,
        ELDOrderFailure OrderFailure, ELDCombatReject DirectReason);
    bool ReadPinnedTargetFoot(FVector& OutFootCm) const;
    // Server unstuck probe (LDBodyUnstuck): whether this owner's body can start a complete route to Goal, planned exactly
    // like a move order from the body (including the terrain-exit fallback). Failure names why when it cannot.
    bool ProbeRouteFromBody(const FVector& Goal, FName Surface, ELDWorldQueryFailure& Failure, FString& Error) const;
    bool IsActiveCastOrderInFlight() const;
    // CB-01: an accepted press during a walk-to-cast replaces the walk (as a newer order would). The order ends Superseded;
    // a body already dashing keeps its motion. The Shift steps sent before the press go with it; a step sent after the
    // press (DirectSequence's arrival cut) stays. An unknown press drops them all.
    void SupersedeCastOrder(uint64 DirectSequence=0);
    uint32 QueryCount=0,RejectedMoves=0,Replans=0;
    double QueryMilliseconds=0;
    TArray<double> AcknowledgementMs;
    TArray<double> RouteAcceptanceMs;
    FString Status;
    FVector Destination=FVector::ZeroVector;
    // Explicitly callable for deterministic adversarial RPC probes; all validation is authority-side.
    UFUNCTION(Server,Reliable) void ServerSubmitOrder(const FLDSpatialOrderRequest& Request);
    UFUNCTION(Server,Reliable) void ServerQueueCombatAction(const FLDCombatActionRequest& Request, bool bAimPoint, FVector_NetQuantize10 AimCm);
    UFUNCTION(Server,Reliable) void ServerSubmitCast(const FLDSpatialOrderRequest& Request, const FLDCombatActionRequest& Cast);
    UFUNCTION(Server,Reliable) void ServerStop(FLDMoveIdentity Identity);
    UFUNCTION(Server,Unreliable) void ServerHeartbeat(FLDMoveIdentity Identity,uint32 Sequence);
    UFUNCTION(Client,Reliable) void ClientOrderReceipt(const FLDOrderReceipt& Receipt);
private:
    static constexpr double OrderQueryIntervalSeconds=.1;
    static constexpr double OrderNoProgressSeconds=2.;
    static constexpr double GoalShiftCm=50.;
    // A ground walk stops on the clicked point (within a waypoint tolerance), not a body width short of it.
    static constexpr double GoalAcceptanceCm=12.;
    static constexpr int32 MaxOrderRecords=16;
    // A CastUnit casts this far inside the skill's reach, so the target's next step does not take it out of range.
    static constexpr double CastMarginCm=10.;
    struct FPendingOrder
    {
        FLDSpatialOrderRequest Request;
        FLDMatchContext Match;
        FLDCombatBodyRef Body;
        int64 NotBeforeMs=0;
        bool bStop=false;
        ELDOrderCancelReason Reason=ELDOrderCancelReason::Stop;
        // Earliest aggressive intent of this life that a newer pending request superseded.
        TOptional<FLDAggressiveIntent> OwedAggression;
        // CastUnit: the Direct request cast once in reach.
        FLDCombatActionRequest Cast;
        // A non-Shift cast: the steps queued before it (serials below this) are dropped once it is admitted; 0 drops none.
        uint64 QueueCut=0;
        // P1-A knockback hold (LDOrderRules::AirborneOrderStep): the order arrived (or could not plan) under a push and waits
        // for the landing, since AirborneSinceMs.
        bool bAirborneHold=false;
        int64 AirborneSinceMs=0;
    };
    struct FActiveOrder
    {
        FLDSpatialOrderRequest Request;
        FLDMatchContext Match;
        FLDCombatBodyRef Body;
        FLDCombatActionRequest Cast;
        TArray<FVector> Points;
        int32 PointIndex=0;
        FVector Goal=FVector::ZeroVector;          // end of the current path
        FVector Destination=FVector::ZeroVector;   // fixed ground destination (MoveGround/AttackMove)
        FVector TargetFoot=FVector::ZeroVector;    // pinned target at the latest authorized sample
        FVector PlannedTargetFoot=FVector::ZeroVector;
        FVector SentGoal=FVector::ZeroVector;
        FName Surface;
        float Acceptance=40;
        double RangeCm=0;
        FGuid Target;
        TWeakObjectPtr<class ALDBreakableProp> Prop;
        uint32 PropSerial=0;
        // KickBag: the observed key of its owner's bag the order walks up to and kicks; bKicked once its swing is accepted
        // (the order lasts until the swing releases, so a stop or a new order still withdraws it).
        FGuid KickBag;
        bool bKicked=false;
        uint32 TargetEpoch=0;
        uint32 HeartbeatSequence=0;
        uint64 AttackCycle=0;
        uint64 LifeRevision=0;
        double LastHeartbeat=0, LastProgress=0, BestProgress=0, NextChasePlan=0;
        bool bHumanLease=false, bPinned=false, bEngaged=false, bCloseIn=false;
        bool bReplanned=false, bForceReplan=false, bProgressReplan=false;
        bool bProtectionRemoved=false, bSentGoal=false, bSentEngaged=false;
        FGuid SentTarget;
        uint32 SentTargetEpoch=0;
        // Pursuit while the next basic beat is not ready yet: the target is in range but walking away, so the body
        // keeps following instead of holding at the range edge (no stop-and-go when chasing at a similar speed).
        bool bPress=false;
        // Taunt chase: server-made, never in the owner's book or receipts; Identity.Order stays 0.
        bool bForced=false;
        FLDCombatBodyRef ForcedTarget;
    };
    struct FOrderRecord
    {
        FLDSpatialOrderRequest Request;
        bool bStop=false;
        FLDOrderReceipt Receipt;
    };
    // One shift-queued step: a spatial order (bAction false) or a Direct Q/W/D request handed to Combat in turn.
    struct FQueuedStep
    {
        bool bAction=false;
        FLDSpatialOrderRequest Order;
        FLDCombatActionRequest Action;
        // A direction action re-aimed toward this ground point from the body when its turn comes.
        bool bAimPoint=false;
        FVector AimCm=FVector::ZeroVector;
        FLDMatchContext Match;
        FLDCombatBodyRef Body;
        int64 NotBeforeMs=0;
        // Arrival order of the step (QueueStepSerial), so a later non-Shift skill drops only the steps sent before it.
        uint64 Serial=0;
    };
    // A non-Shift Direct request Combat is judging (AwaitDirectVerdict): the steps queued before it (serials below
    // QueueCut) go once Combat admitted it.
    struct FAwaitedDirect
    {
        uint64 Sequence=0;
        uint64 QueueCut=0;
    };
    // An aggressive step ends protection in the next Actions phase after it was sent (APP_SPEC 7.1), not when it runs,
    // even when it is dropped before then. The earliest such intent of the life is enough.
    struct FOwedAggression
    {
        FLDAggressiveIntent Intent;
        FLDMatchContext Match;
        FLDCombatBodyRef Body;
    };
    ALDPlayerController* Controller() const;
    ALDGameMode* AuthorityMode() const;
    bool IsLocalOwner() const;
    bool IsHumanOwner() const;
    const FLDDemoContentSnapshot* DemoContent();
    bool QueryBodyGround(FLDLegalGround& Out, FCollisionShape& Capsule, ELDWorldQueryFailure& Failure, FString& Error) const;
    bool PlanFromBody(const FVector& Goal, FName Surface, LDPathSteering::EGoal GoalKind, FLDCompletePath& Path,
        FLDLegalGround& To, bool& bStartKnown, ELDWorldQueryFailure& Failure, FString& Error) const;
    // Route start for every planner: the body's registered ground through LDPathSteering::PlanStart.
    bool QueryPlanStart(FLDLegalGround& Out, FCollisionShape& Capsule, ELDWorldQueryFailure& Failure, FString& Error) const;
    // Route from this owner's body to Goal: a clicked ground point stays strict; a chased body's foot is planned as a
    // body goal (LDPathSteering::PlanRoute). Projected is the planned end.
    bool Plan(const FVector& Goal, FName SurfaceHint, LDPathSteering::EGoal GoalKind, TArray<FVector>& Out, FVector& Projected,
        ELDWorldQueryFailure& Failure, FString& Error);
    // Local route check of a ground point from this body, for click feedback only: false with bKnown when the route
    // fails; true without bKnown when the body's own support cannot be read this frame. The server still decides.
    bool ProbeGround(const FVector& GroundCm, bool& bKnown, FVector* OutProjected = nullptr) const;
    // ---- Owning client pointer: hover target, cursor and the held move button.
    void TickPointer();
    void ClearPointer();
    void TickHeldMove();
    ALDPointerFeedback* EnsurePointer();
    // P1-A: the ground marker of a sent move or attack-move: at the local route check's planned end (a clamp to the reachable
    // shore or wall foot shows as one, ALDPointerFeedback::ShowMoveSnap, with LDAudioFeel::ShoreSnap), or the red cross where
    // that check already fails. Without a local answer (the body off its feet) no ring is guessed at the clicked point: the
    // marker waits for the server's receipt of that order (ShowReceiptMark: its planned goal, or the cross on a refusal).
    void ShowGroundMark(const FVector& ClickedCm, bool bAttack);
    void ShowPlannedMark(const FVector& ClickedCm, const FVector& PlannedCm, bool bAttack);
    void ShowReceiptMark(const FLDOrderReceipt& Receipt);
    struct FDeferredMark
    {
        FLDMoveIdentity Identity;
        FVector ClickedCm=FVector::ZeroVector;
        bool bAttack=false;
    };
    FDeferredMark DeferredMark;
    TWeakObjectPtr<ALDPointerFeedback> Pointer;
    TOptional<FVector2D> DevPointer;
    TOptional<TPair<FVector, FVector>> DevAimRay;
    FGuid Hovered;
    uint32 HoveredEpoch=0;
    FVector HeldPoint=FVector::ZeroVector;
    double LastClickMoveSentAt=-1.;
    FVector LastClickMoveGoalCm=FVector::ZeroVector;
    FLDMoveIdentity LastClickMoveIdentity;
    double LastCursorProbeAt=-1.;
    FVector2D LastCursorProbePx=FVector2D(-1000.,-1000.);
    bool bCursorGroundBlocked=false;
    // What the last route probe under the pointer was asked, in cells: the pointer's ground point (CursorGroundCellCm) and
    // the body (CursorBodyCellCm) in the same registered world keep its answer, so neither a resting pointer nor a walk
    // searches a route eight times a second.
    static constexpr double CursorGroundCellCm=25.;
    static constexpr double CursorBodyCellCm=50.;
    FIntVector CursorProbeGround=FIntVector::ZeroValue;
    FIntVector CursorProbeBody=FIntVector::ZeroValue;
    TWeakObjectPtr<const APawn> CursorProbePawn;
    FLDWorldRevision CursorProbeWorld;
    double CursorProbedAt=-1.;
    double HeldSentAt=0;
    bool bHeldMove=false;
    // The casts sent while the move button was held: the held move waits until the latest cast order ended and every one
    // of their Combat actions finished or was refused, then the first repeat goes out without the pointer having to move.
    FLDMoveIdentity HeldCastOrder;
    TArray<uint64> HeldCastSequences;
    double HeldCastQuietSince=-1.;
    bool bHeldResume=false;
    void HoldMoveForCast(const FLDCombatActionRequest& Cast);
    void ClearHeldCast();
public:
    void InvalidateClickMoveCoalesce() { LastClickMoveSentAt=-1.; LastClickMoveIdentity={}; }
    // Owning client: every combat receipt, so a held move resumes only after its cast left the body free.
    void NoteCombatReceipt(const FLDCombatActionReceipt& Receipt);
private:
    // ---- Owning client.
    bool NextLocalIdentity(bool Cancel, FLDMoveIdentity& Out);
    // False when the order was not sent (no life, suppressed input or exhausted identities).
    bool SendOrder(FLDSpatialOrderRequest Request, const TCHAR* PendingStatus, const FLDCombatActionRequest* Cast=nullptr,
        bool bAutomaticAttack=false);
    void SendAttackUnit(const FGuid& Observed, uint32 ObservationEpoch, bool bQueue, bool bAutomatic);
    // Owning client playtest log of a sent order (LD_SELF_ORDER), rate-limited; own intent and public identities only.
    void LogOwnOrder(const FLDSpatialOrderRequest& Request);
    LDLog::FRateLimit OrderLogLimit{.25};
    void ApplyPrediction();
    // Remote owning client: a plain (non-Shift) ground order walks its local route from the frame it is sent; its
    // receipts then keep, replan or end that walk (LDOwnerPrediction).
    void PredictSentGround(const FLDSpatialOrderRequest& Request);
    void RefreshLocalActive();
    void Face(const FVector& Direction);
    // ---- Authority order book (LDNavigationOrders.cpp).
    bool ResolveOwnerCaller(FLDOrderCaller& Out, ELDOrderFailure& Failure) const;
    bool ValidateCaller(const FLDOrderCaller& Caller, const FLDMoveIdentity& Identity, ELDOrderFailure& Failure) const;
    void EnsureBook(const FLDMoveIdentity& Identity);
    void EndStaleServerOrders();
    // Drops the bound book and its idempotency window together.
    void ResetBook();
    const FOrderRecord* FindRecord(const FLDMoveIdentity& Identity) const;
    FOrderRecord* FindRecord(const FLDMoveIdentity& Identity);
    void AddRecord(const FLDSpatialOrderRequest& Request, bool bStop);
    FLDOrderReceipt Enqueue(const FLDOrderCaller& Caller, const FLDSpatialOrderRequest& Request, bool bStop,
        ELDOrderCancelReason Reason, const FLDCombatActionRequest* Cast=nullptr);
    FLDOrderReceipt SubmitSpatial(const FLDOrderCaller& Caller, const FLDSpatialOrderRequest& Request, const FLDCombatActionRequest* Cast);
    FLDOrderReceipt Reply(const FLDSpatialOrderRequest& Request, ELDOrderStatus Outcome, ELDOrderFailure Failure,
        bool bStore, bool bProtectionRemoved=false, uint64 LifeRevision=0);
    FLDOrderReceipt Replay(const FOrderRecord& Record);
    FLDOrderReceipt Publish(FLDOrderReceipt Receipt, bool bStore);
    FLDOrderReceipt MakeReceipt(const FActiveOrder& Order, ELDOrderStatus Outcome, ELDOrderFailure Failure) const;
    void PublishActive(ELDOrderStatus Outcome);
    bool LeaseFresh(const ALDGameMode& Mode, const FActiveOrder& Order) const;
    bool ActivatePending(ALDGameMode& Mode, const FLDGameplayWritePermit& Permit, FString& Error);
    bool AdmitOrder(ALDGameMode& Mode, ALDCharacter& Body, const FLDGameplayWritePermit& Permit, FActiveOrder& Order,
        ELDOrderFailure& Failure, FString& Error);
    bool AdvanceActive(ALDGameMode& Mode, ALDCharacter& Body, const FLDGameplayWritePermit& Permit, FString& Error);
    // KickBag/AttackProp swing: the owner's next Nav attack cycle through ALDCombatDirector::StartNavAttack. False when the
    // order ended instead (the caller is no longer its owner, or its attack cycles ran out).
    bool StartOrderAttack(ALDGameMode& Mode, const FLDGameplayWritePermit& Permit, class ALDBreakableProp* Prop, const FGuid& KickBag,
        FLDCombatActionReceipt& Out);
    // Taunted body: refuses its own orders and chases the taunter through this observer's current view.
    bool AdvanceForced(ALDGameMode& Mode, ALDCharacter& Body, const FLDCombatBodyRef& Self, const FLDCombatBodyRef& Taunter,
        const FLDGameplayWritePermit& Permit, FString& Error);
    bool AcquireTarget(ALDGameMode& Mode, ALDCharacter& Body, const FLDGameplayWritePermit& Permit,
        FLDAuthorityTargetSample& Out, bool& bFound, FString& Error);
    bool EngageTarget(ALDGameMode& Mode, ALDCharacter& Body, const FLDAuthorityTargetSample& Sample,
        const FLDGameplayWritePermit& Permit, FString& Error);
    // CastUnit within reach casts through ALDCombatDirector::StartNavCast and ends; otherwise it closes in like a chase.
    bool AdvanceCast(ALDGameMode& Mode, ALDCharacter& Body, const FLDAuthorityTargetSample& Sample,
        const FLDGameplayWritePermit& Permit, FString& Error);
    // Pursuit replanning shared by attack and cast orders while out of reach.
    bool ChaseTarget(ALDGameMode& Mode, ALDCharacter& Body, const FLDAuthorityTargetSample& Sample, FString& Error);
    // Reports a cast the order could not start as an ordinary Combat refusal to the owner.
    void RefuseCast(const FLDCombatActionRequest& Cast, ELDCombatReject Reason);
    // Readiness of a cast order at receipt (non-Shift) and at activation: refuses (CastRefused, with the Combat reason sent)
    // a skill that could not be cast anyway or does not take Modes' aim; OutReachCm is the body's current reach minus
    // CastMarginCm. OutEntry, when given, receives the skill's current availability (its target mode, range and placement).
    bool CastReady(ALDGameMode& Mode, const FLDCombatActionRequest& Cast, bool bUnit, double& OutReachCm, ELDOrderFailure& Failure,
        FLDCombatEntryView* OutEntry=nullptr);
    // Judges the cast now (ALDCombatDirector::StartNavCast). A final outcome ends the order (bRetry false); otherwise
    // Reject says why it must close in (OutOfRange/Blocked) or wait (Busy).
    bool TryNavCast(ALDGameMode& Mode, const FLDCombatActionRequest& Request, const FLDGameplayWritePermit& Permit,
        bool& bRetry, ELDCombatReject& Reject, FString& Error);
    // CastPoint: walks toward the aimed point and casts once it lies within reach, or from the end of its walk toward the
    // point when no complete path leads into reach (CB-03).
    bool AdvanceCastPoint(ALDGameMode& Mode, ALDCharacter& Body, const FLDGameplayWritePermit& Permit, FString& Error);
    FVector AuthoritySteering(const ALDCharacter& Body);
    void TrackProgress(const ALDCharacter& Body, double Now, bool bMoving);
    bool GroundArrived(const ALDCharacter& Body, const FActiveOrder& Order) const;
    void EndActive(ELDOrderStatus Outcome, ELDOrderFailure Failure, bool bHalt);
    // ---- Shift queue (LDNavigationOrders.cpp).
    // The end or refusal of one step: the next step follows, or the queue is dropped (LDOrderRules::QueueAfter).
    void SettleStep(ELDOrderFailure Failure);
    // Settles the protection owed by aggressive steps sent since the last Actions phase.
    void SettleQueuedAggression(ALDGameMode& Mode, const FLDGameplayWritePermit& Permit);
    // Reads Combat's verdict on the awaited non-Shift Direct requests: an admitted one drops the steps queued before it.
    void SettleDirectVerdicts(ALDGameMode& Mode);
    // Starts queued steps while nothing else holds the body: a spatial step becomes the pending request, an action
    // step is handed to Combat and runs until its receipt settles.
    void AdvanceQueue(ALDGameMode& Mode);
    void StartQueuedAction(ALDGameMode& Mode, FQueuedStep Step);
    // The next queued step is a ground walk: an arrival keeps its momentum instead of halting.
    bool QueueContinuesWalking() const;
    void ReleaseOrderLinks(const FActiveOrder& Order, bool bReleasePin);
    // ---- Owning-client state.
    // A queued own ground step still waiting on the server, shown as a waypoint until it starts or ends.
    struct FQueuedMark
    {
        FLDMoveIdentity Identity;
        FVector GroundCm=FVector::ZeroVector;
        bool bAttack=false;
    };
    TArray<FQueuedMark> QueuedMarks;
    void RefreshQueuedPath();
    FLDMoveIdentity Local, ClientActive;
    // Targets of sent AttackUnit orders, retained until their terminal receipts. ClientActive selects the accepted one;
    // pending and Shift-queued attacks cannot replace it. The receipt itself does not carry an observation handle.
    struct FAttackIntent
    {
        FLDMoveIdentity Identity;
        FGuid Observed;
        uint32 ObservationEpoch=0;
    };
    TArray<FAttackIntent> SentAttackTargets;
    // ReadRecentAttackTarget: the latest own attack's unit; Identity names the order (and so the match and life) it came from.
    FAttackIntent RecentAttack;
    void NoteRecentAttack(const FLDMoveIdentity& Identity, const FGuid& Observed, uint32 ObservationEpoch);
    // The follow-up of a non-Shift cast, and the last automatic attack whose refusal is no extra toast.
    FAttackIntent CastFollowUp;
    FLDMoveIdentity AutoAttackIdentity;
    void PrepareCastFollowUp(ELDSpatialOrderKind Kind, const FLDCombatActionRequest& Cast, bool bQueue, FGuid& OutTarget, uint32& OutEpoch) const;
    void RememberSentOrder(const FLDSpatialOrderRequest& Request, const FGuid& Target, uint32 ObservationEpoch, bool bAutomaticAttack);
    void ClearCastFollowUp();
    void StepCastFollowUp(const FLDOrderReceipt& Receipt);
#if WITH_DEV_AUTOMATION_TESTS
    friend class FLDControlFeelAutoAttackAfterCastTest;
    friend class FLDControlFeelElevationAimAndClipTest;
    friend bool LDTestRunDashOrderRetention(class FAutomationTestBase&);
    friend class FLDReconnectProtectionTest;
    friend class FLDDemoCombatProbe;
#endif
    bool bWasVoluntaryDashing=false;
    FLDCombatBodyRef VoluntaryDashBody;
    ELDSpatialOrderKind ActiveKind=ELDSpatialOrderKind::MoveGround;
    // The sent ground order walked before the server answered it (0 when none), and the kind of the walk being steered.
    FLDMoveIdentity EarlyOrder;
    // The last early walk that ended before it ran; its saved moves no longer replay.
    FLDMoveIdentity RevokedOrder;
    ELDSpatialOrderKind FollowKind=ELDSpatialOrderKind::MoveGround;
    FLDOrderReceipt LastReceipt;
    uint64 LastReceiptSerial=0;
    uint32 Serial=0,Epoch=0,AcceptedOrder=0,AcknowledgedOrder=0,HeartbeatSequence=0;
    uint32 SeenMatch=0,SeenLife=0;
    bool bFollowing=false,bLocalActive=false,bLocalPending=false,bLocalStop=false,bReplanned=false;
    bool bActiveHasGoal=false,bActiveEngaged=false;
    bool bRecenterHeld=false,bCameraInitialized=false;
    // CameraCentre holds a real static-map point from a body or a pan: the dead owner's camera may start there.
    bool bCameraCentreKnown=false;
    bool bHadFocus=true;
    TArray<FVector> Points;
    int32 PointIndex=0;
    FVector ActiveGoal=FVector::ZeroVector;
    FVector CameraCentre=FVector::ZeroVector;
    // Local presentation around that centre (LDCameraMotion): the delivery's step back, the memory of what was seen and the
    // glide after the own death. The glide only offsets the shown centre, so stopping or ending it leaves CameraCentre.
    float DeliveryProgress=0.f;
    LDSight::FMemory Sight;
    // The outline of the enemy under the pointer and of the attack order's target (LDBodyOutline), at most three bodies while
    // one of them still fades. A unit that left the view loses it at once.
    struct FOutlined
    {
        LDBodyOutline::FTrack Track;
        uint32 Epoch = 0;
        TWeakObjectPtr<const ULDHumanoidVisualComponent> Body;
        int32 Paint = INDEX_NONE;
    };
    TArray<FOutlined> Outlined;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> OutlinePaints;
    bool bOutlineRefused = false;
    void UpdateOutlines(const ALDPlayerController& PC, float Delta);
    void ClearOutlines();
    LDCameraMotion::FDeathGlide Glide;
    double DeathSeenAt=-1.;
    float GlideZoom=0.f;
    void ObserveSight(const ALDPlayerController& PC);
    void UpdateDeliveryPull(const ALDPlayerController& PC,float Delta);
    void UpdateDeathGlide(const ALDPlayerController& PC,bool bDeathView);
    // Player camera input ends the glide where the camera stands now.
    void TakeOverGlide();
    float AcceptanceRadius=float(GoalAcceptanceCm),ActiveAcceptance=float(GoalAcceptanceCm);
    double LastHeartbeatSent=-1000,LastProgress=0,BestProgress=0,LocalSentAt=0;
    TWeakObjectPtr<ALDCharacter> LastPawn;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    // ---- Authority order book (server only).
    TOptional<FPendingOrder> PendingOrder;
    TOptional<FActiveOrder> ActiveOrder;
    TArray<FQueuedStep> Queue;
    // DirectSequence of the queued action Combat is judging or running (0 when none); the queue waits for it.
    uint64 RunningQueuedAction=0;
    // Serial of the latest queued step (FQueuedStep::Serial); never reused within the component.
    uint64 QueueStepSerial=0;
    // Non-Shift Direct requests Combat took and has not judged yet; the queue waits for their verdicts.
    TArray<FAwaitedDirect> AwaitedDirect;
    // Each taken press's arrival cut, kept past its verdict for SupersedeCastOrder (the newest few).
    TArray<FAwaitedDirect> PressCuts;
    TOptional<FOwedAggression> QueueOwedAggression;
    TArray<FOrderRecord> Records;
    FLDOrderBook Book;
    uint64 NextReceiptSerial=0;
    uint32 ForcedSerial=0;
    // While a taunt replaces an order: that order's unreleased swing at this taunter is kept (ReleaseOrderLinks).
    FLDCombatBodyRef KeptSwingTarget;
    // A forced chase that ended by itself (no path, no progress) is retried after one order query interval.
    LDOrderRules::FForcedRetry ForcedRetry;
    // The last knockback count Navigation saw on its body life; a new knockback drops the current order (#112 §5).
    FLDCombatBodyRef KnockbackBody;
    uint64 SeenKnockbackSerial=0;
};
