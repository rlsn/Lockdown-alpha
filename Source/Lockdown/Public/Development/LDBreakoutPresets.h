#pragma once

#include "CoreMinimal.h"
#include "Development/LDProgressionRules.h"

// The breakout samples: the card library's builds (issue #402 §5) whose every card exists, then the DEV-only build styles
// (流派, bAIGoal false) that put the terrain and common-sense build rules in one click. They are not game content: the DEV
// panel configures one in a click (LDDevGrowthFixture) and the AI's breakout goal (spec §13) scores an AI-goal sample's cards
// higher. Every id names approved content; LDBreakoutPresets::Build checks it against the catalog.
// One slot's crafted delivery (its Q/W/E order in the preset is its slot).
struct FLDBreakoutSkill
{
    const TCHAR* Ability = nullptr;
};

struct FLDBreakoutCard
{
    const TCHAR* Card = nullptr;
    ELDCardTargetKind Target = ELDCardTargetKind::None;
    // Skill: the index into the preset's skills; ignored otherwise.
    int32 Skill = INDEX_NONE;
    // The element a card that offers a choice (留痕, 浑身带电) takes; None for every other card.
    ELDDemoElement Element = ELDDemoElement::None;
};

struct FLDBreakoutStat
{
    const TCHAR* Stat = nullptr;
    int32 Points = 0;
};

struct FLDBreakoutPreset
{
    const TCHAR* Id = nullptr;
    // DEV panel label.
    const TCHAR* Label = nullptr;
    TArray<FLDBreakoutSkill> Skills;
    TArray<FLDBreakoutCard> Cards;
    // The sample's own milestone stat (the AI goal's primary stat, spec §13), None for none.
    const TCHAR* Stat = nullptr;
    int32 StatPoints = 0;
    // A DEV cooldown haste term (P2), 0 for none.
    int64 CooldownHasteP2 = 0;
    // Spec §13: the AI draws its breakout goal among the samples that set this.
    bool bAIGoal = true;
    // B01 T04-05: the rest of the max level's attribute points, so a sample is a complete build and an evaluation does not
    // depend on who spends them. The rows are the allocation the production AI made for each sample on its own.
    TArray<FLDBreakoutStat> Allocation;
};

namespace LDBreakoutPresets
{
    // The card library's fully available builds (issue #402 §5), in its order, then the DEV build styles.
    LOCKDOWN_API const TArray<FLDBreakoutPreset>& All();
    LOCKDOWN_API const FLDBreakoutPreset* Find(FName Id);
    // Whether Card belongs to Preset (any copy).
    LOCKDOWN_API bool HasCard(const FLDBreakoutPreset& Preset, FName Card);
    // The preset as a max-level build from the match start: its deliveries in Q/W/E order, its milestone stat and allocation
    // spent, every card received and installed in order.
    // OutXP is the cumulative XP of that level. False with Error when the catalog does not hold a named id or the result is
    // not a valid build.
    LOCKDOWN_API bool Build(const FLDDemoContentDefinitions& Content, const FLDBreakoutPreset& Preset, FLDGrowthBuild& Out,
        int64& OutXP, FString& Error);
}
