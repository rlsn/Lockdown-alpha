# 视野与界面手册

本页记录服务器视野授权、迷雾距离场渲染、头顶世界标签、小地图、局内无滚动 HUD、构筑工坊、蓝图查看、设置面板与音频管线（`LDVisionDirector`、`LDWorldViewRelay`、`LDFogDistanceField`、`LDWorldLabels`、`LDMinimap`、`LDUIRoot`、`LDHUD*`、`LDWorkshop`、`LDChoicesPanel`、`LDAudio*`）。

## 服务器视野授权与迷雾表现

- **权威视线与复制隔离（`LDVisionDirector` / `LDWorldViewRelay`）**：
  - 参战身体对隐藏观察者关闭引擎自动网络相关性，客户端绝不持有视野外敌方参赛者或野怪的实时坐标/血量/状态。
  - 服务器对每位观察者在 `VISION.RadiusCm`（`1120 cm`，停电日 `840 cm`）基础范围内，以脚点高差平滑调整水平半径（`75%–125%`），用 `120 cm` 虚拟眼高检查目标脚下地面和实物遮挡。短暂遮挡有 `0.3 s` 宽限，超出有效半径立即失视；仅向本人连接下发授权帧 `FLDWorldView`（含可见单位快照、可见弹道/战术地面实体/清营回复球/预警及 `512 × 320` 方格覆盖位图 `CurrentBits`）。`CurrentBits` 只用于显示（PK 观战与队友视野合并、弹道收尾特效），不授权单位或弹道：观察者与 PK 队友移动时，各自的覆盖最多每 `0.25 s`（`FLDObserverCoverage::MovingRefreshSeconds`）重扫一次，且一次采样内所有观察者合计最多 2 次移动重扫（MovingRescansPerSample，余下的顺延到下一次采样，避免台风同时推动所有人时集中在一帧）；首次采样、换命与世界版本变化立即重扫。清营回复球及《甩你一鞋》落点拖鞋、《警戒封条》双端地面光带、《疯狗乱拳》穿透拳风与《反应装甲》破片迸射全部经 `FLDWorldView` 视野裁剪后渲染，脱离视野或拾取/到期立即销毁。Relay 在世界销毁/关停时由 `IsShuttingDown()` 拦截迟到 RPC。单位技能（目标形式为单位的已学技能）在前摇中锁定某位参赛者时，只有被锁定者本人的帧带 `IncomingLocks`（施法者句柄、剩余前摇、技能），且只在施法者已出现在该帧 `Units` 中时下发；施法者不可见就不提示（C-12）。本人头顶显示红色菱形与指向施法者的短线。可见单位的 `CueFlags` 带两个公开位：`CommitWindup`（当前动作是带承诺起手的前摇，即分支起手被延长的技能形态，或 S17 2B 加重的强化普攻，释放即消失；C-09）观察者看到常规起手预警外再加一圈橙色地面环（最小表现，正式美术待视觉团队）；`ProtoAgencyGuard`（只在服务器开启 `-LDProtoAgency` 时出现，参赛者处于急眼守护期），本人对应帧字段 `OwnProtoFlags`，头顶显示开发用文字“急眼了”。
- **迷雾后处理（`LDFogDistanceField` / `MI_FogMist`）**：本机用自己的存活脚点和当前关卡原生碰撞计算同边界方格覆盖，分帧采样并在完整计算后更新地面雾层和小地图。PK 的额外观察范围使用服务器授权。距离场驱动 `MI_FogMist` 的边缘和世界坐标噪声；单位、选中和弹道权限基于服务器观察帧。显示值向新距离场缓动时，只重算并上传仍在变化的那块矩形（`LDFogDistanceField::Difference` / `Blend`），不是整张 `512 × 320` 纹理。
- **头顶血条、遮挡剪影与受击反馈（`LDWorldLabels`）**：
  - **LoL 式分段缓冲血条**：每 `250 HP` 一小格、每 `1000 HP` 加粗黑刻线（直观体现肉度），护盾层以银白段拼接在当前血量右侧，扣血带白色受击滞后缓冲层（`AdvanceBarTrail`，精确按超出保持期的时间衰减，帧率无关），并配状态胶囊徽章（如 `破防×3`、`灼烧×5`、硬控外圈倒计时）。
  - **墙后半透剪影与悬停描边**：对当前 `FLDWorldView` 已授权可见但胸部被静态场景遮挡的本方/敌方参赛者（`70 ms` 节流射线，穿透 Pawn 与可移动组件追踪静态墙），绘制 `25%` 不透明度胶囊剪影（本方 `#7DD3FC`、敌方 `#F87171`）；鼠标悬停可见敌方时叠加 `1.5 px` `#FF4D4F` 锁定支架。

