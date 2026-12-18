#pragma once

#include "CoreMinimal.h"

// Turf Rush (App Spec §2.2): the wave's emblem, minted by the turf, carried to the delivery gate and delivered for one
// each. Pure rules sampled at authority boundaries; the turf itself is the FLDCaptureReducer.

// The match result a Capture phase decided at DueAtMs (a winning delivered score); Close locks it.
struct FLDTurfWin
{
    FGuid Winner;
    int64 DueAtMs = 0;
};

struct FLDTurfRushParams
{
    int32 WinScore = 0;
    int64 DeliverMs = 0;
    // An emblem's whole life from its mint, carried or on the ground.
    int64 LifeMs = 0;
    double PickupRadiusCm = 0;
    // SHOWDOWN.EmblemPickupFloorSec 换手保底: a contender picking up an emblem lying on the ground with less than this much
    // life left tops it up to this much from the pickup, once per contender per emblem (0: never).
    int64 PickupFloorMs = 0;
    bool IsValid() const { return WinScore > 0 && DeliverMs > 0 && LifeMs > DeliverMs && PickupRadiusCm > 0 && PickupFloorMs >= 0; }
};

struct FLDTurfGate
{
    FName Id;
    FVector2D CentreCm = FVector2D::ZeroVector;
    double RadiusCm = 0;
    bool Contains(const FVector& FootCm) const { return FVector2D::DistSquared(FVector2D(FootCm), CentreCm) <= RadiusCm * RadiusCm; }
    // A read already running at this gate keeps going while the foot stays within LDTurfRush::GateKeepCm beyond its rim
    // (hysteresis: a dash's slide past the edge does not break it); a read only starts inside (Contains).
    bool Keeps(const FVector& FootCm) const;
};

// A contender body as the boundary sees it. Seat is the roster position (the last pickup tiebreak). bZoneHeld: a rival's
// 画地为牢 zone covers his gate this boundary (FLDZoneChannelHolds), which holds his read like a rival standing in it.
struct FLDTurfBodySample
{
    FGuid Contender;
    uint32 Life = 0;
    FVector FootCm = FVector::ZeroVector;
    bool bAlive = false;
    bool bProtected = false;
    int32 Seat = 0;
    bool bZoneHeld = false;
    // Knockbacks that landed on this body life so far (ALDCombatDirector::ReadKnockbackSerial); 0 where no combat runs.
    uint64 PushSerial = 0;
};

// One emblem: carried (Carrier valid) or lying on the ground; it vanishes at ExpireAtMs, LifeMs from its mint. 交章读条停表:
// while its carrier reads at a gate (his channel runs, held or not) its life stands still: each boundary moves ExpireAtMs
// on by the time since the last, and once the read ends the remaining life runs on.
struct FLDEmblem
{
    uint64 Serial = 0;
    FGuid Carrier;
    FVector PositionCm = FVector::ZeroVector;
    int64 ExpireAtMs = 0;
    // 掏兜: each former carrier whose emblem was knocked down cannot pick it up again before his instant here; another
    // contender carrying or dropping it meanwhile does not end the lock.
    TMap<FGuid, int64> NoPickupUntilMs;
    // The contenders whose pickup of this emblem already used its 换手保底 (FLDTurfRushParams::PickupFloorMs).
    TSet<FGuid> FloorTakenBy;
    bool IsCarried() const { return Carrier.IsValid(); }
};

