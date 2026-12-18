#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

// Shared, stateless probe helpers. Always call them qualified: unity builds merge the probe files, and their locals would
// otherwise hide these names.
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

// Appends a check row with the fields id (only when given), name and passed, in that order; the caller may add more.
inline TSharedRef<FJsonObject> AddCheck(TArray<TSharedPtr<FJsonValue>>& CheckRows, const FString& CheckName, bool bCheckPassed,
    const TCHAR* CheckId = nullptr)
{
    const TSharedRef<FJsonObject> CheckEntry = MakeShared<FJsonObject>();
    if (CheckId) { CheckEntry->SetStringField(TEXT("id"), CheckId); }
    CheckEntry->SetStringField(TEXT("name"), CheckName);
    CheckEntry->SetBoolField(TEXT("passed"), bCheckPassed);
    CheckRows.Add(MakeShared<FJsonValueObject>(CheckEntry));
    return CheckEntry;
}

// Publishes a role barrier: ReadyMarker with "ready": true appended.
inline bool PublishReady(const FString& File, const TSharedRef<FJsonObject>& ReadyMarker = MakeShared<FJsonObject>())
{
    ReadyMarker->SetBoolField(TEXT("ready"), true);
    return Publish(ReadyMarker, File);
}

// The JSON object stored in File, or null when it is missing or malformed.
inline TSharedPtr<FJsonObject> Load(const FString& File)
{
    FString LoadedText;
    TSharedPtr<FJsonObject> LoadedObject;
    if (!FFileHelper::LoadFileToString(LoadedText, *File)
        || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(LoadedText), LoadedObject)) { return nullptr; }
    return LoadedObject;
}

inline const TCHAR* const HostAndClients[] = {TEXT("Host"), TEXT("Client1"), TEXT("Client2")};

inline bool IsHostOrClient(const FString& CandidateRole)
{
    for (const TCHAR* KnownRole : HostAndClients)
    {
        if (CandidateRole == KnownRole) { return true; }
    }
    return false;
}

// True once every role has published its Role + Suffix barrier under Directory.
template <typename RoleRange>
bool AllPublished(const FString& BarrierDirectory, const RoleRange& BarrierRoles, const TCHAR* BarrierSuffix)
{
    for (const auto& BarrierRole : BarrierRoles)
    {
        if (!FPaths::FileExists(FPaths::Combine(BarrierDirectory, FString(BarrierRole) + BarrierSuffix))) { return false; }
    }
    return true;
}

// Whether a path from the command line resolves inside the project's Artifacts directory.
inline bool IsUnderArtifacts(const FString& CandidatePath)
{
    return FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(CandidatePath),
        FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), TEXT("Artifacts")));
}

// Reads the optional <Prefix>Timeout= and the required <Prefix>Output= and <Prefix>Role=; false unless both are present and
// the output resolves inside Artifacts. Each probe still bounds its own role and timeout.
inline bool ReadRoleArguments(const TCHAR* ArgumentPrefix, FString& OutDirectory, FString& OutRole, int32& InOutTimeout)
{
    const FString ArgumentKey(ArgumentPrefix);
    FParse::Value(FCommandLine::Get(), *(ArgumentKey + TEXT("Timeout=")), InOutTimeout);
    return FParse::Value(FCommandLine::Get(), *(ArgumentKey + TEXT("Output=")), OutDirectory)
        && FParse::Value(FCommandLine::Get(), *(ArgumentKey + TEXT("Role=")), OutRole)
        && IsUnderArtifacts(OutDirectory);
}
}