#include "World/LDCampActivation.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Misc/AutomationTest.h"
#include "World/LDFieldMarkers.h"
#include "LDTestApprovedFixture.h"

// Playtest 0.17.0 (e04 and h07 72.7 cm apart, both standing, the west empty): the hungry rotation spreads its camps. No two
// active camps of a segment crowd each other (LDCampActivation::Crowds) when the roster allows it, and the draw outside the
// hotspot share fills districts and quadrants that have no active camp yet.
namespace LDCampActivationTests
{
// 32 sites 1500 cm apart on an 8 x 4 grid round the origin, each holding two camps 74 cm apart (the playtest's crowded
// pair); per quadrant 8 sites: two Upper+Elite, two High+High and four Mid+Low.
TArray<LDCampActivation::FCamp> PairedSites()
{
    const ELDDemoCampTier SiteTiers[8][2] = {{ELDDemoCampTier::Upper, ELDDemoCampTier::Elite}, {ELDDemoCampTier::Upper, ELDDemoCampTier::Elite},
        {ELDDemoCampTier::High, ELDDemoCampTier::High}, {ELDDemoCampTier::High, ELDDemoCampTier::High},
        {ELDDemoCampTier::Mid, ELDDemoCampTier::Low}, {ELDDemoCampTier::Mid, ELDDemoCampTier::Low},
        {ELDDemoCampTier::Mid, ELDDemoCampTier::Low}, {ELDDemoCampTier::Mid, ELDDemoCampTier::Low}};
    TArray<LDCampActivation::FCamp> Out;
    for (int32 Column = 0; Column < 8; ++Column)
    {
        for (int32 Row = 0; Row < 4; ++Row)
        {
            const FVector Site((Column - 3.5) * 1500., (Row - 1.5) * 1500., 0.);
            const int32 Kind = (Column % 4) * 2 + Row % 2;
            Out.Add({FName(*FString::Printf(TEXT("s%d%d_a"), Column, Row)), SiteTiers[Kind][0], Site});
            Out.Add({FName(*FString::Printf(TEXT("s%d%d_b"), Column, Row)), SiteTiers[Kind][1], Site + FVector(50., 55., 0.)});
        }
    }
    return Out;
}

bool AnyCrowded(TConstArrayView<LDCampActivation::FCamp> Camps, const LDCampActivation::FPlan& Plan)
{
    for (int32 A = 0; A < Camps.Num(); ++A)
    {
        for (int32 B = A + 1; B < Camps.Num(); ++B)
        {
            if (Plan.Active[A] && Plan.Active[B] && LDCampActivation::Crowds(Camps[A].PositionCm, Camps[B].PositionCm)) { return true; }
        }
    }
    return false;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDCampActivationSpreadTest, "Lockdown.Rules.Economy.CampActivationSpread",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDCampActivationSpreadTest::RunTest(const FString& Parameters)
{
    using namespace LDCampActivationTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    const LDCampActivation::FRules Rules = LDCampActivation::RulesOf(Catalog->Get().Parameters);
    bool bGood = TestTrue(TEXT("The crowding line is 900 cm on one floor"),
        LDCampActivation::Crowds(FVector(0, 0, 0), FVector(899, 0, 0)) && !LDCampActivation::Crowds(FVector(0, 0, 0), FVector(900, 0, 0))
        && !LDCampActivation::Crowds(FVector(0, 0, 0), FVector(100, 0, LDCampActivation::SameFloorCm)));

    // Every seed, segment and hotspot: 32 stand, one per site (never the crowded pair), every quadrant keeps its floors and
    // every district and quadrant with camps keeps an active camp.
    const TArray<LDCampActivation::FCamp> Camps = PairedSites();
    int32 Crowded = 0, Short = 0, Floorless = 0, Uncovered = 0;
    for (uint64 Seed = 1; Seed <= 64; ++Seed)
    {
        for (uint8 Segment = 0; Segment < 3; ++Segment)
        {
            const FVector Hotspots[] = {FVector((int32(Seed % 7) - 3) * 1500., (int32(Seed % 3) - 1) * 1500., 0.)};
            LDCampActivation::FPlan Plan;
            LDCampActivation::Plan(Camps, FVector::ZeroVector, Hotspots, Rules, Seed * 0x9E3779B97F4A7C15ull, Segment, Plan);
            Short += Plan.Count() == 32 ? 0 : 1;
            Crowded += AnyCrowded(Camps, Plan) ? 1 : 0;
            int32 High = 0;
            for (int32 Index = 0; Index < Camps.Num(); ++Index) { High += Plan.Active[Index] && Camps[Index].Tier == ELDDemoCampTier::High ? 1 : 0; }
            bool bFloors = High >= Rules.MinHigh;
            for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
            {
                int32 Upper = 0, Low = 0, Mid = 0;
                for (int32 Index = 0; Index < Camps.Num(); ++Index)
                {
                    if (!Plan.Active[Index] || LDFieldMarkers::Quadrant(Camps[Index].PositionCm, FVector::ZeroVector) != Quadrant) { continue; }
                    Upper += LDCampActivation::IsUpper(Camps[Index].Tier) ? 1 : 0;
                    Low += Camps[Index].Tier == ELDDemoCampTier::Low ? 1 : 0;
                    Mid += Camps[Index].Tier == ELDDemoCampTier::Mid ? 1 : 0;
                }
                bFloors &= Upper >= Rules.QuadrantUpper && Low >= 1 && Mid >= 1 && Low + Mid >= Rules.QuadrantLower;
            }
            Floorless += bFloors ? 0 : 1;
            // Districts: the 4 x 4 cut of the camps' plan extent; each holds sites here, so each keeps an active camp.
            TSet<int32> Districts;
            for (int32 Index = 0; Index < Camps.Num(); ++Index)
            {
                if (!Plan.Active[Index]) { continue; }
                const FVector& At = Camps[Index].PositionCm;
                Districts.Add(FMath::Clamp(int32((At.X + 5250.) / 10550. * 4.), 0, 3) * 4 + FMath::Clamp(int32((At.Y + 2250.) / 4555. * 4.), 0, 3));
            }
            Uncovered += Districts.Num() == 16 ? 0 : 1;
        }
    }
    bGood &= TestEqual(TEXT("Every plan stands 32 camps"), Short, 0);
    bGood &= TestEqual(TEXT("No plan stands two camps that crowd each other (the roster allows it: one per site)"), Crowded, 0);
    bGood &= TestEqual(TEXT("Every plan keeps the quadrant floors and the High floor"), Floorless, 0);
    bGood &= TestEqual(TEXT("Every district with camps keeps an active camp"), Uncovered, 0);

    // The draw outside the hotspot share fills empty districts first: a hot eastern cluster and four lone camps in four
    // other districts. With 8 active and half of them hot, the other four are exactly the lone camps, whatever the seed.
    TArray<LDCampActivation::FCamp> Sparse;
    for (const double X : {4200., 5400., 6600., 7800.})
    {
        for (const double Y : {200., 800., 1400.})
        {
            Sparse.Add({FName(*FString::Printf(TEXT("east_%d_%d"), int32(X), int32(Y))), ELDDemoCampTier::Low, FVector(X, Y, 0.)});
        }
    }
    const FVector Lone[] = {FVector(-7500., -3500., 0.), FVector(-7500., 3500., 0.), FVector(-2500., -3500., 0.), FVector(2500., 3500., 0.)};
    const int32 LoneCount = int32(UE_ARRAY_COUNT(Lone));
    for (int32 Index = 0; Index < LoneCount; ++Index)
    {
        Sparse.Add({FName(*FString::Printf(TEXT("lone_%d"), Index)), ELDDemoCampTier::Low, Lone[Index]});
    }
    LDCampActivation::FRules Spread;
    Spread.ActiveCount = 8;
    Spread.HotspotShareBp = 5000;
    const FVector EastHot[] = {FVector(6000., 800., 0.)};
    int32 Missed = 0, SparseCrowded = 0, QuadrantsMissed = 0;
    for (uint64 Seed = 1; Seed <= 64; ++Seed)
    {
        LDCampActivation::FPlan Plan;
        LDCampActivation::Plan(Sparse, FVector::ZeroVector, EastHot, Spread, Seed * 0x2545F4914F6CDD1Dull, uint8(Seed % 3), Plan);
        bool bAll = Plan.Count() == 8 && Plan.HotspotCount == 4;
        for (int32 Index = 0; Index < LoneCount; ++Index) { bAll &= Plan.Active[Sparse.Num() - LoneCount + Index]; }
        Missed += bAll ? 0 : 1;
        SparseCrowded += AnyCrowded(Sparse, Plan) ? 1 : 0;
        for (int32 Quadrant = 0; Quadrant < 4; ++Quadrant)
        {
            bool bHas = false, bStands = false;
            for (int32 Index = 0; Index < Sparse.Num(); ++Index)
            {
                if (LDFieldMarkers::Quadrant(Sparse[Index].PositionCm, FVector::ZeroVector) != Quadrant) { continue; }
                bHas = true;
                bStands |= Plan.Active[Index];
            }
            QuadrantsMissed += bHas && !bStands ? 1 : 0;
        }
    }
    bGood &= TestEqual(TEXT("The non-hotspot draw stands every lone camp of an empty district"), Missed, 0);
    bGood &= TestEqual(TEXT("and every quadrant with camps keeps one, none crowded"), QuadrantsMissed + SparseCrowded, 0);
    return bGood;
}

#endif
