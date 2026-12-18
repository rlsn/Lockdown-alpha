#include "World/LDCampActivation.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Misc/Crc.h"
#include "World/LDAirdrop.h"
#include "World/LDFieldMarkers.h"

namespace LDCampActivationDetail
{
    // The district grid over the camps' plan extent (DistrictCells x DistrictCells cells).
    constexpr int32 DistrictCells = 4;
    // The spatial draw's seeded jitter: a camp's distance to the nearest active camp counts between this share and all of it.
    constexpr double SpreadJitterFloor = .7;

    uint64 CampRoll(uint64 Seed, uint8 Segment, FName CampId)
    {
        return LDAirdrop::Mix(Seed ^ LDAirdrop::Mix((uint64(Segment) << 40) ^ uint64(FCrc::StrCrc32(*CampId.ToString()))
            ^ 0x43414D5041435456ull));
    }

    double NearestHotspotSq(const FVector& At, TConstArrayView<FVector> Hotspots)
    {
        double Best = TNumericLimits<double>::Max();
        for (const FVector& Spot : Hotspots) { Best = FMath::Min(Best, FVector::DistSquared2D(At, Spot)); }
        return Best;
    }
}

bool LDCampActivation::Crowds(const FVector& A, const FVector& B)
{
    return FMath::Abs(A.Z - B.Z) < SameFloorCm && FVector::DistSquared2D(A, B) < FMath::Square(MinActiveGapCm);
}

int32 LDCampActivation::FPlan::Count() const
{
    int32 Out = 0;
    for (const bool bActive : Active) { Out += bActive ? 1 : 0; }
    return Out;
}

LDCampActivation::FRules LDCampActivation::RulesOf(const FLDDemoContentParameters& Parameters)
{
    const FLDDemoEconomyParameters& E = Parameters.Economy;
    return {E.ActivePerSegment, E.ActiveHotspotShareBp, E.ActiveMinHigh, E.ActiveQuadrantUpper, E.ActiveQuadrantLower};
}

int32 LDCampActivation::HotspotTarget(const FRules& Rules, int32 ActiveCount)
{
    return int32((int64(FMath::Max(0, ActiveCount)) * FMath::Clamp<int64>(Rules.HotspotShareBp, 0, 10000) + 5000) / 10000);
}

bool LDCampActivation::IsUpper(ELDDemoCampTier Tier)
{
    return Tier == ELDDemoCampTier::Upper || Tier == ELDDemoCampTier::Elite;
}

bool LDCampActivation::IsLower(ELDDemoCampTier Tier)
{
    return Tier == ELDDemoCampTier::Low || Tier == ELDDemoCampTier::Mid;
}

