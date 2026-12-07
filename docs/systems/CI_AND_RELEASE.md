# CI 与发布

## 打包与产物

```powershell
.\Scripts\PackageWin64.ps1                 # 全量 cook
.\Scripts\PackageWin64.ps1 -Iterate        # 只重 cook 本工作区上次 cook 后改过的包
.\Scripts\PackageWin64.ps1 -SkipCook       # 只改了 C++：重编 exe，沿用上次 cook 的内容
.\Scripts\OpenPackaged.ps1 -PackageRoot '<本次 Archive 目录>'
```

打包参数、输入检查、产物清单与附件筛选见 [PackageWin64.ps1](../../Scripts/PackageWin64.ps1)；启动时的清单与摘要检查见 [OpenPackaged.ps1](../../Scripts/OpenPackaged.ps1)。

迭代可复用 cook，但发布与验收使用全量 cook；只换可执行文件不能证明资产已更新。打包完成不代表运行、联机或 Demo 验收已经通过。
资产需要新的引擎模块时，应重新评估编辑器专用插件限制，不以减小包体为由破坏资产。

## 产品版本

产品版本以 [DefaultGame.ini](../../Config/DefaultGame.ini) 为输入，发布版本选择、发行标志与 tag 关系由 [CIReleaseVersion.py](../../Scripts/CIReleaseVersion.py) 定义。
产品版本不同于工程格式、引擎关联、协议、目录或枚举版本；本地开发构建不能冒充已发布版本。

## PR 检查与试玩打包

PR 的触发、权限与任务依赖以 [pr-check.yml](../../.github/workflows/pr-check.yml) 为准；分流由 [CIChangeScope.py](../../Scripts/CIChangeScope.py) 与其[回归](../../Scripts/TestCIChangeScope.py)约束。
原生测试注册集合与报告完整性由 [CheckRuleReport.py](../../Scripts/CheckRuleReport.py) 及其[回归](../../Scripts/TestRuleReport.py)约束。
Python 执行、日志和失败重跑入口见 [RunPythonTests.py](../../Scripts/RunPythonTests.py)。

CI 是最低门槛，不代替受影响场景的验证；局部失败重跑也不能代替完整门禁。为减少自托管机器的重复开销，迭代保持 Draft 或攒一批再推。

在 Actions 中手动运行 **Playtest package**；步骤、发布清单与保留策略见 [nightly-package.yml](../../.github/workflows/nightly-package.yml)。
所有试玩者使用同一个 Release。打包工作流不代替场景和里程碑验收。

```powershell
.\Scripts\CIRunner.ps1 Install -RunnerRoot <runner 目录>   # 每台机器一次，需要仓库管理员的 gh 登录
.\Scripts\CIRunner.ps1 Start    # 以 BelowNormal 优先级打开，构建进程继承该优先级
.\Scripts\CIRunner.ps1 Stop     # 立即关闭；正在跑的任务会被终止并记为失败
.\Scripts\CIRunner.ps1 Status
```

runner 生命周期见 [CIRunner.ps1](../../Scripts/CIRunner.ps1)，工作区清理与磁盘门槛见 [CIResetWorkspace.ps1](../../Scripts/CIResetWorkspace.ps1)，准入规则见 [CIJobGuard.ps1](../../Scripts/CIJobGuard.ps1)。
自托管机器不承接外部贡献者的未受信代码。
仓库设置要求所有外部贡献者的 fork PR 工作流都需维护者批准。
