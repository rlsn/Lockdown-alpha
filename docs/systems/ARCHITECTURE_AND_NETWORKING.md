# 架构与网络

权威会话、准入、时间线、休息、终局与运行日志（`LDGameInstance`、`LDGameMode*`、`LDGameState`、`LDMatchTimeline`、`LDCaptureReducer`、`LDTurfRush`、`LDLog`）。
身份与阶段序见[共享契约](../demo/SHARED_CONTRACTS.md)。

## 拓扑与协议

- UE Listen Server：参与对局的真人房主 + 远程真人 + 服务器 AI，共 8 席；没有 Dedicated Server 与匹配服务。
- 握手核对 `LDDemoEntry::WireProtocol`、`Config/DefaultGame.ini` 的 `ProjectVersion` 与 `CatalogDigest`，任一不符即拒绝并给出原因。
- 客户端只发窄意图 RPC，服务器验证权限、写闸与修订后单点提交。房主本地 UI 与远程客户端读同一套只读投影（`OwnerState`、`PublicMatch`、`ALDWorldViewRelay`），Widget 不直调服务器 Director。
- 房主免准备；调整 AI 数量保留已准备真人的 Ready。AI 对手的名字（PO 2026-12-19，仅 AI）取自 48 个近十年贴吧整活人物名池（`LDMatchLifecycle::ResolveOpponentAINames`，每个不超过 6 字）：每个 AI 席位从自己席位 ID 的哈希起在池中顺延，跳过本房真人名和前面席位已用的名字，所以大厅与它开出的对局同名、增减 AI 不改其他席位的名字、回房后新席位 ID 自动换一批；特效测试房仍是「假人 N」。非房主意外断线由 `ParkDisconnectedMember` 停泊身体，凭 `LDReconnect` 令牌同进程重连（`ResumeRoomMember`），不能接管他人席位。意外断线先有 `LIFE.DisconnectSettleSec` 清算窗（照常受击、持章即掉、喷漆立刻不算），窗后停泊（`IsContenderParked`：不可选中、不受伤、公开『重连中』），重连原地恢复且不回血。开局后连入的好友进无身体的候补席，跟播一个公开焦点的合法视野，回房时退一个 AI 转为正式席位。

## 时间线与休息

`LDMatchTimeline` 维护唯一比赛时钟与野外进度 $T$（只在定时野外推进）。每段野外结束 $T$ 是前几段时长之和（`FLDTimelineParameters::SegmentEndT`）。
每次休息只有规划窗 `Build` 与返场 `Return` 两步；`ELDRestStep` 的 2–7 是已删除步骤，编号不复用。

- **就地休息**（`LDGameModeRest`）：`PlanStandSpots` 读每人当前脚点，退休野外生命（无死亡与奖励），原处放下休息生命；阵亡中的人改用 `PlanFieldSpawns` 分散点。
  非法地面按 `SpawnOffsetsCm` 由近到远找合法点；放不下的留在 `PendingRestSpots` 逐拍重试，点上站着身体时（R1–R3 营地成员整段休息留作训练假人）
  `MoveBlockedRestSpot` 改到最近无人站的点，周围都占满就用分散出生点旁的空位。
- **休息无 PvP**：休息生命共用 `RestIsolationGroup()`，`ALDCombatDirector::IsIsolated` 让它们互不伤害。`FreezeForRest(bTraining)` 在 R1–R3 沿整组退休与重生恢复全部营地，放进同组当训练假人；落点被占用的营地保留待重生并在训练步重试，
  （照常决策还手，`AdvanceRestTraining` 处理回家）；R0 与 Boss、二手贩子挂起（不受击、不行动，仍按迷雾可见）。
  休息组身体的生命不低于 `RestHPFloorP2`，因此没有死亡、奖励或掉落，命中也不记战斗事实、不长卡牌成长。
  P3-F：R1–R3 入场时全部营地身体先冻结并清仇恨，之后按每帧耗时预算（`FLDCampTransitionSlices`）逐营地退役旧成员、冻结站起训练组，全部处理完的下一帧才统一放进休息组（统一屏障，之前不训练）；被挡营地在屏障处每帧重试，超出 `FLDCampTransitionSlices::MaxBarrierHoldFrames` 才放开其余组。
- **返场**：`PrepareFieldReturn` 以同一规则取休息生命的当前脚点，全部身体一起站立并带保护；任何一具放不下时时间线停在边界逐拍重试，
  超过 `REST.EntryReadyTimeoutSec` 为权威故障 `LD_REST_RETURN_UNREADY`。R3 返场走终局入场口。
  P3-F：限时段返场的营地退役与站起也在入场保持里分帧进行（第一拍退休休息生命并冻结训练成员，之后先退役全部营地、再冻结站起本段营地），最后一片的下一帧才就绪；
  因此每次返场比倒计时结束多停几帧（T 暂停、不损失，HUD 停在倒计时最后一秒），营地与参赛者都要等就绪后才站立、解冻。终局入场的 `ClearForFinal` 不分片。
