#include "Development/LDBreakoutPresets.h"

#include "Development/LDDemoContentDefinitions.h"

namespace
{
using ET = ELDCardTargetKind;

TArray<FLDBreakoutPreset> MakeBreakoutPresets()
{
    TArray<FLDBreakoutPreset> Out;
    // The card library's builds (issue #402 §5) whose every card is in the catalog. 血牛 L9: Q self with 重击, 吨位碾压,
    // 膀大腰圆; W directional paid in health (血契) with 剜肉; E targeted 钩索; passives 皮糙肉厚 and 死扛.
    Out.Add({TEXT("breakout_blood_bull"), TEXT("血牛"),
        {{TEXT("craft_q_self")}, {TEXT("craft_w_directional")}, {TEXT("craft_e_targeted")}},
        {{TEXT("build_heavy"), ET::Skill, 0}, {TEXT("build_tonnage"), ET::Skill, 0}, {TEXT("build_bulk"), ET::Skill, 0},
            {TEXT("build_blood_pact"), ET::Skill, 1}, {TEXT("build_gouge"), ET::Skill, 1}, {TEXT("build_hook"), ET::Skill, 2},
            {TEXT("card_thick_hide"), ET::Body}, {TEXT("card_hang_on"), ET::Body}},
        TEXT("stat_physique"), 26});
    Out.Last().Allocation = {{TEXT("stat_thick_skin"), 13}, {TEXT("stat_strength"), 6}, {TEXT("stat_agility"), 3}};
    // 包工头 L9: Q ground 筑墙 with 再来一遍; W ground 地雷, 重击, 双摊位; E targeted 绊索; passives 大块头有威慑 and 皮糙肉厚.
    Out.Add({TEXT("breakout_foreman"), TEXT("包工头"),
        {{TEXT("craft_q_ground")}, {TEXT("craft_w_ground")}, {TEXT("craft_e_targeted")}},
        {{TEXT("build_wall"), ET::Skill, 0}, {TEXT("card_encore"), ET::Skill, 0}, {TEXT("build_mine"), ET::Skill, 1},
            {TEXT("build_heavy"), ET::Skill, 1}, {TEXT("build_double_stall"), ET::Skill, 1}, {TEXT("build_snare"), ET::Skill, 2},
            {TEXT("card_hulking_presence"), ET::Body}, {TEXT("card_thick_hide"), ET::Body}},
        TEXT("stat_physique"), 26});
    Out.Last().Allocation = {{TEXT("stat_thick_skin"), 13}, {TEXT("stat_strength"), 6}, {TEXT("stat_agility"), 3}};
    // 拳师 L9: Q targeted 抄家伙, 打鸡血, 拆甲; W self 扎马步 and 抖一抖; E directional 站远点照样抽你; passives 千斤重锤 and 揍人续命.
    Out.Add({TEXT("breakout_boxer"), TEXT("拳师"),
        {{TEXT("craft_q_targeted")}, {TEXT("craft_w_self")}, {TEXT("craft_e_directional")}},
        {{TEXT("build_arm_up"), ET::Skill, 0}, {TEXT("build_pump"), ET::Skill, 0}, {TEXT("build_breach"), ET::Skill, 0},
            {TEXT("build_stance"), ET::Skill, 1}, {TEXT("build_shake"), ET::Skill, 1}, {TEXT("card_long_reach"), ET::Skill, 2},
            {TEXT("card_heavy_mallet"), ET::Body}, {TEXT("card_punch_heal"), ET::Body}},
        TEXT("stat_strength"), 26});
    Out.Last().Allocation = {{TEXT("stat_agility"), 13}, {TEXT("stat_physique"), 6}, {TEXT("stat_thick_skin"), 3}};
    return Out;
}
}

const TArray<FLDBreakoutPreset>& LDBreakoutPresets::All()
{
    static const TArray<FLDBreakoutPreset> Presets = MakeBreakoutPresets();
    return Presets;
}

const FLDBreakoutPreset* LDBreakoutPresets::Find(FName Id)
{
    return All().FindByPredicate([Id](const FLDBreakoutPreset& Preset) { return FName(Preset.Id) == Id; });
}

bool LDBreakoutPresets::HasCard(const FLDBreakoutPreset& Preset, FName Card)
{
    return Preset.Cards.ContainsByPredicate([Card](const FLDBreakoutCard& Row) { return FName(Row.Card) == Card; });
}

