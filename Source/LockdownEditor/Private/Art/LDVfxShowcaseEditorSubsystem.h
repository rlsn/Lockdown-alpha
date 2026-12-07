#pragma once

#include "Containers/Ticker.h"
#include "EditorSubsystem.h"
#include "LDVfxShowcaseEditorSubsystem.generated.h"

UCLASS()
class ULDVfxShowcaseEditorSubsystem : public UEditorSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

private:
    bool TickShowcase(float DeltaSeconds);
    FTSTicker::FDelegateHandle PreviewTick;
    double LastTickAt = 0.;
};
