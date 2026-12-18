#pragma once

#include "Framework/LDPacingTypes.h"

// The field reward events: the Event half of the (Event, Serial) key LDGrowthDirector commits once (FLDFieldRewardView::Event).
// Every payer names its event here and the HUD reads the same keys back; FName comparison ignores case.
namespace LDFieldRewardEvent
{
inline const TCHAR *const Airdrop = TEXT("airdrop"), *const Boss = TEXT("boss"), *const Bounty = TEXT("bounty"), *const Escort = TEXT("escort"),
    *const CampMarkerHigh = TEXT("camp_marker_high"), *const CampMarkerElite = TEXT("camp_marker_elite"), *const MiniFlag = TEXT("mini_flag"),
    *const Arena = TEXT("arena"), *const ArenaFloor = TEXT("arena_floor"), *const PointOrb = TEXT("point_orb"), *const ColdLocker = TEXT("cold_locker"),
    *const Locker = TEXT("locker"), *const Peddler = TEXT("peddler"), *const CampCommission = TEXT("camp_commission"), *const FinalSpray = TEXT("final_spray");
// 天降横财: each timed segment's drops count from one again, so the key names the segment (daily_airdrop_1..3; Segment is 0-based
// and clamped). DailyAirdropSegment reads the 1-based segment back, 0 for any other event.
inline FName DailyAirdrop(int32 Segment) { return FName(*FString::Printf(TEXT("daily_airdrop_%d"), FMath::Clamp(Segment, 0, 2) + 1)); }
inline int32 DailyAirdropSegment(FName Event)
{ for (int32 Segment = 0; Segment < 3; ++Segment) { if (Event == DailyAirdrop(Segment)) { return Segment + 1; } } return 0; }
// A camp affix clear: "<affix id>_<camp id>" (LDPacing::AffixId); CampAffixOf reads the affix back (None without a camp id).
inline FName CampAffix(ELDCampAffix Affix, FName CampId) { return FName(*FString::Printf(TEXT("%s_%s"), LDPacing::AffixId(Affix), *CampId.ToString())); }
inline ELDCampAffix CampAffixOf(FName Event)
{
    const FString Id = Event.ToString();
    for (int32 Index = 1; Index <= LDPacing::CampAffixes; ++Index)
    {
        const FString Prefix = FString(LDPacing::AffixId(ELDCampAffix(Index))) + TEXT("_");
        if (Id.Len() > Prefix.Len() && Id.StartsWith(Prefix)) { return ELDCampAffix(Index); }
    }
    return ELDCampAffix::None;
}
// The events the public feed already announces as a claim: the HUD's personal lane leaves them out, one notice layer (APP_SPEC §7).
inline bool InFeed(FName Event)
{ for (const TCHAR* Each : {Airdrop, Boss, CampMarkerHigh, CampMarkerElite, MiniFlag, Arena, Escort}) { if (Event == FName(Each)) { return true; } } return false; }
}
