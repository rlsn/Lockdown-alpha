#include "World/LDBreakableProp.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Region/LDMapGeometry.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBreakablePropReviewTest, "Lockdown.Rules.BreakableProps.AuthorityAndAssets",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBreakablePropReviewTest::RunTest(const FString& Parameters)
{
    struct FExpected { const TCHAR* Name; int32 Hits; ELDBreakableFinish Finish=ELDBreakableFinish::Debris; };
    const FExpected Expected[] = {
        {TEXT("MenuBoard"),1}, {TEXT("FoldingTable"),1}, {TEXT("FoldingChair"),1}, {TEXT("TerracottaPot"),1},
        {TEXT("FlowerRack"),1}, {TEXT("WoodStool"),1}, {TEXT("Hydrant"),2,ELDBreakableFinish::Hydrant}, {TEXT("PromoSign"),1},
        {TEXT("WoodCrate"),1}, {TEXT("ClosedWoodCrate"),1}, {TEXT("BeachUmbrella"),2}, {TEXT("FoldingLounger"),1},
        {TEXT("PlasticCooler"),1}, {TEXT("RoadSign"),1}, {TEXT("CafeSet"),2}, {TEXT("HeritageLamp"),2}, {TEXT("ShoulderWheel"),2},
        {TEXT("ParallelBars"),2}, {TEXT("Planter"),2}, {TEXT("Sedan_Wine"),3,ELDBreakableFinish::Vehicle},
        {TEXT("Sedan_Jade"),3,ELDBreakableFinish::Vehicle}, {TEXT("Sedan_Slate"),3,ELDBreakableFinish::Vehicle},
        {TEXT("Van_Ivory"),3,ELDBreakableFinish::Vehicle}, {TEXT("Van_Marine"),3,ELDBreakableFinish::Vehicle},
        {TEXT("Van_Rust"),3,ELDBreakableFinish::Vehicle}
    };
    TArray<UClass*> Classes;
    for (const FExpected& Entry : Expected)
    {
        const FString Name = FString(TEXT("BP_LD_Breakable_")) + Entry.Name;
        UClass* Class = LoadClass<ALDBreakableProp>(nullptr,
            *FString::Printf(TEXT("/Game/Lockdown/Art/BreakableProps/Blueprints/%s.%s_C"), *Name, *Name));
        if (!TestNotNull(Name,Class)) { continue; }
        Classes.Add(Class);
        const auto* Default = Class->GetDefaultObject<ALDBreakableProp>();
        TestEqual(Name+TEXT(" durability"), Default->HitsToBreak, Entry.Hits);
        TestEqual(Name+TEXT(" finish"), Default->Finish, Entry.Finish);
        TestTrue(Name+TEXT(" intact mesh and collision bounds"), Default->Intact->GetStaticMesh()
            && Default->Solid->GetUnscaledBoxExtent().GetMin()>0.);
        TestEqual(Name+TEXT(" fragments"), Default->FragmentMeshes.Num(), Entry.Hits==3 ? 7 : 5);
    }
    if (Classes.Num()!=UE_ARRAY_COUNT(Expected)) { return false; }

    const auto Values=UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&Values);
    if (!TestNotNull(TEXT("Breakable physics world"),World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };

    ALDBreakableProp* Vehicle=World->SpawnActor<ALDBreakableProp>(Classes.Last());
    Vehicle->ConfigureCollision();
    TestTrue(TEXT("Intact van blocks gameplay traces"),Vehicle->StopsShots());
    TestEqual(TEXT("Intact van supplies its LDVision blocker"),Vehicle->Solid->GetCollisionResponseToChannel(ECC_GameTraceChannel2),ECR_Block);
    const FGuid Hit=FGuid::NewGuid();
    TestTrue(TEXT("The first damage event is accepted"), Vehicle->AcceptDamage(Hit));
    TestFalse(TEXT("A second delivery from the same damage event is ignored"),Vehicle->AcceptDamage(Hit));
    TestEqual(TEXT("A van still needs two further hits"),Vehicle->HitsRemaining(),2);
    const FGuid Striker=FGuid::NewGuid();
    TestTrue(TEXT("Second distinct hit accepted"),Vehicle->AcceptDamage(FGuid::NewGuid(),false,Striker));
    TestFalse(TEXT("Second hit leaves the vehicle intact"),Vehicle->IsBroken());
    TestTrue(TEXT("Third distinct hit accepted"),Vehicle->AcceptDamage(FGuid::NewGuid()));
    TestTrue(TEXT("Third hit breaks the vehicle"),Vehicle->IsBroken());
    TestEqual(TEXT("An unowned last hit leaves the break credited to the last contender who struck it"),Vehicle->Breaker(),Striker);
    TestFalse(TEXT("Debris has no collision"),Vehicle->Solid->IsQueryCollisionEnabled());
    TestFalse(TEXT("Damage cannot restart a broken prop's timer"), Vehicle->AcceptDamage(FGuid::NewGuid()));
    // P4-D: the debris clears after 2.5 s, but a broken prop still stands again only after its twenty seconds and the fade.
    TestFalse(TEXT("A broken prop stays down through twenty seconds and the fade"),Vehicle->RestoreIfReady(20.0));

    auto* Occupant=World->SpawnActor<AActor>();
    auto* Body=NewObject<UBoxComponent>(Occupant);
    Occupant->SetRootComponent(Body);
    Body->InitBoxExtent(FVector(18.));
    Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Body->SetCollisionObjectType(ECC_Pawn);
    Body->SetCollisionResponseToAllChannels(ECR_Block);
    Body->RegisterComponent();
    Body->SetWorldLocation(Vehicle->Solid->GetComponentLocation());
    TestFalse(TEXT("A body in the restoration volume defers restoration"),Vehicle->RestoreIfReady(21.));
    Body->SetWorldLocation(FVector(3000.,3000.,100.));
    TestTrue(TEXT("The cleared vehicle restores when its footprint is vacant"),Vehicle->RestoreIfReady(21.));
    TestEqual(TEXT("Vehicle restores full durability"),Vehicle->HitsRemaining(),3);
    TestFalse(TEXT("Late delivery from the previous life cannot take another hit"), Vehicle->AcceptDamage(Hit));
    TestTrue(TEXT("Restored chassis blocks again"),Vehicle->Solid->IsQueryCollisionEnabled());

    ALDBreakableProp* Hydrant=World->SpawnActor<ALDBreakableProp>(Classes[6]);
    Hydrant->AcceptDamage(FGuid::NewGuid());
    Hydrant->AcceptDamage(FGuid::NewGuid());
    Hydrant->MakeDebris(0.);
    TestNotNull(TEXT("The hydrant fountain is a project Niagara asset"), LoadObject<UNiagaraSystem>(nullptr,
        TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_消防栓_喷水柱.NS_消防栓_喷水柱")));
    // This fixture tests the authority clock and component lifetime without a Niagara simulation scene.
    TestNotNull(TEXT("The hydrant puddle asset stays in the project (no longer spawned by the break, P4-D)"), LoadObject<UNiagaraSystem>(nullptr,
        TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_消防栓_破坏水渍.NS_消防栓_破坏水渍")));
    Hydrant->WaterJet = NewObject<UNiagaraComponent>(Hydrant);
    // P4-D: the 20 s fake stain is gone (a tactical hydrant lays the standard water ground). Phase 4R: the debris lives 2.5 s
    // in all, its 0.65 s fade included (the fade starts at 1.85 s).
    Hydrant->UpdateDebris(1.8);
    TestEqual(TEXT("Fragments stand before their fade starts at 1.85 seconds"),Hydrant->Fragments.Num(),5);
    Hydrant->UpdateDebris(2.2);
    TestEqual(TEXT("Fragments remain during the fade"),Hydrant->Fragments.Num(),5);
    Hydrant->UpdateDebris(2.5);
    TestTrue(TEXT("At two and a half seconds, the fade included, the fragments are released and the fountain still sprays"),
        Hydrant->Fragments.IsEmpty() && Hydrant->WaterJet);
    Hydrant->UpdateDebris(3.2);
    TestTrue(TEXT("Fade completion releases the fragments, the fountain still sprays"),Hydrant->Fragments.IsEmpty() && Hydrant->WaterJet);
    Hydrant->UpdateDebris(4.9);
    TestTrue(TEXT("Hydrant retains its fountain until five seconds"),Hydrant->WaterJet != nullptr);
    Hydrant->UpdateDebris(5.0);
    TestTrue(TEXT("At five seconds the fountain ends"),!Hydrant->WaterJet);
    return !HasAnyErrors();
}

// P4-D street props: the tactic of each prop kind (a soda cooler by its mesh), a forced break (a push through it,
// demolition) is marked for the settlement and happens once, demolition of a prop whose clearance is unknown or inside the gate
// only counts a hit (pure debris), and the clearance gate's deck width tells a narrow bridge (two drops, a thin rail too) from a
// wide deck or a street between walls, and the objective distances from the semantic anchors.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBreakablePropTacticsTest, "Lockdown.Rules.BreakableProps.TacticsAndClearance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDBreakablePropTacticsTest::RunTest(const FString& Parameters)
{
    const auto Load = [this](const TCHAR* Name) -> UClass*
    {
        const FString Asset = FString(TEXT("BP_LD_Breakable_")) + Name;
        UClass* Class = LoadClass<ALDBreakableProp>(nullptr,
            *FString::Printf(TEXT("/Game/Lockdown/Art/BreakableProps/Blueprints/%s.%s_C"), *Asset, *Asset));
        TestNotNull(Asset, Class);
        return Class;
    };
    UClass* HydrantClass = Load(TEXT("Hydrant"));
    UClass* VanClass = Load(TEXT("Van_Rust"));
    UClass* CoolerClass = Load(TEXT("PlasticCooler"));
    UClass* ChairClass = Load(TEXT("FoldingChair"));
    if (!HydrantClass || !VanClass || !CoolerClass || !ChairClass) { return false; }
    TestTrue(TEXT("A hydrant waters, a vehicle overloads, a soda cooler ices, a chair is debris"),
        HydrantClass->GetDefaultObject<ALDBreakableProp>()->Tactic() == ELDPropTactic::Hydrant
        && VanClass->GetDefaultObject<ALDBreakableProp>()->Tactic() == ELDPropTactic::Overload
        && CoolerClass->GetDefaultObject<ALDBreakableProp>()->Tactic() == ELDPropTactic::Cooler
        && ChairClass->GetDefaultObject<ALDBreakableProp>()->Tactic() == ELDPropTactic::None);

    const auto Values=UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
        .CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
    UWorld* World=UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&Values);
    if (!TestNotNull(TEXT("Breakable physics world"),World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); };

    ALDBreakableProp* Cooler = World->SpawnActor<ALDBreakableProp>(CoolerClass, FVector(0, 0, 0), FRotator::ZeroRotator);
    TestTrue(TEXT("A forced break breaks a fragile prop at once"), Cooler->BreakByForce() && Cooler->IsBroken());
    TestTrue(TEXT("The forced mark is read once by the settlement"), Cooler->TakeForcedBreak() && !Cooler->TakeForcedBreak());
    TestFalse(TEXT("A broken prop cannot be forced again"), Cooler->BreakByForce());
    ALDBreakableProp* Van = World->SpawnActor<ALDBreakableProp>(VanClass, FVector(3000, 0, 0), FRotator::ZeroRotator);
    TestTrue(TEXT("Demolition of a prop without a known clearance counts one hit only"),
        Van->AcceptDamage(FGuid::NewGuid(), true) && !Van->IsBroken() && Van->HitsRemaining() == 2 && !Van->IsTacticalHere());
    Van->AcceptDamage(FGuid::NewGuid());
    TestTrue(TEXT("An ordinary last hit is no forced break"), Van->AcceptDamage(FGuid::NewGuid()) && Van->IsBroken() && !Van->TakeForcedBreak());
    TestTrue(TEXT("Pure debris arms no overload ring"), Van->State.OverloadAt < 0. && !Van->HasOrb());

    // Native static boxes in the empty physics world (nothing under them is a drop).
    const auto Slab = [World](const FVector& Centre, const FVector& HalfSize)
    {
        AActor* Owner = World->SpawnActor<AActor>();
        auto* Box = NewObject<UBoxComponent>(Owner);
        Owner->SetRootComponent(Box);
        Box->InitBoxExtent(HalfSize);
        Box->SetCollisionObjectType(ECC_WorldStatic);
        Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Box->SetCollisionResponseToAllChannels(ECR_Block);
        Box->RegisterComponent();
        Box->SetWorldLocation(Centre);
    };
    // A 400 cm deck over a drop, a 700 cm one, a 400 cm deck with thin rails and a 400 cm street between thick walls.
    Slab(FVector(10000, 0, -10), FVector(1000, 200, 10));
    Slab(FVector(20000, 0, -10), FVector(1000, 350, 10));
    Slab(FVector(30000, 0, -10), FVector(1000, 200, 10));
    Slab(FVector(30000, 195, 50), FVector(1000, 5, 50));
    Slab(FVector(30000, -195, 50), FVector(1000, 5, 50));
    Slab(FVector(40000, 0, -10), FVector(1200, 1200, 10));
    Slab(FVector(40000, 300, 150), FVector(1000, 100, 150));
    Slab(FVector(40000, -300, 150), FVector(1000, 100, 150));
    const double Narrow = LDPropClearance::DeckWidthCm(*World, FVector(10000, 0, 0), 500.);
    TestTrue(FString::Printf(TEXT("A 400 cm deck between two drops is a narrow bridge (%.0f cm)"), Narrow), Narrow > 360. && Narrow < 460.);
    TestEqual(TEXT("A 700 cm deck is no narrow bridge"), LDPropClearance::DeckWidthCm(*World, FVector(20000, 0, 0), 500.), -1.);
    const double Railed = LDPropClearance::DeckWidthCm(*World, FVector(30000, 0, 0), 500.);
    TestTrue(FString::Printf(TEXT("A thin rail with a drop behind it is a deck edge (%.0f cm)"), Railed), Railed > 340. && Railed < 460.);
    TestEqual(TEXT("A street between thick walls is no bridge"), LDPropClearance::DeckWidthCm(*World, FVector(40000, 0, 0), 500.), -1.);
    // Phase 4R boundary (limit 500 cm, below it is narrow): a support edge found between two 20 cm samples is bisected to 2 cm and
    // kept at its supported end, then read off the deck's side face, so a 4.8 m or 4.9 m deck between two drops is narrow (never
    // read 5 m wide) and a 5.0 m or 5.1 m one is not: a deck exactly 500 cm wide reads 500 cm, and the limit itself is clear.
    // The foot stands off the deck's centre line so no sample lands on an edge.
    struct FDeckCase { double WidthCm; bool bNarrow; };
    const FDeckCase Decks[] = {{480., true}, {490., true}, {500., false}, {510., false}};
    for (int32 Index = 0; Index < int32(UE_ARRAY_COUNT(Decks)); ++Index)
    {
        const FDeckCase& Case = Decks[Index];
        const double X = 50000. + 10000. * Index;
        Slab(FVector(X, 0, -10), FVector(1000, Case.WidthCm * .5, 10));
        const double Read = LDPropClearance::DeckWidthCm(*World, FVector(X, 3, 0), 500.);
        if (Case.bNarrow)
        {
            TestTrue(FString::Printf(TEXT("A %.0f cm deck between two drops is a narrow bridge, read %.1f cm (within %.0f cm, never wider)"),
                Case.WidthCm, Read, 2. * LDPropClearance::EdgePrecisionCm),
                Read > 0. && Read <= Case.WidthCm + .1 && Read >= Case.WidthCm - 2. * LDPropClearance::EdgePrecisionCm);
        }
        else
        {
            TestEqual(FString::Printf(TEXT("A %.0f cm deck between two drops is no narrow bridge"), Case.WidthCm), Read, -1.);
        }
    }

    // The objective distances come from the semantic anchors only.
    FLDDemoWorldGeometry Geometry;
    const auto Anchor = [&Geometry](const TCHAR* Id, ELDDemoWorldAnchorKind Kind, int64 X)
    {
        FLDDemoWorldAnchor& Added = Geometry.Anchors.AddDefaulted_GetRef();
        Added.Id = Id;
        Added.Kind = Kind;
        Added.PositionCm.X = {X, 1};
        Added.PositionCm.Y = {0, 1};
        Added.PositionCm.Z = {0, 1};
    };
    Anchor(TEXT("capture"), ELDDemoWorldAnchorKind::Capture, -60000);
    Anchor(TEXT("final_delivery_0"), ELDDemoWorldAnchorKind::FinalDelivery, -50000);
    FLDDemoPropParameters Terms;
    Terms.CaptureClearCm = {900, 1};
    Terms.DeliveryClearCm = {600, 1};
    Terms.BridgeClearWidthCm = {500, 1};
    const FLDPropClearance NearCapture = LDPropClearance::Judge(*World, Geometry, FVector(-60850, 0, 0), Terms);
    const FLDPropClearance NearGate = LDPropClearance::Judge(*World, Geometry, FVector(-50550, 0, 0), Terms);
    const FLDPropClearance Clear = LDPropClearance::Judge(*World, Geometry, FVector(-55000, 0, 0), Terms);
    const FLDPropClearance OnBridge = LDPropClearance::Judge(*World, Geometry, FVector(10000, 0, 0), Terms);
    TestTrue(TEXT("Within 900 cm of the capture flagpole a prop is pure debris"), NearCapture.bNearCapture && NearCapture.Degrades()
        && FMath::IsNearlyEqual(NearCapture.CaptureCm, 850.));
    TestTrue(TEXT("Within 600 cm of a final delivery gate a prop is pure debris"), NearGate.bNearDelivery && !NearGate.bNearCapture
        && NearGate.Degrades());
    TestFalse(TEXT("Clear of both objectives and off any bridge a prop keeps its tactic"), Clear.Degrades());
    TestTrue(TEXT("On a narrow bridge a prop is pure debris"), OnBridge.bNarrowBridge && OnBridge.Degrades());
    return !HasAnyErrors();
}
#endif

