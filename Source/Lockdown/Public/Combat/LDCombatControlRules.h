#pragma once
#include "CoreMinimal.h"
#include "Combat/LDCombatEvaluationTypes.h"
#include "Combat/LDCombatTypes.h"

struct FLDDemoPolicies;
struct FLDDemoEffectDefinition;

// Voluntary actions the control matrix judges; the same rule serves human, opponent AI and camp callers.
// Cast is any Q/W/D activation; Skill is a learned Q/W (#147 silence blocks it, the innate dash is no skill), so a Q/W
// caller checks both.
enum class ELDCombatControlAction : uint8 { Move, Displacement, Basic, Cast, Skill };

// Every control or slow a body can receive; all of them are committed through ALDCombatDirector::CommitControl.
// Hard controls (Root, Stun, Disarm, Taunt, Silence) diminish; Knockback and Slow never do.
enum class ELDControlKind : uint8 { Root, Stun, Disarm, Taunt, Knockback, Slow, Silence };

// One control or slow about to be committed on a body life.
struct FLDControlApplication
{
    ELDControlKind Kind = ELDControlKind::Root;
    FGuid EffectId;
    FGuid SourceEntity;
    FLDCombatBodyRef SourceBody;
    // Contender credited with the control (#112 assists); invalid for unowned or camp sources.
    FGuid CreditOwner;
    // Undiminished duration; CommitControl applies the hard-control chain.
    int64 DurationMs = 0;
    // Slow: move-speed ratio.
    int64 RatioBp = 0;
    // #198 F: the exit that applies it (an active, a component such as C02/C06), for C05/C07 bindings.
    FLDCombatSourceRef Source;
};

// Hard-control diminishing returns of one body (#112 cross-session contract 6): a hard control landing while a previous one is active
// or within 2 s after the latest one ended lasts 60%, then 30% (third and later), never below 0.2 s; the chain is
// shared by every source and clears after 2 s without a new hard control.
struct FLDHardControlChain
{
    int32 Count = 0;
    int64 WindowEndMs = 0;
};

struct FLDCombatCastLedger;

// Forced-displacement diminishing of one body (knockbacks, pulls, swaps): inside a shared window the pushes keep 100%,
// 65%, then 35% of their distance; after the third the body stands steady (immune to forced displacement, not to damage)
// until SteadyUntilMs. The window ends DisplacementWindowMs after the latest push.
struct FLDDisplacementChain
{
    int32 Count = 0;
    int64 WindowEndMs = 0;
    int64 SteadyUntilMs = 0;
    // Each release that made a link inside its own window (its cast ledger, held weakly so a freed ledger never matches a
    // later one) and the share its further pushes keep.
    struct FRelease
    {
        TWeakPtr<const FLDCombatCastLedger> Ledger;
        int64 KeepBp = 10000;
        int64 UntilMs = 0;
    };
    TArray<FRelease, TInlineAllocator<4>> Releases;
};

// The hard-control budget of one body: inside any rolling HardControlBudgetWindowMs it takes at most HardControlBudgetMs of
// hard control (after diminishing); the control that crosses it is cut short and the body is immune to hard control for
// HardControlImmuneMs after it ends.
struct FLDHardControlBudget
{
    struct FLanded { int64 StartMs = 0; int64 DurationMs = 0; };
    TArray<FLanded> Landed;
    int64 ImmuneUntilMs = 0;
};

// C-10 prototype "急眼了" (-LDProtoAgency, docs/systems/COMBAT_AND_GROWTH.md): a contender's weighted loss of agency over
// a sliding window. Off by default; its parameters come from the command line only (LDProtoFlags).
struct FLDAgencyLoss
{
    int64 StartMs = 0;
    int64 EndMs = 0;
    // The share of agency this control takes (10000 = all); overlapping controls count their largest share once.
    int64 WeightBp = 0;
};

struct FLDAgencyParams
{
    // Defaults are the PO-selected C-16 variant: V-Cut, 2.5 s window, 1.4 s threshold, taunt 1.0.
    int64 WindowMs = 2500;
    // Weighted milliseconds of lost agency inside the window that trigger it.
    int64 ThresholdMs = 1400;
    // After a trigger no new hard control lands, and a knockback moves the body without locking its input.
    int64 GuardMs = 1000;
    // The shortest time between two triggers.
    int64 CooldownMs = 6000;
    // The knockback of a chain from which on the push keeps input (a "roll"); a chain continues within the hard-control
    // window after the previous knockback ended.
    int32 RollFrom = 3;
    // V-Cut ends the controls holding the body at the trigger; V-Next only guards against the next ones.
    bool bCut = true;
    // The share of agency a taunt takes (spec §6 weighs it 0.8; C-16 counts it as a full loss).
    int64 TauntWeightBp = 10000;
};

