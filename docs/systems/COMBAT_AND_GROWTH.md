# 战斗与成长实现手册

权威战斗结算、属性投影、冷却、元素、白板技能合成与构筑蓝图（`LDCombatDirector`、`LDAttributeProjection`、`LDTacticalRules`、`LDCombatActions`、
`LDCombatEffects`、`LDCombatCards`、`LDCombatElements*`、`LDCombatMonsters`、`LDSkillCraft`、`LDBuildBlueprint*`）。公式含义见[内容与数值](../demo/CONTENT_AND_BALANCE.md#公式与政策)。

## 所有权与不变量

- `ALDCombatDirector` 拥有全部身体（参赛者、野怪、Boss、书包等造物）的生命、劲、护盾层（`ShieldLayers`）、冷却轨道、控制、弹道、区域、地面状态、承伤回放与助攻账本。
- `LDAttributeProjection` 一次算出最终属性并夹到目录上下限；不逐来源取整或封顶。已分配点进 `PermanentChoices` 项，每张已装牌所带的 1 点五维进 `Cards` 项。
- **属性里程碑**（规则见 [App Spec §4](../APP_SPEC.md#4-经验与成长)）：`LDMilestones` 是唯一的点数与档位规则（`FStatPoints` = 已分配点 + 已装牌的 `stat`，
  `TierFor` / `TiersOf` 按 `GROWTH.MilestoneTier1/2/3Points`）；投影把结果写进 `FLDAttributeProjection::StatPoints` / `Milestones`，HUD、AI 与结算都只读它。
  战斗规则集中在 `LDCombatMilestoneDirector.cpp`，只看持有者 `BuildProjection.Milestones` 与 `MILESTONE.*`：`InstallBodyProjection` 发现档位变化即调
  `DropLostMilestones`，失去的档留下的存粮层、千层的不到期层、虚血、里程与掏兜层数当场清除；休息与死亡由 `ClearMilestoneState` 清空。
  占圈类三档只经既有权威入口：接盘写进 `FLDCaptureEvent::TakeoverBp`（地盘）与 `FLDObjectiveState::NoteTakeover`（迷你旗、擂台），
  画地由 `ReadZoneContests` 产出 `ZoneContest` 事实与 `FPresence::bZoneContest`，盾在人在由 `HoldsChannelAgainstControl` 在控制提交时决定是否打断，
  掏兜排入 `PendingEmblemKnocks` 由 `FLDTurfRush::Knock` 执行，跑没影由终局携带者标记取延迟轨迹点。对手只经 `FLDObservedUnitView::MilestoneTopMask` 看到三档。
- **冷却轨道**：每个技能一条 `(Match, Contender, AbilityId)` 轨道，存绝对 `ReadyAtMs`；换槽、换卡面、死亡都沿用。一个槽的卡面行共用冷却族 `cd_craft_<q|w|e>`，
  换卡面或装卸牌时轨道改绑新行（`PlanTrackBindings`），不改 `ReadyAtMs`。D 冲刺单独一条 `Innate` 轨道。
- 技能条款在起手与释放时各读一次；前摇中任何会改动该技能的构筑变更回 `SkillWindingUp`（`BuildChangeTouchesWindup` / `TouchesSkill`）。已释放的弹道、落点与命中用释放时快照。
- 劲、冷却与代价只在成功 `Release` 时提交；前摇被打断不付任何代价。

## 结算顺序

1. **权威步**内顺序固定，不依赖 Actor Tick：回复积分 → 到期前摇、弹道、区域脉冲、跳伤、野怪延迟段 → 控制递减、护盾到期、位移完成 →
   原子冻结本步全部致死事实并提交奖励 → 之后才由 GameMode 推进地盘、野外目标与胜负。
2. **伤害**：一次命中只有一个伤害包（卡面与构筑牌的伤害在合成时已相加），按目标唯一的抗性（`ResistP2`，含破防）结算；暴击倍增整个包；吸血与命中触发按整次合计。
3. **治疗**一律走 `HealBody`（受馊削减；溢出转盾与存粮在这里结算）。
4. **元素**：一次命中先挂灼烧层，再按湿、麻、冻、馊的固定顺序结算（`ApplyElements`），与装牌顺序无关。
5. **护栏（技术，非玩法）**：一个权威步的命中数与排队命中有上限（`TechHitsPerStep`、`TechPendingHitsCap`），超出记 `LD_CHAIN_GUARD`；连锁有深度与单步上限。
6. **重放防护**：免费自动重放不得劲、不减其他技能冷却、不武装命中返还（回劲上限为 0），切断自我放大循环；
   命中返还冷却（`hit_refund`）只返还冷却本身，不返还分期折成的那段冷却（`FLDCombatTrack::LastInstallmentMs`）。

## 白板技能合成

白板技能 = 一行卡面（`abilities` 的 `craft_<槽>_<卡面>`，只能放进自己的槽，`LDProgression::CraftedSlot`）+ 装在上面的构筑牌。
入口 `LDCombatSourceRules::CompileCardActive`：每次读取技能条款都从已装牌重新合成（`LDSkillCraft`），不为任何组合保存独立技能。

- **卡面**：投掷 `GroundPoint` + `ground_impact`、方向 `DirectionProjectile`、锁定 `Unit`、自身 `Self` + `self_area`；自带一份按技能强度加成的伤害，不装牌也能放。
  槽一开放就放默认卡面（`DefaultDelivery`），所以三个槽永远有技能可放。
- **唯一安装判定** `LDProgression::CheckInstall`：服务器安装、HUD 预览与拖放、AI、牌候选共用。顺序为目标 → 词条（`requires` / `exclusive`）→ 能投送全部载荷（`LDSkillCraft::Fits`）→
  可释放（`Castable`：编译后劲耗不超过 `MOMENTUM.Max`，付生命的技能付出低于生命上限）→ 能合成（`Composes`）→ 容量。
  不会出现装上却不生效的牌。卸下或换卡面后缺条款或放不出的牌，从最后跟过去的起退回牌库。
- **合并**：同一操作只保留一份，结果与获得、安装顺序无关；同名多份各算一次，收益与代价都叠；所有 `damage` 的基值与系数加进卡面的一个伤害包。规则在 `LDSkillCraft::AddCopy`。
  每张牌的区域按牌的原生编号各成一层，同层合并、异层并存。
- **编译顺序**：等级成长（固定数值）→ 载荷合并与 `craft_cost` → 非攻击 → `cooldown_cost`、`reshape` 等乘算修饰 → 释放时冷却急速与技术下限。
  `craft_cost` 不随等级成长；重放与再放不付。
- **非攻击**（槽的开关 `FLDLearnedActive::bNonAttack`，经 `FLDAttributeProjection::NonAttackActives` 进合成）：`LDSkillCraft::ApplyNonAttack`
  把合成后 `damage`、`zone_damage`、`hp_damage`、`bleed` 的基值与系数清零，`stat_scale` 也不再加伤害，命中与其余载荷照常；劲耗乘 `SKILL.NonAttackCostRatio`（向上取整）。
  补偿由 `AddNonAttack` 加进本次释放的通用放大项，与 `delivery_amp`、`effect_amp` 相加成一个倍率：锁定射程、方向射程与弹速、投掷范围、自身的护盾与治疗系数及 `self_buff` 属性值（含 `by_stat` 各维的属性与受疗比例）。
  冷却不变。非攻击的技能不提供“伤害”词条（`Provided`），安装判定与 `Castable` 按该槽的状态计算。
- `self_buff` 的 `by_stat`（上头）按五维顺序各带一包：释放时取持有者投影点数最高的一维（并列取靠前的），给出那一包的限时属性；
  体格一包的 `receive` 让持续期内新得的治疗与护盾按比例增加（在馊的削减之后）。同一技能两张时各维逐项相加。
- **只作用于宿主**：构筑牌上的 `delivery_amp`、`effect_amp`、`element_keep`、`burn_cap`、`reaction_factor`、`reaction_momentum`、`projectile_flight_amp`、`double_stall`
  只作用于宿主技能（`HostedOn`）；放大只出在构筑牌上。同一宿主上的放大各份相加，每份每项至多 +100%，不触发事件，没有循环。
- **释放的元素**：一次释放按灼烧、湿、麻、冻、馊的顺序取编译后载荷里的第一个元素，没有就取留痕的元素；它给咒刃回响的普攻，
  也记为本人最近用过的元素（`TrailElement`），一路留痕的冲刺轨迹用它。
- **单次释放回劲上限**：一次释放的牌与载荷回劲合计不超过该释放编译后的劲耗（`FLDCombatCastLedger::RefundCapP2`）；基础命中得劲不计入。
- **白板技能只有 1 格充能**（`SkillCharges`），冷却中装牌不会多出一次释放。
- **配方命名**：`LDSkillCraft::MatchRecipe` 取总份数最多的匹配行，同分时指定投送的行优先于 `any`，再按行序；导入器拒绝非构筑牌、少于 2 份、无投送能装下或与前一行重复的配方。
- **混战保护**（只对他人施加的控制）：强制位移在共享窗口内递减并有站稳期；硬控在递减之后还受滚动预算约束（`LDCombatControl`）；
  同一次释放对同一身体只结算一次眩晕与一次得劲。位移距离由体型与 `displace_resist` 相乘，有下限、没有免疫。
- **锁定落空**：锁定卡面的目标在前摇结束时超出距离余量或断开视线，释放落空，只付一半劲耗并进入短冷却。
- **书写约束**（`DemoContent._validate_build_card` 与原生 `BuildShape` 一致）：构筑牌的控制只有减速与眩晕；拉近必须带 `knockback`；区域与区域载荷同时出现，从生效起每跳直到结束；
  宿主可能没有的条款（护盾、书包、击退、伤害、控制）必须由同一张牌自带。“飞的”（`flies`：技能带弹道或位移）只能由宿主提供，
  `projectile_return`、`projectile_flight_amp`、`projectile_pierce` 的牌必须 `requires` 它，`stat_scale` 的 `flight_speed`、`knockback_distance` 项也一样；
  `wall_bounce` 同时作用于宿主的书包和墙，任何宿主都能装。
  `creation`（摆件）条款由书包、陷阱、区域、封条和连线桩提供；`anchor`（可冲回）由摆件或“飞的”提供。
- **按属性改宿主**（`stat_scale`，一张牌每项至多一行）：`flight_speed` 把属性×比例加到弹速上（在 `flight` 的倍率之前），`knockback_distance` 加到击退距离上（cm），
  `crit` 让该技能的原生直接命中按属性×比例的暴击率暴击，倍率用现有暴击倍率（与 Y09 同时存在时取大，不叠加）。
- **元素牌**：`reaction_factor` 让宿主触发的反应把主目标伤害的 `ratio` 波及 `radius` 内的其他身体与摆件（`HitBagsInCircle`）；
  `element_keep` 让宿主挂上的元素（标记与火层）不被它参与的反应消耗。

## 自己的命中与自己的摆件

卡牌按三类名词互动：飞的（弹道、被打飞的身体、被推走的摆件）、摆的（书包、陷阱、区域、胶带）、身上的（元素、护盾、生命、劲）。
下面三条世界规则让同一类名词上的牌天然互通，不靠组合专用逻辑。

- **被打飞的身体也是飞的**：推人技能上的 `projectile_flight_amp` 与 `projectile_return` 观察被推身体的飞行（`WatchKnockbackImpact`）。
  飞行距离含反弹、转交前各段（`FLDCombatKnockbackImpact::PriorFlownCm`）；撞墙或撞人时按距离加成撞击伤害，并按同一比例让技能自己的伤害包再结算一次
  （`QueueFlightCrash`，附加伤害，不再被放大）。带 `projectile_return` 的推，飞完后从当时位置飞回出手点（释放时施法者的脚下，`ReturnPush`，只回一次；撞墙后还有反弹次数时先反弹）；
  被它推走的自己的书包滑完后也滑回出手点，回程再结算一次（`FLDCombatBag::SlideHomeCm`）。
- **推着走**：带 `projectile_carry` 的弹道穿过沿途每个身体，各按满额载荷结算，并沿飞行方向把它推到射程尽头（剩余射程、弹速）；碰到的自己的书包同样滑到尽头。
- **穿人**：推人技能上的 `projectile_pierce` 让被推的身体穿过它撞上的身体继续飞（剩余推距，至多 `count` 个），被穿过的身体按 `damage_ratio` 结算释放载荷（`AnswerPushBlock`）。
- **弹回**：`reflect_stance` 的窗口内，撞向施法者的被击飞身体和滑行书包被镜面弹回（`AdvanceLibrary`，与随身挡板同一反弹）。
- **自己的命中作用于自己的摆件**：同一拥有者的另一次释放（`EffectId` 不同，`IsOwnCreationHit`）命中自己的书包时，带推的命中把书包推离命中来处、拉的拉近
  （`TouchOwnBag`），有伤害的命中把它引爆；命中自己的已布陷阱时触发它，拉的命中把陷阱拉近而不触发；弹道沿实际经过的路径按先后碰到自己的书包和已布陷阱，每次飞行各只碰一次（`TouchOwnBagsOnSegment`）。
  造出摆件的那次释放永远碰不到它；护送书包不受影响。
- **摆件也是命中对象**：释放先碰到自己的书包、还没碰到身体时，`swap` 与书包换位，`tether` 拴住书包（超出绳长时书包滑回施法者，`OwnBagRiders`）。
  `chain_bounce` 也跳向更近的自己的书包和已布陷阱并引爆它；`push_crash` 的被推身体撞上推人者的书包时按撞墙结算并引爆书包；
  `demolish` 让范围内自己的书包与陷阱立即引爆（陷阱不等引信）；`ground_relocate` 也认书包与连线桩。
  区域、封条到期时与书包、陷阱一样触发 `creation_burst`；身体越过封条时还结算这次释放的载荷（每个身体一次）。
- **摆件碰到身体就结算出身技能**：被自己推走的书包沿途碰到的每个合法身体各结算一次书包的载荷，推力从书包背后指向身体（`AdvanceLibrary`，`LD_BAG_SLIDE_SETTLE`）。
- 推撞相关的撞击伤害与撞墙眩晕在释放载荷里相加或取大，`push_crash`、`impact_magic` 与击退自带的撞击互不覆盖（`BuildReleasePayload`）。

## 墙、封条、弹弹乐与踢球

- **墙**：带 `length` 的书包是一堵墙（`FLDCombatBag::HalfLengthCm`、`Along`，`size` 是半厚）。它的阻挡体沿墙铺满，身体过不去；
  区域、锥形、弹道、电链、拆迁、贴附和冲回都按墙线上离自己最近的点结算（`BagNearest`、`BagGapToSegment`），爆炸仍以中点为圆心。
  被击飞的身体撞墙按撞墙结算（撞墙眩晕、`push_crash`、`push_rebound`），书包的阻挡体与静态几何一样拦下推力（`MoveUpdatedComponentImpl`）。
  墙不受书包的每技能数量上限：每堵墙按自己的寿命存在，冷却允许几堵就立几堵。墙中点落在瞄准处地面上，阻挡体按约 `LDCreationGround::SegmentCm` 一段分段，
  每段立在其下方的可走地面上（`LineFeet`，向两侧逐段沿坡找地面），所以坡上的墙贴着坡面；客户端代理用同一算法摆放墙段。
  墙落下、滑到或被挂到谁身上，被压住的身体都可走出来（服务器阻挡体与远端客户端代理在它离开前忽略它，`FLDCombatBag::Ghosts`、`GhostBodiesInBag`），离开后照常阻挡；
  挂在身体上的墙不挡它自己的主人。
- **拖动放线**：地面技能的封条和墙可以拖动放置。按下处定中点，拖到的方向就是线的方向（请求的 `Target.Direction`，
  落进 `FLDCombatCastLedger::LineAlong`）；不拖或拖得太短时，线仍以按下处为中点，垂直于施法者脚下到落点的方向。
  其他投送的墙垂直于瞄准方向；弹道落地时的书包仍放在其冲击范围外。方向技能的封条从施法者脚下沿瞄准方向拉出封条长度。
  封条可穿过：敌人跨过线时被绊住（封条的眩晕与减速），同时结算一次这次释放的载荷，每条线对每个身体一次；墙挡路，到期或被打破时炸开技能效果。
  封条两端的桩立在各自下方的地面上。
- **弹弹乐**（`wall_bounce`、`push_rebound`）：技能的弹道撞墙反弹；技能放下的书包和墙被推、被踢后滑动撞到静态几何或另一面墙、书包时反弹（同样次数）；
  这个技能放下的墙把撞上来的被击飞身体（按它的 `push_rebound`）和弹道（不分敌我，造出它的那次释放除外）沿墙面弹开，被弹开的弹道不伤墙；
  拥有者另一次释放的弹道碰到自己的弹性墙时只反弹，不推动也不引爆它。
- **元素附着**：墙、书包与封条随观察事实公开它们所带释放的元素（`ElementsOfHit`），客户端沿墙与封条在地面上播放身体元素状态同一套 Niagara（`BurnState` 等），
  多个元素沿线交替；拥有者自己的效果略亮。
- **踢球**：右键自己的墙，走到普攻距离、看得见它后一拳踢出（`KickBag` 移动指令、`KickOwnBag`；随身挡板和连线桩不可踢）。书包沿离开踢球者的方向滑出 `COMBAT.BagKickCm`，墙垂直于墙线滑出、沿坡面贴地，
  只被正面迎上的静态几何或另一面立着的墙、书包拦下（贴着、擦过或在身后的不拦；`LD_BAG_SLIDE_STOP`、`LD_BAG_SLIDE_REBOUND` 记录停在哪、被谁拦或弹开），
  滑动中碰到的身体按“摆件碰到身体就结算出身技能”结算；平 A 踢书包不造成伤害。滑行的书包和墙也是“飞的”：
  技能带 `push_transfer` 时，被撞的身体沿滑行方向接着飞剩余滑行 × 比例（`LD_BAG_SLIDE_TRANSFER`）；带 `push_crash` 时两边都疼都晕——
  身体眩晕并吃撞击伤害，墙停在撞上处并扣同样的撞击生命（`LD_BAG_SLIDE_CRASH`）。

## 改道与派生结算

入口在 `LDCombatRouteDirector.cpp`。改道牌不写组合专用逻辑，只改释放载荷的去向。

- **来源继承**：释放时把载荷模板存进 `FLDCombatCastLedger::SourcePayload`。区域、牵绳、书包、陷阱、连线、存盾、赊账都从这份模板结算（`QueueDerived`），
  伤害按 `DeliveryScaleBp` 缩放。强制位移（牵绳拖拽、弹弓甩出）走 `ForcedPush`：会读翻滚、位移保留和冰面，并带上源技能的推人效果
  （`slide_on`、`push_crash`、`push_transfer`、`push_rebound`、撞击伤害、撞墙眩晕）。它是移动，不是控制。
- **防递归**：派生命中 `bDerived` 不算原生直接命中，不再触发派生结算、命中附带效果、返还或得劲。同一次释放、同一种触发对同一个身体只结算一次（`TakeDerived`）。
- **组合顺序**：
  - 互斥键保证同类改道只有一个：`payload_route`（存盾、赊账）、`self_yield`（见者有份）。
  - 自身收益改道先决定护盾、回复、增益什么时候给，并把它们记进账本。
  - 存盾随后作用于实际给出的每一层护盾。释放当场给盾时，载荷不再投送，只在破盾或到期时爆出。
    技能自己不给盾时，载荷存进施法者身上剩余时间最长、还没存东西的一层护盾（任何来源）；身上没盾就照常投送。
  - 赊账只拦截原生命中的控制、元素和附带效果。伤害照常结算，挂在目标身上的账由同一施法者的下一次主普攻结清。
- **支付**：改道牌只付自己的 `craft_cost`，派生结算不再收费。弹弓把拉近牌自带的距离当拉近，技能其余的推距在拉近结束后沿按下时的瞄准方向甩出（光标方向；地面与锁定技能为朝落点或目标的方向；按下没带方向时用释放时的朝向），两段距离不相加。
- **带回**：弹道被身体或障碍挡下（或飞到射程尽头）后折返施法者，返抵时按命中的身体数发放延迟的收益。
- **连线**：`link_line` 的释放留下一根桩（落点；其他投送在脚下；`hp`、`radius`、`duration`，每个技能一根，新的替换旧的，消失不爆炸、不挡人）。
  桩与同一拥有者的每个其他摆件（书包、已布陷阱、别的桩）之间连线，身体的脚越过连线时结算桩所属那次释放的载荷（`LinkSegments`、`AdvanceRoutes`）。
- **说到就到**：释放后的窗口内，技能冷却时再按同一个键，就向这次释放留下的最近书包、陷阱、区域、还在飞的弹道或正被它击飞的身体快速冲刺；不增加按键，不付费。窗口内可用性视图把该键报为可按，本人投影带窗口截止时间（`BlinkUntilMs`），操作条显示可冲回。安装条件是 `anchor` 条款。

## 局末构筑蓝图

结果正常锁定时，每位真人收到本局 `FLDBuildBlueprint`（构筑结构变更的时间段、卡面与攻击/非攻击开关、五维、已装牌、伤害统计），由 `LDBuildBlueprintStore` 原子写入
`Saved/Blueprints/`，自动保留数量与总大小有上限；`ULDBlueprintPanel` 只读查看与导入导出，不能一键套用。

## 自动强化实验

默认关闭的隔离实验（`EMPOWER.Enabled=1` 或房主带 `-LDEmpower`；`-LDEmpowerHost=Basic|Q|W|E|D` 指定宿主）。关闭时以下全部不生效。
纯规则在 `LDAutoEmpower`，身体部分在 `LDCombatEmpowerDirector.cpp`。

- 开启时技能劲耗记为 0；宿主上的本人动作在起手时劲达门槛即为强化动作，释放时仍够就扣费生效（打空也扣），不够按普通动作释放。前摇被取消不扣。
- 处理器按合成后的效果分：拳（普攻包）、动（冲刺）、守（自身护盾）、阵（区域 / 陷阱 / 书包）、攻（其余），形态变化在 `LDAutoEmpower::ApplyForms`。
- 强化打开的连锁与带强化序号的命中不给施法者任何劲（记 `blocked`）；重放与派生施放不判定。
- 遥测：`LD_EMPOWER`、`LD_EMPOWER_HOST`、`LD_HIT empower=`、`LD_MOMENTUM` 的 `empower*` 与 `armed_ms` 字段。

## 隔离原型

服务器命令行开关（`LDProtoFlags`，每进程读一次），不写入 `SourceData`，不参与内容哈希；不带开关时规则与正式版一致。
启用时写 `LD_PROTO flags=… params=…`，参数无效写 `LD_PROTO_INVALID` 且不启用任何原型。

- **急眼了**（`-LDProtoAgency`）：按控制类型加权记录失去操作权的时长，滑动窗口内达到阈值即触发守护期（期间新硬控不生效）；
  变体 `-LDProtoAgencyCut=Immediate|NextControl`；参数见 `LDProtoFlags`。日志 `LD_PROTO_AGENCY`；守护期头顶显示开发用文字。
  判据探针：`.\Scripts\RunAgencyProbe.ps1`（`Lockdown.Probe.AgencyCriteria`）。
- **终局单地盘循环**（三个开关可单独或组合启用，规则测试 `Lockdown.Rules.TurfRush.Prototypes`）：
  `-LDProtoMintReset` 产章后地盘清空归属，冷却结束须重新喷涂；`-LDProtoTurfDormancy=<秒>` 产章后地盘休眠这么久（替代批准的冷却），迫使轮转到别的地盘；
  `-LDProtoDeliveryContest` 投递门内有其他可拾取的参赛者时投递读条暂停。
