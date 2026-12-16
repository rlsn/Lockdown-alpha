#include "World/LDCampActivation.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Misc/Crc.h"
#include "World/LDAirdrop.h"
#include "World/LDFieldMarkers.h"

namespace LDCampActivationDetail
{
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
    Rolls.Reserve(Total);
    for (const FCamp& Camp : Camps) { Rolls.Add(CampRoll(Seed, Segment, Camp.CampId)); }
    // Seeded order with the id as the last tie, so the plan never depends on the order the camps arrive in.
    const auto Before = [&Camps, &Rolls](int32 A, int32 B)
    { return Rolls[A] != Rolls[B] ? Rolls[A] < Rolls[B] : Camps[A].CampId.LexicalLess(Camps[B].CampId); };
    int32 Count = 0;
    const auto Pick = [&Out, &Count, Budget](int32 Index)
    {
        if (Out.Active[Index] || Count >= Budget) { return false; }
        Out.Active[Index] = true;
        ++Count;
        return true;
    };
    // The hotspot ranking: nearest any hotspot first.
    TArray<int32> ByHeat;
    for (int32 Index = 0; Index < Total; ++Index) { ByHeat.Add(Index); }
    if (!Hotspots.IsEmpty())
    {
        TArray<double> Heat;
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
        // 1. Quadrant floors, so a player pushed to any corner still finds a big camp and a small one.
        for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
        {
            TArray<int32> Here;
            for (int32 Index = 0; Index < Total; ++Index)
            {
                if (LDFieldMarkers::Quadrant(Camps[Index].PositionCm, CentreCm) == Quadrant) { Here.Add(Index); }
            }
            Here.Sort(Before);
            const auto Floor = [&Here, &Camps, &Out, &Pick](int32 Need, TFunctionRef<bool(ELDDemoCampTier)> Fits,
                TFunctionRef<bool(int32, int32)> Fallback)
            {
                int32 Have = 0;
                for (const int32 Index : Here) { Have += Out.Active[Index] && Fits(Camps[Index].Tier) ? 1 : 0; }
                for (const int32 Index : Here)
                {
                    if (Have >= Need) { return; }
                    if (Fits(Camps[Index].Tier) && Pick(Index)) { ++Have; }
                }
                TArray<int32> Rest = Here.FilterByPredicate([&Out](int32 Index) { return !Out.Active[Index]; });
                Rest.StableSort(Fallback);
                for (const int32 Index : Rest)
                {
                    if (Have >= Need) { return; }
                    if (Pick(Index)) { ++Have; }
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
                    for (const int32 Index : Here)
                    {
                        if (Camps[Index].Tier == Tier && Pick(Index)) { ++Floored; break; }
                    }
                }
            }
            Floor(Rules.QuadrantLower, [](ELDDemoCampTier Tier) { return IsLower(Tier); },
                [&Camps](int32 A, int32 B) { return LDCampGrowth::TierRank(Camps[A].Tier) < LDCampGrowth::TierRank(Camps[B].Tier); });
        }
        // 2. The High floor: hottest first, so the floor also feeds the hotspot.
        int32 High = 0;
        for (int32 Index = 0; Index < Total; ++Index) { High += Out.Active[Index] && Camps[Index].Tier == ELDDemoCampTier::High ? 1 : 0; }
        for (const int32 Index : ByHeat)
        {
            if (High >= Rules.MinHigh) { break; }
            if (Camps[Index].Tier == ELDDemoCampTier::High && Pick(Index)) { ++High; }
        }
        // 3. The hotspot share: the nearest camps until the share counts that many active ones.
        int32 Hot = 0;
        for (const int32 Index : ByHeat)
        {
            if (Hot >= HotTarget) { break; }
            if (Out.Active[Index] || Pick(Index)) { ++Hot; }
        }
        // 4. The seeded rest.
        TArray<int32> Order;
        for (int32 Index = 0; Index < Total; ++Index) { Order.Add(Index); }
        Order.Sort(Before);
        for (const int32 Index : Order)
        {
            if (Count >= Budget) { break; }
            Pick(Index);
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