- **场景遮挡淡化（`LDPropFade`）**：带 `LDFadeable` 的可见组件，其材质均支持 `LDFade` 时可按本机镜头和已获授权的身体淡化。普通不支持淡化的组件保留原始显示和投影。
- **篮球手（`ULDBasketballAnimInstance`）**：本人、可见代理和倒地副本共用 `ULDBasketballMotionSet`。运球从最终掌心到地面反弹，急转归正姿势后混合，单手普攻和双手技能对齐已有出手时序。动作导入使用 `ImportDemoArt.ps1 -Mode ImportBasketball`，由 `Lockdown.Rules.Art.BasketballRuntime` 验证。

## UI 只读模型

所有局内界面严格遵守**零滚动视图（No ScrollView）**原则（仅主菜单、Lobby、局内菜单、设置页、构筑蓝图查看与 DEV 测试面板属于非局内界面可滚动）；全部文本走 `SourceData/UI/ui_fonts.json` 导入的思源黑体（`FF_Regular/Bold/Heavy`），局内数字、键位与计时用同一复合字体中的 `FF_Figure`（Roboto Bold Condensed Italic，Apache 2.0，缺字回落 Heavy）；战斗色令牌在 `LDHUDStyle.h`，直播风格表现令牌在 `LDBroadcastStyle.h`。

