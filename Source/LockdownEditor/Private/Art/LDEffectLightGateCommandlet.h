#pragma once
#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "LDEffectLightGateCommandlet.generated.h"

// -run=LDEffectLightGate gives every Niagara system under /Game that holds a light renderer a User.LDLightOn switch
// (LDImpactFx::EffectLightParameter, default on): each emitter with a light renderer writes Particles.LDLightOn from it at spawn
// and update, and its light renderers render only while it is on (the renderer's own enabled override, set by reflection so an
// engine without it reports instead of failing the build). The runtime (ULDImpactFxSubsystem::BudgetEffectLights) keeps at
// most LDImpactFx::MaxEffectLights systems lit. Nothing else in a system changes. Idempotent: a system already holding the
// switch is left as it is. -Dump only lists the systems and light renderers it would change (LD_EFFECT_LIGHT_DUMP).
UCLASS()
class ULDEffectLightGateCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    ULDEffectLightGateCommandlet();
    virtual int32 Main(const FString& Params) override;
};
