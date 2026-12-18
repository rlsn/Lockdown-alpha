#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/World.h"

namespace LDTestWorld
{
// The bare world most rule tests use: no audio, physics, navigation, AI or FX.
inline UWorld::InitializationValues Bare()
{
    return UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false).CreateNavigation(false)
        .CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
}
}

// One isolated game world for a test scope. With bContext it is also the current world of a new engine context;
// leaving the scope destroys the world, then that context.
struct FLDTestWorld
{
    UWorld* World=nullptr;
    explicit FLDTestWorld(bool bInContext=false,const UWorld::InitializationValues& Values=LDTestWorld::Bare(),FName Name=NAME_None,
        UPackage* Package=nullptr)
        : bContext(bInContext)
    {
        World=UWorld::CreateWorld(EWorldType::Game,false,Name,Package,true,ERHIFeatureLevel::Num,&Values);
        if(World&&bContext){GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);}
    }
    ~FLDTestWorld(){Reset();}
    FLDTestWorld(const FLDTestWorld&)=delete;
    FLDTestWorld& operator=(const FLDTestWorld&)=delete;
    void Reset()
    {
        if(!World){return;}
        World->DestroyWorld(false);
        if(bContext){GEngine->DestroyWorldContext(World);}
        World=nullptr;
    }
private:
    bool bContext=false;
};
#endif
