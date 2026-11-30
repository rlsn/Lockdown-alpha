# 战斗与成长实现手册

本页记录权威战斗结算、属性投影、冷却轨道、元素反应与地面状态、构筑牌/关键石触发链、野怪攻击几何及局末构筑蓝图台账（`LDCombatDirector`、`LDAttributeProjection`、`LDTacticalRules`、`LDCombatActions`、`LDCombatEffects`、`LDCombatCards`、`LDCombatElements*`、`LDCombatMonsters`、`LDBuildBlueprint*`）。完整参数与目录见 [内容与数值](../demo/CONTENT_AND_BALANCE.md)。

## 身份与接口

- **单一战斗状态所有者（`ALDCombatDirector`）**：拥有本局全部参赛者身体、野怪成员、Boss 与召唤物（如构筑牌放下的书包实体）的实时生命/劲/护盾层（`ShieldLayers`）、冷却轨道（`FLDCombatTrack`）、控制与减益状态、飞行弹道、周期区域、地面状态、承伤回放窗口（`DamageRecap`）与助攻账本（`LDAssist`）。
- **单一属性投影（`LDAttributeProjection`）**：从角色基值 + 等级成长 + 五维点数（体格/脸皮/力道/脑力/身手）+ 已装构筑牌静态项（含 `Y13` 护甲转生命、`CardGrowth` 叠加层、`AttackSpeedBonusRatio`）+ 限时增益/低血条件项一次算出 `Final` 属性，并钳制在目录上下限内（移速 `[150, 525]`、攻速 `[0.35, 2.5]`、暴击率 `[0, 1]`、抗性 `>= 0`）。
- **成长牌读数（`FLDCombatOwnerView.CardStacks`，仅本人）**：`OwnerCardStacks` 按与结算相同的口径给出每张已装成长牌副本（`Serial`、`CardId`）的当前整数 `Count`——K16 就绪闲置整秒、Y22 未造成伤害整秒（均只算交战中及开打前带入）、K17 本局命中参赛者次数、K18 窗口内其他技能释放数、Y23 站在自己地面状态整秒、Y24 未兑现笔数；牌的单步加成乘 `Count` 即当前加成，计数为 0 不发行，每行最多每秒变化一次。A14 目标身上的破防层数走可见单位的 `Exposed` 状态层数（按视野下发）。
- **冷却轨道解耦**：角色主动按 `(Match, Contender, AbilityId)` 建唯一轨道，保存绝对 `ReadyAtMs`；换槽、换卡面、死亡均沿用原 `ReadyAtMs`，冷却急速仅在下次成功释放时计算 `ceil(1000 * BaseCD * 100 / (100 + H))`。通用冲刺 `character.dash` 独立持有单条 `Innate` 轨道。

## 从意图到结果

