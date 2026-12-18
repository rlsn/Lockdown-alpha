#include "World/LDFieldCommissions.h"
#include "Framework/LDFieldRewardEvents.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Framework/LDMatchTimeline.h"
#include "World/LDAirdrop.h"

namespace
{
    // A camp's assignment order for one seat, drawn independently of the other seats (several may race for one camp):
    // standing camps first, then a server-only draw.
    struct FPickKey
    {
        int32 Cleared = 0;
        uint64 Tie = 0;
        bool operator<(const FPickKey& Other) const { return Cleared != Other.Cleared ? Cleared < Other.Cleared : Tie < Other.Tie; }
    };

    uint64 TieRoll(uint64 Seed, uint8 Segment, uint8 Seat, bool bElite, int32 Index)
    {
        return LDAirdrop::Mix(Seed ^ LDAirdrop::Mix(uint64(Segment) << 40 | uint64(Seat) << 32 | uint64(bElite ? 1 : 0) << 31
            | uint64(uint32(Index))));
    }

    int32 PickCamp(TConstArrayView<LDFieldMarkers::FCandidate> Pool, TConstArrayView<FName> Excluded,
        TFunctionRef<uint8(FName)> Availability, uint64 Seed, uint8 Segment, uint8 Seat, bool bElite)
    {
        int32 Best = INDEX_NONE;
        FPickKey BestKey;
        for (int32 Index = 0; Index < Pool.Num(); ++Index)
        {
            const FName CampId = Pool[Index].CampId;
            const uint8 State = Excluded.Contains(CampId) ? 2 : Availability(CampId);
            if (State >= 2) { continue; }
            const FPickKey Key{State, TieRoll(Seed, Segment, Seat, bElite, Index)};
            if (Best == INDEX_NONE || Key < BestKey) { Best = Index; BestKey = Key; }
        }
        return Best;
    }

    FName FirstOpenCamp(const FLDCommission& C)
    {
        if (!C.bEliteVoid && C.Elite.IsSet() && !C.Elite.bDone) { return C.Elite.Camp.CampId; }
        for (const FLDCommissionSlot& Slot : C.Mid)
        {
            if (!C.bMidVoid && Slot.IsSet() && !Slot.bDone && !Slot.bVoid) { return Slot.Camp.CampId; }
        }
        return NAME_None;
    }
}

FName LDFieldCommissions::RewardEvent()
{
    return FName(LDFieldRewardEvent::CampCommission);
}

uint64 LDFieldCommissions::RewardSerial(uint8 Segment, uint8 Seat)
{
    return uint64(Segment) * uint64(MaxSeats) + uint64(Seat);
}

const TCHAR* LDFieldCommissions::RouteName(ELDCommissionRoute Route)
{
    switch (Route)
    {
    case ELDCommissionRoute::Elite: return TEXT("elite");
    case ELDCommissionRoute::Mid: return TEXT("mid");
    default: return TEXT("none");
    }
}

int64 FLDFieldCommissionState::RewardXP(uint8 InSegment, ELDCommissionRoute Route) const
{
    if (!Offers(InSegment)) { return 0; }
    const int64 Full = FullXP[InSegment - 1];
    if (Route == ELDCommissionRoute::Elite) { return Full; }
    // MidRewardBp <= 10000 and Full fits the approved growth curve, so the product never overflows.
    return Route == ELDCommissionRoute::Mid ? Full / 10000 * MidRewardBp + Full % 10000 * MidRewardBp / 10000 : 0;
}

