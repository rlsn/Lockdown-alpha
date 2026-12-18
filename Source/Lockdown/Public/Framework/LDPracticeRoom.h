#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "Framework/LDTurfRush.h"
#include "LDPracticeRoom.generated.h"

struct FLDDemoProgressionDefinition;
class ALDShowdownRingMarker;
class UWorld;

// Phase 4 P4-C 后街练功场: the practice field's three player-facing toggles (ULDDevTestPanel's top strip), settled by the
// authority only in the practice field (ALDVFXTestGameMode); an ordinary room refuses every one of them (LDDevTest).
//  ① 无限连招 ⇄ L8 / L16 实战校验 (per player): zero cooldown and no momentum price, or exactly the real level, the real
//    cooldowns and the real 100 momentum bar. Up, the reward path's XP raises the contender to the level's threshold; down
//    (Phase 4R), the contender is rebuilt: back to the match start (level 1, zero XP, no allocated points or cards, Q/W/E on
//    their default deliveries, HP full) and raised again through the same reward path, so level, XP, points and the derived
//    stats are exactly those of the target level.
//  ② 陪练 (room host): 木桩 (the monster dummies stand and take hits), 野怪反击 (they chase and strike back, the default) or
//    模拟持章冲圈 AI (Phase 4R): one registered dummy contender carries a badge from a start point to a delivery ring of the
//    final's TURF.DeliveryRadiusCm about 30-35 m away on the flat street and reads TURF.DeliverSec there, round after round
//    (FLDPracticeRunnerLoop, which runs the final's own FLDTurfRush pickup and delivery rules); players chase, interrupt and
//    kill it. Leaving the mode tears the ring, the badge and the runner's role down.
//  ③ 一键复原街区 (room host: every breakable prop whole again and every human's cooldowns ready) ⇄ 好友斗牛 PK (room host:
//    the 1-3 humans may hurt one another; a human who dies stands again where he fell after DuelRespawnWaitMs, full).
UENUM()
enum class ELDPracticeSparring : uint8 { Dummies = 0, MonstersFightBack = 1, EmblemRunner = 2 };

// 模拟持章冲圈 AI: where the current round stands. Off outside the mode; Pickup: the badge lies at the start point; Run: the
// runner carries it towards the ring; Read: he reads in the ring; Reset: the round ended and the next one waits its pause.
UENUM()
enum class ELDPracticeRunnerPhase : uint8 { Off = 0, Pickup = 1, Run = 2, Read = 3, Reset = 4 };
// How the last finished round ended: delivered; the badge knocked down by a full 掏兜 stack (it lies where he stood through
// the pause); the runner killed (the badge is gone); the badge's life ran out.
UENUM()
enum class ELDPracticeRunnerOutcome : uint8 { None = 0, Delivered = 1, Interrupted = 2, Killed = 3, Expired = 4 };

