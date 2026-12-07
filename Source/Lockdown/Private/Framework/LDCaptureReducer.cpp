#include "Framework/LDCaptureReducer.h"

namespace
{
    constexpr int32 MaxPendingCaptureFacts = 4096;
}

bool FLDCaptureReducer::Begin(int64 OpenAtMs, int64 SprayMs, FString& Error)
{
    Reset();
    if (OpenAtMs < 0 || SprayMs <= 0)
    {
        Error = TEXT("Turf timing requires a nonnegative opening and a positive approved spray duration.");
        return false;
    }
    bActive = true;
    OpenAt = OpenAtMs;
    Spray = SprayMs;
    Error.Reset();
    return true;
}

bool FLDCaptureReducer::ScheduleOpen(int64 AtMs, FString& Error)
{
    if (!bActive || bOpen)
    {
        Error = bActive ? TEXT("The turf is already open.") : TEXT("The spray reducer is not active.");
        return false;
    }
    if (AtMs <= ClosedThrough || AtMs >= OpenAt)
    {
        Error = FString::Printf(TEXT("An opening at %lld ms must follow the closed boundary %lld and precede the current schedule %lld."),
            AtMs, ClosedThrough, OpenAt);
        return false;
    }
    OpenAt = AtMs;
    Error.Reset();
    return true;
}

bool FLDCaptureReducer::ScheduleReopen(int64 AtMs, FString& Error)
{
    if (!bActive || State != ELDCircleState::Closed || ReopenAt != MAX_int64 || AtMs <= ClosedThrough)
    {
        Error = FString::Printf(TEXT("A reopening at %lld ms needs a closed turf without one scheduled, after the closed boundary %lld."),
            AtMs, ClosedThrough);
        return false;
    }
    ReopenAt = AtMs;
    Error.Reset();
    return true;
}

void FLDCaptureReducer::Reset()
{
    *this = FLDCaptureReducer();
}

void FLDCaptureReducer::SetRatchets(const TArray<int64>& InSprayCheckpointsMs)
{
    SprayCheckpointsMs = InSprayCheckpointsMs;
}

void FLDCaptureReducer::UpdateSprayLatch(const FGuid& ContenderId, int64 ProgressMs)
{
    if (!ContenderId.IsValid() || ProgressMs <= 0) { return; }
    for (const int64 Checkpoint : SprayCheckpointsMs)
    {
        if (Checkpoint > 0 && Checkpoint < Spray && ProgressMs >= Checkpoint)
        {
            int64& Stored = SprayLatchedMs.FindOrAdd(ContenderId);
            Stored = FMath::Max(Stored, Checkpoint);
        }
    }
}

ELDLifePhase FLDCaptureReducer::GetReducedPhase(const FGuid& ContenderId) const
{
    const FMember* Member = Reduced.Find(ContenderId);
    return Member ? Member->Phase : ELDLifePhase::Unspawned;
}

int64 FLDCaptureReducer::NextDueMs() const
{
    if (!bActive) { return MAX_int64; }
    if (!bOpen) { return OpenAt; }
    if (State == ELDCircleState::Closed) { return ReopenAt; }
    int64 Due = MAX_int64;
    for (const auto& Pair : Sprays)
    {
        if (Pair.Value.bRunning) { Due = FMath::Min(Due, Pair.Value.SinceMs + Spray); }
    }
    return Due;
}

void FLDCaptureReducer::ReadSprays(TArray<FLDSprayProgress>& Out) const
{
    Out.Reset();
    TArray<TPair<uint64, FGuid>> Order;
    for (const auto& Pair : Sprays)
    {
        const FMember* Member = Reduced.Find(Pair.Key);
        Order.Emplace(Member ? Member->JoinOrdinal : MAX_uint64, Pair.Key);
    }
    Order.Sort([](const TPair<uint64, FGuid>& Left, const TPair<uint64, FGuid>& Right) { return Left.Key < Right.Key; });
    for (const TPair<uint64, FGuid>& Entry : Order)
    {
        const FSpray& Row = Sprays.FindChecked(Entry.Value);
        Out.Add({Entry.Value, Row.bRunning, Row.SinceMs, Row.KeptMs});
    }
}