bool FLDFieldCommissionState::Assign(const FLDFieldMarkerSchedule& Schedule, uint8 InSegment, int64 InEndAtMs,
    TConstArrayView<FName> Marked, TConstArrayView<LDFieldCommissions::FContender> Contenders, TFunctionRef<uint8(FName)> Availability,
    TArray<FLDCommissionEvent>& Out)
{
    if (!IsActive() || !Offers(InSegment) || InSegment <= Segment) { return false; }
    EndSegment(Out);
    Segment = InSegment;
    EndAtMs = InEndAtMs;
    Commissions.Reset();
    const TConstArrayView<LDFieldMarkers::FCandidate> ElitePool = Schedule.Candidates(ELDFieldMarkerKind::Elite, Segment);
    const TConstArrayView<LDFieldMarkers::FCandidate> HighPool = Schedule.Candidates(ELDFieldMarkerKind::High, Segment);
    TArray<LDFieldCommissions::FContender> Order;
    for (const LDFieldCommissions::FContender& Contender : Contenders)
    {
        if (Contender.Id.IsValid() && Contender.Seat < LDFieldCommissions::MaxSeats
            && !Order.ContainsByPredicate([&Contender](const LDFieldCommissions::FContender& Known)
                { return Known.Id == Contender.Id || Known.Seat == Contender.Seat; }))
        {
            Order.Add(Contender);
        }
    }
    // Seat order rotated by a per-segment draw, so no seat always picks first.
    Order.Sort([](const LDFieldCommissions::FContender& A, const LDFieldCommissions::FContender& B) { return A.Seat < B.Seat; });
    const int32 Start = Order.IsEmpty() ? 0 : int32(LDAirdrop::Mix(Seed ^ LDAirdrop::Mix(uint64(Segment))) % uint64(Order.Num()));
    for (int32 Step = 0; Step < Order.Num(); ++Step)
    {
        const LDFieldCommissions::FContender& Who = Order[(Start + Step) % Order.Num()];
        FLDCommission& C = Commissions.AddDefaulted_GetRef();
        C.Contender = Who.Id;
        C.Seat = Who.Seat;
        C.Phase = ELDCommissionPhase::Open;
        const int32 Elite = PickCamp(ElitePool, Marked, Availability, Seed, Segment, Who.Seat, true);
        if (Elite != INDEX_NONE) { C.Elite.Camp = ElitePool[Elite]; }
        else { C.bEliteVoid = true; }
        TArray<FName> Excluded(Marked.GetData(), Marked.Num());
        for (FLDCommissionSlot& Slot : C.Mid)
        {
            const int32 High = PickCamp(HighPool, Excluded, Availability, Seed, Segment, Who.Seat, false);
            if (High == INDEX_NONE) { break; }
            Slot.Camp = HighPool[High];
            Excluded.Add(Slot.Camp.CampId);
        }
        // Phase 2D: one assigned High camp is already a route (either completes it).
        if (!C.Mid[0].IsSet()) { C.bMidVoid = true; C.Mid[0] = C.Mid[1] = {}; }
        if (C.Elite.IsSet())
        {
            Out.Add({ELDCommissionEventKind::Assign, C.Contender, ELDCommissionRoute::Elite, C.Elite.Camp.CampId, FGuid(), TEXT(""),
                0, 1, RewardXP(Segment, ELDCommissionRoute::Elite)});
        }
        for (const FLDCommissionSlot& Slot : C.Mid)
        {
            if (Slot.IsSet())
            {
                Out.Add({ELDCommissionEventKind::Assign, C.Contender, ELDCommissionRoute::Mid, Slot.Camp.CampId, FGuid(), TEXT(""),
                    0, 1, RewardXP(Segment, ELDCommissionRoute::Mid)});
            }
        }
        if (C.bEliteVoid && C.bMidVoid)
        {
            C.Phase = ELDCommissionPhase::Expired;
            Out.Add({ELDCommissionEventKind::Expire, C.Contender, ELDCommissionRoute::None, NAME_None, FGuid(), TEXT("void")});
        }
    }
    // The view reads commissions in seat order.
    Commissions.Sort([](const FLDCommission& A, const FLDCommission& B) { return A.Seat < B.Seat; });
    return true;
}

