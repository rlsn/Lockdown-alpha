#include "Framework/LDTurfRush.h"

void LDTurfRush::RecordTrail(FCarrierTrail& Trail, int64 AtMs, const FVector& FootCm, int64 GhostMs)
{
    Trail.Emplace(AtMs, FootCm);
    while (Trail.Num() > 1 && Trail[1].Key <= AtMs - GhostMs) { Trail.RemoveAt(0); }
}

FVector LDTurfRush::MarkerFoot(const FCarrierTrail* Trail, const FVector& LiveFootCm, bool bGhost)
{
    return bGhost && Trail && !Trail->IsEmpty() ? (*Trail)[0].Value : LiveFootCm;
}

void LDTurfRush::RecordTrails(FEmblemTrails& Trails, TConstArrayView<FLDEmblem> Emblems, TFunctionRef<FVector(const FGuid&)> FootOf,
    int64 AtMs, int64 GhostMs)
{
    for (auto It = Trails.CreateIterator(); It; ++It)
    {
        const uint64 Serial = It.Key();
        const FLDEmblem* Row = Emblems.FindByPredicate([Serial](const FLDEmblem& Each) { return Each.Serial == Serial; });
        if (!Row || Row->Carrier != It.Value().Carrier) { It.RemoveCurrent(); }
    }
    for (const FLDEmblem& Row : Emblems)
    {
        if (!Row.IsCarried()) { continue; }
        FEmblemTrail& Trail = Trails.FindOrAdd(Row.Serial);
        Trail.Carrier = Row.Carrier;
        RecordTrail(Trail.Feet, AtMs, FootOf(Row.Carrier), GhostMs);
    }
}

bool FLDTurfRush::Begin(const FLDTurfRushParams& InParams, const TArray<FLDTurfGate>& InGates, FString& Error)
{
    Reset();
    if (!InParams.IsValid() || InGates.IsEmpty()
        || InGates.ContainsByPredicate([](const FLDTurfGate& Gate) { return Gate.Id.IsNone() || Gate.RadiusCm <= 0; }))
    {
        Error = TEXT("Turf Rush needs its approved score, delivery, emblem life and pickup terms and at least one delivery gate.");
        return false;
    }
    Params = InParams;
    Gates = InGates;
    bActive = true;
    Error.Reset();
    return true;
}

const FLDEmblem* FLDTurfRush::FindCarried(const FGuid& Contender) const
{
    return Contender.IsValid() ? Emblems.FindByPredicate([&Contender](const FLDEmblem& Row) { return Row.Carrier == Contender; }) : nullptr;
}

FLDEmblem* FLDTurfRush::FindCarriedMutable(const FGuid& Contender)
{
    return Contender.IsValid() ? Emblems.FindByPredicate([&Contender](const FLDEmblem& Row) { return Row.Carrier == Contender; }) : nullptr;
}

void FLDTurfRush::Mint(const FGuid& Owner, const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out)
{
    if (!bActive || !Owner.IsValid()) { return; }
    FLDEmblem& Row = Emblems.AddDefaulted_GetRef();
    Row.Serial = ++NextSerial;
    Row.PositionCm = FootCm;
    Row.Carrier = Owner;
    Row.ExpireAtMs = AtMs + Params.LifeMs;
    Out.Add({ELDTurfEventKind::Minted, Owner, Row.Serial, FootCm, AtMs});
}

void FLDTurfRush::Place(const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out)
{
    if (!bActive) { return; }
    FLDEmblem& Row = Emblems.AddDefaulted_GetRef();
    Row.Serial = ++NextSerial;
    Row.PositionCm = FootCm;
    Row.ExpireAtMs = AtMs + Params.LifeMs;
    Out.Add({ELDTurfEventKind::Minted, FGuid(), Row.Serial, FootCm, AtMs});
}

bool FLDCarrierLocator::Due(int64 LastAtMs, int64 AtMs, bool bChanged) const
{
    switch (Rule)
    {
    case ELDCarrierLocate::LiveMarker:
    default: return bChanged || AtMs >= LastAtMs + LDTurfRush::MarkerRefreshMs;
    }
}

FVector FLDCarrierLocator::Marker(const LDTurfRush::FCarrierTrail* Trail, const FVector& LiveFootCm, bool bGhost) const
{
    switch (Rule)
    {
    case ELDCarrierLocate::LiveMarker:
    default: return LDTurfRush::MarkerFoot(Trail, LiveFootCm, bGhost);
    }
}

void FLDTurfRush::Drop(const FGuid& Contender, const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out)
{
    FLDEmblem* Row = FindCarriedMutable(Contender);
    Deliveries.Remove(Contender);
    if (!Row) { return; }
    Row->Carrier.Invalidate();
    Row->PositionCm = FootCm;
    Out.Add({ELDTurfEventKind::Dropped, Contender, Row->Serial, FootCm, AtMs});
}

