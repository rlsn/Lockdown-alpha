#include "LDDemoAudioImportCommandlet.h"
#include "LDEditorLog.h"
#include "LDDemoAudioImport.h"
#include "Misc/Parse.h"

ULDDemoAudioImportCommandlet::ULDDemoAudioImportCommandlet()
{
    // A client: as a dedicated server the linker would drop the Niagara emitters whose audio slots the effect scan checks.
    IsClient = true;
    IsEditor = true;
    LogToConsole = true;
}

int32 ULDDemoAudioImportCommandlet::Main(const FString& Params)
{
    const bool bValidate = FParse::Param(*Params, TEXT("Validate"));
    FString Error;
    if (!(bValidate ? LDDemoAudioImport::Validate(Error) : LDDemoAudioImport::Import(Error)))
    {
        UE_LOG(LogLDEditor, Error, TEXT("LD_DEMO_AUDIO_REJECTED %s"), *Error);
        return 1;
    }
    if (!bValidate && !LDDemoAudioImport::Validate(Error))
    {
        UE_LOG(LogLDEditor, Error, TEXT("LD_DEMO_AUDIO_REJECTED Saved audio assets do not validate: %s"), *Error);
        return 1;
    }
    UE_LOG(LogLDEditor, Display, TEXT("LD_DEMO_AUDIO_SUCCESS %s: CC0/CC BY and generated original sources, owner-supplied music, cue and skill takes, catalog, bus classes and user mix validated."),
        bValidate ? TEXT("Validate") : TEXT("Import"));
    return 0;
}
