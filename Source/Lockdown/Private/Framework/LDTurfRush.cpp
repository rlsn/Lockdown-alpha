#include "Framework/LDTurfRush.h"
#include "Framework/LDCaptureTypes.h"

static_assert(uint8(ELDTurfLoss::Shot) == uint8(ELDResultWaveLoss::Shot) && uint8(ELDTurfLoss::Pickpocket) == uint8(ELDResultWaveLoss::Pickpocket)
    && uint8(ELDTurfLoss::Left) == uint8(ELDResultWaveLoss::Left), "ELDTurfLoss mirrors ELDResultWaveLoss");
static_assert(uint8(ELDTurfWaveEnd::Delivered) == uint8(ELDResultWaveOutcome::Delivered)
    && uint8(ELDTurfWaveEnd::Expired) == uint8(ELDResultWaveOutcome::Expired), "ELDTurfWaveEnd mirrors ELDResultWaveOutcome");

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

bool FLDTurfGate::Keeps(const FVector& FootCm) const
{
    const double KeepCm = RadiusCm + LDTurfRush::GateKeepCm;
    return FVector2D::DistSquared(FVector2D(FootCm), CentreCm) <= KeepCm * KeepCm;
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
    BeginWave(Row.Serial, Owner, AtMs);
}

void FLDTurfRush::Place(const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out)
{
    if (!bActive) { return; }
    FLDEmblem& Row = Emblems.AddDefaulted_GetRef();
    Row.Serial = ++NextSerial;
    Row.PositionCm = FootCm;
    Row.ExpireAtMs = AtMs + Params.LifeMs;
    Out.Add({ELDTurfEventKind::Minted, FGuid(), Row.Serial, FootCm, AtMs});
    BeginWave(Row.Serial, FGuid(), AtMs);
}

void FLDTurfRush::BeginWave(uint64 Serial, const FGuid& Sprayer, int64 AtMs)
{
    if (Waves.Num() >= MaxRecordedWaves) { Waves.RemoveAt(0); }
    FLDTurfWave& Wave = Waves.AddDefaulted_GetRef();
    Wave.Serial = Serial;
    Wave.Sprayer = Sprayer;
    Wave.LastCarrier = Sprayer;
    Wave.MintedAtMs = AtMs;
}

FLDTurfWave* FLDTurfRush::FindWave(uint64 Serial)
{
    return Waves.FindByPredicate([Serial](const FLDTurfWave& Wave) { return Wave.Serial == Serial; });
}

int64 FLDTurfRush::ReadLeftMs(const FGuid& Contender, int64 AtMs) const
{
    const FLDTurfDelivery* Channel = Deliveries.Find(Contender);
    if (!Channel) { return INDEX_NONE; }
    return Channel->bHeld ? FMath::Max<int64>(0, Params.DeliverMs - Channel->KeptMs) : FMath::Max<int64>(0, Channel->DueAtMs - AtMs);
}