bool LDBreakoutPresets::Build(const FLDDemoContentDefinitions& Content, const FLDBreakoutPreset& Preset, FLDGrowthBuild& Out,
    int64& OutXP, FString& Error)
{
    Error.Reset();
    OutXP = 0;
    const int32 MaxLevel = Content.Progression.MaxLevel;
    if (MaxLevel < 1 || Content.Progression.XPThresholds.Num() < MaxLevel || Preset.Skills.Num() > 3)
    {
        Error = TEXT("The progression table or the preset is malformed.");
        return false;
    }
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = uint8(MaxLevel);
    // A preset is a late-match build: every rest opened its slot.
    Build.SlotCount = 3;
    OutXP = Content.Progression.XPThresholds[MaxLevel - 1];
    // The preset's deliveries in Q/W/E order; a slot it leaves out keeps its default delivery.
    Build.Actives.Reset();
    for (int32 Index = 0; Index < Preset.Skills.Num(); ++Index)
    {
        Build.Actives.Add({FName(Preset.Skills[Index].Ability), uint8(Index)});
    }
    if (const ELDGrowthReason Reason = LDProgression::OpenSlots(Content, Build); Reason != ELDGrowthReason::None)
    {
        Error = FString::Printf(TEXT("The open slots have no default delivery (%s)."), LDGrowthWire::ReasonName(Reason));
        return false;
    }
    if (Preset.Stat)
    {
        const int32 StatIndex = Content.StatDesignIndex(Preset.Stat);
        if (StatIndex == INDEX_NONE)
        {
            Error = FString::Printf(TEXT("'%s' is not a stat of the approved catalog."), Preset.Stat);
            return false;
        }
        Build.StatPoints[StatIndex] = Preset.StatPoints;
    }
    for (const FLDBreakoutStat& Row : Preset.Allocation)
    {
        const int32 StatIndex = Content.StatDesignIndex(Row.Stat);
        if (StatIndex == INDEX_NONE || Row.Points < 0)
        {
            Error = FString::Printf(TEXT("'%s' is not a stat of the approved catalog."), Row.Stat);
            return false;
        }
        Build.StatPoints[StatIndex] += Row.Points;
    }
    if (const ELDGrowthReason Reason = LDProgression::ValidateBuild(Content, Build); Reason != ELDGrowthReason::None)
    {
        Error = FString::Printf(TEXT("The preset skills do not form a valid build (%s)."), LDGrowthWire::ReasonName(Reason));
        return false;
    }
    for (const FLDBreakoutCard& Row : Preset.Cards)
    {
        uint16 Serial = 0;
        if (const ELDGrowthReason Reason = LDProgression::ReceiveCard(Content, Build, FName(Row.Card), 0, Serial); Reason != ELDGrowthReason::None)
        {
            Error = FString::Printf(TEXT("'%s' is not a card of the approved catalog (%s)."), Row.Card, LDGrowthWire::ReasonName(Reason));
            return false;
        }
        FLDCardTarget Target;
        Target.Kind = Row.Target;
        if (Row.Target == ELDCardTargetKind::Skill)
        {
            if (!Preset.Skills.IsValidIndex(Row.Skill))
            {
                Error = FString::Printf(TEXT("'%s' names no skill of the preset."), Row.Card);
                return false;
            }
            Target.Active = FName(Preset.Skills[Row.Skill].Ability);
        }
        FLDCardInstance* Card = Build.FindCard(Serial);
        if (const ELDGrowthReason Reason = LDProgression::CardTargetReason(Content, Build, FName(Row.Card), Target);
            !Card || Reason != ELDGrowthReason::None)
        {
            Error = FString::Printf(TEXT("'%s' cannot sit on that target (%s)."), Row.Card, LDGrowthWire::ReasonName(Reason));
            return false;
        }
        Card->Target = Target;
    }
    if (const ELDGrowthReason Reason = LDProgression::ValidateBuild(Content, Build); Reason != ELDGrowthReason::None)
    {
        Error = FString::Printf(TEXT("The preset is not a valid build (%s)."), LDGrowthWire::ReasonName(Reason));
        return false;
    }
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = LDProgression::UnspentPoints(Content, Build, OutXP, Unspent); Reason != ELDGrowthReason::None)
    {
        Error = FString::Printf(TEXT("The preset's attribute points exceed the level's (%s)."), LDGrowthWire::ReasonName(Reason));
        return false;
    }
    Out = MoveTemp(Build);
    return true;
}