// A carrier standing in a gate: the delivery lands at DueAtMs unless he leaves, loses the emblem or is stunned first. While
// another eligible contender stands in the same gate the channel is held: DueAtMs is 0 and KeptMs keeps the progress,
// which runs on from there once the gate is clear.
struct FLDTurfDelivery
{
    FName Gate;
    int64 StartedAtMs = 0;
    int64 DueAtMs = 0;
    int64 KeptMs = 0;
    bool bHeld = false;
    bool bLeftGate = false;
    // Phase 2F: the hold comes from a rival's 画地为牢 zone (no rival stands in the gate).
    bool bZoneHeld = false;
    // The reader's PushSerial when the read started. The keep tolerance only forgives his own momentum: once a knockback
    // or pull lands during the read, only the gate's true rim holds it.
    uint64 PushSerial = 0;
    bool KeepsOn(const FLDTurfGate& Read, const FVector& FootCm, uint64 BodyPushSerial) const
    { return BodyPushSerial == PushSerial ? Read.Keeps(FootCm) : Read.Contains(FootCm); }
};

struct FLDTurfScore
{
    int32 Score = 0;
    // The instant the current score was reached (the timeout tiebreak); 0 at zero points.
    int64 ReachedAtMs = 0;
};

enum class ELDTurfEventKind : uint8 { Minted, Dropped, PickedUp, Expired, DeliveryStarted, DeliveryBroken, Delivered, DeliveryHeld,
    DeliveryResumed };

struct FLDTurfEvent
{
    ELDTurfEventKind Kind = ELDTurfEventKind::Minted;
    FGuid Contender;
    uint64 Emblem = 0;
    FVector PositionCm = FVector::ZeroVector;
    int64 AtMs = 0;
    int32 Score = 0;
    FName Gate;
};

// The objective standing of one contender for the timeout and same-instant judgement (App Spec §2.2); no damage, no kills.
struct FLDTurfStanding
{
    FGuid Contender;
    int32 Score = 0;
    int64 ReachedAtMs = 0;
    uint32 Sprays = 0;
};

struct FLDResultWaveSummary;

// P3-E: why a carried emblem left its carrier's hands (the values of ELDResultWaveLoss): Shot = he died (击落), Pickpocket =
// 掏兜, Left = he left the room.
enum class ELDTurfLoss : uint8 { None, Shot, Pickpocket, Left };
enum class ELDTurfWaveEnd : uint8 { Unfinished, Delivered, Expired };

// P3-E: one emblem's story, recorded on the authority as it happens and never published before the result locks.
struct FLDTurfWave
{
    uint64 Serial = 0;
    FGuid Sprayer;
    int64 MintedAtMs = 0;
    // The carrier it last had (kept while it lies on the ground), for the hand changes.
    FGuid LastCarrier;
    int32 HandChanges = 0;
    ELDTurfLoss FirstLoss = ELDTurfLoss::None;
    FGuid FirstLoser;
    ELDTurfLoss LastLoss = ELDTurfLoss::None;
    FGuid LastLoser;
    ELDTurfWaveEnd End = ELDTurfWaveEnd::Unfinished;
    // Delivered: the deliverer; Expired or (frozen) Unfinished: the carrier then, invalid on the ground.
    FGuid Finisher;
    int64 EndedAtMs = 0;
    // The read its carrier still lacked at a gate when it expired (or when the result froze it); INDEX_NONE otherwise.
    int64 ShortMs = INDEX_NONE;
};

