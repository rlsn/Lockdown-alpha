#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDMatchTimeline.h"

namespace LDTestSchedule
{
// #198: world schedules are field progress T; a field running since T=0 at authority 0 makes T equal NowMs; a rest freezes T
// at NowMs.
inline FLDPublicMatchView ViewAt(int64 NowMs, int64 StartedAtMs, int64 OpenAtMs = 1000000, ELDMatchStage Stage = ELDMatchStage::FinalField)
{
    FLDPublicMatchView View;
    View.Generation = 1;
    View.PublicRevision = 1;
    View.Phase = Stage == ELDMatchStage::Rest ? ELDMatchPhase::Rest : ELDMatchPhase::Development;
    View.ServerNowMs = NowMs;
    View.StartedAtMs = StartedAtMs;
    View.OpenAtMs = OpenAtMs;
    View.Timeline.Generation = View.Generation;
    View.Timeline.Stage = Stage;
    View.Timeline.FieldEndT = -1;
    if (Stage == ELDMatchStage::Rest)
    {
        View.Timeline.Step = ELDRestStep::Build;
        View.Timeline.FieldBaseMs = NowMs;
    }
    return View;
}
}
#endif
