#include "LDSceneAuthoringLibrary.h"
#include "AssetCompilingManager.h"
#include "Dom/JsonObject.h"
#include "FileHelpers.h"
#include "Framework/LDDemoEntry.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDMapTraversalAuditTest,"Lockdown.Rules.StaticScene.MapTraversal",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FLDMapTraversalAuditTest::RunTest(const FString& Parameters)
{
    UWorld* World=UEditorLoadingAndSavingUtils::LoadMap(
        FPackageName::LongPackageNameToFilename(LDDemoEntry::WorldMap,FPackageName::GetMapPackageExtension()));
    if(!TestNotNull(TEXT("Saved playable map"),World)){return false;}
    ON_SCOPE_EXIT{UEditorLoadingAndSavingUtils::NewBlankMap(false);};
    FlushAsyncLoading();FAssetCompilingManager::Get().FinishAllCompilation();
    // Rebuild the derived navigation in this disposable editor world after applying native tag policy.
    // The saved level is never written by the test.
    const FString BakeError=ULDSceneAuthoringLibrary::NavigationBakeError(World);
    if(!TestTrue(TEXT("Native navigation rebuild completes: ")+BakeError,BakeError.IsEmpty())){return false;}
    const FString Text=ULDSceneAuthoringLibrary::GameplayTraversalAudit(World,200);
    const FString Folder=FPaths::Combine(FPaths::ProjectDir(),TEXT("Artifacts/MapTraversalAudit"));
    IFileManager::Get().MakeDirectory(*Folder,true);
    FFileHelper::SaveStringToFile(Text,*FPaths::Combine(Folder,TEXT("Native.json")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    TSharedPtr<FJsonObject> Report;
    if(!TestTrue(TEXT("Native traversal report parses"),FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Report)&&Report.IsValid())){return false;}
    if(!TestTrue(TEXT("Native navigation and collision are ready"),Report->GetBoolField(TEXT("ready")))){AddError(Text);return false;}
    TestEqual(TEXT("All 200 deterministic standable pairs have complete native paths"),int32(Report->GetNumberField(TEXT("path_pairs_passed"))),200);
    TestTrue(TEXT("Path samples use physically standable native capsule feet"),Report->GetNumberField(TEXT("standable_nav_samples"))>=2);
    for(const TCHAR* Field:{TEXT("blocked_narrow_passages"),TEXT("curb_candidates"),
        TEXT("airwall_violations"),TEXT("hidden_collision"),TEXT("unreadable_visual_meshes"),TEXT("pocket_path_errors"),TEXT("coastal_sight_failures"),
        TEXT("ramp_sight_asymmetries")})
    {TestEqual(FString(TEXT("No native map violations: "))+Field,Report->GetArrayField(Field).Num(),0);}
    AddInfo(FString::Printf(TEXT("Layout diagnostics: %d narrow passages and %d single-exit regions. See MapTraversalAudit/Native.json."),
        Report->GetArrayField(TEXT("narrow_passages")).Num(), Report->GetArrayField(TEXT("single_exit_pockets")).Num()));
    TestTrue(TEXT("All field spawns reach the field capture"),Report->GetBoolField(TEXT("field_spawns_reachable")));
    TestTrue(TEXT("All final entries reach the field capture"),Report->GetBoolField(TEXT("final_spawns_reachable")));
    for(const auto& Value:Report->GetArrayField(TEXT("final_routes")))
    {
        const auto Row=Value->AsObject();FString Lengths;
        for(const auto& Length:Row->GetArrayField(TEXT("route_lengths_cm"))){Lengths+=FString::Printf(TEXT(" %.0f"),Length->AsNumber());}
        AddInfo(FString::Printf(TEXT("%s -> %s routes (cm):%s"),*Row->GetStringField(TEXT("turf")),*Row->GetStringField(TEXT("gate")),*Lengths));
        TestTrue(Row->GetStringField(TEXT("turf"))+TEXT(" reaches ")+Row->GetStringField(TEXT("gate"))+TEXT(" by at least two separate routes"),
            Row->GetArrayField(TEXT("route_lengths_cm")).Num()>=2);
    }
    TestTrue(TEXT("Every final turf and gate is checked for separate routes"),Report->GetBoolField(TEXT("final_routes_passed")));
    TestTrue(TEXT("Below-zero playable coastal cells were actually sampled"),Report->GetNumberField(TEXT("negative_coastal_cells"))>0);
    TestTrue(TEXT("Open continuous coastal paths have bidirectional native sight"),Report->GetNumberField(TEXT("coastal_visible_pairs"))>0);
    // P1-D: high-low walkable connections (ramps, piers, shore slopes) found from the terrain layering were sampled densely,
    // the coastal ones included, and every open pair sees the same both ways (ramp_sight_asymmetries above).
    AddInfo(FString::Printf(TEXT("Ramp sight: %d connections (%d coastal), %d open pairs (%d coastal), %d blocked both ways."),
        int32(Report->GetNumberField(TEXT("ramp_sight_zones"))),int32(Report->GetNumberField(TEXT("ramp_sight_coastal_zones"))),
        int32(Report->GetNumberField(TEXT("ramp_sight_pairs"))),int32(Report->GetNumberField(TEXT("ramp_sight_coastal_pairs"))),
        int32(Report->GetNumberField(TEXT("ramp_sight_blocked_pairs")))));
    int32 Listed=0;
    for(const auto& Value:Report->GetArrayField(TEXT("ramp_sight_asymmetries")))
    {
        if(++Listed>12){break;}
        const auto Row=Value->AsObject();const auto& From=Row->GetArrayField(TEXT("from"));const auto& To=Row->GetArrayField(TEXT("to"));
        AddInfo(FString::Printf(TEXT("One-way ramp sight (%g, %g, %g) -> (%g, %g, %g): forward %d, backward %d; at one common range %d / %d; walkable connection %s. See MapTraversalAudit/Native.json."),
            From[0]->AsNumber(),From[1]->AsNumber(),From[2]->AsNumber(),To[0]->AsNumber(),To[1]->AsNumber(),To[2]->AsNumber(),
            int32(Row->GetNumberField(TEXT("forward"))),int32(Row->GetNumberField(TEXT("backward"))),
            int32(Row->GetNumberField(TEXT("forward_common_range"))),int32(Row->GetNumberField(TEXT("backward_common_range"))),
            Row->GetBoolField(TEXT("walkable_connection"))?TEXT("yes"):TEXT("no")));
        if(Row->HasField(TEXT("walkable_break")))
        {
            const auto& At=Row->GetArrayField(TEXT("walkable_break"));
            AddInfo(FString::Printf(TEXT("  walkable profile stopped at (%g, %g, %g) from height %g (%s)."),
                At[0]->AsNumber(),At[1]->AsNumber(),At[2]->AsNumber(),Row->GetNumberField(TEXT("walkable_break_previous_z")),
                Row->GetBoolField(TEXT("walkable_break_supported"))?TEXT("a step too tall"):TEXT("no support within a step")));
        }
    }
    TestTrue(TEXT("High-low walkable connections were sampled for two-way sight"),Report->GetNumberField(TEXT("ramp_sight_pairs"))>0);
    TestTrue(TEXT("Coastal high-low connections were sampled for two-way sight"),Report->GetNumberField(TEXT("ramp_sight_coastal_pairs"))>0);
    const FString Placement=ULDSceneAuthoringLibrary::GameplayPlacementAudit(World,true);
    FFileHelper::SaveStringToFile(Placement,*FPaths::Combine(Folder,TEXT("Placements.json")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    TSharedPtr<FJsonObject> Homes;
    if(!TestTrue(TEXT("Camp placement audit parses"),FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Placement),Homes)&&Homes.IsValid())){return false;}
    if(!TestTrue(TEXT("Authored camp roster is available"),Homes->GetBoolField(TEXT("ready")))){AddError(Placement);return false;}
    for(const auto& Value:Homes->GetArrayField(TEXT("members")))
    {
        const auto Row=Value->AsObject();const FString Name=Row->GetStringField(TEXT("camp"))+TEXT("/")+Row->GetStringField(TEXT("member"));
        TestTrue(Name+TEXT(" has grounded, clear native placement"),Row->GetBoolField(TEXT("grounded"))&&Row->GetBoolField(TEXT("clear")));
        // Camp AI returns to each authored home. The group centre and field capture are diagnostic route origins.
        if (!Row->GetBoolField(TEXT("centre_path")) || !Row->GetBoolField(TEXT("field_path")))
        {
            const auto& Home = Row->GetArrayField(TEXT("home_cm"));
            AddInfo(FString::Printf(TEXT("%s at (%g, %g, %g): centre route %s, field capture route %s. See MapTraversalAudit/Placements.json."),
                *Name, Home[0]->AsNumber(), Home[1]->AsNumber(), Home[2]->AsNumber(),
                Row->GetBoolField(TEXT("centre_path")) ? TEXT("complete") : TEXT("incomplete"),
                Row->GetBoolField(TEXT("field_path")) ? TEXT("complete") : TEXT("incomplete")));
        }
    }
    return !HasAnyErrors();
}