// One contender life's meter.
struct FLDAgencyMeter
{
    TArray<FLDAgencyLoss> Losses;
    int64 GuardUntilMs = 0;
    int64 LastTriggerMs = MIN_int64;
    int32 KnockChain = 0;
    int64 LastKnockEndMs = MIN_int64;
};

// One pending empowered-basic package (spec §10.2): S11, S17 and B12 (C09 later) are separate sources, each holding at
// most one package; the same source re-arming replaces its unused value and expiry, different sources coexist. A landed
// primary basic takes one charge of every live package and adds them into its one primary hit before the critical roll.
struct FLDCombatEmpower
{
    FGuid EffectId;
    // Learned (S11/S17, snapshotted at release) or Component (B12, snapshotted at the dash's completion).
    FLDCombatSourceRef Source;
    // The package in P2 (base + AD/AP shares), fixed when armed.
    int64 AmountP2 = 0;
    int64 ExpiresAtMs = 0;
    // #147: the landed basics this package empowers.
    int32 Charges = 1;
    // The timed bonus (keyed by EffectId) held while charges remain; ended with the last charge.
    bool bChargeBonus = false;
    // Skill branch terms (S11, S17): momentum per empowered basic, breach stacks, a stun on the last charge, certain crits.
    int64 MomentumP2 = 0;
    int32 BreachStacks = 0;
    int64 LastStunMs = 0;
    bool bAlwaysCrit = false;
    // C-09 S17 2B: the empowered basic's windup scale in basis points (10000 = unchanged).
    int64 WindupScaleBp = 10000;
};

// #198 B12: a voluntary dash (the innate D or an active's dash) in flight. It completes naturally at EndMs; a knockback,
// death or a new dash drops it first (a cancelled dash never arms DashComplete effects).
struct FLDCombatVoluntaryDash
{
    FGuid EffectId;
    FLDCombatSourceRef Source;
    FVector StartFootCm = FVector::ZeroVector;
    int64 EndMs = 0;
    bool bClampedStop = false;
    // projectile_return on the dash's release (rule B): once it completes, the caster dashes back to StartFootCm in ReturnMs.
    int64 ReturnMs = 0;
    // A 后撤 that is no dash (dash_back without as_dash) still comes back with 回旋镖, but arms no dash card on completing.
    bool bDashTriggers = true;
};

namespace LDCombatControl
{
    // Matrix: Root blocks the POLICY.RootBlocks actions (Move, Dash as Displacement); Disarm blocks Basic; Silence
    // (#147) blocks Skill; Stun blocks every voluntary action. Expiry is half-open at ExpiresAtMs.
    // Disarm and stun instances reuse FLDCombatRoot: keyed by effect, carrying their source and expiry, so another rule
    // (for example a bonus against bodies this source controls) can read who applied them.
    LOCKDOWN_API bool Blocks(const TArray<FLDCombatRoot>& Roots, const TArray<FLDCombatRoot>& Disarms,
        const TArray<FLDCombatRoot>& Stuns, int64 AtMs, const FLDDemoPolicies& Policies, ELDCombatControlAction Action,
        const TArray<FLDCombatRoot>* Silences = nullptr);
    // ELDCombatControlBlock bits of one status kind, for display only.
    LOCKDOWN_API uint8 DisarmBlockBits();
    LOCKDOWN_API uint8 StunBlockBits();
    LOCKDOWN_API uint8 SilenceBlockBits();
    // Adds a new instance (never renews the same effect); returns whether it was added.
    LOCKDOWN_API bool Apply(TArray<FLDCombatRoot>& Instances, const FLDCombatRoot& Instance, int64 AtMs);
    // Drops expired disarm and stun instances; roots keep their LDTactical rule. Returns whether anything ended.
    LOCKDOWN_API bool ExpireDisarmsAndStuns(TArray<FLDCombatRoot>& Disarms, TArray<FLDCombatRoot>& Stuns, int64 AtMs,
        TArray<FLDCombatRoot>* Silences = nullptr);