void FLDTurfRush::FreezeWaves(int64 AtMs, TConstArrayView<FGuid> Roster, int32 MaxWaves, TArray<FLDResultWaveSummary>& Out) const
{
    Out.Reset();
    const auto SeatOf = [&Roster](const FGuid& Id)
    {
        const int32 Seat = Id.IsValid() ? Roster.IndexOfByKey(Id) : INDEX_NONE;
        return int8(Seat >= 0 && Seat <= MAX_int8 ? Seat : INDEX_NONE);
    };
    const int32 First = FMath::Max(0, Waves.Num() - FMath::Max(0, MaxWaves));
    for (int32 Index = First; Index < Waves.Num(); ++Index)
    {
        const FLDTurfWave& Wave = Waves[Index];
        FLDResultWaveSummary& Row = Out.AddDefaulted_GetRef();
        Row.Wave = int32(FMath::Min<uint64>(Wave.Serial, uint64(MAX_int32)));
        Row.SprayerSeat = SeatOf(Wave.Sprayer);
        Row.HandChanges = uint8(FMath::Clamp(Wave.HandChanges, 0, int32(MAX_uint8)));
        Row.FirstLoss = ELDResultWaveLoss(uint8(Wave.FirstLoss));
        Row.FirstLoserSeat = Wave.FirstLoss == ELDTurfLoss::None ? int8(INDEX_NONE) : SeatOf(Wave.FirstLoser);
        Row.LastLoss = ELDResultWaveLoss(uint8(Wave.LastLoss));
        Row.LastLoserSeat = Wave.LastLoss == ELDTurfLoss::None ? int8(INDEX_NONE) : SeatOf(Wave.LastLoser);
        Row.Outcome = ELDResultWaveOutcome(uint8(Wave.End));
        Row.MintedAtMs = Wave.MintedAtMs;
        int64 ShortMs = Wave.ShortMs;
        if (Wave.End == ELDTurfWaveEnd::Unfinished)
        {
            // Still out: whoever carries it now, and what he still lacks if he reads at a gate.
            const FLDEmblem* Emblem = Emblems.FindByPredicate([&Wave](const FLDEmblem& Each) { return Each.Serial == Wave.Serial; });
            const FGuid Carrier = Emblem ? Emblem->Carrier : FGuid();
            Row.OutcomeSeat = SeatOf(Carrier);
            ShortMs = Carrier.IsValid() ? ReadLeftMs(Carrier, AtMs) : int64(INDEX_NONE);
        }
        else
        {
            Row.OutcomeSeat = SeatOf(Wave.Finisher);
            Row.OutcomeAtMs = Wave.EndedAtMs;
        }
        Row.ShortMs = Wave.End == ELDTurfWaveEnd::Delivered || ShortMs < 0 ? int32(INDEX_NONE) : int32(FMath::Min<int64>(ShortMs, MAX_int32));
    }
}

bool FLDCarrierLocator::Due(int64 LastAtMs, int64 AtMs, bool bChanged) const
{
    switch (Rule)
    {
    case ELDCarrierLocate::SonarPulse: return bChanged || AtMs >= LastAtMs + FMath::Max<int64>(1, PulseMs);
    case ELDCarrierLocate::LiveMarker:
    default: return bChanged || AtMs >= LastAtMs + LDTurfRush::MarkerRefreshMs;
    }
}

FLDCarrierLocator FLDCarrierLocator::Sonar(int64 InPulseMs, int64 InDelayMs, int64 InGhostDelayMs)
{
    FLDCarrierLocator Out;
    Out.Rule = ELDCarrierLocate::SonarPulse;
    Out.PulseMs = FMath::Max<int64>(1, InPulseMs);
    Out.DelayMs = FMath::Max<int64>(0, InDelayMs);
    Out.GhostDelayMs = FMath::Max<int64>(0, InGhostDelayMs);
    return Out;
}

int64 FLDCarrierLocator::TrailMs() const
{
    return Rule == ELDCarrierLocate::SonarPulse ? FMath::Max(DelayMs, GhostDelayMs) : GhostDelayMs;
}

FVector FLDCarrierLocator::Marker(const LDTurfRush::FCarrierTrail* Trail, const FVector& LiveFootCm, bool bGhost, int64 AtMs) const
{
    switch (Rule)
    {
    case ELDCarrierLocate::SonarPulse: return LDTurfRush::FootAgo(Trail, AtMs, bGhost ? GhostDelayMs : DelayMs, LiveFootCm);
    case ELDCarrierLocate::LiveMarker:
    default: return LDTurfRush::MarkerFoot(Trail, LiveFootCm, bGhost);
    }
}

