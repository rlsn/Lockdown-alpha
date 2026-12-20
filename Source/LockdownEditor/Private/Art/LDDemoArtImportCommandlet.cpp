#include "LDDemoArtImportCommandlet.h"
#include "LDEditorLog.h"
#include "LDDemoArtImport.h"
#include "LDDemoUIImageImport.h"
#include "LDDemoPostProcessImport.h"
#include "LDDemoVfxImport.h"
#include "LDStaticSceneEditor.h"
#include "Misc/Parse.h"

ULDDemoArtImportCommandlet::ULDDemoArtImportCommandlet()
{
    // A client: as a dedicated server the linker would drop the master materials' expressions.
    IsClient = true;
    IsEditor = true;
    LogToConsole = true;
}

int32 ULDDemoArtImportCommandlet::Main(const FString& Params)
{
    const bool bValidate = FParse::Param(*Params, TEXT("Validate"));
    // -UI imports only the UI images (backgrounds and icons); the body and prop art is left as it is and still validated.
    const bool bUI = FParse::Param(*Params, TEXT("UI"));
    // -VFX imports only the hit-effect masks and rebuilds their materials; everything else is left and still validated.
    const bool bVfx = FParse::Param(*Params, TEXT("VFX"));
    // -Props re-imports only the props and dressing props; bodies and the saved-map decorations stay as they are.
    const bool bProps = FParse::Param(*Params, TEXT("Props"));
    const bool bBasketball = FParse::Param(*Params,TEXT("Basketball"));
    // -PostProcess builds only the importer-built post-process materials (LDDemoPostProcessImport); everything else is left and still validated.
    const bool bPostProcess = FParse::Param(*Params, TEXT("PostProcess"));
    FString Error;
    FString ExportPath;
    if (FParse::Value(*Params, TEXT("ExportStaticScene="), ExportPath))
    {
        if (bValidate || bUI || bVfx || bPostProcess || ExportPath.IsEmpty()) { UE_LOG(LogLDEditor, Error, TEXT("LD_STATIC_SCENE_REJECTED Export is exclusive and needs an output path.")); return 1; }
        if (!LDStaticSceneEditor::Export(ExportPath, Error)) { UE_LOG(LogLDEditor, Error, TEXT("LD_STATIC_SCENE_REJECTED %s"), *Error); return 1; }
        UE_LOG(LogLDEditor, Display, TEXT("LD_STATIC_SCENE_EXPORTED %s"), *ExportPath); return 0;
    }
    if (int32(bValidate) + int32(bUI) + int32(bVfx) + int32(bProps) + int32(bBasketball) + int32(bPostProcess) > 1)
    {
        UE_LOG(LogLDEditor, Error, TEXT("LD_DEMO_ART_REJECTED -Validate, -UI, -VFX, -Props, -Basketball and -PostProcess are exclusive."));
        return 1;
    }
    const bool bImported = bValidate || (bBasketball ? LDDemoArtImport::ImportBasketball(Error) : bPostProcess ? LDDemoPostProcessImport::Import(Error) : bUI ? LDDemoUIImageImport::Import(Error) : bVfx ? LDDemoVfxImport::Import(Error) : LDDemoArtImport::Import(Error, bProps));
    if (!bImported || (bValidate && !(LDDemoArtImport::Validate(Error) && LDDemoUIImageImport::Validate(Error) && LDDemoVfxImport::Validate(Error))))
    {
        UE_LOG(LogLDEditor, Error, TEXT("LD_DEMO_ART_REJECTED %s"), *Error);
        return 1;
    }
    if (!bValidate && !(LDDemoArtImport::Validate(Error) && LDDemoUIImageImport::Validate(Error) && LDDemoVfxImport::Validate(Error)))
    {
        UE_LOG(LogLDEditor, Error, TEXT("LD_DEMO_ART_REJECTED Saved art assets do not validate: %s"), *Error);
        return 1;
    }
    UE_LOG(LogLDEditor, Display, TEXT("LD_DEMO_ART_SUCCESS %s: licensed sources, imported and authored bodies, clips, props, catalog, UI backgrounds and icons, hit-effect masks and materials validated."),
        bValidate ? TEXT("Validate") : bBasketball ? TEXT("ImportBasketball") : bPostProcess ? TEXT("ImportPostProcess") : bUI ? TEXT("ImportUI") : bVfx ? TEXT("ImportVFX") : bProps ? TEXT("ImportProps") : TEXT("Import"));
    return 0;
}
