# 对手 AI

服务器对手 AI 的输入边界与策略（`LDOpponentDirector`、`ALDOpponentController`、`LDOpponentPolicy`、`LDOpponentGateway`）。参数在 `content.json` 的 `AI.*`。

## 公平边界

- 每个 AI 只经 `LDOpponentGateway` 读两类输入：本人授权投影（自身资源、冷却、成长账本、候选）与该席位自己的 `FLDWorldView` 加 `PublicMatch`。
  可见对手的施法预警按真人能看到的公开施法读（`ReadCastWarnings`）；终局读公开的地盘、喷漆进度、交章点与徽章标记。
- 不读隐藏敌人的坐标、血量或构筑，不读未揭示的空投落点，不读未目击营地的实时状态（只能按目录基准与公开野外阶段估算）；别人的个人委托不可见。
- AI 的移动、攻击、施法、冲刺、构筑、商店与复活选点全部走与真人相同的准入，没有额外数值或跳过前摇；唯一的有意例外是经验加成 `AI.XPBonus`（见 [CONTENT_AND_BALANCE](../demo/CONTENT_AND_BALANCE.md)），用来抵消真人的经验优势。

## 策略要点

- **决策节奏**：按批准间隔错峰；慢帧不补跑多次，随后回到原相位。时钟算法见[错峰回归](../../Source/LockdownTests/Private/LDOpponentPolicyTests.cpp#L4243)。
  加入、死亡、复活与离开另外立即决策一次，不改相位；首个排定决策之前（开局的加入）不另行决策。
  单次 `Decide` 内按构筑内容复用 `EffectiveActive`、`BuildCardGain`、`SwapHostGain` 的结果，结果与逐次计算逐位一致。
- **构筑与玩家共用闸门**：接入见 [`DecideBuild`](../../Source/Lockdown/Private/AI/LDOpponentPolicy.cpp#L1748)。AI 从不按具体技能 id 判断：槽位条款由 `EffectiveActive` 给出，与战斗 `ActiveOf` 同起点，经 `CompileCardActive` 叠上本人全部牌。
- **卡面**：`DeliveryScore` 只看本人构筑牌，槽上牌的倾向（`CardLean`：区域、书包、陷阱偏投掷，弹道形状偏方向，护盾、治疗、增益、位移偏自身，
  控制与单体偏锁定）也计分，两张同向的牌才足以换；背包里的牌只在新卡面提供它要的词条时才算能救活；至少高出 1 分才换，每个休息窗与每个野外段至多一次（`DeliverySwapRest`），不会来回切。
- **攻击 / 战术专精**（原非攻击，`SelectNonAttack`）：槽上构筑牌至少三分之二是辅助牌（`IsSupportCard`）、没有需要“伤害”词条的牌，且另有槽在攻击时设为战术专精；
  辅助牌跌破一半或没有别的攻击槽时改回。只发 `ApplySetNonAttack` 在当前闸门下会接受的切换。构筑评估按同一编译结果读战术专精的冷却、劲耗与增益，
  按自己的五维点数编译白板的五维共鸣（`ComputeEffectiveActive`），技能频率按该槽最短复用间隔托底（`SKILL.<Q|W|E>MinReuseSec`）。
- **选牌与装牌**：构筑牌按 `BuildCardGain`、被动牌按 `PassiveGain` 同一把尺比较，安装可行性只用玩家规则 `LDProgression::CheckInstall`；
  被动越多下一张越不值，容量自然留给构筑牌。`BuildCardGain` 另计与宿主共享的词汇和卡面倾向，宿主上已有两张以上构筑牌时每多一张递减，牌因此分散到各槽。
  Phase 2E：`BuildCardGain` 比较的是同一编译（`CompileCardActive`）前后的技能，同名第 2 张按 65% 自然体现为更小的增益；配成或差一张配成的配方（共 30 个，含 Phase 2E 新增 10 个）照常加 `AI.RecipeScore` 或一半。二阶形态只是外观，AI 不额外加权。
  Phase 2E 第 2 部分：动作化构筑牌（7 个新 op 与 `hit_refund`、`juggle`）在牌分上各加 1，连珠炮按补发份额折进技能输出估值；回春（分段治疗）在敌方选手位于普攻距离内时不放；
  铁头功宿主在察觉到来袭爆发（`IncomingBurst`）时出手；碰瓷 / 打回去沿用原有的架招时机（敌方选手进入普攻距离或来袭技能将落时起架），已覆盖第三拳与冲刺贴身。营地成员的揍人续命不再计吸血。
- **闲置牌**（`IdleCards`：现在没有宿主、换卡面也装不上的背包里的牌）：够 `CardTradeCount` 张就三换一；不足时在休息窗卖出，阵亡等待中留着。
- **质变目标（流派）**（`DrawOfferBreakoutGoal` / `DrawBreakoutGoal`）：在 AI 第一次看到选牌（通常是开局 R0 的 `Opening` 选牌）时决定。先按 `AI.BreakoutChance` 掷一次（选手 id + 世代的确定性哈希）；通过后，从候选牌中挑出属于某套 `bAIGoal` 为真的 `LDBreakoutPresets` 样板的牌，按同一哈希确定性地选一张并直接选它（不跳过），流派取含这张牌的样板（多套时同样按哈希随机）。候选牌都不属于任何样板、或第一次选牌在 AI 看到前已结算时，退回旧规则：按 `AI.BreakoutChance` 抽一套样板，同房座位轮换使目标尽量不重复。之后选牌对流派牌加 `AI.BreakoutCardScore`，样板指定的属性成为主属性且不被洗点；流派决定前加点按构筑权重。
- **加点**：按 `LDMilestones` 的点数（含已装牌的点）依次把主属性推到一档、二档，再把体格推到一档（不让任何流派只靠基础生命作战），然后主属性推到三档（经验只到最后一段野外为止），再把副属性推到一档、二档，之后均衡；没有指定属性的质变目标时，主属性取构筑权重最重的相关属性，副属性取次重的；
  商店差点时只退“备用点”：主副属性在三档之前一点不退，其他属性只退已达档位以上的点，从不跌破已达的档位。
- **野外**：低血撤退并拾取视野内血包；未撤退时，只有缺血达到 `AI.OrbDetourMissingRatio`，或动量低于静息值 `MOMENTUM.Start` 达到该比例（高出静息值的动量空闲后会回落，不值得绕路）才离开差事去捡，营地战中不捡。已选的拾取目标只在“血未满或动量低于静息值”时保留；走去的路线已完成却仍停在拾取半径外（球在导航网格外，服务端不会发放）时，该球按寻路失败抑制，转去下一件差事，不在球旁原地等待。其余可选差事**统一打分**（`ChooseErrand`）：遭遇战、空投、小旗 / 擂台、二手商人、外卖柜、猎杀热搜各自先过原有资格门槛（血量、距离、等级差），再折算成“XP 当量 ÷ 所需毫秒”，与最佳营地的速率（`SelectCamp`）比较，只有严格高于打野才去做，同分按旧顺序。全部只用已批准数值：1 属性点按本级 `XPToNext ÷ PointsPerLevel`（满级按独立参数 `AI.MaxLevelPointXP`，与玩家的溢出阶梯解耦，`LDOpponentPolicy::PointValueXP`）折 XP；事件价值含 Phase 2D 头奖（小旗 `FlagRewardXP`、擂台 `ArenaRewardXP` + 夹在 5–7 的擂主点、按野外段的外卖 XP）；时间 = 直线步行 + 等待（空投落地、目标开放）+ 持有 / 读条 / 击杀时间（击杀按营地成本模型估算）。交战期望 = 胜率 × 击杀 XP（含等级差缩放与热搜悬赏，悬赏点数读公开的头顶赏金池并夹在 `REWARD.BountyPoints`–`BountyMaxPoints`）−（1 − 胜率）× 复活等待 × 打野速率；胜率用镜像代理 `自HP×自上限 ÷ (自HP×自上限 + 敌HP×敌上限)`，期望不为正不打；射程内期望为正的对手无论打野收益都打。营地战开始后只有交战能打断它。故空投离落地还早时，先刷附近营地还是守点取决于两者每秒价值（Phase 2D 外卖头奖变大后，L1 在落地前 45 s 守点已胜过身边的小野营地）。视野内的属性回血球（`point_orb` POI，差事 `Orb`、理由 `TakeOrb`）按 `ORB.PointOrbPoints` 点折 XP ÷ 步行时间参与同一打分；走到却没捡到（已达本事件限捡数）的球按到访间隔跳过；球不作为探索或撤离目标。不开亏本仗：血量低于 `AI.ResumeFarmHPBp` 时，不对新对手开战；可见对手当前血量高于自己时，也不开战。已在追的目标在预算内照追。获取半径内，若对手的当前血量和血量上限都高于自己，就以 `AvoidStronger` 撤离，打营地时也一样。打野选营时按（营地经验 + 公开标记首清属性点折 XP + 自己个人委托的奖励）÷（直线步行时间 + 估算清营时间）排序，标记不再无条件优先；委托只从自己的所有者视图读（`FLDOpponentSelf::Commission`），未完成未作废的大野委托营地加全额委托经验 + `COMMISSION.ElitePoints` 点，每个中野委托营地加中野奖励 + `COMMISSION.MidPoints` 点（Phase 2D 先清先结，任一座即完成），段末之后不加分；休眠营地（公开 `CampActivation` 里不在活跃池的）不进 POI，其后依次比较可见成员、上次到访、距离和 id。营地成本模型（`EstimateCampCost`）不只算普攻：`OwnOutput` 把连击均值、普攻暴击期望和各攻击技能（含已装构筑卡、冷却急速、区域脉冲、弹道的势大力沉飞行伤害）按冷却频率加总，动量不够时按普攻增益、战斗回复和技能命中回能等比压低施放频率，得到相对普攻的输出倍率；该倍率再乘在线修正 `OutputCorrectionBp`（打营地成员时按其可见血量下降 ÷ 解析预测的累计比，先验 300 HP，限制在 ×0.5–×2，覆盖灼烧、标记等未建模效果）。营地成员按其档位抽卡数 ÷ 营地卡池的期望持卡（`CampCardExpectation`）计入反伤、吸血、死战延时、集火攻速和追猎偷抗，使高档营地更贵。**终局**（`TurfBody`）：Phase 2F 起携带者位置只按声呐脉冲公开（读条或过热时实时），AI 与玩家读同一公开标记（`FLDEmblemView::PositionCm` 与 `Ping`），不读隐藏位置；终局路线 `ALDGameMode::GetFinalRoutes`（主路 + ≥400 cm 侧路）与加速带点位已在规则层提供，AI 决策重写在下一子任务。携带时去交章点读条（已在圈内而圈里有可见、不在保护中的对手时先打他清圈，因为有人在圈里读条会暂停） → 赶得及到期前就捡掉落徽章 → 可见携带者就追打，看不见且他比自己离交章点近就去交章点伏击 → 否则进地盘喷漆，圈内只打圈内喷漆进度最高的对手、不追出圈，不撤退。
- **F2 擂台是刷野优先级的例外**：收到全场预告后，用当前移速估算能否在截止前走到栏边，而非只看附近 25 米。血量够、来得及、且没有看见圈内对手比自己血量高时，愿意放下正在打的营地；仍会躲危险、应对眼前对手，其他差事仍可按收益胜出。只见一名可攻击对手时，会估算能否提前获胜。估值把 max(2, 圈内可见对手 + 1) 代入与结算共用的 `ArenaWinnerPoints`（基础点数加每满一组入场者 1 点），不读隐藏的入场人数。进圈后和玩家一样不能出栏：优先与圈内可见选手交战，低血也不会掉头去圈外回血；看不到可攻击的圈内对手时就自保或停步。
- **三幕野外（Phase 2B）**：公开目标是数组（`FLDOpponentPublicMatch::Objectives`）。F1 两面小旗时取离自己近的一面，已有对手在喷或在争的一面按多一个 `AI.ObjectiveReachCm` 计距离，所以两名 AI 会分头去两面旗（`ObjectiveTarget`）。
  F2 擂台开放时，公开的冷区肥柜（`bColdLocker` 的 `locker` POI，不受客观触达距离限制）按（`EXPLORE.ColdLockerRewardXP` + `ColdLockerPoints` 折 XP）÷（步行 + 开柜读条）与擂台和其他差事统一比较；普通快递柜目标不含冷区柜。
  F3 押运（差事 `Escort`，`EscortBody`）：自己扛着黑箱时无条件送往卸货口（理由 `CarryEmblem`；在口内有可见未受保护的对手时先打他清口，读条中只打射程内的人、不出口）；
  黑箱落地且来得及在失效前走到、在两倍触达距离内就去捡（`TakeEmblem`）；别人扛着时追打可见携带者（`ChaseCarrier`），看不见且他离卸货口更近就去口子伏击（`AmbushGate`）。
  押运估值 =（`OBJECTIVE.EscortRewardXP` + `EscortPoints` 折 XP）÷（步行 + 读条），别人扛着时减半。休整弹簧假人（`bRestDummy` 单位）不进 AI 的决策帧，不会被当作营地或对手。
- **热点选牌加权**（Phase 2B）：AI 选牌（`SelectCard`）读当段热点（野外读生效热点，休整读投票结果 `DailyVoted`），命中数据表 `AI.HotspotCards` 的行时，
  词条（`vocab`）或牌 id（`cards`）对得上的牌加该行 `score`（`HotspotCardBonus`）；目前两行：弹球机加重击 / 筑墙类，技能不要钱加回春 / 护盾类，各 3 分。
- **行走**：提交路径时比较绕开可见敌方地面状态的代价。身体行走时互相穿过（软碰撞，PO 2026-12-11，取代 B01 T03-02 的绕营地成员与“封死就打穿”），所以不再绕行或打穿挡路的营地成员；休息时也不再避让其他参赛者。
- **机制牌的用法**（`PickActivation`）：反制（碰瓷、弹回架势、抗位移）在对手贴近或预警将落时放；脱身、净化、护盾、治疗在需要自保时放；拴绳拉住普攻够不着的对手；后坐在自保且对手贴近时打完即撤；拉拽或换位把圈内喷漆者带出地盘、把对手留在自己脚下的敌方地面里或换进己方地面；二段冲回在自保且对手贴近时再按一次（战斗视图在窗口内让冷却中的键保持可按，决策帧据此记 `bBlinkBack`）。
- **连体婴**：被拴住时（公开的 `FLDDailyView::Tethers`）走不开对方，所以不逃：看得见搭档就打它，回血线以下也一样；看不见搭档时照常做差事，把对方拖着走。别人之间的绳不影响自己的选择。
- **躲预警**：覆盖脚下且即将落地的可见预警，用就绪的 D 冲出轮廓；生产 AI 每个预警按 `AI.DodgeChance` 判一次，构筑评估改为看见后等满反应时间。`LD_AI_DODGE` 记录每次结果与拦下原因。
- **弹道预判**（`AimAt`、`LDOpponentPolicy::LeadPoint`）：方向技能的弹道瞄向目标在弹道到达时的位置：目标脚下 + 观测速度 ×（前摇 + 按本技能编译弹速算的飞行时间，迭代两次，至多 `MaxLeadMs`）。
  前摇取编译后的值，已含重招承诺窗（Phase 2C，`ApplyCommitWindow`），AI 的施法节奏与构筑评估读同一前摇。
- **推人与撞墙估算**（Phase 2C）：AI 目前没有自己的推人几何预判；规则侧的抗推（`LDCombatSourceRules::PassivePushKeepBp`）与钉墙结果
  （`WallImpactOutcome`）是纯函数，留给 2F「推人调用含抗推 / 钉墙的统一几何预判」直接调用；抗推已含重装接盘（`HeavyCarryResistBp`，并入 `PassivePushResistBp`）。
  速度只来自本 AI 自己的决策帧（`ObserveMotion`）：同一可见区间（句柄与 epoch 相同）、相隔不超过 `MaxLeadSampleGapMs` 的两次目击的脚下位移，上限 `MaxLeadSpeedCmPerSec`；离开视野或换了可见区间即忘，第一次看到或静止的目标瞄脚下。不读隐藏位置、输入或路径。
  其他投送（锁定、投掷、锥形、直线）仍按原规则瞄准。
- **自动强化实验**开启时，AI 会为宿主技能攒劲到门槛（有最长等待），见[自动强化实验](COMBAT_AND_GROWTH.md#自动强化实验)。
- **交章拦截**：合格守方占圈是暂停，不是清零。未抗断的有效眩晕或携带者实际出圈才使其重读；不能从击退命中推断读条已断，钉墙（Phase 2C，非眩晕）同样不断读。`TurfBody` 仍按公共徽章与可见对手选目标，不获得对手的隐藏移动轨迹。
- **决策样本**：用 `.\Scripts\RunDemoOpponentCheck.ps1 -Telemetry -Accelerated -MatchCount 5 -AICount 7 -LogCmds "LogLDAI Verbose"` 运行 DEV 遥测对局时，每次决策额外记录一条 `LD_AI_SAMPLE schema=1`；运行 `python -B Scripts\ExportOpponentDecisionSamples.py <Telemetry.log>` 可导出为 `DecisionSamples.jsonl`。样本只含 AI 自己的生命、等级和 XP、公开阶段、可见对手 / 营地成员数量与最近距离、公开事件摘要，以及所选模式、原因、身体 / 构筑动作和公共 POI；不记录隐藏对手状态。每行含比赛时间和累计 XP，可按 `contender + gen + life + t_ms` 排序，并以相邻样本 XP 差值作短期成长结果代理。模式、原因、动作字段是 `LDOpponentPolicy.h` 中对应枚举的数值。该日志是离线分析数据，不会改变决策；UE 日志默认级别不显示它。
