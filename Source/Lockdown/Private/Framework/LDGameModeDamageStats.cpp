#include "Framework/LDGameMode.h"
#include "Core/LDLog.h"

#include "Combat/LDCombatDirector.h"
#include "Combat/LDDamageRecap.h"
#include "Framework/LDPlayerController.h"
#include "Vision/LDVisionDirector.h"

// Damage statistics. The authority only forwards what Combat committed: the recap frozen in a death fact (owner only) and
// the per-source totals of the finished match (the own full list, plus every seat's largest sources for the results
// page). AI contenders receive none; a list above the transport bound is not sent, so the owner shows the statistic as
// unavailable instead of a cut list.
void ALDGameMode::SendDeathRecap(const FLDCommittedDeath& Fact)
{
    ALDPlayerController* Controller = FindContenderController(Fact.Key.Victim.EntityId);
    if (!HasAuthority() || !Controller || Fact.Key.Victim.Kind != ELDVictimKind::Contender) { return; }
    if (Fact.RecapWindowMs <= 0 || Fact.Recap.Num() > LDDamageRecap::MaxLines)
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_DEATH_RECAP_SKIPPED contender=%s life=%u lines=%d window_ms=%lld"),
            *LDLog::Id(Fact.Key.Victim.EntityId), Fact.Key.Victim.Life, Fact.Recap.Num(), Fact.RecapWindowMs);
        return;
    }
    FLDDeathRecapView View;
    View.Match = MatchContext.Generation;
    View.Life = Fact.Key.Victim.Life;
    View.WindowMs = Fact.RecapWindowMs;
    View.Lines = Fact.Recap;
    // The killer is the fatal hit's contender credit (self-inflicted names nobody) or the camp member that landed it.
    if (Fact.CreditOwner.IsValid() && Fact.CreditOwner != Fact.VictimContender) { View.Killer = Fact.CreditOwner; }
    else { View.KillerMonsterId = Fact.KillerMonsterId; }
    View.Assisters = Fact.Assisters;
    View.FatalSource = Fact.FatalSource;
    View.FatalCards = Fact.FatalCards;
    View.FatalRecipe = Fact.FatalCards.IsEmpty() ? NAME_None : Fact.FatalRecipe;
    View.Builds = Fact.RecapBuilds;
    // ST-03 timeline, already bounded by LDDamageRecap::Timeline (MaxHits, MaxControls).
    View.MaxHealthP2 = Fact.RecapMaxHealthP2;
    View.Hits = Fact.RecapHits;
    View.Controls = Fact.RecapControls;
    int64 TotalP2 = 0, HealthLostP2 = 0, ShieldBrokenP2 = 0;
    for (const FLDDamageLine& Line : View.Lines)
    {
        TotalP2 += Line.DamageP2;
        HealthLostP2 += FMath::Max<int64>(Line.HealthLostP2, 0);
        ShieldBrokenP2 += FMath::Max<int64>(Line.ShieldBrokenP2, 0);
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_DEATH_RECAP generation=%u contender=%s life=%u window_ms=%lld lines=%d damage_p2=%lld hits=%d controls=%d health_lost_p2=%lld shield_broken_p2=%lld"),
        View.Match, *LDLog::Id(Fact.Key.Victim.EntityId), View.Life, View.WindowMs, View.Lines.Num(), TotalP2, View.Hits.Num(), View.Controls.Num(),
        HealthLostP2, ShieldBrokenP2);
    Controller->ClientDeathRecap(View);
}

ELDReactionAssistDelivery ALDGameMode::SendReactionAssist(const FGuid& Setter, const FLDCombatBodyRef& ConsumedBody,
    const FLDCombatBodyRef& TriggerBody, const FLDReactionAssistView& View, FLDReactionAssistView& Sent, FString& Error)
{
    Sent = FLDReactionAssistView();
    Error.Reset();
    ALDPlayerController* Controller = FindContenderController(Setter);
    if (!Controller) { return ELDReactionAssistDelivery::Unavailable; }
    if (!HasAuthority() || !Vision || !Combat || View.Match != MatchContext.Generation)
    {
        Error = TEXT("Reaction prompt requires the current match, Combat and observation authority.");
        return ELDReactionAssistDelivery::AuthorityFault;
    }
    FLDContenderLifeRead Life;
    if (!ReadContenderLife(MatchContext, Setter, Life, Error)) { return ELDReactionAssistDelivery::AuthorityFault; }
    if (Life.Phase != ELDLifePhase::Alive || Life.Life == 0) { return ELDReactionAssistDelivery::Unavailable; }
    const auto CheckSight = [&](const FLDCombatBodyRef& Body)
    {
        FGuid Handle;
        uint32 Epoch = 0;
        if (!Body.IsValid() || !Vision->FindObservedHandle(*Controller, Body, Handle, Epoch))
        { return ELDObservedResolve::TargetUnavailable; }
        FLDAuthorityTargetSample Sample;
        const ELDObservedResolve Result = Vision->ResolvePresentedUnit(*Controller, Handle, Epoch, Sample, &Error);
        if (Result == ELDObservedResolve::Resolved && Sample.Target != Body)
        {
            Error = TEXT("The reaction prompt's observed handle resolved to a different body.");
            return ELDObservedResolve::AuthorityFault;
        }
        return Result;
    };
    const ELDObservedResolve TargetSight = CheckSight(ConsumedBody);
    if (TargetSight == ELDObservedResolve::AuthorityFault) { return ELDReactionAssistDelivery::AuthorityFault; }
    if (TargetSight != ELDObservedResolve::Resolved) { Error.Reset(); return ELDReactionAssistDelivery::Unavailable; }
    const ELDObservedResolve TriggerSight = TriggerBody.Victim.Kind == ELDVictimKind::Contender
        && TriggerBody.Victim.EntityId == View.Trigger ? CheckSight(TriggerBody) : ELDObservedResolve::TargetUnavailable;
    if (TriggerSight == ELDObservedResolve::AuthorityFault) { return ELDReactionAssistDelivery::AuthorityFault; }
    Sent = View;
    Sent.Life = Life.Life;
    if (TriggerSight != ELDObservedResolve::Resolved) { Sent.Trigger.Invalidate(); }
    Error.Reset();
    Controller->ClientReactionAssist(Sent);
    return ELDReactionAssistDelivery::Sent;
}