namespace LDTurfRush
{
    // The real-time cadence: the retired LiveMarker rule's marker (before Phase 2F's sonar pulse), and the live marker of a
    // carrier reading at a gate or overheated (FLDCarrierPing).
    constexpr int64 MarkerRefreshMs = 500;
    // 交章防穿圈: how far past a gate's rim a running read (the final's emblem, F3's black box) still holds.
    constexpr double GateKeepCm = 35.;
    // 跑没影: a carrier's feet since his pickup (instant, foot), oldest first.
    using FCarrierTrail = TArray<TPair<int64, FVector>>;
    // Adds the foot sampled at AtMs and keeps only the newest sample at least GhostMs old and everything after it.
    LOCKDOWN_API void RecordTrail(FCarrierTrail& Trail, int64 AtMs, const FVector& FootCm, int64 GhostMs);
    // The carrier's public marker: where he stood GhostMs ago (the oldest kept sample) for a holder of the agility top
    // tier (bGhost), his live foot otherwise or without a trail.
    LOCKDOWN_API FVector MarkerFoot(const FCarrierTrail* Trail, const FVector& LiveFootCm, bool bGhost);
    // Where the carrier stood DelayMs before AtMs: the newest sample at least that old, the oldest one (his pickup) when he
    // has carried for less, his live foot without a trail or without a delay.
    LOCKDOWN_API FVector FootAgo(const FCarrierTrail* Trail, int64 AtMs, int64 DelayMs, const FVector& LiveFootCm);
    // Every carried emblem's trail, keyed by the emblem and restarted whenever it changes hands, so a new carry (even one
    // picked up in the step its carrier lost another) starts at its pickup; an emblem no one carries drops its trail.
    struct FEmblemTrail { FGuid Carrier; FCarrierTrail Feet; };
    using FEmblemTrails = TMap<uint64, FEmblemTrail>;
    LOCKDOWN_API void RecordTrails(FEmblemTrails& Trails, TConstArrayView<FLDEmblem> Emblems, TFunctionRef<FVector(const FGuid&)> FootOf,
        int64 AtMs, int64 GhostMs);
    // Phase 2F 加速带: the pad (index into Pads) each foot stands on now (within RadiusCm of its centre); a body on a pad now that
    // stood on no pad, or on another one, at the last boundary stepped onto it (Entered). InOutOnPad keeps the bodies on a pad
    // now. No pad (a level without final_boost_*) never boosts anyone.
    LOCKDOWN_API void StepPads(TConstArrayView<FVector> Pads, double RadiusCm, TConstArrayView<TPair<FGuid, FVector>> Feet,
        TMap<FGuid, int32>& InOutOnPad, TArray<TPair<FGuid, int32>>& Entered);
    // SHOWDOWN.RespawnGate*: the centres of the gates under threat: a gate an emblem lies within ThreatCm of (horizontal;
    // EmblemsCm: each emblem's public place, a carried one at its public marker, SC-06), or one a carrier reads at
    // (ReadingGates, public through the emblem's delivery fields).
    LOCKDOWN_API void ThreatenedGates(TConstArrayView<FLDTurfGate> Gates, TConstArrayView<FVector> EmblemsCm,
        TConstArrayView<FName> ReadingGates, double ThreatCm, TArray<FVector2D>& Out);
    // The final respawns (Respawns, in route order) offered while the Threatened gates are under threat: each at least GuardCm
    // (horizontal) from every threatened gate or, when fewer than KeepCount are, the KeepCount farthest from their nearest
    // threatened gate (ties keep the route order). Out: the kept indices in route order; no threatened gate keeps them all.
    LOCKDOWN_API void GuardRespawns(TConstArrayView<FVector> Respawns, TConstArrayView<FVector2D> Threatened, double GuardCm,
        int32 KeepCount, TArray<int32>& Out);
}

// How the public reads a carrier's place, shared by the final's emblem and the F3 escort's black box so the rule changes in
// one place (Phase 2F, APP_SPEC §2.2). SonarPulse: the carrier's place goes public once a pulse, every PulseMs from his
// pickup (CHASE.SonarPulseSec), at where he stood DelayMs before the pulse (CHASE.SonarDelaySec), or GhostDelayMs before it
// for a holder of the agility top tier (跑没影, MILESTONE.GhostDelaySec). While he reads at a gate or overheats the marker is
// his live foot at every boundary (bLive), whatever his tier. LiveMarker is the retired rule (a live marker every
// LDTurfRush::MarkerRefreshMs), kept for its regression tests.
enum class ELDCarrierLocate : uint8 { LiveMarker = 0, SonarPulse = 1 };

