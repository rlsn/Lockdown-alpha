#include "World/LDFieldCommissions.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDMatchTimeline.h"
#include "Framework/LDPacingTypes.h"
#include "Framework/LDFieldRewardEvents.h"
#include "Misc/AutomationTest.h"
#include "LDTestApprovedFixture.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace LDFieldCommissionsTests
{
// Test-only camps along the X axis (positions are not the approved world's): eight High and five Elite camps in every
// segment.
FLDFieldMarkerSchedule MakeSchedule(const FLDDemoContentParameters& P)
{
    FLDFieldMarkerSchedule S;
    for (int32 Segment = 0; Segment < FLDTimelineParameters::TimedSegments; ++Segment)
    {
        S.SegmentEndsMs.Add(LDPacing::FieldSegmentEndMs(P, Segment));
    }
    S.RevealOffsetMs = P.CampMarkRevealMs;
    S.Seed = 0xC0FFEEull;
    TArray<LDFieldMarkers::FCandidate> High, Elite;
    for (int32 Index = 0; Index < 8; ++Index)
    {
        High.Add({FName(*FString::Printf(TEXT("h%d"), Index)), FVector(1000. * Index, 0, 0)});
    }
    for (int32 Index = 0; Index < 5; ++Index)
    {
        Elite.Add({FName(*FString::Printf(TEXT("e%d"), Index)), FVector(1000. * Index, 5000, 0)});
    }
    S.High.Init(High, FLDTimelineParameters::TimedSegments);
    S.Elite.Init(Elite, FLDTimelineParameters::TimedSegments);
    return S;
}

TArray<LDFieldCommissions::FContender> Contenders(int32 Count)
{
    TArray<LDFieldCommissions::FContender> Out;
    for (int32 Seat = 0; Seat < Count; ++Seat) { Out.Add({FGuid(1, 2, 3, uint32(Seat + 1)), uint8(Seat)}); }
    return Out;
}

int32 Count(const TArray<FLDCommissionEvent>& Events, ELDCommissionEventKind Kind)
{
    return Events.FilterByPredicate([Kind](const FLDCommissionEvent& E) { return E.Kind == Kind; }).Num();
}

const FLDCommissionEvent* Last(const TArray<FLDCommissionEvent>& Events, ELDCommissionEventKind Kind)
{
    for (int32 Index = Events.Num() - 1; Index >= 0; --Index)
    {
        if (Events[Index].Kind == Kind) { return &Events[Index]; }
    }
    return nullptr;
}
}

