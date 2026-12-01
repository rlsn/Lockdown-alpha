# 对手 AI

服务器对手 AI 的输入边界与策略（`LDOpponentDirector`、`ALDOpponentController`、`LDOpponentPolicy`、`LDOpponentGateway`）。参数在 `content.json` 的 `AI.*`。

## 公平边界

- 每个 AI 只经 `LDOpponentGateway` 读两类输入：本人授权投影（自身资源、冷却、成长账本、候选）与该席位自己的 `FLDWorldView` 加 `PublicMatch`。
  可见对手的施法预警按真人能看到的公开施法读（`ReadCastWarnings`）；终局读公开的地盘、投递口与徽章标记。
- 不读隐藏敌人的坐标、血量或构筑，不读未揭示的空投落点，不读未目击营地的实时状态（只能按目录基准与公开野外阶段估算）。
- AI 的移动、攻击、施法、冲刺、构筑、商店与复活选点全部走与真人相同的准入，没有额外数值或跳过前摇。

## 策略要点

- **构筑只在休息与阵亡等待**（与玩家同一闸门）。AI 从不按具体技能 id 判断：槽位条款由 `EffectiveActive` 给出，与战斗 `ActiveOf` 同起点，经 `CompileCardActive` 叠上本人全部牌。
- **卡面**：`DeliveryScore` 只看本人构筑牌；至少高出 1 分才换，每个休息窗与每个野外段至多一次（`DeliverySwapRest`），不会来回切。
- **选牌与装牌**：构筑牌按 `BuildCardGain`、被动牌按 `PassiveGain` 同一把尺比较，安装可行性只用玩家规则 `LDProgression::CheckInstall`；
  被动越多下一张越不值，容量自然留给构筑牌。
- **质变目标**（`DrawBreakoutGoal`）：开局按 `AI.BreakoutChance` 抽一套 `LDBreakoutPresets` 样板，同房座位轮换使目标尽量不重复；样板指定的属性成为主属性且不被洗点。
- **加点**：按 `LDMilestones` 的点数（含已装牌的点）依次把主属性推到一档、二档，副属性推到一档、二档，再把主属性推到三档，之后均衡；
  商店差点时只退“备用点”：主副属性在三档之前一点不退，其他属性只退已达档位以上的点，从不跌破已达的档位。
- **野外**：低血撤退并拾取视野内血包 → 拦截公开目标 → 遭遇战与热搜 → 打野。**终局**（`TurfBody`）：携带时去最近投递口（有人蹲守改走另一处）→ 捡掉落徽章 → 追打携带者 → 伏击 → 去成本最低的地盘。
- **行走**：提交路径时比较绕开可见敌方地面状态的代价；前方撞上营地成员时绕行，封死时把挡路成员写进决策帧先打穿它（`LD_AI_BODY_DETOUR` / `LD_AI_BODY_BLOCKED`）。
- **躲预警**：覆盖脚下且即将落地的可见预警，用就绪的 D 冲出轮廓；生产 AI 每个预警按 `AI.DodgeChance` 判一次，构筑评估改为看见后等满反应时间。`LD_AI_DODGE` 记录每次结果与拦下原因。
- **自动强化实验**开启时，AI 会为宿主技能攒劲到门槛（有最长等待），见[自动强化实验](COMBAT_AND_GROWTH.md#自动强化实验)。
