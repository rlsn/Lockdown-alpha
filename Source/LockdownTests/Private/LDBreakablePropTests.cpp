#include "World/LDBreakableProp.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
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
    TestTrue(TEXT("Second distinct hit accepted"),Vehicle->AcceptDamage(FGuid::NewGuid()));
    TestFalse(TEXT("Second hit leaves the vehicle intact"),Vehicle->IsBroken());
    TestTrue(TEXT("Third distinct hit accepted"),Vehicle->AcceptDamage(FGuid::NewGuid()));
    TestTrue(TEXT("Third hit breaks the vehicle"),Vehicle->IsBroken());
    TestFalse(TEXT("Debris has no collision"),Vehicle->Solid->IsQueryCollisionEnabled());
    TestFalse(TEXT("Damage cannot restart a broken prop's timer"), Vehicle->AcceptDamage(FGuid::NewGuid()));
    TestFalse(TEXT("Twenty seconds retain debris through the fade"),Vehicle->RestoreIfReady(20.0));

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
    TestNotNull(TEXT("The hydrant puddle is a project Niagara asset"), LoadObject<UNiagaraSystem>(nullptr,
        TEXT("/Game/Lockdown/Art/VFX/Niagara/Effects/NS_消防栓_破坏水渍.NS_消防栓_破坏水渍")));
    // This fixture tests the authority clock and component lifetime without a Niagara simulation scene.
    Hydrant->WaterJet = NewObject<UNiagaraComponent>(Hydrant);
    Hydrant->Puddle = NewObject<UNiagaraComponent>(Hydrant);
    Hydrant->UpdateDebris(4.9);
    TestTrue(TEXT("Hydrant retains its fountain until five seconds"),Hydrant->WaterJet != nullptr);
    Hydrant->UpdateDebris(5.0);
    TestTrue(TEXT("At five seconds only the water stain and shards remain"),!Hydrant->WaterJet && Hydrant->Puddle);
    Hydrant->UpdateDebris(20.2);
    TestEqual(TEXT("Fragments remain during the fade"),Hydrant->Fragments.Num(),5);
    Hydrant->UpdateDebris(20.7);
    TestTrue(TEXT("Fade completion releases the fragments and water stain"),Hydrant->Fragments.IsEmpty() && !Hydrant->Puddle);
    return !HasAnyErrors();
}
#endif
