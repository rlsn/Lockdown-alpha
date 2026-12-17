#include "UI/LDRecipeView.h"
#include "Combat/LDSkillCraft.h"
#include "Development/LDGrowthProtocol.h"
#include "UI/LDHUDModel.h"

namespace
{
int32 RecipeCopies(const FLDDemoRecipeDefinition& Recipe)
{
    int32 Copies=0;
    for(const FLDDemoRecipeCard& Row:Recipe.Cards){Copies+=Row.Copies;}
    return Copies;
}
LDRecipeView::FFormed RecipeFormed(const FLDDemoContentDefinitions& Content,const FLDDemoRecipeDefinition& Recipe,TConstArrayView<LDRecipeView::FFace> Faces)
{
    LDRecipeView::FFormed Out;
    Out.Id=FName(*Recipe.Id);
    Out.Name=LDHUD::ContentName(&Content,Recipe.Id);
    Out.IconId=LDHUD::ContentIconId(&Content,Recipe.Id);
    LDHUD::ContentText(&Content,Recipe.Id,true,Out.Effect);
    for(int32 Index=0;Index<Faces.Num();++Index)
    {
        const LDRecipeView::FFace& Face=Faces[Index];
        if(Recipe.Cards.ContainsByPredicate([&Face](const FLDDemoRecipeCard& Row)
            {return Row.Card==Face.Definition&&(Row.Element==ELDDemoElement::None||Face.Element.IsEmpty()||Face.Element==LDHUD::ElementName(Row.Element));}))
        {Out.Cards.Add(Index);}
    }
    return Out;
}
FString RecipeFigure(double Value)
{
    FString Out=FString::Printf(TEXT("%.2f"),Value);
    while(Out.EndsWith(TEXT("0"))){Out.LeftChopInline(1);}
    Out.RemoveFromEnd(TEXT("."));
    return Out;
}
FString RecipePercent(int64 Bp){return RecipeFigure(double(Bp)/100.)+TEXT("%");}
FString RecipeSeconds(int64 Ms){return RecipeFigure(double(Ms)/1000.)+TEXT(" 秒");}
FString RecipePoints(int64 P2){return RecipeFigure(double(P2)/100.);}
}

TArray<LDRecipeView::FFormed> LDRecipeView::OnSkill(const FLDDemoContentDefinitions& Content,ELDDemoTargetMode Delivery,TConstArrayView<FName> Cards,
    TConstArrayView<ELDDemoElement> Elements,TConstArrayView<FFace> Faces)
{
    TArray<const FLDDemoRecipeDefinition*> Completed;
    LDSkillCraft::MatchRecipes(Content.Recipes,Delivery,Cards,Elements,Completed);
    Completed.StableSort([](const FLDDemoRecipeDefinition& A,const FLDDemoRecipeDefinition& B){return RecipeCopies(A)>RecipeCopies(B);});
    TArray<FFormed> Out;
    for(const FLDDemoRecipeDefinition* Recipe:Completed){if(Recipe){Out.Add(RecipeFormed(Content,*Recipe,Faces));}}
    return Out;
}

TArray<LDRecipeView::FFormed> LDRecipeView::OnBody(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Progression,TConstArrayView<FFace> Faces)
{
    TArray<FName> Cards;
    TArray<ELDDemoElement> Elements;
    for(const FLDCardInstanceView& Owned:Progression.Cards)
    {
        if(Owned.Target.Kind==ELDCardTargetKind::Body){Cards.Add(Owned.DefinitionId);Elements.Add(Owned.Target.Element);}
    }
    TArray<FFormed> Out;
    TArray<const FLDDemoRecipeDefinition*> Completed;
    LDSkillCraft::MatchBodyRecipes(Content.Recipes,Cards,Elements,Completed);
    for(const FLDDemoRecipeDefinition* Recipe:Completed){Out.Add(RecipeFormed(Content,*Recipe,Faces));}
    return Out;
}

