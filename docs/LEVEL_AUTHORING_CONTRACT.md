# 关卡创作自由与开发约束

本文件是修改关卡、场景、生成、碰撞、导航、镜头、视野、材质、特效与编辑器工具时的硬性工程约束：**程序适应场景编辑，依赖维护由开发者承担，严禁因代码偷懒限制地编/美术/TA 自由改图。**

## 1. 十条核心铁律

1. **装饰零逻辑耦合**：普通静态网格体、植被、铺地、灯光、后期与装饰 Actor 的增删改查不得影响开局、附身、镜头或阶段推进。
2. **只认语义定位点**：玩法位置一律通过 `LDLayoutPoint` / `LDSceneAnchor:<id>` 等显式语义身份解析，严禁按模型资产名、Outliner 显示名、数组下标或写死坐标猜身份。
3. **地面与碰撞实时生效**：支撑、阻挡、视线与弹道查询直接读取当前关卡原生物理体（`WorldStatic` + 阻挡 `Pawn`），不依赖特定 `demo_ground` Actor；删除或移动物体后不得残留隐形碰撞或旧视线缓存。
4. **逻辑与外观解耦**：替换或隐藏旗杆、出生点、营地、假人的预览/外观组件不得注销其玩法能力。
5. **编辑器预览纯表现化**：`LDLayoutPoint` 预览网格无碰撞、不进导航、不挡视线，在 `-game` 与打包版中安全忽略。
6. **尊重美术调参**：材质、雾效、灯光与特效参数须暴露在资产/Details 中持久化，运行时代码只写自身拥有的动态输入，严禁每帧重置美术调好的颜色或噪声参数。视觉特效遵守 [Niagara 强制规范](systems/VFX.md#0-niagara-强制规范)。
7. **导航自动派生**：角色胶囊半径 `40 cm`、可行走坡度 `<= 50°`、台阶 `<= 35 cm`、禁止主动跳崖；高低台通过可行走坡道连接（`LDSceneAuthoringLibrary::BakeNavigation`）。
8. **视野与迷雾表现分离**：服务器 `LDVisionDirector` 决定唯一可见授权；客户端 `512 × 320` 方格地面覆盖、距离场与 `/Game/Lockdown/Art/Fog/MI_FogMist`（含独立验证关卡 `/Game/FogMistPreview/L_FogMistLab`）仅负责视觉渲染，改雾效参数绝不改变逻辑可见性或暴露隐藏单位。
9. **可诊断错误**：缺少必需语义点、无地面支撑或路径不可达时，必须输出含逻辑 ID、对象路径与位置的可执行错误，严禁崩溃或卡在默认原点镜头冒充成功。
10. **保护人工关卡资产**：`Content/.../Generated/Maps/L_Demo.umap` 支持直接编辑保存即 Play；任何同步/生成脚本不得用旧模板覆盖人工摆放、缩放或材质。

```mermaid
flowchart TD
    A[关卡语义定位点 LDLayoutPoint] --> C[服务器生成与阶段状态机]
    B[当前关卡原生碰撞与坡道标记] --> D[支撑 / 净空 / Recast导航 / 视线查询]
    D --> C
    E[SourceData 内容目录快照] --> C
    C --> F[客户端授权观察帧 FLDWorldView]
    G[可替换模型 / 材质 / MI_FogMist] --> F
```

## 2. 当前语义对象能力与现存限制（如实报告，不假装支持任意删除）

| 语义对象 / 范围 | 当前已支持编辑自由 | 现存硬限制（删改会明确报错拒绝） |
| --- | --- | --- |
| 普通建筑、地面、植被、灯光 | 自由增删、拆分多块地面、替换模型与材质，保存即 Play；视线随当前支撑面及地形碰撞更新，`LDIndependentRamp` 用于独立坡道标识 | 必需玩法点脚下须有可行走支撑、胶囊净空及通往中心旗杆的完整路径；暂不支持上下双层重叠可走桥洞或局内动态拆墙导航 |
| 野外出生点 / 主旗杆 / 空投 | 可在关卡中移动位置，站立高度自动贴合地面；可选锚点 `mini_flag_*`、`locker_*` 可增删移动（Phase 2B：F1 运行时取路长最远的两面 `mini_flag_*`；F2 冷区肥柜与 F3 卸货口也从 `locker_*` 运行时挑选，卸货口要离 `capture` 路长 40–55 m、口边平整、有两条分开的路线；`locker_*` 贴墙时运行时把口子圆心向街心外推 80–200 cm 找平整的口心，`locker_*` 仍在口子圈内，因此不需要为它们另加锚点或挪柜），数量边界见 [`LDMapGeometry`](../Source/Lockdown/Public/Region/LDMapGeometry.h#L72) 与[下限回归](../Source/LockdownEditor/Private/Tests/LDStaticSceneTests.cpp#L356) | 关卡提供带唯一 `PlayerStartTag` 的野外出生点。主旗杆 `capture` 和 Boss 巡逻点 `boss_patrol_1..4` 为必需语义角色。作者可移动、复制或删除空投保底锚点，正常空投与分散入场从当前支撑和导航采样。旧的躺平角定位点不会产生玩法区域 |
| 34 处野怪营地 | 整组营地可移动、复制或调整成员槽位；模板决定档位，每段开场自动按档抽种 | 至少保留 1 组有效营地且总实体数在观察容量内；每个成员家点距营地中心不得超过该档最小拴绳，否则开局编组明确报错（超出的成员一交战就回家满血重置）；显式运行 `SyncDemoMap.ps1` 导出时仍核对目录名册（12 小 / 6 准中 / 6 中 / 4 准大 / 4 大 / 2 远古） |
| 街头可破坏摆件（P4-D） | `BP_LD_Breakable_*` 可自由增删、复制、移动；消防栓、旧车 / 面包车与汽水冷饮箱（`SM_QD_Breakable_PlasticCooler` 网格）是战术摆件，碎裂时按标准元素与地面结算，其余为纯碎景 | 主旗杆 `capture` 平面 `PROP.CaptureClearCm`（900 cm）内、任一 `final_delivery_*` 交章口 `PROP.DeliveryClearCm`（600 cm）内、或两侧都是落差且最窄可走净宽小于 `PROP.BridgeClearWidthCm`（500 cm）的窄桥面上，战术摆件自动静默为纯碎景，不报错、不需挪动；判定只读语义锚点与原生 `WorldStatic` 碰撞（`LDPropClearance::Judge`，`Lockdown.Rules.StaticScene.PropClearance` 逐个核对 L_Demo 的战术摆件；每个摆件首次判定时写日志 `LD_PROP_CLEARANCE`） |
| 地名标记（可选） | 不带语义标签的 `LDLayoutPoint`，在 Details 的 `Place` 里填 `PlaceName`；可自由增删移动。界面按平面距离取最近的一个给出生点起名 | 纯界面用途，不参与生成与阶段逻辑；一个都没有时出生点写「出生点 N」 |
| 环境声区（可选） | 同一类点的 `Place` 里选 `Ambience`（街道 / 海边 / 山地 / 学校）；不填地名也可以只做环境标记。听者听平面距离最近的地名或环境标记的声床，增删移动标记即可改区 | 纯声音表现，不参与生成与阶段逻辑；一个都没有时全图街道 |
| 终局入场口 | `final_spawn_0..7`、交章点 `final_delivery_0` 与复活点 `final_respawn_0..4`（按地盘到交章点的路线顺序编号）均可移动并自动贴地；终局地盘就是主旗杆 `capture` | 8 个终局入场口、1 个交章点与 5 个复活点逐项必需。终局点位都在野外街道上，须能从主旗杆 `capture` 走到，且交章点从主旗杆至少有 2 条步行路线，后一条离前一条 `400 cm` 以外（两端 `700 cm` 内除外）（`Lockdown.Rules.StaticScene.MapTraversal`）；缺失会明确报错 |
| 终局加速带（可选，Phase 2F） | `final_boost_*`（前缀加任意后缀，如 `final_boost_east`）：可增删、复制、移动的 `LDLayoutPoint` / `LDSceneAnchor:final_boost_<n>`，0 到 8 个；一个都没有时由路线自动推导（见右列），其余终局规则不变。放置约定（世界 -Y 为正北，`LDMinimap.h`；L_Demo 窄桥北侧 Y≈-750 一线的海岸就是北坡侧路）：放在终局主短途路线（地盘 → 交章点，通常经主桥）与侧路（北坡）分岔的路口上，例如主桥东口切入北坡的入口，让持章者在声呐脉冲刚公开后能「假冲桥头、顺脚切坡」；点位须在可走地面上（脚下有支撑与胶囊净空），踩上判定半径为 `TURF.PickupRadiusCm`，不要放进交章圈、地盘圈或复活点上。点位只做语义标记：不改地形、不加碰撞或导航，运行时按点位与 `CHASE.*` 数值生效，并在开局日志 `LD_FINAL_BOOST_PAD` 写出离主路与侧路的距离供地编自查 | 数量上限 8。**零地编推导**（Phase 2F，`LDFieldEscort::PlanBoostPads`）：地图一个 `final_boost_*` 都没放时不再关闭，而由运行时提取的双路线推导：每条有侧路的地盘 → 交章点路线，沿侧路找它离开主路处（侧路采样点最后一次落在主路 `TURF.PickupRadiusCm / 4` 内、随后离开主路超过一个踩点半径的位置，`LDFieldEscort::ForkAlongCm`），从该分岔点沿侧路前进至少一个踩点半径、离主路至少 `LDFieldEscort::PadMainClearCm`（800 cm，规定 750–900 cm 档；Review2：分岔口附近主路上的混战踩不到）、并在地盘圈与交章圈外各再留一个踩点半径的第一个合法地面点（`LDFieldEscort::DeriveBoostPad`，贴地高差不超过 100 cm）放一个加速带（「窄桥东口切北坡入口」）；侧路比主路长出 `CHASE.BoostTwinDetourCm`（3500 cm）以上时，再在侧路离开主路那一段（分岔点到最后一个离主路超过一个半径的点）的中点附近、前后各两个半径内走直线、同样离主路至少 `PadMainClearCm` 的地方放第二个（`LDFieldEscort::DeriveStraightPad`，「北坡海岸中段直道」）；两条路线推出的点相距不到两个半径只算一个；没有侧路的路线不放。数量与位置全由路线几何决定，零硬编码坐标。推导出的点随后在野外导航格网上落座（P3-C，`LDFieldEscort::SeatBoostPads` / `SeatBoostPad`，只改摆放与朝向，不改加速带规则、半径与块数）：入口块沿侧路往前、直道块沿侧路前后各最多滑 4 个踩点半径（每步四分之一半径），停在侧路走直（跑道长度内转角不超过 20°）、跑道踩面（沿前进方向各 0.9 半径、横向各 0.55 半径，`PadHalfLengthOfRadius` / `PadHalfWidthOfRadius`）居中于一段直路的两侧路沿之间、整块踩在同一可走导航面上（相邻采样高差不超过一格台阶）、四角都离主路超过一个踩点半径、中心离主路至少 `PadMainClearCm`，且踩面平整（Review2 落位门槛，`LDFieldEscort::FootprintOnGround`）的第一个位置：跑道每个纵向采样站左右边沿的横坡都不超过 `PadSeatMaxCrossGrade`（0.08，约 4.6°，不放在侧倾坡上）、前后纵坡不超过 `PadSeatMaxGrade`（0.25；导航把台阶画成 0.35 以上的坡）、每排相邻采样的高差偏离该排匀速坡不超过 `PadSeatMaxStepCm`（12 cm，台阶踏步与路沿挑檐）。L_Demo 的 `derived_boost_0` 曾落在北坡台阶上（离主路 395 cm、横倾 31°），按此门槛它沿北坡侧路越过台阶，落到台阶下 Z≈230 的平坦下层通道口（约 `(-5690,590,230)`，离主路约 930 cm，前进方向沿侧路切线、法线竖直）。「直路」指跑道后端、中点、前端三处横截面在 4 个踩点半径内都找得到两侧路沿，且三处路中线相差不超过半个跑道半宽、路宽相差不超过一个跑道半宽（`PadSeatReachOfRadius` / `PadSeatStraightOfHalfWidth`；4 米宽、路线贴着一侧路沿走的街也能看到对侧路沿）；路口与广场边不算直路，直路上的位置优先，只有整段都没有直路时才退回路口位置并保持在路线上、朝向取路线在跑道长度内的切线（推导点不斜放）。朝向取路面轴线：侧路弦向左右 45° 内、先取跑道落在直路上的方向、再取跑道中线横向可放范围最宽的方向（斜着放进一条路能横移的余地更小；格网路线会斜切坡道，坡道本身是直下的），并按踩面前后高差带上坡度；落不下时保留原点并沿侧路弦向。地编放的 `final_boost_*` 不移动，只取朝向。每块的前进方向（单位向量，含坡度）经 `FLDShowdownView::BoostPadForwards` 公开给客户端摆放导流板。只要放了一个 `final_boost_*`，就只用地编点、不再推导。开局日志 `LD_FINAL_BOOST_PADS ... source=derived|authored` 与每点 `LD_FINAL_BOOST_PAD id=… source=… pos=… main_off_cm=… side_off_cm=… side_along_cm=… fork_along_cm=… fwd=… normal=… seat_shift_cm=… seat_fits=…` 写出种类 `kind=entry|straight`、位置、离主路 / 侧路的距离与沿侧路的里程。侧路本身由「咽喉倒推法」提取（`LDFieldEscort::FRouteGrid::ThroatSide`）：只封住主路交章端豁免前最后 `CHASE.RouteThroatCm`（3200 cm）咽喉两侧 `CHASE.RouteSeparationCm` 的格子，从咽喉沿主路往回找第一个绕开咽喉、去交章点不沿主路折返的点作分岔口（`LD_FINAL_ROUTES ... side_source=throat fork_main_along_cm=… fork=…`，`LD_FINAL_ROUTE_POINTS` 写出两条路线的拐点）。Demo 的 `L_Demo` 与 `SourceData/World/demo_world.json` 目前未放该点，加速带由推导生成 |

## 3. 相关系统入口与检查

- 实现手册：[世界与数据管线](systems/WORLD_AND_DATA_PIPELINE.md)、[移动、输入与镜头](systems/MOVEMENT_INPUT_AND_CAMERA.md)、[视野与界面](systems/VISION_AND_UI.md)。
- 最小验证：`Lockdown.Rules.StaticScene.*`、`Lockdown.Rules.Vision.FogDistanceField`、`Lockdown.Rules.Minimap.StaticInvalidation`。