int64 FLDCaptureReducer::GetProgressMs(const FGuid& ContenderId, int64 AtMs) const
{
    const FSpray* Row = Sprays.Find(ContenderId);
    if (!Row) { return 0; }
    return Row->bRunning ? FMath::Clamp<int64>(AtMs - Row->SinceMs, 0, Spray) : Row->KeptMs;
}

bool FLDCaptureReducer::IsCommittedAliveBody(const FLDCombatBodyRef& Body) const
{
    const FMember* Member = Committed.Find(Body.Victim.EntityId);
    return Member && Member->Phase == ELDLifePhase::Alive && Member->Body == Body;
}

bool FLDCaptureReducer::IsCommittedInside(const FLDCombatBodyRef& Body) const
{
    const FMember* Member = Committed.Find(Body.Victim.EntityId);
    return Member && Member->Phase == ELDLifePhase::Alive && Member->Body == Body && Member->bInside;
}

bool FLDCaptureReducer::IsCommittedMember(const FGuid& ContenderId) const
{
    const FMember* Member = Committed.Find(ContenderId);
    return Member && Member->Phase != ELDLifePhase::Left;
}

bool FLDCaptureReducer::Transition(TMap<FGuid, FMember>& Members, const FLDCaptureEvent& Event,
    bool bTimeOrdered, FString& Error)
{
    const FGuid& Id = Event.Body.Victim.EntityId;
    if (Event.Body.Victim.Kind != ELDVictimKind::Contender || !Id.IsValid())
    {
        Error = TEXT("Spray facts belong to contender bodies only.");
        return false;
    }
    FMember* Member = Members.Find(Id);
    switch (Event.Kind)
    {
    case ELDCaptureEventKind::Joined:
        // #198: the first field life starts at the R0 return with the shared return protection.
        if (Member || !Event.Body.IsValid() || (Event.ProtectedUntilMs != 0 && Event.ProtectedUntilMs <= Event.Time.BucketMs))
        {
            Error = TEXT("A contender joins the spray roster once, with a valid first body and a future or no protection end.");
            return false;
        }
        {
            FMember& Added = Members.Add(Id, {Event.Body, ELDLifePhase::Alive, Event.ProtectedUntilMs != 0, Event.ProtectedUntilMs, Event.bInside});
            Added.JoinOrdinal = Event.Ordinal;
        }
        return true;
    case ELDCaptureEventKind::Respawned:
        if (!Member || Member->Phase != ELDLifePhase::Dead || !Event.Body.IsValid()
            || Event.Body.Victim.Life <= Member->Body.Victim.Life
            || (Event.bUnprotectedTestRespawn ? Event.ProtectedUntilMs != 0 : Event.ProtectedUntilMs <= Event.Time.BucketMs))
        {
            Error = TEXT("Respawn must follow a committed death with a newer life and the required spawn protection.");
            return false;
        }
        {
            const uint64 Join = Member->JoinOrdinal;
            *Member = {Event.Body, ELDLifePhase::Alive, Event.ProtectedUntilMs != 0, Event.ProtectedUntilMs, Event.bInside};
            Member->JoinOrdinal = Join;
        }
        return true;
    case ELDCaptureEventKind::ProtectionEnded:
        if (!Member || Member->Phase != ELDLifePhase::Alive || Member->Body != Event.Body || !Member->bProtected
            || Event.Time.BucketMs > Member->ProtectedUntilMs)
        {
            Error = TEXT("Protection ends once, for the current protected life, no later than its deadline.");
            return false;
        }
        Member->bProtected = false;
        return true;
    case ELDCaptureEventKind::Presence:
    case ELDCaptureEventKind::Interrupted:
    case ELDCaptureEventKind::ZoneHeld:
        if (!Member || Member->Body != Event.Body || Member->Phase != ELDLifePhase::Alive)
        {
            // In real-time order a life may already be retired at an instant that precedes
            // the end of its last accepted motion; its later samples carry no eligibility.
            if (bTimeOrdered && Member && Member->Body.Victim.Life >= Event.Body.Victim.Life) { return true; }
            Error = TEXT("Motion presence, zone holds and interruptions must belong to the current committed living body.");
            return false;
        }
        if (Event.Kind == ELDCaptureEventKind::Presence) { Member->bInside = Event.bInside; }
        else if (Event.Kind == ELDCaptureEventKind::ZoneHeld) { Member->bHeld = Event.bInside; }
        return true;
    case ELDCaptureEventKind::Died:
        if (!Member || Member->Phase != ELDLifePhase::Alive || Member->Body != Event.Body)
        {
            Error = TEXT("A death ends the current committed living body exactly once.");
            return false;
        }
        Member->Phase = ELDLifePhase::Dead;
        Member->bProtected = false;
        Member->bInside = false;
        Member->bHeld = false;
        return true;
    case ELDCaptureEventKind::Left:
        if (!Member || Member->Phase == ELDLifePhase::Left)
        {
            Error = TEXT("Only a present spray contender can leave.");
            return false;
        }
        Member->Phase = ELDLifePhase::Left;
        Member->bProtected = false;
        Member->bInside = false;
        Member->bHeld = false;
        return true;
    default:
        Error = TEXT("Unknown spray fact.");
        return false;
    }
}

