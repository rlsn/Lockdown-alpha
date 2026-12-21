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

// View culling: a point counts as in view within ViewMarginCm of the camera's frustum (perspective or orthographic, any
// orientation); without a local view nothing is culled; a long band crossing the view is in view though both its ends are out.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDImpactViewCullingTest, "Lockdown.Rules.ImpactFxViewCulling",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDImpactViewCullingTest::RunTest(const FString& Parameters)
{
    using namespace LDImpactFx;
    // Looking along +X with a 90 degree horizontal view at 2:1: at 1000 cm the view is 1000 cm either side and 500 cm up and down.
    const FViewVolume Ahead = MakeViewVolume(FVector::ZeroVector, FRotator::ZeroRotator, 90.f, 2.);
    bool bGood = TestTrue(TEXT("A valid view"), Ahead.bValid);
    bGood &= TestTrue(TEXT("The centre of the view is in it"), InView(Ahead, FVector(1000., 0., 0.)));
    bGood &= TestTrue(TEXT("400 cm past the side edge is inside the 450 cm margin"), InView(Ahead, FVector(1000., 1400., 0.)));
    bGood &= TestFalse(TEXT("700 cm past the side edge is out"), InView(Ahead, FVector(1000., -1700., 0.)));
    bGood &= TestTrue(TEXT("300 cm over the top edge is in"), InView(Ahead, FVector(1000., 0., 800.)));
    bGood &= TestFalse(TEXT("600 cm under the bottom edge is out"), InView(Ahead, FVector(1000., 0., -1100.)));
    bGood &= TestTrue(TEXT("Just behind the eye is still within the margin"), InView(Ahead, FVector(-400., 0., 0.)));
    bGood &= TestFalse(TEXT("Farther behind the eye is out"), InView(Ahead, FVector(-500., 0., 0.)));
    bGood &= TestFalse(TEXT("A zero margin keeps only the frustum itself"), InView(Ahead, FVector(1000., 1100., 0.), 0.));

    // Top-down, as L_Demo's camera: 2000 cm over the floor looking straight down; screen up is world +X.
    const FViewVolume Down = MakeViewVolume(FVector(0., 0., 2000.), FRotator(-90., 0., 0.), 90.f, 2.);
    bGood &= TestTrue(TEXT("Top-down: the floor under the camera is in view"), InView(Down, FVector::ZeroVector));
    bGood &= TestTrue(TEXT("Top-down: 1900 cm to the side of a 2000 cm half width is in"), InView(Down, FVector(0., 1900., 0.)));
    bGood &= TestTrue(TEXT("Top-down: 400 cm past the 1000 cm top edge is in"), InView(Down, FVector(1400., 0., 0.)));
    bGood &= TestFalse(TEXT("Top-down: 700 cm past the top edge is out"), InView(Down, FVector(1700., 0., 0.)));

    const FViewVolume Ortho = MakeViewVolume(FVector::ZeroVector, FRotator::ZeroRotator, 90.f, 2., true, 2000.f);
    bGood &= TestTrue(TEXT("Orthographic: the half width plus the margin is in at any depth"), InView(Ortho, FVector(50000., 1400., 0.)));
    bGood &= TestFalse(TEXT("Orthographic: past it is out"), InView(Ortho, FVector(10., 1500., 0.)));

    bGood &= TestTrue(TEXT("No local view culls nothing"), InView(FViewVolume(), FVector(-1.e6, 0., 0.)));
    bGood &= TestFalse(TEXT("A degenerate camera gives no view"), MakeViewVolume(FVector::ZeroVector, FRotator::ZeroRotator, 90.f, 0.).bValid
        || MakeViewVolume(FVector::ZeroVector, FRotator::ZeroRotator, 0.f, 2.).bValid);

    bGood &= TestTrue(TEXT("A band crossing the view with both ends out is in view"),
        !InView(Ahead, FVector(1000., -5000., 0.)) && !InView(Ahead, FVector(1000., 5000., 0.))
        && SpanInView(Ahead, FVector(1000., -5000., 0.), FVector(1000., 5000., 0.), 0.));
    bGood &= TestFalse(TEXT("A band wholly beside the view is out"), SpanInView(Ahead, FVector(1000., 3000., 0.), FVector(1000., 6000., 0.), 0.));
    bGood &= TestTrue(TEXT("Its own width brings a wide band's edge into view"), SpanInView(Ahead, FVector(1000., 3000., 0.), FVector(1000., 6000., 0.), 2000.));

    using EEvent = LDSliceVfx::EBodyEvent;
    bGood &= TestTrue(TEXT("Instant reaction and hit bursts cull out of view"), CullsOutOfView(EEvent::Shatter) && CullsOutOfView(EEvent::FogFeet)
        && CullsOutOfView(EEvent::Critical) && CullsOutOfView(EEvent::SkillProjectileImpact));
    bGood &= TestTrue(TEXT("Lasting zones and the own player's events always play"), !CullsOutOfView(EEvent::Overload) && !CullsOutOfView(EEvent::MethaneFeet)
        && !CullsOutOfView(EEvent::MeltHail) && !CullsOutOfView(EEvent::FreezeIce) && !CullsOutOfView(EEvent::PlayerSpawn) && !CullsOutOfView(EEvent::PlayerDash));
    return bGood;
}

