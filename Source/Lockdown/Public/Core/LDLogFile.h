#pragma once

#include "CoreMinimal.h"

// The shared game log (docs/DEVELOPMENT.md, playtest troubleshooting): every ordinary run, whether packaged, launched by a
// script or played in the editor, also writes its whole log to <user home>/.FogPortLog, one file per process named after
// the product version. A run whose log path was chosen explicitly (-abslog, every scenario and test runner), a commandlet
// or an unattended run keeps only its own log. Startup deletes this feature's files not written for RetentionDays.
namespace LDLogFile
{
    inline constexpr int32 RetentionDays = 30;
    inline constexpr const TCHAR* DirectoryName = TEXT(".FogPortLog");

    // True when this process should write the shared log; false for commandlets, unattended runs and an explicit -abslog.
    LOCKDOWN_API bool ShouldWrite(const TCHAR* CommandLine, bool bCommandlet);
    // Lockdown-<product>-<yyyyMMddTHHmmssZ>-<pid>.log; an empty or invalid product reads "unknown".
    LOCKDOWN_API FString FileName(const FString& Product, const FDateTime& StartedUtc, uint32 ProcessId);
    // Whether a file name has the FileName shape, the only files the retention sweep may delete.
    LOCKDOWN_API bool IsOwnedName(const FString& Name);

    struct FEntry
    {
        FString Name;
        FDateTime ModifiedUtc;
    };
    // The owned files, other than Current, last written more than RetentionDays before NowUtc.
    LOCKDOWN_API TArray<FString> Expired(const TArray<FEntry>& Files, const FDateTime& NowUtc, const FString& Current);

    // Opens the shared log for this process when ShouldWrite, sweeps expired files and logs LD_LOG_HEADER (product
    // version, release or dev build, source revision, channel and the shared log path, "-" when not written).
    void Start();
    void Stop();
}
