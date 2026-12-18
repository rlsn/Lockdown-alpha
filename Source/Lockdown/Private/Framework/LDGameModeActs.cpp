#include "Framework/LDGameMode.h"
#include "Framework/LDFieldRewardEvents.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDMilestones.h"
#include "Development/LDDemoContentCatalog.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "World/LDAirdrop.h"
#include "World/LDFieldEcology.h"
#include "Engine/World.h"

// Phase 2B three acts (APP_SPEC §2.1, CONTENT_AND_BALANCE): the plan the match start draws from the semantic layout and
// complete walks (F1's farthest flag pair, F3's escort dock, the F2 cold-zone locker) and the F3 escort's authority step.
// The rules are pure (World/LDFieldPacing.h, World/LDFieldEscort.h, Framework/LDTurfRush.h); no coordinate is written here.

namespace LDGameModeActsDetail
{
uint64 SeedOf(const FGuid& Match, uint64 Salt)
{
    return LDAirdrop::Mix((uint64(Match.A) << 32 | Match.B) ^ LDAirdrop::Mix((uint64(Match.C) << 32 | Match.D) + Salt));
}

double Cm(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; }

const TCHAR* EscortEventName(ELDTurfEventKind Kind)
{
    switch (Kind)
    {
    case ELDTurfEventKind::Minted: return TEXT("OUT");
    case ELDTurfEventKind::Dropped: return TEXT("DROP");
    case ELDTurfEventKind::PickedUp: return TEXT("PICKUP");
    case ELDTurfEventKind::Expired: return TEXT("EXPIRE");
    case ELDTurfEventKind::DeliveryStarted: return TEXT("DELIVER_START");
    case ELDTurfEventKind::DeliveryBroken: return TEXT("DELIVER_BREAK");
    case ELDTurfEventKind::Delivered: return TEXT("DELIVER");
    case ELDTurfEventKind::DeliveryHeld: return TEXT("DELIVER_HELD");
    case ELDTurfEventKind::DeliveryResumed: return TEXT("DELIVER_RESUME");
    default: return TEXT("UNKNOWN");
    }
}
}

