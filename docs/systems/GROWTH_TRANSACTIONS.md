# 成长与奖励事务

经验、点数、牌候选、构筑命令、商店与奖励的权威契约（`LDProgressionRules`、`LDDevelopmentDirector`、`LDGrowthDirector`、`LDGrowthProtocol`）。
规则见 [App Spec §4](../APP_SPEC.md#4-经验与成长)，数值在 `content.json`。

## 所有者与边界

- `ALDDevelopmentDirector` 是每人本局成长状态（`FLDGrowthBuild`、XP、点数、候选队列、牌库与已装牌、`BuildRevision`、回执表）的唯一所有者。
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

- `Respec`、`ShopBuy`、`ShopRefresh` 只在休息规划窗（R0 不开商店）；选牌、装卸与加点在活动对局开放，其余规划命令在休息与阵亡等待开放。
- `SetDelivery` 把本槽的白板卡面行放进槽：未解锁回 `SlotLocked`，能装在新卡面上的牌留下，其余退回牌库；槽的攻击/非攻击开关不变。
- `SetNonAttack` 把本槽设为非攻击或改回攻击（`LDProgression::ApplySetNonAttack`），开放时机与 `SetDelivery` 相同：未解锁回 `SlotLocked`，
  已是该状态回 `InvalidOption`。设为非攻击时需要“伤害”词条的牌从最后跟过去的起退回牌库；改回攻击不退牌，劲耗因此超过劲条时拒绝为 `InvalidOption`。
- 商店的构筑牌三选一项（`ShopSkillPointSlot`）整局超过 `SHOP.SkillPointMaxPerMatch` 次后拒绝为 `BuildCardLimit`。
- 闲置牌出口：两者都在 `FLDBuildCommand::Serials` 里列出不同的牌库牌。`SellCard` 一张或多张，每张换 `CARDS.SellPoints`
  属性点（记入 `AwardedPoints`）；`TradeCards` 正好 `CardTradeCount` 张，换一组 `ELDCardOfferSource::BuildCard` 三选一。
  空列表或重复回 `InvalidRequest`，已装的牌回 `AlreadyInstalled`，开放时机同装牌。
- 会改动正在前摇的本人技能的变更回 `SkillWindingUp`。每次改变构筑先调 `ALDCombatDirector::PrepareBuildChange` 算单次属性投影与生命同比换算
  （活体缩到 0 时 `NumericUnderflow` 整笔拒绝），成功后再与成长账本原子提交。

## 死亡与野外奖励

- **唯一致死结算**（`ALDGrowthDirector::CommitDeathReward`）：以 `DeathKey` 去重。
  - 野怪与 Boss：XP 全归最后一击，没有助攻分摊，不掉元素牌；Boss 改给五维加点（`ELDFieldRewardResult::StatBonus`）。
  - 参赛者击杀：同一事务内 Prepare 击杀者与窗口内全部助攻者。等级差系数由 `LDProgression::LevelGapXP` 计算；悬赏、每段击杀额外奖励与元素掉落在同一提交。助攻者不稀释击杀者。
- **元素掉落**（`RollElementDrop`，种子 `ElementDropSeed`）：排一组 `ELDCardOfferSource::ElementCard` 三选一：第 1 张抽装得上的元素类构筑牌，其余抽任意装得上的构筑牌，不足少给；没有元素牌时整组抽任意构筑牌，再退到普通牌组。
- **休息发牌**（`GrantRestOffers`，每次中途休息与重抽同时发放）：每位参赛者排 `REST.BuildOffers` 组 `Rest`（任意构筑牌）与 `REST.MechanismOffers` 组 `RestMechanism`（第 1 张抽产出位移、造物、元素或自身增益条款的构筑牌，其余抽任意构筑牌）三选一，不足少给，再退到任意构筑牌、普通牌组。
- **抽牌**（`LDProgression::DrawCardOfferForSource`，种子 `CardOfferSeed(…, Ordinal, Rerolls)`）：一条种子流逐位无放回加权抽取，各位权重见 `CardOfferWeights`；重抽把该组的 `Rerolls` 加一并以新种子按同一规则重抽。
- **野外事件奖励**（`PayFieldReward` / `CommitOwedFieldReward`）按 `(EventKind, Serial)` 幂等记账，都给属性点（悬赏击杀仍排一组牌）；暂态锁定时进入待付队列由权威步重试，终局冻结后停止。
- **DEV 质变预设**（`LDBreakoutPresets`）与 **DEV 发牌**（`ELDDevTestOp::GrantCard`，直接放入牌库）只在 DEV 测试会话开放，供手感验证。
  预设里的流派（`bAIGoal` 为假）只供测试菜单一键配出地形与构筑规则的满级构筑，不进 AI 的质变目标。
- **DEV 自由构筑**（`SetSkill`、`InstallCard`、`UnlockSlots`、`ClearCards`）复用 `ApplySetDelivery`、`ReceiveCard`、`ApplyInstallCard` 与 `OpenSlots`，
  只把场内锁与技能槽锁视为已解除，经 `InstallBuild` 提交；卡与技能是否合法仍由同一套规则判断。
