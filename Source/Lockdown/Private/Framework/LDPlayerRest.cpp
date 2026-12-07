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

void ALDPlayerController::SubmitDailyVote(uint8 Choice)
{
    const ALDGameState* State = GetWorld() ? GetWorld()->GetGameState<ALDGameState>() : nullptr;
    if (!State || OwnerState.Match == 0)
    {
        OnDailyVote.Broadcast(ELDDailyVoteResult::StaleMatch);
        return;
    }
    ServerDailyVote(OwnerState.Match, State->PublicMatch.Daily.Segment, Choice);
}

void ALDPlayerController::ServerDailyVote_Implementation(uint32 Generation, uint8 Segment, uint8 Choice)
{
    ALDGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ALDGameMode>() : nullptr;
    ClientDailyVote(Mode ? Mode->SubmitDailyVote(*this, Generation, Segment, Choice) : ELDDailyVoteResult::NotContender);
}

void ALDPlayerController::ClientDailyVote_Implementation(ELDDailyVoteResult Result)
{
    if (uint8(Result) > uint8(ELDDailyVoteResult::BadChoice))
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_DAILY_VOTE_RESULT_MALFORMED value=%u"), uint32(Result));
        return;
    }
    OnDailyVote.Broadcast(Result);
}