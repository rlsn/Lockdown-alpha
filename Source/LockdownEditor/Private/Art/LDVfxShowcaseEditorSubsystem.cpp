#include "Art/LDVfxShowcaseEditorSubsystem.h"

#include "Art/LDVfxShowcase.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "LevelEditorViewport.h"
#include "Misc/App.h"

void ULDVfxShowcaseEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    LastTickAt = FPlatformTime::Seconds();
    PreviewTick = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ULDVfxShowcaseEditorSubsystem::TickShowcase), .04f);
}

void ULDVfxShowcaseEditorSubsystem::Deinitialize()
{
    FTSTicker::GetCoreTicker().RemoveTicker(PreviewTick);
    PreviewTick.Reset();
    Super::Deinitialize();
}

bool ULDVfxShowcaseEditorSubsystem::TickShowcase(float DeltaSeconds)
{
    const double Now = FPlatformTime::Seconds();
    const float Step = float(Now - LastTickAt);
    LastTickAt = Now;
    if (!GEditor || !FApp::CanEverRender()) { return true; }
    UWorld* World = GEditor->GetEditorWorldContext().World();
    if (!World || World->GetOutermost()->GetFName() != FName(TEXT("/Game/Lockdown/Generated/Maps/特效存放"))) { return true; }

    TArray<FVector, TInlineAllocator<4>> Views;
    for (const FLevelEditorViewportClient* View : GEditor->GetLevelViewportClients())
    {
        if (View && View->IsPerspective() && View->GetWorld() == World)
        {
            Views.Add(View->GetViewLocation());
        }
    }
    for (TActorIterator<ALDVfxShowcase> It(World); It; ++It)
    {
        It->TickEditorPreview(Step, Views);
    }
    return true;
}
