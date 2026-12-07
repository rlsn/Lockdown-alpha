# Demo 共享契约

跨模块必须一致的所有权、身份、时序与生命周期。产品规则见 [App Spec](../APP_SPEC.md)，领域接口见[系统手册](../DEVELOPMENT.md#按任务读取系统手册)。

## SC-01：唯一状态所有者

每个运行时真相只有一个写入域，其他域只读投影或受限回执，不建镜像可写状态：

| 状态 | 唯一写入域 | 允许的消费者 |
| --- | --- | --- |
| 房间名单、房主、准备、AI 名额、准入与重连 | `ALDGameMode` 会话域 | `ALDGameState::DemoLobby`、拥有连接回执 |
| 比赛身份、时钟、阶段、地盘与终局结果 | `ALDGameMode` 对局核心、`FLDCaptureReducer`、`FLDTurfRush` | `ALDGameState::PublicMatch`、`MatchResult` |
| 结算记录、赛后复盘（最终属性、各阶段成长、伤害来源） | 服务器在结果锁定时冻结 | 结果锁定后的全部客户端；局中不发布，不参与判胜 |
| 本人承伤明细与伤害统计 | `ALDCombatDirector` | 仅本人连接 |
| 等级、XP、属性点、卡面、构筑牌、商店 | `ALDDevelopmentDirector` / `ALDGrowthDirector` | 本人 `FLDOwnerState.Growth`；对应 AI 的自身投影 |
| 身体资源、动作、控制、元素、地面状态、冷却轨道 | `ALDCombatDirector` | 本人 `CombatView`；经 `ALDVisionDirector` 过滤的公开事实 |
| 身体位置与碰撞 | `ULDCharacterMovementComponent` + `ULDNavigationComponent` | 本人预测 / 校正；授权的呈现代理 |
| 静态世界、营地生命、刷新与回位 | `ULDMapRegistry`、`ALDCampDirector` | 公开锚点与地形；按观察者授权的野怪、回复球与目击空营地 |
| 观察权限、句柄、`ObservationEpoch`、可见集合 | `ALDVisionDirector` → `ALDWorldViewRelay` | 拥有连接客户端；对应 AI 的受限感知帧 |
| 名称、键位、画面、音量、镜头与界面偏好 | 本地 `ULDControlSettings` 与 `UGameUserSettings` | 本机；名称经 `?LDName=` 交服务器复核 |

## SC-02：身份与幂等回执

| 身份 | 类型 | 约束 |
| --- | --- | --- |
| 比赛 | `FLDMatchContext { Generation, LedgerMatch }` | 网络只传 `Generation`，账本绑定 `LedgerMatch`；换局两者同时推进，不混用 |
| 主体与生命 | `FLDVictimKey { Kind, EntityId, Life }` | 身份独立于槽位、Pawn 与显示名；新生命拒绝旧生命的输入、命中与观察 |
| 死亡领奖 | `FLDDeathKey { LedgerMatch, Victim }` | 每条生命至多结算一次致死奖励 |
| 移动 | `FLDMoveIdentity { Match, Life, Order, Epoch }` | 新 Order 与递增 Epoch 拒绝迟到包 |
| 动作 | `FLDCombatRequestKey` → `CombatToken` | 取消上界 `ThroughDirectSequence` 只与 `DirectSequence` 比较，不与 `CombatToken` 混比 |
| 成长与会话请求 | `TLDGrowthRequestStream`、`FLDSessionRequestWindow` | 同 ID 同条款重放原回执；同 ID 异条款 `RequestConflict`；超窗 `ReceiptExpired`，绝不重执行 |
| 目录 | `FLDCatalogDigest`、`FLDDefinitionWire` | 逐字节核对根摘要；非法编码在形状校验拒绝 |

## SC-03：权威阶段序与同刻提交

每步唯一顺序（`LDCombatDriver.cpp`）：
`Motion → Session → Actions → Effects → DeathsAndRewards → RespawnsAndWorld → Transactions → Capture → Close → Publish`。

- 截止与冷却用 `int64` 毫秒；客户端倒计时到零不自行触发复活、就绪或判胜。
- 地盘喷漆与交章先结清同一时刻的进出、硬控、死亡与离局；喷满护盾在产章时当场发放，喷满属性点与欠付奖励结清前不锁定结果；结果锁定后立即关闭写闸，后续动作、效果或奖励不再改写胜负。
- 网络 RPC 与 AI 入口只校验形状并入队；状态变更只在对应阶段持有效 `FLDGameplayWritePermit` 执行。

## SC-04：死亡、休息、断线、终局与新局

| 状态 | 野外死亡 / 复活 | 进出休息 | 主动离开 / 意外断线 | 终局锁定 / 新局 |
| --- | --- | --- | --- | --- |
| 等级、XP、点数、构筑 | 全部保留；阵亡可加点、换卡面、选牌、装卸（不可洗点、商店） | 保留；休息开放洗点与商店 | 主动离开立即移除身体；意外断线保留身体与构筑供重连 | 终局冻结为只读结果；新局按初始配置重建 |
| 冷却债 | 按服务器时间继续，不因换 Pawn 刷新 | 进出休息清理在途效果并就绪冷却 | 失源期间继续计时，重学沿用原 `ReadyAtMs` | 新局清空 |
| 已释放的独立效果 | 施放者死亡后继续到原定结束，击杀归施放者 | 阶段边界统一取消（`CancelledByPhase`） | 主动离开立即取消并清理待结算命中 | 终局停止后续结算 |
| 地盘与徽章 | 死去的携带者原地掉落徽章；未完成喷漆按下限回退；徽章寿命照走 | 只在终局存在 | 离开者的徽章原地掉落 | 唯一结果只提交一次；新局归零 |

房主离开或进程结束即关闭房间；不支持房主迁移，不支持中途新玩家加入。

## SC-05：奖励、构筑与复活保护

- **致死到奖励原子性**：同一批致死事实先冻结全部 `FLDCommittedDeath`（含助攻者快照），再在 `DeathsAndRewards` 一次性提交击杀与助攻奖励。
  营地回位以 `LedgerMatch + VictimKey + ReturnEpoch` 幂等恢复存活野怪；新一段营地重置递增成员生命与营地代次，退役旧身体不产生死亡或奖励。
- **来源**：`FLDCombatSourceRef` 区分 `Basic / Learned / Innate`（D 冲刺单独一条轨道，不吃技能急速）。
- **属性单次投影**：构筑变更对最终属性一次性投影；存活时最大生命按最终上限一次性同比换算当前生命。
- **进攻意图先解保护**：通过身份、`Match/Life`、去重与写闸后，凡进攻意图（攻击单位、攻击移动、普攻、技能、带撞击伤害的冲刺）立即解除复活保护；
  之后因缺劲、冷却、越距或目标无效被拒，保护不恢复，也不扣劲、不进冷却。

## SC-06：观察权限与本地 UI 边界

- **白名单观察（`FLDWorldView`）**：客户端与 AI 只收视野内单位的公开事实（名称、等级、生命 / 护盾 / 劲比例、公开状态、可见参赛者的 Q/W/E 投送与元素）；
  绝不下发敌方冷却、属性点、构筑牌或隐藏坐标。Listen Host 本地画面遵守同一过滤。
- **合法记忆**：目标离开视野立即撤销代理与追击订单；目标卡只保留短暂的最后目击快照；计分板只显示本局亲眼见过的信息。
- **单一输入层（`ULDUIRoot::TopInputLayer`）**：`Esc` 按「文本框 / 按键捕获 → 子确认 → 施法准备态 → 主面板 → 局内菜单」逐层消费，不隐式发 `Stop` 或消费候选。