void LDTurfRush::StepPads(TConstArrayView<FVector> Pads, double RadiusCm, TConstArrayView<TPair<FGuid, FVector>> Feet,
    TMap<FGuid, int32>& InOutOnPad, TArray<TPair<FGuid, int32>>& Entered)
{
    Entered.Reset();
    TMap<FGuid, int32> OnPad;
    for (const TPair<FGuid, FVector>& Foot : Feet)
    {
        for (int32 Index = 0; Index < Pads.Num(); ++Index)
        {
            if (FVector::DistSquared2D(Foot.Value, Pads[Index]) > RadiusCm * RadiusCm) { continue; }
            OnPad.Add(Foot.Key, Index);
            const int32* Was = InOutOnPad.Find(Foot.Key);
            if (!Was || *Was != Index) { Entered.Emplace(Foot.Key, Index); }
            break;
        }
    }
    InOutOnPad = MoveTemp(OnPad);
}

void LDTurfRush::ThreatenedGates(TConstArrayView<FLDTurfGate> Gates, TConstArrayView<FVector> EmblemsCm,
    TConstArrayView<FName> ReadingGates, double ThreatCm, TArray<FVector2D>& Out)
{
    Out.Reset();
    for (const FLDTurfGate& Gate : Gates)
    {
        bool bThreat = ReadingGates.Contains(Gate.Id);
        for (const FVector& Emblem : EmblemsCm)
        {
            bThreat |= FVector2D::DistSquared(FVector2D(Emblem), Gate.CentreCm) <= ThreatCm * ThreatCm;
        }
        if (bThreat) { Out.Add(Gate.CentreCm); }
    }
}

void LDTurfRush::GuardRespawns(TConstArrayView<FVector> Respawns, TConstArrayView<FVector2D> Threatened, double GuardCm,
    int32 KeepCount, TArray<int32>& Out)
{
    Out.Reset();
    TArray<double> NearestCm;
    NearestCm.Reserve(Respawns.Num());
    for (const FVector& Respawn : Respawns)
    {
        double NearestGateCm = MAX_dbl;
        for (const FVector2D& Gate : Threatened) { NearestGateCm = FMath::Min(NearestGateCm, FVector2D::Distance(FVector2D(Respawn), Gate)); }
        NearestCm.Add(NearestGateCm);
    }
    for (int32 Index = 0; Index < Respawns.Num(); ++Index)
    {
        if (NearestCm[Index] >= GuardCm) { Out.Add(Index); }
    }
    const int32 KeepTotal = FMath::Clamp(KeepCount, 0, Respawns.Num());
    if (Out.Num() >= KeepTotal) { return; }
    // Too few stand clear: the farthest ones stay offered, in route order.
    TArray<int32> FarthestFirst;
    for (int32 Index = 0; Index < Respawns.Num(); ++Index) { FarthestFirst.Add(Index); }
    FarthestFirst.StableSort([&NearestCm](int32 Left, int32 Right) { return NearestCm[Left] > NearestCm[Right]; });
    FarthestFirst.SetNum(KeepTotal);
    FarthestFirst.Sort();
    Out = MoveTemp(FarthestFirst);
}

FVector LDTurfRush::FootAgo(const FCarrierTrail* Trail, int64 AtMs, int64 DelayMs, const FVector& LiveFootCm)
{
    if (DelayMs <= 0 || !Trail || Trail->IsEmpty()) { return LiveFootCm; }
    const int64 Then = AtMs - DelayMs;
    const TPair<int64, FVector>* Best = &(*Trail)[0];
    for (const TPair<int64, FVector>& Sample : *Trail)
    {
        if (Sample.Key > Then) { break; }
        Best = &Sample;
    }
    return Best->Value;
}