namespace LDPracticeRoom
{
    // SetPracticeBudget's amounts: 0 无限连招, else the real-check level.
    constexpr int64 UnlimitedBudget = 0;
    constexpr int64 BudgetLevels[] = {8, 16};
    LOCKDOWN_API bool IsBudget(int64 Amount);
    // How a contender at CurrentXP / CurrentLevel reaches exactly TargetLevel: OutGrant is the XP the reward path grants
    // (0 when he already stands at that level); bOutRebuild when he stands above it: he goes back to the match start (zero XP,
    // level 1) first and OutGrant is then the target's whole threshold. False when TargetLevel is past the catalog's top
    // level or its threshold is missing.
    LOCKDOWN_API bool BudgetGrantXP(const FLDDemoProgressionDefinition& Progression, int64 CurrentXP, uint8 CurrentLevel,
        uint8 TargetLevel, int64& OutGrant, bool& bOutRebuild);
    // The practice rings: how far from the first player's seat the authority tries their centres (a 16-point compass at each
    // distance, in this order), and the free ground between their edges.
    LOCKDOWN_API void CourseRingCandidates(const FVector& SeatCm, TArray<FVector>& Out);
    inline constexpr double CourseRingGapCm = 400.;
    // 模拟持章冲圈 AI's route: the start point and the ring centre stand between these straight-line distances apart (the
    // approved 30-35 m) and the walk between them is no longer than the upper one.
    inline constexpr double RunnerRouteMinCm = 3000.;
    inline constexpr double RunnerRouteMaxCm = 3500.;
    // The ring centres the authority tries around Start, in their fixed order (deterministic): every direction of a
    // 16-point compass at the middle of the route band, then at its two ends.
    LOCKDOWN_API void RunnerRingCandidates(const FVector& StartCm, TArray<FVector>& Out);
    // Whether Start and Ring stand within the route band (ground plane).
    LOCKDOWN_API bool IsRunnerSpan(const FVector& StartCm, const FVector& RingCm);
    // Duel off: a human's effect never reaches another human (its own body and every non-human stay reachable).
    LOCKDOWN_API bool IsolatesHit(bool bDuel, bool bSourceHuman, bool bTargetHuman, bool bSameEntity);
    // 好友斗牛 PK: a human who dies stands again where he fell after this wait (the approved P4-C design), full; every other
    // death keeps its Ordinary wait.
    inline constexpr int64 DuelRespawnWaitMs = 1500;
    LOCKDOWN_API int64 RespawnWaitMs(bool bDuel, bool bHuman, int64 OrdinaryMs);
    // 木桩: the monster dummies take no hostile source (they stand and are hit); the other modes keep the camp rules.
    LOCKDOWN_API bool MonstersStandStill(ELDPracticeSparring Mode);
    // Whether the authority admits the mode: all three in the practice field (every other room refuses the toggle itself).
    LOCKDOWN_API bool IsSparringAvailable(ELDPracticeSparring Mode);
    // The strip's labels (player-facing, no digits beyond the level tags the design names).
    LOCKDOWN_API FString BudgetLabel(int64 Amount);
    LOCKDOWN_API FString SparringLabel(ELDPracticeSparring Mode);
    // 一键复原街区: raised on the authority after the reset commits, so each breakable prop of World can stand whole again
    // (ALDBreakableProp subscribes; the practice field is the only caller).
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnBlockReset, UWorld*);
    LOCKDOWN_API FOnBlockReset& OnBlockReset();
}

// 模拟持章冲圈 AI's runner as one authority boundary samples him.
struct FLDPracticeRunnerSample
{
    bool bAlive = false;
    uint32 Life = 0;
    FVector FootCm = FVector::ZeroVector;
    // The final's own D0 breaks since the last boundary (ALDCombatDirector::InterruptSpray / NotePickpocket, the same calls
    // the final takes): a stun 盾在人在 did not hold clears a running read, the badge stays carried; a full 掏兜 stack knocks
    // the badge down where he stands. Damage, slows and roots break nothing, as in the final.
    bool bStunned = false;
    bool bKnocked = false;
};

