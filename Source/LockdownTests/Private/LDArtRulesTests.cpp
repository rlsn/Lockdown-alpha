#include "Art/LDArtCatalog.h"
#include "Art/LDArtPlacement.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Character/LDCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Development/LDDemoContentIds.h"
#include "Framework/LDDemoEntry.h"
#include "Region/LDMapDefinition.h"
#include "Engine/Engine.h"
#include "Engine/OverlapResult.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
    const TCHAR* const ArtRoot = TEXT("/Game/Lockdown/Art/");

    const ULDArtCatalog* ArtLoadCatalog(FAutomationTestBase& Test)
    {
        const auto* Catalog = LoadObject<ULDArtCatalog>(nullptr, ULDArtCatalog::AssetPath);
        Test.TestNotNull(TEXT("The Demo art catalog asset exists"), Catalog);
        return Catalog;
    }

    ULDArtCatalog* ArtCopy(const ULDArtCatalog& Source)
    {
        return DuplicateObject<ULDArtCatalog>(&Source, GetTransientPackage());
    }

    // A broken catalog must fail to resolve with an error that names what is wrong.
    void ArtExpectRejected(FAutomationTestBase& Test, const ULDArtCatalog& Catalog, const FString& What, const FString& Mention)
    {
        FLDArtResolved Resolved;
        FString Error;
        const bool bResolved = Catalog.Resolve(Resolved, Error);
        Test.TestFalse(What, bResolved);
        Test.TestTrue(What + TEXT(" is reported by name: ") + Error, !bResolved && Error.Contains(Mention));
    }

    void ArtExpectMisplaced(FAutomationTestBase& Test, const ULDArtCatalog& Catalog, const FString& What, const FString& Mention)
    {
        FString Error;
        const bool bPlaced = LDArt::CheckPlacementsAgainstDemoWorld(Catalog, Error);
        Test.TestFalse(What, bPlaced);
        Test.TestTrue(What + TEXT(" is reported by name: ") + Error, !bPlaced && Error.Contains(Mention));
    }

    // The spawn nearest the outer wall in the saved Demo world, and a spot on its wall walkway 150 cm from the wall at
    // the spawn's floor height: a wall-base prop there keeps to the wall but crowds that spawn's ring.
    bool ArtSpawnByWall(FAutomationTestBase& Test, FString& Id, FVector& Spot)
    {
        TSharedPtr<const FLDDemoContentSnapshot> Content;
        TSharedPtr<const FLDDemoWorldGeometry> World;
        FString Error;
        const auto* Definition = LoadObject<ULDMapDefinition>(nullptr, *(FString(LDDemoEntry::WorldDefinition) + TEXT(".DA_DemoWorld")));
        FVector Min = FVector::ZeroVector, Max = FVector::ZeroVector;
        const bool bRead = LDDemoEntry::LoadRuntimeContent(Content, Error) && Content
            && Definition && Definition->Read(*Content, World, Error) && World && World->Surfaces.Num() == 1
            && World->Surfaces[0].MinCm.ToVector(Min, Error) && World->Surfaces[0].MaxCm.ToVector(Max, Error);
        if (!Test.TestTrue(TEXT("The saved Demo world is readable: ") + Error, bRead)) { return false; }
        double Best = TNumericLimits<double>::Max();
        for (const FLDDemoWorldAnchor& Anchor : World->Anchors)
        {
            FVector Foot;
            if (Anchor.Kind != ELDDemoWorldAnchorKind::Spawn || !Anchor.PositionCm.ToVector(Foot, Error)) { continue; }
            const double Gaps[] = {Foot.X - Min.X, Max.X - Foot.X, Foot.Y - Min.Y, Max.Y - Foot.Y};
            for (int32 Side = 0; Side < 4; ++Side)
            {
                if (Gaps[Side] >= Best) { continue; }
                Best = Gaps[Side];
                Id = Anchor.Id;
                Spot = Foot;
                const double Wall = Side == 0 ? Min.X + 150 : Side == 1 ? Max.X - 150 : Side == 2 ? Min.Y + 150 : Max.Y - 150;
                (Side < 2 ? Spot.X : Spot.Y) = Wall;
            }
        }
        return Test.TestFalse(TEXT("The saved Demo world has a spawn"), Id.IsEmpty());
    }

    // A copy that places at least one decoration (the saved map may tag none), for the decoration refusals.
    ULDArtCatalog* ArtSeeded(const ULDArtCatalog& Source)
    {
        ULDArtCatalog* Copy = ArtCopy(Source);
        if (Copy->Decorations.IsEmpty() && !Copy->Props.IsEmpty())
        {
            FLDArtDecoration& Row = Copy->Decorations.AddDefaulted_GetRef();
            Row.Prop = Copy->Props[0].Id;
            Row.Zone = ELDArtZone::Outside;
            Row.Transform = FTransform::Identity;
        }
        return Copy;
    }

    int32 ArtFindDecoration(const ULDArtCatalog& Catalog, ELDArtZone Zone)
    {
        return Catalog.Decorations.IndexOfByPredicate([Zone](const FLDArtDecoration& Decoration) { return Decoration.Zone == Zone; });
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDArtCatalogTest, "Lockdown.Rules.ArtCatalog", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDArtCatalogTest::RunTest(const FString& Parameters)
{
    const ULDArtCatalog* Source = ArtLoadCatalog(*this);
    if (!Source || !TestTrue(TEXT("The catalog has at least two bodies and a prop to mutate"), Source->Characters.Num() >= 2 && !Source->Props.IsEmpty()))
    {
        return false;
    }
    FLDArtResolved Resolved;
    FString Error;
    TestTrue(TEXT("A complete copy resolves: ") + Error, ArtCopy(*Source)->Resolve(Resolved, Error));
    const int32 Attack = int32(ELDArtAnim::Attack), Hit = int32(ELDArtAnim::Hit), Idle = int32(ELDArtAnim::Idle);

    ULDArtCatalog* Copy = ArtCopy(*Source); Copy->Seats.Pop();
    ArtExpectRejected(*this, *Copy, TEXT("A missing seat look is an error"), TEXT("seat looks"));
    Copy = ArtCopy(*Source); Copy->Seats.Swap(0, 1);
    ArtExpectRejected(*this, *Copy, TEXT("Seat looks out of seat order are an error"), TEXT("Seat look 0"));
    Copy = ArtCopy(*Source); Copy->Seats[3].Character = TEXT("nobody");
    ArtExpectRejected(*this, *Copy, TEXT("A seat look naming no catalog character is an error"), TEXT("nobody"));
    Copy = ArtCopy(*Source); Copy->Monsters.Pop();
    ArtExpectRejected(*this, *Copy, TEXT("A missing monster look is an error"), TEXT("monster looks"));
    Copy = ArtCopy(*Source); Copy->Monsters[0].Character = Copy->Seats[0].Character;
    ArtExpectRejected(*this, *Copy, TEXT("A camp tier wearing a contender body is an error"), TEXT("also a contender body"));
    Copy = ArtCopy(*Source); Copy->Monsters[1].Character = Copy->Monsters[0].Character;
    ArtExpectRejected(*this, *Copy, TEXT("Two camp tiers sharing one body is an error"), TEXT("same body"));
    Copy = ArtCopy(*Source); Copy->Characters[1].Id = Copy->Characters[0].Id;
    ArtExpectRejected(*this, *Copy, TEXT("A duplicate character id is an error"), TEXT("unique lowercase id"));
    Copy = ArtCopy(*Source); Copy->Characters[0].Mesh = nullptr;
    ArtExpectRejected(*this, *Copy, TEXT("A body without mesh is an error"), TEXT("no skeletal mesh"));
    Copy = ArtCopy(*Source); Copy->Characters[0].HeightCm = 95.f;
    ArtExpectRejected(*this, *Copy, TEXT("A child-sized body is an error"), TEXT("adult"));
    Copy = ArtCopy(*Source); Copy->Characters[0].TintSlots = { TEXT("NoSuchSlot") };
    ArtExpectRejected(*this, *Copy, TEXT("A tint slot outside the mesh is an error"), TEXT("NoSuchSlot"));
    Copy = ArtCopy(*Source); Copy->Characters[0].HandBone = TEXT("NoSuchBone");
    ArtExpectRejected(*this, *Copy, TEXT("A hand bone outside the skeleton is an error"), TEXT("NoSuchBone"));
    Copy = ArtCopy(*Source); Copy->Characters[0].Animations.RemoveAt(Attack);
    ArtExpectRejected(*this, *Copy, TEXT("A missing Attack clip is an error"), TEXT("expected Attack"));
    Copy = ArtCopy(*Source); Copy->Characters[0].Animations.SetNum(int32(ELDArtAnim::Death));
    ArtExpectRejected(*this, *Copy, TEXT("A missing Death clip is an error"), TEXT("clips"));
    Copy = ArtCopy(*Source); Copy->Characters[0].Animations[Attack].Sequence = nullptr;
    ArtExpectRejected(*this, *Copy, TEXT("A clip without sequence is an error"), TEXT("Attack clip has no animation"));
    Copy = ArtCopy(*Source); Copy->Characters[0].Animations[Attack].ImpactSec = 0.f;
    ArtExpectRejected(*this, *Copy, TEXT("An attack without impact time is an error"), TEXT("impact"));
    Copy = ArtCopy(*Source); Copy->Characters[0].Animations[Hit].PlayRate = .1f;
    ArtExpectRejected(*this, *Copy, TEXT("A hit flinch longer than 0.3 s is an error"), TEXT("0.3"));
    Copy = ArtCopy(*Source); Copy->Characters[0].Animations[Idle].bLoop = false;
    ArtExpectRejected(*this, *Copy, TEXT("A non-looping Idle is an error"), TEXT("must loop"));
    Copy = ArtCopy(*Source); Copy->Characters[0].Animations[Idle].SourceClip.Reset();
    ArtExpectRejected(*this, *Copy, TEXT("A clip without provenance is an error"), TEXT("source clip"));
    if (Source->Characters[0].Mesh->GetSkeleton() != Source->Characters[1].Mesh->GetSkeleton())
    {
        Copy = ArtCopy(*Source); Copy->Characters[0].Animations[Idle].Sequence = Source->Characters[1].Animations[Idle].Sequence;
        ArtExpectRejected(*this, *Copy, TEXT("A clip of another skeleton is an error"), TEXT("mesh skeleton"));
    }
    // Worn parts (the Boss's ladle and cape): one mesh each, a real socket for a rigid part, the body skeleton for a
    // skinned one, and some identity tint on the body or its parts.
    const int32 Wearer = Source->Characters.IndexOfByPredicate([](const FLDArtCharacter& Body)
    {
        return Body.Attachments.ContainsByPredicate([](const FLDArtAttachment& Part) { return Part.StaticMesh != nullptr; })
            && Body.Attachments.ContainsByPredicate([](const FLDArtAttachment& Part) { return Part.SkinnedMesh != nullptr; });
    });
    const int32 Stranger = Source->Characters.IndexOfByPredicate([&](const FLDArtCharacter& Body)
    {
        return Wearer != INDEX_NONE && Body.Mesh && Body.Mesh->GetSkeleton() != Source->Characters[Wearer].Mesh->GetSkeleton();
    });
    if (TestTrue(TEXT("A body wears a rigid and a skinned part, and another body has its own skeleton"), Wearer != INDEX_NONE && Stranger != INDEX_NONE))
    {
        const auto PartOf = [](ULDArtCatalog& Catalog, int32 Body, bool bSkinned) -> FLDArtAttachment&
        {
            return *Catalog.Characters[Body].Attachments.FindByPredicate([bSkinned](const FLDArtAttachment& Part) { return (Part.SkinnedMesh != nullptr) == bSkinned; });
        };
        Copy = ArtCopy(*Source); PartOf(*Copy, Wearer, false).Socket = TEXT("NoSuchSocket");
        ArtExpectRejected(*this, *Copy, TEXT("A rigid part on a missing socket is an error"), TEXT("NoSuchSocket"));
        Copy = ArtCopy(*Source); PartOf(*Copy, Wearer, false).SkinnedMesh = Source->Characters[Wearer].Mesh;
        ArtExpectRejected(*this, *Copy, TEXT("A part with two meshes is an error"), TEXT("exactly one"));
        Copy = ArtCopy(*Source); PartOf(*Copy, Wearer, true).SkinnedMesh = Source->Characters[Stranger].Mesh;
        ArtExpectRejected(*this, *Copy, TEXT("A skinned part of another skeleton is an error"), TEXT("body skeleton"));
        Copy = ArtCopy(*Source); PartOf(*Copy, Wearer, true).TintSlots = { TEXT("NoSuchPartSlot") };
        ArtExpectRejected(*this, *Copy, TEXT("A part tint slot outside the part is an error"), TEXT("NoSuchPartSlot"));
        Copy = ArtCopy(*Source); Copy->Characters[Wearer].TintSlots.Reset();
        for (FLDArtAttachment& Part : Copy->Characters[Wearer].Attachments) { Part.TintSlots.Reset(); }
        ArtExpectRejected(*this, *Copy, TEXT("A body with no tint on itself or its parts is an error"), TEXT("no identity tint"));
        Copy = ArtCopy(*Source); Copy->Characters[Wearer].Attachments.Add(FLDArtAttachment(Source->Characters[Wearer].Attachments[0]));
        ArtExpectRejected(*this, *Copy, TEXT("Two parts with one id are an error"), TEXT("two parts"));
    }
    Copy = ArtCopy(*Source); Copy->Props[0].Mesh = nullptr;
    ArtExpectRejected(*this, *Copy, TEXT("A prop without mesh is an error"), TEXT("no static mesh"));
    Copy = ArtSeeded(*Source); Copy->Decorations[0].Prop = TEXT("nothing");
    ArtExpectRejected(*this, *Copy, TEXT("A decoration of an unknown prop is an error"), TEXT("unknown prop"));
    Copy = ArtSeeded(*Source); Copy->Decorations[0].Transform.SetScale3D(FVector::ZeroVector);
    ArtExpectRejected(*this, *Copy, TEXT("A degenerate decoration transform is an error"), TEXT("unusable transform"));
    Copy = ArtSeeded(*Source); Copy->Decorations[0].Zone = ELDArtZone::Count;
    ArtExpectRejected(*this, *Copy, TEXT("A decoration without zone is an error"), TEXT("zone"));
    {
        // The saved map's art may be all its author's own actors: an empty decoration index resolves.
        Copy = ArtCopy(*Source); Copy->Decorations.Reset(); Copy->HiddenBlockers.Reset();
        FLDArtResolved Bare; FString BareError;
        TestTrue(TEXT("A catalog without decorations resolves: ") + BareError, Copy->Resolve(Bare, BareError));
    }
    Copy = ArtCopy(*Source);
    FLDArtProp& Unplaced = Copy->Props.AddDefaulted_GetRef();
    Unplaced.Id = TEXT("unplaced_prop");
    Unplaced.Mesh = Source->Props[0].Mesh;
    FLDArtResolved Stocked; FString StockError;
    TestTrue(TEXT("Licensed prop definitions may be stocked without current placements"), Copy->Resolve(Stocked, StockError));
    // #97: a blocker's look names its block, only that zone names one, a block is drawn once, and the crate exists.
    // Checked on the saved map's tagged visuals when it has these (today its art is all the author's own actors).
    const int32 Drawn = ArtFindDecoration(*Source, ELDArtZone::Blocker), Other = ArtFindDecoration(*Source, ELDArtZone::Outside);
    if (Drawn != INDEX_NONE && Other != INDEX_NONE)
    {
        Copy = ArtCopy(*Source); Copy->Decorations[Drawn].Blocker.Reset();
        ArtExpectRejected(*this, *Copy, TEXT("A blocker-zone prop naming no block is an error"), TEXT("exactly when"));
        Copy = ArtCopy(*Source); Copy->Decorations[Other].Blocker = Source->Decorations[Drawn].Blocker;
        ArtExpectRejected(*this, *Copy, TEXT("An outside prop naming a block is an error"), TEXT("exactly when"));
        Copy = ArtCopy(*Source); Copy->Decorations.Add(Source->Decorations[Drawn]);
        ArtExpectRejected(*this, *Copy, TEXT("Two props drawing one block are an error"), TEXT("same world blocker"));
        Copy = ArtCopy(*Source); Copy->HiddenBlockers.Add(Source->Decorations[Drawn].Blocker);
        ArtExpectRejected(*this, *Copy, TEXT("Hiding a block a prop already draws is an error"), TEXT("already drawn"));
    }
    Copy = ArtCopy(*Source); Copy->AirdropProp = TEXT("nothing");
    ArtExpectRejected(*this, *Copy, TEXT("An airdrop crate that is no catalog prop is an error"), TEXT("airdrop crate"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDArtCatalogAssetTest, "Lockdown.Rules.ArtCatalogAsset", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDArtCatalogAssetTest::RunTest(const FString& Parameters)
{
    const ULDArtCatalog* Catalog = ArtLoadCatalog(*this);
    if (!Catalog) { return false; }
    FLDArtResolved Art;
    FString Error;
    if (!TestTrue(TEXT("The imported Demo art catalog resolves: ") + Error, Catalog->Resolve(Art, Error))) { return false; }
    const FLDArtCharacter* Contender = Art.ForSeat(0);
    const FLDArtCharacter* Dean = Art.ForMonster(uint8(ELDDemoMonsterId::MonsterDean));
    TestTrue(TEXT("Every seat and the Boss resolve; unknown ids do not"), Contender && Dean && !Art.ForSeat(LDArt::SeatCount)
        && !Art.ForMonster(0) && !Art.ForMonster(255));
    // Camp tiers read by body and height: every species of a tier shares its tier's height, which rises tier by tier to the Boss.
    const TArray<TArray<ELDDemoMonsterId>> TierSpecies = {
        {ELDDemoMonsterId::MonsterScavenger, ELDDemoMonsterId::MonsterPromoter, ELDDemoMonsterId::MonsterCourier},
        {ELDDemoMonsterId::MonsterRider, ELDDemoMonsterId::MonsterDebtRunner, ELDDemoMonsterId::MonsterTout},
        {ELDDemoMonsterId::MonsterGuardian, ELDDemoMonsterId::MonsterAgent, ELDDemoMonsterId::MonsterGuard},
        {ELDDemoMonsterId::MonsterCook, ELDDemoMonsterId::MonsterDumper, ELDDemoMonsterId::MonsterFumigator},
        {ELDDemoMonsterId::MonsterAdvisor, ELDDemoMonsterId::MonsterAuditor, ELDDemoMonsterId::MonsterClient},
        {ELDDemoMonsterId::MonsterDirector, ELDDemoMonsterId::MonsterFinalClient, ELDDemoMonsterId::MonsterProperty}};
    float Below = 0.f;
    for (int32 Tier = 0; Tier < TierSpecies.Num(); ++Tier)
    {
        const FLDArtCharacter* First = Art.ForMonster(uint8(TierSpecies[Tier][0]));
        for (const ELDDemoMonsterId Id : TierSpecies[Tier])
        {
            const FLDArtCharacter* Body = Art.ForMonster(uint8(Id));
            TestTrue(FString::Printf(TEXT("Species %d resolves to a body of its tier's height"), int32(Id)),
                Body && First && Body->HeightCm == First->HeightCm && Body != Contender && Body != Dean);
        }
        TestTrue(FString::Printf(TEXT("Camp tier %d stands taller than the tier below (%.0f > %.0f cm)"), Tier, First ? First->HeightCm : 0.f, Below),
            First && First->HeightCm > Below);
        Below = First ? First->HeightCm : Below;
        if (Tier == 2)
        {
            TestTrue(TEXT("The High tier stands taller than every contender"), First && Contender && First->HeightCm > Contender->HeightCm);
        }
    }
    TestTrue(TEXT("D26: the Boss is its own body, taller than every camp tier"), Dean && Dean->HeightCm > Below);
    const float HalfHeight = GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
    for (const FLDArtCharacter& Body : Catalog->Characters)
    {
        TestTrue(TEXT("Body asset lives in the art folder: ") + Body.Id, Body.Mesh->GetPathName().StartsWith(ArtRoot));
        // Display alignment with the body capsule: feet on the capsule bottom, the measured height as declared.
        const FBox Bounds = Body.Mesh->GetImportedBounds().GetBox().TransformBy(Body.MeshTransform);
        TestTrue(FString::Printf(TEXT("%s feet stand on the capsule bottom (%.1f cm)"), *Body.Id, Bounds.Min.Z),
            FMath::IsNearlyEqual(Bounds.Min.Z, -HalfHeight, 4.));
        TestTrue(FString::Printf(TEXT("%s displayed height %.1f cm matches its declared %.1f cm"), *Body.Id, Bounds.Max.Z - Bounds.Min.Z, Body.HeightCm),
            FMath::IsNearlyEqual(Bounds.Max.Z - Bounds.Min.Z, double(Body.HeightCm), Body.HeightCm * .03));
        for (const FSkeletalMaterial& Slot : Body.Mesh->GetMaterials())
        {
            FLinearColor Value;
            const UMaterial* Base = Slot.MaterialInterface ? Slot.MaterialInterface->GetMaterial() : nullptr;
            TestTrue(TEXT("Material and its master live in the art folder and expose the tint and flash: ") + Body.Id + TEXT(".") + Slot.MaterialSlotName.ToString(),
                Slot.MaterialInterface->GetPathName().StartsWith(ArtRoot) && Base && Base->GetPathName().StartsWith(ArtRoot)
                && Slot.MaterialInterface->GetVectorParameterValue(FHashedMaterialParameterInfo(ULDArtCatalog::TintParameter), Value)
                && Slot.MaterialInterface->GetVectorParameterValue(FHashedMaterialParameterInfo(ULDArtCatalog::FlashParameter), Value));
        }
        for (const FLDArtAnimation& Clip : Body.Animations)
        {
            TestTrue(TEXT("Clip lives in the art folder: ") + Body.Id + TEXT(" ") + LDArt::AnimId(Clip.State), Clip.Sequence->GetPathName().StartsWith(ArtRoot));
        }
        for (const FLDArtAttachment& Part : Body.Attachments)
        {
            const UObject* PartMesh = Part.StaticMesh ? static_cast<const UObject*>(Part.StaticMesh) : static_cast<const UObject*>(Part.SkinnedMesh);
            TestTrue(TEXT("Worn part lives in the art folder: ") + Body.Id + TEXT(".") + Part.Id, PartMesh && PartMesh->GetPathName().StartsWith(ArtRoot));
            TArray<UMaterialInterface*> Materials;
            if (Part.StaticMesh) { for (const FStaticMaterial& Slot : Part.StaticMesh->GetStaticMaterials()) { Materials.Add(Slot.MaterialInterface); } }
            if (Part.SkinnedMesh) { for (const FSkeletalMaterial& Slot : Part.SkinnedMesh->GetMaterials()) { Materials.Add(Slot.MaterialInterface); } }
            for (const UMaterialInterface* Material : Materials)
            {
                FLinearColor Value;
                TestTrue(TEXT("Worn part material lives in the art folder and exposes the tint and flash: ") + Body.Id + TEXT(".") + Part.Id,
                    Material && Material->GetPathName().StartsWith(ArtRoot)
                    && Material->GetVectorParameterValue(FHashedMaterialParameterInfo(ULDArtCatalog::TintParameter), Value)
                    && Material->GetVectorParameterValue(FHashedMaterialParameterInfo(ULDArtCatalog::FlashParameter), Value));
            }
        }
    }
    TestTrue(TEXT("D26: the Boss wears its ladle and its cloth cape"), Dean && Dean->Attachments.ContainsByPredicate([](const FLDArtAttachment& Part) { return Part.StaticMesh != nullptr; })
        && Dean->Attachments.ContainsByPredicate([](const FLDArtAttachment& Part) { return Part.SkinnedMesh && Part.SkinnedMesh->GetMeshClothingAssets().Num() > 0; }));
    if (Contender)
    {
        TestTrue(FString::Printf(TEXT("Contenders read as adults of the 180 cm capsule (%.1f cm)"), Contender->HeightCm),
            Contender->HeightCm >= 160.f && Contender->HeightCm <= 2.f * HalfHeight);
    }
    for (const FLDArtProp& Prop : Catalog->Props)
    {
        TestTrue(TEXT("Prop lives in the art folder: ") + Prop.Id, Prop.Mesh->GetPathName().StartsWith(ArtRoot));
        for (const FStaticMaterial& Slot : Prop.Mesh->GetStaticMaterials())
        {
            float Fade = -1.f;
            TestTrue(TEXT("Prop material lives in the art folder: ") + Prop.Id, Slot.MaterialInterface && Slot.MaterialInterface->GetPathName().StartsWith(ArtRoot));
            TestEqual(TEXT("Only fadeable prop materials expose the fade parameter: ") + Prop.Id, Slot.MaterialInterface
                && Slot.MaterialInterface->GetScalarParameterValue(FHashedMaterialParameterInfo(ULDArtCatalog::FadeParameter), Fade), Prop.bFadeable);
        }
    }
    TestTrue(TEXT("The capture flagpole is the fadeable occluder"), Catalog->Props.ContainsByPredicate([](const FLDArtProp& Prop) { return Prop.Id == TEXT("flagpole") && Prop.bFadeable; }));
    TestTrue(TEXT("Every decoration respects its D02 placement zone: ") + Error, LDArt::CheckPlacementsAgainstDemoWorld(*Catalog, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDArtPhase5APropsTest, "Lockdown.Rules.ArtPhase5AProps", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDArtPhase5APropsTest::RunTest(const FString& Parameters)
{
    const ULDArtCatalog* Catalog = ArtLoadCatalog(*this);
    FLDArtResolved Art;
    FString Error;
    if (!Catalog || !TestTrue(TEXT("The Demo art catalog resolves"), Catalog->Resolve(Art, Error))) { return false; }
    // The approved display size of each Phase 5A prop (SourceData/ThirdParty/Blender/p5a_props.py): one measured extent in cm
    // (X, Y, Z or the largest), and whether it stands bottom-centred on its origin or is a projectile centred on it.
    enum class EExtent : uint8 { X, Y, Z, Max };
    struct FWant { const TCHAR* Id; EExtent Extent; double Cm; bool bGround; };
    const FWant Wants[] = {
        {TEXT("p5a_emblem_spraycan"), EExtent::Z, 48., true}, {TEXT("p5a_gate_turnstile"), EExtent::Z, 105.6, true},
        {TEXT("p5a_airdrop_bag"), EExtent::Y, 80., true}, {TEXT("p5a_locker_smart"), EExtent::Z, 210., true},
        {TEXT("p5a_cold_locker"), EExtent::Z, 155., true}, {TEXT("p5a_escort_case"), EExtent::Y, 88., true},
        {TEXT("p5a_escort_dock"), EExtent::Z, 105., true}, {TEXT("p5a_miniflag_banner"), EExtent::Z, 250., true},
        {TEXT("p5a_arena_fence"), EExtent::X, 240., true}, {TEXT("p5a_rest_dummy"), EExtent::Z, 175., true},
        {TEXT("p5a_thrown_sock"), EExtent::X, 42., false}, {TEXT("p5a_thrown_thermos"), EExtent::Max, 48., false},
        {TEXT("p5a_thrown_boba"), EExtent::Max, 36., false}, {TEXT("p5a_thrown_stool"), EExtent::Max, 50., false},
        {TEXT("p5a_thrown_chalk"), EExtent::X, 30., false},
    };
    for (const FWant& Want : Wants)
    {
        const FLDArtProp* Prop = Art.FindProp(Want.Id);
        if (!TestTrue(FString::Printf(TEXT("%s is a catalog prop with a mesh"), Want.Id), Prop && Prop->Mesh)) { continue; }
        TestTrue(FString::Printf(TEXT("%s lives in its prop folder"), Want.Id),
            Prop->Mesh->GetPathName().StartsWith(FString(ArtRoot) + TEXT("Props/") + Want.Id + TEXT("/")));
        const FBox Box = Prop->Mesh->GetBoundingBox();
        const FVector Size = Box.GetSize();
        const double Have = Want.Extent == EExtent::X ? Size.X : Want.Extent == EExtent::Y ? Size.Y : Want.Extent == EExtent::Z ? Size.Z : Size.GetMax();
        TestTrue(FString::Printf(TEXT("%s measures %.1f cm, approved %.1f cm"), Want.Id, Have, Want.Cm), FMath::Abs(Have - Want.Cm) <= .02 * Want.Cm);
        const FVector Centre = Box.GetCenter();
        TestTrue(FString::Printf(TEXT("%s is %s on its origin (box %s)"), Want.Id, Want.bGround ? TEXT("bottom-centred") : TEXT("centred"), *Box.ToString()),
            FMath::Abs(Centre.X) < 1. && FMath::Abs(Centre.Y) < 1. && FMath::Abs(Want.bGround ? Box.Min.Z : Centre.Z) < 1.);
    }
    TestTrue(TEXT("The airdrop stands as the Phase 5A delivery bag"), Art.AirdropCrate && Art.AirdropCrate->Id == TEXT("p5a_airdrop_bag"));
    const FLDArtProp* Fence = Art.FindProp(TEXT("p5a_arena_fence"));
    TestTrue(TEXT("The arena fence segment is 115 cm tall"), Fence && Fence->Mesh && FMath::Abs(Fence->Mesh->GetBoundingBox().GetSize().Z - 115.) <= 2.3);
    const FLDArtProp* Banner = Art.FindProp(TEXT("p5a_miniflag_banner"));
    TestTrue(TEXT("The mini-flag banner has its tintable BannerCloth slot"), Banner && Banner->Mesh
        && Banner->Mesh->GetStaticMaterials().ContainsByPredicate([](const FStaticMaterial& Slot) { return Slot.ImportedMaterialSlotName == TEXT("BannerCloth"); }));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDArtDecorationTest, "Lockdown.Rules.ArtDecorations", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDArtDecorationTest::RunTest(const FString& Parameters)
{
    const ULDArtCatalog* Catalog = ArtLoadCatalog(*this);
    FLDArtResolved Art;
    FString Error;
    if (!Catalog || !TestTrue(TEXT("The Demo art catalog resolves"), Catalog->Resolve(Art, Error))) { return false; }

    // Placement zones against the saved Demo world. The map's own tagged visuals are checked when it has them; the capture
    // landmark rule is checked on a flagpole centred on the world's capture anchor.
    TestTrue(TEXT("The saved map's decorations respect their zones: ") + Error, LDArt::CheckPlacementsAgainstDemoWorld(*Catalog, Error));
    {
        TSharedPtr<const FLDDemoContentSnapshot> Content;
        TSharedPtr<const FLDDemoWorldGeometry> World;
        const auto* Definition = LoadObject<ULDMapDefinition>(nullptr, *(FString(LDDemoEntry::WorldDefinition) + TEXT(".DA_DemoWorld")));
        const FLDArtProp* Flag = Catalog->Props.FindByPredicate([](const FLDArtProp& Prop) { return Prop.Id == TEXT("flagpole"); });
        FVector Foot = FVector::ZeroVector;
        const FLDDemoWorldAnchor* Anchor = nullptr;
        if (TestTrue(TEXT("The capture anchor and the flagpole prop are readable: ") + Error, LDDemoEntry::LoadRuntimeContent(Content, Error)
            && Content && Definition && Definition->Read(*Content, World, Error) && World && Flag && Flag->Mesh
            && (Anchor = World->Anchors.FindByPredicate([](const FLDDemoWorldAnchor& Row) { return Row.Kind == ELDDemoWorldAnchorKind::Capture; })) != nullptr
            && Anchor->PositionCm.ToVector(Foot, Error)))
        {
            ULDArtCatalog* Copy = ArtCopy(*Catalog);
            FLDArtDecoration& Pole = Copy->Decorations.AddDefaulted_GetRef();
            Pole.Prop = Flag->Id;
            Pole.Zone = ELDArtZone::Capture;
            const FVector Centre = Flag->Mesh->GetBoundingBox().GetCenter();
            Pole.Transform = FTransform(FQuat::Identity, FVector(Foot.X - Centre.X, Foot.Y - Centre.Y, Foot.Z));
            TestTrue(TEXT("A flagpole centred on the capture anchor is placed: ") + Error, LDArt::CheckPlacementsAgainstDemoWorld(*Copy, Error));
            Copy->Decorations.Last().Transform.AddToTranslation(FVector(250, 0, 0));
            ArtExpectMisplaced(*this, *Copy, TEXT("An off-centre capture landmark is rejected"), TEXT("centred"));
        }
    }
    const int32 WallBase = ArtFindDecoration(*Catalog, ELDArtZone::WallBase), Outside = ArtFindDecoration(*Catalog, ELDArtZone::Outside);
    if (WallBase != INDEX_NONE && Outside != INDEX_NONE)
    {
        ULDArtCatalog* Copy = ArtCopy(*Catalog);
        Copy->Decorations[WallBase].Transform.SetLocation(FVector(0, -400, 0));
        ArtExpectMisplaced(*this, *Copy, TEXT("A low prop in the middle of the floor is rejected"), TEXT("outer wall"));
        Copy = ArtCopy(*Catalog);
        Copy->Decorations[WallBase].Transform.SetScale3D(Copy->Decorations[WallBase].Transform.GetScale3D() * FVector(1, 1, 20));
        ArtExpectMisplaced(*this, *Copy, TEXT("A wall-base prop taller than the sight sample is rejected"), TEXT("sight"));
        FString SpawnId;
        FVector Spot;
        if (ArtSpawnByWall(*this, SpawnId, Spot))
        {
            Copy = ArtCopy(*Catalog);
            Copy->Decorations[WallBase].Transform.SetLocation(Spot);
            ArtExpectMisplaced(*this, *Copy, TEXT("A wall-base prop beside a spawn point is rejected"), SpawnId);
        }
        Copy = ArtCopy(*Catalog);
        Copy->Decorations[WallBase].Transform.AddToTranslation(FVector(0, 0, -300));
        ArtExpectMisplaced(*this, *Copy, TEXT("A wall-base prop sunk below its level's floor is rejected"), TEXT("flat level"));
        Copy = ArtCopy(*Catalog);
        Copy->Decorations[Outside].Transform.SetLocation(FVector(4000, 4000, 0));
        ArtExpectMisplaced(*this, *Copy, TEXT("An outside prop moved over the floor is rejected"), TEXT("arena floor"));
    }

    // #97: collision follows the art. A blocker's prop is its block's footprint and height; a tree's prop stands on it.
    const int32 Wall = Catalog->Decorations.IndexOfByPredicate([](const FLDArtDecoration& Decoration)
        { return Decoration.Zone == ELDArtZone::Blocker && !Decoration.Blocker.StartsWith(TEXT("tree_")); });
    const int32 Tree = Catalog->Decorations.IndexOfByPredicate([](const FLDArtDecoration& Decoration)
        { return Decoration.Zone == ELDArtZone::Blocker && Decoration.Blocker.StartsWith(TEXT("tree_")); });
    const int32 Ground = ArtFindDecoration(*Catalog, ELDArtZone::Ground);
    if (Wall != INDEX_NONE && Tree != INDEX_NONE && Ground != INDEX_NONE)
    {
        TestTrue(TEXT("The saved art fits every block it draws: ") + Error, LDArt::CheckPlacementsAgainstDemoWorld(*Catalog, Error));
        TSharedPtr<const FLDDemoContentSnapshot> Content;
        TSharedPtr<const FLDDemoWorldGeometry> World;
        const auto* Definition = LoadObject<ULDMapDefinition>(nullptr, *(FString(LDDemoEntry::WorldDefinition) + TEXT(".DA_DemoWorld")));
        if (TestTrue(TEXT("The rest anchors are readable: ") + Error, LDDemoEntry::LoadRuntimeContent(Content, Error) && Content
            && Definition && Definition->Read(*Content, World, Error) && World))
        {
            for (const ELDDemoWorldAnchorKind Kind : {ELDDemoWorldAnchorKind::RestSpawn, ELDDemoWorldAnchorKind::RestService})
            {
                const FLDDemoWorldAnchor* Anchor = World->Anchors.FindByPredicate([Kind](const FLDDemoWorldAnchor& Row) { return Row.Kind == Kind; });
                FVector Spot;
                if (TestNotNull(TEXT("The shared rest has this anchor kind"), Anchor)
                    && TestTrue(TEXT("Its position is readable"), Anchor->PositionCm.ToVector(Spot, Error)))
                {
                    ULDArtCatalog* RestCopy = ArtCopy(*Catalog);
                    RestCopy->Decorations[Ground].Transform.SetLocation(Spot);
                    ArtExpectMisplaced(*this, *RestCopy, TEXT("Ground cover cannot obscure a rest anchor"), Anchor->Id);
                    if (Kind == ELDDemoWorldAnchorKind::RestSpawn && Outside != INDEX_NONE)
                    {
                        RestCopy = ArtCopy(*Catalog);
                        RestCopy->Decorations[Outside].Transform.SetLocation(Spot);
                        ArtExpectMisplaced(*this, *RestCopy, TEXT("Outside scenery cannot cover the shared rest room"), TEXT("shared rest room"));
                    }
                }
            }
        }
        ULDArtCatalog* Copy = ArtCopy(*Catalog);
        Copy->Decorations[Wall].Transform.AddToTranslation(FVector(50, 0, 0));
        ArtExpectMisplaced(*this, *Copy, TEXT("A block's prop shifted off its polygon is rejected"), TEXT("not the polygon"));
        Copy = ArtCopy(*Catalog);
        Copy->Decorations[Wall].Transform.SetScale3D(Copy->Decorations[Wall].Transform.GetScale3D() * FVector(1, 1, 1.2));
        ArtExpectMisplaced(*this, *Copy, TEXT("A block's prop taller than the block is rejected"), TEXT("spans"));
        Copy = ArtCopy(*Catalog);
        Copy->Decorations[Wall].Blocker = TEXT("no_such_block");
        ArtExpectMisplaced(*this, *Copy, TEXT("A prop drawing an unknown block is rejected"), TEXT("names no world blocker"));
        Copy = ArtCopy(*Catalog);
        Copy->Decorations[Tree].Transform.AddToTranslation(FVector(800, 0, 0));
        ArtExpectMisplaced(*this, *Copy, TEXT("A tree prop moved off its trunk is rejected"), TEXT("does not stand over its tree"));
        Copy = ArtCopy(*Catalog);
        {
            // Stretch the cover upward with its base kept on its floor, so only its height is wrong.
            FTransform& Placement = Copy->Decorations[Ground].Transform;
            const FLDArtProp* Cover = Catalog->Props.FindByPredicate([&](const FLDArtProp& Prop) { return Prop.Id == Catalog->Decorations[Ground].Prop; });
            const double Before = Cover->Mesh->GetBoundingBox().TransformBy(Placement).Min.Z;
            Placement.SetScale3D(Placement.GetScale3D() * FVector(1, 1, 20));
            Placement.AddToTranslation(FVector(0, 0, Before - Cover->Mesh->GetBoundingBox().TransformBy(Placement).Min.Z));
        }
        ArtExpectMisplaced(*this, *Copy, TEXT("Ground cover taller than the sight sample is rejected"), TEXT("sight"));
        FString SpawnId;
        FVector Spot;
        if (ArtSpawnByWall(*this, SpawnId, Spot))
        {
            Copy = ArtCopy(*Catalog);
            Copy->Decorations[Ground].Transform.SetLocation(Spot);
            ArtExpectMisplaced(*this, *Copy, TEXT("Ground cover beside a spawn point is rejected"), SpawnId);
        }
        Copy = ArtCopy(*Catalog);
        Copy->HiddenBlockers.Add(Catalog->Decorations[Wall].Blocker);
        Copy->Decorations.RemoveAt(Wall);
        ArtExpectMisplaced(*this, *Copy, TEXT("Hiding a block that stands on the floor is rejected"), TEXT("reaches over the arena floor"));
    }

    return true;
}
#endif
