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
    // C-14 -LDProtoPotDelay=<s>: the ground-impact delay of S08's 2B forms (2B, 3B1, 3B2); negative keeps the content value.
    int64 PotDelayMs = -1;
    // B02 A12 cap (B02-S1 F1, EXPERIMENT): -LDProtoFocusCap=<n> holds card_heated_up's stacks at n (1..1000);
    // -LDProtoFocusOncePerSwing adds at most one stack per swing (an extra strike on the focus refreshes, never stacks).
    int32 FocusCap = 0;
    bool bFocusOncePerSwing = false;
    // B02 Y16 count (B02-S5 §4, EXPERIMENT): -LDProtoY16PerRelease gives card_quick_brain's momentum once per release (its
    // first native skill hit) instead of on every native skill hit.
    bool bY16PerRelease = false;
    // B02 S3 H1 (A13 §2.5, EXPERIMENT): -LDProtoCooldownFloor=<0..1> keeps every issued Q/W/E cooldown at least floor x its
    // defined cooldown after haste and every cut (an interrupt's partial cooldown takes the larger); basis points, 0 = off.
    int32 CooldownFloorBp = 0;

    bool Any() const { return bAgency || PotDelayMs >= 0 || FocusCap > 0 || bFocusOncePerSwing || bY16PerRelease || CooldownFloorBp > 0; }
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
    // S08 (active_quick_meeting), whose 2B forms the pot-delay prototype retimes.
    LOCKDOWN_API FName PotSkillId();
}