bool FLDFieldCommissionState::OnClear(FName CampId, const FGuid& ClearOwner, int64 FieldMs, TArray<FLDCommissionEvent>& Out)
{
    if (!IsActive() || Segment == 0 || CampId.IsNone() || FieldMs >= EndAtMs) { return false; }
    bool bChanged = false;
    // A commission camp counts only for its owner's own clear; anyone else's (or an ownerless) clear of it voids that route.
    for (FLDCommission& C : Commissions)
    {
        if (C.Phase != ELDCommissionPhase::Open) { continue; }
        const bool bOwner = ClearOwner.IsValid() && C.Contender == ClearOwner;
        ELDCommissionRoute Done = ELDCommissionRoute::None;
        if (!C.bEliteVoid && C.Elite.IsSet() && !C.Elite.bDone && C.Elite.Camp.CampId == CampId)
        {
            bChanged = true;
            if (bOwner)
            {
                C.Elite.bDone = true;
                Done = ELDCommissionRoute::Elite;
                Out.Add({ELDCommissionEventKind::Progress, C.Contender, ELDCommissionRoute::Elite, CampId, ClearOwner, TEXT(""), 1, 1});
            }
            else
            {
                C.bEliteVoid = true;
                C.EliteVoidBy = ClearOwner;
                Out.Add({ELDCommissionEventKind::Lost, C.Contender, ELDCommissionRoute::Elite, CampId, ClearOwner, TEXT("stolen"), 0, 1});
            }
        }
        else if (!C.bMidVoid)
        {
            for (FLDCommissionSlot& Slot : C.Mid)
            {
                if (!Slot.IsSet() || Slot.bDone || Slot.bVoid || Slot.Camp.CampId != CampId) { continue; }
                bChanged = true;
                if (bOwner)
                {
                    // Phase 2D 先清先结: either High camp completes the commission.
                    Slot.bDone = true;
                    Out.Add({ELDCommissionEventKind::Progress, C.Contender, ELDCommissionRoute::Mid, CampId, ClearOwner, TEXT(""), 1, 1});
                    Done = ELDCommissionRoute::Mid;
                }
                else
                {
                    Slot.bVoid = true;
                    Slot.VoidBy = ClearOwner;
                    Out.Add({ELDCommissionEventKind::Lost, C.Contender, ELDCommissionRoute::Mid, CampId, ClearOwner, TEXT("stolen"), 0, 1});
                    // The High route ends only when no High camp of it still counts.
                    if (!C.Mid[0].IsSet() || C.Mid[0].bVoid) { if (!C.Mid[1].IsSet() || C.Mid[1].bVoid) { C.bMidVoid = true; C.MidVoidBy = ClearOwner; } }
                }
                break;
            }
        }
        if (Done != ELDCommissionRoute::None)
        {
            C.Phase = ELDCommissionPhase::Completed;
            C.Completed = Done;
            Out.Add({ELDCommissionEventKind::Complete, C.Contender, Done, CampId, ClearOwner, TEXT(""), 1, 1, RewardXP(Segment, Done),
                LDFieldCommissions::RewardSerial(Segment, C.Seat)});
        }
        else if (C.bEliteVoid && C.bMidVoid)
        {
            C.Phase = ELDCommissionPhase::Expired;
            Out.Add({ELDCommissionEventKind::Expire, C.Contender, ELDCommissionRoute::None, CampId, ClearOwner, TEXT("void")});
        }
    }
    return bChanged;
}

bool FLDFieldCommissionState::EndSegment(TArray<FLDCommissionEvent>& Out)
{
    bool bAny = false;
    for (FLDCommission& C : Commissions)
    {
        if (C.Phase != ELDCommissionPhase::Open) { continue; }
        C.Phase = ELDCommissionPhase::Expired;
        Out.Add({ELDCommissionEventKind::Expire, C.Contender, ELDCommissionRoute::None, FirstOpenCamp(C), FGuid(), TEXT("segment_end"),
            C.MidDone(), 1});
        bAny = true;
    }
    return bAny;
}

const FLDCommission* FLDFieldCommissionState::Find(const FGuid& Contender) const
{
    return Contender.IsValid() ? Commissions.FindByPredicate([&Contender](const FLDCommission& C) { return C.Contender == Contender; })
        : nullptr;
}

