#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDDemoContentCatalog.h"

namespace LDTestSkillCraft
{
// Cards installed on the crafted skill Active at Level (copies repeat, serials from 1; Elements in the same order).
inline FLDAttributeProjection Projection(FName Active, uint8 Level, TConstArrayView<FName> Cards,
    TConstArrayView<ELDDemoElement> Elements = {})
{
    FLDAttributeProjection Out;
    for (int32 Index = 0; Index < Cards.Num(); ++Index)
    {
        FLDInstalledCardTerm& Term = Out.InstalledCards.AddDefaulted_GetRef();
        Term.CardId = Cards[Index];
        Term.Serial = uint16(Index + 1);
        Term.TargetKind = ELDCardTargetKind::Skill;
        Term.Active = Active;
        Term.Element = Elements.IsValidIndex(Index) ? Elements[Index] : ELDDemoElement::None;
        Term.Level = Level;
    }
    return Out;
}

// Host's Base values with Build's cards compiled the way the server compiles a learned release (CompileCardActive).
inline bool CompileOn(const FLDDemoContentSnapshot& Content, const FLDDemoAbilityDefinition& Host, const FLDDemoAbilityValues& Base,
    FName Active, const FLDAttributeProjection& Build, FLDCombatActiveTerms& Terms, FString& Error)
{
    Terms = FLDCombatActiveTerms();
    Terms.Target = Host.Target;
    Terms.WindupMs = Host.WindupMs;
    Terms.Values = Base;
    FLDCombatSourceRef Source;
    Source.Kind = ELDCombatSourceKind::Learned;
    Source.DefinitionId = Active;
    return LDCombatSourceRules::CompileCardActive(Build, Source, &Content, Terms, Error);
}

// The same for Active at Level of Content; NoValues, when given, is the error of a level without values.
inline bool Compile(const FLDDemoContentSnapshot& Content, FName Active, uint8 Level, const FLDAttributeProjection& Build,
    FLDCombatActiveTerms& Terms, FString& Error, const TCHAR* NoValues = nullptr)
{
    const FLDDemoAbilityDefinition* Host = nullptr;
    if (!Content.FindAbilityByName(Active, Host, Error) || !Host) { return false; }
    const FLDDemoAbilityValues* Base = Content.FindValues(*Host, Level);
    if (!Base)
    {
        if (NoValues) { Error = NoValues; }
        return false;
    }
    return CompileOn(Content, *Host, *Base, Active, Build, Terms, Error);
}
}
#endif