// 模拟持章冲圈 AI's sandbox loop (pure; ALDVFXTestGameMode drives it on the authority and walks the runner's body to Goal()).
// Each round places one badge at the start point and runs the final's own FLDTurfRush on it: the runner picks it up inside
// the pickup radius, carries it into the one delivery gate (the ring) and reads there for its DeliverMs; leaving the ring
// breaks the read, and a rival standing in the ring holds it, both as in the final. The final's D0 breaks apply as there: an
// unheld stun clears the running read (he reads again from the start), a full 掏兜 stack knocks the badge down (the round
// ends with it lying where he stood), and nothing else (damage, slows, roots) touches the read or the badge; a dead runner
// (or a new life) loses it; a delivery or the badge's life running out ends the round too. After every end the next round
// places a new badge at the start point once PauseMs passed and the runner is alive.
class LOCKDOWN_API FLDPracticeRunnerLoop
{
public:
    // InRush: the final's pickup, read and badge-life terms; RingRadiusCm its delivery radius. False with Error on invalid
    // terms or a ring that overlaps the start point. The first round starts at the first boundary the runner is alive.
    bool Begin(const FLDTurfRushParams& InRush, double RingRadiusCm, const FGuid& InRunner, const FVector& StartCm,
        const FVector& RingCm, int64 InPauseMs, int64 AtMs, FString& Error);
    void End() { *this = FLDPracticeRunnerLoop(); }
    bool IsActive() const { return Phase != ELDPracticeRunnerPhase::Off; }
    // One boundary at AtMs (never earlier than the last). Rivals: the humans' bodies; they hold a read standing in the ring
    // and never take the badge (they join the rush only while the runner carries it).
    bool Step(int64 AtMs, const FLDPracticeRunnerSample& Sample, TConstArrayView<FLDTurfBodySample> Rivals, FString& Error);
    // Where the runner walks now: the badge in Pickup, the ring in Run and Read, the start point in Reset.
    FVector Goal() const;
    // How near Goal counts as there: the pickup radius at the badge or the start point, the ring's radius at the ring.
    double GoalReachCm() const;
    ELDPracticeRunnerPhase GetPhase() const { return Phase; }
    ELDPracticeRunnerOutcome GetLastOutcome() const { return LastOutcome; }
    const FGuid& GetRunner() const { return Runner; }
    // Rounds started, rounds finished and deliveries since Begin.
    uint32 GetRounds() const { return Rounds; }
    uint32 GetFinished() const { return Finished; }
    uint32 GetDeliveries() const { return Deliveries; }
    const FVector& GetStart() const { return Start; }
    const FVector& GetRing() const { return Ring; }
    double GetRingRadiusCm() const { return Gate.RadiusCm; }
    double GetPickupRadiusCm() const { return Params.PickupRadiusCm; }
    // The badge lies on the ground (at the start point before its pickup, where it dropped after an interrupted read).
    bool IsBadgeOnGround() const { return bBadgeOnGround; }
    const FVector& GetBadge() const { return Badge; }
    // The running read is held by a rival in the ring.
    bool IsReadHeld() const;
    // The instant the next round may start (Reset only).
    int64 GetResumeAtMs() const { return ResumeAtMs; }
private:
    bool StartRound(int64 AtMs, uint32 Life, FString& Error);
    void EndRound(ELDPracticeRunnerOutcome Outcome, int64 AtMs, bool bBadgeLies, const FVector& BadgeCm);
    FLDTurfRushParams Params;
    FLDTurfGate Gate;
    FLDTurfRush Rush;
    FGuid Runner;
    FVector Start = FVector::ZeroVector;
    FVector Ring = FVector::ZeroVector;
    FVector Badge = FVector::ZeroVector;
    int64 PauseMs = 0;
    int64 ResumeAtMs = 0;
    int64 LastAtMs = 0;
    uint32 RoundLife = 0;
    uint32 Rounds = 0;
    uint32 Finished = 0;
    uint32 Deliveries = 0;
    bool bBadgeOnGround = false;
    ELDPracticeRunnerPhase Phase = ELDPracticeRunnerPhase::Off;
    ELDPracticeRunnerOutcome LastOutcome = ELDPracticeRunnerOutcome::None;
};

// 练功场的地盘与交章圈: one player's way through the two practice rings, public like the final's own spray and emblem.
USTRUCT()
struct LOCKDOWN_API FLDPracticeCourseRow
{
    GENERATED_BODY()
    UPROPERTY() FGuid Contender;
    // He sprayed the turf full and still has to hand the badge in; ProgressBp is then the delivery read, else the spray.
    UPROPERTY() bool bHoldsBadge = false;
    UPROPERTY() int32 ProgressBp = 0;
    // Turfs sprayed full and badges handed in since the field began.
    UPROPERTY() uint32 Sprays = 0;
    UPROPERTY() uint32 Deliveries = 0;
    bool operator==(const FLDPracticeCourseRow& Other) const
    {
        return Contender == Other.Contender && bHoldsBadge == Other.bHoldsBadge && ProgressBp == Other.ProgressBp
            && Sprays == Other.Sprays && Deliveries == Other.Deliveries;
    }
};

struct FLDPracticeCourseSample
{
    FGuid Contender;
    bool bAlive = false;
    uint32 Life = 0;
    FVector FootCm = FVector::ZeroVector;
};

// The practice turf and its delivery ring (pure; ALDVFXTestGameMode drives it on the authority). Every player sprays for
// himself, on the final's own terms (CAPTURE.SpraySec, its floors, TURF.DeliverSec and both radii): standing on the turf
// fills the spray, leaving or dying drops it to the last floor reached, a full one is a badge in hand; standing in the
// delivery ring reads it in, leaving keeps the read as in the final, dying loses the badge. Nobody else holds either ring, and
// the badge has no running life, so the two steps can be learned without a clock.
class LOCKDOWN_API FLDPracticeCourse
{
public:
    struct FTerms
    {
        int64 SprayMs = 0;
        TArray<int64> SprayFloorsMs;
        int64 DeliverMs = 0;
        double TurfRadiusCm = 0.;
        double DeliveryRadiusCm = 0.;
    };
    // False with Error on invalid terms or rings that touch.
    bool Begin(const FTerms& InTerms, const FVector& InTurfCm, const FVector& InDeliveryCm, int64 AtMs, FString& Error);
    bool IsActive() const { return Terms.SprayMs > 0; }
    // One boundary at AtMs (an earlier one counts no time).
    void Step(int64 AtMs, TConstArrayView<FLDPracticeCourseSample> Samples);
    const TArray<FLDPracticeCourseRow>& GetRows() const { return Rows; }
    const FVector& GetTurf() const { return Turf; }
    const FVector& GetDelivery() const { return Delivery; }
    const FTerms& GetTerms() const { return Terms; }
private:
    struct FRun
    {
        uint32 Life = 0;
        int64 ProgressMs = 0;
        int64 FloorMs = 0;
        // He stood in the ring he needs at the last boundary, so the time since counts.
        bool bInside = false;
    };
    FTerms Terms;
    FVector Turf = FVector::ZeroVector;
    FVector Delivery = FVector::ZeroVector;
    int64 LastAtMs = 0;
    TArray<FLDPracticeCourseRow> Rows;
    // One per row.
    TArray<FRun> Runs;
};

