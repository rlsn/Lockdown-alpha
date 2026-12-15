# 移动、输入与镜头

输入路由、施法瞄准、寻路、位移与镜头（`LDPlayerController`、`LDNavigationComponent`、`LDCharacterMovementComponent`、`LDPathSteering`、`LDCameraRigComponent`、`ULDControlSettings`、`LDCursor`）。
操作规则见 [App Spec §3](../APP_SPEC.md#3-操作与战斗)。

## 输入层

本地输入按单向优先级消费，不跨层穿透：模态与主面板 → HUD 指针 → 施法瞄准（`Q/W/E`、`D`）→ 移动与攻击移动。
阻塞面板开启期间抑制世界点击与施法，已接受的服务器移动订单继续执行，关闭时不重放期间的输入。

- 快速施法的轻点 / 按住按槽独立跟踪（`QuickCastHolds`）；右键只取消已进入预览的槽（`CancelPreviewedQuickCastHolds`），且不吞掉这次右键移动。
- 锁定技能在指针 `QuickCastSnapPx` 内没有单位时，改用 `ULDNavigationComponent::ReadRecentAttackTarget`：本条命最近一次攻击指令的目标（右键攻击即记；攻击移动由订单回执 `FLDOrderReceipt::Target` 带回本观察者句柄），仍可见才用；S 与新生命清除。
  都没有时本地不发请求，日志记 `LD_COMBAT_INPUT quick-cast-no-target`，改打时记 `quick-cast-recent-target`。
- 按住右键移动是节流重发，显式新单、排队施法、`S`、换命与立即施法使合并缓存失效（`InvalidateClickMoveCoalesce`）。
- 预输入队列在客户端与服务器各一份，覆盖全部目标模式；死亡、换局、`S` 或过期清空并回执。
  过期回执为 `PreInputExpired`（技能格闪字并出提示），`S` 与被挤掉的仍是静默的 `Cancelled`。
- 走向施法距离的施法订单不缓冲输入（`ShouldBufferPreInput`）：途中的冲刺与技能键立即判定，被接受即以 `Superseded`
  结束这次走位施法（`SupersedeCastWalk` → `ULDNavigationComponent::SupersedeCastOrder`，正在冲刺时不刹停），并像新的非 Shift
  指令一样清掉排在走位后面的 Shift 步骤；被拒的按键不动走位。预输入队列里的前一步开始走位时，它后面早先按下的那一步
  标记 `bBehindWalk`，等这次走位结束再判定，不在同一帧把刚开始的走位顶掉。

## 瞄准与寻路

- 方向、直线、扇形与地面落点技能取光标下的真实可行走地面（`AimPoint` → `ULDMapRegistry::TraceGround`，跳过墙、屋顶与植被），取不到时才与施法者脚底平面求交。
- 瞄准点超出施法距离时下 `CastPoint` 订单走过去（`AdvanceCastPoint`）。走不进施法距离（路径终点仍差一截，或根本没有通向它的路）时，
  走到能到的最近处（没有路就原地）朝瞄准点放出：地面落点由战斗收进技能最大距离，方向技能按自己的射程飞；冲刺途中没有路仍按旧规则等落地再判定。
  锁定单位的技能不变。
- 放封条或墙的地面技能可拖动放线（`LineAimLengthCm`、`PinLineAnchor`）：普通施法左键按下定中点、松开发射，快速施法按键时定中点、松键发射；
  Q/W/E 各自记住自己的按下点，同时按住几个也互不覆盖。拖动不足 `LineDragDeadzoneCm` 时请求不带方向，墙与封条仍立在按下处。
  线长取服务器视图 `FLDCombatEntryView::WallLengthCm`/`TapeLengthCm`（已含叠加与范围缩放），HUD 沿将铺下的地面预览，按下点超出施法范围时预览与服务器一样收进范围；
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
  服务器读 `ALDCombatBagBlocker`，远端客户端读自己会碰撞的墙代理；身体贴着墙、或路点贴在墙另一侧（追墙后的人）时从所贴的面起算照样绕，只有站在墙里（墙落在身上、正在走出）时不绕。
- 野怪（`ALDCampDirector::AdvanceMemberMotion`）沿路线直接穿过其他野怪走（软碰撞），
  追击时目标点被别的身体占住、自己已贴到它们（`BlockedAtHeldGoal`）就停下，阻挡不变不重新规划；停滞时先试一次 `TryBlockerDetour` 再放弃；被推到道具、台阶等非地形支撑上时像玩家一样先找回地形（`FindTerrainExit`）再规划。
- 地面行走到达半径为 `GoalAcceptanceCm`（12 cm），停在点击点上而不是差一个身位。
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

- 主动冲刺用复制根运动 `FLDRootMotionSource_EaseOutDash`；击退用线性常力。
- 技能跳跃由战斗层推进弧线；起跳切入飞行、逐步改位置及落地切回行走后，都同步权威运动流的位置和支撑状态。
  带返程的跳跃在落地同一步再次起跳，也必须同步为空中状态，避免下一步原生移动提交因支撑不一致而中止对局。
- **落点截断**（`StartDemoDash`）：冲刺与技能位移按 `LDGroundLanding::Resolve` 截到“合法地面且有完整步行路线回到起点”的最远处；
  击退与拉拽改用 `ResolvePush`，逐段采样只走到第一个非法样点之前，避免把人推进模型后寻路拒绝一切移动。被静态几何截停时按一次真实撞墙结算。
- **擦角转向**（`PlanDashLanding`）：主动位移的直线上，行走胶囊（`FindDashBlock`，台阶高度以下不算）擦到中心线能通过的拐角时，
  朝离开拐角的方向最多转 `DashSlipDegrees`，让胶囊绕过拐角至多一个半径，距离不变，新直线须畅通、不贴着台阶以上的落差、落点合法；
  否则保持原方向，撞上后沿墙滑行。根运动每帧只走一段直线、先快后慢的冲刺首帧就走完一大段，所以只转向不拐弯。
- 贴脸截断（`ClampInnateDashDistance`）：D 冲刺方向锥内有钉住的目标时停在普攻舒适距离；已在距离内时跳过零距离根运动但照常结算冲刺触发。
  没有钉住目标时用上一次普攻的目标，但只在那次普攻起手后的战斗窗口（`MOMENTUM.IdleDelayMs`）内算数，过期即清除（CB-02）；
  截成零距离时本人头上飘“贴身，没冲出去”（`Cues.LastDashStoppedAtMs`）。
- 冲刺途中下达的订单（含暂态 `InvalidGround` / `NoCompletePath`）保留到落地帧重规划。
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
- 显示设置写 `GameUserSettings.ini` 后由 `VerifyDisplaySettingsFile` 逐项回读，不一致报 `ReadbackFailed`；面板关闭不隐式提交草稿。
