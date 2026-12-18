#pragma once

#include "CoreMinimal.h"
#include "Framework/LDPacingTypes.h"

// The field reward events: the Event half of the (Event, Serial) key LDGrowthDirector commits once (FLDFieldRewardView::Event).
// Every payer names its event here and the HUD reads the same keys back; FName comparison ignores case.
namespace LDFieldRewardEvent
{
    inline const TCHAR* const Airdrop = TEXT("airdrop");
    inline const TCHAR* const Boss = TEXT("boss");
    inline const TCHAR* const CampMarkerHigh = TEXT("camp_marker_high");
    inline const TCHAR* const CampMarkerElite = TEXT("camp_marker_elite");
    inline const TCHAR* const Bounty = TEXT("bounty");
    inline const TCHAR* const MiniFlag = TEXT("mini_flag");
    inline const TCHAR* const Arena = TEXT("arena");
    inline const TCHAR* const ArenaFloor = TEXT("arena_floor");
    inline const TCHAR* const PointOrb = TEXT("point_orb");
    inline const TCHAR* const Escort = TEXT("escort");
    inline const TCHAR* const ColdLocker = TEXT("cold_locker");
    inline const TCHAR* const Locker = TEXT("locker");
    inline const TCHAR* const Peddler = TEXT("peddler");
    inline const TCHAR* const CampCommission = TEXT("camp_commission");
    inline const TCHAR* const FinalSpray = TEXT("final_spray");
    // 天降横财: each timed segment's drops count from one again, so the key names the segment (daily_airdrop_1..3).
    constexpr int32 RainSegments = 3;

    // The rain drop event of timed segment Segment (0-based, clamped into the three timed segments).
    LOCKDOWN_API FName DailyAirdrop(int32 Segment);
    // The 1-based rain segment Event names, or 0 when it is no rain drop event.
    LOCKDOWN_API int32 DailyAirdropSegment(FName Event);
    // A camp affix clear: "<affix id>_<camp id>" (LDPacing::AffixId).
    LOCKDOWN_API FName CampAffix(ELDCampAffix Affix, FName CampId);
    // The affix a camp affix clear event names (a camp id must follow the affix id), None otherwise.
    LOCKDOWN_API ELDCampAffix CampAffixOf(FName Event);
    // The events the public feed already announces (the HUD's personal lane leaves them out).
    LOCKDOWN_API bool InFeed(FName Event);
}
