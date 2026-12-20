#include "LDBodyReductionCommandlet.h"
#include "LDEditorLog.h"
#include "Dom/JsonObject.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/SavePackage.h"

namespace LDBodyReductionDetail
{
    constexpr TCHAR CharacterRoot[] = TEXT("/Game/Lockdown/Art/Characters/");

    int32 Triangles(USkeletalMesh& Mesh)
    {
        const FSkeletalMeshRenderData* Data = Mesh.GetResourceForRendering();
        return Data && Data->LODRenderData.Num() > 0 ? int32(Data->LODRenderData[0].GetTotalFaces()) : -1;
    }

    // The seats' bodies and each body's mesh asset name, from the art manifest.
    bool ReadBodies(TArray<FString>& Seats, TMap<FString, FString>& Meshes, FString& Error)
    {
        const FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("SourceData/Art/art_assets.json"));
        FString Text;
        TSharedPtr<FJsonObject> Root;
        if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
        { Error = TEXT("cannot read ") + Path; return false; }
        const TArray<TSharedPtr<FJsonValue>>* Characters = nullptr;
        if (Root->TryGetArrayField(TEXT("characters"), Characters))
        {
            for (const TSharedPtr<FJsonValue>& Each : *Characters)
            {
                const TSharedPtr<FJsonObject>* Object = nullptr;
                FString Id, Mesh;
                if (Each->TryGetObject(Object) && (*Object)->TryGetStringField(TEXT("id"), Id) && (*Object)->TryGetStringField(TEXT("mesh"), Mesh))
                { Meshes.Add(Id, Mesh); }
            }
        }
        const TArray<TSharedPtr<FJsonValue>>* SeatList = nullptr;
        if (Root->TryGetArrayField(TEXT("seats"), SeatList))
        {
            for (const TSharedPtr<FJsonValue>& Each : *SeatList) { Seats.AddUnique(Each->AsString()); }
        }
        return true;
    }
}

ULDBodyReductionCommandlet::ULDBodyReductionCommandlet()
{
    IsClient = false;
    IsEditor = true;
    IsServer = false;
    LogToConsole = true;
}

int32 ULDBodyReductionCommandlet::Main(const FString& Params)
{
    using namespace LDBodyReductionDetail;
    TArray<FString> Bodies;
    TMap<FString, FString> Meshes;
    FString Error;
    if (!ReadBodies(Bodies, Meshes, Error)) { UE_LOG(LogLDEditor, Error, TEXT("LD_BODY_REDUCTION_FAILED %s"), *Error); return 1; }
    FString Listed;
    if (FParse::Value(*Params, TEXT("Bodies="), Listed))
    {
        Bodies.Reset();
        Listed.ParseIntoArray(Bodies, TEXT(","), true);
    }
    float Percent = .5f;
    FParse::Value(*Params, TEXT("Percent="), Percent);
    if (!FMath::IsFinite(Percent) || Percent <= .05f || Percent > 1.f)
    { UE_LOG(LogLDEditor, Error, TEXT("LD_BODY_REDUCTION_FAILED -Percent=%f must be in (0.05, 1]"), Percent); return 1; }
    const bool bDump = FParse::Param(*Params, TEXT("Dump"));
    int32 Changed = 0;
    for (const FString& Body : Bodies)
    {
        const FString* MeshName = Meshes.Find(Body);
        if (!MeshName || MeshName->IsEmpty())
        { UE_LOG(LogLDEditor, Warning, TEXT("LD_BODY_REDUCTION_SKIP %s is not an authored body (no mesh in art_assets.json)"), *Body); continue; }
        const FString Package = FString(CharacterRoot) + Body + TEXT("/") + *MeshName;
        USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *(Package + TEXT(".") + *MeshName));
        if (!Mesh || Mesh->GetLODNum() < 1)
        { UE_LOG(LogLDEditor, Error, TEXT("LD_BODY_REDUCTION_FAILED missing %s"), *Package); return 1; }
        FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(0);
        FSkeletalMeshOptimizationSettings& Settings = Info->ReductionSettings;
        const int32 Before = Triangles(*Mesh);
        UE_LOG(LogLDEditor, Display, TEXT("LD_BODY_REDUCTION_DUMP %s mesh=%s lods=%d lod0_triangles=%d criterion=%d percent=%.3f clothing=%d"),
            *Body, *Mesh->GetPathName(), Mesh->GetLODNum(), Before, int32(Settings.TerminationCriterion), Settings.NumOfTrianglesPercentage,
            Mesh->GetMeshClothingAssets().Num());
        if (bDump) { continue; }
        const bool bAlready = Settings.TerminationCriterion == SkeletalMeshTerminationCriterion::SMTC_NumOfTriangles
            && FMath::IsNearlyEqual(Settings.NumOfTrianglesPercentage, Percent, .001f);
        if (bAlready) { UE_LOG(LogLDEditor, Display, TEXT("LD_BODY_REDUCTION_DONE %s already at %.3f"), *Body, Percent); continue; }
        if (Mesh->GetMeshClothingAssets().Num() > 0)
        { UE_LOG(LogLDEditor, Warning, TEXT("LD_BODY_REDUCTION_CLOTH %s holds cloth; check its cloth binding after the reduction"), *Body); }
        Mesh->Modify();
        Settings.TerminationCriterion = SkeletalMeshTerminationCriterion::SMTC_NumOfTriangles;
        Settings.NumOfTrianglesPercentage = Percent;
        // Silhouette and skinning matter more than flat areas for a top-down body; keep its bones and UV seams.
        Settings.SilhouetteImportance = SMOI_High;
        Settings.TextureImportance = SMOI_High;
        Settings.SkinningImportance = SMOI_High;
        Settings.MaxBonesPerVertex = FMath::Max(Settings.MaxBonesPerVertex, 4);
        Settings.bRemapMorphTargets = true;
        Settings.BaseLOD = 0;
        Info->bAllowCPUAccess = true;
        Mesh->PostEditChange();
        const int32 After = Triangles(*Mesh);
        if (After <= 0 || (Before > 0 && After >= Before))
        {
            UE_LOG(LogLDEditor, Error, TEXT("LD_BODY_REDUCTION_FAILED %s did not reduce (%d -> %d): is the SkeletalMeshReduction plugin enabled?"), *Body, Before, After);
            return 1;
        }
        Mesh->MarkPackageDirty();
        const FString File = FPackageName::LongPackageNameToFilename(Mesh->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        if (!UPackage::SavePackage(Mesh->GetOutermost(), Mesh, *File, Args)) { UE_LOG(LogLDEditor, Error, TEXT("LD_BODY_REDUCTION_FAILED save %s"), *File); return 1; }
        UE_LOG(LogLDEditor, Display, TEXT("LD_BODY_REDUCTION_DONE %s %d -> %d triangles (%.0f %%), saved %s"), *Body, Before, After, Percent * 100.f, *File);
        ++Changed;
    }
    UE_LOG(LogLDEditor, Display, TEXT("LD_BODY_REDUCTION_SUMMARY changed=%d bodies=%d"), Changed, Bodies.Num());
    return 0;
}
