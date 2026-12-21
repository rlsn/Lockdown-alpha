#pragma once
#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "LDFireJetSpreadCommandlet.generated.h"

// -run=LDFireJetSpread gives the authored fire floor jet (NS_Fire_Jet_Trial, LDImpactFx::FireJetPath) a User.Spread scale
// (PO 2026-12-20: the floor's flames read about five times its damage area; its particles' sizes and speeds are absolute, so
// the component's scale never shrank them): every emitter multiplies each new particle's sprite size, speed and offset from
// the system by User.Spread at the end of its spawn script, and the runtime sets it from the floor's radius. Idempotent: a jet
// that already holds User.Spread is left as it is. -Dump only logs the emitters' topology and data (LD_FIRE_JET_DUMP).
UCLASS()
class ULDFireJetSpreadCommandlet : public UCommandlet
{
    GENERATED_BODY()
public:
    ULDFireJetSpreadCommandlet();
    virtual int32 Main(const FString& Params) override;
};
