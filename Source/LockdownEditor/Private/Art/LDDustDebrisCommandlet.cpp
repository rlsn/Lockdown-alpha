#include "LDDustDebrisCommandlet.h"
#include "LDEditorLog.h"
#include "Character/LDHitVfx.h"
#include "JsonObjectConverter.h"
#include "Misc/PackageName.h"
#include "NiagaraExternalSystemEditorUtilities.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "UObject/SavePackage.h"

namespace LDDustDebrisDetail
{
    constexpr TCHAR Marker[] = TEXT("User.LDDebrisTuned");
    // Playtest 2026-12-20 (cloud-chosen, to be judged in the editor): about half the size, a dusty light grey, 45 % fewer.
    constexpr TCHAR StoneScale[] = TEXT("0.55");
    constexpr TCHAR StoneLighten[] = TEXT("0.65");
    constexpr TCHAR StoneGrey[] = TEXT("float3(0.60, 0.57, 0.52)");
    constexpr TCHAR StoneDrop[] = TEXT("0.45");
    const FName ParticleSpawn(TEXT("ParticleSpawnScript"));

    FString Errors(const FNiagaraExternalEditContext& Context)
    {
        FString Out;
        for (const FText& Text : Context.Errors) { Out += Text.ToString() + TEXT(" | "); }
        return Out;
    }

    template<typename T>
    FString Json(const T& Value)
    {
        FString Out;
        FJsonObjectConverter::UStructToJsonObjectString(Value, Out, 0, 0, 0, nullptr, false);
        return Out;
    }

    FString LastModule(UNiagaraSystem* System, FName Emitter)
    {
        FNiagaraExternalEditContext Context(System);
        FNiagaraExt_EmitterTopology Topology;
        UNiagaraExternalEditUtilities::GetEmitterTopology(FNiagaraExt_StackItemReference(System, Emitter), Topology, Context);
        return Topology.ParticleSpawnScript.Modules.IsEmpty() ? FString() : Topology.ParticleSpawnScript.Modules.Last().ModuleName.ToString();
    }

    // One SetParameters module at the end of Emitter's spawn script writing Attribute from its HLSL expression.
    bool Append(UNiagaraSystem* System, FName Emitter, const TCHAR* Attribute, const FNiagaraTypeDefinition& Type, const FString& Hlsl)
    {
        FNiagaraExternalEditContext Context(System);
        FNiagaraExt_SetParameterEntry Entry;
        Entry.Variable.Name = Attribute;
        Entry.Variable.Type = Type;
        FNiagaraExt_ModuleTopology Module;
        UNiagaraExternalEditUtilities::AddSetParametersModule(FNiagaraExt_StackItemReference(System, Emitter, ParticleSpawn, *LastModule(System, Emitter)),
            {Entry}, Module, Context);
        if (!Context.HasErrors() && Module.Inputs.Num() == 1)
        {
            FNiagaraExt_StackItemReference Input(System, Emitter, ParticleSpawn, Module.ModuleName);
            Input.InputNameStack = {Module.Inputs[0].Name};
            FNiagaraExt_StackInputValue Value;
            Value.InitializeAs<FNiagaraExt_StackInputData_HlslExpression>();
            Value.GetMutable<FNiagaraExt_StackInputData_HlslExpression>().HlslExpression = Hlsl;
            UNiagaraExternalEditUtilities::SetStackInputData(Input, Value, Context);
        }
        const bool bOk = !Context.HasErrors() && Module.Inputs.Num() == 1;
        UE_LOG(LogLDEditor, Display, TEXT("LD_DUST_DEBRIS_STEP %s.%s = %s %s"), *Emitter.ToString(), Attribute, *Hlsl, bOk ? TEXT("ok") : *(TEXT("FAILED ") + Errors(Context)));
        return bOk;
    }

    bool DrawsMeshes(const FNiagaraEmitterHandle& Handle)
    {
        const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
        if (!Data) { return false; }
        for (const UNiagaraRendererProperties* Renderer : Data->GetRenderers())
        { if (Cast<UNiagaraMeshRendererProperties>(Renderer) && Renderer->GetIsEnabled()) { return true; } }
        return false;
    }

    bool IsSpriteRock(const FNiagaraEmitterHandle& Handle)
    {
        const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
        if (!Data || !Handle.GetName().ToString().Contains(TEXT("Rock"))) { return false; }
        for (const UNiagaraRendererProperties* Renderer : Data->GetRenderers())
        { if (Cast<UNiagaraSpriteRendererProperties>(Renderer) && Renderer->GetIsEnabled()) { return true; } }
        return false;
    }
}

ULDDustDebrisCommandlet::ULDDustDebrisCommandlet()
{
    IsClient = false;
    IsEditor = true;
    IsServer = false;
    LogToConsole = true;
}

