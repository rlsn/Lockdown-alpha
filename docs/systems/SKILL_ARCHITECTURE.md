# 技能底层架构（定稿 2026-12-09）

技能与卡牌的玩法设计已定稿：以后只做小的增删。本文是底层结构的目标形态和迁移顺序。

## 产品决定

1. 做完下面全部阶段（含效果注册表）。
2. 别的牌带来的冲刺和后撤算「射程」：任何释放方式的技能上，射程类加成（站远点照样抽你、蓄力）都拉长它们（Phase 2A 起战术专精不再加射程）。
3. 「效果变大」「效果 60%」类说法（蓄力、梭哈、再来一遍等）作用于全部数值：伤害、护盾、回血、控制时长、距离一起按比例变。
4. 本体的冲刺牌（两段冲刺、穿人而过、撞着就刷新、冲刺留痕、挪地盘等）认所有冲刺，包括技能带来的。

决定 2–4 会改变现有行为和平衡，只在对应阶段生效。

## 目标结构

- **量带标签**：`ELDQty { Reach, Area, Life, Control, Push, TravelSpeed, Restore, Magnitude }`。每个效果 op 用一张描述表声明哪个字段是哪种量。
- **加成只写标签**：加成牌只向 `FLDQtyMods` 累加 bp，不再自己列要改哪些 op。
- **一处应用**：`ApplyQuantityMods` 在 `CompileCardActive` 内按固定标签顺序执行一次，保证舍入确定。
- **一个来源**：执行、构筑页预览、装配与“此处无效”提示、AI 都读同一份编译结果。技能自己的数值不再在释放时另乘（余下的命中输入见下）。
- **效果注册表**：每个 op 一条描述（数据名、可携带的牌形态、可投送方式、条款、位移与载体、量字段），外加它的数据字段（键、单位、必填、上下限、落到的成员），导入、装配、量表、`DemoContent.py`、schema 检查和测试导出从表读取。处理器、公式和界面文字仍写在代码里。

不使用类继承（加成是横切的），不引入 GAS。

## 迁移阶段

| 阶段 | 内容 | 完成条件 |
|---|---|---|
| 0 | 编译结果全目录快照测试；预览与编译一致性测试 | 不改任何行为 |
| 1 | `ELDQty` 和描述表，先覆盖 Reach、Area，按现有行为填写 | 快照零差异 |
| 2 | 决定 2：技能位移吃射程加成；封条、反弹板、桩等吃范围加成 | 快照只出现预期差异 |
| 3 | 预览改为调用编译函数 | 一致性测试全部通过 |
| 4 | 其余标签；释放期旁路倍率并入编译；决定 3 和决定 4 | 快照差异逐条确认 |
| 5 | 效果注册表（已完成） | 全量测试 |

每个阶段单独一个 PR。快照有差异时必须在 PR 里说明每一处。

阶段 4 进度：决定 3 已落实（`ScaleReleaseEffects`）；决定 4 已落实（`FLDPassiveEffectRef::Targets` 的 `bExitDashes`、`TrySkillDashSegment`；后撤不算冲刺）；冲刺速度和拉近距离已覆盖；地头蛇覆盖面、糖葫芦穿出段、挤开的装配与距离已做。

释放期倍率：技能冲刺的速度加成已并入编译（构筑页显示的用时就是释放跑的用时）。其余留在 `FLDCombatActiveTerms` 里的字段是命中或释放那一刻的输入，不是漏掉的修正：`PackageScaleBp`（直接伤害倍率，随命中带到伤害评估和区域脉冲）、`SkillCritChanceBp`（命中属性）、`DashScaleBp` 与 `CooldownScaleBp`（D 键冲刺自己的条款，不在技能数值里）、`TravelSpeedBonusCmPerSec` 的跳跃和滑动袋子部分与 `TravelPushDeltaBp`（距离或袋子要到释放时才知道）。构筑页和服务器读的是同一份。

## 配方效果

