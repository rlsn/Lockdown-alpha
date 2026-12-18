# 世界、资产与数据管线

| 项 | 内容 |
| --- | --- |
| 规则 | [App Spec](../APP_SPEC.md) §1、§5；数值只在 `SourceData/Demo/content.json`；关卡编辑约束见[关卡创作自由与开发约束](../LEVEL_AUTHORING_CONTRACT.md) |
| 文件 | `SourceData\Demo\content.json`、`SourceData\World\demo_world.json`；`Scripts\SyncDemoContentData.py`、`SyncDemoWorldData`、`SyncDemoMap.ps1`、`ApplyDemoMapEdits.py`、`CatalogTools.py`、`DemoContent.py`、`BootstrapAssets.ps1`；`Region\LDMapRegistry`、`ULDMapDefinition`、`Navigation\LDDemoNavigationSystem`、`World\LDCampLifecycle`、`LDCampDecision`、`LDCampDirector`、`LDCaptureCircle`；`Source\LockdownEditor\...\LDDemoWorldBuilder.cpp` |
| 入口函数 | [地图查询](../../Source/Lockdown/Public/Region/LDMapRegistry.h)、[视线查询](../../Source/Lockdown/Public/Vision/LDVisionDirector.h)；`ALDCampDirector::OnCombatHostileContact` / `AdvanceCamps` / `ResetForFieldSegment`、`LDFieldEcology::FGroundSampler`；`ULDDemoContentCatalog` 快照 |
| 不变量 | 一张地图、一个旗杆；SourceData 是生成输入、Content 是游戏读取的载荷，docs 不是构建输入；载荷只经 Sync 生成，不手改哈希；查询不授予观察或交易权限；营地不另存身体、生命、战斗或奖励真值；出生锚点等概率有放回抽样 |
| 检查 | `Lockdown.Rules.FieldEcology.*`、对应 Sync `--check` 与 `Test*Import.py`、`BootstrapAssets.ps1 -Mode Validate`、`Lockdown.Rules.DemoWorld.*`、`StaticScene.*`、`DemoCamp.*`；场景 `RunDemoWorldRoomCheck.ps1`、`RunDemoCampCheck.ps1` |

本手册保留当前地形、对象和生成链的维护知识，不要求 Demo 继承完整城市、人口或环境玩法。

## 标准关卡编辑与同步

正式关卡 `L_Demo` 在 UE 编辑器中直接编辑保存：普通静态网格体、装饰、材质和灯光保存即可 Play，碰撞、地面与视线直接读取当前关卡原生物理体。地图的美术就是作者自己的 Actor：美术目录 `DA_ArtCatalog` 的装饰索引只收带 `LDSceneVisual` 标签的可视网格体（`ImportDemoArt.ps1 -Mode Import` 从保存地图读取），当前地图没有这类网格体，索引为空。`Scripts\SyncDemoMap.ps1` 将保存地图中的 `LDSceneAnchor:<id>` 布局点投影进 `SourceData\World\demo_world.json`。