bool FLDTurfRush::Knock(const FGuid& Contender, const FVector& FootCm, int64 AtMs, int64 RegrabMs, TArray<FLDTurfEvent>& Out)
{
    FLDEmblem* Row = FindCarriedMutable(Contender);
    if (!Row) { return false; }
    const uint64 Serial = Row->Serial;
    Drop(Contender, FootCm, AtMs, Out);
    for (FLDEmblem& Each : Emblems)
    {
        if (Each.Serial != Serial) { continue; }
        Each.NoPickupUntilMs.Add(Contender, AtMs + FMath::Max<int64>(0, RegrabMs));
    }
    return true;
}

void FLDTurfRush::NoteFoot(const FGuid& Contender, const FVector& FootCm)
{
    FLDTurfDelivery* Channel = Deliveries.Find(Contender);
    if (!Channel || Channel->bLeftGate) { return; }
    const FLDTurfGate* Gate = Gates.FindByPredicate([Channel](const FLDTurfGate& Each) { return Each.Id == Channel->Gate; });
    Channel->bLeftGate = !Gate || !Gate->Contains(FootCm);
}

void FLDTurfRush::Interrupt(const FGuid& Contender, int64 AtMs, TArray<FLDTurfEvent>& Out)
{
    FLDTurfDelivery Channel;
    if (!Deliveries.RemoveAndCopyValue(Contender, Channel)) { return; }
    const FLDEmblem* Row = FindCarried(Contender);
    FLDTurfEvent& Event = Out.Add_GetRef({ELDTurfEventKind::DeliveryBroken, Contender, Row ? Row->Serial : 0,
        FVector::ZeroVector, AtMs});
    Event.Gate = Channel.Gate;
}

bool FLDTurfRush::Step(int64 AtMs, const TArray<FLDTurfBodySample>& Bodies, TArray<FLDTurfEvent>& Out, TArray<FGuid>& Reached,
    FString& Error)
{
    Reached.Reset();
    if (!bActive)
    {
        Error = TEXT("Turf Rush is not active.");
        return false;
    }
    // Expiries first: an emblem at the end of its life is gone, carried or not, before anyone picks it up or delivers it
    // at that instant.
    for (int32 Index = Emblems.Num() - 1; Index >= 0; --Index)
    {
        const FLDEmblem& Row = Emblems[Index];
        if (Row.ExpireAtMs > AtMs) { continue; }
        Out.Add({ELDTurfEventKind::Expired, Row.Carrier, Row.Serial, Row.PositionCm, AtMs});
        if (Row.IsCarried()) { Deliveries.Remove(Row.Carrier); }
        Emblems.RemoveAt(Index);
    }
    const auto Eligible = [](const FLDTurfBodySample& Body) { return Body.Contender.IsValid() && Body.bAlive && !Body.bProtected; };
    // Pickups, oldest drop first: the nearest eligible non-carrier inside the pickup radius, then the lowest seat.
    const double RadiusSq = Params.PickupRadiusCm * Params.PickupRadiusCm;
    for (FLDEmblem& Row : Emblems)
    {
        if (Row.IsCarried()) { continue; }
        const FLDTurfBodySample* Best = nullptr;
        double BestSq = 0;
        for (const FLDTurfBodySample& Body : Bodies)
        {
            const int64* LockedUntil = Row.NoPickupUntilMs.Find(Body.Contender);
            if (!Eligible(Body) || IsCarrying(Body.Contender) || (LockedUntil && AtMs < *LockedUntil)) { continue; }
            const double Sq = FVector2D::DistSquared(FVector2D(Body.FootCm), FVector2D(Row.PositionCm));
            if (Sq > RadiusSq) { continue; }
            if (!Best || Sq < BestSq || (Sq == BestSq && Body.Seat < Best->Seat))
            {
                Best = &Body;
                BestSq = Sq;
            }
        }
        if (!Best) { continue; }
        Row.Carrier = Best->Contender;
        Out.Add({ELDTurfEventKind::PickedUp, Best->Contender, Row.Serial, Row.PositionCm, AtMs});
    }
    // Delivery channels: a carrier inside a gate starts one; staying through DueAt scores.
    for (const FLDTurfBodySample& Body : Bodies)
    {
        FLDEmblem* Row = FindCarriedMutable(Body.Contender);
        if (!Row) { continue; }
        const FLDTurfGate* Gate = Body.bAlive ? Gates.FindByPredicate([&Body](const FLDTurfGate& Each) { return Each.Contains(Body.FootCm); }) : nullptr;
        FLDTurfDelivery* Channel = Deliveries.Find(Body.Contender);
        if (Channel && (Channel->bLeftGate || !Gate || Gate->Id != Channel->Gate))
        {
            FLDTurfEvent& Broken = Out.Add_GetRef({ELDTurfEventKind::DeliveryBroken, Body.Contender, Row->Serial, Body.FootCm, AtMs});
            Broken.Gate = Channel->Gate;
            Deliveries.Remove(Body.Contender);
            Channel = nullptr;
        }
        if (!Gate) { continue; }
        // Another eligible contender in the same gate holds the channel; it runs on from its kept progress once clear.
        const bool bContested = Bodies.ContainsByPredicate([&](const FLDTurfBodySample& Other)
            { return Other.Contender != Body.Contender && Eligible(Other) && Gate->Contains(Other.FootCm); });
        if (!Channel)
        {
            Channel = &Deliveries.Add(Body.Contender, {Gate->Id, AtMs, AtMs + Params.DeliverMs});
            FLDTurfEvent& Started = Out.Add_GetRef({ELDTurfEventKind::DeliveryStarted, Body.Contender, Row->Serial, Body.FootCm, AtMs});
            Started.Gate = Gate->Id;
        }
        if (bContested != Channel->bHeld)
        {
            if (bContested)
            {
                Channel->KeptMs = FMath::Clamp<int64>(Params.DeliverMs - (Channel->DueAtMs - AtMs), 0, Params.DeliverMs);
                Channel->DueAtMs = 0;
            }
            else
            {
                Channel->DueAtMs = AtMs + (Params.DeliverMs - Channel->KeptMs);
                Channel->KeptMs = 0;
            }
            Channel->bHeld = bContested;
            FLDTurfEvent& Changed = Out.Add_GetRef({bContested ? ELDTurfEventKind::DeliveryHeld : ELDTurfEventKind::DeliveryResumed,
                Body.Contender, Row->Serial, Body.FootCm, AtMs});
            Changed.Gate = Gate->Id;
        }
        if (Channel->bHeld || Channel->DueAtMs > AtMs) { continue; }
        FLDTurfScore& Score = Scores.FindOrAdd(Body.Contender);
        if (Score.Score == MAX_int32)
        {
            Error = TEXT("Turf score overflowed.");
            return false;
        }
        ++Score.Score;
        Score.ReachedAtMs = AtMs;
        FLDTurfEvent& Delivered = Out.Add_GetRef({ELDTurfEventKind::Delivered, Body.Contender, Row->Serial, Body.FootCm, AtMs, Score.Score});
        Delivered.Gate = Gate->Id;
        const uint64 Serial = Row->Serial;
        Emblems.RemoveAll([Serial](const FLDEmblem& Each) { return Each.Serial == Serial; });
        Deliveries.Remove(Body.Contender);
        if (Score.Score >= Params.WinScore) { Reached.Add(Body.Contender); }
    }
    Error.Reset();
    return true;
}

