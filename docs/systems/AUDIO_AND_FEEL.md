# 音频、动画与打击感手册

战斗与界面声音、身体动作、镜头与屏幕反馈（`LDAudio*`、`LDAudioFeel`、`LDHitFeel` 表现侧、`LDActionMotion`、`SourceData/Audio/**`）。
只有“用户批准”的条目是正式标准，其余都是暂用版。

## 1. 方向

- 打击感是节奏，不是更多震屏、闪光或音量：蓄力 → 释放 → 命中 → 受击反应 → 声音 → 消散。
- 物理攻击靠低中频的“肉”与长度表现分量，不靠电平和超低频。元素各有声音身份，不用同一音效改音高。
- 不用廉价电子提示音、过度卡通化、持续高音量与无意义的大爆炸；界面声音比战斗声音短、干、靠后。
- 声音、动作、镜头只读已有的表现钩子，不改技能时序、操作响应、碰撞、移动或网络契约。
- **受击方不做受击动作（用户批准）**：普通命中只有闪白、特效、音效与飘字；身体位移只来自权威控制状态。打击感放在攻击方。
- **打击感样板（用户批准）**：普攻三连 + 电你个哆嗦是节奏与分量的回归基准（风声峰值落在出手帧、命中在出手 +1 帧、终结更低更长、电链每跳瞬态在命中时刻、蓄能在出手时切断）。
  改 `SwingLight`、`SwingFinisher`、`HitBasic`、`HitFinisher`、`HitElectric`、`CastCharge`、`SelfDealt*` 时要与它对比。