| 区域 / 面板 | 真实实现行为与数据来源 |
| --- | --- |
| **底部操作条（`ULDHUD`，直播风格）** | 席位号块（席位色 + 号码，其下三格普攻连招段位）、等级与经验条（悬停看数值）、生命大数字与分段条（每 `250 HP` 一格，满血池过高时每 `1000 HP`；白色受击拖尾、护盾续接；低血转红，色盲模式转金）、劲条；`Q/W/E` 主动槽（元素角标、冷却遮罩与秒数、缺劲提示、硬控/禁用角标 `定身/沉默/眩晕/嘲讽/击退/缴械/禁`）与 `D` 冲刺槽，槽下键位色带（可用白、冷却/受限暗、被拒红）。条带与数字由 `LDBroadcastPaint` 绘制，样式令牌取自 `LDBroadcastStyle.h`，数字用 `FF_Figure`（Roboto Bold Condensed Italic）。`ULDStatBar` 不在条上：它是加点的提交队列（HUD 每帧 `Pump`）。操作条右侧是构筑页收起态的一枚条（未分配点数与属性键、攒下的牌包数），属性键展开它上方的五维行；野外没有构筑入口。与操作条、比分条、目标卡、小地图相交的头顶标签不绘制。 |
| **比分条、事件流与头顶标签** | 左上比分条由 `LDHUD::ScoreBug`/`SeatPlates` 生成，只用公开信息（名单、涂鸦持有者、热搜、事件流窗口内的公开击杀通知）。右上事件流由 `PaintFeed` 绘制，击杀行来自 `FEventLine` 的席位与名字（通知不含技能，中间格只表示击杀来源类别）。头顶标签为席位号牌 + 分段条：本人橙色、他人白色、当前目标或悬停者转红并显示名字。 |
| **动态技能说明弹层（`EvaluateLiveSkillTooltip`）** | 悬停 `Q/W/E` 实时结合本人当前等级 $G(L)$、额外 AD、AP、双系数与自适应主属性（`BonusAD*1.4 >= AP` 自动切换物理/魔法配色与数值）算出下一击真实伤害/护盾；按住 **`Alt`** 展开完整公式拆解（基础成长 + 系数加成 + 镶嵌构筑牌乘区）。 |
| **构筑页（`ULDWorkshop`、`LDBuildRingModel`、`LDRingPaint`）** | PO 批准的双翼表格（issue #406，`Artifacts/Audits/LowLoadUI/review-approved.html`），规则见 [App Spec §7](../APP_SPEC.md#7-游戏界面与反馈)。读模型 `LDBuildRing::Build` 给出每行技能（`LDHUD::CraftedName`、`CraftDescription` 的劲耗与冷却、`LDSkillCraft::Castable`、未解锁槽的解锁休息、本次休息解锁的「新」）、批次（头批 `FLDProgressionView::CardOffer` 加 `BankedOffers`，来源由 `BatchSource` 按等级或来源命名）、牌库、五维行与商店；每张牌的推荐位置是 `LDProgression::DefaultCardTarget`。行预览与悬停说明卡取 `LDHUD::CraftPreview`（装不上的原因原样写出），投送条取 `LDHUD::DeliveryPicker`。暂存与展开只是本页的显示顺序（`Stashed`、`Folded`），不发命令；选牌、只领取与重抽经 `ULDChoicesPanel::PickCard/PickCardOn/RerollCards` 指名批次，装卸经 `ULDComponentStorage`，加点经 `ULDStatBar`。收起态只画操作条右侧的一枚条与属性键展开的五维行。布局由 `ComputeLayout` 按 1080 设计像素与字号算出，`LayoutProblems()` 报告出屏、重叠、压到操作条与说明卡遮挡。 |
| **战术计分板（长按 `Tab`）与目标卡** | 长按 `Tab` 每名参赛者一行（最多 8 行）：席位号牌（席位色 + 号码）、热搜皇冠、最后目击等级、主旗杆实时涂鸦守护进度条、K/D/A、已目击暴露的 `Q/W/E` 图标及终局揭示的改装。顶部目标卡在目标刚失视野时保留 `2.5 s`、`55%` 透明度的最后快照，超期清空。 |
| **战术小地图（`ULDMinimap`）** | 底图采样 `SCS_BaseColor` 真实地形并压暗（直播风格黑底），叠加**高墙白色实线轮廓（`#F2F2F2`）、矮墙半透色块与灰色线（`#9AA0A8`，挡人但透视野/远程弹道）及实时场景坡道上坡箭头（`#E2C986`）**，其上覆盖实时迷雾层、公开事件图标（旗杆、空投、外卖柜、小迷你旗、擂台、标记营地、热搜模糊圆）与当前可见单位（绝不显示迷雾内其他玩家）；白色镜头视锥框与 `Z = OwnFootZ` 平面求交，消除高度偏置。 |
| **死亡承伤回放（`DamageRecap`）** | 死亡等待期间右侧展示致死前窗口内按攻击者与来源聚合的物理/魔法/真实承伤占比及元素反应规则链。 |

### 构筑页与其下界面的点击

`ULDWorkshop` 铺满整个 HUD 并叠在操作条之上。它只在有东西可按时接收指针（指针下有页面的部件，或手里拿着一张牌等一次落点）；其余位置对指针透明，点击照常进入世界或落到它下面的界面。牌库的牌、技能行上的牌与批次里的牌都可以拖：按住移动 8 px 起拖，指针下跟着倾斜的牌，能放的行描白、不能放的行变暗，落点行预览装上后的数字；批次的牌放到 `Q/W/E` 行走 `PickCardOn`，放到本体行走普通选牌，牌库的牌放到行上走 `DropOn`，技能行上拖下来放到页外退回牌库。`1/2/3` 与 `Alt+1/2/3` 由 HUD 交给 `Workshop->HandleKey`，只在页面打开时生效。页面淡入不超过 `160 ms`，收起立即生效。

### 白板技能的界面