void FLDFieldCommissionState::View(const FGuid& Contender, FLDCommissionView& Out) const
{
    Out = FLDCommissionView();
    const FLDCommission* C = Find(Contender);
    if (!C) { return; }
    Out.Segment = Segment;
    Out.Phase = C->Phase;
    Out.Completed = C->Completed;
    Out.EliteRewardXP = RewardXP(Segment, ELDCommissionRoute::Elite);
    Out.MidRewardXP = RewardXP(Segment, ELDCommissionRoute::Mid);
    Out.EndsAtT = EndAtMs;
    const auto Add = [&Out](const FLDCommissionSlot& Slot, bool bElite, bool bVoid, const FGuid& VoidBy)
    {
        FLDCommissionCampView& Camp = Out.Camps.AddDefaulted_GetRef();
        Camp.CampId = Slot.Camp.CampId;
        Camp.PositionCm = Slot.Camp.PositionCm;
        Camp.bElite = bElite;
        Camp.bDone = Slot.bDone;
        Camp.bVoid = bVoid;
        Camp.VoidedBy = bVoid ? VoidBy : FGuid();
    };
    if (C->Elite.IsSet()) { Add(C->Elite, true, C->bEliteVoid, C->EliteVoidBy); }
    for (const FLDCommissionSlot& Slot : C->Mid)
    {
        if (Slot.IsSet()) { Add(Slot, false, C->bMidVoid || Slot.bVoid, Slot.bVoid ? Slot.VoidBy : C->MidVoidBy); }
    }
}

bool LDFieldCommissions::Resolve(const FLDDemoContentParameters& Parameters, const FLDFieldMarkerSchedule& Schedule,
    FLDFieldCommissionState& Out, FString& Error)
{
    Out = {};
    if (!Schedule.IsValid() || Parameters.CommissionFirstSegment < 1 || Parameters.CommissionFirstSegment > Schedule.Segments()
        || Parameters.CommissionBaseXP <= 0 || Parameters.CommissionMidRewardBp <= 0 || Parameters.CommissionMidRewardBp > 10000)
    {
        Error = TEXT("The approved commission parameters or the camp marker schedule are invalid.");
        return false;
    }
    FLDFieldCommissionState Candidate;
    Candidate.FirstSegment = uint8(Parameters.CommissionFirstSegment);
    Candidate.MidRewardBp = Parameters.CommissionMidRewardBp;
    FLDDemoMonsterDefinition Base;
    Base.RewardXP = Parameters.CommissionBaseXP;
    for (uint8 Segment = 1; Segment <= Schedule.Segments(); ++Segment)
    {
        int64 RevealMs = 0, XP = 0;
        if (Segment >= Candidate.FirstSegment)
        {
            // The segment's camp growth stage: the stage of a camp spawned at its reveal.
            if (!Schedule.RevealAtMs(Segment, RevealMs)
                || !LDCampGrowth::RewardXP(Parameters, Base, LDCampGrowth::Stage(Parameters, RevealMs), XP) || XP <= 0)
            {
                Error = FString::Printf(TEXT("The commission reward of timed field segment %u is outside the approved camp growth curve."),
                    uint32(Segment));
                return false;
            }
            if (XP / 10000 * Candidate.MidRewardBp + XP % 10000 * Candidate.MidRewardBp / 10000 <= 0)
            {
                Error = FString::Printf(TEXT("The two-camp commission reward of timed field segment %u rounds down to zero XP."),
                    uint32(Segment));
                return false;
            }
        }
        Candidate.FullXP.Add(XP);
    }
    Candidate.Seed = LDAirdrop::Mix(Schedule.Seed ^ 0x434F4D4D'49535349ull);
    Candidate.Seed = Candidate.Seed ? Candidate.Seed : 1;
    Out = MoveTemp(Candidate);
    Error.Reset();
    return true;
}
