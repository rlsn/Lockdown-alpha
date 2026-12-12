#include "Combat/LDCombatCues.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatMechanics.h"

LDCombatCues::FCue LDCombatCues::Select(const FLDCombatCueFacts& Facts, int64 NowMs)
{
    FCue Cast, Attack;
    const auto Offer=[NowMs](FCue& Slot, ELDObservedActionCue Cue, int64 StartedAtMs, int64 ImpactAtMs, int64 EndAtMs)
    {
        if (StartedAtMs<=0 || NowMs<StartedAtMs || NowMs>=EndAtMs) { return; }
        if (Slot.Cue==ELDObservedActionCue::None || StartedAtMs>Slot.AtMs)
        { Slot={Cue,StartedAtMs,ImpactAtMs}; }
    };
    const auto Kind=[&Cast,&Attack](bool bBasic) -> FCue& { return bBasic?Attack:Cast; };
    if (Facts.bActing)
    {
        Offer(Kind(Facts.bActingBasic),Facts.bActingBasic?ELDObservedActionCue::Attack:ELDObservedActionCue::Cast,
            Facts.ActingStartedAtMs,Facts.ActingReleaseAtMs,MAX_int64);
    }
    if (Facts.ReleasedAtMs>0 && Facts.ReleasedAtMs<=MAX_int64-ReleaseHoldMs)
    {
        int64 EndAtMs=Facts.ReleasedAtMs+ReleaseHoldMs;
        if (!Facts.bReleasedBasic) { EndAtMs=FMath::Max(EndAtMs,Facts.DashUntilMs); }
        Offer(Kind(Facts.bReleasedBasic),Facts.bReleasedBasic?ELDObservedActionCue::Attack:ELDObservedActionCue::Cast,
            Facts.ReleasedStartedAtMs,Facts.ReleasedAtMs,EndAtMs);
    }
    return Cast.Cue!=ELDObservedActionCue::None ? Cast : Attack;
}

bool LDCombatCues::CancelReleasedBasic(FLDCombatCueFacts& Facts)
{
    if (!Facts.bReleasedBasic) { return false; }
    Facts.bReleasedBasic=false;
    // A non-basic release with a start would read as a Cast; the release time stays for the audio release watermark.
    Facts.ReleasedStartedAtMs=0;
    Facts.ReleasedComboStep=0;
    return true;
}

void LDCombatCues::PushPeriodicDealt(FLDCombatCueFacts& Facts, const FGuid& HitId)
{
    if (!HitId.IsValid()) { return; }
    if (Facts.PeriodicDealtIds.Num() != PeriodicSlots) { Facts.PeriodicDealtIds.SetNum(PeriodicSlots); }
    Facts.PeriodicDealtIds[int32(Facts.PeriodicDealtSerial % uint32(PeriodicSlots))] = HitId;
    ++Facts.PeriodicDealtSerial;
}

void LDCombatCues::PushPeriodicTaken(FLDCombatCueFacts& Facts, uint32 SourceKey, int64 HPLostP2)
{
    if (HPLostP2 <= 0) { return; }
    if (Facts.PeriodicTakenSources.Num() != PeriodicSlots)
    {
        Facts.PeriodicTakenSources.SetNumZeroed(PeriodicSlots);
        Facts.PeriodicTakenP2.SetNumZeroed(PeriodicSlots);
    }
    const int32 Slot = int32(Facts.PeriodicTakenSerial % uint32(PeriodicSlots));
    Facts.PeriodicTakenSources[Slot] = SourceKey;
    Facts.PeriodicTakenP2[Slot] = int32(FMath::Min<int64>(HPLostP2, MAX_int32));
    ++Facts.PeriodicTakenSerial;
}

uint32 LDCombatCues::PeriodicSourceKey(const FGuid& SourceEntity, const FGuid& VictimIdentity)
{
    const uint32 Key = HashCombine(GetTypeHash(SourceEntity), GetTypeHash(VictimIdentity));
    return Key != 0 ? Key : 1u;
}

bool LDCombatCues::ConfirmsDealt(const FLDCombatHit& Hit, int64 DamageP2)
{
    return DamageP2>0 && !Hit.bPeriodic && !Hit.bBurnTick && !Hit.bStatusSettle && !Hit.bReflect
        && !Hit.bRider;
}

ELDObservedHitLook LDCombatCues::ClassifyHit(const FLDCombatHit& Hit)
{
    if (Hit.BurnStacks>0 || Hit.CardBurnStacks>0) { return ELDObservedHitLook::Fire; }
    if (Hit.CarriesElement(ELDCombatElement::Shock)) { return ELDObservedHitLook::Electric; }
    if (Hit.CarriesElement(ELDCombatElement::Water)) { return ELDObservedHitLook::Water; }
    // By source: an element reaction glows; a basic attack, a skill and every other hit keep the plain look.
    return Hit.ReactionKind!=ELDCombatReaction::None ? ELDObservedHitLook::Magic : ELDObservedHitLook::None;
}

uint8 LDCombatCues::ClassifyImpact(bool bCritical, int64 ShieldBeforeP2, const FLDDamageEvaluation& Damage)
{
    uint8 Flags=0;
    if (bCritical && Damage.DamageP2>0) { Flags|=LDObservation::Critical; }
    if (Damage.ShieldAbsorbedP2>0) { Flags|=LDObservation::ShieldAbsorbed; }
    if (LDCombatMechanics::ShieldBroken(ShieldBeforeP2,Damage.RemainingShieldP2,Damage.ShieldAbsorbedP2))
    { Flags|=LDObservation::ShieldBroken; }
    return Flags;
}

uint8 LDCombatCues::ClassifyDealt(bool bCritical, int64 ShieldBeforeP2, const FLDDamageEvaluation& Damage, bool bLethal)
{
    return ClassifyImpact(bCritical,ShieldBeforeP2,Damage) | (bLethal && Damage.DamageP2>0 ? DealtLethal : 0);
}

int32 LDCombatCues::DealtRank(uint8 DealtFlags)
{
    return (DealtFlags & DealtLethal) ? 3 : (DealtFlags & LDObservation::Critical) ? 2
        : (DealtFlags & LDObservation::ShieldBroken) ? 1 : 0;
}