- **局中构筑闸门**：客户端与 AI 读同一[命令闸门](../../Source/Lockdown/Private/Development/LDProgressionRules.cpp#L432)；开放时机见[构筑命令](GROWTH_TRANSACTIONS.md#构筑命令)。
- **技能格**：每次休息的 Transactions 阶段 `LockTimelineBuild` 调 `ALDDevelopmentDirector::OpenRestSlots(RestIndex)`，补到 `RestIndex + 1` 个槽并放入默认卡面（技能前摇中则下一拍），日志 `LD_REST_SLOT_OPEN`。

## 终局抢章

- `BeginShowdown` 先调 `ALDCampDirector::ClearForFinal` 清走营地成员、Boss 与二手贩子并停止刷新（`LD_WORLD_CLEARED_FOR_FINAL`）。
- 唯一地盘是 `CaptureReducer`（中心在主旗杆 `capture`）：圈内每人一条并行喷漆，最早到期者喷满（同刻按进圈顺序），产出一枚徽章后关圈清空全部喷漆；
  `StepTurfRush` 在徽章交付或到期后 `ScheduleReopen` 隔 `TURF.CooldownSec` 重开。地盘只产出徽章，从不裁决胜负。
- 喷满护盾在产章的 Capture 阶段当场由 `GrantMintShield` 发放；`FinalSpray` 属性点排入 `PendingMintRewards`，由下一个 Transactions 阶段的 `SettleMintRewards` 发放；结清前不锁定结果（`HasPendingRewardRetries`），到时关局遇到未结的属性点或欠付奖励时，在同一时刻的结算边界（`RunSettlementStep` 的 DeathsAndRewards）结清后再关闭，仍欠付则该边界失败。
- 终局击杀在 DeathsAndRewards 的 `CommitDeathReward` 里经同一奖励组合（`CommitRewardShares`，份额 `bShowdownKill`）按 `LDAssist::ContenderKillShares` 给击杀者与有效助攻者 XP 份额，已满级者改给属性点（击杀者 `SHOWDOWN.KillPoints`、助攻者 `REWARD.AssistPoints`，不带 `PvPKillSegment`），回执按死亡键去重；之后回复生命与劲。
- 击杀破局（`TURF.DeliverKillAdvanceSec`）：`EndContenderLife` 的 `NoteDeliveryKill`（受害者最后脚点在读条者的交章圈内）与 `StepTurfRush` 的出圈判定（上一边界在圈内、本边界出圈，且最后一次击退 / 拉近记在读条者名下、窗口覆盖这段时间：`CommitControl` → `NoteTurfShove`）排入 `PendingDeliveryAdvances`，在本边界 `FLDTurfRush::Step` 之前由 `AdvanceDelivery` 推进，日志 `LD_TURF_DELIVER_ADVANCE`。
- 交章点复活保护（`SHOWDOWN.RespawnGate*`）：`GuardFinalSpawnChoice` 只读公开事实（徽章的公开位置 `TurfMarkerCm` / 地上位置，与公开的交章读条，SC-06），用 `LDTurfRush::ThreatenedGates` / `GuardRespawns` 收窄终局复活候选，在开选、每个 `StepTurfRush` 与站起前各判一次，变化时同步本人并记 `LD_FINAL_RESPAWN_GUARD`。
- `FLDTurfRush` 是纯规则：产出、到期、掉落、拾取、交付、分数与超时（`ResolveTimeout`）裁决只读目标数据。
  `StepTurfRush` 在 Capture 阶段推进并提出唯一胜者；`CloseShowdownIfDue` 以 `ScoreTimeout` 或 `NoChampion` 结束。
- 公开状态全部经 `ALDGameState::PublicMatch` 复制。
- 结果锁定时 `FillResultDecider` 冻结胜者时刻的依据（`ELDResultDecider`：致胜交付的徽章号，或到时判胜先分出胜负的一项 `TimeoutDecidingCriterion`）与冠军位置；
  `OpenRematch` 按 `MATCH.WinnerMomentSec` 写出服务器世界时间的时刻结束（经 `FLDLobbyView` 公开）；在线真人过半投票即亮 `MATCH.RematchCountdownSec` 自动回房倒数，未投票者每局可点一次『等我十秒』（`MATCH.RematchExtendSec`）。
- `VoteRematch` 会话命令（任何在场真人，结果阶段，必须指明当前结果）投票或撤回；在场且在线的真人全部投票后下一帧由 `ReturnForRematch` 走 `RetireMatch` 回房间，其间撤回则不回；旧结果的计时器不生效，回房间清空票。

## 运行日志与试玩记录

运行时只用 `Core/LDLog.h` 的 `LogLD*` 分类（编辑器为 `LogLDEditor`，禁用 `LogTemp`），格式固定 `LD_<TAG> key=value`（字符串经 `LDLog::Quote`，定点经 `LDLog::P2`），
供 `Scripts/SummarizePlaytestLog.py` 解析。新字段只追加在行尾，不改既有键名。客户端日志只写该玩家本来能看到的信息。