白板技能的名称由 `LDHUD::CraftedName` 给出：装的牌凑成一个配方（`LDSkillCraft::MatchRecipe`）时写配方名，否则写投送方式名 +「·」+ 主构筑牌名（如「投掷·烈焰」），主构筑牌是装得份数最多的一张，份数相同取原生编号最小的（`LDCastLook::MainCard`），没装构筑牌只写投送方式；`Q/W/E` 弹层标题、构筑页技能行的说明卡、装牌预览的槽位行都用它，伤害来源行不知道对方装了什么，只写投送方式；只有死亡回放的最后一行「致命 · 技能 · 各构筑牌」写出致命一击的完整组合（服务器在致命命中时冻结击杀者该技能装的构筑牌，`FLDDeathRecapView::FatalCards`，只发给死者本人，占回放行数上限内的一行）。白板技能（[白板技能合成](COMBAT_AND_GROWTH.md)）的说明由 `LDHUD::CraftDescription` 从投送白板和已装构筑牌生成，不按具体技能 id 写死：第一行是投送方式（`TargetLine`），其后最多四行——这一击的伤害（一个伤害包，自适应按额外攻击与法强定类型）与落点/自身范围；挂在命中上的元素、层数、控制、位移（拉近取代击退，后撤）与得劲/夺劲；落到施法者身上的护盾、治疗、解除减速与这次释放造出的区域（半径、时长、跳数、每跳伤害、减速、灼烧、湿）、书包墙、陷阱；劲耗·冷却·前摇；没有专门数字的效果用通用效果行（`LDHUD::EffectLine`），不丢弃；最后一行列出已装构筑牌，同一张牌的多份写成「名称 ×N」。操作条 `Q/W/E` 悬停、构筑页技能行的说明卡都用它；操作条弹层的冷却与劲耗取服务器条目视图（含其他牌的改装、急速与下限）。技能没有等级与升阶。`Q/W/E` 槽的图标由已有图标组合（`LDHUD::ComposedIcon`）：底图是配方的或投送方式的（图未到时用同投送方式的现有技能图占位：投掷 `icon_active_calculus_drop`、方向 `icon_active_snark_bolt`、锁定 `icon_active_elbow`、自身 `icon_active_brace`，`LDHUD::DeliveryPlaceholderIcon`），左下角是主构筑牌的徽记（图未到时写牌名首字），左上角是主元素角标（主构筑牌自己的元素，没有时取最小的元素；`LDHUD::SlotElement`）。

投送方式（`LDHUD::DeliveryPicker`）：空手点击构筑页的 `Q/W/E` 行，在行内牌的下面展开四格投送选择（投掷、方向、锁定、自身；当前的一格白框），悬停一格在旁边写出换过去后保留几张、哪些构筑牌退回牌库（按 `LDSkillCraft::Fits`，超过劲条上限时最后跟过去的先退），点击即发 `SetDelivery`（`ULDChoicesPanel::SetDelivery`），再点该行收起。未解锁的槽只写解锁它的休息（`R2`），点击提示「R2 休息时解锁这个技能槽」；放着固定技能的槽没有投送选择。

牌库里或批次中的构筑牌，悬停时按推荐位置预览（`LDHUD::CraftPreview`）：说明卡写收益、代价（劲耗、冷却、前摇的增量，如「劲 +8」「冷却 +2s」）、装到哪一行和装上后的劲耗与第一项其他变化（「伤害 +34」）；左侧那一行同时预览，新牌半透明，劲耗写成「35→43」、冷却「7→9s」，变化值橙色。装不了时说明卡用代价行写出原因，原因来自服务器同一条安装规则 `LDProgression::CheckInstall`（`LDHUD::InstallFitReason`）：不是白板技能、这种投送带不了这张牌、成长规则不允许、缺少的词条（「缺少元素、位移」）、同类已装（「已装「X」，同类只能装一张」）、装上后劲耗超过劲条（「装上后劲耗 120，超过劲条 100」）、叠加过多合成不出（「叠加过多，装上后技能无法合成」）、构筑格已满（「构筑格已满 6/6」）；技能前摇中服务器回「技能正在前摇，放出去后再改」。拿起或拖动这张牌时只有能装的行描白，放到装不了的行上就地提示原因、不发请求。把批次里的构筑牌拖到 `Q/W/E` 行上，一个 `PickCard` 请求就领取并装到该技能（`ULDChoicesPanel::PickCardOn`）；直接点选按 `LDProgression::DefaultCardTarget` 装到推荐位置，右键只领取。