bool FLDCarrierPing::Advance(const FLDCarrierLocator& Locator, const FGuid& InCarrier, int64 AtMs, bool bInLive,
    const LDTurfRush::FCarrierTrail* Trail, const FVector& LiveFootCm, bool bGhost, bool& bOutPulsed)
{
    bOutPulsed = false;
    const bool bNewCarry = InCarrier != Carrier;
    const bool bLiveChanged = bInLive != bLive;
    Carrier = InCarrier;
    bLive = bInLive;
    if (!Carrier.IsValid())
    {
        PulseAtMs = NextPulseAtMs = 0;
        return bNewCarry || bLiveChanged;
    }
    const FVector Before = MarkerCm;
    if (bNewCarry || AtMs >= NextPulseAtMs)
    {
        bOutPulsed = true;
        PulseAtMs = AtMs;
        NextPulseAtMs = AtMs + FMath::Max<int64>(1, Locator.Rule == ELDCarrierLocate::SonarPulse ? Locator.PulseMs : LDTurfRush::MarkerRefreshMs);
        MarkerCm = bLive ? LiveFootCm : Locator.Marker(Trail, LiveFootCm, bGhost, AtMs);
        LiveAtMs = AtMs;
    }
    else if (bLive && (bLiveChanged || AtMs >= LiveAtMs + LDTurfRush::MarkerRefreshMs))
    {
        MarkerCm = LiveFootCm;
        LiveAtMs = AtMs;
    }
    return bOutPulsed || bLiveChanged || !MarkerCm.Equals(Before, 1.);
}

void FLDCarrierHeat::Track(const FGuid& InCarrier, uint64 InEmblem, int64 AtMs)
{
    if (InCarrier == Carrier && InEmblem == Emblem) { return; }
    *this = FLDCarrierHeat();
    Carrier = InCarrier;
    Emblem = InEmblem;
    LastAtMs = AtMs;
}

FLDCarrierHeat::EChange FLDCarrierHeat::Step(const FLDCarrierHeatParams& Params, int64 AtMs, double PathCm, bool bHardControlled, double SideLeftCm)
{
    const int64 Dt = FMath::Max<int64>(0, AtMs - LastAtMs);
    LastAtMs = AtMs;
    if (!Carrier.IsValid() || !Params.IsValid()) { return EChange::None; }
    const bool bWas = bOverheated;
    if (PathCm >= 0.)
    {
        LastPathCm = PathCm;
        // At the door, or a walk ProgressCm shorter than the best so far: the watch starts over from here.
        if (PathCm <= Params.GateDistanceCm || BestCm < 0. || PathCm <= BestCm - Params.ProgressCm)
        {
            BestCm = BestCm < 0. ? PathCm : FMath::Min(BestCm, PathCm);
            SideBestCm = SideLeftCm;
            StallMs = 0;
            bOverheated = false;
            return bWas ? EChange::Cooled : EChange::None;
        }
        // On the side route's corridor: ProgressCm farther along it than his best there is progress too.
        if (SideLeftCm >= 0. && SideBestCm >= 0. && SideLeftCm <= SideBestCm - Params.ProgressCm)
        {
            SideBestCm = SideLeftCm;
            StallMs = 0;
            bOverheated = false;
            return bWas ? EChange::Cooled : EChange::None;
        }
        SideBestCm = SideLeftCm < 0. ? -1. : SideBestCm < 0. ? SideLeftCm : SideBestCm;
    }
    if (LastPathCm >= 0. && LastPathCm <= Params.GateDistanceCm) { return EChange::None; }
    if (!bHardControlled) { StallMs += Dt; }
    if (!bOverheated && StallMs >= Params.StallMs && BestCm >= 0.)
    {
        bOverheated = true;
        return EChange::Overheated;
    }
    return EChange::None;
}

