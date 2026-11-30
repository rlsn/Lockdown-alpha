# 架构与网络

本页记录权威会话、房间准入、时间线阶段机、休息、终局/地图事件编排及结构化运行日志契约（`LDGameInstance`、`LDGameMode*`、`LDGameState`、`LDMatchTimeline`、`LDCaptureReducer`、`LDLog`）。

## 权威拓扑与协议边界

- **单进程权威拓扑**：Demo 采用 UE Listen Server 架构（1 名参与对局的真人 Host + 最多 2 名真人远程 Client + 自动补齐至 6 席的对手 AI，无 Dedicated Server 与平台匹配）。
- **线协议与版本校验**：网络握手固定核对 `LDDemoEntry::WireProtocol`、`Config/DefaultGame.ini` 的 `ProjectVersion` 与 `CatalogDigest`（`manifest.json` 的 32 字节 SHA-256），任一不匹配直接拒绝入房并给出明确原因。
- **核心通信原则**：客户端只发窄意图 RPC（会话、空间订单、战斗动作、构筑命令、出生点选择），服务器验证权限、阶段写闸（`FLDGameplayWritePermit`）与修订后单点提交；Listen Host 本地 UI 与远端 Client 走完全相同的只读投影（`OwnerState`、`ALDGameState::PublicMatch`、`ALDWorldViewRelay`），禁止 Widget 直调服务器 Director。

## 核心身份与生命

- **四层身份隔离**：
  1. `FLDMatchContext{uint32 Generation, FGuid LedgerMatch}`：每开一局递增 `Generation` 并换新 `LedgerMatch`，彻底隔离跨局迟到包与回执。
  2. `FLDContenderId`（座位 `0..7`）：本局固定参赛者身份，绑定名字、座位色、成长账本与公开计分。
  3. `Life`（`uint32`）：每次出生/复活递增；空间订单、受击结算、临时状态与唯一致死奖励键 `(Match, Victim, Life)` 均绑定具体 `Life`。
  4. `RequestId / Sequence`：每类命令在各自连接/生命域内去重并重放终态回执。
- **大厅准入与断线处理（`LDGameModeSession`）**：
  - **大厅准备**：非房主真人须点击 Ready；**房主免点 Ready**，全部非房主真人就绪即可 `StartMatch`；房主修改 AI 数量时**保留**在场真人的 Ready 状态。
  - **对局中断线与退房**：房主主动退房或崩溃直接结束房间；非房主主动点“离开房间”立即撤除参赛资格并移除身体；非房主意外网络断开时调用 `ParkDisconnectedMember` 将其当前身体停泊在被动控制器上保留局内资格，支持同进程凭 `LDReconnect` 令牌重连恢复（`ResumeRoomMember`），无法接管他人席位。
- **复活与出生保护（`LDGameModeLife`）**：野外无限复活，等待 `6 + 0.5 * L` 秒（考试周 +3 s），死者在 `LIFE.SpawnChoiceSec`（6 s）内从等概率不放回抽出的 `LIFE.SpawnChoiceCount`（3）个野外出生点中选择落点（超时取首项）。复活带 `LIFE.ProtectionSec`（3 s）免伤免控保护，不计入占圈人数；任何通过前闸的进攻/主动施法意图（即使随后因缺劲或冷却被拒）立即解除保护，纯移动与通用冲刺不解除。

## 休息、野外进度与阶段边界

