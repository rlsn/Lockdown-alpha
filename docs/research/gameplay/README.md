# 游戏性研究资料

本目录是玩法重构的研究输入，不是规格，也不属于默认上下文：只在任务明确需要时读取。结论只有并入权威文档后才生效。

- 产品规则：[App Spec](../../APP_SPEC.md)；数值：[内容与数值](../../demo/CONTENT_AND_BALANCE.md)；实现与不变量：[系统手册](../../DEVELOPMENT.md#按任务读取系统手册)。
- 产品负责人的决定与否决：[reconstruction/DECISION_REGISTER.md](reconstruction/DECISION_REGISTER.md)（唯一决策记录，引用 ID 而不复述）。
- 后续批次待办：[IMPLEMENTATION_BACKLOG.md](IMPLEMENTATION_BACKLOG.md)。

## 当前保留的研究输入

| 内容 | 位置 |
| --- | --- |
| v0.15.0 白板技能基线的游戏性审计（核心循环、构筑、平衡、终局、路线图；机器人整局与对决实测） | [GAMEPLAY_AUDIT.md](GAMEPLAY_AUDIT.md) |
| v0.14.2 基线研究（构筑矩阵、交互图谱、经济、战斗与终局、外部标杆、实验工坊、重构提案） | 本目录 `*.md`；数据 `data/` 由 `Scripts\GameplayResearchLab.py` 生成（测试 `Scripts\TestGameplayResearchLab.py`） |
| 威胁语法、技能审查、控制链研究与模型脚本 | `reconstruction/batch-01/research/S3/` |
| 干净基线与 empower off/on 评估清单 | `reconstruction/batch-01/research/S5/` |
| Batch 02 仍适用于白板技能架构（SC-01）的结论 | [IMPLEMENTATION_BACKLOG.md](IMPLEMENTATION_BACKLOG.md#白板技能实施的研究输入) |

这些文件里的提案、数值与“建议”均未获批准，除非决策记录另有写明；其中 `270 cm/s` 移速、`Alt` 瞬发爆劲、商店津贴、通用自动强化等方向已被否决或取代（X-01、X-04、M-12、SC-01）。`reconstruction/` 下模型脚本的 JSON 输出不入库，运行脚本即可重新生成。

## 归档

会话报告、任务表、交接、被取代方案、原始模拟输出与执行摘要已从主分支删除，原件保存在注释标签里。
本目录文件提到而当前不存在的路径都在这些标签里：

| 标签 | 内容 |
| --- | --- |
| `archive/gameplay-research-b01` | Batch 01 全部工作材料，含自动强化（M-12）规格、参数、劲研究与迁移清单（`reconstruction/batch-01/momentum-r/`） |
| `archive/gameplay-research-b02-s1-cards` | Batch 02 A10/A11 构筑流派与卡牌报告 |
| `archive/gameplay-research-b02-s2-draft` | A12 选牌与随机性报告；勋章获取模型 `a12_medal_model.py`、选牌模拟 `a12_draft_sim.py` |
| `archive/gameplay-research-b02-s3-stats` | A13 属性、关键石、商店与急速报告 |
| `archive/gameplay-research-b02-s4-elements` | A14 元素报告；反应规则时间线模型 `framework_model.py` |
| `archive/gameplay-research-b02-s6-eval` | 劲架构 A–E 比较（MOMENTUM）、评估反证（REVIEW）与全部原生清单；自动强化 D/E 原型开关与旧样板实验开关；冷却下限、`-LDDevBotBreakout`、`LD_AREA_DWELL`、`LD_MOMENTUM_SRC`、`LD_RELEASE` 原型 |

```powershell
git fetch origin tag <标签>
git ls-tree -r --name-only <标签> -- docs/research/gameplay
git show <标签>:docs/research/gameplay/<路径>
```