bool FLDCaptureReducer::Enqueue(const FLDCaptureEvent& Event, FString& Error)
{
    if (!bActive || Event.Kind == ELDCaptureEventKind::Open)
    {
        Error = TEXT("Spray facts require an active match and cannot schedule the opening.");
        return false;
    }
    if (!FMath::IsFinite(Event.Time.Seconds) || Event.Time.Seconds < 0 || Event.Time.BucketMs < 0
        || Event.Time.BucketMs <= ClosedThrough)
    {
        Error = TEXT("Spray fact is not after the last closed authority boundary.");
        return false;
    }
    if (Pending.Num() >= MaxPendingCaptureFacts || NextOrdinal == MAX_uint64)
    {
        Error = TEXT("Spray fact backlog exhausted; the boundary cannot be completed.");
        return false;
    }
    FLDCaptureEvent Stored = Event;
    Stored.Ordinal = ++NextOrdinal;
    if (!Transition(Committed, Stored, false, Error)) { return false; }
    Pending.Add(MoveTemp(Stored));
    Error.Reset();
    return true;
}

bool FLDCaptureReducer::BumpEpoch(FString& Error)
{
    if (Epoch == MAX_uint64)
    {
        Error = TEXT("Spray epoch exhausted.");
        return false;
    }
    ++Epoch;
    return true;
}

bool FLDCaptureReducer::Evaluate(int64 Now, const FGuid& Interrupted, FString& Error)
{
    if (!bOpen || State == ELDCircleState::Closed) { return true; }
    for (const auto& Pair : Sprays)
    {
        if (Pair.Value.bRunning && Now > Pair.Value.SinceMs + Spray)
        {
            Error = TEXT("The authority driver skipped a spray completion boundary.");
            return false;
        }
    }
    bool bChanged = false;
    for (const auto& Pair : Reduced)
    {
        const FGuid& Id = Pair.Key;
        const FMember& Member = Pair.Value;
        FSpray* Row = Sprays.Find(Id);
        const int64 Current = Row ? (Row->bRunning ? Now - Row->SinceMs : Row->KeptMs) : 0;
        UpdateSprayLatch(Id, Current);
        const int64 Floor = SprayLatchedMs.FindRef(Id);
        const bool bEffective = Member.Phase == ELDLifePhase::Alive && !Member.bProtected && Member.bInside;
        // Leaving, death, departure, protection or a hard control drops the spray to the contender's floor.
        const bool bDrop = Row && (!bEffective || Id == Interrupted);
#if WITH_DEV_AUTOMATION_TESTS
        if (bDrop)
        {
            FLDCaptureDevTally::FHolder& Holder = DevCounts.Holders.FindOrAdd(Id);
            ++Holder.Lost;
            Holder.Interrupted += Id == Interrupted ? 1 : 0;
        }
#endif
        if (!bEffective)
        {
            if (Row)
            {
                Sprays.Remove(Id);
                bChanged = true;
            }
            continue;
        }
        const int64 Start = bDrop || !Row ? Floor : FMath::Max(Current, Floor);
        FSpray Next;
        Next.bRunning = !Member.bHeld;
        Next.SinceMs = Next.bRunning ? Now - Start : 0;
        Next.KeptMs = Next.bRunning ? 0 : Start;
        Next.EnteredAtMs = Row ? Row->EnteredAtMs : Now;
        if (Row && Row->bRunning == Next.bRunning && Row->SinceMs == Next.SinceMs && Row->KeptMs == Next.KeptMs) { continue; }
#if WITH_DEV_AUTOMATION_TESTS
        FLDCaptureDevTally::FHolder& Holder = DevCounts.Holders.FindOrAdd(Id);
        if (Next.bRunning && (!Row || bDrop)) { ++Holder.Attempts; }
        if (!Next.bRunning && (!Row || Row->bRunning)) { ++Holder.Held; }
#endif
        Sprays.Add(Id, Next);
        bChanged = true;
    }
    const ELDCircleState NextState = Sprays.IsEmpty() ? ELDCircleState::Empty : ELDCircleState::Spraying;
    if (!bChanged && NextState == State) { return true; }
    State = NextState;
    return BumpEpoch(Error);
}

