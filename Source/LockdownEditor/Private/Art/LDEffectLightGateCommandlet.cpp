#include "LDEffectLightGateCommandlet.h"
#include "LDEditorLog.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraExternalSystemEditorUtilities.h"
#include "NiagaraLightRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

namespace LDEffectLightGateDetail
{
    // Kept in step with LDImpactFx::EffectLightParameter (the runtime module's header is not this module's dependency).
    constexpr TCHAR Gate[] = TEXT("User.LDLightOn");
    constexpr TCHAR Attribute[] = TEXT("Particles.LDLightOn");
    const FName ParticleSpawn(TEXT("ParticleSpawnScript")), ParticleUpdate(TEXT("ParticleUpdateScript"));

    FString Errors(const FNiagaraExternalEditContext& Context)
    {
        FString Out;
        for (const FText& Text : Context.Errors) { Out += Text.ToString() + TEXT(" | "); }
        return Out;
    }

    FString LastModule(UNiagaraSystem* System, FName Emitter, FName Script)
    {
        FNiagaraExternalEditContext Context(System);
        FNiagaraExt_EmitterTopology Topology;
        UNiagaraExternalEditUtilities::GetEmitterTopology(FNiagaraExt_StackItemReference(System, Emitter), Topology, Context);
        const FNiagaraExt_ScriptStackTopology& Stack = Script == ParticleSpawn ? Topology.ParticleSpawnScript : Topology.ParticleUpdateScript;
        return Stack.Modules.IsEmpty() ? FString() : Stack.Modules.Last().ModuleName.ToString();
    }

    bool Append(UNiagaraSystem* System, FName Emitter, FName Script)
    {
        FNiagaraExternalEditContext Context(System);
        FNiagaraExt_SetParameterEntry Entry;
        Entry.Variable.Name = Attribute;
        Entry.Variable.Type = FNiagaraTypeDefinition::GetBoolDef();
        FNiagaraExt_ModuleTopology Module;
        UNiagaraExternalEditUtilities::AddSetParametersModule(FNiagaraExt_StackItemReference(System, Emitter, Script, *LastModule(System, Emitter, Script)),
            {Entry}, Module, Context);
        if (!Context.HasErrors() && Module.Inputs.Num() == 1)
        {
            FNiagaraExt_StackItemReference Input(System, Emitter, Script, Module.ModuleName);
            Input.InputNameStack = {Module.Inputs[0].Name};
            FNiagaraExt_StackInputValue Value;
            Value.InitializeAs<FNiagaraExt_StackInputData_HlslExpression>();
            Value.GetMutable<FNiagaraExt_StackInputData_HlslExpression>().HlslExpression = Gate;
            UNiagaraExternalEditUtilities::SetStackInputData(Input, Value, Context);
        }
        const bool bOk = !Context.HasErrors() && Module.Inputs.Num() == 1;
        UE_LOG(LogLDEditor, Display, TEXT("LD_EFFECT_LIGHT_STEP %s %s.%s %s"), *System->GetPathName(), *Emitter.ToString(), *Script.ToString(),
            bOk ? TEXT("ok") : *(TEXT("FAILED ") + Errors(Context)));
        return bOk;
    }

    // The light renderer's own "render only while" override, by name: bOverrideRenderingEnabled and RendererEnabledBinding (or
    // LightRenderingEnabledBinding in older engines).
    bool GateRenderer(UNiagaraLightRendererProperties& Light)
    {
        UClass* Class = Light.GetClass();
        FBoolProperty* Override = FindFProperty<FBoolProperty>(Class, TEXT("bOverrideRenderingEnabled"));
        FStructProperty* Binding = FindFProperty<FStructProperty>(Class, TEXT("RendererEnabledBinding"));
        if (!Binding) { Binding = FindFProperty<FStructProperty>(Class, TEXT("LightRenderingEnabledBinding")); }
        if (!Override || !Binding || Binding->Struct != FNiagaraVariableAttributeBinding::StaticStruct())
        {
            FString Names;
            for (TFieldIterator<FProperty> It(Class); It; ++It) { Names += It->GetName() + TEXT(" "); }
            UE_LOG(LogLDEditor, Error, TEXT("LD_EFFECT_LIGHT_FAILED no enabled override on the light renderer; its properties: %s"), *Names);
            return false;
        }
        Light.Modify();
        Override->SetPropertyValue_InContainer(&Light, true);
        const FNiagaraVariable On(FNiagaraTypeDefinition::GetBoolDef(), Attribute);
        Binding->ContainerPtrToValuePtr<FNiagaraVariableAttributeBinding>(&Light)->Setup(On, On);
        Light.PostEditChange();
        return true;
    }
}

ULDEffectLightGateCommandlet::ULDEffectLightGateCommandlet()
{
    IsClient = false;
    IsEditor = true;
    IsServer = false;
    LogToConsole = true;
}