白板技能的动作、特效与声音按施法的公开组合分层（[VFX §7.2](VFX.md)、[音频](AUDIO_AND_FEEL.md)）：本人角色按自己的构筑合成（`LDHUD::OwnCastView`），其他身体用观察到的 `FLDObservedUnitView::ActionCast`。对手只看到你 `Q/W/E` 的投送方式与元素（`FLDObservedActivesView::Elements`，目标卡技能格左上角的元素角标，悬停写全部元素），看不到构筑牌。`Q/W/E` 技能格使用合成图标（`LDHUD::ComposedIcon`）：底图为匹配到的配方图标（`icon_recipe_*`）或四类投送底座图标（`icon_craft_*`，`Q/W/E` 同投送共用同一纹理包），左下角叠主构筑牌徽记，左上角叠元素角标（`icon_element_*`）。世界标签只给陷阱写「陷阱」，落点与区域的圈本身就是警示。

### 结算页

`ULDResultReport` 一个控件画整页：按固定的 `1920×1080` 设计稿排版，整体等比缩放到控件大小，不随内容重新排版，也不滚动，`ULDResultReport` 上的技能、构筑牌与改装图块可悬停，弹出与局内相同来源的说明（名称、类别、规则句；数值按该席位结果里冻结的最终属性计算）。只读冻结的公开结算（`FLDResultView`）、本人这一局的伤害汇总（`FLDDamageSummaryView`，`LDHUD::DamageSummary`）和显示目录。`Present` 只在结算、本人、伤害汇总或目录变化时重建数据；构筑对比的席位号是画出来的点击区，`ULDHUD::SelectResultContender` 也能换人。三个操作按钮（构筑蓝图、离开房间、带房间返回 Lobby）叠在右下角。

结算数据里没有正式名次，本人一栏写「冠军」或「守旗第 N」（按守旗秒数排）。伤害来源只有本人的；其他席位的构筑与数值来自各自的结算行。


### 局内提示

本人生命低于 30% 时，操作条血条、本人头顶血条与屏幕四边暗角都用低血色（直播红；色盲模式用金色），暗角缓慢呼吸，不压到画面中部。休息期进入押注步时，构筑页自动收起，把画面中部让给 PK 押注板。整个开局休息期间（含倒数进野外 1，伸进它们的世界头标不画），屏幕上方那一条（上中块显示时在它下面，构筑页打开时在屏幕最上沿）并排列出本局抽到的今日热点：与比分条热点徽章相同的单字徽章、名称和一行效果（`LDHUD::DailyDescription`）；没有热点的局不出这一块。橙色只给「现在能操作」的东西：可花的点数、待选、主按钮；等级、劲条、可用的键位色带与本人头顶血条是白色。终局地盘开放后，屏幕上方居中是一条无字的地盘条（`LDHUD::TurfBar`）：本人号牌与胜利分个数的菱形（已交付的橙色实心）、领先者号牌与菱形、A/B/C 三块字母地盘块（主人席位色，无主为灰；喷漆或守护进度是块下细条，按喷漆者或主人的席位色，争夺时直播红框，本人的地盘橙框；冷却时块变暗并显示剩余秒数），最后是徽章：本人携带时一枚金色菱形，否则是在外被携带的与掉落的个数（掉落的打红斜线）；本人的喷漆、守护或交付读条是整条底部的橙色细条。世界中每块地盘上方是同样配色与进度的字母块，投递口是「交」块（本人携带时橙色，最近的投递口在屏幕外时由边缘箭头指向），他人携带与掉落的徽章是金色菱形（携带者席位色描边；掉落的打红斜线并带剩余秒数）；事件流里徽章的产出、拾取、掉落与交付按击杀行的样式画：行动者号牌与名字，再是字母块与菱形、菱形、斜线菱形或菱形与比分菱形。左上是抢地盘倒计时；野外中途目标在屏幕外时，屏幕边缘出橙色箭头，带「旗/擂」块、剩余秒数与距离（`LDWorldLabels`），小地图在终局画出三块地盘、两个投递口与公开徽章标记，终局沿用野外取景，野外营地、旗杆与 Boss 巡逻点标记在终局隐藏（`MinimapResolveStatic`）；野外中途目标公布与开放时，小地图上它的圈向外闪两道金色脉冲。本人击杀的 K.O. 牌出现的 1.4 秒内，事件流与提示行降到 70% 不透明。死亡等待只留死亡牌上的一个倒计时：出生点选择条与操作条生命行不再重复倒计时，承伤回放默认收起，构筑按钮只写「构筑 [键]」。

