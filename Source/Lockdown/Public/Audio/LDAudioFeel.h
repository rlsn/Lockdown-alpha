#pragma once
#include "CoreMinimal.h"
#include "Audio/LDAudioTypes.h"
#include "Vision/LDViewTypes.h"

class UAudioComponent;
class USceneComponent;
class UObject;

// Body sounds on the presentation hooks the body effects already use (AUDIO_AND_FEEL §2 sync table). The caller is the
// body presentation (ULDHumanoidVisualComponent) of the own body or of a sight-authorised proxy, so a sound never reveals
// a body the local player cannot see. The own body plays 2D at full level; another body plays at its location, quieter.
// Presentation only: nothing here reads or changes gameplay state or timing.
namespace LDAudioFeel
{
    // Others' sounds relative to the own body's: blows and states quieter, but what threatens the local player (another's
    // skill windup and release, a reaction) stays near full so a danger is never downgraded just for being someone else's.
    constexpr float OtherGain = .7f;
    constexpr float OtherDangerGain = .9f;
    constexpr float OtherStateGain = .55f;
    // A swing's whoosh starts this long before its release so its peak lands on the release frame; never before 80 % of
    // the windup, so a predicted swing held at 75 % (LDHitFeel::SwingHoldFraction) stays silent until confirmed.
    LOCKDOWN_API float SwingPreRollSeconds(float WindupSeconds);
    // A cast this long or longer charges audibly over its windup.
    constexpr float ChargeMinSeconds = .12f;
    // The charge fades out over this long at the release.
    constexpr float ChargeCutSeconds = .03f;