TArray<LDRecipeView::FJoin> LDRecipeView::JoinSkill(const FLDDemoContentDefinitions& Content,ELDDemoTargetMode Delivery,TConstArrayView<FName> Cards,
    TConstArrayView<ELDDemoElement> Elements,TConstArrayView<FFace> Faces,FName Card,TConstArrayView<ELDDemoElement> Choices)
{
    TArray<FJoin> Out;
    const auto Names=[Card](const FLDDemoRecipeCard& Row){return Row.Card==Card;};
    if(Cards.IsEmpty()||!Content.Recipes.ContainsByPredicate([&](const FLDDemoRecipeDefinition& Each){return !Each.bBody&&Each.Cards.ContainsByPredicate(Names);})){return Out;}
    TArray<const FLDDemoRecipeDefinition*> Was;
    LDSkillCraft::MatchRecipes(Content.Recipes,Delivery,Cards,Elements,Was);
    TArray<FName> With(Cards.GetData(),Cards.Num());With.Add(Card);
    TArray<ELDDemoElement> WithElements;
    for(int32 Index=0;Index<Cards.Num();++Index){WithElements.Add(Elements.IsValidIndex(Index)?Elements[Index]:ELDDemoElement::None);}
    WithElements.Add(ELDDemoElement::None);
    TArray<ELDDemoElement> Tries(Choices.GetData(),Choices.Num());
    if(Tries.IsEmpty()){Tries.Add(ELDDemoElement::None);}
    for(const ELDDemoElement Choice:Tries)
    {
        WithElements.Last()=Choice;
        TArray<const FLDDemoRecipeDefinition*> Then;
        LDSkillCraft::MatchRecipes(Content.Recipes,Delivery,With,WithElements,Then);
        for(const FLDDemoRecipeDefinition* Recipe:Then)
        {
            if(Was.Contains(Recipe)||Out.ContainsByPredicate([Recipe](const FJoin& Each){return Each.Recipe.Id==FName(*Recipe->Id);})){continue;}
            FJoin& Join=Out.AddDefaulted_GetRef();
            Join.Recipe=RecipeFormed(Content,*Recipe,Faces);
            if(const FLDDemoRecipeCard* Row=Recipe->Cards.FindByPredicate(Names)){Join.Element=Row->Element;}
        }
    }
    return Out;
}

TArray<LDRecipeView::FJoin> LDRecipeView::JoinBody(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Progression,TConstArrayView<FFace> Faces,
    FName Card)
{
    TArray<FName> Cards;
    TArray<ELDDemoElement> Elements;
    for(const FLDCardInstanceView& Owned:Progression.Cards)
    {
        if(Owned.Target.Kind==ELDCardTargetKind::Body){Cards.Add(Owned.DefinitionId);Elements.Add(Owned.Target.Element);}
    }
    TArray<const FLDDemoRecipeDefinition*> Was,Then;
    LDSkillCraft::MatchBodyRecipes(Content.Recipes,Cards,Elements,Was);
    Cards.Add(Card);Elements.Add(ELDDemoElement::None);
    TArray<FJoin> Out;
    LDSkillCraft::MatchBodyRecipes(Content.Recipes,Cards,Elements,Then);
    for(const FLDDemoRecipeDefinition* Recipe:Then)
    {
        if(!Was.Contains(Recipe)){Out.AddDefaulted_GetRef().Recipe=RecipeFormed(Content,*Recipe,Faces);}
    }
    return Out;
}

TArray<int32> LDRecipeView::Waived(const FLDDemoContentDefinitions& Content,ELDDemoTargetMode Delivery,TConstArrayView<FName> Cards,
    TConstArrayView<ELDDemoElement> Elements,TConstArrayView<FFace> Faces)
{
    TArray<int32> Out;
    Out.Init(0,Faces.Num());
    TArray<const FLDDemoRecipeDefinition*> Completed;
    LDSkillCraft::MatchRecipes(Content.Recipes,Delivery,Cards,Elements,Completed);
    TArray<bool> Flags;
    LDSkillCraft::RecipeWaivers(Completed,Cards,Elements,Flags);
    for(int32 Index=0;Index<Flags.Num()&&Index<Cards.Num();++Index)
    {
        if(!Flags[Index]){continue;}
        const FString Element=Elements.IsValidIndex(Index)&&Elements[Index]!=ELDDemoElement::None?LDHUD::ElementName(Elements[Index]):FString();
        for(int32 Face=0;Face<Faces.Num();++Face)
        {
            if(Faces[Face].Definition==Cards[Index]&&(Faces[Face].Element.IsEmpty()||Element.IsEmpty()||Faces[Face].Element==Element)){++Out[Face];break;}
        }
    }
    return Out;
}