### 界面的每帧开销

界面只在所示内容变化时重算，绘制层每帧只做投影与提交：

- 读模型按 `LDHUD::FReadModelGate` 采样；其下的 `ULDWorkshop::Rebuild` 与 `ULDStatBar::Present` 各自比较输入（`LDHUD::SameProgression`、`SameAttributes` 与其余入参），输入相同就保留上一次的页面模型。
- 构筑页每帧排版（它只有矩形与文字的位置计算）；收起时只排操作条旁的一枚条与五维行。
- `LDRingPaint::FPainter` 把连续的无贴图图元合成一个网格提交（三角形保持绘制顺序），遇到图片或文字先提交；`LDRingPaint::Wrap` 记住最近的换行结果，`LDUIIcons::Find` 记住已找到的贴图。
- 世界空间到屏幕的投影在一次绘制里用 `FLDWorldProjector` 读一次视图矩阵（头顶标签、瞄准预览、伤害数字），像素与 `APlayerController::ProjectWorldLocationToScreen` 相同。

检查入口：`Scripts\RunPerfBudget.ps1 -Match -Trace`，再按[开发指南](../DEVELOPMENT.md)的无界面导出命令导出 GameThread 计时表；界面相关计时点为 `LDHUDRebuildReadModel`、`LDHUD_*Present`、`LDWorkshop_*`、`LDWorldLabels_*`、`LDMinimap_*`。

## 构筑蓝图文件与查看

结算页与大厅入口可打开 `ULDBlueprintPanel` 只读查看本局或历史 `.ldbuild.json`（`schema_version=5`，单文件上限 `2 MiB`），支持“导出文件”至 `Saved/Blueprints/Exports/`（免自动清理）、“打开所在文件夹”及从 `Blueprints / Exports / Imports` 严格校验导入查看；不含任何上传或局内一键套用属性功能。

### 设置页

局内与主菜单共用的 `ULDSettingsPanel` 含 **6 个分类页签**：**画面**（窗口化/无边框/全屏、分辨率、帧率上限、画质档位，草稿点击应用才写盘校验，`ForceClose` 丢弃未应用草稿）、**音频**（总音量与分轨音量）、**操作**（全键位点击重绑、冲突自动互换、快速施法开关、恢复默认）、**镜头**（缩放、边缘推屏速度与开关）、**界面**（HUD 缩放、色盲模式）、**特效**（战斗特效强度档位）。

## 音效与音量

正式音效登记于 `SourceData/Audio/audio_cues.json`（CC0 来源 + SHA-256），经 `Scripts/ImportDemoAudio.ps1 -Mode Import` 生成 `SW_*` 与 `DA_DemoAudio`，全部归入 `SC_DemoMaster` 子混音分类（覆盖普攻/施放/命中/重击/死亡、招架格挡 `SelfParry`、拾取拖鞋/回复球 `SelfPickup`、同色元素石融合 `UIMedalFuse` 及全局提示音）；敌方施放与受击音效仅在当前授权观察帧可见时衰减播放，绝不通过声音泄露迷雾内隐藏动作。

## 表现层覆盖清单

全流程界面的覆盖与状态（启动 → 主菜单 → 开房/加入 → Lobby → 对局 → 结算 → 复盘）。状态：NOT STARTED / IN PROGRESS / IMPLEMENTED / LOCALLY VERIFIED / USER APPROVED / BLOCKED。截图入口：`Scripts/CaptureUICoverage.ps1`（探针 `LDUICoverageProbe`），默认 1920×1080、100% 字号，`-AllSizes` 加拍 1280×720 与 125% 字号；`-Pages <前缀>` 只拍指定页。

