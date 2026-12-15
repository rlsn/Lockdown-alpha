#include "Framework/LDGameMode.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Misc/Crc.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "World/LDAirdrop.h"
#include "World/LDCampActivation.h"
#include "World/LDCampLifecycle.h"

// Phase 2D economy (CONTENT_AND_BALANCE): the hungry camp rotation planned once per match from the semantic layout and the
// segments' hotspots, and the headline events' point orbs (属性回血球). The rules are pure (World/LDCampActivation.h,
// LDProgression::CapEventPoints); this file drives them and pays through the growth composite.

namespace LDGameModeEconomyDetail
{
    // The camp rotation's own salt on the match identity (as LDGameModePacing seeds the objectives).
    uint64 CampPlanSeed(const FGuid& Match)
    {
        return LDAirdrop::Mix((uint64(Match.A) << 32 | Match.B) ^ LDAirdrop::Mix((uint64(Match.C) << 32 | Match.D) + 0xCA4F));
    }
}

bool ALDGameMode::PlanCampActivation(FString& Error)
{
    CampPlans.Reset();
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    const FLDDemoWorldGeometry* Geometry = Registry ? Registry->GetGeometry() : nullptr;
    if (!DemoContent || !Geometry || !Objective.IsActive() || !MatchContext.LedgerMatch.IsValid())
    {
        Error = TEXT("The camp rotation needs the approved content, the registered Demo world, the planned objectives and the match identity.");
        return false;
    }
    const FLDDemoContentDefinitions& Content = DemoContent->Get();
    FLDCampRoster Roster;
    if (!LDCamp::BuildRoster(Content, *Geometry, Roster, Error)) { return false; }
    const FLDDemoWorldAnchor* Flagpole = Geometry->Anchors.FindByPredicate([&Content](const FLDDemoWorldAnchor& Anchor)
        { return Anchor.Kind == ELDDemoWorldAnchorKind::Capture && Anchor.Id == Content.World.CaptureId; });
    FVector CentreCm;
    if (!Flagpole || !Flagpole->PositionCm.ToVector(CentreCm, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The camp rotation needs the flagpole anchor as the map centre."); }
        return false;
    }
    const LDCampActivation::FRules Rules = LDCampActivation::RulesOf(Content.Parameters);
    const uint64 Seed = LDGameModeEconomyDetail::CampPlanSeed(MatchContext.LedgerMatch);
    for (uint8 Segment = 0; Segment < FLDTimelineParameters::TimedSegments; ++Segment)
    {
        TArray<LDCampActivation::FCamp> Sites;
        for (int32 Camp = 0; Camp < Roster.Camps.Num(); ++Camp)
        {
            const FLDCampSpec& Lineup = Roster.Lineup(Camp, Segment);
            Sites.Add({Lineup.CampId, Lineup.Tier, Lineup.AnchorCm});
        }
        FCampPlan& Plan = CampPlans.AddDefaulted_GetRef();
        Objective.SegmentHotspots(Segment, Plan.Hotspots);
        Plan.HotspotOpensT = Objective.SegmentOpensT(Segment);
        LDCampActivation::FPlan Drawn;
        LDCampActivation::Plan(Sites, CentreCm, Plan.Hotspots, Rules, Seed, Segment, Drawn);
        int32 High = 0;
        for (int32 Index = 0; Index < Sites.Num(); ++Index)
        {
            if (!Drawn.Active[Index]) { continue; }
            Plan.Active.Add(Sites[Index].CampId);
            Plan.ActiveCm.Add(Sites[Index].PositionCm);
            High += Sites[Index].Tier == ELDDemoCampTier::High ? 1 : 0;
        }
        Plan.Active.Sort([](FName A, FName B) { return A.LexicalLess(B); });
        Plan.HotRadiusCm = Drawn.HotspotRadiusCm;
        UE_LOG(LogLDWorld, Display, TEXT("LD_CAMP_PLAN segment=%u active=%d of=%d high=%d hot=%d hot_radius_cm=%.0f opens_t_ms=%lld"),
            uint32(Segment), Plan.Active.Num(), Sites.Num(), High, Drawn.HotspotCount, Plan.HotRadiusCm, Plan.HotspotOpensT);
    }
    Error.Reset();
    return true;
}

const TArray<FName>* ALDGameMode::ActiveCampsOf(uint8 Segment) const
{
    return CampPlans.IsValidIndex(Segment) ? &CampPlans[Segment].Active : nullptr;
}

bool ALDGameMode::PayEventHeadline(const FGuid& Recipient, FName Event, uint64 Serial, int64 XP, ELDFieldRewardKind Kind,
    const FVector& CentreCm, int32 Orbs, int32 PickLimit, const FLDGameplayWritePermit& Permit, FString& Error, int32 PointScale)
{
    if (!PayFieldReward(Recipient, Event, Serial, XP, Kind, Permit, Error, PointScale)) { return false; }
    BurstPointOrbs(Event, Serial, CentreCm, Orbs, PickLimit);
    Error.Reset();
    return true;
}

void ALDGameMode::BurstPointOrbs(FName Event, uint64 Serial, const FVector& CentreCm, int32 Count, int32 PickLimit, int64 DelayMs)
{
    if (Count <= 0 || Event.IsNone() || CentreCm.ContainsNaN() || !IsFieldRunning() || IsShowdown()) { return; }
    FPendingOrbBurst Burst;
    Burst.DueT = GetFieldNowMs() + FMath::Max<int64>(0, DelayMs);
    Burst.Event = Event;
    Burst.Serial = Serial;
    Burst.CentreCm = CentreCm;
    Burst.Count = Count;
    Burst.PickLimit = FMath::Max(0, PickLimit);
    if (DelayMs > 0)
    {
        PendingOrbBursts.Add(Burst);
        return;
    }
    BurstPointOrbsNow(Burst);
}

void ALDGameMode::BurstPointOrbsNow(const FPendingOrbBurst& Burst)
{
    if (!DemoContent || !IsFieldRunning() || IsShowdown()) { return; }
    const auto& P = DemoContent->Get().Parameters;
    const FLDDemoRational& Radius = P.Economy.OrbScatterRadiusCm;
    const double ScatterCm = Radius.Denominator > 0 ? double(Radius.Numerator) / double(Radius.Denominator) : 0.;
    FLDPointOrbEvent& OrbEvent = PointOrbEvents.AddDefaulted_GetRef();
    OrbEvent.Event = Burst.Event;
    OrbEvent.Serial = Burst.Serial;
    OrbEvent.PickLimit = Burst.PickLimit;
    const int32 OwnerIndex = PointOrbEvents.Num() - 1;
    // The ring's turn comes from the event identity, so the same event always scatters the same way.
    const uint64 Turn = LDAirdrop::Mix(uint64(FCrc::StrCrc32(*Burst.Event.ToString())) ^ LDAirdrop::Mix(Burst.Serial));
    const double Phase = double(Turn % 3600) / 3600. * 2. * UE_DOUBLE_PI;
    TArray<FVector> Taken;
    FString Placed;
    for (int32 Index = 0; Index < Burst.Count; ++Index)
    {
        const double Angle = Phase + 2. * UE_DOUBLE_PI * double(Index) / double(Burst.Count);
        const FVector Aim = Burst.CentreCm + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * ScatterCm;
        FLDLegalGround Ground;
        // Legal ground at the aim, else nearer the event, else the event's own spot.
        FVector Foot = Burst.CentreCm;
        if (StandSpotNear(Aim, Taken, Ground) || StandSpotNear((Aim + Burst.CentreCm) / 2., Taken, Ground)) { Foot = Ground.FootCm; }
        Taken.Add(Foot);
        AddFieldPickup(Foot, ELDFieldPickupKind::PointOrb, GetFieldNowMs() + P.CampClearOrbMs);
        PointOrbOwners.Add(RecoveryOrbSerial, OwnerIndex);
        Placed += FString::Printf(TEXT("%s%llu"), Placed.IsEmpty() ? TEXT("") : TEXT(","), RecoveryOrbSerial);
    }
    bPublicMatchDirty = true;
    UE_LOG(LogLDWorld, Display, TEXT("LD_POINT_ORB_BURST event=%s serial=%llu count=%d pick_limit=%d orbs=%s field_t_ms=%lld"),
        *Burst.Event.ToString(), Burst.Serial, Burst.Count, Burst.PickLimit, *Placed, GetFieldNowMs());
}
