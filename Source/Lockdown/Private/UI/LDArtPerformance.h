#pragma once

#include "CoreMinimal.h"

class ULocalPlayer;

namespace LDArtPerformance
{
    inline constexpr double SampleIntervalSeconds=.2;

    FString ReadText(const ULocalPlayer* Player);
}