int32 ULDEffectLightGateCommandlet::Main(const FString& Params)
{
    using namespace LDEffectLightGateDetail;
    const bool bDump = FParse::Param(*Params, TEXT("Dump"));
    IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
    Registry.SearchAllAssets(true);
    TArray<FAssetData> Assets;
    Registry.GetAssetsByClass(UNiagaraSystem::StaticClass()->GetClassPathName(), Assets, true);
    int32 Lit = 0, Changed = 0, Failed = 0;
    for (const FAssetData& Asset : Assets)
    {
        if (!Asset.PackageName.ToString().StartsWith(TEXT("/Game/"))) { continue; }
        UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset.GetAsset());
        if (!System) { continue; }
        TArray<FName> Emitters;
        TArray<UNiagaraLightRendererProperties*> Lights;
        for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
        {
            const FVersionedNiagaraEmitterData* Data = Handle.GetEmitterData();
            if (!Handle.GetIsEnabled() || !Data) { continue; }
            bool bHas = false;
            for (UNiagaraRendererProperties* Renderer : Data->GetRenderers())
            {
                if (auto* Light = Cast<UNiagaraLightRendererProperties>(Renderer); Light && Light->GetIsEnabled()) { Lights.Add(Light); bHas = true; }
            }
            if (bHas) { Emitters.Add(Handle.GetName()); }
        }
        if (Lights.IsEmpty()) { continue; }
        ++Lit;
        FString Names;
        for (const FName Emitter : Emitters) { Names += Emitter.ToString() + TEXT(" "); }
        UE_LOG(LogLDEditor, Display, TEXT("LD_EFFECT_LIGHT_DUMP %s emitters=%s lights=%d"), *System->GetPathName(), *Names, Lights.Num());
        if (bDump) { continue; }
        if (System->GetExposedParameters().IndexOf(FNiagaraVariable(FNiagaraTypeDefinition::GetBoolDef(), Gate)) != INDEX_NONE)
        {
            UE_LOG(LogLDEditor, Display, TEXT("LD_EFFECT_LIGHT_SKIP %s already holds %s"), *System->GetPathName(), Gate);
            continue;
        }
        {
            FNiagaraExternalEditContext Context(System);
            FNiagaraExt_UserVariable Variable;
            Variable.Name = Gate;
            Variable.Type = FNiagaraTypeDefinition::GetBoolDef();
            Variable.Description = FText::FromString(TEXT("Lockdown: the effect's lights render while on (the runtime keeps at most five effects lit)."));
            const FNiagaraBool True(true);
            FNiagaraVariant Value;
            Value.SetBytes(reinterpret_cast<const uint8*>(&True), sizeof(True));
            Variable.DefaultValue.Set(Variable.Type, Value);
            UNiagaraExternalEditUtilities::AddUserVariable(System, Variable, Context);
            if (Context.HasErrors())
            {
                UE_LOG(LogLDEditor, Error, TEXT("LD_EFFECT_LIGHT_FAILED %s user parameter %s"), *System->GetPathName(), *Errors(Context));
                ++Failed;
                continue;
            }
        }
        bool bOk = true;
        for (const FName Emitter : Emitters) { bOk &= Append(System, Emitter, ParticleSpawn) && Append(System, Emitter, ParticleUpdate); }
        for (UNiagaraLightRendererProperties* Light : Lights) { bOk &= GateRenderer(*Light); }
        if (!bOk) { ++Failed; continue; }
        System->RequestCompile(false);
        System->WaitForCompilationComplete(true, false);
        FNiagaraExternalEditContext Diagnose(System);
        FNiagaraExt_SystemCompileState State;
        UNiagaraExternalEditUtilities::GetSystemCompileState(System, State, Diagnose);
        if (State.bHasErrors)
        {
            UE_LOG(LogLDEditor, Error, TEXT("LD_EFFECT_LIGHT_FAILED %s compile"), *System->GetPathName());
            ++Failed;
            continue;
        }
        System->MarkPackageDirty();
        const FString File = FPackageName::LongPackageNameToFilename(System->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
        FSavePackageArgs Args;
        Args.TopLevelFlags = RF_Public | RF_Standalone;
        if (!UPackage::SavePackage(System->GetOutermost(), System, *File, Args))
        {
            UE_LOG(LogLDEditor, Error, TEXT("LD_EFFECT_LIGHT_FAILED save %s"), *File);
            ++Failed;
            continue;
        }
        ++Changed;
        UE_LOG(LogLDEditor, Display, TEXT("LD_EFFECT_LIGHT_SAVED %s"), *File);
    }
    UE_LOG(LogLDEditor, Display, TEXT("LD_EFFECT_LIGHT_DONE lit_systems=%d changed=%d failed=%d dump=%d"), Lit, Changed, Failed, bDump ? 1 : 0);
    return Failed > 0 ? 1 : 0;
}
