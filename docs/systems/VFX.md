# VFX 手册：美术方向、批准目录与生产流程

所有视觉特效遵守 [Niagara 强制规范](#0-niagara-强制规范)。界面的直播风格见[视野与 UI](VISION_AND_UI.md)，不用于世界空间特效。
视觉基准在 `docs/systems/vfx/`（LFS）：`approved/` 只放用户批准的版本，`rejected/` 放禁用语言的反例。

## 0. Niagara 强制规范

1. **所有项目视觉特效使用 Niagara。** 战斗、场景、环境与界面中的视觉特效都由 Niagara System 播放。粒子、网格渲染、拖尾、材质参数、发射、动画与生命周期等特效逻辑由对应 Niagara 资产负责。贴图、材质和网格可以作为系统的渲染依赖。
2. **所有特效触发接入 Niagara。** 每个特效都要能从实际触发入口追到对应 Niagara System，或追到持有该 System 的特效蓝图。施放、释放、命中、状态开始或结束、场景交互等事件通过这个绑定创建、更新或停止 Niagara 实例。玩法代码负责事件、视野授权和动态输入，例如位置、朝向、目标与持续时间。发现旧粒子、程序绘制或独立网格组件承担特效表现时，将其触发与表现一并迁移到 Niagara。
3. **所有在项目中接入的 Niagara 资产按用途用中文命名。** 在内容浏览器里能按中文用途搜到系统、独立发射器、模块、模板及关联的特效蓝图。名称注明技能、事件或场景及表现阶段，例如 `普攻_普通命中`、`发射器_火花落地`、`蓝图_闪电链命中`。第三方源包可保留原始名称，项目使用按中文命名的接入资产。
4. **正式触发读取可编辑资产。** 运行时绑定指向正式可编辑的 Niagara 资产或蓝图，视觉默认值和配置保存在这些资产里。程序可更新声明过的运行时参数；生成器、初始化代码和旧表现路径须保留美术已保存的配置。生成资产可以作为制作来源，发布的可编辑资产放在自动覆盖或清理的目录之外。修改对应 Niagara 或特效蓝图并编译保存后，通过同一个入口再次触发就能看到改动，无需改 C++ 或重新导入。打包版随重新烘焙和打包使用新资产。

验收时，从真实玩法、关卡或界面的入口触发，核对对应中文资产。分别调整 Niagara 的可观察参数与关联蓝图的绑定或公开配置，保存后重新触发，确认两种编辑都能影响最终效果。

角色战斗事件的绑定放在 `/Game/Lockdown/Art/VFX/Niagara/Effects` 下的 `特效_角色升级`、`特效_净化`、`特效_过载`、`特效_破盾`、`特效_暴击`。每个资产的 Explicit Assets 列表直接引用原始 Niagara System，并将其纳入烘焙。升级从角色脚底播放，其余从目标胶囊中心播放。同一列表中的所有层在同一帧、同一位置启动。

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

地面电场与导电反应的溅射场共用，各按自己的权威半径绘制。边是一条连续的活电带加外侧暗琥珀阴影边（日照地面上保证对比），明灭只降到约三分之一亮度，危险边界始终连续；
内部是低对比的电裂网（`field_web`、`field_energy_noise`，脚本 `slice_field.py`），靠近边缘淡出。他人的场边界与自己完全相同，只减装饰。
可推广的是“边界承担战术信息、内部只承担氛围”的分工；碎裂电纹、跳弧、电裂网是电专属。

## 3. 生产流程

`Blender 源资产 → 资产清单 → 导入 commandlet → 材质 → Niagara → 玩法事件 → 实机验证`

1. **Blender**：`SourceData/VFX/Blender/slice_*.py`，Blender 5.2.4 无头、固定种子、字节可复现；脚本开头设 `sys.dont_write_bytecode = True`，否则 `__pycache__` 会被导入白名单拒绝。
   输出到 `SourceData/VFX/Slice/`（LFS）。贴图约定：RGB 是辉光遮罩（0 墨、0.6 元素色、1 白芯），A 是覆盖率，线性。
2. **清单**：`python -B SourceData/VFX/Blender/slice_manifest.py SourceData/VFX` 重算 `vfx_slice_assets.json`；导入器只接受清单里登记、且列在 `LDSliceVfx::ETex` 里的贴图。
3. **导入**：`.\Scripts\ImportDemoArt.ps1 -Mode ImportVFX`（导入贴图 → 生成材质 → `LDDemoVfxNiagara.cpp` 生成系统）。`Validate` 检查引用、清单登记与混合模式。
   资产字节每次不同（引擎随机命名 SetParameters 模块），可复现性看导入日志的结构摘要 CRC。
4. **所有权**：游戏使用 `/Game/Lockdown/Art/VFX/Niagara/Effects/` 里的中文资产，编辑器内修改保存即生效。`Niagara/Generated/` 归生成器所有，每次导入重建并清理；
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
- **造物互动**：书包或陷阱引爆是一条短命的 `CreationBurst` 记录（带元素）；自己的造物被挪动、弹回、粘附、被电链跳到时，记录带 `Cue` 与起点 `CueFromCm`；
  身体被架势弹回或被附着认领是单位的 `EventCue`；穿过胶带或连线吃到的命中带 `Threaded` 标志。表现全部复用现有系统与声音，映射在 `ALDObservedProjectileProxy::PlayCue`、
  `ULDHumanoidVisualComponent::SetBodyEvent` 与 `LDAudioFeel::CreationCue`。墙、书包与封条的记录带所属释放的元素，代理沿线在地面上循环播放身体元素状态的同一套系统（`LayElements`），这些循环与区域内部装饰一样计入 `LDImpactFx::DecorShown` 的预算。
- **参赛者阵亡**：死亡提交时移除角色并向所有在局客户端广播一次地面位置、法线和飞溅方向。本地立即运行可编辑的 `NS_玩家阵亡_血爆`，由当前视野控制整套系统的渲染。视野外的系统继续按资产时序运行，视野抵达时显示仍存续的血迹。
- **白板技能按公开组合分层表现**（`LDCastLook`）：服务器把投送、元素、威胁标记、威胁档与范围随施法提示公开（`FLDObservedCastView`），效果模块到释放时刻才公开（`LDCastLook::PublicAt`）；
  本人按自己的构筑合成同一份。表现只按它取，不按牌、配方或技能 id，没有按组合单独做的资产；大小取合成后的几何。
- **威胁档**（`LDCastLook::Compose`，阈值在 `content.json` 的 `PRESENTATION.Threat*`）：重 `Heavy` = 有控制或位移标记，或伤害占比 / 大范围伤害达到阈值；打击 `Strike` = 其余有伤害或区域的；无害 `None`。
- 前摇与释放层由 `LDSliceVfx::CastLayers` 合成，层数有上限；他人看到的前摇与本人完全相同，只减装饰层。
- **素材包系统**作为一层播放：`ULDImpactFxSubsystem::PlayPack(LDSliceVfx::EPack, …)`，路径表 `LDSliceVfx::PackPath`；只改整体缩放、公开的 User 参数与按名字关闭发射器（`PackMutedEmitters`），
  缺失时记一次 `LD_PACK_FX missing` 并跳过。按路径加载的素材不会被引用带进打包：新增 `EPack` 时把它的目录加进 `Config/DefaultGame.ini` 的 `DirectoriesToAlwaysCook`。
