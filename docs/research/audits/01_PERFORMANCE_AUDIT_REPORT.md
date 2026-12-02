# LOCKDOWN — Expert Audit 01: Performance (性能审计报告)

> **审计角色**：独立 Unreal Engine 性能工程师 / 多人网络工程师 / Technical Director。
> **审计基线**：UE 5.8.4（C++ 主导架构，3 模块 549 源码文件，产品版本 `0.15.0`），受控运行时基线采样自提交 `16a0abcd9`（`origin/main`），补充真人外网/满局日志证据。
> **审计原则**：从第一性原理出发，不默认现有架构、预算与优化决策正确；只评估性能、资源效率、扩展性与技术稳定性，**不削弱合法构筑自由度、不修改玩法规则、数值平衡或关键战斗可读性**。
> **目录定位**：本报告属于 `docs/research/` 独立研究与审计文档，具体优化批次须经 PO 审批后分批实施并按需更新[开发指南](../../DEVELOPMENT.md)与[验证手册](../../systems/VERIFICATION.md)。

---

## 0. 证据判定口径

为严格区分“实测问题”与“源码/理论风险”，本文每一条核心结论均标注以下四类判定标签之一：

| 标签 | 含义 |
| --- | --- |
| `[运行数据确认]` | 已通过本次实机测试、Unreal Insights（`.utrace` 导出 CSV）、`PerfBudget.json`、进程内存采样或实机日志（`LD_PERF` / `LD_NET` / `LD_PERF_HITCH`）直接测得 |
| `[源码确认]` | 已通过源码与引擎配置/地图资产盘点直接核实机制与复杂度，但具体毫秒级占比尚未在对应极端压力下单独测得 |
| `[高可信度推断]` | 基于已测运行数据 + 已确认源码复杂度向更大规模（如 8 真人全联机、8 人同屏极限合法构筑）的定量推演，附明确推演边界 |
| `[尚需进一步验证]` | 存在明确机制风险或数据缺口，但本次受限未完成对应实机验证（汇总于 §2.5 与 §7） |

---

## 1. Executive Summary（执行摘要）

### 1.1 当前性能总体评价

LOCKDOWN 在代码工程纪律上具备良好的基础（如 `ALDCharacter` 仅对 Owner 同步、视野防泄露架构、`ULDImpactFxSubsystem` 已引入部分对象池与混战预算、无头连续两局 47 分钟运行未见服务端跨局内存泄漏）。但从**“8 人完整竞技对局 + 复杂合法构筑 + 真实公网联机 + 开发机 1080p Low≥120 FPS / High≥60 FPS”**的工程标准审视，**当前版本尚未达到可稳定交付的性能底线**，核心矛盾集中表现为五个结构性瓶颈：

1. **主线程（Game Thread）已成绝对瓶颈，打包版对局 Low 画质已跌破 120 FPS 预算 `[运行数据确认]`**：
   - 在参考开发机（i7-8700K + RTX 3060 Ti，1920×1080，打包版 Development）上，大厅空场景轻松跑到 **181.8–215.7 FPS（Low） / 129.7–132.8 FPS（High）**；但一旦进入真实 8 人对局（1 Host + 7 AI），**即使无额外人群（empty），Low 画质即跌至 `8.98–9.67 ms`（103.4–111.3 FPS，P95 `13.39–15.32 ms`），加入满员人群与 40 地面状态后跌至 `9.58–14.59 ms`（68.5–104.4 FPS，P95 `13.87–21.77 ms`）**，连续未达 `8.33 ms`（120 FPS）门禁；此时 GPU 仅消耗 `2.13–3.06 ms`，**100% 阻塞在 Game Thread（`8.96–14.32 ms`）**。
2. **三大高频 CPU 热点吞噬了 70%+ 游戏与服务端算力 `[运行数据确认]`**：
   - **166 具静止野怪每步强制走物理重叠与运动提交**：`L_Demo` 存在 64 处营地、166 具野怪角色；在 47 分钟双局 Insights 中，**按调用次数 92.1%–94.4% 的体步进（1,708 万次 `LDStationaryPenetration`）来自静止野怪**；`LDPhase_Motion` 整体耗 `188.3 s`（渲染对局 `2.80 ms/帧`，占 Game Thread **28.9%**），按子 scope 分解静止野怪约占其中 **70%** 耗时（`21.65 / 30.99 s`）。
   - **AI 构筑决策重复编译技能（约 O(候选卡数²)）+ 7 AI 决策时钟同相**：`LDAI_Decide` 在 47 分钟内消耗 **`163.3 s`**（均值 `2.075 ms`，**单次调用峰值高达 `67.22 ms`**），叠加 `LDAI_FrameOwnBuild` 每 250 ms 重算属性投影（`61.1 s`，均值 `0.775 ms`）；后期 R3 每逢 250 ms 整拍出现 **`110–150 ms` 无头服务端单帧冻结**。`LDAI_Decide` 内部尚无子 scope，尖峰归因于 `DecideBuild` 与 7 AI 同拍叠加属 `[高可信度推断]`。
   - **Slate UI 逐帧重绘与构筑页开销过重**：对局中 Slate 占 `1.75 ms/帧`（18% GT），`LDHUD_Paint` `0.97 ms/帧`，`LDWorkshop_PaintOpen` 均值 `0.54–0.83 ms`、**峰值 `16.23 ms`**，且每帧产生 83–116 次 `MakeCustomVerts` 与约 41 次字符串测量；`LDWorldLabels` 的遮挡剪影用 1 像素高 `MakeBox` 逐行光栅化。
3. **重度卡顿（Hitch）密集且高频可复现 `[运行数据确认]`**：
   - 每局开局服务端必触发 **`1.17–1.58 s` 同步主线程冻结**（`LDStart_AuthorityCore` 中 `FLDSightGeometry::BuildGrid(bLazyCoverage=false)` 同步填充 512×320 = 163,840 个地形列，每列做竖直物理采样）；退局 `LD_ROOM_RESET` 再触发 **`125–127 ms` 冻结**（归因于 `CoverageGround` 嵌套数组析构属 `[高可信度推断]`，尚无子 scope）。
   - 启动期 `LDContent_CatalogLoad` 同步阻塞 **`1.36–2.22 s`**；对局中 `FlushAsyncLoading` 峰值 **`199.5 ms`**，`LDWorldViewRelay` 峰值 **`126.6 ms`**，`IncrementalPurgeGarbage` 峰值 **`76.3 ms`**。
4. **GPU 与渲染管线存在严重的“大炮打蚊子”错配 `[运行数据确认]`**：
   - 在固定俯视角竞技场中开启了完整 **Lumen GI + Lumen Reflections + Mesh Distance Fields + Substrate**，且客户端代理反复增删导致 90 秒内触发 **322,235 次 `MeshCardCapture`**；关闭 Lumen GI+Reflections 单项 A/B 即让 High 画质 RenderThread 下降 **36%–51%**（`6.67→3.28 ms` / `7.47→4.75 ms`）、GPU 下降 **23%–26%**、对局帧率从 **97.2→158.2 FPS**（空场）与 **83.7→110.1 FPS**（人群）。UE 5.8 的 `GlobalIlluminationQuality@0` / `ReflectionQuality@0` 已设 `r.Lumen.DiffuseIndirect.Allow=0` / `r.Lumen.Reflections.Allow=0`，**Low 档本无 Lumen，此项收益只在 Medium 及以上**；关闭或降级 Lumen 改变画面，需 PO/美术批准。
   - 同时 `L_Demo` 存在 **124/124 静态网格与 6/6 骨骼网格零 LOD、零 Nanite**（玩家角色 `SK_Hooper` 高达 **73,568 三角面无 LOD**；`SK_Chef` 含 4 张 `4096×4096` 贴图 + 布料模拟单件拖慢主线程 **`1.12 ms/帧`、峰值 `4.69 ms`**）、**1,176 处建筑/岩石因 `LDFade` 强走 `BLEND_MASKED`**、**400 米 4 级 CSM 阴影 + 10 盏动态投影局部灯**。
5. **多人网络架构在 8 真人与弱网下存在带宽放大与丢包断流风险 `[运行数据确认]` + `[高可信度推断]`**：
   - 服务端在 20 Hz `ClientFullView`（Unreliable RPC）中**持续重发全量 RLE 编码的 512×320 覆盖位图**（单帧 `1.35–3.13 KB`，静止零战斗状态单客户端下行即占 **`31.3 KB/s`**，实机公网战局峰值 **`49.6 KB/s`**）；推演 7 远端真人房主上行 `1.5–2.8 Mbps`。该位图是客户端的权威视野依据（可破坏物点选 `LDNavigationComponent.cpp:987`、`LDBreakableProp.cpp:234`、死亡特效与弹道消失点均经 `CoversAuthoredPoint` 读取），**并非本地迷雾的冗余副本**，去除它是协议与视野信任模型改动。`80 ms/3%` 丢包下出现 1 次 `obs_timeouts`，与 MTU 分片的因果尚待验证。当前 Demo 以 1 主机 + 7 AI 为主时无远端带宽负担，此项对多真人房才是 P0。
   - 此外服务端为每位人类连接同步执行无时间预算的 512×320 `LDVisionObserverCoverage` 扫描（**单人单次峰值 `20.4–36.3 ms`**），在 8 真人房中将形成严重服务端 CPU 瓶颈；外网 200 ms RTT 实测记录到 **11.2 分钟 711 次移动拉回（峰值 4.59 m）**。

### 1.2 系统成熟度总评

| 审计维度 | 当前评级 | 核心结论 |
| --- | --- | --- |
| CPU & Game Thread | **红（不达标）** | 打包版对局 Low 已破 120 FPS；静止野怪物理、AI 决策重复编译技能、卡面被动重复扫描、开局 1.5s 冻结为首要障碍 |
| GPU & Rendering | **黄（高优化空间）** | 3060 Ti 1080p 当前 GPU 6–7ms 尚可，但 Lumen 32 万次 CardCapture、0 LOD/73K 主角面数、1,176 Masked 建筑与 400m CSM 将在中低端显卡与 8 人混战特效叠加下迅速击穿 |
| Network & Multiplayer | **红（多真人房扩展性受限）** | 20 Hz 重发 20KB（RLE 后 0.7–3.1 KB）覆盖位图、60 Hz `DemoClock`/`CombatOwnerView` `ForceNetUpdate`、8 真人同步 Coverage 扫描与弱网 Unreliable 分片丢包超时构成 8 人真联机瓶颈 |
| AI & World Simulation | **红（后期失稳）** | 7 AI 后期 `LDAI_Decide` 单次 67ms + 同帧共振致 150ms 服务端卡顿；166 具野怪未真正休眠 |
| Memory & Assets | **黄（局部卡顿+体量冗余）** | 无头连续两局无明显服务端泄漏（~824 MB 稳态），但存在 76ms GC Purge、125ms 退局释放、200ms `FlushAsyncLoading`、~600 未用静态网格进 AlwaysCook 与 60% 贴图 `NeverStream` |
| UI & Audio | **黄（UI 偏重 / 音频较稳）** | Slate 占 18% GT，Workshop 峰值 16.2ms，WorldLabels 逐行光栅化；音频有逐 cue 并发限流但缺全局声道上限 |
| Build & Engineering | **红（迭代效率低）** | 头部头文件 86.9% 传递扇入，36-action 构建耗 10 分钟并触发 58 GB 虚拟内存 UBA 杀进程；每次打包均做 250s 全量 Cook |

---

## 2. Performance Baseline（性能基线与实测环境）

### 2.1 测试环境与限制说明

| 项 | 实际配置 |
| --- | --- |
| CPU | Intel Core i7-8700K @ 3.70 GHz（6 物理核 / 12 逻辑线程） |
| GPU | NVIDIA GeForce RTX 3060 Ti（8,192 MiB VRAM，驱动 `610.88` / `32.0.16.1088`） |
| 内存 | 31.9 GB 物理内存（测试期已提交虚拟内存 ~40–61 GB） |
| 操作系统 / 引擎 | Windows 11 26H2 (`10.0.26300`) / Unreal Engine **5.8.4** (`CL-58902052`)，DX12 SM6 |
| 受控基线代码版本 | `16a0abcd903531efe7ef5aba0cf771770d693ee1`（`origin/main`），`manifest.json` SHA256 `dd72d4e05d49` |
| 构建类型区分 | 本次**严格区分**三类构建：① **Editor `-game`**（含编辑器运行时开销，仅作对照）；② **Packaged Development Win64**（`PackageWin64.ps1` 产出 `Lockdown.exe` + IoStore `.ucas/.utoc`，**本次帧率与剖析权威基线**，保留 `WITH_DEV_AUTOMATION_TESTS`、`LogLD*` 与 Insights）；③ **Shipping Build**（当前打包管线未配置 Shipping 目标，未做实机编译与采样，详见 §2.5） |
| 独占性声明 | 全部帧率测量均在机器无其他 UE / UBT / UAT / 着色器编译进程的独占状态下串行执行；分辨率统一 1920×1080（无帧率上限、关闭 VSync、`-RenderOffScreen`）；含 `-Trace` 的运行单独标注，不混作纯净帧率结论 |

### 2.2 核心帧时基线：Editor `-game` vs Packaged Development（1920×1080）`[运行数据确认]`

