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
    // 拳师 L9: Q targeted 上头, 拆甲, 剜肉; W self 扎马步 and 抖一抖; E directional 站远点照样抽你; passives 千斤重锤 and 揍人续命.
    Out.Add({TEXT("breakout_boxer"), TEXT("拳师"),
        {{TEXT("craft_q_targeted")}, {TEXT("craft_w_self")}, {TEXT("craft_e_directional")}},
        {{TEXT("build_pump"), ET::Skill, 0}, {TEXT("build_breach"), ET::Skill, 0}, {TEXT("build_gouge"), ET::Skill, 0},
            {TEXT("build_stance"), ET::Skill, 1}, {TEXT("build_shake"), ET::Skill, 1}, {TEXT("card_long_reach"), ET::Skill, 2},
            {TEXT("card_heavy_mallet"), ET::Body}, {TEXT("card_punch_heal"), ET::Body}},
        TEXT("stat_strength"), 26});
    Out.Last().Allocation = {{TEXT("stat_agility"), 13}, {TEXT("stat_physique"), 6}, {TEXT("stat_thick_skin"), 3}};
    // 连发 L16: Q targeted 再给我来一下 with two 夺劲 and 脑子转得快; W directional 电弧 and 传染; E self 碰瓷护身 and 回春; Q pays in health (血契); passive 人头刷新.
    Out.Add({TEXT("breakout_brain_engine"), TEXT("连发"),
        {{TEXT("craft_q_targeted")}, {TEXT("craft_w_directional")}, {TEXT("craft_e_self")}},
        {{TEXT("build_refresh"), ET::Skill, 0}, {TEXT("build_drain"), ET::Skill, 0}, {TEXT("build_drain"), ET::Skill, 0},
            {TEXT("build_quick_brain"), ET::Skill, 0}, {TEXT("build_spark"), ET::Skill, 1}, {TEXT("build_contagion"), ET::Skill, 1},
            {TEXT("build_guard"), ET::Skill, 2}, {TEXT("build_mend"), ET::Skill, 2}, {TEXT("card_takedown"), ET::Body},
            {TEXT("build_blood_pact"), ET::Skill, 0}},
        TEXT("stat_brains"), 26});
    Out.Last().Allocation = {{TEXT("stat_physique"), 13}, {TEXT("stat_agility"), 6}, {TEXT("stat_thick_skin"), 3}};
    // 反应堆 L16: Q ground 泼水, 炸得更响 and 炸了回本; W directional 电弧, 腌入味 and 糖葫芦; E targeted 烈焰 and 火上浇油; passive 咒刃回响.
    Out.Add({TEXT("breakout_reactor"), TEXT("反应堆"),
        {{TEXT("craft_q_ground")}, {TEXT("craft_w_directional")}, {TEXT("craft_e_targeted")}},
        {{TEXT("build_soak"), ET::Skill, 0}, {TEXT("build_louder_blast"), ET::Skill, 0}, {TEXT("build_reaction_refund"), ET::Skill, 0},
            {TEXT("build_spark"), ET::Skill, 1}, {TEXT("build_long_soak"), ET::Skill, 1}, {TEXT("build_skewer"), ET::Skill, 1},
            {TEXT("build_blaze"), ET::Skill, 2}, {TEXT("card_fuel_the_fire"), ET::Skill, 2}, {TEXT("card_spellblade_echo"), ET::Body}},
        TEXT("stat_brains"), 26});
    Out.Last().Allocation = {{TEXT("stat_physique"), 13}, {TEXT("stat_thick_skin"), 6}, {TEXT("stat_agility"), 3}};
    // 陷阱师 L16: Q ground 地雷, 送你个礼物 and 拆开还有; W self 引力; E directional 钩索 and 人肉保龄球; passives 挪地盘 and 皮糙肉厚.
    Out.Add({TEXT("breakout_trapper"), TEXT("陷阱师"),
        {{TEXT("craft_q_ground")}, {TEXT("craft_w_self")}, {TEXT("craft_e_directional")}},
        {{TEXT("build_mine"), ET::Skill, 0}, {TEXT("build_gift"), ET::Skill, 0}, {TEXT("build_unpack"), ET::Skill, 0},
            {TEXT("build_gravity"), ET::Skill, 1}, {TEXT("build_hook"), ET::Skill, 2},
            {TEXT("build_bowling"), ET::Skill, 2}, {TEXT("card_move_turf"), ET::Body}, {TEXT("card_thick_hide"), ET::Body}},
        TEXT("stat_brains"), 26});
    Out.Last().Allocation = {{TEXT("stat_physique"), 13}, {TEXT("stat_thick_skin"), 6}, {TEXT("stat_agility"), 3}};
    // 游击手 L16: Q directional 开溜, 后撤 and 回旋镖; W ground 空降 and 重击; E targeted 金蝉脱壳 and 绊索; passives 两段冲刺 and 撞着就刷新.
    Out.Add({TEXT("breakout_skirmisher"), TEXT("游击手"),
        {{TEXT("craft_q_directional")}, {TEXT("craft_w_ground")}, {TEXT("craft_e_targeted")}},
        {{TEXT("build_bolt"), ET::Skill, 0}, {TEXT("build_recoil"), ET::Skill, 0}, {TEXT("build_boomerang"), ET::Skill, 0},
            {TEXT("build_leap"), ET::Skill, 1}, {TEXT("build_heavy"), ET::Skill, 1}, {TEXT("build_vanish"), ET::Skill, 2},
            {TEXT("build_snare"), ET::Skill, 2}, {TEXT("card_double_dash"), ET::Body}, {TEXT("card_bump_reset"), ET::Body}},
        TEXT("stat_agility"), 26});
    Out.Last().Allocation = {{TEXT("stat_strength"), 13}, {TEXT("stat_physique"), 6}, {TEXT("stat_thick_skin"), 3}};
    // 铁壁 L16: Q self two 碰瓷护身 and 存着别浪费; W self 打回去 and 扎马步; E targeted 碰瓷 and 钩索; passives 皮糙肉厚 and 死扛.
    Out.Add({TEXT("breakout_counter"), TEXT("铁壁"),
        {{TEXT("craft_q_self")}, {TEXT("craft_w_self")}, {TEXT("craft_e_targeted")}},
        {{TEXT("build_guard"), ET::Skill, 0}, {TEXT("build_guard"), ET::Skill, 0}, {TEXT("build_shield_store"), ET::Skill, 0},
            {TEXT("build_hit_back"), ET::Skill, 1}, {TEXT("build_stance"), ET::Skill, 1}, {TEXT("build_flop"), ET::Skill, 2},
            {TEXT("build_hook"), ET::Skill, 2}, {TEXT("card_thick_hide"), ET::Body}, {TEXT("card_hang_on"), ET::Body}},
        TEXT("stat_thick_skin"), 26});
    Out.Last().Allocation = {{TEXT("stat_physique"), 13}, {TEXT("stat_strength"), 6}, {TEXT("stat_agility"), 3}};
    // 保龄球 L16: Q directional 重击, 人肉保龄球, 拿你当球踢 and 让子弹飞; W self 引力 and 隔山打牛; E targeted 钩索 and 刹不住车; passives 闷头撞到底 and 第三拳滚蛋.
    Out.Add({TEXT("breakout_bowler"), TEXT("保龄球"),
        {{TEXT("craft_q_directional")}, {TEXT("craft_w_self")}, {TEXT("craft_e_targeted")}},
        {{TEXT("build_heavy"), ET::Skill, 0}, {TEXT("build_bowling"), ET::Skill, 0}, {TEXT("build_ball_kick"), ET::Skill, 0},
            {TEXT("build_let_fly"), ET::Skill, 0}, {TEXT("build_gravity"), ET::Skill, 1}, {TEXT("build_ap_push"), ET::Skill, 1},
            {TEXT("build_hook"), ET::Skill, 2}, {TEXT("build_skid"), ET::Skill, 2}, {TEXT("card_head_down"), ET::Body},
            {TEXT("card_third_shove"), ET::Body}},
        TEXT("stat_strength"), 26});
    Out.Last().Allocation = {{TEXT("stat_brains"), 13}, {TEXT("stat_physique"), 6}, {TEXT("stat_agility"), 3}};

    // DEV build styles (流派): the terrain builds and the common-sense install rules in one click each. No AI takes them as a goal.
    const auto Style = [&Out](const TCHAR* Id, const TCHAR* Label, TArray<FLDBreakoutSkill> Skills, TArray<FLDBreakoutCard> Cards,
        const TCHAR* Stat, TArray<FLDBreakoutStat> Allocation)
    {
        Out.Add({Id, Label, MoveTemp(Skills), MoveTemp(Cards), Stat, 26});
        Out.Last().bAIGoal = false;
        Out.Last().Allocation = MoveTemp(Allocation);
    };
    // 墙球手: Q ground 筑墙 kicked with 拿你当球踢, 刹不住车, 弹弹乐 and 让子弹飞; W ground 筑墙 with 留痕 (fire) for 火墙; E directional
    // 推土机 and 重击 to shove walls; passives 挪地盘 and 第三拳滚蛋.
    Style(TEXT("breakout_wall_kicker"), TEXT("墙球手"),
        {{TEXT("craft_q_ground")}, {TEXT("craft_w_ground")}, {TEXT("craft_e_directional")}},
        {{TEXT("build_wall"), ET::Skill, 0}, {TEXT("build_ball_kick"), ET::Skill, 0}, {TEXT("build_skid"), ET::Skill, 0},
            {TEXT("build_bouncy"), ET::Skill, 0}, {TEXT("build_let_fly"), ET::Skill, 0}, {TEXT("build_wall"), ET::Skill, 1},
            {TEXT("build_ice"), ET::Skill, 1, ELDDemoElement::Fire}, {TEXT("build_bulldozer"), ET::Skill, 2}, {TEXT("build_heavy"), ET::Skill, 2},
            {TEXT("card_move_turf"), ET::Body}, {TEXT("card_third_shove"), ET::Body}},
        TEXT("stat_strength"), {{TEXT("stat_physique"), 13}, {TEXT("stat_agility"), 6}, {TEXT("stat_thick_skin"), 3}});
    // 封条手: a tape on every delivery. Q ground 警戒封条 with 烈焰 and 泼水 (蒸汽); W directional 警戒封条 with 电弧 and 寒霜 (碎冰);
    // E targeted 警戒封条 at the target's feet with 拉帮结派; passives 咒刃回响 and 浑身带电 (electric).
    Style(TEXT("breakout_tape_layer"), TEXT("封条手"),
        {{TEXT("craft_q_ground")}, {TEXT("craft_w_directional")}, {TEXT("craft_e_targeted")}},
        {{TEXT("build_tape"), ET::Skill, 0}, {TEXT("build_blaze"), ET::Skill, 0}, {TEXT("build_soak"), ET::Skill, 0},
            {TEXT("build_tape"), ET::Skill, 1}, {TEXT("build_spark"), ET::Skill, 1}, {TEXT("build_frost"), ET::Skill, 1},
            {TEXT("build_tape"), ET::Skill, 2}, {TEXT("build_gang"), ET::Skill, 2},
            {TEXT("card_spellblade_echo"), ET::Body}, {TEXT("card_live_wire"), ET::Body, INDEX_NONE, ELDDemoElement::Electric}},
        TEXT("stat_brains"), {{TEXT("stat_physique"), 13}, {TEXT("stat_thick_skin"), 6}, {TEXT("stat_agility"), 3}});
    // 锁定造物: every slot locked. Q 筑墙 at the target's feet with 一群人一起挨 and 送你个礼物; W 地雷 and 引力 under the target;
    // E 糖葫芦 and 电弧 (串串电 through the target); passives 按住了就放大 and 皮糙肉厚.
    Style(TEXT("breakout_lock_maker"), TEXT("锁定造物"),
        {{TEXT("craft_q_targeted")}, {TEXT("craft_w_targeted")}, {TEXT("craft_e_targeted")}},
        {{TEXT("build_wall"), ET::Skill, 0}, {TEXT("card_crowd_hit"), ET::Skill, 0}, {TEXT("build_gift"), ET::Skill, 0},
            {TEXT("build_mine"), ET::Skill, 1}, {TEXT("build_gravity"), ET::Skill, 1},
            {TEXT("build_skewer"), ET::Skill, 2}, {TEXT("build_spark"), ET::Skill, 2},
            {TEXT("card_pin_amp"), ET::Body}, {TEXT("card_thick_hide"), ET::Body}},
        TEXT("stat_brains"), {{TEXT("stat_physique"), 13}, {TEXT("stat_strength"), 6}, {TEXT("stat_agility"), 3}});
    // 冲锋手: the caster's own moves carry the build. Q self 开溜 with 站远点照样抽你, 糖葫芦, 让子弹飞 and 重击; W self 后撤 with 助跑 and
    // 绊索 (游击); E ground 空降 with 让子弹飞 and 重击; passives 两段冲刺 and 穿人而过.
    Style(TEXT("breakout_charger"), TEXT("冲锋手"),
        {{TEXT("craft_q_self")}, {TEXT("craft_w_self")}, {TEXT("craft_e_ground")}},
        {{TEXT("build_bolt"), ET::Skill, 0}, {TEXT("card_long_reach"), ET::Skill, 0}, {TEXT("build_skewer"), ET::Skill, 0},
            {TEXT("build_let_fly"), ET::Skill, 0}, {TEXT("build_heavy"), ET::Skill, 0},
            {TEXT("build_recoil"), ET::Skill, 1}, {TEXT("build_run_hit"), ET::Skill, 1}, {TEXT("build_snare"), ET::Skill, 1},
            {TEXT("build_leap"), ET::Skill, 2}, {TEXT("build_let_fly"), ET::Skill, 2}, {TEXT("build_heavy"), ET::Skill, 2},
            {TEXT("card_double_dash"), ET::Body}, {TEXT("card_pass_through"), ET::Body}},
        TEXT("stat_agility"), {{TEXT("stat_strength"), 13}, {TEXT("stat_physique"), 6}, {TEXT("stat_thick_skin"), 3}});
    // 拆迁队: Q ground 筑墙 with 拉帮结派 (the stake at the caster) and 拆开还有; W ground 拆迁队 with 重击 and 烈焰 (陨石); E directional
    // 推土机 and 拆迁队; passives 挪地盘 and 大块头有威慑.
    Style(TEXT("breakout_wrecker"), TEXT("拆迁队"),
        {{TEXT("craft_q_ground")}, {TEXT("craft_w_ground")}, {TEXT("craft_e_directional")}},
        {{TEXT("build_wall"), ET::Skill, 0}, {TEXT("build_gang"), ET::Skill, 0}, {TEXT("build_unpack"), ET::Skill, 0},
            {TEXT("build_demolish"), ET::Skill, 1}, {TEXT("build_heavy"), ET::Skill, 1}, {TEXT("build_blaze"), ET::Skill, 1},
            {TEXT("build_bulldozer"), ET::Skill, 2}, {TEXT("build_demolish"), ET::Skill, 2},
            {TEXT("card_move_turf"), ET::Body}, {TEXT("card_hulking_presence"), ET::Body}},
        TEXT("stat_physique"), {{TEXT("stat_thick_skin"), 13}, {TEXT("stat_strength"), 6}, {TEXT("stat_agility"), 3}});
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
        Target.Element = Row.Element;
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