    // A basic swing at its release (combo step 1-3; 3 is the finisher).
    LOCKDOWN_API void Swing(const UObject& Body, bool bOwnBody, uint8 ComboStep, const FVector& At);
    // The start of a cast windup long enough to charge; the returned sound is cut at the release (null = none plays).
    LOCKDOWN_API UAudioComponent* Charge(const UObject& Body, bool bOwnBody, const FVector& At);
    LOCKDOWN_API void CutCharge(UAudioComponent* Charge);
    // A shield's loop while it shows on a visible body: 2D for the own body, else at OtherGain following Follow. StopLoop
    // fades it out over LoopFadeSeconds (the component then destroys itself).
    constexpr float LoopFadeSeconds = .25f;
    LOCKDOWN_API UAudioComponent* ShieldLoop(const UObject& Body, bool bOwnBody, USceneComponent& Follow);
    LOCKDOWN_API void StopLoop(UAudioComponent* Loop);
    // The recorded skill takes a cast's layers play (the audio catalog's keyed takes, by the number they were recorded under):
    // its delivery's release, its main element's release over it, and the hit of its weight (a heavy cast lands the heavy
    // hit; a strike its delivery's; 0 = none, the look's family cue plays). Module: one public module's existing cue under
    // them (a dash's, a reflect's parry, a shield's), at ModuleGain; ELDAudioCue::None without one. Modules are public only
    // from the release on, so every listener hears the same layers.
    struct FCastVoice
    {
        ELDSkillVoice Delivery = ELDSkillVoice::None;
        ELDSkillVoice Element = ELDSkillVoice::None;
        ELDSkillVoice Hit = ELDSkillVoice::None;
        ELDAudioCue Module = ELDAudioCue::None;
    };
    inline constexpr float ModuleGain = .5f;
    LOCKDOWN_API FCastVoice VoiceOf(const FLDObservedCastView& Cast);
    // A cast released, in layers (VoiceOf): the delivery's release and, quieter over it, its main element's and its module's.
    LOCKDOWN_API void Release(const UObject& Body, bool bOwnBody, const FLDObservedCastView& Cast, const FVector& At);
    // A resolved hit on another visible body (the own body's hurt sounds from the owner tracker): its look, its outcome
    // flags (LDObservation::EHitFlags), whether the strike it belongs to is a combo finisher, and the cast whose visible
    // strike the effects matched it to (empty = none): a plain hit of a cast plays the hit of its weight.
    LOCKDOWN_API void Impact(const UObject& Body, ELDObservedHitLook Look, uint8 HitFlags, bool bFinisher, const FLDObservedCastView& Cast,
        const FVector& At);
    // An element reaction (ELDCombatReaction) on a visible body, at its own time.
    LOCKDOWN_API void Reaction(const UObject& Body, bool bOwnBody, uint8 Reaction, const FVector& At);
    // An element state starting on a visible body: Index in burn, wet, electrified, chilled, rotten order.
    LOCKDOWN_API void StateOnset(const UObject& Body, bool bOwnBody, int32 Index, const FVector& At);
    // Another visible body knocked out, at its fall (the own death sounds from the owner tracker); a camp member's is MobDeath.
    LOCKDOWN_API void Fall(const UObject& Body, const FVector& At, bool bCamp = false);
    // 死亡音效 (2026-12-20 playtest: a death should be loud and clear, a treat for its killer): a contender's fall lays a deep
    // drop (the finisher's thud lowered) under its body fall, both above the danger level. The own kill adds a 2D crunch
    // (the death splat raised) under SelfKill. Existing recordings only, re-pitched (音效不替换).
    inline constexpr float FallGain = 1.15f;
    inline constexpr ELDAudioCue FallDrop = ELDAudioCue::HitFinisher;
    inline constexpr float FallDropPitch = .7f;
    inline constexpr float FallDropGain = .85f;
    inline constexpr ELDAudioCue OwnKillCrunch = ELDAudioCue::DeathSplat;
    inline constexpr float OwnKillCrunchPitch = 1.12f;
    inline constexpr float OwnKillCrunchGain = .8f;
    LOCKDOWN_API void OwnKill(const UObject& Context);
    // A moment of a visible body (another body's dash, a hard control starting, a camp member's aggro or walk home, a
    // visible unit's heal): 2D for the own body, else at the body at OtherGain.
    LOCKDOWN_API void BodyCue(const UObject& Body, bool bOwnBody, ELDAudioCue Cue, const FVector& At);
    // The hit cue of an impact without a skill hit of its own: its outcome, else its look; a magic hit of a chill or rot
    // cast (its matched cast's main element) takes that element's hit.
    LOCKDOWN_API ELDAudioCue ImpactCue(ELDObservedHitLook Look, uint8 HitFlags, bool bFinisher, ELDSkillVoice Element);
    // The owner's confirmation of its own landed hit (the receipt), by tier, at the trims of the effects tab.
    LOCKDOWN_API void Confirm(const UObject& Context, uint8 HitFlags, float Volume);
    // 暴击更爽 (2026-12-20 playtest): the own critical hit's accent plays louder over a short low punch (the finisher's thud
    // raised a little) and a bright crack (the taken critical raised); a critical the player watches is louder too.
    inline constexpr float CritAccentGain = 1.35f;
    inline constexpr ELDAudioCue CritPunch = ELDAudioCue::HitFinisher;
    inline constexpr float CritPunchPitch = 1.08f;
    inline constexpr float CritPunchGain = .7f;
    inline constexpr ELDAudioCue CritCrack = ELDAudioCue::CritTaken;
    inline constexpr float CritCrackPitch = 1.25f;
    inline constexpr float CritCrackGain = .55f;
    inline constexpr float WatchedCritGain = 1.3f;
    // A visible bag or trap going off (the CreationBurst record): a low blast under its main element's hit (Elements in
    // LDObservation::MainElementOf packing). bOwn: the local player's creation (2D).
    LOCKDOWN_API void CreationBurst(const UObject& Context, bool bOwn, uint8 Elements, const FVector& At);
    // A creation cue on a visible record (LDObservation::ECreationCue).
    LOCKDOWN_API void CreationCue(const UObject& Context, bool bOwn, uint8 Cue, const FVector& At);
    // A body event on a visible body (LDObservation::EBodyEvent).
    LOCKDOWN_API void BodyEvent(const UObject& Body, bool bOwnBody, uint8 Event, const FVector& At);
    // P1-D 免控钝铁弹开: a hard control or push turned away (EventResisted) or a hostile hit nullified (EventImmune) on a body
    // the local player sees: a heavy, solid blunt-iron clang off the body, two existing recordings re-pitched (the parry's ring
    // lowered over the finisher's thud lowered). Another body's at OtherDangerGain of the own (a warning to stop spending
    // controls on it). Cues None for any other event, which keeps its own sound in BodyEvent.
    struct FBodyEventVoice
    {
        ELDAudioCue Ring = ELDAudioCue::None;
        float RingPitch = 1.f;
        float RingGain = 0.f;
        ELDAudioCue Thud = ELDAudioCue::None;
        float ThudPitch = 1.f;
        float ThudGain = 0.f;
    };
    inline constexpr ELDAudioCue ImmuneClangRing = ELDAudioCue::SelfParry;
    inline constexpr float ImmuneClangRingPitch = .72f;
    inline constexpr float ImmuneClangRingGain = 1.f;
    inline constexpr ELDAudioCue ImmuneClangThud = ELDAudioCue::HitFinisher;
    inline constexpr float ImmuneClangThudPitch = .8f;
    inline constexpr float ImmuneClangThudGain = .55f;
    LOCKDOWN_API FBodyEventVoice BodyEventVoiceOf(uint8 Event);
    // The marks of a resolved hit on a visible body that sound with it (LDObservation::EHitFlags): a basic attack's blood
    // under its blow, a swap landing, a tape or line catching, and a critical hit unless the player struck it (bMine: the
    // attacker hears its own SelfDealtCrit).
    LOCKDOWN_API void HitMarks(const UObject& Body, bool bOwnBody, uint8 HitFlags, bool bMine, const FVector& At);
    // A visible creation's appear (bEnd false) or natural end: shards bursting, a fire area catching, a bag landing,
    // flyers armed, another's flying object appearing, a thrown object coming to rest. Looks without one stay silent.
    LOCKDOWN_API void CreationEdge(const UObject& Context, bool bOwn, ELDObservedProjectileLook Look, bool bEnd, const FVector& At);
    LOCKDOWN_API ELDAudioCue CreationEdgeCue(bool bOwn, ELDObservedProjectileLook Look, bool bEnd);
    // A directional skill flight's speed look as it appears (LDObservation::FlightTierOf), from existing recordings at another
    // pitch: a fast flight whistles (FlightPass raised), a supersonic one whistles higher and booms (PropBlast lowered); the
    // standard and heavy flights add nothing. Cue None for an empty layer.
    struct FFlightTierVoice
    {
        ELDAudioCue Whistle = ELDAudioCue::None;
        float WhistlePitch = 1.f;
        ELDAudioCue Boom = ELDAudioCue::None;
        float BoomPitch = 1.f;
    };
    LOCKDOWN_API FFlightTierVoice FlightTierVoiceOf(uint8 Tier);
    // The 王牌·E unlock rite's voices (LDHitFeel::AdvanceAceRite), from existing recordings at another pitch: the racked bolt
    // at the unlock (the attack toggle's click, AceBoltPitch) and the low muzzle boom of the first E release (the prop blast,
    // AceMuzzlePitch).
    inline constexpr float AceBoltPitch = .62f;
    inline constexpr float AceMuzzlePitch = .5f;
    LOCKDOWN_API ELDAudioCue AceRiteCue(bool bShot, float& OutPitch);
    LOCKDOWN_API void AceRite(const UObject& Context, bool bShot, const FVector& At);
    // 二阶形态 (Phase 2E, LDCastLook::Evolved): every release of an evolved skill carries a raised shimmer (the gain chime,
    // EvolvedAccentPitch); its first release in a match (LDHitFeel::AdvanceEvolveRite) plays the level-up fanfare raised too.
    inline constexpr ELDAudioCue EvolvedAccentCue = ELDAudioCue::UIGain;
    inline constexpr float EvolvedAccentPitch = 1.25f;
    inline constexpr float EvolvedAccentGain = .45f;
    inline constexpr float EvolveRitePitch = 1.18f;
    LOCKDOWN_API void EvolveRite(const UObject& Context, const FVector& At);
    // Phase 2E action cards (ELDObservedBodyHitFx::Card*): an existing recording re-pitched per look (AUDIO_AND_FEEL): the
    // stance's metal guard (the parry shock raised), the head-on's heavy finisher, the mend's gain chime and its broken shield,
    // the rebound's low thump, the crowd wave's sub-bass finisher, the barrage's rising zap (Step: the shot in its burst) and
    // the marks' light clicks. Kind is the ELDObservedBodyHitFx value; None for a kind without a voice.
    struct FCardFxVoice
    {
        ELDAudioCue Cue = ELDAudioCue::None;
        float Gain = 0.f;
        float Pitch = 1.f;
    };
    LOCKDOWN_API FCardFxVoice CardFxVoiceOf(uint8 Kind, int32 Step = 0);
    LOCKDOWN_API void CardFx(const UObject& Context, uint8 Kind, const FVector& At, int32 Step = 0);
    LOCKDOWN_API void FlightTier(const UObject& Context, bool bOwn, uint8 Tier, const FVector& At);
    // A body pinned on a wall (Phase 2C, ELDWallSurface order), from existing recordings at another pitch: a dull thud (the
    // finisher hit lowered) under the material's accent (concrete: the prop break lowered; a rail: the prop sparks; a creation:
    // a bag landing lowered). Cue None for an empty layer.
    struct FWallPinVoice
    {
        ELDAudioCue Thud = ELDAudioCue::None;
        float ThudPitch = 1.f;
        ELDAudioCue Accent = ELDAudioCue::None;
        float AccentPitch = 1.f;
    };
    LOCKDOWN_API FWallPinVoice WallPinVoiceOf(uint8 Surface);
    LOCKDOWN_API void WallPin(const UObject& Context, bool bOwnBody, uint8 Surface, const FVector& At);
    // A world moment the local player sees (a death burst, a breakable breaking), at its place.
    LOCKDOWN_API void WorldCue(const UObject& Context, ELDAudioCue Cue, const FVector& At, float Gain = OtherDangerGain);
    // P1-A 界外磁吸贴边: an own ground click clamped to the reachable shore or wall foot: a soft damped rub, the command click
    // lowered and quietened (an existing recording re-pitched), 2D for the owner only.
    inline constexpr ELDAudioCue ShoreSnapCue = ELDAudioCue::UIClick;
    inline constexpr float ShoreSnapPitch = .62f;
    inline constexpr float ShoreSnapGain = .35f;
    LOCKDOWN_API void ShoreSnap(const UObject& Context);
    // P1-B 操控零盲区与有声反馈, 2D for the owner only, each an existing recording re-pitched: a right click cancelling a held
    // Q/W/E press (a light quick tick, the command click raised and quietened); a press chambered in the pre-input queue (a very
    // light racked click, the attack toggle raised and quietened); a server refusal of an own slot press (a muffled thud, the
    // reject cue lowered), at most once per FLDAudioCueTracker::RejectRepeatSeconds.
    inline constexpr ELDAudioCue AimCancelCue = ELDAudioCue::UIClick;
    inline constexpr float AimCancelPitch = 1.3f;
    inline constexpr float AimCancelGain = .45f;
    inline constexpr ELDAudioCue PreInputPrimedCue = ELDAudioCue::UIToggleAttack;
    inline constexpr float PreInputPrimedPitch = 1.25f;
    inline constexpr float PreInputPrimedGain = .3f;
    inline constexpr ELDAudioCue RefusalThudCue = ELDAudioCue::UIReject;
    inline constexpr float RefusalThudPitch = .7f;
    inline constexpr float RefusalThudGain = .7f;
    LOCKDOWN_API void AimCancel(const UObject& Context);
    LOCKDOWN_API void PreInputPrimed(const UObject& Context);
    LOCKDOWN_API void RefusalThud(const UObject& Context);

