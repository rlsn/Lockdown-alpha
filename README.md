# Lockdown

**v0.15.0 · Unreal Engine 5.8.4 · Windows PC**

**对外标题：谁是雾港最强淫人王**（“淫”是雾港黑话，只指把人揍趴下）。技术项目名为 Lockdown。

雾港大学城后街的自由混战游戏，MOBA 点击操作、固定俯视斜角镜头。最多 8 名参赛者（真人与最多 7 名对手 AI）从零打野与对抗，
用属性点、白板技能（Q/W/E 各选一种投送）、构筑牌与被动牌组装流派，最终在中心广场抢喷徽章、送到栈桥交章决出冠军。

## 流程

前端建房或加入 → Lobby → 开局休息 R0 → 野外 1 → 休息 R1 → 野外 2 → 休息 R2 → 野外 3 → 休息 R3 → 终局抢章 → 结算 → 带房间回 Lobby。
休息就在城区地图上进行。

- 运行入口只有前端 `L_Frontend` 与正式关卡 `L_Demo`。
- 内容与数值是试玩输入，未经平衡测试；验收状态见[就绪评估](docs/demo/READINESS.md)。
- 待办见 [Issue](https://github.com/rlsn/Lockdown-alpha/issues) 与[看板](https://github.com/users/sinmentis/projects/4)；产品规则以 [App Spec](docs/APP_SPEC.md) 为准。

## 快速开始

环境与首次构建见[开发指南](docs/DEVELOPMENT.md#环境与首次启动)。日常用 `.\Scripts\OpenStandalone.ps1` 打开前端（同机多开加 `-Windowed`），
`.\Scripts\OpenEditor.ps1` 打开编辑器。按任务读什么见 [AGENTS](AGENTS.md)。

## 素材

音效与 3D 美术为 CC0 素材，背景音乐与标题 / 房间背景图由项目方提供；来源与哈希见 `SourceData\Audio\audio_cues.json`、
`SourceData\Art\art_assets.json`、`SourceData\UI\ui_icons.json` 与 `ui_images.json`，第三方素材规则见[第三方素材](docs/systems/THIRD_PARTY_ASSETS.md)。
