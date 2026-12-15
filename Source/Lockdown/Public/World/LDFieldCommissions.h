#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Templates/Function.h"
#include "World/LDFieldMarkers.h"
#include "World/LDFieldPacing.h"

struct FLDDemoContentParameters;

// D3 personal commissions (approved design, Phase 2D rework). In each timed field segment s >= COMMISSION.FirstSegment, at
// the camp marker reveal (CAMPMARK.RevealSec into it), every present contender is privately commissioned one camp standing as
// Elite there plus two camps standing as High there (all among the segment's active camps), drawn independently per
// contender (several may race for one camp) and never one of that segment's public camp markers. Only the commission's owner
// sees it. Phase 2D 先清先结: the first of them its owner clears (the clearing death's credit owner) completes the commission:
// the Elite camp pays the full reward and COMMISSION.ElitePoints, either High camp COMMISSION.MidRewardRatio of it (floored)
// and COMMISSION.MidPoints. The full reward is COMMISSION.BaseXP grown like a camp's XP reward for the segment's camp growth
// stage (LDCampGrowth::RewardXP). When anyone else (or nobody) clears an open commission camp first, that camp becomes void
// (the Elite route with it; a High camp alone, the other still counts). A commission whose camps are all void, or that is
// unfinished at its segment's end (the following rest), expires. The final field has none.
namespace LDFieldCommissions
{
    // Seats are roster positions; a serial keeps 16 per segment.
    inline constexpr int32 MaxSeats = 16;

    struct FContender
    {
        FGuid Id;
        uint8 Seat = 0;
    };

    // The growth business event of a commission reward; its serial is Segment * 16 + Seat (unique per contender and
    // segment, never 0), because a field reward pays once per (event, serial) whoever receives it.
    LOCKDOWN_API FName RewardEvent();
    LOCKDOWN_API uint64 RewardSerial(uint8 Segment, uint8 Seat);
    LOCKDOWN_API const TCHAR* RouteName(ELDCommissionRoute Route);
}

struct FLDCommissionSlot
{
    LDFieldMarkers::FCandidate Camp;
    bool bDone = false;
    // Phase 2D: this High camp alone was cleared by someone else first (the other High camp still counts).
    bool bVoid = false;
    FGuid VoidBy;
    bool IsSet() const { return !Camp.CampId.IsNone(); }
};

struct FLDCommission
{
    FGuid Contender;
    uint8 Seat = 0;
    ELDCommissionPhase Phase = ELDCommissionPhase::None;
    ELDCommissionRoute Completed = ELDCommissionRoute::None;
    FLDCommissionSlot Elite;
    FLDCommissionSlot Mid[2];
    bool bEliteVoid = false;
    bool bMidVoid = false;
    // Whose clear voided each route (invalid when none, or an ownerless clear).
    FGuid EliteVoidBy;
    FGuid MidVoidBy;
    int32 MidDone() const { return int32(Mid[0].bDone) + int32(Mid[1].bDone); }
};

enum class ELDCommissionEventKind : uint8 { Assign, Progress, Lost, Complete, Expire };

// One change for the logs (and the owner views to refresh).
struct FLDCommissionEvent
{
    ELDCommissionEventKind Kind = ELDCommissionEventKind::Assign;
    FGuid Contender;
    ELDCommissionRoute Route = ELDCommissionRoute::None;
    // Assign / Progress / Lost / Complete: the camp. Expire: the clear that voided the last route, or an unfinished camp
    // (None when none).
    FName Camp;
    // Progress / Lost / Complete / Expire "void": the clear's credit owner (invalid when nobody).
    FGuid By;
    // Lost: "stolen". Expire: "segment_end" or "void".
    const TCHAR* Reason = TEXT("");
    int32 Done = 0;
    int32 Need = 0;
    int64 RewardXP = 0;
    uint64 Serial = 0;
};

// Authority state of the current (or last) segment's commissions. Segment is 0 before the first assignment.
struct LOCKDOWN_API FLDFieldCommissionState
{
    uint8 FirstSegment = 0;
    int64 MidRewardBp = 0;
    // The full (Elite route) reward per timed segment (index Segment - 1); 0 in a segment without commissions.
    TArray<int64> FullXP;
    // Server-only, never published.
    uint64 Seed = 0;
    uint8 Segment = 0;
    int64 EndAtMs = 0;
    TArray<FLDCommission> Commissions;

    bool IsActive() const { return FirstSegment > 0 && !FullXP.IsEmpty() && Seed != 0; }
    // Whether timed segment Segment (1-based) gives commissions.
    bool Offers(uint8 InSegment) const { return InSegment >= 1 && InSegment >= FirstSegment && InSegment <= FullXP.Num() && FullXP[InSegment - 1] > 0; }
    // The reward of Route in Segment (0 outside an offering segment).
    int64 RewardXP(uint8 InSegment, ELDCommissionRoute Route) const;
    // Gives Segment's commissions (ending any still open ones first) to Contenders (each with a distinct seat below
    // LDFieldCommissions::MaxSeats). Marked: the segment's public marker camps; Availability: a camp's state now, 0 standing,
    // 1 down awaiting its respawn (drawn only when no standing camp is left), 2 empty for the rest of the segment (never
    // drawn). False (nothing changes) when Segment offers none or was already given.
    bool Assign(const FLDFieldMarkerSchedule& Schedule, uint8 InSegment, int64 InEndAtMs, TConstArrayView<FName> Marked,
        TConstArrayView<LDFieldCommissions::FContender> Contenders, TFunctionRef<uint8(FName)> Availability,
        TArray<FLDCommissionEvent>& Out);
    // A committed camp clear credited to ClearOwner (invalid when no contender) at field progress FieldMs. Completed routes
    // list a Complete event carrying the reward and serial to pay. True when anything changed.
    bool OnClear(FName CampId, const FGuid& ClearOwner, int64 FieldMs, TArray<FLDCommissionEvent>& Out);
    // Segment end (rest entry): every open commission expires. True when any did.
    bool EndSegment(TArray<FLDCommissionEvent>& Out);
    const FLDCommission* Find(const FGuid& Contender) const;
    // The owner's own commission; default (Segment 0) when it has none.
    void View(const FGuid& Contender, FLDCommissionView& Out) const;
};

namespace LDFieldCommissions
{
    // From the approved COMMISSION.* parameters, the camp growth curve and a resolved marker schedule (whose seed it derives
    // from). No fallback values.
    LOCKDOWN_API bool Resolve(const FLDDemoContentParameters& Parameters, const FLDFieldMarkerSchedule& Schedule,
        FLDFieldCommissionState& Out, FString& Error);
}
