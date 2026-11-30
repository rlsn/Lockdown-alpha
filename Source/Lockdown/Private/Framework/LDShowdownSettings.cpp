#include "Framework/LDShowdownSettings.h"
#include "Development/LDDemoContentDefinitions.h"

namespace
{
    double Cm(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; }
}

bool FLDShowdownParameters::FromContent(const FLDDemoContentParameters& Content, FLDShowdownParameters& Out, FString& Error)
{
    FLDShowdownParameters Value;
    Value.UnlockDelayMs = Content.ShowdownUnlockDelayMs;
    Value.SprayMs = Content.CaptureSprayMs;
    Value.GuardMs = Content.CaptureGuardMs;
    Value.DurationMs = Content.ShowdownDurationMs;
    Value.CooldownMs = Content.TurfCooldownMs;
    Value.RespawnMs = Content.TurfRespawnMs;
    Value.DeliverMs = Content.TurfDeliverMs;
    Value.DropKeepMs = Content.TurfDropKeepMs;
    Value.WinScore = int32(FMath::Clamp<int64>(Content.TurfWinScore, 0, 9));
    Value.DeliveryRadiusCm = Cm(Content.TurfDeliveryRadiusCm);
    Value.PickupRadiusCm = Cm(Content.TurfPickupRadiusCm);
    if (!Value.Validate(Error)) { return false; }
    Out = Value;
    return true;
}

bool FLDShowdownParameters::Validate(FString& Error) const
{
    if (UnlockDelayMs < 0 || SprayMs <= 0 || GuardMs <= 0 || DurationMs <= UnlockDelayMs || DurationMs > MAX_int32
        || UnlockDelayMs + SprayMs + GuardMs > DurationMs || CooldownMs <= 0 || RespawnMs <= 0 || DeliverMs <= 0
        || DropKeepMs <= DeliverMs || WinScore <= 0 || !(DeliveryRadiusCm > 0) || !(PickupRadiusCm > 0))
    {
        Error = TEXT("Invalid Turf Rush turf, delivery, drop, respawn or score configuration.");
        return false;
    }
    Error.Reset();
    return true;
}