// The practice field's public room toggles, replicated to every member so each strip shows the same state. Spawned by
// ALDVFXTestGameMode at StartPlay and written only by it. Nothing private rides here (no build, point or cooldown, SC-06):
// 模拟持章冲圈 AI's public objective (its ring, its badge and the round) is as public as the final's gates and emblem.
UCLASS(NotPlaceable)
class LOCKDOWN_API ALDPracticeRoomState : public AInfo
{
    GENERATED_BODY()
public:
    ALDPracticeRoomState();
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    // Every machine but a dedicated server paints the runner's ring and badge locally (ALDShowdownRingMarker).
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // The world's room state (null outside the practice field or before it replicates).
    static const ALDPracticeRoomState* Find(const UWorld* World);
    // This machine's painted ring of the runner's delivery gate (null while none is shown).
    const ALDShowdownRingMarker* GetRingMarker() const { return RingMarker.Get(); }
    UPROPERTY(Replicated) ELDPracticeSparring Sparring = ELDPracticeSparring::MonstersFightBack;
    UPROPERTY(Replicated) bool bDuel = false;
    // How many 一键复原街区 resets committed in this field.
    UPROPERTY(Replicated) uint32 ResetSerial = 0;
    // 模拟持章冲圈 AI (FLDPracticeRunnerLoop): RunnerSerial counts the routes the authority laid (one per entry into the mode).
    UPROPERTY(Replicated) uint32 RunnerSerial = 0;
    UPROPERTY(Replicated) FGuid Runner;
    UPROPERTY(Replicated) ELDPracticeRunnerPhase RunnerPhase = ELDPracticeRunnerPhase::Off;
    UPROPERTY(Replicated) ELDPracticeRunnerOutcome RunnerOutcome = ELDPracticeRunnerOutcome::None;
    UPROPERTY(Replicated) uint32 RunnerRounds = 0;
    UPROPERTY(Replicated) uint32 RunnerFinished = 0;
    UPROPERTY(Replicated) uint32 RunnerDeliveries = 0;
    UPROPERTY(Replicated) FVector RingCentreCm = FVector::ZeroVector;
    UPROPERTY(Replicated) float RingRadiusCm = 0.f;
    UPROPERTY(Replicated) bool bBadgeShown = false;
    UPROPERTY(Replicated) FVector BadgeCm = FVector::ZeroVector;
    UPROPERTY(Replicated) float BadgeRadiusCm = 0.f;
    // The practice turf and delivery ring (FLDPracticeCourse); radii of 0 while the field has none.
    UPROPERTY(Replicated) FVector TurfCentreCm = FVector::ZeroVector;
    UPROPERTY(Replicated) float TurfRadiusCm = 0.f;
    UPROPERTY(Replicated) FVector DeliveryCentreCm = FVector::ZeroVector;
    UPROPERTY(Replicated) float DeliveryRadiusCm = 0.f;
    UPROPERTY(Replicated) TArray<FLDPracticeCourseRow> Course;
    const FLDPracticeCourseRow* FindCourse(const FGuid& Contender) const;
private:
    void PaintRunner();
    void PaintCourse();
    TWeakObjectPtr<ALDShowdownRingMarker> TurfMarker;
    TWeakObjectPtr<ALDShowdownRingMarker> DeliveryMarker;
    bool bCoursePaintFailed = false;
    TWeakObjectPtr<ALDShowdownRingMarker> RingMarker;
    TWeakObjectPtr<ALDShowdownRingMarker> BadgeMarker;
    // A ring that failed to build is reported once per route, never retried every frame.
    uint32 PaintFailedSerial = 0;
};
