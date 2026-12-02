#include "Core/LDLogFile.h"
#include "Modules/ModuleManager.h"

class FLockdownModule : public FDefaultGameModuleImpl
{
public:
    virtual void StartupModule() override { LDLogFile::Start(); }
    virtual void ShutdownModule() override { LDLogFile::Stop(); }
};

IMPLEMENT_PRIMARY_GAME_MODULE(FLockdownModule, Lockdown, "Lockdown");