1. **前闸与解保护**：校验拥有者、当前 `Generation/Life`、阶段写闸与请求去重；合法进攻意图（`AttackUnit`、`AttackMove` 及任意 `Q/W/E` 主动尝试，即使随后因缺劲或冷却被拒）立即解除本人复活保护。
2. **起手与释放（`LDCombatActions`）**：
   - **三段普攻连招**：`AttackStart` 通过射程与控制检查即提交攻击节拍，前摇 `ceil(180ms * 0.85 / AS)` 内若被打断退还节拍；到达释放时刻复查可见性与无高墙阻挡（不因目标拉远取消已挥出的一击），三段伤害依次按 `COMBO.StepRatios`（[内容与数值 §3.2.1](../demo/CONTENT_AND_BALANCE.md#321-劲与连击)），连招超时 `2.5 s` 归回第 1 段。
   - **动作提示**：导航普攻出手后取消收招时清除收招的起手提示，保留出手时间供本人音效去重；不会将普攻投影成施法或重置已提交的普攻节拍。
   - **主动技能**：Q/W/E 上的白板技能（见[白板技能合成](#白板技能合成)）按 `SKILL.GrowthPerLevel`（每角色等级 `+4%`）放大固定基础值；仅在成功 `Release` 瞬间扣劲、写 `ReadyAtMs` 并快照源属性（包括双系数 `ADRatioBp + APRatioBp`、双抗系数 `ResistRatioBp` 与自适应系数 `AdaptiveRatioBp`：`BonusAD * 1.4 >= AP` 取额外 AD 并转物理伤害，否则取 AP 走魔法伤害）。
   - **落点预警从前摇开始（C-12，`FLDCombatLandingPreview`）**：目标形式为地面点且当前形态含 `ground_impact` 的技能，准入时按释放时同一规则（`LDGroundLanding::Resolve`）锁定落点；整个前摇期间以地面效果将沿用的观察键发布 `BookShadow` 预警（剩余时间 = 前摇剩余 + 落地延迟），释放后砸在这个落点上；前摇被打断即不再发布。K06/A08 的重放从各自释放处重新计算落点。
3. **伤害、乘区、护盾与吸血（`LDCombatEffects` / `LDTacticalRules`）**：
   - **结算顺序**：基础与系数和 → 暴击（普攻 `×2`，技能仅装 `Y09` 或耗盾暴击牌时可暴击）→ 乘区连乘 `DamageFactorBp`（同名牌多份相加为一乘区，不同来源相乘，技术上限 `×1000`）→ 双抗减伤 `100 / (100 + max(0, Resist - Breach*3))` → 脸皮关键石平摊减免 → 护盾层吸收（按最早到期层优先扣减，每打空一层触发一次破盾事件如 `Y06`）→ 实扣生命 `HPLostP2`（激活脸皮 18 点关键石时，单次实扣超出 `35%` 最大生命的份额转入 `StaggerBleeds`，在 `2.0 s` 内每 `0.5 s` 延缓结算）。
   - **吸血与反伤**：普攻吸血（`Y17`）与技能吸血（`K15`、`Y10`）均按实际扣血 `HPLostP2` 结算且无上限；`Y01` 反伤按直接受击总量（含打在护盾上的份额）反弹 `25%` 真实/对应伤害，反伤标记 `bReflect` 不暴击、不吸血、不再触发反伤。
   - **治疗、重伤与溢出转盾**：所有治疗入口统一经 `HealBody`（受“馊”减疗削减，触发体格 18 点关键石周期护盾与 `Y14` 满血溢出转 `5 s` 护盾层；`Y14` 同源未到期护盾余额严格封顶于每份 `30%` 最大生命，溢出时刷新到期时间并仅补足差额，不影响其他来源护盾层独立叠加）。
4. **五元素反应、地面状态与连锁护栏**：
   - **元素附着与 10 种双元素反应（`LDCombatElementsDirector`）**：技能原生元素、元素类构筑牌（技能槽每次直接命中生效；本体牌从普攻第 2 段起生效）及冰箱词条命中目标时，若目标无元素则挂单元素，若已有异种元素则立即消耗并触发 10 种反应之一（基准值 `R = 30 + 4*(L - 1) + 0.25*AP`）及地面状态转换。
   - **地面状态上限与自免**：水洼、冰面（加减速惯性 `×0.5`、冲刺/击退距离 `×1.5`）、火场、毒雾、电场仅对非主人敌人生效；每人最多 6 片、全场最多 40 片，超出淘汰最早片。
   - **连锁与免费重放护栏**：同一次施法链有深度与单步上限保护；`Y05`（余波再起）每条连锁提供一次同目标反应冷却豁免，豁免用尽后仅对未反应目标挂次生元素；`K06`（再来一下）与 `A08` 的免费自动重放（`bAutoRecast`）保留 `K09` 冷却惩罚但屏蔽免费回劲、减 CD 与脑力关键石刷钱循环；`A09` 由攻速换来的追加打击（`bAttackSpeedStrike`）不给 `A12` 叠层、不计 `A13` 进度，切断攻速自我放大。
   - **服务器命中预算（技术保护，非玩法上限）**：`ALDCombatDirector::TechHitsPerStep`（4096）限制一个权威步结算的命中数，其余顺延到下一步；排队命中超过 `TechPendingHitsCap`（16384）时丢弃最新的部分，`A09` 一次出手的追加打击也不超过该上限。正常对局每步只有几十次命中，触发即异常，分别记 `LD_CHAIN_GUARD reason=Step`（Warning）与 `reason=Overflow`（Error）。

## 权威时序

同一权威模拟步内严格按确定性顺序推进，不依赖 Actor Tick 偶然先后：
1. 积分上一步至当前时刻的自然生命/劲回复和脱战回复，保留亚 P2 余数。
2. 推进到期前摇释放、飞行弹道碰撞、周期区域脉冲、灼烧/地面状态跳伤与野怪延迟段；
3. 结算控制递减（2 s 窗口内硬控 `100% -> 60% -> 30%`，下限 `0.2 s`）、护盾层到期与击退/冲刺根运动完成；
4. 原子冻结本步全部 `HP -> 0` 致死事实，提交 `CommitDeathReward` 并清理死者活体持续状态（已释放的独立弹道/区域/护盾按原期限继续；正式退房者立即取消全部未完效果）；
5. 随后才由 `GameMode` 基于最新存活与受控状态推进旗杆喷漆/守护、野外目标与终局胜负裁决。

## 权威身体与每步开销

- **每步的移动**：每个注册身体每步走一次原生移动（`ULDCharacterMovementComponent::AdvanceAuthorityMovement`），并留下本步的移动记录，冲刺接触判定要读每个身体的这份记录（包括站着不动的）。
- **静止的营地成员**：没有输入、站在静态地面上的营地成员走 `TryAdvanceStationaryMovement`，不跑原生物理，只查一次“有没有东西挤进来”（`LDStationaryPenetration`）。这次查询的耗时主要在查询本身的固定开销，实测让它跳过脚下的静态地面并不更快。
- **营地成员身体**（`ALDCampMemberCharacter`）不带表现组件、镜头臂和镜头，也不运行 Actor Tick：它只通过观察代理显示，由营地在权威步内驱动。`ALDCharacter` 的这三个子对象是可选的，参赛者身体总是齐全。
- **空闲的营地成员**在 Actions 阶段不读地面、视野和战斗状态，直接原地保持；只有已消费的敌对接触能让它进入交战（`LDCampDecision::Evaluate` 对 Idle 恒答 Hold）。
- **内容查找**：`FLDDemoContentSnapshot` 对每张定义表建有按 id 的索引，技能、卡牌和怪物另有按名字（`FindAbilityByName`、`FindCardByName`、`FindMonsterByName`）、营地另有按锚点（`FindCampByAnchor`）的索引；界面取显示行走 `FLDDemoContentDefinitions::FindDisplay`。查不到时仍走完整路径给出原因。
- **二手贩子落点被占**：偏移点和营地锚点都站不下时不算故障，`AdvanceFieldPacing` 每隔 1 s 再找一次，直到它的出现窗口结束。
- **追踪区段**：`LDPhase_*`（阶段）、`LDStep_NextDue`、`LDStep_SortBodies`、`LDActions_*`、`LDEffects_*`、`LDVision*`、`LDAI_Frame*`；多段表达式里的一段用 `LD_TRACED`（`Core/LDTrace.h`）。按身体触发的代码不加区段，一局会多出上千万个事件。整局追踪见[开发指南](../DEVELOPMENT.md#试玩问题排查)的 `RunDemoOpponentCheck.ps1 -Trace`。

## 野怪攻击模式

四档 12 种野怪除小野 HR 外，每第 3 次成功释放以锁定几何预警技能替代普攻（扇形 `ConeWarning`、直线 `LineWarning`、圆形落点或短冲，由 `LDCombatMonsters.cpp` 与 `LDMonsterRules` 共用预警和命中判定）；回位开始即取消未释放预警，沿路径回锚点（或连续 3 次无路 / 6 s 停滞触发原地 `LD_CAMP_RETURN_DEAD_END` 重置）后满当前成长阶生命并清仇恨，已死同伴不复活、不重复发奖。

## 局末构筑蓝图

对局正常锁定 `MatchResult` 时，每位真人拥有者收到本局完整 `FLDBuildBlueprint`（`schema=lockdown.build-blueprint`、`schema_version=7`），包含开局至终局每次构筑结构变更的版本时间段、Q/W/E 卡面、五维分配、已装牌及宿主绑定参数与归属伤害统计，并由 `LDBuildBlueprintStore` 原子写入 `Saved/Blueprints/match-<ResultId>.ldbuild.json`（自动保留最近 50 份且总计 `<= 100 MiB`）。

## 白板技能合成

白板技能 = 一张卡面（`abilities` 的一行；内容里只有这 12 行主动技能）+ 装在它上面的构筑牌（`ELDCardForm::Build`）。规则在 `LDSkillCraft`，入口是 `LDCombatSourceRules::CompileCardActive`：每次读取技能条款（准入、释放、本人视图）都从已装牌重新合成，不为任何组合保存独立技能。卡面与构筑牌的内容和数值见[内容与数值](../demo/CONTENT_AND_BALANCE.md)。

- **卡面**：投掷 `ground`（`GroundPoint` + `ground_impact`）、方向 `directional`（`DirectionProjectile`，有飞行时间）、锁定 `targeted`（`Unit`）、自身 `self`（`Self` + `self_area`）。卡面自带一份自适应伤害，不装牌也能放。
- **槽位即技能**：每个 Q/W/E 槽对每种卡面各有一行 `craft_<q|w|e>_<卡面>`（原生编号 137–148），只能放进自己的槽（`LDProgression::CraftedSlot`），所以同一卡面可同时在几个槽里，各是独立技能，已学技能 id 在构筑内仍唯一。读某槽的卡面：`Build.ActiveInSlot(Slot)` 那一行的 `Target.Mode`。
- **放置与更换**（`SetDelivery`，`LDProgression::ApplySetDelivery`）：可用槽数是构筑的 `SlotCount`（`UnlockedSlots`：R0 开 Q，R1 开 W，R2 开 E，`ALDDevelopmentDirector::OpenRestSlots`）。槽一解锁就放入该槽默认卡面（Q 锁定、W 投掷、E 方向，`DefaultDelivery`，`LDProgression::OpenSlots`），所以三个槽永远有技能可放；`SetDelivery` 只换卡面：能装在新卡面上的牌跟过去，其余退回牌库（劲耗超过 `MOMENTUM.Max` 时从最后跟过去的构筑牌退起）。
- **构筑牌的三部分**：载荷操作按主动技能的字段形状书写，由 `LDSkillCraft::AddCopy` 并入释放条款（`LDSkillCraft::IsPayloadOp`）；工坊修饰（`reshape`、`cooldown_cost`、`hp_cost`、`skill_lifesteal`、只作用于宿主的 `delivery_amp`/`effect_amp`、宿主参与击杀后刷新它的 `takedown_reset`、本次释放首个原生命中返还该技能剩余冷却一定比例的 `hit_refund`，每次释放一次、合计至多 95%）走原有技能牌处理器；`craft_cost` 是这张牌绑定的代价（劲、冷却、前摇的固定增量，释放时付的生命上限比例 `hp`，释放后给自己的减速 `slow` + `slow_duration`），不随等级成长；绑定生命与本次其他生命代价合计付完会死则拒绝（`HealthShort`），重放与再放不付。劲耗削减用 `cooldown_cost` 的 `cost_ratio` 小于 1。属性缩放 `stat_scale`（`stat` 为施法者投影后的生命上限、护甲、魔抗、移速、攻击、法强、暴击率、冷却急速或攻速，移速 1 cm/s、暴击 1%、攻速 0.01 次/秒各算 1 点；`term` 为一项技能条款；`ratio`）：`damage`、`shield`、`creation_hp`（书包生命）、`impact_damage`（这次击退被墙或身体挡住时被推者受的物理伤害，每次推一次）、`momentum`（每个原生命中得劲，受单次回劲上限）加属性 × 比例；`area`、`control`、`knockback` 按属性点数 × 比例增加面积、控制时长或击退与拉近距离，每份至多 +100%，与 K07、K11 的增量相加。各份相加，每次编译技能条款时读取（释放快照随之固定）；宿主可能没有的条款（护盾、书包、击退、伤害、控制）必须由同一张牌自带。载荷分四类：
  - 命中附带：`damage`、`hp_damage`（目标生命上限与当前生命的比例，对非参赛者至多 `limit`）、`burn`、`breach`、`wet`、`electrify`、`chill`、`rot`、`slow`、`stun`、`knockback`、`pull`、`momentum_gain`、`momentum_steal`、`dash_back`、`swap`（后四项与 `skill_lifesteal` 跟随本次释放的原生直接命中，牌上必须自带 `damage`；`swap` 让施法者与本次释放第一个命中的身体互换落脚点，每次释放一次）；
  - 传播：`chain_bounce`（锁定命中后弹向附近目标）、`projectile_pierce`（弹道多穿过几个身体）；
  - 自身：`shield`、`heal`（释放时经 `HealBody` 治疗自己：基础 + 法强系数 + 自身生命上限比例）、`dispel_slow`、`cleanse`（在已批准的控制体系内解除自身的冻住即定身、减速、攻速减速与持续伤害即灼烧层和馊）、`self_buff`（限时自身减伤 `cut` 与限时属性 `stats`）、`dash`（朝瞄准方向冲刺），在释放时落到施法者身上，不需要命中；
  - 造物：区域 `zone`（必须带 `zone_damage`、`zone_slow`、`zone_burn`、`zone_wet` 之一），障碍 `bag`，陷阱 `contact_trap`。
- **构筑牌的书写约束**（`DemoContent._validate_build_card` 与原生 `BuildShape` 一致）：拉近必须带 `knockback`（拉近把击退改成拉）；`dash` 不带残影；区域与区域载荷同时出现；区域从生效起每跳一次直到结束（无延迟、跳数 × 间隔 = 时长），`zone_burn` 与区域同间隔，全部构筑牌的区域共用一个间隔；不用中心劲（`momentum_gain.center`）、延迟夺劲、书包生命比例、陷阱连线和拉近伤害。控制只有减速和眩晕，构筑牌不带定身、沉默、缴械、嘲讽，也不带 `ground_state` 与 `dispel_root`。
- **合并规则**（同一操作只保留一份，结果与获得、安装顺序无关；同名牌多份各算一次，收益和代价都叠）：
  - 伤害按分量合并：卡面的自适应分量（带自适应系数的牌并入它）、物理分量、魔法分量各一份，同一分量的基础值与各系数相加；区域伤害只有一份，类型不同的两份合成魔法；
  - 灼烧、破防、区域灼烧层数相加；减速取最大比例、时长相加；眩晕时长相加（落到目标时仍受硬控递减）；击退距离相加、位移时长取最长；
  - 拉近：位移时长与停止距离取最大，任一份朝中心则朝中心；后撤距离相加、时长取最长；
  - 湿、麻、冻、馊、区域湿、解除减速各只一次（馊取最长时长与最大削减）；
  - 护盾、治疗：基础与系数相加，护盾取最长时长；获得劲、夺劲数额相加（夺劲取最大归己比例）；
  - 区域：取最大半径，时长与跳数相加（多份首尾相接）；区域减速取最大比例、最长时长、最短间隔；
  - 书包：生命、每级生命与持续相加，体型、爆炸半径、墙宽与同时存在数取最大；陷阱：持续相加，半径、触发半径、引信与同时存在数取最大；
  - 冲刺距离相加、时长取最长；自身减伤取最强；限时属性逐项相加；只有减伤的份时长相加，带属性的份取最长，最终取两者中较长的（与安装顺序无关）；目标生命比例与怪物上限相加；弹跳次数相加，取最大半径与比例、最短间隔；穿透数相加、取最大比例；互换与净化各只一次；
  - 劲耗、冷却、前摇的 `craft_cost` 相加；绑定生命比例相加（合计不到生命上限），自身减速取最强、时长相加。
- **元素顺序**：一次命中的元素先挂灼烧层，再按湿、麻、冻、馊的固定顺序结算（`ApplyElements`，命中载荷按位记录元素），与装牌顺序无关。
- **结算顺序**：等级成长（固定数值）→ 载荷合并与 `craft_cost` 加算 → `cooldown_cost`、`reshape` 等乘算修饰 → 释放时再算冷却急速与技术下限。
- **伤害分量**：一次命中的每个伤害分量（`FLDCombatHit` 的主包与 `ExtraDamage`，物理在魔法之前）各按自己的类型与对应抗性单独结算，护盾与生命依次承受，合计成这次命中的伤害；暴击只加倍自适应分量与物理分量，伤害系数与投送比例对每个分量都生效。吸血、命中触发按整次命中的合计结算。自适应分量的类型按施法者的额外攻击与法强判定。
- **投送能力**（`LDSkillCraft::Delivers`、`DeliversEffect`；地 = 投掷，弹 = 方向，锁 = 锁定，自 = 自身，其余目标形式不是白板卡面）：

  | 载荷 | 地 | 弹 | 锁 | 自 | 依据 |
  | --- | --- | --- | --- | --- | --- |
  | 命中附带（含朝施法者的拉近） | ✓ | ✓ | ✓ | ✓ | 四种卡面都把同一份命中载荷交给打到的身体（`BuildReleasePayload`、`DeliverReleasePayload`、`StartSkillDelivery`） |
  | 朝中心的拉近（`pull.center`） | ✓ | — | — | ✓ | 拉向落点冲击、书包或陷阱的中心，自身卡面拉向释放脚点；单位与弹道没有中心 |
  | 护盾、治疗、解除减速 | ✓ | ✓ | ✓ | ✓ | 释放时落到施法者身上（`ReleaseAbility`） |
  | 区域及其载荷 | ✓ | ✓ | ✓ | ✓ | `ReleaseMechanics`：投掷放在落地点（与落点冲击同时存在），自身放在施法者释放脚点，锁定放在目标脚下，方向放在弹道停下的地方（`LandProjectile`）；不伤施法者 |
  | 书包、陷阱 | ✓ | ✓ | — | ✓ | `StartSkillDelivery`：投掷放在落点，装上后取代该技能的落点冲击，本次命中载荷由书包爆炸或陷阱触发时结算；方向放在弹道停点；自身的陷阱放在脚下、书包放在身后 150 cm，自身范围仍照常命中；两者同装时都放。锁定不开放，否则造物必中 |
  | 弹跳 `chain_bounce` | — | ✓ | ✓ | — | 从锁定命中的单位或弹道第一个命中的身体开始（`StartChain`），附近没有其他目标时弹回第一个目标 |
  | 穿透 `projectile_pierce` | — | ✓ | — | — | 弹道的穿透计数（`FLDCombatProjectile::PierceRemaining`） |
  | 互换 `swap` | — | ✓ | ✓ | — | 只有单位与弹道有"第一个命中的身体"（`ApplyBranchRiders`） |
  | 冲刺、净化、减伤、目标生命比例 | ✓ | ✓ | ✓ | ✓ | 冲刺与自身效果在释放时落到施法者；投掷的区域仍留在落点 |

  自身范围与区域都按 `CollectAreaTargets` 排除施法者本人。卡面不能投送其中任一载荷的牌整张拒绝，不会只装上一部分。构筑牌上的 `delivery_amp` 只作用于宿主，只能装在它写明的投送（或 `any`）上。
- **安装**（唯一判定 `LDProgression::CheckInstall`，服务器 `ApplyInstallCard`、HUD 预览与拖放、AI 与牌候选共用；依次为目标 `CardTargetReason`、词条 `LDSkillCraft::Legal`（`requires` 缺词条、`exclusive` 同键已装）、可释放性、容量）：构筑牌只能装在白板技能上，且该卡面必须能投送它的全部载荷（`LDSkillCraft::Fits`）；装上后技能放不出的拒绝：可释放性由 `LDSkillCraft::Castable` 按 `CompileCardActive` 的劲耗计算（卡面劲耗 + 各构筑牌 `craft_cost` 劲，再乘该技能上 `cooldown_cost` 的劲耗倍率），不超过 `MOMENTUM.Max` 才能装；装了 `hp_cost` 的技能改付生命，付出的生命低于生命上限即可；合成器折不进去的组合（`LDSkillCraft::Composes`，如飞行形状系数逐张连乘到零）也拒绝（`Overstacked`）。`craft_cost` 各项必须为正，两个导入器都拒绝零或负值。两种情况都回 `InvalidTarget`，不会出现装上却不生效的牌。没有可装宿主的构筑牌不进牌候选（`HasValidSkillHost`，即 `CheckInstall` 不计容量）。技能前摇中改动它的构筑由 `BuildChangeTouchesWindup` 拒绝（`SkillWindingUp`）。构筑牌与其他已装牌共用同一份工坊容量。
- **需求条款与互斥**（`requires`、`exclusive`，`LDSkillCraft::Clauses`、`Legal`，与可释放性在同一个安装关口检查）：`requires` 列出宿主必须有的条款（`damage`、`displace` 击退或拉近、`hard_control` 眩晕、`slow`、`element`、`zone`、`bag`、`trap`、`creation` 书包或陷阱、`projectile` 方向卡面、`shield`、`self_move` 冲刺或后撤），由卡面或该技能上任一张牌（含自己）提供；`exclusive` 相同的牌在一个技能上只能有一张（只有自己用这个键的牌即每技能限 1）。卸下一张牌后缺了条款的牌从最后装上的起退回牌库；换卡面时与可释放性一样从最后跟过去的牌退起。
- **通用放大**（身体牌上作用于学会的全部 Q/W/E，构筑牌上只作用于宿主；`LDCombatSourceRules::CompileCardActive` 读本次释放合成后的投送与效果，不认能力 id）：
  - `delivery_amp`（`delivery` 为一种白板投送或 `any`）：该投送技能的范围（并入 K07 的面积增量）、施放距离（单位、弹道、投掷；在 K10 之后相乘）、弹道飞行速度、造物寿命（区域、书包、陷阱）；
  - `effect_amp`：击退与拉近距离、眩晕与减速（含区域减速）时长、护盾与治疗的全部系数、区域寿命；
  - 区域变长时保持原间隔，多出的时间按整跳补跳数；同一项的各份与各牌增量相加（`LDSkillCraft::AddPassive`、`ApplyPassives`），结果与顺序无关；每份每项至多 +100%，这些被动不触发任何事件，没有循环。
- **通用触发**（每个触发都写明主事件；派生结果不再触发同一张牌）：
  - `bag_burst`：持有者的书包被打破（不是到期）时，爆炸带该比例的伤害加成；主事件是书包被打破，爆炸是派生，炸破的其他书包各自只爆一次；
  - `reaction_momentum`（沿用）：持有者触发元素反应时得劲；
  - `crit_heal`：暴击的直接伤害按比例治疗来源（附带伤害、跳伤、持续伤害不算）；治疗不是命中，不会再暴击或再治疗；
  - `short_hp_cost`：学会技能的劲不够时，先付光劲条，差额按 `hp_cost` 的费率（每点劲占生命上限的比例，各份相加）付生命，付完会死则拒绝（`HealthShort`）；装了 `hp_cost` 的技能本来就全付生命，不走这条。
- **属性转换** `armor_to_ad`：每点额外护甲（投影护甲减去基础与等级护甲，取上限之前）加该比例的攻击，进 Cards 项。投影中的转换只读护甲与法强、只写生命上限、攻击与攻速，没有转换写它读的属性，所以顺序固定、不会循环。
- **单次释放的回劲上限**：一次释放的牌与载荷回劲（`momentum_gain`、`momentum_steal` 的所得、`skill_hit_momentum`、`reaction_momentum`、`haste_momentum`）合计不超过该释放编译后的劲耗（`FLDCombatCastLedger::RefundCapP2`，`GrantCastRefund` 与 `LDSkillCraft::RefundRoom`）。所以付劲的释放从自身回劲上净得不到劲，付生命的释放最多净得一次劲耗。基础的命中得劲（`MOMENTUM.SkillHit`）与脑力天赋的返劲不计入此上限。
- **配方命名**（`content.json` 的 `recipes`，按作者顺序）：每行写一种投送（或 `any`）和技能必须装有的构筑牌及最少份数，名称与图标在同 id 的显示行。`LDSkillCraft::MatchRecipe` 取总份数最多的匹配行，份数相同时指定投送的行优先于 `any`，再按行序。两个导入器都拒绝以下情况：非构筑牌、总份数少于 2、没有投送能装下全部牌、与前一行投送和牌组完全相同。
- **混战保护**（只对其他身体施加的控制）：
  - 强制位移（击退、拉近、互换）递减：共享窗口内依次保留 100%、65%、35% 的距离与时长，窗口在最近一次位移结束后 2 s 关闭；第 3 次位移结束后站稳 1 s，期间强制位移不生效，伤害照常（`LDCombatControl::DiminishDisplacement`）。互换计入受害者的递减但不缩短；受害者站稳时整次互换失败，返还该技能剩余冷却的 50%。
  - 硬控预算：在硬控递减之后，滚动 5 s 内至多受 2.5 s 硬控，越过预算的那次被截短，结束后 1.5 s 免疫硬控（`LDCombatControl::BudgetHardControl`）。
  - 同一次释放对同一身体只结算一次眩晕（`FLDCombatCastLedger::ControlStruck`，弹跳、穿透、区域每跳都算）；`momentum_gain` 与 `MOMENTUM.SkillHit` 一样每次释放每个身体一次。伤害照常每次命中结算。
  - 代价在释放时才付，所以前摇中被硬控打断的技能不付任何代价。
- **锁定落空**：锁定卡面瞄准身体时，目标在前摇结束时离开施放距离 + 150 cm 或断开视线，这次释放落空：付一半劲耗，冷却只走 1 s（`ALDCombatDirector::LockSlackCm`、`LockMissCooldownMs`）。
- **卡库基础规则**：
  - 拳里带招（`combo_cast`，身体牌）：安装时目标写明 Q/W/E 中的一个已学技能（`FLDCardTarget.Active`，默认第一个），换技能时跟到新技能；普攻第三段命中后真正放出该技能：照付劲与生命、进入它自己的冷却，前摇按该技能前摇减去普攻前摇（`QueueComboCast`）。
  - 纯辅助牌（`no_damage`）：宿主的伤害、区域伤害、目标生命比例伤害与流血全部清零，劲耗乘 `cost_ratio`（多份取最低，向上取整），冷却减 `cooldown_cut`（各份相加，不低于 0）；装了它的技能不再提供 `damage` 条款（`LDSkillCraft::ApplySupport`）。
  - 一次释放可放几层区域：每张牌的区域按牌的原生编号各成一层，同层合并、异层并存（`AddCopy` 的 `Layer`），`ReleaseMechanics` 逐层放置。
  - 宿主被动：构筑牌上的 `element_duration`、`burn_cap`、`reaction_factor`、`reaction_momentum`、`projectile_flight_amp`、`double_stall` 只作用于宿主技能的出口（`HostedOn`、`FLDPassiveEffectRef::ActsFor`）。
- **弹道与位移抵抗**：
  - 反弹（`reflect_stance` 给施法者一段反弹窗口并打断别人对他的锁定；`bag_reflect` 让书包反弹敌方弹道）：同一套 `ReflectFlight`，弹道连同载荷改归反弹者（击杀、助攻、记账），载荷保留 70%（`ReflectKeepBp`），不带首个施法者的回劲账本，可以打中原施法者，每个弹道至多反弹 2 次（`MaxFlightReflections`）。
  - 弹道形态（`flight`，仅方向卡面）：速度、半径、射程各乘一个系数，多份相乘；`projectile_return` 到射程尽头折返施法者一次、可再次命中；`wall_bounce` 撞到阻挡几何沿墙面法线镜像，次数相加。
  - 位移抵抗：其他身体的击退与拉近距离 = 体型保留 × `displace_resist` 窗口保留（多份取最低比例、时长相加）× 施法者自己脚下 `zone_steady` 区域的保留，合计不低于 25%（`DisplacementKeepBp`、`DisplacementKeepFloorBp`），没有免疫；`slide_on` 让被推者沿推力方向再滑一段（先加滑行再算抵抗）。
- **自身代价与持续伤害**：`craft_cost.vulnerable` 让施法者在 `vulnerable_duration` 内受其他身体的命中增伤；`bleed`（构筑牌）按快照的基础 + 攻击系数分若干跳造成物理伤害，每个身体至多 3 层构筑流血（`BleedMaxLayers`，最旧的让位），可被净化。
- **控制抵抗**：`control_guard` 在释放后的窗口内让施法者受其他身体的硬控只保留一个比例（带 `count` 时只对接下来几次）；身体牌 `control_rebound` 在其他身体的硬控落地后，于这次控制结束后的窗口内把下一次硬控按比例缩短，按冷却至多一次。两者都在硬控递减之后、硬控预算之前计算（`CommitControl`）。
- **蓄力** `charge`：没有新按键，也不按住：前摇（牌上 `craft_cost.windup`）就是蓄力，总是蓄满。编译时宿主的射程（单位、弹道、落点）、范围和击退/拉近距离 +`ratio`，释放时命中包 +`ratio`（重放不蓄力）；前摇中施法者受一份 `slow` 自身减速，随动作结束（释放或被打断）解除。眩晕与击退照常打断前摇且不付代价。
- **梭哈** `all_in`：付光整条劲，命中包按实付劲 / 劲耗放大，至多 `max_ratio`；重放、生命代价与劲不足付生命的释放不梭哈。
- **锁定打断** `lock_break`：释放时打断其他身体对施法者的锁定（前摇开始早于打断的锁定释放落空，按锁定落空结算），并在 `unlockable` 内不能被锁定（准入回 `TargetUnavailable`）。
- **击杀与助攻刷新**（身体牌 `takedown_reset`）：击杀刷新全部技能并补满劲；助攻只刷新窗口内对该目标命中过的技能，每个技能每 6 s 至多被助攻刷新一次，并回 30 劲（`AssistRefreshMs`、`AssistMomentumP2`）。冲刺被同一个身体刷新后 4 s 内不会再被它刷新（`DashTargetRefreshMs`）。
- **推、撞与连带**（`LDCombatLibraryDirector.cpp`，`AnswerPushBlock`）：带库牌的击退被墙或身体挡住时按牌回应。`push_crash` 撞墙眩晕 `wall_stun`，撞到身体时两人都吃撞击伤害（基础 + 攻击系数，`impact_magic` 时改魔法并加法强系数）并眩晕 `body_stun`；`push_transfer` 把剩余距离的比例传给被撞者，每个身体每次推只接一次（`TransferredEffectId`）；`push_rebound` 沿墙面法线弹回，再飞剩余距离的比例，次数相加。`stat_scale` 的 `knockback` 项可以写在要求宿主有 `displace` 的牌上。
- **库牌命中骑乘**：`dual_damage` 在合成时把自适应份额同时记到物理行的攻击系数和魔法行的法强系数；`tally_double` 每次释放给每个被原生直接命中的身体记一笔，记满后下一次释放命中包与控制 ×2 并清零；`low_hp_amp` 按施法者每少一成生命放大命中包与控制；`tether` 绑住第一个被原生直接命中的身体，超过 `length` 每 150 ms 用冲刺把两端拉回（按各自位移保留分摊），超过 `break`、施法者被硬控或任一方死亡时断开；`projectile_fan` 把弹道按角度均分成多发，每发独立命中。
- **库牌地面与造物**：`ground_ice` 在落点（弹道时沿射程铺一条）放冰面；`tape` 在落点垂直于投掷方向拉一条线，敌人的脚跨过时眩晕并减速一次；`zone_push` 让区域每跳把前方锥形内的人往外推（移动推挤，不计控制递减）；`zone_follow` 让区域跟着施法者；`demolish` 放大对书包的伤害，并让范围内的敌方未触发陷阱和敌方区域立即结束；`bag_slide` 让书包被带击退的命中打中时连续滑行（按 `ECC_WorldStatic` 扫掠停下，推开途中遇到的身体，每个一次）；`escort_bag` 在施法者身后跟一个不爆炸的小书包挡弹道；`leap` 沿抛物线把施法者送到投掷落点，越过中间的身体与矮墙，落地冲击以落点为中心；构筑牌冲刺的 `backward` 朝瞄准反方向。
- **碰瓷** `flop`：释放后窗口内下一次被其他身体原生直接命中或强制位移时作废这次命中，回劲，出手者在 `reach` 内则被眩晕；窗口随之关闭。
- **换装与冷却**：一个槽的卡面行共用冷却族 `cd_craft_<q|w|e>`，Combat 按冷却族找回该槽的轨道并改绑到新行（`PlanTrackBindings` 的 `bRebind`），所以换卡面、装卸构筑牌都不改 `ReadyAtMs`；白板技能始终只有 1 格充能（`LDCombatSourceRules::SkillCharges`），书包数量与被动都不加充能，冷却中装牌不会多出一次释放；固定技能仍是一个定义一条轨道。技能条款在起手和释放时各读一次，所以本人的技能前摇未结束时，凡是会改动这个技能的构筑变更（换它所在槽的卡面、在它上面装卸牌、替换或遗忘它）都回 `SkillWindingUp`（`ALDCombatDirector::BuildChangeTouchesWindup`，规则 `LDCombatSourceRules::TouchesSkill`），其余变更照常；已释放的弹道、落点和命中使用释放时的条款快照。

## 自动强化实验

默认关闭的隔离实验（决定 M-12），参数在 [内容与数值 §3.2.2](../demo/CONTENT_AND_BALANCE.md#322-自动强化实验参数默认关闭) 单点维护。
`EMPOWER.Enabled=1`，或房主进程带 `-LDEmpower` 时开启；`-LDEmpowerHost=Basic|Q|W|E|D` 让没选过宿主的参赛者都用这个宿主（评测用）。
关闭时以下规则全部不生效。纯规则在 `LDAutoEmpower`，身体与记录上的部分在 `LDCombatEmpowerDirector.cpp`。

- **技能不耗劲**：开启时已学 Q/W/E 的劲耗记为 0，只受冷却限制；交战被动改用 `EMPOWER.CombatPerSec`（脑力加成照算）；一次释放最多 `EMPOWER.SkillHitTargets` 个目标给 `MOMENTUM.SkillHit`；持续伤害、区域、地面和结算引发的反应只给 `EMPOWER.DerivedReaction`；脑力关键石不再返还劲。
- **宿主**：每人一个，存在战斗记录里、跨命保留。玩家在构筑环上空手点普攻/Q/W/E/D 的宿主格指定（`ServerSetEmpowerHost`，序号单调，重复或更旧的请求不生效，实验关闭时拒绝并提示）。没选过时，真人用普攻，AI 用构筑身份最重的格（`LDAutoEmpower::HostScore`）：已学技能按技能等级 − 1 加其上的牌数，D 按其上的牌数；每个格还加上与它的处理器（及已学技能自身）共享词汇的身上牌（`ProcessorVocab`：拳为普攻、连击、攻速、暴击，动为冲刺与移速，守为护盾、护甲、生命、受伤与受控，攻与阵为技能命中、施法、元素与反应等），身上牌不再一律算给普攻；同分时已学技能优先，再按 Q→W→E→普攻→D。
- **起手判定**：宿主上的本人动作在起手时劲 ≥ `EMPOWER.Threshold` 即为强化动作（`FLDCombatAction::bEmpowered`）。普攻与 D 只在针对参赛者时（D：视野半径内有敌方参赛者）判定；视野半径内没有敌方参赛者时，打野怪、打假人也算。D05 后续段、分支再放窗口、K06/A08 重放都不判定。攻类强化起手加 `EMPOWER.StrikeExtraWindupSec`（与承诺起手相加；落点预警与锁定提示按合计释放时刻显示）。
- **释放扣费**：强化动作释放时劲仍 ≥ `EMPOWER.Cost` 就扣费并生效，打空也扣；此时劲不够则按普通动作释放、不扣（`LD_EMPOWER outcome=short`）。前摇被取消或打断都不扣。
- **处理器**：普攻为拳，D 为动；技能按合成后的效果分——强化普攻包为拳，冲刺为动，自身护盾为守，放置区域/陷阱/书包为阵，其余为攻。
  - 拳：本拳按第 3 段结算（连击不推进也不重置），推开目标 `EMPOWER.FistPushCm`，前方扇形内其他敌人吃本拳 `EMPOWER.FistConeRatio` 的追加伤害。单包拳技释放后，下一拳就是不再扣费的强化拳；多包拳技多 `EMPOWER.ExtraCount` 包。
  - 攻：范围、直线长宽、弹道射程与半径、击退距离乘 `EMPOWER.ShapeScale`，扇形角度乘 `EMPOWER.ConeAngleScale`（射程不变），伤害不乘；叠加元素层。
  - 守：本次给的护盾被打破或到期时，向 `EMPOWER.GuardBurstRadiusCm` 内爆开本次护盾量的 `EMPOWER.GuardBurstRatio`。这层护盾的所有爆炸（自身、Y06 每层一次）都带本次强化序号。
  - 形态变化（每条对应规格 §2.3 一行所复用的机制，`LDAutoEmpower::ApplyForms`）：攻的单体击退撞墙眩晕至少 `EMPOWER.WallStunSec`；弹道穿过路上所有身体、每人吃全额；技能自身元素留地面——火在脚下留火场（范围同本次区域），水在直线终点留水洼，各持续 `EMPOWER.GroundSec`。拳宿主带 A05 飞行普攻时不打扇形，改为弹体穿透到射程尽头，后续每人吃 `EMPOWER.FistConeRatio` 的追加伤害。
  - 动：穿过身体不被拦停，一次最多结算 `EMPOWER.DashContactCap` 个接触（多出的不算接触），冲刺技能每个接触都吃原生命中；不刷新、不改冲刺距离与冷却；落地在 `EMPOWER.QuakeRadiusCm` 内减速。
  - 阵：区域（含跳数）、陷阱、书包（含生命）持续与范围乘 `EMPOWER.ShapeScale`，陷阱引信最多 `EMPOWER.WardFuseSec`；叠加元素层。
  - 元素层：技能元素，否则该技能上元素类构筑牌的元素——烫加层、湿减速、麻追加 R 的份额、馊延长、冻让本次命中定身 `EMPOWER.ElementChillRootSec`（计硬控递减）。
- **防递归**：强化动作打开的连锁（`FChainTrack::bEmpowered`）与带强化序号的命中（`EmpowerSerial`）在结算中不给施法者任何劲（记 `blocked`），受害者的劲变化照常；重放与派生施放不判定、不继承载荷。
- **表现**：本人劲条在门槛处有刻度，达到门槛变金，标签显示宿主（`劲·Q`）；宿主技能槽常驻细金边，就绪且可用时呼吸；构筑环宿主格带金色“劲”标。他人只看到公开的 `EmpowerReady`（达到门槛且宿主现在可用时的处理器类别）：头顶劲条变金，目标卡写“强化就绪（类别）”。
- **遥测**：每次判定释放写 `LD_EMPOWER`（宿主、处理器、序号、扣费、前后劲、`applied|prepaid|short`）；改宿主写 `LD_EMPOWER_HOST`；`LD_HIT empower=<序号>`；`LD_MOMENTUM` 加 `empower=`、`empower_spent=`、`blocked=`、`armed_ms=`（劲 ≥ 门槛的时长）。
## 隔离原型

服务器命令行开关（`LDProtoFlags`，每个进程只读一次）。开关不写入 `SourceData`，也不参与内容哈希；不带开关时，所有规则与正式版本一致。启用时写一行 `LD_PROTO flags=… params=…`；参数无效时写 `LD_PROTO_INVALID`，并且不启用任何原型。

- **急眼了（C-10，`-LDProtoAgency`）**：真人或 AI 选手每受到他人的控制，就按权重记录失去操作权的时段。权重：眩晕、击退与嘲讽 1.0（嘲讽可用 `-LDProtoAgencyTauntWeight=` 在 0–1 内调），定身 0.5，沉默与缴械 0.2，减速 0；同一时刻多个控制重叠时，只按其中最大的权重计算一次。
  - 触发：滑动窗口 `-LDProtoAgencyWindow=`（默认 2.5 s）内的累计值达到 `-LDProtoAgencyThreshold=`（默认 1.4 s）时触发，触发时刻精确到毫秒（`AgencyDueMs`）。两次触发至少间隔 `-LDProtoAgencyCooldown=`（默认 6 s）。不带参数的开关即 C-16 选定的参数组合。
  - 守护期：触发后进入 `-LDProtoAgencyGuard=`（默认 1 s）守护期，期间新的硬控不生效。
  - 两种变体：`-LDProtoAgencyCut=Immediate`（V-Cut，默认）立即结束他人施加的眩晕、定身、缴械、沉默与嘲讽，击退的位移照常完成，但不再锁定输入；`NextControl`（V-Next）不结束当前控制，只防住下一次。
  - 翻滚：同一连击链（距上一次击退结束不到 2 s）中，第 `-LDProtoAgencyRollFrom=`（默认 3）次及以后的击退，以及守护期内受到的击退，都照常推开身体，但不锁定动作、不打断前摇与移动指令，也不计入失去操作权的时长。
  - 日志：`LD_PROTO_AGENCY trigger|guarded|roll`。守护期内所有看得见该选手的人（包括本人）在其头顶看到开发用文字“急眼了”（[视野与 UI](VISION_AND_UI.md)）。翻滚击退推开期间，位移仍由根运动接管。
  - 判据探针：见下文“检查入口”。

## 检查入口

- 纯规则：`Lockdown.Rules.DemoCombat*`、`Lockdown.Rules.DemoAttributeProjection.*`、`Lockdown.Rules.DemoMechanics.*`、`Lockdown.Rules.DemoBuildPrimitives.*`、`Lockdown.Rules.Combat.*`、`Lockdown.Rules.DamageRecap.*`、`Lockdown.Rules.BuildBlueprint.*`。
- 拥有连接场景：`Scripts/RunDemoCombatCheck.ps1`、`Scripts/RunDemoCampCheck.ps1`。
- 急眼了原型判据探针：`.\Scripts\RunAgencyProbe.ps1 [-Switches '-LDProtoAgencyThreshold=2.2',…]`（`Lockdown.Probe.AgencyCriteria`）。它让 `control_chain_model.py` 中的脚本化攻击者经权威控制路径施加控制，不包含伤害、位移和真实墙体（撞墙眩晕按击退结束时刻施加）。每个场景分别以关闭、V-Cut、V-Next 运行，结果写入 `Artifacts/ProtoAgency/agency-probe-*.json`，并给出单人连招触发次数、三人围攻首轮保留率、墙边急速围攻首次可逃时刻这三项判据。
