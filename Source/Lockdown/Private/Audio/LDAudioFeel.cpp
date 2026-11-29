#include "Audio/LDAudioFeel.h"
#include "Audio/LDAudioSubsystem.h"
#include "Character/LDHitFeel.h"
#include "Character/LDCastLook.h"
#include "Combat/LDCombatElements.h"
#include "Components/AudioComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

namespace
{
    ULDAudioSubsystem* AudioOf(const UObject& Context)
    {
        const UWorld* World = Context.GetWorld();
        UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
        return Instance ? Instance->GetSubsystem<ULDAudioSubsystem>() : nullptr;
    }

    void Body(ULDAudioSubsystem& Audio, ELDAudioCue Cue, bool bOwnBody, const FVector& At, float Volume = 1.f, float Pitch = 1.f)
    {
        if (bOwnBody) { Audio.Play(Cue, Volume, Pitch); }
        else { Audio.PlayAt(Cue, At, Volume * LDAudioFeel::OtherGain, Pitch); }
    }
}

float LDAudioFeel::SwingPreRollSeconds(float WindupSeconds)
{
    return FMath::Clamp(.2f * WindupSeconds, 0.f, .04f);
}

void LDAudioFeel::Swing(const UObject& BodyContext, bool bOwnBody, uint8 ComboStep, const FVector& At)
{
    if (ULDAudioSubsystem* Audio = AudioOf(BodyContext))
    {
        // Steps 1 and 2 alternate a little in pitch so a combo reads as two different blows, not one repeated sample.
        const bool bFinisher = ComboStep >= 3;
        Body(*Audio, bFinisher ? ELDAudioCue::SwingFinisher : ELDAudioCue::SwingLight, bOwnBody, At,
            LDHitFeel::Read().SwingVolume, bFinisher ? 1.f : ComboStep == 2 ? .94f : 1.f);
    }
}

UAudioComponent* LDAudioFeel::Charge(const UObject& BodyContext, bool bOwnBody, const FVector& At)
{
    ULDAudioSubsystem* Audio = AudioOf(BodyContext);
    return Audio ? Audio->Start(ELDAudioCue::CastCharge, !bOwnBody, At, bOwnBody ? 1.f : OtherDangerGain) : nullptr;
}

void LDAudioFeel::CutCharge(UAudioComponent* Charge)
{
    if (IsValid(Charge) && Charge->IsPlaying()) { Charge->FadeOut(ChargeCutSeconds, 0.f); }
}

LDAudioFeel::FCastVoice LDAudioFeel::VoiceOf(const FLDObservedCastView& Cast)
{
    // The keyed takes of audio_cues.json (skills, skill_hits) by their recorded number: a self cast the brace (129), a
    // targeted strike the elbow (97), a flight the snark bolt (94), a landing the calculus drop (115); fire the seethe (95),
    // water the hose (126), electric the zap (127), chill the cola (131), rot the takeout (133); the heavy hit the ram's (128).
    FCastVoice Out;
    if (!LDCastLook::IsCast(Cast)) { return Out; }
    switch (LDCastLook::Delivery(Cast))
    {
    case ELDDemoTargetMode::Self: Out.Delivery = 129; break;
    case ELDDemoTargetMode::Unit: Out.Delivery = 97; Out.Hit = 97; break;
    case ELDDemoTargetMode::DirectionProjectile: Out.Delivery = 94; Out.Hit = 94; break;
    case ELDDemoTargetMode::GroundPoint: Out.Delivery = 115; Out.Hit = 115; break;
    default: break;
    }
    switch (LDCastLook::MainElement(Cast.Elements))
    {
    case ELDDemoElement::Fire: Out.Element = 95; break;
    case ELDDemoElement::Water: Out.Element = 126; break;
    case ELDDemoElement::Electric: Out.Element = 127; break;
    case ELDDemoElement::Chill: Out.Element = 131; break;
    case ELDDemoElement::Rot: Out.Element = 133; break;
    default: break;
    }
    if (LDCastLook::TierOf(Cast) == LDCastLook::ETier::Heavy) { Out.Hit = 128; }
    if (LDCastLook::TierOf(Cast) == LDCastLook::ETier::None) { Out.Hit = 0; }
    return Out;
}

void LDAudioFeel::Release(const UObject& BodyContext, bool bOwnBody, const FLDObservedCastView& Cast, const FVector& At)
{
    ULDAudioSubsystem* Audio = AudioOf(BodyContext);
    if (!Audio) { return; }
    const FCastVoice Voice = VoiceOf(Cast);
    const float Gain = bOwnBody ? 1.f : OtherDangerGain;
    Audio->PlaySkillRelease(Voice.Delivery, !bOwnBody, At, Gain);
    if (Voice.Element != 0 && Audio->HasOwnSkillRelease(Voice.Element)) { Audio->PlaySkillRelease(Voice.Element, !bOwnBody, At, .6f * Gain); }
}

