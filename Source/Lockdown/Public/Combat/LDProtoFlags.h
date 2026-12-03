#pragma once
#include "CoreMinimal.h"
#include "Combat/LDCombatControlRules.h"

// Batch 01 isolated combat prototypes (docs/systems/COMBAT_AND_GROWTH.md#隔离原型): server command-line switches only, never
// SourceData or the content hash. Without a switch every rule runs unchanged.
struct FLDProtoSettings
{
    // C-10 "急眼了": -LDProtoAgency [-LDProtoAgencyCut=Immediate|NextControl] [-LDProtoAgencyWindow=<s>]
    // [-LDProtoAgencyThreshold=<s>] [-LDProtoAgencyGuard=<s>] [-LDProtoAgencyCooldown=<s>] [-LDProtoAgencyRollFrom=<n>]
    // [-LDProtoAgencyTauntWeight=<0..1>].
    bool bAgency = false;
    FLDAgencyParams Agency;
    // Turf Rush showdown prototypes (docs/systems/COMBAT_AND_GROWTH.md#隔离原型): -LDProtoMintReset (a mint clears the turf's
    // owner, so it reopens empty), -LDProtoTurfDormancy=<s> (a minted turf stays dormant this long instead of the approved
    // cooldown) and -LDProtoDeliveryContest (another eligible contender inside the same gate pauses a delivery channel).
    bool bMintReset = false;
    int64 TurfDormantMs = 0;
    bool bDeliveryContest = false;

    bool Any() const { return bAgency || bMintReset || TurfDormantMs > 0 || bDeliveryContest; }
};

namespace LDProto
{
    // Reads the switches of CommandLine; false with Error on a malformed or out-of-range value.
    LOCKDOWN_API bool Parse(const TCHAR* CommandLine, FLDProtoSettings& Out, FString& Error);
    // The process's switches, read once. A malformed value logs LD_PROTO_INVALID and enables no prototype; enabled ones log
    // one LD_PROTO line for sample grouping.
    LOCKDOWN_API const FLDProtoSettings& Settings();
    // "flags=... params=..." of the LD_PROTO line.
    LOCKDOWN_API FString Describe(const FLDProtoSettings& Settings);
}
