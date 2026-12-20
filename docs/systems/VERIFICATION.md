# 验证与场景矩阵

运行入口见[开发指南](../DEVELOPMENT.md#验证)，CI 门禁见 [CI 与发布](CI_AND_RELEASE.md)。

## 最小验证选择

路径到检查的映射由[本地选择器](../../Scripts/LocalVerification.py)定义，用 `.\Scripts\Verify.ps1 -Plan -Json` 查看。下面只列不能从路径决定的场景选择。

| 需要证明的行为 | 最小本地验证入口 |
| --- | --- |
| 必须由真实拥有连接证明的联机/视野/阶段行为 | 按需选跑对应 `RunDemo*Check.ps1`：`Core`（初生/运动/返场）、`Combat`（寻路/施法/追击/离屏帧）、`GrowthLink`（成长指令的回执与视图同步、一次真实击杀）、`Camp`（反击、回位、段内清空和中场整图重置）、`Vision`（视野隔离/`-ReactionOnly`/`-IceOnly`）、`Capture`（三段野外+终局抢章+断线恢复）、`Opponent`（满房 AI）、`SessionFault`（退房/拒入/房主离开） |
| 整局能否跑完、有没有报错（AI、权威步、营地、结算一起跑） | `.\Scripts\RunDemoOpponentCheck.ps1 -BotMatch`（见[机器人对局](#机器人对局)） |

### 按问题性质选最便宜的入口

同一个问题用能证明它的最便宜的一层，不用更贵的一层重复证明；耗时是本机编辑器版的典型墙钟（含进程启动，编辑器版到地图就绪约 15–30 秒，打包版约 5 秒）。
渲染入口在房主被拒绝进入地图、断言或权威故障时立即失败并给出日志行；连续漏三页也立即停，不逐页等超时。

| 问题性质 | 入口 | 典型耗时 | 何时跑 |
| --- | --- | --- | --- |
| 公式、数值、状态机、结算 | 规则测试：`Verify.ps1 -Filter <测试全名>`（无渲染、隔离世界） | 约 35 秒 | 本批新增或修改了测试时 |
| AI 决策、整局能否跑完 | `RunDemoOpponentCheck.ps1 -BotMatch`（固定步长加速、无渲染） | 7–9 分钟 | 改 AI、权威步或结算流程的一批 |
| 特效、动作、打击感的画面 | `CaptureDemoArt.ps1`、`CaptureFeelSample.ps1`（验证舞台直接触发，不走对局） | 1–2 分钟 | 画面有变化的一批，一次 |
| 界面页面 | `CaptureUICoverage.ps1 -Pages <页面名前缀>`：只拍这些页并在最后一页后结束，途中的页照走不拍；阶段倒计时由 DEV `AdvanceCountdown` 跳过；默认只拍 1920×1080、100% 字号，`-AllSizes` 加拍 1280×720 与 125% | 只拍结算页约 1 分钟（`-Pages Match_Results`：房主带 AI 单独开局，DEV `DecideMatch` 直接锁定结果，不走整局），只拍房间页约 2.5 分钟，只拍第一次休息各页约 5.5 分钟，对局全部页约 10.5 分钟 | 界面有变化的一批，按改到的页选；全部页与 `-AllSizes` 只在集成；改到 `LDUIRoot.*` 时 `Verify.ps1` 自动加跑 `-Pages Match_Fault`（故障片花的回主菜单按钮） |
| 指令、回执、视图同步等真实拥有连接行为 | 对应的 `RunDemo*Check.ps1` 最小场景 | GrowthLink 约 1 分钟，Combat 约 4 分钟，Core、Camp、Vision 3–6 分钟，Capture 约 11 分钟 | 改到该行为的一批，一次 |
| 满房真实连接 | `RunDemoOpponentCheck.ps1`（实时整局） | 约 15 分钟 | 只在集成 |
| 帧率 | `RunPerfBudget.ps1 -Match -PackageRoot <打包目录>` | 约 1.5 分钟，另加打包 | 只在集成 |
| 真负载节奏（转场尖峰、终局弹幕尾帧） | `RunPerfBudget.ps1 -Pacing -PackageRoot <打包目录>`（见[真负载节奏](#真负载节奏)） | 约 3–4 分钟，另加打包 | 改营地转场、特效预算或飞行特效的一批，集成时一次 |
| 打包 | `PackageWin64.ps1`（只改 C++ 用 `-SkipCook`，改了少量资产用 `-Iterate`） | 本机热工作区全量约 2–3 分钟，`-Iterate` 约 1.5 分钟，`-SkipCook` 约 1 分钟；新工作区首次约 6 分钟 | 只在集成 |

### 成长的四层验证

成长相关的行为按层验证，每层只证明它能证明的东西；精确数值只写在前两层。

| 层 | 证明什么 | 入口 |
| --- | --- | --- |
| 规则测试 | 公式、结算、状态机的精确数值 | `Lockdown.Rules.DemoGrowth*`、`Growth.*`，PR CI 全跑 |
| 权威层集成测试 | 多个系统在隔离世界里一起结算，不要渲染和网络 | 如 `Lockdown.Rules.DemoAssist.Settlement`（`LDGrowthRulesTests.cpp`） |
| 真连接短场景 | 指令能到、回执能回、拥有者自己的视图与 HUD 跟上 | `.\Scripts\RunDemoGrowthLinkCheck.ps1` |
| 机器人对局 | 整局跑完、没有报错、每个 AI 都在成长 | `.\Scripts\RunDemoOpponentCheck.ps1 -BotMatch` |

`RunDemoGrowthLinkCheck.ps1`（探针 `LDDemoGrowthLinkProbe.cpp`）覆盖局中选牌、装卸、加点的回执与拥有者视图，以及换投送与模式切换仍被拒绝；只断言不变量，不重算期望数值，也不断言属性点（热搜存活点随时到账）。

### 机器人对局

`RunDemoOpponentCheck.ps1 -BotMatch [-AICount <1-7>] [-MatchCount <1-50>]`：一个闲置的无头 Listen Host 加满房 7 个 AI（`-AICount` 可改），以 60 步/秒固定步长不渲染地打完整局，一局含启动约 5–7 分钟墙钟。
`JudgeBotMatch.py` 读取 `Telemetry.json`、各局 `MatchNN.json` 与日志，只判不变量，结论写入 `Verdict.json`：

- 结果、墙钟、日志与房间完整性的失败条件见 [`judge`](../../Scripts/JudgeBotMatch.py#L69)；
- 每个 AI 都放过技能卡面且经验有增长。

`LogLD*: Warning: LD_*` 一类的游戏告警（如营地回位受阻 `LD_CAMP_RETURN_DEAD_END`、Boss 寻路被拒 `LD_BOSS_PATH_REJECTED`）按标识计数并列出，不判失败。
引擎错误行照常判失败：历史上的 `LogAssetManager: Error: Duplicate Rule overrides found for asset PrimaryAssetLabel:特效_方向技能_飞行`（以及界面覆盖里的 `特效_玩家阵亡`）来自运行时反复同步加载标签资产（P1-E 已改为只读注册表里的层，见 [VFX](VFX.md)），由 `CheckOfflineContracts.py` 的运行时标签加载检查防止回归。
等级、击杀数、胜者与任何平衡数值都不判；它只有 Host 一个进程，没有远端连接，不能代替真实拥有连接的满房检查（不带 `-BotMatch` 的原入口）。

### 真负载节奏

`RunPerfBudget.ps1 -Pacing`（探针 `LDDemoPerfBudgetProbe.cpp` 的 `-LDDemoPerfBudgetPacing`，隐含 `-Match` 与 `-Audio`）：真实对局、满房 AI、开真实音频（不带 `-nosound`；其他模式加 `-Audio` 也可开声）、高画质，
房主经 DEV 跳过（`SkipPreparation`、`AdvanceCountdown`、`OpenCapture`，只缩短两个测量窗之间的等待）依次走完三个窗：

| 窗 | 范围 | 指标 |
| --- | --- | --- |
| `rest_entry` | F1 末尾到 R1 训练营地分帧就绪、放开屏障后 3 秒 | 最大帧（`frame_max_ms`） |
| `rest_exit` | R1 返场倒计时开始到 F2 开场后 3 秒（含营地分帧退役与站起的入场保持） | 最大帧 |
| `final_barrage` | 终局开场 3 秒后，房主（DEV 免伤、每秒传送到其余参赛者中心南侧）身边 15 m 内至少 6 名存活参赛者的帧，满 600 帧或 120 秒止，少于 300 帧判测量无效 | 99 分位帧（`frame_p99_ms`） |

仓库里批准过的帧率预算只有满员人群的平均帧（[内容与数值：性能预算](../demo/CONTENT_AND_BALANCE.md#性能预算)），没有转场最大帧与混战 P99 的批准值。
所以这三个窗只报告、不判失败：报告 `PerfBudget.json` 的 `pacing` 列出每窗的值与**提议阈值**（`proposed_threshold_ms`：转场最大帧 50 ms，即高画质 60 FPS 预算的 3 帧；弹幕 P99 33.3 ms，即 2 帧），`gated=false`；
超出提议值或窗内有着色器编译帧时脚本只发警告。测量本身失效（缺窗、帧数不足、没有真实音频设备、检查失败）照常失败。提议阈值经 PO 批准后再改为门禁。

### 数据导入测试组

`RunTests.ps1` 默认 `-ImportTests Auto`：由 `CIChangeScope.py --worktree` 检测 `SourceData`、导出脚本与导入器 `#include` 闭包，未改动时自动跳过 5 个重型导入测试（`DemoContent.TypedProjection/StrictRefusal/AtomicAssetRoundTrip`、`DemoWorld.TypedProjection/AtomicAssetRoundTrip`）并复用 `Artifacts\DemoContentFixtureCache` 的 `runtime` 夹具；改到导入链路时传 `-ImportTests Run` 跑完整变异/拒绝矩阵。完整套件必须显式传 `RunTests.ps1 -Full`。

## Verify 选择、缓存与工作区成本

- **静态依赖选择（`LocalVerification.py`）**：比较工作区（含未提交与未跟踪文件）与 `origin/main` 的合并基点，复用 `CIChangeScope.py` 提取 Python import、字面量脚本/数据路径与项目双引号 `#include`（`.cpp` 通过同名 `.h` 关联使用者，不导入运行测试代码）。超过 12 个 Python 测试模块或 80 项原生规则时，计划标为交 [CI](CI_AND_RELEASE.md#pr-检查与发布打包)，不自动跑本地全量；显式 `-Filter` 也不能经 Verify 启动完整套件。可用 `.\Scripts\Verify.ps1 -Plan -Json` 或模拟路径 `-Plan -Paths <路径>` 预览选择结果，模拟路径不写缓存。`RunChain.ps1` 只是按序串联构建、`-Filter` 与 `-Scenario` 并在首错停止的便捷包装，不是门禁；`Verify.ps1`、`RunTests.ps1` 与 `Common.ps1` 自动将控制台和 Python 子进程设为 UTF-8。
- **通过缓存与失效边界（`Artifacts\Verification`）**：命令、输入内容/目录成员、Python/工具环境、构建输出及日志摘要一致时复用通过记录；文档检查对所有变更运行且不缓存，以覆盖任意链接目标变化，涉及 Git 索引和 LFS 的素材检查也不缓存。构建记录覆盖 `Source`、`Config`、`.env`、插件、`.uproject`、构建脚本及 `Lockdown.Build.cs` 列出的三份载荷，改普通资产不使构建记录失效；规则测试记录覆盖整个 `SourceData` 与 `Content`。删除证据、失败、运行中输入变化都不能写入缓存；切换或维护外部引擎/SDK 后加 `-Force`，本机缓存不替代 CI。
- **场景 harness 与失败处置**：`Core`、`Combat`、`Camp`、`GrowthLink`、`Capture`、`Vision`、`Opponent`、`SessionFault` 共用 `DemoEntry.ps1` 进程与证据 harness，新增场景只维护探针参数与断言，不复制端口、身份、轮询与退出流程。失败先查本次 `Artifacts` 日志与断言，不原样重跑碰运气；修复后只重跑失败项（Python `--failed`，原生 `-Filter <失败全名>`），无关失败保留证据不扩大范围。合并冲突涉及生成文件（`Content/Lockdown/Data`、生成资产、`*Contract.h`）时沿 Sync 入口重新生成，不手工拼接。改了 `Source` 的 fork PR 不跑自托管 runner，须在本地用 `Verify.ps1 -Filter` 跑受影响规则前缀并在 PR 写明结果，合并前由维护者在本仓库分支补跑原生门禁。
- **构建与 worktree 耗时**：新 worktree 不继承 `Binaries` 与 `Intermediate`（严禁跨工作区复制它们来承诺增量复用），首次先 `git lfs pull`，冷启动构建约 3–6 分钟（同机还有其他构建或场景在跑时可超过 10 分钟）；增量只改 `.cpp` 约 15–30 秒，改被广泛包含的头文件约 2.5 分钟，因此头文件改动尽量攒在同一批，串行任务优先复用已构建工作区。

## 合并前与里程碑检查

Ready PR 由 `.github/workflows/pr-check.yml` 自动把关 `scope -> python -> native (BuildEditor + RunTests -Full)`。里程碑交付或发布冻结前在打包版执行完整检查：

```powershell
.\Scripts\BuildEditor.ps1 -FullUnity
.\Scripts\BuildGame.ps1 -FullUnity
.\Scripts\RunTests.ps1 -Full -ImportTests Run
python -B .\Scripts\RunPythonTests.py
.\Scripts\BootstrapAssets.ps1
.\Scripts\PackageWin64.ps1
.\Scripts\RunDemoVisionCheck.ps1 -PackageRoot '<Archive目录>'
.\Scripts\RunDemoOpponentCheck.ps1 -PackageRoot '<Archive目录>'
.\Scripts\RunDemoOpponentCheck.ps1 -BotMatch -MatchCount 3 -PackageRoot '<Archive目录>'
.\Scripts\RunDemoGrowthLinkCheck.ps1 -PackageRoot '<Archive目录>'
```

AI 多局遥测（诊断用，非门禁）：`.\Scripts\RunDemoOpponentCheck.ps1 -Telemetry -Accelerated -MatchCount <1-50> [-AICount <1-7>]`（60 步/秒固定步长，约 2 倍速以上跑完，默认 3 个 AI，输出 `Summary.json`；只记录不判定）。

## 编辑器进程的启动开销

- `Common.ps1` 设 `UE-ZenLimitProcessLifetime=false`：本机 `zenserver.exe` 在脚本结束后继续留在后台，下次启动直接连上；需要时可手动结束。
- `DemoEntry.ps1` 给编辑器版游戏进程加 `-AssetRegistryCacheRootFolder=<工作区>\Intermediate`，否则每次新的 `-UserDir` 都会重读全部资产。
- `RunTests.ps1` 显式启用 `GameFeatures`（`-DisablePlugins=AllToolsets` 会连带关掉它而触发引擎断言），并以空地图启动编辑器。
- 自动化、场景、采集和 `-game` 启动都带 `-DisablePython`。项目启用的插件用 `-DisablePlugins` 关不掉，Python 也会经 `ModelContextProtocol` 的 `ToolsetRegistry` 依赖被加载；这个开关能跳过 Python 初始化和插件的 `init_unreal.py`。

## 多人共用一台机器

一台机器上的并行会话（包括各自 worktree 里的 AI 会话）共用三种资源，等待它们是并行开发最大的时间开销：

| 资源 | 上限 | 做法 |
| --- | --- | --- |
| 引擎构建（`BuildEditor`、`BuildGame`、Verify 的构建步骤） | 全机同时 1 个：共享引擎 `Build.bat` 全局互斥，第二个构建会被阻塞或以 `ConflictingInstance` 失败 | 已有 UBT（`dotnet ... UnrealBuildTool.dll`）在跑时先做别的，不重复发起；所以每批只构建一次 |
| 打包（`PackageWin64.ps1`） | 全机同时 1 个：UAT 单例，跨工作区须串行 | 只在集成分支上做 |
| 渲染运行（截图、录制、带画面的场景、`-game`） | 同时最多 2 个 | 每批一次，一次覆盖全部改动 |
| 帧率测量（`RunPerfBudget.ps1`） | 独占：期间没有其他渲染运行、构建、cook 或着色器编译 | 只在集成分支上做；环境不干净时测得的数字作废 |
| 无头编辑器进程（规则测试、无画面场景） | `<= 3` 个 | — |

`BuildEditor.ps1`、`BuildGame.ps1` 与 `PackageWin64.ps1` 传入 `-UBADisableRemote`，不使用远程构建代理，也不开启本地 `UbaServer` 监听端口。
`RunTests.ps1` 与编辑器版 `RunDemo*Check.ps1` 通过 `UE_SKIP_UBT_SDK_SETUP=1` 跳过启动期 SDK 校验，不被他人的构建阻塞。
编辑器开着且启用 Live Coding 时，同一工作区的构建会被拒绝，先关编辑器。
需要编译和截图的会话同机最多两个；第三个并行任务选不占引擎的工作（文档、数据、Python、资产制作），否则它的时间主要花在排队上。