// Hero focus: in view, the own body and the HeroFluidOthers nearest others wear the original fluid burn/rot; a further one the
// light layer until a slot frees; an incumbent keeps its slot against a newcomer less than HeroStickCm nearer.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDImpactHeroFocusTest, "Lockdown.Rules.ImpactFxHeroFocus",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDImpactHeroFocusTest::RunTest(const FString& Parameters)
{
    using namespace LDImpactFx;
    const auto Make = [](double Distance, bool bHero = false, bool bOwn = false, bool bInView = true)
    {
        FHeroCandidate Made;
        Made.Distance = Distance;
        Made.bHero = bHero;
        Made.bOwn = bOwn;
        Made.bInView = bInView;
        return Made;
    };
    // The own body farthest, a nearest one out of view, then six others in view.
    const TArray<FHeroCandidate> Crowd = {Make(5000., false, true), Make(50., false, false, false), Make(600.), Make(100.), Make(500.),
        Make(200.), Make(300.), Make(400.)};
    const TArray<bool> Shown = HeroFluidShown(Crowd);
    bool bGood = TestTrue(TEXT("The own body wears the original however far"), Shown[0]);
    bGood &= TestFalse(TEXT("A body out of view takes no slot"), Shown[1]);
    bGood &= TestTrue(TEXT("The four nearest others in view wear the original"), Shown[3] && Shown[5] && Shown[6] && Shown[7]);
    bGood &= TestTrue(TEXT("The fifth and sixth wear the light layer"), !Shown[2] && !Shown[4]);
    int32 Others = 0;
    for (int32 Index = 1; Index < Shown.Num(); ++Index) { Others += Shown[Index] ? 1 : 0; }
    bGood &= TestEqual(TEXT("Never more than HeroFluidOthers others"), Others, HeroFluidOthers);

    // An incumbent 500 cm away keeps its slot against a newcomer 200 cm nearer, not against one 350 cm nearer.
    const TArray<bool> Kept = HeroFluidShown({Make(100.), Make(110.), Make(120.), Make(500., true), Make(300.)});
    bGood &= TestTrue(TEXT("A newcomer less than HeroStickCm nearer does not take an incumbent's slot"), Kept[3] && !Kept[4]);
    const TArray<bool> Taken = HeroFluidShown({Make(100.), Make(110.), Make(120.), Make(500., true), Make(150.)});
    bGood &= TestTrue(TEXT("A clearly nearer newcomer takes it"), !Taken[3] && Taken[4]);
    const TArray<bool> Freed = HeroFluidShown({Make(110.), Make(120.), Make(500., true), Make(300.)});
    bGood &= TestTrue(TEXT("When a slot frees, the waiting body is upgraded at once"), Freed[0] && Freed[1] && Freed[2] && Freed[3]);
    bGood &= TestFalse(TEXT("The own body out of view parks too"), HeroFluidShown({Make(0., true, true, false)})[0]);
    return bGood;
}

