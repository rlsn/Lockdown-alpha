#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
#include "Development/LDDemoContentCatalog.h"
#include "Framework/LDLifeAuthority.h"
#include "World/LDAirdrop.h"
#include "Core/LDLog.h"

namespace
{
FName RuneSource(ELDFieldPickupKind Kind)
{
    static const FName Sources[] =
    {
        NAME_None, TEXT("rune_speed"), TEXT("rune_arcane"), TEXT("rune_stealth"), TEXT("rune_shield"), TEXT("rune_damage")
    };
    const uint8 Index = uint8(Kind);
    return Index < UE_ARRAY_COUNT(Sources) ? Sources[Index] : NAME_None;
}
}

bool FLDBodyCombatState::HasRune(ELDFieldPickupKind Kind, int64 NowMs) const
{
    if (Kind == ELDFieldPickupKind::Shield)
    {
        return RuneShieldUntilMs > NowMs && ShieldLive(NowMs);
    }
    const FName Source = RuneSource(Kind);
    return !Source.IsNone() && TimedBonuses.ContainsByPredicate([&](const FLDCombatTimedBonus& Bonus)
        { return Bonus.SourceDefinition == Source && Bonus.ExpiresAtMs > NowMs; });
}

uint8 ALDCombatDirector::ActiveRunes(const FGuid& Entity, int64 NowMs) const
{
    const FLDBodyCombatState* Body = FindEntityBody(Entity);
    if (!Body || Body->bPendingDeath || Body->Resources.HpP2 <= 0) { return 0; }
    uint8 Mask = 0;
    for (uint8 Index = uint8(ELDFieldPickupKind::Speed); Index <= uint8(ELDFieldPickupKind::Damage); ++Index)
    {
        if (Body->HasRune(ELDFieldPickupKind(Index), NowMs)) { Mask |= uint8(1U << Index); }
    }
    // Bit zero distinguishes scouting after a successful attack or cast from active invisibility.
    if (Body->bRuneStealthBroken && (Mask & (1U << uint8(ELDFieldPickupKind::Stealth)))) { Mask |= 1; }
    return Mask;
}

bool ALDCombatDirector::HasRuneSight(const FGuid& Entity) const
{
    const FLDBodyCombatState* Body = FindEntityBody(Entity);
    const ILDLifeAuthority* Mode = Authority();
    return Mode && Body && !Body->bPendingDeath && Body->HasRune(ELDFieldPickupKind::Stealth, Mode->GetAuthorityNowMs());
}

bool ALDCombatDirector::IsRuneHidden(const FLDCombatBodyRef& Target) const
{
    if (Target.Victim.Kind != ELDVictimKind::Contender) { return false; }
    const FLDBodyCombatState* Body = FindBody(Target);
    const ILDLifeAuthority* Mode = Authority();
    if (!Mode || !Body || Body->bPendingDeath) { return false; }
    // 捉迷藏 hides a contender that stood still long enough, the same way the stealth rune does.
    if (Body->bDailyHidden) { return true; }
    return !Body->bRuneStealthBroken && Body->HasRune(ELDFieldPickupKind::Stealth, Mode->GetAuthorityNowMs());
}

void ALDCombatDirector::ApplyArcaneRune(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
    int64 NowMs, FLDCombatActiveTerms& Terms) const
{
    if (Body.HasRune(ELDFieldPickupKind::Arcane, NowMs))
    {
        LDCombatSourceRules::ApplyArcaneDiscount(Source.Kind, Catalog()->Get().Parameters.RuneArcaneCutBp, Terms);
    }
}

void LDCombatSourceRules::ApplyArcaneDiscount(ELDCombatSourceKind Kind, int64 CutBp, FLDCombatActiveTerms& Terms)
{
    const int64 Keep = 10000 - CutBp;
    if (Kind == ELDCombatSourceKind::Innate)
    {
        Terms.CooldownScaleBp = LDAirdrop::ShareP2(Terms.CooldownScaleBp, Keep);
        return;
    }
    if (Kind != ELDCombatSourceKind::Learned) { return; }
    // The remaining share rounds cooldown up to a whole millisecond.
    const int64 Base = Terms.Values.CooldownMs;
    Terms.Values.CooldownMs = Base / 10000 * Keep + (Base % 10000 * Keep + 9999) / 10000;
    if (Terms.HPCostBpPerMomentum <= 0)
    {
        Terms.Values.MomentumCostP2 = LDAirdrop::ShareP2(Terms.Values.MomentumCostP2, Keep);
    }
}

