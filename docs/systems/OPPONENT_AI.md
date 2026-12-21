# 对手 AI

服务器对手 AI 的输入边界与策略（`LDOpponentDirector`、`ALDOpponentController`、`LDOpponentPolicy`、`LDOpponentGateway`）。参数在 `content.json` 的 `AI.*`。

## 公平边界

- 每个 AI 只经 `LDOpponentGateway` 读两类输入：本人授权投影（自身资源、冷却、成长账本、候选）与该席位自己的 `FLDWorldView` 加 `PublicMatch`。
  可见对手的施法预警按真人能看到的公开施法读（`ReadCastWarnings`）；终局读公开的地盘、喷漆进度、交章点与徽章标记。
- 不读隐藏敌人的坐标、血量或构筑，不读未揭示的空投落点，不读未目击营地的实时状态（只能按目录基准与公开野外阶段估算）；别人的个人委托不可见。
- AI 的移动、攻击、施法、冲刺、构筑、商店与复活选点全部走与真人相同的准入，没有额外数值或跳过前摇；唯一的有意例外是经验加成 `AI.XPBonus`（见 [CONTENT_AND_BALANCE](../demo/CONTENT_AND_BALANCE.md)），用来抵消真人的经验优势。

## 策略要点

- **决策节奏**：按批准间隔错峰；慢帧不补跑多次，随后回到原相位。时钟算法见[错峰回归](../../Source/LockdownTests/Private/LDOpponentPolicyTests.cpp#L4243)。
  加入、死亡、复活与离开另外立即决策一次，不改相位；首个排定决策之前（开局的加入）不另行决策。
  单次 `Decide` 内按构筑内容复用 `EffectiveActive`、`BuildCardGain`、`SwapHostGain` 的结果，结果与逐次计算逐位一致。
- **构筑与玩家共用闸门**：接入见 [`DecideBuild`](../../Source/Lockdown/Private/AI/LDOpponentPolicy.cpp#L1748)。AI 从不按具体技能 id 判断：槽位条款由 `EffectiveActive` 给出，与战斗 `ActiveOf` 同起点，经 `CompileCardActive` 叠上本人全部牌。
- **卡面**：`DeliveryScore` 只看本人构筑牌，槽上牌的倾向（`CardLean`：区域、书包、陷阱偏投掷，弹道形状偏方向，护盾、治疗、增益、位移偏自身，
  控制与单体偏锁定）也计分，两张同向的牌才足以换；背包里的牌只在新卡面提供它要的词条时才算能救活；至少高出 1 分才换，每个休息窗与每个野外段至多一次（`DeliverySwapRest`），不会来回切。
  试玩 0.17.0（7 名 AI 全是 W 投掷、E 方向）：W / E 另按**主修属性**（`StatFocusMode`：分配点数严格最多的一项）加分，力量偏锁定、体格 / 厚皮偏自身、脑力偏投掷、敏捷偏方向；该卡面在 W、E 中另一槽尚未持有时 +2（与槽上一张合身构筑牌同权，越过默认卡面的 0.5 与换面门槛 1，但槽上牌仍说了算）。因默认组合已含投掷与方向，脑力 / 敏捷构筑保留默认，力量构筑把一个槽换成锁定、体格构筑换成自身；同分或未加点不算主修。仍走同一 `SetDelivery` 命令与闸门。
- **攻击 / 战术专精**（原非攻击，`SelectNonAttack`）：槽上构筑牌至少三分之二是辅助牌（`IsSupportCard`）、没有需要“伤害”词条的牌，且另有槽在攻击时设为战术专精；
  辅助牌跌破一半或没有别的攻击槽时改回。只发 `ApplySetNonAttack` 在当前闸门下会接受的切换。构筑评估按同一编译结果读战术专精的冷却、劲耗与增益，
  按自己的五维点数编译白板的五维共鸣（`ComputeEffectiveActive`），技能频率按该槽最短复用间隔托底（`SKILL.<Q|W|E>MinReuseSec`）。
- **选牌与装牌**：构筑牌按 `BuildCardGain`、被动牌按 `PassiveGain` 同一把尺比较，安装可行性只用玩家规则 `LDProgression::CheckInstall`；
  被动越多下一张越不值，容量自然留给构筑牌。`BuildCardGain` 另计与宿主共享的词汇和卡面倾向，宿主上已有两张以上构筑牌时每多一张递减，牌因此分散到各槽。
  Phase 2E：`BuildCardGain` 比较的是同一编译（`CompileCardActive`）前后的技能，同名第 2 张按 65% 自然体现为更小的增益；配成或差一张配成的配方（配方 1C 起一个技能可同时配成多个，新配成任一个即加；组成牌免掉的代价也在前后编译的代价差里）照常加 `AI.RecipeScore` 或一半。二阶形态只是外观，AI 不额外加权。
  试玩 0.17.0 配方意识：与宿主上已装的牌一起配成配方的牌再加 `AI.RecipeCompleteScore`（5，PO 拍板；配方的效果行本身已由编译并入技能、按新增词条计分，此项是在其上的额外偏好），选牌与商店（`SelectCard` / `SelectShopBuy`，同一把尺）因此强烈偏向补齐配方的牌；元素牌按每个可选元素分别评估装法（Q/W/E、再按牌面元素顺序），以能配成配方的元素装上（`FLDCardTarget::Element`）。
  Phase 2E 第 2 部分：动作化构筑牌（7 个新 op 与 `hit_refund`、`juggle`）在牌分上各加 1，连珠炮按补发份额折进技能输出估值；回春（分段治疗）在敌方选手位于普攻距离内时不放；
  铁头功宿主在察觉到来袭爆发（`IncomingBurst`）时出手；碰瓷 / 打回去沿用原有的架招时机（敌方选手进入普攻距离或来袭技能将落时起架），已覆盖第三拳与冲刺贴身。营地成员的揍人续命不再计吸血。
- **闲置牌**（`IdleCards`：现在没有宿主、换卡面也装不上的背包里的牌）：够 `CardTradeCount` 张就三换一；不足时在休息窗卖出，阵亡等待中留着。
- **质变目标（流派）**（`DrawOfferBreakoutGoal` / `DrawBreakoutGoal`）：在 AI 第一次看到选牌（通常是开局 R0 的 `Opening` 选牌）时决定。先按 `AI.BreakoutChance` 掷一次（选手 id + 世代的确定性哈希）；通过后，从候选牌中挑出属于某套 `bAIGoal` 为真的 `LDBreakoutPresets` 样板的牌，按同一哈希确定性地选一张并直接选它（不跳过），流派取含这张牌的样板（多套时同样按哈希随机）。候选牌都不属于任何样板、或第一次选牌在 AI 看到前已结算时，退回旧规则：按 `AI.BreakoutChance` 抽一套样板，同房座位轮换使目标尽量不重复。之后选牌对流派牌加 `AI.BreakoutCardScore`，样板指定的属性成为主属性且不被洗点；流派决定前加点按构筑权重。
- **加点**：按 `LDMilestones` 的点数（含已装牌的点）依次把主属性推到一档、二档，再把体格推到一档（不让任何流派只靠基础生命作战），然后主属性推到三档（经验只到最后一段野外为止），再把副属性推到一档、二档，之后均衡；没有指定属性的质变目标时，主属性取构筑权重最重的相关属性，副属性取次重的；
  商店差点时只退“备用点”：主副属性在三档之前一点不退，其他属性只退已达档位以上的点，从不跌破已达的档位。
- **野外**：低血撤退并拾取视野内血包；未撤退时，只有缺血达到 `AI.OrbDetourMissingRatio`，或动量低于静息值 `MOMENTUM.Start` 达到该比例（高出静息值的动量空闲后会回落，不值得绕路）才离开差事去捡，营地战中不捡。已选的拾取目标只在“血未满或动量低于静息值”时保留；走去的路线已完成却仍停在拾取半径外（球在导航网格外，服务端不会发放）时，该球按寻路失败抑制，转去下一件差事，不在球旁原地等待。其余可选差事**统一打分**（`ChooseErrand`）：遭遇战、空投、小旗 / 擂台、二手商人、外卖柜、猎杀热搜各自先过原有资格门槛（血量、距离、等级差），再折算成“XP 当量 ÷ 所需毫秒”，与最佳营地的速率（`SelectCamp`）比较，只有严格高于打野才去做，同分按旧顺序。全部只用已批准数值：1 属性点按本级 `XPToNext ÷ PointsPerLevel`（满级按独立参数 `AI.MaxLevelPointXP`，与玩家的溢出阶梯解耦，`LDOpponentPolicy::PointValueXP`）折 XP；事件价值含 Phase 2D 头奖（小旗 `FlagRewardXP`、擂台 `ArenaRewardXP` + 夹在 5–7 的擂主点、按野外段的外卖 XP；Review1-E 起外卖另计头奖的 `AIRDROP.MoveSpeedSec` × `MoveSpeedRatio` 加速省下的步行时间，按打野速率折 XP，与交战把复活等待按打野速率折算同一口径）；时间 = 直线步行 + 等待（空投落地、目标开放）+ 持有 / 读条 / 击杀时间（击杀按营地成本模型估算）。交战期望 = 胜率 × 击杀 XP（含等级差缩放与热搜悬赏，悬赏点数读公开的头顶赏金池并夹在 `REWARD.BountyPoints`–`BountyMaxPoints`）−（1 − 胜率）× 复活等待 × 打野速率；胜率用镜像代理 `自HP×自上限 ÷ (自HP×自上限 + 敌HP×敌上限)`，期望不为正不打；射程内期望为正的对手无论打野收益都打。Review1-E 先手交战：获取半径（`2 ×` 射程，不超过视野）内值得开战（`WorthOpening`）且期望为正的对手同样先于打野——他一步就能贴上来，转身去刷别处营地拿不到营地的速率；他仍与擂台、散落黑箱按速率比较，其后的差事仍须胜过打野速率，收尾营地（`FinishingCamp`）的例外照旧。营地战开始后只有交战能打断它。故空投离落地还早时，先刷附近营地还是守点取决于两者每秒价值（Phase 2D 外卖头奖变大后，L1 在落地前 45 s 守点已胜过身边的小野营地）。试玩 0.17.0 顺路清野（`WaysideCamp`，差事 `Wayside`）：人类拿了 23,532 营地经验而 7 名 AI 各 327–3,812，故在**安静窗口**（没有任何开放中的目标幕、获取半径内没有值得开战的对手）里，若选中的差事不是战斗（未落地的空投、尚未开放的小旗 / 擂台、二手商人、外卖柜），一座可行营地的拴绳圈（该营地怪物的已批准 `leash_radius`，无新参数）与通往差事的直线相交时，按（营地经验 + 标记 / 委托折算）÷（绕路多走的步行 + 估算清营）算速率，高于差事本身速率就先清它（`FarmBody` 以它为本次到访），清完差事照旧。不计落地 / 开放前的等待余量，故营地就在点旁时仍按 45 s 守点规则比较。视野内的属性回血球（`point_orb` POI，差事 `Orb`、理由 `TakeOrb`）按 `ORB.PointOrbPoints` 点折 XP ÷ 步行时间参与同一打分；走到却没捡到（已达本事件限捡数）的球按到访间隔跳过；球不作为探索或撤离目标。不开亏本仗：血量低于 `AI.ResumeFarmHPBp` 时，不对新对手开战；可见对手当前血量高于自己时，也不开战。已在追的目标在预算内照追。获取半径内，若对手的当前血量和血量上限都高于自己，就以 `AvoidStronger` 撤离，打营地时也一样。Review1-C 围猎（`SoftTarget`）：上热搜的榜首、正与第三名参赛者交战（另一名可见对手在他获取半径内）或可见血量不高于 `AI.OpenWeakTargetHPRatio`（70%）的对手，只看自身血线就值得开战，也不算要躲的强敌；Review1-D 起这条放宽只在自己不处劣势时生效：自身血量不低于 `AI.ResumeFarmHPRatio`，且对手可见血量上限不超过自己的 `AI.ArenaOutmatchMaxHPRatio`（1.6 倍，与擂台劝退同一判据），否则照旧避强撤离。Review1-D 空投劝退：比自己更靠近落点的可见对手血量上限超过自己 1.6 倍（同一参数）时，这次空投不再作为差事、也不作撤退中的回血目标（`AirdropTarget`），弱者照常去刷野。Review1-C 收尾（`FinishingCamp`）：正在打的营地成员可见血量低于 `AI.CampFinishHPRatio`（35%）时，视野边缘路过的对手不会让 AI 放下营地（那会让野怪脱战回满）：只有已进普攻距离的强敌才撤离，获取半径内的可打对手也不再抢走这一营。打野选营时按（营地经验 + 公开标记首清属性点折 XP + 自己个人委托的奖励）÷（直线步行时间 + 估算清营时间）排序（Review1-C：准中野不再等升过级，只按中野入场血线的一半与成本估算决定；全图没有常规营可刷时，落后中位等级 `REWARD.CatchupXPMinLevelGap`（3）级以上的 AI 把小野 / 准中野的保留血线降到 `AI.BehindCampReserveHPRatio`（5%）再选一次，落后级数由服务器按同一追赶规则写进自己的决策帧 `FLDOpponentSelf::LevelsBehind`），标记不再无条件优先；委托只从自己的所有者视图读（`FLDOpponentSelf::Commission`），未完成未作废的大野委托营地加全额委托经验 + `COMMISSION.ElitePoints` 点，每个中野委托营地加中野奖励 + `COMMISSION.MidPoints` 点（Phase 2D 先清先结，任一座即完成），段末之后不加分；休眠营地（公开 `CampActivation` 里不在活跃池的）不进 POI，其后依次比较可见成员、上次到访、距离和 id。营地成本模型（`EstimateCampCost`）不只算普攻：`OwnOutput` 把连击均值、普攻暴击期望和各攻击技能（含已装构筑卡、冷却急速、区域脉冲、弹道的势大力沉飞行伤害）按冷却频率加总，动量不够时按普攻增益、战斗回复和技能命中回能等比压低施放频率，得到相对普攻的输出倍率；该倍率再乘在线修正 `OutputCorrectionBp`（打营地成员时按其可见血量下降 ÷ 解析预测的累计比，先验 300 HP，限制在 ×0.5–×2，覆盖灼烧、标记等未建模效果）。营地成员按其档位抽卡数 ÷ 营地卡池的期望持卡（`CampCardExpectation`）计入反伤、吸血、死战延时、集火攻速和追猎偷抗，使高档营地更贵。**终局**（`TurfBody`）：携带者位置只按声呐脉冲公开（读条或过热时实时），AI 与玩家读同一公开标记（`FLDEmblemView::PositionCm` 与 `Ping`），不读隐藏位置。依次：携带时去交章点读条（已在圈内而圈里有可见、不在保护中的对手时先打他清圈）；徽章赶得及到期前就捡；别人持章时按下节[终局](#终局)行事；否则进地盘喷漆，圈内只打圈内喷漆进度最高的对手、不追出圈，除[终局重整](#终局)外不撤退。
- **F2 擂台是刷野优先级的例外**：收到全场预告后，用当前移速估算能否在截止前走到栏边，而非只看附近 25 米。血量够、来得及、且没被劝退时，愿意放下正在打的营地；仍会躲危险、应对眼前对手，其他差事仍可按收益胜出。Review1-C 起笼外只有两种劝退：自身血量低于 `AI.ResumeFarmHPRatio`，或圈内可见对手的血量上限超过自己的 `AI.ArenaOutmatchMaxHPRatio`（1.6 倍）。只见一名可攻击对手时，会估算能否提前获胜。估值 =（`ArenaRewardXP` + 把 max(2, 圈内可见对手 + 1) 代入与结算共用的 `ArenaWinnerPoints` 的擂主点 + `OBJECTIVE.ArenaFloorPoints` 参与保底，点数折 XP）÷（到栏边 + 期望留圈时长），留圈时长取 min(到收笼的剩余, `AI.ArenaStayCapSec` 18 s)；不读隐藏的入场人数。赶往擂台途中（上一决策就在去擂台）圈外的 Boss 只要没贴脸（不在 Boss 自身攻击距离内），既不截停也不劝退。进圈后和玩家一样不能出栏：优先与圈内可见选手交战，低血也不会掉头去圈外回血；看不到可攻击的圈内对手时就自保或停步。
- **三幕野外（Phase 2B）**：公开目标是数组（`FLDOpponentPublicMatch::Objectives`）。F1 两面小旗时取离自己近的一面，已有对手在喷或在争的一面按多一个 `AI.ObjectiveReachCm` 计距离，所以两名 AI 会分头去两面旗（`ObjectiveTarget`）。
  F2 擂台开放时，公开的冷区肥柜（`bColdLocker` 的 `locker` POI，不受客观触达距离限制）按（`EXPLORE.ColdLockerRewardXP` + `ColdLockerPoints` 折 XP）÷（步行 + 开柜读条）与擂台和其他差事统一比较；普通快递柜目标不含冷区柜。Review1-C：擂台已是这具身体的差事时，冷区柜只在它比旗杆更近时（远端备选）才参与比较；被劝退或赶不上擂台的弱势身体照常比较；每有一名比自己更靠近冷区柜的可见对手，速率除以（1 + 人数）（竞争折损），不再把一路赶往擂台的健康 AI 全图拉走。
  F3 押运（差事 `Escort`，`EscortBody`）：自己扛着黑箱时送往卸货口（理由 `CarryEmblem`；在口内有可见未受保护的对手时先打他清口，读条中只打射程内的人、不出口），送不到了（死章止损）就不再算差事；
  Review1-C 押运优先（Review1-B 三局遥测里黑箱一次都没送达：携箱者被连体婴的搭档、上一个目标、低血撤退、回血球和读条中的闪避一再拉停或拉出卸货口）：扛箱的 AI 在回血撤退、Boss、旧目标、强敌、拾取之前先走 `EscortBody`；被连体婴拴住时把搭档拖着走，不打他；悬赏热点不去追悬赏目标；在卸货口里读条时只朝冲刺后仍留在口内的方向躲预警（口径 250 cm 内通常没有，就不躲），也不为离开敌方地面冲出口。
  黑箱落地且来得及在失效前走到、在两倍触达距离内就去捡（`TakeEmblem`）；别人扛着时与终局同一套 `RivalCarrierBody`（读条打断、留牌、止损，没有终局路线所以不设伏、不绕路）。
  押运估值 =（`OBJECTIVE.EscortRewardXP` + `EscortPoints` 折 XP）÷（步行 + 读条），别人扛着时减半。休整弹簧假人（`bRestDummy` 单位）不进 AI 的决策帧，不会被当作营地或对手。
- **热点选牌加权**（Phase 2B）：AI 选牌（`SelectCard`）读当段热点（野外读生效热点，休整读投票结果 `DailyVoted`），命中数据表 `AI.HotspotCards` 的行时，
  词条（`vocab`）或牌 id（`cards`）对得上的牌加该行 `score`（`HotspotCardBonus`）；目前两行：弹球机加重击 / 筑墙类，技能不要钱加回春 / 护盾类，各 3 分。
  选牌加权只认投出的主热点；热点行为（技能不要钱的低血停放、烫手山芋、连体婴、悬赏）按 `FLDOpponentPublicMatch::HasDaily` 读，终局狂潮追加的第二热点（`DailySecondary`）同样生效。
- **行走**：提交路径时比较绕开可见敌方地面状态的代价。身体行走时互相穿过（软碰撞，PO 2026-12-11，取代 B01 T03-02 的绕营地成员与“封死就打穿”），所以不再绕行或打穿挡路的营地成员；休息时也不再避让其他参赛者。
  被击退腾空（推力根运动仍在走或推后仍在下落，`IsKnockbackAirborne`）时不发行走订单（P1-A，`DispatchBody`），落地后的决策再发；停止与技能请求不受影响，空中已发出的订单由导航的击退暂存等落地执行（见[移动](MOVEMENT_INPUT_AND_CAMERA.md#瞄准与寻路)）。
- **机制牌的用法**（`PickActivation`）：反制（碰瓷、弹回架势、抗位移）在对手贴近或预警将落时放；脱身、净化、护盾、治疗在需要自保时放；拴绳拉住普攻够不着的对手；后坐在自保且对手贴近时打完即撤；拉拽或换位把圈内喷漆者带出地盘、把对手留在自己脚下的敌方地面里或换进己方地面；二段冲回在自保且对手贴近时再按一次（战斗视图在窗口内让冷却中的键保持可按，决策帧据此记 `bBlinkBack`）。
- **连体婴**：被拴住时（公开的 `FLDDailyView::Tethers`）走不开对方，所以不逃：看得见搭档就打它，回血线以下也一样；看不见搭档时照常做差事，把对方拖着走（扛着 F3 黑箱时看得见也拖着走，Review1-C）。别人之间的绳不影响自己的选择。
- **躲预警**：覆盖脚下且即将落地的可见预警，用就绪的 D 冲出轮廓；生产 AI 每个预警按 `AI.DodgeChance` 判一次，构筑评估改为看见后等满反应时间。`LD_AI_DODGE` 记录每次结果与拦下原因。
  试玩 0.17.0 走出预警（`WalkOutIntent`）：D 冷却中（或没有 D）时，脚下的可见敌方预警（同一 `AI.DodgeChance` 判定）若按自身移速（受控剩余时间计入）能在落地前走出轮廓，就沿最短出路走出（先直出，再逐步转向，终点再多走一个碰撞半径；不进敌方地面；卸货口 / 交章圈里读条时终点须仍在圈内），走出途中保持该行走。
- **走位**（试玩 0.17.0“站桩滚键盘”，`FootworkStep`）：与对手选手交战时，在两次动作之间（普攻已出手、前摇已过，下一次普攻至少还有一个决策间隔；本帧没有施法）不再原地站着：
  远程构筑（攻击性 Q/W/E 伤害技能多数是方向弹道或地面投掷，`RangedMain`）在对手位于普攻距离内时斜向后撤（偏离正后方 `FootworkKiteTurnDeg` 45°）；其余情况绕对手小弧侧移（至多 `FootworkArcMaxDeg` 45°；近战保持普攻距离减 `CloseInMarginCm`，下次挥击无需再贴近），离开对手正对自己的直线。
  步长为空档内能走的距离（不超过普攻距离）；左右由比赛世代、自身 id、对手句柄与本次普攻时刻确定性抽取，终点落在预警、敌方地面或走出当前所站的圈（终局地盘、交章圈、开放的目标圈）时改走另一侧；走位途中保持该行走。打营地不走位。
- **弹道预判**（`AimAt`、`LDOpponentPolicy::LeadPoint`）：方向技能的弹道瞄向目标在弹道到达时的位置：目标脚下 + 观测速度 ×（前摇 + 按本技能编译弹速算的飞行时间，迭代两次，至多 `MaxLeadMs`）。
  前摇取编译后的值，已含重招承诺窗（Phase 2C，`ApplyCommitWindow`），AI 的施法节奏与构筑评估读同一前摇。
  地面投掷（`GroundAim`，试玩 0.17.0）同样预判：落点 = 原规则的落点 + 观测速度 ×（前摇 + 地面冲击 / 区域的落地延迟，至多 `MaxLeadMs`），再夹到技能射程内；固定技能也按此预判。
  连珠炮（Review1-A，`ALDOpponentController::TrackBarrage` / `SteerBarrage`）：发出带连射的方向或投掷技能后，控制器在前摇到连射窗口结束（另加 250 ms 余量）之间，
  每 50 ms（在决策间隔之外，每帧检查）重读一次自己的视野，用目标的最新脚下位置与相邻两次所见的速度按同一 `LeadPoint`（弹速或落点延迟）算预判点，
  作为这次连射的实时瞄准提交给战斗域（`SubmitBarrageAim`，与玩家客户端的准星同步同一入口与校验）；目标出视野时保留上一次的瞄准。
- **劲耗报价**（Review1-A）：决策帧的 `FLDOpponentSource::MomentumCostP2` 就是所有者视图里服务器现在会收的价（`EffectiveMomentumCostP2`，含脑子转得快的折扣），
  能否施放、按缺劲跳过与输出估值里的单次花费都读它；原价买不起、折后买得起时技能照常就绪并被施放。
- **推人几何预判**（Phase 2F，`LDOpponentPolicy::ForecastPush`）：所有终局推人决策走同一纯函数：推距 × `LDCombatSourceRules::PassivePushKeepBp`（对手构筑隐藏，按 `COMBAT.PassivePushKeepFloor` 58% 下限估算，即规则允许的最短推距；已含重装接盘的那一项）；目标身后的静态墙（`FLDOpponentUnit::WallBehindCm`，控制器只对站在交章圈 / 卸货口里的可见对手、沿自己到他的方向对 WorldStatic 做一次射线）截住推距，余下推距交给 `LDCombatSourceRules::WallImpactOutcome`：钉墙只延长位移、不算眩晕、不断读（D0）；只有带撞墙升级（拿你当球踢 / 王牌·E / 千斤重锤，`Knockback.extra_duration` 或 `PushCrash`）的推撞墙才是真眩晕。落点出圈或真眩晕才算能打断读条；拉近按停在自己身前两个身位估算；换位把他换到自己脚下。
  速度只来自本 AI 自己的决策帧（`ObserveMotion`）：同一可见区间（句柄与 epoch 相同）、相隔不超过 `MaxLeadSampleGapMs` 的两次目击的脚下位移，上限 `MaxLeadSpeedCmPerSec`；离开视野或换了可见区间即忘，第一次看到或静止的目标瞄脚下。不读隐藏位置、输入或路径。
  其他投送（锁定、投掷、锥形、直线）仍按原规则瞄准。
- **威胁档案**（2026-12 AI 智能增强，`ObserveThreats` / `ThreatWin`）：每名 AI 记下本局见过的每个对手对自己做过什么：两次相邻决策（相隔不超过 `ThreatSampleGapMs`）之间自身掉的血，在获取半径内没有营地成员、视野里没有 Boss 时，平分给当时在获取半径内的可见对手，并给他们记上这段暴露时间；同时记下他最后出现的位置和时刻。档案跨可见区间和复活保留，只来自自己的血量和视野。
  交战胜率不再只比血条：自己打死他的时间 = 他的可见血量 ÷ 自身输出（`OwnOutput` × 在线修正），他打死自己的时间 = 自身血量 ÷ 他的观测伤害率（以「自身输出 × 他的血量上限 ÷ 自己的」为先验，权重 `ThreatPriorWeightMs`），获取半径内其他对手的伤害率按一半计入；胜率 = 他的击杀时间 ÷ 两者之和。没有观测时与原镜像公式完全一致。
  开新仗需胜率至少 `ThreatOpenWinBp`（35%）；胜率低于 `ThreatAvoidWinBp`（25%）的对手无论血条如何都按「强敌」避开（`AvoidStronger`）。热搜猎杀时看不见的榜首仍按镜像估算。
- **冲刺预留**（`PickActivation` 第 1 档）：与对手选手交战时，天生冲刺留着躲预警，只有对手可见血量不高于 `DashChaseExecuteBp`（35%）、正在交章读条或正在喷漆时才用来追；调用方指定方向的冲刺（撤退、赶回地盘）不受影响。学到的位移技能照常用于追击。
- **回头拼**：低血撤退中，若普攻距离内有一名按威胁档案自己仍能赢（胜率 ≥ 50%）的对手，就转身打他，不把后背留给他。
- **残血收尾**：刚跌破撤退线时，若正在打的营地只剩最后一个可见成员且其血量低于 `AI.CampFinishHPRatio`、视野内没有对手和 Boss、自身血量不低于 `FinishCampMinHPBp`（10%），先把它打完再撤。
- **恢复中清野**：处于恢复（撤退线到恢复线之间）且视野内没有对手和 Boss 时，若成本模型判定某营地在当前血量下仍能清完并守住保留血线，就去刷它，而不是原地等回血；这次到访的营地成员不算需要躲开的威胁。低于撤退线时仍原地等回血。
- **走位优先**（`DodgeIntent`）：落到脚下的预警只要走得出去（在它落地前走出轮廓），就走出去，冲刺留给走不出去的那一个；走不出去且冲刺就绪时，仍在 `DodgeLeadMs` 内冲刺躲开。
- **集火**：普攻距离内有多名可开打的对手时，打威胁档案胜率最高的那个（快死的、正被第三人缠住的），当前目标只有在别人的胜率高出 `FocusSwitchWinBp`（15%）时才换。一名对手离另一名可见选手比离自己更近时，视为他正被那人缠住：自己打死他的时间按 `ThreatBrawlKillBp`（70%）计，那名第三人也不计入打自己的伤害。
- **先控后打**：带眩晕的技能就绪时，对普攻距离内的对手选手也先放眩晕再输出（原来只在对手超出普攻距离时才先控）。
- **危险记忆**：最近 `DangerRecallMs`（15 s）内在某营地 `DangerCampRadiusCm`（15 m）内见过、按威胁档案自己打不过（胜率低于 `ThreatAvoidWinBp`）的对手，该营地的收益率只按 `DangerCampRateBp`（25%）计，打野转去别处。只用自己见过的位置，不读隐藏信息。
- **主技能**（选牌打分 `ComputeBuildCardGain`）：主技能（装了最多构筑牌的伤害技能，同数取槽位小的）不再受「超过两张每张扣分」的堆叠惩罚，改为每张已装的牌加 `MainHostCardScore`（0.25 个词条分），直到主技能装满 `MainHostCardCap`（4 张）；装满 4 张之后，按原规则同样扣分（与「已有 4 张时新牌换槽」一致），让构筑围绕一个主技能叠到 4 张。
- **顺手输出**（`PokeBody`）：在终局抢圈、追持章者、设伏、抢空投、走向目标或漫游时，身体只是在走路或保持走路，且视野内有对手选手在某个就绪的 Q/W/E 射程内，就对最近的那个放出去，不把技能一直攥在手里（DEV 决策样本：终局离对手 7 m 内时 75% 的决策有技能就绪，只有 7% 在施法）。不交冲刺；持章者只对进入普攻距离的对手出手；正在喷漆或读条时不打断。
- **预判撤退 / 对拼中止损**（`Decide`，`LDOpponentTactic::Foresight`）：撤退线不只是固定血量。野外阶段，血量在撤退线之上、恢复线之下，且获取半径内有对手选手时：按最近几次决策平滑出的掉血速率（`HurtPerMs`，`HurtSmoothing`）撑不过 `ForesightLeadMs`（3 s，乘以个性的 `LeadBp`）且威胁档案胜率不到一半，就提前进入恢复；正在打的对手的胜率跌破个性的 `BailWinBp` 时同样脱离。终局阶段不撤退，不受影响。
- **记仇**（`NoteDeath`）：阵亡时，最近 `GrudgeBlameMs`（3 s）内最后一个被记为打伤自己的对手记一次击杀，并记下这次击杀的速率（自身血量上限 ÷ 这一轮挨打的时长，至少 `GrudgeMinKillMs`）。此后对他的伤害率估计不低于该速率的 `GrudgeWeight`（一半）。只用自己的血量和视野。
- **战斗个性**（`ELDOpponentPersona`，`PersonaTerms`）：每名 AI 整局扮演一种原型，绑定时按「席位 + 对局代数」轮转分配，同一局里 7 名 AI 覆盖全部原型。原型只改策略自己的阈值，不给任何信息、属性或冷却优势：

  | 原型 | 开战胜率线 | 避战线 | 脱离线 | 撤退提前量 | 第三人加成 | 榜首权重 |
  | --- | --- | --- | --- | --- | --- | --- |
  | 均衡 balanced | 35% | 25% | 25% | 1.0× | 70% | 0 |
  | 狂战 berserker | 25% | 15% | 15% | 0.6× | 70% | 0 |
  | 求生 survivor | 45% | 35% | 35% | 1.5× | 70% | 0 |
  | 投机 opportunist | 40% | 25% | 30% | 1.0× | 50% | +10% |
  | 猎手 hunter | 30% | 20% | 20% | 0.8× | 70% | +25% |

  「第三人加成」是对手被第三人缠住时自己击杀时间的折算（越低越看重捡漏）；「榜首权重」加在集火打分里热搜榜首的胜率上。
- **第三轮阈值均为占位**（2026-12-21，待 PO 确认）：`ForesightLeadMs` 3 s、`HurtSmoothing` 0.3、`GrudgeBlameMs` 3 s、`GrudgeStreakGapMs` 5 s、`GrudgeMinKillMs` 1.5 s、`GrudgeWeight` 0.5，以及上表各原型的数值。开关位：预判撤退 / 对拼中止损 `0x1000`、记仇 `0x2000`、战斗个性 `0x4000`，`-LDAITacticsOff=<席位>:7000` 一次关掉三项。
- **决策追踪**（`FLDOpponentTrace`，仅 `LogLDAI Verbose`）：`LD_AI_SAMPLE` 另记 `persona`、`win_bp`（对最近可见对手的档案胜率）、`hurt_per_s` 与 `lasts_ms`（当前掉血速率和按此还能撑多久）、`bailed`（本次决策触发了预判撤退）、`errands`（本次权衡过的差事，`种类:每秒经验当量`，255 为打野，其余为 `EErrand` 序号）。
- **同场对照**（仅 DEV 遥测）：`-LDAILegacySeats=0,2,4` 列出的 AI 席位按 2026-12 AI 智能增强之前的策略行动（威胁档案、冲刺预留、残血收尾、恢复中清野、回头拼、终局重整、走位优先、集火、先控后打、危险记忆、主技能、顺手输出、预判撤退、记仇、战斗个性全部关闭）；`-LDAITacticsOff=1:20,3:120` 按席位关掉 `LDOpponentTactic` 中的单项（十六进制位），用于逐项排查，同一局里新旧策略直接对抗。每名 AI 绑定时记录一行 `LD_AI_TACTICS contender=… slot=… legacy=0|1 off=<位> persona=<原型>`；`LD_AI_SAMPLE` 另记 `ready`（就绪且付得起的技能槽位）和 `source`。`python -B Scripts\CompareOpponentTactics.py <Telemetry.log>… [--by off|persona|slot]` 按开关位、个性或席位给每名 AI 的击杀、死亡、击杀减死亡分组，输出均值和自助法 95% 区间，以及组间击杀数；两种座位顺序的日志一起传入，座位本身的优势才会抵消。正式对局中该开关始终关闭。
- **自动强化实验**开启时，AI 会为宿主技能攒劲到门槛（有最长等待），见[自动强化实验](COMBAT_AND_GROWTH.md#自动强化实验)。
- **交章拦截**：合格守方占圈是暂停，不是清零。未抗断的有效眩晕或携带者实际出圈才使其重读；不能从击退命中推断读条已断，钉墙（Phase 2C，非眩晕）同样不断读。`TurfBody` 仍按公共徽章与可见对手选目标，不获得对手的隐藏移动轨迹。
- **决策样本**：用 `.\Scripts\RunDemoOpponentCheck.ps1 -Telemetry -Accelerated -MatchCount 5 -AICount 7 -LogCmds "LogLDAI Verbose"` 运行 DEV 遥测对局时，每次决策额外记录一条 `LD_AI_SAMPLE schema=2`（schema 2 在 1 的基础上加 `ready`、`source` 与决策追踪字段；导出脚本两种都读）；运行 `python -B Scripts\ExportOpponentDecisionSamples.py <Telemetry.log>` 可导出为 `DecisionSamples.jsonl`。样本只含 AI 自己的生命、等级和 XP、公开阶段、可见对手 / 营地成员数量与最近距离、公开事件摘要，以及所选模式、原因、身体 / 构筑动作和公共 POI；不记录隐藏对手状态。每行含比赛时间和累计 XP，可按 `contender + gen + life + t_ms` 排序，并以相邻样本 XP 差值作短期成长结果代理。模式、原因、动作字段是 `LDOpponentPolicy.h` 中对应枚举的数值。该日志是离线分析数据，不会改变决策；UE 日志默认级别不显示它。

## 终局

Phase 2F 起终局与 F3 押运共用 `RivalCarrierBody` / `CarryWalk`（`LDOpponentPolicy.cpp`）。输入只有决策帧：公开徽章 / 黑箱行（标记、`Ping`、读条 `DeliverDueAtMs` / `bDeliverHeld`、寿命）、公开静态路线 `FLDOpponentPublicMatch::FinalRoutes`（`ALDGameMode::GetFinalRoutes` 的主路与侧路）、加速带 `BoostPadsCm`、读条时长 `DeliverMs` 与终局结束 `ShowdownEndsAtMs`，加上自己的视野。对手速度一律按公开的基础移速 `UNIT.MoveSpeedCmPerSec` 估算。新阈值全部在 `AI.*`（`content.json`）。

- **识别交章读条**（`IsHighValueChannel`）：可见对手扛着徽章 / 黑箱并站在交章圈 / 卸货口里，就是最高价值打断目标（旧 `IsSprayer` 只认喷漆，漏判交章）。`EngageBody` 对他设 `bChannel`：控制档只选能断读的牌（眩晕；或 `ForecastPush` 判定落点出圈 / 撞墙升级眩晕的推、拉、换位；自己站在圈外时的嘲讽），定身、减速不算。
- **ETA 决策**：他读条时（公开实时显形），自己走到圈边的时间（有寻路长度用寻路，控制中加上剩余受控）+ `AI.ChannelEtaMarginSec` ≤ 读条剩余（被占圈暂停的读条视为无限）就冲：看得见就打（打断底牌立即出手），已在圈里就站着（人在圈里即暂停读条），否则冲刺朝交章点、走进圈；赶不上就放弃这次读条（看得见且在获取半径内仍顺手一试），回地盘等下一波。
- **留扣打断底牌**：有对手持章 / 押箱时，`ArmReserve` 取自己的第一张眩晕牌（没有则第一张推 / 拉 / 换位牌，Q→W→E）留着，任何非断读用途（包括对行进中持章者）都不交；自己血量低于 `AI.ReserveReleaseHPRatio`（30%）或目标可见血量不高于 `AI.ReserveExecuteHPRatio` 时解禁。
- **持章 AI**（`CarryWalk`）：自己镜像公开过热规则：离交章点超过 `CHASE.OverheatGateDistanceCm` 且 `AI.CarryStallGuardSec` 内没把路程推进 `CHASE.OverheatProgressCm`（或已过热）就直奔交章点（防 8 秒过热）；站在侧路走廊（离侧路不超过 `CHASE.RouteSeparationCm`）里时沿侧路剩余路程缩短 `CHASE.OverheatProgressCm` 也算推进（与规则层过热同一判定，切北坡不再 5 秒强行折返）。否则只要还没走过分岔点 `AI.RouteSwitchBacktrackCm`（窄桥不可逆段之前，取代原「分岔点 + `AI.RouteBlockRadiusCm`」的起跑锁死），主路前方有 `AI.RouteBlockCount` 名以上可见、未受保护的对手站在主路自有路段 `AI.RouteBlockRadiusCm` 内时切侧路：在声呐脉冲后的 `AI.PulseTurnWindowSec` 内转向，或下一次脉冲前就会走到分岔口时立即转向（“假冲桥头、脉冲刚闪完切坡”）；侧路沿路点逐段走，下一拐点前路上的加速带先踩。死章（`PrizeDead`）：走到圈边 + `AI.DeadEmblemMarginSec` 超过徽章剩余寿命，或再加完整读条超过终局剩余时间时放弃，回地盘中心（已在圈里读条则不放弃）。持章者读条期间徽章 / 黑箱寿命暂停（规则层 `FLDTurfRush` 把 `ExpireAtMs` 随读条顺延），故寿命只需覆盖走到圈边，读条不必再装进寿命；F3 黑箱同理。
- **追兵与设伏**：先算他的死章（他沿路线剩余路程按基础移速 + 余量超过徽章剩余寿命，或再加读条超过终局剩余时间就放弃、回地盘）。构筑里有可在地面点放置的地雷、障碍（筑墙）、封条或减速区域（不是打断底牌）的 AI，到持章者必经的咽喉先设伏：他还没过主侧路分岔点就放分岔口，过了就放他所在路线的交章口（离圈边 `AI.AmbushGateOffsetCm`）；只在自己比他先到（含 `AI.ChannelEtaMarginSec`）时去，射程内就放，每个咽喉每枚徽章只放一次。他比自己离交章点近时去交章点伏击；主路自有路段（窄桥）上已有 `AI.BridgeBrawlCount` 人以上时改走侧路防挤桥。否则沿他的路线找自己能先到的第一个截击点（他的估计位置 + `AI.InterceptLeadCm` 起），找不到才追标记。
- **终点拦截**（试玩 0.17.0，`GateCutOff`）：持章者正奔向交章点（尚未读条）且不在自己普攻距离内时，若自己离交章圈边或某个加速带比离窄桥（主路自有路段：分岔点到交章口）更近，就不跟在他身后过桥：自己走到交章圈（或踩加速带后按追兵加速 `CHASE.BoostChaserSpeedRatio` × `CHASE.BoostSec` 再走到圈边，取较快者）+ `AI.ChannelEtaMarginSec` 早于他沿路线剩余路程（看得见用他的脚下，否则用估计位置，按基础移速）+ 一次完整读条时，直接去交章点（或加速带）截他，站进圈即暂停读条；理由记 `AmbushGate`。在桥上或身后的追兵照常追。
- **终局重整**（`FinalRegroupBody`，2026-12 AI 智能增强）：没有对手喷漆即将完成时，地盘里或圈边有一名「单挑会输」（威胁档案胜率低于 `FinalEnterWinBp` 35%）且没在和别人交手的可见对手，AI 不单独走进去：圈外的在圈边外 `FinalHoldOutsideCm`（400 cm）、背离他的一侧等待，血量恢复到 `AI.ResumeFarmHPRatio` 后至多等 `FinalHoldMaxMs`（8 s），一旦有第三人和他交手就进；圈内且血量低于恢复线的走出到同一位置。他进入自己普攻距离就打。
- **预判复活点**（`ALDGameMode::ChooseSpawnForAI` → `LDOpponentPolicy::InterceptRespawn`）：AI 阵亡（阵亡时与实际站起时各选一次）而对手持章时，在 5 个公开终局复活点里取主路上位于“他的公开标记 + 标记年龄 × 基础移速 + `AI.InterceptLeadCm`”之后最近的一个；都在他身后就取最靠交章点的一个。徽章在地上或无人持章时仍按原规则取离公开目标最近的。

### 终局遥测

每条终局决策注记（`FLDOpponentDecision::Notes`，`ELDOpponentFinalEvent`）由控制器写一行 `LogLDAI` Display 日志，与 `LD_AI_DECISION` 同一 `contender` / `life` 键，`t` 为权威毫秒；`scope` 为 `final` 或 `escort`，`prize` 为徽章序号（押运为目标行序号），`carrier` 为公开携带者：

| 日志 | 何时 | 字段 |
|---|---|---|
| `LD_AI_CHANNEL_RUSH` | 他在读条，每枚徽章首次决定冲或放弃 | `decision=rush\|late`、`eta_ms`（自己到圈边）、`remain_ms`（读条剩余，-1 为被暂停） |
| `LD_AI_CHANNEL_BREAK state=attempt` | 对读条中的携带者放出断读牌 | `slot`、`reading`（公开行是否在读）、`at`（他的脚下） |
| `LD_AI_CHANNEL_BREAK state=result` | 尝试后公开行的结果（2 s 内） | `result=broken`（读条清零，或剩余读条时间比观察到的最小值回跳超过 200 ms，即清零后立刻重读）`\|held`（被暂停）`\|prize_gone`（交付或过期）`\|carrier_changed`（掉章换人）`\|none`（仍在读）、`after_ms` |
| `LD_AI_RESERVE` | 每枚徽章首次因留牌压下一次施法 | `slot` |
| `LD_AI_DETOUR` | 改走侧路 | `role=carrier\|chaser`、`bodies`（堵路 / 缠斗人数）、`since_pulse_ms`（持章者距上次脉冲）、`fork` |
| `LD_AI_AMBUSH` | 设伏放置 | `slot`、`choke=fork\|main_mouth\|side_mouth`、`at`、`carrier_eta_ms` |
| `LD_AI_INTERCEPT kind=route` | 每枚徽章首次去他路线前方截击 | `route=main\|side`、`at`、`carrier_eta_ms` |
| `LD_AI_RESPAWN_INTERCEPT` | 阵亡 AI 选了持章者前方的复活点（`LogLDAI`，由规则层写） | `respawn`、`marker`、`marker_age_ms`、`respawn_along_cm`、`marker_along_cm` |
| `LD_AI_DEAD_EMBLEM` | 每枚徽章首次死章止损 | `role=carrier\|chaser`、`need_ms`、`left_ms`（触发放弃的那条期限：寿命对走到圈边 + 余量，终局结束对再加读条） |
| `LD_AI_STALL_GUARD` | 持章者开始防过热直奔 | `stalled_ms`、`overheated` |

统计时与规则层的 `LD_OVERHEAT`、`LD_FINAL_BOOST`、`LD_TURF_*` 交章事件按 `t` 对齐即可得到断读成功率、绕路与加速带使用、设伏与交章结果；这些行只来自决策帧，不含隐藏信息。
