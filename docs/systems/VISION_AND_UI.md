# 视野与界面手册

服务器视野授权、迷雾表现、头顶标签、小地图、HUD、构筑页与设置（`LDVisionDirector`、`LDWorldViewRelay`、`LDFogDistanceField`、`LDWorldLabels`、`LDMinimap`、
`LDUIRoot`、`LDHUD*`、`LDWorkshop`、`LDBuildRing*`、`LDChoicesPanel`、`LDResultReport`）。界面产品规则见 [App Spec §7](../APP_SPEC.md#7-游戏界面与反馈)。

## 服务器视野

- 参战身体对隐藏观察者关闭引擎网络相关性；客户端从不持有视野外敌人或野怪的实时坐标、血量与状态。
- 服务器按 `VISION.*` 为每个观察者算可见集合，只向本人连接下发授权帧 `FLDWorldView`。帧里的覆盖位图 `CurrentBits` 只用于显示，不授权单位或弹道。
  覆盖重扫有节流与每次采样的总次数上限（`FLDObserverCoverage`），首次采样、换命与世界版本变化立即开始重扫。
  移动引起的重扫按每帧时间预算分片（`ALDVisionDirector::CoverageScanBudgetSeconds`，所有观察者轮流共用），未扫完前沿用上一张位图；
  首次采样、换命与世界版本变化没有可沿用的位图：同样在这份预算里分片扫，但每帧至少扫区域格数的 1/18（`FLDObserverCoverage::FirstScanFrames`，必要时超出预算），
  采样后最多 18 帧扫完，扫完的那一帧立即发布；扫完前发全零位图（开局与复活时迷雾可能晚一两帧揭开）。扫完的结果与一次扫完逐位相同；世界版本在扫描中途变化时丢弃这次结果，
  可破坏物在扫描中途碎掉或复原（`ULDBreakablePropSet::SightSerial`）时从头重扫。
  覆盖用的地形列（含桥下、屋顶下的各层支撑）在第一次被扫到时才采样并缓存到本局结束（`CacheCoverageGround`），开局不预采整张图；
  休息期每帧在 `CoveragePrefillBudgetSeconds` 内按列序预采尚未缓存的列，结果与按需采样相同。
- **地形视线与高低差**（`FLDSightGeometry`）：视距按两脚支撑高差分上坡/下坡（`RadiusForHeights`），每个方向先各自判距离，超出即 `OutOfRange`。
  地形遮挡从观察者眼睛到目标脚点判定；**坡道与楼梯双向可见**（P1-D 坡道视线对称，方案 A）：某方向被地形挡住而反方向没被地形挡住时，
  若两脚之间直线下方的地面是连续可走的（`LDObservation::WalkableProfile`：地面只由不陡于可走坡度的坡面和台阶组成，
  每段更陡的地面——踢面或陡坡——累计升降不超过一级台阶 `MaxStepHeight` 加贴地容差 `MAX_FLOOR_DIST`；按最陡可走坡度每段最多升一级台阶的间距采样，
  过陡的段二分到 2 cm，所以踏步短于采样间距的楼梯逐级计算；原生场景用半径 10 cm 的小球向下扫取支撑，地块接缝和台阶前沿不会被单条射线漏掉），
  这条线两个方向都按可见处理；悬崖、平台边沿、墙顶或陡于可走坡度的坡面断开连接，高处单向看低处的优势保留。
  道具与阻挡物遮挡不做双向化，仍按各自方向的眼睛到脚点判定。覆盖位图与 `Trace` 走同一判定；只有正向被地形挡住时才追加反向判定与地面采样。
- 移动与指令点击反馈、角色脚标、普攻前摇、投掷落点和下落预警、直线通道与预警、目标锁定提示由 Slate 世界提示层绘制。提示的位置、范围和时序读取现有客户端表现及授权帧，击中或落地结算仍由服务器决定。
- 所有世界表现（回复球、造物、地面状态、飞行物）都经 `FLDWorldView` 裁剪后渲染，离开视野、拾取或到期立即移除。
  **迷雾消隐剪影**（P1-D）：单位离开视野（隐藏通知，或新的整帧不再列出它，`LDObservedPresentation::LeavesSilhouette`）的那一帧，代理照旧移出 `Proxies` 并销毁，
  血条、名牌、红圈、悬停与 64 px 吸附池（`PickPresentedUnit`，含 P1-B 的威胁优先级）和右键攻击都在同一帧找不到它；只在原地留一具不属于任何身体的冷灰蓝剪影
  （`ULDHumanoidVisualComponent::LeaveFogSilhouette` → `ULDImpactFxSubsystem::FogSilhouette`，无纹理的 `bShell` 边光壳，见[特效手册](VFX.md)），
  沿离开前最后一次显示的速度（上限 1000 cm/s）滑行 `LDHitVfx::FogSilhouetteSeconds` 0.25 s 后消失。滑行只外推离开前已授权的显示速度，不读离开后的任何位置；
  阵亡照旧倒地，超时、重置、断线、结束与拒收的帧直接移除、不留剪影。剪影只是对象池里的姿态拷贝，任何选中、标签与目标查询都不读它。
  观察者自己的造物与飞行物（`ELDObservedFlightAccess::Own`）与自己的地面状态一样总可见；躺在地上的墙与封条看到中点或任一端即可见。
  造物/飞行物与地面状态代理移除时由 Relay 收回空闲池（隐藏、清掉特效与碰撞，复用时从新效果的首个样本开始），其余直接销毁。Relay 在世界关停时用 `IsShuttingDown()` 拦截迟到 RPC。
- **锁定提示**：单位技能在前摇中锁定某人时，只有被锁定者本人的帧带 `IncomingLocks`，且施法者已在该帧 `Units` 中才下发；施法者不可见就不提示。
- 可见单位的 `CueFlags` 只带公开位；身体音效只来自视野授权的代理，不泄露迷雾内动作。
  Phase 2E 的身上牌效也是公开位（schema 46）：`MendAura`（回春余量待回时的翠绿标记，仅选手；P3-C：本人看到自己脚下向内收的虚线环，他人身上只画约 60 cm 的脚踝微光，不画 2.5 m 地面绿圈，`LDHitVfx::CardAuraLookOf(Flag, bOwnBody)`）与 `ChaseRing`（补一脚追击窗口打开时的橙色追击环，任何身体），
  本人身体同样从 `OwnProtoFlags` 读；只有看得见该单位的观察者收到。
  P4-B 脱战保护（schema 48）：`Reconnecting` 是公开位，只出现在断线后撑过 `LIFE.DisconnectSettleSec` 清算窗的选手身上（核心 `ALDGameMode::IsContenderParked` 推导，Combat 不存）；
  看得见他的观察者在头顶画金字「重连中」小牌（`ULDHUD::PaintReconnectTags`），本人从不收到（他正离线）。
  schema 51：原 8 位 `CueFlags` 已用满，`CueFlags` 与 `OwnProtoFlags` 加宽为 16 位（`LDObservation::ECueFlags : uint16`）；单位的高字节只在非零时随事件字节的 `HasHighCues`（0x40）位下发，普通样本不变长。
  新增公开位 `ReflectWindow`：身体的 `reflect_stance` 反弹窗口（`FLDBodyCombatState::ReflectUntilMs`，打回去 / 重甲 / 假摔配方）打开期间置位，任何身体都可带，本人也从 `OwnProtoFlags` 读（`ALDCombatDirector::ControlWindowFlags`）；
  身上表现见[特效手册](VFX.md)。反伤（`thorns`）回敬攻击者不走帧位，而是一次性的机制表现事件 `ELDMechanicFx::ThornReturn`，只发给看得见攻击者的观察者。
- **候补席（P4-B Bench Spectator）**：开局后连入、真人加候补不超过 8 人的好友进候补席，无身体、无席位、无观察账本。
  `ALDVisionDirector::PublishBench` 只镜像一个跟播焦点（`ALDGameMode::ReadBenchFocus`：持章者 → 押运箱持有者 → 存活的上热搜者 → 房主）的观察者刚发布的合法帧：
  同样的单位、造物、地面状态、补给与覆盖（`LDObservation::BenchView`），去掉只属于焦点本人的 `IncomingLocks`、`OwnProtoFlags`、`OwnRuneFlags` 与自有造物标记，
  也不继承焦点在本段累积的已见空营地 `WitnessedEmptyCamps`（它会记下视野外、包括符文全视野期间见过的营地；Phase 4R 起候补帧一律清空），
  焦点本人按任何看得见他的人看到的公开外观加入（候补席本地句柄）；焦点有符文全视野时只保留其常规视野半径内的内容、迷雾也只按该半径画，绝不出现全图位置。
  帧用候补席自己的 generation/revision（换焦点或焦点换命即新区间，客户端整帧自恢复），焦点最快每 `LDMatchLifecycle::BenchFocusCooldownMs`（3 s）换一次。
  从不下发构筑、属性点或冷却（SC-06）。客户端相机跟随帧的 `Footprint.SourceFeetCm`（`ALDPlayerController::UpdateBenchCamera`），迷雾直接用帧的覆盖位（`ALDWorldViewRelay::UpdateBenchFog`）。
  候补席名字只以名字列在公开房间 `FLDLobbyView::Bench`；下次回房（`RetireMatch`）每位候补退掉一个 AI 位（有的话）后正式入座。
  用户批准的例外是游走 Boss 的交战音乐：命中后 5 s 内可穿过迷雾，按角色到 Boss 的距离在 10–30 m 衰减；仅向范围内的存活听者通过 owner-only 中继发送活跃声源的时钟与位置，全房间状态不含该位置，不授予身体显示、选中或攻击权限，见[音频手册](AUDIO_AND_FEEL.md#2-事件同步契约)。
- 本机迷雾（`LDFogDistanceField` / `MI_FogMist`）用自己的脚点与关卡碰撞计算，只做显示；单位、选中与弹道权限只看服务器帧。

## 界面实现约定

所有界面实现均受 [App Spec §7](../APP_SPEC.md#7-游戏界面与反馈) 低认知负载设计宪法约束：静止时克制极简，操作时提供可中断、不阻塞输入的动态反馈。

- **零滚动**：局内 HUD 与构筑页不用任何 ScrollView。文字用 `ui_fonts.json` 导入的思源黑体，数字与键位用复合字体里的 `FF_Figure`；
  战斗色令牌在 `LDHUDStyle.h`，直播风格令牌在 `LDBroadcastStyle.h`。
- **只读模型**：界面只读本人投影、公开状态与显示目录；读模型按 `LDHUD::FReadModelGate` 采样，输入不变就保留上一次页面模型，绘制层每帧只做投影与提交。个人通知行的升起、滑动、淡出每帧由 `AnimateLane` 驱动，只有最老一行离开前 0.5 s 起才让读模型按全速重建（与事件流同法）。开发构建 `ld.HUD.RebuildCauses 1` 每 5 s 记一行 `LD_HUD_REBUILD_CAUSES`（哪个投影字段、哪个键输入、哪条“动态”标记触发了重建）。
  技能槽一段（冷却、闪光、按下、抖动、充能、连击点）单独记活跃：上一次完整重建只有它在动、输入与时钟桶未变且没有悬停技能槽时，采样只重跑这一段（`ULDHUD::PresentActionSlots`），其余部分仍按时钟桶与输入变化完整重建。
  世界到屏幕的投影在一次绘制里用 `FLDWorldProjector` 读一次视图矩阵。
- **动效**：控件进出与敲击用 `LDMotion`（`Present` / `Enter` / `Stagger` / `Pop` / `Shake`），只动渲染变换与透明度。正在离场的控件 `IsVisible()` 仍为真，
  逻辑一律问 `LDMotion::IsShown`；交给 `LDMotion` 的控件，透明度、位移与缩放归它管，常驻的半透明写在它的内容上。没画过的控件直接到位。
  绘制件在 `LDFxPaint.h`（扫光、爆环、切口、心跳压边、飞行光点、占位块），只用顶点色，不需要材质资产；`LDFx::Blur` 只给按住才出现的战况板。
  战斗 HUD 的触发时刻由 `LDHudFx::FOwnWatch` 比对本人读模型得出：新一条命的第一份样本只记不播，缓慢回复不算回血，自然到期的护盾不碎。
  悬停说明一律走 `LDWidgets::SetTip`，不用引擎默认提示框。
  短数字变化（Tab 战况的击杀 / 阵亡 / 助攻 / 交章、热点票数、房间 AI 数）用 `LDHudFx::FRollingText` 上下滚动；战况板记住上次看到的数与名次，再次打开时滚到新值、行滑到新位。
  可见敌人打中本人时，本人脚边按来向亮一道红弧（`LDHudFx::PaintHitArc`，读 `ALDWorldViewRelay::ReadIncomingBlows`，只来自服务器对可见攻击者下发的受击回执，看不见的人打来不显示方向）。
  颜色只写在 `LDBroadcastStyle.h`、`LDHUDStyle.h` 与 `LDUIInks.h`（`LDInk`），页面与绘制代码只引用名字。
- **界面大小与安全区**：`ULDControlSettings::InterfaceScale`（本地设置格式 32，旧档按 100% 迁移）写进 `UUserInterfaceSettings::ApplicationScale`。
  超宽屏的左右留白由 `ULDHUD::ApplySafeInset` 加在贴边部件的画布位置上，不缩 HUD 根部件（满屏绘制仍铺到边）。
- **阵亡褪色**：`ALDPlayerController::UpdateDownedView` 只改当前视角相机的 `ColorSaturation`，换相机或复活后还原。
- **构筑页**（`ULDWorkshop`，读模型 `LDBuildRing::Build`，绘制 `LDRingPaint`）：铺满 HUD 并叠在操作条上，只在指针下有部件或手里拿着牌时接收指针，其余位置点击穿透到世界。
  推荐位置是 `LDProgression::DefaultCardTarget`；预览与装不上的原因取 `LDHUD::CraftPreview` / `InstallFitReason`，与服务器同一条 `CheckInstall`。
  选牌页关闭或被遮挡时（P3-F），工坊不跟随实时护盾变化（`FLDWorkshopStatsGate` 留住上次刷新的护盾），开页时按修订号刷新一次；关页期间待领取批次的 `CraftPreview` 不重算（`LDBuildRing::FInputs::bSkipBatchPreview`，开页必重建），开着时只有护盾变化也只刷新牌面文字、沿用上次的装得上判断。
  `ULDWorkshop::PreviewOf` 悬停候选时读 `TargetHost`，拖动时只取当前目标。技能块的虚位和比较行共用同一份预览，不改真实构筑；`CraftDescription` 的数值供行为、劲耗或生命支付、前摇与冷却对比，接收技能上只显示新配成的配方，不显示还差哪张（`MatchRecipes`，新配成的配方名连写，组成牌免掉劲耗时附「成方免代价：省 X 劲」）。只入包、满容量、本体和不合法目标不预演技能。
  暂存、折叠、分页与页签（`ShowTab`；自动切换只在 `Present` 里按上面的规则发生）只是本页显示，不发命令；领取、跳过与重抽经 `ULDChoicesPanel` 指名批次。
  空手点一个攻击技能的行，行在牌条下展开「理论最高伤害」（`LDHUD::SkillDamageBreakdown`，再点收起）：一条按来源上色的分段条，下面每个来源一行（技能本体、卡牌加成、各牌自带的伤害、各倍率牌按其所能到的最大值：全押按满劲、成长牌按当前层数，碎冰这种只看目标状态的只列倍率范围、不计入总数）；倍率行名字后写倍率（「全押 ×3.6」）、细节写条件，各牌自带伤害的行细节写该牌的伤害算式；总数与编译后的释放同一条算式，各行按累计和取整显示，显示的各行加起来正好等于显示的总数。
  「本体」行同样能点开，展开普攻的「理论最高伤害」（`LDHUD::BasicDamageBreakdown`，PO 2026-12-11）：总数是第三拳最大的一拳，依次是第一拳（攻击力 × 普攻系数 × 第一段）、第三拳多出的部分、剜肉（目标按满血、生命上限同自己）、拳上的倍率（千斤重锤超过门槛，只加第三拳且有上限；蓄势满层；暴击按暴击率，Phase 2E 起千斤重锤不再让第三拳必暴）、先出手多打一下的期望、随拳落下的部分（身体牌的卡牌加成、吨位碾压、咒刃回响、一层流血的 4 跳合计、火上浇油按这个攻速下身上的流血层数）；最后一行「每秒」是三段平均一拳（暴击按暴击率，不算蓄势和咒刃回响）乘当前攻速。破防、元素、横扫这些不改变一拳打在目标身上的抗性前数字，不列。本体展开时，Q/W/E 行只显示摘要、不显示牌条，整张表留在小地图上方。
  背包在最小格子也放不下、商店货架超出时同样分页（`TabPages`，换页签回到第一页），不丢任何一张牌或货品；空状态留白，不写占位字（背包空、没装牌、没被动牌都不出字）。
  活动对局的选牌与装卸按命令分别读服务器闸门，不以整页只读阻挡；`FInput::bReadOnly` 只用于已关闭对局。生命切换与页面关闭释放本页鼠标捕获并清理手势，不取消已发出的权威请求。
  「元素」与「元素反应」悬停卡复用 `LDHUD::RulesPage`；点击后者可在原工作区选两种元素，用 `LDCombatElements::ReactionOf` 查表，不发送装牌命令。拖动中的返回键只取消本次拖放。换投送与攻防切换在操作前显示卸下的牌，仍由原档位损失判断决定是否确认。
  卡面短句不写死数字。「馊掉」用 `[rot.duration]` 和 `[rot.ratio]` 读取普通馊的持续时间和减疗、减新盾比例。
  牌面双层文字（P3-D，[App Spec §7](../APP_SPEC.md#7-游戏界面与反馈)）：正面一句不超过 20 字、底栏不超过 9 字；展示行可选的 `foot_text` / `detail_text` 导入为 `FLDDemoDisplayDefinition::FootText` / `DetailText`，`LDHUD::CardFace` 原样带进 `FCardFaceView::Foot` / `Detail`（没有就是空）。候选卡以图标为主视觉（PO 2026-12-18）：上部 76 px 是铺着所属维度颜色的图带，图标 66 px 居中，其下依次是牌名，牌名下是「技能 · 脑力+1」（放在哪、加哪项属性点）；主句在三行 16 px 句子区（`OptionLines`，100% 字号两行放完，125% 字号可用第三行，都不出「…」）；一排小签（`LDHUD::CardQuickTags`，由效果行推出，不写进 JSON）左边是放大它的属性（最多两项），右边是代价，互斥排最后，放不下的留在悬停里；底栏一行说它和现在构筑的关系（`LDBuildRing::FRadar`，`ULDWorkshop::RadarLine` 取放得下的最完整说法）：装不上的原因、装上就成的配方、还差一张的配方；只是能装时不写字（能装的槽在板上点亮），有自己底栏的牌只写底栏。商店货架在牌名后排同样的小签，接近配方时加一条配方提示。悬停弹层在「在这个技能上不生效」之后用暗色小字（`FInfo::Details`）列出牌底栏（已装在本体上时由本体元素说明代替）与补充行；构筑蓝图的牌悬停同样附上两行。
  悬停说明区分「助跑」的静止与跑满、「补一脚」的空中与落地追击、「一波接一波」的首次接力与额外随机份数。「手比脑快」按未截断攻速列出距下一档的差值，区分单装与同装「千斤重锤」的实际几率。
  行下的树（`ULDWorkshop::FTree`，命中 `Choice`）只有一棵：技能行的技能图标（命中 `Deliveries`）展开 `LDHUD::DeliveryPicker` 的选项，点一枝经 `SetDelivery`；
  投送树的最后一枝是攻击/战术专精开关（命中 `Toggle`，`LDTerms::NonAttack`；原「非攻击」，只改文案不改布局），点一下经 `SetNonAttack` 切换，悬停说明取 `LDHUD::NonAttackToggle`
  （去掉直接伤害、劲耗与冷却比例、统一 +45% 的增益与会卸下的牌），技能行在战术专精时加「战术专精」标签，技能说明按 `CraftDescription` 的战术专精结果显示。
  技能说明与动作条悬停的投送行不加槽前缀（键位已在弹层上）；动作条悬停的伤害构成另列「五维共鸣（按已投点数）」一行。
  带 `choose_element` 的牌落到行上先展开元素树，点一枝才发 `PickCardOn` / `PickCard` 或 `ULDComponentStorage::DropOn`（带所选元素），点树外或返回键（`ULDHUD::CancelStorage`）只收起。
  牌的悬停卡在收益下写 `LDHUD::CardFormula` 的当前结果和放大它的属性（「伤害 185 [↑技能强度]」），按住 `Alt` 才展开完整算式（`bExpandFormula`，`FCardFormula::Totals` 给「现在」行用）；「折算」角标两种状态都显示（按 `CardStatsOf` 的当前属性与等级成长；落在非攻击技能上时按 `ApplyNonAttack` 去掉伤害）。没装上的构筑牌再列出它在每个技能上的变化（`FCraftSlotPreview::Line`：只写变化量，劲、冷却、前摇变了才写），最后是所属配方与前置拍档（`LDHUD::CardSynergyLines`，技能牌和本体牌都有）；不再附词条解释，同名多份仍写叠加行；
  构筑牌落在某个技能上时，这个技能用不上的部分（如锁定技能没留下区域、墙或陷阱时的「范围更大」）用暗色写成「在这个技能上不生效：…」（`FCardFormula::Inert`）；拖到技能图标上的牌按落到该行处理；「+N」的悬停卡列出没放下的牌，点击按 `StripFrom` 翻页（只是本页显示）。
  布局由 `ComputeLayout` 按 1080 设计像素算出，`LayoutProblems()` 报告出屏、重叠与遮挡。面板材质与 `C` 菜单同一套烟色玻璃（`Glass::Panel` / `Pill`）。
  动效只移动绘制、不移动命中框：两翼打开时从各自边缘滑入、关闭时滑回（滑回期间部件不接收指针），页签内容短促滑入淡入；
  确认后的变化由 `TrackChanges` 比对上次模型得出（技能数字、构筑数、点数、新出现或多了一份的牌），预览与确认分开画。
  牌的分组是 `LDBuildRing::ECardGroup`（元素看卡型，其余看 `Form`）；背包的勾选只在本页，卖出与三换一经 `ULDComponentStorage::SellCards` / `TradeCards` 提交。
  属性页签图例下画五维形状（`PaintStatShape`，含牌给的点；预览加点时向外拉出橙色轮廓；放不下时不画，行高不低于 34）。
  属性页签（`LDHUD::StatSheet`）在生存组末尾另列「吸血」「反伤」两行，只在已装牌提供时出现，按运行时同一套规则合计：吸血分普攻（`lifesteal`）、各技能（`skill_lifesteal`，持有 `lifesteal_skills` 时再加普攻那份）与暴击（`crit_heal`），写成「35%（技能）· 15%（普攻）」；反伤写当前总值与「25% + 0.1%/抗性」（`thorns` 与 `iron_hedgehog`）。
  关闭时（野外）画属性点徽章（本人 `UnspentPoints` 上涨时从本人角色屏幕投影起飞入动效）；按住 `Details` 键（默认 `C`）时以开启瞬间的光标位置为锚点（边缘自动内收防出屏）展开五向加点快捷菜单，
  扇区命中带中心死区与扇区间防误触缝隙（`RingStatAt`）。`ULDStatBar` 保存本次按住期间的正向草稿供菜单预览，松开按键将草稿并入已有加点队列；右键先退本次草稿的 1 点，没有草稿时走属性页同一套退点（休息规划窗或终局，跌破门槛再点一次确认）。
  Shift 连点（仅输入，不改页面布局与画面）：加点环与属性页（五维与里程碑）的左键加点、右键或滚轮下退点 / 撤回草稿都按 `LDStatSteps::ModifierStep` 一次最多 5 点，
  不超过可用点、已分配点或本次草稿点；走同一条 `AllocatePoints` / `Respec` 指令（每属性带点数），不加新协议。输入被取消或匹配到新的局、生命或生死状态时清空草稿。`AllocationApplied` 用服务器回执驱动确认声和进度弧动画（弧到三档门槛为满，`LDBuildRingModel::FView::TierPoints` 三个刻度）；松开按键当帧立即释放命中，收束残影不阻塞世界点击。
- **配方**（`LDRecipeView`，PO 2026-12-18）：一行新配成任何一个配方（包括同一技能的第二个）都在这一行内播一次，不盖全屏：金线描过整行边框后留下淡金边，
  图标竖轴翻到配方图，名字换成金色斜体，`UIRecipe` 在翻面时响；第二个起的配方在图标角上加小图。组成牌之间常驻一道细电光，约每 70 ms 换形。
  悬停这一行或其中的组成牌时，配方效果用金色斜体写在标题下；被免掉的劲与前摇划掉并写「已免」，冷却不免。
  没装上的牌能凑成什么由 `LDRecipeView::JoinSkill` / `JoinBody` 算出（`FCard` / `FOption` / `FShopItem::Joins`，只算装上就成、该技能也装得下的；满容量照样标）：
  `PaintJoinMark` 画金边流光与配方图标，`PaintJoins` 点亮组成牌，拿着的牌指到能成的那一行时描金并连闪电。
  「配方」页签按「已成、差几张」排序列出全部配方，每条画出组成牌，缺的是虚线格，货架有的标「在售」；点一条，背包、商店、候选里对应的牌加金框，再点取消；放不下分页。
  两翼各垫一块烟玻璃底板，中间走廊保持透明。「元素」悬停卡是五行表（效果、数值、持续），按住 `Alt` 看完整规则。
- **战斗提示**（`LDHUDNext`）：按键被拒时，指针右下同时出现与技能槽相同的原因，冷却中带剩余秒数，约 0.9 秒。
  本人被硬控时，屏幕中下只显示最重的一个控制：大图标、倒计时环、名称与秒数，屏幕边缘变紫，结束时碎开。
  看得见但在屏幕外的敌人，重招会打到本人或落在本人 1.5 米内时，对应屏幕边出现红色楔形、头像和读条；被屏幕外的敌人打中时该侧边缘亮一下；迷雾中的敌人不提示。
  同一条命内相隔不超过 12 秒的本人击杀算连杀，K.O. 牌显示 ×2、×3，只作表现、没有奖励。
  野外段用与终局相同的一行目标（地面不画箭头，只靠顶部罗盘胶囊指方向与距离），指向最近的开放争夺点，没有时指向最近的「能打」营地；设置「野外指引」可关（默认开）。比赛八段进度条常驻显示。
  其他选手的击杀不按 `Tab` 也在右上显示 2.5 秒，只有击杀者和被击杀者头像；本人击杀只出现在 K.O. 牌上。
  交章读条中击杀，跳过的一段闪金并写出加快的秒数；终局 K.O. 牌下写明这次击杀给的回血、劲和属性点。
  终局复活点被章逼近时仍留在列表和小地图上，变灰划掉并标「有章逼近 · 已封」，不能选；已选的自动移到第一个可用点（`FLDOwnerPacingView::SpawnSealedMask`）。
  D 取消前摇时，本人读条折断，D 槽显示「取消」，被取消的技能槽外圈走实际的再次施放时间。
- **目标描边与镜头**：指针指到可攻击的敌人时其身体描红边；成为攻击目标时闪白一次，之后保持描边和淡红，直到换目标、停止、看不见或自己倒下；只画在本人看得见的单位上（`LDBodyOutline`）。
  自己击杀时镜头推近 4%，约 0.28 秒弹回；自己挨重击（破盾，或一次损失至少 10% 最大生命）时镜头顺受击方向轻推，看不见攻击者时不透露方向；关闭镜头震动后这两项都不出现。
  自己交章读条时镜头拉远到 1.18 倍，结束后还原，持章移动时不拉远；视野仍以服务器授权为准。
  自己倒下时，击杀者当时可见才把镜头滑到其最后位置，圈出「击倒你的人」，停 1 秒后返回；复活或玩家操作镜头时立即停止。
- **练功场入口**：主菜单底部「练功场」一步进入本机练习场，左侧五步清单按实际操作打勾（放一次技能、装一张牌、凑成一个配方、喷满地盘、交一枚章）。
  场内设一个地盘和一个交章圈，各玩家单独计进度，沿用终局的时长和半径；徽章不过期，也不会被别人拦停（`FLDPracticeCourse`）。
- **结算金章**（`LDResultAwards`）：数字滚完后，伤害最高、最能扛、击杀最多、助攻最多依次盖在名次表对应数字旁；取表中已有的列，两人并列都盖，三人以上并列或全为 0 不盖。
- **通知三层**（App Spec §7）：①屏幕中央是 `ULDHUD::PaintMoments`：阶段标题卡、本人 K.O.（`PendingKillSeats` 排队，标题卡打断的 K.O. 之后重播）与胜者时刻，同时只出一个。
  ②个人通道在操作条整列（`BandStackBox`）上方，`ULDHUD::PushNotice` 是唯一入口：构筑页、背包、加点与面板的回执和拒绝原因，升级、野外奖励、里程碑与游斗/接盘/掏兜、反应助攻和首局引导；
  本人当前局、当前生命的技能拒绝由 `CombatReceiptSlotNotice` 解释，按实际绑定在个人通道显示。快施未选中目标走本地提示；主动取消不显示。槽位亮红圈，玩法类拒绝还会抖动；`FLDAudioCueTracker::ObserveCombatRefusal` 的闷阻音限频 120 ms。新连锁只静默记进本机连锁图鉴；
  最多四行，新行在最下，满了按 `LDHUD::LaneEvictIndex` 让位（保留级：普通与牌行 0、得到 1、里程碑 2、拒绝 3、首局引导 4；最低一级最旧的先走，最低一级高于新行时新行不出），同一行重复计数（×N）并挪到最新一行；构筑页四处 `Notify` 经 `PushBuildNotice`，「没有提交」行（`LDHUD::NoticeIsRefusal`）按拒绝色调、停留 4 秒；引线色按语义（橙=得到可用的、金=里程碑、红=拒绝，首局引导是键帽）。
  ③右上事件流 `LDHUD::FEventFeed` 只收公开事件：本人击杀不进本机事件流，反应助攻只经 `AssistPrompts` 交给②；事件流已用本人口吻说出的野外奖励（`LDFieldRewardEvent::InFeed`：外卖、老板、挂牌、喷漆小旗、擂台）不再进②；本人的那一行等本人回执到了再补上实际属性点。
  公开争夺事件（F1 双旗开喷、F2 铁笼擂台开打、冷区肥柜刷新、F3 急件黑箱出现、空投外卖落地、画饼老板出场、新热搜、中野 / 大野挂牌）的行带 `FEventLine::bPublicEvent`、事件种类、短标题与公开地点（`EventSites`），不按 Tab 也留在事件流里（`LDHUD::ShowsInLiveFeed`）。
  **事件播报**：每条公开争夺事件另在上中栏下方弹出一枚 2.8 秒的播报胶囊（`LDHUD::FEventCallouts`，按行序号排队逐条播，最多 4 条候播，新一局清空）：构筑页同款半透明烟玻璃（`LDAstra::GlassPanel`），左侧事件色字块（与世界标牌同字同色），右侧「短标题 · 方位 距离」（`LDHUD::CalloutText`，如「空投外卖落地 · 东北 42m」）；方位按 L_Demo 正北为世界 `-Y` 从本人脚下到最近的公开地点取八方位（`LDHUD::CompassWord`），距离为整米（`LDHUD::CompactMetres`），每次重建按本人当前位置重算；Boss 身体在迷雾下、本人上热搜没有可指的地点，只写标题。
  胶囊站在整个顶栏（终局 36 px 脊线与目标卡，`LDHUD::TopStack`）和上中已显示的块（擂台自身行、投票条）之下，不压比分条、脊线和目标卡；首局引导在操作条上方的②个人通道，不相撞；阵亡卡、阶段标题卡与胜者时刻期间不画。画出的框进 `WorldLabelReservedAreas`，头顶标签与边缘标记让开。提示音沿用 `FLDAudioCueTracker` 的公开事件音（开旗 / 开擂 / 开箱、外卖落地、老板出场、上热搜、挂牌），冷区肥柜刷新复用挂牌公布音 `CampMarked`，不新增音频。
  角色头顶只画伤害数字与命中词，升级只剩脚下光圈（`ULDWorldFeedback` 不画横幅）。胜者时刻期间三层与阵亡画面让位（`ULDHUD::WinnerMomentActive` 读 `ALDPlayerController::ActiveWinnerMoment`）。
- **屏幕边缘标记**（旗/擂、柜、箱/卸、外、饼/贩、委、喷、交、章）：每个进行中的公开争夺目标离屏都有一枚——F1 两面小旗、F2 擂台与冷区肥柜、F3 黑箱与亮绿灯的卸货口、空投、终局目标；画饼老板与二手贩子只在其身体已在本人视野里（观察帧）时才标，迷雾下的从不标；委托只标最近一处。标签写秒数（m:ss）与整米距离（`LDHUD::CompactMetres`，如「42m」）。
  一帧内的边缘标记先收集，再按屏幕中心的角度把相互重叠的箭头推开至少 12°（`LDWorldLabels::SpreadEdgeAngles`，保序、簇绕自身均值均匀排开、本来分开的不动，太多时均分一圈），再由 `LDHUD::EdgeMarkPlace` 摆放，压到 HUD 区块（`WorldLabelReservedAreas`）或本帧站点标牌时整体挪到最近的空位，箭头仍朝目标；串台对方头像牌同样避开。
- **界面分区与共存**：各层只占自己的区，不靠叠放顺序互相盖住，纯规则在 `LDHUDModel.h`。
  上中第一行是终局转播脊线（P3-A：36 px 单行斜切条，只写当前一个行动目标、持章者席位牌（赛点金色呼吸）、章寿或本人喷漆与离栈桥距离、倒计时和热点小钟，右端原有的每席小 ◆（Phase 4 A2）在 HUD 动效第三批起不再画：左上席位条在终局给每席挂章数签并按章数排序（见下「HUD 动效第三批」），谁在赛点由章数签、赛点席位牌的金红描边与小地图交章点闪金读出，`FTurfBarView::PointMarkSeats` 仍保留给读模型；不再常驻规则长句与席位行；交章读条是脊线底部细条），
  选中或观察目标的 46 px 紧凑卡紧贴其下（`LDHUD::TopStack`，两者合计不超过 88 px，`LDHUDStyle::TopStackMaxH`）。卡上保留固定位置的保底血盾条，右侧只画公开事实（SC-06）：
  关键状态（`LDHUD::KeyStatusChips`：硬控在前、架招与复活保护、免控 / 站稳，其余收进一个「+N」方块，悬停列出全部，不再有状态墙）、三档里程碑金章（`FLDObservedUnitView::MilestoneTopMask`，至多 2 枚加「+N」）与 Q/W/E 投送和元素，绝不画对方构筑牌与冷却。
  完整说明只有一处（`LDHUD::PlaceExplanation`）：依次试来源上、下、右、左，都压到其他 HUD 块时进右侧固定说明坞，全文照写、不滚动不分页；个人通道抬到说明之上。
  按住 `Tab` 时排行榜临时替换构筑页（`LDHUD::ScoreboardHold`，`ULDWorkshop::FInput::bVeiled` 只隐藏，页签、分页与选择不变），加点环开着时排行榜等松开 `C` 再出（不出提示字），草稿不丢也不提前提交。
  加点环只在按下瞬间按 `LDHUD::AvoidingCentre` 移到最近不压 HUD 块的位置，之后不跟随界面移动；构筑页悬停卡放不下时先加宽，`LayoutProblems()` 报告仍压到操作条的情况。
  诊断在事件流或说明显示时只留一行摘要。头顶标签避开 `ULDHUD::WorldLabelReservedAreas`（各 HUD 块、地盘条与打开的加点环），焦点层（当前目标、持章者、读重招者）不被丢弃，也不离开身体（Phase 4 A4）：只在相对头顶锚点横 12 px、纵 14 px 的刚性范围内找不压 HUD 的位置（`LDWorldLabels::ChromeStep`，与人群微错合计也夹在同一范围内，`RigidOffset`），找不到就原地降到 35% 不透明度（`ChromeFadeOpacity`），绝不推出百余像素。
  头顶标签不再无上限向上堆叠（P3-B CrowdLOD）：≥3 个带血条的可见单位（Phase 4 A4：选手、营地怪与 Boss 一起数，`LDWorldLabels::CountsInCrowd`）的锚点挤在 160 px（1080p）内时，焦点层（本人、悬停或锁定目标、持章 / 持炸弹者、重招前摇中的人）保持 128×14 满编、硬控条与读条，
  其余配角（含非焦点的野怪与 Boss）原地收成 96×8 血盾窄条 + 左侧席位色菱形（只有选手有；野怪用营地血色，Boss 保留橙框）+ 顶部 3 px 白色硬控线（不写名字、不画劲条与次要状态；悬停即成焦点、原地展开）；折叠的人在 1.15 倍半径内保持折叠（`LDWorldLabels::CrowdFold`）。
  关键状态（硬控、架招、免控 / 站稳，`FStatusPart::bKey`）永不折叠进「+N」（`LDWorldLabels::CrowdStatusOrder`）。剩余重叠只用至多横 12 px、纵 14 px 的刚性微错解决（偏向上移），并画一根短引线回到头顶；
  上一帧的偏移在不劣于最佳 4 px 内保持不变防抖（`LDWorldLabels::CrowdNudge`），血条始终压在自己身体上方，点击条下方即命中该身体。
  这些规则之外，实机检查用 `-LDUIAudit`：它读每帧真正画出的文字、图标与按钮，报告压字、文字压图标或按钮、被别的界面面板挡住、被裁和出屏（头顶标签与小地图也查重叠）（见 [开发手册](../DEVELOPMENT.md)）。
  休息里热点开票结果只在居中停一会儿（`LDHUD::DailyResultPlace`），之后或构筑打开时收进比分条的热点徽章，不再常驻上中。
  终局狂潮（`SHOWDOWN.OvertimeDailyRemainingSec`）：服务器在终局剩余该时长时用 `LDPacing::StepOvertimeDaily` 抽出第二热点写进公开 `FLDDailyView::SecondaryActive`（只抽一次，`ALDGameMode::HasDaily` 与客户端 `FLDDailyView::Has` 共用 `LDPacing::DailyHas`，热点效果、头顶标记、小地图、AI 与天气音都按「主或副」读；标题卡、投票与周期触发钟只认投出的主热点）。
  比分条主徽章右侧另一块同款徽章（同 30×30 图标框 + 全名，红边，悬停看规矩，加入时弹一下并放 `DailyReveal`）；事件流与上中播报条出「终局狂潮 · 追加热点：【名称】」（`LDHUD::EPublicEvent::Overtime`，无方位）；小地图在公开地盘中心打一圈红色收拢提示。
- **阵亡画面**（`ULDHUD::DeathBanner`）：左侧展示死因、环形倒计时、承伤与受控时间线、来源链和复活点。选点列出当前绑定、地名及距视野中心的方向和米数。
  打开构筑后，选点移入两翼中缝，收起时间线和来源链，复用同一份 `LDHUD::SpawnChoice` 和 `SelectSpawnCandidate`，不另开倒计时。小地图用 `LDMinimap::SpawnBadgeCentres` 统一排布与命中，挪开的编号连回实际坐标。
- **首局引导**：完成状态存本机；首次看到结算后记为完成，设置的「界面」页可重置（[持久化实现](../../Source/Lockdown/Private/UI/LDFirstMatchGuide.cpp)）。
  未完成时每局各说一次，主线三幕（P3-D，`LDFirstMatchGuide::BeatsOf` 读公开时间线、`NextAct` 按每局掩码各给一次，个人通道空出来才出）：①R0 构筑步且热点投票已结束时 `PickCardLine`「[B] 挑牌装 Q 槽」（Q 为服务器 0 号槽当前所在的键，构筑页已开时不写键）；②F1、活着、脱战（`LDHUD::LaneInCombat`）、构筑页没开且有属性点没加时 `PointsLine`「按住 [C] 秒加点凑门槛」；③终局已开始、地盘仍是 `NotOpen` 且没有章在外时 `FinalTurfLine`「终局杀人不算分！中心喷满拿章 → 送栈桥交够 N 枚封王」（N 读 `FLDShowdownView::WinScore`，前导字标为地盘「喷」）。另有首次阵亡可选复活点。键位取当前绑定（`ALDPlayerController::BindingLabel`、`ULDControlSettings::SlotsLabel`）。首次看到一种元素反应时，在原反应名上写出两种元素，不另开教程；打完首局后仍只显示反应名。
  `FStageHints` 还在小旗首次开放、终局地盘首次可喷、首次有人持章可交时各提示一次。阶段提示只在本次开放或本枚徽章仍有效时让战斗、预警和阻断说明先显示，不进脱战补发队列；通知保留级为 1，不挤掉拒绝、里程碑和按键引导。
  三幕野外（Phase 2B）：公开目标是数组 `FLDPublicMatchView::Objectives`（每行带 `Slot`），HUD 圈、世界标牌、小地图、音效与事件流逐行读；每一行离屏都有自己的边缘箭头（F1 两面小旗各一枚，F3 黑箱与卸货口各一枚），重叠时按角度推开。
  阶段标题卡与提示读 `LDTerms::GuideFlags`（两面小旗同开）、`GuideArena`（擂台战意与保底）、`GuideEscort` / `GuideEscortIntercept`（押运与拦截）；冷区肥柜、黑箱出现 / 超时 / 被扛起 / 掉落 / 送达进事件流。
  急件黑箱用黑黄警示色（`LDBroadcastStyle::HazardYellow`）与「箱」字标，卸货口用绿灯色（`DockGreen`）与「卸」字标，绝不用终局金章的金色与「章」；黑箱的公开位置与终局徽章同一套声呐脉冲（`FLDCarrierLocator::Sonar`）。
  声呐脉冲（Phase 2F）：公开视图的 `FLDEmblemView::Ping` / `FLDObjectiveView::Ping`（`FLDCarrierPingView`：上次与下次脉冲时刻、`bLive` 读条或过热实时显形、`bOverheated`、`bZoneHeld` 画地为牢暂停）。
  `LDHUD::SonarLook` 给出标记下倒数到下一次脉冲的细环（P3-C：世界地面上为冷蓝白 `#93C5FD` 1.5 px 单线 `LDHUDStyle::SonarBlue` / `SonarLineWidth`，无地面填充；小地图标记下为 16 px 半径、1.5 px 金色细环（`LDInk::MapGold` 同色）；实时显形时两处都为整圈红环）与「声呐 N.N 秒 / 实时显形 / 过热 · 实时暴露」字样，世界标牌、终局条与小地图共用；持章者本人在未实时显形时自己脚下也画同一条 3.5 秒走表细环（`LDHUD::OwnSonarRing`，Review1-B）；
  `LDHUD::FSonarEchoes`（`ULDHUD::GetSonarEchoes`）把每个旧脉冲点留成按一个脉冲周期渐隐的脚印（世界里同为冷蓝白 1.5 px 单线；世界脚印只在终局画，小地图终局与 F3 都画）；终局条在拦截时写下一次脉冲，本人过热时改写过热提示并各推一次个人提示。
  加速带（`FLDShowdownView::BoostPadsCm`，地图没放 `final_boost_*` 时为路线推导并落座到路面的点，路面前进方向在 `BoostPadForwards`）在世界里挂「速 / 加速带」标牌，地面按 P3-C 铺一块沿路面与坡度摆放的雾港气压导流板 `SM_LD_SpeedPad`：青色双折光槽「»»」指向交章方向、金色鳍片呼吸发光，而不是圆圈（`ULDHUD::SyncBoostRings`，`ALDShowdownRingMarker` 的跑道语法，见[特效手册](VFX.md)），小地图画双人字箭头。
  Review1-B 世界反馈：F3 黑箱被扛着时地面不画箱体（`ALDAirdropMarker::EscortCrateShown`，仅掉地时立着），Phase 5A 起改背在扛箱者看得见的身体上（约 52 cm 小箱，迷雾外不画，见[特效手册](VFX.md)「目标道具」）；终局徽章落地时悬浮旋转发光、被持有时背在持章者身上，交章点与卸货口立闸机 / 收银台、迷你旗立旗、快递柜与冷区肥柜立柜体、擂台围一圈横幅围栏，都是纯表现，规则与世界标牌不变；街口 15 s 预告烟柱除小地图外，纯客户端 `ALDGameState::SyncHotspotSmoke` 在 `[SmokeFromT, SmokeUntilT)`（`LDCapture::HotspotSmokeLive`）于热点坐标复用 `LDGroundRing::Glow` 画琥珀色环与升腾粒子（`ALDHotspotSmokeMarker`，半径取热区半径），环上再叠三层现有 `ReturnState` 上升烟丝（地面到 +420 cm，约 5 m 高），不看小地图也能在街口望见。冻结的 6 个页面未改。
  休整弹簧假人（只属于本人）：本人技能命中时在其原位画 `TURF.DeliveryRadiusCm` 虚线圈（复用终局圈标记），出圈变绿实线并播 `UIGain`「叮」与「叮！推出交章圈」，没出圈提示推出距离；数据走所有者视图 `FLDOwnerPacingView::RestDummy`，视野事实带 `bRestDummy`（视野协议 47）。
  世界目标、终局条和地图共用 `LDTerms` 字标（旗、擂、喷、章、交、箱、卸）。小地图悬停先看阻断反馈、再看当前目标，同级取最近、同距取最后画的；不改变点击与预警。交章拦截与恢复继续由 `FTurfDefense` 按本人位置及公开读条判定。
  小地图事件提示（`LDMinimapPing`，War3 式收拢提示）：公开对局视图里的公开争夺事件被揭示或变状态时（F1 双旗预告 / 开放、F2 擂台预告 / 开放、F3 卸货口预告 / 开放与黑箱出现、外卖与天降横财预告 / 落地、冷区肥柜刷新、画饼老板出场、新上热搜、热点标出积分第一的人、热点发出炸弹、终局徽章铸出 / 掉落），在该点画 2.4 s 提示：3 波 × 0.8 s，外圈从约 42 px 收向中心约 6 px、越收越粗，按事件色（金 / 青 / 橙 / 红）着色，外压深色描边、内叠高对比白芯，收拢时白芯闪亮，中心点闪烁；同时最多 6 个，超出先去最早。只读公开视图（SC-06）：画饼老板只在它出场的第一个公开巡逻点提示，不跟身体；本人私有与迷雾内的事一律不提示。每局第一次观察只记录不补放；取代原来目标圈预告 / 开放时向外扩的两道闪圈。
- **席位身份**：HUD 各处的席位牌都经 `LDBroadcastPaint::SeatPlate` 画成席位色框里的头像（`LDUIBackgrounds::AvatarAsset`，
  由 `Scripts/MakeLobbySeats.py --avatars` 从席位立绘裁出，经 `ImportDemoArt.ps1 -Mode ImportUI` 导入），右下角叠一枚席位色小签写席位号（头像相同也分得清，AI 席写「AI」）；小地图标记太小，只画席位色。小地图上悬停任一标记（地盘、营地及其剩余血量或已清空、巡逻点、外卖、小旗/擂台、快递柜、挂牌、委托、徽章、交章点、复活点、选手与自己）在它上方出一枚小名牌（`LDMinimap::HoveredMark` 取最近的那个）。
  头顶标签（`LDWorldLabels`）只给本帧 `FLDWorldView` 里的单位画：选手左侧是 `DrawLevelBadge` 的等级六边形，名字常驻并按血条块宽度截断，
  野怪名字仍只在悬停或选中时显示。
- **营地强度识别**（PO 2026-12-11 选定候选 A + C）：判定只对自己（`LDCampThreat`，客户端从自己的成长与战斗视图算，不另外同步）：
  用 AI 的营地成本模型（`LDOpponentPolicy::EstimateSpeciesCost`）按自己的等级、属性与构筑，从满血打该物种在当前成长级的整营；
  能打＝打得下且掉血少于最大生命的 `CAMP.ThreatRiskyHPLoss`，有风险＝打得下且少于 `CAMP.ThreatCannotHPLoss`，打不过＝打不下或更多。
  结果按（物种, 成长级）缓存，只在自己的构筑版本、等级或最大生命变化时重算（`FLDCampThreatCache`），营地重刷成新级数即新键。
  - 头顶标签：营地成员血条左边画与选手同款的六边形等级牌（`DrawHexBadge`），数字是推荐等级：裸参考构筑（各属性平均加点、无牌无技能）在
    1..16 级里最低的「能打」级，都不行写「16+」，按（物种, 成长级）进程内缓存（`LDCampThreat::CachedRecommendedLevel`）；
    牌框与数字是判定色：能打 `#5BD67A`、有风险 `#FFC53D`、打不过 `#FF4D4F`，算不出时白色。名字一律白色，不再有星形记号，颜色不再表示成长级；
    名字后仍写「· 强化 N 级」（`LDHUD::CampStageOf` 从公开最大血量反推，推不出时用 `LDHUD::StandingCampStage`）。
  - 小地图：营地菱形内芯用该档在当前成长级的判定色（物种看不见，取该档最差），大小仍按档。未开放的档按替身档判定。
  - 体型按档（只改显示：模型缩放，胶囊与玩法不变）：低 0.90、中 1.00、高 1.10、上 1.20、精英 1.35、远古 1.50；去掉营地成员随机 0.70–1.30 的宽度，
    只留 ±2.5% 的身高差（`ULDHumanoidVisualComponent::TierBodyScale`）。委托营地的「委」牌与边缘标签仍用成长色（`CampBandInk`）。
- **属性里程碑的显示**：档名与那一句规则只由 `LDHUD::MilestoneName` / `MilestoneRule` 给出（数字读 `MILESTONE.*`），点数一律用 `LDHUD::OwnMilestonePoints`（已分配点 + 已装牌）。
  加点悬停与预览读 `LDHUD::StatHoverPreview`（进度、将解锁、将失去、每项属性的当前 → 之后与上限原因）；构筑页凡会失去档位的操作（洗点、卸牌与拖出、右键与滚轮退点、移牌与替换、换投送与攻击/非攻击）
  都经 `ULDWorkshop::ConfirmChange` 要求几秒内再做一次，失去的档位与连带卸下的牌由 `LDWorkshop::*Change` 调服务器自己的 `LDProgression::Apply*` 规则算出。
  解锁与失去的提示和左下角五维档位点由 `ULDHUD` 从本人投影的档位变化得出（`MilestoneUnlockNotices` / `MilestoneLossNotices`）；对手名牌只读 `FLDObservedUnitView::MilestoneTopMask`（三档）。
  摸底营地层只在本人 `FLDOwnerPacingView::ScoutCamps` 里（GameMode 按 `MILESTONE.ScoutRefreshSec` 刷新，只发给持有者），回本的虚血读本人 `FLDCombatOwnerView::ReclaimP2`。
  其余战斗反馈（千层上限、盾在人在的门槛、分期、掏兜层数）只读本人[战斗投影](../../Source/Lockdown/Public/Combat/LDCombatTypes.h)。
  嘲讽与存着的强化普攻是公开状态（`AppendObservedStatuses`，强化取最晚到期的那一份），名牌与目标卡和其他状态一样显示；嘲讽的施加者仍只在本人状态里。
  本人状态另有只发给自己的窗口（控制抵挡、扎马步中、碰瓷中、甩锁、颠球、碎冰中），不进公开状态；每行的 `FLDCombatStatusView::SourceSeat`
  是施加者在开局名单中的席位（取该行到期时刻那一份实例，自己、野怪与无来源为 255，施加者死亡或离开视野仍保留），
  悬停弹窗按房间同序号成员写「来自 名字」（与席位名牌一样按序号取名）。
  不到期的护盾在本人状态与公开状态里都不带到期时间；掏兜只画在本帧可见的那名携带者上；
  游斗、掏兜、接盘、画地为牢拖住交章、重装接盘减免与踩中加速带的一行提示由 `LDHUD::MilestoneNotices` 比对本局计数（`LeashHeldCount`、`KnockedCount`、`KnockedOffCount`、`FLDOwnerPacingView::TakeoverCount`、`ZoneChannelHoldCount`、`HeavyCarryCount`、`BoostCount`）得出；
  画地读 `FLDOwnerPacingView::ZoneContestMask`，由本机 `ALDGameState::ShowViewerZoneContests` 与 `ALDShowdownRingMarker::ShowSafeTint` 改圈线材质色（不动光效）；补刀从本人档位与 `MILESTONE.FinisherHPRatio` 在本地给野怪血条换色。
  个人委托（D3）只在本人 `FLDOwnerPacingView::Commission` 里（GameMode 在揭示、进度、被抢作废、完成、过期时刷新，只发给所属玩家）：小地图对每个未清未作废的委托营地画青色方框（大野再套一圈外框，区别于公开标记的紫环），世界标牌给它们挂青色「委」牌与段末倒计时，最近一处离屏的委托营地另有边缘箭头；揭示、中野进度、被抢作废与过期由 `FEventFeed` 比对本人委托视图写进②个人提示，完成由野外奖励提示（「委托完成：+N 流量」）写出，都不进公开事件流。
  野外站点标牌（`LDHUD::AirdropPlateName`、`ObjectivePlateName`、`LockerPlate`、`MarkerPlateName`）在名字后写该站点给的属性点（读内容数据），或改写成玩家看不出来的那一个状态：本人复活保护中站在不计自己的目标圈里写「保护中不算」；擂台进场即受围栏约束，即使有保护也写「只进不出」。小旗有两人争抢写「争抢中 · 暂停」，本人正在开的快递柜写「你在开」，冷区肥柜标牌写「冷区肥柜」与其属性点。快递柜的公开视图带 `ChannelSinceT`（不带身份），人人看到真实读条；谁在开只在开柜者自己的 `FLDOwnerPacingView::bLockerOpening` 里。公开挂牌的营地另挂紫色「牌」标牌，不写秒数。
- **白板技能的显示**：名称由 `LDHUD::CraftedName` 给出（配成的所有配方名用「·」连写，否则「投送·主构筑牌」）；说明由 `LDHUD::CraftDescription` 从投送与已装牌生成，不按技能 id 写死；
  图标由 `LDHUD::ComposedIcon` 组合（配方或投送底图 + 主构筑牌徽记 + 元素角标）。
  对手只看到你的投送方式与元素（`FLDObservedActivesView::Elements`），看不到构筑牌；只有死亡回放的致命一行（`FLDDeathRecapView::FatalCards`，只发给死者）写出完整组合。
- **承伤时间线的数据**：服务器在提交命中处（`ALDCombatDirector::RecapHitCommitted`）记下每次命中的护盾吸收与命中后的生命、护盾，在 `CommitControl` 记下别人落到身上的硬控与击退（`RecapControlCommitted`，翻滚掉的击退不算），普通钉墙（`PinOnWall`，不是 Stun）把推击窗口多压住的 `COMBAT.PinSec` 也记成推人者的一段击退；死亡锁定时 `LDDamageRecap::Timeline` 取同一 15 秒窗口，随 `FLDDeathRecapView::Hits/Controls/MaxHealthP2` 只经 `ClientDeathRecap` 发给死者。
  上限：命中 48 个（同一攻击者同一来源 250 毫秒内并成一根，仍超出就按攻击者并、再把合并窗口翻倍，数值总和不变），控制 12 个；一次死亡约 4 KB。施控者既没在窗口里打过死者、也不是助攻者时不写名字。
- **诚实血盾死因账本**（P1-E）：`LDDamageRecap::Summarize` 给死因的每一行带上账目——`FLDDamageLine::HealthLostP2` 是这些命中真实扣掉的生命（致命一击的溢出不算），`ShieldBrokenP2` 是它们从护盾池里打掉的量（减免前）；别处的伤害清单（本局合计、构筑统计、结算席位）这两项为 −1（不知道）。同一次死亡各行的扣血之和就是死者窗口开始时的生命（窗口里没回血时），绝不会因溢出超过它。
  这两项只随 `FLDDeathRecapView` 经 `ClientDeathRecap` 发给死者本人（`ValidateLines` 拒收负值或扣血大于伤害的行），日志 `LD_DEATH_RECAP` 记 `health_lost_p2` / `shield_broken_p2`。
- **阵亡页死因面板**（战斗死亡回顾，只给死者，只写死者正当知道的东西，SC-06）：栏宽 580 px（`HudDeathWidth`，加内边距约 628 px，从小地图右侧起，1280×720 等比缩放、125% 字号时整栏仍在下方操作条之上）。
  顶部是击杀者与致命技能（死因行），其下一行清楚的合计：有账目时「近15秒：实扣血 X · 破盾 Y · 被控总计 Z.Z秒」（`LDHUD::DeathRecap` 的标题：X 为 `HealthLostP2` 之和，不含致命溢出；Y 为 `ShieldBrokenP2` 之和；Z 为至少受一个控制的时间，重叠只算一次）；旧格式（无账目）照旧写「承受 / 护盾吸收 / 被控」。
  「控制来源」块（`LDHUD::FDeathTimelineView::Sources`，`LDRecapChain::PaintControlSources`）：按各自被控秒数从多到少最多 4 个来源（`DeathControlSourcesMax`），每行席位色圆点、名字（选手读公开名单名、野怪读审定显示名，服务器没给名字的写「不明来源」）、控制种类小签（眩晕 / 击退 / 定身……，按 `ELDControlKind` 顺序）、秒数条与「X.X秒」（同一来源重叠只算一次）；没有被控时写一行短提示。
  15 秒图（`LDRecapChain::PaintTimeline`，150 px 高）：去掉原先密集的竖格线，只留 -15秒 / -10秒 / -5秒 / 阵亡 四个刻度（`FDeathTimelineView::Axis`）与 100% / 50% 两条参考线；生命（亮绿到红，随剩余生命变色）与护盾（青）都画成阶梯面积，重击在线上标攻击者色菱形、上方写「-N」（会与前一个数字相碰的就不写）；图上方是一条按来源着色、合并后的控制带（`Band`：每段时间归最晚开始的那个控制，同来源相邻段并成一段，不写字）。
  攻击者列表（`FDamageListView::Attackers`，`LDRecapChain::PaintAttackers`）固定 16 px 字号、不再整体缩放到看不清：每个攻击者一行，席位色圆点、名字（过长以「…」截断）、红（实扣血）青（破盾）两色占比条（全部行加起来是整个窗口）、「数值 · 占比」、最多 3 个招式 / 反应小签（玻璃半透明胶囊），行尾「◆」致命与击杀 / 助攻；攻击者多于行数时最后一行合并「其他 N 个攻击者」，致命技能的构筑组合是最后一行（同名牌写「×N」）。
- **折算角标**（P1-E）：千斤重锤与先出手同装（`CARDS.MalletHandsShare` 25%）、同名牌第 2 张起（`CARDS.DuplicateCopyShare` 65%，配方要求的张数整张算）时，公式文字里挂高对比琥珀角标 `LDHUD::FoldBadge`：「【折算 ×25% → 折算后终值】」「【折算 ×65% → 合计 ×1.65】」，`FormulaRuns` 把它读成一段 `ECardInk::Fold`。局内技能悬停弹窗（非冻结页）的 Alt 算式坞按 `LDHUDStyle::DetailPopupW - FormulaDockInset` 断行（`LDHUD::WrapFormulaLine`：先在项与项之间断；仍放不下的中文长句再软断，全角冒号或顿号后优先，其次两个汉字之间，最后空格处，从不拆属性项、不让标点打头，Phase 4 A3），算式行用富文本 `fold` 样式，名字行右上角另挂琥珀「折算 ×65%」小牌（`FLiveSkillTooltip::FoldCorner`，叠在名字行上，不占位）。
  构筑页（冻结页）只在已有文字里加角标：卡牌悬停的叠加行与千斤重锤 / 先出手的公式行（`ULDWorkshop` 的 `CardInk` 给 `Fold` 琥珀色）、理论伤害拆解的千斤重锤与先出手明细（纯文字），装牌预览的改动行开头（`FCraftSlotPreview::Changes`），拿牌前的装牌预览行末另画同色小牌（`FCraftSlotPreview::Fold`，字号与配色沿用已有小牌）；不移动元素、不改配色。
- **结算页**（`ULDResultReport`）：按 `1920×1080` 布局等比缩放；胜负与名次只读冻结的 `FLDResultView`。
  终局波次带（P3-E）：顶栏止于 Y=104，44 px 的波次带在 Y=122–166（`StripTop` / `StripHeight`），总表表头下移到 Y=194、表格 222–630，8 席行高 51 px（`TableRowHeight`，原 56.75），下方两栏从 Y=640 起不变，整页不滚动。`ULDResultReport::WaveStrip` 只读结果锁定时随 `FLDResultView::Waves` 一次性冻结的最近 `LDCapture::MaxResultWaves`（8）波摘要，按五种权威结局（`EStripEnding`）写：`Decisive` 达分绝杀写每波易手链、绝杀那波金色加 ★；`TimeoutCount` 超时比章数写收场那波的持章人与差几秒交成；`TimeoutTie` 超时同分写精确早交秒差（同刻再比喷满）；`ZeroEmblems` 无人交章比喷满并列各波结局；`Factual` 房主提前结束或无人封王只写一行事实，从不回退去夸击杀与伤害。本人丢过章的那波描橙框，放不下时保留最近的几波并在最前写「前 N 波」；最后一波（绝杀或收场那波）始终画出，全名放不下时各块里的名字截成 6 字加「…」（Phase 4 A7，`FWaveChip::ShortText`、`ULDResultReport::FitStrip`），领先行仍写全名。Phase 4R：以英文字母或数字结尾的名字（如名字池用尽时的「AI 对手 1」）与后面的动词之间留一个空格（「AI 对手 1 喷成」），喷满次数写成「×N」（「喷满 AI 对手 1 ×1」）；中文名照旧连写。名字后灰色小字是冻结的风格称号（`FLDResultRow::StyleTitle`，`LDCapture::StyleTitle`）。
  胜者时刻由 `ALDPlayerController::ActiveWinnerMoment` 判定，镜头推向冠军，画面下方显示胜者横幅，`Esc` 只跳过本机。
  随后直接显示积分榜、伤害与构筑对比。底部一条 UMG 动作：左边是离开 / 关闭房间、构筑蓝图与房主的「现在回房间」，
  右边是票数（读 `FLDLobbyView::RematchVotes` / `RematchHumans`）和「再来一局」，再按一次撤回。P4-B 柔性回房：在线真人过半（含一半）投票后，服务器亮起
  `MATCH.RematchCountdownSec` 自动回房倒数（`FLDLobbyView::RematchReturnAt`，票数行写「N 秒后回房间」，全员同一服务器计时）；未投票的人可点一次「等我十秒」
  （`ELDSessionCommand::ExtendRematch`，顺延 `MATCH.RematchExtendSec`，每局每人一次，`RematchExtended`）；票数掉到一半以下倒数熄灭，全员投票仍立即回房。
  左下「终局技能输出 · Q / W / E」读 `FLDDamageSummaryView::Seats`（服务器在结果锁定后给每位真人发全部席位，本人也在内）的 `SlotFinalP2` / `SlotMatchP2`：Combat 在 `RecapHitCommitted` 把每次记到选手名下、打在其他选手身上的实际损失（`HPLostP2` + `ShieldAbsorbedP2`，不含溢出）按 `LDDamageRecap::SkillSlotOf` 记进 Q、W、E、普/他四格，整局一份、`IsShowdown()`（最终野外）时再记一份终局；
  技能按构筑里的 Q/W/E 入口、否则按交付行的槽（`LDCombatSourceRules::SlotOf`）归槽，所以换交付形态不拆行；卡牌按它装在哪个技能上归槽（分装两个槽、装在本体或 D、已卸下都算普/他），反应、灼烧与溅射沿用触发它的来源。
  `ULDResultReport::SkillDamageOf` 对整页统一取跨度：任一席位终局有伤害就看终局，全场终局为 0 而整局大于 0 时改看整局（`SkillDamageHeading` 写「整局技能输出 / 整局技能伤害」）。每列固定四行：键帽、槽位技能的合成图标（`LDHUD::ComposedIcon`，可悬停看卡面）与名字（`LDHUD::CraftedName`），
  同一行右侧是「数值 · 占比」（`SkillDamageText`：一万以下千分位如「4,280 · 52%」，以上写「12.4k · 61%」，名字按它让出的宽度截断加「…」），下方是以本列合计为分母的比例条，列头右侧写本列合计；数值、占比和条随结算页一起滚动增长（对比列随换人渐入），为 0 的行写「0 · 0%」并压暗。整局逐来源前八项仍保存在 `FLDSeatDamageView::Lines` 供 `SourcesOf` 读取。
- **房间页**（`ULDUIRoot::RebuildRoster`）：合影站位。本人立绘居中最大，其余按席位序左右交替向外、逐级变小变暗；每人脚下一块斜切名牌（房主与已准备的真人用席位色，未准备与 AI 用深色，本人加橙框）；
  房主在两端另见最多两个「+ AI」虚线位。顶栏是标题、打码地址（`***.***.***.***:端口`）、眼睛开关（`ToggleShowAddress`：默认闭眼带斜杠、打码；点开睁眼高亮，显示完整 `IP:端口 · FG-` 口令，`LDRoomAddress::Shown`；离开或重开房间恢复打码）、「复制」（给 `FG-` 口令）与链接，底栏是规则、AI 加减、特效测试、准备人数与右下角的开始对局 / 准备。
- **会话提示（P4-B）**：右上角链接下方一块金边小牌（`ULDHUD::RefreshSessionNotice`，不挡操作）：对局中远端客户端连续
  `LDMatchLifecycle::SignalHintAfterSeconds`（3.5 s）没收到房主的包时写「信号中断 · 正在重连房主 · N 秒后断开」，N 读引擎自己的 `ConnectionTimeout`，
  初次连接与切图超时不变；候补席另写「候补席 · 正在跟播 名字 · 下一局自动入座」。
- **美术性能检测**：设置「界面」页诊断组的开关（`ToggleArtPerformance`，经 `ULDHUD::ToggleArtPerformance`），只在对局世界出现，每个新世界默认关闭、不存盘。开启后右上角显示本机每帧的 RHI Draw Calls（DP）、RHI 图元估算和当前视野内近期渲染的 Niagara 系统活跃粒子数。RHI 图元可包含多遍渲染，GPU 粒子读数有延迟。编辑器中 RHI 计数为进程总量。关闭后停止采样。
- **设置页**（`ULDControlsPanel`）：画面草稿点“应用”才写盘并回读校验，关闭时丢弃未应用的草稿。应用改了窗口模式或分辨率时出「保留这些设置？N 秒后恢复」（`DisplayTrialSeconds` = 15 秒，界面计时），保留才留下；恢复、倒计时到点、返回键或关页都换回之前的值。
- **主菜单与房间**（`ULDUIRoot`）：主菜单行右侧的灰字只读本机数据（`LDChainCodex`、`LDBuildBlueprintStore::ListViewable`）；主菜单的「构筑蓝图」打开 `ULDBlueprintPanel` 的只读文件列表（无本局记录）。房间左栏的规则行读 `MATCH.FieldSegmentSec`、`SHOWDOWN.DurationSec` 与 `TURF.WinScore`。
  失败提示只写一句话和下一步，句中只含 ASCII 的「（…）」（引擎枚举、拒绝码、配置键）收进「详情」。
- **局内菜单**（`ULDUIRoot`）：左侧半透明菜单注明对局是否暂停，规则在右侧展开；房主关闭房间、访客离开房间分开确认。单人暂停时 Esc 仍然有效，再按一次关菜单、恢复对局；暂停与恢复各写一行 `LD_PAUSE state=on|off t= by=`，暂停的时间不计入 `LD_PERF` 帧时与 `LD_PERF_HITCH`。
  对局照常进行：世界压一层浅暗（35% 黑），比分条与席位、计时、小地图、本人技能条与其上的通知、右上事件流和世界头顶标记都留在上面；目标卡、休息与投票条、记分板、阵亡栏、悬停弹层、击杀牌与终局引导条让出上中区域，结算页仍让位（`LDHUD::MenuCover`，`ULDHUD::ApplyMenuCover`）。
  菜单打开时世界指令与 HUD 快捷键仍被挡住；从菜单进设置仍是原来的设置页；设置页连同压暗层画在 HUD 之上，四角 HUD 与头顶标签留在压暗层下面，中间各层让位。`Esc` 关菜单，离开房间先确认。
- **弹窗套件**（`LDPopup`，PO 2026-12-12 菜单与弹窗重做）：构筑页与主菜单之外的弹窗与整页都由它拼成：深色半透明底、4 px 橙色顶线、无描边；
  三档宽度（确认 700、表单 1080、整页 1400）居中在 62% 压暗层上；粗斜体标题，数字用斜体窄数字；主操作永远是右下角橙色斜块（结束东西的是红色斜块），
  次要操作是左下角描边斜块；右上 `Esc` 键帽关闭，按键名一律画成键帽；规则句里的数字橙色加粗（`NumberMarkup`）。`Esc` 关闭，`Enter` 执行主操作；
  会结束东西的确认框默认焦点在取消。正式界面不写开发信息：本地设置的保存状态只在设置标题栏一枚小按钮里（存储正常时不出现），测试模式提示只在测试会话里。
- **开始页**：不弹窗，主菜单左栏原位换成开始内容（名称、我开房 + 创建房间、加入别人的房 + 房主 IP、返回）。界面不显示端口：开房用配置端口，
  加入用默认端口，除非地址里写了 IP:端口；加入框接受 IP:端口或 FG- 口令。开始页没有 AI 步进器：创建房间按默认 AI 数（`ULDStartPageDraft::AICount`，3）经 `?LDOpponents=N` 开房，AI 数到房间里再加减（0–7）。
- **规则速查**：房间和局内菜单共用规则页。按阶段打开对应页签，带短标题的规则可逐条展开；元素和反应保留表格。
- **设置**：主菜单、房间、对局共用同一页，1400×840，窗口小时整页缩小；左侧页签栏，右侧分组行（58 px 行、控件在固定右列、粗滑条、数值大号数字），
  左下「恢复本页默认」，右下「完成」（即原来的返回，未应用的画面草稿先提示）。
- **怎么玩**：六个主题各配一张对局实拍，`SourceData/UI/lesson_1.png` 至 `lesson_6.png` 按浏览顺序走 `ImportUI`。**连锁图鉴**与**构筑蓝图**是整页：已发现的连锁按序展开反应说明，未发现时给示例；蓝图左列是本局与以前的对局，右侧查看选中记录的各个版本，不导入构筑。
- **构筑路标（P4-C Build Pin C1）**：蓝图页左列「街头样板 · 下局路标」列出五套内置五维街头样板（`LDBuildPin::StreetTemplates`，每维一套，只用已批准的卡牌 id：Q / W 各放一组凑成 content.json 已有配方的牌，本体放该维的被动牌），其下一行写当前路标。
  选中样板、本局或任一历史蓝图后，页脚「钉为下局路标」（已是路标时为「取消下局路标」）把每张核心牌的推荐槽（Q/W/E、冲刺、本体）写进本机设置（`ULDControlSettings::BuildPin`，设置格式 31；30 迁移为无路标，恢复默认不清路标）。
  服务器不知道路标，发牌权重不变。局内只有一处效果，六个冻结页（09/10/12/15/16/17）不改任何框与按钮，也不加提示字：
  左键或数字键拿这张牌时落到路标槽（`LDBuildRing::FInputs::Pin`，`FOption/FCard::bPinned`，经 `ULDChoicesPanel::PickCardOn`），推荐槽此刻装不下（未开槽、投送不合、满格）时照常走默认位置。
- **后街练功场顶部三开关（P4-C）**：练功场（`ALDVFXTestGameMode`）屏幕顶部居中一条与测试面板同款深色玻璃的开关条（`ULDDevTestPanel::BuildStrip`，构筑页、加点环或 Ctrl+回车 抽屉打开时隐藏，冻结页零像素）：①「无限连招 / L8 实战校验 / L16 实战校验」每人自己切，实战校验关掉无限技能、用真实冷却与 100 劲条，并把等级精确设到该级：往上走奖励经验路径升到该级门槛；往下（Phase 4R，如 L16 → L8）先从开局重建（1 级、零经验、加点全部退回、卡牌清空、Q/W/E 回默认投放、冷却就绪、满血），再走同一条奖励经验路径升到该级门槛，等级、经验、点数与派生属性都与直接练到该级一致；②「木桩 / 野怪反击 / 模拟持章冲圈 AI」、③「一键复原街区 / 好友斗牛 PK」只有房主能点，状态经 `ALDPracticeRoomState` 同步给全员。默认野怪反击、斗牛关（真人之间互不伤害）；斗牛开时真人可互伤，倒地 1.5 秒后原地满状态起身。模拟持章冲圈 AI（Phase 4R）：服务器以最后一个假人席位为跑者（已注册的 AI 参赛者），从它的出生点起，在街面上确定性地挑一个相距 30–35 米、导航可走通的点，画出与决赛交章门同款、半径为 `TURF.DeliveryRadiusCm` 的交章圈；每轮在起点放一枚章（拾取半径 `TURF.PickupRadiusCm` 的虚线圈），跑者走去拾起、跑进圈、读 `TURF.DeliverSec`，拾取、读条、出圈断读与真人站圈压读都沿用决赛的 `FLDTurfRush` 规则。读条中断、掉章与终局 D0 规则完全一致：普通伤害、减速、定身都不清读条、不掉章；未被盾在人在抗住的真眩晕清零读条（章仍在跑者手里，站在圈里就重新读）；力道三档「掏兜」满层把章打落在原地（本轮结束）；跑者被击杀：章消失；章寿命（`TURF.EmblemLifeSec`）用完：本轮作废。每种结局后等假人复活等待（3 秒）在起点自动开下一轮。真人可以追、打断、击杀跑者；切回其他陪练即拆掉交章圈、章与跑者角色（跑者走回自己的席位）。普通房间与开发房间拒绝全部练功指令（`LDDevTest::IsPracticeRoomOnly`）。抽屉保留加点、装技能 / 卡牌与打击感调参。
- **本体配方提示（P4-A 本体配方）**：本体牌悬停时，补充行按技能配方提示的说法写本体配方：本体牌已凑成就写「配方：」加配方名，还差一张就写「还差一张凑成 X」（`LDHUD::BodyRecipeLine`，读 `LDSkillCraft::MatchBodyRecipes` / `BodyRecipeMissing`）。
- **热点投票**：屏幕上方一条（标题、段名、倒计时、进度条、三张卡：热点图标、名字、数字高亮的规则、投票人的席位色块与票数），不压暗、不挡构筑；
  热点图标是 15 张导入贴图 `T_icon_dm_*`（`SourceData/UI/Icons/icon_dm_*.png`，`LDUIIcons::DailyIcon` = `icon_` + `LDPacing::DailyId`，热点没有内容显示行，这是唯一映射），投票卡、开票结果条、比分条热点徽章（图标在全名前）与阶段标题卡的热点条都画它；贴图缺失时才回退到单字字形（投票卡的字形块、结果条与标题卡的金色字块），并记一次 `LD_UI_ICON_MISSING`。
  自己没投前 1/2/3（拿选项键）用来投票；在本人票面同步、拒绝或关票之前吞掉重复输入。可直接去构筑；投完回到构筑页，截止前从计时旁的入口点开改票。
- **战况**：平时只保留预警、离开/断连、与本人相关的非击杀提示和公开争夺事件（`LDHUD::ShowsInLiveFeed`）；战况展开时读取完整的近期公开事件。榜单逐行使用构筑的半透明玻璃材质，未见技能不补图标。
- **战斗 HUD**（PO 2026-12-12，操作条方案 C「原地加粗」，其余按战斗界面报告的推荐）：
  - 操作条版式不变：生命条 348×20，自己绿色（低血红），刻度按间距自适应（`LDHUDStyle::HealthTicks`：每 100 起，间距不到 6 px 升到 250 / 500 / 1000 / 2500，
    粗刻度每 1000、档位到 1000 后每 5000，头顶条共用）；同宽 9 px 橙色劲条画出每个已装技能的劲耗门槛线。
  - 84×84 技能槽一区一职（P3-A，`LDHUD::SlotFace`）：右下角始终是有效劲耗（劲不够时灰字，不用危险正红）；左上元素角与左下主构筑牌徽记不垫黑底；右上只写多段充能的剩余段数；
    中心只放一件事，严格按「具体受控红签（定身 / 沉默 / 缴械……）> 冷却秒数 > 未开格的 R1 / R2」，受控与冷却同时存在时秒数写在红签右侧、同一行（`LDHUD::SlotControlFontPx` 15 px）。
    槽面分区固定、互不重叠（`LDHUD::SlotFaceLayout`，80 px 槽面：元素角、充能角各 22 px，主牌徽记 36 px 贴左下，劲耗角宽到放下「差NN」，中间一条 30 px 中心带放冷却秒数
    `LDHUD::SlotCooldownFontPx` 26 px），任意状态组合都不叠字（测试 `Lockdown.Rules.HUDSlotFaceZones`；中心带可以压在主牌徽记上）。技能主图直角铺满方格，底色是主元素色的渐变，没有元素时是墨色底（`LDBroadcast::Ink`）；配成配方后换配方图标并加金边，
    各状态同一张图，只用冷却扇形、边框与适度压暗（受控 0.7、不可用 0.55）表示状态；主牌徽记没有导入贴图时左下角留空，不再在主图上压一个裸汉字。
    劲不够时整格按 `LDHUDStyle::SlotShortDim`（0.42）压暗，格内不再有横向回劲进度线和居中的「差N」黑底块；只有劲不够硬按被服务器拒绝时，格子抖动 0.5 s（`LDHUD::SlotRefusalShakeSeconds`），
    其间右下角闪「差N」，预输入金边照旧。
  - 状态行在操作条上方：32 px 图标，暗色扇形表示已用时间，上方写剩余秒数，右下角标写层数；顺序为控制、有害、有益、永久被动，一行 9 个，多了往上换行。
  - 连体婴（PO 2026-12-12）：被拴的两人都带公开状态「连体中」（`ELDDemoStatusId::Tethered`，有害色，到绳子解开的秒数），出现在状态行、头顶血条和目标卡；
    悬停写「和 某某 拴在一起」，本人状态行在该图标所在行末尾另写对方名字。绳子本身由 `ALDWorldViewRelay::PresentTetherRopes` 按公开的
    `FLDDailyView::Tethers` 在本机看得见的两具身体之间画（`ALDTetherRopeView`，三股麻绳的实例化圆柱，`LDTetherRope::Layout`）：松时按余绳下垂、
    粗且暗，最后 15% 绳长内拉直、变细、变亮；一端看不见就不画，不泄露位置。
    永久叠层（有实时计数的成长牌与「越杀越大」，`LDHUD::PassiveStackIcons`）同样带角标、不画计时。悬停写全名称、层数与数值、剩余时间、来源。
  - 颜色角色统一在 `LDHUDStyle`：自己绿、敌方选手红、野怪暗红（不加成长色框，按 2026-12-11 的威胁标识）、护盾青、劲橙；色觉辅助另有一套。
  - 头顶条 128×14、劲条 5 px，他人状态带环形计时和层数；施法者头顶一条读条（公开的起手时刻与前摇时长）替代施法名飘字。
  - 飘字只给与自己有关的：受到的红、造成的暖白全尺寸、暴击金色；持续伤害按目标（自己受到的按来源）0.6 秒滚动合并成一个数，
    归属读拥有者本人的回执（`FLDCombatCueFacts::PeriodicDealtIds` / `PeriodicTakenSources`），别人互打不飘；反应名按目标合并成「名 ×N」；
    免疫 / 抵抗是血条旁的标签；命中字只留破盾、暴击、终结。
    免疫 / 抵抗（`EventImmune` / `EventResisted`）带服务器侧来源（`FLDBodyCombatState::LastEventSource`，不上线）：有来源时只发给就是来源本人、或同一帧也看得见来源的观察者
    （`LDObservation::HidesBodyEvent`，在 `FLDObserverLedger::Sample` 比较状态版本之前剔除，剔除不推进版本）；无来源的照旧随身体可见。被控者本人始终从自己的回执看到。
  - 免控霸体的血条镀金框（P1-D，世界标签，不动冻结页面）：「急眼了」守护期或 ST-01 预算免控期内（公开 `CueFlags` 的 `ProtoAgencyGuard` / `ControlImmune`，
    `LDObservation::HoldsControlImmunity`；本人读 `OwnProtoFlags`），头顶血条外框换成更宽的金框加金色光晕（`LDWorldLabels::BarFrameOf`，优先于 Boss 框与目标框，
    `ImmuneFrameInk` / `ImmuneFrameGlow` / `ImmuneFrameWidth`）。身体上的琥珀外壳与脚下六边形底座见[特效手册](VFX.md)。
  - Phase 2E 构筑牌的本人提示（只读本人投影与本帧授权单位，不新增公开字段）：持「吨位碾压」时，头顶血条右侧给本人血量百分比高于其血量百分比的单位亮琥珀色「重锤」小标
    （`LDWorldLabels::PressesHealth`，与服务器同一条 `LDCombatSourceRules::HealthShareLeads`；只看授权血量，休整期不画）；「脑子转得快」命中后 3 s 优惠窗口内，
    另两个技能格沿边框绕两股青色电弧（`FLDCombatEntryView::QuickWitUntilMs` → `LDHUD::FActionView::bQuickWitArc`，画在冷却遮罩层上，不改操作条版式）；
    「手感火热」的瞄准预览加金色细刻线（`LDHUD::SweetSpotTicks`，与服务器 `InSweetSpot` 同一组比例）：方向弹道射程 65% 起每 60 cm 一道横刻线、地面投掷落点内圈 40% 金圈，
    自身范围技能默认按下即施放、不进入瞄准；开了「自施技能长按预览」时长按显示其作用圈并在其上画 70% 与 100% 两道金圈；锁定技能不画，打到背身时只有命中时的金色暴击提示。
  - 地面技能超射程预览（P1-B 拍板项 1，`ULDHUD::PaintWorldPreviews` 读 `LDOrderRules::GroundCastPlan` 与本机设置，与服务器订单同一规则）：锁射程时落点圈实心吸在
    射程圆周、射程圈朝鼠标 30° 弧段加粗、落点到鼠标一根虚线杆；精准布置技走近时落点圈跟到圈外鼠标处，改为琥珀虚线圈（`HudOverreachAmber`）并画脚下到落点的步行虚线；
    拖线墙与封条的按下点同样按此规则落点。快速施法秒按（没显示预览）松手后，落点闪 0.15 s 快印（走近时为琥珀虚线）。
    装了天女散花的地面技能，长按瞄准与快印同时画出全部落点圈（`ULDHUD::FanLandingsOf`，与服务器 `GroundFanSpots` 同一 `LDGroundFan`
    公式：总张角随投掷距离从 18° 张到扇形角，两侧落点各自退回合法地面、无处可落不画）；前摇期间各落点作为公开落点预警一并显示。
    轻前摇允许边走边放，释放时的落点、墙（Bag）与持续区域（Zone）都从受理那一刻的脚下（`FLDCombatAction::AcceptFootCm`）展开，与长按预览和锁定落点同一几何，不按走到的新脚点重算。
    这些射程环、落点圈、自施作用圈、锁定目标圈与方向通道由程序化瞄准后期 `M_LDAimTarget` 画出（`ALDAimDecalsActor`，PO 定稿的 B 版原型移植：圆形范围、扇形、精确准星、通道、射程环、施法者牵引线，主形状轮廓上立光幕与浮尘，投掷另有抛物线珠串与落点光柱；松键后本人前摇预警、飞行落点、所有扇形预警、本人站位圈与 Boss 金圈同样如此，见 [VFX](VFX.md) 瞄准指示贴花）：
    后期组件与站位圈贴花挂在本机独立的可见表现 Actor 上（控制器是隐藏 Actor，挂在它上面的组件永远不渲染），在世界 Tick 的 `TG_PostUpdateWork`（相机更新后、场景绘制前）
    由 `ULDHUD::CollectAimMarks` 取与屏幕线同一套几何同帧盖上，无标记时关闭后期、没用到的站位圈当帧隐藏，离开战斗、松键、取消或 HUD 销毁时全部隐藏；材质缺失或不渲染时退回屏幕线。
    超射程虚线杆、走近虚线与琥珀虚线圈仍是屏幕线；非瞄准的地面线（目标箭头、圈边预警、甜区刻线）用不带光晕的细线（`LDWorldIndicatorStyle::PlainLines`）。
    单位技能长按瞄准时，在快速施法这一刻会打到的单位脚下画锁定环（`ALDPlayerController::ResolveQuickCastUnit`：指针 64 px 内的单位，否则最近的普攻目标，与施放同一解析），射程内外分色。
    准星立在该单位上时（`ULDHUD::ShowsOwnLockOn`），旧的红色悬停 / 攻击扣环（`ALDPointerFeedback::FRing::Unit`）与身体四角红括号让位给准星，只留一种锁定语言；身体的悬停描边与最近攻击者的橙色括号保留。
    默认按下即施放的自施技能按下即在脚下显出真实作用圈（`ReadSelfImprint` 给出按下后的秒数）：0.075 s 张开，本人前摇在播期间一直保持（至少 0.2 s，等前摇回传），
    前摇结束后 `ULDHUD::SelfAreaFadeSeconds`（0.3 s）内淡出，让玩家看清这一下打到了哪里；只是表现，前摇与判定时长不变。
  - 瞄准圈只读服务器真值（P1-C 拍板项 2，`LDHUD::AimRadiiOf`）：落点圈（地面冲击，再加它留下的最大持续区域）、方向弹道的走廊半宽、快印半径与「手感火热」刻线
    都取本人所有者视图的 `FLDCombatEntryView::AreaRadiusCm` / `ZoneRadiusCm` / `ProjectileRadiusCm`（服务器 `ReleaseGeometryOf`：牌、战术专精、大块头有威慑、越杀越大都已在内），
    不再读静态技能行；本人身上的施法外观（`LDHUD::OwnCastView` 传入该技能的所有者视图）与别人看到的危险框（`ALDCombatDirector::PublicCastLook`）用同一组半径。
  - 交章圈边界（P1-C）：地面圈（`LDGroundRing::Lay`，交章点、F3 卸货口、地盘等共用）24 cm 宽光环改为向内铺设，外沿严格等于下发的权威半径（`TURF.DeliveryRadiusCm` 250 时
    中线约 238 cm，`ChordTransforms` / `OuterEdgeCm`，测试 `Lockdown.Rules.World.GroundRingInscribed`），发光粒子也落在光环中线（`BandCentreCm`）。
    本人扛着徽章站在终局交章圈里、或扛着黑箱站在 F3 卸货口里时（`LDHUD::RimTether`，只读公开圈与本人脚下，只给本人画），地面画一根从脚下到圈心的细能量线；
    离圈边不足 `HudRimWarnCm` 35 cm 时线变琥珀，面向本人的 60° 圈边弧段高频琥珀脉动；仍扛着却踏出圈的那一帧连线崩断（两截各自缩回并淡出 0.35 s，`FRimTetherWatch`），
    交章完成、掉章或阵亡不崩断。声音见[音频与手感](AUDIO_AND_FEEL.md)。
  - 操作条技能格（P1-B，画在冷却遮罩层上，不改操作条版式）：按键进了服务器预输入队列时边框呼吸金光、两段金色光带绕边旋转（`LDHUD::FSlotPrime`，
    收到同一请求的后续回执或 `PrimedSeconds` 后收起）；服务端拒收时槽内不写原因，亮红圈，`LDHUD::ShouldShakeSlotOnRefusal` 判定的玩法类拒绝抖动 `LDHUD::SlotRefusalShakeSeconds`（取消、空槽与协议类拒绝不抖），闷阻音见[音频与手感](AUDIO_AND_FEEL.md)。
  - 战斗中（5 秒内有过战斗事件）个人通道只放拒绝、里程碑、按键反馈与卡牌触发，得到类和首局提示等脱战后合成一行；事件流里自己的名字写橙色。
  - 脚下的圈只在瞄准时出现（2026-12-19 拍板，对标 LoL）：长按技能键预览或按 A 攻击移动待命时才画对应的技能范围、甜区与普攻射程圈；平时走位、靠近营地怪或选手都不自动冒圈。
    结算或回房间时，战况板与其全屏模糊遮罩、操作条上方的状态图标行随战斗表现一起立刻收起（`ULDHUD::LeaveCombatPresentation`，菜单遮盖同样收起战况板与遮罩）。
    小地图 280 px，自己白圈加大箭头，对手是带描边的席位色圆点。
    按住 `V`（可改键）在屏幕中央放大（`ULDBigMap`），显示地名和争夺点倒计时；看得见的敌人离开视野后在最后位置留下席位色残影，3 秒淡出，看着倒下的不留（`LDSightMemory`，只用本机见过的位置）。
  - 比分条热点写全名；倒地席位写复活秒数，复活时刻是公开信息（`FLDPublicMatchView::Respawns`）。排行榜不透明底板加 40% 压暗，喷漆与徽章终局才画，
    看不到的信息留空，自己一行带橙色引线与「（你）」。
- **进场片花**（`ULDUIRoot::RefreshBumper`）：进房间世界、开局（`Starting`，或从 `Lobby` 直接进入野外）到本机投影到达、结算回房间（`Resetting`）与房间停止时盖在世界上，至少停留 1.2 秒后 0.5 秒带斜带划出（界面计时，HUD 动效第三批）。片花显示期间（含淡出）局内 HUD 与头顶标签都不画（`LDHUD::MenuCover`），免得 HUD 画在它上面。对局故障（`Faulted`）停下的房间不会自己往下走：片花在原因一句下面给一个主按钮「回主菜单」（直接离开，不再确认），只有这时片花接收指针；本机座位显示「已连接」而不是「载入中」。
  席位状态只写服务器真有的事实：本机「载入中 / 就绪」、其他真人「已连接」、AI「就绪」，不画逐人载入进度，不轮播教学。
- **研究工作台**（`ULDDevTestPanel`）：固定六页、零滚动，常驻无限技能、补满与重置冷却；整局与 AI 控件只向房主启用。
  构筑草稿与本人投影分离，读取和提交均经本人权威回执；预设文件不包含事务身份。遥测只在该页打开时每秒请求本人样本，不读取服务器隐藏状态。
  入口、预设范围与统计限制见[开发指南](../DEVELOPMENT.md#运行与联机)。
- **构筑与终局演出**（Phase 2 体验批次，纯表现，不改规则与布局）：
  - 配方首秀（S3，`LDHUDNext::FRecipeDebuts`）：某槽本局新凑成配方后首次命中敌人，头顶滑出 0.7 s 黑底金边斜体铭牌，每个配方每局一次；成方技能的瞄准环外沿叠细金脉冲；它实际铺下的技能区域外沿也叠细金呼吸边，所有观察者可见（观察 schema 49 的公开位 `FLDObservedProjectileView::bRecipe`，只出现在区域外观上）。
  - 连锁徽章（S4，`LDHUDNext::FChainBadge`）：本人连锁达到 4 步及以上时操作条右上画斜切「N 连反应」，步数跳升时弹跳并升调，颜色取这条连锁最后一个带元素的步骤（`LDHudNext::ChainEndElement`：碎冰 / 冻结 / 冻伤冰、超载 / 导电电、融化 / 沼气火、雾水、发酵 / 腐蚀腐）；刷新本机连锁图鉴纪录时盖「★ 新收录」。
  - 赛点与读条（A1）：赛点持章者的脊线席位牌改为流动金红描边，闸机与加速带呼吸加快；`TURF.DeliverKillAdvanceSec` 推条时闸机爆金环（`LDObjectiveProps::GateGlow`），读条最后 1 秒叠渐快上扬紧迫音（`LDHUDNext::DeliverUrgeBeat`）。
  - 决胜封条（A2，`ULDResultReport::SealOf`）：分出冠军后结算横幅前先压暗四角，砸下 0.45 s 金底黑字斜封条，交章决胜写「绝杀交章 · 定局！」，超时写「终局落定！」；封条期间冠军镜头沿击杀推近的曲线再推近最多 12% 后回落（`LDCameraMotion::SealArmFactor`）。
  - 背负物（A3，`LDObjectiveProps::CarryJostle`/`CarriedGlow`）：背章/背箱随移速颠簸；徽章过热时自发光转赤红并微颤；被掏兜叠层时背章歪晃一次并迸金点（只在攻击者本机可见）。
- **拿牌、复盘与街区活体**（Phase 2 体验批次 3，纯表现，冻结构筑页只改 `OnPaint`/`RenderTransform`）：
  - 拿牌飞槽（A4，`LDHudNext::FInstallWatch`/`InstallSlotOf`）：本人新装或换槽的牌从所选候选牌的左 / 中 / 右卡位（以面板中心为准，面板已关则屏幕中心；`LDHudNext::SlotFlightOrigin`）飞一颗光球 0.24 s 落入对应 `Q/W/E/D/体` 槽，光球取装入的元素色，否则取牌的属性色，再否则金色（`PickInk`）；落槽弹跳并扫光。
  - 重随翻切（A5，`LDWorkshop`）：候选卡刷新时 160 ms 错峰横向翻转；翻出能直接凑成配方的牌时扫金光并响泛音（按 `Radar.Completes` 判断）。
  - 档位觉醒（A6，`LDHudNext::RisenTiers`）：本人五维升档时胸前迸代表色光环，生命/劲条扫同色光，状态栏新档位图标回落并外框爆闪。
  - 街具（B1，`ALDBreakableProp`）：受击未碎时无碰撞副本模型做 140 ms 阻尼侧倾（±3.5°）；引爆前最后 0.65 s 地面危险圈橙黄频闪。
  - 声呐涟漪（B2）：迷雾外持章/背箱者的脉冲到达时，朝脉冲源方向扫一道 0.45 s 金色波前弧；只在脉冲时刻，本人携带时不画。
  - Boss 与贩子（B3，`LDWorldLabels::BossPulse`/`GreetPeddler`）：画饼老板存活时脚下暗金双圈脉冲；本人进入二手贩子 6 m（离开 7.2 m 才复位）时铭牌弹一下并扫绿光。
  - 死因透视（B4，`FLDDeathRecapView::Builds`）：服务器为回放窗口内每个选手攻击者记下其造成伤害最多的技能（`LDDamageRecap::MainSkills`，最多 6 位）当时的配方与构筑牌；悬停任一带构筑的攻击者行（或致命构筑行；致命者无自身构筑时显示致命构筑）弹出浮窗：★ 与斜体金字配方名，再逐张画 22 px 卡牌图标与牌名（无图标只写名字）。
  - 构筑蓝图（B5，`ULDBlueprintPanel`/`LDBuildPin::PinLanes`）：蓝图改为牌面槽位、连线与金章；「钉为下局路标」时金印「已钉路标」砸落（`PinStampScale`）；连锁图鉴每条已发现连锁在文字下画一排步骤色块（元素色、击杀红、牌步灰，`LDHudNext::ChainStepInk`），块间以箭头相连。
  - 房间与结算（B6）：席位切换准备时斜切闩锁合拢并扫光；结算左下 `Q/W/E/普他` 实伤 0.55 s 滚动涨条，输出第一的槽亮金边。
- **动效参数表**（`LDMotionTokens`，PO 2026-12-19）：界面动效共用的时长、错峰与缩放按角色命名集中在 `Source/Lockdown/Public/UI/LDMotionTokens.h`，各处同义常量绑定到它（`LDHUDStyle::Motion*`、`LDBroadcast::SlideIn`/`NumberRoll`、`LDBumper`、`LDHudFx`、`LDHudNext`、`LDWorldLabels`、`LDResultReport` 封条、`LDHudBeats` 与 `LDFx`/`LDMotion` 的缺省参数）；只出现一次的值留在原处。

  | 角色 | 值 | 用途 |
  | --- | --- | --- |
  | `Flash` | 0.06 s | 节拍白闪 |
  | `Hover` / `Snap` / `Leave` | 0.08 / 0.10 / 0.11 s | 指针落定、硬切换、收起 |
  | `Flick` | 0.12 s | 切开、按压、格子点亮 |
  | `Enter` | 0.16 s | 滑入、短退场 |
  | `Knock` | 0.20 s | 敲击与弹回 |
  | `Land` | 0.22 s | `Arrive`/`Settle` 落位、缺省脉冲 |
  | `Flip` | 0.24 s | 翻牌、短飞行 |
  | `Settle` | 0.26 s | 标签在两种布局间过渡 |
  | `Roll` | 0.30 s | 数字滚动、砸章 |
  | `Sheen` | 0.34 s | 扫光 |
  | `Burst` | 0.36 s | 碎片与外扩环 |
  | `Ring` | 0.42 s | 外框 `Burst` 光圈 |
  | `Wave` | 0.45 s | 波前、解冻、封条、溢出飞行 |
  | `Glide` | 0.52 s | 长距离回飞 |
  | `Moment` | 0.70 s | 命名时刻 |
  | `Hold` | 0.90 s | 停留后淡出的光 |
  | `StaggerStep` / `StaggerSlot` | 0.045 / 0.06 s | 人群与光点错峰 / 槽位与延迟灌条 |
  | `PopScale` / `BurstScale` | 1.2 / 1.4 | `LDMotion::Pop` / `LDFx::Burst` 缺省 |
  | `StampScale` / `SettleBig` / `PortraitPop` | 1.16 / 1.35 / 1.12 | 砸章、比分牌回落、头像弹起 |
- **HUD 动效第三批（加强档，PO 2026-12-19）**：十项全部取加强档，纯表现，不改玩法、网络与布局点击；每个起点都是服务器已确认的读模型变化（`LDHudBeats`），首个样本只建基线，不预测。镜头晃动关闭时不做镜头动作，减弱特效时光圈与碎片按特效倍率缩。
  - 比分条章数签（01）：左上席位条只在终局显示（野外保持 12-15 去噪后的比分条，不画八个席位头像；位置沿用旧席位牌 X=31+40i、Y=86、34×26），每张席位牌下挂 15 px 章数签，席位按章数从高到低排列（同分按席位序，`LDHudBeats::RankSeats`）。章数变化时数字以 `Arrive` 过冲滚入、牌面从 1.35 回落并打席位色 `Burst`；名次互换时上升者抬起 14 px 带残影越过对方、落位回弹，被越过者下沉变暗；唯一领先者（`LeaderOf`，同分无人领先）的章数签是金色：旧领先者的金被 `Cut` 切走，新领先者金色灌入并扫两道 `Sheen`。脊线小 ◆ 因此撤下（见上）。
  - 换手（02）：同一枚徽章换了持有人才演（`FEmblemWatch`：抢夺、拾取、掉落；交章与新徽章不演）。服务器的抢夺是先掉后捡：掉地立即开播（不延迟）；0.3 s 内同一枚徽章被人捡起时，正在播的掉地切成一次易手（`bFromDrop`），下落的持章标改为飞向新席位，掉地提示与地面脉冲随即停止，最多露出开头一两帧。左上席位条的金色持章标从旧席位抬起、带残影飞到新席位落地爆金；脊线旧席位牌裂开两道叉纹、变灰、分两半翻落并迸碎片，新牌落入并扫光。本人被抢时屏幕边缘红色心跳双脉冲（0.75 s），脊线描红并横抖 3 px；掉落时持章标翻转落地迸金片与金环，脊线目标字滚到「捡章」。
  - 营地奖励（03）：营地结算（经验到账且不是击杀）时，从刚消失或归零的最近营地怪处飞出 8 颗（经验 ≥ 400 的精英 / 远古营地 13 颗）带拖尾的光点，错峰 45 ms 先升起再弧线飞进等级条，飞行中经验槽呼吸，每颗落地小爆、等级条随之涨，最后一道扫光并让等级数字弹一下；跨级时接原有升级翻牌（推迟到最后一颗落地）。普通营地的劲来自稍后拾取的清营光球，不在奖励时刻到账，只有奖励后 0.25 s 内劲真涨了才另飞 5 颗到劲条。
  - 喷漆冰封（04）：本人被「画地」停表时，喷漆条不再画红色斜纹，改为冰壳：底色转霜灰、裂纹分三拍（0 / 0.1 / 0.2 s）长全、前端霜花呼吸；解冻时冰壳四处迸碎、冷色光圈与白色扫光。地盘档位线来自数据（`FTurfBarView::Floors`），越过一档时该刻度敲一下并迸金片，已保住的一段下方留一道金线（`KeptFloor`）。
  - 开票揭晓（05）：投票结束后投票带多停 1.1 s：胜出卡从 1.16 砸下带回弹（`StampScale`），四角括号锁紧，双层 `Burst`，票数条灌金；落选卡被 `Cut` 切开、带 1.2° 倾斜下坠 44 px 并淡出。之后胜出图标带 3 帧残影飞向比分条热点徽章，徽章擦入并 `Burst`、闪金。
  - 进场片花（06）：淡出 0.3 → 0.5 s；三条 12° 斜带加一条 160 px 前导带（橙带里有一道光跑过），片花画面从 1.04 推到 1，标题与赛制两行错峰从左滑入；片花划开时镜头从近 1.05 倍 0.7 s 回到常距（`LDCameraMotion::EntryArmFactor`），片花揭开终局野外时 8 张席位牌从片花阵容弧线飞进左上席位条并打席位色 `Burst`（其他时候没有席位条，不飞、不找替代目标），HUD 各块错峰滑入，顶栏扫一道光。
  - 倒计时（07）：阶段钟最后 10 秒逐秒翻牌（只翻变化的那位，上半页折下带阴影），最后 3 秒翻牌加重（1.2 回弹）、双层红色 `Burst`、白闪并让比分条节拍条闪一下，归零扫光。交章读条的秒数由白转金（不转红），最后 1 秒与 `DeliverUrgeBeat` 同拍：读条从 3 px 加粗到 6 px，每拍一道刻痕，交成时 `Burst` + `Sheen`。不加新音效。
  - 头顶标签（08）：单位进入视野时标签自下 22 px 浮起并淡入，以 `LDHudFx::Arrive` 轻微过冲落位，血条延迟 60 ms 后 0.26 s 从空灌到当前值；离开视野（非被击杀）时血条在最后位置下沉 14 px、缩到 0.92 并淡出（0.26 s，`LDWorldLabels::LabelLeave`）。人群折叠与展开 0.26 s 缓入缓出（`LDWorldLabels::FLabelFold`），按与本人和焦点的距离每个错后 45 ms（`FoldRanks`）：血条在原尺寸与窄条之间过渡，等级六边形缩没、席位菱形从中心长出并打一圈细的营地血色光圈，次要状态图标缩向血条淡出；展开反向。焦点层与新出现的标签直接到位，减弱战斗特效时不画光圈；布局、推挤与点击仍按落定位置。
  - 满级溢出（09）：满级后再得属性点（同一样本没有升级，`FOverflowWatch`）时，等级徽章转橙，两圈光环向中心收拢并迸 6 道线，挂黑字橙底「+1 属性点」签，一枚旋转带拖尾的 ◆ 飞进工坊属性点角标并双层爆闪、扫光。
  - 复活回场（10）：只认本人已确认的 `OwnerState` 由 Dead 变 Alive（`LDCameraMotion::FRespawnWatch`，不预测）。回色由后处理材质 `M_RespawnSweep`（编辑器代码生成，`ImportDemoArt.ps1 -Mode ImportPostProcess`）完成：阵亡时全屏去色（保留 45% 饱和），复活后从身体屏幕位置向外以圆扩散，60 ms 起 0.60 s easeOutQuad 到屏幕对角，羽化 260 px，前沿一圈 28% 提亮并在末段淡去；空闲时材质移出混合列表，不占全屏 pass，缺资产时回退到相机整屏饱和度。镜头从高 25% 落回并带少量前移，0.75 s easeOutCubic，前 0.3 s 轻微运动模糊；关闭镜头晃动时不落不糊，减弱特效时幅度 ×0.45。HUD 同时：脚下暖色光晕与选中圈 `Burst`，头像弹到 1.12，血条 9 格逐格（50 ms）先白后绿点亮到复活时的血量，技能槽每个错后 60 ms 由暗转亮并扫光。
  - 冲刺充能（11）：D 槽面顶的数字小签换成一条墨色斜切唇条，每格一段斜切小段（多格的 Q/W/E 同样适用）。就绪段为 QuickWit 青色，上亮下暗；正在充的那段按服务器 `ReadyAtMs` 与 `LDCombatSourceRules::ChargesReady`（与扣费同一公式）从左往右长，渐变填充尾暗头亮，前沿发光，最后 20% 越来越亮（`LDHudBeats::RefillHeat`）。只有服务器下发更晚的 `ReadyAtMs` 才算花掉（`FChargeWatch`，按键当帧不预播，新命首样本只建基线）：该段先白边再 0.12 s 收空，7 根青色碎片飞出下落，槽内图标下顿 5 px、0.2 s 回位，整面白压 0.12 s。回来时该段 0.24 s 由白落回青并带过冲弹出（`BackPop`），青框与白框两道 `Burst` 错开 80 ms，整面扫一道青色 `Sheen`、外框青色 `Burst` 1.2，指针左侧对应那段弧加粗到 4.5 px、0.3 s 由白转青；全部回满时白色 `Sheen` 沿唇条扫一次（0.36 s）。D 的取消胶囊出现时占住这条位置，唇条让开，胶囊结束后回来。原有 0→1 就绪闪、冷却遮罩与秒数不变。减弱特效时不出碎片、图标下顿与白压。
  - 本人助攻（12）：公开 `KillFeed.Notices` 新增一条、且 `Assisters` 含本人时（`LDHudBeats::FAssistWatch`，每局首样本只建基线），和 K.O. 同一个中央队列（不并播，被标题卡打断后重排），出一块小一档的助攻牌：高 46（K.O. 60）、宽 172，字牌用亚麻白（`LDBroadcast::Linen`），总长 1.3 s。擦开时前沿一道白 `Cut`，0.12 s 同色 `Burst`(1.12)，牌下一道只有牌宽的细线 0.24 s 划过、0.2 s 收；「助攻」字牌扫一道白 `Sheen`，被击杀者席位牌压暗、红色斜划，划到头迸 6 根红色碎片，名字落在下方墨唇。付款行只取同一时段本人真实的流量与属性点涨幅（升级自带的点数除外；通知后 1 s 内到账，或通知前 0.5 s 内已到账），涨幅没到之前只写「+ 流量」，不按配置推算；到账后数字从 0 滚到实际值（0.34 s），由白转金，到位从 1.25 回落。之后 4 颗带 6 节拖尾的紫色光点飞进等级条，等级条随之分段上涨，每颗落点 `Cut`，末颗紫框 `Burst` 并扫紫色 `Sheen`；每个属性点一颗橙点（至多 3 颗）带拖尾飞进工坊属性点角标，落地时角标从 1.45 回弹并白框爆闪，末颗后白色 `Sheen`。这部分点数不再从角色身上飞「+N 属性点」，这份流量也不再按营地奖励飞光点（同一份收入不演两遍）。被击杀者是公开热搜对象、且实际到账点数多于普通助攻时为终结悬赏助攻：字牌与细线改金色，付款行写实际到账的点数。退场改为从左往右斜切收掉（0.18 s），不淡出。减弱特效时不出碎片与拖尾。不加任何终结播报。
  - 小地图换手（13）：徽章节拍只认公开 `FLDEmblemView` 经 `FEmblemWatch` 确认的换手（`LDMinimapBeats::FEmblemBeat`），首样本只建基线，交章与到期不演；画出的每个点都是公开声呐点，持章人在视野外时不画圆点和路线，两点之间什么也不滑。持章菱框改为席位色（2 px 席位色压 4 px 墨衬，金芯不变）。易手时旧菱框在原声呐点四边各自外移 6 px、微转、300 ms 淡出，旧金芯随之缩小淡出；新点 0–90 ms 白芯一闪，0–420 ms 一圈 6→30 px 席位色细环外扩，220–480 ms 菱框自顶顺时针描出并带白光描线头，480–860 ms 菱形 Burst 1→1.7 淡出，金芯 Settle(1.5→1)，倒数环 260–520 ms 顺时针重新长满；同一套 2.4 s 金色收拢提示（`LDMinimapPing`）推迟 160 ms 在新点起播，本人被抢时改红，且本人白圈按 `LDFx::Heartbeat` 双跳 750 ms 红、小地图边框实况红 520 ms 淡出并横抖 2 px 240 ms（镜头晃动关闭时不抖）。掉地时收拢提示立即在落点起播，金芯 0–120 ms 抬起到 1.3、120–380 ms `Arrive` 过冲落回，落地一圈 6→24 px 金色细环 480 ms；提示播完后地上的章改为两圈错开半拍、周期 1.8 s、7→22 px 的慢地面脉冲，芯下金色柔光同周期在 25%↔40% 间呼吸，取代 1.2 Hz 闪圈；有人捡起当帧停，捡起不提示。0.3 s 内被捡起的掉地当帧切成易手：掉地提示撤回，旧标记从掉地那一刻继续消散。按住 V 的大地图读 HUD 小地图那份节拍与提示，打开时不补放。减弱特效时去掉白芯、外扩环、描线白头、菱形爆开、柔光与第二圈脉冲。

## 检查入口

- 截图：`Scripts/CaptureUICoverage.ps1 -Pages <前缀>`（探针 `LDUICoverageProbe`），`-AllSizes` 加拍 1280×720 与 125% 字号。
  显式指定 `Match_VoteInput` 时检查首票、连按和改票后待领批次未变；指定 `Match_FinalDeath` 检查第五复活点；指定 `Match_ResultsMoment` 时在短暂的胜者画面只拍 1080p 两档字号。
  工作台前缀为 `Match_Research`，同时检查真实客户端的本人采样与房主权限拒绝。
- 界面计时：`RunPerfBudget.ps1 -Match -Trace` 后导出 GameThread 计时表，计时点前缀 `LDHUD`、`LDWorkshop_`、`LDWorldLabels_`、`LDMinimap_`。
- Vision 场景只测可见性：房主开 DEV 测试，三名真人开和平模式。