// Reaction bursts: only a true duplicate (the same reaction's same part within 150 cm and 80 ms) merges; the safety cap sits far
// above a real flood and, when reached, ends an ordinary out-of-view burst, then the farthest, then the oldest.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDImpactReactionDedupeTest, "Lockdown.Rules.ImpactFxReactionDedupe",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDImpactReactionDedupeTest::RunTest(const FString& Parameters)
{
    using namespace LDImpactFx;
    const auto Make = [](uint8 Reaction, uint8 Part, const FVector& At, double StartedAt, double DistanceSq = 0., bool bPriority = false, bool bInView = true)
    {
        FReactionBurst Made;
        Made.Reaction = Reaction;
        Made.Part = Part;
        Made.At = At;
        Made.StartedAt = StartedAt;
        Made.DistanceSq = DistanceSq;
        Made.bPriority = bPriority;
        Made.bInView = bInView;
        return Made;
    };
    const TArray<FReactionBurst> One = {Make(3, 22, FVector::ZeroVector, 10.)};
    bool bGood = TestEqual(TEXT("The same reaction's part 140 cm away 70 ms later is the live burst"),
        FindDuplicateBurst(One, Make(3, 22, FVector(140., 0., 0.), 10.07)), 0);
    bGood &= TestEqual(TEXT("160 cm away is a burst of its own"), FindDuplicateBurst(One, Make(3, 22, FVector(0., 160., 0.), 10.)), int32(INDEX_NONE));
    bGood &= TestEqual(TEXT("90 ms later is a burst of its own"), FindDuplicateBurst(One, Make(3, 22, FVector(10., 0., 0.), 10.09)), int32(INDEX_NONE));
    bGood &= TestEqual(TEXT("Another part of the same occurrence (fog's torso) shows with it"),
        FindDuplicateBurst(One, Make(3, 23, FVector(0., 0., 110.), 10.)), int32(INDEX_NONE));
    bGood &= TestEqual(TEXT("Another reaction at the same spot shows"), FindDuplicateBurst(One, Make(4, 22, FVector::ZeroVector, 10.)), int32(INDEX_NONE));

    TArray<FReactionBurst> Few;
    for (int32 Index = 0; Index < MaxReactionBursts - 1; ++Index) { Few.Add(Make(uint8(Index), 0, FVector(1000. * Index, 0., 0.), 1., 1.)); }
    bGood &= TestEqual(TEXT("Under the cap nothing ends"), PickReactionDrop(Few, Make(99, 0, FVector::ZeroVector, 2., 1.e9)), int32(INDEX_NONE));

    // A full cap of ordinary bursts in view: index 7 farthest, 9 and 11 tie as second farthest (11 the older).
    TArray<FReactionBurst> Full;
    for (int32 Index = 0; Index < MaxReactionBursts; ++Index)
    {
        const double Distance = Index == 7 ? 900. : Index == 9 || Index == 11 ? 800. : 10. + Index;
        Full.Add(Make(uint8(Index), 0, FVector(1000. * Index, 0., 0.), Index == 11 ? 0.5 : 1. + Index, Distance));
    }
    bGood &= TestEqual(TEXT("Over the cap the farthest goes"), PickReactionDrop(Full, Make(99, 0, FVector::ZeroVector, 50., 5.)), 7);
    Full[7].DistanceSq = 1.;
    bGood &= TestEqual(TEXT("Between equally far ones the oldest goes"), PickReactionDrop(Full, Make(99, 0, FVector::ZeroVector, 50., 5.)), 11);
    Full[20].bInView = false;
    bGood &= TestEqual(TEXT("An out-of-view one goes before any in view, however near"), PickReactionDrop(Full, Make(99, 0, FVector::ZeroVector, 50., 5.)), 20);
    Full[20].bInView = true;
    bGood &= TestEqual(TEXT("A new ordinary burst farther than every live one is the one not shown"),
        PickReactionDrop(Full, Make(99, 0, FVector::ZeroVector, 50., 1.e9)), Full.Num());
    const int32 ForOwn = PickReactionDrop(Full, Make(99, 0, FVector::ZeroVector, 50., 1.e9, true));
    bGood &= TestTrue(TEXT("A priority burst shows however far, an ordinary one ending for it"), ForOwn >= 0 && ForOwn < Full.Num() && !Full[ForOwn].bPriority);
    for (FReactionBurst& Burst : Full) { Burst.bPriority = true; }
    bGood &= TestEqual(TEXT("A full cap of priority bursts keeps them over a near ordinary one"),
        PickReactionDrop(Full, Make(99, 0, FVector::ZeroVector, 50., 1.)), Full.Num());

    // The playtest flood (t=1088-1096 s): about 20 reaction bursts a second on distinct bodies 200 cm apart, each alive 1.5 s.
    // Every one is a real burst: none merges and the safety cap never has to end one.
    TArray<FReactionBurst> Alive;
    int32 Merged = 0, Dropped = 0, Most = 0;
    for (int32 Tick = 0; Tick < 160; ++Tick)
    {
        const double Now = .05 * Tick;
        Alive.RemoveAll([Now](const FReactionBurst& Burst) { return Now - Burst.StartedAt > 1.5; });
        const FReactionBurst Arrived = Make(uint8(Tick % 3), 0, FVector(200. * double(Tick % 12), 0., 0.), Now, 1.);
        if (FindDuplicateBurst(Alive, Arrived) != INDEX_NONE) { ++Merged; continue; }
        if (PickReactionDrop(Alive, Arrived) != INDEX_NONE) { ++Dropped; }
        Alive.Add(Arrived);
        Most = FMath::Max(Most, Alive.Num());
    }
    bGood &= TestTrue(TEXT("The flood shows every distinct burst in full, under the cap"), Merged == 0 && Dropped == 0 && Most < MaxReactionBursts);
    // A true duplicate flood: one body's same reaction reported by three sources in one frame shows once.
    const TArray<FReactionBurst> Shown = {Make(5, 12, FVector(0., 0., 0.), 3.)};
    bGood &= TestTrue(TEXT("Same-frame duplicates within 150 cm merge"),
        FindDuplicateBurst(Shown, Make(5, 12, FVector(30., 40., 0.), 3.)) == 0 && FindDuplicateBurst(Shown, Make(5, 12, FVector(-100., 0., 50.), 3.016)) == 0);
    return bGood;
}

