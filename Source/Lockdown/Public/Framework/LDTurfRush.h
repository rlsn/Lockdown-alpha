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
    bool IsValid() const { return WinScore > 0 && DeliverMs > 0 && LifeMs > DeliverMs && PickupRadiusCm > 0; }
};

struct FLDTurfGate
{
    FName Id;
    FVector2D CentreCm = FVector2D::ZeroVector;
    double RadiusCm = 0;
    bool Contains(const FVector& FootCm) const { return FVector2D::DistSquared(FVector2D(FootCm), CentreCm) <= RadiusCm * RadiusCm; }
};

// A contender body as the boundary sees it. Seat is the roster position (the last pickup tiebreak).
struct FLDTurfBodySample
{
    FGuid Contender;
    uint32 Life = 0;
    FVector FootCm = FVector::ZeroVector;
    bool bAlive = false;
    bool bProtected = false;
    int32 Seat = 0;
};

// One emblem: carried (Carrier valid) or lying on the ground; it vanishes at ExpireAtMs, fixed at its mint.
struct FLDEmblem
{
    uint64 Serial = 0;
    FGuid Carrier;
    FVector PositionCm = FVector::ZeroVector;
    int64 ExpireAtMs = 0;
    // 掏兜: each former carrier whose emblem was knocked down cannot pick it up again before his instant here; another
    // contender carrying or dropping it meanwhile does not end the lock.
    TMap<FGuid, int64> NoPickupUntilMs;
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

namespace LDTurfRush
{
    // A carrier's public marker refreshes at this cadence (App Spec §2.2); it never reveals or targets the body.
    constexpr int64 MarkerRefreshMs = 500;
    // 跑没影: a carrier's feet since his pickup (instant, foot), oldest first.
    using FCarrierTrail = TArray<TPair<int64, FVector>>;
    // Adds the foot sampled at AtMs and keeps only the newest sample at least GhostMs old and everything after it.
    LOCKDOWN_API void RecordTrail(FCarrierTrail& Trail, int64 AtMs, const FVector& FootCm, int64 GhostMs);
    // The carrier's public marker: where he stood GhostMs ago (the oldest kept sample) for a holder of the agility top
    // tier (bGhost), his live foot otherwise or without a trail.
    LOCKDOWN_API FVector MarkerFoot(const FCarrierTrail* Trail, const FVector& LiveFootCm, bool bGhost);
    // Every carried emblem's trail, keyed by the emblem and restarted whenever it changes hands, so a new carry (even one
    // picked up in the step its carrier lost another) starts at its pickup; an emblem no one carries drops its trail.
    struct FEmblemTrail { FGuid Carrier; FCarrierTrail Feet; };
    using FEmblemTrails = TMap<uint64, FEmblemTrail>;
    LOCKDOWN_API void RecordTrails(FEmblemTrails& Trails, TConstArrayView<FLDEmblem> Emblems, TFunctionRef<FVector(const FGuid&)> FootOf,
        int64 AtMs, int64 GhostMs);
}

// How the public reads a carrier's place, shared by the final's emblem and the F3 escort's black box so the rule changes in
// one place. LiveMarker is the current final rule: the marker refreshes every LDTurfRush::MarkerRefreshMs (or whenever the
// carry changes) at his live foot, or where he stood GhostDelayMs ago for a holder of the agility top tier (跑没影).
// Phase 2F replaces it with the sonar pulse here.
enum class ELDCarrierLocate : uint8 { LiveMarker = 0 };

struct LOCKDOWN_API FLDCarrierLocator
{
    ELDCarrierLocate Rule = ELDCarrierLocate::LiveMarker;
    // Whether the public marker refreshes at AtMs (LastAtMs: its last refresh; bChanged: the carry changed hands).
    bool Due(int64 LastAtMs, int64 AtMs, bool bChanged) const;
    // The public marker of a carrier whose trail since pickup is Trail and whose live foot is LiveFootCm.
    FVector Marker(const LDTurfRush::FCarrierTrail* Trail, const FVector& LiveFootCm, bool bGhost) const;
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
    // Death or leaving the room: a carried emblem falls where the body was.
    void Drop(const FGuid& Contender, const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out);
    // 掏兜: a full pickpocket stack knocks a carried emblem down where the carrier stands; he cannot take it back before
    // AtMs + RegrabMs. True when he carried one.
    bool Knock(const FGuid& Contender, const FVector& FootCm, int64 AtMs, int64 RegrabMs, TArray<FLDTurfEvent>& Out);
    // Remember even a brief exit between two boundary samples. Step settles it after lifetime and ownership changes.
    void NoteFoot(const FGuid& Contender, const FVector& FootCm);
    // A landed, unprotected stun breaks the current read, not ownership of the emblem.
    void Interrupt(const FGuid& Contender, int64 AtMs, TArray<FLDTurfEvent>& Out);
    // One boundary: expiries, pickups (nearest, then lowest seat), then delivery channels (held while another living,
    // unprotected contender stands in the gate). The contender who reached the winning score at this instant lands in Reached.
    bool Step(int64 AtMs, const TArray<FLDTurfBodySample>& Bodies, TArray<FLDTurfEvent>& Out, TArray<FGuid>& Reached, FString& Error);

    // Timeout: score, earlier ReachedAt, completed sprays; a tie or nobody above zero has no winner.
    static FGuid ResolveTimeout(const TArray<FLDTurfStanding>& Rows);
    // The timeout criterion that decided Winner: the latest criterion (0 score, 1 earlier ReachedAt, 2 completed sprays)
    // any other row needed before it fell behind him; 0 when he stands alone. -1 when Winner has no row.
    static int32 TimeoutDecidingCriterion(const TArray<FLDTurfStanding>& Rows, const FGuid& Winner);

private:
    FLDEmblem* FindCarriedMutable(const FGuid& Contender);
    FLDTurfRushParams Params;
    TArray<FLDTurfGate> Gates;
    TArray<FLDEmblem> Emblems;
    TMap<FGuid, FLDTurfScore> Scores;
    TMap<FGuid, FLDTurfDelivery> Deliveries;
    uint64 NextSerial = 0;
    bool bActive = false;
};
