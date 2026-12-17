#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Development/LDGrowthProtocol.h"
#include "LDTestApprovedFixture.h"
#include "UI/LDBuildRingModel.h"
#include "UI/LDHUDModel.h"
#include "UI/LDRecipeView.h"
#include "UI/LDResultAwards.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRecipeViewFormedTest,"Lockdown.Rules.RecipeView.Formed",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDRecipeViewFormedTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    const TArray<FName> Two{TEXT("build_hook"),TEXT("build_heavy")},Three{TEXT("build_hook"),TEXT("build_heavy"),TEXT("build_guard")};
    const TArray<ELDDemoElement> None;
    const auto Faces=[](const TArray<FName>& Cards){TArray<LDRecipeView::FFace> Out;for(const FName Card:Cards){Out.Add({Card,FString()});}return Out;};
    const auto First=LDRecipeView::OnSkill(Content,ELDDemoTargetMode::DirectionProjectile,Two,None,Faces(Two));
    if(!TestEqual(TEXT("Hook and heavy complete one recipe"),First.Num(),1)){return false;}
    TestTrue(TEXT("It is the harpoon, with its sentence and both faces"),First[0].Id==TEXT("recipe_harpoon")&&!First[0].Effect.IsEmpty()&&First[0].Cards==TArray<int32>({0,1}));
    // One more card completes a second recipe beside the first: both are told, each with its own two cards.
    const auto Both=LDRecipeView::OnSkill(Content,ELDDemoTargetMode::DirectionProjectile,Three,None,Faces(Three));
    const auto* Armor=Both.FindByPredicate([](const LDRecipeView::FFormed& Each){return Each.Id==TEXT("recipe_heavy_armor");});
    TestTrue(TEXT("The second recipe joins the first"),Both.Num()==2&&Armor&&Armor->Cards==TArray<int32>({1,2}));
    TestEqual(TEXT("Every component copy is freed of its craft cost once"),LDRecipeView::Waived(Content,ELDDemoTargetMode::DirectionProjectile,Three,None,Faces(Three)),TArray<int32>({1,1,1}));
    // Copies of one card share one face.
    const TArray<FName> Pair{TEXT("build_heavy"),TEXT("build_heavy"),TEXT("build_heavy")};
    const TArray<LDRecipeView::FFace> OneFace{{TEXT("build_heavy"),FString()}};
    const auto Ball=LDRecipeView::OnSkill(Content,ELDDemoTargetMode::DirectionProjectile,Pair,None,OneFace);
    TestTrue(TEXT("Two copies of a card make a recipe on one face"),Ball.Num()==1&&Ball[0].Id==TEXT("recipe_cannonball")&&Ball[0].Cards==TArray<int32>({0}));
    TestEqual(TEXT("The third copy is not freed"),LDRecipeView::Waived(Content,ELDDemoTargetMode::DirectionProjectile,Pair,None,OneFace),TArray<int32>({2}));
    TestTrue(TEXT("No recipe without its cards"),LDRecipeView::OnSkill(Content,ELDDemoTargetMode::Self,Two,None,Faces(Two)).IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRecipeViewJoinTest,"Lockdown.Rules.RecipeView.Join",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDRecipeViewJoinTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    const auto Join=[&Content](const TArray<FName>& Held,FName Card,ELDDemoTargetMode Delivery,const TArray<ELDDemoElement>& Choices)
    {
        TArray<LDRecipeView::FFace> Faces;for(const FName Each:Held){Faces.Add({Each,FString()});}
        return LDRecipeView::JoinSkill(Content,Delivery,Held,TArray<ELDDemoElement>(),Faces,Card,Choices);
    };
    const FName Hook(TEXT("build_hook")),Heavy(TEXT("build_heavy")),Guard(TEXT("build_guard"));
    const TArray<ELDDemoElement> None;
    const auto Armor=Join({Hook,Heavy},Guard,ELDDemoTargetMode::Unit,None);
    TestTrue(TEXT("The card names the recipe and the installed card it goes with"),Armor.Num()==1&&Armor[0].Recipe.Id==TEXT("recipe_heavy_armor")
        &&Armor[0].Recipe.Cards==TArray<int32>({1})&&!Armor[0].Recipe.Effect.IsEmpty());
    TestEqual(TEXT("A second copy goes with the first"),Join({Heavy},Heavy,ELDDemoTargetMode::DirectionProjectile,None).Num(),1);
    TestTrue(TEXT("Not on a delivery the recipe does not take"),Join({Heavy},Heavy,ELDDemoTargetMode::Unit,None).IsEmpty());
    TestTrue(TEXT("Nothing installed: nothing to go with"),Join(TArray<FName>(),Guard,ELDDemoTargetMode::Unit,None).IsEmpty());
    TestTrue(TEXT("A recipe already complete is no news"),Join({Heavy,Guard},Guard,ELDDemoTargetMode::Unit,None).IsEmpty());
    const auto Hole=Join({FName(TEXT("build_gravity"))},TEXT("build_ice"),ELDDemoTargetMode::Unit,{ELDDemoElement::Fire,ELDDemoElement::Water});
    TestTrue(TEXT("Each element says which recipe it makes"),Hole.Num()==2&&Hole[0].Recipe.Id==TEXT("recipe_black_hole")&&Hole[0].Element==ELDDemoElement::Fire
        &&Hole[1].Recipe.Id==TEXT("recipe_whirlpool")&&Hole[1].Element==ELDDemoElement::Water);
    FLDProgressionView View;View.bValid=true;
    auto& Wire=View.Cards.AddDefaulted_GetRef();Wire.Serial=1;Wire.DefinitionId=TEXT("card_live_wire");Wire.Target.Kind=ELDCardTargetKind::Body;
    const TArray<LDRecipeView::FFace> Body{{TEXT("card_live_wire"),FString()}};
    const auto Ball=LDRecipeView::JoinBody(Content,View,Body,TEXT("card_spiky_hide"));
    TestTrue(TEXT("The body's pair too"),Ball.Num()==1&&Ball[0].Recipe.Id==TEXT("recipe_thorn_ball")&&Ball[0].Recipe.Cards==TArray<int32>({0}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDRecipeViewBookTest,"Lockdown.Rules.RecipeView.Book",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDRecipeViewBookTest::RunTest(const FString& Parameters)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if(!LDTestApprovedFixture::Read(*this,Catalog)){return false;}
    const FLDDemoContentDefinitions& Content=Catalog->Get();
    FLDProgressionView View;View.bValid=true;
    const auto Own=[&View](uint16 Serial,FName Card){auto& Each=View.Cards.AddDefaulted_GetRef();Each.Serial=Serial;Each.DefinitionId=Card;};
    Own(1,TEXT("build_guard"));Own(2,TEXT("build_heavy"));
    const TArray<TArray<FName>> Formed{{},{FName(TEXT("recipe_frost_ring"))}};
    const auto Book=LDRecipeView::Book(Content,View,Formed,{FName(TEXT("build_hook"))});
    TestEqual(TEXT("Every recipe has a line"),Book.Num(),Content.Recipes.Num());
    if(Book.IsEmpty()){return false;}
    TestTrue(TEXT("The completed recipe leads, with its row"),Book[0].Id==TEXT("recipe_frost_ring")&&Book[0].Host==1);
    for(int32 Index=2;Index<Book.Num();++Index){TestTrue(TEXT("Then by the copies missing"),Book[Index-1].Missing<=Book[Index].Missing);}
    const auto Find=[&Book](FName Id){return Book.FindByPredicate([Id](const LDRecipeView::FEntry& Each){return Each.Id==Id;});};
    const auto* Armor=Find(TEXT("recipe_heavy_armor"));const auto* Wall=Find(TEXT("recipe_iron_wall"));const auto* Harpoon=Find(TEXT("recipe_harpoon"));
    TestTrue(TEXT("Both cards in the bag leave nothing missing"),Armor&&Armor->Missing==0&&Armor->Host==INDEX_NONE);
    TestTrue(TEXT("One copy of a pair counts once"),Wall&&Wall->Cards.Num()==2&&Wall->Missing==1);
    TestTrue(TEXT("The missing card the shelf sells says so"),Harpoon&&Harpoon->Missing==1&&Harpoon->Cards[0].bOnSale&&!Harpoon->Cards[0].bHeld&&Harpoon->Cards[1].bHeld&&!Harpoon->Cards[1].bOnSale);
    const auto Elements=LDRecipeView::ElementTable(Content);
    TestEqual(TEXT("Five elements"),Elements.Num(),5);
    for(const LDRecipeView::FElementRow& Row:Elements){TestTrue(TEXT("Each line is whole: ")+Row.Name,!Row.Effect.IsEmpty()&&!Row.Value.IsEmpty()&&Row.Duration.EndsWith(TEXT(" 秒")));}
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDResultAwardsTest,"Lockdown.Rules.ResultAwards",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDResultAwardsTest::RunTest(const FString& Parameters)
{
    using namespace LDResultAwards;
    const auto Holders=[](const TArray<FAward>& All,EKind Kind){TArray<int32> Out;for(const FAward& Each:All){if(Each.Kind==Kind){Out.Add(Each.Row);}}return Out;};
    const TArray<FAward> All=Of({{500.2,10.,3,0,true},{500.4,90.,3,0,true},{20.,30.,1,0,true}});
    TestEqual(TEXT("Figures that print alike share the stamp"),Holders(All,EKind::Damage),TArray<int32>({0,1}));
    TestEqual(TEXT("One seat took the most"),Holders(All,EKind::Taken),TArray<int32>({1}));
    TestEqual(TEXT("Two share the kills"),Holders(All,EKind::Kills),TArray<int32>({0,1}));
    TestTrue(TEXT("Nobody assisted: no stamp"),Holders(All,EKind::Assists).IsEmpty());
    TestTrue(TEXT("A figure three rows share marks nobody"),Of({{1.,0.,1,0,true},{1.,0.,1,0,true},{1.,0.,1,0,true}}).IsEmpty());
    TestTrue(TEXT("A table of one has no leader"),Of({{9.,9.,9,9,true}}).IsEmpty());
    TestTrue(TEXT("Figures the table does not print win nothing"),Holders(Of({{9.,9.,0,1,false},{1.,1.,0,0,true}}),EKind::Damage)==TArray<int32>({1}));
    return true;
}
#endif
