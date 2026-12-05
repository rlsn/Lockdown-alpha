# CI 与发布

## 打包与产物

```powershell
.\Scripts\PackageWin64.ps1                 # 全量 cook
.\Scripts\PackageWin64.ps1 -Iterate        # 只重 cook 本工作区上次 cook 后改过的包
.\Scripts\PackageWin64.ps1 -SkipCook       # 只改了 C++：重编 exe，沿用上次 cook 的内容
.\Scripts\OpenPackaged.ps1 -PackageRoot '<本次 Archive 目录>'
```

打包脚本先检查 Demo 源/载荷/contract，再验证 Bootstrap，将前端、Demo 对局与特效测试关卡一起烹饪进 Win64 包。
成功输出记录独立的 Demo entry contract、产品版本、cook 方式（`full`/`iterate`/`skip`）、源输入与包文件摘要。
编译并行度默认交给 UBT（每物理核一个动作，按空闲内存收紧），`-MaxParallelActions` 只在需要压低时传。
`-Iterate`、`-SkipCook` 复用本工作区 `Saved/Cooked` 里上一次的 cook，工作区还没有时直接失败；
`-SkipCook` 只换 exe 和随 exe 暂存的载荷文件，改过的资产与生成资产不会进包；改了这些时用 `-Iterate`，发布与验收用全量 cook。
包内不带用不上的引擎附件：`Lockdown.uproject` 关闭默认启用的 `NNEDenoiser`（连带它拉进的 ONNX Runtime、
DirectML 与降噪模型），并把一批游戏不用的默认引擎插件（媒体播放、Metasound、Paper2D、LiveLink、消息总线等）限定为只在编辑器加载；
脚本删去 UAT 按 Development 配置一律放入、但 D3D12 包从不加载的 Vulkan 校验层，以及只在 `-d3ddebug` 时加载的 `d3d12SDKLayers.dll`；
GPU 崩溃转储用的 Aftermath 与写调用栈用的 `dbghelp.dll` 保留。`DefaultGame.ini` 把 Development 包的 Oodle 压缩等级设为 7（与发行包相同）。
资产开始引用其中某个插件（名称表出现它的 `/Script/<模块>`）时，把它从限定列表里移除。
`OpenPackaged.ps1` 拒绝没有对应 manifest、包含旧 map set 或可执行文件摘要不符的包。
打包完成不代表运行、联机或新 Demo 验收已经通过。

## 产品版本

产品版本是 `Config\DefaultGame.ini` 的 `ProjectVersion`：加入房间按它校验，`PackageWin64.ps1` 也从这里读取。
`main` 上它只是版本线（有人经 PR 改 minor/major 时才变），已发布的版本以 tag 为准：试玩打包工作流在本地版本提交里写入
发布版本和 `[Lockdown.Build] bReleaseBuild=True`，只随 tag 推送。标题页显示“版本 X.Y.Z (<短提交>)”（提交读不到时为 `unknown`），
只有该标志为 True 的构建显示裸版本号；其他构建（编辑器、本地打包）写成“版本 X.Y.Z-dev (<短提交>)”（打包自有未提交改动的工作区时注明），以免被当成某个发布版。
`main` 上的标志必须保持 False，试玩打包的 `plan` 遇到 True 会拒绝。
它不同于 `Lockdown.uproject` 的 `FileVersion`/`EngineAssociation`，也不同于协议、目录与枚举版本。

## PR 检查与试玩打包

