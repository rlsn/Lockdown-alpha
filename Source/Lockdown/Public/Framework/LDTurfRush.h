#pragma once

#include "CoreMinimal.h"

// Turf Rush (App Spec §2.2): emblems minted by the turfs, carried to a delivery gate and delivered for one point each.
// Pure rules sampled at authority boundaries; the turfs themselves are FLDCaptureReducer instances.

// The match result a Capture phase decided at DueAtMs (a winning delivered score); Close locks it. An invalid Winner
// is a same-instant tie that nobody wins.
struct FLDTurfWin
{
    FGuid Winner;
    int64 DueAtMs = 0;
};

struct FLDTurfRushParams
{
    int32 WinScore = 0;
    int64 DeliverMs = 0;
    int64 DropKeepMs = 0;
    double PickupRadiusCm = 0;
    // -LDProtoDeliveryContest: another eligible contender inside the same gate pauses a delivery channel.
    bool bContestPauses = false;
    bool IsValid() const { return WinScore > 0 && DeliverMs > 0 && DropKeepMs > 0 && PickupRadiusCm > 0; }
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

// One emblem: carried (Carrier valid) or lying on the ground until ExpireAtMs.
struct FLDEmblem
{
    uint64 Serial = 0;
    uint8 SourceTurf = 0;
    FGuid Carrier;
    FVector PositionCm = FVector::ZeroVector;
    int64 ExpireAtMs = 0;
    // 掏兜: each former carrier whose emblem was knocked down cannot pick it up again before his instant here; another
    // contender carrying or dropping it meanwhile does not end the lock.
    TMap<FGuid, int64> NoPickupUntilMs;
    bool IsCarried() const { return Carrier.IsValid(); }
};

// A carrier standing in a gate: the delivery lands at DueAtMs unless he leaves, dies or is hard-controlled first.
struct FLDTurfDelivery
{
    FName Gate;
    int64 StartedAtMs = 0;
    int64 DueAtMs = 0;
};

struct FLDTurfScore
{
    int32 Score = 0;
    // The instant the current score was reached (the timeout tiebreak); 0 at zero points.
    int64 ReachedAtMs = 0;
};

enum class ELDTurfEventKind : uint8 { Minted, Dropped, PickedUp, Expired, DeliveryStarted, DeliveryBroken, Delivered };

struct FLDTurfEvent
{
    ELDTurfEventKind Kind = ELDTurfEventKind::Minted;
    FGuid Contender;
    uint64 Emblem = 0;
    uint8 Turf = 0;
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
    int32 TurfsOwned = 0;
    int64 GuardMs = 0;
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

    // A turf's full guard: the owner carries it, or, when he already carries one, it falls at his feet.
    void Mint(const FGuid& Owner, uint8 Turf, const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out);
    // Death or leaving the room: a carried emblem falls where the body was.
    void Drop(const FGuid& Contender, const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out);
    // 掏兜: a full pickpocket stack knocks a carried emblem down where the carrier stands; he cannot take it back before
    // AtMs + RegrabMs. True when he carried one.
    bool Knock(const FGuid& Contender, const FVector& FootCm, int64 AtMs, int64 RegrabMs, TArray<FLDTurfEvent>& Out);
    // A hard control on a carrier breaks his delivery channel.
    void Interrupt(const FGuid& Contender, int64 AtMs, TArray<FLDTurfEvent>& Out);
    // One boundary: expiries, pickups (nearest, then lowest seat), then delivery channels. Contenders who reached the
    // winning score at this instant land in Reached.
    bool Step(int64 AtMs, const TArray<FLDTurfBodySample>& Bodies, TArray<FLDTurfEvent>& Out, TArray<FGuid>& Reached, FString& Error);

    // Same instant: turfs owned, then banked guard; a tie has no winner.
    static FGuid ResolveSameInstant(const TArray<FLDTurfStanding>& Rows);
    // Timeout: score, earlier ReachedAt, turfs owned, banked guard; a tie or nobody above zero has no winner.
    static FGuid ResolveTimeout(const TArray<FLDTurfStanding>& Rows);
    // The timeout criterion that decided Winner: the latest criterion (0 score, 1 earlier ReachedAt, 2 turfs owned,
    // 3 banked guard) any other row needed before it fell behind him; 0 when he stands alone. -1 when Winner has no row.
    static int32 TimeoutDecidingCriterion(const TArray<FLDTurfStanding>& Rows, const FGuid& Winner);

private:
    FLDEmblem* FindCarriedMutable(const FGuid& Contender);
    FLDTurfRushParams Params;
    TArray<FLDTurfGate> Gates;
    TArray<FLDEmblem> Emblems;
    TMap<FGuid, FLDTurfScore> Scores;
    TMap<FGuid, FLDTurfDelivery> Deliveries;
    uint64 NextSerial = 0;
    int64 LastStepAtMs = -1;
    bool bActive = false;
};