| 项 | 状态 | 实现 | 已知问题 |
| --- | --- | --- | --- |
| 标题页 / 主菜单 | LOCALLY VERIFIED | `ULDUIRoot::BuildFrontend`、`StyleRow` | 菜单下的“本地设置存储无效”只出现在 `-unattended` 拍摄进程（不选设置文件），玩家看不到 |
| 怎么玩（六张卡） | LOCALLY VERIFIED | `ULDUIRoot` HowTo 页 |  |
| 连锁图鉴 | LOCALLY VERIFIED | `ULDUIRoot` Codex 页（菜单页，可滚动） | 只拍到空图鉴状态 |
| 开始页：我开房 / 我加入 | LOCALLY VERIFIED | `ULDUIRoot` StartPage | 开房/加入进行中与失败提示未拍；输入框字号按建页时的字号，运行中改字号不重排 |
| 退出确认 | LOCALLY VERIFIED | `ULDUIRoot::BuildConfirm` |  |
| 设置：画面 / 音频 / 操作 / 镜头 / 界面 / 特效 | LOCALLY VERIFIED | `ULDControlsPanel`（菜单页，可滚动）；音频页四条总线（总音量 / 音乐 / 音效 / 界面）走 `ULDGameInstance::SetAppliedBusVolume`，松手试听 `PlayBusPreview` | 画面页在离屏拍摄下只显示“需要可交互窗口”；试听声音未经人耳确认 |
| Lobby（角色集结卡：8 张席位卡、房主 / 客机 / 满员 / 无 AI、准备与开始） | LOCALLY VERIFIED | `ULDUIRoot::BuildWorld`、`RebuildRoster`、`RefreshLobby`；席位立绘 `LDUIBackgrounds::SeatAsset` ← `lobby_seat_1..8`：同一球员 8 个定格（篮球动作与个性动作各半，个性动作隐藏篮球；`ULDHumanoidVisualComponent::HoldPose`）与 8 个机位，`Scripts/MakeLobbySeats.py` 抠图并涂席位球衣色 | — |
| 构筑蓝图查看 | LOCALLY VERIFIED | `ULDBlueprintPanel` | 只拍到无记录状态 |
| 离开房间确认 | LOCALLY VERIFIED | `ULDUIRoot::BuildConfirm` |  |
| 战斗 HUD（比分条、目标卡、事件流、底部操作条、小地图） | USER APPROVED | `ULDHUD`、`LDBroadcastPaint` |  |
| 构筑页（技能表、牌包与牌库、属性与商店、野外条与五维行、死亡等待） | LOCALLY VERIFIED | `ULDWorkshop`、`LDBuildRing*` | PO 批准 mock（issue #406）；实机对照见该批 PR |
| 休息期 HUD 与休息按钮 | LOCALLY VERIFIED | `ULDHUD` RestActions |  |
| 长按 Tab 战术计分板 | LOCALLY VERIFIED | `ULDHUD::PaintScoreboard` |  |
| 局内菜单 | LOCALLY VERIFIED | `ULDUIRoot::BuildWorld` 菜单条 |  |
| 技能悬停说明与 Alt 公式 | LOCALLY VERIFIED | `ULDHUD` ActionDetail（探针用 `ULDHUD::ProbeHover` 代替系统光标，仅 DEV 构建） | — |
| 死亡横幅、承伤回放与复活选点 | LOCALLY VERIFIED | `ULDHUD` DeathBanner、SpawnChoice、`LDRecapChain` | 以 DEV 无主地面状态造成真实死亡拍摄；PvP 击杀来源未拍 |
| PK 报名与 PK 对阵板（押注、准备、进行、结算与得点） | LOCALLY VERIFIED | `ULDHUD::RefreshPK`、`LDHUD::PKPanel`（`FPKMemberView`、赔率、押注数、倒计时秒数）：红色 PK 标与场次、倒计时大数字、每方一行（席位牌、单人方的名字与等级、押注点、赔率，押注期整行即押注按钮），出局者变暗加红杠，胜方整行金色，其下每人得点；气场环打开时是同一语言的一行押注条 | 观众投掷（`Match_R1PKThrow*`）与房主亲自参赛（`CaptureUICoverage.ps1 -Entrant`，`production/ui/m12/`）已拍；组队对阵、平局与无效 PK 未出现过（赛制随机，至今每次都是混战） |
| 野外点位：天降外卖、中途目标（喷漆小旗、擂台）、快递柜 | LOCALLY VERIFIED | `ULDWorldLabels::NativePaint`（点位状态牌：一字图标块、名称、剩余秒数；小旗喷漆进度按喷漆者席位色、争夺时直播红；快递柜有人在取时滚动条） | — |
| 二手贩子与画饼老板 | LOCALLY VERIFIED | `LDWorldLabels`（头顶名字与血条）；击败后的三选一走构筑气场环，奖励提示由 `LDHUD::FieldRewardEventName` 命名 | 击败后的奖励在截图里是排在外卖柜三选一后面的一份（“+1”）和右下的到账提示，没有拍到它自己作为当前三选一的标题；另有一局二手贩子整局没有放置出来（营地两个落点都被占，120 次 `LD_CAMP_PLACEMENT_DIAGNOSTIC peddler`），属玩法侧 |
| 升级时刻 | LOCALLY VERIFIED | `ULDHUD::PaintMoments`、`LDWorldFeedback` |  |
| 击杀时刻（本人击杀 K.O.） | LOCALLY VERIFIED | `ULDHUD::PaintMoments`：比分条下一块小牌（K.O.、本人席位 ▸ 被击杀者席位色块与号码、下方红条），不遮挡战斗画面 | — |
| 阶段过场（野外 ↔ 休息、最终野外） | LOCALLY VERIFIED | `ULDHUD::RefreshReadModel`（阶段跟踪）、`PaintMoments`：切换前 5 秒在比分条下倒数并标出下一阶段，最后 350 ms 两块斜板全屏擦合，切换后继续向右擦开，留下横贯屏幕中部的包装条（LIVE、阶段名、8 段进度），再同向擦出 | 只拍到开局休息 → 野外 1/3；野外 → 休息与最终野外未拍 |
| 开局横幅与世界反馈文字 | LOCALLY VERIFIED | `LDWorldFeedback` | 命中确认字的动效属手感，未改 |
| 头顶标签与构筑页的重叠 | LOCALLY VERIFIED | `LDWorldLabels` | — |
| 终局（地盘、投递口、徽章） | LOCALLY VERIFIED | `ULDHUD::PaintMoments`（地盘条，`LDHUD::TurfBar`）、`ULDHUD::PaintFeed`（徽章行）、`ULDWorldLabels`（地盘、投递口、徽章标记）、`ALDCaptureMarker`、`ALDShowdownRingMarker`、小地图 | `CaptureUICoverage.ps1 -Pages Match_Final` 直接开终局拍到地盘条；携带、交付与掉落状态未单独拍；徽章、投递口与喷漆暂用几何形状与单字块，待美术图标 |
| 结算页 | LOCALLY VERIFIED | `ULDResultReport`（用户选定的候选 B），`ULDHUD::RefreshResult` |  |
| 赛后复盘（切换席位查看构筑） | LOCALLY VERIFIED | `ULDResultReport::Compare`、`ULDHUD::SelectResultContender` | 点画出来的席位号换人只在代码里走真实命中，探针用 `SelectResultContender` |
| 网络卡顿提示与诊断 | LOCALLY VERIFIED | `ULDHUD` NetSpike、Diagnostics | 诊断面板未单独拍 |
| 按钮交互态与页面转场 | LOCALLY VERIFIED | `LDUIPaint::Button`、`ULDCommandButton`、`ULDUIRoot::StyleRow`：按下时下沉 2 单位并变暗（主按钮深橙、白块变灰、普通块与菜单行为墨底橙边） | 普通斜块的按下态已拍（`Lobby_ButtonPressed*`），主按钮与白块的按下态未单独拍；页面之间除阶段过场与结算标题滑入外是直接切换 |

## 检查入口

- 纯规则：`Lockdown.Rules.Vision.*`、`Lockdown.Rules.Minimap.*`、`Lockdown.Rules.WorldLabels.*`、`Lockdown.Rules.HUD*`、`Lockdown.Rules.ViewPrivacySchema`、`Scripts/TestDemoArtImport.py`。
- 拥有连接场景：`Scripts/RunDemoVisionCheck.ps1`、`Scripts/RunDemoCombatCheck.ps1`。Vision 场景只测可见性：房主开启 DEV 测试，三名真人开和平模式，路线只避开营地身体本身，不避开仇恨圈。
