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

## 2. 事件同步（契约）

t = 0 是客户端呈现的权威事件；表现只决定偏移。

| 来源钩子 | 说明 |
| --- | --- |
| 前摇 / 出手 | `ULDHumanoidVisualComponent` 的 `ActionOnset` 与 `ActionImpactSeconds`（权威前摇） |
| 命中 | 受击身体的已结算命中（`SetHitReaction` → `PendingImpacts`）；攻击者确认是本人回执 `LastDealtAtMs`。都由服务器结算，从不预测 |
| 反应 / 击杀 | `SetReaction`；回执击杀标志与公开击杀播报 |
| 冻 / 馊命中、他人冲刺、硬控、野怪 | 冻与馊命中取匹配施法的主元素（`LDAudioFeel::ImpactCue`）；他人冲刺在 `UpdateDash` 起步，本人冲刺仍由回执；定身、眩晕与野怪激怒、回家随公开状态开始，与元素状态同样一次一响；野怪倒地在 `PlayFall` |
| 地面状态 | 新铺下的（`bFresh`）响开始声；离开视野时最后样本剩余不超过 `ExpiryWindowMs` 的算自然消散，响结束声；走出视野的不响 |
| 治疗与护盾 | 世界反馈数字呈现时（`LDWorldFeedback::CueOf`）；他人治疗随延迟姿态在其位置空间化 |
| 升级、开局、胜负、场地流程、野外事件、终局地盘与徽章 | `FLDAudioCueTracker` 采样的本人成长、本人战斗投影（拾取血包或回复球、复活保护结束、技能槽开放、二手贩子回执）与公开数据（`FLDPublicMatchView`、击杀播报里的悬赏），每场首个样本只做基线 |
| 属性档位、构筑页与菜单 | HUD 的档位提示（`LDHUD::MilestoneCue`）、终局提示（`LDHUD::MilestoneNoticeCue`、盾在人在从有到破）、构筑回执（`LDHUD::BuildAppliedCue`）、冷却就绪的闪光、加点飞入、席位离开的 RPC 与界面本地状态 |

- 声音瞬态与 VFX、动作关键帧对齐在一帧内；对不齐的层宁可不播，也不延后。落空从不补造命中。
- 停顿与推镜只是本人表现，不暂停输入、移动或权威时间（`ld.Feel.*`，设置页可调）；受击方从不推镜。
- 他人的声音只来自视野授权的代理，空间化；本人声音 2D。降低战斗特效只减弱推镜与闪光，不去掉命中声。
- 购买、安装、选择的界面声只在回执后播放。
- 界面声每个线索一个 take：它是玩家学会的信号，不轮换素材；会快速重复的（悬停、点击、页签、选牌、安装、入袋、冷却就绪、加点飞入）只做 ±2.5% 的音高抖动（`LDAudio::CuePitchJitters`）。

## 3. 音频系统

- **总线**（`ELDAudioBus`）：`SC_DemoMaster` 下恰好 `SC_DemoMusic`、`SC_DemoSfx`、`SC_DemoUI`，用户音量经 `SMix_DemoUser` 施加；线索名以 `UI` 开头归界面轨（`ULDAudioCatalog::BusOf`）。没有语音轨。
- **设置 API**：`ULDGameInstance::SetAppliedBusVolume` / `GetAppliedBusVolume`，`ULDAudioSubsystem::PlayBusPreview`。
- **播放**（`ULDAudioSubsystem`）：`Play`、`PlayAt`、`PlaySkillRelease`（按 `ELDSkillVoice` 声层）、`Start`（可切断的蓄能）。
  每个声音一个并发组，超出停最旧的，同一声音短时间内重触发合并；高频被动连锁只会顶掉自己。地面循环每种有数量上限，离听者最远的让位。
- **技能声音按施法的公开组合分层**（`LDAudioFeel::VoiceOf`）：投送层 + 主元素层 + 一个模块层；模块到释放时刻才公开，所有人听到的层相同。不按牌或技能 id 做声音。
- `-LDAudioEventLog` 时每次播放记一行 `LD_AUDIO_EVENT`，用于证据对时。

## 4. 生产流程

1. **分层声音**：`SourceData/Audio/Layered/build_layered_audio.py` 把真实录音层（瞬态 / 主体 / 尾音）对齐起音后混成游戏声音，每个声音 3 个 take；
   程序合成 `SourceData/Audio/Lockdown/synth_demo_audio.py` 只剩比赛事件、本人确认层与 #86 的占位声（`purpose` 以「占位」开头，待录制的 Foley 与乐句按同名线索替换；同一配方换种子、略升降调得到第 2、3 个 take）。输出 48 kHz 单声道 16-bit WAV（LFS）。
2. **登记**：`SourceData/Audio/audio_cues.json`（`packs` 授权、`originals` 生成器与输入哈希、`cues`、`skills`、`skill_hits`、`music`）。
3. **响度**：`python Scripts/MeasureDemoAudioLoudness.py --write`；混音意图写在 `level_db`，不改源文件。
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
- Quaternius 片段由 `Scripts/ImportSkillAnimations.py`（无头编辑器）重定向到篮球手骨骼：篮球手根骨骼带放大，重定向后要写回根骨骼并按静止骨盆高度换算骨盆位移，否则腿会弯折。
  加片段即改 `CLIPS` 重跑。
- 本机没有 Mixamo 包时 `ULDBasketballAnimInstance` 回退到动作族，不报错。
