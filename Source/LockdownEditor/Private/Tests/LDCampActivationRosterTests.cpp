#include "World/LDCampActivation.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDMatchTimeline.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "World/LDCampLifecycle.h"
#include "World/LDFieldMarkers.h"

namespace LDCampActivationRosterTests
{
// The camp rotation's rules read from the spec, independently of the planner: every quadrant with camps keeps an active one,
// its Upper/Elite floor (or, without any, its strongest camp), its Low and Mid when it has a Low camp, and its lower floor;
// the High floor; and the hotspot share's spread (every camp nearer a hotspot than the share's farthest active camp stands
// unless an active camp crowds it). Floors count only what the roster can give.
bool Legal(TConstArrayView<LDCampActivation::FCamp> Sites, const TArray<bool>& Active, const FVector& CentreCm,
    TConstArrayView<FVector> Hotspots, const LDCampActivation::FRules& Rules)
{
    for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
    {
        int32 Roster = 0, Plan = 0, UpperRoster = 0, UpperPlan = 0, LowerRoster = 0, LowerPlan = 0, StrongestRoster = -1, StrongestPlan = -1;
        bool bLowRoster = false, bMidRoster = false, bLowPlan = false, bMidPlan = false;
        for (int32 Index = 0; Index < Sites.Num(); ++Index)
        {
            if (LDFieldMarkers::Quadrant(Sites[Index].PositionCm, CentreCm) != Quadrant) { continue; }
            const ELDDemoCampTier Tier = Sites[Index].Tier;
            const int32 Strength = int32(LDCampGrowth::TierRank(Tier));
            const bool bUpper = Tier == ELDDemoCampTier::Upper || Tier == ELDDemoCampTier::Elite;
            const bool bLower = Tier == ELDDemoCampTier::Low || Tier == ELDDemoCampTier::Mid;
            ++Roster;
            UpperRoster += bUpper ? 1 : 0;
            LowerRoster += bLower ? 1 : 0;
            StrongestRoster = FMath::Max(StrongestRoster, Strength);
            bLowRoster |= Tier == ELDDemoCampTier::Low;
            bMidRoster |= Tier == ELDDemoCampTier::Mid;
            if (!Active[Index]) { continue; }
            ++Plan;
            UpperPlan += bUpper ? 1 : 0;
            LowerPlan += bLower ? 1 : 0;
            StrongestPlan = FMath::Max(StrongestPlan, Strength);
            bLowPlan |= Tier == ELDDemoCampTier::Low;
            bMidPlan |= Tier == ELDDemoCampTier::Mid;
        }
        if (Roster == 0) { continue; }
        if (Plan == 0 || LowerPlan < FMath::Min(Rules.QuadrantLower, LowerRoster)) { return false; }
        if (Rules.QuadrantUpper > 0 && (UpperRoster > 0 ? UpperPlan < FMath::Min(Rules.QuadrantUpper, UpperRoster) : StrongestPlan < StrongestRoster))
        { return false; }
        if ((Rules.QuadrantLower >= 1 && bLowRoster && !bLowPlan) || (Rules.QuadrantLower >= 2 && bLowRoster && bMidRoster && !bMidPlan))
        { return false; }
    }
    int32 HighRoster = 0, HighPlan = 0, Count = 0;
    for (int32 Index = 0; Index < Sites.Num(); ++Index)
    {
        Count += Active[Index] ? 1 : 0;
        if (Sites[Index].Tier != ELDDemoCampTier::High) { continue; }
        ++HighRoster;
        HighPlan += Active[Index] ? 1 : 0;
    }
    if (HighPlan < FMath::Min(Rules.MinHigh, HighRoster)) { return false; }
    if (Hotspots.IsEmpty()) { return true; }
    const auto Reach = [&Hotspots](const FVector& At)
    {
        double Nearest = TNumericLimits<double>::Max();
        for (const FVector& Spot : Hotspots) { Nearest = FMath::Min(Nearest, FVector::Dist2D(At, Spot)); }
        return Nearest;
    };
    TArray<int32> ByReach;
    for (int32 Index = 0; Index < Sites.Num(); ++Index) { ByReach.Add(Index); }
    ByReach.Sort([&](int32 A, int32 B) { return Reach(Sites[A].PositionCm) < Reach(Sites[B].PositionCm); });
    const int32 Share = LDCampActivation::HotspotTarget(Rules, Count);
    int32 Counted = 0;
    double Edge = -1.;
    for (const int32 Index : ByReach)
    {
        if (Counted >= Share) { break; }
        if (Active[Index]) { ++Counted; Edge = Reach(Sites[Index].PositionCm); }
    }
    for (int32 Index = 0; Index < Sites.Num(); ++Index)
    {
        if (Active[Index] || Reach(Sites[Index].PositionCm) >= Edge) { continue; }
        bool bCrowded = false;
        for (int32 Other = 0; Other < Sites.Num() && !bCrowded; ++Other)
        {
            bCrowded = Active[Other] && LDCampActivation::Crowds(Sites[Index].PositionCm, Sites[Other].PositionCm);
        }
        if (!bCrowded) { return false; }
    }
    return true;
}

bool AnyCrowded(TConstArrayView<LDCampActivation::FCamp> Sites, const TArray<bool>& Active)
{
    for (int32 A = 0; A < Sites.Num(); ++A)
    {
        for (int32 B = A + 1; B < Sites.Num(); ++B)
        {
            if (Active[A] && Active[B] && LDCampActivation::Crowds(Sites[A].PositionCm, Sites[B].PositionCm)) { return true; }
        }
    }
    return false;
}

// An alternative found by exhaustive search, not by the planner's repair: one active camp traded for one standing-down camp
// that leaves no crowded pair and keeps every rule (Legal).
bool HasUncrowdedAlternative(TConstArrayView<LDCampActivation::FCamp> Sites, const TArray<bool>& Active, const FVector& CentreCm,
    TConstArrayView<FVector> Hotspots, const LDCampActivation::FRules& Rules)
{
    for (int32 Leaving = 0; Leaving < Sites.Num(); ++Leaving)
    {
        if (!Active[Leaving]) { continue; }
        for (int32 Joining = 0; Joining < Sites.Num(); ++Joining)
        {
            if (Active[Joining]) { continue; }
            TArray<bool> Trial = Active;
            Trial[Leaving] = false;
            Trial[Joining] = true;
            if (!AnyCrowded(Sites, Trial) && Legal(Sites, Trial, CentreCm, Hotspots, Rules)) { return true; }
        }
    }
    return false;
}
}