void LDAudioFeel::Impact(const UObject& BodyContext, ELDObservedHitLook Look, uint8 HitFlags, bool bFinisher, const FLDObservedCastView& Cast,
    const FVector& At)
{
    ULDAudioSubsystem* Audio = AudioOf(BodyContext);
    if (!Audio) { return; }
    // A plain hit of a cast plays the hit of its weight; outcome hits (parried, shield) keep their outcome sound, and an
    // element's hit keeps its family cue.
    const bool bOutcome = (HitFlags & (LDObservation::Parried | LDObservation::ShieldBroken | LDObservation::ShieldAbsorbed)) != 0;
    const uint8 Hit = Look == ELDObservedHitLook::None || Look == ELDObservedHitLook::Magic ? VoiceOf(Cast).Hit : 0;
    if (Hit != 0 && !bOutcome && Audio->PlaySkillHit(Hit, At, OtherGain * ((HitFlags & LDObservation::Critical) ? 1.25f : 1.f))) { return; }
    const ELDAudioCue Cue = (HitFlags & LDObservation::Parried) ? ELDAudioCue::SelfParry
        : (HitFlags & LDObservation::ShieldBroken) ? ELDAudioCue::SelfShieldBreak
        : (HitFlags & LDObservation::ShieldAbsorbed) ? ELDAudioCue::SelfShieldHit
        : Look == ELDObservedHitLook::Electric ? ELDAudioCue::HitElectric
        : Look == ELDObservedHitLook::Fire ? ELDAudioCue::HitFire
        : Look == ELDObservedHitLook::Water ? ELDAudioCue::HitWater
        : Look == ELDObservedHitLook::Magic ? ELDAudioCue::HitMagic
        : bFinisher ? ELDAudioCue::HitFinisher : ELDAudioCue::HitBasic;
    Audio->PlayAt(Cue, At, OtherGain * ((HitFlags & LDObservation::Critical) ? 1.25f : 1.f));
}

void LDAudioFeel::Reaction(const UObject& BodyContext, bool bOwnBody, uint8 Reaction, const FVector& At)
{
    static constexpr ELDAudioCue Cues[] = {
        ELDAudioCue::None, ELDAudioCue::ReactionFog, ELDAudioCue::ReactionConduct, ELDAudioCue::ReactionOverload, ELDAudioCue::ReactionMelt,
        ELDAudioCue::ReactionMethane, ELDAudioCue::None, ELDAudioCue::ReactionFreeze, ELDAudioCue::ReactionFerment, ELDAudioCue::None,
        ELDAudioCue::ReactionShatter, ELDAudioCue::ReactionCorrode, ELDAudioCue::None, ELDAudioCue::ReactionFrostbite };
    static_assert(UE_ARRAY_COUNT(Cues) == LDCombatReactionCount, "Every reaction number needs its cue or a hole.");
    if (Reaction >= LDCombatReactionCount || Cues[Reaction] == ELDAudioCue::None) { return; }
    if (ULDAudioSubsystem* Audio = AudioOf(BodyContext)) { Body(*Audio, Cues[Reaction], bOwnBody, At, bOwnBody ? 1.f : OtherDangerGain / OtherGain); }
}

void LDAudioFeel::StateOnset(const UObject& BodyContext, bool bOwnBody, int32 Index, const FVector& At)
{
    static constexpr ELDAudioCue Cues[] = { ELDAudioCue::StateBurn, ELDAudioCue::StateWet, ELDAudioCue::StateShock, ELDAudioCue::StateChill, ELDAudioCue::StateRot };
    if (Index < 0 || Index >= int32(UE_ARRAY_COUNT(Cues))) { return; }
    if (ULDAudioSubsystem* Audio = AudioOf(BodyContext)) { Body(*Audio, Cues[Index], bOwnBody, At, bOwnBody ? 1.f : OtherStateGain / OtherGain); }
}

void LDAudioFeel::Fall(const UObject& BodyContext, const FVector& At)
{
    // A knockout is a high-value event for everyone who sees it, so it plays at the threat level, not as a plain blow.
    if (ULDAudioSubsystem* Audio = AudioOf(BodyContext)) { Audio->PlayAt(ELDAudioCue::BodyFall, At, OtherDangerGain); }
}

void LDAudioFeel::Confirm(const UObject& Context, uint8 HitFlags, float Volume)
{
    ULDAudioSubsystem* Audio = AudioOf(Context);
    if (!Audio) { return; }
    // The impact body under every own landed hit; its accent names the tier (an ordinary hit, a critical hit, a kill).
    Audio->Play(ELDAudioCue::SelfDealtImpact, Volume);
    switch (LDHitFeel::TierOf(HitFlags))
    {
    case LDHitFeel::ETier::Kill: Audio->Play(ELDAudioCue::SelfDealtKill, Volume); break;
    case LDHitFeel::ETier::Critical: Audio->Play(ELDAudioCue::SelfDealtCrit, Volume); break;
    case LDHitFeel::ETier::ShieldBreak: Audio->Play(ELDAudioCue::SelfShieldBreak, Volume); break;
    default: Audio->Play(ELDAudioCue::SelfDealtAccent, Volume); break;
    }
}
