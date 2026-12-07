#pragma once
#include "CoreMinimal.h"
#include "Audio/LDAudioTypes.h"

struct FLDPublicMatchView;
enum class ELDDailyModifier : uint8;

// What the local music should be this frame. Its only inputs are whether the local world is the frontend, the room-public
// match view and the shared authority clock: no owner, unit or actor state.
struct FLDMusicInput
{
    bool bFrontend = false;
    // Null, or generation 0, while the room state has not arrived yet.
    const FLDPublicMatchView* Public = nullptr;
    bool bClock = false;
    int64 NowMs = 0;
};

struct FLDMusicRequest
{
    // False keeps whatever plays now: the room state (or, in a field, the clock) is not known yet, so the menu loop
    // carries on through the travel into the lobby instead of stopping for a frame.
    bool bDecided = false;
    ELDMusicTrack Track = ELDMusicTrack::None;
    // Offset into the track if it starts now: the time since its stage started, so a late start joins the loop where
    // everyone else hears it. Zero when that start is unknown.
    float StartSec = 0.f;
    bool operator==(const FLDMusicRequest& Other) const
    { return bDecided == Other.bDecided && Track == Other.Track && StartSec == Other.StartSec; }
};

// An ambience marker of the level (ALDLayoutPoint with a place name or an ambience): its plan position and its bed.
struct FLDAmbienceMarker
{
    FVector2D At = FVector2D::ZeroVector;
    ELDAmbience Ambience = ELDAmbience::Street;
};

namespace LDAudio
{
    // One looping track per stage. Frontend, lobby, start and reset: Menu. A rest: Rest. A timed field segment: its farm
    // loop (FarmTrack). The final field: Final. Results, closing and a fault: no music, so the result jingle stands alone.
    // A stage with a scheduled end (a field segment, the rest's return countdown, the final field) asks for no music
    // MusicFadeOutSec before it, so its track has faded out by the time the next stage starts.
    LOCKDOWN_API FLDMusicRequest SelectMusic(const FLDMusicInput& Input);
    // The farm loop of a timed field segment (0-2): one of Farm, Escalation and Farm1-3, picked from the match generation so
    // every client hears the same one, and never the same loop in two segments of a match.
    LOCKDOWN_API ELDMusicTrack FarmTrack(uint32 Generation, uint8 FieldSegment);
    // The local ambience bed. A rest, a field segment and the final field play the bed of the marker nearest Listener (plan
    // distance, the rule that names spawn points after places), Street without markers; any other phase, the frontend or an
    // unknown room state plays none (Count). Like the music it reads no owner, unit or actor state: the listener is the
    // local view.
    LOCKDOWN_API ELDAmbience SelectAmbience(const FLDMusicInput& Input, const FVector2D& Listener, TConstArrayView<FLDAmbienceMarker> Markers);
    // The weather bed of a daily modifier: Rain, Cold, Typhoon and Heat have one; every other modifier has none (None).
    LOCKDOWN_API ELDAudioCue WeatherCue(ELDDailyModifier Modifier);
    // The weather beds to layer over the area bed: one per weather modifier of the match, in the public modifier order,
    // whenever an area bed plays (SelectAmbience); none otherwise, and none on a day without a weather modifier.
    LOCKDOWN_API void SelectWeather(const FLDMusicInput& Input, TArray<ELDAudioCue>& Out);
}
