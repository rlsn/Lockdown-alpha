#include "Framework/LDFieldRewardEvents.h"

FName LDFieldRewardEvent::DailyAirdrop(int32 Segment)
{
    return FName(*FString::Printf(TEXT("daily_airdrop_%d"), FMath::Clamp(Segment, 0, RainSegments - 1) + 1));
}

int32 LDFieldRewardEvent::DailyAirdropSegment(FName Event)
{
    for (int32 Segment = 0; Segment < RainSegments; ++Segment)
    {
        if (Event == DailyAirdrop(Segment)) { return Segment + 1; }
    }
    return 0;
}

FName LDFieldRewardEvent::CampAffix(ELDCampAffix Affix, FName CampId)
{
    return FName(*FString::Printf(TEXT("%s_%s"), LDPacing::AffixId(Affix), *CampId.ToString()));
}

ELDCampAffix LDFieldRewardEvent::CampAffixOf(FName Event)
{
    const FString Id = Event.ToString();
    for (int32 Index = 1; Index <= LDPacing::CampAffixes; ++Index)
    {
        const FString Prefix = FString(LDPacing::AffixId(ELDCampAffix(Index))) + TEXT("_");
        if (Id.Len() > Prefix.Len() && Id.StartsWith(Prefix)) { return ELDCampAffix(Index); }
    }
    return ELDCampAffix::None;
}

bool LDFieldRewardEvent::InFeed(FName Event)
{
    static const TCHAR* const Announced[] = {Airdrop, Boss, CampMarkerHigh, CampMarkerElite, MiniFlag, Arena, Escort};
    for (const TCHAR* Each : Announced)
    {
        if (Event == FName(Each)) { return true; }
    }
    return false;
}