TArray<LDRecipeView::FEntry> LDRecipeView::Book(const FLDDemoContentDefinitions& Content,const FLDProgressionView& Progression,
    TConstArrayView<TArray<FName>> FormedOn,const TSet<FName>& OnSale)
{
    TArray<FEntry> Out;
    for(const FLDDemoRecipeDefinition& Recipe:Content.Recipes)
    {
        FEntry& Entry=Out.AddDefaulted_GetRef();
        Entry.Id=FName(*Recipe.Id);
        Entry.Name=LDHUD::ContentName(&Content,Recipe.Id);
        Entry.IconId=LDHUD::ContentIconId(&Content,Recipe.Id);
        LDHUD::ContentText(&Content,Recipe.Id,true,Entry.Effect);
        Entry.Place=Recipe.bBody?FString(TEXT("本体")):Recipe.bAnyDelivery?FString():LDHUD::DeliveryName(Recipe.Delivery);
        for(int32 Host=0;Host<FormedOn.Num();++Host){if(FormedOn[Host].Contains(Entry.Id)){Entry.Host=Host;break;}}
        // An owned copy counts for one copy asked. A card in the bag has chosen no element yet, so it can still be any.
        TSet<uint64> Counted;
        for(const FLDDemoRecipeCard& Row:Recipe.Cards)
        {
            for(int32 Copy=0;Copy<Row.Copies;++Copy)
            {
                FNeed& Need=Entry.Cards.AddDefaulted_GetRef();
                Need.Card=Row.Card;Need.Element=Row.Element;
                Need.Name=LDHUD::ContentName(&Content,Row.Card.ToString());
                Need.IconId=LDHUD::ContentIconId(&Content,Row.Card.ToString());
                for(const FLDCardInstanceView& Owned:Progression.Cards)
                {
                    if(Owned.DefinitionId!=Row.Card||Counted.Contains(uint64(Owned.Serial))){continue;}
                    if(Row.Element!=ELDDemoElement::None&&Owned.Target.Element!=ELDDemoElement::None&&Owned.Target.Element!=Row.Element){continue;}
                    Counted.Add(uint64(Owned.Serial));
                    Need.bHeld=true;
                    break;
                }
                Need.bOnSale=!Need.bHeld&&OnSale.Contains(Row.Card);
                Entry.Missing+=Need.bHeld?0:1;
            }
        }
    }
    Out.StableSort([](const FEntry& A,const FEntry& B)
    {
        const bool bA=A.Host!=INDEX_NONE,bB=B.Host!=INDEX_NONE;
        return bA!=bB?bA:A.Missing<B.Missing;
    });
    return Out;
}

TArray<LDRecipeView::FElementRow> LDRecipeView::ElementTable(const FLDDemoContentDefinitions& Content)
{
    const FLDDemoContentParameters& P=Content.Parameters;
    const FLDDemoElementParameters& E=P.Elements;
    TArray<FElementRow> Out;
    const auto Add=[&Out](ELDDemoElement Element,const FString& Effect,const FString& Value,int64 DurationMs)
    {
        FElementRow& Row=Out.AddDefaulted_GetRef();
        Row.Element=Element;Row.Name=LDHUD::ElementName(Element);Row.Effect=Effect;Row.Value=Value;Row.Duration=RecipeSeconds(DurationMs);
    };
    const double Splash=E.ShockSplashRadiusCm.Denominator>0?double(E.ShockSplashRadiusCm.Numerator)/double(E.ShockSplashRadiusCm.Denominator)/100.:0.;
    Add(ELDDemoElement::Fire,FString::Printf(TEXT("每层每秒灼烧，最多叠 %lld 层"),P.BurnMaxStacks),
        RecipePoints(P.BurnPerSecP2)+TEXT(" + ")+RecipePercent(P.BurnAPRatioBp)+TEXT(" 技能强度"),P.BurnMs);
    Add(ELDDemoElement::Water,TEXT("移速降低"),TEXT("−")+RecipePercent(P.WetSlowBp),P.WetMs);
    Add(ELDDemoElement::Electric,FString::Printf(TEXT("受 %lld 次直接命中后放电，波及 %s 米"),E.ShockEveryNthHit,*RecipeFigure(Splash)),
        RecipePercent(E.ShockRatioBp)+TEXT(" × R"),E.ShockMs);
    Add(ELDDemoElement::Chill,TEXT("攻速、移速降低"),TEXT("−")+RecipePercent(E.ChillAttackSlowBp)+TEXT(" / −")+RecipePercent(E.ChillMoveSlowBp),E.ChillMs);
    Add(ELDDemoElement::Rot,FString::Printf(TEXT("治疗、新护盾减少，每秒掉血 %s + %s 技能强度"),*RecipePoints(E.RotPerSecP2),*RecipePercent(E.RotAPRatioPerSecBp)),
        TEXT("−")+RecipePercent(E.RotHealCutBp)+TEXT(" / −")+RecipePercent(FMath::Max(E.RotShieldCutBp,E.RotHealCutBp)),E.RotMs);
    return Out;
}