bool FLDZoneChannelHolds::Step(uint64 InWave, const FGuid& Carrier, TConstArrayView<FClaim> Claims, int64 AtMs, int64 HoldMs,
    int64 CooldownMs, TArray<FEdge>& Edges)
{
    if (InWave != Wave)
    {
        for (const FHold& Hold : Active) { Edges.Add({EEdge::Ended, Hold, AtMs}); }
        Active.Reset();
        CooldownUntilMs.Reset();
        UsedMs.Reset();
        Wave = InWave;
    }
    // A hold ends when its zone's time on this carrier runs out, when the zone no longer covers the gate or when its carrier
    // no longer reads there.
    for (int32 Index = Active.Num() - 1; Index >= 0; --Index)
    {
        const FHold& Hold = Active[Index];
        const bool bCovers = Claims.ContainsByPredicate([&Hold](const FClaim& Claim) { return Claim.Holder == Hold.Holder && Claim.Zone == Hold.Zone; });
        if (bCovers && Hold.Carrier == Carrier && Carrier.IsValid() && AtMs < Hold.UntilMs) { continue; }
        UsedMs.FindOrAdd({Hold.Zone, Hold.Carrier}) += FMath::Max<int64>(0, FMath::Min(AtMs, Hold.UntilMs) - Hold.SinceMs);
        Edges.Add({EEdge::Ended, Hold, AtMs});
        Active.RemoveAt(Index);
    }
    if (!Carrier.IsValid() || InWave == 0) { return false; }
    for (const FClaim& Claim : Claims)
    {
        const int64 Left = HoldMs - UsedMs.FindRef({Claim.Zone, Carrier});
        if (!Claim.Holder.IsValid() || Claim.Holder == Carrier || Left <= 0
            || Active.ContainsByPredicate([&Claim](const FHold& Hold) { return Hold.Holder == Claim.Holder; })
            || AtMs < CooldownUntilMs.FindRef(Claim.Holder))
        {
            continue;
        }
        FHold& Hold = Active.Add_GetRef({Claim.Holder, Claim.Zone, Carrier, AtMs, AtMs + Left});
        CooldownUntilMs.Add(Claim.Holder, AtMs + FMath::Max<int64>(0, CooldownMs));
        Edges.Add({EEdge::Started, Hold, AtMs});
    }
    return Active.ContainsByPredicate([&Carrier](const FHold& Hold) { return Hold.Carrier == Carrier; });
}

int64 FLDZoneChannelHolds::NextDueMs() const
{
    int64 Due = MAX_int64;
    for (const FHold& Hold : Active) { Due = FMath::Min(Due, Hold.UntilMs); }
    return Due;
}

bool FLDTurfRush::BurnLife(const FGuid& Contender, int64 ExtraMs, int64 AtMs)
{
    FLDEmblem* Row = FindCarriedMutable(Contender);
    if (!Row) { return false; }
    // 交章读条停表: Step already held the life still over a read that ran through to AtMs; overheat burns none of it.
    const FLDTurfDelivery* Channel = Deliveries.Find(Contender);
    const bool bReading = Channel && !Channel->bLeftGate && Channel->StartedAtMs < AtMs;
    if (ExtraMs > 0 && !bReading) { Row->ExpireAtMs = FMath::Max(AtMs, Row->ExpireAtMs - ExtraMs); }
    return true;
}

void FLDTurfRush::Drop(const FGuid& Contender, const FVector& FootCm, int64 AtMs, TArray<FLDTurfEvent>& Out, ELDTurfLoss Cause)
{
    FLDEmblem* Row = FindCarriedMutable(Contender);
    Deliveries.Remove(Contender);
    if (!Row) { return; }
    Row->Carrier.Invalidate();
    Row->PositionCm = FootCm;
    Out.Add({ELDTurfEventKind::Dropped, Contender, Row->Serial, FootCm, AtMs});
    if (FLDTurfWave* Wave = FindWave(Row->Serial); Wave && Cause != ELDTurfLoss::None)
    {
        if (Wave->FirstLoss == ELDTurfLoss::None)
        {
            Wave->FirstLoss = Cause;
            Wave->FirstLoser = Contender;
        }
        Wave->LastLoss = Cause;
        Wave->LastLoser = Contender;
    }
}