bool ALDCombatDirector::ApplyRune(const FLDCombatBodyRef& Ref, ELDFieldPickupKind Kind,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    ILDLifeAuthority* Mode = Authority();
    const FLDDemoContentSnapshot* Content = Catalog();
    ALDCharacter* Actor = nullptr;
    FLDBodyCombatState* Body = FindBody(Ref, &Actor);
    if (!Mode || Mode->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None
        || !Content || !Body || !Actor || Body->bPendingDeath || Body->Resources.HpP2 <= 0
        || Ref.Victim.Kind != ELDVictimKind::Contender)
    {
        Error = TEXT("A rune claim needs the current Transactions permit and the living claimant.");
        return false;
    }
    const auto& P = Content->Get().Parameters;
    const int64 Now = Permit.GetBoundary().AtMs;
    int64 Duration = 0;
    FLDCombatTimedBonus Bonus;
    Bonus.SourceDefinition = RuneSource(Kind);
    Bonus.EffectId = FGuid::NewGuid();
    switch (Kind)
    {
    case ELDFieldPickupKind::Speed:
        Duration = P.RuneSpeedMs;
        Bonus.Stats.AddDefaulted_GetRef().Stat = ELDDemoBonusStat::MoveSpeedBonusRatio;
        Bonus.Stats.Last().Amount = P.RuneSpeedBonusBp;
        break;
    case ELDFieldPickupKind::Arcane: Duration = P.RuneArcaneMs; break;
    case ELDFieldPickupKind::Stealth: Duration = P.RuneStealthMs; break;
    case ELDFieldPickupKind::Shield: Duration = P.RuneShieldMs; break;
    case ELDFieldPickupKind::Damage:
        Duration = P.RuneDamageMs;
        Bonus.Stats.AddDefaulted_GetRef().Stat = ELDDemoBonusStat::ADFlat;
        Bonus.Stats.Last().Amount = LDAirdrop::ShareP2(P.AD.BaseP2 + (GrowthLevelOf(*Body) - 1) * P.AD.PerLevelP2, P.RuneDamageBaseADBp);
        break;
    default:
        Error = TEXT("Unknown rune kind.");
        return false;
    }
    if (!LDMatchLifecycle::AddDurationMs(Now, Duration, Bonus.ExpiresAtMs, Error)) { return false; }
    if (Kind == ELDFieldPickupKind::Shield)
    {
        // The rune's shield joins the one shield like any other grant.
        if (!GrantShieldTo(*Body, LDAirdrop::ShareP2(Body->Resources.MaxHpP2, P.RuneShieldMaxHPBp),
            Duration, Bonus.EffectId, Body->Victim.EntityId, Now, Error)) { return false; }
        Body->RuneShieldUntilMs = Bonus.ExpiresAtMs;
    }
    else
    {
        const TArray<FLDCombatTimedBonus> Previous = Body->TimedBonuses;
        LDTactical::ApplyTimedBonus(Body->TimedBonuses, Bonus);
        if (!Bonus.Stats.IsEmpty() && !RefreshTemporary(*Body, Actor, Now, Error))
        {
            Body->TimedBonuses = Previous;
            return false;
        }
        if (Kind == ELDFieldPickupKind::Stealth) { Body->bRuneStealthBroken = false; }
    }
    Body->Cues.LastRuneAtMs = Now;
    Body->Cues.LastRuneKind = uint8(Kind);
    ++Body->StateRevision;
    MarkViewChanged(Body->Victim.EntityId);
    Error.Reset();
    return true;
}

