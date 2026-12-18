# Lockdown

不覆盖别人的未提交工作。只做当前任务所需改动。
未批准的产品意图、玩法数值或相互矛盾的需求先询问，不以当前实现替用户作决定。
保留独有产品意图；报告实际失败和未验证事项，不把缺少证据说成通过。

## 工程与验证硬纪律

### 整批修改、单次验证
- 同一任务涉及的 C++、`SourceData`、数据与测试一次性写完并交叉自查后再验证。
- 优先使用 `.\Scripts\Verify.ps1 -Rules Auto` 单次合并验证；它编排的步骤不计入次数。
- 同一提交下禁止碎步重复调用 `BuildEditor.ps1`、`BootstrapAssets.ps1`，或把 `RunTests.ps1` 拆成多次。
- `Scripts/Common.ps1` 对当前 HEAD 设有硬熔断：构建 3 次、Bootstrap 2 次、Automation 3 次、对手遥测 2 次，超出即在启动引擎前拒绝。
- 确需突破时设置 `$env:LD_BUDGET_REASON` 写明原因，记录留在 `Artifacts/HeavyToolBudgetOverrides.log`。

### 离线秒算先行，禁拿模拟局试错
- 调整经济、营地、AI 权重或路线前，先跑 `python -B Scripts/CheckOfflineContracts.py`，并用离线脚本算准账本与几何。
- 离线契约通过后，只跑 1 批 `RunDemoOpponentCheck.ps1 -Telemetry -Accelerated` 终验；仅改 JSON 时加 `-DevContentReload` 免重编 C++。
- `RunDemoOpponentCheck.ps1` 与 `Verify.ps1`（改动数据或原生代码时）会先强制运行离线契约。

### 量纲、坐标与测试诚实性
- `L_Demo` 固定正北为世界 `-Y`（`+X` 东、`+Y` 南）。
- 面积加成对圆形半径取平方根，严禁直接线性乘半径。
- 读模型报价、UI 可用性与服务器权威扣费必须共用同一公式。
- 既有回归测试或连招 `Trial` 变红时必须修复根因，严禁删用例或改宽断言凑绿。
- 确需移除的测试在 `Scripts/CheckOfflineContracts.py` 的 `ALLOWED_REMOVED_TESTS` 登记原因，否则门禁失败。
