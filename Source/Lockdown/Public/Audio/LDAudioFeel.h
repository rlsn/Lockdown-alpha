#pragma once
#include "CoreMinimal.h"
#include "Audio/LDAudioTypes.h"
#include "Vision/LDViewTypes.h"

class UAudioComponent;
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
    // A moment of a visible body (another body's dash, a hard control starting, a camp member's aggro or walk home, a
    // visible unit's heal): 2D for the own body, else at the body at OtherGain.
    LOCKDOWN_API void BodyCue(const UObject& Body, bool bOwnBody, ELDAudioCue Cue, const FVector& At);
    // The hit cue of an impact without a skill hit of its own: its outcome, else its look; a magic hit of a chill or rot
    // cast (its matched cast's main element) takes that element's hit.
    LOCKDOWN_API ELDAudioCue ImpactCue(ELDObservedHitLook Look, uint8 HitFlags, bool bFinisher, ELDSkillVoice Element);
    // The owner's confirmation of its own landed hit (the receipt), by tier, at the trims of the effects tab.
    LOCKDOWN_API void Confirm(const UObject& Context, uint8 HitFlags, float Volume);
    // A visible bag or trap going off (the CreationBurst record): a low blast under its main element's hit (Elements in
    // LDObservation::MainElementOf packing). bOwn: the local player's creation (2D).
    LOCKDOWN_API void CreationBurst(const UObject& Context, bool bOwn, uint8 Elements, const FVector& At);
    // A creation cue on a visible record (LDObservation::ECreationCue).
    LOCKDOWN_API void CreationCue(const UObject& Context, bool bOwn, uint8 Cue, const FVector& At);
    // A body event on a visible body (LDObservation::EBodyEvent).
    LOCKDOWN_API void BodyEvent(const UObject& Body, bool bOwnBody, uint8 Event, const FVector& At);
}
