#include "Combat/LDMilestones.h"

#include "Development/LDDemoContentDefinitions.h"

uint8 FLDMilestoneTiers::TopMask() const
{
    uint8 Mask = 0;
    for (int32 Index = 0; Index < LDMilestones::StatCount; ++Index)
    {
        if (Tiers[Index] >= LDMilestones::TopTier) { Mask |= uint8(1u << Index); }
    }
    return Mask;
}

bool FLDMilestoneTiers::operator==(const FLDMilestoneTiers& Other) const
{
    return FMemory::Memcmp(Tiers, Other.Tiers, sizeof(Tiers)) == 0;
}

namespace LDMilestones
{
bool StatOf(ELDDemoStatId Id, ELDMilestoneStat& Out)
{
    switch (Id)
    {
    case ELDDemoStatId::StatPhysique: Out = ELDMilestoneStat::Physique; return true;
    case ELDDemoStatId::StatThickSkin: Out = ELDMilestoneStat::ThickSkin; return true;
    case ELDDemoStatId::StatStrength: Out = ELDMilestoneStat::Strength; return true;
    case ELDDemoStatId::StatBrains: Out = ELDMilestoneStat::Brains; return true;
    case ELDDemoStatId::StatAgility: Out = ELDMilestoneStat::Agility; return true;
    default: return false;
    }
}

FString StatIdOf(ELDMilestoneStat Stat)
{
    switch (Stat)
    {
    case ELDMilestoneStat::Physique: return TEXT("stat_physique");
    case ELDMilestoneStat::ThickSkin: return TEXT("stat_thick_skin");
    case ELDMilestoneStat::Strength: return TEXT("stat_strength");
    case ELDMilestoneStat::Brains: return TEXT("stat_brains");
    case ELDMilestoneStat::Agility: return TEXT("stat_agility");
    default: return FString();
    }
}

bool StatOf(const FString& StatId, ELDMilestoneStat& Out)
{
    for (int32 Index = 0; Index < StatCount; ++Index)
    {
        if (StatId.Equals(StatIdOf(ELDMilestoneStat(Index)), ESearchCase::IgnoreCase))
        {
            Out = ELDMilestoneStat(Index);
            return true;
        }
    }
    return false;
}

int64 Threshold(const FLDDemoMilestoneParameters& P, int32 Tier)
{
    switch (Tier)
    {
    case 1: return P.Tier1Points;
    case 2: return P.Tier2Points;
    case 3: return P.Tier3Points;
    default: return 0;
    }
}

int32 TierFor(const FLDDemoMilestoneParameters& P, int64 Points)
{
    int32 Tier = 0;
    for (int32 Next = 1; Next <= TopTier; ++Next)
    {
        const int64 Need = Threshold(P, Next);
        if (Need <= 0 || Points < Need) { break; }
        Tier = Next;
    }
    return Tier;
}

FLDMilestoneTiers TiersOf(const FLDDemoMilestoneParameters& P, const FStatPoints& Points)
{
    FLDMilestoneTiers Out;
    for (int32 Index = 0; Index < StatCount; ++Index) { Out.Tiers[Index] = uint8(TierFor(P, Points.Points[Index])); }
    return Out;
}

bool AddCard(FStatPoints& Points, const FLDDemoContentDefinitions& Content, FName CardId)
{
    const FString Id = CardId.ToString();
    const FLDDemoCardDefinition* Card = Content.Cards.FindByPredicate([&Id](const FLDDemoCardDefinition& Row) { return Row.Id == Id; });
    ELDMilestoneStat Stat = ELDMilestoneStat::Count;
    if (!Card || !StatOf(Card->GetStat(), Stat)) { return false; }
    ++Points.Points[int32(Stat)];
    return true;
}

bool AddAllocated(FStatPoints& Points, const FString& StatId, int32 Count)
{
    ELDMilestoneStat Stat = ELDMilestoneStat::Count;
    if (!StatOf(StatId, Stat)) { return false; }
    Points.Points[int32(Stat)] += FMath::Max(0, Count);
    return true;
}

int64 ShareP2(int64 ValueP2, int64 Bp)
{
    return ValueP2 <= 0 || Bp <= 0 ? 0 : ValueP2 / 10000 * Bp + ValueP2 % 10000 * Bp / 10000;
}

int64 LayersCapP2(const FLDDemoMilestoneParameters& P, int64 MaxHpP2, int64 ResistP2)
{
    // Resistance is in P2 points; LayersCapPerResistBp applies per whole point.
    const int64 Bp = FMath::Min<int64>(P.LayersCapMaxBp,
        P.LayersCapBaseBp + FMath::Max<int64>(ResistP2, 0) / 100 * P.LayersCapPerResistBp
            + FMath::Max<int64>(ResistP2, 0) % 100 * P.LayersCapPerResistBp / 100);
    return ShareP2(MaxHpP2, Bp);
}

int64 InstallmentMs(const FLDDemoMilestoneParameters& P, int64 MissingP2)
{
    if (MissingP2 <= 0 || P.InstallmentMsPerMomentum <= 0) { return 0; }
    // Whole milliseconds, rounded up, per P2 hundredth of a momentum point.
    return (MissingP2 * P.InstallmentMsPerMomentum + 99) / 100;
}

int64 LeashReturnHpP2(int64 HpBeforeP2, int64 MaxHpP2, int64 RegainBp)
{
    if (MaxHpP2 <= 0) { return 0; }
    if (RegainBp >= 10000) { return MaxHpP2; }
    return FMath::Clamp<int64>(HpBeforeP2 + ShareP2(MaxHpP2, RegainBp), 1, MaxHpP2);
}

bool PickpocketCounts(const FPickpocketHit& Hit, uint64 LastToken, bool bSameCarrierInWindow)
{
    if (!Hit.bThirdPrimary || Hit.bExtraStrike || Hit.bRider || Hit.bDerived) { return false; }
    // The same punch already laid its stack on this carrier in this window.
    return !(bSameCarrierInWindow && Hit.Token != 0 && Hit.Token == LastToken);
}

int32 PickpocketStacksToKnock(const FLDDemoMilestoneParameters& P, bool bOverheated)
{
    const int32 Cool = FMath::Max<int32>(1, int32(P.PickpocketStacks));
    return bOverheated ? FMath::Clamp<int32>(int32(P.PickpocketOverheatStacks), 1, Cool) : Cool;
}

int64 HeavyCarryResistBp(int64 CutBp)
{
    // A cut of CutBp keeps 1 - cut; as a passive resistance in 1 / (1 + sum) that is cut / (1 - cut), rounded down.
    const int64 Cut = FMath::Clamp<int64>(CutBp, 0, 9999);
    return Cut * 10000 / (10000 - Cut);
}
}
