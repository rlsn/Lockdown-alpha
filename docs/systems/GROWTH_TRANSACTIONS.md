# 成长与奖励事务

经验、点数、牌候选、构筑命令、商店与奖励的权威契约（`LDProgressionRules`、`LDDevelopmentDirector`、`LDGrowthDirector`、`LDGrowthProtocol`）。
规则见 [App Spec §4](../APP_SPEC.md#4-经验与成长)，数值在 `content.json`。

## 所有者与边界

- `ALDDevelopmentDirector` 是每人本局成长状态（`FLDGrowthBuild`、XP、点数、候选队列、背包与已装牌、`BuildRevision`、回执表）的唯一所有者。
- `ALDPlayerController` 只持有本人只读投影 `OwnerState.Progression` 与单在途请求；AI 经 `LDOpponentGateway` 提交同一套 `FLDBuildCommand`。
- 公开通道只有名册、等级、K/D/A、目标贡献与可见对手 Q/W/E 的投送；不含冷却、点数、牌或候选。

## 候选生成

- `BeginMatch` 授予开局点数、Q 槽默认卡面与一组开局构筑牌三选一。等级不开放技能槽（见[架构与网络](ARCHITECTURE_AND_NETWORKING.md#时间线与休息)）。
- 升到 `CARDS.OfferEveryLevels` 整除的等级：一组牌三选一（`LDProgression::LevelUpOfferSources`）；
  其他等级按 `ELEMENT.LevelDropChance` 判一次元素掉落。
- **构筑牌三选一**只抽当前有合法宿主且装上仍放得出的构筑牌（`HasValidSkillHost`，与安装同一个 `CheckInstall`，不计容量）；不足少给，一张没有时改普通牌组，所以不会出现空组。
- 候选独立排队，不阻塞其他指令；选牌与装卸的阶段边界见 [App Spec §2.1](../APP_SPEC.md#21-节奏休息与野外事件)。

## 构筑命令

所有命令校验 `FLDMatchContext`、`ContenderId`、`RequestId`（幂等重放）、`CatalogDigest` 与 `ExpectedBuildRevision`。
已退役的命令编号永不复用，入队即拒绝为 `CommandRetired`；命令清单见 `ELDBuildCommandKind`。

- 前三段野外中，选牌、装卸与加点对存活者开放；跳过、重抽、换卡面与背包交易等规划命令须等到阵亡或休息。`Respec`、`ShopBuy`、`ShopRefresh` 须在休息规划窗办理（R0 可洗点但不开商店）。
- 终局入场时另开一轮货架，不重置整局限购，不增发候选或重抽；存活和阵亡等待都可使用全部现役构筑、洗点和商店命令。换命不换货，旧货架的请求不能在新货架成交。
- **换卡面与攻击模式**共用开放时机，只对已解锁槽开放。换卡面保留仍合法的牌，其余卸回背包，攻击/非攻击开关不变。
  不能重复设置同一模式；设为非攻击时，需要“伤害”词条的牌从最后跟过去的起卸回背包；改回攻击不退牌，劲耗超过劲条则拒绝。命令与错误码见[实现](../../Source/Lockdown/Private/Development/LDProgressionRules.cpp#L713)。
- 商店的构筑牌三选一项（`ShopSkillPointSlot`）整局超过 `SHOP.SkillPointMaxPerMatch` 次后拒绝为 `BuildCardLimit`。
- 闲置牌出口：两者都在 `FLDBuildCommand::Serials` 里列出背包里不同的牌。`SellCard` 一张或多张，每张换 `CARDS.SellPoints`
  属性点（记入 `AwardedPoints`）；`TradeCards` 正好 `CardTradeCount` 张，换一组 `ELDCardOfferSource::BuildCard` 三选一。
  空列表或重复回 `InvalidRequest`，已装的牌回 `AlreadyInstalled`，开放时机同换卡面。
- 会改动正在前摇的本人技能的变更回 `SkillWindingUp`。每次改变构筑先调 `ALDCombatDirector::PrepareBuildChange` 算单次属性投影与生命同比换算
  （活体缩到 0 时 `NumericUnderflow` 整笔拒绝），成功后再与成长账本原子提交。

## 死亡与野外奖励

- **唯一致死结算**（`ALDGrowthDirector::CommitDeathReward`）：以 `DeathKey` 去重。
  - 野怪与 Boss：XP 全归最后一击，没有助攻分摊，不掉元素牌；Boss 另给 `REWARD.BossStatPoints` 未分配属性点（Phase 2D：`ELDFieldRewardKind::BossKill` 走 `Points`，不再是五维各加），倒地 `BOSS.OrbDelaySec` 后在落点周围爆属性回血球。
  - 参赛者击杀：同一事务内 Prepare 击杀者与窗口内全部助攻者。等级差系数由 `LDProgression::LevelGapXP` 计算；悬赏、每段击杀额外奖励与元素掉落在同一提交。助攻者不稀释击杀者。
    终局击杀：击杀 XP 按 `LDAssist::ContenderKillShares` 分给击杀者与有效助攻者，未满级的拿 XP，已满级的改拿属性点（击杀者 `SHOWDOWN.KillPoints`、助攻者 `REWARD.AssistPoints`；不带 `PvPKillSegment`，不计每段击杀点），提交后再回复生命与劲；`KillPoints` 为 0 时仍是 `NoReward / PhaseClosed` 回执。
    悬赏（Phase 2D 赏金池）：击杀者拿 `ALDGameMode::BountyPointsOf`（受害者头顶池点数夹在 `REWARD.BountyPoints`–`BountyMaxPoints`）；`FLDCommittedDeath::BountyAssisters`（阵亡前 `REWARD.BountyAssistWindowSec` 内的助攻者）各另加 `REWARD.BountyAssistPoints` 点并回满劲，另加 `BountyPointsOf` × `REWARD.BountyAssistXPPerPoint` XP（Review1-C，`LD_LEADER_SHUTDOWN` 的 `assist_xp=`）。
  - `LD_REWARD` 行带 `source=camp|event|pvp|other`（营地 / 地图事件、Boss 与二手贩子 / 参赛者击杀与助攻 / 其他），`victim_kind` 区分 `camp`、`boss`、`peddler`、`contender`；`SummarizePlaytestLog.py` 的 Growth 段按它汇总 XP 来源占比。
    行末 `catchup_xp=` 是这一份里的逆风追赶 XP（已含在 `xp=` 里），便于遥测拆分来源。
- **逆风追赶**（Review1-C，`ALDGrowthDirector::CommitRewardShares`）：带 `bCatchup` 的份额（非参赛者受害者的最后一击份额，与 `CommitFieldReward` 的地图事件份额）在准备前按 `LDProgression::CatchupXPBp(LevelsBehindMedian)` 放大基础 XP（向下取整），与 `AI.XPBonus` 相加；
  `ALDGrowthDirector::LevelsBehindMedian` 读名册里未离场参赛者的已提交等级取中位（`LDProgression::LevelsBehindMedian`）。只改 XP：份额的属性点、额外发牌与野外奖励部分不变，升级照常结算。对手 AI 的决策帧带同一数值（`FLDOpponentSelf::LevelsBehind`）。
- **元素掉落**（`RollElementDrop`，种子 `ElementDropSeed`）：排一组 `ELDCardOfferSource::ElementCard` 三选一：第 1 张抽装得上的元素类构筑牌，其余抽任意装得上的构筑牌，不足少给；没有元素牌时整组抽任意构筑牌，再退到普通牌组。
- **休息发牌**（`GrantRestOffers`，每次中途休息与重抽同时发放）：每位参赛者排 `REST.BuildOffers` 组 `Rest`（任意构筑牌）与 `REST.MechanismOffers` 组 `RestMechanism`（第 1 张抽产出位移、造物、元素或自身增益条款、移动施法者自己（冲刺、跳跃、后撤）或战术架招 / 反弹（`guard_rebound`、`reflect_stance`、`control_guard`、`push_rebound`；Phase 4 P4-A，`LDProgression::IsMechanismBuild`）的构筑牌，其余抽任意构筑牌）三选一，不足少给，再退到任意构筑牌、普通牌组。
- **抽牌**（`LDProgression::DrawCardOfferForSource`，种子 `CardOfferSeed(…, Ordinal, Rerolls)`）：一条种子流逐位无放回加权抽取，各位权重见 `CardOfferWeights`；重抽把该组的 `Rerolls` 加一并以新种子按同一规则重抽。
- **野外事件奖励**（`PayFieldReward` / `CommitOwedFieldReward`）按 `(EventKind, Serial)` 幂等记账，都给属性点（悬赏击杀仍排一组牌）；暂态锁定时进入待付队列由权威步重试，终局冻结后停止。
  - Phase 2D 头奖（`ALDGameMode::PayEventHeadline`）：XP 与属性点同一事务，可选在事件点周围弹出属性回血球（`BurstPointOrbs`，`StandSpotNear` 找合法地面）。新增种类 `ArenaFloor`（擂台保底，事件 `arena_floor`，序号 `(擂台序号 << 8) | (座位 + 1)`）、`Escort`（黑箱押运，留给 2B 接入）、`PointOrb`（事件 `point_orb`，序号为球序号）、`CommissionElite` / `CommissionMid`（个人委托点数）。
  - 属性回血球拾取（`ClaimRecoveryOrbs`）：按事件与每人限捡数过滤（老板球 `BOSS.OrbPickLimit`），先按回复球回血，再以 `("point_orb", 球序号)` 走同一发放事务。
  - 单段软顶：`ULDDevelopmentDirector::PrepareFieldReward` 按限时野外段累计每人从事件拿到的原始点数（`FLDProgressionState::EventPointsInSegment`），超过 `FIELD.EventPointSoftCap` 的部分乘 `FIELD.EventPointOverflowRatio` 向下取整（`LDProgression::CapEventPoints`）；终局喷漆、悬赏与击杀不计入。
- **DEV 质变预设**（`LDBreakoutPresets`）与 **DEV 发牌**（`ELDDevTestOp::GrantCard`，直接放入背包）只在 DEV 测试会话开放，供手感验证。
  预设里的流派（`bAIGoal` 为假）只供测试菜单一键配出地形与构筑规则的满级构筑，不进 AI 的质变目标。
- **DEV 自由构筑**（`SetSkill`、`InstallCard`、`UnlockSlots`、`ClearCards`）复用 `ApplySetDelivery`、`ReceiveCard`、`ApplyInstallCard` 与 `OpenSlots`，
  只把场内锁与技能槽锁视为已解除，经 `InstallBuild` 提交；卡与技能是否合法仍由同一套规则判断。