bool FLDTurfRush::Knock(const FGuid& Contender, const FVector& FootCm, int64 AtMs, int64 RegrabMs, TArray<FLDTurfEvent>& Out)
{
    FLDEmblem* Row = FindCarriedMutable(Contender);
    if (!Row) { return false; }
    const uint64 Serial = Row->Serial;
    Drop(Contender, FootCm, AtMs, Out, ELDTurfLoss::Pickpocket);
    for (FLDEmblem& Each : Emblems)
    {
        if (Each.Serial != Serial) { continue; }
        Each.NoPickupUntilMs.Add(Contender, AtMs + FMath::Max<int64>(0, RegrabMs));
    }
    return true;
}

void FLDTurfRush::NoteFoot(const FGuid& Contender, const FVector& FootCm, uint64 PushSerial)
{
    FLDTurfDelivery* Channel = Deliveries.Find(Contender);
    if (!Channel || Channel->bLeftGate) { return; }
    const FLDTurfGate* Gate = Gates.FindByPredicate([Channel](const FLDTurfGate& Each) { return Each.Id == Channel->Gate; });
    Channel->bLeftGate = !Gate || !Channel->KeepsOn(*Gate, FootCm, PushSerial);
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

bool FLDTurfRush::AdvanceDelivery(const FGuid& Contender, int64 AdvanceMs, int64 AtMs)
{
    FLDTurfDelivery* Channel = Deliveries.Find(Contender);
    if (!Channel || Channel->bLeftGate || AdvanceMs <= 0 || !FindCarried(Contender)) { return false; }
    if (Channel->bHeld) { Channel->KeptMs = FMath::Min(Params.DeliverMs, Channel->KeptMs + AdvanceMs); }
    else { Channel->DueAtMs = FMath::Max(AtMs, Channel->DueAtMs - AdvanceMs); }
    return true;
}

bool FLDTurfRush::ReadsOn(const FGuid& Contender, const TArray<FLDTurfBodySample>& Bodies) const
{
    const FLDTurfDelivery* Channel = Deliveries.Find(Contender);
    const FLDTurfBodySample* Reader = Bodies.FindByPredicate([&Contender](const FLDTurfBodySample& Each) { return Each.Contender == Contender; });
    if (!Channel || Channel->bLeftGate || !Reader || !Reader->bAlive) { return false; }
    // His channel's gate still keeps his foot (its rim plus the keep tolerance), as Step's channel rule does.
    const FLDTurfGate* Gate = Gates.FindByPredicate([Channel](const FLDTurfGate& Each) { return Each.Id == Channel->Gate; });
    return Gate && Channel->KeepsOn(*Gate, Reader->FootCm, Reader->PushSerial);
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
    // 交章读条停表: a carrier whose read ran through the time since the last boundary (held by a rival or not) kept his
    // emblem's life still over it; a read that ends now (he left the gate, a stun broke it) lets the rest run on from here.
    const int64 SinceMs = LastStepAtMs < 0 ? 0 : FMath::Max<int64>(0, AtMs - LastStepAtMs);
    LastStepAtMs = AtMs;
    FrozenMs = 0;
    for (FLDEmblem& Row : Emblems)
    {
        if (SinceMs <= 0 || !Row.IsCarried() || !ReadsOn(Row.Carrier, Bodies)) { continue; }
        Row.ExpireAtMs = Row.ExpireAtMs > MAX_int64 - SinceMs ? MAX_int64 : Row.ExpireAtMs + SinceMs;
        FrozenMs = SinceMs;
    }
    // Expiries first: an emblem at the end of its life is gone, carried or not, before anyone picks it up or delivers it
    // at that instant.
    for (int32 Index = Emblems.Num() - 1; Index >= 0; --Index)
    {
        const FLDEmblem& Row = Emblems[Index];
        if (Row.ExpireAtMs > AtMs) { continue; }
        Out.Add({ELDTurfEventKind::Expired, Row.Carrier, Row.Serial, Row.PositionCm, AtMs});
        if (FLDTurfWave* Wave = FindWave(Row.Serial))
        {
            Wave->End = ELDTurfWaveEnd::Expired;
            Wave->Finisher = Row.Carrier;
            Wave->EndedAtMs = AtMs;
            Wave->ShortMs = Row.IsCarried() ? ReadLeftMs(Row.Carrier, AtMs) : int64(INDEX_NONE);
        }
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
        // 换手保底: a new hand on a nearly spent emblem gets PickupFloorMs to run with it, once per contender per emblem.
        if (Params.PickupFloorMs > 0 && Row.ExpireAtMs - AtMs < Params.PickupFloorMs && !Row.FloorTakenBy.Contains(Best->Contender))
        {
            Row.FloorTakenBy.Add(Best->Contender);
            Row.ExpireAtMs = AtMs + Params.PickupFloorMs;
        }
        Out.Add({ELDTurfEventKind::PickedUp, Best->Contender, Row.Serial, Row.PositionCm, AtMs});
        if (FLDTurfWave* Wave = FindWave(Row.Serial))
        {
            if (Wave->LastCarrier.IsValid() && Wave->LastCarrier != Best->Contender) { ++Wave->HandChanges; }
            Wave->LastCarrier = Best->Contender;
        }
    }
    // Delivery channels: a carrier inside a gate starts one; staying through DueAt scores.
    for (const FLDTurfBodySample& Body : Bodies)
    {
        FLDEmblem* Row = FindCarriedMutable(Body.Contender);
        if (!Row) { continue; }
        FLDTurfDelivery* Channel = Deliveries.Find(Body.Contender);
        // A running read stays with its gate while the foot is within the keep tolerance; a new one starts only inside.
        const FLDTurfGate* Kept = Channel && Body.bAlive
            ? Gates.FindByPredicate([Channel, &Body](const FLDTurfGate& Each) { return Each.Id == Channel->Gate && Channel->KeepsOn(Each, Body.FootCm, Body.PushSerial); }) : nullptr;
        const FLDTurfGate* Gate = Kept ? Kept
            : Body.bAlive ? Gates.FindByPredicate([&Body](const FLDTurfGate& Each) { return Each.Contains(Body.FootCm); }) : nullptr;
        if (Channel && (Channel->bLeftGate || !Gate || Gate->Id != Channel->Gate))
        {
            FLDTurfEvent& Broken = Out.Add_GetRef({ELDTurfEventKind::DeliveryBroken, Body.Contender, Row->Serial, Body.FootCm, AtMs});
            Broken.Gate = Channel->Gate;
            Deliveries.Remove(Body.Contender);
            Channel = nullptr;
        }
        if (!Gate) { continue; }
        // Another eligible contender in the same gate holds the channel; it runs on from its kept progress once clear. A
        // rival's 画地为牢 zone over the gate holds it the same way (Phase 2F, decided by FLDZoneChannelHolds).
        const bool bRival = Bodies.ContainsByPredicate([&](const FLDTurfBodySample& Other)
            { return Other.Contender != Body.Contender && Eligible(Other) && Gate->Contains(Other.FootCm); });
        const bool bContested = bRival || Body.bZoneHeld;
        if (!Channel)
        {
            Channel = &Deliveries.Add(Body.Contender, {Gate->Id, AtMs, AtMs + Params.DeliverMs});
            Channel->PushSerial = Body.PushSerial;
            FLDTurfEvent& Started = Out.Add_GetRef({ELDTurfEventKind::DeliveryStarted, Body.Contender, Row->Serial, Body.FootCm, AtMs});
            Started.Gate = Gate->Id;
        }
        Channel->bZoneHeld = bContested && !bRival;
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
        if (FLDTurfWave* Wave = FindWave(Serial))
        {
            Wave->End = ELDTurfWaveEnd::Delivered;
            Wave->Finisher = Body.Contender;
            Wave->EndedAtMs = AtMs;
            Wave->ShortMs = INDEX_NONE;
        }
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
