#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
class UWorld;

// DEV-only growth fixture for owned-connection scenarios. It exists only in builds with automation tests, acts only on
// the authority of a process started with -LDDevGrowthFixture and has no RPC: a Host DEV probe calls
// ALDGrowthDirector::DevGrantReward in an open match, directly on the game thread.
// It never changes how a reward is committed, and it is not a play mode.
// The same switch admits the owner-only DEV test commands (LDDevTestProtocol.h, ALDGrowthDirector::QueueDevTest): the
// fixture entries above stay Host-only, while a DEV test command reaches the authority through its owning connection's RPC
// and only ever acts on that connection's own contender.
enum class ELDDevGrantStatus : uint8
{
    Unknown,  // no grant with this ticket in the current match
    Pending,  // queued for the next Transactions phase
    Granted,  // committed through the reward composite
    Rejected, // refused by that commit; nothing changed
};

namespace LDDevGrowthFixture
{
    // The process switch -LDDevGrowthFixture, read once.
    LOCKDOWN_API bool IsSwitchPresent();
    // The switch is present and World is the authority of a Demo room. Error explains every refusal.
    LOCKDOWN_API bool Admit(const UWorld* World, FString& Error);
    // Who may receive named level cards (ALDGrowthDirector::DevGrantEvaluationReward): while an evaluation is armed, only its
    // AI slots; otherwise any contender, but only under the -LDDevGrowthFixture switch (the in-game test menu never does).
    LOCKDOWN_API bool AdmitsLevelCards(bool bSwitchPresent, bool bEvaluationArmed, bool bEvaluationAI);
}
#endif