// 特效灯光上限: at most MaxEffectLights effect systems light the scene, the own body's first, then the nearest; a lit one keeps
// its light against a newcomer less than HeroStickCm nearer.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDEffectLightBudgetTest, "Lockdown.Rules.PerfCache.EffectLightBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDEffectLightBudgetTest::RunTest(const FString&)
{
    using namespace LDImpactFx;
    TArray<FLightCandidate> Many;
    for (int32 Index = 0; Index < 12; ++Index) { Many.Add({false, false, 1000. - 50. * Index}); }
    Many[0].bOwn = true;
    const TArray<bool> Shown = EffectLightsShown(Many);
    int32 Count = 0;
    for (const bool bShown : Shown) { Count += bShown ? 1 : 0; }
    TestEqual(TEXT("Never more than MaxEffectLights lights"), Count, MaxEffectLights);
    TestTrue(TEXT("The own body's effect is lit although it is the farthest"), Shown[0]);
    TestTrue(TEXT("Then the nearest"), Shown[11] && Shown[10] && Shown[9] && Shown[8] && !Shown[7]);
    TArray<FLightCandidate> Sticky{{false, true, 500.}, {false, false, 400.}};
    TArray<FLightCandidate> Five;
    for (int32 Index = 0; Index < MaxEffectLights - 1; ++Index) { Five.Add({false, true, 10.}); }
    Five.Append(Sticky);
    const TArray<bool> Kept = EffectLightsShown(Five);
    TestTrue(TEXT("A lit light keeps its slot against a slightly nearer newcomer"), Kept[MaxEffectLights - 1] && !Kept[MaxEffectLights]);
    TestEqual(TEXT("Nothing to light: nothing lit"), EffectLightsShown({}).Num(), 0);
    return true;
}
#endif
