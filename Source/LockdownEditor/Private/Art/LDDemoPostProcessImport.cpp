#include "LDDemoPostProcessImport.h"
#include "LDEditorLog.h"
#include "Character/LDCameraMotion.h"
#include "HAL/FileManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
    bool PostFail(FString& Error, const FString& Why) { Error = Why; return false; }

    template<typename T>
    T* PostAdd(UMaterial& Material)
    {
        T* Expression = NewObject<T>(&Material);
        Expression->Material = &Material;
        Material.GetExpressionCollection().AddExpression(Expression);
        return Expression;
    }

    // Outside the circle the colour keeps Keep of its saturation, scaled by Grey; the feather softens the edge inwards and
    // a ring just inside the edge is brightened by Lift. A radius of zero greys the whole view (the downed view itself).
    FString SweepCode()
    {
        return FString(TEXT("float2 P = (UV - Centre) * Viewport;\r\n"))
            + TEXT("float D = length(P);\r\n")
            + TEXT("float F = max(Feather, 1.0);\r\n")
            + TEXT("float Out = Radius <= 0.0 ? 1.0 : smoothstep(Radius - F, Radius, D);\r\n")
            + TEXT("float Ring = Radius <= 0.0 ? 0.0 : saturate(1.0 - abs(D - (Radius - F * 0.5)) / (F * 0.5));\r\n")
            + TEXT("float3 C = Scene.rgb;\r\n")
            + TEXT("float L = dot(C, float3(0.2126, 0.7152, 0.0722));\r\n")
            + TEXT("float3 G = lerp(float3(L, L, L), C, Keep);\r\n")
            + TEXT("return lerp(C, G, saturate(Grey) * Out) * (1.0 + Lift * Ring);");
    }

    bool BuildSweep(FString& Error)
    {
        const FString PackageName = LDCameraMotion::SweepMaterial;
        const FString Name = FPackageName::GetShortName(PackageName);
        UPackage* Package = CreatePackage(*PackageName);
        UMaterial* Material = FindObject<UMaterial>(Package, *Name);
        if (!Material && FPackageName::DoesPackageExist(PackageName)) { Material = LoadObject<UMaterial>(nullptr, *(PackageName + TEXT(".") + Name)); }
        if (!Material) { Material = NewObject<UMaterial>(Package, *Name, RF_Public | RF_Standalone); }
        if (!Material) { return PostFail(Error, TEXT("Cannot create the respawn sweep material ") + PackageName); }
        Material->PreEditChange(nullptr);
        FMaterialExpressionCollection& Collection = Material->GetExpressionCollection();
        TArray<UObject*> Previous(Collection.Expressions);
        Previous.Append(Collection.EditorComments);
        for (UObject* Old : Previous) { if (Old) { Old->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional); } }
        Collection.Empty();
        for (int32 Property = 0; Property < MP_MAX; ++Property)
        {
            if (FExpressionInput* Input = Material->GetExpressionInputForProperty(EMaterialProperty(Property))) { Input->Expression = nullptr; }
        }
        Material->MaterialDomain = MD_PostProcess;
        // After tonemapping: the grey matches what the eye reads on screen, like the camera's colour grading it replaces.
        Material->BlendableLocation = BL_SceneColorAfterTonemapping;
        Material->SetShadingModel(MSM_Unlit);
        Material->bUseEmissiveForDynamicAreaLighting = false;
        // In a post-process material the first texture coordinate is the viewport's UV.
        auto* UV = PostAdd<UMaterialExpressionTextureCoordinate>(*Material);
        auto* Scene = PostAdd<UMaterialExpressionSceneTexture>(*Material);
        Scene->SceneTextureId = PPI_PostProcessInput0;
        const auto Scalar = [Material](const TCHAR* Parameter, float Default)
        {
            auto* Expression = PostAdd<UMaterialExpressionScalarParameter>(*Material);
            Expression->ParameterName = Parameter;
            Expression->DefaultValue = Default;
            return Expression;
        };
        const auto Vector = [Material](const TCHAR* Parameter, const FLinearColor& Default)
        {
            auto* Expression = PostAdd<UMaterialExpressionVectorParameter>(*Material);
            Expression->ParameterName = Parameter;
            Expression->DefaultValue = Default;
            return Expression;
        };
        auto* Grey = Scalar(LDCameraMotion::SweepGreyParameter, 0.f);
        auto* Radius = Scalar(LDCameraMotion::SweepRadiusParameter, 0.f);
        auto* Feather = Scalar(LDCameraMotion::SweepFeatherParameter, LDCameraMotion::SweepFeatherPx);
        auto* Lift = Scalar(LDCameraMotion::SweepLiftParameter, 0.f);
        auto* Keep = Scalar(TEXT("Keep"), LDCameraMotion::DownedSaturation);
        auto* Centre = Vector(LDCameraMotion::SweepCentreParameter, FLinearColor(.5f, .5f, 0.f, 0.f));
        auto* Viewport = Vector(LDCameraMotion::SweepViewportParameter, FLinearColor(1920.f, 1080.f, 0.f, 0.f));
        const auto Two = [Material](UMaterialExpression* Source)
        {
            auto* Mask = PostAdd<UMaterialExpressionComponentMask>(*Material);
            Mask->Input.Connect(0, Source);
            Mask->R = Mask->G = 1;
            Mask->B = Mask->A = 0;
            return Mask;
        };
        auto* Custom = PostAdd<UMaterialExpressionCustom>(*Material);
        Custom->OutputType = CMOT_Float3;
        Custom->Description = TEXT("LDRespawnSweep");
        Custom->Code = SweepCode();
        Custom->Inputs.Reset();
        const auto Bind = [Custom](const TCHAR* InputName, UMaterialExpression* Source, int32 Output)
        {
            FCustomInput& Input = Custom->Inputs.AddDefaulted_GetRef();
            Input.InputName = InputName;
            Input.Input.Connect(Output, Source);
        };
        Bind(TEXT("UV"), UV, 0);
        Bind(TEXT("Scene"), Scene, 0);
        Bind(TEXT("Centre"), Two(Centre), 0);
        Bind(TEXT("Viewport"), Two(Viewport), 0);
        Bind(TEXT("Radius"), Radius, 0);
        Bind(TEXT("Feather"), Feather, 0);
        Bind(TEXT("Lift"), Lift, 0);
        Bind(TEXT("Grey"), Grey, 0);
        Bind(TEXT("Keep"), Keep, 0);
        Material->GetEditorOnlyData()->EmissiveColor.Connect(0, Custom);
        // Stable ids, so a rebuild of an unchanged graph saves the same asset.
        const uint32 Seed = FCrc::StrCrc32(LDCameraMotion::SweepMaterial);
        for (int32 Index = 0; Index < Collection.Expressions.Num(); ++Index)
        {
            UMaterialExpression* Expression = Collection.Expressions[Index];
            Expression->MaterialExpressionGuid = FGuid(Seed, uint32(Index), 0x4C44u, 5u);
            if (Expression->HasAParameterName()) { Expression->GetParameterExpressionId() = FGuid(Seed, uint32(Index), 0x4C44u, 6u); }
        }
        Material->PostEditChange();
        Material->MarkPackageDirty();
        const FString File = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
        if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true)) { return PostFail(Error, TEXT("Cannot create the post-process folder: ") + File); }
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        if (!UPackage::SavePackage(Package, Material, *File, Args)) { return PostFail(Error, TEXT("Post-process material could not be saved: ") + File); }
        UE_LOG(LogLDEditor, Display, TEXT("LD_POST_PROCESS_SAVED %s"), *PackageName);
        return true;
    }
}

bool LDDemoPostProcessImport::Import(FString& Error)
{
    return BuildSweep(Error);
}