    // P3-C 混战四级混音 (AUDIO_AND_FEEL §混音分级): every sound plays in one tier. Alarm (Tier 0) is what decides a life or the
    // final: the own turf spray frozen (TurfPaused), a delivery read starting, held or broken, the sonar pulse (CarrierPing),
    // the own body hard-controlled or its shield broken, an enemy heavy windup whose danger shape reaches the own body
    // (LDCastLook::DangerNearCm) and the immune clang. It plays on its own voices, is never ducked or lowered, and ducks the
    // Combat (Tier 2: others' swings, hits and skill releases) and Ambient (Tier 3: ground loops and states) noise by
    // AlarmDuckDb for AlarmDuckSeconds; a further alarm inside the window only restarts its release (no deeper duck). Event
    // (Tier 1: the own actions, interface and match events) is never ducked. While CrowdFighters or more bodies fight within
    // CrowdRadiusCm of one another (each body's swing, hit or release in the last CrowdFightSeconds), others' basic attacks
    // and the ground loops lose CrowdBasicDb / CrowdGroundDb (the own body's sounds never do). Provisional values (暂用).
    enum class EMixTier : uint8 { Alarm, Event, Combat, Ambient };
    inline constexpr float AlarmDuckDb = -4.f;
    inline constexpr double AlarmDuckSeconds = .35;
    inline constexpr double CrowdRadiusCm = 800.;
    inline constexpr int32 CrowdFighters = 3;
    inline constexpr double CrowdFightSeconds = 1.5;
    inline constexpr float CrowdBasicDb = -3.f;
    inline constexpr float CrowdGroundDb = -3.f;
    LOCKDOWN_API float DbGain(float Db);
    // The tier of a cue played 2D (the own body, the owner tracker, the interface) or at a place (another visible body or
    // the world). A caller that knows better passes its tier (ULDAudioSubsystem::PlayTier).
    LOCKDOWN_API EMixTier MixTierOf(ELDAudioCue Cue, bool bSpatial);
    // A basic attack's noise (its swings, its plain and finisher hits, the blood under them): what a crowd lowers.
    LOCKDOWN_API bool IsBasicNoise(ELDAudioCue Cue);
    // The alarm's duck window: Trigger at an alarm (true when it starts a new duck, false when it only restarts the release of
    // the one under way), GainAt the duck's gain on Combat and Ambient at Now (1 outside the window).
    class LOCKDOWN_API FAlarmDuck
    {
    public:
        bool Trigger(double NowSeconds);
        bool IsDucking(double NowSeconds) const { return NowSeconds < Until; }
        float GainAt(double NowSeconds) const { return IsDucking(NowSeconds) ? DbGain(AlarmDuckDb) : 1.f; }
        double ReleaseAt() const { return Until; }
    private:
        double Until = -1.e9;
    };
    // The bodies fighting lately (a key per body, its place and when it last swung, hit or was hit).
    class LOCKDOWN_API FCrowdMeter
    {
    public:
        void Note(uint64 Fighter, const FVector& At, double NowSeconds);
        bool IsCrowded(double NowSeconds) const;
        bool HasFighters(double NowSeconds) const;
    private:
        struct FFighter
        {
            uint64 Key = 0;
            FVector2D At = FVector2D::ZeroVector;
            double Seen = 0.;
        };
        TArray<FFighter, TInlineAllocator<16>> Fighters;
    };
    // The mix's gain on one sound of Tier (bBasicNoise: a basic attack's noise; bGroundLoop: a ground state's loop).
    LOCKDOWN_API float MixGain(EMixTier Tier, bool bBasicNoise, bool bGroundLoop, bool bDucked, bool bCrowded);
    // P4 A6: the duckable sounds playing now (Combat and Ambient plays and charges, never an alarm, an Event or a ground loop,
    // which RefreshMix keeps on its own gain). Each keeps its caller's volume (Base) and the mix gain it plays at; when the
    // alarm's duck starts or releases, or the crowd changes, Retune names the sounds whose gain changes with their new
    // volume (Base x MixGain, clamped like a play), so a sound already playing follows the duck, not only new ones.
    class LOCKDOWN_API FLiveMix
    {
    public:
        static bool Tracks(EMixTier Tier) { return Tier == EMixTier::Combat || Tier == EMixTier::Ambient; }
        void Add(uint64 Key, EMixTier Tier, bool bBasicNoise, float BaseVolume, float AppliedGain);
        void Remove(uint64 Key);
        struct FRetune
        {
            uint64 Key = 0;
            float Volume = 1.f;
        };
        void Retune(bool bDucked, bool bCrowded, TArray<FRetune>& Out);
        int32 Num() const { return Entries.Num(); }
        float GainOf(uint64 Key) const;
    private:
        struct FEntry
        {
            uint64 Key = 0;
            EMixTier Tier = EMixTier::Combat;
            bool bBasicNoise = false;
            float Base = 1.f;
            float Gain = 1.f;
        };
        TArray<FEntry> Entries;
    };
}