配成的配方（`LDSkillCraft::MatchRecipes`，配方 1C：每个配成的配方都生效，被另一个已配成配方严格包含的让位）各给技能加一次自己的效果行，算作这个技能上多装的一张构筑牌，但不占容量、没有成本、不进条款和装配判断。入口只有 `LDSkillCraft::SkillRecipes`（按序号取这个技能上的牌和元素去匹配，等级取其中最低的；`SkillRecipe` 只取图标用的主配方）和 `RecipeRows`（按等级成长；`ground_mark` 用配方的 `ground_element`；这种投送送不出的载荷行不生效，不拒牌）。载荷行由 `Compose` 在所有牌之后逐个配方用 `AddCopy` 合入（区域行进各自 `layer_card` 那张牌的地面层；某个配方合不进去时技能保持牌和其他配方给的样子）；修正行由 `CollectCardEffects` 按技能为每个配方补一条引用（`Key` 是配方 id，`Serial` 为 0）；`Project` 把每个配方的 op 并进 `CardOps`。成方免代价：`Compose` 先用 `RecipeWaivers` 标出组成牌，再对它们的 `craft_cost` 行调用 `WaiveCraftCost`（劲耗、绑定生命、前摇归零）；装牌检查、换投送与构筑环的 `Castable` 用 `CardWaivers` 得到同一组标记。服务器编译、构筑页预览（`LDHUD::CraftTerms` 带元素）、构筑环、工坊和 AI（`AI.RecipeScore`）读的都是这一处，所以预览和释放一致。数据见 `content.json` 的 `recipes[].effects`；导入器和 `DemoContent.py` 拒绝成本行、需要自己命中的附带行、没有 `layer_card` 的区域行和没有元素的 `ground_mark`。

同名多张（Phase 2E）：`Compose` 与 `CollectCardEffects` 按位置（技能或本体）数同名牌的第几张，第 2 张起经 `LDEffectOps::ScaleCopy` 按 `CARDS.DuplicateCopyShare` 缩放强度字段，配成的配方要求的张数（`LDSkillCraft::RecipesCopiesOf`，多个配方取要求最多的）按整张；同一位置上没有配方要求的 2 张同名牌让技能进入二阶形态（`LDSkillCraft::SkillEvolved`，只影响外观）。`rapid_fire`、`sweet_spot`、`head_on`（Phase 2E 第 2 部分）的发数、几何比例与倍率不打折；Review1-A 起 `rapid_fire` 的每发份额 `ratio` 与自定义字段 op 的强度项（`ScaleCopy` 里逐个列出）按份额缩放。

动作化构筑牌（Phase 2E 第 2 部分）：`rapid_fire`、`sweet_spot`、`head_on`、`hp_lead`、`guard_rebound`、`crowd_surge`、`quick_wit` 是只在牌上的构筑修饰 op（字段表行在 `LDEffectOps.cpp`），处理器在 `LDCombatCards2E.cpp`；`heal` 新增可选的 `first_ratio`/`window` 成对字段（回春分段），`lifesteal` 改为 `max_hp_ratio`/`monster_ratio`，`hit_refund` 新增 `fresh_ratio`/`mark`/`window`，`juggle` 新增 `extend`。规则见[战斗与成长](COMBAT_AND_GROWTH.md)。

## 效果注册表（阶段 5）

`Source/Lockdown/Private/Combat/LDEffectOps.cpp` 每个 `ELDDemoEffectOp` 一行：数据名；标志（载荷、地面层、只在牌上、牌和主动技都有、构筑牌的主动形态或牌形态、本体牌）；能投送它的方式；它自带的条款；它给技能的自身位移与冲撞；它送出去的载体和它要搭的载体；射程和范围读它的哪些距离字段。

读表的地方：`LDSkillCraft` 的 `IsPayloadOp`、`Delivers`、`IsZoneOp`、`HostShape`、`Carriers`、`CarriedBy`、`Clauses`、`ApplyNonAttack`（直接伤害就是给「伤害」条款的 op）；`LDQuantity::EffectFields`；导入器的 op 名和编号、`CardOnlyOps`、`CardOps`、`BuildModifierOps`、`FormOps`、牌面占位符；`DemoContent.py` 的 `EFFECT_OPS`、`CARD_ONLY_OPS`、`BUILD_PAYLOAD_OPS`、`BUILD_MODIFIER_OPS`、`FORM_OPS`、`_PAYLOAD_MODES`（从这个文件逐行读取，所以每行必须单独一行）。

