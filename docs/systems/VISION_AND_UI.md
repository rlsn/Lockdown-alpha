# 视野与界面手册

服务器视野授权、迷雾表现、头顶标签、小地图、HUD、构筑页与设置（`LDVisionDirector`、`LDWorldViewRelay`、`LDFogDistanceField`、`LDWorldLabels`、`LDMinimap`、
`LDUIRoot`、`LDHUD*`、`LDWorkshop`、`LDBuildRing*`、`LDChoicesPanel`、`LDResultReport`）。界面产品规则见 [App Spec §7](../APP_SPEC.md#7-游戏界面与反馈)。

## 服务器视野

- 参战身体对隐藏观察者关闭引擎网络相关性；客户端从不持有视野外敌人或野怪的实时坐标、血量与状态。
- 服务器按 `VISION.*` 为每个观察者算可见集合，只向本人连接下发授权帧 `FLDWorldView`。帧里的覆盖位图 `CurrentBits` 只用于显示，不授权单位或弹道。
  覆盖重扫有节流与每次采样的总次数上限（`FLDObserverCoverage`），首次采样、换命与世界版本变化立即开始重扫。
  移动引起的重扫按每帧时间预算分片（`ALDVisionDirector::CoverageScanBudgetSeconds`，所有观察者轮流共用），未扫完前沿用上一张位图；
  首次采样、换命与世界版本变化没有可沿用的位图，当场扫完。扫完的结果与一次扫完逐位相同；世界版本在扫描中途变化时丢弃这次结果，
  可破坏物在扫描中途碎掉或复原（`ULDBreakablePropSet::SightSerial`）时从头重扫。
  覆盖用的地形列（含桥下、屋顶下的各层支撑）在第一次被扫到时才采样并缓存到本局结束（`CacheCoverageGround`），开局不预采整张图；
  休息期每帧在 `CoveragePrefillBudgetSeconds` 内按列序预采尚未缓存的列，结果与按需采样相同。
- 所有世界表现（回复球、造物、地面状态、飞行物）都经 `FLDWorldView` 裁剪后渲染，离开视野、拾取或到期立即移除。
  观察者自己的造物与飞行物（`ELDObservedFlightAccess::Own`）与自己的地面状态一样总可见；躺在地上的墙与封条看到中点或任一端即可见。
  造物/飞行物与地面状态代理移除时由 Relay 收回空闲池（隐藏、清掉特效与碰撞，复用时从新效果的首个样本开始），其余直接销毁。Relay 在世界关停时用 `IsShuttingDown()` 拦截迟到 RPC。
- **锁定提示**：单位技能在前摇中锁定某人时，只有被锁定者本人的帧带 `IncomingLocks`，且施法者已在该帧 `Units` 中才下发；施法者不可见就不提示。
- 可见单位的 `CueFlags` 只带公开位；声音同样只来自视野授权的代理，不泄露迷雾内动作。
- 本机迷雾（`LDFogDistanceField` / `MI_FogMist`）用自己的脚点与关卡碰撞计算，只做显示；单位、选中与弹道权限只看服务器帧。

## 界面实现约定

所有界面实现均受 [App Spec §7](../APP_SPEC.md#7-游戏界面与反馈) 低认知负载设计宪法约束：静止时克制极简，操作时提供可中断、不阻塞输入的动态反馈。

- **零滚动**：局内 HUD 与构筑页不用任何 ScrollView。文字用 `ui_fonts.json` 导入的思源黑体，数字与键位用复合字体里的 `FF_Figure`；
  战斗色令牌在 `LDHUDStyle.h`，直播风格令牌在 `LDBroadcastStyle.h`。
- **只读模型**：界面只读本人投影、公开状态与显示目录；读模型按 `LDHUD::FReadModelGate` 采样，输入不变就保留上一次页面模型，绘制层每帧只做投影与提交。
  世界到屏幕的投影在一次绘制里用 `FLDWorldProjector` 读一次视图矩阵。
- **构筑页**（`ULDWorkshop`，读模型 `LDBuildRing::Build`，绘制 `LDRingPaint`）：铺满 HUD 并叠在操作条上，只在指针下有部件或手里拿着牌时接收指针，其余位置点击穿透到世界。
  推荐位置是 `LDProgression::DefaultCardTarget`；预览与装不上的原因取 `LDHUD::CraftPreview` / `InstallFitReason`，与服务器同一条 `CheckInstall`。
  暂存、折叠、分页与页签（`ShowTab`；自动切换只在 `Present` 里按上面的规则发生）只是本页显示，不发命令；领取与重抽经 `ULDChoicesPanel` 指名批次。
  野外存活时 HUD 以 `FInput::bReadOnly` 打开本页：`ULDWorkshop::ChangesBuild` 列出的部件点击只提示、不拖动，浏览与加点照常；服务器的 `FieldBuild` 闸门不变。
  行下的树（`ULDWorkshop::FTree`，命中 `Choice`）只有一棵：技能行的技能图标（命中 `Deliveries`）展开 `LDHUD::DeliveryPicker` 的选项，点一枝经 `SetDelivery`；
  投送树的最后一枝是攻击/非攻击开关（命中 `Toggle`），点一下经 `SetNonAttack` 切换，悬停说明取 `LDHUD::NonAttackToggle`
  （去掉直接伤害、劲耗比例、本卡面补偿与会退回的牌），技能行在非攻击时加「非攻击」标签，技能说明按 `CraftDescription` 的非攻击结果显示。
  带 `choose_element` 的牌落到行上先展开元素树，点一枝才发 `PickCardOn` / `PickCard` 或 `ULDComponentStorage::DropOn`（带所选元素），点树外或返回键（`ULDHUD::CancelStorage`）只收起。
  牌的悬停卡在收益与代价下写 `LDHUD::CardFormula` 的实时公式（按 `CardStatsOf` 的当前属性与等级成长；落在非攻击技能上时按 `ApplyNonAttack` 去掉伤害）和叠加行；
  构筑牌落在某个技能上时，这个技能用不上的部分（如锁定技能没留下区域、墙或陷阱时的「范围更大」）用暗色写成「在这个技能上不生效：…」（`FCardFormula::Inert`）；拖到技能图标上的牌按落到该行处理；「+N」的悬停卡列出没放下的牌，点击按 `StripFrom` 翻页（只是本页显示）。
  布局由 `ComputeLayout` 按 1080 设计像素算出，`LayoutProblems()` 报告出屏、重叠与遮挡。面板材质与 `C` 菜单同一套烟色玻璃（`Glass::Panel` / `Pill`）。
  动效只移动绘制、不移动命中框：两翼打开时从各自边缘滑入、关闭时滑回（滑回期间部件不接收指针），页签内容短促滑入淡入；
  确认后的变化由 `TrackChanges` 比对上次模型得出（技能数字、构筑数、点数、新出现或多了一份的牌），预览与确认分开画。
  牌的分组是 `LDBuildRing::ECardGroup`（元素看卡型，其余看 `Form`）；牌库的勾选只在本页，卖出与三换一经 `ULDComponentStorage::SellCards` / `TradeCards` 提交。
  关闭时（野外）画点数徽章（本人 `UnspentPoints` 上涨时从本人角色屏幕投影起飞入动效）；按住 `Details` 键（默认 `C`）时以开启瞬间的光标位置为锚点（边缘自动内收防出屏）展开五向加点快捷菜单，
  扇区命中带中心死区与扇区间防误触缝隙（`RingStatAt`）。`ULDStatBar` 保存本次按住期间的正向草稿供菜单预览，松开按键将草稿并入已有加点队列。输入被取消或匹配到新的局、生命或生死状态时清空草稿。`AllocationApplied` 用服务器回执驱动确认声和进度弧动画（弧到三档门槛为满，`LDBuildRingModel::FView::TierPoints` 三个刻度）；松开按键当帧立即释放命中，收束残影不阻塞世界点击。
- **席位身份**：HUD 各处的席位牌都经 `LDBroadcastPaint::SeatPlate` 画成席位色框里的头像（`LDUIBackgrounds::AvatarAsset`，
  由 `Scripts/MakeLobbySeats.py --avatars` 从席位立绘裁出，经 `ImportDemoArt.ps1 -Mode ImportUI` 导入）；小地图标记太小，只画席位色。
  头顶标签（`LDWorldLabels`）只给本帧 `FLDWorldView` 里的单位画：选手左侧是 `DrawLevelBadge` 的等级六边形，名字常驻并按血条块宽度截断，
  野怪名字仍只在悬停或选中时显示。
- **属性里程碑的显示**：档名与那一句规则只由 `LDHUD::MilestoneName` / `MilestoneRule` 给出（数字读 `MILESTONE.*`），点数一律用 `LDHUD::OwnMilestonePoints`（已分配点 + 已装牌）。
  加点悬停与预览读 `LDHUD::StatHoverPreview`（进度、将解锁、将失去）；构筑页的洗点、卸牌与右键退回会失去档位时由 `ULDWorkshop::ConfirmLoss` 要求几秒内再点一次。
  解锁提示与左下角五维档位点由 `ULDHUD` 从本人投影的档位变化得出（`MilestoneUnlockNotices`）；对手名牌只读 `FLDObservedUnitView::MilestoneTopMask`（三档）。
  摸底营地层只在本人 `FLDOwnerPacingView::ScoutCamps` 里（GameMode 按 `MILESTONE.ScoutRefreshSec` 刷新，只发给持有者），回本的虚血读本人 `FLDCombatOwnerView::ReclaimP2`。
  其余战斗反馈也只读本人投影：存粮层、千层上限与盾在人在的门槛是 `FLDCombatOwnerView::StockpileShieldP2` / `ShieldCapP2` / `HoldShieldNeedP2`（`LDHUD::ShieldAside`、`ChannelShield`），
  不到期的护盾在本人状态与公开状态里都不带到期时间；分期是 `FLDCombatEntryView::InstallmentMs`；掏兜层数是 `PickpocketTarget` / `PickpocketStacks`，只画在本帧可见的那名携带者上；
  游斗、掏兜与接盘的一行提示由 `LDHUD::MilestoneNotices` 比对本局计数（`LeashHeldCount`、`KnockedCount`、`KnockedOffCount`、`FLDOwnerPacingView::TakeoverCount`）得出；
  画地读 `FLDOwnerPacingView::ZoneContestMask`，由本机 `ALDGameState::ShowViewerZoneContests` 与 `ALDShowdownRingMarker::ShowSafeTint` 改圈线材质色（不动光效）；补刀从本人档位与 `MILESTONE.FinisherHPRatio` 在本地给野怪血条换色。
- **白板技能的显示**：名称由 `LDHUD::CraftedName` 给出（配方名，否则「投送·主构筑牌」）；说明由 `LDHUD::CraftDescription` 从投送与已装牌生成，不按技能 id 写死；
  图标由 `LDHUD::ComposedIcon` 组合（配方或投送底图 + 主构筑牌徽记 + 元素角标）。
  对手只看到你的投送方式与元素（`FLDObservedActivesView::Elements`），看不到构筑牌；只有死亡回放的致命一行（`FLDDeathRecapView::FatalCards`，只发给死者）写出完整组合。
- **结算页**（`ULDResultReport`）：按 `1920×1080` 设计稿整体等比缩放，不重排、不滚动；只读冻结的 `FLDResultView`、本人 `FLDDamageSummaryView` 与显示目录。
- **美术性能检测**：局内 Esc 菜单可开关，默认关闭。开启后右上角显示本机每帧的 RHI Draw Calls（DP）、RHI 图元估算和当前视野内近期渲染的 Niagara 系统活跃粒子数。RHI 图元可包含多遍渲染，GPU 粒子读数有延迟。编辑器中 RHI 计数为进程总量。关闭后停止采样。
- **设置页**（`ULDSettingsPanel`）：画面草稿点“应用”才写盘并回读校验，关闭时丢弃未应用的草稿。
- **研究工作台**（`ULDDevTestPanel`）：固定六页、零滚动，常驻无限技能、补满与重置冷却；整局与 AI 控件只向房主启用。
  构筑草稿与本人投影分离，读取和提交均经本人权威回执；预设文件不包含事务身份。遥测只在该页打开时每秒请求本人样本，不读取服务器隐藏状态。
  入口、预设范围与统计限制见[开发指南](../DEVELOPMENT.md#运行与联机)。

## 检查入口

- 截图：`Scripts/CaptureUICoverage.ps1 -Pages <前缀>`（探针 `LDUICoverageProbe`），`-AllSizes` 加拍 1280×720 与 125% 字号。
  工作台前缀为 `Match_Research`，同时检查真实客户端的本人采样与房主权限拒绝。
- 界面计时：`RunPerfBudget.ps1 -Match -Trace` 后导出 GameThread 计时表，计时点前缀 `LDHUD`、`LDWorkshop_`、`LDWorldLabels_`、`LDMinimap_`。
- Vision 场景只测可见性：房主开 DEV 测试，三名真人开和平模式。
