#pragma once
#include "CoreMinimal.h"

class UStaticMesh;

// Local-only art (docs/systems/THIRD_PARTY_ASSETS.md §3-4): adapted copies of store assets that are never committed and
// may be NoAI. Code reaches them only by soft path and name; a checkout without the local store keeps its tracked look.
namespace LDLocalArt
{
    // Phase 5A: the basketball (24 cm across, centred on its origin) and one caution-tape piece (straight along +X, one
    // print repeat long), both with their own materials.
    inline constexpr const TCHAR* BasketballMesh = TEXT("/Game/ThirdParty/Fab/_Adapted/P5A/SM_P5A_Basketball.SM_P5A_Basketball");
    inline constexpr const TCHAR* CautionTapeMesh = TEXT("/Game/ThirdParty/Fab/_Adapted/P5A/SM_P5A_CautionTape.SM_P5A_CautionTape");
    // The mesh at ObjectPath, loaded on the game thread on first use; null when this checkout's store lacks it, which is
    // logged once per path (LD_LOCAL_ART_MISSING) with what keeps its tracked look (Use).
    LOCKDOWN_API UStaticMesh* LoadMesh(const TCHAR* ObjectPath, const TCHAR* Use);
}
