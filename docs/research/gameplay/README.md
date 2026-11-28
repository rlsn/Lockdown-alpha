# 游戏性研究资料

本目录是玩法重构的研究输入，不是规格，也不属于默认上下文：只在任务明确需要时读取。结论只有并入权威文档后才生效。

- 产品规则：[App Spec](../../APP_SPEC.md)；数值：[内容与数值](../../demo/CONTENT_AND_BALANCE.md)；实现与不变量：[系统手册](../../DEVELOPMENT.md#按任务读取系统手册)。
- 产品负责人的决定与否决：[reconstruction/DECISION_REGISTER.md](reconstruction/DECISION_REGISTER.md)（唯一决策记录，引用 ID 而不复述）。
- 后续批次待办：[IMPLEMENTATION_BACKLOG.md](IMPLEMENTATION_BACKLOG.md)。

## 当前保留的研究输入

| 内容 | 位置 |
| --- | --- |
| v0.14.2 基线研究（构筑矩阵、交互图谱、经济、战斗与终局、外部标杆、实验工坊、重构提案） | 本目录 `*.md`；数据 `data/` 由 `Scripts\GameplayResearchLab.py` 生成（测试 `Scripts\TestGameplayResearchLab.py`） |
| 自动强化（M-12）规格、参数、劲研究与迁移清单 | `reconstruction/batch-01/momentum-r/` |
| 威胁语法、技能审查、控制链研究与模型脚本 | `reconstruction/batch-01/research/S3/` |
| 干净基线与 empower off/on 评估清单 | `reconstruction/batch-01/research/S5/` |
| 当前批次的临时工作文件 | `reconstruction/batch-02/` |

这些文件里的提案、数值与“建议”均未获批准，除非决策记录另有写明；其中 `270 cm/s` 移速、`Alt` 瞬发爆劲、商店津贴等方向已被否决（X-01、X-04、M-01）。`reconstruction/` 下模型脚本的 JSON 输出不入库，运行脚本即可重新生成。

## 归档

Batch 01 的会话报告、任务表、交接、被取代方案、原始模拟输出与执行摘要已从主分支删除，原件保存在注释标签 `archive/gameplay-research-b01`。
本目录文件提到而当前不存在的路径都在该标签里：

```powershell
git fetch origin tag archive/gameplay-research-b01
git ls-tree -r --name-only archive/gameplay-research-b01 -- docs/research/gameplay
git show archive/gameplay-research-b01:docs/research/gameplay/<路径>
```