// Playtest 0.17.0: the saved L_Demo roster (its authored camps, every segment's lineup, the flagpole as the centre) achieves
// the spread: across many seeds and hotspots every plan keeps the rotation's rules, every quadrant with camps keeps an active
// one, and no plan stands two crowding camps (LDCampActivation::Crowds) while an uncrowded alternative within the rules exists.
// A crowded plan with no such alternative is reported, not hidden.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampActivationRosterSpreadTest, "Lockdown.Rules.StaticScene.CampActivationSpread",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampActivationRosterSpreadTest::RunTest(const FString& Parameters)
{
    using namespace LDCampActivationRosterTests;
    UWorld* World = UEditorLoadingAndSavingUtils::LoadMap(
        FPackageName::LongPackageNameToFilename(LDDemoEntry::WorldMap, FPackageName::GetMapPackageExtension()));
    if (!TestNotNull(TEXT("Authored map"), World)) { return false; }
    FString Error;
    ULDMapRegistry* Registry = World->GetSubsystem<ULDMapRegistry>();
    if (!TestTrue(TEXT("Scene registry: ") + Error, Registry && Registry->Rebuild(Error) && Registry->GetGeometry())) { return false; }
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FLDCampRoster Roster;
    if (!TestTrue(TEXT("Runtime content and the saved camp roster: ") + Error, LDDemoEntry::LoadRuntimeContent(Content, Error) && Content
        && LDCamp::BuildRoster(Content->Get(), *Registry->GetGeometry(), Roster, Error)))
    { return false; }
    const FLDDemoContentDefinitions& Definitions = Content->Get();
    const FLDDemoWorldAnchor* Flagpole = Registry->GetGeometry()->Anchors.FindByPredicate([&Definitions](const FLDDemoWorldAnchor& Anchor)
        { return Anchor.Kind == ELDDemoWorldAnchorKind::Capture && Anchor.Id == Definitions.World.CaptureId; });
    FVector CentreCm;
    if (!TestTrue(TEXT("The flagpole is the map centre: ") + Error, Flagpole && Flagpole->PositionCm.ToVector(CentreCm, Error))) { return false; }
    const LDCampActivation::FRules Rules = LDCampActivation::RulesOf(Definitions.Parameters);
    int32 Plans = 0, Short = 0, Broken = 0, Crowded = 0, Avoidable = 0;
    FString FirstAvoidable;
    for (uint8 Segment = 0; Segment < FLDTimelineParameters::TimedSegments; ++Segment)
    {
        TArray<LDCampActivation::FCamp> Sites;
        for (int32 Camp = 0; Camp < Roster.Camps.Num(); ++Camp)
        {
            const FLDCampSpec& Lineup = Roster.Lineup(Camp, Segment);
            Sites.Add({Lineup.CampId, Lineup.Tier, Lineup.AnchorCm});
        }
        if (Sites.IsEmpty()) { continue; }
        for (uint64 Seed = 1; Seed <= 48; ++Seed)
        {
            // A hotspot on one camp of the roster (the match draws its centres from the layout), or none.
            TArray<FVector> Hotspots;
            if (Seed % 4 != 0) { Hotspots.Add(Sites[int32((Seed * 7 + Segment) % uint64(Sites.Num()))].PositionCm); }
            LDCampActivation::FPlan Plan;
            LDCampActivation::Plan(Sites, CentreCm, Hotspots, Rules, Seed * 0x9E3779B97F4A7C15ull, Segment, Plan);
            ++Plans;
            Short += Plan.Count() == FMath::Min(Rules.ActiveCount, Sites.Num()) ? 0 : 1;
            Broken += Legal(Sites, Plan.Active, CentreCm, Hotspots, Rules) ? 0 : 1;
            if (!AnyCrowded(Sites, Plan.Active)) { continue; }
            ++Crowded;
            if (!HasUncrowdedAlternative(Sites, Plan.Active, CentreCm, Hotspots, Rules)) { continue; }
            ++Avoidable;
            if (FirstAvoidable.IsEmpty()) { FirstAvoidable = FString::Printf(TEXT("segment %u seed %llu"), uint32(Segment), Seed); }
        }
    }
    bool bGood = TestTrue(TEXT("The saved roster was planned"), Plans > 0);
    bGood &= TestEqual(TEXT("Every plan stands the approved active count"), Short, 0);
    bGood &= TestEqual(TEXT("Every plan keeps the quadrant floors, the High floor, quadrant coverage and the hotspot spread rule"), Broken, 0);
    bGood &= TestEqual(FString::Printf(TEXT("No plan stands a crowding pair while an uncrowded alternative within the rules exists (first: %s)"),
        *FirstAvoidable), Avoidable, 0);
    AddInfo(FString::Printf(TEXT("Saved roster: %d of %d plans keep a crowding pair with no single-swap alternative within the rules."),
        Crowded - Avoidable, Plans));
    return bGood;
}

#endif