`LDMatchTimeline` 维护唯一权威比赛时钟与野外累计进度 $T$（$T$ 仅在定时野外推进，休息与终局冻结）。三段野外各有自己的时长
（`MATCH.FieldSegmentSec`），每段的结束 $T$ 是前几段时长之和（`FLDTimelineParameters::SegmentEndT`、`LDPacing::FieldSegmentEndMs`）；
每次休息只有两步：规划窗 `Build`（R0 为 `REST.OpeningBuildSec`，R1–R3 为 `REST.BuildSec`；全员真人 `ServerRestReady` 后立即结束，
准备可撤回 `Withdrawn`）与 `REST.ReturnSec` 返场倒计时 `Return`。`ELDRestStep` 的 2–7 是已删除的 PK 步骤，编号保留不复用。
时长见[内容与数值 §3.4](../demo/CONTENT_AND_BALANCE.md#34-空间与对局节奏参数)。

| 顺序 | 阶段 | 核心事件与写闸边界 |
| --- | --- | --- |
| 1 | 开局休息 `R0` | 开局即在城区地图上：首条生命站在 `PlanFieldSpawns` 的分散点；开放 Q；选开局牌与加点，商店不开放 |
| 2、4、6 | 定时野外 `F1`–`F3` | 每段第 `CAMPMARK.RevealSec` 公开标记营地、第 `OBJECTIVE.StartSec` 开放分段目标；空投与 Boss 按 $T$ 绝对时刻 |
| 3、5 | 休息 `R1`、`R2` | 开放商店、洗点、遗忘与满槽替换；R1 开放 W，R2 开放 E |
| 7 | 终局前休息 `R3` | 最后一次商店/洗点/换牌 |
| 8 | 终局决战 `FinalField` | 最长 `SHOWDOWN.DurationSec`；在街道上从 `final_spawn_0..7` 入场；`BeginShowdown` 先调 `ALDCampDirector::ClearForFinal` 清走全部营地成员、Boss 与二手贩子并停止营地刷新（`LD_WORLD_CLEARED_FOR_FINAL`）；不发 XP，击杀回 `35% MaxHP + 50 劲` |

- **休息在城区地图上**（`LDGameModeRest`）：野外进入休息时 `PlanStandSpots` 先读每人当前脚点，再退休全部野外生命（无死亡、击杀或奖励），
  在原处放下满血满劲、冷却就绪的休息生命；死亡等待中的参赛者改用 `PlanFieldSpawns` 的分散点。脚点不是合法地面（`QueryGround` 失败或胶囊撞上
  静态物）时按 `SpawnOffsetsCm` 由近到远找最近合法点，仍没有则用分散点；被占住的休息放置留在 `PendingRestSpots` 逐拍重试。
- **休息无 PvP，营地是训练假人**：休息生命共用 `ALDGameMode::RestIsolationGroup()`，`ALDCombatDirector::IsIsolated` 让休息生命之间
  互不伤害、互不控制，只有营地成员的效果能打到休息生命。`FreezeForRest(bTraining)` 在 R1–R3 把营地成员也放进休息组（`RestTrainees`，
  照常决策、追击、还手，`AdvanceRestTraining` 处理回家重置），R0 与 Boss、二手贩子挂起（`bSuspended`），挂起的身体不受击、不行动但仍按
  迷雾可见。伤害提交里休息组的身体生命不低于 `ALDCombatDirector::RestHPFloorP2`（1 点），因此没有死亡、击杀奖励或掉落，
  休息组的命中也不记战斗事实、不长卡牌成长。下一段野外入场的营地重置撤下这些身体，以满血新生命站回原位。
  休息生命按普通迷雾视野观察，不再全员互见。
- **返场站在休息结束处**：返场倒计时期间营地按帧提前重置并避开站着的身体；倒计时结束时 `PrepareFieldReturn` 以同一规则
  （`PlanStandSpots`）为每人取休息生命的当前脚点，全部身体共同准备、一起站立并带 `LIFE.ProtectionSec` 保护；任何一具放不下时入场冻结、
  时间线停在边界并每拍以新的出生身份重试，超过 `REST.EntryReadyTimeoutSec` 为权威故障 `LD_REST_RETURN_UNREADY`。R3 返场走终局入场口。
- **野外不构筑**：`LDProgression::LearnGate` 对 `Live` 阶段的存活参赛者返回 `FieldBuild`（80），`CommandGate` 据此拒绝 `SetDelivery`、
  `PickCard`、`SkipCards`、`RerollCards`、`InstallCard`、`UninstallCard`；`AllocatePoints` 任何阶段都开放；阵亡等待（`Dead`）与休息各步照常开放。
  客户端与 AI 读同一闸门（`StageForPublic` + 本人生命阶段）。
- **技能格按休息开放**：`FLDGrowthBuild::SlotCount` 记录已开放槽数；每次休息的 Transactions 阶段 `LockTimelineBuild` 先调
  `ALDDevelopmentDirector::OpenRestSlots(RestIndex)`，把每份构筑补到 `RestIndex + 1` 个槽并放入默认卡面（技能前摇中则下一拍再开），
  日志 `LD_REST_SLOT_OPEN`。等级不再开放槽位。

## 旗杆争夺、终局棘轮与超时裁决（`LDCaptureReducer` / `LDGameModeShowdown`）

- **常规与终局喷漆/守护**：单名存活非保护参赛者在喷漆区内独占满 `3.5 s` 上色成为涂鸦主人；硬控施加、离圈、死亡清零未完成喷漆（普通受击、减速、缴械不打断），多人进圈暂停保留。涂鸦主人独占累积守护满 `20 s` 立即获胜；**主人离圈、死亡或他人进圈仅暂停/冻结当前守护，绝不清零**，仅当对手喷漆成功易主时才清零前主人的当前守护（常规有 `10 s -> 8 s` 过半恢复档）。
- **终局抗僵局棘轮（`BeginShowdown` 注入）**：主旗杆喷漆在 `1.15 s / 2.30 s` 设回退存档点，守护在 `7.0 s / 14.0 s` 设棘轮下限（按人记录：主人被喷掉时已过的最高下限保留，他下次喷成后守护从这里起算，与改装的恢复档取高），且终局每次击杀参赛者基础推进 `+4.0 s` 守护（与 `final_kill_seconds` 的 `+3.0 s` 叠加）。
- **终局地盘与徽章（`FLDCaptureReducer` + `FLDTurfRush`）**：地盘 0 是 `CaptureReducer`（记录名册的那一个），地盘 1–2 是 `ExtraTurfs` 中的兄弟实例，三者守满都产出徽章并冷却、主人保留（`Begin` 带冷却时长），地盘从不裁决胜负。`FLDTurfRush` 是纯规则：徽章产出、掉落与拾取、交付读条、分数、同刻（`ResolveSameInstant`）与超时（`ResolveTimeout`）裁决只读目标数据。携带状态在 `AtMs+1` 同步到每个地盘的 `Carrying` 事实，携带者占圈只造成暂停。`StepTurfRush` 在 Capture 阶段采样存活身体、收取产出、为死去的携带者掉落、推进徽章并在有人到分时提出唯一胜者；`CloseShowdownIfDue` 在到期时以 `ScoreTimeout` 或 `NoChampion` 结束。日志 `LD_TURF_MINT/DROP/PICKUP/EXPIRE/DELIVER_START/DELIVER_BREAK/DELIVER/END`。
- **公共状态同步（`ALDGameState::PublicMatch`）**：复制阶段计时、今日热点、地盘、投递口、徽章（携带者位置每 `0.5 s` 刷新的公开标记）与比分、热搜模糊圆、空投/外卖柜/小迷你旗/擂台/标记营地公开状态、清营回复球坐标列表（`RecoveryOrbs`）以及终局锁定的 `FLDMatchResult`。

## 运行日志与试玩记录

运行时统一使用 `Core/LDLog.h` 的 `LogLD*` 分类（编辑器专用为 `LogLDEditor`，严禁 `LogTemp`），格式固定为 `LD_<TAG> key=value`（字符串经 `LDLog::Quote`，定点经 `LDLog::P2`），供 `Scripts/SummarizePlaytestLog.py` 解析；扩充日志字段只追加在行尾，不改既有键名。

## 检查入口

- 纯规则：`Lockdown.Rules.DemoCore.*`、`Lockdown.Rules.DemoMatchTimeline*`、`Lockdown.Rules.DemoCapture.*`、`Lockdown.Rules.ViewPrivacySchema`、`Scripts/TestSummarizePlaytestLog.py`。
- 拥有连接场景：`Scripts/RunDemoCaptureCheck.ps1`、`Scripts/RunDemoSessionFaultCheck.ps1`。