void LDCampActivation::Plan(TConstArrayView<FCamp> Camps, const FVector& CentreCm, TConstArrayView<FVector> Hotspots,
    const FRules& Rules, uint64 Seed, uint8 Segment, FPlan& Out)
{
    using namespace LDCampActivationDetail;
    Out = FPlan();
    const int32 Total = Camps.Num();
    Out.Active.Init(false, Total);
    const int32 Budget = FMath::Clamp(Rules.ActiveCount, 0, Total);
    TArray<uint64> Rolls;
    TArray<double> Jitter;
    Rolls.Reserve(Total);
    Jitter.Reserve(Total);
    for (const FCamp& Camp : Camps)
    {
        const uint64 Roll = CampRoll(Seed, Segment, Camp.CampId);
        Rolls.Add(Roll);
        // A second draw from the camp's roll: the spread jitter is independent of the seeded order.
        Jitter.Add(SpreadJitterFloor + (1. - SpreadJitterFloor) * double(LDAirdrop::Mix(Roll ^ 0x5350524541444A54ull) >> 11)
            / double(1ull << 53));
    }
    // Seeded order with the id as the last tie, so the plan never depends on the order the camps arrive in.
    const auto Before = [&Camps, &Rolls](int32 A, int32 B)
    { return Rolls[A] != Rolls[B] ? Rolls[A] < Rolls[B] : Camps[A].CampId.LexicalLess(Camps[B].CampId); };
    // Districts: the camps' plan extent cut into DistrictCells x DistrictCells cells; quadrants around the flagpole.
    FVector2D MinXY(TNumericLimits<double>::Max()), MaxXY(TNumericLimits<double>::Lowest());
    for (const FCamp& Camp : Camps)
    {
        MinXY.X = FMath::Min(MinXY.X, Camp.PositionCm.X);
        MinXY.Y = FMath::Min(MinXY.Y, Camp.PositionCm.Y);
        MaxXY.X = FMath::Max(MaxXY.X, Camp.PositionCm.X);
        MaxXY.Y = FMath::Max(MaxXY.Y, Camp.PositionCm.Y);
    }
    const auto Cell = [](double At, double From, double To)
    { return To > From ? FMath::Clamp(int32((At - From) / (To - From) * DistrictCells), 0, DistrictCells - 1) : 0; };
    TArray<int32> District, QuadrantOf;
    District.Reserve(Total);
    QuadrantOf.Reserve(Total);
    for (const FCamp& Camp : Camps)
    {
        District.Add(Cell(Camp.PositionCm.X, MinXY.X, MaxXY.X) * DistrictCells + Cell(Camp.PositionCm.Y, MinXY.Y, MaxXY.Y));
        QuadrantOf.Add(LDFieldMarkers::Quadrant(Camp.PositionCm, CentreCm));
    }
    TArray<int32> DistrictActive;
    DistrictActive.Init(0, DistrictCells * DistrictCells);
    TArray<int32> Standing;
    int32 Count = 0;
    const auto Pick = [&Out, &Count, &Standing, &DistrictActive, &District, Budget](int32 Index)
    {
        if (Out.Active[Index] || Count >= Budget) { return false; }
        Out.Active[Index] = true;
        ++Count;
        Standing.Add(Index);
        ++DistrictActive[District[Index]];
        return true;
    };
    // No active camp crowds it (Crowds: closer than MinActiveGapCm on its floor).
    const auto Spaced = [&Camps, &Standing](int32 Index)
    {
        for (const int32 Other : Standing) { if (Crowds(Camps[Index].PositionCm, Camps[Other].PositionCm)) { return false; } }
        return true;
    };
    // The plan distance to the nearest active camp on any floor with the camp's seeded jitter; 0 before any camp stands.
    const auto Spread = [&Camps, &Standing, &Jitter](int32 Index)
    {
        if (Standing.IsEmpty()) { return 0.; }
        double Nearest = TNumericLimits<double>::Max();
        for (const int32 Other : Standing) { Nearest = FMath::Min(Nearest, FVector::DistSquared2D(Camps[Index].PositionCm, Camps[Other].PositionCm)); }
        return FMath::Sqrt(Nearest) * Jitter[Index];
    };
    // The quadrant floors still open: per quadrant its Upper/Elite floor (0) and, with a Low camp, its Low (1) and Mid (2).
    const auto FitsNeed = [](uint8 Need, ELDDemoCampTier Tier)
    { return Need == 0 ? IsUpper(Tier) : Tier == (Need == 1 ? ELDDemoCampTier::Low : ELDDemoCampTier::Mid); };
    const auto OpenNeeds = [&]()
    {
        TArray<TPair<int32, uint8>> Needs;
        for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
        {
            int32 Upper = 0;
            bool bHasLow = false, bLow = false, bMid = false;
            for (int32 Index = 0; Index < Total; ++Index)
            {
                if (QuadrantOf[Index] != Quadrant) { continue; }
                const ELDDemoCampTier Tier = Camps[Index].Tier;
                bHasLow |= Tier == ELDDemoCampTier::Low;
                if (!Out.Active[Index]) { continue; }
                Upper += IsUpper(Tier) ? 1 : 0;
                bLow |= Tier == ELDDemoCampTier::Low;
                bMid |= Tier == ELDDemoCampTier::Mid;
            }
            if (Upper < Rules.QuadrantUpper) { Needs.Emplace(Quadrant, uint8(0)); }
            if (Rules.QuadrantLower > 0 && bHasLow)
            {
                if (!bLow) { Needs.Emplace(Quadrant, uint8(1)); }
                if (!bMid) { Needs.Emplace(Quadrant, uint8(2)); }
            }
        }
        return Needs;
    };
    // The spatial draw: of Candidates that Eligible admits, one no active camp crowds first; with bGuardFloors, then one
    // that leaves every open quadrant floor a camp it would not crowd; then one in a district with no active camp yet; then
    // the farthest from the active camps (seeded jitter); then the seeded order.
    const auto Choose = [&](TConstArrayView<int32> Candidates, TFunctionRef<bool(int32)> Eligible, bool bGuardFloors)
    {
        TArray<TPair<int32, uint8>> Needs;
        TArray<TArray<int32>> Pools;
        if (bGuardFloors)
        {
            Needs = OpenNeeds();
            for (const TPair<int32, uint8>& Need : Needs)
            {
                TArray<int32>& Pool = Pools.AddDefaulted_GetRef();
                for (int32 Index = 0; Index < Total; ++Index)
                {
                    if (!Out.Active[Index] && QuadrantOf[Index] == Need.Key && FitsNeed(Need.Value, Camps[Index].Tier) && Spaced(Index))
                    { Pool.Add(Index); }
                }
            }
        }
        int32 Best = INDEX_NONE;
        bool bBestSpaced = false, bBestFresh = false;
        int32 BestStarved = 0;
        double BestSpread = 0.;
        for (const int32 Index : Candidates)
        {
            if (Out.Active[Index] || !Eligible(Index)) { continue; }
            const bool bSpaced = Spaced(Index), bFresh = DistrictActive[District[Index]] == 0;
            int32 Starved = 0;
            for (int32 Need = 0; Need < Needs.Num(); ++Need)
            {
                if (Pools[Need].IsEmpty() || (QuadrantOf[Index] == Needs[Need].Key && FitsNeed(Needs[Need].Value, Camps[Index].Tier))) { continue; }
                Starved += Pools[Need].ContainsByPredicate([&](int32 Other)
                    { return Other != Index && !Crowds(Camps[Index].PositionCm, Camps[Other].PositionCm); }) ? 0 : 1;
            }
            const double Far = Spread(Index);
            const bool bBetter = Best == INDEX_NONE
                || (bSpaced != bBestSpaced ? bSpaced
                : Starved != BestStarved ? Starved < BestStarved
                : bFresh != bBestFresh ? bFresh
                : Far != BestSpread ? Far > BestSpread
                : Before(Index, Best));
            if (bBetter)
            {
                Best = Index;
                bBestSpaced = bSpaced;
                BestStarved = Starved;
                bBestFresh = bFresh;
                BestSpread = Far;
            }
        }
        return Best;
    };
    // The first camp of Order that Eligible admits and no active camp crowds, else the first it admits.
    const auto FirstInOrder = [&](TConstArrayView<int32> Order, TFunctionRef<bool(int32)> Eligible)
    {
        int32 First = INDEX_NONE;
        for (const int32 Index : Order)
        {
            if (Out.Active[Index] || !Eligible(Index)) { continue; }
            if (Spaced(Index)) { return Index; }
            if (First == INDEX_NONE) { First = Index; }
        }
        return First;
    };
    // The hotspot ranking: nearest any hotspot first.
    TArray<int32> ByHeat;
    TArray<double> Heat;
    for (int32 Index = 0; Index < Total; ++Index) { ByHeat.Add(Index); }
    if (!Hotspots.IsEmpty())
    {
        for (const FCamp& Camp : Camps) { Heat.Add(NearestHotspotSq(Camp.PositionCm, Hotspots)); }
        ByHeat.Sort([&Heat, &Before](int32 A, int32 B) { return Heat[A] != Heat[B] ? Heat[A] < Heat[B] : Before(A, B); });
    }
    const int32 HotTarget = Hotspots.IsEmpty() ? 0 : FMath::Min(HotspotTarget(Rules, Budget), Total);
    if (Budget >= Total)
    {
        for (bool& bActive : Out.Active) { bActive = true; }
    }
    else
    {
        // 1. Quadrant floors, so a player pushed to any corner still finds a big camp and a small one. Each floor camp is
        // drawn spatially (Choose), guarding every other quadrant's open floors.
        for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
        {
            TArray<int32> Here;
            for (int32 Index = 0; Index < Total; ++Index)
            {
                if (QuadrantOf[Index] == Quadrant) { Here.Add(Index); }
            }
            Here.Sort(Before);
            const auto Floor = [&](int32 Need, TFunctionRef<bool(ELDDemoCampTier)> Fits, TFunctionRef<bool(int32, int32)> Fallback)
            {
                int32 Have = 0;
                for (const int32 Index : Here) { Have += Out.Active[Index] && Fits(Camps[Index].Tier) ? 1 : 0; }
                while (Have < Need)
                {
                    const int32 Index = Choose(Here, [&](int32 At) { return Fits(Camps[At].Tier); }, true);
                    if (Index == INDEX_NONE || !Pick(Index)) { break; }
                    ++Have;
                }
                while (Have < Need)
                {
                    // Of the camps left, the first class in Fallback's order (camps Fallback does not order are one class).
                    int32 Lead = INDEX_NONE;
                    for (const int32 Index : Here) { if (!Out.Active[Index] && (Lead == INDEX_NONE || Fallback(Index, Lead))) { Lead = Index; } }
                    if (Lead == INDEX_NONE) { break; }
                    const int32 Index = Choose(Here, [&](int32 At) { return !Fallback(Lead, At) && !Fallback(At, Lead); }, true);
                    if (Index == INDEX_NONE || !Pick(Index)) { break; }
                    ++Have;
                }
            };
            Floor(Rules.QuadrantUpper, [](ELDDemoCampTier Tier) { return IsUpper(Tier); },
                [&Camps](int32 A, int32 B)
                {
                    // Before Upper/Elite opens the quadrant keeps its strongest camp instead (Ancient first).
                    return LDCampGrowth::TierRank(Camps[A].Tier) > LDCampGrowth::TierRank(Camps[B].Tier);
                });
            // Review1-C: a quadrant with a Low camp keeps one Low and then one Mid first, so a body far behind always finds a
            // camp it can clear in reach; the rest of its lower floor is the weakest left.
            if (Rules.QuadrantLower > 0 && Here.ContainsByPredicate([&Camps](int32 Index) { return Camps[Index].Tier == ELDDemoCampTier::Low; }))
            {
                int32 Floored = 0;
                for (const int32 Index : Here) { Floored += Out.Active[Index] && IsLower(Camps[Index].Tier) ? 1 : 0; }
                for (const ELDDemoCampTier Tier : {ELDDemoCampTier::Low, ELDDemoCampTier::Mid})
                {
                    if (Floored >= Rules.QuadrantLower) { break; }
                    if (Here.ContainsByPredicate([&](int32 Index) { return Out.Active[Index] && Camps[Index].Tier == Tier; })) { continue; }
                    const int32 Index = Choose(Here, [&](int32 At) { return Camps[At].Tier == Tier; }, true);
                    if (Index != INDEX_NONE && Pick(Index)) { ++Floored; }
                }
            }
            Floor(Rules.QuadrantLower, [](ELDDemoCampTier Tier) { return IsLower(Tier); },
                [&Camps](int32 A, int32 B) { return LDCampGrowth::TierRank(Camps[A].Tier) < LDCampGrowth::TierRank(Camps[B].Tier); });
        }
        // 2. The High floor: hottest first, so the floor also feeds the hotspot; a camp no active camp crowds goes first.
        int32 High = 0;
        for (int32 Index = 0; Index < Total; ++Index) { High += Out.Active[Index] && Camps[Index].Tier == ELDDemoCampTier::High ? 1 : 0; }
        while (High < Rules.MinHigh)
        {
            const int32 Index = FirstInOrder(ByHeat, [&Camps](int32 At) { return Camps[At].Tier == ELDDemoCampTier::High; });
            if (Index == INDEX_NONE || !Pick(Index)) { break; }
            ++High;
        }
        // 3. The hotspot share: the nearest camps until the share counts that many active ones, skipping a camp an active
        // camp crowds; only when too few are left does a second pass take the nearest regardless.
        int32 Hot = 0;
        for (const int32 Index : ByHeat)
        {
            if (Hot >= HotTarget) { break; }
            if (Out.Active[Index] || (Spaced(Index) && Pick(Index))) { ++Hot; }
        }
        if (Hot < HotTarget)
        {
            Hot = 0;
            for (const int32 Index : ByHeat)
            {
                if (Hot >= HotTarget) { break; }
                if (Out.Active[Index] || Pick(Index)) { ++Hot; }
            }
        }
        // 4. The rest by the spatial draw: seeded farthest-point sampling that fills empty districts first.
        TArray<int32> Everyone;
        for (int32 Index = 0; Index < Total; ++Index) { Everyone.Add(Index); }
        while (Count < Budget)
        {
            const int32 Index = Choose(Everyone, [](int32) { return true; }, false);
            if (Index == INDEX_NONE || !Pick(Index)) { break; }
        }
        // 5. Repair (the saved roster left the greedy draw a crowded pair in about one plan in ten): while two active camps
        // crowd each other, one of them is swapped for an unpicked camp no other active camp crowds, keeping every rule that
        // held (Holds); same tier first, then same quadrant, then the nearest, then the seeded order. A crowded pair stays
        // only when no such swap exists.
        const auto Holds = [&](const TArray<bool>& Act, TArray<bool>& OutHeld)
        {
            OutHeld.Reset();
            for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
            {
                int32 InRoster = 0, InPlan = 0, UpperRoster = 0, UpperPlan = 0, LowerRoster = 0, LowerPlan = 0, BestRoster = -1, BestPlan = -1;
                bool bLowRoster = false, bMidRoster = false, bLowPlan = false, bMidPlan = false;
                for (int32 Index = 0; Index < Total; ++Index)
                {
                    if (QuadrantOf[Index] != Quadrant) { continue; }
                    const ELDDemoCampTier Tier = Camps[Index].Tier;
                    const int32 Rank = int32(LDCampGrowth::TierRank(Tier));
                    ++InRoster;
                    UpperRoster += IsUpper(Tier) ? 1 : 0;
                    LowerRoster += IsLower(Tier) ? 1 : 0;
                    BestRoster = FMath::Max(BestRoster, Rank);
                    bLowRoster |= Tier == ELDDemoCampTier::Low;
                    bMidRoster |= Tier == ELDDemoCampTier::Mid;
                    if (!Act[Index]) { continue; }
                    ++InPlan;
                    UpperPlan += IsUpper(Tier) ? 1 : 0;
                    LowerPlan += IsLower(Tier) ? 1 : 0;
                    BestPlan = FMath::Max(BestPlan, Rank);
                    bLowPlan |= Tier == ELDDemoCampTier::Low;
                    bMidPlan |= Tier == ELDDemoCampTier::Mid;
                }
                if (InRoster == 0) { continue; }
                OutHeld.Add(InPlan > 0);
                if (Rules.QuadrantUpper > 0)
                {
                    OutHeld.Add(UpperRoster > 0 ? UpperPlan >= FMath::Min(Rules.QuadrantUpper, UpperRoster) : BestPlan >= BestRoster);
                }
                if (Rules.QuadrantLower >= 1 && bLowRoster) { OutHeld.Add(bLowPlan); }
                if (Rules.QuadrantLower >= 2 && bLowRoster && bMidRoster) { OutHeld.Add(bMidPlan); }
                OutHeld.Add(LowerPlan >= FMath::Min(Rules.QuadrantLower, LowerRoster));
            }
            int32 HighRoster = 0, HighPlan = 0;
            for (int32 Index = 0; Index < Total; ++Index)
            {
                if (Camps[Index].Tier != ELDDemoCampTier::High) { continue; }
                ++HighRoster;
                HighPlan += Act[Index] ? 1 : 0;
            }
            OutHeld.Add(HighPlan >= FMath::Min(Rules.MinHigh, HighRoster));
            if (HotTarget > 0)
            {
                // The hotspot share's spread rule: every camp nearer a hotspot than the share's farthest active camp stands
                // unless an active camp crowds it.
                int32 Counted = 0;
                double Edge = -1.;
                for (const int32 Index : ByHeat)
                {
                    if (Counted >= HotTarget) { break; }
                    if (Act[Index]) { ++Counted; Edge = Heat[Index]; }
                }
                bool bSpread = true;
                for (int32 Index = 0; Index < Total && bSpread; ++Index)
                {
                    if (Act[Index] || Heat[Index] >= Edge) { continue; }
                    bool bCrowded = false;
                    for (int32 Other = 0; Other < Total && !bCrowded; ++Other) { bCrowded = Act[Other] && Crowds(Camps[Index].PositionCm, Camps[Other].PositionCm); }
                    bSpread = bCrowded;
                }
                OutHeld.Add(bSpread);
            }
        };
        TArray<bool> HeldBefore, HeldAfter;
        for (int32 Round = 0; Round < Total; ++Round)
        {
            TArray<int32> Crowded;
            for (int32 Left = 0; Left < Total; ++Left)
            {
                for (int32 Right = Left + 1; Right < Total; ++Right)
                {
                    if (Out.Active[Left] && Out.Active[Right] && Crowds(Camps[Left].PositionCm, Camps[Right].PositionCm))
                    {
                        Crowded.AddUnique(Left);
                        Crowded.AddUnique(Right);
                    }
                }
            }
            if (Crowded.IsEmpty()) { break; }
            Crowded.Sort(Before);
            Holds(Out.Active, HeldBefore);
            bool bSwapped = false;
            for (const int32 Leaving : Crowded)
            {
                int32 Joining = INDEX_NONE;
                bool bJoinOtherTier = false, bJoinOtherQuadrant = false;
                double JoinReach = 0.;
                for (int32 Candidate = 0; Candidate < Total; ++Candidate)
                {
                    if (Out.Active[Candidate]) { continue; }
                    bool bClear = true;
                    for (int32 Other = 0; Other < Total && bClear; ++Other)
                    {
                        bClear = Other == Leaving || !Out.Active[Other] || !Crowds(Camps[Candidate].PositionCm, Camps[Other].PositionCm);
                    }
                    if (!bClear) { continue; }
                    TArray<bool> Trial = Out.Active;
                    Trial[Leaving] = false;
                    Trial[Candidate] = true;
                    Holds(Trial, HeldAfter);
                    bool bKeeps = HeldAfter.Num() == HeldBefore.Num();
                    for (int32 Rule = 0; bKeeps && Rule < HeldBefore.Num(); ++Rule) { bKeeps = !HeldBefore[Rule] || HeldAfter[Rule]; }
                    if (!bKeeps) { continue; }
                    const bool bOtherTier = Camps[Candidate].Tier != Camps[Leaving].Tier, bOtherQuadrant = QuadrantOf[Candidate] != QuadrantOf[Leaving];
                    const double Reach = FVector::DistSquared2D(Camps[Candidate].PositionCm, Camps[Leaving].PositionCm);
                    const bool bBetter = Joining == INDEX_NONE
                        || (bOtherTier != bJoinOtherTier ? !bOtherTier
                        : bOtherQuadrant != bJoinOtherQuadrant ? !bOtherQuadrant
                        : Reach != JoinReach ? Reach < JoinReach
                        : Before(Candidate, Joining));
                    if (bBetter)
                    {
                        Joining = Candidate;
                        bJoinOtherTier = bOtherTier;
                        bJoinOtherQuadrant = bOtherQuadrant;
                        JoinReach = Reach;
                    }
                }
                if (Joining != INDEX_NONE)
                {
                    Out.Active[Leaving] = false;
                    Out.Active[Joining] = true;
                    bSwapped = true;
                    break;
                }
            }
            if (!bSwapped) { break; }
        }
    }
    // The hot zone: the hotspot share's camps as the ranking reaches them among the active ones.
    for (const int32 Index : ByHeat)
    {
        if (Out.HotspotCount >= HotTarget) { break; }
        if (!Out.Active[Index]) { continue; }
        ++Out.HotspotCount;
        Out.HotspotRadiusCm = FMath::Max(Out.HotspotRadiusCm, FMath::Sqrt(NearestHotspotSq(Camps[Index].PositionCm, Hotspots)));
    }
}
