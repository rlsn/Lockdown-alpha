#include "Combat/LDCombatPreInput.h"

bool LDCombatPreInput::IsDirectEntry(ELDCombatEntry Entry)
{
    return Entry == ELDCombatEntry::Q || Entry == ELDCombatEntry::W || Entry == ELDCombatEntry::E || Entry == ELDCombatEntry::Dash;
}

bool LDCombatPreInput::ServerHolds(ELDCombatEntry Entry, bool bOwnAbilityWindup, int64 ReleaseAtMs, int64 NowMs)
{
    return IsDirectEntry(Entry) && bOwnAbilityWindup && ReleaseAtMs >= NowMs && ReleaseAtMs - NowMs <= HoldWindowMs;
}

bool LDCombatPreInput::FiresOnPress(ELDCombatEntry Entry)
{
    return Entry == ELDCombatEntry::Dash;
}

bool LDCombatPreInput::IsWindingUp(const FLDCombatOwnerView& View, int64 NowMs)
{
    if (!View.bHasBody || View.ActionPhase != ELDCombatPhase::Accepted || !IsDirectEntry(View.ActionEntry)) { return false; }
    return NowMs <= 0 || NowMs < View.ActionReleaseAtMs;
}

bool LDCombatPreInput::DashCancelsWindup(ELDCombatEntry Pressed, bool bAbilityWindup, ELDCombatEntry WindingEntry, int64 ReleaseAtMs,
    int64 NowMs)
{
    return Pressed == ELDCombatEntry::Dash && bAbilityWindup && WindingEntry != ELDCombatEntry::Dash && IsDirectEntry(WindingEntry)
        && NowMs < ReleaseAtMs;
}

void LDCombatPreInput::EnqueueFIFO(TArray<FPendingCombatIntent>& Queue, FPendingCombatIntent&& Intent,
    TOptional<FPendingCombatIntent>& OutEvicted)
{
    OutEvicted.Reset();
    int32 InsertIndex = Queue.Num();
    if (Intent.Action.DirectSequence != 0)
    {
        while (InsertIndex > 0 && Queue[InsertIndex - 1].Action.DirectSequence != 0
            && Queue[InsertIndex - 1].Action.DirectSequence > Intent.Action.DirectSequence)
        {
            --InsertIndex;
        }
    }
    Queue.Insert(MoveTemp(Intent), InsertIndex);
    if (Queue.Num() > MaxBufferedSteps)
    {
        OutEvicted = MoveTemp(Queue[0]);
        Queue.RemoveAt(0);
    }
}

bool LDCombatPreInput::ShouldClearForHardControl(int64 ControlExpiresAtMs, int64 WindupReleaseAtMs)
{
    return ControlExpiresAtMs > WindupReleaseAtMs && ControlExpiresAtMs - WindupReleaseAtMs > HoldWindowMs;
}

bool LDCombatPreInput::FlushWaitsForWalk(bool bHeadBehindWalk, bool bWalkInFlight)
{
    return bHeadBehindWalk && bWalkInFlight;
}

bool LDCombatPreInput::HoldsForTail(int64 CooldownLeftMs, int64 ControlLeftMs, int64 CooldownTailMs, int64 ControlTailMs)
{
    const int64 Cooldown=FMath::Max<int64>(CooldownLeftMs,0), Control=FMath::Max<int64>(ControlLeftMs,0);
    return (Cooldown>0 || Control>0) && Cooldown<=FMath::Max<int64>(CooldownTailMs,0) && Control<=FMath::Max<int64>(ControlTailMs,0);
}

int64 LDCombatPreInput::ChargeLeftMs(int64 ReadyAtMs, int64 NowMs, int32 Charges, int64 ChargeMs)
{
    if (ReadyAtMs<=NowMs) { return 0; }
    const int32 Full=FMath::Max(Charges,1);
    if (Full==1 || ChargeMs<=0) { return ReadyAtMs-NowMs; }
    // A charge is back once no more than Full - 1 recoveries are still running.
    return FMath::Max<int64>(0,ReadyAtMs-NowMs-int64(Full-1)*ChargeMs);
}
