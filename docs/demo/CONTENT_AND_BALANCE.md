# 游戏内容与数值

所有运行数值、卡牌、配方、营地、Boss 与显示文本只在 `SourceData/Demo/content.json` 维护；本页只写读那份文件时推不出来的约定。
产品规则见 [App Spec](../APP_SPEC.md)。当前数值按下文[平衡目标](#平衡目标)做过基于代码公式的离线校准，尚未经实机试玩验证。

## 按任务查内容

| 要找 | 在 `content.json` 的哪里 |
| --- | --- |
| 基值、节奏、事件时刻、终局、AI 参数 | `parameters`，按前缀：`STAT.*`、`SKILL.*`（技能成长、冷却下限、按槽最短复用间隔 `SKILL.<Q|W|E>MinReuseSec`、王牌·E 原生聚能 `SKILL.Ace*`、白板五维共鸣每点 `SKILL.BlankScale*PerPoint`、筑墙总长上限 `SKILL.WallLengthCap`、战术专精的劲耗 / 冷却比例与统一增益、势大力沉的弹速档与飞行伤害 / 击退上限）、`MOMENTUM.*`、`MATCH.*`、`REST.*`、`SHOWDOWN.*`、`TURF.*`、`CAPTURE.*`、`OBJECTIVE.*`、`AIRDROP.*`、`DAILY.*`、`AFFIX.*`、`EXPLORE.*`、`RUNE.*`、`LEADER.*`、`CAMPMARK.*`、`COMMISSION.*`（个人委托）、`CAMP.*`、`FIELD.*`、`LIFE.*`、`REWARD.*`、`ELEMENT.*`、`CARDS.*`、`SHOP.*`、`COMBAT.*`（含 Phase 2C 的重招承诺窗 `COMBAT.Commit*`（含重推门槛 `COMBAT.CommitDisplaceCm`）、钉墙 `COMBAT.Pin*`、被动抗推下限 `COMBAT.PassivePushKeepFloor`、Mechanics phase 2 的基础撞墙反弹 / 撞人带开 `COMBAT.WallReboundRatio` / `BodyCarryRatio`、墙升起 `COMBAT.WallRiseSec`、造物同时存在上限 `COMBAT.CreationLiveCap`、弹簧陷阱弹飞 `COMBAT.TrapLaunchCm` / `TrapLaunchSec`、冲刺打墙 `COMBAT.DashWallStrikeADRatio`、馊削盾 `COMBAT.RotShieldCut`）、`MILESTONE.*`、`GROUND.*`、`AI.*`、`EMPOWER.*`、`PRESENTATION.*`（含方向弹道的速度外观分档 `PRESENTATION.Flight*`、重招危险框 `PRESENTATION.ThreatFar*` / `ThreatFrameLiftCm`） |
| 公式与跨域政策的选择 | `formulas`、`policies`（下节解释） |
| 角色、白板卡面、五维 | `character`、`abilities`（12 行 `craft_<q|w|e>_<卡面>`；方向白板裸弹速 4,000 cm/s，弹速牌都在它上面合成；Phase 2A 三槽骨架：Q 冷却 4.0 s / 劲耗 20 / 前摇 −15%，W 5.5 s / 25 / 射程与作用半径 +12%，E 8.0 s / 35，锁定与自身卡面按同比例保留溢价）、`stats` |
| 被动牌与构筑牌 | `cards`（`form: body` 被动牌，`form: build` 构筑牌；`vocab`、`requires`、`craft_cost`、`effects`） |
| 配方名 | `recipes`；名称与图标在同 id 的 `display` 行 |
| 营地、野怪、Boss | `camps`、`boss` |
| XP 阈值、槽数 | `progression` |
| 名称与说明文本 | `display`（`<id>.name` / `<id>.description`，占位符由类型化字段实时求值；P3-D 牌行另有可选的 `foot_text` 底栏与 `detail_text` 悬停补充行，见下文[设计约定](#设计约定)） |

## 表示与失败语义

- **定点**：资源与属性点精确到 0.01（P2，int64 百分之一点），比例 / 倍率精确到 basis points，作者秒数必须能精确换成整毫秒，
  派生冷却与间隔向上取整毫秒。距离一律按脚点中心 XY 厘米，不加减胶囊半径。
- **非法输入整次拒绝**：范围、分母、精度与有限性先验证，失败时保持旧的有效状态与产物；不用 Clamp 掩盖 NaN、溢出或缺字段。
- **属性夹取**：构筑投影把每项属性夹到 `STAT.<属性>.Min/Max`，被夹掉的部分不生效，不拒绝构筑或加点。同一次变更只投影最终来源集合一次。
- **截止时间**：`ReadyAtMs = ceil(OccurredAtSeconds × 1000) + DurationMs`，不能先 floor 起点而提前到期；就绪比较用原始时间或安全的 floor 当前毫秒。

## 公式与政策

`formulas` 与 `policies` 的值是枚举名，含义如下（实现在 `LDTacticalRules`、`LDAttributeProjection`）：

| 键 | 含义 |
| --- | --- |
| `StatProjection` / `StatStacking` | 基值、等级、五维点、已装牌与临时来源的 flat 先相加，同类 percent 相加后乘一次；参赛者生命上限在截断前再整体乘 `1 + STAT.MaxHP.LevelAmpPerLevel × (等级 − 1)` |
| `Resistance` | `D × 100 / (100 + R)`，R 是目标唯一的抗性（`STAT.Resist`）；只有一种伤害，没有类型克制、负抗与穿透 |
| `Crit` / `CritSampling` | 每个普攻 AttackId 抽一次；倍增普攻主击的整个伤害包（含随它合并的强化普攻包）；技能不暴击（例外由牌写明） |
| `Damage` | 原始量（一次命中的所有伤害分量合成一个包）→ 暴击 → × Π(1 + Σ同源加成) → 按减免前的量扣盾 → 余量按抗性（含破防）减免 → 向下取到 0.01 → 扣生命。报告伤害另按整包减免后向下取到 0.01，不是实扣盾值与实扣生命之和。不设最低 1 点伤害；乘积有技术上限 `DAMAGE.FactorTechCap` |
| `AttackIntervalMs` / `AttackWindupMs` | 前摇在出手前被打断退还已提交节拍；到出手时刻才失效的挥空照常消耗 |
| `CooldownMs` | `ceil(1000 × BaseCD × 100 / (100 + 急速))`，只在成功释放时计算，不低于 `SKILL.CooldownFloorSec` |
| `Regen` / `RegenIntegration` | 按权威时间积分，保留亚 P2 余数；先按旧速率积分到变更时刻再换新速率 |
| `ResourceMaxChange` | 当前值 `floor(old × newMax / oldMax)`；活体正血缩到 0 时整笔拒绝（`NumericUnderflow`） |
| `XPToNext` | 线性递增，从 `XP.SteepFromLevel` 级前一级起每级再加 `XP.SteepExtraPerLevel`，升到 `XP.TailFromLevel` 级及以上时每级再固定加 `XP.TailExtraPerLevel`；阈值表 `progression.xp_thresholds` 必须与参数一致 |
| `DeadChoiceCommit` | 阵亡中可选牌、加点、装牌，只改保留构筑 |
| `ReleasedEffectSourceLoss` / `SourceLeave` | 施放者死亡后已释放效果按原期限继续；正式离局立即取消未结效果，已提交的不回滚 |
| `InvalidAggressionProtection` | 进攻意图通过鉴权与去重后立即解除复活保护，之后即使被拒也不恢复 |
| `LifestealBasis` / `LifestealRecursiveTriggers` | 按实扣生命（不含护盾吸收与溢出）；治疗、反伤与周期伤害不再次触发吸血或命中效果 |
| `ShieldPolicy` | `StackToLatestExpiry`：没有层级，各来源盾值叠成一个盾，到期取最晚一次；伤害先扣整盾，打空整盾才计一次打破 |
| `RootBlocks` | 定身禁止移动与冲刺，不把移速改成 0 |

## 设计约定

- **牌面文字**（P3-D）：牌正面 `description_text` 按渲染后的字数（每个占位按 1 级面值替换，读不出的按 4 个字算，标点各算一字）不超过 20 字，
  不用「…」；五张元素构筑牌（烈焰、寒霜、泼水、电弧、馊掉）正面不再带「装在本体上时…」，底栏 `foot_text` 不超过 9 字（「装本体第二拳挂烫」），完整原句「可装技能；装在本体上时，改为普攻第二拳起挂上这个元素。」写进 `detail_text`；
  其余边界写进 `detail_text`。三处合起来必须覆盖旧描述的每条规则；`foot_text` 与 `detail_text` 只能出现在牌行，不写数字与占位符。离线门禁 `CheckOfflineContracts.py` 的 `check_card_faces` 守正面 20 字、底栏 9 字、省略号与元素尾巴。
- **没有稀有度**：每张牌强度预算相同，抽取只看兼容性（[发牌位策略](../APP_SPEC.md#44-构筑牌)），不看强弱；同名份数叠加不设上限（第 2 张起按 `CARDS.DuplicateCopyShare` 计，配方要求的张数除外），按时间或命中攒层的效果用 `max_stacks` 限每份的层数。不再有限 1 的牌（产品决定 2026-12：`exclusive` 键已移除，只有缺必要前置才不能装）。
- **组合上限（待 PO 确认）**：劲耗超过 `MOMENTUM.Max` 的技能仍可装、从满劲条释放，超出部分折成额外冷却，费率暂复用分期的
  `MILESTONE.InstallmentSecPerMomentum`（当前 0.15 秒 / 劲，即超出 30 劲多 4.5 秒冷却）——这是沿用现有参数的假设，未新增内容参数，**需 PO 确认费率**；
  血契每次付的生命封顶最大生命 90%（代码常量 `LDSkillCraft::MaxCastHealthBp`），且至少留 1 点生命、从不拒放；单次释放最多 48 个弹道或扇形落点（`LDSkillCraft::MaxProjectilesPerCast`，纯防崩）。
  梭哈与血契同装时梭哈的放大不低于 ×1（血契付了劲耗，梭哈花掉的劲条可能不足一份劲耗）。
- **上限只有三种**：成长、攻速、偷速、伤害增长与每击收益这类“胡牌”乐趣不设低上限，只受 `STAT.*.Max`、`DAMAGE.FactorTechCap`、释放倍率 ×10 的求值域这类技术边界约束；
  新加限制只在三种情况下：①保住对手的操作（减速不能减到动不了），②一张低投入的牌让一整个流派在数学上必输，③帧率与递归（造物数量、同源区域叠加）。
  每击效果宁可把单张牌的数值定小，也不加每秒上限。
- **被动牌只定义流派**：只改普攻、冲刺、身体，或写一条跨技能规则；`delivery_amp` 这类放大只出在构筑牌上、只作用于宿主。
- **构筑牌的区域**一律 0.5 s 一跳（两个导入器都要求一致），多份首尾相接。`craft_cost` 各项必须为正。
- **词汇**的位序是原生 `ELDCardVocab`；技能的词汇由编译器按元素、投送、控制、位移与护盾推出，界面不显示词汇。
- **威胁语法**（设计语言，不是运行时分类）：T1 接触 / 锁定、T2 预判、T3 反应、T4 高威胁 / 承诺（须留反制入口）、T5 区域 / 阵地（可绕开或拆除）。
- **野怪**不学技能、没有劲；除小野 HR 外每第 3 次释放用锁定几何的预警技能替代普攻。所有小野种类都必须能被一级裸普攻打过。
  六档由弱到强为小野 Low、准中野 Mid、中野 High、准大野 Upper、大野 Elite、远古 Ancient（原生枚举值只追加，排序用 `LDCampGrowth::TierRank`）；
  准中野复用小野 / 中野的技能模式，准大野复用中野 / 大野的；同档 3 种共享每营数量与经验；符文掉率 `RUNE.*Drop` 按这六档严格递增。
- **内容校验要求**：空投落地表严格递增、每份在下一份公告前消失、最后一份在第三段野外结束前消失；Boss 出现早于退场、退场不晚于终局；
  热搜圆偏移不超过半径；标记营地公开时刻落在段内；`COMMISSION.FirstSegment` 是 1 到限时野外段数之间的段号，`COMMISSION.BaseXP` 为正，`COMMISSION.MidRewardRatio` 在 (0, 1]；`AI.XPBonus` 在 [0, 1]，对手 AI 得到的每笔 XP（营地、委托、击杀、事件）按该比例放大（向下取整），真人不受影响。
- **新增或调整数值**先提方案，经用户批准后只改 `content.json` 并沿 Sync 进入运行输入（[数据修改](../DEVELOPMENT.md#数据修改)）。

## 2026-12-15 Phase 2 试调（已批准：arena、base）

- 擂台胜者属性点 = `OBJECTIVE.ArenaPoints` + 向下取整（结算锁定的不同入场人数 ÷ `OBJECTIVE.ArenaEntrantsPerPoint`）。基础 3 点，每满 2 人加 1；2–8 人依次为 4、4、5、5、6、6、7 点。不改变胜者判定。
- Q/W/E 四种投送的自带 `damage.base` 按 `SKILL.BlankDamageGrowthPerLevel` 线性成长（20.5%/级，L16 ×4.075，向下取整到 P2），再合入牌和构筑修饰。`SKILL.GrowthPerLevel` 仍为 9%/级，装牌附伤、治疗、护盾等沿用原规则。此轮未调整经验或规划时间。

## 2026-12-16 Phase 2A 三槽分化与战术专精（总方案已批准）

- 三槽骨架写进 `craft_*` 行：方案的「基础冷却 / 劲耗」取投掷与方向卡面（原 5 s / 25）的值，锁定与自身卡面按同比例保留原溢价——Q ×0.8 / ×0.8（锁定 4.8 s / 24），W ×1.1 / ×1（锁定 6.6 s / 30），E ×1.6 / ×1.4（锁定 9.6 s / 42）。
  前摇 −15% 按毫秒向下取整（0.25→0.212、0.2→0.17、0.15→0.127 s）；W 射程、落点、内圈、弹道与自身半径 ×1.12。按比例保留溢价是对方案的解读，待 PO 确认。
- 最短复用 `SKILL.QMinReuseSec` 1.7 / `WMinReuseSec` 2.4 / `EMinReuseSec` 3.5 s；王牌·E `SKILL.AceShapeScale` 1.3、`SKILL.AceWallStunSec` 0.65 s
  （Review1-A 用户拍板统一为 0.65 s，取代方案 01 节 0.5 s 与 02 节「0.6–0.8 s」两种写法）。
- 战术专精 `SKILL.NonAttackCostRatio` 0.5、`SKILL.NonAttackCooldownRatio` 0.7、`SKILL.NonAttackGainRatio` 0.45（替换旧的按卡面补偿表，旧键已删）。
  「区域面积 +45%」按面积计（Review1-A）：圆形 / 径向尺寸（区域与落点半径及内圈、扇形射程、陷阱触发圈、造物的身体与墙长）乘 √1.45 ≈ 1.2042
  （`LDSkillCraft::RadiusDeltaBp`，按 bp 取整，面积 ×1.4501）；只有一边随区域变的条带（弹道 / 直线的宽度、胶带长度）乘 1.45，覆盖面积同样 +45%。
- 白板五维共鸣 `SKILL.BlankScale<维>PerPoint`：体格 2、脸皮 3、力道 9、脑力 10、身手 9（2026-12-21，见下「第三批」；此前五维都取 6）。

## 2026-12-16 Phase 1 P1-C 单一权威几何与筑墙上限（拍板项 2，用户已批准）

- 越杀越大（`DAILY.GrowPerKill` 0.08/层、`DAILY.GrowMaxStacks` 10，数值不变）统一作用于自身范围、地面冲击（及内圈）、每层持续区域与方向弹道半宽，
  按该日规则原语义「区域半径」份额线性乘半径（不是面积加成，不开方）；预览、危险框与命中同读 `ReleaseGeometryOf`，详见[战斗与成长](../systems/COMBAT_AND_GROWTH.md)。
- 筑墙总长上限 `SKILL.WallLengthCap` 1.35：墙身加两端厚度的总长随区域最多长到合成时的 1.35 倍（`build_wall` 440 + 2 × 30 = 500 cm → 675 cm），超出只缩墙身。
  方案原文「不超过基础宽度 1.35×」按墙的总长度（与阻挡体、所有者视图 `WallLengthCm` 同一口径）实现。
- 地面冲击的 `outer_ratio`（0.6，三个投掷卡面的内外圈都是 220 / 246.4 cm，外圈减伤在正式对局从未生效）已从数据、schema、导入与规则删除；整圈同伤。
  唯一行为差异：默认关闭的自动聚能实验（`EMPOWER.Enabled` 0 / `-LDEmpower`）只放大冲击外半径，此前多出的外环按 60% 结算，现在同伤。
  `inner_radius` 保留，仅作落点预告的内圈标记（观察协议要求非零）。

## 2026-12-16 Phase 2C 战斗语法底座（总方案已批准）

- 重招承诺窗 `COMBAT.CommitProjectileSec` 0.35 / `CommitGroundSec` 0.45 / `CommitLockSec` 0.5 s。重招判定（Review1-A 用户拍板，与表现层
  `PRESENTATION.ThreatDisplaceCm` 150 cm 解耦）：王牌·E 释放、显式硬控 / 抓投（眩晕、落点中心眩晕、换位、拴绳），或推 / 拉至少
  `COMBAT.CommitDisplaceCm` 320 cm。只有重招进入承诺窗前摇下限与危险框扫描；扇形归「地面 / 自环」窗。
  影响：快手·Q / 战术·W 上的普通推人牌（重击 200 cm、引力 180 cm、钩索 220 cm）恢复原前摇（快手·Q 方向 + 重击 0.17 s）；两张重击在锁定上（330 cm）
  或炮弹配方（400 cm）仍是重招；王牌·E 方向前摇 0.2 → 0.35 s 不变。威胁档（命中特效的重档）仍按 150 cm。
- 钉墙 `COMBAT.PinMinRemainingCm` 80 cm、`COMBAT.PinSec` 0.25 s；冲击伤害 `COMBAT.PinImpact` 30 + `COMBAT.PinImpactADRatio` 0.3 × AD——方案未给伤害，
  沿用拿你当球踢 `push_crash` 现有撞击数值（与牌自带撞击伤害相加）。升级眩晕：拿你当球踢沿用其 `wall_stun` 0.6 s；王牌·E 原生聚能 `SKILL.AceWallStunSec`
  0.65 s（Review1-A 统一值）；重做版千斤重锤第三拳沿用其 `heavy_mallet` 0.6 s。
- 「馊掉」`COMBAT.RotShieldCut` 0.5（新护盾），治疗仍 `COMBAT.RotHealCut` 0.25。
- 被动抗推 1 ÷（1 + Σ），下限 `COMBAT.PassivePushKeepFloor` 0.58；大块头有威慑每档 `knockback_cut` 0.1 不变（4 档 → 保留 71%，约 7.3 档触底 58%）。
- 危险框 `PRESENTATION.ThreatFarCm` 400、`PRESENTATION.ThreatFrameLiftCm` 4；压暗系数 `PRESENTATION.ThreatFarDim` 0.4 为假设，方案只写「压暗」，待 PO 确认。

## 2026-12-16 Phase 2E 第 1 部分：卡牌系统层（总方案已批准）

- 预输入尾端：`COMBAT.PreInputCooldownTailSec` 0.3 s（2026-12-18 流畅性决策由 0.2 s 放宽）、`COMBAT.PreInputControlTailSec` 0.25 s。冷却按「下一次可用」算（多次充能取第一格回来；最短复用已在 `ReadyAtMs` 里）；
  硬控按施法门（定身只拦位移技）判断。仍受 450 ms 预输入保留时长约束，所以两个阈值都必须小于 0.45 s（`DemoContent.py` 校验）。
- 同名双卡 `CARDS.DuplicateCopyShare` 0.65：同一位置（同一技能或本体）上同名牌的第 2 张起，按 65% 计算强度数值（基值、系数与比例、推拉冲距离、眩晕与减速时长）；
  已配成配方要求的那几张按整张算。层数、半径、间隔、角度、速度、门槛、形状倍率（`reshape`/`flight`）和成本（`craft_cost`、`hp_cost`、`control_guard` 的保留比例）不打折。
  自定义字段的 op（`CustomFields`）也按 65% 计强度项（Review1-A）：`stat_scale` 的比例与助跑重击的推距上限（窗口不变）、`self_buff` 的减伤 / 属性 / 分属性包、
  `empower_basic`、`triggered_shield`、`delivery_amp`、`skill_crit`、`speed_factor`、`skate_blade` 与三张成长牌的属性；元素、落点 / 陷阱的
  形状比例不打折。连珠炮第 2 张不加发数，把它的每发份额按 65% 加到第 2 发起的每一发上（2026-12-20 起 25% + 16.25% = 41.25%，不超过整发）。「数值」的范围是对方案的解读，待 PO 确认。
- 二阶形态跃迁：没有配方要求时，一个技能上有 2 张同名牌即进入二阶形态（`LDCastLook::Evolved`），释放时出手特效 ×1.25、脚下金圈、无副色时取金色副色，并叠一声升调的亮音；
  每局每个技能第一次以二阶形态释放时，本人额外播放升级金浪与升调号角。方案没写具体形态，这里只做通用的音画升档，待 PO 确认。
- 千斤重锤：门槛沿用卡上 `threshold` 1.2 次/秒、换算沿用 `convert_ratio` 0.3%/1%（方案的「溢出攻速」理解为超过这道线的部分——全局攻速上限
  `STAT.AttackSpeed.Max` 5 次/秒实际很难超过，牌会形同虚设），只加到第三拳的伤害与推距，新增 `max_ratio` 1.0（取原第三拳必暴 ×2 的收益量级），
  新增 `wall_stun` 0.6 s（第三拳被钉墙时改为真眩晕）。取消第三拳必暴。第三拳的推人仍要靠其它牌（第三拳推人等）。换算系数与上限待 PO 确认。
- 掏兜单拳限 1 层：同一次主普攻（同一动作 token）在同一携带者、同一窗口内只积 1 层，额外打击、骑乘伤害与派生副本不积层；满层 `MILESTONE.PickpocketStacks` 2 层不变，
  过热持章者 `MILESTONE.PickpocketOverheatStacks` 1 层即掉（Phase 2F 已接入 `LDMilestones::PickpocketStacksToKnock`）。
- 再来一遍：重放不再让施法者重摆出手姿势（角色残影），也不再让技能栏闪金；牌名提示与日志保留。
- 新增 10 个双卡配方（参与配方的牌从 16 张增至 35 张；不含下一子任务要重做的 14 张牌）。效果全部用已有 op、数值取现有配方同量级，待 PO 逐条审阅：

| 配方 | 牌 | 投送 | 效果（已有 op） |
| --- | --- | --- | --- |
| 炼狱 `recipe_inferno` | 烈焰 + 沉肩闷撞（原别站这儿） | 任意 | 沉肩闷撞的区每 0.5 s 挂 1 层灼烧（`zone_burn`，同火墙） |
| 蒸汽 `recipe_steam` | 一波接一波 + 腌入味 | 任意 | 半径 220 cm、3 s 的潮湿区，区内减速 20%（`zone` + `zone_wet` + `zone_slow`，参照雷暴 / 护城河） |
| 陨石 `recipe_meteor` | 空降 + 留痕 | 投掷 | 落点的敌人被震开 180 cm（`knockback`，重击为 200 cm） |
| 调包 `recipe_switcheroo` | 乾坤大挪移 + 金蝉脱壳 | 任意 | 命中眩晕 0.5 s（`stun`，绊索为 0.8 s） |
| 扒手 `recipe_pickpocket` | 夺劲 + 拴狗绳 | 任意 | 命中减速 30%、2.5 s（`slow`，与拴绳时长一致） |
| 串串电 `recipe_live_skewer` | 糖葫芦 + 传染 | 方向 | 命中挂感电（`electrify`），电弧再跳 3 个 450 cm 内的敌人，每跳伤害为上一跳的 60%（`chain_bounce`） |
| 放血枪 `recipe_blood_bull` | 血本 + 让子弹飞 | 方向 | 飞行物再穿 2 人，后面的人挨 60%（`projectile_pierce`，撞城锤为 8 人 100%） |
| 火水两重天 `recipe_fire_and_water` | 顺手 + 炸得更响 | 任意 | 触发元素反应时回 10 劲，最多回本（`reaction_momentum`，炸了回本为 15） |
| 清泉 `recipe_spring` | 见者有份 + 盾厚拳硬 | 任意 | 释放时解掉自身减速（`dispel_slow`） |
| 铁桶阵 `recipe_bulwark` | 反弹板 + 扎马步 | 任意 | 释放时给 80 + 0.2 AP + 0.6 抗性的护盾，持续 4 s（`shield`）；护盾被敌方选手打破时把 300 cm 内的敌人推开 250 cm，护盾撑到到期没破则返还剩余冷却的 50%（`guard_rebound`） |

  前 9 个沿用 2026-12-09 因缺 op 撤下的配方 id 与图标（图标主题对应）；铁桶阵是新 id，图标由铁壁配方图标加反弹板构筑图标角标合成（`SourceData/UI/ui_icons.json` 来源说明）。

## 2026-12-16 Phase 2E 第 2 部分：14 张牌动作化重做（总方案已批准）

规则见 [战斗与成长](../systems/COMBAT_AND_GROWTH.md)。方案给出的数值照写；方案没给的按下表「假设」取，待 PO 确认。

| 牌 | 数值 | 假设 / 说明 |
| --- | --- | --- |
| 连珠炮 `build_rapid_fire` | 0.3 s 内共 3 发（攻速 ≥ 1.2 次/秒 时 4 发），第 2 发起每发 25%（2026-12-20 由 40% 下调）；锁定超出 1.2× 射程断连 | 第 4 发门槛沿用千斤重锤 1.2 次/秒；每发份额沿用该牌旧 40%；「随准星」（Review1-A）：第 2 发起在发射时刻读施法者最新瞄准——玩家客户端在连射窗口内节流同步准星方向与地面点，AI 实时跟踪目标的预判位；未同步时沿按键瞄准；投掷地毯间距 = 爆炸半径（沿最新投掷方向）；自身脉冲不断连 |
| 手感火热 `build_hot_hand` | 方向 ≥65% 射程、投掷内圈 40%、自身外环 70–100%、锁定背身，只对首个目标必暴 | 原 `stat_scale crit` 撤掉 |
| 碰瓷 / 打回去 | 第三拳：免伤、清连段、减速 30% 0.6 s；技能：眩晕 0.6 s（碰瓷原值） | 减速量 30%（`CARDS.StanceCounterSlow`）方案未给；打回去接冲刺同第三拳不眩晕，碰瓷接冲刺眩晕 |
| 铁头功 `build_iron_head` | 抗性附伤在对方前摇 / 冲刺 / 挥拳时 ×2，并清对方连段 | — |
| 再给我来一下 `build_refresh` | 返还 40%，「×」4 s；无「×」的选手 85%，同槽 4 s 一次 | 不越过最短复用下限 |
| 吨位碾压 `build_tonnage` | 附伤 5% 最大生命（2026-12-20 由 9% 下调）；血量百分比领先时震退 160 cm、减速 30% 1.5 s | 减速沿用冻一下 `build_frost` 的 30% / 1.5 s |
| 回春 `build_mend` | 治疗 50 + 10% 最大生命：先给 35%，2.5 s 内未挨选手直击补足 65% | — |
| 护身 `build_guard` | 盾被敌方选手打破时 300 cm 内推开 200 cm；到期未破返还 45% 冷却 | 气浪半径沿用 `EMPOWER.GuardBurstRadiusCm` 300 cm |
| 揍人续命 `card_punch_heal` | 第三拳命中选手回 4.5% 最大生命，野怪减半 | 营地成员装这张牌不再回血（营地牌只有普攻、没有第三拳选手目标），待 PO 确认 |
| 一群人一起挨 `card_crowd_hit` | 范围 ×1.25；每多 1 名敌方选手 +20%，上限 +60% | 宿主须有范围 |
| 脑子转得快 `build_quick_brain` | 3 s 内下一个其他槽技能劲耗 −50%～−75% | 冷却急速 0 → `STAT.CooldownHaste.Max` 线性插值；报价、可用判定、AI 与服务器扣费读同一折后价（Review1-A） |
| 补一脚 `build_juggle` | 滑行 +0.25 s；落地补伤 25%、空中 50%、窗口 0.75 s 不变 | — |
| 越杀越猛 `card_kill_streak` / 熟能生巧 `card_muscle_memory` / 越用越顺手 `card_practice` | 叠层 ×1.35；阵亡失去当前 35%，不低于峰值一半 | 助攻 0.5 层也 ×1.35 |

视听提示（2E-3，表现层，不改数值）：吨位碾压持有者在可压制目标血条旁看到「重锤」小标；脑子转得快优惠窗口内另两槽绕青色电弧；手感火热瞄准预览带金色甜区刻线（锁定技能只在命中时提示）；
「×」画在目标脚下留 4 s，回春气环与追击环跟随身体、状态结束或碎裂即消失（见 [VFX](../systems/VFX.md)、[视野与界面](../systems/VISION_AND_UI.md)）。未实机验证。
`stat_scale` 的 `crit`、`momentum` 两项不再有牌使用（字段保留）。

## 2026-12-16 Phase 2D 经济与饥饿猎场（总方案已批准）

- **等级曲线**：`XP.BaseToNext` 110、`IncreasePerLevel` 43、`SteepExtraPerLevel` 49、`TailExtraPerLevel` 602，按原曲线形状整体放大到 L16 = 9,000 XP（原 7,365）。累计阈值 L1–L16：
  0、110、263、459、698、980、1,305、1,673、2,084、2,538、3,084、3,722、4,452、5,876、7,392、9,000。
- **野怪阶段经验** `CAMP.GrowthRewardXPRatioPerStage` 0.25 → 0.15（Review1-C 再降到 0.12）；个人委托奖励随之下调（Phase 2D：F2 大野 326 / 中野 195，F3 427 / 256；Review1-C：F2 306 / 183，F3 387 / 232）。
- **满级溢出阶梯**：`GROWTH.MaxLevelPoints` 1、`MaxLevelPointsXP` 1,500、`MaxLevelPointsXPStep` 1,500：第 k 个溢出点比上一个多需 1,500 × k XP（累计 1,500、4,500、9,000……）。
  AI 对满级后 1 属性点的估值改读独立参数 `AI.MaxLevelPointXP`（750），不随玩家阶梯变化（`LDOpponentPolicy::PointValueXP`）。
- **饥饿猎场**：`CAMP.ActivePerSegment` 32、`ActiveHotspotShare` 0.4、`ActiveMinHigh` 4、`ActiveQuadrantUpper` / `ActiveQuadrantLower` 各 1（Review1-C：`ActiveQuadrantLower` 2）、`HotspotSmokeLeadSec` 15。热点为当段小旗点或擂台旗杆；名册不足 32 座时全开。
- **事件头奖**：小旗 `OBJECTIVE.FlagPoints` 2 + `FlagRewardXP` 220（Review1-E：300）、弹 `FlagOrbs` 2 颗；擂台擂主沿用「3 + 每满 2 人 +1」再夹在 `ArenaPointsMin`–`ArenaPointsMax`（5–7）、`ArenaRewardXP` 400（Review1-E：550），
  达标参与者（圈内对圈内对手至少 `ArenaFloorDamage` 点伤害；Phase 2D 占位 1，Review1-C 校准为 180）保底 `ArenaFloorPoints` 2；黑箱押运 `EscortPoints` 4 + `EscortRewardXP` 550（Review1-E：680）、`EscortOrbs` 3；
  画饼老板 `reward_xp` 800 + `REWARD.BossStatPoints` 2 点（不再五维各加），`BOSS.OrbDelaySec` 1.2 s 后爆 `BOSS.Orbs` 4 颗，每人限捡 `BOSS.OrbPickLimit` 2；
  天降外卖 `AIRDROP.RewardXP` / `RewardXPF2` / `RewardXPF3` 220 / 380 / 550（Review1-E：260 / 440 / 620）+ 2 点、`AIRDROP.Momentum` 80（满劲）、`MoveSpeedSec` 8。
  属性回血球 `ORB.PointOrbPoints` 1、散布半径 `ORB.ScatterRadiusCm` 300（占位）；回血量与寿命沿用清营回复球。
- **单段事件软顶** `FIELD.EventPointSoftCap` 6、`EventPointOverflowRatio` 0.5：同一野外段同一人的事件点数超过 6 后超出部分折半向下取整。
- **委托点数** `COMMISSION.ElitePoints` 2、`MidPoints` 1；先清先结。
- **热搜赏金池**：`LEADER.SurvivalPointSec` 90 改为蓄池周期；`REWARD.BountyPoints` 3 为池下限、`BountyMaxPoints` 5、`BountyAssistWindowSec` 8、`BountyAssistPoints` 2（在普通助攻点之外）。
- 待 PO 确认的解读：老板「+2 点」按未分配属性点；外卖 220/380/550 按野外段；外卖「满劲」按 `AIRDROP.Momentum` = `MOMENTUM.Max`；小旗与押运的球不限捡；离榜清池；街口烟柱在小地图与世界内（Review1-B：热点坐标上的琥珀色环与升腾粒子，半径取热区半径）都有；
  快递柜 / 肥柜数值未改（留给 2B）。以上均未实机验证。

### Phase 2B 三幕心流（2026-12-16）
- **F1 双点小旗**：数值不变（`OBJECTIVE.FlagPoints` 2 + `FlagRewardXP` 220、`FlagOrbs` 2），两面各自结算。
- **F2 擂台战意** `OBJECTIVE.ArenaCooldownHaste` 0.2：圈内学会技能冷却 ÷ 1.2（按急速解读「加快 20%」，即约 −16.7% 时长；技术下限与 `SKILL.*MinReuseSec` 兜底）。参与保底阈值 `ArenaFloorDamage`：2B 沿用 2D 占位 1 点，Review1-C 校准为 180 点圈内对圈内伤害。
- **冷区肥柜** `EXPLORE.ColdLockerRewardXP` 550、`ColdLockerPoints` 2（方案未给数，取外卖最高档 550 XP + 2 点；读条与停留沿用快递柜）。
- **F3 违禁黑箱押运** `OBJECTIVE.EscortSec` 55（Review1-B，原 45）、卸货口路长 `EscortDockMinCm` / `EscortDockMaxCm` 4000 / 5500、双路线间距 `EscortRouteSeparationCm` 400（占位）；读条、口子半径、拾取半径沿用 `TURF.DeliverSec` 2.5、`DeliveryRadiusCm` 250、`PickupRadiusCm` 150；奖励 4 点 + 550 XP（Review1-E：680）+ 3 颗球；超时碎裂不发头奖，只在箱子最后位置爆 `OBJECTIVE.EscortExpireOrbs` 2 颗球（Review1-B）。
- **休整弹簧假人** `REST.DummyMinCm` / `DummyMaxCm` 300 / 1200、`DummyResetSec` 1.5；判圈半径用 `TURF.DeliveryRadiusCm` 250。
- **AI 热点选牌** `AI.HotspotCards`：弹球机（击退 / 撞墙词条，重击、筑墙）、技能不要钱（治疗 / 护盾词条，回春、护盾）各 +3 分（权重为占位）。
- 待 PO 确认：急速解读、保底阈值、肥柜数值与「防弹」只作外观（受伤与硬控照常打断）、双路线间距、权重 3、假人只在 R1–R3；以上均未实机验证。

### Phase 2F 终局双路猫鼠与五维三档终局联动（2026-12-16）
- **声呐脉冲**：`CHASE.SonarPulseSec` 3.5、普通持章 `CHASE.SonarDelaySec` 0、跑没影沿用 `MILESTONE.GhostDelaySec` 6；进交章圈读条或过热即实时显形，实时刷新沿用旧标记的 0.5 s 节奏（代码常量，非平衡数）。
  终局徽章与 F3 黑箱共用 `FLDCarrierLocator::Sonar`。
- **双路线**：`CHASE.RouteSeparationCm` 400（与 F3 卸货口的 `OBJECTIVE.EscortRouteSeparationCm` 同值，各自一项）；两端豁免 = 间距 + 交章圈半径（同遍历审计）。
- **加速带** `final_boost_*`：持章 `CHASE.BoostCarrierSec` 4.0、`BoostCarrierSpeedRatio` 0.35（Review1-B，原 2.5 s +25%）并免疫 `BoostSlowWards` 1 次减速；追兵 `CHASE.BoostSec` 2.5、`BoostChaserSpeedRatio` 0.1 不变。
  方案未给踩点半径与追兵时长，按 `TURF.PickupRadiusCm` 150 判踩上、追兵时长保持 2.5 s（复审只改持章者）；每次踩上（进入）触发一次，站着不重复；移速加成与其他移速加成相加（基础移速 × (1+Σ)）。
  免疫只挡他人施加的移速减速（`ELDControlKind::Slow`），攻速减速不算。待 PO 确认。
- **8 秒不推进过热**：`CHASE.OverheatStallSec` 8、`OverheatProgressCm` 500、`OverheatGateDistanceCm` 1200、`OverheatLifeBurnScale` 2；掉章层数 `MILESTONE.PickpocketOverheatStacks` 1。
  路程用地图注册表完整步行路径（每 0.25 s 测一次），12 m 以内不计；硬控（定身、眩晕、缴械、嘲讽、沉默）与正被击退时暂停计时（不清零）；路程测不到时也只暂停。F3 黑箱以卸货口为目标同样适用。
- **画地为牢终局联动**：`MILESTONE.ZoneChannelHoldSec` 2.5（同一区域对同一持章者每波累计上限）、`ZoneChannelCooldownSec` 6（从生效起算，同一波内每名持有者）。只用于终局交章，F3 黑箱不受影响（方案只写终局）。待 PO 确认。
- **重装接盘终局联动**：`MILESTONE.HeavyCarryPushCutRatio` 0.35，折成被动抗推一项 cut/(1−cut)≈0.538 并入 1/(1+Σ)，`COMBAT.PassivePushKeepFloor` 0.58 下限照常。
  「波」在终局已有定义：一枚徽章从铸出到交付或过期即一波（`FLDTurfRush` 的徽章序号）；掉了再捡回同一枚仍是同一波。推与拉都算受推；只在推动真正生效（非扎马步、非稳定期）时用掉。
- **加速带零地编**（2F-2）：地图没放 `final_boost_*` 时，每条有侧路的地盘 → 交章点路线在侧路离开主路处往侧路方向至少一个踩点半径（`TURF.PickupRadiusCm` 150）、且离主路至少 800 cm（`LDFieldEscort::PadMainClearCm`，Review2）、在地盘圈与交章圈外的第一个合法地面放一个，落座时只停在横坡、纵坡与台阶都平整的踩面上（推导规则见[关卡创作约束](../LEVEL_AUTHORING_CONTRACT.md)）；放了任一 `final_boost_*` 就只用地编点。L_Demo 目前没放，加速带由推导生成。
- 以上均未实机验证。

### Review1-B 终局北坡双加速带、F3 押运限时与卸货口外推（2026-12-16，用户拍板）
- **坐标系**：世界 -Y 为正北（`LDMinimap::NorthYawDeg`，小地图固定正北同此）；L_Demo 窄桥北侧 Y≈-750 一线的海岸就是北坡侧路（此前“往南绕”的说法是错的）。
- **咽喉倒推法** `CHASE.RouteThroatCm` 3200：只封主路交章端豁免之前的最后 32 m 咽喉，侧路从咽喉往回找第一个不沿主路折返的分岔口（L_Demo 预期在窄桥东口）。
- **双加速带** `CHASE.BoostTwinDetourCm` 3500：侧路比主路长 35 m 以上时，侧路入口（窄桥东口切北坡）之外再在侧路离开主路那段的中段直道（北坡海岸）推导第二块；持章踩上 4.0 s +35% 移速、免减速 1 次，追兵 +10% 不变。
- **切北坡不误判过热**：侧路走廊（`CHASE.RouteSeparationCm` 400 内）里沿侧路剩余路程缩短 `CHASE.OverheatProgressCm` 500 即算推进（规则层与 AI 防过热直奔同一判定）。
- **行进中遇堵切路** `AI.RouteSwitchBacktrackCm` 800：取代原「分岔口 + 300 cm」的起跑锁死；还没走过分岔口 8 m（窄桥不可逆段）且主路前方被堵就切北坡。
- **F3**：`OBJECTIVE.EscortSec` 55；超时碎裂 `OBJECTIVE.EscortExpireOrbs` 2 颗属性回血球（不发 4 点与 550 XP）；卸货口外推 `EscortDockPushMinCm` / `EscortDockPushMaxCm` 80 / 200、步长 `EscortDockPushStepCm` 40（步长为执行者取值，方案未给）、街心净空 `EscortDockCoreClearCm` 140；绕点找不到第二条路线时用路线格网判定。
- 推导与判定未改 L_Demo；实机结果见对应遥测报告。

### Review1-C 2D 经济调优包、逆风追赶、F2 擂台与断粮修复（2026-12-16，用户拍板）
- **错峰解锁** `CAMP.EliteOpenSegment` 2 → 3：F2 只开准大野，大野点位在 F2 仍按准中野替身出战，F3 与远古同开；F2 因此没有大野挂牌，个人委托的大野路线在 F2 无营可派、按既有规则作废（只剩中野路线），F3 照常。
- **四象限保底** `CAMP.ActiveQuadrantLower` 1 → 2：有小野点位的象限先保 1 座小野、再保 1 座准中野（`LDCampActivation::Plan`）。
- **经验**：`CAMP.GrowthRewardXPRatioPerStage` 0.15 → 0.12；高阶野怪单只 `reward_xp` 准大野 150 → 125、大野 450 → 360、远古 810 → 650；`AI.XPBonus` 0.38 → 0.22；
  击杀选手 `REWARD.PlayerXP.Base` 70 → 95、`PerLevel` 20 → 28；助攻 `REWARD.AssistXPRatio` 0.30 → 0.45（以上 Review1-E 再调，见下）。
- **温和逆风追赶**：落后当前在场选手中位等级（偶数人取中间两人的平均，向下取整的级差）`REWARD.CatchupXPMinLevelGap` 3 级起，自己亲手的野怪击杀（含老板、二手商人）与地图事件 XP 另加
  `REWARD.CatchupXPRatioPerLevel` 15% / 级（3 级 +15%、4 级 +30%），封顶 `REWARD.CatchupXPRatioMax` 45%（Review1-E：25% / 级、封顶 75%）；只放大 XP，不额外送属性点或卡牌（升级照常给的点与牌除外），击杀 / 助攻选手不追赶；
  加成按基础 XP 计，与 `AI.XPBonus` 相加；`LD_REWARD` 行的 `catchup_xp=` 记加成量。属性回血球本身不带 XP，所以拾取它不触发追赶（指令原文「拾取事件属性 / 回血球」按地图事件 XP 解读，待 PO 确认）。
- **悬赏助攻 XP** `REWARD.BountyAssistXPPerPoint` 95（Review1-E：65）：悬赏助攻者（阵亡前 `BountyAssistWindowSec` 内）另得 赏金池点数 × 95 XP（每层 = `REWARD.PlayerXP.Base`，协调者取值；Phase 4R 用户批准 65 为定值）。
- **F2 擂台**：`OBJECTIVE.ArenaMinOpenSec` 12（开笼后 12 s 内不因最后幸存者或空笼提前结算）、`OBJECTIVE.ArenaFloorDamage` 1 → 180。
- **AI**：`AI.LeaderHuntMaxLevelGap` 2 → 5；`AI.ArenaStayCapSec` 18（擂台期望留圈上限）、`AI.ArenaOutmatchMaxHPRatio` 1.6（笼外只被血量上限高于自己 1.6 倍的圈内对手劝退）、
  `AI.CampFinishHPRatio` 0.35、`AI.BehindCampReserveHPRatio` 0.05、`AI.OpenWeakTargetHPRatio` 0.7（规则见 [对手 AI](../systems/OPPONENT_AI.md)）。
- 以上未实机验证（遥测结果见对应报告）。

### Review1-E 经验来源重配与 F3 卸货口驱逐（2026-12-16，用户拍板）
- **野怪单只 `reward_xp`**：小野 16 → 24、准中野 60 → 84、中野 96 → 128、准大野 125 → 155、大野 360 → 440、远古 650 → 780（老板 800 不变）。
  离线营地池（`Scripts/CheckOfflineContracts.py` 的 `camp_pool_xp`）22,860 → 30,285 XP，回归上限 `CAMP_POOL_CEILING_XP` 26,300 → 34,800（约高 15%）。
- **对战经验**：`REWARD.PlayerXP.Base` 95 → 65、`PerLevel` 28 → 19；`REWARD.AssistXPRatio` 0.45 → 0.30；`REWARD.BountyAssistXPPerPoint` 95 → 65（仍等于 `PlayerXP.Base`）。
- **逆风追赶**：`REWARD.CatchupXPRatioPerLevel` 0.15 → 0.25（3 级 +25%、4 级 +50%），`REWARD.CatchupXPRatioMax` 0.45 → 0.75。
- **事件头奖 XP**：小旗 `OBJECTIVE.FlagRewardXP` 220 → 300、擂台 `ArenaRewardXP` 400 → 550、押运 `EscortRewardXP` 550 → 680；
  天降外卖 `AIRDROP.RewardXP` / `RewardXPF2` / `RewardXPF3` 220 / 380 / 550 → 260 / 440 / 620。点数、球数与冷区肥柜 550 XP 不变。
- **F3 卸货口（方案 A）**：F3 窗口（预告到收箱）内有普通快递柜的 `locker_*` 不再被卸货口筛选剔除；抽中后开局即驱逐该点上与窗口相交、未开启的普通快递柜
  （`FLDLockerState::EvictStockedFor`，日志 `LD_LOCKER_EVICTED_FOR_DOCK`），窗口内不再补货（快递柜每局只抽一次），这局普通快递柜因此少一个；F2 冷区肥柜与其余快递柜不变。
  目标：遥测 6/6 局 `LD_OBJECTIVE_PLAN act=f3 ... fallback=0`。
- 以上未实机验证。

### Phase 2F 终局 AI 参数（2026-12-16）
- **打断底牌解禁**：`AI.ReserveReleaseHPRatio` 0.3（方案批准值：残血 <30%）、可斩杀目标 `AI.ReserveExecuteHPRatio` 0.25（方案未给数，按可见血量占比，占位）。
- **冲圈 ETA 余量** `AI.ChannelEtaMarginSec` 0.25（一个决策间隔，占位）；**死章余量** `AI.DeadEmblemMarginSec` 1（占位）。
- **堵桥 / 缠斗人数** `AI.RouteBlockCount` 2、`AI.BridgeBrawlCount` 2（方案批准值：≥2 人）；判定离主路距离 `AI.RouteBlockRadiusCm` 300（占位，约桥宽加一个身位）。
- **脉冲后变向窗口** `AI.PulseTurnWindowSec` 1（占位，须不超过一个声呐周期）；**防过热直奔** `AI.CarryStallGuardSec` 5（占位，须早于 `CHASE.OverheatStallSec` 8，导入时校验）。
- **设伏 / 拦截偏移**：交章口设伏点离圈边 `AI.AmbushGateOffsetCm` 500、截击与复活点预判领先 `AI.InterceptLeadCm` 600（均占位）。
- 以上占位值待 PO 确认；未实机验证。

## 2026-12-17 Phase 4 A8 经济微调与 P4-A 五维牌池均衡（总方案已批准）
- **A8 经验**：高三档野怪单只 `reward_xp` 准大野 155 → 140、大野 440 → 395、远古 780 → 700（小野 24、准中野 84、中野 128 不变）；击杀选手 `REWARD.PlayerXP.Base` 65 → 75、`PerLevel` 19 → 22。
  离线营地池（`camp_pool_xp`）30,285 → 29,191 XP，回归上限 `CAMP_POOL_CEILING_XP` 34,800 → 33,600（仍约高 15%）。`REWARD.BountyAssistXPPerPoint` 仍为 65，不再等于 `PlayerXP.Base`（Phase 4R 用户批准保持 65）。
- **五维归属**（115 个稳定 id 不变，只改 `stat`）：体格 12 → 19（馊掉、筑墙、推土机、蓄力、空降、双摊位、梭哈）、脸皮 14 → 19（浑身带刺、拴狗绳、地头蛇、夺劲、拆迁队），
  别站这儿原地升级为身手牌【沉肩闷撞】（区不变、炼狱照常点燃，另加 200 cm / 0.2 s 击退），合计脑力 31 : 身手 25 : 力道 21 : 脸皮 19 : 体格 19。
  方案写的 29 : 25 : 21 : 19 : 19 合计 113，与 115 张不符；按方案列出的划归 + 沉肩闷撞归身手得到上面的 31（Phase 4R 用户批准 31 : 25 : 21 : 19 : 19）。
- **脸皮护盾**：护身 `resist_ratio` 0.5、盾厚拳硬 0.3（各为 `ap_ratio` 的 2 倍），拴狗绳附一层 `resist_ratio` 0.6、2.5 s 的护盾，存着别浪费的保底盾另加 `resist_ratio` 0.5；**筑墙** `max_hp_ratio` 0.1（墙生命另加施法者最大生命的 10%）。Phase 4R 用户批准这组取值。
- **休整机制包**：第 1 位的机制构筑牌另含自身位移（冲刺、跳跃、后撤）与战术架招 / 反弹（`LDProgression::IsMechanismBuild`）。机制池 20 → 28 张，脑力占比 60% → 32%（离线等权估算）；
  三抽零本家牌概率（等权、不计宿主与协同权重）：体格休整包 69.9% → 51.2%、机制包 74.7% → 54.7%，脸皮休整包 64.2% → 53.6%、机制包 59.4% → 49.4%。
- **新配方 30 → 34**（效果全部用已有 op，数值取现有配方同量级，待 PO 审阅）：

| 配方 | 牌 | 投送 | 效果（已有 op） |
| --- | --- | --- | --- |
| 封街夜市 `recipe_night_market` | 筑墙 + 挤开 | 投掷 | 墙立着时墙边 220 cm、6 s 的拥挤区，区内减速 35%（`zone` + `zone_slow`，参照护城河） |
| 腐骨重拳 `recipe_rotten_fist` | 馊掉 + 吨位碾压 | 任意 | 命中眩晕 0.5 s（`stun`，同调包） |
| 街头讹人 `recipe_shakedown` | 拴狗绳 + 护身 | 任意 | 释放后 2.5 s 谁也推不动你（`displace_resist`，与拴绳时长一致） |
| 滚刀刺猬 `recipe_thorn_ball` | 浑身带刺 + 扎手 | 本体（`"delivery": "body"`） | 反伤再加 15%（`thorns`，扎手为 25%） |

  滚刀刺猬是第一个本体配方：两张都是本体牌，按本体槽位匹配（`LDSkillCraft::BodyRecipes`），效果作为多一张本体牌的行生效（`CollectCardEffects`）；
  本体配方只加本体牌 op、不收费、不铺地面，任何技能投送都不匹配它（Phase 4R 用户批准滚刀刺猬按本体配方实现）。四个新配方的图标由两张构成牌的图标（第二张作角标）合成，已由 `ImportDemoArt.ps1 -Mode ImportUI` 导入。
- **街头摆件 `PROP.*`**（P4-D，用户已批准）：撞碎保留推距 0.7、消防栓湿 2.5 m / 水地 4 s、过载引信 0.65 s / 3 m / 1 层灼烧、冰柜冰面 3 m / 4 s 与 20 劲球，
  净空：旗杆 9 m、交章圈 6 m、窄桥净宽 5 m。
- **Phase 4R L_Demo 街具布置**（`LDPropLayout`，开局时由服务器确定性生成，不改 `.umap`）：`PROP.LayoutCount` 14 处、`PROP.LayoutKeepClearCm` 800（街具外沿离出生点、营地、快递柜等锚点的最小距离，执行者取值）、
  `PROP.LayoutLaneClearCm` 600（街具正面保留的可走通道宽度）；碎渣总寿命 2.5 s（1.85 s 起淡出 0.65 s）。完好街具计入寻路绕行造物（`LDPathSteering`）。
- 以上未实机验证。

## 2026-12-17 配方 1C 质变升级（PO 已批准）

- 一个技能可同时配成多个配方，全部生效；被另一个已配成配方严格包含的让位（`LDSkillCraft::MatchRecipes`，奇点取代黑洞）。一份牌可同时计入多个配方。
- 成方免代价：配方的组成牌在该技能上不付 `craft_cost` 的额外劲耗、绑定生命与额外前摇；冷却、自身减速与易伤照付，血契的 `hp_cost` 照付（`LDSkillCraft::WaiveCraftCost`）。
- 34 个配方的 `effects` 全部重做为明显强于一张普通构筑牌的质变效果（只用已有 op，数值以 `content.json` 为准）；黑洞、炼狱、火墙不再是同一行 1 层区域灼烧。
  配方牌不提高发牌权重（发牌保持纯随机）。配方豁免（PO 2026-12）：配方送的眩晕、推拉等控制不把技能算成重招，快手·Q / 战术·W
  配成地雷阵、陷坑、陨石等仍保持原前摇；只有投送白板自身与装上的构筑牌（以及王牌·E）决定重招。
- 以上未实机验证。

## 2026-12-18 配方扩充（PO 已批准配方表与数值）

- 34 → 44 个配方；本体配方 1 → 3 个，凑成几个就生效几个（`LDSkillCraft::BodyRecipes`）。没进任何配方的构筑牌 43 → 29 张。
- 原则：新配方和重做的配方不加新眩晕，也不做纯加伤；碎冰、腐骨重拳去掉了眩晕。连环叉沿用鱼叉的撞墙眩晕，同时配成时顶替鱼叉。
- 重做：铁壁（存入护盾，盾破炸开）、碎冰（命中处结冰面、滑行）、扒手（拴住期间每次命中减其他技能冷却）、清泉（溢出治疗变护盾）、腐骨重拳（锁定 / 方向技能弹射）、滚刀刺猬（推人撞墙弹回）。
- 只给配方用的 8 个 op（`LDCombatRecipes.cpp`）：`leash_haste`、`catch_refund`、`tab_heal`、`juggle_refund`、`stance_burst`、`burst_again`、`body_rebound`、`ice_dash`。`tether` 另加可选 `count`（一次释放拴几个人）。

| 配方 | 牌 | 投送 | 效果 |
| --- | --- | --- | --- |
| 乒乓 `recipe_ping_pong` | 回旋镖 + 弹弹乐 | 方向 | 来回多穿 3 人；打中过人、返程落点 150 cm 内接住，返还剩余冷却 25%（每次释放一次） |
| 全中 `recipe_strike` | 人肉保龄球 + 推土机 | 方向 | 推力传递 70% → 100%；每多打到一个选手伤害和推力 +15%，上限 60% |
| 套娃 `recipe_matryoshka` | 送你个礼物 + 拆开还有 | 投掷 | 粘人摆件炸开后跳到一个挨炸的人身上，0.8 s 后在他身边再炸：3 人、50%、350 cm |
| 隔山打牛阵 `recipe_mountain_cow` | 蓄力 + 隔山打牛 | 任意 | 推完再滑 250 cm，撞到的人接 70% 推力 |
| 连环叉 `recipe_double_harpoon` | 钩索 + 重击 + 绊索 | 方向 | 鱼叉的撞击与破防，多穿 1 人（50% 伤害），同时拴住 2 人 2.5 s；甩出去的人穿过第一个人时也撞晕他 |
| 讨债 `recipe_debt_collector` | 记在账上 + 亡命之徒 | 锁定 | 记账 +20%、时长 6 s，残血增伤 +4%；兑现时按账回血 50% |
| 追身 `recipe_pursuit` | 说到就到 + 补一脚 | 锁定 | 换技能追打命中，返还本技能剩余冷却 50% |
| 假摔 `recipe_fake_fall` | 碰瓷 + 打回去 | 自身 | 架招 +0.6 s；挡下第一下时把 300 cm 内的敌人推开 250 cm |
| 滚远点 `recipe_get_lost` | 第三拳滚蛋 + 闷头撞到底 | 本体 | 推出去的人撞墙弹回 80%，最多 2 次（与其他弹回取强，不相加）；弹回不另计一次推，不消耗连推递减 |
| 冰上漂 `recipe_ice_drift` | 冲刺留痕 + 溜冰场 | 本体 | 冲刺冰带 260 cm 宽、8 s；在自己的冰面上起冲刺，冲刺冷却 −30% |

- 离线估算（同级站桩、全中、目标三分之一点数加体格、无抗性加点）：乒乓在 6 级约 6.5 s 击杀；全中打 2 / 3 / 5 人平均伤害 ×1.08 / 1.15 / 1.30；讨债比只装两张牌高 15%（满血）到 40%（残血）。
- 10 个新图标由已有图形重新上色拼成。以上未实机验证。

## 2026-12-20 机制第二轮：反弹板对自己的飞行物
- 反弹板 `build_escort` 也照板面反弹主人自己其他招的飞行物（立板的那次释放除外），弹回后仍算主人的、不打折、打不到主人；不新增数值，板边直接弹回仍用 `COMBAT.BoardEdgeOnRatio`，总反弹次数仍是 `MaxFlightReflections` 2 次。卡面详情文字随之补充。

## 2026-12-20 全真人假设的数值重审（用户批准「fix all」）
依据：[Lockdown 数值打磨分析报告](https://claude.ai/artifact/J5LL6Rvu5BrYFGqN6bhBWt)。排除只在真人对 AI 时出现的现象（等级落后、复活等待、过早满级、AI 经验加成），只按同级对位公式、规则代码与真人自己的刷野数据调整。
- **越用越顺手** `card_practice` 的 `skill_growth` 每层 0.03 → 0.0075（×1.35 后每次命中选手约 +1%）：仍是每命中一名选手一层、不封顶，成长速度从熟能生巧 / 越杀越猛的 10–25 倍降到约 3 倍。
- **放血** `recipe_bloodletting` 的 `hp_paid_damage` 2 → 1，且所有 `hp_paid_damage` 只按付出生命中不超过生命上限 10% 的部分换算（`LDSkillCraft::MaxPaidHealthDamageBp`）：劲耗 60 的技能附伤从自己生命的 36% 降到 10%，约两发白板技能；血本 `build_blood_money` 单装（付 3%）不受影响。
- **吨位碾压** `build_tonnage` 的 `max_hp_ratio` 0.09 → 0.05：L16 全体格三槽吨位的输出从不加点的 ×1.93 降到约 ×1.5，有效生命 ×2.12 不变。
- **连珠炮** `build_rapid_fire` 第 2 发起每发 `ratio` 0.4 → 0.25：3 发合计 ×1.5、4 发 ×1.75（原 ×1.8 / ×2.2），回到单牌预算上沿。
- **再来一遍** `card_encore` 的 `auto_recast.damage_ratio` 0.6 → 0.5。
- **大野 / 远古攻击 ×1.5**：大野（`monster_advisor`、`monster_auditor`、`monster_client`）126 → 189，远古（`monster_director`、`monster_final_client`、`monster_property`）182 → 273。真人整段野外挨野怪的伤害只有自身生命的 0–1.25 倍、从未死于野怪，抢大野要有代价。
- 不做的项：营地段中补刷（新机制，节奏意图未定）、终局未满级击杀也给点数（与「未满级仍在终局升级」的既有设计冲突），见报告。
- 以上未实机验证；离线契约通过。

## 2026-12-20 第二批：全真人假设的数值重审（用户「全都合并成一个PR全部修复，你拿主意就行」）
- **释放倍率相加、封顶 ×3**：梭哈 ×2.5、蓄力 ×1.8、亡命之徒、揍一下记一笔 ×2 原来相乘到 ×10，三张一起 ×9 能一招打死同级；改为增量相加、合计最多 ×3（代码常量 `ReleaseGrowthCapBp`）。
- **追打上限**：黏上了 `card_sticky_fists` `max_stacks` 50 → 15；吸血鬼 `recipe_vampire` 每层 0.05 / 0.02 → 0.04 / 0.015、`max_stacks` 50 → 15；追打减速另封顶 35%（`ChaseSlowCapBp`）。
- **三槽伤害**：W 白板伤害 ×1.3（方向 130 + 1.3 AP，投掷与自身 105.3 + 1.17 AP，锁定 97.5 + 0.975 AP），E ×1.8（180 + 1.8 / 145.8 + 1.62 / 135 + 1.35）。原来 E 每秒伤害只有 Q 的 50%、每点劲只有 57%。
- **牌的成长** `SKILL.GrowthPerLevel` 0.09 → 0.15：牌上的固定伤害、护盾、治疗与配方行原来每级只涨 9%，L16 护身盾从白板一发的 79% 掉到 44%；现在 L16 ×3.25（原 ×2.35）。
- **体格系**：大块头有威慑 `card_hulking_presence` 的 `tonnage_crush` 0.06 → 0.03（野怪 0.15 → 0.08），`hp_step` 400 → 800；揍人续命 `card_punch_heal` 0.045 → 0.025。
- **拆甲** `COMBAT.BreachResistRatio` 0.12 → 0.08（满 5 层砍 40% 抗性，原 60%）。
- **商店** `SHOP.CardPrice` 3 → 5，构筑牌三选一 `SHOP.SkillPointPrice` 3 → 5（否则三选一比单买还便宜）；`CARDS.SkipPoints`、`CARDS.SellPoints` 1 → 2。
- **终局击杀** `SHOWDOWN.KillMomentum` 100 → 40、`SHOWDOWN.KillHealMaxHPRatio` 0.35 → 0.2（击杀点数无上限不变）。
- **老板** `monster_dean` 生命 5,500 → 11,000。
- **再给我来一下** `build_refresh` 与游击 `recipe_guerrilla` 的新目标返还 `fresh_ratio` 0.85 → 0.6。
- **离线检查** `Scripts/CheckOfflineContracts.py` 的 `check_balance`：三槽每秒与每劲伤害差不超过 ×1.3、牌的成长不低于白板成长的一半、追打移速与无视抗性份额、续命、按生命上限的附伤、连珠炮追加与终局击杀回劲的上限。
- 不改：牌池五维张数 31 : 25 : 21 : 19 : 19（Phase 4R 用户批准）。
- 以上未实机验证；离线契约与原生规则测试见 PR。

## 2026-12-21 第三批：离线模型驱动的属性价值与成型概率
模型 `python -B Scripts/BalanceModel.py`（只读 `content.json`，公式照抄运行时：属性投影、白板共鸣、伤害管线、劲收支、发牌加权抽取）。命中率与普攻贴脸时间是假设值，卡牌只逐行估值、不模拟对局。
- **属性价值**（同级、白板、单属性全点相对均分的「每秒伤害 × 打死所需原始伤害」）：改前 L8 体格 1.36、脸皮 1.14、力道 0.98、脑力 0.89、身手 0.92，L16 为 1.15 / 1.13 / 0.85 / 0.81 / 0.84；
  九种对位里全点体格 9 胜（L8）、8 胜（L16），三种纯输出 0 胜。根因是五维每点都给白板同样的 6 点缩放，防御点同时拿满输出。
  `SKILL.BlankScale<维>PerPoint` 改为体格 2、脸皮 3、力道 9、脑力 10、身手 9；改后 L8 为 1.09 / 0.96 / 1.06 / 1.04 / 1.00，L16 为 0.89 / 0.93 / 0.91 / 0.98 / 0.90，混点不吃亏。
- **配方成型**（蒙特卡洛，从开局盯一个配方、见到就拿）：两张的配方平均 26%，三张的 12%。发牌权重（`CARDS.OfferScoreWeight`、`CARDS.VocabWeight`）在模型里几乎不动这个数，瓶颈是见牌次数。
  曾提议 `CARDS.FreeRerolls` 3 → 6、`CARDS.RerollsPerRest` 1 → 2（模型里 36% 与 19%），已撤回：PO 反馈大招与大乘区本就攒得太容易，重抽不加，与获取门槛一起重算。
- **离线检查** `check_stat_value`：单属性全点必须落在均分的 0.85–1.2 倍之内。
- **只报告、未改**：命中乘区之间相乘且 `DAMAGE.FactorTechCap` 为 ×1000（「胡牌不设低上限」是既定意图）。最坏情况一发王牌 = 白板 × 暴击 2 × 释放 3 × 乘区 3.9，L8 为全点体格血量的 268%。是否给乘区总积设上限需要 PO 决定。

## 平衡目标

调数值时对照下列目标；它们是离线估算的口径（同级对位、技能按冷却施放、不计走位与第三方），不是实机胜率。

| 系统 | 目标 |
| --- | --- |
| 五维 | 各维对本流派的每点边际收益，最高与最低之比 ≤ 1.6（L8、L16）；防御点的收益不低于进攻点的约 0.75 倍；输出点全加任一输出维（力道或身手）时普攻输出峰值不低于最佳分配的约 80%（48 点 / L16；身手二、三档的 `MILESTONE.AgilityTier2/3AttackSpeedRatio` 主管） |
| 技能 | 同级无牌、无加点、无盾，白板技能单次直伤扣除抗性后，占目标生命上限的比例在 L16 仍保留 L1 的约 55% 以上（`SKILL.BlankDamageGrowthPerLevel`；五维共鸣在无加点时为零，不影响该基准） |
| 对位 | 均衡加点的同级对位击杀时间随等级基本持平（各级与 L1 相差不超过 ±25%） |
| 构筑 | 一张牌一份约 +20–50%；10 秒持续伤害落在中位流派的 0.6–1.6 倍。三份同名或多张乘区凑齐的“胡牌”可以超出，但不加上限，只按[上限只有三种](#设计约定)处理 |
| 循环 | 冷却返还与回劲在单目标上不能自给自足；对多个身体可以 |
| 成长 | 8 人局在最后一段野外结束时（终局不给经验）至少 6 人 ≥ L13，最低者 ≥ L10–11，最高与最低相差 ≤ 4 级，每人至少一项三档里程碑；最强的刷野玩家仍在第三段野外后段（野外时间 T ≥ 620 s）才到 L16；满级后的点数只是零头（Phase 2D 溢出阶梯 1,500 / 3,000 / 4,500……） |
| 野怪 | 每点有效生命给的经验随档位不下降；L1 裸普攻能打过任一小野；同一档营地对当时中位成型玩家造成的伤害（占其生命），到第三段野外仍不低于该档开放时的一半，落后的玩家在第三段面对的压力约等于第一段（`CAMP.GrowthAttackRatioPerStage` 与营地随身卡主管）；中位成型玩家清同档营地的用时到第三段不低于该档开放时的一半，后段每秒清野经验不低于第一段、且不超过约 1.5 倍（`CAMP.GrowthHPRatioPerStage` 与 `CAMP.GrowthRewardXPRatioPerStage` 同步调整） |
| 终局 | 一波（开圈到交章）在有争抢时约 65–80 s；终局内的复活等待约占一波的 15–25% |

## 性能预算

打包版验收线（开发机 RTX 3060 Ti，1920×1080，不锁帧、关 VSync）：低画质（Scalability 0）满员人群 ≥ 120 FPS，高画质（Scalability 2）满员人群 ≥ 60 FPS。
测量见[开发指南：试玩问题排查](../DEVELOPMENT.md#试玩问题排查)。低画质不模拟服装布料（`Config/DefaultScalability.ini` 的 `p.ClothPhysics`）。

## 数据管线

`content.json`、`content.schema.json`、`native_ids.json` 经 `Scripts/DemoContent.py`（`Decimal` 严格解析）与 `Scripts/SyncDemoContentData.py`
生成 `Content/Lockdown/Data/Demo/demo_content.json`、`manifest.json` 与 `LDDemoContentContract.h`，再由 `BootstrapAssets.ps1 -Mode RefreshDefinitions`
写入 `DA_DemoContent`。`CatalogDigest` 是 `manifest.json` 规范字节的 SHA-256，一局内固定；原生定义 ID（`LDDemoContentIds.h`）只追加不重排，退役编号不复用。
图标在 `SourceData/UI/ui_icons.json`（`icon_<id>`）。