bool FLDCaptureReducer::CompleteSpray(const FGuid& Sprayer, int64 At, FString& Error)
{
    uint32& Count = CompletedSprays.FindOrAdd(Sprayer);
    if (Count == MAX_uint32)
    {
        Error = TEXT("Completed spray contribution overflowed.");
        return false;
    }
    if (!BumpEpoch(Error)) { return false; }
    ++Count;
#if WITH_DEV_AUTOMATION_TESTS
    ++DevCounts.Sprays;
    ++DevCounts.Holders.FindOrAdd(Sprayer).Sprays;
#endif
    Mints.Add({Sprayer, At});
    // The wave is won: every spray and floor clears and the turf waits for the authority to reopen it.
    Sprays.Reset();
    SprayLatchedMs.Reset();
    State = ELDCircleState::Closed;
    ReopenAt = MAX_int64;
    return true;
}

bool FLDCaptureReducer::Reopen(FString& Error)
{
    const int64 At = ReopenAt;
    if (!BumpEpoch(Error)) { return false; }
    ReopenAt = MAX_int64;
    State = ELDCircleState::Empty;
    return Evaluate(At, FGuid(), Error);
}

bool FLDCaptureReducer::Advance(int64 Limit, bool bInclusive, FString& Error)
{
    const auto Due = [Limit, bInclusive](int64 At) { return At < Limit || (bInclusive && At == Limit); };
    for (;;)
    {
        if (!bOpen) { return true; }
        if (State == ELDCircleState::Closed)
        {
            if (ReopenAt == MAX_int64 || !Due(ReopenAt)) { return true; }
            if (!Reopen(Error)) { return false; }
            continue;
        }
        // The earliest full spray wins; at the same instant the one who entered the ring first does, then the earlier joiner.
        FGuid Sprayer;
        int64 At = MAX_int64, Entered = MAX_int64;
        uint64 Join = MAX_uint64;
        for (const auto& Pair : Sprays)
        {
            if (!Pair.Value.bRunning) { continue; }
            const int64 RowDue = Pair.Value.SinceMs + Spray;
            const FMember* Member = Reduced.Find(Pair.Key);
            const uint64 RowJoin = Member ? Member->JoinOrdinal : MAX_uint64;
            if (RowDue < At || (RowDue == At && (Pair.Value.EnteredAtMs < Entered
                || (Pair.Value.EnteredAtMs == Entered && RowJoin < Join))))
            {
                Sprayer = Pair.Key;
                At = RowDue;
                Entered = Pair.Value.EnteredAtMs;
                Join = RowJoin;
            }
        }
        if (!Sprayer.IsValid() || !Due(At)) { return true; }
        if (!CompleteSpray(Sprayer, At, Error)) { return false; }
    }
}