**字段表**：同一文件的 `FieldTable` 给每个 op 的数据字段各一行：JSON 键、种类（即 `content.schema.json` 的定义名：`Points`、`Hp`、`Momentum`、`Probability`、`Multiplier`、`Sec`、`PositiveSec`、`Cm`、`Speed`、`Angle`、`AttackRate`、`Count`、`Flag`）、可否缺省（缺省时成员保持默认值）、存储单位下的上下限、落到 `FLDDemoEffectDefinition` 的哪个成员。一个 op 的行按导入器的读取顺序排；没有行的 op 没有数据字段。读字段表的地方：导入器 `EffectFields`（解析、单位、上下限、必填与未知字段）；`DemoContent.py` 的 `EFFECT_FIELDS`（`_validate_effect_fields` 按上下限校验，在其他有专门错误码的校验之后）；`ExportDemoNativeFixtures.py` 的 `effect()`（按成员导出）；`content.schema.json` 的各 op 形状不再手工对照，`Scripts/TestEffectFieldSpec.py` 从字段表生成后逐个比对，不一致时打印应写入的那一行。字段之间的规则（「至少一项为正」、成对出现、区间脉冲落在持续时间内、牌形态和主动形态的层数等）仍是导入器的 `EffectRules`，`DemoContent.py` 的同类规则也照旧。

**自定义字段的 op**（registry 行带 `CustomFields`，字段由导入器 `Effect()` 里各自的代码解析，不进字段表；`DemoContent.py`、导出和 schema 也照旧手写）：
- 有子对象：`self_buff`（`stats`、`by_stat`）、`skill_crit`、`kill_growth`、`control_growth`、`hit_growth`、`skate_blade`（`stats`）。
- 有枚举字段：`basic_element`、`skill_element`（元素）、`stat_scale`（属性和条目）、`delivery_amp`（投送方式和掩码）。
- 字段随条件变化：`empower_basic`（牌形态必须有触发和层数）、`speed_factor`（触发决定读哪组字段）。
- 两个字段之间夹着一条规则，搬进表会改变多处出错时先报哪一条：`triggered_shield`、`ground_impact` 和 `contact_trap`（共用一段、键名不同）、`craft_cost`、`knockback_impact`。

不进表、留在代码里的：每个 op 的处理器和公式（`AddCopy`、`ApplyPassives`、`ScaleReleaseEffects`、AI 估值）、界面文字（`LDHUD::EffectLine`、牌面占位符）、`EffectActs` 和 `Missing` 里针对具体 op 的规则（`BulkShove`、`DoubleStall`、`WallBounce` 等）、`EffectRules` 和 `BuildShape` 的组合校验、`DemoContent.py` 的营地牌和带专门错误码的校验表。

测试：`Lockdown.Rules.SkillArchitecture.EffectOpRegistry.Complete`（`native_ids.json` 的每个 op 正好一行，名字和编号一致，无重复）、`...EffectOpRegistry.Consistent`（建表时已有的 op，表和读表函数的答案等于建表前的 switch 和掩码）、`...EffectOpRegistry.FieldRows`（字段行按 op 分组、只给非自定义 op、每行恰好一个对应种类的成员、键不重复、上下限可取值）、`...EffectOpRegistry.FieldRoundTrip`（每个有字段行的 op：每个字段落到自己的成员；缺必填、多未知字段、越界、错单位、零距离、非布尔都按原样拒绝）、`Scripts/TestEffectOpRegistry.py`（每个枚举值一行，名字是枚举名的蛇形写法）、`Scripts/TestEffectFieldSpec.py`（每个 op 要么有字段行要么是自定义；schema 形状等于字段表；导出按成员落位；校验按上下限拒绝）；数据导入组的 `effect_row_*` 拒绝用例走完整导入。

**新增一个 op 要改的文件**：
1. `Source/Lockdown/Public/Development/LDDemoContentIds.h`：枚举值（新编号，不复用退役编号）。
2. `Source/Lockdown/Private/Combat/LDEffectOps.cpp`：一行描述，加它的字段行。
3. 它的处理器（执行代码所在的 Combat 文件）；需要单独一行说明时再改 `LDHUDModel.cpp`。