bool ALDGameMode::PlanObjectiveActs(const TArray<LDFieldPacing::FPoint>& Flags, const TArray<LDFieldPacing::FPoint>& LockerPoints,
    FLDObjectiveState::FPlan& Out, FString& Error) const
{
    using namespace LDGameModeActsDetail;
    Out = FLDObjectiveState::FPlan();
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    FCollisionShape Capsule;
    if (!DemoContent || !Registry || !ULDMapRegistry::ContentCapsule(*DemoContent, Capsule, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The act plan needs the approved content and the registered Demo world."); }
        return false;
    }
    const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
    const FLDMapBinding* Capture = Registry->Resolve(FName(*DemoContent->Get().World.CaptureId), Registry->Generation);
    ELDWorldQueryFailure Failure;
    FString Why;
    FLDLegalGround CaptureGround;
    if (!Capture || !Registry->QueryGround(Registry->Revision(), Capture->Position, Capsule, Capture->Surface, CaptureGround, Failure, Why))
    {
        Error = TEXT("The act plan needs the capture point on legal ground: ") + Why;
        return false;
    }
    const auto GroundOf = [&](FName Id, FLDLegalGround& Ground)
    {
        const FLDMapBinding* Binding = Registry->Resolve(Id, Registry->Generation);
        FString Ignored;
        return Binding && Registry->QueryGround(Registry->Revision(), Binding->Position, Capsule, Binding->Surface, Ground, Failure, Ignored);
    };
    const auto Walk = [&](const FLDLegalGround& From, const FLDLegalGround& To, FLDCompletePath& Path)
    {
        FString Ignored;
        return Registry->QueryCompletePath(Registry->Revision(), From, To, Capsule, Path, Failure, Ignored);
    };

    // F1: the two mini flags farthest apart by walk; fewer than two walking to each other leaves one seeded flag.
    TArray<TOptional<FLDLegalGround>> FlagGround;
    for (const LDFieldPacing::FPoint& Flag : Flags)
    {
        FLDLegalGround Ground;
        FlagGround.Add(GroundOf(Flag.Id, Ground) ? TOptional<FLDLegalGround>(Ground) : TOptional<FLDLegalGround>());
    }
    TMap<int32, double> PairCm;
    int32 A = INDEX_NONE, B = INDEX_NONE;
    if (LDFieldPacing::FarthestPair(Flags.Num(), [&](int32 First, int32 Second)
        {
            if (!FlagGround[First].IsSet() || !FlagGround[Second].IsSet()) { return -1.; }
            FLDCompletePath Path;
            const double Length = Walk(FlagGround[First].GetValue(), FlagGround[Second].GetValue(), Path) ? Path.LengthCm : -1.;
            PairCm.Add(First * 64 + Second, Length);
            return Length;
        }, A, B))
    {
        Out.FlagSlots = {A, B};
    }
    FString PairLog;
    for (const TPair<int32, double>& Pair : PairCm)
    {
        PairLog += FString::Printf(TEXT("%s%s-%s:%.0f"), PairLog.IsEmpty() ? TEXT("") : TEXT(","), *Flags[Pair.Key / 64].Id.ToString(),
            *Flags[Pair.Key % 64].Id.ToString(), Pair.Value);
    }
    UE_LOG(LogLDWorld, Display, TEXT("LD_OBJECTIVE_PLAN act=f1 flags=%s pair_path_cm=%.0f fallback=%d walks=%s"),
        Out.FlagSlots.Num() == 2 ? *FString::Printf(TEXT("%s,%s"), *Flags[A].Id.ToString(), *Flags[B].Id.ToString()) : TEXT("seeded_single"),
        Out.FlagSlots.Num() == 2 ? PairCm.FindRef(A * 64 + B) : -1., Out.FlagSlots.Num() == 2 ? 0 : 1, *PairLog);

    // F3: the dock among the locker_* points. 方案 A: an ordinary stocked locker out during the escort's window no longer
    // disqualifies its point; if that point becomes the dock, PlanColdLocker evicts the stock (FLDLockerState::EvictStockedFor).
    const double MinCm = Cm(P.Objective.EscortDockMinCm), MaxCm = Cm(P.Objective.EscortDockMaxCm);
    const double SeparationCm = Cm(P.Objective.EscortRouteSeparationCm), DockRadiusCm = Cm(P.TurfDeliveryRadiusCm);
    const int64 F3Open = LDPacing::FieldSegmentStartMs(P, 2) + P.Objective.StartMs;
    LDFieldEcology::FGroundSampler Sampler;
    const bool bSampler = Sampler.Initialize(*Registry, *DemoContent, Why);
    TArray<LDFieldEscort::FDock> Docks;
    TArray<FLDLegalGround> DockGround;
    TArray<double> DockPushCm;
    TArray<const TCHAR*> DockRoutes;
    TArray<bool> DockStocked;
    LDFieldEscort::FRouteGrid Grid;
    bool bGridRead = false;
    for (const LDFieldPacing::FPoint& Point : LockerPoints)
    {
        FLDLegalGround Ground;
        if (!GroundOf(Point.Id, Ground)) { continue; }
        LDFieldEscort::FDock& Dock = Docks.AddDefaulted_GetRef();
        DockGround.Add(Ground);
        DockStocked.Add(Lockers.StockedOverlaps(Point.Id, F3Open - P.Objective.AnnounceLeadMs, F3Open + P.Objective.EscortMs));
        Dock.Id = Point.Id;
        Dock.CentreCm = Point.PositionCm;
        // Review1-B 卸货口外推: a locker against a wall moves its dock centre toward the open street, to a clear core.
        FLDLegalGround DockFoot = Ground;
        double PushCm = -1.;
        FVector Centre;
        const auto Clear = [&](const FVector2D& At, double RadiusCm, FVector& OutFoot)
        {
            FLDLegalGround Resolved;
            if (!bSampler || !Sampler.Resolve(At, Resolved, RadiusCm)) { return false; }
            if (RadiusCm > 0.) { DockFoot = Resolved; }
            OutFoot = Resolved.FootCm;
            return true;
        };
        Dock.bClear = LDFieldEscort::PushDockCentre(Point.PositionCm, DockRadiusCm, Cm(P.Objective.EscortDockCoreClearCm),
            Cm(P.Objective.EscortDockPushMinCm), Cm(P.Objective.EscortDockPushMaxCm), Cm(P.Objective.EscortDockPushStepCm), Clear, Centre, PushCm);
        if (Dock.bClear)
        {
            Dock.CentreCm = Centre;
            DockGround.Last() = DockFoot;
        }
        else { DockFoot = Ground; }
        DockPushCm.Add(Dock.bClear ? PushCm : -1.);
        DockRoutes.Add(TEXT("none"));
        FLDCompletePath Main;
        if (!Walk(CaptureGround, DockFoot, Main)) { continue; }
        Dock.PathCm = Main.LengthCm;
        if (Dock.PathCm < MinCm || Dock.PathCm > MaxCm) { continue; }
        // A second route: the walk through a waypoint pushed off the first route's middle, apart from it between the ends.
        const double ExemptCm = LDFieldEscort::EndExemptCm(SeparationCm, DockRadiusCm);
        TArray<FVector> Aims;
        LDFieldEscort::DetourAims(Main.Points, SeparationCm, Aims);
        for (const FVector& Aim : Aims)
        {
            FVector Foot;
            FLDLegalGround Via;
            FString Ignored;
            FLDCompletePath First, Second;
            if (!Registry->ResolveWalkableGround(FVector2D(Aim), Foot)
                || !Registry->QueryGround(Registry->Revision(), Foot, Capsule, CaptureGround.SurfaceId, Via, Failure, Ignored)
                || !Walk(CaptureGround, Via, First) || !Walk(Via, DockFoot, Second)) { continue; }
            TArray<FVector> Alternative = First.Points;
            Alternative.Append(Second.Points);
            if (LDFieldEscort::RoutesSeparated(Main.Points, Alternative, SeparationCm, ExemptCm))
            {
                Dock.bTwoRoutes = true;
                DockRoutes.Last() = TEXT("detour");
                break;
            }
        }
        // The detour waypoints missed: the traversal audit's route grid (two cell walks a corridor apart) judges it.
        if (!Dock.bTwoRoutes)
        {
            if (!bGridRead)
            {
                bGridRead = true;
                ReadFieldRouteGrid(CaptureGround.FootCm, Grid);
            }
            TArray<TArray<FVector>> Found;
            Grid.Routes(CaptureGround.FootCm, DockFoot.FootCm, 2, SeparationCm, ExemptCm, Found);
            Dock.bTwoRoutes = Found.Num() >= 2;
            if (Dock.bTwoRoutes) { DockRoutes.Last() = TEXT("grid"); }
        }
    }
    for (int32 Index = 0; Index < Docks.Num(); ++Index)
    {
        const LDFieldEscort::FDock& Dock = Docks[Index];
        UE_LOG(LogLDWorld, Display, TEXT("LD_ESCORT_DOCK_CANDIDATE id=%s path_cm=%.0f clear=%d push_cm=%.0f centre=%s two_routes=%d routes=%s qualified=%d stocked=%d"),
            *Dock.Id.ToString(), Dock.PathCm, Dock.bClear ? 1 : 0, DockPushCm[Index], *LDLog::Cm(Dock.CentreCm), Dock.bTwoRoutes ? 1 : 0,
            DockRoutes[Index], LDFieldEscort::Qualifies(Dock, MinCm, MaxCm) ? 1 : 0, DockStocked[Index] ? 1 : 0);
    }
    bool bFallback = false;
    const int32 Picked = LDFieldEscort::PickDock(Docks, MinCm, MaxCm, SeedOf(MatchContext.LedgerMatch, 0xE5C0), bFallback);
    if (Picked != INDEX_NONE && P.Objective.EscortMs > 0)
    {
        Out.bEscort = true;
        Out.DockId = Docks[Picked].Id;
        Out.DockCm = Docks[Picked].CentreCm;
        Out.DockRadiusCm = DockRadiusCm;
        Out.DeliverMs = P.TurfDeliverMs;
        Out.OriginCm = Capture->Position;
    }
    UE_LOG(LogLDWorld, Display, TEXT("LD_OBJECTIVE_PLAN act=f3 dock=%s path_cm=%.0f band_cm=%.0f-%.0f fallback=%d candidates=%d"),
        Picked != INDEX_NONE ? *Docks[Picked].Id.ToString() : TEXT("none"), Picked != INDEX_NONE ? Docks[Picked].PathCm : -1., MinCm, MaxCm,
        bFallback ? 1 : 0, Docks.Num());
    Error.Reset();
    return true;
}

bool ALDGameMode::PlanColdLocker(FString& Error)
{
    using namespace LDGameModeActsDetail;
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    const FLDDemoWorldGeometry* Geometry = Registry ? Registry->GetGeometry() : nullptr;
    if (!DemoContent || !Geometry || !Objective.IsActive())
    {
        Error = TEXT("The cold-zone locker needs the approved content, the registered world and the planned objectives.");
        return false;
    }
    // 方案 A: the F3 dock (PlanObjectiveActs) evicts the ordinary stock its announce-to-close window would meet, before the
    // field's first step, so no channel, public view or AI target ever saw it; nothing restocks it (one draw per match).
    for (int32 Segment = 0; Segment < FLDTimelineParameters::TimedSegments; ++Segment)
    {
        if (Objective.SegmentKind(Segment) != ELDObjectiveKind::Escort) { continue; }
        const int64 HoldFromT = Objective.SegmentOpensT(Segment) - Objective.AnnounceLeadMs;
        const int64 HoldToT = Objective.SegmentClosesT(Segment);
        TArray<FLDLockerState::FLocker> Evicted;
        Lockers.EvictStockedFor(Objective.Plan.DockId, HoldFromT, HoldToT, Evicted);
        for (const FLDLockerState::FLocker& Gone : Evicted)
        {
            UE_LOG(LogLDWorld, Display, TEXT("LD_LOCKER_EVICTED_FOR_DOCK id=%s appear_t_ms=%lld leave_t_ms=%lld dock_from_t_ms=%lld dock_to_t_ms=%lld"),
                *Gone.Point.Id.ToString(), Gone.AppearT, Gone.LeaveT, HoldFromT, HoldToT);
        }
    }
    int32 ArenaSegment = INDEX_NONE;
    for (int32 Segment = 0; Segment < FLDTimelineParameters::TimedSegments; ++Segment)
    {
        if (Objective.SegmentKind(Segment) == ELDObjectiveKind::Arena) { ArenaSegment = Segment; break; }
    }
    if (ArenaSegment == INDEX_NONE || !CampPlans.IsValidIndex(ArenaSegment) || PacingLockerPoints.IsEmpty())
    {
        UE_LOG(LogLDWorld, Display, TEXT("LD_COLD_LOCKER_PLAN locker=none reason=no_arena_or_lockers"));
        Error.Reset();
        return true;
    }
    // The busy side is where the arena segment's camps gather (the camp rotation draws ~40% around its hotspots).
    const TArray<FVector>& Busy = CampPlans[ArenaSegment].ActiveCm;
    const int64 Open = Objective.SegmentOpensT(ArenaSegment);
    const int64 Leave = Open + DemoContent->Get().Parameters.Explore.LockerStayMs;
    bool bDiagonal = false;
    const int32 Picked = LDFieldPacing::PickColdLocker(PacingLockerPoints, Objective.ArenaCentreCm, Busy,
        [&](int32 Index) { return !Lockers.StockedOverlaps(PacingLockerPoints[Index].Id, Open, Leave); }, &bDiagonal);
    if (Picked != INDEX_NONE) { Lockers.AddCold(PacingLockerPoints[Picked], Open, Leave); }
    UE_LOG(LogLDWorld, Display, TEXT("LD_COLD_LOCKER_PLAN locker=%s diagonal=%d busy=%d appear_t_ms=%lld leave_t_ms=%lld xp=%lld points=%d"),
        Picked != INDEX_NONE ? *PacingLockerPoints[Picked].Id.ToString() : TEXT("none"), bDiagonal ? 1 : 0, Busy.Num(), Open, Leave,
        DemoContent->Get().Parameters.Explore.ColdLockerRewardXP, DemoContent->Get().Parameters.Explore.ColdLockerPoints);
    Error.Reset();
    return true;
}

void ALDGameMode::LogEscortEvents(const TArray<FLDTurfEvent>& Events, int64 T) const
{
    for (const FLDTurfEvent& Event : Events)
    {
        UE_LOG(LogLDWorld, Display, TEXT("LD_ESCORT_%s generation=%u contender=%s box=%llu dock=%s at_ms=%lld field_t_ms=%lld pos=%s"),
            LDGameModeActsDetail::EscortEventName(Event.Kind), MatchContext.Generation, *LDLog::Id(Event.Contender), Event.Emblem,
            *Event.Gate.ToString(), Event.AtMs, T, *LDLog::Cm(Event.PositionCm));
    }
}

bool ALDGameMode::StepEscort(const FLDGameplayWritePermit& Permit, int64 T, FString& Error)
{
    FLDObjectiveView* Row = Objective.EscortView();
    if (!Row || !DemoContent) { Error.Reset(); return true; }
    const FLDDemoContentParameters& P = DemoContent->Get().Parameters;
    const int64 AtMs = Permit.GetBoundary().AtMs;
    TArray<FLDTurfEvent> Events;
    if (Row->Phase == ELDObjectivePhase::Open && !Escort.bOut)
    {
        // The box comes out at the capture point when the act opens and lives out the rest of the act's window.
        FLDTurfRushParams Base;
        Base.WinScore = 1;
        Base.DeliverMs = Row->SprayNeedMs;
        Base.PickupRadiusCm = ShowdownRules.PickupRadiusCm;
        Base.LifeMs = FMath::Max<int64>(Base.DeliverMs + 1, Row->ClosesAtT - T);
        const FLDTurfGate Dock{Row->AnchorId, FVector2D(Row->CentreCm), double(Row->RadiusCm)};
        if (!Escort.Open(Base, Base.LifeMs, Dock, Row->OriginCm, AtMs, Events, Error)) { return false; }
        UE_LOG(LogLDWorld, Display, TEXT("LD_ESCORT_BEGIN dock=%s origin=%s life_ms=%lld deliver_ms=%lld field_t_ms=%lld"),
            *Row->AnchorId.ToString(), *LDLog::Cm(Row->OriginCm), Base.LifeMs, Base.DeliverMs, T);
        bPublicMatchDirty = true;
    }
    if (!Escort.IsRunning())
    {
        LogEscortEvents(Events, T);
        Error.Reset();
        return true;
    }
    TArray<FLDTurfBodySample> Bodies;
    for (int32 Seat = 0; Seat < RosterOrder.Num(); ++Seat)
    {
        const FGuid& Id = RosterOrder[Seat];
        const FLDLifeRecord* Life = Lives.Find(Id);
        FLDCombatBodyRef Body;
        FVector Foot;
        if (!IsMemberPresent(Id) || !Life || RestLives.Contains(Id) || !ReadLivingBody(Id, Body, Foot)) { continue; }
        TurfLastFoot.Add(Id, Foot);
        // P4-B: a disconnected carrier is no longer present for the box, which drops where he stood, as the final's emblem does.
        if (IsContenderDisconnected(Id)) { continue; }
        FLDTurfBodySample& Sample = Bodies.AddDefaulted_GetRef();
        Sample.Contender = Id;
        Sample.Life = Body.Victim.Life;
        Sample.FootCm = Foot;
        Sample.bAlive = true;
        Sample.bProtected = Life->ProtectedUntilMs > AtMs;
        Sample.Seat = Seat;
        Sample.PushSerial = Combat ? Combat->ReadKnockbackSerial(Body) : 0;
    }
    // 掏兜: a full pickpocket stack knocks the box down at the carrier's feet, like the final's emblem.
    const int64 RegrabMs = P.Milestone.PickpocketRegrabMs;
    for (const FLDEmblemKnock& Knock : PendingEmblemKnocks)
    {
        if (Escort.Rush.Knock(Knock.Carrier, TurfLastFoot.FindRef(Knock.Carrier), AtMs, RegrabMs, Events))
        {
            if (Combat) { Combat->NoteEmblemKnocked(Knock.Source, Knock.Carrier); }
            UE_LOG(LogLDWorld, Display, TEXT("LD_MILESTONE_PICKPOCKET generation=%u carrier=%s source=%s escort=1 at_ms=%lld"),
                MatchContext.Generation, *LDLog::Id(Knock.Carrier), *LDLog::Id(Knock.Source), AtMs);
        }
    }
    PendingEmblemKnocks.Reset();
    const auto LastFoot = [this](const FGuid& Id) { return TurfLastFoot.FindRef(Id); };
    if (!Escort.Step(AtMs, Bodies, LastFoot, Events, Error)) { return false; }
    LogEscortEvents(Events, T);
    // Phase 2F: the same 8 s stall overheat and 3.5 s sonar pulse as the final's emblem (FLDCarrierHeat, FLDCarrierLocator).
    StepEscortHeat(AtMs);
    const int64 GhostMs = P.Milestone.GhostDelayMs;
    const FLDObjectiveView Before = *Row;
    const bool bWasLive = Escort.Ping.bLive;
    bool bPulsed = false;
    const bool bPingChanged = Escort.RefreshMarker(ChaseLocator(), AtMs, LastFoot, [this, GhostMs](const FGuid& Id)
        { return GhostMs > 0 && Combat && Combat->MilestoneTierOf(Id, ELDMilestoneStat::Agility) >= LDMilestones::TopTier; }, bPulsed);
    if (bPulsed)
    {
        UE_LOG(LogLDWorld, Display, TEXT("LD_SONAR_PULSE scope=escort carrier=%s marker=%s live=%d next_ms=%lld at_ms=%lld field_t_ms=%lld"),
            *LDLog::Id(Escort.Ping.Carrier), *LDLog::Cm(Escort.MarkerCm), Escort.Ping.bLive ? 1 : 0, Escort.Ping.NextPulseAtMs, AtMs, T);
    }
    if (Escort.Ping.Carrier.IsValid() && Escort.Ping.bLive != bWasLive)
    {
        UE_LOG(LogLDWorld, Display, TEXT("LD_CARRIER_LIVE scope=escort state=%s carrier=%s overheated=%d at_ms=%lld"),
            Escort.Ping.bLive ? TEXT("on") : TEXT("off"), *LDLog::Id(Escort.Ping.Carrier), Escort.Heat.bOverheated ? 1 : 0, AtMs);
    }
    Escort.WriteView(*Row);
    // 交章读条停表: a dock read holds the box's life still, its public expiry moving on with every boundary.
    if (!Events.IsEmpty() || bPingChanged || !Row->BoxCm.Equals(Before.BoxCm) || Row->Carrier != Before.Carrier || Row->Phase != Before.Phase
        || Row->DeliverDueAtMs != Before.DeliverDueAtMs || Row->bDeliverHeld != Before.bDeliverHeld || Row->Ping != Before.Ping
        || Row->BoxExpireAtMs != Before.BoxExpireAtMs)
    {
        bPublicMatchDirty = true;
    }
    if (Escort.End != FLDEscortState::EEnd::None && !Escort.bReported)
    {
        Escort.bReported = true;
        LogObjectiveRowForEscort(*Row, T);
        if (Escort.End == FLDEscortState::EEnd::Delivered && Escort.Winner.IsValid() && IsMemberPresent(Escort.Winner))
        {
            // Phase 2D headline (approved): the deliverer's points and XP, then the box's point orbs burst at the dock.
            UE_LOG(LogLDWorld, Display, TEXT("LD_EVENT_REWARD event=escort serial=%u contender=%s xp=%lld points=%d orbs=%d field_t_ms=%lld"),
                uint32(Row->Serial), *LDLog::Id(Escort.Winner), P.Objective.EscortRewardXP, P.Objective.EscortPoints, P.Objective.EscortOrbs, T);
            if (!PayEventHeadline(Escort.Winner, LDFieldRewardEvent::Escort, Row->Serial, P.Objective.EscortRewardXP, ELDFieldRewardKind::Escort,
                Row->CentreCm, P.Objective.EscortOrbs, 0, Permit, Error)) { return false; }
        }
        else
        {
            // Review1-B 超时保底: the box breaks where it is last and bursts OBJECTIVE.EscortExpireOrbs point orbs there (no
            // headline points or XP).
            const int32 Orbs = Escort.End == FLDEscortState::EEnd::Expired ? P.Objective.EscortExpireOrbs : 0;
            UE_LOG(LogLDWorld, Display, TEXT("LD_ESCORT_EXPIRED dock=%s reward=%s orbs=%d box=%s field_t_ms=%lld"), *Row->AnchorId.ToString(),
                Orbs > 0 ? TEXT("orbs") : TEXT("none"), Orbs, *LDLog::Cm(Escort.LastBoxCm), T);
            BurstPointOrbs(TEXT("escort_expired"), Row->Serial, Escort.LastBoxCm, Orbs, 0);
        }
    }
    Error.Reset();
    return true;
}

void ALDGameMode::LogObjectiveRowForEscort(const FLDObjectiveView& View, int64 T) const
{
    UE_LOG(LogLDWorld, Display, TEXT("LD_OBJECTIVE serial=%u slot=%u kind=escort phase=%u anchor=%s rows=%d field_t_ms=%lld winner=%s"),
        View.Serial, uint32(View.Slot), uint32(View.Phase), *View.AnchorId.ToString(), Objective.Views.Num(), T, *LDLog::Id(View.Winner));
}