美术目录的道具（`art_assets.json` 的 `props`，`FLDArtResolved::FindProp(id)` 查找）由 `ImportDemoArt.ps1 -Mode Import` 或只重导道具的 `-Mode ImportProps` 从 `SourceData\Art` 的 glTF 导入 `/Game/Lockdown/Art/Props/<id>/`，网格以 glTF 的米为单位、导入后即真实厘米尺寸。Phase 5A 的 15 个道具（`p5a_*`，空投 `dressing.airdrop_prop` 为 `p5a_airdrop_bag`）来自 Sketchfab CC BY 模型：原件原样在 `Content\ThirdParty\CCBY\SketchfabP5A\`，由无界面 Blender 脚本 `SourceData\ThirdParty\Blender\p5a_props.py` 确定性处理（去背景、去商标、减面、定尺寸与原点：地面道具底面中心在原点、正面朝 +X，投掷物中心在原点、长轴沿 +X；旗帜布面是可按队伍染色的独立材质槽 `BannerCloth`）后写到 `SourceData\Art\SketchfabP5A\`，修改记录见该包 `CREDITS.md`。同一脚本处理两个 NoAI 模型（篮球、警戒带）进本机素材库，导入 `/Game/ThirdParty/Fab/_Adapted/P5A/`，规则见[第三方素材](THIRD_PARTY_ASSETS.md)。改动脚本后重跑它，再更新 `art_assets.json` 里对应文件的哈希并重导道具。

| 位置 | 角色 |
| --- | --- |
| `docs` | 人和 AI 阅读的产品与技术说明，不作为构建输入 |
| `SourceData` | 脚本与原生导入消费的 JSON、schema、稳定 ID 映射与素材清单 |
| `Content` 与 `*Contract.h` | 游戏读取的载荷、原生资产及字节摘要契约 |

`CatalogTools.py` 提供确定性编码与原生 ID 校验；源数据按 UTF-8 读取，保留原始换行以保证 SHA-256 一致。`native_ids.json` 的 `retired_ranges` 锁定退役编号，严禁重排或复用。

## Demo 内容与世界编译合同

保存地图中的野外 `PlayerStart` 提供合法出生池，每点使用唯一 `PlayerStartTag`。开局、复活候选与返场备用位置共用该池，按实际支撑、角色净空和通往旗杆的导航路径校验。

`LDSceneAuthoringLibrary::GameplayTraversalAudit` 在编辑器中读取实际碰撞、原生导航和角色胶囊，检查出入口、通道宽度、碰撞外扩和合法脚点路径。保存地图的回归入口是 `Lockdown.Rules.StaticScene.MapTraversal`。单出口区域计入诊断。窄通道以实际角色胶囊跨过导航连接处的结果为准。营地成员须具备原生地面支撑和落点净空，通往营地中心与旗杆的路径及失败坐标由营地审计单独记录。旗杆与出生点的路径仍是开局必要条件。

坡道视线双向对称（P1-D）：审计从野外导航图找出所有高低连接（相邻两块导航多边形的支撑高度差不小于半个地形层 `LevelStepCm / 2`，不写坐标；较低一侧低于零的海岸算海岸坡道，如栈桥与海滩坡道），
全部海岸连接加其余均匀抽样共 300 处，沿两块多边形中心连线及其左右 60 cm 三条线每 50 cm 取一个合法脚点（实际支撑、胶囊净空、落在野外导航上），
相隔 100–400 cm、可直线走通（导航射线不断）且视线高处没有挡视线道具的两点，用玩法视线（射程按两端 SightGroundZ）A 看 B 与 B 看 A 的结果必须一致。
不一致的点对记进 `Native.json` 的 `ramp_sight_asymmetries`（两端坐标与 SightGroundZ、两向射程、两向结果，以及统一射程下的两向结果，用来区分地图接缝与代码不对称），
`Lockdown.Rules.StaticScene.MapTraversal` 要求它为空，并要求实际采到点对（`ramp_sight_pairs`）与海岸点对（`ramp_sight_coastal_pairs`）。发现不对称时报告位置，不擅自改地图。

公共休息室、野外与终局战场共用唯一地面与连接：
- **休息室定位点**（不进入野外随机出生池）：`rest_spawn_0..7`、`rest_service_1..3`（休息室布局与可达路径参考，服务本身均在工坊台内提交）。
- **终局定位点**（摆在野外街道上）：入场口 `final_spawn_0..7`（每个座位一个，只管进场）、阵亡后自选的复活点 `final_respawn_0..4` 与交章点 `final_delivery_0`；终局地盘是主旗杆 `capture`；路线检查见[关卡创作约束](../LEVEL_AUTHORING_CONTRACT.md)。
- **两类可选锚点**（支持作者移动、复制与不低于下限的删除，复制 ID 为 `<原id>_copy_<8位hex>`）：`mini_flag_*`（3–16 个）与 `locker_*`（6–32 个），作用圆须落在合法地面且避开营地净空圈，仅在事件预告/出现期间显示在小地图上。
  Phase 2F 另有第三类 `final_boost_*`（终局加速带，0–8 个，`ELDDemoWorldAnchorKind::FinalBoost`，一个都没有时由路线推导，`LDFieldEscort::PlanBoostPads`；放置约定与推导规则见[关卡创作约束](../LEVEL_AUTHORING_CONTRACT.md)），开局由 `ALDGameMode::BeginChase` 在提取路线后读取或推导并写 `LD_FINAL_BOOST_PADS` / `LD_FINAL_BOOST_PAD`（`source=authored|derived`）；同时从地盘到交章点提取主路与侧路：侧路优先用咽喉倒推法（Review1-B，`LDFieldEscort::FRouteGrid::ThroatSide`：只封主路交章端豁免前最后 `CHASE.RouteThroatCm` 咽喉两侧 `CHASE.RouteSeparationCm` 的格子，从咽喉沿主路往回找第一个去交章点不沿主路折返的分岔口，侧路在分岔口前与主路同路），格网给不出时退回 `LDFieldEscort::ExtractRoutes`（与 F3 卸货口规划同一套 `DetourAims` + `RoutesSeparated` 判定）；两者都没有时改用遍历审计同一套格网 `LDFieldEscort::FRouteGrid::Routes`：从地盘所在导航多边形连通的全部野外导航面按 50 cm 格栅化、相邻格高差每格不超过 45 cm 相连，第二条路线避开第一条两侧 `CHASE.RouteSeparationCm` 的走廊（两端豁免同上），格点路线按半格容差简化），写 `LD_FINAL_ROUTES ... side_source=throat|detour|grid|none fork_main_along_cm=… fork=…` 与 `LD_FINAL_ROUTE_POINTS`；侧路比主路长出 `CHASE.BoostTwinDetourCm` 以上时推导第二块加速带（`kind=straight`）。世界 -Y 为正北（`LDMinimap.h`）。
  三幕野外（Phase 2B）在权威初始化时只从这些锚点与地图注册表的完整寻路（`ULDMapRegistry::QueryCompletePath`）规划，零硬编码坐标（`ALDGameMode::PlanObjectiveActs`，`Framework/LDGameModeActs.cpp`）：
  F1 取 `mini_flag_*` 两两完整路长最长的一对（`LDFieldPacing::FarthestPair`，没有可走通的一对则退化单旗）；F3 卸货口取 `locker_*` 中离 `capture` 路长在 `OBJECTIVE.EscortDockMinCm`–`EscortDockMaxCm`、
  口子半径 `TURF.DeliveryRadiusCm` 内 `FGroundSampler` 判平整（过不了时 `LDFieldEscort::PushDockCentre` 把口心向街心按 `OBJECTIVE.EscortDockPushStepCm` 外推 `EscortDockPushMinCm`–`EscortDockPushMaxCm`，取 `EscortDockCoreClearCm` 平整的第一个口心）、且绕第一条路线中点两侧 2/3/5 倍 `OBJECTIVE.EscortRouteSeparationCm` 的途经点能找到全程相距不小于该值的第二条路线（`LDFieldEscort::RoutesSeparated`，两端各豁免分离距离 + 口子半径；途经点都不行时由 `FRouteGrid::Routes` 两条走廊路线判定）的点，
  按种子抽一个（`LDFieldEscort::PickDock`；无合格点取路长最近区间的可达点并记 `fallback=1`），日志 `LD_OBJECTIVE_PLAN act=f1|f3` 与逐点 `LD_ESCORT_DOCK_CANDIDATE ... push_cm=… centre=… routes=detour|grid|none stocked=0|1`。
  方案 A（2026-12-16，用户拍板）：F3 窗口（预告到收箱）内有普通快递柜的点不再被筛掉（`stocked=1` 只作记录）；抽中后由 `PlanColdLocker` 在野外第一步之前调用 `FLDLockerState::EvictStockedFor`
  移除该点上与窗口相交、未开启的普通快递柜（冷区肥柜不动），每移除一个写 `LD_LOCKER_EVICTED_FOR_DOCK id=… appear_t_ms=… leave_t_ms=… dock_from_t_ms=… dock_to_t_ms=…`；快递柜每局只抽一次、不补货，这局普通快递柜因此少一个；`LD_PACING_BEGIN lockers=` 记的是驱逐前的抽签。
  F2 冷区肥柜在营地轮替规划之后取（`PlanColdLocker`，`LD_COLD_LOCKER_PLAN`）：以旗杆为中心、当段活跃营地最多象限的对角象限里离旗杆最远的空闲 `locker_*`（`LDFieldPacing::PickColdLocker`）。

改动世界几何与内容后依序执行：`SyncDemoWorldData.py` → `SyncDemoContentData.py` → `BuildEditor.ps1` → `BootstrapAssets.ps1 -Mode Regenerate`（纯数值/文案改动用 `-Mode RefreshDefinitions`；只补新增语义锚点用 `-Mode RefreshLayoutPoints`）。`RefreshLayoutPoints` 只补新增的语义点并改写标签，从不移动或删除作者的 actor：挂在营地中心下的成员点身份是`<营地>_<槽位>`（`LDStaticScene::CampMemberId`，与运行时投影相同），复制营地后仍带原件标签的成员会被改写为这个身份并记下槽位（日志 `LD_LAYOUT_MEMBER_RETAGGED`）；作者删掉的已有营地、空投点、出生点与可选点保持删除，自定成员营地不补生成器成员；定义与投影都不用的点只报 `LD_LAYOUT_POINT_STALE`，由地图作者删除。

| 边界 | 编译器（`DemoContent.py` / `DemoWorld.py`）行为 |
| --- | --- |
| 严格解析 | `Decimal` 词法读取，拒绝重复键、未知字段/op/ID、错量纲、bool 冒充整数、NaN/Inf 与超精度小数；大整数不经 JSON double 往返 |
| 定点投影 | 编码形状见[内容](../../Scripts/DemoContent.py#L472) / [世界](../../Scripts/DemoWorld.py#L84) |
| 完整闭合 | 角色基值、12 行白板技能卡面、五维属性与里程碑参数、每张牌所带的五维、全部构筑牌与被动牌、29 条配方、六档 18 种野怪与 Boss、AI 参数及显示表全部进入不可变快照 |
| 产物核对 | 必须读取真实 `world.json` 与 `LDDemoWorldContract.h` 字节，输出 `demo_content.json`、`manifest.json` 与 `LDDemoContentContract.h` |
| 牌面双层文字（P3-D） | `display` 的牌行可带 `foot_text`（schema ≤32 字，离线门禁要求 ≤9 字）与 `detail_text`（≤160 字）：两个导入器（`DemoContent.py`、`LDDemoContentImport.cpp`）都只接受牌行，按显示文本规则拒绝数字、控制字符与首尾空格，并拒绝占位符；原生字段 `FLDDemoDisplayDefinition::FootText` / `DetailText`，没有时为空。正面 `description_text` 的两行字数（≤20）由 `CheckOfflineContracts.py` 守（见[内容与数值](../demo/CONTENT_AND_BALANCE.md#设计约定)） |

`camps.placements.monster_id` 仅代表营地固定档位；运行时 `FLDCampSpec::Pools` 按档位聚合 3 种候选并在每次整组生成时独立抽样（`SpawnBlocked` 重试保留原抽签，提交后才切换种类）。

`FLDCampRoster::Camps` 是各营地自身档位的阵容，`FLDCampRoster::Segments` 是每段野外的阵容：档位未开放（`LDCampGrowth::TierOpen`）的模板按替身档位生成（`LDCampGrowth::StandInTier`：准大野按小野，大野、远古按准中野），生成式营地取替身档位的数量与团建位规则、按槽位循环复用自身成员点，作者自定成员保留槽数、未开放档位的槽改抽替身档位。整组新生命按生成时刻的野外段（与成长阶段同一 $T$）选定阵容；成员实体按各段阵容的最大槽数分配，空出的槽不生成。标记营地、对手 AI 的营地地点与小地图图标都按当段阵容读取档位。

饥饿猎场轮替（Phase 2D）：`ALDGameMode::PlanCampActivation` 在权威初始化时按对局种子（盐 `0xCA4F`）为每个限时野外段调用纯函数 `LDCampActivation::Plan`，输入是 `LDCamp::BuildRoster` 的营地名册（只认营地语义锚点与 layout points 复制出的 `_copy_` 营地，零硬编码坐标）、旗杆捕获锚点（象限中心，`LDFieldMarkers::Quadrant`）与 `FLDObjectiveState::SegmentHotspots`（F1 两面小旗点 / F2 擂台旗杆 / F3 旗杆与卸货口）。顺序：四象限保底（准大野及以上 / 中野及以下）→ 中野总数下限（离热点近者先）→ 热点份额（最近者）→ 余下按空间抽样。试玩 0.17.0（e04 与 h07 仅隔 72.7 cm 同时活跃、15 m 内 8 座、西区全空）起加空间排斥：同层（锚点高差 < `LDCampActivation::SameFloorCm` 300 cm）水平距离 < `MinActiveGapCm` 900 cm 的两座营地互相“挤占”（`Crowds`），每一步都先选不被已活跃营地挤占的候选，只在该步没有这样的候选时才回退；热点份额按距离跳过被挤占者，名额不够才第二轮按最近补齐。保底营与余下营由种子化最远点抽样决定：先保证其余象限尚未满足的保底仍各留一座不被挤占的候选，再优先营地包围盒 4×4 分区中尚无活跃营地的分区，再取离已活跃营地最远者（距离乘每营 0.7–1.0 的种子抖动），最后按种子序。贪心之后再做一轮确定性修补（保存的 L_Demo 名册上贪心约每 10 个计划留下一对挤占）：对仍互相挤占的一对，把其中一座换成一座不被其余活跃营地挤占的未选营地，前提是此前成立的每条规则（象限覆盖、准大野 / 最强保底、小野与准中野、小野总数、中野下限、热点份额“近者除被挤占外都活跃”）换后仍成立；同档、同象限、更近者优先，只有不存在这样的交换时才保留挤占。总数 32、各档保底与 40% 热点份额不变，同种子同计划、与名册顺序无关。结果写 `LD_CAMP_PLAN`，`FLDCampLifecycle::SetDormant` 让休眠营地不刷、不重生、不进公开视图；`ALDCampDirector` 在初始生成、`ResetForFieldSegment` 与休息训练时换段应用。挂牌（`LDFieldMarkers::Resolve` 的 `ActiveBySegment`）、个人委托、小地图（公开 `FLDCampActivationView`）、对手 AI 的营地 POI 与侦察都只读活跃池。

营地转场分帧（P3-F）：开局的初始营地每帧至多 `ALDCampDirector::InitialGroupsPerFrame` 组；R1–R3 的休息入场与限时段返场的整组退役与站起按每帧耗时预算分片（`FLDCampTransitionSlices::FrameBudgetSeconds`，工程常量，不是玩法数值），按名册顺序执行：
休息入场先冻结全部身体并清仇恨（`FreezeForRest`），之后每帧在预算内逐营地退役旧成员（无死亡、无奖励、清掉伤害来源）并把训练组冻结站起，全部营地处理完后的下一帧才一起放进休息组（`AdvanceRestTraining`，日志 `LD_CAMP_TRANSITION kind=rest_entry`）；
返场在入场保持（T 暂停）里进行：第一拍退休休息生命并冻结全部训练成员，之后各帧先退役全部营地、再站起本段活跃营地（冻结），最后一片之后的下一帧才返回就绪，参赛者再整体站立，`ThawAfterRest` 统一解冻（`LD_CAMP_TRANSITION kind=rest_exit`）。
每帧至少推进一片，所以 N 片在开始后 N 帧内完成、下一帧放开；屏障关着时没有营地行动、受击或训练。P4 A5：休息入场里站起被占位挡住的营地不放开屏障，也不唤醒其他营地；它在屏障处每帧至多重试一次，全部站起后所有训练组同一步一起放进休息组。若超过工程上限 `FLDCampTransitionSlices::MaxBarrierHoldFrames` 帧仍被挡，Phase 4R：被挡营地在放开前改走确定性的备用搜索（`ALDCampDirector::FindGround` 的 `bFallback`）：本地落位偏移去掉原点后依次放大到 2、3、4、6、8 倍，各取第一个完全合规的空位；仍没有时最后回到原倍偏移（含原点），只要求合法地面、不压静态碰撞、不和本组已占的落点重叠，允许与其他身体共处（身体之间本就不互相碰撞）。站起后照样冻结，屏障解冻前所有训练组都已就位，再同一步一起放进休息组（日志 `LD_CAMP_TRANSITION_HOLD_EXPIRED fallback=N blocked=0`）。只有工程安全阀（两倍上限帧数后连最后一档也没有合法地面）才放开已站起的组（同一日志带 `blocked>0` 告警），被挡营地之后由 `AdvanceRestTraining` 在它自己站起时再训练。返场里被挡的营地照旧留待重试。终局入场的 `ClearForFinal` 不分片。

街头战术摆件（P4-D，`ALDBreakableProp` + `ALDCombatDirector::AdvanceProps` / `PushIntoProp`，`Combat/LDCombatEnvironment.cpp`）：
被击退的身体沿推动路径撞上未碎摆件（`ULDCharacterMovementComponent` 的击退阻挡观察把它当作首个真实阻挡）时，一击即碎（`HitsToBreak` 1）的摆件当场碎掉，身体带着剩余推距的 `PROP.PushThroughKeep`（70%）继续飞，不算撞墙；这段续飞是这次推动已结算的位移，沿同一方向直接走 0.70 × 剩余推距，不再经过位移抗性、连推递减或敌方冰面的第二次缩放（击退窗口照常覆盖，仍受碰撞阻挡与合法落地约束，撞上下一处阻挡照常结算，日志 `LD_PROP_PUSH_THROUGH`）；两击及以上的摆件按墙处理（壁咚、反弹、冲击照旧）并掉一格耐久，最后一格被推碎算强制破坏。
三类真元素摆件全部在服务器经 `ALDCombatDirector` 结算，只用标准元素与标准地面状态、无主（无击杀、奖励、助攻或回劲），从不施加硬控或眩晕（摆件的水遇到会冻结的身体时跳过，`ApplyPropElement` / `IsPropGround`）：
消防栓（`ELDPropTactic::Hydrant`）给 `PROP.HydrantWetRadiusCm` 内所有身体上真【湿】并铺标准水地（标准半径，持续 `PROP.HydrantPuddleSec`），不再有 20 s 假水渍；
旧车 / 配电箱（`Overload`）被流弹或普攻打碎时摆件随碎裂同步公开 `PROP.OverloadFuseSec` 的红圈预警，到时在 `PROP.OverloadRadiusCm` 内依次上【麻】与 `PROP.OverloadBurnStacks` 层【烫】（标准超载反应即破甲），身上带【湿】（或冰、腐）的身体不会先被【麻】导电（碎冰、腐蚀）吞掉超载：爆炸的【麻】直接替换该标记，权威超载打击与破甲照常结算；被强制击退砸穿最后一格或被拆迁队命中时零延迟瞬爆；
汽水冷饮箱（`Cooler`，按完好网格 `SM_QD_Breakable_PlasticCooler` 识别）铺 `PROP.CoolerIceRadiusCm` / `PROP.CoolerIceSec` 的标准冰面，并在原地留一颗回劲球：最近的未满劲野外参赛者进入回血包拾取半径 `CAMP.ClearOrbRadiusCm` 即得 `PROP.CoolerOrbMomentum` 劲，球存续 `CAMP.ClearOrbSec`。回劲球由摆件自身复制呈现，不进 `FLDWorldView::RecoveryOrbs`，对手 AI 不追它。
带 `demolish`（拆迁队）的命中打到战术摆件时无视耐久一击瞬爆（`AcceptDamage(..., bDemolish)`；锁定技能、冲刺接触、弹道、范围与墙线每种投送都传它）。休息、终局入场或新一局开始时，未到点的超载与地上的回劲球作废。
净空门禁（`LDPropClearance::Judge`，运行时与 `Lockdown.Rules.StaticScene.PropClearance` 共用）：摆件脚下离主旗杆 `capture` 平面距离不足 `PROP.CaptureClearCm`（900 cm）、离任一 `final_delivery_*` 交章口不足 `PROP.DeliveryClearCm`（600 cm），或站在两侧都是落差的窄桥面上（过脚下的最窄可走弦宽小于 `PROP.BridgeClearWidthCm` 500 cm，`LDPropClearance::DeckWidthCm` 只读原生 `WorldStatic` 碰撞；细栏杆后面是落差也算桥边，两侧是墙的街道或宽码头不算；20 cm 采样之间的支撑边缘再二分到 ≤ 2 cm 并取有支撑的一端，只会读窄不会读宽，再从桥面侧壁读出精确边；宽度读到 0.1 cm，小于 500 cm 才算窄桥，恰为 5.0 m 的桥面读 500 cm、不算窄桥，4.9 m 不会再被读成 5 m），一律静默为纯碎景（物理撞碎与壁咚照旧，无元素、地面与回劲球）。位置只读语义锚点，零硬编码坐标；结果按摆件缓存，日志 `LD_PROP_CLEARANCE`。碎渣连 0.65 s 淡出共存续 2.5 s（1.85 s 起淡出、2.5 s 完全消失），摆件本身仍在原来的 20 s（加淡出）后复原。
街头摆件布局（Phase 4R，`LDPropLayout`，`World/LDPropLayout.cpp`）：L_Demo 不在关卡里摆 `BP_LD_Breakable_*`，比赛世界的权威端在 `ALDGameMode::StartPlay`（注册表就绪、非测试场）调用 `LDPropLayout::SpawnForWorld`，每个世界只布一次，按保存的地图确定性生成（无随机）：
从主旗杆 `capture` 所在导航多边形泛洪出野外导航，取它的墙 / 边沿边界每 50 cm 一个种子；摆件背靠一段笔直的边界（整段长度内偏差 ≤ 25 cm），背面离导航边 30 cm（导航本就离墙至少一个胶囊半径）；
候选须满足：正前方整段长度上留 `PROP.LayoutLaneClearCm`（600 cm）可走通道（导航覆盖 + 腰高无静态遮挡 + 每 25 cm 一步内连续可走支撑），整个占地有一步内可走支撑且一步以上无静态几何，占地外沿离每个语义锚点（营地、肥柜、出生点、空投、旗点与终局点等）不少于 `PROP.LayoutKeepClearCm`（800 cm），中心离 `capture` 不少于 `PROP.CaptureClearCm`、离 `final_delivery_*` 不少于 `PROP.DeliveryClearCm`，且 `LDPropClearance::Judge` 不静默（不在窄桥上），并且过脚下的 24 个方向里没有任何一条两端都是落差、短于 `PROP.BridgeClearWidthCm` 的弦（窄桥与高台两面临空的转角一并避开，按身体能站的 Pawn 通道读原生碰撞）；摆件之间相距不少于通道宽加两者占地半径，互不挡道。
按 `LDPropLayout::Kinds()` 的固定次序（轿车、消防栓、冷饮箱、面包车……再到折叠桌、咖啡座、路牌等）循环挑选，直到 `PROP.LayoutCount`（14）个或一轮挑不出：每次取离已选摆件最远的候选（第一个取离主旗杆最远的）。摆件带 `LDPropLayout` 标签、照常复制；导航是静态的，摆件不刻导航，对手 AI 靠路径转向的阻挡绕行。日志 `LD_PROP_LAYOUT_PLAN` / `LD_PROP_LAYOUT_PROP` / `LD_PROP_LAYOUT`。`Lockdown.Rules.StaticScene.PropClearance` 在保存的地图上跑同一份布局，并用独立的弦宽、支撑、导航投影与胶囊扫掠核对每个摆件。
营地随身卡：`ALDCampDirector` 在抽词条后用营地物种随机流为每名成员抽卡（`LDCampGrowth::RollCards`），随生成请求交给 `PrepareCampMemberBody`，写入成员投影的 `InstalledCards`（`LDCampGrowth::CardTerms`）。只有效果全在 `LDCampGrowth::CampCardOp` 内的身体卡可标 `camp`：动量、连段、冲刺、技能、成长与里程碑操作依赖竞争者状态。营地成员不走 `Project`，所以卡的属性点与 `armor_to_hp` 不生效。卡名经 `FLDObservedUnitView::CampCards` 公开复制；对手 AI 的选营估算与词条一样不计随身卡。