bool ALDCombatDirector::ApplyAirdropReward(const FGuid& Contender, const FLDGameplayWritePermit& Permit, bool& bOutApplied,
    FLDAirdropRewardFact& Out, FString& Error)
{
    bOutApplied = false;
    Out = {};
    ILDLifeAuthority* Mode = Authority();
    const FLDDemoContentSnapshot* Content = Catalog();
    if (!Mode || Mode->ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !Content
        || !Contender.IsValid())
    {
        Error = TEXT("An airdrop reward needs the current Transactions permit, approved content and a contender.");
        return false;
    }
    FLDBodyCombatState* Body = nullptr;
    ALDCharacter* Actor = nullptr;
    for (auto& Pair : Bodies)
    {
        if (Pair.Key.IsValid() && Pair.Value.Victim.Kind == ELDVictimKind::Contender && Pair.Value.Victim.EntityId == Contender)
        {
            Body = &Pair.Value;
            Actor = Pair.Key.Get();
            break;
        }
    }
    if (!Body || Body->bPendingDeath || Body->Resources.HpP2 <= 0)
    {
        Error.Reset();
        return true;
    }
    const auto& P = Content->Get().Parameters;
    const int64 NowMs = Permit.GetBoundary().AtMs;
    FLDCombatTimedBonus Bonus;
    Bonus.EffectId = FGuid::NewGuid();
    Bonus.SourceDefinition = FName(TEXT("airdrop_move_speed"));
    FLDDemoStatBonus& Stat = Bonus.Stats.AddDefaulted_GetRef();
    Stat.Stat = ELDDemoBonusStat::MoveSpeedBonusRatio;
    Stat.Amount = P.AirdropMoveSpeedBp;
    if (!LDMatchLifecycle::AddDurationMs(NowMs, P.AirdropMoveSpeedMs, Bonus.ExpiresAtMs, Error)) { return false; }

    Out.HpBeforeP2 = Body->Resources.HpP2;
    Out.MomentumBeforeP2 = Body->Resources.MomentumP2;
    HealBody(*Body, LDAirdrop::ShareP2(Body->Resources.MaxHpP2, P.AirdropHealMaxHPBp));
    GrantMomentum(*Body, P.AirdropMomentumP2, ELDMomentumBook::Other);
    LDTactical::ApplyTimedBonus(Body->TimedBonuses, Bonus);
    if (!RefreshTemporary(*Body, Actor, NowMs, Error)) { return false; }
    ++Body->StateRevision;
    Out.HpAfterP2 = Body->Resources.HpP2;
    Out.MomentumAfterP2 = Body->Resources.MomentumP2;
    Out.MoveSpeedBonusUntilMs = Bonus.ExpiresAtMs;
    bOutApplied = true;
    Error.Reset();
    return true;
}

bool ALDCombatDirector::GrantChaseBoost(const FLDCombatBodyRef& Ref, int64 SpeedBp, int64 DurationMs, int32 SlowWards,
    const FLDGameplayWritePermit& Permit, FString& Error)
{
    ILDLifeAuthority* Mode = Authority();
    if (!Mode || Mode->ValidateWritePermit(Permit, ELDCommitPhase::Capture) != ELDCommitReject::None)
    {
        Error = TEXT("A boost pad lands only with the current Capture permit.");
        return false;
    }
    ALDCharacter* Actor = nullptr;
    FLDBodyCombatState* Body = FindBody(Ref, &Actor);
    if (!Body || !Actor || Body->bPendingDeath || Body->Victim.Kind != ELDVictimKind::Contender || DurationMs <= 0) { Error.Reset(); return true; }
    return ApplyChaseBoost(*Body, *Actor, SpeedBp, DurationMs, SlowWards, Permit.GetBoundary().AtMs, Error);
}

bool ALDCombatDirector::ApplyChaseBoost(FLDBodyCombatState& Target, ALDCharacter& Actor, int64 SpeedBp, int64 DurationMs, int32 SlowWards,
    int64 Now, FString& Error)
{
    FLDBodyCombatState* Body = &Target;
    FLDCombatTimedBonus Bonus;
    Bonus.SourceDefinition = FName(TEXT("final_boost"));
    Bonus.EffectId = FGuid::NewGuid();
    if (SpeedBp > 0)
    {
        FLDDemoStatBonus& Stat = Bonus.Stats.AddDefaulted_GetRef();
        Stat.Stat = ELDDemoBonusStat::MoveSpeedBonusRatio;
        Stat.Amount = SpeedBp;
    }
    if (!LDMatchLifecycle::AddDurationMs(Now, DurationMs, Bonus.ExpiresAtMs, Error)) { return false; }
    const TArray<FLDCombatTimedBonus> Previous = Body->TimedBonuses;
    LDTactical::ApplyTimedBonus(Body->TimedBonuses, Bonus);
    if (!Bonus.Stats.IsEmpty() && !RefreshTemporary(*Body, &Actor, Now, Error))
    {
        Body->TimedBonuses = Previous;
        return false;
    }
    Body->BoostSlowWards = FMath::Max(0, SlowWards);
    Body->BoostWardUntilMs = SlowWards > 0 ? Bonus.ExpiresAtMs : 0;
    ++Body->StateRevision;
    if (FLDCombatEntityRecord* Record = FindRecord(Body->Victim.EntityId)) { ++Record->BoostCount; }
    MarkViewChanged(Body->Victim.EntityId);
    Error.Reset();
    return true;
}