数据：`SourceData/Demo/native_ids.json`（编号）、`content.schema.json`（照 `TestEffectFieldSpec.py` 打印的形状加一行）、`content.json`（用它的牌）。字段之间有规则时再在导入器 `EffectRules`（以及需要专门错误码时的 `DemoContent.py`）加一条；字段解析不规则、只能标 `CustomFields` 的 op，仍要改导入器 `Effect()`、`DemoContent.py` 和 `ExportDemoNativeFixtures.py`。

## 三槽骨架、按槽下限与王牌聚能

Phase 2A 起 Q/W/E 的卡面行各有骨架（数值在 `content.json` 的 `craft_*` 行，规则见[战斗与成长](COMBAT_AND_GROWTH.md#白板技能合成)）。
编译之外的三条槽规则都按卡面行所在的槽（`LDProgression::CraftedSlot`）取 `FLDDemoSlotParameters`：

- 按槽最短复用间隔：`LDCombatSourceRules::MinReuseMs` 在释放时托底冷却并写进 `FLDCombatTrack::ReuseFloorAtMs`；改冷却的代码只调
  `FLDCombatTrack::CutReadyAt` / `RefreshReadyAt`，不直接写 `ReadyAtMs`（休息开场与开发测试的整体清冷却除外）。
- 王牌·E 原生聚能：`CompileRelease` 末尾对 E 槽 `ScaleReleaseArea(SKILL.AceShapeScale)` 并把击退的钉墙升级眩晕抬到 `SKILL.AceWallStunSec`，
  `FLDCombatActiveTerms::bAceEmpowered` 标记；撞墙的结果只由 `LDCombatSourceRules::WallImpactOutcome` 决定（2C 钉墙 / 升级眩晕）。
- 重招承诺窗（2C）：`CompileRelease` 最后调 `LDCombatSourceRules::ApplyCommitWindow`，重招（`LDCastLook::HeavyMoveOf`：王牌·E、显式硬控 / 抓投，
  或推拉至少 `COMBAT.CommitDisplaceCm`，与表现层 `PRESENTATION.ThreatDisplaceCm` 分开；配方豁免：`LDSkillCraft::Compose` 把已配成配方追加的部分记在
  `FLDDemoEffectDefinition::RecipeShareBp`，判定只看白板与构筑牌）的 `WindupMs` 至少为载体的 `COMBAT.Commit*`；施法外观
  （服务器 `LDCombatObservation`、本人 `LDHUD::OwnCastView`）用同一判定打 `Commit` / `CommitControl`，危险框只画带 `Commit` 的施法。
- 区域按面积长（Review1-A）：`ScaleReleaseArea(Terms, RadiusBp, BandBp)` 按 `LDQuantity::AreaShapeOf` / `ForEachTargetArea` 分开径向尺寸（`AreaBp`）与条带宽度
  （弹道半径、线宽、胶带长度，`BandAreaBp`）；战术专精的 `FLDSkillPassiveTerms::SurfaceBp` 让径向乘 √(1 + 增益)、条带乘 1 + 增益，其余区域项两者同乘。
- 筑墙总长上限（P1-C）：`CompileRelease` 在合成后记下 `FLDCombatActiveTerms::WallLengthCap`（`LDCombatSourceRules::WallLengthCap`，合成总长 × `SKILL.WallLengthCap`，有理数精确值），
  `ScaleReleaseArea` 每次放大后调 `CapWallLength`，所以卡牌区域、王牌·E 与释放时的地头蛇都守同一上限；释放时的越杀越大由
  `ALDCombatDirector::GrownBagOf`（`GrowScale` 乘厚度、爆炸半径与墙身，再按同一上限缩墙身）施加，`PlaceBag` 与所有者视图共用。
- 墙的生命（Phase 4 P4-A）：`bag.max_hp_ratio` 与生命一起合成（同名复制份额相加，`ApplyPassives` 的生命增益同乘），
  `PlaceBag` 只经 `LDSkillCraft::BagLifeP2`（基础 + 每级 + 施法者最大生命份额，炸药包再乘 `hp_ratio`）定生命。
- 本体配方（Phase 4 P4-A，`FLDDemoRecipeDefinition::bBody`，数据 `"delivery": "body"`）：`MatchRecipe` / `RecipeMissing` 从不匹配它；
  `LDSkillCraft::BodyRecipes` 读本体槽位的牌，取配成的每一个，`CollectCardEffects` 把它们的行（`RecipeRows`）作为多一张本体牌加入，配方要求的同名份数按整张算。
- 单一权威几何（P1-C）：释放的实际半径只由 `LDCombatSourceRules::ReleaseGeometryOf`（编译条款 + `SelfScale` / `GrowScale`）给出，
  `ALDCombatDirector::ReleaseGeometryOf` 填入大块头有威慑与越杀越大；命中、落点预告、所有者视图与 `LDCastLook::ComposeWithRadii`（公开施法外观、`LDHUD::OwnCastView`）都读它。
  `LDCastLook::Compose(…, AreaBp, …)` 仍保留给只有编译条款的调用方（构筑页、测试），按旧规则用 `AreaBp` 乘半径。
- 白板五维线性共鸣：`CompileRelease` 在合成后把卡面自带伤害行的 `ap_ratio` 换成 `BlankScaleTermP2`（读 `FLDAttributeProjection::StatPoints`）。

## 构筑预览与弹速

构筑页有本人属性时将其传给 `LDHUD::CraftTerms`，用于膀大腰圆的范围、助跑的速度等属性项。方向技能实际发射、构筑预览、正式对局 AI 的预判与评估预判共用 `LDCombatSourceRules::FlightSpeedCmPerSec`：先取构筑编译后的速度，再应用一次 `flight` 倍率。同次多发共用这次释放的速度。Q/W/E 方向白板的裸弹速是 `content.json` 里的 4,000 cm/s，站远点、助跑、推土机等弹速牌都在它上面合成。

**势大力沉**（原生规则，不是牌，`LDSkillCraft::Kinetic`）：学会的方向技能编译完（`CompileRelease` 末尾）按实际弹速比该槽白板裸速（`FLDCombatActiveTerms::BlankFlightCmPerSec`）高出的完整 `SKILL.KineticSpeedStepRatio` 档数，
每档给命中 `SKILL.KineticDamagePerStep` 的飞行伤害（`FLDCombatHit::KineticDamageBp`）与首个被撞身体 `SKILL.KineticPushPerStep` 的击退（`FLDCombatProjectile::KineticPushBp`，上限 `SKILL.KineticPushCap`；拉、推着走不加）。
战术专精不加弹速（只有卡牌与属性的弹速项计档）；低于白板不扣。飞行伤害与让子弹飞同一个乘区键相加，合计至多 `SKILL.FlightDamageCap`（`LDSkillCraft::FlightDamageBp`，`HitFactors`）。
构筑页的伤害明细把两者列在同一乘区（让子弹飞一行、势大力沉一行），改牌对比列出“势大力沉 命中伤害”的变化。

观察者只沿获准的轨迹样本显示弹道。Niagara 的 `User.ProjectileSpeedCmPerSec` 只决定特效内部运动，其值取玩法数据里 Q 方向白板的 `projectile_speed`（`ULDImpactFxSubsystem::GetSkillProjectileSpeedCmPerSec`，P1-E，不读特效或标签资产）；`ALDObservedProjectileProxy` 按粒子年龄反向偏移发射源，让核心跟随采样位置，不用特效参数决定命中时间。
弹道的速度外观（`FLDObservedProjectileView::FlightVisual` 第 2–3 位，`LDSkillCraft::FlightTierOf`）按整段弹速比白板裸速分档：低于 `PRESENTATION.FlightHeavyBelowRatio` 重慢，`PRESENTATION.FlightFastRatio` 起破风，`PRESENTATION.FlightSupersonicRatio` 起超音速，其余标准；表现见 [VFX](VFX.md#5-表现绑定契约) 与[音频手册](AUDIO_AND_FEEL.md#2-事件同步契约)。
