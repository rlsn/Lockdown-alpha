# VFX 手册：美术方向、批准目录与生产流程

战斗和场景演出遵守 [Niagara 强制规范](#0-niagara-强制规范)。界面的直播风格见[视野与 UI](VISION_AND_UI.md)，不用于世界空间特效。
视觉基准在 `docs/systems/vfx/`（LFS）：`approved/` 只放用户批准的版本，`rejected/` 放禁用语言的反例。

## 0. Niagara 强制规范

1. **战斗、场景和环境演出使用 Niagara。**粒子、网格渲染、拖尾、材质参数、发射、动画与生命周期等特效逻辑由对应 Niagara 资产负责。贴图、材质和网格可以作为系统的渲染依赖。
2. **演出特效触发接入 Niagara。** 每个特效都要能从实际触发入口追到对应 Niagara System，或追到持有该 System 的特效蓝图。施放、释放、命中、状态开始或结束、场景交互等事件通过这个绑定创建、更新或停止 Niagara 实例。玩法代码负责事件、视野授权和动态输入，例如位置、朝向、目标与持续时间。发现旧粒子、程序绘制或独立网格组件承担特效表现时，将其触发与表现一并迁移到 Niagara。
3. **所有在项目中接入的 Niagara 资产按用途用中文命名。** 在内容浏览器里能按中文用途搜到系统、独立发射器、模块、模板及关联的特效蓝图。名称注明技能、事件或场景及表现阶段，例如 `普攻_普通命中`、`发射器_火花落地`、`蓝图_闪电链命中`。第三方 Niagara 原件可以保留原名。正式玩法直接使用原件时，中文用途标签的 Explicit Assets 列出这些系统，供检索和烘焙。
4. **正式触发读取可编辑资产。** 运行时绑定指向正式可编辑的 Niagara 资产或蓝图，视觉默认值和配置保存在这些资产里。程序可更新声明过的运行时参数；生成器、初始化代码和旧表现路径须保留美术已保存的配置。生成资产可以作为制作来源，发布的可编辑资产放在自动覆盖或清理的目录之外。修改对应 Niagara 或特效蓝图并编译保存后，通过同一个入口再次触发就能看到改动，无需改 C++ 或重新导入。打包版随重新烘焙和打包使用新资产。特效不播放声音：同一时刻的声音是音频目录里的线索（[音频手册](AUDIO_AND_FEEL.md)），音频导入会清空特效里的音频播放槽。

验收时，从真实玩法或关卡入口触发，核对正在播放的系统与中文标签引用的资产路径。分别调整 Niagara 的可观察参数与关联蓝图的绑定或公开配置，保存后重新触发，确认两种编辑都能影响最终效果。

在内容浏览器打开 `特效_实战状态与地面` 可查到六个当前绑定的系统。

| 触发情况 | 运行时 Niagara 系统 | 播放位置与时机 |
| --- | --- | --- |
| 角色持有护盾 | `NS_AOE_Guardian` | 从脚底包住角色，随护盾持续，护盾消失时收起 |
| 角色附着毒、馊或腐 | `NS_Spawn_Ninja_Root_Trial` | 在角色脚下持续冒烟，状态解除时停止 |
| 角色附着寒气 | `NS_AttachIceChill` | 从当前角色的骨骼网格表面采样，状态解除时停止 |
| 角色带电 | `NS_Electric_Orb` | 电球随角色身体中心移动，状态解除时停止 |
| 技能生成瘴气地面 | `NS_AOE_PoisonCarousel` | 贴地覆盖玩法给出的范围，地面到期后已有粒子自然消散 |
| 技能生成火焰地面 | `NS_Fire_Jet_Trial` | 地面中心的主喷口按 `LDImpactFx::FireAnkleScale`（25 / 87.5，锚点同比降低）压到脚踝高 25 cm 内持续喷发；边缘另按每 320 cm 周长 1 个（2–6 个，乘本地特效强度，减少特效时更少、为 0 时不画）立几个半身高 50 cm 的稀疏火舌（`ShowFireRim`）；地面消失时停止（P3-C）。喷口粒子的尺寸与速度是绝对值、不随组件缩放，所以资产带 `User.Spread`（`-run=LDFireJetSpread` 加入：隐形 dummy 的飞出速度乘其平方根、出生偏移乘它，火团与烟团的尺寸和速度乘它）；中心喷口按 `LDImpactFx::FireCoreSpread`（地面半径 × 0.8 / 270 cm）、边缘火舌按 `FireRimSpread`（× 0.3）设置，火焰收在伤害圈内（PO 2026-12-20：原先约为伤害范围的 5 倍） |

角色战斗事件的绑定放在 `/Game/Lockdown/Art/VFX/Niagara/Effects` 下的 `特效_角色升级`、`特效_净化`、`特效_过载`、`特效_破盾`、`特效_暴击`。每个资产的 Explicit Assets 列表直接引用原始 Niagara System，并将其纳入烘焙。升级从角色脚底播放，其余从目标胶囊中心播放。同一列表中的所有层在同一帧、同一位置启动。`特效_普攻受击` 在普攻扣除玩家生命时播放 `飞血1`，落点是躯干或头部网格在当前姿势下的一个随机顶点。普攻的特效显示在受击者身上。

运行时（P1-E）从不加载这些标签资产本身：`ULDImpactFxSubsystem::RuntimeLabelLayers` 经 `UAssetManager::GetPrimaryAssetLoadList`（`Explicit` 包）从资产注册表读出各层路径，去掉标签自身后随世界的后台请求异步加载，预热时解析成 Niagara 系统并保持引用；`特效_玩家阵亡`（`ALDPlayerDeathFx`）同样由该子系统给出。原因：编辑器版 `-game` 进程每次（被 GC 回收后）重新加载 `UPrimaryAssetLabel`，`UPrimaryDataAsset::PostLoad → UPrimaryAssetLabel::UpdateAssetBundleData → UAssetManager::SetPrimaryAssetRules` 都会再登记一次规则，第二次起打出 `LogAssetManager: Error: Duplicate Rule overrides found for asset PrimaryAssetLabel:…`，让遥测与界面覆盖门禁误挂红灯。`CheckOfflineContracts.py` 拦截运行时源码再引入标签加载（`Probes/` 采集工具除外）。
方向技能飞行核心的速度 `User.ProjectileSpeedCmPerSec` 不再读 Niagara 或标签里的默认值，而是玩法数据：Q 方向白板（`craft_q_directional`）的 `projectile_speed`（`ULDImpactFxSubsystem::NativeFlightSpeedCmPerSec`，当前 4000 cm/s），代理按它反向偏移发射源；`-LDFanSpeed` 改写资产参数的探针开关因此不再影响画面。

火＋毒在角色身上触发沼气爆时，同时在目标脚下播放 `N_ExplosionGround_012`，在身体中央播放 `NS_AOE_PoisonCarousel2`。

回归暴击和过载时，用开发编辑器打开 `/Game/测试关卡?listen` 并传入 `-game -RenderOffScreen -LDPracticeHitVfxProbe -LDPracticeHitVfxOutput="<工程目录>/Artifacts/PracticeHitVfx"`。该场景通过测试菜单使用的正式指令装配火雷 Q，攻击实际假人，并将命中回执、Niagara 实例的中心坐标、帧号和截图保存到指定目录。

## 1. 美术方向（用户批准）

- 风格化半写实：与 3D 人物、自然光和场景材质协调，不像贴在三维世界上的二维图案。`NS_LDColaBlast`（冰可乐摇一摇的释放）是最接近目标的范例。
- 品质标杆是已批准的闪电链（§2.1）：精致、丰富、清晰自然。它是品质参考，不是形态模板，其他特效不复制闪电的形状。
- 存在感来自形状、材质、动态层次、元素辨识度与命中反馈；不靠放大尺寸、提高亮度、增加粒子或扩大爆炸。正常镜头下清晰，但不遮挡人物与战斗信息。
- **禁用**：粗黑描边、过饱和纯色平涂、机械规则锯齿、大型漫画星形爆点、素材包默认的大火球与大爆炸。
- 技能与元素反应要有质感、层次和辨识度；元素反应是独立事件，不用换色、套圈或把两个已有特效叠在一起。
- 普攻保持简洁、优先级低；范围前摇保留细线，战斗信息优先。地面状态的种类只由各自的特效表明，不画玩法侧的几何图案。
- 元素排布要自然，不机械等距。素材包可以拆用其中好的材质、贴图、网格与模块。
- 高威胁技能的预警不能因为来自他人而降低可辨识度；他人的特效降级时先去掉装饰（火花、细丝、身体反应），不降低预警与危险边界。
- 不在单个效果上无限迭代：每个效果按标准做一遍，最后统一看全量实机效果。

**设计维度**：每个特效由元素身份（形状、材质、运动、颜色）、功能类别（链、区域、命中、挥击、投射物、拖尾、状态附着）与战斗优先级
（信息重要性、冲击强度、持续时间、叠加成本）共同决定。信息重要性与冲击强度可以背离：持续危险区域边界清楚、内部安静。

**尺寸**：正常镜头下 1 像素约 2.5 cm，小于 12 cm 的粒子基本看不见；点缀用少量 25 cm 以上、形状明确的元素。

**混战预算**（`LDImpactFx`）：瞬时特效池按命中、释放、前摇分别封顶，超出先淘汰他人最旧的装饰，前摇的危险层从不淘汰；同一系统同一身体短时间内的重复合并。
持续飞行物与区域的装饰按离镜头远近保留，本体、轮廓与预警始终显示。
P3-F：持续地面状态的内部特效（`ShowGround` 的循环系统）也计入 `LDImpactFx::MaxBursts`（48）的总池，作为不被淘汰的保留项，短特效在它周围腾位；同时最多显示 `MaxGroundDecor`（12）个，本人的优先、其次离镜头近的，其余暂停并隐藏、有空位再恢复（`GroundDecorShown`）。
危险边界（地面代理的轮廓、FFA 裙边与边缘火苗）不经过这套预算，始终显示。没有施法来源的破盾与暴击（`PlayBodyEvent` 的 `ShieldBreak` / `Critical`）计入命中预算，淘汰时他人的先于本人的。
**原版特效 + 性能保护**（2026-12-17 实测终局 840 ms 尖峰后，用户要求：同事做的特效一个不丢）：`NS_BodyFire_NF_Trial`（燃烧）、`NS_Spawn_Ninja_Root_Trial`（腐蚀）与全部 `特效_*` 层照常加载并使用，不禁用 Grid3D；只改什么时候、给谁跑原版。
- 视锥裁剪：本地相机视锥向外放宽 `ViewMarginCm`（450 cm）。瞬时特效（`Play` 中 2 秒以内、非前摇的效果，`PlayBodyEvent` 的瞬时事件 `CullsOutOfView`）在框外开始就跳过；持续区域（过载、沼气脚底、发酵、冻结凝冰、融化）与本人专属事件（升级、出生、冲刺、蓄力、撞墙、方向飞行）始终播放。身上燃烧/腐蚀在框外（或身体被隐藏）时暂停并隐藏，回到框内继续。框内画面与原版一致；没有本地视角（服务器、无玩家的探针）时不裁剪。
- 英雄焦点与复用：框内本人身体加离视角焦点最近的 `HeroFluidOthers`（4）个燃烧/腐蚀目标始终跑原版流体系统；第 5 个起改用已有的轻量层 `NS_状态_燃烧` / `NS_状态_腐蚀`（`ESystem::BurnState/RotState`，无 Grid3D），一有空位立即升回原版；已占位的目标只有在新目标近 `HeroStickCm`（300 cm）以上时才让位，避免两人距离相近时来回切换。状态刷新绝不对运行中的流体 `Activate(true)`；结束、降级或出框的流体实例暂停并隐藏，留在原身体上复用（不重新分配 Grid3D 数据，也不换身体，以免网格采样上一具身体的骨骼）；每种最多 `FluidPoolCap`（8）个实例，超出先释放停放最久的，停放超过 `FluidParkedSeconds`（20 秒）释放显存。复用实例从暂停处继续，不重新点燃。
- 预载与预热：燃烧、腐蚀流体系统与全部 `特效_*` 层在世界开始时随其他特效异步预载；预热时两套流体系统在地下生成一帧后销毁（编译/PSO 预热，不白跑网格），其余系统沿用 1 秒预热。
- 反应去重：元素反应的瞬时爆发走 `PlayReactionEvent`。只有真正重复（同一反应的同一部位，150 cm、80 ms 以内）合并为一次完整原版特效；同一次反应的不同部位（脚底 + 躯干）都显示。安全上限 `MaxReactionBursts`（32）远高于正常混战，到达时先结束视野外的、再最远的、再最旧的，本人或本人造成的最后才动。
- 击杀反应：致死一击的反应随观察终止消息（`FLDObservedUnitTermination::RecentReaction*`）送达，死者不会再出现在观察帧里；客户端把它交给倒地木偶（`ALDObservedEntityProxy::PlayDeathFall`），木偶在开始倒下后 `KillingReactionSeconds`（0.35 s）内照常播放该反应。
连珠炮等方向技能的飞行 Niagara 组件按代理复用（`ALDObservedProjectileProxy` 的备用组件）：收走时停止、隐藏并解绑，下一发同一系统时以 `Activate(true)` 重置并重设全部参数（期望年龄归零）；拖尾放完的代理回到闲置池，代理销毁时一并释放。长帧后单帧追赶飞行年龄最多 4 步（`MaxFlightCatchUpSteps`，总时长不变、步长变粗）。
本人刚受直接伤害时，只有当前可见的攻击者会短暂显示橙色角标（最长 1.5 秒）；丢失视野即消失，不指向迷雾。
重招危险框的两色、扫描与远处压暗规则见 §5「重招危险框」。

## 2. 批准目录（视觉回归基准）

任何重构、模板升级或资产重新生成之后，下列系统的画面必须与 `vfx/approved/` 一致；修缺陷只恢复批准画面，不借机改设计；重新设计需要用户明确要求。

### 2.1 闪电链 `NS_LDChain`

带电技能的每次电命中（首击与每次弹跳），起点是施法手或上一个受击者，终点是当前受击者胸口。
构成：离散折线主干（满亮约 130 ms、1 帧暗残影后硬切）、绕主干扭转的细丝、主干中段的短分叉、命中短光、受击身体爬行小电弧与边缘光（`M_LDChainBodyGlow`）、带重力火花、点光与地面暖光焦痕。
色彩是暖白核心、外层浅金，不用纯 `#FFD23D` 平涂。他人的链变窄变暗、去掉细丝与身体光。
User 参数：`User.Start`、`User.End`、`User.Tint`、`User.Width`、`User.Intensity`、`User.Duration`、`User.Focus`（1 自己 / 0 他人）。
源贴图在 `SourceData/VFX/Slice/`，脚本 `slice_chain_candidates.py`、`slice_render.py`。运行时由 `LDSliceVfx` 按时间距离把电命中匹配到可见施法者的击打；施法者不可见时按命中外观回退，不泄露隐藏单位。
折线主干、细丝、分叉与沿链脉冲是链专属手法，不推广。

### 2.2 电场 `NS_LDField`

地面电场按玩法指定的半径绘制。边是一条连续的活电带加外侧暗琥珀阴影边（日照地面上保证对比），明灭只降到约三分之一亮度，危险边界始终连续；
内部是低对比的电裂网（`field_web`、`field_energy_noise`，脚本 `slice_field.py`），靠近边缘淡出。他人的场边界与自己完全相同，只减装饰。
可推广的是“边界承担战术信息、内部只承担氛围”的分工；碎裂电纹、跳弧、电裂网是电专属。

水与电触发导电时，`特效_水电反应_导电` 在目标脚底同时播放 ElectricFX 的 `NS_Electric_Explosion` 和 Coloso001 水爆目录中的 `Exp_02`。中文绑定直接引用这两个 Niagara 系统，修改并保存原资产后，下一次导电即使用更新后的效果。

电与毒触发腐蚀时，`特效_电毒反应_腐蚀脚底` 在目标脚底播放毒雾，`特效_电毒反应_腐蚀身体` 在同一帧从目标身体中央播放电弧和电爆。三层各播放一次。

## 3. 生产流程

`Blender 源资产 → 资产清单 → 导入 commandlet → 材质 → Niagara → 玩法事件 → 实机验证`

1. **Blender**：`SourceData/VFX/Blender/slice_*.py`，Blender 5.2.4 无头、固定种子、字节可复现；脚本开头设 `sys.dont_write_bytecode = True`，否则 `__pycache__` 会被导入白名单拒绝。
   输出到 `SourceData/VFX/Slice/`（LFS）。贴图约定：RGB 是辉光遮罩（0 墨、0.6 元素色、1 白芯），A 是覆盖率，线性。
2. **清单**：`python -B SourceData/VFX/Blender/slice_manifest.py SourceData/VFX` 重算 `vfx_slice_assets.json`；导入器只接受清单里登记、且列在 `LDSliceVfx::ETex` 里的贴图。
3. **导入**：`.\Scripts\ImportDemoArt.ps1 -Mode ImportVFX`（导入贴图 → 生成材质 → `LDDemoVfxNiagara.cpp` 生成系统）。`Validate` 检查引用、清单登记与混合模式。
   资产字节每次不同（引擎随机命名 SetParameters 模块），可复现性看导入日志的结构摘要 CRC。
4. **运行时资产**。查看 `/Game/Lockdown/Art/VFX/Niagara/Effects/` 下中文标签的 Explicit Assets，可以找到事件使用的系统。火人、毒烟、火焰地面和雷冰的两层使用 `/Game/Lockdown/Art/VFX/Niagara/Trials/` 下已验收的优化副本作为正式对局默认效果；后续调整这些副本，原件留作对照。火人从当前角色骨骼网格表面生成。火人与毒烟在激活时选档，本地玩家或近景使用原分辨率 120 / 128，其他角色投影身高低于视口高度 5% 时使用 112 / 120。已激活的模拟会持续到状态结束。火焰地面外烟寿命为 0.85–1.70 秒，雷环用 `User.EmissionDurationSeconds` 控制停发时间，默认 3.5 秒。`Niagara/Generated/` 归生成器所有，每次导入重建并清理；
   生成器拒绝写入该目录以外。第三方素材与其改造副本不得放进 `Generated/`；CC-BY 改造副本放 `Content/Lockdown/Art/VFX/Adapted/`。`DA_CombatVfx` 登记运行时绑定与 User 参数。
5. **实机验证**：`.\Scripts\CaptureDemoArt.ps1 -Width 1920 -Height 1080 -CombatVfx -VfxProof <chain,hit,swing,field,cast,packs> -ProofLabel <名字>`，
   `python Scripts/MakeVfxProofEvidence.py` 生成对比图与实时 / 慢放 mp4。以正常速度、游戏尺度判断；同一台机器同一时间只跑一个渲染采集。
   复现已批准效果用 `-VfxProof chain,field` 与 `vfx/approved/` 逐场景对比。

## 4. 新特效工作流

1. 读 §1 与相关 §2 条目，看 `vfx/approved/`。按元素身份、功能类别与战斗优先级设计，不机械复制已有外形。
2. 先找素材（Asset First）：直接用成熟 Niagara 系统 → 改材质、形状、时序与参数 → 拆用成熟发射器、贴图、网格与模块 → 用 Blender + Niagara 生成器补缺 → 最后才从零生成。
   成熟素材也要按 §1 适配，不同来源不能直接拼接。
3. 实现后按 §3 做实机验证，最多两轮有针对性的迭代，仍不成立就换设计或换素材路线。
4. 用户明确批准后才进 §2，证据放进 `vfx/approved/`；被否决的方向写成 §1 的一条原则，不保留否决方案。

## 5. 表现绑定契约

- **特效只能挂在客户端能看到的权威事件上**：`FLDObservedUnitView` 的动作提示、命中外观与标志、状态、反应，`FLDObservedProjectileView`，`FLDObservedGroundState`，阵亡通知。
  没有公开事件的效果不能凭空表现；新增事件要改网络协议。
- **造物互动**：书包或陷阱引爆是一条短命的 `CreationBurst` 记录（带元素；墙的还带墙线方向与长度，代理沿墙线分几处播放同一爆炸）；自己的造物被挪动、弹回、粘附、被电链跳到时，记录带 `Cue` 与起点 `CueFromCm`；
  身体被架势弹回或被附着认领是单位的 `EventCue`；穿过胶带或连线吃到的命中带 `Threaded` 标志。表现全部复用现有系统与声音，映射在 `ALDObservedProjectileProxy::PlayCue`、
  `ULDHumanoidVisualComponent::SetBodyEvent` 与 `LDAudioFeel::CreationCue`。墙、书包与封条的记录带所属释放的元素，代理沿线在地面上循环播放身体元素状态的同一套系统（`LayElements`），这些循环与区域内部装饰一样计入 `LDImpactFx::DecorShown` 的预算。
- **街头摆件**（P4-D，`ALDBreakableProp`，只随复制的公开 `FLDBreakableState` 与本地视野覆盖 `CanPresentBreak` 表现）：碎片飞散后连淡出共存续 2.5 s：1.85 s 开始淡出（0.65 s），2.5 s 完全消失，不再在地上躺 20 s；消防栓的喷水柱仍持续 5 s，原 20 s 假水渍 `NS_消防栓_破坏水渍` 不再生成（战术消防栓的水由标准水地面代理表现）。
  战术旧车 / 配电箱被流弹打碎时，脚下用 `LDGroundRing::Glow` 的 `RingDanger` 画猩红预警圈（半径即超载范围），到点才播 `NS_汽车_破坏爆炸` 与爆炸声；碎裂瞬间只播电火花与烟尘，强制瞬爆时圈与爆炸同帧。战术冷饮箱的回劲球用 `RingNext` 琥珀光环标在拾取半径上，被拾取或过期即灭。冰面与水地都是标准地面状态的现有表现。未做实机截图验证。- **参赛者阵亡**：死亡提交时移除角色并向所有在局客户端广播一次地面位置、法线和飞溅方向。本地通过 `特效_玩家阵亡` 运行 `NS_Blood_Hit1`，每个死亡实例在自己的地面落点生成一枚深度遮挡的血迹。当前视野控制整套系统的渲染，视野外的系统继续按资产时序运行，视野抵达时显示仍存续的血迹。
- **白板技能按公开组合分层表现**（`LDCastLook`）：服务器把投送、元素、威胁标记、威胁档与范围随施法提示公开（`FLDObservedCastView`），效果模块到释放时刻才公开（`LDCastLook::PublicAt`）；
  本人按自己的构筑合成同一份。表现只按它取，不按牌、配方或技能 id，没有按组合单独做的资产；大小取合成后的几何。
- **战术专精的施法染色**（Phase 2A，`LDCastLook::Tactical`，`Threat` 字节第 4 位，观察协议 43）：槽设为战术专精的释放由服务器标记（`LDCombatObservation`，按 `NonAttackActives`），
  本人按自己的构筑同样标记；`LDHitVfx::CastLookOf` 把整段施法的默认墨色换成高明度青白 `LDHitVfx::TacticalTint`（护盾蓝提亮），原元素色降为点缀。
  重档的热环仍按控制 / 位移标记着色。弹道本身（`FLDObservedProjectileView`）不带此标记，未染色——未实机验证。
- **二阶形态**（Phase 2E，`LDCastLook::Evolved`，`Threat` 字节第 7 位，观察协议 45）：没有配方要求的 2 张同名牌装在同一技能上时（`LDSkillCraft::SkillEvolved`），
  服务器与本人构筑都标记这次释放；`ULDHumanoidVisualComponent::UpdateRelease` 把出手各层宽度 ×`LDHitVfx::EvolvedScale` 1.25 并在脚下开一圈金色 `RingBand`，
  `LDHitVfx::CastLookOf` 在没有副色时取金色 `EvolvedGold` 作副色；每局每个技能第一次以二阶释放时本人另播升级金浪（`LDHitFeel::AdvanceEvolveRite`）。
  只复用现有系统改尺寸与颜色，方案没给具体形态，未实机验证。
- **王牌·E 开放仪式**（仅本人，`LDHitFeel::AdvanceAceRite`，`ALDCharacter`）：同一局里第三个技能槽开放（R2）时在脚下播放升级的金色 `LevelUp` 身体事件；
  此后第一次放 E 镜头向后推 10 cm（`LDHitFeel::AceRecoilKickCm`，减少效果时 ×0.45）。只复用现有资源，未实机验证。
- **威胁档**（`LDCastLook::Compose`，阈值在 `content.json` 的 `PRESENTATION.Threat*`）：重 `Heavy` = 有控制或位移标记，或伤害占比 / 大范围伤害达到阈值；打击 `Strike` = 其余有伤害或区域的；无害 `None`。
- **重招危险框**（Phase 2C，`LDCastLook::DangerFrameOf`，世界地面墨线 `LDWorldLabels` 的 `PaintWindup`）：只有重招（`Commit`：王牌·E、显式硬控 / 抓投、
  推拉至少 `COMBAT.CommitDisplaceCm` 320 cm，Review1-A；前摇至少按载体 0.35 / 0.45 / 0.50 s，见 `docs/systems/COMBAT_AND_GROWTH.md`）的前摇画危险框；
  只因 150 cm 位移或伤害占比进重档的施法仍是重档命中特效，但不画框。防视觉污染三原则：
  ① 不画实心色块：只画细外框（1.7 px），内部一条扫描线随前摇进度从脚下扫到射程（直线带）或从圆心扫到半径（圆环），扫过的 1/4、1/2、3/4 处留 30% 淡线；
  ② 只用两色：硬控（`CommitControl`，或控制标记）猩红 `LDCastLook::CrimsonInk`，其余（无控制的王牌·E）焦橙 `BurntOrangeInk`，框内各层不再用元素色；
  他人的框只有在施法者离本人身体超过 `PRESENTATION.ThreatFarCm` 400 cm、**且**本人受击体（胶囊）到这次释放真实危险形状的有向距离超过 `LDCastLook::DangerNearCm` 150 cm（形状内为 0）时，
  透明度才乘 `PRESENTATION.ThreatFarDim` 0.4 并静音蓄力声（压暗系数为待 PO 确认的假设，方案未给数值）；P3-C：圆（自身范围、已公开落点的着陆圈）、直线 / 飞行带、冲锋路径（至少施法者身宽）、
  锥形与锁定目标（只对被 C-12 锁定的本人）都按 P1-C 已公开的单一权威几何（`FLDObservedCastView::ReachCm` / `WidthCm`）算距离（`LDCastLook::DangerShapeOf` / `DangerClearanceCm`），
  圈内或近边 150 cm 以内（含飞行 / 冲锋路径盖过本人）一律满亮红框 + 满蓄力警报，绝不压暗；只知道施法者距离时按释放能到达的最大包络保守豁免（`DangerEnvelopeClearanceCm`，着陆点未公开的落点按射程 + 落点半径）；
  P4 A6：本人被这次释放 C-12 锁定（本帧 `FLDWorldView::IncomingLocks` 列出施法者句柄，`LDCastLook::LocksObserver`）时，任何投送形状的距离都按 0 计（`DangerShapeOf` 的 `bLocksObserver`），世界层红框、蓄力声与 Tier 0 警报共用这一来源，4 m 外也满亮、不静音；
  ③ 框整体比普通地面墨线再抬高 `PRESENTATION.ThreatFrameLiftCm` 4 cm，盖过元素地面贴花。框只随施法者可见时的施法外观出现（观察规则不变：看不见施法者的观察者收不到）。
  未做实机截图验证。
- **瞄准指示**（`ALDAimDecalsActor`，PO 2026-12-19 定稿 B 版，规格即原型 `Artifacts/ux-candidates/aim-vfx-redesign/targeting-v2/b.html`）：程序化后期材质 `M_LDAimTarget`
  （`Scripts/ImportAimDecal.ps1 -Target` → `MakeAimTargetMaterial.py`，单独生成；着色代码在 `Scripts/AimTargetMaterial.hlsl`，逐函数移植原型片元着色器）。后期处理位置在色调映射之后：
  原型是在显示空间里叠在引擎截图上，这里同样叠在色调映射后的画面上，用原型的合成公式 `底图·(1-SH·0.7)·(1-A·0.38)·(1+GL·1.15)+C·0.9`，颜色按原型的显示值原样落屏（地面光 GL 与原型一样是乘到底图上）。
  单位是原型的 1920 宽屏幕像素：地面 cm × `PxPerCm`（0.93，按默认镜头下本人脚下 62 cm 圈在截图上半径 57 px 实测）；抗锯齿按该像素视线在地面上的足迹计算。
  每帧所有标记写进一张小表纹理（每个标记一行、9 个 float4：形状 / 半径 / 半角 / 朝向、中心 / 长 / 宽、显现 / 蓄力 / 有效 / 出现秒数、锁定擦环 / 释放 / 灯丝 / 预警、涟漪 / 牵引线留空 / 脉冲、
  颜色 + 地面高度、芯色 + 不透明度、次要 / 光幕 / 光柱高度 / 抛物线高度、抛物线起点），由挂在承载 Actor 上的无边界后期组件（`UPostProcessComponent`）带的 MID 读取，最多 32 个；无标记时关闭该后期。
  地面层画在视线与该标记地面平面的交点上，且只画在场景表面就是该地面的像素（高出地面 12 cm 以上且非朝上平面的身体、墙、屋顶不着色）；立体层是三维的：光幕（16 层、高 72 px，约 77 cm）与 20 颗上升浮尘
  立在每个主圆形范围、扇形、通道与准星的轮廓上，投掷落点另有从手部出发的 36 颗行进珠串（顶点 150 px）与落点上方的光柱和光球，锁定目标上方也有；被更近的场景表面挡住时不画。
  多个标记重叠时各通道取最大值，不叠加亮度。
  对应关系：投射落点与自身作用圈 = 圆形范围（本人：技能本色 + 暖白芯、活体灯丝；他人预警：蓄力前沿、燃烧裂纹、24 段倒计时；投掷落点另有从施法者出发的行进虚线）；天女散花的次要落点只画边界灯丝与淡地面光
  （预警时画边界与裂纹，无倒计时与括角）；射程 = 细虚线环带 12 刻度；方向 = 通道（预警从起点蓄满）；锁定 = 精确准星（超出射程为无效样式，另有牵引线），锁定本人时准星为危险色并带顺时针前摇擦环与本人上方的光柱；
  扇形预警 = 扇形；预警在蓄满后消失时原地播放 0.8 秒释放（不超过两帧的闪光，随后裂纹迸亮并按噪声溶解，冲击环离开边界）。
  站位圈与 Boss 金圈（`EKind::Foot`）仍用美术贴花 `M_LDAimArt`（`MakeAimDecalMaterial.py`）。本人颜色来自 `LDHudNext::OwnSkillInk`（无元素为白，见下），芯色恒为暖白；本人火在指示里取橙 1/.34/.05（`AimOwnFire`：火墨水按通常的提纯会落到预警的红橙上，琥珀 1/.48/.08 又与本人电的黄太近）；
  预警为深红 1/.07/.045、芯为红热 1/.34/.20（从不用本人的暖白芯），与本人火相差约 16° 色相（火与电约 29°）；无效红。
  近白的本人标记（无元素）在浅色铺地上会把所有通道一起抬亮成一片奶白：pass 按标记下方画面亮度（`PalePlate`，亮度 .28→.62）只对近白标记削弱弱于线条强度的软光（光晕、填充、光幕）、去掉约 85% 地面光并加深暗底（`WhiteOnPale`；扇形的次要落点只靠软灵丝成形，保留灵丝、只减半地面光），靠暖白实线与暗底取对比；有色标记与暗地面不变。
  本人与预警首先靠结构区分（第 4 轮，所有元素与色盲玩家都成立）：预警的边界是断开的危险虚线外缘（每 18 px 一段、亮 60%）加紧贴内侧、向前流动的斜纹警示带（`hazardEdge`），并有裂纹蓄力与 24 段倒计时，
  不画本人的 12 刻度环与环绕火花；本人永远是连续干净的外缘、活体灵丝、轨迹与暖白芯。预警首帧即满强度（不渐显），出现后约 0.15 s 有一道从外向内收拢到边界的弹入环（`POP`，表第 2 列 w 为预警的出现秒数）。
  蓄力按真实时长驱动并提前一帧画（`FMark::RunSeconds`：前摇整段 `FGroundWindup::WindupSeconds`、落点为本端首次看到的整段预警 `ReadGroundIndicator` 的 `OutSpanSeconds`），
  所以只有 5–6 帧的前摇也从近空单调扫到满，最后一帧正好满、下一帧播释放；落点从出现起一次扫完整段预警（不再只在最后一秒才开始、不跳）。
  释放只在真正打击的形状上播放：投掷 / 方向技能前摇时施法者脚下的点缀环与重击环不播（`FMark::bRelease`，自施技能的环照播），落点在落地处播，锁定在被锁者脚下播。
  精确准星的核心光降为 .06，本人灵丝的地面光在准星内侧只延伸 14 px（`FIN`），白色准星在最亮的路面上也看得出括角、十字与中心点。
  开发版控制台变量实时调参：`ld.Aim.PxPerCm`、`ld.Aim.Opacity`、`ld.Aim.Gain`、`ld.Aim.LineWidth`、`ld.Aim.Halo`、`ld.Aim.RimGlow`、`ld.Aim.Fill`、`ld.Aim.Underlay`、`ld.Aim.Margin`、`ld.Aim.Curtain`、`ld.Aim.Motes`、
  `ld.Aim.ForceCharge`（-1 无，0–1 强制蓄力，小于 -1.5 关闭）、`ld.Aim.OwnAsThreat`（把本人施法按他人预警显示）。
  他人的预警贴花沿用地面线框的视野规则（`Footprint.CurrentBits`）：通道裁到最后一个在视野内的点，作用圈与扇形只在圆心 / 顶点可见时画出。
  本地角色长按瞄准或前摇期间双手骨骼挂点（`hand_r`/`hand_l`）各挂一个 0.2 倍 `NS_Electric_Orb`（`ULDHumanoidVisualComponent::UpdateHandCharge`），松手后自然熄灭。
  松键后本人前摇的地面预警与本人飞行中弹体的落点同样画成这些贴花（`LDWorldLabels::CollectOwnGroundMarks`），贴花生效时地面层不再为它们画屏幕线框。
  全部挂在本机独立的可见表现 Actor（不复制、不碰撞、不影响导航、不投影；控制器隐藏所以不能挂在它上面），在 `TG_PostUpdateWork` 同帧更新；材质缺失或贴花不渲染时退回 `LDWorldIndicatorStyle::BandedLines` 屏幕线。
  实机截图与视频：`Scripts/CaptureAimPreview.ps1`（PNG、`AimShowcase.mp4`，以及四种投送各两种视角、亮路面与阴影各一遍的 30 fps 序列：瞄准→前摇→出手→释放；
  他人视角由 `LDWorldLabels::bDevOwnAsThreat` 把本人前摇与落点按预警画出，锁定预警按同一标记手放在目标脚下）；`-Review` 生成不含 NoAI 与禁止 AI 输入素材的审阅集。
  快速检查（默认只出关键帧 JPEG，不录序列、不做 showcase、不调 ffmpeg；每个单元格单独判定，前提不满足记为 skipped 不拖累其他格，报告 `AimCapture.json` 含各阶段与各格耗时）：
  ① 改一个指示改动后只看一格：`.\Scripts\CaptureAimPreview.ps1 -Review -Only ground_own`（格名：四种投送 `ground|directional|targeted|self` × `_own|_enemy`，加 `_dark`、`_enemy_real`、`self_own_real`；
  `q_fan`、`e_corridor`、`attack_move`、`q_cast`、`w_self`、`cone`、`reticle_invalid`、`palette`、`objectives`、`idle`；`element_fire|water|shock|chill|rot`、`reaction_fog`、`reaction_overload`、`icons`、`board`）；
  `palette` 一张图并排比较本人六色（白与五元素）与同形预警，下方一行白色四种投送，再到阴影里拍一张白色一行与火 / 预警一对；
  `_enemy_real` 把首帧抓到的预警按各自真实时长（`FMark::RunSeconds`，30 fps）重放到消失与释放：定步长截图时中继的播放时钟走墙钟，现场预警会快进闪烁，不能拿来看时序；
  `self_own_real` 走真实按键（`PressSkill`），看自施范围在施法期间的保持与淡出；
  ② 交付前门禁：`-Smoke`（固定 8 张：四种投送本人视角、他人视角的地面预警蓄力到 35%（裂纹）、指示亮着时被打死单位的起雾与活着单位的过载、技能栏裁切；总是 `-Review`，覆盖写入 `Artifacts/AimSmoke/` 与 `smoke.html`）；
  ③ 给 PO 的完整视频：`-Video`（全部 30 fps 序列、8 s showcase 与 mp4，可配 `-Only`）。不带开关时是全部格的关键帧。
  `-Smoke` 每次都与本机已接受的一组（`Artifacts/AimSmoke-Accepted`，`Scripts/AimSmokeCompare.py`）比较：超出两次同构建运行噪声的静帧判为变化、旁边出热力图并让本次失败；人看过确认是预期改动后用 `-AcceptSmoke` 接受。为让各次运行可比，探针固定热点为传染（不动视野与身体），并在截图期间不显示个人通知行（DEV 请求的“测试模式”提示）；过载爆发的粒子每次随机，探针在其旁写 `22_Reaction_Overload.mask.json`（爆发的屏幕框），比较时剔除该框，爆发是否出现由该格自身的层检查（`N_ExplosionAir`）把关。整帧均值看不出单个指示的色相或缺失，所以探针在每张投送关键帧旁写 `<名>.marks.json`（该帧每个指示的屏幕框，不含脚下站位圈；反应两格的爆发与雾每次随机，不写），`-AcceptSmoke` 一并接受；比较时在每个已接受的框内对比平均色的色相 / 饱和度 / 明度与边缘能量（`MARK_LIMITS`），指示数量、种类变了或框移动也算变化（同种指示按最近的框配对，扇形落点的顺序每次可能不同）。
  `Verify.ps1` 在改到指示 / 反应 / 技能栏图标相关路径（`LocalVerification.py` 的 `AIM_LOOK`）时自动加跑 `-Smoke`；只改 `AimTargetMaterial.hlsl` 时先用 `Scripts/CheckAimShader.ps1`（Windows SDK 的 dxc 编 SM6，再用 fxc 按打包时 D3D11 / SM5 的编译器编一次，约 3 秒，不开编辑器）编译检查（fxc 曾在整条 pass 上栈溢出、拖垮打包烘焙；SM5 下描边内部的流纹因此不画，见 `AimTargetMaterial.hlsl` 的 `fringe`），
  材质比源旧时重生成（`ImportAimDecal.ps1 -Target`），不做 C++ 构建。
  ④ 帧开销：`-Perf [-Width 3840 -Height 2160]`（不限帧、关 vsync，固定镜头下各场景采样并各做一次 ProfileGPU，得出本 pass 自身的 GPU 时间）；改着色器时加 `-AimReference <参考材质包>`
  （`ImportAimDecal.ps1 -Target -TargetName M_LDAimTarget_Ref -TargetHlsl <旧代码>` 生成），在关掉时域来源的暂停帧上逐像素对比新旧材质。
  任一模式加 `-Rhi dx11` 跑 D3D11 / SM5 回退（只有 DX11 显卡的玩家走这条；2026-12-20 打包版实测：指示正常显示，pass 自身 GPU 时间约为 DX12 的 1.6 倍）。结果与方法见 `Artifacts/ux-candidates/aim-vfx-redesign/perf/README.md`。
- **飞行物、目标与回馈的立体表现**（AAA 去白模，PO 2026-12-19）：普通飞行物不再是横躺的引擎圆柱，而是一颗 0.32 倍 `NS_Electric_Orb` 能量球；`ULDFlightTrailComponent` 的拖尾不再是一串实心球，
  而是一条按原 `LDFlightTrail::Layout` 长度与粗细拉伸、向后流动的发光丝带（`SM_LDAimRibbon` + `M_LDAimWall` 丝带模式）；飞行物区域轮廓与扇形改由 `M_LDAimArt` 贴花（Cobalt 细环，扇形按半角裁剪）印出，
  贴花不可用时才退回方块折线。出手时手部的实心小球（`Burst`）不再显示。空投预告的方柱换成天降光柱（`SM_LDAimCylinder` 半径 38 cm、高 900 cm，向下流动、向上淡出），
  空投圈与决战 / 交章 / 闸门等地面圈换成 Cobalt 细环贴花加 60–70 cm 能量光墙；原方块弦线组件保留布局与可见性规则（规则与检查读取它们），只是不再渲染。
  本地 3D 冲击特效可用时（`ULDImpactFxSubsystem` 存在且可渲染），升级的屏幕折线圈 / 光柱与普攻命中的放射折线不再绘制，由 Niagara 升级特效与命中火花承担。
  技能飞行物（`NS_Perfect_Projectile1`）的 `Core_Light` 发射器在每个飞行物组件上关闭（`SetEmitterEnable`，不改资产）：它的点光半径是粒子半径的 500 倍，
  出手头一两帧把整片路面洗白、只被墙影截断（E / 定向技能出手时的白色闪屏）；飞行物仍由核心网格、辉光、火花与烟呈现。
- **本人技能单一颜色**（PO 2026-12-19「基础技能需要consistency，如果带元素属性则可以考虑变色」）：本人一个技能从长按瞄准（地面法阵、抛物线弧、光墙、双手聚能）、快按快印 / 自施瞬闪、
  松键后的前摇地面预警与头顶吟唱条，到飞行中的落点法阵，全程只用 `LDHudNext::OwnSkillInk(元素)` 一种颜色：瞄准指示无元素为白色（`LDAimDecals.cpp` 的 `AimOwnWhite`；其余无元素部件仍为基础奥术青 `LDInk::AimPlain`），火橙红、水深蓝、电亮金、冰淡冰青、
  腐毒绿；元素取该技能能力自带元素，否则取已装卡牌的主元素（`LDHUD::OwnSkillElement`，前摇与落点经权威 `ActionEntry` 与最近一次本人施法取同一元素），无元素时绝不出现阵营绿。
  Cobalt 光晕 / 新星按同色选系：无元素、水、冰用蓝色 Seraph，火、电用金色 Radiant，只有腐用绿色 Dawn；双手聚能无元素与水冰用 Cobalt 青色闪光、火用红宝石闪光、电用 `NS_Electric_Orb`、
  腐用毒刺。他人与野怪的危险预警（如扇形威胁）保持原威胁色，不受本人技能色影响。
- **前摇聚能与出手脉冲**（`ULDHumanoidVisualComponent::UpdateWindup`）：前摇至少 0.2 s（`WindupGatherMinSeconds`）的公开施法在施法者脚下播 Cobalt VFX Starter 的 Niagara 光环，
  按施法者技能的单一颜色选 Holy 光环（无元素 / 水 / 冰 `_Seraph`、火 / 电 `_Radiant`、腐 `_Dawn`；重招 0.85 倍，其余 0.6 倍），随前摇进度从 0.8 倍长到满并乘混战 `EffectScale`（下限 0.5）；出手、取消或被替换时
  `Deactivate()` 让已有粒子自然消散，不硬切。短于 0.2 s 的即发施法（如 127 ms 自施 Q、150 ms 自施 W）在出手那一帧于脚下播一次同色系的 `NS_CVX_Holy_Holy_Nova_*`（
  0.45 / 0.6 倍乘同一混战倍率）。该包是 Fab 标准许可，只放本机（`fab-cobalt-vfx-starter`）：这些系统不引用任何 Sound，包内音效不会播放（§0 第 4 条）；
  缺失时不显示并记一次 `LD_WINDUP_FX_LOCAL_ONLY`。
- **吟唱读条**（`LDHudNext::PaintCastBar` / `PaintCastRelease` / `PaintCastSnap`，本人头顶与别人头顶共用）：斜切双层金属暗框与四角 L 形卡扣、暗槽、元素 / 读条色三段渐变填充、
  两条斜向扫光带（重招更快）、25/50/75% 暗刻线、顶部玻璃高光线与呼吸脉冲的亮前沿刀锋；墨色为施法读条色向主元素色偏 65%（`CastBarInk`）。重招按公开 `Commit` 标记判定（与别人头顶一致）；
  本人读条从服务器的真实起手时刻（`FLDCombatCueFacts::ActingStartedAtMs`）起算、110 ms 以上就显示，读条显示中服务器确实释放了这次技能（`ReleasedAtMs` 变化且不是普攻）才白闪 0.24 s，
  换命或离开世界清零；被冲刺取消时沿斜缝裂成两截旋转下坠，裂缝先白闪并飞出三颗火花。均为 Slate 手绘 UI（非世界特效）。
- **钉墙火花与闷响**（Phase 2C，`ELDObservedBodyHitFx::WallPin*`，只发给看得见被钉身体的观察者 `ForEachBodyFxViewer`）：都播撞墙身体事件 `PlayerWallImpact`，
  再按材质叠一层现有素材（`LDSliceVfx::WallPinLookOf`）：水泥墙 `DustRing` ×0.3 灰尘，栏杆（金属栏杆、铁栅、铁门、灯杆、篮架、集装箱、船）`LightningHit` ×0.3 火花，筑墙 / 书包 `DustRing` ×0.22 碎屑。
  材质由被撞组件判定（`ULDCharacterMovementComponent::SurfaceOf` → `LDCombatSourceRules::WallSurfaceOf`）：书包阻挡体算筑墙；被撞组件或其 Actor 带 `LDSurface:Rail` / `LDSurface:Concrete` 标签时按标签；否则按静态网格名的整词（按 `_` 与小写转大写处切分）含 fence、rail、railing、guardrail、gate、iron、metal、steel、lamp、pole、hoop、container、ship、grille、grate、hydrant、car、sedan、van、truck、bus 算栏杆（碰撞盒取其 Actor 根网格的名字），其余（楼房、围墙、石头、地面、无网格的阻挡体积）算水泥墙。挡不挡视线与材质无关（L_Demo 的楼房不挡 LDVision 通道，视线靠地形高度）。未实机验证。
- **免控霸体与抵抗火花**（P1-D，`ULDHumanoidVisualComponent::UpdateImmuneStance`，挂在 `UpdateStates` 的 Guards 循环之后）：身体处于「急眼了」守护期或 ST-01 预算免控期
  （公开 `CueFlags` 的 `ProtoAgencyGuard` / `ControlImmune`，本人读 `OwnProtoFlags`，`LDObservation::HoldsControlImmunity`）时，
  每 0.25 s 叠一层持续 0.5 s 的琥珀金 `bShell` 边光壳（`LDHitVfx::ImmuneLookOf`，复用 `BodyGlowMaterial`，两层交叠不留空档），脚下贴地一块 130 cm 的六边形重锚底座
  （复用命中图层材质 `M_LDHitLayer` 与 `hit_hex` 遮罩，`ULDImpactFxSubsystem::MakeLayerPaint` / `LayerPlane`，每帧放到 `FloorUnder` 脚下）；他人身上 ×0.75 亮度，特效强度为 0 时不画。
  免控期内被推不播受击后仰片段、不加推力倾斜（`PlayClip` / `Animate`），位移本身照常显示。被抵抗的硬控 / 推动或被复活保护抵消的敌对命中（`EventResisted` / `EventImmune`）
  在胸口爆一团无烟、下坠的金色火花（`LDHitVfx::ImmuneSparksOf`，复用 `Strike` 预设改色），声音见[音频与手感](AUDIO_AND_FEEL.md)；这两个事件只发给看得见来源的观察者，
  见[视野与界面手册](VISION_AND_UI.md)。只复用现有材质、遮罩、壳与粒子，未实机验证画面。
- **迷雾消隐剪影**（P1-D，`ULDImpactFxSubsystem::FogSilhouette`）：单位离开视野时复制它当前姿态成一具冷灰蓝 `bShell` 边光剪影（`LDHitVfx::FogSilhouetteOf`，无纹理，
  减少特效只压暗不关），剪影不属于任何身体（`FLiveGhost::bFree`，代理销毁不清掉它），沿最后显示速度（`FogSilhouetteDrift`，上限 1000 cm/s）滑行 0.25 s 淡出后回到对象池。
  规则见[视野与界面手册](VISION_AND_UI.md)。未实机验证画面。
- **动作化构筑牌**（Phase 2E 第 2 部分，`ELDObservedBodyHitFx::Card*`，只发给看得见该身体的观察者）：全部复用现有系统重新着色、缩放和定时（`LDHitVfx::CardFxLookOf`，`LDPlayerController` 渲染）：
  碰瓷 / 打回去冷白环带 + 小电火花；铁头功脚下红色危险框 0.5 s；回春碎裂为绿色碎片；护身破盾淡白气浪 + 尘环；揍人续命粗红挥弧；
  一群人一起挨琥珀冲击环 + 重尘环；补一脚的追击被补上时环碎成橙色碎片（`CardJuggleBreak`）；手感火热金色暴击；连珠炮每发小枪口火花；吨位碾压脚下尘印；脑子转得快青色电弧。
  再给我来一下在目标脚下用两道地面笔划（`LDHitVfx::RefreshCrossOf`，切片纹理 `ChainBScorchDash`，先后各 0.12 s 喷出）画金黄「×」，留在原地持续到标记的 4 s 结束。
  持续类身上牌效（Phase 2E 第 3 部分）跟随身体：回春 2.5 s 翠绿标记与补一脚橙色追击环（`RingNext`）由公开 `CueFlags` 的 `MendAura` / `ChaseRing`
  驱动（服务器 `LDCombatSourceRules::CardAuraFlags`），`ULDHumanoidVisualComponent` 每帧把循环特效放在脚下地面（`LDHitVfx::CardAuraLookOf`，他人身上 ×0.75 亮度），
  位清掉的那一帧消失；回春被选手直击打断时位清掉并播碎片，追击环在追击窗口（空中或落地 0.75 s）结束或被补上时消失。
  P3-C（FFA 回春，`LDHitVfx::CardAuraLookOf(Flag, bOwnBody)`）：只有施法者本人看到自己脚下 70 cm 的翠绿虚线环（`RingNext`）；他人身上只是贴着脚踝、直径 60 cm 的淡翠绿微光（`OwnMark` 的柔光盘，强度 1.1），
  绝不画成别人会误读为加速垫或区域的地面绿圈。“向内收拢上升”的虚线运动需要改 `RingNext` 资产，当前只复用其静态虚线；`ULDHumanoidVisualComponent` 改用这个重载之前仍按旧外观绘制。
  本人的「重锤」小标、操作条青色电弧与瞄准预览金色刻线见[视野与界面手册](VISION_AND_UI.md)。表现参数在 `LDHitVfx`（`CardFxLookOf`、`CardAuraLookOf`、`CrossStroke*`）与 `LDHUD.cpp`（`HudQuickWitArc*`、`HudSweetTick*`）。
  `Scripts\CaptureDemoArt.ps1 -VfxProof cardlooks` 在演示图舞台身体上检查两种环出现、随身体移动、碎裂即消失与「×」4 s 后释放（只是表现探针，不是画面验收）。未实机验证画面。
- **反弹窗口与反伤**（schema 51，2026-12 手感包，`ld.Feel.Legacy 1` 时两者都不画，与其他 `LDMechanicFeel` 表现一致）：
  反弹窗口由公开 `CueFlags` / 本人 `OwnProtoFlags` 的 `ReflectWindow` 驱动，`ULDHumanoidVisualComponent` 与回春、补一脚同一套脚下循环（`LDHitVfx::CardAuraLookOf(ReflectWindow)`）：
  碰瓷 / 打回去同色的冷白 `RingBand` 环带，半径 85 cm（比回春翠绿环宽），他人身上 ×0.75 亮度，窗口结束那一帧消失。
  反伤回敬攻击者时（攻击者身上提交了 `bReflect` 命中且掉血或掉盾），服务器 `ALDCombatDirector::NoteThornReturn` 发 `ELDMechanicFx::ThornReturn`（`ALDGameMode::ShowBodyMechanicFx`，只发给看得见攻击者的观察者，持刺者本人按「推动者」得聚焦外观）：
  攻击者胸口背离持刺者方向迸一簇锈红 `RamHit` 短条纹和一点 `CritBurst` 火花（不用 `ShardBurst`：它不吃染色，晶片散满半条街）、一声短促 `HitBasic`、身体短停；大小随回敬伤害占攻击者最大生命的千分比（`LDObservation::ThornStrengthOf`，约 8% 起满档），只有攻击者本人有镜头小抖。未实机验证画面。
- **方向技能弹道的速度外观**（`FLDObservedProjectileView::FlightVisual` 第 2–3 位，服务器按整段弹速比该槽白板裸速与 `PRESENTATION.Flight*` 分档，`LDSkillCraft::FlightTierOf`）：
  只用现有资源参数化（`LDSliceVfx::FlightTierLookOf`，代理 `ALDObservedProjectileProxy::PresentFlightTier`）——重慢（低于 0.8×）飞行体横向加粗、沿途每 70 ms 在地面落一个小 `DustRing` 尘烟；标准（0.8×–1.25×）是原样的 `特效_方向技能_飞行`；
  破风（1.25× 起）飞行体变细、身后拖一段金色 `DashWake`；超音速（1.6× 起）更细、拖白金尾迹，出手处（从起点看见时）横向爆一圈 `DustRing` 烟环。
  飞行系统只公开 `User.ProjectileSpeedCmPerSec`，颜色无法直接改，故“金锥”由金色尾迹层表达；只改横向缩放，核心沿飞行方向的运动不变。尾迹与尘烟算装饰，受 `DecorShown` 预算与特效强度约束。
- **四类地面几何语法**（P3-C，`LDGroundRing`，只用现有立方体、`M_Character` 与已生成的 Niagara 系统，不新增资产）：不靠背颜色，靠形状与高度 0.1 秒分清该踩还是该躲。
  ① 争夺目标圈（中心喷涂圈 `ALDCaptureMarker`、交章 250 cm 栈桥 / F3 卸货口、迷你旗、擂台，`ALDShowdownRingMarker` 按 HUD 的圈键 `LDGroundRing::GrammarOfKey` 判为 `Contested`）：
  在批准半径内侧铺一条静态暖金 #FFD23D 双轨底座（`BaseTrackTransforms`：外轨外缘恰为批准半径、宽 5 cm，内轨再向内 14 cm），整体抬高 `BaseLiftCm` 4 cm 盖过地面墨线与元素贴花，火海压到脚踝后不再被吞没；
  ② 危险 / 封锁区：持续火海见 §0 表（主喷口压到脚踝 ≤ 25 cm，边缘稀疏半身火舌，遵守本地特效强度）；FFA 中他人来源的地面状态（`ALDObservedGroundProxy`，按 `OwnerSeat` 与本人座位 `IsEnemyField`）
  与他人技能区域（`ALDObservedProjectileProxy`，`!bOwn`）在外缘外 4 cm 加一圈 2 px（5 cm）危险红 #E8002E 暗焰裙边（`SkirtOutline` / `SkirtRed`）；
  画地为牢：区域盖住被区域暂停的交章读条（`bDeliverHeld` + `FLDCarrierPingView::bZoneHeld`）或被冻结的喷涂圈时，沿区域边缘立 40 cm 立面矮栅（`FenceTransforms`，柱 + 顶栏，区域本色）。
  观察协议没有公开“这是画地为牢区域”的标记，这是按公开暂停事实反推的过渡做法，同一处若叠着别的区域也会被画栅，正式做法需要观察协议公开区域标记；
  ③ 增益 / 地形装置：终局加速带不画圆圈、不再用引擎方块拼白模，改为一块雾港街道改装气压导流板 `SM_LD_SpeedPad`（`SourceData/VFX/Blender/slice_props.py` 生成，`LDSliceVfx::EMesh::SpeedPad`，
  `ImportDemoArt.ps1 -Mode ImportVFX` 导入）：超低贴地切角暗铁甲板（边缘 3 cm 斜坡不绊脚）、铆钉侧翼与进气百叶为 Body（`M_Character` 暗铁 `RunwayIron`）；三组内嵌前掠流线双折光槽、两条边灯线与出风鳍片为 Trim，
  用切片材质 `M_LDSlice` 读 `tex_slash_edge`：光槽 UV 落在白热芯（Core = 薄荷青 #2DD4BF），鳍片与边灯落在墨线带（Ink = 街道金 `RunwayGold`），两处 UV 都选在 V 翻转前后读值相同的行；
  Trim 以 `RunwayBreath`（0.8 Hz，1–1.8 倍，本机降特效时减弱、关特效时不动）呼吸。导流板沿服务器落座时给出的路面前进方向与坡度摆放（`FLDShowdownView::BoostPadForwards`、`LDGroundRing::RunwayAlong` /
  `RunwayPlateRotation`；没有时退回 `RunwayForward` 的「喷涂圈经此垫绕路最少的交章门」方向；不写死坐标，`L_Demo` 正北是世界 −Y），+X 即加速方向；板上再沿路面贴地吹一道低空 `DashWake` 气流（按本机特效强度，关特效时不放）。
  导流板未导入时由一张贴花顶替（`MI_Vfx_Decal_Simple_Circle4` 父材质 `M_Vfx_Decal_Simple` + `T_Vfx_Mark_Arrow01` 双人字，青色箭头压在略大、向后错开的金色底纹上），两者都不碰撞、不影响导航与投影；
  落座规则见[关卡创作约束](../LEVEL_AUTHORING_CONTRACT.md)。FFA 回春见上条；
  ④ 声呐脉冲环由界面层 `LDWorldLabels` 绘制（本批未改），目标是冷蓝白 #93C5FD、1.5 px 单线、扫过即散、不铺地，见[视野与界面手册](VISION_AND_UI.md)。全部未实机验证画面。- 前摇与释放层由 `LDSliceVfx::CastLayers` 合成，层数有上限；他人看到的前摇与本人完全相同，只减装饰层。
- **目标道具**（Phase 5A，`LDObjectiveProps`，美术目录 `FLDArtResolved::FindProp` 的成品道具，按真实厘米 1:1、底面中心为原点；`OnFootprint` 兜底把不在底面中心的模型摆回足迹中心）：
  全部纯表现——不碰撞、不重叠、不影响导航、不投影、不收贴花，只读公开视图摆放；某件道具不在目录里时保留它之前的外观，并按道具各记一次 `LD_OBJECTIVE_PROP_MISSING`（Display 级），规则与半径一概不变。
  ① 终局徽章 `p5a_emblem_spraycan`：无人持有时由 `ALDEmblemMarker`（`ALDGameState::SyncEmblemMarker`）在公开落点上方悬浮 38 cm、上下浮动 7 cm、每秒转 55°，`Flash` 金色呼吸发光（`EmblemHover` / `EmblemGlow`）；
  被持有时改由持章者的身体（`ULDHumanoidVisualComponent::IsCarriedShown`）背在身后（最长边 34 cm、斜挂 18°，金光减半），F3 黑箱 `p5a_escort_case` 同样背成约 52 cm 的小箱（`BackMount`：薄边贴背、离身体中线 15 cm、跟随身体朝向、前倾与体型）。
  只有本机观察者已经看得见的身体才背：本人身体，或本机视野中继在当前观察帧里正呈现的选手代理（`LDObjectiveProps::WearsCarried`，SC-06）；迷雾外、未呈现、倒地木偶都不画，持有者是谁只读公开视图。
  ② 交章点 `p5a_gate_turnstile` 与 F3 卸货口 `p5a_escort_dock`：`ALDShowdownRingMarker` 按圈心认出交章门或已开放的卸货口，在圈边朝圈心立一台（`EdgeFacingCentre`；交章门立在朝喷涂圈一侧，卸货口立在朝黑箱起点一侧，高度贴可走地面）；
  读条进行中门体 `Flash` 快速鼓动（交章金、卸货口绿），被别人在圈里压住时慢闪危险红（`GateRead` / `DockRead` / `ReadGlow`）；终局只有一个交章门时才亮，因为读条不公开门号；开放的卸货口平时留一层淡绿灯。
  ③ F1 迷你旗 `p5a_miniflag_banner` 立在旗圈中心，名字含 cloth / banner / tint 的材质槽染成当前独占喷涂者（没有则为胜者）的席位色，无人时为中性米白（`FlagTint`）；模型没有这类槽时改用该色的淡 `Flash`。
  ④ 天降外卖：目录的空投道具已是 `p5a_airdrop_bag` 时直接用它的足迹变换，否则找到外卖袋就把它摆在落点足迹中心，都没有时仍是原木箱；F3 黑箱落地时为 `p5a_escort_case`，缺失时退回空投木箱。
  ⑤ 快递柜：`ALDLockerMarker`（`ALDGameState::SyncLockerMarker`）在每个公开在场的快递柜位置立 `p5a_locker_smart`（正面朝旗杆），冷区肥柜为 `p5a_cold_locker`（缺失时用普通柜体加更亮的冰蓝灯代替，仍和普通柜分得清）；
  未开时门灯常亮（普通柜橙、冷区柜冰蓝），有人在开时快速闪；在关闭时刻前离开公开视图的柜子判为已被打开（`LockerOpened`），留在原地压暗到一半、歪 7° 下沉 1.5 cm，直到本段野外结束；到点消失的直接撤掉。
  ⑥ F2 擂台围栏 `p5a_arena_fence`：`ALDArenaFenceMarker` 用约 240 cm 一段的横幅围栏首尾相接围满批准半径（`FenceSegments`：每段是圆上相邻两点的弦，段数 `ceil(2πR/240)` 且不少于 6，段长不超过模型），接缝处留亮色小帽；
  预告期是 26 cm 矮桩，开打时 0.6 s 升到满高；缺道具时仍是原来的 32 根立柱加两道横栏。全部未实机验证画面。
- **素材包系统**作为一层播放：`ULDImpactFxSubsystem::PlayPack(LDSliceVfx::EPack, …)`，路径表 `LDSliceVfx::PackPath`；只改整体缩放、公开的 User 参数与按名字关闭发射器（`PackMutedEmitters`），
  缺失时记一次 `LD_PACK_FX missing` 并跳过。按路径加载的素材不会被引用带进打包：新增 `EPack` 时把它的目录加进 `Config/DefaultGame.ini` 的 `DirectoriesToAlwaysCook`。
- **Phase 5A 道具外观**（纯表现，权威身体、碰撞、视野与投射物合法性 SC-06 不变；缺任何一件都记一次日志并保持原外观）：
  ① 投掷物：`LDThrownProps::PropOf` 按外观与主元素选目录道具（`FLDArtResolved::FindProp`）——袜子（含回收）与腐蚀元素的粉笔投掷用 `p5a_thrown_sock`，火用 `p5a_thrown_thermos`，水 / 冰用 `p5a_thrown_boba`，
  电用 `p5a_thrown_stool`，其余粉笔（含回收）用 `p5a_thrown_chalk`；道具以原点为中心、+X 朝飞行方向，按目录尺寸、自带材质画在 `ObservedChalk` 上，尾迹与爆点不变；
  目录缺件时仍是原圆柱 / 外卖盒。观察协议对粉笔投掷没有公开“重型物理投掷”标记，凳子只由电元素触发；原圆柱不旋转，道具也只沿朝向、不自转。
  ② 休整弹簧假人：观察单位带 `bRestDummy` 时，`ALDObservedEntityProxy` 把 `p5a_rest_dummy`（底部居中）挂在身体内枢轴的脚下（`ULDHumanoidVisualComponent::SetStandIn`），
  原怪物身体、穿戴件与球只停止渲染，仍负责姿态、拾取、标记与命中特效；假人材质跟着身体受击闪光，受击后绕底座摆动 0.6 s（6°、3.5 Hz，待验收）；推出圈由界面层照旧绘制。
  假人倒下不留怪物尸体、离开视野不留怪物剪影（元素状态的边光壳仍按隐藏身体的姿态生成，未处理）。
  ③ 篮球与栓绳用本机 NoAI 素材（只按软路径与名称加载，见[第三方素材](THIRD_PARTY_ASSETS.md) §2，`LDLocalArt`）：`ULDBasketballAnimInstance::Bind` 在有 `SM_P5A_Basketball` 时换下导入时绑定的引擎球体，
  去掉覆盖材质、按标定半径 `BallRadiusCm`（12 cm）缩放；连体婴栓绳在有 `SM_P5A_CautionTape` 时改画警戒带：每段严格取网格自身沿 X 的长度、不拉伸，段数为弧长除以段长取整
  （`LDTetherRope::TapePieces`，1–32 段），整串居中，两端最多差四分之一段、落在髋部身体内；带面朝上、宽度水平。警戒带用自带材质，不再有麻绳的粗细与颜色绷紧提示，只保留垂度。
  缺本机素材时分别保留球体与三股圆柱麻绳。全部未实机验证画面，外观由用户验收。