namespace
{
    FGuid Best(const TArray<FLDTurfStanding>& Rows, TFunctionRef<int32(const FLDTurfStanding&, const FLDTurfStanding&)> Compare,
        TFunctionRef<bool(const FLDTurfStanding&)> Qualifies)
    {
        const FLDTurfStanding* Top = nullptr;
        bool bTied = false;
        for (const FLDTurfStanding& Row : Rows)
        {
            if (!Row.Contender.IsValid() || !Qualifies(Row)) { continue; }
            const int32 Order = Top ? Compare(Row, *Top) : 1;
            if (Order > 0)
            {
                Top = &Row;
                bTied = false;
            }
            else if (Order == 0) { bTied = true; }
        }
        return Top && !bTied ? Top->Contender : FGuid();
    }
}

int32 FLDTurfRush::TimeoutDecidingCriterion(const TArray<FLDTurfStanding>& Rows, const FGuid& Winner)
{
    const FLDTurfStanding* Top = Rows.FindByPredicate([&Winner](const FLDTurfStanding& Row) { return Row.Contender == Winner; });
    if (!Winner.IsValid() || !Top) { return -1; }
    int32 Criterion = 0;
    for (const FLDTurfStanding& Row : Rows)
    {
        if (&Row == Top || !Row.Contender.IsValid()) { continue; }
        const int32 First = Row.Score != Top->Score ? 0 : Row.ReachedAtMs != Top->ReachedAtMs ? 1 : 2;
        Criterion = FMath::Max(Criterion, First);
    }
    return Criterion;
}

FGuid FLDTurfRush::ResolveTimeout(const TArray<FLDTurfStanding>& Rows)
{
    return Best(Rows, [](const FLDTurfStanding& Left, const FLDTurfStanding& Right)
    {
        if (Left.Score != Right.Score) { return Left.Score > Right.Score ? 1 : -1; }
        if (Left.ReachedAtMs != Right.ReachedAtMs) { return Left.ReachedAtMs < Right.ReachedAtMs ? 1 : -1; }
        if (Left.Sprays != Right.Sprays) { return Left.Sprays > Right.Sprays ? 1 : -1; }
        return 0;
    }, [](const FLDTurfStanding& Row) { return Row.Score > 0; });
}
