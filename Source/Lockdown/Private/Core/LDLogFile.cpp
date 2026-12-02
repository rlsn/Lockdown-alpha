#include "Core/LDLogFile.h"
#include "Core/LDLog.h"
#include "Framework/LDDemoEntry.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformProperties.h"
#include "Internationalization/Regex.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/OutputDeviceFile.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace LDLogFileDetail
{
    TUniquePtr<FOutputDeviceFile> Device;

    bool IsProduct(const FString& Product)
    {
        const FRegexPattern Pattern(TEXT("^[0-9]+\\.[0-9]+\\.[0-9]+$"));
        FRegexMatcher Matcher(Pattern, Product);
        return Matcher.FindNext() && Matcher.GetMatchEnding() == Product.Len();
    }
}

bool LDLogFile::ShouldWrite(const TCHAR* CommandLine, bool bCommandlet)
{
    FString Explicit;
    return !bCommandlet && !FParse::Param(CommandLine, TEXT("unattended"))
        && !FParse::Value(CommandLine, TEXT("abslog="), Explicit);
}

FString LDLogFile::FileName(const FString& Product, const FDateTime& StartedUtc, uint32 ProcessId)
{
    return FString::Printf(TEXT("Lockdown-%s-%s-%u.log"), LDLogFileDetail::IsProduct(Product) ? *Product : TEXT("unknown"),
        *StartedUtc.ToString(TEXT("%Y%m%dT%H%M%SZ")), ProcessId);
}

bool LDLogFile::IsOwnedName(const FString& Name)
{
    const FRegexPattern Pattern(TEXT("^Lockdown-(?:[0-9]+\\.[0-9]+\\.[0-9]+|unknown)-[0-9]{8}T[0-9]{6}Z-[0-9]+\\.log$"));
    FRegexMatcher Matcher(Pattern, Name);
    return Matcher.FindNext() && Matcher.GetMatchEnding() == Name.Len();
}

TArray<FString> LDLogFile::Expired(const TArray<FEntry>& Files, const FDateTime& NowUtc, const FString& Current)
{
    const FDateTime Cutoff = NowUtc - FTimespan::FromDays(RetentionDays);
    TArray<FString> Out;
    for (const FEntry& File : Files)
    {
        if (File.ModifiedUtc < Cutoff && IsOwnedName(File.Name) && !File.Name.Equals(Current, ESearchCase::IgnoreCase))
        {
            Out.Add(File.Name);
        }
    }
    return Out;
}

void LDLogFile::Start()
{
    FString Product, VersionError;
    if (!LDDemoEntry::ReadProductVersion(Product, VersionError)) { Product = TEXT("unknown"); }
    bool bReleaseBuild = false;
    GConfig->GetBool(TEXT("Lockdown.Build"), TEXT("bReleaseBuild"), bReleaseBuild, GGameIni);
    FString Commit;
    bool bDirtyKnown = false, bDirty = false;
    LDLog::SourceRevision(Commit, bDirtyKnown, bDirty);
    const TCHAR* Channel = FPlatformProperties::RequiresCookedData() ? TEXT("packaged") : GIsEditor ? TEXT("editor") : TEXT("game");

    FString Path = TEXT("-");
    TArray<FString> Failed;
    int32 Pruned = 0;
    if (ShouldWrite(FCommandLine::Get(), IsRunningCommandlet()))
    {
        const FString Directory = FPaths::Combine(FPlatformProcess::UserHomeDir(), DirectoryName);
        IFileManager& Files = IFileManager::Get();
        const FString Name = FileName(Product, FDateTime::UtcNow(), FPlatformProcess::GetCurrentProcessId());
        if (Files.MakeDirectory(*Directory, true))
        {
            const FString Wanted = FPaths::Combine(Directory, Name);
            LDLogFileDetail::Device = MakeUnique<FOutputDeviceFile>(*Wanted, true, false, false);
            if (LDLogFileDetail::Device->IsOpened())
            {
                Path = LDLogFileDetail::Device->GetFilename();
                GLog->AddOutputDevice(LDLogFileDetail::Device.Get());
            }
            else
            {
                LDLogFileDetail::Device->TearDown();
                LDLogFileDetail::Device.Reset();
                UE_LOG(LogLDMatch, Warning, TEXT("LD_LOG_FILE_FAILED file=%s"), *LDLog::Quote(Wanted));
            }

            TArray<FEntry> Entries;
            Files.IterateDirectoryStat(*Directory, [&Entries](const TCHAR* Found, const FFileStatData& Stat)
            {
                if (!Stat.bIsDirectory) { Entries.Add({FPaths::GetCleanFilename(Found), Stat.ModificationTime}); }
                return true;
            });
            for (const FString& Old : Expired(Entries, FDateTime::UtcNow(), Name))
            {
                // A file still open by another running copy cannot be deleted; it is retried at the next start.
                if (Files.Delete(*FPaths::Combine(Directory, Old), false, false, true)) { ++Pruned; }
                else { Failed.Add(Old); }
            }
        }
        else
        {
            UE_LOG(LogLDMatch, Warning, TEXT("LD_LOG_FILE_FAILED directory=%s"), *LDLog::Quote(Directory));
        }
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_LOG_HEADER product=%s build=%s commit=%s dirty=%s channel=%s shared_log=%s pruned=%d"),
        *Product, bReleaseBuild ? TEXT("release") : TEXT("dev"), *Commit,
        bDirtyKnown ? (bDirty ? TEXT("1") : TEXT("0")) : TEXT("unknown"), Channel, *LDLog::Quote(Path), Pruned);
    for (const FString& Old : Failed)
    {
        UE_LOG(LogLDMatch, Display, TEXT("LD_LOG_PRUNE_SKIPPED file=%s"), *LDLog::Quote(Old));
    }
}

void LDLogFile::Stop()
{
    if (!LDLogFileDetail::Device) { return; }
    if (GLog) { GLog->RemoveOutputDevice(LDLogFileDetail::Device.Get()); }
    LDLogFileDetail::Device->TearDown();
    LDLogFileDetail::Device.Reset();
}