    // Arms Package: it replaces the pending package of the same source (its unused charges and expiry) and joins the
    // packages of other sources.
    LOCKDOWN_API void ArmEmpower(TArray<FLDCombatEmpower>& Armed, const FLDCombatEmpower& Package);
    // A landed primary basic at AtMs: drops lapsed packages untaken, takes one charge of every live one (a package ends with
    // its last charge) and returns the taken copies, each with its remaining Charges; OutSumP2 is their summed amount.
    // False only when the sum leaves int64 (nothing is taken then).
    LOCKDOWN_API bool ConsumeEmpowers(TArray<FLDCombatEmpower>& Armed, int64 AtMs, TArray<FLDCombatEmpower>& OutTaken,
        int64& OutSumP2);
    // The windup scale of a basic started at AtMs: the largest of the live packages it will take, 10000 without one.
    LOCKDOWN_API int64 EmpoweredWindupScaleBp(const TArray<FLDCombatEmpower>& Armed, int64 AtMs);
    // Drops lapsed packages (half-open at ExpiresAtMs); true when any ended.
    LOCKDOWN_API bool ExpireEmpowers(TArray<FLDCombatEmpower>& Armed, int64 AtMs);

    // B12: whether Dash, due at AtMs (>= EndMs), completed with a real displacement (its foot moved more than
    // DashDisplacementEpsilonCm from where it started); a dash not yet due never completes.
    LOCKDOWN_API bool DashCompleted(const FLDCombatVoluntaryDash& Dash, int64 AtMs, const FVector& FootCm);
    constexpr double DashDisplacementEpsilonCm = 0.01;

    LOCKDOWN_API bool IsHardControl(ELDControlKind Kind);
    // Duration of a hard control landing at NowMs after the chain's diminishing returns; advances the chain.
    // Non-positive durations are returned unchanged and leave the chain untouched.
    LOCKDOWN_API int64 DiminishHardControl(FLDHardControlChain& Chain, int64 NowMs, int64 DurationMs);

    // C-10 prototype: stun and knockback 1.0, taunt Params.TauntWeightBp (0.8), root 0.5, silence and disarm 0.2, slow 0.
    LOCKDOWN_API int64 AgencyWeightBp(ELDControlKind Kind, const FLDAgencyParams& Params);
    // The weighted loss inside [NowMs - WindowMs, NowMs], in weight-basis-point milliseconds (ms x 10000 at full weight).
    LOCKDOWN_API int64 AgencyLossBpMs(const TArray<FLDAgencyLoss>& Losses, int64 NowMs, int64 WindowMs);
    // Whether a trigger is allowed at NowMs (outside the guard and the cooldown) and the loss has reached the threshold.
    LOCKDOWN_API bool AgencyTriggers(const FLDAgencyMeter& Meter, int64 NowMs, const FLDAgencyParams& Params);
    // The first instant after NowMs at which AgencyTriggers holds if no new control lands; MAX_int64 when never.
    LOCKDOWN_API int64 AgencyDueMs(const FLDAgencyMeter& Meter, int64 NowMs, const FLDAgencyParams& Params);
    // Drops losses that ended before the window.
    LOCKDOWN_API void PruneAgency(FLDAgencyMeter& Meter, int64 NowMs, int64 WindowMs);
    // Advances the knockback chain with a knockback from NowMs to EndMs; true when it rolls (RollFrom-th and later).
    LOCKDOWN_API bool AgencyKnockbackRolls(FLDAgencyMeter& Meter, int64 NowMs, int64 EndMs, const FLDAgencyParams& Params);
    // The hard-control chain window (DiminishHardControl), which also links knockbacks into one chain.
    constexpr int64 HardControlChainWindowMs = 2000;

    constexpr int64 DisplacementWindowMs = 2000;
    constexpr int64 DisplacementSteadyMs = 1000;
    // The share (basis points) a forced displacement at NowMs that travels until EndMs keeps, advancing Chain: 0 while the
    // body stands steady (the push does not land and the chain is untouched). The third push of a window makes the body
    // steady from EndMs for DisplacementSteadyMs and starts a new window. A release that already made a link (Cast, pushing
    // again within its window) keeps that link's share without advancing the chain, also after other releases' links.
    LOCKDOWN_API int64 DiminishDisplacement(FLDDisplacementChain& Chain, int64 NowMs, int64 EndMs,
        const TSharedPtr<FLDCombatCastLedger>& Cast = nullptr);

    constexpr int64 HardControlBudgetWindowMs = 5000;
    constexpr int64 HardControlBudgetMs = 2500;
    constexpr int64 HardControlImmuneMs = 1500;
    // The part of a (diminished) hard control landing at NowMs that the budget allows, recording it: 0 while immune.
    LOCKDOWN_API int64 BudgetHardControl(FLDHardControlBudget& Budget, int64 NowMs, int64 DurationMs);
}