`.github/workflows/pr-check.yml` 在指向 `main` 的非草稿 PR 每次推送（以及转为 Ready for review）时运行，
同一 PR 的新推送会取消未完成的旧运行。按整个 PR 相对 base 的差异分流：每个 PR 都在轻量 `scope` 任务内运行 `Scripts/CheckDocs.py`；
只改 `docs/**` 或 `*.md` 时，`python` 与 `native` 都跳过；混有代码、数据或工作流改动时仍运行相应检查。它分三个任务：
- `scope`（GitHub 托管）：`Scripts/CIChangeScope.py` 按 PR 合并提交相对 base 的改动选择 `docs|python|native` 门槛。
  改到 `Source`、`Config`、`SourceData`、`Content`、PowerShell 脚本或 `RunTests.ps1` 加载的 Python 脚本
  （及其在 `Scripts` 内的全部 import）时需要原生门槛；只改其他 `Scripts/*.py` 或工作流时不需要。
  它同时输出 `import_tests=run|skip`：数据导入测试的输入（见[验证手册](VERIFICATION.md#数据导入测试组)）没有改动时，
  原生任务以 `RunTests.ps1 -Full -ImportTests Skip` 运行其余全部必需测试。
- `python`（GitHub 托管 Windows，非纯文档 PR 才跑）：`Scripts/RunPythonTests.py` 以最多 4 个进程并行执行
  `Scripts` 下的 Python 测试（与 `unittest discover` 同一组测试和通过规则，带类级夹具的测试类整体留在一个进程里）。
  工作进程不是守护进程，测试可以再开进程：`ExportDemoNativeFixtures.py` 默认按 CPU 数并行编译夹具用例
  （`--jobs` 可调，输出字节与串行一致），`RunTests.ps1` 经 `--cache` 走同一导出。
  其中 `TestRuleReport.py` 核对门禁集合就是源码注册宏里的全部规则测试且没有重名；注册了却没跑出结果的测试（被编译掉、注册失败）会让原生门禁失败。
  不需要 Unreal 与 LFS 内容；本地也可直接运行 `python -B .\Scripts\RunPythonTests.py`。
  每次运行的完整输出另存到 `Artifacts\PythonTests\<时间>-<pid>.log`（保留最近 10 个），输出最后一行 `Log:` 给出路径；
  失败的测试 id 记在 `Artifacts\PythonTests\last-failed.json`，每次运行覆盖。`--failed` 只重跑这些测试，
  输出标注“PARTIAL RUN (--failed), NOT A GATE”，不能代替 CI 门禁；没有失败记录时报错退出。
- `native`（维护者本机的自托管 runner，仅在需要原生门槛且分支在本仓库内时）：增量 `BuildEditor.ps1` 与
  `RunTests.ps1 -Full`，失败时上传 Artifacts 证据，不使用本地 Verify 缓存或依赖筛选。
  Ready PR 每次推送都会触发 CI；迭代保持 Draft，或攒一批再推。runner 关闭时它在 GitHub 上排队；fork PR 不在这台 runner 上运行。
  `CIResetWorkspace.ps1` 清空 Artifacts 时保留按输入哈希校验的夹具缓存 `Artifacts\DemoContentFixtureCache`。
它覆盖每个 PR 的最低门槛，不代替改到场景时应跑的 `RunDemo*Check`。

`.github/workflows/nightly-package.yml` 仅支持手动触发。在 Actions 页打开 **Playtest package**，选择 `main` 并点击 **Run workflow**。
它只在维护者本机的自托管 runner（标签 `lockdown-ue58`）上执行，每次运行发布一个试玩版本，
检出的是任务开始时 `main` 的最新提交（不是排队时的提交）：
- `main` 上没有新提交（已有 `vX.Y.Z` tag 指向 HEAD，或指向以 HEAD 为父提交的版本提交）时直接跳过；
  手动运行勾选 `force` 时仍发布下一个 patch。
- `Scripts/CIReleaseVersion.py` 选版本：`Config/DefaultGame.ini` 的 `ProjectVersion` 还没有 tag 且比最新 tag 新时
  直接使用（有人经 PR 改到新的 minor/major）；否则取两者较新者的 patch+1。
  每次发布都在 `main` 最新提交之上本地提交 `chore: release version X`（写入版本与 `bReleaseBuild=True`），打包这个提交。
  它不推送到 `main`（`main` ruleset 要求 PR，个人仓库也无法把 GitHub Actions 加入 bypass），
  只随 tag `vX` 推送；所以包内版本、清单与 tag 一致，`main` 上的 ini 保持基础版本，已发布的版本以 tag 为准。
- 增量 `BuildEditor.ps1`（cook 需要最新的编辑器模块）、`PackageWin64.ps1`，核对清单的版本、提交与干净工作区，
  把 Archive、manifest、`Package.log` 与 `README.txt` 启动说明打成 `Lockdown-vX-win64.zip`，
  调试符号 `Lockdown.pdb`（约占解压后包体的三分之一）不进主包，按原相对路径单独打成 `Lockdown-vX-win64-symbols.zip`，
  解压到同一目录即位于 exe 旁；本地 `PackageWin64.ps1` 的输出仍保留它。
  推送 tag `vX` 并以这两个文件发布为 Release `vX`；发布失败时撤回刚推送的 tag，重跑会再次发布。
  随后只保留最新两个 `vX.Y.Z` Release，更早的删除但保留 tag：tag 保存已发布的提交，也是下一个版本号的依据。
- 产品版本参与加入房间的校验，试玩时所有玩家需使用同一个 Release。
打包工作流不重跑测试与场景：`main` 上每个提交都已通过 PR 检查，它只负责尽快出包。该包本身没跑过任何 `RunDemo*Check` 场景，不能代替里程碑验收。

runner 不装成服务，只在手动打开期间接任务；关闭期间排队的运行在 GitHub 上最多等待 24 小时。
一台 runner 同时只跑一个任务，Start 在本机已有任何 runner 进程时拒绝启动，
所以这台机器上同一时间最多一个 CI 任务，其余在 GitHub 上排队。
所有任务共用 runner 目录下的同一个工作区。每个任务开始时 `Scripts/CIResetWorkspace.ps1` 清掉未跟踪文件、
上次的 Artifacts、`Saved` 下的日志、崩溃转储、自动保存与暂存包；`Binaries` 与 `Intermediate` 保留用于增量构建，
合计超过 12 GB 时整体删除并从头构建；所在盘可用空间不足 10 GB 时任务直接失败。

```powershell
.\Scripts\CIRunner.ps1 Install -RunnerRoot <runner 目录>   # 每台机器一次，需要仓库管理员的 gh 登录
.\Scripts\CIRunner.ps1 Start    # 以 BelowNormal 优先级打开，构建进程继承该优先级
.\Scripts\CIRunner.ps1 Stop     # 立即关闭；正在跑的任务会被终止并记为失败
.\Scripts\CIRunner.ps1 Status
```

仓库是公开的，Install 与每次 Start 会把 `CIJobGuard.ps1` 复制进 runner 目录，作为任务开始钩子：
只接受本仓库的 `schedule`、`workflow_dispatch`，以及分支在本仓库内的 `pull_request`；
fork PR、`pull_request_target` 等其他任务在第一步之前就被拒绝。
仓库设置要求所有外部贡献者的 fork PR 工作流都需维护者批准。
