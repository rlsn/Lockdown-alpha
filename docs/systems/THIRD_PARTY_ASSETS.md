# 第三方素材：授权、存放与安装

所有第三方素材（VFX、动画、音频、UI、美术）登记在 `SourceData/ThirdParty/third_party_assets.json`；[检查](../../Scripts/ThirdPartyAssets.py)核对总清单、领域清单和受限内容，并在 PR CI 运行。

## 1. 授权维度

每个素材分别记录六项，不互相推断；字段名见 [`RIGHTS`](../../Scripts/ThirdPartyAssets.py#L12)。

| 维度 | 说明 |
| --- | --- |
| 获取费用 | 免费或付费；付费素材未经用户批准不得购买 |
| 商业使用 | 能否用在商业游戏里 |
| AI 输入 | 能否把内容交给生成式 AI 模型查看或处理 |
| AI 训练 | 能否用于训练、微调或数据集 |
| 公开源资产再分发 | 能否以源资产形式放进公开仓库 |
| 私下协作共享 | 能否通过私有仓库与协作者共享 |

“允许 AI 输入”不代表允许公开再分发：Fab 标准许可的素材即使允许 AI，也只能在私有仓库与协作者共享（Fab EULA §5a）。

条款依据（以领取时生效的协议为准）：
- Fab EULA 标准许可：§3a 私下使用与修改；§4c 以目标代码随游戏发行，终端用户不得提取；§5a 源资产只在私有仓库与协作者共享；§6(b)(vii) 与 §16(l)(i) 禁止把 NoAI 内容用于生成式 AI 的数据集、开发和“训练输入”，并说明只操作原内容、分类或排列已有内容的程序不算生成式 AI。
- Fab 服务条款 §3.3(i) 与旧版 Epic Content License §17：NoAI 内容不得“作为生成式 AI 的输入”，比 EULA 宽。
- CC0 可自由使用与再分发；CC-BY 需保留署名并记录修改。两者都不随项目代码许可证重新授权。
- 其他公开仓库里出现某个素材，不能说明它允许公开再分发。

## 2. NoAI 素材

`ai_input` 为禁止的素材保留正常游戏使用：领取、导入、放进关卡、绑定玩法事件、以目标代码发行。导入、配置与集成用 Unreal commandlet、Python 等确定性脚本按资产路径、名称和 User 参数完成；Agent 可以写这些通用代码，但不读取素材内容，也不查看含有它的截图或采集，外观由用户验收。不用于训练、微调或数据集，不移除 NoAI 标记。授权有歧义时记录具体条款，必要时向作者或 Epic 确认，不把未确认的解释当作许可。

## 3. 存放

| 位置 | 内容 | Git |
| --- | --- | --- |
| `Content/ThirdParty/CCBY/<包>/` | CC-BY 原始素材，原样；同目录 `CREDITS.md` 写作者、链接、许可与修改记录 | 提交（LFS） |
| `SourceData/Art/<包>/` | 美术导入器读取的模型副本：CC0 原件，或 CC-BY 原件经确定性脚本（如 [`p5a_props.py`](../../SourceData/ThirdParty/Blender/p5a_props.py)）处理后的 glTF；每个文件在 `art_assets.json` 登记哈希 | 提交（LFS） |
| `Content/ThirdParty/Fab/<包>/` | 不允许公开再分发的素材（Fab 标准许可、NoAI） | `.gitignore` 忽略 |
| `Content/ThirdParty/Fab/_Adapted/` | 含上述素材内容的项目改造副本 | 忽略 |
| 各领域生成目录（如 `Content/Lockdown/Art/VFX/Niagara/Generated/`） | 只属于各自生成器 | 提交；第三方素材不得放入 |

带 NoAI 标签的 CC-BY 模型（如 Phase 5A 的 Sketchfab 篮球与警戒带，`sketchfab-p5a-noai`）虽然许可允许再分发，仍按 NoAI 只放本机：原件在 `Fab/<包>/Source/`，脚本只按对象名、材质名与包围盒数值处理，贴图原样复制、不渲染预览，产物在 `Fab/<包>/Processed/`；`ImportDemoArt.ps1 -Mode Import` 或 `ImportProps` 把它们导入 `/Game/ThirdParty/Fab/_Adapted/P5A/`，不进美术目录；缺本机素材时记 `LD_DEMO_ART_LOCAL_ONLY_SKIPPED` 后跳过，CI 照常通过。署名同样写进该包的 `CREDITS.md` 与总清单。

本机素材库：环境变量 `LD_THIRDPARTY_ROOT` 指向一个工作区以外的目录，内含 `Fab/<包>/`。`python -B Scripts/ThirdPartyAssets.py link` 把当前工作区的 `Content/ThirdParty/Fab` 建成指向 `$LD_THIRDPARTY_ROOT/Fab` 的目录联接，所有工作区共用一份，并报告清单里哪些本机素材缺失。新工作区在 `git lfs pull` 之后、首次构建之前运行一次。

获取：在 Fab 领取后经 Epic Games Launcher “添加到工程”，把包目录移入 `$LD_THIRDPARTY_ROOT/Fab/`，在总清单填写领取日期、原始路径与校验信息。不用需要账户授权码的第三方下载工具。

技能表现的本机包（2026-12-18）：Paragon Gideon / Dekker / Crunch（`fab-paragon-*`）只种入英雄网格与选用动作到 `Fab/Paragon/Source/<包>/`，`Scripts/ImportParagonAnimations.ps1` 按片段名重定向到篮球手，产物 `Fab/_Adapted/Paragon/PG_*`；
Cobalt VFX Starter（`fab-cobalt-vfx-starter`）原样放在 `Fab/CobaltVFXStarter/`，只按路径绑定 Holy 目录的两个光环与两个新星系统（均不引用 Sound）。两者都按软路径加载，缺失时各记一次 `LD_SKILL_MOTION_LOCAL_ONLY` / `LD_WINDUP_FX_LOCAL_ONLY` 并保持原表现。
本机另存 Toon Ability VFX（`fab-toon-ability-vfx`，原样移入 `Fab/ToonAbilityVFX/`）与黛柯尔 / 狂奇 / 基甸的完整 FX 目录（原样移入 `Fab/Paragon/FX/<包>/FX/`），移动均在无界面编辑器里按资产重命名修正引用，同 Cobalt；Toon 的 Fab 列表页标有 NoAI，按禁止处理。瞄准指示器自 2026-12-19 起是程序化材质 `M_LDAimTarget`，不再使用这些包。
Paragon 与 Cobalt 内容可供 Agent 查看（PO 2026-12-19 批准），Toon 不可；实机截图审阅（`Scripts/CaptureAimPreview.ps1 -Review`）目前仍隐藏 NoAI 道具与除 Cobalt 外的本机 Fab 特效、不播本机动作片段。

## 4. 运行时与打包

- 引用本机专用素材用软引用（`TSoftObjectPtr`）按需加载；缺失时记一次日志、该效果不显示，不用替代外观冒充，游戏照常启动。
- 正式打包前检查清单里标为发行必需的素材全部存在，缺任何一个就失败，不静默遗漏。
- 本地：相关变更由 `.\Scripts\Verify.ps1` 检查，也可单独运行 `python -B Scripts/ThirdPartyAssets.py check`。