// D3 personal commissions (approved): one Elite plus two High camps per present contender at the F2/F3 marker reveal,
// drawn independently per contender (shared camps race) and clear of the public markers; only the owner's own clear
// counts and anyone else's first clear voids that camp; Phase 2D 先清先结: the owner's first clear of the Elite camp or of
// either High camp ends it; expiry at the segment end or when every camp is void; the reward is the segment's grown
// Elite monster XP (60% for a High camp) paid once per (event, serial).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDFieldCommissionsTest, "Lockdown.Rules.DemoFieldCommissions",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDFieldCommissionsTest::RunTest(const FString& Parameters)
{
    using namespace LDFieldCommissionsTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const FLDDemoContentParameters& P = Catalog->Get().Parameters;
    bool bGood = TestTrue(TEXT("Approved COMMISSION.*: first segment 2, base 225 XP, Mid 60%"),
        P.CommissionFirstSegment == 2 && P.CommissionBaseXP == 225 && P.CommissionMidRewardBp == 6000);
    const FLDFieldMarkerSchedule Schedule = MakeSchedule(P);
    FLDFieldCommissionState State;
    FString Error;
    if (!TestTrue(TEXT("Resolves"), LDFieldCommissions::Resolve(P, Schedule, State, Error) && State.IsActive())) { return false; }

    // Rewards: 225 grown like a camp spawned at the F2 / F3 reveal (stages 3 and 6 at the Review1-C 12% per stage).
    bGood &= TestTrue(TEXT("No commission in F1 or the final field"), !State.Offers(1) && State.Offers(2) && State.Offers(3)
        && !State.Offers(4) && State.RewardXP(1, ELDCommissionRoute::Elite) == 0);
    bGood &= TestEqual(TEXT("F2 Elite reward"), State.RewardXP(2, ELDCommissionRoute::Elite), int64(306));
    bGood &= TestEqual(TEXT("F3 Elite reward"), State.RewardXP(3, ELDCommissionRoute::Elite), int64(387));
    bGood &= TestEqual(TEXT("F2 Mid reward (60%, floored)"), State.RewardXP(2, ELDCommissionRoute::Mid), int64(183));
    bGood &= TestEqual(TEXT("F3 Mid reward (60%, floored)"), State.RewardXP(3, ELDCommissionRoute::Mid), int64(232));
    TSet<uint64> Serials;
    for (uint8 Segment = 2; Segment <= 3; ++Segment)
    {
        for (int32 Seat = 0; Seat < LDFieldCommissions::MaxSeats; ++Seat)
        {
            Serials.Add(LDFieldCommissions::RewardSerial(Segment, uint8(Seat)));
        }
    }
    bGood &= TestTrue(TEXT("Serials are unique per (segment, seat) and never 0"), Serials.Num() == 2 * LDFieldCommissions::MaxSeats
        && !Serials.Contains(0));
    bGood &= TestEqual(TEXT("Reward event"), FName(LDFieldRewardEvent::CampCommission), FName(TEXT("camp_commission")));

    TSet<FName> Cleared;
    const auto IsCleared = [&Cleared](FName Camp) { return Cleared.Contains(Camp); };
    const TArray<FName> Marked = {TEXT("h0"), TEXT("e0")};
    TArray<FLDCommissionEvent> Events;
    int64 EndAt = 0, RevealAt = 0;
    Schedule.EndAtMs(2, EndAt);
    Schedule.RevealAtMs(2, RevealAt);
    bGood &= TestFalse(TEXT("F1 assigns nothing"), State.Assign(Schedule, 1, EndAt, Marked, Contenders(3), IsCleared, Events));
    if (!TestTrue(TEXT("F2 assigns"), State.Assign(Schedule, 2, EndAt, Marked, Contenders(3), IsCleared, Events))) { return false; }
    bGood &= TestEqual(TEXT("Three slots per contender"), Count(Events, ELDCommissionEventKind::Assign), 9);
    bGood &= TestFalse(TEXT("A segment is assigned once"), State.Assign(Schedule, 2, EndAt, Marked, Contenders(3), IsCleared, Events));
    TSet<FName> Used;
    bool bDistinctMid = true;
    for (const FLDCommission& C : State.Commissions)
    {
        for (const FLDCommissionSlot* Slot : {&C.Elite, &C.Mid[0], &C.Mid[1]}) { Used.Add(Slot->Camp.CampId); }
        bDistinctMid &= C.Mid[0].Camp.CampId != C.Mid[1].Camp.CampId && C.Phase == ELDCommissionPhase::Open;
    }
    bGood &= TestTrue(TEXT("Each commission has two different High camps"), bDistinctMid && State.Commissions.Num() == 3);
    bGood &= TestTrue(TEXT("No public marker camp is commissioned"), !Used.Contains(TEXT("h0")) && !Used.Contains(TEXT("e0")));
    // Independent draws: with eight contenders on four free Elite camps some camp is shared, and a seat's draw does not
    // depend on who else is commissioned.
    {
        FLDFieldCommissionState Crowded = State;
        Crowded.Segment = 0;
        TArray<FLDCommissionEvent> Ignored;
        Crowded.Assign(Schedule, 2, EndAt, Marked, Contenders(8), IsCleared, Ignored);
        TMap<FName, int32> EliteUses;
        for (const FLDCommission& C : Crowded.Commissions) { ++EliteUses.FindOrAdd(C.Elite.Camp.CampId); }
        int32 Most = 0;
        for (const TPair<FName, int32>& Use : EliteUses) { Most = FMath::Max(Most, Use.Value); }
        bGood &= TestTrue(TEXT("Eight contenders share Elite camps"), Crowded.Commissions.Num() == 8 && Most >= 2);
        FLDFieldCommissionState Empty = State;
        Empty.Segment = 0;
        Empty.Assign(Schedule, 2, EndAt, Marked, Contenders(1), [](FName) { return uint8(2); }, Ignored);
        bGood &= TestTrue(TEXT("Camps empty for the segment are never drawn"), Empty.Commissions.Num() == 1
            && Empty.Commissions[0].bEliteVoid && Empty.Commissions[0].bMidVoid
            && Empty.Commissions[0].Phase == ELDCommissionPhase::Expired);
        bool bSameDraw = true;
        for (const FLDCommission& C : State.Commissions)
        {
            const FLDCommission* Wide = Crowded.Find(C.Contender);
            bSameDraw &= Wide && Wide->Elite.Camp.CampId == C.Elite.Camp.CampId && Wide->Mid[0].Camp.CampId == C.Mid[0].Camp.CampId
                && Wide->Mid[1].Camp.CampId == C.Mid[1].Camp.CampId;
        }
        bGood &= TestTrue(TEXT("A seat's camps do not depend on the other contenders"), bSameDraw);
    }
    FLDCommissionView View;
    State.View(FGuid(1, 2, 3, 1), View);
    bGood &= TestTrue(TEXT("The owner's view lists its three camps"), View.IsOpen() && View.Camps.Num() == 3 && View.Segment == 2
        && View.EliteRewardXP == 306 && View.MidRewardXP == 183 && View.EndsAtT == EndAt);
    State.View(FGuid(9, 9, 9, 9), View);
    bGood &= TestTrue(TEXT("Nobody else's commission is visible"), View.Segment == 0 && View.Camps.IsEmpty());

    const FLDCommission A0 = *State.Find(FGuid(1, 2, 3, 1));
    const FGuid A = A0.Contender, B = FGuid(1, 2, 3, 2), C = FGuid(1, 2, 3, 3);
    const FName AMid0 = A0.Mid[0].Camp.CampId, AMid1 = A0.Mid[1].Camp.CampId, AElite = A0.Elite.Camp.CampId;

    // The owner's own Elite clear completes the Elite route with the full reward and its serial.
    {
        FLDFieldCommissionState E = State;
        TArray<FLDCommissionEvent> Out;
        E.OnClear(AElite, A, RevealAt + 1000, Out);
        const FLDCommissionEvent* Done = Last(Out, ELDCommissionEventKind::Complete);
        bGood &= TestTrue(TEXT("A clearing its Elite camp completes the Elite route with the full reward and its serial"),
            Done && Done->Contender == A && Done->Route == ELDCommissionRoute::Elite && Done->RewardXP == 306 && Done->By == A
            && Done->Serial == LDFieldCommissions::RewardSerial(2, A0.Seat) && E.Find(A)->Phase == ELDCommissionPhase::Completed);
        Out.Reset();
        E.OnClear(AMid0, A, RevealAt + 2000, Out);
        E.OnClear(AMid1, A, RevealAt + 3000, Out);
        bGood &= TestEqual(TEXT("Routes are exclusive"), Count(Out, ELDCommissionEventKind::Complete), 0);
    }

    // Someone else clearing A's Elite camp first voids that route (no transfer); the Mid route stays open and A's first own
    // High clear completes it.
    {
        FLDFieldCommissionState S = State;
        TArray<FLDCommissionEvent> Out;
        S.OnClear(AElite, B, RevealAt + 1000, Out);
        const FLDCommissionEvent* Lost = Last(Out, ELDCommissionEventKind::Lost);
        bGood &= TestTrue(TEXT("B clearing A's Elite camp voids A's Elite route and pays nobody"),
            Count(Out, ELDCommissionEventKind::Complete) == 0 && Lost && Lost->Contender == A && Lost->Route == ELDCommissionRoute::Elite
            && Lost->Camp == AElite && Lost->By == B && FCString::Strcmp(Lost->Reason, TEXT("stolen")) == 0
            && S.Find(A)->bEliteVoid && !S.Find(A)->bMidVoid && S.Find(A)->Phase == ELDCommissionPhase::Open);
        Out.Reset();
        S.OnClear(AMid1, A, RevealAt + 2000, Out);
        const FLDCommissionEvent* MidDone = Last(Out, ELDCommissionEventKind::Complete);
        bGood &= TestTrue(TEXT("A's first own High clear (either camp) completes the Mid route at 183 XP"), MidDone
            && MidDone->Contender == A && MidDone->Route == ELDCommissionRoute::Mid && MidDone->RewardXP == 183
            && MidDone->Serial == LDFieldCommissions::RewardSerial(2, A0.Seat) && S.Find(A)->Phase == ELDCommissionPhase::Completed);
        Out.Reset();
        S.OnClear(AMid0, A, RevealAt + 3000, Out);
        bGood &= TestEqual(TEXT("The other High camp pays nothing more"), Count(Out, ELDCommissionEventKind::Complete), 0);
    }

    // Someone else's clear of a commissioned High camp voids only that camp; once both are gone the Mid route is void, and
    // an ownerless Elite clear then voids the other route and the commission expires.
    {
        FLDFieldCommissionState S = State;
        TArray<FLDCommissionEvent> Out;
        S.OnClear(AMid0, C, RevealAt + 1000, Out);
        bGood &= TestTrue(TEXT("C clearing one of A's High camps leaves the other one live"), Out.ContainsByPredicate([&A](const FLDCommissionEvent& E)
            { return E.Kind == ELDCommissionEventKind::Lost && E.Contender == A && E.Route == ELDCommissionRoute::Mid; })
            && !S.Find(A)->bMidVoid && S.Find(A)->Phase == ELDCommissionPhase::Open);
        Out.Reset();
        S.OnClear(AMid1, C, RevealAt + 2000, Out);
        const FLDCommissionEvent* Lost = Out.FindByPredicate([&A](const FLDCommissionEvent& E)
            { return E.Kind == ELDCommissionEventKind::Lost && E.Contender == A; });
        bGood &= TestTrue(TEXT("C clearing A's second High camp voids A's Mid route without paying"), Lost
            && Lost->Route == ELDCommissionRoute::Mid && Lost->By == C
            && !Out.ContainsByPredicate([&A](const FLDCommissionEvent& E) { return E.Kind == ELDCommissionEventKind::Complete && E.Contender == A; })
            && S.Find(A)->bMidVoid && S.Find(A)->Phase == ELDCommissionPhase::Open);
        Out.Reset();
        S.OnClear(AElite, FGuid(), RevealAt + 3000, Out);
        const FLDCommissionEvent* Void = Last(Out, ELDCommissionEventKind::Expire);
        bGood &= TestTrue(TEXT("An ownerless clear of A's Elite camp voids it and both void routes expire the commission"),
            Count(Out, ELDCommissionEventKind::Lost) == 1 && Void && FCString::Strcmp(Void->Reason, TEXT("void")) == 0
            && S.Find(A)->Phase == ELDCommissionPhase::Expired);
        Out.Reset();
        bGood &= TestFalse(TEXT("An expired commission ignores later clears"), S.OnClear(AElite, A, RevealAt + 4000, Out) && !Out.IsEmpty());
        Out.Reset();
        bGood &= TestTrue(TEXT("Clears at or after the segment end change nothing"),
            !S.OnClear(S.Find(B)->Elite.Camp.CampId, B, EndAt, Out) && Out.IsEmpty());
    }

    // Shared camps: two contenders racing for one Elite camp; the first clear completes the clearer's and voids the other's.
    {
        FLDFieldCommissionState R = State;
        R.Segment = 0;
        TArray<FLDCommissionEvent> Ignored;
        R.Assign(Schedule, 2, EndAt, Marked, Contenders(8), IsCleared, Ignored);
        const FLDCommission* First = nullptr;
        const FLDCommission* Second = nullptr;
        for (int32 I = 0; I < R.Commissions.Num() && !Second; ++I)
        {
            for (int32 J = I + 1; J < R.Commissions.Num(); ++J)
            {
                if (R.Commissions[I].Elite.Camp.CampId == R.Commissions[J].Elite.Camp.CampId)
                {
                    First = &R.Commissions[I];
                    Second = &R.Commissions[J];
                    break;
                }
            }
        }
        if (TestNotNull(TEXT("A shared Elite camp exists"), Second))
        {
            const FGuid Winner = First->Contender, Loser = Second->Contender;
            TArray<FLDCommissionEvent> Out;
            R.OnClear(First->Elite.Camp.CampId, Winner, RevealAt + 1000, Out);
            bool bLoserLost = false;
            for (const FLDCommissionEvent& Event : Out)
            {
                bLoserLost |= Event.Kind == ELDCommissionEventKind::Lost && Event.Contender == Loser && Event.By == Winner;
            }
            bGood &= TestTrue(TEXT("The race pays the clearer and voids the rival's Elite route"),
                Count(Out, ELDCommissionEventKind::Complete) == 1 && Last(Out, ELDCommissionEventKind::Complete)->Contender == Winner
                && bLoserLost && R.Find(Loser)->bEliteVoid);
        }
    }

    // Expiry: the segment end ends every open commission; F3 assigns afresh.
    FLDFieldCommissionState S = State;
    Events.Reset();
    S.OnClear(AElite, A, RevealAt + 1000, Events);
    Events.Reset();
    bGood &= TestTrue(TEXT("Rest entry expires the open commissions"), S.EndSegment(Events)
        && Count(Events, ELDCommissionEventKind::Expire) == 2 && S.Find(B)->Phase == ELDCommissionPhase::Expired
        && S.Find(A)->Phase == ELDCommissionPhase::Completed);
    Events.Reset();
    bGood &= TestFalse(TEXT("A second end expires nothing"), S.EndSegment(Events));
    int64 EndAt3 = 0;
    Schedule.EndAtMs(3, EndAt3);
    Cleared.Add(AElite);
    bGood &= TestTrue(TEXT("F3 assigns afresh"), S.Assign(Schedule, 3, EndAt3, Marked, Contenders(3), IsCleared, Events)
        && S.Segment == 3 && S.Find(A)->Phase == ELDCommissionPhase::Open);
    bool bStanding = true;
    for (const FLDCommission& Each : S.Commissions) { bStanding &= !Cleared.Contains(Each.Elite.Camp.CampId); }
    bGood &= TestTrue(TEXT("Assignment prefers standing camps"), bStanding);
    bGood &= TestFalse(TEXT("No commission in the final field"), S.Assign(Schedule, 4, EndAt3, Marked, Contenders(3), IsCleared, Events));
    return bGood;
}
#endif
