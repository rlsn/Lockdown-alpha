#include "Audio/LDMusicSelection.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDPacingTypes.h"
#include "Misc/Crc.h"

namespace
{
    // The area and weather beds play in a rest, a field segment and the final field of a known room state.
    bool BedsPlay(const FLDMusicInput& Input)
    {
        if (Input.bFrontend || !Input.Public || Input.Public->Generation == 0) { return false; }
        const ELDMatchPhase Phase = Input.Public->Phase;
        return Phase == ELDMatchPhase::Rest || Phase == ELDMatchPhase::Development || Phase == ELDMatchPhase::CaptureOpen;
    }
}

ELDMusicTrack LDAudio::FarmTrack(uint32 Generation, uint8 FieldSegment)
{
    static constexpr ELDMusicTrack Farms[] = { ELDMusicTrack::Farm, ELDMusicTrack::Escalation, ELDMusicTrack::Farm1,
        ELDMusicTrack::Farm2, ELDMusicTrack::Farm3 };
    constexpr uint32 Count = UE_ARRAY_COUNT(Farms);
    // A stride coprime with the (prime) loop count walks distinct loops from a match-seeded first one.
    const uint32 Seed = FCrc::MemCrc32(&Generation, sizeof(Generation));
    const uint32 First = Seed % Count, Stride = 1 + (Seed / Count) % (Count - 1);
    return Farms[(First + Stride * FieldSegment) % Count];
}

ELDAmbience LDAudio::SelectAmbience(const FLDMusicInput& Input, const FVector2D& Listener, TConstArrayView<FLDAmbienceMarker> Markers)
{
    if (!BedsPlay(Input)) { return ELDAmbience::Count; }
    ELDAmbience Best = ELDAmbience::Street;
    double BestSq = TNumericLimits<double>::Max();
    for (const FLDAmbienceMarker& Marker : Markers)
    {
        const double Sq = FVector2D::DistSquared(Marker.At, Listener);
        if (Sq < BestSq && Marker.Ambience < ELDAmbience::Count) { BestSq = Sq; Best = Marker.Ambience; }
    }
    return Best;
}

ELDAudioCue LDAudio::WeatherCue(ELDDailyModifier Modifier)
{
    switch (Modifier)
    {
    case ELDDailyModifier::Rain: return ELDAudioCue::WeatherRain;
    case ELDDailyModifier::Cold: return ELDAudioCue::WeatherCold;
    case ELDDailyModifier::Typhoon: return ELDAudioCue::WeatherTyphoon;
    case ELDDailyModifier::Heat: return ELDAudioCue::WeatherHeat;
    default: return ELDAudioCue::None;
    }
}

void LDAudio::SelectWeather(const FLDMusicInput& Input, TArray<ELDAudioCue>& Out)
{
    Out.Reset();
    if (!BedsPlay(Input)) { return; }
    for (const ELDDailyModifier Modifier : Input.Public->DailyModifiers)
    {
        const ELDAudioCue Cue = WeatherCue(Modifier);
        if (Cue != ELDAudioCue::None) { Out.AddUnique(Cue); }
    }
}

FLDMusicRequest LDAudio::SelectMusic(const FLDMusicInput& Input)
{
    FLDMusicRequest Request;
    auto Decide = [&Request](ELDMusicTrack Track, float StartSec = 0.f)
    {
        Request.bDecided = true;
        Request.Track = Track;
        Request.StartSec = StartSec;
        return Request;
    };
    if (Input.bFrontend) { return Decide(ELDMusicTrack::Menu); }
    const FLDPublicMatchView* Public = Input.Public;
    if (!Public || Public->Generation == 0) { return Request; }
    const FLDTimelineView& Timeline = Public->Timeline;
    // A stage's track, joined at the time since the stage started (StartedAtMs, 0 = unknown), silent from the fade before
    // its scheduled end (EndsAtMs, 0 or MAX_int64 = none).
    auto Stage = [&](ELDMusicTrack Track, int64 StartedAtMs, int64 EndsAtMs)
    {
        if (Input.bClock && EndsAtMs > 0 && EndsAtMs < MAX_int64 && Input.NowMs >= EndsAtMs - int64(MusicFadeOutSec * 1000.f))
        { return Decide(ELDMusicTrack::None); }
        return Decide(Track, Input.bClock && StartedAtMs > 0 ? float(FMath::Max<int64>(0, Input.NowMs - StartedAtMs)) / 1000.f : 0.f);
    };
    switch (Public->Phase)
    {
    case ELDMatchPhase::Lobby:
    case ELDMatchPhase::Starting:
    case ELDMatchPhase::Resetting:
        return Decide(ELDMusicTrack::Menu);
    case ELDMatchPhase::Rest:
        // The build step can end early (everyone ready); the return countdown ends on schedule unless it is paused.
        return Stage(ELDMusicTrack::Rest, Timeline.Step == ELDRestStep::Build ? Timeline.StepStartedAtMs : 0,
            Timeline.Step == ELDRestStep::Return && !Timeline.bCountdownPaused ? Timeline.StepEndsAtMs : 0);
    case ELDMatchPhase::Development:
        // Without the clock or a published segment start the offset is unknown, so nothing changes.
        if (!Input.bClock || Timeline.FieldStartedAtMs <= 0) { return Request; }
        return Stage(FarmTrack(Public->Generation, Timeline.FieldSegment), Timeline.FieldStartedAtMs, Timeline.StepEndsAtMs);
    case ELDMatchPhase::CaptureOpen:
        return Stage(ELDMusicTrack::Final, Public->Showdown.bStarted ? Public->Showdown.StartedAtMs : 0,
            Public->Showdown.bStarted ? Public->Showdown.EndsAtMs : 0);
    case ELDMatchPhase::Results:
    case ELDMatchPhase::Closing:
    case ELDMatchPhase::Faulted:
        return Decide(ELDMusicTrack::None);
    }
    return Request;
}
