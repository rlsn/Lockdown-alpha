#pragma once
#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"

struct FLDProgressionView;

// What the build page shows of the named recipes (LDSkillCraft::MatchRecipes): the ones a row's cards complete and which of its
// faces make each, the recipe book ordered by what is missing, and the five elements as a table. No widget state.
namespace LDRecipeView
{
    // A recipe one row's cards complete now. Cards: the row's faces that make it, as indices into the faces given.
    struct FFormed
    {
        FName Id;
        FString Name;
        FString IconId;
        // Its one sentence of what it adds.
        FString Effect;
        TArray<int32> Cards;
    };
    // One face on a row: its definition and, for a card with element choices, the element its copies hold.
    struct FFace
    {
        FName Definition;
        FString Element;
    };
    // The recipes a Q/W/E skill of Delivery completes with Cards (copies repeated, Elements in the same order), the one asking
    // the most copies first, as LDHUD::RecipeNames orders their names.
    LOCKDOWN_API TArray<FFormed> OnSkill(const FLDDemoContentDefinitions& Content,ELDDemoTargetMode Delivery,TConstArrayView<FName> Cards,
        TConstArrayView<ELDDemoElement> Elements,TConstArrayView<FFace> Faces);
    // The recipe the body's cards complete (LDSkillCraft::MatchBodyRecipe), none or one.
    LOCKDOWN_API TArray<FFormed> OnBody(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Progression,TConstArrayView<FFace> Faces);
    // How many copies of each face pay no craft_cost because a completed recipe asks for them (LDSkillCraft::RecipeWaivers).
    LOCKDOWN_API TArray<int32> Waived(const FLDDemoContentDefinitions& Content,ELDDemoTargetMode Delivery,TConstArrayView<FName> Cards,
        TConstArrayView<ELDDemoElement> Elements,TConstArrayView<FFace> Faces);

    // A recipe a card not on a row yet would complete there, with the cards the row holds. Recipe.Cards: the row's faces it
    // joins. Host: the row (set by the caller). Element: what the card must choose for it (None: any).
    struct FJoin
    {
        int32 Host=INDEX_NONE;
        ELDDemoElement Element=ELDDemoElement::None;
        FFormed Recipe;
    };
    // The recipes one more copy of Card completes on a Q/W/E skill of Delivery that its cards do not complete yet (arguments as
    // in OnSkill). Choices: the elements the copy can still take (empty: none).
    LOCKDOWN_API TArray<FJoin> JoinSkill(const FLDDemoContentDefinitions& Content,ELDDemoTargetMode Delivery,TConstArrayView<FName> Cards,
        TConstArrayView<ELDDemoElement> Elements,TConstArrayView<FFace> Faces,FName Card,TConstArrayView<ELDDemoElement> Choices);
    // The same for the body's cards.
    LOCKDOWN_API TArray<FJoin> JoinBody(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Progression,TConstArrayView<FFace> Faces,
        FName Card);

    // One copy a recipe asks for.
    struct FNeed
    {
        FName Card;
        FString Name;
        FString IconId;
        ELDDemoElement Element=ELDDemoElement::None;
        bool bHeld=false;
        bool bOnSale=false;
    };
    struct FEntry
    {
        FName Id;
        FString Name;
        FString IconId;
        FString Effect;
        // The delivery it needs ("" for any), or 本体.
        FString Place;
        TArray<FNeed> Cards;
        // Copies neither installed nor in the bag. 0 and not formed: they are not together yet.
        int32 Missing=0;
        // The row that completes it (LDHUD::EStorageColumn as an index), INDEX_NONE when none does.
        int32 Host=INDEX_NONE;
    };
    // Every recipe: the completed ones, then by how many copies are missing, the table's order within each. FormedOn: per row,
    // the ids of the recipes it completes. OnSale: the card definitions the shelf still sells.
    LOCKDOWN_API TArray<FEntry> Book(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Progression,
        TConstArrayView<TArray<FName>> FormedOn,const TSet<FName>& OnSale);

    // One element on a line: what it does, its figures and how long it lasts, all from the content's parameters.
    struct FElementRow
    {
        ELDDemoElement Element=ELDDemoElement::None;
        FString Name;
        FString Effect;
        FString Value;
        FString Duration;
    };
    LOCKDOWN_API TArray<FElementRow> ElementTable(const FLDDemoContentDefinitions& Content);
}
