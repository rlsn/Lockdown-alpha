#include "UI/LDHUD.h"
#include "Character/LDImpactFx.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
// P3-F 工坊动静缓存拆离: the build page's model key (ULDWorkshop::Rebuild compares the stats it is presented with) moves with
// the live shield only while the pick page shows; a closed page keeps the shield of its last refresh and catches up by
// revision on opening.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDWorkshopStatsGateTest, "Lockdown.Rules.HUDWorkshopStatsGate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDWorkshopStatsGateTest::RunTest(const FString& Parameters)
{
    LDHUD::FCardStats Live;
    Live.Level = 5;
    Live.ADP2 = 1200;
    Live.CurrentShieldP2 = int64(3000);
    FLDWorkshopStatsGate Gate;
    const LDHUD::FCardStats First = Gate.Gate(Live, false);
    bool bGood = TestTrue(TEXT("The first sample reaches the page as it is, even closed"), First == Live && !Gate.IsStale());
    bool bSteady = true;
    for (const int64 Shield : {int64(2500), int64(1800), int64(0), int64(4200)})
    {
        Live.CurrentShieldP2 = Shield;
        bSteady &= Gate.Gate(Live, false) == First;
    }
    bGood &= TestTrue(TEXT("Shield ticks leave a closed page's model key unchanged (no batch CraftPreview rebuild)"),
        bSteady && Gate.IsStale());
    Live.CurrentShieldP2.Reset();
    bGood &= TestTrue(TEXT("Losing the body while closed moves nothing either"), Gate.Gate(Live, false) == First);
    Live.Level = 6;
    const LDHUD::FCardStats Leveled = Gate.Gate(Live, false);
    bGood &= TestTrue(TEXT("A static change still reaches a closed page, with the shield of its last refresh"),
        Leveled.Level == 6 && Leveled.CurrentShieldP2 == First.CurrentShieldP2);
    Live.CurrentShieldP2 = int64(4200);
    const uint64 Behind = Gate.GetShownRevision();
    const LDHUD::FCardStats Opened = Gate.Gate(Live, true);
    bGood &= TestTrue(TEXT("Opening refreshes the page to the live shield by revision"), Opened == Live && !Gate.IsStale()
        && Gate.GetShownRevision() > Behind && Gate.GetShownRevision() == Gate.GetLiveRevision());
    Live.CurrentShieldP2 = int64(3900);
    bGood &= TestTrue(TEXT("An open page follows every shield change"), Gate.Gate(Live, true) == Live);
    const uint64 Kept = Gate.GetShownRevision();
    bGood &= TestTrue(TEXT("An unchanged shield moves no revision"), Gate.Gate(Live, true) == Live
        && Gate.GetShownRevision() == Kept && Gate.GetLiveRevision() == Kept);
    bGood &= TestTrue(TEXT("Closing with an unchanged shield keeps the page current"), Gate.Gate(Live, false) == Live && !Gate.IsStale());
    return bGood;
}

// P3-F: lasting ground interiors share the MaxBursts pool: at most MaxGroundDecor show (the own first, then the nearest),
// a shown one is a kept pool entry the short effects make room around, and the per-kind caps never count it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDImpactGroundBudgetTest, "Lockdown.Rules.ImpactFxGroundBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDImpactGroundBudgetTest::RunTest(const FString& Parameters)
{
    using namespace LDImpactFx;
    TArray<FGroundDecorCandidate> Grounds;
    for (int32 Index = 0; Index < 20; ++Index) { Grounds.Add({false, double(20 - Index)}); }
    // The own body's two states lie farthest from the view.
    Grounds[0].bOwn = true;
    Grounds[1].bOwn = true;
    const TArray<bool> Shown = GroundDecorShown(Grounds);
    int32 Count = 0;
    bool bNearest = true;
    for (int32 Index = 2; Index < Grounds.Num(); ++Index)
    {
        Count += Shown[Index] ? 1 : 0;
        // Others by distance: index 19 is nearest; the MaxGroundDecor - 2 nearest of them keep their interior.
        bNearest &= Shown[Index] == (Index >= Grounds.Num() - (MaxGroundDecor - 2));
    }
    bool bGood = TestTrue(TEXT("The own states keep their interior first, however far"), Shown[0] && Shown[1]);
    bGood &= TestTrue(TEXT("The rest of the room goes to the nearest others; the farther ones pause hidden"),
        bNearest && Count + 2 == MaxGroundDecor);
    TArray<FGroundDecorCandidate> Few = {{false, 5.}, {false, 1.}};
    const TArray<bool> All = GroundDecorShown(Few);
    bGood &= TestTrue(TEXT("Under the cap every interior shows"), All.Num() == 2 && All[0] && All[1]);

    // A full pool: MaxGroundDecor shown interiors (kept, kind Count) and short hits past the whole cap.
    TArray<FBudgetEntry> Pool;
    for (int32 Index = 0; Index < MaxGroundDecor; ++Index) { Pool.Add({EBudget::Count, Index == 0, true}); }
    for (int32 Index = 0; Index < MaxBursts; ++Index) { Pool.Add({EBudget::Hit, Index % 4 == 0, false}); }
    bool bGroundsStay = true;
    for (;;)
    {
        const int32 Pick = PickEviction(Pool, EBudget::Count, MaxBursts - 1);
        if (Pick == INDEX_NONE) { break; }
        bGroundsStay &= Pool[Pick].Budget != EBudget::Count;
        Pool.RemoveAt(Pick);
    }
    bGood &= TestTrue(TEXT("Making room never evicts a shown ground interior, and the pool fits its cap with them in it"),
        bGroundsStay && Pool.Num() == MaxBursts - 1
        && Pool.FilterByPredicate([](const FBudgetEntry& Entry) { return Entry.Budget == EBudget::Count; }).Num() == MaxGroundDecor);
    TArray<FBudgetEntry> Hits;
    for (int32 Index = 0; Index < MaxGroundDecor; ++Index) { Hits.Add({EBudget::Count, false, true}); }
    for (int32 Index = 0; Index < BudgetCap[int32(EBudget::Hit)]; ++Index) { Hits.Add({EBudget::Hit, false, false}); }
    bGood &= TestEqual(TEXT("The hit cap counts hits only, never the ground interiors"),
        PickEviction(Hits, EBudget::Hit, BudgetCap[int32(EBudget::Hit)]), int32(INDEX_NONE));
    bGood &= TestTrue(TEXT("The ground interiors fit inside the pool beside every short effect kind's own cap"),
        MaxGroundDecor > 0 && MaxGroundDecor < MaxBursts);
    return bGood;
}
#endif
