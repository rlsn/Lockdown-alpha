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
    Value.SprayFloorsMs = Content.ShowdownSprayRatchetMs;
    Value.DurationMs = Content.ShowdownDurationMs;
    Value.CooldownMs = Content.TurfCooldownMs;
    Value.RespawnMs = Content.TurfRespawnMs;
    Value.DeliverMs = Content.TurfDeliverMs;
    Value.EmblemLifeMs = Content.TurfEmblemLifeMs;
    Value.EmblemPickupFloorMs = Content.ShowdownEmblemPickupFloorMs;
    Value.WinScore = int32(FMath::Clamp<int64>(Content.TurfWinScore, 0, 9));
    Value.DeliveryRadiusCm = Cm(Content.TurfDeliveryRadiusCm);
    Value.PickupRadiusCm = Cm(Content.TurfPickupRadiusCm);
    Value.SprayPoints = Content.TurfSprayPoints;
    Value.SprayPointCap = Content.TurfSprayPointCap;
    Value.MintShieldMaxHPBp = Content.TurfMintShieldMaxHPBp;
    Value.MintShieldMs = Content.TurfMintShieldMs;
    if (!Value.Validate(Error)) { return false; }
    Out = Value;
    return true;
}

bool FLDShowdownParameters::Validate(FString& Error) const
{
    bool bFloors = SprayFloorsMs.Num() == 2;
    for (int32 Index = 0; bFloors && Index < SprayFloorsMs.Num(); ++Index)
    {
        bFloors = SprayFloorsMs[Index] > (Index > 0 ? SprayFloorsMs[Index - 1] : 0) && SprayFloorsMs[Index] < SprayMs;
    }
    if (UnlockDelayMs < 0 || SprayMs <= 0 || !bFloors || DurationMs <= UnlockDelayMs || DurationMs > MAX_int32
        || UnlockDelayMs + SprayMs > DurationMs || CooldownMs <= 0 || RespawnMs <= 0 || DeliverMs <= 0
        || EmblemLifeMs <= DeliverMs || EmblemPickupFloorMs < 0 || EmblemPickupFloorMs > EmblemLifeMs || WinScore <= 0 || !(DeliveryRadiusCm > 0) || !(PickupRadiusCm > 0)
        || SprayPoints <= 0 || SprayPointCap <= 0 || MintShieldMaxHPBp <= 0 || MintShieldMaxHPBp > 10000 || MintShieldMs <= 0)
    {
        Error = TEXT("Invalid Turf Rush spray, floor, emblem, delivery, respawn, score, reward or shield configuration.");
        return false;
    }
    Error.Reset();
    return true;
}