- **声音风格（用户批准）**：物理声音是街头实物（方向 A），音乐层是街头放克碎拍；新做或重做的声音都按它，经试听逐条确认。
  - 物理：真实的东西认真地录，喜剧感来自选什么东西发声，不用卡通音效。打击是身体与衣物；投送是拿在手里的东西（拖鞋、书包、粉笔、水管）；
    元素就是材料（烫 = 油锅滋啦与火苗窜起，湿 = 水管与泼水，麻 = 电线噼啪与插座打火，冻 = 可乐开罐的嘶与冰块，馊 = 黏糊糊的挤压与气泡）；世界物件按实物。
  - 音乐层（界面音高、升级与档位、对局流程、结算）：约 111 BPM、A 多利亚（Am7 与 G）；干而稀疏的碎拍鼓、短促闭镲、克制的邦戈与沙锤，
    温暖圆润的切分贝斯，短促闷音的和弦切奏回应贝斯，较长的提示用电钢琴九和弦；标志手法是搓碟（乐句过门、野外段开始）和结算时短暂的“全部打开”，落败是磁带停顿。
    不要方波蜂鸣、8-bit、大段铺底、长混响和大落地。按钮按下保留鼓机边击。
  - 一个空间、一条后期链：源素材干录，空间感由引擎总线加；所有物理声音过同一条链（高通、3.8 kHz 去刺、轻饱和、按层级截尾）。
  - 来源只用 CC0、CC BY 4.0、自录、自己合成或项目所有者提供的成品（音乐与 `SourceData/Audio/Owner`，来源写在登记里）；第三方或 AI 生成的参考曲只作风格参考，不采样、不照抄。
  - 特效不自带声音；[Niagara 音频槽校验](../../Source/LockdownEditor/Private/Audio/LDDemoAudioImport.cpp#L409)维护此约束。特效包原来的声音按包里 SoundCue 的音高与音量导出为 `Owner/vfx_*.wav`，作为对应时刻的线索进总线与音量设置。

## 2. 事件同步（契约）

t = 0 是客户端呈现的权威事件；表现只决定偏移。

| 来源钩子 | 说明 |
| --- | --- |
| 前摇 / 出手 | `ULDHumanoidVisualComponent` 的 `ActionOnset` 与 `ActionImpactSeconds`（权威前摇） |
| 命中标记 | 同一次命中的标志（`LDAudioFeel::HitMarks`）：普攻扣血的飞血、交换落位、胶带或连线、本人没打出的暴击；不受特效强度影响 |
| 状态开始 | 增益（架势、强化普攻）、减益（减速、攻速降低、易伤）、缴械与沉默、嘲讽，和硬控同样一次一响；可见身体（含本人）升级随 `SetLevel` 上升响 `LevelUpOther`，本人另有升级提示 |
| 造物与世界 | 造物出现或自然结束（`LDAudioFeel::CreationEdgeCue`：碎片、火场、书包、传单、他人的飞行物进入视野、投掷物落地）；破坏物开始爆开（`StartBurst`，按视野；P4-D 战术旧车 / 配电箱的爆炸声推迟到超载爆开那一刻，碎裂时只响电火花）；他人阵亡血爆在 0.5 s 内进入视野，本人没有活着的身体或就在血爆处时不响；电场每次咬人在第一个被咬的身体上响一下 |
| 王牌·E 开放仪式 | 本人 R2 开放 E 时播放降调的 `UIToggleAttack`（上膛声，`LDAudioFeel::AceBoltPitch`），之后第一次放 E 播放降调的 `PropBlast`（低频炮口音，`LDAudioFeel::AceMuzzlePitch`），时机由 `LDHitFeel::AdvanceAceRite` 决定。复用现有录音，只改音高；未实机试听 |
| 二阶形态（Phase 2E） | `LDCastLook::Evolved` 的释放在技能出手声上叠一声升调的 `UIGain`（`LDAudioFeel::EvolvedAccentPitch` ×1.25，增益 0.45）；每局每个技能第一次以二阶释放时本人另播升调的 `LevelUp`（`LDAudioFeel::EvolveRite`，×1.18）。复用现有录音，只改音高；未实机试听 |
| 弹道速度外观 | 方向技能弹道进入视野时按速度档（`LDAudioFeel::FlightTierVoiceOf`，档位见[技能架构](SKILL_ARCHITECTURE.md#构筑预览与弹速)）：破风是升调的 `FlightPass` 啸叫，超音速是更高的啸叫加降调的 `PropBlast` 音爆；标准与重慢不加声。复用现有录音，只改音高 |
| 钉墙闷响（Phase 2C） | 被钉墙的身体（`ELDObservedBodyHitFx::WallPin*`，只发给看得见它的观察者）：降调的 `HitFinisher` 闷响（×0.62）叠材质点缀（`LDAudioFeel::WallPinVoiceOf`：水泥墙降调 `PropBreak`、栏杆 `PropSparks` 火花、筑墙降调 `BagLand`）。复用现有录音，只改音高；未实机试听 |
| 免控钝铁弹开（P1-D） | 可见身体的 `EventResisted`（硬控 / 推动被免控期、递减、站稳或扎马步挡下或缩短）与 `EventImmune`（敌对命中被复活保护抵消）：厚重实心的钝铁「铛」——降调的 `SelfParry` 金属环（×0.72，增益 1）叠降调的 `HitFinisher` 闷底（×0.8，增益 0.55）（`LDAudioFeel::BodyEventVoiceOf`，`BodyEvent`），与胸口金色火花同帧；本人 2D，他人在身体处按危险级 `OtherDangerGain`。事件有来源时只发给就是来源或也看得见来源的观察者（[视野与界面手册](VISION_AND_UI.md)），被控者本人从自己的回执听到。复用现有录音，只改音高与增益；未实机试听 |
| 界外磁吸贴边（P1-A） | 本人右键或攻击移动的点击被路线钳制到岸边或墙根（计划终点离点击点超过 `ALDPointerFeedback::SnapMinCm`）时，与翡翠绿卡扣环同帧播放降调降音量的 `UIClick`（`LDAudioFeel::ShoreSnap`：×0.62，增益 0.35，2D，仅本人）。复用现有录音，只改音高与增益；未实机试听 |
| 技能输入反馈 | Q/W/E 按住已显瞄准时右键取消（`S`、`Esc` 可取消任何按住）：升调降音量的 `UIClick`（`LDAudioFeel::AimCancel`：×1.3，增益 0.45），技能格同时红闪；预输入上膛：服务器把按键放进预输入队列的 `bBuffered` 回执到达时，升调降音量的 `UIToggleAttack`（`LDAudioFeel::PreInputPrimed`：×1.25，增益 0.3），技能格转金边；服务端拒收（`FLDAudioCueTracker::ObserveCombatRefusal`，限频 120 ms）：降调的 `UIReject` 闷阻音（`LDAudioFeel::RefusalThud`：×0.7，增益 0.7），玩法类拒绝同时抖动技能格。全部 2D、仅本人，复用现有录音，只改音高与增益；未实机试听 |
| 交章圈边预警（P1-C） | 本人扛着徽章 / 黑箱站在交章圈或 F3 卸货口里、离圈边不足 35 cm 时（`LDHUD::RimTether`，`ULDHUD` 的 `RimLoop`）另起一条 `TurfSprayLoop` 并升调到 ×1.45（`HudRimWarnPitch`），离开警戒区淡出；仍扛着却踏出圈的那一帧连线崩断，播降调的 `TurfPaused` 失压音（×0.62，`HudRimSnapPitch`）。2D、仅本人，复用现有录音，只改音高；未实机试听 |
| 重招危险框静音（Phase 2C，P3-C 修正） | 他人重招的前摇只有在施法者离本人身体超过 `PRESENTATION.ThreatFarCm` 400 cm 且本人受击体离这次释放真实危险形状超过 `LDCastLook::DangerNearCm` 150 cm（有向距离，形状内为 0）时才不放蓄力声 `CastCharge`（`LDCastLook::DangerFrameOf` 的 `bMuted`），与地面危险框压暗同一判定；能打中本人的远处重招（大圈正中、近边 150 cm 内、飞行 / 冲锋路径盖过本人）满音量蓄力，并按危险形状判定走 Tier 0 警报声道（`LDAudioFeel::Charge`） |
| 动作化构筑牌（Phase 2E） | 随 `ELDObservedBodyHitFx::Card*` 特效（`LDAudioFeel::CardFxVoiceOf`）：碰瓷 / 打回去 `SelfParry` 升调金属架势；铁头功、护身气浪、一群人一起挨降调 `HitFinisher`（越多人越低沉）；回春 `UIGain`、碎裂 `SelfShieldBreak`；揍人续命降调 `UIGain`；补一脚升调 `SwingLight`；手感火热 `SelfDealtCrit`；连珠炮 `HitElectric` 每发音高递升 ×0.12（机枪递升）；吨位碾压降调 `HitBasic`；再给我来一下 `UIClick`；脑子转得快高调 `HitElectric`。复用现有录音，只改音高与增益；未实机试听 |
| 脚步 | 可见身体奔跑时按跑步片段的步频（片段长度 × 跑速 / 2 一步），冲刺、击退、定身与倒地不响 |
| 命中 | 受击身体的已结算命中（`SetHitReaction` → `PendingImpacts`）；攻击者确认是本人回执 `LastDealtAtMs`。都由服务器结算，从不预测 |
| 反应 / 击杀 | `SetReaction`；击杀只有公开击杀播报（`KillNotice`）：任何人被击杀，全场不分位置都响同一个声音；本人击杀另有 `SelfKill`，连杀时每次升 3 个半音、最多一个八度；本人阵亡没有另外的声音。本人生命低于 30% 时播放与屏幕压边同拍的 `LowHealthHeart`，期间环境声压到 35% |
| 冻 / 馊命中、他人冲刺、硬控、野怪 | 冻与馊命中取匹配施法的主元素（`LDAudioFeel::ImpactCue`）；他人冲刺在 `UpdateDash` 起步，本人冲刺仍由回执；定身、眩晕与野怪激怒、回家随公开状态开始，与元素状态同样一次一响；野怪倒地在 `PlayFall` |
| 地面状态 | 新铺下的（`bFresh`）响开始声；离开视野时最后样本剩余不超过 `ExpiryWindowMs` 的算自然消散，响结束声；走出视野的不响 |
| 治疗与护盾 | 世界反馈数字呈现时（`LDWorldFeedback::CueOf`）；他人治疗随延迟姿态在其位置空间化。他人护盾出现响 `ShieldGain`；可见身体身上有护盾时循环 `ShieldLoop`（本人 2D，他人跟随身体） |
| 寒冷持续伤害 | 每一跳随它的特效（`ClientBodyHitFx`）响 `FrostTick` |
| 升级、开局、胜负、场地流程、野外事件、终局地盘与徽章 | `FLDAudioCueTracker` 采样的本人成长、本人战斗投影（拾取血包或回复球、符文生效回执 `LastRuneAtMs`（同种刷新也响）、掏兜层数上升、复活保护结束、技能槽开放、二手贩子回执）与公开数据（`FLDPublicMatchView`、击杀播报里的悬赏），每场首个样本只做基线 |
| Boss 起手 | 可见营地身体的施法起手，外观是 Boss 档怪物时加 `BossTell` |
| Boss 交战音乐（用户批准） | 游走的画饼老板受到已结算伤害命中（护盾吸收也算）时开始循环 `BossCombat`；每次命中刷新计时，连续 5 s 未命中就停止。纯控制、落空不触发；死亡、离场、休息与对局结束立即停止 |
| 属性档位、构筑页与菜单 | HUD 的档位提示（`LDHUD::MilestoneCue`）、终局提示（`LDHUD::MilestoneNoticeCue`、盾在人在从有到破）、构筑回执（`LDHUD::BuildAppliedCue`）、工坊里技能凑成另一个配方（`UIRecipe`）、每段野外标题卡首次出现该段热点与终局狂潮第二热点徽章加入时（`DailyReveal`）、冷却就绪的闪光、加点飞入、席位离开的 RPC 与界面本地状态 |
| 本人喷漆 | 本人在终局地盘的喷漆推进期间循环 `TurfSprayLoop`；被他人画地停表时停下并响 `TurfPaused`（离圈、喷满不响） |
| 阶段倒计时 | 按共享时钟：野外段与终局结束前 `EndingWarnMs` 响 `FieldEnding`，最后 `FieldCountdownTicks` 个整秒各响一次 `CountdownTick`（第一下与警告同时）；休息的返场倒计时最后 `CountdownTicks` 个整秒各一下，暂停时不响。两次样本间跨过的几秒只响一下 |
| 携带者提示 | Phase 2F 声呐脉冲：终局徽章与 F3 黑箱的携带者每次公开脉冲（`FLDCarrierPingView::PulseAtMs` 变化）所有人听一次 `CarrierPing`「滴—」（拾取的那次由拾取声代替，实时显形期间不响）；没有独立的本地计时。P3-C：声呐不再挂在读条开始 / 暂停 / 断读的互斥链上，与它们同帧时两个都响（开始与断读仍互斥）。交章读条开始仍响 `DeliverStart`（攀升），被暂停（对手进圈或画地为牢）响 `GroundIceStart` 作冰白急刹，断读改响 `ReactionShatter` 清脆碎裂（复用现有素材，专属音效待制作） |

- 声音瞬态与 VFX、动作关键帧对齐在一帧内；对不齐的层宁可不播，也不延后。落空从不补造命中。
- 停顿与推镜只是本人表现，不暂停输入、移动或权威时间（`ld.Feel.*`，设置页可调）；受击方从不推镜。
  超音速弹道打中时，本人回执带 `bLastDealtSupersonic`：至少按暴击档停顿（`ld.Feel.CritHitStopMs`，默认 100 ms）与闪光，推镜取基础推镜的 2 倍（默认 12 cm，`LDHitFeel::ConfirmOf`）。
- 他人的声音只来自视野授权的代理，空间化；本人声音 2D。降低战斗特效只减弱推镜与闪光，不去掉命中声。
- **Boss 交战音乐是迷雾例外（用户批准）**：不依赖可见身体；本地视角目标与 Boss 的距离 10 m 内全音量，10–30 m 线性衰减，30 m 起静音，摄像机缩放不影响。
  服务器仅向 30 m 内的存活听者通过 owner-only 视野中继发布 `FLDBossMusicView`（声源位置与权威毫秒时钟），不放进全房间公开状态，也不授予显示、选中或攻击权限。
  进入范围续播当前交战的循环，重复命中不从头重播；离开范围或音乐停止后清空声源数据。
  命中续时先于共享时钟样本到达时不打断已开始的循环；本轮开始时间尚未到达则不抢播，停播仍以末次命中后 5 s 为界。
- 购买、安装、选择的界面声只在回执后播放。
- 界面声每个线索一个 take：它是玩家学会的信号，不轮换素材；会快速重复的（悬停、点击、页签、选牌、安装、入袋、冷却就绪、加点飞入）只做 ±2.5% 的音高抖动（`LDAudio::CuePitchJitters`）。

## 3. 音频系统

- **总线**（`ELDAudioBus`）：`SC_DemoMaster` 下恰好 `SC_DemoMusic`、`SC_DemoSfx`、`SC_DemoUI`、`SC_DemoAmbience`，用户音量经 `SMix_DemoUser` 施加；线索名以 `UI` 开头归界面轨，环境声床归环境轨（`ULDAudioCatalog::BusOf`）。没有语音轨。
- **接口**：[音量设置](../../Source/Lockdown/Public/Framework/LDGameInstance.h#L48)、[播放与试听](../../Source/Lockdown/Public/Audio/LDAudioSubsystem.h#L24)。
- **并发**：每个声音一个并发组，超出停最旧的，同一声音短时间内重触发合并；高频被动连锁只会顶掉自己。地面循环每种有数量上限，离听者最远的让位。
- **混战四级混音**（P3-C，`LDAudioFeel::EMixTier` / `MixTierOf` / `MixGain`，`ULDAudioSubsystem` 的每次播放都经过它；数值为暂用版）：
  Tier 0 生死警报——`TurfPaused`、交章读条开始 / 暂停 / 断读（`DeliverStart`、2D 的 `GroundIceStart` / `ReactionShatter`）、`CarrierPing`、本人被硬控（2D 的 `ControlApplied`）或护盾被打破（2D 的 `SelfShieldBreak`、`MilestoneShieldBreak`）、
  危险形状够得着本人的敌方重招蓄力（`LDAudioFeel::Charge`）与免控钝铁铛声（`BodyEvent`）——走独立并发组（`Alarm` 前缀，不与同一声音的其他播放抢声部），从不被压低，并让 Tier 2（他人的挥击、命中、技能出手与命中）
  与 Tier 3（地面循环、身上状态、脚步）压低 `AlarmDuckDb` −4 dB `AlarmDuckSeconds` 0.35 s：窗口内再来警报只把恢复时刻顺延（恢复去抖），不会压得更深（不叠加）；
  Tier 1（本人动作、界面、对局事件）不压。≥ `CrowdFighters` 3 人在 `CrowdRadiusCm` 8 m 内互相交战（各自最近 `CrowdFightSeconds` 1.5 s 内挥击、命中或出手，`LDAudioFeel::FCrowdMeter`，`ULDAudioSubsystem::NoteFighter`）时，
  他人的普攻声（挥击、普通与终结命中、血花，`IsBasicNoise`）降 `CrowdBasicDb` −3 dB，地面循环降 `CrowdGroundDb` −3 dB；本人声音从不降。一次性声音在播放时取增益，地面循环由 `RefreshMix` 随窗口与混战状态更新，
  其他循环在开始时不取压低。P4 A6：Tier 2 / Tier 3 的播放与蓄力（不含警报、Tier 1 与地面循环）都保留播放组件进 `LDAudioFeel::FLiveMix`，压低开始、恢复与混战变化时 `RefreshMix` 按各自原音量 × 新增益改正在播放的声音（`FLiveMix::Retune`），窗口内再来警报不再改动；被 C-12 锁定在本人身上的敌方重招无论多远都算够得着本人（`ULDHumanoidVisualComponent::LocksLocalObserver` 读与世界层相同的 `IncomingLocks`），蓄力不静音并触发 Tier 0。未实机试听。
- **技能声音按施法的公开组合分层**（`LDAudioFeel::VoiceOf`）：投送层 + 主元素层 + 一个模块层；模块到释放时刻才公开，所有人听到的层相同。不按牌或技能 id 做声音。
- **背景音乐**：菜单与房间共用一首，休息与终局各一首；每个计时野外段从农场曲池选一首，所有客户端相同、同局不重复；每阶段只循环一首，结算不放。
  有预定结束时刻的阶段（野外段、休息的返场倒计时、终局）提前淡出，下阶段开始时上一首已静音；中途加入续播。曲目映射、选曲与时钟偏移见[实现](../../Source/Lockdown/Private/Audio/LDMusicSelection.cpp#L17)。
- **Boss 音乐混音（用户批准压低原背景音乐）**：`BossCombat` 是音乐轨的独立距离循环，不进入农场曲池；可听增益从 0 到 1 时，原背景曲增益从 1 线性降到 0.25，不改播放进度。
  停播或离开听觉范围恢复原曲音量；两者均服从主音量与音乐音量设置，不压低战斗音效。
  成品素材增益为 `0.333403`，较最初的 `0.5` 降低约 3.52 dB；按 EBU R128 综合响度对齐五首野外曲的中位数，默认音乐音量 60%、距离不超过 10 m 时约为 -24.4 LUFS（Boss 单轨，不含叠加背景与音效）。
- **环境声**（`LDAudio::SelectAmbience`）：休息、野外段与终局时，听者（本地视角目标）听离它平面距离最近的地名或环境标记（`ALDLayoutPoint::Ambience`）的声床，没有标记时是街道；其他阶段与前端不放。
  四张声床（街道、海边、山地、学校）各一条 64 s 无缝循环，热闹与安静成段交替；换区时 `AmbienceFadeSec` 交叉淡化，从循环里随机位置进入。
- **天气声**（`LDAudio::SelectWeather`）：区域声床在放时，当前野外段的热点（含终局狂潮追加的第二热点）若是天气类（路面结冰放寒潮声床、台风放台风声床），叠一条天气声床，同在环境轨；其他热点和休整没有。天气声床同样是 64 s 无缝循环，从随机位置淡入，热点结束或离开可放阶段时淡出。
- `-LDAudioEventLog` 时每次播放记一行 `LD_AUDIO_EVENT`，用于证据对时。

## 4. 生产流程

1. **分层声音**：`SourceData/Audio/Layered/build_layered_audio.py` 把真实录音层（瞬态 / 主体 / 尾音）对齐起音后混成游戏声音，每个声音 3 个 take；
   程序合成 `SourceData/Audio/Lockdown/synth_demo_audio.py` 只剩比赛事件、已批准的电元素出手与 #86 的占位声（`purpose` 以「占位」开头，待录制的 Foley 与乐句按同名线索替换；同一配方换种子、略升降调得到第 2、3 个 take）。
   按 §1 风格做的声音在 `SourceData/Audio/Style/build_style_audio.py`：物理声音混仓库里的录音层并过同一条后期链，音乐层现场合成；每个 take 单独播种，`--only` 与全量输出逐字节相同。
   输出 48 kHz 单声道 16-bit WAV（LFS）；环境声床是 48 kHz 立体声 Ogg Vorbis，整条按循环构造（频域塑形的噪声、整周期的慢变化、越过结尾的事件绕回开头），首尾天然相接。
   项目所有者提供的成品音效放 `SourceData/Audio/Owner`（`originals` 里写来源而不是生成器），音乐放 `SourceData/Audio/Music`；
   音乐去掉首尾静音（-50 dBFS、10 ms 淡入、尾部 0.25 s 淡出）后存为 Ogg Vorbis，循环没有空档。
2. **登记**：`SourceData/Audio/audio_cues.json`（`packs` 授权、`originals` 生成器与输入哈希或提供来源、`cues`、`skills`、`skill_hits`、`music`）。
3. **响度**：`python Scripts/MeasureDemoAudioLoudness.py --write`；每条声音先对齐到 CC0 素材中位响度再抬高 `SFX_LIFT_DB`（让效果声压得过成品音乐），混音意图写在 `level_db`，不改源文件。音乐不参与响度测量，每首的增益是 `music` 条目的 `volume`（导入写进 SoundWave，压在效果声之下），玩家的音乐音量再乘在上面。
4. **导入**：`Scripts/ImportDemoAudio.ps1 -Mode Import`；校验 `-Mode Validate`。
5. **换一个声音**：新 WAV 放进 `SourceData/Audio`，改 `takes` 与 sha256，跑响度与导入；线索、钩子与混音规则不变，不改代码。
6. **证据**：`Scripts/CaptureFeelSample.ps1` 与 `MakeFeelEvidence.py`；录像只用 `-LDRecordGame=<目录>`（`Probes/LDGameRecorder.h`）抓游戏自己的后台缓冲与主子混音，
   禁止屏幕区域录制或系统回环录音。声音的听感验收只能由人完成，Agent 只能报告时序、波形、频谱与响度。

## 5. 授权

- 只用 CC0、注明署名的 CC BY 4.0 或项目原创。本仓库公开：第三方原始音频只有在授权允许公开再分发时才进 `SourceData/Audio`；
  只允许“用于成品游戏”的素材（如 Sonniss GDC 包）不能以源文件或 `.uasset` 提交。注明 AI 生成或未写授权的包不用。
- Fab “Free Modular Magic SFX” 是 CC BY 4.0，只提交用到的 WAV 层；原包在忽略的 `Content/FreeModularMagicSFX`。
- 篮球手 KB_ 系列动作是项目自有资产；Quaternius 动画为 CC0；Mixamo 片段（Adobe 条款不允许进公开仓库）只放本机，规则见[第三方素材](THIRD_PARTY_ASSETS.md)。

## 6. 动画

- 技能动作按投送分族（`LDActionMotion::FamilyOf`）并有投送专属片段（`OwnMotionOf`）；出手帧对齐权威出手，移动中只驱动上身。
- 本人长按技能瞄准（世界预览已显示、无动作时）上身在 0.06 s 内缓入 Paragon 瞄准预备循环（上身权重 0.88，`LDActionMotion::ParagonAimClipOf`：地面技能用 Gideon `Cosmic_Rift_Targeting`，
  其余用 Dekker `Ability_Q_V2_Targeting_Loop`），运球的跑动层同时让位；显示的身体转向鼠标瞄准方向（只动表现、胶囊朝向与规则不变，跑动中最多扭 70°），松键或出手即退出；
  施法动作优先用 Paragon 片段（`ParagonMotionOf`：锁定用 Crunch `Ability_GutPunch`，方向与地面用 Dekker `Ability_Q_V2`，
  自施用 Crunch `Cast`），没有时退回 `OwnMotionOf`。动作过了出手点（`bActionReleased`）即欠一段完整后摇：权威动作结束后本地照样播完余势，与篮球离手（`bWasReleased`）分开，
  不加操作锁，新技能、普攻、冲刺或硬控随时接管。Paragon 是 Fab 标准许可，只放本机：`Scripts/ImportParagonAnimations.ps1` 重定向到篮球手骨骼、输出 `/Game/ThirdParty/Fab/_Adapted/Paragon/PG_*`；
  缺失时记一次 `LD_SKILL_MOTION_LOCAL_ONLY` 并保持原动作。瞄准预备只影响本人，施法片段对所有看得见的身体生效。
- Quaternius 片段由 `Scripts/ImportSkillAnimations.py`（无头编辑器）重定向到篮球手骨骼：篮球手根骨骼带放大，重定向后要写回根骨骼并按静止骨盆高度换算骨盆位移，否则腿会弯折。
  加片段即改 `CLIPS` 重跑。
- 本机没有 Mixamo 包时 `ULDBasketballAnimInstance` 回退到动作族，不报错。