struct LOCKDOWN_API FLDCarrierLocator
{
    ELDCarrierLocate Rule = ELDCarrierLocate::LiveMarker;
    int64 PulseMs = 0;
    int64 DelayMs = 0;
    int64 GhostDelayMs = 0;
    static FLDCarrierLocator Sonar(int64 InPulseMs, int64 InDelayMs, int64 InGhostDelayMs);
    // How long a carrier's trail must reach back for this rule.
    int64 TrailMs() const;
    // Whether the public marker refreshes at AtMs (LastAtMs: its last refresh; bChanged: the carry changed hands).
    bool Due(int64 LastAtMs, int64 AtMs, bool bChanged) const;
    // The public marker at AtMs of a carrier whose trail since pickup is Trail and whose live foot is LiveFootCm.
    FVector Marker(const LDTurfRush::FCarrierTrail* Trail, const FVector& LiveFootCm, bool bGhost, int64 AtMs = 0) const;
};

// One carried emblem's public place under the sonar pulse: the marker, its last pulse and the next one (authority ms), and
// whether it shows live now. A new carrier (a pickup) pulses at once. Live, the marker follows his foot at the real-time
// cadence of the retired live marker (LDTurfRush::MarkerRefreshMs), and at once when he turns live.
struct LOCKDOWN_API FLDCarrierPing
{
    FGuid Carrier;
    FVector MarkerCm = FVector::ZeroVector;
    int64 PulseAtMs = 0;
    int64 NextPulseAtMs = 0;
    int64 LiveAtMs = 0;
    bool bLive = false;
    // One boundary: true when the public marker moved or a pulse fired (bOutPulsed), false when nothing public changed.
    bool Advance(const FLDCarrierLocator& Locator, const FGuid& InCarrier, int64 AtMs, bool bInLive, const LDTurfRush::FCarrierTrail* Trail,
        const FVector& LiveFootCm, bool bGhost, bool& bOutPulsed);
};

// Phase 2F 8 秒不推进过热 (CHASE.Overheat*): a carrier farther than GateDistanceCm of walk from the gate who, while not under
// hard control, goes StallMs without getting ProgressCm closer than his best walk so far overheats; making that progress
// (or reaching GateDistanceCm) cools him. Hard control pauses the stall clock without resetting it. Review1-B 切北坡: on the
// side route's corridor (the caller passes his walk left along it, SideLeftCm), getting ProgressCm farther along the side
// route than his best there is progress as well (the side route's first steps lengthen the walk to the gate).
struct FLDCarrierHeatParams
{
    int64 StallMs = 0;
    double ProgressCm = 0;
    double GateDistanceCm = 0;
    bool IsValid() const { return StallMs > 0 && ProgressCm > 0 && GateDistanceCm >= 0; }
};

struct LOCKDOWN_API FLDCarrierHeat
{
    enum class EChange : uint8 { None, Overheated, Cooled };
    FGuid Carrier;
    uint64 Emblem = 0;
    double BestCm = -1.;
    double LastPathCm = -1.;
    // The best walk left along the side route since he entered its corridor (negative: off it).
    double SideBestCm = -1.;
    int64 StallMs = 0;
    int64 LastAtMs = 0;
    bool bOverheated = false;
    // Restarts the watch for a new carry (another carrier or emblem); an unchanged carry keeps it.
    void Track(const FGuid& InCarrier, uint64 InEmblem, int64 AtMs);
    // One boundary at AtMs: PathCm is this boundary's walk to the gate (negative: not sampled now, the time still counts);
    // SideLeftCm, sampled with it, his walk left along the side route while he is on its corridor (negative: off it).
    EChange Step(const FLDCarrierHeatParams& Params, int64 AtMs, double PathCm, bool bHardControlled, double SideLeftCm = -1.);
};

