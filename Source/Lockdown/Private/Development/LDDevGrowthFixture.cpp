#include "Development/LDDevGrowthFixture.h"
#include "Core/LDLog.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "Framework/LDGameMode.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

bool LDDevGrowthFixture::IsSwitchPresent()
{
    static const bool bSwitch = FParse::Param(FCommandLine::Get(), TEXT("LDDevGrowthFixture"));
    return bSwitch;
}

bool LDDevGrowthFixture::Admit(const UWorld* World, FString& Error)
{
    Error.Reset();
    const ALDGameMode* Mode = World ? World->GetAuthGameMode<ALDGameMode>() : nullptr;
    if (!IsSwitchPresent() && !(Mode && Mode->IsRuntimeDevTestEnabled()))
    {
        Error = TEXT("Testing is off: use -LDDevGrowthFixture or let the Host enable the in-game test menu.");
        return false;
    }
    if (!World || World->GetNetMode() == NM_Client || !Mode || !Mode->IsDemoRoom())
    {
        Error = TEXT("The DEV growth fixture acts only on the authority of a Demo room.");
        return false;
    }
    return true;
}

bool LDDevGrowthFixture::AdmitsLevelCards(bool bSwitchPresent, bool bEvaluationArmed, bool bEvaluationAI)
{
    return bEvaluationArmed ? bEvaluationAI : bSwitchPresent;
}

#endif
