# 战斗与成长实现手册

权威战斗结算、属性投影、冷却、元素、白板技能合成与构筑蓝图（`LDCombatDirector`、`LDAttributeProjection`、`LDTacticalRules`、`LDCombatActions`、
`LDCombatEffects`、`LDCombatCards`、`LDCombatElements*`、`LDCombatMonsters`、`LDSkillCraft`、`LDBuildBlueprint*`）。公式含义见[内容与数值](../demo/CONTENT_AND_BALANCE.md#公式与政策)。

## 所有权与不变量

- `ALDCombatDirector` 拥有全部身体（参赛者、野怪、Boss、书包等造物）的生命、劲、护盾（单一盾池：`Shield` 与 `Resources.ShieldP2`）、冷却轨道、控制、弹道、区域、地面状态、承伤回放与助攻账本。
- `LDAttributeProjection` 一次算出最终属性并夹到目录上下限；不逐来源取整或封顶。已分配点进 `PermanentChoices` 项，每张已装牌所带的 1 点五维进 `Cards` 项。
- **属性里程碑**（规则见 [App Spec §4](../APP_SPEC.md#4-经验与成长)）：`LDMilestones` 是唯一的点数与档位规则（`FStatPoints` = 已分配点 + 已装牌的 `stat`，
  `TierFor` / `TiersOf` 按 `GROWTH.MilestoneTier1/2/3Points`）；投影把结果写进 `FLDAttributeProjection::StatPoints` / `Milestones`，HUD、AI 与结算都只读它。
  战斗规则集中在 `LDCombatMilestoneDirector.cpp`，只看持有者 `BuildProjection.Milestones` 与 `MILESTONE.*`：`InstallBodyProjection` 发现档位变化即调
  `DropLostMilestones`，失去的档留下的不到期护盾（另一档仍保持不到期时保留）、虚血、里程与掏兜层数当场清除；休息与死亡由 `ClearMilestoneState` 清空。
  占圈类三档只经既有权威入口：接盘写进 `FLDCaptureEvent::TakeoverBp`（地盘）与 `FLDObjectiveState::NoteTakeover`（迷你旗、擂台），
  （Phase 2B：F3 急件黑箱是第二个 `FLDTurfRush` 实例 `FLDEscortState`，盾在人在、掏兜与眩晕打断读条照终局徽章生效；擂台战意由 `ALDCombatDirector::AbilityCooldownMs` 经 `ILDLifeAuthority::ArenaCooldownHasteBp` 对圈内学会技能的冷却按 `OBJECTIVE.ArenaCooldownHaste` 急速，技术下限与各格最短复用照常兜底），
  画地在迷你旗由 `ReadZoneContests` 产出 `FPresence::bZoneContest`，在终局地盘由 `ReadZoneHolds` 产出 `ZoneHeld` 事实（被停表者的喷漆冻结），盾在人在由 `HoldsChannelAgainstControl` 在控制提交时决定是否打断，
  掏兜排入 `PendingEmblemKnocks` 由 `FLDTurfRush::Knock` 执行（Phase 2E：`LDMilestones::PickpocketCounts` 让同一次主普攻——同一动作 token——在同一携带者同一窗口只积 1 层，额外打击、骑乘与派生副本不积；
  满层数经 `PickpocketStacksToKnock`，过热持章者按 `MILESTONE.PickpocketOverheatStacks` 1 层即掉，由 `ALDGameMode::IsCarrierOverheated` 判定），跑没影由声呐脉冲取延迟轨迹点（`FLDCarrierLocator::Sonar` 的 `GhostDelayMs`）。对手只经 `FLDObservedUnitView::MilestoneTopMask` 看到三档。
  Phase 2F 终局联动：画地为牢由 `ReadZoneClaims`（每个覆盖交章圈的区域及其主人）交给纯规则 `FLDZoneChannelHolds`，决出的持章者在 `FLDTurfBodySample::bZoneHeld` 上让 `FLDTurfRush::Step` 视同圈内有争夺者（只暂停、保进度，
  `FLDTurfDelivery::bZoneHeld` 标明来源）；重装接盘由 `HeavyCarryResistBp` 并入 `PassivePushResistBp`（1/(1+Σ)，`COMBAT.PassivePushKeepFloor` 下限照常），推动真正生效后由 `SpendHeavyCarry` 记在实体记录 `HeavyCarryWave`（徽章序号＝波）上；
  加速带由 `GrantChaseBoost` 发计时移速加成（`final_boost` 来源）与 `BoostSlowWards`，`CommitControl` 的减速分支先吃掉一次护符。
  终局交章与喷漆分别判定：`PublishCaptureInterrupt` 保留原喷漆中断事实，仅已生效且未抗断的 `Stun` 清空交章读条。`FLDTurfRush::NoteFoot` 记录已接受的原生运动分段和瞬移落点是否离开当前交章圈（XY，含边界）；`Step` 在处理掉章和过期后判定离圈，即使同一步回圈也从零重读。击退或拉近的标称距离不参与判定，暂停中的读条也遵守此规则。
  身手二、三档的攻速并入 `LDCombatSourceRules::CardHasteBp`（与盯死一个、残血攻速同为临时攻速百分比），权威 `RefreshTemporary` 与加点预览读同一份。
- **冷却轨道**：每个技能一条 `(Match, Contender, AbilityId)` 轨道，存绝对 `ReadyAtMs`；换槽、换卡面、死亡都沿用。一个槽的卡面行共用冷却族 `cd_craft_<q|w|e>`，
  换卡面或装卸牌时轨道改绑新行（`PlanTrackBindings`），不改 `ReadyAtMs`。D 冲刺单独一条 `Innate` 轨道。
- **按槽最短复用间隔**（Phase 2A，`SKILL.QMinReuseSec` 1.7 s / `WMinReuseSec` 2.4 s / `EMinReuseSec` 3.5 s，`LDCombatSourceRules::MinReuseMs`）：
  释放时冷却至少取该槽下限，并在轨道记下 `FLDCombatTrack::ReuseFloorAtMs`（释放时刻 + 下限）。此后命中返还、`hit_haste`、想一想、换位失败、
  冲刺撞人返还、里程、击杀/助攻刷新等一切减冷却与刷新都只经 `CutReadyAt` / `RefreshReadyAt`（`ReduceReadyAt` 带下限的重载），
  不会把同槽下一次释放提前到下限之前，也不会把轨道拉长。下限直接体现在 `ReadyAtMs` 上，HUD 冷却与服务器判定一致；
  本人技能条的下一次冷却（`NextCooldownMs`）同样至少为下限。白板技能仍只有 1 格充能，充能规则不变；重放与再放不改下限。
- 技能条款在起手与释放时各读一次；前摇中任何会改动该技能的构筑变更回 `SkillWindingUp`（`BuildChangeTouchesWindup` / `TouchesSkill`）。已释放的弹道、落点与命中用释放时快照。
- 劲、冷却与代价只在成功 `Release` 时提交；前摇被打断不付任何代价。

## 结算顺序

1. **权威步**内顺序固定，不依赖 Actor Tick：回复积分 → 到期前摇、弹道、区域脉冲、跳伤、野怪延迟段 → 控制递减、护盾到期、位移完成 →
   原子冻结本步全部致死事实并提交奖励 → 之后才由 GameMode 推进地盘、野外目标与胜负。
2. **伤害**：一次命中只有一个伤害包（卡面与构筑牌的伤害在合成时已相加），按目标唯一的抗性（`ResistP2`，含破防）结算；暴击倍增整个包；吸血与命中触发按整次合计。
   护盾先按抗性减免前的伤害吸收，穿过护盾的部分再按抗性减免（`EvaluateDamage`，所有护盾同一规则）；报告的伤害（反伤、转盾、得劲、记账、助攻与日志读它）仍是减免后的整次伤害，护盾不改变它的大小。
   `DamageP2` 包含减免后的护盾份额 `ShieldMitigatedP2`、实扣生命 `HPLostP2` 与过量伤害 `OverkillP2`。复盘统计的护盾吸收是减免后的份额；重建盾条用实扣盾值 `ShieldAbsorbedP2`。
   死因账本（P1-E）把 `HPLostP2` 与 `ShieldAbsorbedP2` 逐行汇总进 `FLDDamageLine::HealthLostP2` / `ShieldBrokenP2`（只在死者本人的死因里），致命溢出不进扣血（见[界面](VISION_AND_UI.md)）。
3. **治疗**一律走 `HealBody`（受馊削减；溢出转盾与存粮在这里结算）。新护盾一律走 `GrantShieldTo`：「馊掉」（Phase 2C）让活着的馊把新得的护盾削
   `COMBAT.RotShieldCut` 50%（不低于治疗削减，`LDCombatElements::AfterRotShieldP2`；发酵的强馊取两者较大），已有的盾不变；治疗仍削 `COMBAT.RotHealCut`。
4. **元素**：一次命中先挂灼烧层，再按湿、麻、冻、馊的固定顺序结算（`ApplyElements`），与装牌顺序无关。
5. **护栏（技术，非玩法）**：一个权威步的命中数与排队命中有上限（`TechHitsPerStep`、`TechPendingHitsCap`），超出记 `LD_CHAIN_GUARD`；连锁有深度与单步上限。
6. **重放防护**：免费自动重放不得劲、不减其他技能冷却、不武装命中返还（回劲上限为 0），切断自我放大循环；
   命中返还冷却（`hit_refund`）只返还冷却本身，不返还分期折成的那段冷却（`FLDCombatTrack::LastInstallmentMs`）；
   这次释放留下的封条、连线或摆件碎片打到人也算技能命中，同样返还（每次释放一次，`RefundReleaseCooldown`、`FLDCombatHit::bCreationContact`）。

## 白板技能合成

白板技能 = 一行卡面（`abilities` 的 `craft_<槽>_<卡面>`，只能放进自己的槽，`LDProgression::CraftedSlot`）+ 装在上面的构筑牌。

- **三槽骨架**（Phase 2A，数据在 `content.json` 的 `craft_*` 行）：「快手·Q」冷却 4.0 s、劲耗 20、前摇 −15%（按毫秒向下取整）；
  「战术·W」冷却 5.5 s、劲耗 25、射程与作用半径（投掷落点半径、方向弹道半径、自身半径）+12%、白板伤害（基值与技能强度系数）×1.3；「王牌·E」（R2 开放）冷却 8.0 s、劲耗 35、白板伤害 ×1.8（2026-12-20 数值重审，让每秒伤害与每点劲的伤害三槽相差不超过 1.3 倍）。
  这些是各槽基础卡面（投掷、方向）的值；锁定与自身卡面按同一比例保留原有溢价（Q 锁定 4.8 s / 24，W 锁定 6.6 s / 30，E 锁定 9.6 s / 42；
  自身冷却同锁定、劲耗同基础）。骨架名只在规则文档里用，界面上技能悬停的投送行不加槽前缀。
- **王牌·E 原生聚能**（`SKILL.AceShapeScale` ×1.30、`SKILL.AceWallStunSec` 0.65 s）：E 槽每次释放在 `CompileRelease` 末尾放大形状
  （`ScaleReleaseArea`：弹道与线宽、落点、自身与区域、造物半径；射程与击退距离不变），并把它的击退钉墙升级为真眩晕 0.65 s（见下「重推钉墙壁咚」）。
  0.65 s 是 Review1-A 用户拍板的统一值（取代方案 01 节 0.5 s 与 02 节 0.6–0.8 s 两种写法）；拿你当球踢（0.6 s）与重做版千斤重锤（0.6 s）用各自牌上的值。
- **单一权威几何**（P1-C 拍板项 2，`LDCombatSourceRules::ReleaseGeometryOf`、`ALDCombatDirector::ReleaseGeometryOf`）：一次释放实际命中用的半径只算一次——
  编译后条款（牌、配方、战术专精、王牌·E 已在其中）再乘施法者身体的成长：自身范围乘 `HulkingAreaScaleOf`（大块头有威慑与牌的区域加成相加、不连乘，再乘越杀越大），
  地面冲击（及其内圈）、每层持续区域与方向弹道半宽乘越杀越大（`KillGrowScale`：每层 `DAILY.GrowPerKill` 8%，按「区域半径」份额线性乘半径，沿用该日规则原语义；体型放大照旧只作外观）。
  服务器的自身圈、冲击落地、区域、弹道与 C-12 落点预告，本人所有者视图 `FLDCombatEntryView::AreaRadiusCm` / `ZoneRadiusCm` / `ProjectileRadiusCm`，
  以及公开施法外观（`ALDCombatDirector::PublicCastLook` → `LDCastLook::ComposeWithRadii`：自身的 `ReachCm`、投掷与弹道的 `WidthCm`）都读这一结果，不再各自重算；
  自动化 `Lockdown.Rules.Combat.ReleaseGeometry` 断言四种投送在带越杀越大层数与区域牌时预览 = 危险框 = 实际命中（< 1 cm）。
  技能留下的造物同乘这份越杀越大（`FLDReleaseGeometry::GrowScale`）：地雷 `contact_trap` 的触发圈与爆炸半径（多雷并排间距随之放大，触发圈仍相切），
  书包 / 墙的厚度、爆炸半径与墙身（`ALDCombatDirector::GrownBagOf`，`PlaceBag` 与所有者视图 `WallLengthCm` 共用），墙长放大后仍守下面的筑墙总长上限；
  断言见 `Lockdown.Rules.Combat.ReleaseGeometry`（地雷）与 `Lockdown.Rules.Combat.WallLengthCap`（预览墙长 = 实际立起的墙）。
  地面冲击整圈同伤：旧 `outer_ratio`（内外圈等大、从未生效）已从数据、导入与规则中删除，`inner_radius` 只剩落点预告的内圈标记。
- **筑墙长度上限**（P1-C，`SKILL.WallLengthCap` 1.35）：墙的总长（墙身加两端各一个厚度，与阻挡体一致）随区域增长最多到合成时总长的 1.35 倍
  （筑墙 500 cm → 675 cm；`LDCombatSourceRules::WallLengthCap` / `CapWallLength`，`ScaleReleaseArea`、释放时的地头蛇与越杀越大都守这条线，超出只缩墙身，厚度与爆炸半径照常增长），
  防止叠满区域封死整条街；所有者视图的 `WallLengthCm` 与构筑页预览读同一结果。
- **重招亮牌承诺窗**（Phase 2C，`LDCastLook::HeavyMoveOf`、`LDCombatSourceRules::ApplyCommitWindow`，`COMBAT.Commit*`）：重招 = 任意王牌·E 释放、
  显式硬控 / 抓投（眩晕、落点中心眩晕、换位、拴绳），或推 / 拉至少 `COMBAT.CommitDisplaceCm` 320 cm（Review1-A：与表现层的
  `PRESENTATION.ThreatDisplaceCm` 150 cm 解耦，普通推人牌如重击 200 cm 在快手·Q / 战术·W 上恢复原前摇）。只看投送白板自身的行与装上的构筑牌：
  配方豁免（PO 2026-12）下，已配成配方追加的行（含合进牌行的那部分推拉距离，`FLDDemoEffectDefinition::RecipeShareBp`，由
  `LDSkillCraft::Compose` 标记）从不让技能成为重招，地雷阵、陷坑、陨石等配方的眩晕不把快手·Q / 战术·W 抬到承诺窗。重招的前摇至少是其载体的承诺窗：
  弹道与直线 0.35 s、落点 / 扇形 / 自身 0.45 s、锁定单体 0.50 s；更长的前摇不变。`CompileRelease` 末尾统一应用，HUD、AI 与卡面前摇读同一结果。
  重招的施法外观带 `LDCastLook::Commit`（硬控另带 `CommitControl`），观察协议 44；只有重招画危险框（画法见 `docs/systems/VFX.md`）。
`LDSkillGrowth::GrowDelivery` 在合成前仅对卡面自带的 `damage.base` 使用 `SKILL.BlankDamageGrowthPerLevel`，按一级基础值乘以 `1 + 每级增幅 × (等级 − 1)`，向下取整到 P2。系数不成长。快照、卡面与构筑预览共用这一步；构筑牌和配方另按 `SKILL.GrowthPerLevel` 成长，合成后照常应用修饰与非攻击规则。

**白板五维线性共鸣**（Phase 2A，`LDCombatSourceRules::BlankScaleTermP2`）：卡面自带伤害行的 `ap_ratio`（白板份额 r）不再只读技能强度，
合成后（不含战术专精）从伤害行移走，改为 r ×（Σ 各维已投点数 × `SKILL.BlankScale<维>PerPoint` + 脑力点数解释不了的技能强度，如杀戮成长与临时增益）
加进基础伤害（与 `CARDS.SkillScale*` 同为基础的一部分，吃乘区、不吃等级成长）。点数为投影的五维点（已分配 + 已装牌各 1 点，`FLDAttributeProjection::StatPoints`），
五维全参与、线性无悬崖；装牌自带的伤害系数与 `CARDS.SkillScale*` 牌项照旧，不重复计算。每点权重（2026-12-21 数值重审）：体格 2、脸皮 3、力道 9、脑力 10、身手 9。
原来五维都取 6，防御点白拿与输出点一样的技能伤害：离线模型里全点体格对其余九种加点全胜，三种输出加点全败（`Scripts/BalanceModel.py`）。
本人 HUD 预览经 `LDHUD::SetStatPoints` / `CraftTerms(..., Points)`、正式对局 AI 经 `ComputeEffectiveActive` 带同一份点数编译。
入口 `LDCombatSourceRules::CompileCardActive`：每次读取技能条款都从已装牌重新合成（`LDSkillCraft`），不为任何组合保存独立技能。

- **卡面**：投掷 `GroundPoint` + `ground_impact`、方向 `DirectionProjectile`、锁定 `Unit`、自身 `Self` + `self_area`；自带一份按技能强度加成的伤害，不装牌也能放。
  槽一开放就放默认卡面（`DefaultDelivery`），所以三个槽永远有技能可放。
- **唯一安装判定** `LDProgression::CheckInstall`：服务器安装、HUD 预览与拖放、AI、牌候选共用。顺序为目标 → 能投送全部载荷且至少一项生效（`LDSkillCraft::Fits`，否则 `Delivery`）→
  前置词条（`requires`、飞行载体、位移、摆件、区域、非攻击槽上的伤害、梭哈要的劲耗，`LDSkillCraft::Missing` / `Legal`，否则 `MissingTerms`）→ 容量（`Full`）。
  **产品决定（2026-12）**：常识上能成立的组合一律放开，只有缺必要前置（例如要位移而技能没有位移）才不能挂。
  同名牌不限张数（`exclusive` 键已从内容与导入移除）；连珠炮与再来一遍、天女散花、配方扇形（两张地雷的 `recipe_minefield`）任意顺序同装；
  劲耗超过劲条、血契叠到生命上限、叠加过多都不再拒装，改由运行时上限兜底（见下）。`CheckInstall` 只报告合成后的劲耗（`CostP2`，折算前）。
  不会出现装上却不生效的牌：主效果生效就能装，这个技能用不上的附带项（`EffectActs`）不生效，悬停卡用暗色写出“在这个技能上不生效”。
  范围项在锁定技能上作用于它留在目标脚下的区域、墙与陷阱，射程项与 `delivery_amp` 的弹速在自身技能上让施法者自己的冲刺、后撤与空降更远、更快（`HostShape`、`StretchSelfMoves`；
  更远时速度不变）；只靠这类附带项生效的牌，装在还没有这些东西的锁定或自身技能上会被拒绝，提示缺“区域”或“自身位移”（`Missing`），拿走墙、冲刺或后撤后它也卸回背包。
  卸下前置牌或换卡面后，新卡面投送不了的牌与缺条款的牌卸回背包（先退投送不了的，再从最新的起退缺条款的，`ProgressionReclaimDependents`）；劲耗再高也不退牌。
- **组合的运行时上限**（纯防崩，不是安装门禁）：
  - **劲耗过条折冷却**：合成劲耗超过 `MOMENTUM.Max` 的技能从满劲条释放，超出部分按分期同一费率 `MILESTONE.InstallmentSecPerMomentum`
    折成这次技能的额外冷却（`LDSkillCraft::FoldOverBar` / `OverBarMs`，在 `Compose` 末尾执行；受技能急速缩短）。读模型报价、HUD 可用性与服务器扣费读的都是这一份编译结果。
    复用分期费率是待 PO 确认的假设（见 [内容与平衡](../demo/CONTENT_AND_BALANCE.md)）。
  - **血契封顶**：每次释放付的生命（`hp_cost` 与 `craft_cost` 绑定的生命合计）不超过最大生命的 90%（`LDSkillCraft::MaxCastHealthBp`），
    且不超过付完 `craft_cost` 后当前生命减 1 点（`MinCastHealthLeftP2`）：血契永不因缺血被拒，总能放出、至少留 1 点生命（1 点生命时免费放）。
    服务器扣血与所有报价共用 `LDSkillCraft::CastHealthCostP2`；叠加的 `craft_cost` 绑定生命同样封顶 90%。
  - **血契与梭哈各自结算**：血契用生命付技能劲耗，梭哈照样花光劲条并按花掉的劲÷劲耗放大（不低于 ×1，上限照旧）。
  - **单次释放最多 48 个弹道或扇形落点**（`LDSkillCraft::MaxProjectilesPerCast`）：（1 + 再来一遍次数）× 连珠炮发数 × 每发扇形数不超过 48；
    `CompileRelease` 先压再来一遍次数（`CastRepeats`），再收窄扇形（`CastFlightCap`、`CapFan`）。
  - **合成夹值**：弹道形状系数（速度、半径、射程）连乘后夹在单张牌的合法域 ×0.1–×10，不同节拍的区域取更快的节拍，数值溢出时停在域端，都不拒合成（`AddCopy`）。
- **连珠炮与再来一遍 / 天女散花同装**：连珠炮每一发都按天女散花（或配方扇形）分出扇形；再来一遍在延迟后把整串连射重放一遍
  （`ScheduleBarrage`：第 n 次重放的后续发数与首轮同节奏，伤害为连射比例 × 再来一遍比例；同一串连射中途断连时，其后的重放发也一起取消）。
- **同名叠加**：存盾、赊账、见者有份等改道牌各自进施法账本（`Routes` 按操作各取一行），存盾炸与记账同装时两者都生效；同名多份按各操作的合并规则叠加，
  `charge`、`zone_attach`、`dual_damage` 第二张只再付代价、不再加效果。
- **投送的含义**：区域、书包与墙、陷阱、连线桩、`creation_burst` 在投掷落点、自身脚下、锁定目标脚下或弹道停处；封条在投掷落点、锁定目标脚下（都可拖动定方向）或沿方向瞄准拉出；
  拉向中心的拉近在投掷或自身以冲击或区域中心为中心，锁定以目标脚下，方向以弹道命中的身体；`reshape` 的射程也加投掷技能。
  空降跳到投掷落点，或落在锁定目标靠施法者一侧贴身处；天女散花在方向上分出三发弹道，在投掷上落三处（瞄准处与绕施法者左右各转张角一半，
  两侧落点与地面技能一样从施法者落到合法地面上：被墙或边界挡住就落短，无处可落就不落，`LandFanSpots`）；
  投掷上的总张角随投掷距离张开（用户决定 2026-12-18“距离本体越远散的越开”，`LDGroundFan`）：贴脸 18°（扇形角更小则取扇形角），
  满射程张满扇形角（75°），其间按平面投掷距离 / 射程线性插值；有前摇预警的投掷在受理时连同两侧落点一起锁定并公开预警，释放就落在预警处；
  长按瞄准与快印按同一公式画出全部落点（`ULDHUD::FanLandingsOf`）；
  锁定技能的糖葫芦先命中目标，再以同槽方向卡面的弹道（弹速与宽度）从目标沿施法者到目标的方向接着飞本技能的射程，穿过 `count` 个身体（`DeliverReleasePayload`）。
  拆迁、连锁、交换、牵绳、天女散花仍不能装锁定（拆迁只作用于命中的摆件）；封条、空降、天女散花不能装自身。
- **合并**：同一操作只保留一份，结果与获得、安装顺序无关；同名多份各算一次，收益与代价都叠；所有 `damage` 的基值与系数加进卡面的一个伤害包。规则在 `LDSkillCraft::AddCopy`。
  **同名双卡**（Phase 2E）：同一位置（同一技能或本体）上同名牌的第 2 张起按 `CARDS.DuplicateCopyShare`（65%）计强度数值，代价照付整张；配成的配方要求的张数按整张算
  （`LDSkillCraft::CopyShareBp`）。打折只动 `LDEffectOps::ScaleCopy` 认定的加性强度字段：基值、系数与比例（不含门槛、`hp_below`、自减速与 ×1 以上的倍率）、`distance`、
  眩晕与减速的 `duration`；层数、半径、间隔、角度、速度与形状倍率（`reshape`、`flight`）、成本（`craft_cost`、`hp_cost`、`control_guard`）与 `all_in` 不动。
  自定义字段的 op（Review1-A）在 `ScaleCopy` 里逐个列出强度项：`stat_scale` 的比例与助跑推距上限、`self_buff` 的减伤 / 属性 / `by_stat` 包、`empower_basic`、
  `triggered_shield`、`delivery_amp`、`skill_crit`、`speed_factor`、`skate_blade` 与成长牌的属性；元素与落点 / 陷阱的形状比例不动。
  连珠炮第 2 张的 `ratio` 也按份额，编译时各张的每发份额相加（不超过整发），发数与窗口取第一张。
  技能载荷在 `LDSkillCraft::Compose`，修饰与本体牌在 `CollectCardEffects`，HUD 本体普攻拆解与 AI 走同一编译。
  **二阶形态**：没有配方要求时一个技能上 2 张同名牌即为二阶（`LDSkillCraft::SkillEvolved` / `HasEvolvedPair`），施法外观带 `LDCastLook::Evolved`（观察 schema 45）。
  每张牌的区域按牌的原生编号各成一层，同层合并、异层并存。
- **编译顺序**：等级成长（固定数值；回劲与属性转换步长如 `momentum_gain`、`momentum_steal`、`flop`、`armor_to_hp` 保持原值）→ 载荷合并与 `craft_cost` → 非攻击 → `reshape` 等乘算修饰 → 释放时冷却急速与技术下限。
  `craft_cost` 不随等级成长；重放与再放不付。灼烧与馊的每秒基础伤害按施法者等级乘通用成长 `G(L)`（`SKILL.GrowthPerLevel`）。
- **技能元素的强度**：学会的技能挂上的元素（含挂在技能命中上的元素牌）随施放快照带上该技能的伤害行（释放时的基值、等级成长与牌的属性项，
  乘区、条件乘数与抗性之前，`FLDCombatHit::ElementRowP2` → `FLDElementApplier::SkillRowP2`）。R = max(公式, `COMBAT.ElementSkillRatio` × 伤害行)，
  反应倍率不变，电击 = R × `COMBAT.ShockRatio`；馊每秒 = max(公式, `COMBAT.RotSkillRatioPerSec` × 伤害行)；灼烧按层的应用顺序，前
  `COMBAT.BurnMaxStacks` 层每层每秒 = max(公式, `COMBAT.BurnSkillRatioPerSec` × 伤害行)，加上限牌多出的层按公式。普攻、牌自身的触发、地面、雾、
  区域与营地的元素不带伤害行，照公式。
- **战术专精**（原「非攻击」；槽的开关 `FLDLearnedActive::bNonAttack`，经 `FLDAttributeProjection::NonAttackActives` 进合成）：`LDSkillCraft::ApplyNonAttack`
  把合成后 `damage`、`zone_damage` 的基值与系数清零，`stat_scale` 也不再加伤害，命中与其余载荷照常；劲耗乘 `SKILL.NonAttackCostRatio`（向上取整）。
  替换原加成表（Phase 2A，显示名「战术专精」）：冷却乘 `SKILL.NonAttackCooldownRatio`（−30%，向上取整），劲耗乘 `SKILL.NonAttackCostRatio`（减半）；
  `AddNonAttack` 对任何卡面都把 `SKILL.NonAttackGainRatio`（+45%）加进本次释放的通用放大项，与 `delivery_amp` 相加成一个倍率：护盾与治疗、
  区域面积（Review1-A 按面积：`FLDSkillPassiveTerms::SurfaceBp`，径向尺寸乘 √1.45，弹道 / 直线宽度与胶带长度这类条带乘 1.45，见 `LDQuantity::EAreaShape`）、
  推拉距离、造物血量（书包与墙、连线桩，`FLDSkillPassiveTerms::HealthBp`）。射程、弹速与 `self_buff` 不再加成。
  非攻击的技能不提供“伤害”词条（`Provided`），安装判定与 `Castable` 按该槽的状态计算。它的施法外观带 `LDCastLook::Tactical`，所有观察者染成高明度青白（`LDHitVfx::TacticalTint`）。
- `self_buff` 的 `by_stat`（上头）按五维顺序各带一包：释放时取持有者投影点数最高的一维（并列取靠前的），给出那一包的限时属性；
  体格一包的 `receive` 让持续期内新得的治疗与护盾按比例增加（在馊的削减之后）。同一技能两张时各维逐项相加。
- **只作用于宿主**：构筑牌上的 `delivery_amp`、`element_keep`、`burn_cap`、`reaction_factor`、`reaction_momentum`、`projectile_flight_amp`、`double_stall`
  只作用于宿主技能（`HostedOn`）；放大只出在构筑牌上。同一宿主上的放大各份相加，每份每项至多 +100%，不触发事件，没有循环。
- **释放的元素**：一次释放按灼烧、湿、麻、冻、馊的顺序取编译后载荷里的第一个元素，没有就取留痕的元素；它给咒刃回响的普攻，
  也记为本人最近用过的元素（`TrailElement`），一路留痕的冲刺轨迹用它。
- **普攻触发的身体牌**（PO 2026-12-11，技能冷却 5–6 秒而叠层效果只持续 4 秒，所以叠层牌放在身体上靠普攻触发，数值为原技能版每次的 1/5）：拆甲每拳 1 层破防；慢慢疼每拳挂一层独立的流血（每跳 5 + 6% 攻击力，跳 4 次、每秒一次），新的一层不重置旧的，同一人最多 `BleedMaxLayers` = 20 层（只为限成本），所以攻速决定身上的层数、攻击力决定每层的大小（PO 2026-12-11 试玩 5）；剜肉每拳加目标最大生命与当前生命各 0.6%（非参赛单位上限 32）；火上浇油每拳让目标身上的持续伤害额外结算 0.24 秒；揍一下记一笔数普攻命中（`FLDBodyCombatState::TallyHits`），满 20 下后下一次技能释放（任意技能，非重放、非 D）载荷与眩晕 ×2 并清零，打空也清零。拳里带招：第三拳命中时把这一列技能按整体份额 `CARDS.FistSkillShare` 免费放一次（硬控时长按 50%），不付劲、不进冷却也不等冷却，每 `CARDS.FistSkillCooldownSec` 至多一次；作为派生释放不加强、不回劲、不触发再来一遍与接着来。咬住已并入黏上了。
- **释放倍率相加、封顶 ×3**（2026-12-20 数值重审）：梭哈、蓄力、亡命之徒与揍一下记一笔的伤害倍率各自的增量相加，不相乘，合计最多 ×3（`LDCombatSourceRules::ReleaseGrowthCapBp`），再受伤害求值域 ×10 约束（`ReleasePackageBp`，被截时记 `LD_COMBAT_PACKAGE_CLAMP`）；技能悬停的拆解按同一相加口径逐行列出。护盾、治疗与控制时长仍按各自倍率缩放。
- **单次释放回劲上限**：一次释放的牌与载荷回劲合计不超过该释放编译后的劲耗（`FLDCombatCastLedger::RefundCapP2`）；基础命中得劲不计入。
- **白板技能只有 1 格充能**（`SkillCharges`），冷却中装牌不会多出一次释放。
- **配方命名**：`LDSkillCraft::MatchRecipes`（配方 1C，PO 2026-12）取这个技能配成的每一个配方：每行要求的牌（带元素的只数该元素的份）都在就算配成，一份牌可同时计入多个配方；另一个已配成的配方严格包含它（每份都要求、总份数更多，或份数相同而它是 `any`、对方指定投送）时它让位（如引力×2+冰·火的奇点取代黑洞），互不包含的配方全部生效。名称把所有配成的配方名用「·」连起来（份数多的在前）；图标与席位称号取 `MatchRecipe`（总份数最多，同分指定投送优先，再按行序）。导入器拒绝非构筑牌、少于 2 份、无投送能装下或与前一行重复的配方。
- **配方效果**（PO 2026-12-09，配方 1C 质变升级）：配成的每个配方免费加一次它的效果行（`recipes[].effects`，随等级成长），不占容量；效果是明显强于一张普通构筑牌的质变（数值只在 `content.json`）；这种投送送不出的行不生效。效果只用已有的 op。**成方免代价**：配成配方的组成牌（每个配方按它要求的份数取最先装上的那几份，带元素的条目先取）在这个技能上不付 `craft_cost` 的额外劲耗、绑定生命与额外前摇（冷却、自身减速与易伤照付；血契的 `hp_cost` 是换算不是代价，照付）；规则只在 `LDSkillCraft::WaiveCraftCost`，服务器扣费、HUD 劲耗角标、构筑页悬停预览与 `Scripts/BuildEvaluationLockdown.py` 的 `skill_costs` 共用，悬停写「成方免代价：省 X 劲」。实现见 `docs/systems/SKILL_ARCHITECTURE.md#配方效果`；AI 选牌时新配成配方加 `AI.RecipeScore`（另加 `AI.RecipeCompleteScore`），差一份加一半；配方牌不额外提高发牌权重（发牌保持纯随机）。
- **动作化重做的 14 张牌**（Phase 2E 第 2 部分，总方案定稿表；数值与假设见 [CONTENT_AND_BALANCE](../demo/CONTENT_AND_BALANCE.md#2026-12-16-phase-2e-第-2-部分14-张牌动作化重做总方案已批准)）。
  新 op `rapid_fire`、`sweet_spot`、`head_on`、`hp_lead`、`guard_rebound`、`crowd_surge`、`quick_wit`（编号 342–348，只在构筑牌上）；规则纯函数在 `LDCombatSourceRules.h`，
  执行在 `LDCombatCards2E.cpp`（命中钩子 `ApplyActionCardTerms` 在 `ApplyHit` 结算前调用）。
  - 连珠炮（`rapid_fire`）：宿主原生释放在 `window` 内共打 `count` 发（攻速达到 `threshold` 时 `max_count` 发），第 2 发起每发 `ratio` 份额、标 `bDerived`、不带推拉；
    第 2 发起在发射时刻读施法者最新瞄准（Review1-A，`AimBarrageShot`）：连射窗口内玩家客户端约每 50 ms 同步准星方向与地面点
    （`ALDPlayerController::ServerBarrageAim`，只认当前生命、发起这次连射的直接请求、窗口未结束，服务器每 30 ms 至多收一次，`SubmitBarrageAim`），
    AI 每帧按自己视野里目标的最新位置与观测速度算预判点同步（`ALDOpponentController::SteerBarrage`）；没同步过时沿按键瞄准。
    投掷沿施法者→（最新）落点方向每隔一个爆炸半径铺一处，锁定与自身为原地脉冲；锁定目标超出射程 × `break_ratio` 断连。可与再来一遍、天女散花同装（产品决定 2026-12，见上文）：每发都散射，再来一遍整串重放，单次释放不超过 48 个弹道或落点。
  - 手感火热（`sweet_spot`）：只对一次释放的第一个命中目标判几何甜区，命中即必暴（现有暴击倍率）：方向飞行 ≥ 射程 × `flight_ratio`；投掷距落点中心 ≤ 半径 × `inner_ratio`；
    自身在半径 × `outer_ratio` 到半径之间；锁定打背身（施法者在目标朝向的背后半面）。
  - 碰瓷 / 打回去：架招除反制技能外，也接住敌方选手非派生的第三拳与冲刺：第三拳免伤、清零对方连段并减速 `CARDS.StanceCounterSlow` `CARDS.StanceCounterSlowSec`；
    挡技能仍按牌的眩晕。碰瓷接冲刺眩晕，打回去接冲刺同第三拳（`TryStanceCounter`、`StanceAnswerOf`）。
  - 铁头功（`head_on`）：释放立得抗性护盾；命中处于前摇、冲刺或挥拳中的敌人时，抗性附伤 × `ratio` 并重置其连段。
  - 再给我来一下（`hit_refund`）：命中返还 `ratio` 冷却并在目标脚下画 `mark` 秒「×」；命中脚下没有本人「×」的选手改为返还 `fresh_ratio`，同槽 `window` 内至多一次高额返还；返还不越过最短复用下限。
  - 吨位碾压（`hp_lead`）：附伤照旧；施法者生命百分比高于目标时额外震退 `distance` 并减速 `slow`、`slow_duration`。
  - 回春（`heal.first_ratio` / `window`）：秒解减速，先给治疗量的 `first_ratio`，`window` 内未挨选手直击则在到期时补足其余；挨选手直击即碎裂（`BreakMend`、`SettleMends`）。
  - 护身（`guard_rebound`）：护盾被敌方选手打破时以 `radius` 推开周围敌人 `distance`；自然到期未破返还 `refund` 冷却。
  - 脸皮护盾（Phase 4 P4-A）：`shield` 的可选 `resist_ratio` 让盾量按施法者抗性成长（`ALDCombatDirector` 释放时：base + AP / AD / 最大生命 / 抗性各份）。
    护身 0.5、盾厚拳硬 0.3（各为其 `ap_ratio` 的 2 倍：脸皮每点 3 抗性与脑力每点 6 技能强度换来同样的盾），拴狗绳附一层 base 0、`resist_ratio` 0.6、2.5 s 的抗性护盾（铁头功同形）；
    存着别浪费（`shield_store`）存进的是同技能已有的护盾；无盾时的保底盾 = 最大生命 × `fallback_shield` + 抗性 × `resist_ratio` 0.5（`LDSkillCraft::ShieldStoreFallbackP2`）。
  - 筑墙（`bag.max_hp_ratio`，Phase 4 P4-A）：墙的生命 = `hp_base` + `hp_per_level` ×（等级 − 1）+ 施法者最大生命 × `max_hp_ratio`（0.1），炸药包再乘 `hp_ratio`（`LDSkillCraft::BagLifeP2`，`PlaceBag` 读它）；
    同名第 2 张按复制份额加，战术专精的生命增益与基础生命一起放大它。构筑页「摆件墙 · 生命」预览仍只算基础与等级部分（HUD 待补）。
  - 揍人续命（`lifesteal.max_hp_ratio` / `monster_ratio`）：前两拳不吸血，只有主普攻第三拳命中选手时回自身最大生命 `max_hp_ratio`（野怪 × `monster_ratio`），与伤害和暴击无关。
  - 一群人一起挨（`crowd_surge`）：范围 ×1.25；每多命中 1 名敌方选手本次伤害与击退 +`ratio`，至多 +`max_ratio`（野怪不计，宿主须有范围）。
  - 脑子转得快（`quick_wit`）：命中后 `window` 内下一个其他槽技能劲耗 −`ratio`，随冷却急速线性升到 `max_ratio`（急速 0 → 上限 `STAT.CooldownHaste.Max`）。
    折后价只有一个入口 `ALDCombatDirector::EffectiveMomentumCostP2`（Review1-A）：服务器接纳与释放扣费、技能读模型的报价与缺劲判定共用，AI 帧（`ReadOwnCombat`）与策略读同一报价。
  - 补一脚（`juggle.extend`）：宿主的推动滑行多 `extend` 秒，落地补伤窗口与空中追推照旧。
  - 越杀越猛 / 熟能生巧 / 越用越顺手：层数以百分之一层存储，每次成长 ×（1 + `CARDS.GrowthRateBonus`）；每次阵亡失去当前层数的 `CARDS.GrowthDeathLoss`，
    但不低于历史峰值 × `CARDS.GrowthPeakKeep`（`GrowthStepC`、`GrowthAfterDeathC`、`DecayCardGrowth`）。
- **混战保护**（只对他人施加的控制）：强制位移在共享窗口内递减并有站稳期；硬控在递减之后还受滚动预算约束（`LDCombatControl`）；
  被缩短或挡下的硬控与推动记身体事件 `EventResisted`（头上飘“抵抗”），免控期与站稳期作为公开 `CueFlags`（`ControlImmune`、`PushSteady`，
  自己的走 `OwnProtoFlags`）显示“免控”“站稳”，各种身体都有。`EventResisted` / `EventImmune` 记下服务器侧来源（`CueBody` 的 `Source`），
  只发给就是来源或也看得见来源的观察者（P1-D，[视野与界面手册](VISION_AND_UI.md)）；身体上的琥珀霸体壳、金色火花与钝铁弹开音见[特效手册](VFX.md)与[音频与手感](AUDIO_AND_FEEL.md)。
  同一次释放对同一身体只结算一次眩晕与一次得劲。**被动抗推**（Phase 2C）：各被动来源相加（`PassivePushResistBp`，当前只有大块头有威慑：每 `hp_step`
  额外生命上限 +`knockback_cut`），推距保留 1 ÷（1 + 合计），最少保留 `COMBAT.PassivePushKeepFloor` 58%（`LDCombatSourceRules::PassivePushKeepBp`，
  修掉旧版压到 20% 的漏洞）；只有主动冷却技 `displace_resist`（扎马步）的窗口内，别人的推、拉、拖拽、换位与墙的推挤都推不动它（`DisplacementKeepBp` 为 0，`LD_COMBAT_PUSH_STANCE`）。
  混战保护的位移递减与站稳期是对连续强制位移的递减，不算被动抗推，未改。
- **锁定落空**：锁定卡面的目标在前摇结束时超出距离余量或断开视线，释放落空，只付一半劲耗并进入短冷却。
  回执为 `LockMissOutOfRange` / `LockMissBlocked` / `LockMissBroken`（甩锁），提示写明“打空”和代价（读 `LockMissMomentumShareBp`、`LockMissCooldownMs`）。
- **结果可见**（ST-02、CB-05）：被复活保护抵消的敌对命中记身体事件 `EventImmune`（飘“免疫”）；看得见的命中只被护盾吃掉时，世界反馈按 `HitFlags` 的
  `ShieldAbsorbed` 飘“吸收”；普攻在释放时丢了仍在场目标的视野（`LDCombatSourceRules::BasicReleaseMissed`）记本人回执 `Cues.LastMissAtMs`，飘“未命中”。
- **书写约束**（`DemoContent._validate_build_card` 与原生 `BuildShape` 一致）：构筑牌的控制只有减速与眩晕；拉近必须带 `knockback`；区域与区域载荷同时出现，从生效起每跳直到结束；
  宿主可能没有的条款（护盾、书包、击退、伤害、控制）必须由同一张牌自带。“飞的”（`flies`）只能由宿主提供：弹道、击退或拉近、书包与墙（被踢后滑行）、冲刺（`dash`）、空降、后撤（`dash_back`，`LDSkillCraft::Carriers`）。
  `projectile_return`、`projectile_flight_amp`、`projectile_pierce` 的牌必须 `requires` 它，`stat_scale` 的 `flight_speed`、`knockback_distance` 项也一样；
  这类牌的效果至少一项要有能作用的载体（`CarriedBy`，否则按缺“飞的”拒绝）：回旋镖作用于全部载体（后撤也回到起点）；糖葫芦作用于弹道、被击飞的身体和冲刺（踢出的墙本来就推着人走）；
  让子弹飞作用于弹道、被击飞的身体、踢出的墙、空降落地与冲刺；`flight_speed` 作用于弹道、墙、冲刺、空降与后撤（后撤不打人），`knockback_distance` 作用于击退。锁定技能的糖葫芦不需要别的载体。
  `wall_bounce` 同时作用于宿主的书包和墙，任何宿主都能装。书包与墙也提供“推得动”（`displace`）。
  `creation`（摆件）条款由书包、陷阱、区域、封条和连线桩提供；`anchor`（可冲回）由摆件、弹道或击退提供，冲刺和空降只带着施法者自己，不提供。
- **按属性改宿主**（`stat_scale`，一张牌每项至多一行）：`flight_speed` 把属性×比例加到弹速上（在 `flight` 的倍率之前），`knockback_distance` 加到击退距离上（cm），
  `crit` 让该技能的原生直接命中按属性×比例的暴击率暴击，倍率用现有暴击倍率（与 Y09 同时存在时取大，不叠加）。
- **势大力沉**（原生，`SKILL.Kinetic*`）：方向技能的弹速每比该槽白板裸速（Q/W/E 方向白板 4,000 cm/s）高一个完整 10% 档，命中飞行伤害 +5%、首个被撞身体的击退 +3%（击退至多 +20%）；
  战术专精不加弹速，低于白板不扣。飞行伤害与让子弹飞同一乘区相加，合计至多 `SKILL.FlightDamageCap`（+65%；只有让子弹飞时同样封顶）。规则与实现见[技能架构](SKILL_ARCHITECTURE.md#构筑预览与弹速)。
- **元素牌**：`reaction_factor` 让宿主触发的反应把主目标伤害的 `ratio` 波及 `radius` 内的其他身体与摆件（`HitBagsInCircle`）；
  `element_keep` 让宿主挂上的元素（标记与火层）不被它参与的反应消耗。
  元素构筑牌另带一行 `skill_element`：装在本体上时只有这一行生效（普攻从每套连击第 2 拳起挂上该元素），装在技能上时这一行不生效（`CollectCardEffects`、`LDSkillCraft::SitsOnBody`）。
- **追打**（`chase_steal`）：本体上的一份让持有者每次主普攻在同一目标上叠一层；构筑牌上的一份在宿主原生命中时叠一层并标记目标 `window`，标记期间持有者对它的普攻也叠层。
  每名持有者只有一组层数（上限取各份 `max_stacks`，各份比例相加）；每层让持有者移速加 `ratio`、目标减速 `ratio`（与其他减速取最强，追打减速最多 35%，`LDCombatSourceRules::ChaseSlowCapBp`），持有者自己的命中无视目标破防后抗性的 `resist_ratio` × 层数（上限 100%，不进共享破防）。
  目标在 `radius` 内层数不掉，离开超过 `duration` 清空；打别的目标从一层重来（范围普攻扫到的其他身体不算换目标）。`focus_attack_speed` 带 `radius` 时同样在半径内不掉层。
- **顺手**（`element_handoff`）：宿主原生命中挂上的元素与火层（冰面等地面标记的元素在释放时）存下 `window`，本人下一次释放别的技能时加进它的载荷，用后即清。
- **推拉、追打和元素接力**：`TurfRush.DeliveryCards` 和 `Combat.Cards.WaveRelay` 使用正式内容，分别覆盖原生位移、交章与两条元素反应链。
  - 补一脚配对填写 `landing_ratio`、`window` 与 `extend`（Phase 2E：推动滑行时长加 `extend`，目标脚下亮橙色追击环）：未撞停、未被替换的推动自然结束后 `(0, 750 ms]`，原施法生命另一槽原生直击每份加 25%，不复制推动；空中每份加 50%，只追加一次推动；这次空中再推接手被托举拉长的剩余滑行（Review1-D）：从剩余推距（沿再推方向的分量）出发，再加上自身推距超出“未托举时此刻应剩推距”的部分，即总推距 = max(第一推全程, 未托举时已走距离 + 再推推距)，托举绝不让二连总位移变短，也不短于无补一脚的单推。两者共享一次机会，持续伤害、反射、派生、免费重放不兑现。
  - 助跑的 `MoveSpeed` → `knockback_distance` 配对填写 `duration` 与 `distance`：起手有效移速 × 30% × 最近 1.5 秒主动步行净位移占 240 cm 的比例（最多 100%）。一次成功主动释放消费全身共用的历史。冲刺、推拉、传送不计，折返抵消，移除最后一份、跨生命或阶段清空。`flight_speed` 不变。
  - 一波接一波的 `reaction_element.relay` 开启时，第一份从母反应的原底色沿湿→冻→烫→馊→麻→湿查下一个合法元素；额外份数沿用随机池。被消耗的元素仍排除，同链只豁免一次，下一招仍等反应锁结束。
- **挤开**（`bulk_shove`）：宿主须带把施法者送进人堆的位移（冲刺或空降，`ELDSkillHost::Ram`；后撤不算）；冲刺碰到的每个身体（每次冲刺各一次）与空降落地时贴身的身体被推开 `distance`（不算控制），
  持有者生命上限每高出对方 `hp_step` 多推 `step_distance`，并另受一次额外生命上限 `max_hp_ratio` 的附加伤害（非攻击技能没有，`ShoveOnContact`）。
- **血本**（`hp_paid_damage`）：本次释放付出的生命（最多计生命上限的 10%，`LDSkillCraft::MaxPaidHealthDamageBp`）乘 `ratio`（多张只按最大的一份算一次，多出的牌仍加生命代价），在它第一次原生命中时作为附加伤害结算（`FLDCombatCastLedger::PaidHealthDamageP2`，施法者之后死亡也照常结算）。
- **按住了**（`control_amp`）：任何来源的硬控生效后，持有者下一个技能的击退、甩飞距离与眩晕、减速、定身时长加 `ratio`（它的区域减速也一样）。
- **区域上限**：每名施法者同时存在的区域不超过 `GROUND.MaxPerOwner`，超出时最早的先结束；同一拥有者同一技能的几个伤害区域叠在同一身体上，每个间隔只跳一次（`ZonePulseAtMs`）。

## 等级生命、牌的属性加伤与抗性（PO 2026-12-11 审计包）

- **等级生命**：参赛者最大生命整体乘 `1 + STAT.MaxHP.LevelAmpPerLevel × (等级 − 1)`（在上限截断前，`LDAttributeProjection` 的 `Finish`）；野怪与 Boss 不受影响。
- **技能的属性加伤**：技能上每张不同名的构筑牌按其属性给该技能的伤害行加基础伤害（`CARDS.SkillScale*`：力道取攻击力的 20%、脑力取技能强度的 20%、体格取自身完整生命上限的 0.5%（`CARDS.SkillScalePhysiqueMaxHP` 0.005，导入为 50 bp）、脸皮取抗性的 22%、
  身手按高于基础的攻速比例每 +100% 加 24，含等级攻速成长）。它是基础伤害的一部分（吃倍率、暴击与效果大小），在白板和牌的固定量各自成长后加入，不再乘等级成长；没有伤害行的技能不加（`LDCombatSourceRules::CardScaleTermP2`）。
- **本体的属性追加**：本体上每张不同名的牌让每次命中的主普攻多结算一次追加伤害（`CARDS.BasicScale*`，各项相加成一次），按抗性减免，不暴击、不吃连击倍率、不被追加打击重复；只对参赛者生效。
- **破防**：每层减去 max(`COMBAT.BreachPerStack`, `COMBAT.BreachResistRatio` × 目标抗性)（`LDCombatKeywords::BreachPerStackP2`）。
- **大锤与先上手同装**：大锤的转换比例与追加打击比例都乘 `CARDS.MalletHandsShare`，不封顶。两张同装时它们的公式行与伤害拆解挂琥珀「折算 ×25%」角标（P1-E，`LDHUD::FoldBadge`）；同名牌第 2 张起的叠加行同样挂「折算 ×65%」。
- **扎手**：反伤固定比例每张相加，铁刺猬按抗性的部分多张只算一次（取最大的一份）；营地野怪持有时，整份反伤再乘 `CAMP.ThornsShare`（1/3，营地调整 v3），参赛者不受影响。
- **野怪数值**（审计包第 16、17 项，营地调整 v2、v3 修订）：准中野及以上营地生命为原来的 3 倍（远古攻击 ×1.5 曾在 v3 撤回；2026-12-20 数值重审把大野攻击 126 → 189、远古 182 → 273）；小野生命 120，准中野攻击 20、中野攻击 35；击杀 XP：小野 24、准中野 84、中野 128、准大野 140、大野 395、远古 700（中野及以上原为原值 ×2；Review1-C 把准大野 150、大野 450、远古 810 下调到 125、360、650，收口包再把六档上调到 155、440、780，Phase 4 A8 把高三档回调到现值，离线营地池 30,285 → 29,191 XP）；击杀选手 `REWARD.PlayerXP.Base` 75 + `PerLevel` 22 ×（等级 − 1）（Phase 4 A8，原 65 + 19）；营地每成长阶段经验 +12%（Review1-C；Phase 2D 15%，原 25%）。落后中位等级 3 级起的选手另有纯 XP 的逆风追赶（见 [成长事务](GROWTH_TRANSACTIONS.md)）。Boss 生命与攻击不变，最后一击 800 XP + 2 属性点（Phase 2D）。

## 自己的命中与自己的摆件

- **伤害转盾**：仅宿主原生直接命中按实际扣生命与吸收护盾之和转盾，不消耗原伤害，不计溢出、持续伤害与派生伤害；只在当前总盾值低于该牌上限时补到上限。
  `ShieldSpend` 主动消耗护盾换追加伤害，`ShieldDamage` 读取护盾但不消耗；两者走既有追加命中，不触发转盾或外部破盾回调。

卡牌按三类名词互动：飞的（弹道、被打飞的身体、被推走的摆件）、摆的（书包、陷阱、区域、胶带）、身上的（元素、护盾、生命、劲）。
下面三条世界规则让同一类名词上的牌天然互通，不靠组合专用逻辑。

- **被打飞的身体也是飞的**：推人技能上的 `projectile_flight_amp` 与 `projectile_return` 观察被推身体的飞行（`WatchKnockbackImpact`）。
  飞行距离含反弹、转交前各段（`FLDCombatKnockbackImpact::PriorFlownCm`）；撞墙或撞人时按距离加成撞击伤害，并按同一比例让技能自己的伤害包再结算一次
  （`QueueFlightCrash`，附加伤害，不再被放大）。带 `projectile_return` 的推，飞完后从当时位置飞回出手点（释放时施法者的脚下，`ReturnPush`，只回一次；撞墙后还有反弹次数时先反弹）；
  被它推走的自己的书包滑完后也滑回出手点，回程再结算一次（`FLDCombatBag::SlideHomeCm`）。
- **推着走**：带 `projectile_carry` 的弹道穿过沿途每个身体，各按满额载荷结算，并沿飞行方向把它推到射程尽头（剩余射程、弹速）；碰到的自己的书包同样滑到尽头。
  书包和墙（敌人的、自己的弹弹乐墙也一样）不挡它，弹道真正到达时被一起推到尽头（敌人的不结算、不受损，`LD_BAG_CARRIED`）；只有敌人的护送挡板仍挡住或弹回它，挡板后面的不受影响。
- **穿人**：推人技能上的 `projectile_pierce` 让被推的身体穿过它撞上的身体继续飞（剩余推距，至多 `count` 个），被穿过的身体按 `damage_ratio` 结算释放载荷（`AnswerPushBlock`）。
- **弹回**：`reflect_stance` 的窗口内，撞向施法者的被击飞身体和滑行书包被镜面弹回（`AdvanceLibrary`，与随身挡板同一反弹）。
- **自己的命中作用于自己的摆件**：同一拥有者的另一次释放（`EffectId` 不同，`IsOwnCreationHit`）命中自己的书包时，带推的命中把书包推离命中来处、拉的拉近
  （`TouchOwnBag`），有伤害的命中把书包引爆（墙不会：墙只在到期、被敌人打破、被拆迁或被自己的电链跳到时炸开）；命中自己的已布陷阱时触发它，拉的命中把陷阱拉近而不触发；弹道沿实际经过的路径按先后碰到自己的书包和已布陷阱，每次飞行各只碰一次（`TouchOwnBagsOnSegment`）。
  造出摆件的那次释放永远碰不到它；护送书包不受影响。
- **摆件也是命中对象**：释放先碰到自己的书包、还没碰到身体时，`swap` 与书包换位，`tether` 拴住书包（超出绳长时书包滑回施法者，`OwnBagRiders`）。
  `chain_bounce` 也跳向更近的自己的书包、墙（按墙线上离它最近的点，从那里接着跳）和已布陷阱并引爆它；`push_crash` 的被推身体撞上推人者的书包时按撞墙结算并引爆书包（墙只挡下）；
  `demolish` 让命中范围内所有摆件立即结束，不管是谁的（这次释放自己的除外）：书包、墙和已布陷阱用拆迁技能的载荷爆炸（陷阱不等引信；爆炸只命中拆迁者的敌人），别人的区域没有爆炸，直接结束（`DemolishInCircle`）；`ground_relocate` 也认书包与连线桩。
  区域、封条到期时与书包、陷阱一样触发 `creation_burst`；身体越过封条时还结算这次释放的载荷（每个身体一次）。
- **摆件碰到身体就结算出身技能**：被自己推走的书包沿途碰到的每个合法身体各结算一次书包的载荷，推力从书包背后指向身体（`AdvanceLibrary`，`LD_BAG_SLIDE_SETTLE`）。
- 推撞相关的撞击伤害与撞墙眩晕在释放载荷里相加或取大，`push_crash`、`impact_magic` 与击退自带的撞击互不覆盖（`BuildReleasePayload`）。

## 墙、封条、弹弹乐与踢球

- **墙**：带 `length` 的书包是一堵墙（`FLDCombatBag::HalfLengthCm`、`Along`，`size` 是半厚）。它的阻挡体沿墙铺满，身体过不去；
  区域、锥形、弹道、电链、拆迁、贴附和冲回都按墙线上离自己最近的点结算（`BagNearest`、`BagGapToSegment`）；爆炸也从整条墙线算起：
  离墙线最近的点在爆炸半径内的身体、摆件与道具都被炸到，击退从墙线上离身体最近的点推开（`ExplodeBag`、`NearestOnLine`），站在自己墙边也算站在自己的摆件里；
  公开的 `CreationBurst` 记录带墙线的方向与长度，客户端沿墙线分几处播放同一爆炸。
  被击飞的身体撞墙按撞墙结算（钉墙、`push_crash`、`push_rebound`），书包的阻挡体与静态几何一样拦下推力（`MoveUpdatedComponentImpl`）。
- **重推钉墙壁咚**（Phase 2C，`LDCombatSourceRules::WallImpactOutcome`、`ALDCombatDirector::PinOnWall`）：击退被墙、栏杆或筑墙（书包阻挡体）拦下时，
  剩余推距（`FKnockbackBlock::RemainingCm`：落点计划被墙截短的距离 + 正在进行的推还剩的距离）至少 `COMBAT.PinMinRemainingCm` 80 cm 才算钉墙：
  受一次冲击伤害 `COMBAT.PinImpact` 30 + 推人者 AD × `COMBAT.PinImpactADRatio` 0.3（沿用拿你当球踢 `push_crash` 现有的撞击数值，方案未给伤害；
  与牌自带的撞击伤害相加）、按材质爆火花与闷响，并把这次推的击退窗口再延长 `COMBAT.PinSec` 0.25 s（`FLDBodyCombatState::PinnedUntilMs`）。
  钉墙不是 Stun：不经 `CommitControl`，不进硬控递减与预算，不触发喷漆中断，也不清零交章读条（D0）。拉、自己的位移不钉墙；无来源的推只钉不伤。
  被压住的这 0.25 s 仍记进死者的承伤时间线（`FLDBodyCombatState::ControlLog`，经 `RecapControlCommitted` 记成推人者的一段击退），死因面板的「被控总计」与「控制来源」都算它。
  只有带升级来源的推（`FLDCombatHit::KnockbackWallStunMs`，`UpgradeWallPin`）把钉墙换成真眩晕：拿你当球踢（`push_crash` 的 `wall_stun` 0.6 s，
  同 op 的鱼叉配方同样升级）、王牌·E（0.65 s，`SKILL.AceWallStunSec`），以及重做版千斤重锤（第三拳的推动带 `wall_stun` 0.6 s，`FLDCombatHit::UpgradeWallPin`）；自动强化实验的撞墙眩晕也走这个升级。
  剩余推距不足 80 cm 的撞墙不钉墙，也不触发撞墙眩晕升级（包括拿你当球踢，原先任何撞墙都眩晕）；牌自带的撞击伤害、`impact_damage`、撞墙反弹与传递（`AnswerPushBlock`）和飞行撞击（`QueueFlightCrash`）照常结算，不看剩余推距。
  同一技能每份最多 `COMBAT.CreationLiveCap` 3 堵墙同时存在，多立时最早那堵沉下（`PlaceBag`，`LD_BAG_WALL_SINK`）。墙中点落在瞄准处地面上，阻挡体按约 `LDCreationGround::SegmentCm` 一段分段，
  每段立在其下方的可走地面上（`LineFeet`，向两侧逐段沿坡找地面），所以坡上的墙贴着坡面；客户端代理用同一算法摆放墙段。
  墙落下、滑到或被挂到谁身上，被压住的身体都可走出来（服务器阻挡体与远端客户端代理在它离开前忽略它，`FLDCombatBag::Ghosts`、`GhostBodiesInBag`），离开后照常阻挡；
  挂在身体上的墙不挡它自己的主人。
- **Mechanics phase 2（PO 2026-12-20 批准）**：
  - 墙升起 `COMBAT.WallRiseSec` 0.3 s（`FLDCombatBag::bRisen`、`RiseUntilMs`、`RaiseWall`）：升起中阻挡体已在，原本站在墙线上的身体可走出，
    但飞行物、爆炸遮挡、近战和冲刺打墙都还不认它；远端代理和观察者看到它的占地警示（`WarningRemainingMs`）。立好时仍站在墙上的身体被挤到离脚下近的一侧
    （`StartDemoDash` 的无控制短滑，`ALDCombatDirector::ShoulderSeconds` 0.12 s，`LD_BAG_WALL_RISEN`）。
  - 立好的墙挡住它主人自己其他释放的飞行物（立它的那次释放除外；有 `wall_bounce` 的飞行物照常反弹），挡住墙后身体与摆件受到的区域伤害
    （`WallShields`：区域中心与目标分在墙两侧且连线穿过墙身）。近战普攻打墙后的人时打到墙上（`LandBasic`），冲刺撞上敌人的墙打它一下
    `COMBAT.DashWallStrikeADRatio` 1 × AD（每次冲刺一次，`ResolveDashContacts`，`LD_COMBAT_WALL_STRUCK`）。
  - 基础撞墙反弹：任何推（拉、自己的位移和基础反弹那一段除外）被墙拦下，都弹回剩余推距的 `COMBAT.WallReboundRatio` 20%，不看 80 cm 门槛，
    无伤害无控制；剩余 ≥ 80 cm 时照常钉墙（窗口延长与冲击伤害），身体同时弹开；带 `push_rebound` 或弹性墙时用牌的数值代替基础反弹。
  - 基础撞人带开：被推的身体撞上别的身体，把剩余推距的 `COMBAT.BodyCarryRatio` 25% 传给对方（无伤害，同一次释放对同一人一次，带开的那段不再带开）；
    `push_transfer` 用牌的数值。人肉保龄球与拿你当球踢各自带一下 120 cm / 0.15 s 的小击退，单独装也能用（去掉了 `requires: displace`）。
  - 弹簧陷阱（原地雷 `contact_trap`）：踩中后 `delay` 0.1 s 弹起，把半径内的人沿放置时拖动的方向（不拖则沿扔出方向）弹飞 `COMBAT.TrapLaunchCm` 2 m /
    `COMBAT.TrapLaunchSec` 0.2 s（包内更长的推取长者），走普通击退，因此会撞墙、撞人；不再炸书包和道具。再放不会引爆旧的，同一技能每份最多 3 个，超出时最早的悄悄消失。
  - 反弹板（`escort_bag`）：立在施法者前方 `distance` 处，板面沿拖动方向（不拖则垂直于瞄准方向），多份沿板面并排，不再跟随；飞行物和被推的身体都按板面镜面反弹，
    几乎贴着板面方向（约 11° 内）撞上的从板边直接弹回。主人自己其他释放的飞行物（立板的那次释放除外）撞上自己的板同样镜面反弹，仍算主人的
    （载荷、记功、附带、落点、已打中的人都不变，不打折），且永远打不到主人自己；敌方飞行物照旧变成板主的并按 `ReflectKeepBp` 打折。一次反弹后飞行物离开这块板之前
    不会再被它反弹（`FLDCombatProjectile::LastBoardKey`），总次数仍受 `MaxFlightReflections` 限制；次数用完时自己的板挡下它（不伤板）。反弹姿态仍只反弹别人的飞行物。
    瞄准的弹道预览也按自己的板折线。
  - 弹弹乐的飞行物撞任何人立的墙都反弹（每撞一次用一次）；回旋镖在任何停下的地方折回（射程尽头、打中人没穿透、墙、摆件、道具），回程重新拿到发射时的穿透数，
    所以乒乓的穿透是去程、回程各算。
  - 击退曲线“快出、硬停”（`LDDashCurve::KnockProgress`）：同样距离同样时间，出手按原起速，末端仍以平均速度的 `KnockEndSpeedRatio` 0.6 倍运动后停下，
    不再在尾段慢爬；只用于击退（`FLDRootMotionSource_EaseOutDash::bHardStop`），自愿冲刺沿用原曲线。
  - 地头蛇的“范围 +50%”按面积：圆半径 × √1.5（`LDSkillCraft::RadiusDeltaBp`），带宽线性；王牌·E 的 `SKILL.AceShapeScale` ×1.3 是形状（半径）倍率，与本节文字一致，未改。
- **街头摆件**（P4-D，`ALDBreakableProp`，`PROP.*`）：街头摆件用标准元素和地面状态无主结算，不产生硬控或眩晕，净空门禁内为纯碎景。
- **拖动放线**：投掷和锁定技能的封条和墙可以拖动放置。投掷按下处定中点，锁定按在目标身上、以目标脚下为中点，拖到的方向就是线的方向（请求的 `Target.Direction`，
  落进 `FLDCombatCastLedger::LineAlong`；锁定的拖动由按下时钉住的目标与落点决定，`LineUnits`）；不拖或拖得太短时，线仍以中点为中心，垂直于施法者脚下到落点或目标的方向。
  锁定技能的墙、书包和陷阱立在目标脚下；技能命中照常结算，创建物另保留这次释放的载荷（到时间或被打破时炸开，陷阱被踩到时引爆），目标能从压在身上的墙里走出来。地雷爆炸按载荷比例结算；新雷挤掉旧雷时，旧雷立刻引爆。
  其他投送的墙垂直于瞄准方向；弹道落地时的书包仍放在其冲击范围外。方向技能的封条从施法者脚下沿瞄准方向拉出封条长度。
  封条可穿过：敌人跨过线时被绊住（封条的眩晕与减速），同时结算一次这次释放的载荷，每条线对每个身体一次；墙挡路，到期或被打破时炸开技能效果。
  封条两端的桩立在各自下方的地面上。
- **弹弹乐**（`wall_bounce`、`push_rebound`）：技能的弹道撞墙反弹；技能放下的书包和墙被推、被踢后滑动撞到静态几何或另一面墙、书包时反弹（同样次数）；
  这个技能放下的墙把撞上来的被击飞身体（按它的 `push_rebound`）和弹道（不分敌我，造出它的那次释放除外）沿墙面弹开，被弹开的弹道不伤墙；
  拥有者另一次释放的弹道碰到自己的弹性墙时只反弹，不推动也不引爆它。
- **元素附着**：墙、书包与封条随观察事实公开它们所带释放的元素（`ElementsOfHit`），客户端沿墙与封条在地面上播放身体元素状态同一套 Niagara（`BurnState` 等），
  多个元素沿线交替；拥有者自己的效果略亮。
- **踢球**：右键自己的墙，走到普攻距离、看得见它后一拳踢出（`KickBag` 移动指令、`KickOwnBag`，出拳时再核一次视线；随身挡板、连线桩和粘在别人身上的墙不可踢，`BagRidesOther`；踢球不消耗存着的强化拳）。书包沿离开踢球者的方向滑出 `COMBAT.BagKickCm`，墙垂直于墙线滑出、沿坡面贴地，
  只被正面迎上的地图墙体拦下（贴着、擦过或在身后的不拦；长椅、路灯、树、花坛这类不挡视线的杂物（`NoViewBlock`）直接滑过；`LD_BAG_SLIDE_STOP`、`LD_BAG_SLIDE_REBOUND` 记录停在哪、被谁拦或弹开）。
  墙从不让人或东西穿过：迎面撞上的身体被墙带着往前推，推满剩余的滑行（`ForcedPush`，`LD_BAG_SLIDE_CARRY`），迎面撞上的另一面墙或书包接过剩余的滑行被推着走（`LD_BAG_SLIDE_SHOVE`），
  每样东西每次滑行只带一次（`SlideCarried`），推它的墙跟在后面、它停下时一起停；推不动的（站稳、碰瓷、被顶在墙上停下的身体，随身挡板、连线桩、粘在别人身上的墙）把它拦下，弹弹乐的墙把它弹开；受保护或隔开的身体照旧穿过。
  滑动中碰到的身体按“摆件碰到身体就结算出身技能”结算；技能自带击退时这一推至少推满剩余滑行；平 A 踢书包不造成伤害。滑行的书包和墙也是“飞的”：
  技能带 `push_transfer` 时，被撞的身体沿滑行方向接着飞剩余滑行 × 比例（`LD_BAG_SLIDE_TRANSFER`）；带 `push_crash` 时两边都疼都晕——
  身体眩晕并吃撞击伤害，墙停在撞上处并扣同样的撞击生命（`LD_BAG_SLIDE_CRASH`）。
  `slide_on` 让踢出与被自己推开的滑行多滑它的距离；`stat_scale` 的击退项按同一比例加长踢出距离（`KickPushBp`），`impact_magic` 的份额在滑行撞到身体时另结算一次附加伤害；
  滑行的命中带着已滑过的距离（`SlideFlownCm`，`projectile_flight_amp`），`flight_speed` 让滑速加快。
- **冲刺与空降也是“飞的”**：技能自带的冲刺带 `projectile_return` 时到头后沿原路冲回起点（`FLDCombatVoluntaryDash::ReturnMs`），
  带 `projectile_pierce` 时沿途碰到的每个身体各吃一次这次释放的载荷，至多 `count` 个，带着冲到那里时的距离（`FLDCombatDashContact::NativeHit`、`TravelCm`）；
  只带 `projectile_flight_amp` 时撞上第一个身体就吃这次释放的载荷并停在那里，按冲到那里的距离加成（`bCrash`、`StopCrashDash`，`LD_DASH_CRASH`）；
  后撤（`dash_back`）带 `projectile_return` 时弹开后回到起点（`FLDCombatCastLedger::bRecoilReturns`；不算冲刺的后撤不触发冲刺牌，`bDashTriggers`）；
  空降带 `projectile_return` 时落地后跳回起跳点（`FLDCombatLeap::ReturnMs`），落点的命中带着跳过的距离；`flight_speed` 按施法者移速缩短冲刺与空降的时长。

## 改道与派生结算

入口在 `LDCombatRouteDirector.cpp`。改道牌不写组合专用逻辑，只改释放载荷的去向。

- **来源继承**：释放时把载荷模板存进 `FLDCombatCastLedger::SourcePayload`。区域、牵绳、书包、陷阱、连线、存盾从这份模板结算（`QueueDerived`），
  伤害按 `DeliveryScaleBp` 缩放。强制位移（牵绳拖拽、弹弓甩出）走 `ForcedPush`：会读翻滚、位移保留和冰面，并带上源技能的推人效果
  （`slide_on`、`push_crash`、`push_transfer`、`push_rebound`、撞击伤害、撞墙眩晕）。它是移动，不是控制。
- **防递归**：派生命中 `bDerived` 不算原生直接命中，不再触发派生结算、命中附带效果、返还或得劲（封条、连线与摆件碎片打到人时的命中返还冷却除外，见上文“重放防护”）。同一次释放、同一种触发对同一个身体只结算一次（`TakeDerived`）。
- **组合顺序**：
  - 改道牌不再互斥（产品决定 2026-12）：存盾与赊账同装时各自生效；同名多份合并成一行（`AddCopy`），所以 `self_yield`（见者有份）每次释放仍只有一行。
  - 自身收益改道先决定护盾、回复、增益什么时候给，并把它们记进账本。
  - 存盾不吞掉当场命中，而是在护盾中另存一份载荷：破盾时按 50%、到期时按 25% 结算，范围由卡牌决定。
    技能自己不给盾时，副本存进施法者当前还没存东西的护盾（任何来源）；没有可用护盾时，获得最大生命 10%、持续 3 秒的护盾来存放副本。
  - 赊账当场照常命中，并另记这次结算伤害的一半；同一施法者的下一次主普攻结清，额外结算记账伤害（`WithholdTab`、`SettleTabs`）；到期自动结清。结账不重算首次命中的伤害因子或抗性，仍读取目标当前护盾和保护。
- **支付**：改道牌只付自己的 `craft_cost`，派生结算不再收费。弹弓把拉近牌自带的距离当拉近，技能其余的推距在拉近结束后沿拉近的方向继续甩出（越过施法者或区域中心，`FLDCombatFling::Hit.FlingHeading`），不沿瞄准方向；两段距离不相加。
- **带回**：弹道被身体或障碍挡下（或飞到射程尽头）后折返施法者，返抵时按命中的身体数发放延迟的收益。
- **连线**：`link_line` 的释放留下一根桩（投掷落点或锁定目标脚下；其他投送在脚下；同一次释放还留下书包、墙、陷阱、区域或封条时桩在施法者脚下，好与它连成线；`hp`、`radius`、`duration`，每个技能一根，新的替换旧的，不挡人）。
  桩与同一拥有者的每个其他摆件（书包、已布陷阱、别的桩）之间连线，身体的脚越过连线时结算桩所属那次释放的载荷（`LinkSegments`、`AdvanceRoutes`）。
  桩结束时也触发 `creation_burst`，但不造成普通书包爆炸伤害。
- **说到就到**：释放后的窗口内，技能冷却时再按同一个键，就向这次释放留下的最近书包、陷阱、区域、还在飞的弹道或被它击飞 / 拉动过的仍存活身体（滑行停下后仍算，窗口从命中或落地起计）快速冲刺；不增加按键，不付费。窗口内可用性视图把该键报为可按，本人投影带窗口截止时间（`BlinkUntilMs`），操作条显示可冲回。安装条件是 `anchor` 条款。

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