// Phase 2F 画地为牢 终局联动 (MILESTONE.ZoneChannel*): a live zone of a brains top-tier holder covering the gate of a rival
// carrier holds that carrier's read as if the holder stood in the gate (D0: only a hold, the progress kept). One zone holds one
// carrier at most HoldMs in all in a wave; a holder's hold starts at most once per CooldownMs (from its start) in a wave. A
// new wave (another emblem) forgets every hold, cooldown and zone time used.
struct LOCKDOWN_API FLDZoneChannelHolds
{
    struct FClaim { FGuid Holder; FGuid Zone; };
    struct FHold { FGuid Holder; FGuid Zone; FGuid Carrier; int64 SinceMs = 0; int64 UntilMs = 0; };
    enum class EEdge : uint8 { Started, Ended };
    struct FEdge { EEdge Kind = EEdge::Started; FHold Hold; int64 AtMs = 0; };
    uint64 Wave = 0;
    TArray<FHold> Active;
    TMap<FGuid, int64> CooldownUntilMs;
    // The hold time each zone has spent on each carrier this wave (zone, carrier).
    TMap<TPair<FGuid, FGuid>, int64> UsedMs;
    // One boundary for the carrier reading at a gate (Carrier invalid: nobody reads). Claims: the zones covering that gate now.
    // True when a hold holds Carrier after this boundary; Edges gets each hold that started or ended.
    bool Step(uint64 InWave, const FGuid& Carrier, TConstArrayView<FClaim> Claims, int64 AtMs, int64 HoldMs, int64 CooldownMs,
        TArray<FEdge>& Edges);
    // The earliest instant a running hold runs out (MAX_int64 without one).
    int64 NextDueMs() const;
};

class LOCKDOWN_API FLDTurfRush
{
public:
    bool Begin(const FLDTurfRushParams& InParams, const TArray<FLDTurfGate>& InGates, FString& Error);
    void Reset() { *this = FLDTurfRush(); }
    bool IsActive() const { return bActive; }
    const FLDTurfRushParams& GetParams() const { return Params; }
    const TArray<FLDTurfGate>& GetGates() const { return Gates; }
    const TArray<FLDEmblem>& GetEmblems() const { return Emblems; }
    const TMap<FGuid, FLDTurfScore>& GetScores() const { return Scores; }
    const TMap<FGuid, FLDTurfDelivery>& GetDeliveries() const { return Deliveries; }
    const FLDEmblem* FindCarried(const FGuid& Contender) const;
    bool IsCarrying(const FGuid& Contender) const { return FindCarried(Contender) != nullptr; }
    int32 GetScore(const FGuid& Contender) const { const FLDTurfScore* Row = Scores.Find(Contender); return Row ? Row->Score : 0; }
    bool HasEmblem() const { return !Emblems.IsEmpty(); }