> 现有验收线（[内容与数值](../../demo/CONTENT_AND_BALANCE.md#性能预算)）：Low（Scalability 0）人群 `≤ 8.33 ms`（≥120 FPS），High（Scalability 2）人群 `≤ 16.67 ms`（≥60 FPS）。下表 `1% Low` 在 `PerfBudget.json` 中以 P99 近似展示（`1000 / P99_ms`），并列出完整 P50 / P95 / P99 / Max。

| 构建与场景 | 画质 / 子场景 | 采样帧数 | Avg Frame (ms) | Avg FPS | P50 (ms) | P95 (ms) | P99 (ms) | Max (ms) | Game (ms) | Render (ms) | RHI (ms) | GPU (ms) | 预算达标 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| **Packaged Dev — Lobby（空闲城区）** | Low / empty | 1,092 | 5.50 | 181.8 | — | 8.49 | — | — | 4.66 | 5.47 | 1.74 | 1.42 | PASS |
| **Packaged Dev — Lobby（人群+40地面）** | Low / crowd | 1,295 | 4.64 | 215.7 | — | 6.54 | — | — | 4.48 | 4.34 | 1.64 | 1.44 | PASS |
| **Packaged Dev — Lobby（空闲城区）** | High / empty | 780 | 7.71 | 129.7 | — | 10.16 | — | — | 3.89 | 7.71 | 2.14 | 5.24 | PASS |
| **Packaged Dev — Lobby（人群+40地面）** | High / crowd | 798 | 7.53 | 132.8 | — | 9.05 | — | — | 4.74 | 7.53 | 2.64 | 5.69 | PASS |
| **Editor `-game` — 8人真实对局** | Low / empty | 711 | 8.45 | 118.3 | 7.80 | 12.58 | 16.56 | 22.01 | 8.45 | 2.80 | 1.82 | 2.18 | **FAIL** |
| **Editor `-game` — 8人真实对局** | Low / crowd | 672 | 8.95 | 111.8 | 8.52 | 12.30 | 14.39 | 16.87 | 8.94 | 3.40 | 2.73 | 2.71 | **FAIL** |
| **Editor `-game` — 8人真实对局** | High / empty | 686 | 8.76 | 114.1 | 8.37 | 12.02 | 15.22 | 18.42 | 8.76 | 5.65 | 2.30 | 5.71 | PASS |
| **Editor `-game` — 8人真实对局** | High / crowd | 528 | 11.39 | 87.8 | 10.82 | 15.26 | 18.67 | 19.24 | 10.50 | 6.36 | 3.70 | 6.59 | PASS |
| **Packaged Dev — 8人对局（Run B2 稳态）** | Low / empty | 669 | 8.98 | 111.3 | — | 13.39 | — | — | 8.96 | 3.03 | 2.29 | 2.28 | **FAIL** |
| **Packaged Dev — 8人对局（Run B2 稳态）** | Low / crowd | 627 | 9.58 | 104.4 | — | 13.87 | — | — | 9.55 | 3.87 | 3.61 | 2.60 | **FAIL** |
| **Packaged Dev — 8人对局（Run B2 稳态）** | High / empty | 584 | 10.29 | 97.2 | — | 14.66 | — | — | 10.25 | 6.67 | 3.30 | 6.20 | PASS |
| **Packaged Dev — 8人对局（Run B2 稳态）** | High / crowd | 504 | 11.94 | 83.7 | — | 16.36 | — | — | 10.72 | 7.47 | 5.01 | 7.09 | PASS |
| **Packaged Dev — 8人对局（Run B1 波动峰值）** | High / crowd | 298 | 20.16 | 49.6 | — | **45.96** | — | — | 15.44 | **13.99** | 5.58 | 6.96 | **FAIL** |
| **Packaged Dev — 8人对局（Run D 含Trace）** | Low / crowd | 645 | 9.33 | 107.2 | 9.00 | 12.71 | 16.16 | 21.04 | 9.30 | 4.08 | 3.87 | 2.53 | **FAIL** |
| **Packaged Dev — 8人对局（Run D 含Trace）** | High / crowd | 539 | 11.13 | 89.8 | 10.69 | 15.26 | 18.25 | 25.56 | 9.94 | 8.40 | 5.16 | 7.29 | PASS |
| **Packaged Dev — 8人对局（A/B 关闭 Lumen）** | Low / empty | 810 | **7.42** | **134.9** | — | 10.98 | — | — | 7.40 | 2.72 | 2.01 | 1.79 | PASS |
| **Packaged Dev — 8人对局（A/B 关闭 Lumen）** | Low / crowd | 658 | 9.14 | 109.4 | — | 13.53 | — | — | 9.10 | 3.70 | 3.47 | 2.30 | **FAIL** |
| **Packaged Dev — 8人对局（A/B 关闭 Lumen）** | High / empty | 950 | **6.32** | **158.2** | — | **8.73** | — | — | **6.30** | **3.28** | 2.13 | **4.60** | PASS |
| **Packaged Dev — 8人对局（A/B 关闭 Lumen）** | High / crowd | 661 | **9.08** | **110.1** | — | **12.79** | — | — | **8.29** | **4.75** | 3.93 | **5.46** | PASS |

> **关键观察**：对比 Lobby 与 Match 可立即剥离“渲染底噪”与“对局仿真开销”：从 Lobby 切换到真实 8 人对局（High empty）时，Game Thread 从 **`3.89 ms` 骤增至 `10.25 ms`（`+6.36 ms`）**，说明对局模拟/AI/UI 才是主导瓶颈；而关闭 Lumen（`r.DynamicGlobalIlluminationMethod 0, r.ReflectionMethod 0`）不仅让 High RenderThread 直接减半（`-3.39 ms`）、GPU 降低 `23%–26%`，连带释放了主线程等待渲染线程的同步阻塞（`Game -2.4~-3.9 ms`）。

### 2.3 场景矩阵覆盖与运行汇总 `[运行数据确认]`

| 必测场景 | 测试方式与样本规模（均为 Packaged Dev，另附真人日志对照） | 核心实测指标 | 主要瓶颈 / 异常 |
| --- | --- | --- | --- |
| 1. 空闲城区与休息阶段 | `RunPerfBudget` Lobby + `BotMatch` R0/R1/R2/R3 阶段 + `WorkshopBench` 休息页 | Lobby `4.64–7.71 ms`；开局进入 R0 触发 `1,173–1,579 ms` 主线程卡死；R3 后期 AI 构筑使无头单拍达 `149.8 ms` | `LDStart_AuthorityCore` 163,840 列同步地形采样；R3 7 AI 重复编译技能 |
| 2. 正常野外刷怪及成长 | `RunPerfBudget -Match`（Run B2/D）+ 22.6 分钟真人 8 人满局日志（`Lockdown-0.15.0-...30068.log`） | 打包版对局 Low `8.98–9.58 ms`、High `10.29–11.94 ms`；真人 22.6 min 满局均值 `10.97 ms`（91.2 FPS），max 窗口 `12.98 ms`，单帧峰值 `1,116.7 ms` | 166 具野怪静止物理重叠（29% GT）、Slate UI（18% GT）、Lumen 32 万次 CardCapture |
| 3. 八人集中混战 | `RunPerfBudget -Match` crowd（12 呈现角色 + 40 地面状态）+ 双局 8 人 `BotMatch`（105 次击杀、6,321 次命中） | Crowd 相比 Empty 增加 Game `+0.6–4.7 ms`、Render `+0.8–2.9 ms`、GPU `+0.3–1.1 ms`；Run B1 波动峰值达 `20.16 ms`（P95 `45.96 ms`） | 代理无对象池导致 `UpdateAllPrimitiveSceneInfos` 峰值 `85.4 ms`；未覆 8 人极限构筑同屏实测（见 §2.5） |
| 4. 极端合法构筑 | 源码复杂度审计 + `content.json`（105 牌、`CHAIN.MaxDepth=16`、`MaxEffectsPerStep=256`、`GROUND.MaxTotal=40`）+ `BotMatch` Insights | `BotMatch` 普通 AI 构筑下 `LDEffects_SkillContent` 耗 `39.2 s`（`0.222 ms/步`），`LDCombatDirector` 单帧峰值 `59.71 ms`，`LD_CHAIN_GUARD=0` | `CollectPassiveEffects` 72 处热路径无缓存；`NextDueMs` 微子步放大；8 人满配极端构筑同屏尚需专项压测（§2.5） |
| 5. 大量 AI 与野怪同时活动 | `RunDemoOpponentCheck -BotMatch -AICount 7 -MatchCount 2 -Trace`（1 Host + 7 AI + 64 营地 166 具野怪 + Boss，46.85 分钟 168,688 帧） | 无头服务端均值 `4.51–4.66 ms/tick`（`LD_PERF` 均值 `4.85 ms`），共 **57 次 ≥100 ms 卡顿**，峰值 `1,310.4 ms`；`LD_CAMP_PATH_STALLED` 61 次 | `LDAI_Decide` `163.3 s`（峰值 `67.22 ms`）、`LDPhase_Motion` `188.3 s`（`1,708 万`静止重叠）、`LDAI_FrameOwnBuild` `61.1 s` |
| 6. 终局地盘争夺与徽章运输 | 上述 2 局 8 人完整 `BotMatch`（均在 `t=1330s` 开终局、1,394–1,417s `ScoreReached` 决胜，含 `ClearForFinal` 清理 166 野怪与 3 地盘/交付门寻路） | `ClearForFinal` 清野怪后 `LDPhase_Motion` 负荷骤降；终局每 AI 缓存 3 地盘 + 2 交付门寻路；全对局 `Recast: pathfinding` 25,060 次共 `1,819 ms`（均值 `0.073 ms`，峰值 `4.02 ms`） | 终局前 R3 休息段（`t=1148–1316s`）频繁出现 100–150 ms AI 卡顿 |
| 7. 大量牌包积累后的构筑页面 | `LDBuildRingProbe`（6 批待领牌包 + 商店 + 背包 + 拖拽 + 详情，1920×1080，293.6 MB Insights） | `LDWorkshop_PaintOpen` 均值 `0.834 ms`、**峰值 `16.23 ms`**；`LDWorkshop_Layout` 峰值 `6.52 ms`；`LDHUDRebuildReadModel` 占 40% 帧、峰值 `8.75 ms`；总 Slate Tick 峰值 **`37.98 ms`** | `NativePaint` 每帧执行 `MakeCustomVerts`（63.4 万次）与 `MeasureStringInternal`（31.3 万次），无文本/图元缓存；未测 20+ 牌包极端堆积（§2.5） |
| 8. 连续多局运行及长时内存压力 | 2 局连续无头 8 人 `BotMatch`（779 s 墙钟 / 46.85 分钟对局时间，5 s 间隔 OS 内存采样 155 点） | Match 1 初值 `WS 816.4 / Private 717.8 MB` → Match 1 末 `829.8 / 730.4 MB` → Match 2 末 `823.8 / 724.1 MB`（峰值 `833.4 / 734.1 MB`，Handles 稳定 `520–531`）；GC 47 次，`IncrementalPurgeGarbage` 峰值 **`76.27 ms`** | 服务端无跨局内存泄漏；但退局销毁 `LDVisionDirector` 触发 `125.26 ms` 冻结、每局开局 `1.17–1.31 s` 冻结；客户端长时间渲染泄漏尚需验证（§2.5） |
| 9. 真实多人连接（洁净 & 弱网） | ① 受控打包版 `VisionProbe`（Host + Client1 + Client2）Clean vs `Lag=80±20ms, Loss=3%`；② 真人公网 202 ms RTT 客户端日志（`Lockdown-0.15.1-...30876.log`，11.2 min） | **Clean**：静止单客下行 `17.7–31.3 KB/s`，`view_peak_bytes 692–1,353 B`，`obs_delay 99–100 ms`，`timeouts=0`；**弱网 80ms/3%**：`obs_delay 164 ms`，**Client2 触发 `obs_timeouts=1`**；**真人 202ms 公网**：下行均 `27.5 / 峰 49.6 KB/s`，上行 `5.4 / 6.9 KB/s`，`view_peak_bytes 3,134 B`，**`711` 次移动拉回（峰值 `459.2 cm`）**，`obs_delay 324 ms`，客户端卡顿峰 `592.2 ms` | 20 Hz 重发 512×320 RLE 覆盖位图；Unreliable RPC 跨 MTU 分片与 3% 丢包下视野超时的因果待验证；60 Hz `DemoClock` / `CombatOwnerView` 强制复制；高延迟 CMC 拉回严重 |

### 2.4 Unreal Insights 关键线程剖面汇总（Packaged Development）`[运行数据确认]`

#### A. 渲染对局（1080p，11,005 帧，Run D `PerfBudget.utrace`）

| 线程 / 计时项 | 调用次数 | 总耗时 (ms) | 单帧/单次均值 (ms) | 单次峰值 (ms) | 归因 |
| --- | ---: | ---: | ---: | ---: | --- |
| **GT** `FEngineLoop::Tick` | 11,005 | 107,194.0 | 9.741 / 帧 | — | 总 GameThread 基准 |
| **GT** `LDPhase_Motion` | 11,054 | 30,990.3 | 2.804 / 步 | 8.20 | 178 万次 body step，94.4% 为静止野怪 |
| **GT** ├─ `LDStationaryPenetration` | 1,680,527 | 7,494.8 | 0.004 / 体 | 3.35 | 166 具静止野怪每步 Chaos Overlap |
| **GT** ├─ `LDMotion_Commit` | 1,779,905 | 4,406.8 | 0.002 / 体 | 1.60 | 每步构造/校验 `FLDNativeMotionBatch` |
| **GT** `Total Slate Tick Time` | 22,011 | 19,274.0 | 1.751 / 帧 | — | `LDHUD` 10.68s + `LDWorkshop` 3.47s + `Prepass` 2.92s |
| **GT** `LDOpponentController` (7 AI) | 75,999 | 5,710.8 | 0.526 / 帧 | 14.21 | `LDAI_Decide` 2.81s + `LDAI_FrameOwnBuild` 1.85s |
| **GT** `LDVisionPublishAuthority` | 10,853 | 3,623.1 | 1.748 / 采样 | **23.96** | 20 Hz 视野采样；仅 1 人类的 `Coverage` 单次峰值 `20.39 ms` |
| **GT** `FinalizeAnimationUpdate` | 143,856 | 3,389.2 | 0.308 / 帧 | — | 角色骨骼与动画更新 |
| **GT** `LDWorldViewRelay`（含 `LDPropFade`） | 10,857 | 2,747.3 | 0.253 / 帧 | **126.56** | `LDPropFade` 独占 1.64s；首帧扫描/迷雾尖峰 |
| **GT** `LDContent_CatalogLoad` | 1 | 2,215.9 | 2,215.9 | **2,215.94** | 启动期同步加载内容目录 |
| **GT** `LDStart_AuthorityCore` | 1 | 1,442.6 | 1,442.6 | **1,442.57** | 开局同步 `BuildGrid` 填充 163,840 个地形列 |
| **GT** `STAT_EndParallelClothTask` | 1,231 | 1,372.9 | **1.115 / High帧** | **4.69** | High 画质单件 `SK_Chef_Cape` 布料主线程等待 |
| **GT** `FlushAsyncLoading` | 116 | 829.8 | 7.153 / 次 | **199.54** | 运行期同步阻塞异步加载队列 |
| **RT** `FDeferredShadingSceneRenderer_Render` | 11,007 | 57,331.5 | 5.209 / 帧 | **125.68** | 渲染线程总渲染耗时 |
| **RT** ├─ `FDeferredShadingSceneRenderer_InitViews` | 11,007 | 10,545.4 | 0.958 / 帧 | **69.40** | 视锥剔除与 2,044 投影图元初始化 |
| **RT** ├─ `UpdateLumenScene`（含 `MeshCardCapture`） | 8,452 | 7,107.9 | 0.833 / 帧 | 8.67 | **322,235 次 `MeshCardCapture` (`5,355.8 ms`)** |
| **RT** ├─ `UpdateAllPrimitiveSceneInfos` | 11,062 | 5,548.4 | 0.502 / 帧 | **85.41** | 代理 Actor 反复增删 + `MarkRenderStateDirty` |
| **RT** ├─ `LumenScreenProbeGather` + `Reflections` + `RadianceCache` + `Lighting` | 8,454–19,464 | 9,097.9 | ~1.07 / High帧 | 5.12 | Lumen 间接光与反射 CPU 派发开销 |
| **RT** ├─ `SlateDrawWindowsCommand` | 11,006 | 3,580.4 | 0.325 / 帧 | 1.83 | 渲染线程提交 Slate 批次 |
| **RT** └─ `RenderShadowDepthMaps` | 8,452 | 1,816.7 | 0.215 / 帧 | 2.28 | 58,725 次阴影深度 Pass（4 CSM + 10 局部灯） |

#### B. 双局 47 分钟无头 8 人完整对局（168,688 帧，`HostMatch.utrace`）

| 计时项 | 调用次数 | 总耗时 (ms) | 均值 (ms) | 峰值 (ms) | 关键比率 / 结论 |
| --- | ---: | ---: | ---: | ---: | --- |
| `LDCombatDirector` | 168,688 | 375,893.0 | 2.228 | **59.71** | 含 176,551 个子步（平均 1.047 步/帧） |
| `LDOpponentController` (7 AI) | 1,180,830 | 238,191.1 | 0.202 | **69.81** | 占总逻辑 CPU 约 38% |
| ├─ `LDAI_Decide` | 78,670 | **163,256.6** | **2.075** | **67.22** | 后期 R3 构筑单次 67ms；7 AI 同拍达 150ms |
| └─ `LDAI_FrameOwnBuild` | 78,804 | **61,096.3** | 0.775 | 6.36 | 250ms 无条件重算属性投影 |
| `LDPhase_Motion` | 176,551 | **188,320.4** | 1.067 | 32.21 | `18.55M` 次体步进，**`17.08M` (92.1%) 为静止野怪** |
| `LDPhase_Effects` | 176,551 | 51,632.9 | 0.292 | 6.25 | 其中 **`LDEffects_SkillContent` 独占 `39,225.8 ms` (76%)** |
| `LDVisionPublishAuthority` | 168,658 | 51,143.0 | 0.303 | **38.33** | 仅 1 人类 Relay 的 `Coverage` 峰值 **`36.26 ms`** |
| `LDPhase_Actions` | 176,551 | 50,892.2 | 0.288 | **49.24** | `CampIntents` 22.8s + `Orders` 12.2s + `Release` 4.1s |
| `LDWorldViewRelay`（无头仍运行！） | 168,688 | 19,834.2 | 0.118 | **99.61** | **`LDPropFade` 独占 14.05s**，`LDLocalGroundFog` 峰值 95.4ms |
| `LDCombatPublishOwnerViews` | 168,658 | 17,126.6 | 0.102 | 3.39 | 频繁构造与发布大结构体 |
| `LDStart_AuthorityCore` | 2 | 2,323.2 | **1,161.6** | **1,207.83** | 每局开局必卡 1.2 秒 |
| `Destroy Actor`（`LDVisionDirector`） | 10 | 249.7 | 25.0 | **125.26** | 每局结束销毁视野导演；归因于 163,840 个嵌套 `TArray` 析构属推断（无子 scope） |
| `CollectGarbageInternal` | 47 | 89.1 | 1.90 | 5.78 | Reachability 本身较快 |
| `IncrementalPurgeGarbage` | 206 | 148.0 | 0.72 | **76.27** | 对象销毁堆积导致 76ms GC Purge 卡顿 |

### 2.5 本次测试边界与尚未验证项（诚实声明）

以下场景因环境、工具或分支隔离限制未获取直接实机数据，已在文中明确标为 `[尚需进一步验证]` 或 `[高可信度推断]`：
1. **Shipping Build 实机性能对比**：当前 `PackageWin64.ps1` 与 `BuildGame.ps1` 仅配置 `Development`；`Shipping` 会裁剪 `WITH_DEV_AUTOMATION_TESTS`、`LogLD*`（预计省去双份同步日志写盘与 `LD_HIT` 字符串拼接）及断言检查，但具体帧时改善幅度需建立 Shipping 打包目标后实测。
2. **8 人同屏集中极限合法构筑实机压测**：本次实测了 12 呈现角色 + 40 地面状态（`RunPerfBudget`）、7 AI 满局实战（`BotMatch`）与 1v1 构筑链路源码分析，但**尚未**在实机中构造“8 名满级角色挤入同一 1,200 cm 镜头内同时释放多弹道扇形/穿刺/弹墙/连锁/书包/地雷/风扇/再来一遍/双摊位/五元素反应”的极端并发场景（需专设压力夹具后实测 CPU 子步倍率、GPU Overdraw/Niagara 粒子峰值与单帧网络包字节数）。
3. **8 真人全远程连接压测**：本次实测为 1 Host + 2 远端客户端（受控洁净/弱网）及 2 真人外网 202 ms RTT 日志；8 真人（1 Host + 7 远端连接）下的 `LDVisionObserverCoverage` 服务端排队雪崩与 Listen Host 上行拥塞为基于实测单人数据的 `[高可信度推断]`，需 8 客户端联机压测验证。
4. **20+ 待领牌包极端堆积下的构筑页压测**：本次实测 `LDBuildRingProbe` 覆盖 6 批待领牌包 + 商店 + 背包 + 拖拽（峰值 `16.23 ms`），20–30 批牌包 + 50 张背包牌的极限压测尚未单测。
5. **渲染客户端连续多局（≥3 局）显存/内存长跑**与**中低端硬件（如 GTX 1660 / RTX 3050 / 16 GB RAM）实测**：本次连续两局内存稳态测于无头模式；带完整 D3D12 渲染、Niagara、Fog 纹理与代理 Actor 反复增删的渲染客户端长时显存/VRAM 曲线及最低配置机性能尚需补测。
6. **GPU 硬件精确 Pass 细分（`RenderDoc` / `ProfileGPU` / GPU Insights）**：本次 `-trace=gpu` 在 DX12 无屏模式下未生成独立 GPU Track 行，GPU 结论来自 `RHIGetGPUFrameCycles` 实测帧时（`PerfBudget.json`）、Lumen 开关 A/B 实测与 `RenderThread 0` Pass 统计；逐 Shader / Overdraw 像素级开销需在有屏窗口跑 `ProfileGPU` / RenderDoc 补验。

---

## 3. Findings（审计发现清单）

> 优先级定义：**P0** = 严重卡顿/崩溃/泄漏/服务器失稳/扩展性失控；**P1** = 明确高收益性能优化；**P2** = 中等收益架构/实现改进；**P3** = 低收益优化及长期技术债。

### P0 — 严重卡顿、服务器失稳与扩展性失控

#### [P0-1] 7 AI 构筑决策重复编译技能（约 O(候选卡数²)）且 250 ms 时钟同相，后期服务端单帧卡死 150 ms `[运行数据确认（耗时）]` + `[高可信度推断（归因）]`
- **源码位置**（行号为近似，偏差在 30 行以内）：
  - `Source/Lockdown/Private/AI/LDOpponentController.cpp:427-458`（`NextDecisionAtMs = NowMs + DecisionIntervalMs`，7 AI 开局同拍起跳、相位锁死）
  - `Source/Lockdown/Private/AI/LDOpponentFrame.cpp:259-313`（`ReadOwnBuild` 每次决策无条件重跑 `LDAttributeProjection::Project`）
  - `Source/Lockdown/Private/AI/LDOpponentPolicy.cpp:1630-1790`（`DecideBuild`）、`:2505-2585`（`BuildCardGain`）、`:2588-2622`（`SwapHostGain`）、`:2629-2735`（`DeliveryScore` / `SelectDelivery`）
- **实测证据**：47 分钟双局 `BotMatch` Insights 显示 `LDOpponentController` 总耗 **`238.2 s`**（占服务端总逻辑约 38%），其中 **`LDAI_Decide = 163.3 s`（均值 `2.075 ms`，单次调用峰值 `67.22 ms`）**、**`LDAI_FrameOwnBuild = 61.1 s`（均值 `0.775 ms`，峰值 `6.36 ms`）**。`Telemetry.log` 记录后期 R3 阶段（`t=1148–1316 s`）每逢整 250 ms 拍（`...033 / 283 / 533 / 783 ms`）反复爆发 **`110–149.8 ms`** 无头服务端卡顿。
- **根因**：① 每次 250 ms 决策都完整执行 `ReadOwnBuild`（`Project`）与 `DecideBuild`。`DecideBuild` 的输出还取决于当前时间（失败重试退避）、时间线窗口、命令闸门与未分配点数，**不能用修订号脏标记整体跳过**，只能做结果逐位一致的纯函数记忆化；② `SelectDelivery`（3 槽×4 投送=12 次 `DeliveryScore`）、`SelectCardSwap`、`IdleCards`（每张闲置牌调 `SwapHostGain` 遍历 3 槽×3 投送）与 `SelectShopBuy` 内层全部调用 `BuildCardGain`，而单次 `BuildCardGain` 对 3 个技能槽各调用 2 次完整 `EffectiveActive`（`CompileCardActive` + `OpponentBuild` 深拷贝 + `Content.Cards` 线性查找），后期单次决策触发 **~800+ 次技能全量编译**（源码推算）；③ 7 个 AI 决策时钟同相。错峰会改变 AI 决策时点与先手，属于需 PO 批准的行为改动。
- **影响范围**：全对局服务器 Tick 稳定性、Listen Host P95/P99 与 1% Low（高 AI 局尤为致命）。

#### [P0-2] 166 具静止野怪每子步执行 Chaos 物理重叠与运动批次提交，约占 `LDPhase_Motion` 70% 耗时（GT 约 20%）`[运行数据确认]`
- **源码位置**：
  - `Source/Lockdown/Private/Combat/LDCombatDriver.cpp:118-156`（每子步排序全量 `Bodies` 并对每个 `CampMember` 调 `AdvanceMemberMotion`）
  - `Source/Lockdown/Private/World/LDCampDirector.cpp:585-620`（`AdvanceMemberMotion` 对 `Track.bActive == false` 的空闲野怪仍调 `AdvanceAuthorityMovement`）
  - `Source/Lockdown/Private/Character/LDCharacterMovementComponent.cpp:178-235`（`TryAdvanceStationaryMovement` 虽跳过 `PerformMovement`，但每步仍执行 `LDStationaryPenetration` 动态碰撞重叠 + `CompleteNativeMotion` 分配并校验 `TSharedPtr<FLDNativeMotionBatch>`）
- **实测证据**：
  - 渲染对局 Insights（1080p）：`LDPhase_Motion` 耗 **`30.99 s`（`2.804 ms/帧`，占 GT 28.9%，占 120 FPS 预算 33.7%）**；`1,779,905` 次移动步进中 **`1,680,527` 次（按调用数 94.4%）** 为静止野怪，其耗时为 `LDStationaryPenetration` `7.49 s` + `LDMotion_Commit` `4.41 s` + `Begin/Finish/Accel` `3.55 s` + 循环壳 `6.20 s` = `21.65 s`（约 `LDPhase_Motion` 的 70%）。
  - 47 分钟双局 Insights：`18,551,764` 次体步进中 **`17,078,519` 次（92.1%）** 为静止野怪。
  - `ALDCampMemberCharacter`（`LDCampMember.cpp:6-16`）已不创建 Body/CameraArm/Camera 且 `bCanEverTick=false`，组件与 Actor Tick 不是开销来源。
- **语义约束**（`[源码确认]`）：每个活体每个权威步都必须完成运动提交（`LDGameModeLife.cpp:95-100` 校验 `CompletedMotionStep`）；冲刺命中读取目标的零记录运动批次（`LDCombatSkillDirector.cpp:268` `ResolveDashContacts`）。整段跳过静止体会让冲刺漏判并触发校验失败；“距移动体 300 cm 内唤醒”是未经设计的新数值。
- **影响范围**：所有野外阶段帧率（是 Packaged Low 对局从 181 FPS 跌至 104 FPS 的头号主因）。

#### [P0-3] 开局 1.2–1.6 s 同步主线程冻结 + 退局 125 ms 冻结（163,840 列同步地形采样与嵌套数组）`[运行数据确认（冻结）]` + `[高可信度推断（归因）]`
- **源码位置**：
  - `Source/Lockdown/Private/Vision/LDVisionDirector.cpp:1428`（`BeginMatch` 调用 `Prepared.Build(..., GetWorld())`，默认参数 `bLazyCoverage = false`；懒填充路径 `BuildGrid(bLazyCoverage)` 已存在，`:295-326`）
  - `Source/Lockdown/Private/Vision/LDVisionDirector.cpp:301-326`（`BuildGrid` 同步遍历全图 `512 × 320 = 163,840` 个地形列调用 `CacheCoverageGround` 做竖直物理采样）
  - `Source/Lockdown/Public/Vision/LDVisionDirector.h:158`（`TArray<TArray<FGroundSample>> CoverageGround` — 163,840 个独立堆分配嵌套数组；每局 `EndMatch()` 销毁 `ALDVisionDirector` 时一次性逐个析构）
- **实测证据**：
  - 打包版对局开局 `LDStart_AuthorityCore` 稳定耗时 **`1,161–1,442 ms`**（`ServerDemoSessionCommand` 峰值 **`1,519.5 ms`**，Editor `-game` 更达 **`7,782.4 ms`**），真人 22.6 分钟满局日志开局同样记录 **`1,116.7 ms`** 冻结。
  - 每局结束 `LD_ROOM_RESET` 稳定触发 **`125.3–126.7 ms`** 冻结（`Destroy Actor` 析构 `LDVisionDirector`）。
  - 且同一张静态地图 `L_Demo` 跨局几何从未变化，却在**每一局开局重复全量重建并丢弃**！
- **影响范围**：每次开局/退局必现 1.2–1.6 s 卡死（并连带导致远端客户端网络心跳超时感与连接尖峰）。

#### [P0-4] 20 Hz `ClientFullView` 重发全量 512×320 覆盖位图 + 服务端无预算同步 Coverage 扫描（多真人房 P0；1 主机 + 7 AI 时为 P1）`[运行数据确认]` + `[高可信度推断]`
- **源码位置**：
  - `Source/Lockdown/Private/Vision/LDVisionDirector.cpp:1788-1884`（`SampleObserver` 每 50 ms 对人类连接调 `Observer.Coverage.Sample` 且无 `DeadlineSeconds` 分帧预算，并将 20,480 字节 `CurrentBits` 塞入 `FLDWorldView` 通过 `ClientFullView` Unreliable RPC 发送）
  - `Source/Lockdown/Private/Vision/LDViewTypes.cpp:286-315`（逐字节 RLE 压缩，实测单帧 0.7–3.1 KB）
  - `Source/Lockdown/Private/Vision/LDWorldViewRelay.cpp:1862-1925`（客户端本地运行带 2 ms 预算分帧的 `FLDLocalGroundFog` 渲染迷雾；服务端下发的 `CurrentBits` 是权威视野依据，经 `CoversAuthoredPoint` 门控可破坏物点选 `LDNavigationComponent.cpp:987`、`LDBreakableProp.cpp:234`、死亡特效与弹道消失点，并受 `LDViewTypes.cpp:589` 编码校验）
  - `Source/Lockdown/Private/Vision/LDVisionDirector.cpp:872`（`ContinueCoverage(FCoverageScan&, DeadlineSeconds)` 已支持分帧扫描，服务端 `SampleObserver` 未使用截止时间）
- **实测证据**：
  - **网络带宽浪费**：受控打包版洁净联机测试中，Client2 静止零战斗仍持续接收 **`31.27 KB/s`** 下行（单包 `1,353 B` × 20 Hz）；实机 202 ms 公网客户端均值 **`27.5 KB/s`**、峰值 **`49.61 KB/s`**（单包 **`3,134 B`**）。推演 7 远端真人房主仅下发视图就需 `1.5–2.8 Mbps` 持续上行。
  - **弱网失稳 `[尚需进一步验证]`**：`ClientFullView` 为 `Unreliable` RPC，1.3–3.1 KB 跨越 2–3 个 UDP MTU 分片；在 `80±20 ms, 3% Loss` 受控实测中，Client2 出现 1 次 `obs_timeouts`（可见单位被 `ELDObservedViewStatus::Stale` 清空），单次样本不足以确认与分片的因果。
  - **8 真人服务端 CPU 扩展性失控 `[高可信度推断]`**：Insights 实测仅 1 名人类房主时 `LDVisionObserverCoverage` 单次峰值已达 **`20.39–36.26 ms`**；若 8 真人同时移动，即使有 `MovingRescansPerSample = 2` 节流，每 50 ms 仍同步执行 2 次无分帧扫描（**单帧 `40–72 ms` 阻塞**），同时 `FLDSightGeometry::PrepareNativeScope`（`LDVisionDirector.cpp:365-391`）仅保留**单槽位 `NativeScopeCell` 缓存**，8 个不同位置的观察者轮流调用会每观察者全量重建 `LocalTerrainQuery` / `LocalPropQuery`（缓存颠簸）。
- **影响范围**：8 真人联机带宽、弱网画面闪烁/单位消失、Listen Host 服务端 CPU 扩展性。

#### [P0-5] 战斗热路径 `CollectPassiveEffects` 数十处无缓存全表扫描 + `LDEffects_SkillContent` 逐拍扫描 166 野怪 `[运行数据确认]` + `[源码确认]`
- **源码位置**：
  - `Source/Lockdown/Private/Combat/LDCombatCards.cpp:95-128`（`LDCombatSourceRules::CollectCardEffects` 每次调用均遍历 `Projection.InstalledCards`、调 `Content->FindCardByName`、重算 `LDSkillGrowth::GrowEffect` 并在堆上构造 `TArray<FLDPassiveEffectRef>`；`Source/Lockdown/Private/Combat/` 内匹配 77 行（含定义与包装），单次 `ApplyHit` 触发十余至二十余次）
  - `Source/Lockdown/Private/Combat/LDCombatSynergyDirector.cpp:150-225`（`AdvanceSynergyStates` 每子步遍历全部 174 具 `Bodies`，对每体查 `EagleStance`；冰面滑行体（可为野怪）再遍历全部持有者查 `SkateBlade`，`:213`。野怪被推上冰面会受冰刀伤害，**外层不能只扫 Contender**）
  - `Source/Lockdown/Private/Combat/LDCombatDriver.cpp:41-125`（`NextDueMs` 收集全部单位的毫秒级到期点切分子步，每子步全量跑 `SortBodies` + `Motion` + 2 次 `RefreshAllTemporary` + 全部 Phase；极端混战下子步放大属 `[高可信度推断]`。量化到期边界会改变规则时点，不作为性能手段）
- **实测证据**：47 分钟 `BotMatch` Insights 中 **`LDEffects_SkillContent` 独占 `39,225.8 ms`（占 `LDPhase_Effects` 的 76%！）**，`LDActions_Temporary` + `LDEffects_Temporary` 合计 `6,532.5 ms`，`LDStep_NextDue` `4,310.7 ms`。在普通 AI 构筑下子步倍率为 `1.047×`（`176,551 / 168,688`），但在 8 人极限多区域/多脉冲/多 Burn/多 Slow 构筑混战中子步数将随并发到期时间点线性膨胀。
- **影响范围**：8 人集中混战与极端合法构筑下的战斗结算扩展性。

---

### P1 — 明确的高收益性能优化

#### [P1-1] 俯视角场景默认开启 Lumen GI + Reflections + 32 万次 `MeshCardCapture`，占据近半渲染线程开销 `[运行数据确认]`
- **源码与配置位置**：`Config/DefaultEngine.ini:21-33`（`r.DynamicGlobalIlluminationMethod=1`, `r.ReflectionMethod=1`, `r.GenerateMeshDistanceFields=True`, `r.Substrate=True`）；动态代理 Actor 反复生成且未全部关闭 `bAffectDynamicIndirectLighting`/`bAffectDistanceFieldLighting`。
- **实测证据**：
  - 90 秒对局 `RenderThread 0` Insights：`MeshCardCapture` 高达 **322,235 次（`5,355.8 ms`）**，`UpdateLumenScene` `7,107.9 ms`，`LumenScreenProbeGather` + `LumenReflections` + `UpdateWorldRadianceCaches` + `RenderLumenSceneLighting` 合计 `9,098 ms`，Lumen 相关渲染线程总开销 **~16.2 s**。
  - 同机打包版 A/B 实测（High 1080p）：关闭 Lumen GI+Reflections 后，**空场帧时 `10.29 → 6.32 ms`（97.2 → 158.2 FPS，+63%），RenderThread `6.67 → 3.28 ms`（-51%），GPU `6.20 → 4.60 ms`（-26%）；人群帧时 `11.94 → 9.08 ms`（83.7 → 110.1 FPS，+32%），RenderThread `7.47 → 4.75 ms`（-36%），GPU `7.09 → 5.46 ms`（-23%）**。
- **影响范围**：Medium/High 预设 RenderThread 与 GPU 预算、以及动态特效密集时的 CardCapture 尖峰。UE 5.8 `GlobalIlluminationQuality@0` / `ReflectionQuality@0` 已禁用 Lumen GI 与反射，**Low 档不受此项影响**。关闭或降级 Lumen、改变代理的间接光参与属于画面改动，需 PO/美术批准。

#### [P1-2] 100% 网格零 LOD/零 Nanite + 主角 73.6K 面 + 1,176 处实心建筑强制 `BLEND_MASKED` + 400m CSM + 10 盏动态投影局部灯 `[运行数据确认]`
- **实测资产盘点证据（`L_Demo.umap` 无头全量扫描）**：
  - **几何与 LOD**：地图内 **124/124 静态网格**（总面数 `2,151,178` tris）与 **6/6 骨骼网格**全部仅有 **1 个 LOD（LOD0）且 0 个开启 Nanite**。玩家角色 `SK_Hooper` 高达 **73,568 三角面**（8 名玩家同屏即 **58.8 万蒙皮面**，而俯视角下角色仅占 ~80×140 像素）；`SK_Chef` `28,991` 面 + 披风 `14,714` 面（4 张 `4096×4096` 未合并 ORM 贴图）；`teacher`/`advisor`/`monitor` 单体多达 **6–7 个材质槽**（6–7 Draw Calls/人）。
  - **材质混合模式灾难**：地图材质使用量中 **`BLEND_MASKED` 高达 1,176 处（`BLEND_OPAQUE` 仅 555 处）**！除植被（814 处）外，**城市岩石（133）、城市套件（62）、港口（45）、礁石（39）、住宅（32）等大量纯实心建筑全因挂接 `LDFade` 遮挡透视参数而被设为 `BLEND_MASKED`**，彻底破坏 Early-Z 并在每帧 4 级 CSM 阴影深度 Pass 中强制执行像素着色器。
  - **灯光与阴影**：`r.AllowStaticLighting=False` 下，`DirectionalLight_0` 设 4 级 CSM 且阴影距离长达 **`40,000 cm`（400 米，远超实际可见视野 ~35 米）**，驱动 **2,044 个投影组件**；另存在 **10 盏动态投影局部灯**（4 SpotLight + 5 RectLight + 1 半径 `1,617 cm` 的全向 6 面投影 `PointLight_1`），导致 90 秒内执行 `58,725` 次 `STAT_RenderShadowDepth`（约 7 个阴影 Pass/帧）。
- **影响范围**：所有画质档位的 Draw Call、顶点/像素着色器开销、阴影 Pass 耗时与低端 GPU 扩展性。

#### [P1-3] 客户端代理 `ALDWorldViewRelay` 零对象池 + 每弹道同步加载材质创建 4 个 MID，引发 85 ms 渲染代理尖峰与 76 ms GC 卡顿 `[运行数据确认]` + `[源码确认]`
- **源码位置**：
  - `Source/Lockdown/Private/Vision/LDWorldViewRelay.cpp:1572-1678`（`SyncProxies` 对 `ALDObservedEntityProxy` / `ALDObservedProjectileProxy` / `ALDObservedGroundProxy` / `ALDRecoveryOrbMarker` 全部直接 `SpawnActor` / `Destroy`，无任何对象池）
  - `Source/Lockdown/Private/Vision/LDWorldViewRelay.cpp:1098-1108`（每个新 `ALDObservedProjectileProxy::Apply` 同步调用 `LoadObject<UMaterialInterface>` 并 `UMaterialInstanceDynamic::Create` **4 个 MID**）
  - `Source/Lockdown/Private/Character/LDHumanoidVisualComponent.cpp:324,381,396,456`（角色身上 5 个元素状态 + 13 个控制/护盾状态 + 冲刺拖尾 Niagara 组件关闭时直接 `DestroyComponent()`，触发时重建）
  - `Source/Lockdown/Private/Character/LDImpactFx.cpp:475-505`（`TakeSlot` 切换槽位类型时反复 `CreateDynamicMaterialInstance`；`Ghost` 跨骨骼复用时触发 `SetSkinnedAssetAndUpdate`）
- **实测证据**：RenderThread `UpdateAllPrimitiveSceneInfos` 消耗 `5,548.4 ms`，**单帧峰值 `85.41 ms`**；双局对局 `IncrementalPurgeGarbage` 峰值 **`76.27 ms`**（`IncrementalDestroyGarbage` `57.25 ms`、`UnhashUnreachableObjects` `19.02 ms`）。在 8 人混战高频弹道/区域/状态切换下将成倍恶化。
- **影响范围**：8 人混战帧时毛刺（P95/P99/1% Low）、渲染线程卡顿、GC 尖峰与客户端内存抖动。

#### [P1-4] Slate UI 占用 18% Game Thread，Workshop 峰值 16.2 ms，HUD 40% 帧重算读模型，`LDWorldLabels` 逐行光栅化 `[运行数据确认]` + `[源码确认]`
- **源码位置**：
  - `Source/Lockdown/Private/UI/LDWorkshop.cpp:1488-1540,2650-2950`（关闭态 `NativeTick` 仍调 `ComputeLayout` 并更新动画数组；打开态 `NativePaint` 每帧对所有牌包与背包卡片重复调用 `OneLine` 文本测量与大量矢量 `MakeCustomVerts`）
  - `Source/Lockdown/Private/UI/LDHUD.cpp:1434-1583`（`LDHUDRebuildReadModel` 触发过频）
  - `Source/Lockdown/Private/UI/LDWorldLabels.cpp:642-655`（`DrawCapsuleSilhouette` 在 CPU 上按 1 像素扫描行循环调用 `MakeBox`，单个被遮挡角色即产生 **100–160 个 Slate Box DrawElement**！）
- **实测证据**：
  - 渲染对局 Insights：`Total Slate Tick Time = 19.27 s`（**`1.75 ms/帧`，占 GT 18.0%**），`LDHUD_Paint` `0.97 ms/帧`，`FSlateDrawElement::MakeCustomVerts` **1,276,011 次（116 次/帧）**。
  - `LDBuildRingProbe`（6 批牌包 + 商店 + 背包）Insights：**`LDWorkshop_PaintOpen` 均值 `0.834 ms`、峰值 `16.23 ms`**，`LDWorkshop_Layout` 峰值 `6.52 ms`，`LDHUDRebuildReadModel` 在 7,636 帧中触发 **3,091 次（40.5% 的帧！）**、峰值 `8.75 ms`，`STAT_Slate_MeasureStringInternal` 达 **312,529 次**，总 Slate Tick 峰值 **`37.98 ms`**。
- **影响范围**：所有玩家局内帧率、休息阶段打开大量牌包时的构筑页响应速度与 8 人混战遮挡轮廓绘制。

#### [P1-5] 单件服装布料模拟（`SK_Chef_Cape`）在高画质拖慢 Game Thread 1.12 ms/帧（峰值 4.69 ms）`[运行数据确认]`
- **源码与配置位置**：`Config/DefaultScalability.ini`（仅 `EffectsQuality@0` 关闭 `p.ClothPhysics=0`，`@1/@2/@3` 均开启）；`Source/Lockdown/Private/Character/LDHumanoidVisualComponent.cpp:501-510`（每具穿戴布料角色独立创建 `USkeletalMeshComponent` 并同步仿真）。
- **实测证据**：渲染对局 Insights 显示 High 档仅 1 具披风角色即导致 **`STAT_EndParallelClothTask = 1,372.9 ms`（1,231 帧均值 `1.115 ms/帧`，峰值 `4.69 ms`）** 主线程阻塞等待。若场上多名怪物/角色穿戴布料，主线程同步等待将线性放大。
- **影响范围**：Medium/High/Epic 画质 Game Thread 帧时与毛刺。

#### [P1-6] 高频全量状态复制：`DemoClock` 60 Hz 强制广播 + `FLDCombatOwnerView` 巨型单体结构体高频 `ForceNetUpdate` `[源码确认]` + `[运行数据确认]`
- **源码位置**：
  - `Source/Lockdown/Private/Framework/LDGameModeLifecycle.cpp:399-413`（每完成一个权威子步就改写 `ALDGameState::DemoClock` 并调 `Public->ForceNetUpdate()`，绕过 `GameState` 的 10 Hz `NetUpdateFrequency`，以 **60 Hz 向全员强制同步**）
  - `Source/Lockdown/Public/Combat/LDCombatTypes.h:432-635` + `Source/Lockdown/Private/Combat/LDCombatDriver.cpp:419-461`（`FLDCombatOwnerView` 是含 **11 个动态 `TArray`** 与完整 10 项有理数属性分解表 `Attributes` 的单体 `USTRUCT`，无自定义 `NetSerialize` 或冷热拆分；战斗期每次血/劲/护盾/CD 变化即调用 `PC->ForceNetUpdate()`）
- **实测证据**：配合 20 Hz `ClientFullView`，单客户端常态下行即 `27.5–49.6 KB/s`，上行 `5.4–6.9 KB/s`；同时 `LDCombatPublishOwnerViews` 在双局中累计耗 `17.1 s`（峰值 `3.39 ms`）。
- **影响范围**：8 真人联机服务器网络序列化 CPU、下行带宽与高延迟丢包下的通道拥塞。

#### [P1-7] 启动与运行期同步加载阻塞：`LDContent_CatalogLoad` 2.22 s、`FlushAsyncLoading` 峰值 199.5 ms `[运行数据确认]` + `[源码确认]`
- **源码位置**：
  - `LDContent_CatalogLoad`（单次同步解析加载全部 JSON/原生内容目录，打包版实测 **`1,355–2,216 ms`**）
  - `Source/Lockdown/Private/World/LDBreakableProp.cpp:25-33`（`BreakEffect` 在道具破碎瞬间同步调用 `System.LoadSynchronous()` 加载 Niagara）
  - `Source/Lockdown/Private/Character/LDImpactFx.cpp:69-74`（`EnsureLoaded()` 在未加载完时直接 `WaitUntilComplete()` 同步卡死主线程）
  - `Source/Lockdown/Private/Audio/LDAudioSubsystem.cpp:40-75`（`Initialize` 同步 `LoadObject<ULDAudioCatalog>` 解析全部 168 个 `SoundWave`，总时长 633.5 s）
- **实测证据**：渲染对局 Insights 录得 **`FlushAsyncLoading` 116 次，总计 `829.8 ms`，单次峰值 `199.54 ms`**；无头双局录得 172 次，峰值 `117.43 ms`；远端客户端首次进局普遍出现 `1.7–2.0 s` 冻结。
- **影响范围**：冷启动时长、进局卡死与首次触发特效/破碎道具时的瞬间掉帧。

#### [P1-8] C++ 头文件耦合与全量 Cook 严重拖慢工程构建与发布效率 `[运行数据确认]` + `[源码确认]`
- **源码与工具链证据**：
  - **高扇入胖头文件**（全仓 328 `.cpp` 统计）：`LDDemoContentIds.h` 传递扇入 **285 `.cpp`（86.9%）**、`LDDemoContentDefinitions.h`（1,370 行）扇入 **284 `.cpp`（86.6%）**、`LDMatchLifecycleTypes.h` **265（80.8%）**、`LDGrowthProtocol.h`（562 行）**238（72.6%）**、`LDViewTypes.h`（511 行）**204（62.2%）**、`LDCombatTypes.h`（634 行）**186（56.7%）**；上帝头文件 `LDCombatDirector.h` 长达 **2,214 行**（扇入 77 `.cpp`）、`LDHUDModel.h` **1,414 行**、`LDGameMode.h` **723 行**（89 `.cpp`）。
  - **UBA 内存溢出杀进程**：`Scripts/BuildEditor.ps1` 未限制默认并发数，本次 36-action 构建在 32 GB 物理内存机上虚拟提交飙至 **58.0 / 61.1 GB** 触发 `UbaSessionServer - Killed process ... Low on memory`，总耗时 **609.04 s（10 分 09 秒）**。
  - **每次打包强制全量 Cook + 约 600 未引用网格进包**：`Scripts/PackageWin64.ps1` 每次均做 Full Cook（`2,836` 包耗 **`250.37 s`**，关闭增量 Cook），且 `Config/DefaultGame.ini:14-22` 的 `DirectoriesToAlwaysCook` 覆盖 `Content/Lockdown/Art` 整目录（`460.6 MB / 1,923` 文件），而 `L_Demo` 仅用 `124` 个 `StaticMesh`，资产库含 **`718` 个 `StaticMesh`**（约 594 个未在地图直接引用却被强制 Cook 进包）。
- **影响范围**：开发日常增量构建耗时、PR CI 排队时间与打包体积（当前 Development 包体 `669 MB`）。

---

### P2 — 中等收益、值得改善的架构与实现问题

#### [P2-1] `LDPropFade` 逐帧扫描 1,827 场景 Actor + 对 ISM 调用 `MarkRenderStateDirty()` + 无头进程空跑 `[运行数据确认]`
- **源码位置**：`Source/Lockdown/Private/Vision/LDWorldViewRelay.cpp:2038-2182`。
- **实测证据**：渲染对局耗 **`1,642.3 ms`（`0.151 ms/帧`，峰值 `2.58 ms`）**；**更离谱的是在 `-nullrhi` 无头服务端双局中也空跑了 `14,049.8 ms`（14 秒！）**，因为 `ALDWorldViewRelay::Tick` 只判断 `Owning->GetLocalPlayer()` 而未检查 `FApp::CanEverRender()`！此外 `L_Demo` 命中 `bOccluderSize` 条件的静态网格多达 `968` 个（`LDFadeable` 标签 `451` 个），每 2 秒循环扫全图、线性 `ContainsByPredicate` 去重，淡入淡出时对 `InstancedStaticMeshComponent` 每帧调用 `MarkRenderStateDirty()` 强迫整组植被实例缓冲重建。

#### [P2-2] `FLDSightGeometry::TraceReach` 每步深拷贝 IgnoreList + 撞墙 12 次二分 + `TActorIterator` 热路径遍历 `[源码确认]`
- **源码位置**：
  - `Source/Lockdown/Private/Vision/LDVisionDirector.cpp:665-720`（`TraceReach` 每次调用按值拷贝 `FCollisionQueryParams Query = bLocal ? LocalPropQuery : NativePropQuery`，内含全图/局部数百上千个 `IgnoredComponents`，并按 `100 cm` 步进逐段执行 `GroundAt` + `LineTrace`）
  - `Source/Lockdown/Private/Combat/LDCombatEffects.cpp:74-100`（`ClearPrefix` 弹道撞墙时执行 **12 次二分 `TraceReach`**）
  - `Source/Lockdown/Private/World/LDBreakableProp.cpp:178-198`（`FirstOnSegment` 在每个弹道步进内层用 `TActorIterator<ALDBreakableProp>` 全图扫描）
  - `Source/Lockdown/Private/Vision/LDVisionDirector.cpp:1503`（`GatherTargets` 每 50 ms 用 `TActorIterator<ALDCharacter>` 扫全图；双局 56,219 次耗 `7.31 s`）
  - `Source/Lockdown/Private/Vision/LDVisionDirector.cpp:890`（`AddDisk` 暴力遍历全部 163,840 格，未按圆 AABB 裁剪）
  - `Source/Lockdown/Private/Combat/LDCombatMechanicsDirector.cpp:41`（`ActorOf` 线性遍历 `Bodies` 比较指针）

#### [P2-3] `LDPlayerTick_Engine` / `LDPlayerTick_Inputs` 与 `LDNavigationComponent` 在 7 个 AI 控制器上每帧空跑 `[运行数据确认]`
- **源码位置**：`ALDOpponentController` 继承 `ALDPlayerController`（`LDPlayerController.cpp`），挂载 `ULDNavigationComponent`（`PrimaryComponentTick.bCanEverTick = true`）。
- **实测证据**：47 分钟双局 Insights 显示 `LDPlayerTick_Engine` 执行 `1,349,473` 次（`8.46 s`）、`LDPlayerTick_Inputs` 执行 `1,349,473` 次（`4.89 s`，峰值 **`21.07 ms`**）、`NavigationCommands` Tick `1,349,503` 次（`3.69 s`），其中 7/8 来自无需本地输入与客户端预测的服务器 AI 控制器。

#### [P2-4] 高延迟（200 ms RTT）移动校正频繁（711 次 / 11.2 分钟，峰值 4.59 m 拉回）`[运行数据确认]`
- **源码位置**：`Source/Lockdown/Private/Character/LDCharacterMovementComponent.cpp:139-175`（服务端 `MoveAutonomous` 抑制引擎原生客户端移动回放，仅在 `LDCombatDriver` 权威步驱动 `PerformMovement`，与客户端原生 CMC 预测存在时序与子步相位差）。
- **实测证据**：实机公网 202 ms RTT 客户端日志（`Lockdown-0.15.1`）670 秒内录得 **711 次服务器移动校正**（高峰窗口 23 次/10 s），`body_max_correction_cm` 达 **`459.2 cm`**。

#### [P2-5] 纹理流送禁用率高达 60%（323/539）与 `LDFogDistanceField` 每帧堆分配 BGRA8 上传 `[运行数据确认]` + `[源码确认]`
- **位置**：资产盘点显示 539 张 `Texture2D` 中 **323 张 `NeverStream = true`**（含 `2048×2048` 植被贴图 `T_Quaternius_StylizedNatureMegaKit_Leaves`）；`SK_Chef` 4 张 `4096×4096` 贴图未压缩降档或合并 ORM。`Source/Lockdown/Private/Vision/LDFogDistanceField.cpp:40-98` + `LDWorldViewRelay.cpp:1954-1968` 每次更新分配 6 个 `TArray<float>`，每帧 `BlendFog` 堆分配 `new uint8[Area * 4]` 并以 4 字节 BGRA8 上传纯单通道灰阶距离场（浪费 75% 上传带宽与额外堆分配）。

#### [P2-6] Development 构建双份同步磁盘日志 + `LogLDCombat` 默认全量格式化写盘 `[运行数据确认]` + `[源码确认]`
- **源码位置**：`Source/Lockdown/Public/Core/LDLog.h:1-20`（全部 11 个 `LogLD*` 类别默认运行时 `Log` 级）；`Source/Lockdown/Private/Core/LDLogFile.cpp:74-82`（额外挂载 `FOutputDeviceFile` 写入 `~/.FogPortLog`，每条日志同步双写两份文件）；`Source/Lockdown/Private/Combat/LDCombatEffects.cpp:580-600`（每次命中拼接 30+ 字段 `FString`）。
- **实测证据**：单场 22.6 分钟真人满局日志达 **`8.08 MB`**（4,726 条 `LD_HIT` + 10,864 条 `LD_HEARTBEAT`），双局 `BotMatch` 日志达 **`12.62 MB`**。虽然 Shipping 构建可通过 `NO_LOGGING` 剥离，但 Development 测试包和联机试玩包持续承担不必要的字符串堆分配与磁盘同步锁开销。

---

### P3 — 低收益优化与长期技术债

#### [P3-1] 音频缺乏全局并发声音数上限与配置小项清理 `[源码确认]`
- `Source/Lockdown/Private/Audio/LDAudioSubsystem.cpp:24-35,250-263`：已针对同 key 做 `USoundConcurrency` 限流（普通 4 / 状态反应 3 / UI 2 / 地面循环 2 + 25 ms 防重触发），防止单音效鬼畜；但**跨不同 cue 无全局并发上限**，`DefaultEngine.ini:50` 设 `AudioMaxChannels=0`（依赖平台默认），在 8 人混战多种技能/元素同时触发时存在超出混音声道导致关键预警音被引擎按优先级抢占的风险 `[尚需进一步验证]`。

#### [P3-2] 工程配置与脚本细节瑕疵 `[源码确认]` + `[运行数据确认]`
- `Config/DefaultEngine.ini:40-41`：`DefaultGraphicsRHI=DefaultGraphicsRHI_DX12` 重复声明两次，且同时保留了 `D3D11TargetedShaderFormats=PCD3D_SM5`（增加着色器编译与包体变体）。
- `Config/DefaultGame.ini:9`：`MaxPlayers=6` 与实际 8 席规则不一致（虽在 `ALDGameMode::InitGame` 运行期覆写为 8，但易误导维护者与配置检查）。
- `Scripts/DemoEntry.ps1`：打包版联机测试脚本从代码库根目录而非 `$PackageRoot` 内部读取 `manifest.json` 计算客户端握手哈希，导致本地切分支修改内容后无法直接运行旧打包版的联机场景。
- 存在 3 处现存编译告警：`LDDemoCombatProbe.cpp:601` (`C4457`)、`LDDemoVfxNiagara.cpp` (`C4996 SetMaterialUsage`)、`LDArtRulesTests.cpp:349` (`C4701`)。
- `ALDVisionDirector::ScopedHitId`（`LDVisionDirector.cpp:27-37`）每次可见命中均调用 OpenSSL `SHA256`（当前占比极低，可替换为更轻量的 128-bit keyed hash / SipHash）。
- `ALDGameMode::FindContender`（`LDGameModeCapture.cpp:104`）、`ALDArtSubsystem::SharedTint`（`LDArtSubsystem.cpp:69`）为小数组线性扫描（当前 8 席影响极小）。

---

## 4. Optimization Plan（具体优化方案）

> 所有收益估算中，带有“实测 A/B”者为已测实值，其余均明确标注为**估计值**，须按 §7 验证计划逐项复测确认。**Batch 1 只含结果逐位等价的改动**；标注【需 PO】的项改变 AI 时序、协议或画面，不随性能批次默认批准。

### 方案 1：静止营地体轻量提交（解决 P0-2）
- **Batch 1 方案**：
  1. 零输入营地体直接走现有 `TryAdvanceStationaryMovement`，保留 `LDStationaryPenetration` 动态重叠检测、`CanSleep` 前提（世界修订、`StationaryBody`）与 `Validate*` / `ResolveBody` 校验。
  2. 仅当静止检查成功且足点、支撑未变时走轻量提交：照常设置 `CompletedMotionStep`，照常向 `ContactMotion` 提交零记录批次，照常更新 `MotionThroughSequence`、`LastFoot`、Grounded/Floor 与 `NativeMotion`，照常累计 `AuthorityIntegrationCount` / `AuthorityStationarySteps`（CoreProbe 依赖）；只省去捕获与校验外壳的重复分配。检查失败时在移动前恢复完整捕获。保留许可、世界修订、流序号、批次留存与回执去重。
- **后续方案（Batch 2，先测后定）**：从移动体一侧反向唤醒（含野怪之间的初始重叠）以替代逐体重叠检测。唤醒范围须由现有碰撞几何推出，不引入未经设计的唤醒半径。
- **预期收益**：**估计** Motion 每帧省 `0.6–1.0 ms`（Batch 1）；反向唤醒的收益待子 scope 确认后再估。
- **实现成本**：低-中（集中在 `LDCampDirector` / `LDCharacterMovementComponent`）。
- **回归风险**：中（冲刺命中、击退、仇恨唤醒与运动提交校验）。由新增一致性测试防护，见 §7。

### 方案 2：AI 构筑评分纯函数记忆化（解决 P0-1）
- **Batch 1 方案**：
  1. **单次 `Decide` 内记忆化**：`EffectiveActive` / `BuildCardGain` / `SwapHostGain` 以构筑内容为键复用结果。键须覆盖等级、已装卡（含目标、元素、宿主、`IgnoreSerial` 等变体）、换投送后的构筑、`Active`、`bNonAttack` 与内容目录快照；哈希命中仍须判等。用 `TMap` 替代 `Content.Cards.FindByPredicate` 线性查找。
  2. **`ReadOwnBuild` 的 `Project` 跨决策缓存**：仅当键能覆盖 `Project` 实际读取的全部输入（构筑修订、卡牌成长与其余状态）时才做，否则不做。
  3. 不用修订号脏标记跳过 `DecideBuild`，不关 AI 输入 Tick（实测仅约 `0.07 ms/帧`）。
- **【需 PO】7 AI 决策错峰**：按 `RosterSlot` 偏移 `NextDecisionAtMs` 能拆开同拍叠加，但会改变 AI 决策时点与先手，需 PO 批准后单独实施。
- **预期收益**：**估计** `LDAI_Decide` 与 `LDAI_FrameOwnBuild` 总量各降 50% 以上（以第 0 步子 scope 归因后定标）；不错峰时 7 AI 同拍叠加仍在，但每个 AI 的单次耗时下降。
- **实现成本**：低-中（纯 `AI/` 模块内改动）。
- **回归风险**：低（输出逐位一致，由记忆化开/关对照测试验证）。

### 方案 3：开局视野地形列懒填充（解决 P0-3）
- **Batch 1 方案**：`ALDVisionDirector::BeginMatch`（`LDVisionDirector.cpp:1428`）改传 `bLazyCoverage = true`，沿用现有懒路径：首次查询某列时同步补齐，再发布视图。不做扁平化、跨局复用或休息期预填充。
- **后续方案（Batch 2，先测后定）**：第 0 步子 scope 证实冷区首查尖峰或退局 125 ms 确为 `CoverageGround` 析构后，再把 `CoverageGround` 改为追加式样本池，并在休息阶段按每帧 ≤ 1 ms 预填充剩余列。
- **预期收益**：**估计**开局 `LDStart_AuthorityCore` 从 `1,200–1,442 ms` 降至 `< 200 ms`；退局收益待归因。
- **实现成本**：低。
- **回归风险**：低。覆盖缓存只服务覆盖扫描（显示授权），同一函数、同样结果；单位可见性走另一条路径。须验证首个完整权威视图时延、冷区首访不新增 ≥ 100 ms 尖峰，且 `LDVisionObserverCoverage` 峰值不高于基线（开销不能只是挪到野外首次扫描）。

### 方案 4：重构视野同步协议与高频状态复制（解决 P0-4、P1-6）
- **具体方案**：
  1. **服务端覆盖扫描分帧**（不改协议）：`SampleObserver` 改用现有 `FCoverageScan` + `ContinueCoverage(Scan, Deadline)` 分帧推进，消除 8 真人同步扫描阻塞。
  2. **【需 PO + 规格评审】调整 `ClientFullView` 的覆盖位图下发**：位图是客户端的权威视野依据（点选可破坏物、死亡特效、弹道消失点），改为增量或低频下发须升级 `LDViewTypes` 线协议版本，保留丢包后的完整快照恢复，并经视野信任模型评审。1 主机 + 7 AI 时无远端带宽负担，排在多真人房需求之后。
  3. **多槽位 `NativeScopeCell` 缓存**：先记录现有 Diagnostics 计时，证实 8 观察者轮流查询造成缓存颠簸后，再把 `FLDSightGeometry` 的单槽改为多槽。
  4. **拆分 `ALDGameState::DemoClock` 与 `FLDCombatOwnerView` 冷热数据**（与位图协议改动无依赖）：
     - 取消 `PublishAuthorityClock` 每子步调用 `Public->ForceNetUpdate()`，改为 10–20 Hz 正常复制频率 + 客户端本地时钟插值推进。
     - 将 `FLDCombatOwnerView` 拆分为 **热路径结构体**（HP/MaxHP/Momentum/Shield/Cooldowns/Cues，紧凑定量且仅在变更时以 ≤20 Hz 复制）与 **冷路径结构体**（10-rational `Attributes` 详细分解表、CardGrowth、CardStacks，仅在 `BuildRevision`/等级/属性改变时低频下发，或由客户端本地基于 `FLDProgressionView` 推导）。
  5. **【需 PO + 规格评审，随第 2 项】视野 `ClientFullView` 保持单 UDP MTU（< 1,100 B）**，并把 `ClientFullView` 内的高频变化项与低频项（如 `Actives`、`Level`、`MilestoneTopMask`）改为按观察句柄版本增量或首见同步。
- **预期收益**：**估计**分帧扫描消除 8 真人服务端 `LDVisionObserverCoverage` 20–72 ms 阻塞；位图协议改动获批后，单客户端下行带宽可从 `27.5–49.6 KB/s` 降至 `< 6–10 KB/s`。
- **实现成本**：分帧扫描低-中；协议改动中-高（需同步更新 `LDViewTypes` 协议版本号与 `LDVisionTests`）。
- **回归风险**：分帧扫描中（覆盖发布时点）；协议改动中-高（触及视野隔离与 `WireProtocol` 契约，必须通过全套 `DemoVision` 规则测试与 `RunDemoVisionCheck` / `RunDemoOpponentCheck` 弱网回归）。

### 方案 5：战斗被动效果按 `ELDDemoEffectOp` 预索引（解决 P0-5）
- **具体方案**：
  1. 在 `FLDAttributeProjection` 构建完毕（仅在构筑变更/升级时发生）时，随投影一并重建按 `ELDDemoEffectOp` 分桶的预成长效果表 + Op 位图；`CollectPassiveEffects` 在无该 Op 时零分配直接返回，有该 Op 时返回只读视图。分桶须保留原牌序、牌内效果序与重复项，结算顺序与结果逐位一致。
  2. `AdvanceSynergyStates` 的外层遍历保持全部 `Bodies`（野怪会在冰面受冰刀伤害）；对无牌体只省去自身 `EagleStance` 查询，由第 1 步的位图零开销完成。
  3. 在 `AdvanceProjectiles` 中将 `ALDBreakableProp` 登记为每世界缓存列表（替代每弹道 `TActorIterator`），并将 `FLDSightGeometry::TraceReach` 改为复用共享 `FCollisionQueryParams` 引用（避免每步深拷贝 IgnoreList）。`NextDueMs` 子步切分保持精确毫秒边界，不做量化。
- **预期收益**：**估计**大幅削减 `LDEffects_SkillContent`（`39.2 s` 中的收集与分配部分），8 人极端合法构筑下 `ApplyHit` CPU 显著下降；具体比例待极限构筑夹具实测。
- **实现成本**：中（3–4 天）。
- **回归风险**：中（预索引顺序与重复项），由全套战斗规则测试与预索引开/关对照验证。

### 方案 6：渲染管线减负 — 俯视角光照分级 + 实心建筑转 Opaque + LOD/减面 + 代理对象池（解决 P1-1、P1-2、P1-3、P1-5、P2-1）
- **具体方案**：
  1. **【需 PO/美术】Medium/High 的 Lumen 降级或替换**：Low 档引擎已禁用 Lumen GI 与反射。Medium/High 可评估降低 Lumen 更新频率、替换为轻量环境光，并在动态代理、特效、地面状态、人物部件关闭 `bAffectDynamicIndirectLighting` 与 `bAffectDistanceFieldLighting` 以消除 322,235 次 `MeshCardCapture`；这些都会改变画面，须以截图对比经 PO/美术批准。
  2. **修复 `LDFade` 导致的 1,176 处 `BLEND_MASKED`**：实心建筑/岩石默认材质一律保持 **`BLEND_OPAQUE`**；仅当 `FadeOccludingProps` 检测到某个具体建筑当前正在遮挡角色（同时屏幕上仅 0–3 栋！）时，才将其临时切换为带 Dither 透视的 `BLEND_MASKED` 材质实例，淡出归 0 后还原为原 `BLEND_OPAQUE` 材质！同时为 `LDPropFade` 改用预建的空间哈希网格 + 门控 `FApp::CanEverRender()`，消除无头 14 秒空跑与每帧全图扫描；对 ISM 改用 Per-Instance Custom Data 局部更新（`UpdateInstanceCustomData`）避免整组 `MarkRenderStateDirty()`。
  3. **几何 LOD、角色面数与 CSM/局部灯治理**：
     - 批量为 124 个静态网格与 6 个骨骼网格生成自动 LOD（StaticMesh 3 级 LOD；`SK_Hooper` 73.6K → 俯视角 LOD0 压至 ~15K–20K、LOD1 ~8K；`SK_Chef` 4K 贴图降为 1K/2K 并打包 ORM；合并 `teacher`/`advisor`/`monitor` 材质槽至 1–2 个）。
     - 收紧 `DirectionalLight_0` CSM 距离从 **`40,000 cm` → `6,000–8,000 cm`**（仅覆盖俯视角镜头及周边阴影），级联数从 4 降至 2–3；关闭非关键室内/边缘装饰点光/面光的动态阴影（尤其是 1,617 cm 的 `PointLight_1` 全向阴影）。
     - 布料 `SK_Chef_Cape`：在 Medium/High 下改用骨骼驱动预烘物理动画（或仅对镜头内近景主焦点启用布料、降低迭代步数），消除 `1.12 ms/帧`（峰值 `4.69 ms`）主线程同步等待。
  4. **客户端代理对象池与 Niagara 状态组件复用**：在 `ALDWorldViewRelay` 中为 `ALDObservedEntityProxy`、`ALDObservedProjectileProxy`、`ALDObservedGroundProxy` 建固定对象池（预缓存基础材质，不再运行时 `LoadObject` 和每弹道新建 4 个 MID）；`ULDHumanoidVisualComponent` 状态 Niagara 改用 `Deactivate`/`Activate` 复用，消除 `DestroyComponent` 抖动。
- **预期收益**：
  - **实测 A/B 已证实**：仅关闭 Lumen 即令 High 空场 RenderThread `-51%`、GPU `-26%`、FPS `+63%`；人群 RenderThread `-36%`、GPU `-23%`、FPS `+32%`。
  - **叠加估计**：布料去同步等待再省 **`1.1 ms/帧` GT**；Opaque 还原 + CSM 收紧 + LOD 再降 GPU **25%–40%**；代理对象池消除 **`85 ms` RenderThread 尖峰**与 **`76 ms` GC Purge 卡顿**。
- **实现成本**：中（5–8 天，程序与美术/地编协同，可分两批落地）。
- **回归风险**：中（须用 `CaptureDemoArt.ps1` / `CaptureFeelSample.ps1` 逐场景视觉对比，确认光照色调、透视遮挡与特效外观无退化）。

### 方案 7：Slate UI 绘制缓存与 `LDWorldLabels` 批处理 + 启动异步化（解决 P1-4、P1-7、P2-5）
- **具体方案**：
  1. `LDWorkshop`：关闭态直接跳过 `ComputeLayout` 与动画数组 `SetNumZeroed`；打开态缓存按 `ModelKey + LayoutSize` 计算的截断文本（`OneLine` 结果）、布局矩形与静态圆角/底板顶点，消除每帧 31 万次 `MeasureStringInternal` 与冗余矢量三角化。
  2. `LDHUD`：将 `LDHUDRebuildReadModel` 从按帧轮询改为严格事件/Revision 变更驱动（避免 40% 的帧全量重建），将静态背景层与高频数字层分离并启用 Slate Retainer / Invalidation Box。
  3. `LDWorldLabels::DrawCapsuleSilhouette`：将 1 像素高 `MakeBox` 逐行光栅化（100–160 DrawElements/人）替换为 **1 次 `FSlateDrawElement::MakeCustomVerts` 扇形三角化**（DrawElement 数下降 **>99%**）。
  4. 启动与纹理优化：`LDFogDistanceField` 改用 `PF_G8` 单通道纹理 + 复用固定上传缓冲（上传带宽 `-75%`，零每帧 `new[]`）；修复 `LDBreakableProp::BreakEffect` 同步 `LoadSynchronous()` 改为预加载；清理未用纹理的 `NeverStream=true` 标志；优化 `LDContent_CatalogLoad`（2.22 s）与 `LDAudioSubsystem`（改为异步流式预载或二进制缓存）。
- **预期收益**：**估计**将局内 Slate GT 从 **`1.75 ms/帧` 降至 `< 0.6–0.8 ms/帧`**，`LDWorkshop_PaintOpen` 峰值从 **`16.23 ms` 降至 `< 3 ms`**，消除运行时 `200 ms` 同步加载卡顿。
- **实现成本**：中（3–4 天）。
- **回归风险**：低（可用 `CaptureUICoverage.ps1` 全量像素与布局校验门禁验证）。

### 方案 8：构建耦合解耦与 Cook/CI 提速（解决 P1-8、P3-2）
- **具体方案**：
  1. **拆分顶层胖头文件**：将 `LDDemoContentDefinitions.h`（1,370 行，86.6% 扇入）按域拆分为 `Ids/Enums`（极少变更）与 `Combat/Growth/World/UI` 定义头；将 `LDCombatDirector.h`（2,214 行）内部结构体下沉至 `Private/Combat/LDCombatInternalTypes.h`，用前置声明替代 `LDGameMode.h` 中的重量级包含。
  2. **修复 `BuildEditor.ps1` OOM 杀进程**：根据物理内存默认限制 `-MaxParallelActions=4`（32 GB 机安全上限），避免 6 并发触发 58 GB UBA Kill。
  3. **优化 `PackageWin64.ps1` 与 `AlwaysCook`**：移除 `Content/Lockdown/Art` 粗粒度全目录 `AlwaysCook`（改为仅把被 `DA_DemoArt` / `DA_CombatVfx` 引用的目录或 PrimaryAsset 纳入 Cook，剔除 ~594 个未用静态网格）；日常开发打包支持 `-Iterative` 开关启用增量 Cook；移除 `DefaultEngine.ini` 重复的 `DefaultGraphicsRHI` 与多余的 `D3D11 SM5`（如仅面向 DX12 发行）；新增 `PackageWin64.ps1 -Configuration Shipping` 选项建立 Shipping 验证通道。
- **预期收益**：**估计**修改单个战斗/内容字段时的增量重编文件数减少 **50%–70%**，彻底消除 UBA 内存杀进程；增量 Cook 从 **250 s 降至 20–40 s**，剔除未用资源可缩减包体 **`80–150 MB`**。
- **实现成本**：低-中（2–4 天，分步拆分头文件零行为风险）。
- **回归风险**：极低（纯编译/打包结构调整，受 `Verify.ps1` + `BootstrapAssets.ps1 -Mode Validate` + `RunTests.ps1 -Full` 全量保护）。

---

## 5. Performance Budgets（8 人完整对局性能预算）

针对 **8 人完整对局（1920×1080，Packaged Development / Shipping，RTX 3060 Ti + i7-8700K 参考机，另列中端推荐机目标）** 提出可自动测量、可接入 CI/门禁的量化预算：

### 5.1 帧时与线程预算（参考机 1080p，无帧率上限）

> [App Spec 性能门禁](../../APP_SPEC.md)规定低画质 ≥ 120 FPS、高画质 ≥ 60 FPS（16.67 ms）。下表 High 平均帧时 `≤ 12.50 ms` 与 P95/P99 等更细的线是建议预算，比现行门禁更严，采用前需 PO 批准，未批准前不作为任何批次的合入门禁。

| 指标 | Low 预设（120 FPS 目标） | High 预设（60 FPS 目标） | 8 人极限混战高压窗口（High） | 当前 Packaged 实测（Run B2 / Run D） |
| --- | ---: | ---: | ---: | --- |
| 平均 Frame Time | **≤ 8.33 ms** (≥120 FPS) | **≤ 12.50 ms** (≥80 FPS 留余量) | **≤ 16.67 ms** (≥60 FPS) | Low `9.33–9.58` (**超**)，High `11.13–11.94` |
| P95 Frame Time | **≤ 10.5 ms** | **≤ 15.5 ms** | **≤ 20.0 ms** | Low `12.71–13.87` (**超**)，High `15.26–16.36` |
| P99 / 1% Low | **≤ 12.5 ms** (≥80 FPS) | **≤ 18.0 ms** (≥55 FPS) | **≤ 25.0 ms** (≥40 FPS) | Low `16.16` (**超**)，High `18.25–18.67` (**超**) |
| Game Thread 均值 | **≤ 6.5 ms** | **≤ 8.5 ms** | **≤ 12.0 ms** | Low `9.30–9.55` (**超**)，High `9.94–10.72` (**超**) |
| Render Thread 均值 | **≤ 5.0 ms** | **≤ 8.0 ms** | **≤ 11.0 ms** | Low `3.87–4.08`，High `7.47–8.40` (边缘) |
| GPU Frame Time 均值 | **≤ 4.0 ms** | **≤ 9.0 ms** | **≤ 13.0 ms** | Low `2.53–2.60`，High `7.09–7.29` |
| 单帧 Hitch（开局/退局） | **≤ 150 ms**（异步过场） | **≤ 150 ms** | **≤ 150 ms** | 当前 **`1,173–1,579 ms`** (**严重超标 10×**) |
| 局内单帧 Hitch（≥50 ms 次数） | **0 次/局** | **0 次/局** | **≤ 1 次/局（<80 ms）** | 当前单局 6–20+ 次（峰 `150–592 ms`） |

### 5.2 服务端、AI、网络、渲染与内存子系统预算（8 人满房）

| 域 | 指标 | 目标预算 | 当前实测 / 现状 |
| --- | --- | --- | --- |
| **Server Tick (60 Hz)** | 权威单帧总耗时（含 7 AI 或 8 真人） | 均值 **≤ 4.0 ms**，P99 **≤ 10.0 ms**，Max **≤ 16.0 ms** | 无头均值 `4.6 ms`，但 Max 达 **`149.8 ms`**（**超标 9×**） |
| **Authority Motion** | `LDPhase_Motion`（含 64 营地） | **≤ 0.8 ms/帧** | 当前 `1.07–2.80 ms/帧` |
| **AI (7 Opponents)** | `LDOpponentController` 合计 | 均值 **≤ 0.35 ms/帧**，单帧峰值 **≤ 3.0 ms** | 当前均值 `0.53–1.41 ms`，单调用峰值 **`67.22 ms`** |
| **Network（单客户端）** | 下行 / 上行带宽（正常战斗 / 8人混战峰值） | 下行 **≤ 10 KB/s**（峰 ≤ 20 KB/s）；上行 **≤ 4 KB/s** | 当前下行均 `27.5–31.3 KB/s`、峰 **`49.6 KB/s`** |
| **Network（Listen Host）** | 7 远端客户端总上行 | 均值 **≤ 70 KB/s (0.56 Mbps)**，峰 **≤ 140 KB/s** | 当前推演 `193–347 KB/s` (`1.5–2.8 Mbps`) |
| **Network（单包与弱网）** | `ClientFullView` 峰值载荷 / 3% 丢包 `obs_timeouts` | 单帧 **≤ 1,100 B**（单 MTU 不分片）；3% 丢包 **0 次超时** | 当前峰值 **`3,134 B`**；3% 丢包实测 **`1 次超时`** |
| **UI / Slate** | 局内总 Slate / Workshop 打开态 | 局内 **≤ 0.8 ms/帧**；Workshop 均值 **≤ 0.5 ms**、峰 **≤ 3.0 ms** | 当前局内 `1.75 ms/帧`，Workshop 峰 **`16.23 ms`** |
| **Rendering / Assets** | 角色 LOD0 三角面 / 场景 Masked 实心建筑 / CSM 距离 | 玩家角色 **≤ 20K**（带 3 级 LOD）；实心建筑 **0 个常驻 Masked**；CSM **≤ 8,000 cm** | 当前 `SK_Hooper` **73.6K (0 LOD)**、**362 处实心 Masked**、CSM **40,000 cm** |
| **Memory & GC** | 连续 3 局内存增量 / 单次 GC Pause | 跨局净增 **≤ 25 MB**；`CollectGarbage` + `IncrementalPurge` 峰值 **≤ 12 ms** | 服务端跨局 `+6 MB`（合格），但 `IncrementalPurge` 峰 **`76.3 ms`** |
| **Build & Cook** | 增量单文件 `.cpp` / 改内容定义 / 增量 Cook | 单 `.cpp` **≤ 30 s**；内容增量 **≤ 90 s**；增量 Cook **≤ 45 s** | 当前头文件级联构建 **609 s**（含 UBA OOM 杀进程），全量 Cook **250 s** |

---

## 6. Prioritized Backlog（按收益、严重程度、成本与依赖排序）

> 分为 5 个可独立审批、可独立验证的工程批次（Batch 1 → Batch 5）。Batch 1 只收结果逐位等价、无需 PO 拍板的服务端热点；标注【需 PO】的项改变 AI 时序、线协议或画面，单独审批。

| 排序 | ID | 优先级 | 优化项 | 所属批次 | 预期收益 | 实现成本 | 依赖关系 |
| ---: | --- | :---: | --- | :---: | --- | :---: | --- |
| 0 | `PERF-00` | **P0** | 首个提交只加 Insights 子 scope：Vision `BuildGrid`/列补齐（聚合计时）/`CoverageGround` 析构；`LDAI_Decide` 内 `DecideBuild`/`SelectDelivery`/`SelectCardSwap`/`IdleCards` 与 `FrameOwnBuild` 的 `Project`；静止体 Motion 拆重叠与提交外壳 | Batch 1 | 归因前提（不改行为） | 低 | 无 |
| 1 | `PERF-01` | **P0** | `BeginMatch` 改传 `bLazyCoverage=true`，沿用现有懒填充路径 | Batch 1 | 高（估计开局冻结 `1.2–1.4 s → < 200 ms`） | 低 | `PERF-00` |
| 2 | `PERF-02` | **P0** | 零输入营地体轻量提交：保留动态重叠、校验、`CompletedMotionStep`、零记录批次与计数，只省捕获/校验外壳 | Batch 1 | 中（估计 Motion `-0.6–1.0 ms/帧`） | 低-中 | `PERF-00` |
| 3 | `PERF-03` | **P0** | AI 构筑评分纯函数记忆化（单次 `Decide` 内按构筑内容复用；`Project` 跨决策缓存仅在键覆盖全部输入时做） | Batch 1 | 高（估计 `Decide`/`FrameOwnBuild` 各降 ≥ 50%，归因后定标） | 低-中 | `PERF-00` |
| 4 | `PERF-04` | **P0** | 被动效果按 `ELDDemoEffectOp` 预索引（保序、保重复项，随投影重建）+ `TraceReach` 零拷贝 + 可破坏物每世界列表；外层仍扫全部 `Bodies` | Batch 2 | 高（保 8 人极限构筑不雪崩） | 中（3–4天） | 无 |
| 5 | `PERF-05` | **P1** | 服务端覆盖扫描改用现有 `ContinueCoverage(Deadline)` 分帧；`NativeScopeCell` 多槽待计时证实后再做；懒填充追加式样本池/休息期预填充待 `PERF-00` 证实后再做；营地体反向唤醒（不引入新数值） | Batch 2 | 中-高（多真人房服务端 CPU） | 中 | `PERF-00/01/02` |
| 6 | `PERF-06` | **P1** | 拆分 `FLDCombatOwnerView` 冷热属性 + 取消 `DemoClock` 60 Hz `ForceNetUpdate` | Batch 2 | 高（降带宽与服务端序列化 CPU） | 中（2–3天） | 无 |
| 7 | `PERF-07` | **P1** | 【需 PO/美术】Medium/High Lumen 降级、动态代理禁 Indirect/DF 消 32 万次 CardCapture、CSM 收紧、局部阴影灯治理（Low 档本无 Lumen） | Batch 3 | 高（High 实测 RT -36%~-51%、GPU -23%~-26%） | 低-中（2–3天） | PO/美术批准 |
| 8 | `PERF-08` | **P1** | 【画面部分需 PO/美术】实心建筑还原 `BLEND_OPAQUE`（仅遮挡态动态换材质）+ `LDPropFade` 空间分区 & 无头跳过 + `SK_Chef_Cape` 布料去主线程等待 | Batch 3 | 高（GT -1.3 ms + GPU 深度/阴影显著减负） | 中（3–4天） | 与 `PERF-07` 协同 |
| 9 | `PERF-09` | **P1** | `ALDWorldViewRelay` 代理对象池（Entity/Projectile/Ground）+ 角色状态 Niagara 复用 + 消除运行时 `LoadSynchronous` | Batch 3 | 高（消 85ms RT 尖峰、76ms GC Purge、200ms 同步加载） | 中（3–4天） | 无 |
| 10 | `PERF-10` | **P1** | 全图 124 静态/6 骨骼网格生成 LOD + `SK_Hooper` 减面 + `SK_Chef` 4K 降档合并 ORM + 清理无用 `NeverStream` | Batch 4 | 中-高（低端 GPU 与 VRAM 显著受益） | 中（美术+程序 3–5天） | `PERF-07` |
| 11 | `PERF-11` | **P1** | Slate UI 减负：`LDWorkshop` 文本/图元缓存与关闭态休眠 + `LDHUDRebuildReadModel` 脏驱动 + `LDWorldLabels` 剪影单 CustomVerts 批处理 + `LDFog` `PF_G8` | Batch 4 | 高（Slate GT 1.75 → <0.7 ms，Workshop 峰值 16 → <3 ms） | 中（3–4天） | 正在进行的 Workshop/HUD 界面改动合入之后 |
| 12 | `PERF-12` | **P1** | 构建与工程效率：拆分 `LDDemoContentDefinitions.h`/`LDCombatDirector.h` + `BuildEditor` 并发上限 + 瘦身 `AlwaysCook` + 增量 Cook + Shipping 目标 | Batch 5 | 高（研发迭代效率翻倍 + 包体减 80–150 MB） | 中（3–4天） | 放在逻辑批之后减少冲突 |
| 13 | `PERF-13` | **P2** | 【需 PO + 规格评审】`ClientFullView` 覆盖位图增量/低频下发与单 MTU（升级线协议版本，保留丢包后完整快照恢复） | 多真人房需求排期后 | 高（多真人房带宽；1 主机 + 7 AI 无收益） | 中-高 | `PERF-06` |
| 14 | `PERF-14` | **P2** | 高延迟（200ms RTT）移动预测与服务器步进对齐调优（降低 711 次拉回） | Batch 5 | 中-高（改善跨区/公网手感） | 中-高（3–5天） | `PERF-06` |
| 15 | `PERF-15` | **P2/P3** | 日志降噪（Development 默认精简 `LD_HIT` 或可选异步写盘）+ 全局音频并发上限 + `DefaultEngine`/`DefaultGame`/`DemoEntry.ps1` 清理 | Batch 5 | 中（降开发包 I/O 与工具链摩擦） | 低（1–2天） | 无 |

**PO 决定**：7 AI 决策错峰已批准，并入 Batch 1；`PERF-07` 与 `PERF-08` 中改变画面的部分不进行；`PERF-13` 线协议改动在测量证明更高效后实施；§5 比现行门禁更严的帧时预算不采用。**不实施**：`AdvanceSynergyStates` 只扫 Contender（漏野怪冰刀伤害）、`NextDueMs` 量化（改变规则时点）、带唤醒半径的休眠（未经设计的新数值）。

---

## 7. Validation Plan（验证计划与防回归门禁）

每批优化合入前均执行“定量收益验证 + 零行为回归门禁”，禁止凭主观感觉宣称优化生效：

| 批次 | 定量收益验证入口与通过标准 | 功能 / 画面防回归门禁 |
| --- | --- | --- |
| **Batch 1**（`PERF-00/01/02/03`：子 scope、开局懒填充、静止营地体轻量提交、AI 评分记忆化） | 分支内用编辑器版同构建 A/B（同一埋点、同阶段、同调用量对照）：<br>1. `RunDemoOpponentCheck.ps1 -BotMatch -AICount 7 -MatchCount 2 -Trace`：开局 `LDStart_AuthorityCore` 降 ≥ 80%；到首个完整权威视图的时延下降；冷区首访不新增 ≥ 100 ms 尖峰；`LDVisionObserverCoverage` 峰值不高于基线；静止体 Motion 均值降 ≥ 30%；`LDAI_Decide` / `LDAI_FrameOwnBuild` 降幅在 `PERF-00` 归因后定标（不做 `Project` 跨决策缓存时不硬卡 `FrameOwnBuild` 减半）；无可归因于 `LDAI_` / `LDStart` 的 ≥ 100 ms 尖峰。<br>2. 打包版 A/B 与 `RunPerfBudget.ps1 -Match -PackageRoot`（3 次取中位数）由集成者执行，不作本批门禁。 | `Verify.ps1`；新增一致性测试：懒/立即覆盖逐位一致（含桥上/桥下首帧）；记忆化开/关在相同输入与初态下 `Decide` 输出及策略后态一致；轻量提交下冲刺命中、击退、仇恨唤醒、重叠行为与 `AuthorityStationarySteps` 提交次数一致；`RunTests.ps1 -Filter` 跑 `Lockdown.Rules.` 下的 `DemoVision.GeometryParity`、`DemoVision.CoveragePublication`、`DemoBodyMotion`、`DemoCamp`、`DemoSkillExpansion.DashCapsuleContact`、`Combat.Dash.TargetRefresh`、`DemoOpponentPolicy` 与新测试；`RunDemoCampCheck.ps1`、`RunDemoVisionCheck.ps1` 各一次 |
| **Batch 2**（`PERF-04/05/06`：被动预索引、服务端覆盖分帧、冷热复制） | 1. 新增/复用 8 人极限合法构筑压力夹具（见下方补充项）：验证 `LDEffects_SkillContent` 降幅与 `ApplyPendingHits`、Server Tick P99；<br>2. 打包版 `RunDemoVisionCheck.ps1`（洁净与 `-NetEmulation "-PktLag=80 -PktLagVariance=20 -PktLoss=3"`）：`obs_timeouts` 与下行带宽不高于基线；<br>3. 4+ 客户端并行实测服务端 `LDVisionSample` P99 `≤ 2 ms` | `RunTests.ps1 -Full`（重点 `DemoVision*`、`LDCombat*`、`LDSkillCraft*`）+ 预索引开/关结算对照 + `RunDemoVisionCheck.ps1` + `RunDemoCombatCheck.ps1` + `RunDemoGrowthLinkCheck.ps1` |
| **Batch 3**（`PERF-07/08/09`：Lumen/阴影/Opaque/布料/代理池） | 1. 打包版 `RunPerfBudget.ps1 -Match -Trace`：High crowd RenderThread `≤ 5.5 ms`、GPU `≤ 5.5 ms`、`MeshCardCapture` 降至 **0**、`UpdateAllPrimitiveSceneInfos` max `< 10 ms`、`STAT_EndParallelClothTask` `< 0.2 ms`、`FlushAsyncLoading` max `< 10 ms`；<br>2. 打包版 3 局渲染客户端长跑：监控 VRAM/Private Bytes 曲线与 `IncrementalPurgeGarbage` max `≤ 12 ms` | `CaptureDemoArt.ps1` + `CaptureFeelSample.ps1`（人工对比 `docs/systems/vfx/approved/` 与阴影/建筑透视可读性）+ `RunDemoCoreCheck.ps1` |
| **Batch 4**（`PERF-10/11`：LOD/减面/Slate UI 缓存） | 1. 无头 `audit_map_assets.py` 复盘：`single_lod_only = 0`，`SK_Hooper ≤ 20K tris`，实心建筑 Masked = 0；<br>2. `LDBuildRingProbe`（扩展至 25 批牌包 + 40 背包牌）Insights：`LDWorkshop_PaintOpen` max `≤ 3 ms`，总 Slate GT `≤ 0.8 ms/帧`，`LDWorldLabels` 遮挡态 DrawElements 降幅 ≥90% | `CaptureUICoverage.ps1 -AllSizes` + `BootstrapAssets.ps1 -Mode Validate` + `ImportDemoArt.ps1 -Mode Validate` |
| **Batch 5**（`PERF-12/14/15`：构建/Cook/Shipping/高延迟移动/日志） | 1. 记录改动核心 `.h` 后的增量编译时间与 UBA 峰值提交内存（0 次 OOM kill）；验证增量 Cook `≤ 45 s` 与包体缩减；<br>2. 新增 **Shipping Build** 打包并跑完整 `RunPerfBudget` 对比 Development vs Shipping；<br>3. `NetEmulation "-PktLag=200 -PktLagVariance=10 -PktLoss=1"` 下验证移动校正次数较基线显著下降 | `Verify.ps1` + `RunTests.ps1 -Full -ImportTests Run` + `PackageWin64.ps1`（Dev & Shipping）+ `RunDemoCaptureCheck.ps1` |

### 需补齐的 4 项专项基准测试（建议在 Batch 1–2 期间落成）
1. **8 人同屏极限合法构筑压测夹具**（DEV-only）：8 名满级角色聚集至同一镜头范围，装载高频合法构筑（如 `fan_shot` + `skewer` + `bouncy` + `contagion` + `encore` + `wall` + `mine` + `gravity` + `desk_fan` + `double_stall` + 五元素反应），持续施法 30 秒采集 GT/RT/GPU/P99/子步倍率/网络包峰值。
2. **25 牌包 + 40 背包牌构筑页压测**：扩展 `LDBuildRingProbe` 验证极端后期构筑页的布局与重绘上限。
3. **Shipping Build 打包与对比基线**：为 `PackageWin64.ps1` 增加 `-Configuration Shipping`，产出真实发布版帧率与包体基线。
4. **多真人联机压测（≥4–8 真实客户端）与中低端显卡实测**：实测 8 人真实连接下 Listen Host CPU/上行带宽与 1660/3050 级显卡 1080p 表现。
