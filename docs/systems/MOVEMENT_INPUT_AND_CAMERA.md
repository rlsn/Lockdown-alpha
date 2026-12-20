# 移动、输入与镜头

输入路由、施法瞄准、寻路、位移与镜头（`LDPlayerController`、`LDNavigationComponent`、`LDCharacterMovementComponent`、`LDPathSteering`、`LDCameraRigComponent`、`ULDControlSettings`、`LDCursor`）。
操作规则见 [App Spec §3](../APP_SPEC.md#3-操作与战斗)。

## 输入层

本地输入按单向优先级消费，不跨层穿透：模态与主面板 → HUD 指针 → 施法瞄准（`Q/W/E`、`D`）→ 移动与攻击移动。
阻塞面板开启期间抑制世界点击与施法，已接受的服务器移动订单继续执行，关闭时不重放期间的输入。

- 快速施法的轻点 / 按住按槽独立跟踪（`QuickCastHolds`）；按住 Q/W/E 未松手时点右键，取消已经显示瞄准的按住
  （满 `QuickCastHoldPreviewSeconds` 0.10 s；仿 LoL 带指示器的快捷施法，PO 2026-12-18）；不足 0.10 s 的轻点不被右键取消，右键照常走位、松手照常放技能；
  `S`、`Esc` 不论按了多久都取消（`CancelQuickCastHolds`）。取消时技能格红闪一次并播放 `LDAudioFeel::AimCancel`（`UIClick` 升调降音量），且不吞掉这次右键移动。
- **长按显圈**（S0，用户批准）：战斗中瞄准类 Q/W/E 按下不发射；自施 `Self` 技能默认按下即发（2026-12-18 流畅性决策：消除按到松键约 0.1 s 的额外延迟与右键走位误取消），
  控制设置「自施技能长按预览」（`ULDControlSettings::bSelfCastHold`，本地设置 schema 34，默认关）开启后才与瞄准技能一样按住显圈、松键施放；`D` 仍按下即冲。
  《说到就到》回闪窗口内的冷却键不论技能怎么瞄（自施、地面、方向、锁定）、开关如何都按下即冲回，不进按住、不画预览、不先挂瞄准（`LDOrderRules::SkillPressStep` / `BlinkRecastReady`）。
  按住满 `QuickCastHoldPreviewSeconds`（0.10 s）显示范围——自施技能（开关开启时）在脚下画 `AreaRadiusCm` 作用圈、手感火热甜区刻度；位移读该技能装牌后的编译结果（`LDHUD::CraftTerms` → `LDHudNext::SelfMoveOf`），正向牌朝指针、反向牌与后坐力背离指针，画箭头与落点。
  按住期间点左键立即按松手同款规则（单位吸附、自施朝指针）施放并结束按住，随后松键不再重发；也可直接松键施放。取消遵循上面的显圈门槛和按键规则。
- 锁定技能在指针 `QuickCastSnapPx` 内没有单位时，改用 `ULDNavigationComponent::ReadRecentAttackTarget`：本条命最近一次攻击指令的目标（右键攻击即记；攻击移动由订单回执 `FLDOrderReceipt::Target` 带回本观察者句柄），仍可见才用；S 与新生命清除。
  都没有时本地不发请求，日志记 `LD_COMBAT_INPUT quick-cast-no-target`，改打时记 `quick-cast-recent-target`。
- **空地吸附威胁优先级**（P1-B，`LDModelPicking::PickSnapCandidate`）：指针下有模型表面时永远取它（不排优先级）；只在空地按角度吸附（`NearVolume`，
  含 64 px 快速施法吸附）时，与最近候选角度相差不到 `SnapThreatCloseDegrees`（15°）的候选按敌方持章者（公开的徽章或押运箱持有者）> 敌方选手 >
  画饼老板 > 其他野怪裁决，同级取角度更近者。只用观察帧与房间公开信息（`FLDPublicMatchView` 的 `Emblems` / 押运目标 `Carrier`、内容里的 Boss 档）。
  吸附容差本身只有几度，所以容差内的候选实际上都按威胁排序。
- 按住右键移动是节流重发，显式新单、排队施法、`S`、换命与立即施法使合并缓存失效（`InvalidateClickMoveCoalesce`）。
- 预输入队列在客户端与服务器各一份，覆盖全部目标模式；死亡、换局、`S` 或过期清空并回执。
  过期回执为 `PreInputExpired`（技能格闪字并出提示），`S` 与被挤掉的仍是静默的 `Cancelled`。
  按键进入服务器预输入队列（含 Phase 2E 冷却余 ≤0.30 s、硬控余 ≤0.25 s 的尾段）时，`ALDCombatDirector::BufferPreInputIntent` 立刻给本人发一张
  `bBuffered` 的 `Queued` 回执（只发不存，走位施法的直接请求在出手前仍对战斗是新的）；HUD 技能格转起金边（`LDHUD::StepSlotPrime`，
  最多 `LDHUD::PrimedSeconds`）并播放极轻的上膛声 `LDAudioFeel::PreInputPrimed`，同一请求后续回执（接受、出手、拒绝）收起金边。
- 走向施法距离的施法订单不缓冲输入（`ShouldBufferPreInput`）：途中的冲刺与技能键立即判定，被接受即以 `Superseded`
  结束这次走位施法（`SupersedeCastWalk` → `ULDNavigationComponent::SupersedeCastOrder`，正在冲刺时不刹停），并像新的非 Shift
  指令一样清掉排在走位后面的 Shift 步骤；被拒的按键不动走位。预输入队列里的前一步开始走位时，它后面早先按下的那一步
  标记 `bBehindWalk`，等这次走位结束再判定，不在同一帧把刚开始的走位顶掉。

## 瞄准与寻路

- 方向、直线、扇形与地面落点技能取光标下的真实可行走地面（`AimPoint` → `ULDMapRegistry::TraceGround`，跳过墙、屋顶与植被），取不到时才与施法者脚底平面求交。
- 瞄准点超出施法距离时按**地面投掷超射程规则**处理（P1-B 拍板项 1，`LDOrderRules::GroundCastPlan`，服务器 `AdmitOrder` 与 HUD 预览共用）：
  - 设置“地面技能超射程”（`ULDControlSettings::GroundOverreach`，随 `CastPoint` 订单以 `FLDSpatialOrderRequest::GroundOverreach` 字节上行，
    服务器 `HasValidShape` 校验枚举、`ReadGroundOverreach` 读取）：智能分化（默认，AI 也用）/ 全部锁最大射程瞬发 / 全部走近精准投放。
  - 智能分化：带造物或陷阱算子的“精准布置技”（`LDSkillCraft::PrecisePlacement`：组合后效果含 `bag` 墙、`contact_trap` 地雷、`tape` 封条或
    `link_line` 桩，服务器写进 `FLDCombatEntryView::bPrecisePlacement`）走近到射程内再精准放到点击点；其他地面轰炸、冲击、持续区域技
    （`ground_impact`、`zone`、`ground_mark` 等）不走路，沿脚点→点击方向钳到射程圆周、原地立即施放（日志 `LD_NAV_CAST_POINT_RIM`）。
  - 先贴岸再钳射程：钳到圆周的点由战斗按 `LDGroundLanding::Resolve` 沿施法线退回最近的可施放地面（海面、墙里落到岸边或墙根，与 P1-A
    沿脚点→点击方向的岸边锚点同一条线）；走近的精准布置技照常走 `Plan()`，点到界外时先走到岸边锚点。
  - 预览：锁射程时实心落点圈磁吸在射程圆周切点、射程圈上朝鼠标的 `OverreachArcDegrees`（30°）弧段加粗、从落点到鼠标拉虚线杆；
    走近时落点圈跟到圈外鼠标处，改为琥珀虚线圈，并从脚下到落点画步行引导虚线；快速施法秒按（不足 0.10 s，没有显示预览）松手后，
    落点闪 `TapImprintSeconds`（0.15 s）快印（`ALDPlayerController::ReadTapImprint`）。落点圈、圆周虚线杆、步行引导线、未钉住与钉住的墙线和快印
    都画在服务器真正落下的位置：`LDHUD::PreviewGroundLanding` 复用同一个 `LDGroundLanding::Resolve`（施法者权威脚点、射程、胶囊），岸边或崖边
    退回可站立地面并取那块地面的高度，不再悬在海面或半空（`ULDHUD::LegalLandingOf` 在脚点、瞄准点与射程都不变时复用上次结果）。
  走近时走不进施法距离（路径终点仍差一截，或根本没有通向它的路）时，
  走到能到的最近处（没有路就原地）朝瞄准点放出：地面落点由战斗收进技能最大距离，方向技能按自己的射程飞；冲刺途中没有路仍按旧规则等落地再判定。
  方向技能（弹道、直线、扇形）瞄准点超出施法距离时仍走过去，锁定单位的技能不变。
- 放封条或墙的地面技能可拖动放线（`LineAimLengthCm`、`PinLineAnchor`）：普通施法左键按下定中点、松开发射，快速施法按键时定中点、松键发射；
  Q/W/E 各自记住自己的按下点，同时按住几个也互不覆盖。拖动不足 `LineDragDeadzoneCm` 时请求不带方向，墙与封条仍立在按下处。
  线长取服务器视图 `FLDCombatEntryView::WallLengthCm`/`TapeLengthCm`（已含叠加与范围缩放），HUD 沿将铺下的地面预览，按下点超出施法范围时预览与服务器
  一样按超射程规则落点（墙与封条是精准布置技，智能分化下走近放在按下点，锁射程时收到圆周上）；
  方向技能的封条从脚下沿瞄准方向预览，墙横在飞行落点（规则见[战斗与成长](COMBAT_AND_GROWTH.md#墙封条弹弹乐与踢球)）。
- 右键自己的墙下 `KickBag` 订单（`OwnBagUnderPointer` 按指针射线在墙半高处落进墙的平面范围拾取，不依赖代理碰撞）。墙滑走后按它的新位置重新走过去；
  踢和普攻一样要看得见墙上最近点：被掩体挡住时贴墙再走一次，仍挡住则以 `PathBlocked` 结束。
  挥出的那一脚在出手前随订单一起可被 S 或新订单撤回，出手后订单完成。
- 订单绑定 `(Generation, ContenderId, Life, Sequence)`；单位目标失视野超过宽限立即终止追击，不暴露隐藏坐标。
- 坡道拐点须防止坡顶切角卡在挡墙上；到达判定见 [`ShouldAdvanceCorner`](../../Source/Lockdown/Private/Navigation/LDPathSteering.cpp#L55)。
  路线的中间拐点由 `ULDMapRegistry::QueryCompletePath` 从高出一个台阶处向下放到该处地形表面（一个身高内，不会被抬上路线上方的雨棚或屋顶）：Recast 拐点的高度取自多边形，不等于地形表面，拐点悬空时身体永远判不到达而绕回去找它。
- 导航数据类是 `ALDRecastNavMesh`，格子和瓦片参数在 `Config/DefaultEngine.ini` 的同名节。引擎默认每 6 m 才采样一次多边形内部高度，起伏地面上网格会浮起或下沉近两米；
  而 `QueryCompletePath` 只在一个台阶高度内把路线端点接到脚下，所以这里改为每两个格子采样一次，误差不超过一个格子高度。
  `Lockdown.Rules.DemoMotionProbe.NavHeightFollowsGround` 检查地图里保存的导航在每个合法站点的一个台阶以内。
  地图里其他类的导航数据会在加载时被引擎替换，改了这个类或它的参数之后要运行 `BakeNavigation` 并保存地图。
- **软碰撞**（PO 2026-12-11，取代 #97 “身体互相阻挡、只有冲刺穿过”中关于行走的部分）：所有身体（参赛者、野怪、Boss）自己的移动扫掠（行走、下落、冲刺、
  技能幽灵窗）都不被其他身体挡住，从对方身上穿过去；击退、拉拽、推挤这类强制位移仍撞身体（C02 读它的第一次真实阻挡），技能命中、弹道、墙与书包、静态世界不变。
  两个身体重叠时，服务器在本步行走速度上加一次分离速度（`ULDCharacterMovementComponent::BodySeparation` → `LDPathSteering::SeparationVelocity`）：
  沿两圆心连线推开，满重叠时为基础移速 × `UNIT.BodySeparationSpeedRatio`（0.5），随重叠深度线性变小，双方各分一半，总和封顶；
  被定身、眩晕、正在出手（前摇）、在空中或根运动中的身体不动，另一方拿全份。分离走普通行走积分，所以照样受静态扫掠、台阶与地面检查约束，只被分离推着的身体不会走下台沿。
  远端真人的身体由其客户端预测，服务器不对它做分离（视为不动方，对方拿全份），两边都只是“扫掠忽略身体”这一条相同规则，所以重叠时没有回拉。
  代价：两个远端真人互相重叠时都不被推开，只能自己走开。
- 静态道具堵路时可在碰撞与地面检查通过后短程绕行（`TryBlockerDetour`，身体不再算堵路）；身体被原生移动压进道具一点点是常态，
  所以检测与离开接触的第一段扫掠用比身体薄 `DetourContactSkinCm` 的胶囊，之后各段须容下身体全宽；被两侧夹住时先后退再绕。站在导航网格外时沿检查通过的短路线回到同层网格。
- 书包与墙不在导航网格里：每个转向步都检查去下一路点的直线（`RouteAroundCreations`，玩家、预测与野怪共用），撞上就在它前面插入绕过较近一端
  （或沿一侧绕过两端）的拐点，拐点离阻挡体 `CreationClearanceCm`、落在可走地面上并通过静态几何扫掠，每段（含最后一个拐点到路点）都不穿过附近其他书包与墙。
  试玩 0.17.0（野怪贴墙 `LD_CAMP_PATH_STALLED detoured=0`）：这一档拐点都走不通时再试离阻挡体多一个身体半径的拐点；最后一个拐点到路点被静态几何挡住（导航拐点贴着建筑、绕行后从另一侧过去）时，改在随后两个路点之一重新接回路线，中间的路点丢弃。
  服务器读 `ALDCombatBagBlocker`，远端客户端读自己会碰撞的墙代理；身体贴着墙、或路点贴在墙另一侧（追墙后的人）时从所贴的面起算照样绕，只有站在墙里（墙落在身上、正在走出）时不绕。
  路线规划后新立的墙盖住路点（P1-A，修复旧版路点在墙内即跳过绕行的死卡）：被盖住的中间拐点直接丢弃，路线终点（含野怪归位终点）外推到墙的第一个出口
  （`CreationExits`：最近的墙面外一个身体半径加 `WaypointToleranceCm`，同样近时取靠身体的一面），出口须有可走地面、容得下身体且不落在别的书包与墙里；
  之后照常逐段做墙体切线绕行。玩家订单（服务器 `AuthoritySteering` 与客户端预测）与野怪移动把到达目标改到新终点；野怪归位按 `CAMP.ResetArrivalRadiusCm` 的回家判定从那里完成。
  导航仍是 `RuntimeGeneration=Static`，墙不切导航网格（`SetCanEverAffectNavigation(false)`）。
  每世界共享两份采集，按 `LDNativeGround::SceneStamp`（有 actor 生成，含延迟生成在构造前，或有关卡增删时变化）失效：书包、墙代理与整件道具的候选列表（每次仍现读碰撞、破坏与轮廓，已销毁的跳过），
  以及静态查询的忽略表 `LDNativeGround::SharedQuery`（游戏世界内运行时不改场景标签；编辑器世界每次重新采集）。
- 静止野怪的休眠闸门 `LDBodyNear::AnyBodyNear` 每个权威步列一次身体，按平面格索引；列出后胶囊有任何变换（`TransformUpdated`）或改形的身体改为现读，结果与逐个比较全部身体相同。
- 野怪（`ALDCampDirector::AdvanceMemberMotion`）沿路线直接穿过其他野怪走（软碰撞），
  追击时目标点被别的身体占住、自己已贴到它们（`BlockedAtHeldGoal`）就停下，阻挡不变不重新规划；停滞时先试一次 `TryBlockerDetour` 再放弃；被推到道具、台阶等非地形支撑上时像玩家一样先找回地形（`FindTerrainExit`）再规划。
- 地面行走到达半径为 `GoalAcceptanceCm`（12 cm），停在点击点上而不是差一个身位。
- **界外磁吸贴边**（P1-A，`LDPathSteering::PlanRoute` → `ProjectGroundGoal`）：右键点到海面、楼顶下、墙里等不能合法站到的点时，投影用两个锚点：
  最近锚点（点击所在层上离它最近的导航点）与岸边锚点（`ShoreAnchor`：Recast 导航射线 `ARecastNavMesh::NavMeshRaycast`，即 `ANavigationData::Raycast`
  的实现，从脚下沿脚点→点击方向走到离开所在导航网格处，即岸边、墙根、世界边缘，射线走到点击点上方/下方时取那里的网格点）。
  点击所在层没有导航（海面、栈桥下的海底）只用岸边锚点；否则岸边锚点在前，除非最近锚点比它离点击点（三维）近 `ShoreAnchorSlackCm`（150 cm）以上。
  玩家点击标记、客户端预测与服务器订单都走同一个 `Plan()`/`PlanFromBody`，钳制结果相同，不再先画海面绿圈再被服务器撤回。
  计划终点离点击点超过 `ALDPointerFeedback::SnapMinCm`（30 cm）时，标记显示为钳制：原点击点闪 `SnapFlashSeconds`（0.14 s）、原点到钳制点的细虚线牵引、
  钳制点的翡翠绿卡扣环（攻击移动仍为红色），并播放 `LDAudioFeel::ShoreSnap`（`UIClick` 降调降音量）。身体离地、本地无法规划时不再猜测画环：
  标记等这条订单的服务器回执（激活时画在回执目标处，拒绝时画红叉）。
- **击退腾空指令暂存**（P1-A，`LDOrderRules::AirborneOrderStep`）：推力根运动仍在走、或推后仍在下落（`ULDCharacterMovementComponent::IsKnockbackAirborne`）时
  下达、因无法规划被拒（`InvalidGround` / `NoCompletePath`）的空间订单，不拒绝、也不在空中转向或位移，作为待处理请求暂存；
  落地后的第一个行动阶段不经激活节流立即重试最新一条（新单照常顶掉旧单）。时效先判：从第一次被拒起超过 `KnockbackOrderFreshMs`（350 ms，手感常量）即 `Expired`，
  不论仍在空中还是恰好在这一步落地都丢弃并回执 `KnockedBack` 拒绝（按拒绝结算，后面的 Shift 步照常接上），绝不迟到执行；时限内落地才 `Retry` 入场，否则 `Hold`。
  日志 `LD_NAV_KNOCKBACK_HOLD` / `LD_NAV_KNOCKBACK_HOLD_EXPIRED`。AI 对手在同样状态下不发行走订单（`ALDOpponentController::DispatchBody`），落地后的决策再发。
- **起点贴墙微穿透**（P1-A，`FindTerrainExit`）：身体被原生移动压进墙或道具一点点、整胶囊抬起也仍重叠时，脱离的第一段扫掠改用薄 `DetourContactSkinCm` 的胶囊滑出，
  落点与之后各段仍用全胶囊；薄胶囊也重叠（真的陷在里面）时仍没有出口。
- **脱困兜底**（2026-12-08 用户批准，`LDBodyUnstuck` / `ALDGameMode::AdvanceBodyUnstuck`，RespawnsAndWorld 阶段）：野外与决赛场地运行期间，
  服务器每 `ProbeIntervalMs`（1 s，按参赛者错开）用与移动订单相同的规划（`ProbeRouteFromBody` → `PlanFromBody`，含 `FindTerrainExit`）
  从身体当前站姿规划一条到主连通网格参考点（野外占领点；野外与决赛出生点都按它校验可达）的完整路线。只有身体侧失败
  （`NotGrounded`、`WrongSurface`、`Blocked`、`Unreachable`、`IncompletePath`）算“没有合法路线”；路线成功、冲刺/根运动中、
  世界或导航不可用都会把计时清零，休息身体、待放置身体和换了新生命的身体不计。连续 `NoRouteRelocateMs`（5 s）没有合法路线时，
  把身体移到身边最近的主网格合法站点（以 150 cm 为步长的环形采样，最远 30 m，候选须 `QueryGround` 合法且到参考点有完整路线；
  优先 600 cm 内没有其他存活身体的点，不落在别的身体上；都没有时退到最近的野外出生点）。只改位置：同一生命、保护、序列不变，
  订单按 S 结束，运动流与占领存在按 `RebaseBodyMotion` 重判。日志 `LD_BODY_UNSTUCK contender=… from=… to=… reason=NoRoute:<失败> noRouteMs=…`，
  找不到落点记 `LD_BODY_UNSTUCK_FAILED` 并在下次探测重试；人类玩家收到提示“已脱困：移回可通行地面”。5 s 是命名常量而非内容参数：
  当时内容管线文件正被其他工作修改，避免冲突；以后要调可再并入 `content.json`。

## 位移

- 主动冲刺与击退都用根运动 `FLDRootMotionSource_EaseOutDash`：ease-out cubic 曲线 1−(1−t)³，静止起步时起速是平均速度的 3 倍，末速为 0（`LDDashCurve::EaseOutCubic`）；已经在动的身体以当前速度起步。
- 技能跳跃由战斗层推进弧线；起跳切入飞行、逐步改位置及落地切回行走后，都同步权威运动流的位置和支撑状态。
  带返程的跳跃在落地同一步再次起跳，也必须同步为空中状态，避免下一步原生移动提交因支撑不一致而中止对局。
- **落点截断**（`StartDemoDash`）：冲刺与技能位移按 `LDGroundLanding::Resolve` 截到“合法地面且有完整步行路线回到起点”的最远处；
  击退与拉拽改用 `ResolvePush`，逐段采样只走到第一个非法样点之前，避免把人推进模型后寻路拒绝一切移动。被静态几何截停时按一次真实撞墙结算。
- **斜墙滑行**（D 丝滑档，`PlanDashLanding` / `DashSlideBudgetCm`）：主动冲刺的直线落点被墙（厚集装箱、建筑）截短时不再提前停下：
  从行走胶囊碰到墙面处起，剩余预算按切向分量沿墙滑（原生 `SlideAlongSurface`），滑行线逐段检查落差与别的墙面、终点须是有完整步行路线的合法地面，
  不合法就缩短滑行；只有悬崖、落差、海面等站不住的地面或正面撞墙才截短冲刺。
- **擦角转向**（`PlanDashLanding`）：主动位移的直线上，行走胶囊（`FindDashBlock`，台阶高度以下不算）擦到中心线能通过的拐角时，
  朝离开拐角的方向转；中心线只擦进柱子或箱角、离障碍侧边不超过 `DashEdgeRadii`（1.1）个胶囊半径时，朝那条侧边转过去。
  最多转 `DashSlipDegrees`（40°），让胶囊绕过侧边至多一个半径，距离不变，新直线须畅通、不贴着台阶以上的落差、落点合法；
  否则保持原方向，撞上后沿墙滑行。根运动每帧只走一段直线、先快后慢的冲刺首帧就走完一大段，所以只转向不拐弯。
- **起冲判定**（`CanStartDash`）：只有离正面 `DashHeadOnDegrees`（8°）以内撞墙、且沿墙切向那一侧没有滑行余地（正对墙或死角）时才拒绝；斜墙照常起冲滑行。
- **贴身照冲**（D 丝滑档）：D 冲刺不再因前方贴身或钉住的敌人截短（原 `ClampInnateDashDistance` 与“贴身，没冲出去”已取消），
  移动本就穿过身体，结束时的重叠由软碰撞分开；D 起冲时把自身 `LockBrokenAtMs` 记为当下（同金蝉脱壳），敌人在此之前起手、锁定自己的技能与普攻落空。
- **冲刺取消前摇**（D 丝滑档）：自己的 Q/W/E 前摇未放出时按可用的 D，立即取消前摇并冲刺，不进预输入；被取消的技能不付劲，
  改为等 `COMBAT.DashCancelRecastSec`（1 秒）短冷却而非完整冷却；普攻前摇直接被打断。可用性视图同步把 D 报为可按。
- **收尾交还**（D 丝滑档，`LDDashCurve::ReleaseFraction`）：主动冲刺（`character.dash`：450 cm、0.18 秒、冷却 6 秒）在缓出曲线速度降到自身移速时结束，
  曲线截到那里仍走满全程；之后由行走接管，`DashUntilMs` 同步提前，不再用慢尾锁住移动、指令与普攻。
- 冲刺途中下达的订单（含暂态 `InvalidGround` / `NoCompletePath`）保留到落地帧重规划；击退腾空时见上文“击退腾空指令暂存”。
- **位移牌的方向**（`LDCombatSourceRules::CraftDashHeading`）：方向技能沿瞄准方向，地面与锁定技能朝落点或目标；对自身释放的技能取按下时光标的方向
  （`ALDPlayerController::PointerHeading`，只有会位移施法者的技能保留，见 `SelfReleaseAim`），接受时转身朝它，后撤牌朝它的反方向冲，
  不受移动中朝向影响；没有光标方向（AI、光标下无地面）时才用朝向。

## 镜头与光标

- 固定俯角镜头，臂长按 `LDCamera::ArmScale` 换算玩家缩放值；自由平移与死亡观察的焦点高度随下方地面平滑升降。
- `LDCursor` 四态按优先级切换；可达性探测有节流，输入不变时沿用上次答案，不重新找路。

## 本地设置

- `ULDControlSettings` 存 `Saved/ControlSettings.json`：原子写临时文件后回读校验，`-LDSettingsPath` 隔离多开实例；改字段要升 `CurrentSchema` 并写迁移。
  键位冲突自动互换，不留半套绑定。数字键动作也可改键：构筑页拿选项 `Pick1..3`（默认 `1/2/3`，小键盘同号也算）、快速拿三选一
  `QuickPick1..3`（固定 `Alt+`，默认 `Alt+1/2/3`）、选复活点 `Spawn1..5`（固定 `Shift+`，默认 `Shift+1..5`）；它们由 HUD 的
  `HandleContextualKeyPress` 读取，不进 Enhanced Input。键只在同一修饰键内冲突（`FLDControlBinding::Chord`），带修饰键的动作只收键盘键。
  schema 30 加入地面技能超射程规则（`GroundOverreach`，操作页三段选择，归“操作”组恢复默认）；schema 29 的文件迁移为默认“智能分化”，越界的存储值按损坏处理。
- 显示设置写 `GameUserSettings.ini` 后由 `VerifyDisplaySettingsFile` 逐项回读，不一致报 `ReadbackFailed`；面板关闭不隐式提交草稿。