    // A completed spray: the sprayer carries the wave's emblem, which expires LifeMs later.
    void Mint(const FGuid& Owner, const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out);
    // Phase 2B escort: an emblem nobody carries yet, lying at FootCm from AtMs and expiring LifeMs later (a Minted event
    // without a contender).
    void Place(const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out);
    // Death or leaving the room: a carried emblem falls where the body was. Cause records why for the result's wave story
    // (P3-E): Shot for a death, Left for leaving.
    void Drop(const FGuid& Contender, const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out, ELDTurfLoss Cause = ELDTurfLoss::Shot);
    // 掏兜: a full pickpocket stack knocks a carried emblem down where the carrier stands; he cannot take it back before
    // AtMs + RegrabMs. True when he carried one.
    bool Knock(const FGuid& Contender, const FVector& FootCm, int64 AtMs, int64 RegrabMs, TArray<FLDTurfEvent>& Out);
    // Remember even a brief exit between two boundary samples. Step settles it after lifetime and ownership changes.
    void NoteFoot(const FGuid& Contender, const FVector& FootCm, uint64 PushSerial);
    // A landed, unprotected stun breaks the current read, not ownership of the emblem.
    void Interrupt(const FGuid& Contender, int64 AtMs, TArray<FLDTurfEvent>& Out);
    // TURF.DeliverKillAdvanceSec: the read of Contender at a gate (held or running, still in its gate) gains AdvanceMs at once:
    // a held read keeps that much more (at most the whole read), a running one lands that much earlier (never before AtMs).
    // The next Step delivers a whole read once no rival holds the gate. False without such a read.
    bool AdvanceDelivery(const FGuid& Contender, int64 AdvanceMs, int64 AtMs);
    // Phase 2F overheat: the carried emblem of Contender loses ExtraMs more of its life (its expiry moves earlier, never
    // before AtMs). True when he carries one. Called after the boundary's Step: a read that ran through to AtMs (a channel
    // started before AtMs that Step kept) burns nothing, its life stood still over that time.
    bool BurnLife(const FGuid& Contender, int64 ExtraMs, int64 AtMs);
    // One boundary: the lives of emblems whose carriers read through the time since the last boundary stand still (their
    // channel still runs, he never left its gate and stands in it now), then expiries, pickups (nearest, then lowest seat),
    // then delivery channels (held while another living, unprotected contender stands in the gate, or while a rival's 画地为牢
    // zone holds it: FLDTurfBodySample::bZoneHeld). The contender who reached the winning score at this instant lands in Reached.
    bool Step(int64 AtMs, const TArray<FLDTurfBodySample>& Bodies, TArray<FLDTurfEvent>& Out, TArray<FGuid>& Reached, FString& Error);
    // How long the last Step held carried emblems' lives still (0: none); their public expiry moved on by as much.
    int64 GetFrozenMs() const { return FrozenMs; }

    // Timeout: score, earlier ReachedAt, completed sprays; a tie or nobody above zero has no winner.
    static FGuid ResolveTimeout(const TArray<FLDTurfStanding>& Rows);
    // The timeout criterion that decided Winner: the latest criterion (0 score, 1 earlier ReachedAt, 2 completed sprays)
    // any other row needed before it fell behind him; 0 when he stands alone. -1 when Winner has no row.
    static int32 TimeoutDecidingCriterion(const TArray<FLDTurfStanding>& Rows, const FGuid& Winner);

    // P3-E: every emblem's story so far, oldest first (bounded by MaxRecordedWaves, the oldest dropped).
    const TArray<FLDTurfWave>& GetWaves() const { return Waves; }
    static constexpr int32 MaxRecordedWaves = 64;
    // The result's frozen copy at AtMs: the latest MaxWaves waves, an emblem still out marked with its carrier and, while he
    // reads at a gate, the read he still lacks; contenders become their seat in Roster (the locked roster order).
    void FreezeWaves(int64 AtMs, TConstArrayView<FGuid> Roster, int32 MaxWaves, TArray<FLDResultWaveSummary>& Out) const;

private:
    FLDEmblem* FindCarriedMutable(const FGuid& Contender);
    FLDTurfWave* FindWave(uint64 Serial);
    void BeginWave(uint64 Serial, const FGuid& Sprayer, int64 AtMs);
    // The read Contender still lacks at a gate at AtMs; INDEX_NONE without a channel.
    int64 ReadLeftMs(const FGuid& Contender, int64 AtMs) const;
    // Whether Contender's channel still runs at this boundary: he never left its gate and his living body stands in it.
    bool ReadsOn(const FGuid& Contender, const TArray<FLDTurfBodySample>& Bodies) const;
    FLDTurfRushParams Params;
    TArray<FLDTurfGate> Gates;
    TArray<FLDEmblem> Emblems;
    TMap<FGuid, FLDTurfScore> Scores;
    TMap<FGuid, FLDTurfDelivery> Deliveries;
    TArray<FLDTurfWave> Waves;
    uint64 NextSerial = 0;
    // The last boundary Step ran at (negative: none yet) and how long it held carried lives still.
    int64 LastStepAtMs = -1;
    int64 FrozenMs = 0;
    bool bActive = false;
};