int32 ULDDustDebrisCommandlet::Main(const FString& Params)
{
    using namespace LDDustDebrisDetail;
    const TCHAR* Path = LDSliceVfx::EditablePackPath(LDSliceVfx::EPack::DustRing);
    UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, Path);
    if (!System) { UE_LOG(LogLDEditor, Error, TEXT("LD_DUST_DEBRIS_FAILED missing %s"), Path); return 1; }
    {
        FNiagaraExternalEditContext Context(System);
        for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
        {
            const FNiagaraExt_StackItemReference Ref(System, Handle.GetName());
            FNiagaraExt_EmitterTopology Topology;
            UNiagaraExternalEditUtilities::GetEmitterTopology(Ref, Topology, Context);
            FString Materials;
            if (const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData())
            {
                for (const UNiagaraRendererProperties* Renderer : Data->GetRenderers())
                {
                    Materials += Renderer ? Renderer->GetClass()->GetName() : FString(TEXT("null"));
                    if (const auto* Mesh = Cast<UNiagaraMeshRendererProperties>(Renderer))
                    {
                        for (const FNiagaraMeshRendererMeshProperties& Each : Mesh->Meshes) { Materials += TEXT(" mesh=") + GetPathNameSafe(Each.Mesh); }
                        for (const FNiagaraMeshMaterialOverride& Each : Mesh->OverrideMaterials) { Materials += TEXT(" material=") + GetPathNameSafe(Each.ExplicitMat); }
                    }
                    Materials += TEXT("; ");
                }
            }
            UE_LOG(LogLDEditor, Display, TEXT("LD_DUST_DEBRIS_DUMP %s enabled=%d meshes=%d renderers=[%s] topology=%s"), *Handle.GetName().ToString(),
                Handle.GetIsEnabled() ? 1 : 0, DrawsMeshes(Handle) ? 1 : 0, *Materials, *Json(Topology));
        }
    }
    if (FParse::Param(*Params, TEXT("Dump"))) { return 0; }
    if (System->GetExposedParameters().IndexOf(FNiagaraVariable(FNiagaraTypeDefinition::GetBoolDef(), Marker)) != INDEX_NONE)
    {
        UE_LOG(LogLDEditor, Display, TEXT("LD_DUST_DEBRIS_DONE already holds %s"), Marker);
        return 0;
    }
    const bool bThin = !FParse::Param(*Params, TEXT("NoThin"));
    int32 Tuned = 0;
    for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
    {
        // The stones: a mesh emitter, or the pack's sprite rock emitter (NE_Rock in the dust ring, which draws them as sprites).
        const bool bMeshes = DrawsMeshes(Handle);
        if (!Handle.GetIsEnabled() || (!bMeshes && !IsSpriteRock(Handle))) { continue; }
        const FName Emitter = Handle.GetName();
        bool bOk = (bMeshes
            ? Append(System, Emitter, TEXT("Particles.Scale"), FNiagaraTypeDefinition::GetVec3Def(), FString::Printf(TEXT("Particles.Scale * %s"), StoneScale))
            : Append(System, Emitter, TEXT("Particles.SpriteSize"), FNiagaraTypeDefinition::GetVec2Def(), FString::Printf(TEXT("Particles.SpriteSize * %s"), StoneScale)))
            && Append(System, Emitter, TEXT("Particles.Color"), FNiagaraTypeDefinition::GetColorDef(),
                FString::Printf(TEXT("float4(lerp(Particles.Color.rgb, %s, %s), Particles.Color.a)"), StoneGrey, StoneLighten));
        // A stable per-particle hash of its unique id: StoneDrop of the stones die at birth.
        if (bOk && bThin)
        {
            bOk = Append(System, Emitter, TEXT("DataInstance.Alive"), FNiagaraTypeDefinition::GetBoolDef(),
                FString::Printf(TEXT("DataInstance.Alive && frac(sin(float(Particles.UniqueID) * 12.9898) * 43758.5453) >= %s"), StoneDrop));
        }
        if (!bOk) { return 1; }
        ++Tuned;
    }
    if (Tuned == 0) { UE_LOG(LogLDEditor, Error, TEXT("LD_DUST_DEBRIS_FAILED no enabled stone emitter in %s (see the dump)"), Path); return 1; }
    {
        FNiagaraExternalEditContext Context(System);
        FNiagaraExt_UserVariable Variable;
        Variable.Name = Marker;
        Variable.Type = FNiagaraTypeDefinition::GetBoolDef();
        Variable.Description = FText::FromString(TEXT("Lockdown: the dust ring's stones were toned down (-run=LDDustDebris)."));
        FNiagaraBool True;
        True.SetValue(true);
        FNiagaraVariant Value;
        Value.SetBytes(reinterpret_cast<const uint8*>(&True), sizeof(True));
        Variable.DefaultValue.Set(Variable.Type, Value);
        UNiagaraExternalEditUtilities::AddUserVariable(System, Variable, Context);
        if (Context.HasErrors()) { UE_LOG(LogLDEditor, Error, TEXT("LD_DUST_DEBRIS_FAILED marker %s"), *Errors(Context)); return 1; }
    }
    System->RequestCompile(false);
    System->WaitForCompilationComplete(true, false);
    FNiagaraExternalEditContext Diagnose(System);
    FNiagaraExt_SystemCompileState State;
    UNiagaraExternalEditUtilities::GetSystemCompileState(System, State, Diagnose);
    for (const FNiagaraExt_ScriptCompileInfo& Script : State.Scripts)
    {
        for (const FNiagaraExt_CompileEvent& Event : Script.CompileEvents)
        { UE_LOG(LogLDEditor, Display, TEXT("LD_DUST_DEBRIS_COMPILE %s/%s %d %s"), *Script.EmitterName.ToString(), *Script.ScriptName.ToString(), int32(Event.Severity), *Event.Message); }
    }
    if (State.bHasErrors)
    {
        UE_LOG(LogLDEditor, Error, TEXT("LD_DUST_DEBRIS_FAILED compile (nothing saved; rerun with -NoThin if the thinning step is the one that fails)"));
        return 1;
    }
    System->MarkPackageDirty();
    const FString File = FPackageName::LongPackageNameToFilename(System->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
    FSavePackageArgs Args;
    Args.TopLevelFlags = RF_Public | RF_Standalone;
    if (!UPackage::SavePackage(System->GetOutermost(), System, *File, Args)) { UE_LOG(LogLDEditor, Error, TEXT("LD_DUST_DEBRIS_FAILED save %s"), *File); return 1; }
    UE_LOG(LogLDEditor, Display, TEXT("LD_DUST_DEBRIS_DONE %d stone emitters, saved %s"), Tuned, *File);
    return 0;
}