void FLDCaptureReducer::TakeOver(const FLDCaptureEvent& Event)
{
    const FGuid& Victim = Event.Body.Victim.EntityId;
    const FMember* Member = Reduced.Find(Victim);
    const FSpray* Row = Sprays.Find(Victim);
    if (!bOpen || State == ELDCircleState::Closed || !Event.Killer.IsValid() || Event.Killer == Victim || !Member
        || Member->Phase != ELDLifePhase::Alive || !Row)
    {
        return;
    }
    // A killed sprayer's unfinished spray passes in part to the killer (APP_SPEC §2.2 接盘).
    const int64 Now = Event.Time.BucketMs;
    const int64 Progress = FMath::Max(SprayLatchedMs.FindRef(Victim), Row->bRunning ? Now - Row->SinceMs : Row->KeptMs);
    const int64 Credit = FMath::Min(Spray - 1,
        Progress / 10000 * Event.TakeoverBp + Progress % 10000 * Event.TakeoverBp / 10000);
    if (Credit <= 0) { return; }
    int64& Floor = SprayLatchedMs.FindOrAdd(Event.Killer);
    Floor = FMath::Max(Floor, Credit);
    ++Takeovers.FindOrAdd(Event.Killer);
}

bool FLDCaptureReducer::CloseBoundary(int64 AtMs, FString& Error)
{
    if (!bActive || AtMs <= ClosedThrough)
    {
        Error = TEXT("Spray boundary is inactive, repeated or regressing.");
        return false;
    }
    TArray<FLDCaptureEvent> Batch;
    for (int32 Index = 0; Index < Pending.Num();)
    {
        if (Pending[Index].Time.BucketMs <= AtMs)
        {
            Batch.Add(MoveTemp(Pending[Index]));
            Pending.RemoveAt(Index, EAllowShrinking::No);
        }
        else { ++Index; }
    }
    if (!bOpen && OpenAt <= AtMs)
    {
        FLDCaptureEvent& Open = Batch.AddDefaulted_GetRef();
        Open.Kind = ELDCaptureEventKind::Open;
        Open.Phase = ELDCommitPhase::Session;
        if (!FLDCaptureEventTime::FromMs(OpenAt, Open.Time, Error)) { return false; }
    }
    Batch.StableSort([](const FLDCaptureEvent& Left, const FLDCaptureEvent& Right)
    {
        if (Left.Time.Seconds != Right.Time.Seconds) { return Left.Time.Seconds < Right.Time.Seconds; }
        if (Left.Phase != Right.Phase) { return uint8(Left.Phase) < uint8(Right.Phase); }
        return Left.Ordinal < Right.Ordinal;
    });
    for (const FLDCaptureEvent& Event : Batch)
    {
        // A spray or reopening due before this fact happened at its due instant; facts at that very instant (deaths,
        // departures, controls, exits) are reduced first, so nothing later can rewrite it.
        if (!Advance(Event.Time.BucketMs, false, Error)) { return false; }
        if (Event.Time.Seconds < LastReducedSeconds)
        {
            Error = TEXT("Spray fact regresses before an instant that was already reduced.");
            return false;
        }
        LastReducedSeconds = Event.Time.Seconds;
        FGuid Interrupted;
        if (Event.Kind == ELDCaptureEventKind::Open)
        {
            bOpen = true;
            State = ELDCircleState::Empty;
            if (!BumpEpoch(Error)) { return false; }
        }
        else
        {
            if (Event.Kind == ELDCaptureEventKind::Died && Event.TakeoverBp > 0) { TakeOver(Event); }
            if (!Transition(Reduced, Event, true, Error)) { return false; }
            const FMember* Target = Event.Kind == ELDCaptureEventKind::Interrupted ? Reduced.Find(Event.Body.Victim.EntityId) : nullptr;
            // A retired life's late interruption touches nobody's progress.
            if (Target && Target->Body == Event.Body && Target->Phase == ELDLifePhase::Alive) { Interrupted = Event.Body.Victim.EntityId; }
        }
        if (!Evaluate(Event.Time.BucketMs, Interrupted, Error)) { return false; }
    }
    if (!Advance(AtMs, true, Error)) { return false; }
    for (const auto& Pair : Reduced)
    {
        if (Pair.Value.Phase == ELDLifePhase::Alive && Pair.Value.bProtected && Pair.Value.ProtectedUntilMs <= AtMs)
        {
            Error = TEXT("Protection reached its deadline without a published ProtectionEnded fact.");
            return false;
        }
    }
    ClosedThrough = AtMs;
    Error.Reset();
    return true;
}