void ALDGameMode::SendBuildStats()
{
    if (!HasAuthority() || !Combat) { return; }
    for (const auto& Pair : Contenders)
    {
        ALDPlayerController* Controller = Pair.Key.Get();
        const FLDContenderRecord& Contender = Pair.Value;
        if (!Controller || Contender.Kind != ELDContenderKind::Human || Contender.bLeft) { continue; }
        FLDBuildStatsView View;
        View.Match = MatchContext.Generation;
        View.Serial = ++BuildStatsSerial;
        if (!Combat->DamageTotalsOf(Contender.Session, View.Lines) || !Combat->CardTriggersOf(Contender.Session, View.Triggers)
            || View.Lines.Num() > LDDamageRecap::MaxLines)
        {
            UE_LOG(LogLDMatch, Warning, TEXT("LD_BUILD_STATS_SKIPPED generation=%u contender=%s lines=%d"),
                View.Match, *LDLog::Id(Contender.Session), View.Lines.Num());
            continue;
        }
        Controller->ClientBuildStats(View);
    }
}

void ALDGameMode::PublishDamageSummaries()
{
    if (!HasAuthority() || !bResultLocked || !ResultView.ResultId.IsValid() || !Combat) { return; }
    // Spec §6.5: a chain still open at the close (the winning kill's among them) counts for 本局最离谱.
    FString ChainError;
    if (!Combat->FinishOpenChains(GetAuthorityNowMs(), ChainError))
    {
        UE_LOG(LogLDMatch, Error, TEXT("LD_CHAIN_FINISH_FAILED generation=%u %s"), MatchContext.Generation, *ChainError);
    }
    // Every seat of the result, once for all humans: after the match, any seat's breakdown is public on the results page.
    TArray<FLDSeatDamageView> Seats;
    for (const FLDResultRow& Row : ResultView.Rows)
    {
        TArray<FLDDamageLine> Totals;
        if (Combat->DamageTotalsOf(Row.ContenderId, Totals))
        {
            FLDSeatDamageView& Seat = Seats.Add_GetRef(LDDamageRecap::SeatDamage(Row.ContenderId, Totals));
            Combat->SlotDamageOf(Row.ContenderId, Seat);
        }
        else
        {
            FLDSeatDamageView& Missing = Seats.AddDefaulted_GetRef();
            Missing.Contender = Row.ContenderId;
        }
    }
    for (const auto& Pair : Contenders)
    {
        ALDPlayerController* Controller = Pair.Key.Get();
        const FLDContenderRecord& Contender = Pair.Value;
        if (!Controller || Contender.Kind != ELDContenderKind::Human || Contender.bLeft) { continue; }
        FLDDamageSummaryView View;
        View.Match = MatchContext.Generation;
        View.ResultId = ResultView.ResultId;
        View.Seats = Seats;
        if (!Combat->DamageTotalsOf(Contender.Session, View.Lines) || View.Lines.Num() > LDDamageRecap::MaxLines)
        {
            UE_LOG(LogLDMatch, Warning, TEXT("LD_DAMAGE_SUMMARY_SKIPPED generation=%u contender=%s lines=%d"),
                View.Match, *LDLog::Id(Contender.Session), View.Lines.Num());
            continue;
        }
        Combat->ReadResultHighlights(View.Highlights);
        int64 TotalP2 = 0;
        for (const FLDDamageLine& Line : View.Lines) { TotalP2 += Line.DamageP2; }
        UE_LOG(LogLDMatch, Display, TEXT("LD_DAMAGE_SUMMARY generation=%u contender=%s lines=%d damage_p2=%lld"),
            View.Match, *LDLog::Id(Contender.Session), View.Lines.Num(), TotalP2);
        Controller->ClientDamageSummary(View);
    }
}
