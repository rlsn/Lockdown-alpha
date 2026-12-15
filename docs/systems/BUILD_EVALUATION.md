# 构筑评估 Harness

DEV 实验工具（不是产品模式）：在无画面 Listen Host（固定步长）上按可复现种子跑成对 / 因子构筑实验，输出可重放的 `LD_*` 轨迹与成对区间统计。
它不替产品宣布“平衡通过”。

| 层 | 位置 | 责任 |
| --- | --- | --- |
| 通用核心 | `Scripts/BuildEvaluation.py` | 清单校验、能力表准入、种子展开、预算门禁（`BUDGET_CEILINGS`）、统计、重放比对；不含游戏词汇 |
| 玩法 Adapter | `Scripts/BuildEvaluationLockdown.py` | 从运行载荷生成能力表、写原生输入、判读 `LD_*` 日志 |
| 原生驱动 | `LDBuildEvaluationProbe.*`、`Evaluation/LDEvaluation*` | 1 名编排 Host + 2 名 AI 在 `duel_site` 对决 |
| 入口 | `Scripts/RunBuildEvaluation.ps1` | `plan → native → analyze`，`-PlanOnly`，`-ReplayRun <目录> -Case <id>` |

- **严格准入**：未知字段或缺预算即拒绝；能力表外的机制标 `Unsupported*`，不用近似值替代；目标目录非空即拒绝写入。
- **结论**只来自确认集主指标；统计单元是独立世界种子（双侧交换取均值）。
- **无效样本**单列原因、不进分母（如 `NoEngagement`、`NeverCast`）；判读规则变化时 Adapter 版本递增，旧证据用 `analyze --rejudge` 重判。
- **房主开关**（`empower`、`host_switches`）作用于整个进程，记入 `runner.json engine_switches`，记录与场景不符整批判 `Invalid`；off/on 对照是同一组种子的两次运行。
- `duel_site` 的 `clear_camps: true` 是评估夹具，开场后全部营地离场且不再刷新。
- **装牌前提先查**（Review1-A）：Adapter 在计划阶段按能力表核对每个 `install`：要求宿主能推人的构筑牌（`requires: displace`，如补一脚）必须装在
  卡面或之前装上的牌已带推 / 拉 / 书包的技能上，否则整臂判 `IllegalDecision`、不开跑（以前要跑完才逐局 `Invalid`）。补一脚对照臂因此带一张重击作推人宿主
  （`Scripts/BuildEvaluationManifests/p2-final-paired.json` 的 `juggle` 臂）。
