#include "Framework/LDPlayerController.h"
#include "Core/LDLog.h"
#include "Framework/LDGameMode.h"
#include "Engine/World.h"

void ALDPlayerController::SubmitRestReady(bool bReady)
{
    const ALDGameState* State = GetWorld() ? GetWorld()->GetGameState<ALDGameState>() : nullptr;
    if (!State || OwnerState.Match == 0)
    {
        OnRestReady.Broadcast(ELDRestReadyResult::StaleMatch);
        return;
    }
    const FLDTimelineView& View = State->PublicMatch.Timeline;
    ServerRestReady(OwnerState.Match, View.RestIndex, View.StepStartedAtMs, bReady);
}

void ALDPlayerController::ServerRestReady_Implementation(uint32 Generation, uint8 RestIndex, int64 StartedAtMs, bool bReady)
{
    ALDGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ALDGameMode>() : nullptr;
    ClientRestReady(Mode ? Mode->SubmitRestReady(*this, Generation, RestIndex, StartedAtMs, bReady) : ELDRestReadyResult::NotContender);
}

void ALDPlayerController::ClientRestReady_Implementation(ELDRestReadyResult Result)
{
    if (uint8(Result) > uint8(ELDRestReadyResult::Withdrawn))
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_REST_READY_RESULT_MALFORMED value=%u"), uint32(Result));
        return;
    }
    OnRestReady.Broadcast(Result);
}