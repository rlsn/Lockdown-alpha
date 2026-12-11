#include "AI/LDCampThreat.h"
#include "AI/LDOpponentFrame.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"

namespace
{
    uint32 KeyOf(uint32 Species, uint8 Stage) { return (Species << 8) | Stage; }
}

bool FLDCampThreatCache::Observe(const FLDProgressionView& Progression, const FLDCombatOwnerView& Combat,
    const FLDDemoContentSnapshot& InCatalog)
{
    if (!Progression.bValid || Progression.Level == 0 || !Combat.bHasBody || Combat.MaxHPP2 <= 0)
    {
        bSelf = false;
        return false;
    }
    if (bSelf && Catalog == &InCatalog && BuildRevision == Progression.BuildRevision && Level == Progression.Level
        && MaxHpP2 == Combat.MaxHPP2) { return true; }
    Catalog = &InCatalog;
    Verdicts.Reset();
    FLDOpponentSelf Read;
    FString Error;
    bSelf = LDOpponentFrame::ReadOwnBuild(Progression, Combat.CardGrowth, InCatalog, Read, Error);
    if (!bSelf) { return false; }
    Read.MaxHpP2 = Read.HpP2 = Combat.MaxHPP2;
    Self = MoveTemp(Read);
    BuildRevision = Progression.BuildRevision;
    Level = Progression.Level;
    MaxHpP2 = Combat.MaxHPP2;
    return true;
}

ELDCampThreat FLDCampThreatCache::Verdict(const FLDDemoMonsterDefinition& Species, uint8 Stage)
{
    if (!bSelf || !Catalog) { return ELDCampThreat::Unknown; }
    const uint32 Key = KeyOf(Species.NativeId, Stage);
    if (const ELDCampThreat* Known = Verdicts.Find(Key)) { return *Known; }
    return Verdicts.Add(Key, LDCampThreat::Judge(Self, Species, Stage, *Catalog));
}

ELDCampThreat FLDCampThreatCache::TierVerdict(ELDDemoCampTier Tier, uint8 Stage)
{
    if (!bSelf || !Catalog) { return ELDCampThreat::Unknown; }
    ELDCampThreat Worst = ELDCampThreat::Unknown;
    for (const FLDDemoMonsterDefinition& Species : Catalog->Get().Monsters)
    {
        if (Species.Tier != Tier) { continue; }
        const ELDCampThreat One = Verdict(Species, Stage);
        if (One == ELDCampThreat::Unknown) { return ELDCampThreat::Unknown; }
        Worst = uint8(One) > uint8(Worst) ? One : Worst;
    }
    return Worst;
}

namespace LDCampThreat
{
    ELDCampThreat Classify(const FLDCampCostEstimate& Estimate, int64 MaxHpP2, const FLDDemoContentParameters& Parameters)
    {
        if (Estimate.Status == ELDCampCostStatus::EstimateUnavailable || MaxHpP2 <= 0) { return ELDCampThreat::Unknown; }
        if (Estimate.Status != ELDCampCostStatus::Ok) { return ELDCampThreat::Cannot; }
        const double LostBp = double(FMath::Max<int64>(Estimate.DamageTakenP2, 0)) * 10000. / double(MaxHpP2);
        if (LostBp >= double(Parameters.CampThreatCannotHPLossBp)) { return ELDCampThreat::Cannot; }
        return LostBp >= double(Parameters.CampThreatRiskyHPLossBp) ? ELDCampThreat::Risky : ELDCampThreat::Can;
    }

    ELDCampThreat Judge(const FLDOpponentSelf& Self, const FLDDemoMonsterDefinition& Species, uint8 Stage,
        const FLDDemoContentSnapshot& Catalog)
    {
        // From full health and a ready basic: the read does not change with every hit taken.
        FLDCampCostInput Base;
        Base.CurrentHpP2 = Self.MaxHpP2;
        Base.MaxHpP2 = Self.MaxHpP2;
        Base.Attributes = Self.Attributes;
        Base.EngagementBudgetMs = Catalog.Get().Parameters.AI.EngagementBudgetMs;
        const FLDCampCostEstimate Estimate = LDOpponentPolicy::EstimateSpeciesCost(Base, Self, Species, Stage, 10000, Catalog);
        return Classify(Estimate, Self.MaxHpP2, Catalog.Get().Parameters);
    }

    bool ReferenceSelf(uint8 Level, const FLDDemoContentSnapshot& Catalog, FLDOpponentSelf& Out)
    {
        const auto& Content = Catalog.Get();
        const TArray<const FLDDemoStatDefinition*> Stats = Content.StatsInDesignOrder();
        if (Level < 1 || Stats.IsEmpty()) { return false; }
        const int64 Total = FMath::Max<int64>(0, Content.Parameters.OpeningPoints + Content.Parameters.PointsPerLevel * (Level - 1));
        TArray<FLDStatPointsValue> Points;
        for (int32 Index = 0; Index < Stats.Num(); ++Index)
        {
            const int64 Share = Total / Stats.Num() + (Index < Total % Stats.Num() ? 1 : 0);
            if (Share > 0) { Points.Emplace(Stats[Index]->Id, int32(Share)); }
        }
        const auto Projection = LDAttributeProjection::Project(FLDAttributeBuildValues(Level, MoveTemp(Points)), Catalog);
        if (!Projection.IsSuccess()) { return false; }
        Out = FLDOpponentSelf();
        Out.Level = Level;
        Out.Attributes = Projection.Value->Final;
        Out.MaxHpP2 = Out.HpP2 = Out.Attributes.MaxHPP2;
        return Out.MaxHpP2 > 0;
    }

    int32 RecommendedLevel(const FLDDemoMonsterDefinition& Species, uint8 Stage, const FLDDemoContentSnapshot& Catalog)
    {
        const int32 Top = FMath::Max(Catalog.Get().Progression.MaxLevel, 1);
        for (int32 Level = 1; Level <= Top; ++Level)
        {
            FLDOpponentSelf Reference;
            if (ReferenceSelf(uint8(Level), Catalog, Reference) && Judge(Reference, Species, Stage, Catalog) == ELDCampThreat::Can)
            {
                return Level;
            }
        }
        return Top + 1;
    }

    int32 CachedRecommendedLevel(const FLDDemoMonsterDefinition& Species, uint8 Stage, const FLDDemoContentSnapshot& Catalog)
    {
        static const FLDDemoContentSnapshot* For = nullptr;
        static TMap<uint32, int32> Known;
        check(IsInGameThread());
        if (For != &Catalog) { For = &Catalog; Known.Reset(); }
        const uint32 Key = KeyOf(Species.NativeId, Stage);
        if (const int32* Found = Known.Find(Key)) { return *Found; }
        return Known.Add(Key, RecommendedLevel(Species, Stage, Catalog));
    }

    FString LevelText(int32 Recommended, const FLDDemoContentSnapshot& Catalog)
    {
        const int32 Top = FMath::Max(Catalog.Get().Progression.MaxLevel, 1);
        return Recommended > Top ? FString::Printf(TEXT("%d+"), Top) : FString::FromInt(FMath::Max(Recommended, 1));
    }

    FLinearColor Ink(ELDCampThreat Threat)
    {
        switch (Threat)
        {
        case ELDCampThreat::Can: return FLinearColor(FColor(0x5B, 0xD6, 0x7A));
        case ELDCampThreat::Risky: return FLinearColor(FColor(0xFF, 0xC5, 0x3D));
        case ELDCampThreat::Cannot: return FLinearColor(FColor(0xFF, 0x4D, 0x4F));
        default: return FLinearColor::White;
        }
    }
}
