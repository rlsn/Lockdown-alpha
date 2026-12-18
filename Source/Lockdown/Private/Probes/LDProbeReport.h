#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonSerializer.h"

namespace LDProbeReport
{
// Publishes a probe report or barrier: UTF-8 without BOM to File.tmp, then one move onto File, so a script that polls for
// File never reads a partial or differently encoded report.
inline bool Publish(const TSharedRef<FJsonObject>& Value, const FString& File)
{
    FString Json;
    const FString Temporary = File + TEXT(".tmp");
    return FJsonSerializer::Serialize(Value, TJsonWriterFactory<>::Create(&Json))
        && FFileHelper::SaveStringToFile(Json, *Temporary, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)
        && IFileManager::Get().Move(*File, *Temporary, true, true);
}
}
