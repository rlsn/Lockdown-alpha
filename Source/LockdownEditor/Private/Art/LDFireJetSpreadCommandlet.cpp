#include "LDFireJetSpreadCommandlet.h"
#include "LDEditorLog.h"
#include "JsonObjectConverter.h"
#include "Misc/PackageName.h"
#include "NiagaraExternalSystemEditorUtilities.h"
#include "NiagaraSystem.h"
#include "NiagaraTypes.h"
#include "UObject/SavePackage.h"

namespace LDFireJetSpreadDetail
{
    constexpr TCHAR JetPath[] = TEXT("/Game/Lockdown/Art/VFX/Niagara/Trials/NS_Fire_Jet_Trial.NS_Fire_Jet_Trial");
    constexpr TCHAR Spread[] = TEXT("User.Spread");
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
        UE_LOG(LogLDEditor, Display, TEXT("LD_FIRE_JET_STEP %s.%s = %s %s"), *Emitter.ToString(), Attribute, *Hlsl, bOk ? TEXT("ok") : *(TEXT("FAILED ") + Errors(Context)));
        return bOk;
    }
}

ULDFireJetSpreadCommandlet::ULDFireJetSpreadCommandlet()
{
    IsClient = false;
    IsEditor = true;
    IsServer = false;
    LogToConsole = true;
}

int32 ULDFireJetSpreadCommandlet::Main(const FString& Params)
{
    using namespace LDFireJetSpreadDetail;
    UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, JetPath);
    if (!System)
    {
        UE_LOG(LogLDEditor, Error, TEXT("LD_FIRE_JET_FAILED missing %s"), JetPath);
        return 1;
    }
    TArray<FName> Emitters;
    {
        FNiagaraExternalEditContext Context(System);
        FNiagaraExt_SystemSummary Summary;
        UNiagaraExternalEditUtilities::GetSystemSummary(System, Summary, Context);
        UE_LOG(LogLDEditor, Display, TEXT("LD_FIRE_JET_DUMP summary %s"), *Json(Summary));
        FNiagaraExt_UserVariables Users;
        UNiagaraExternalEditUtilities::GetUserVariables(System, Users, Context);
        UE_LOG(LogLDEditor, Display, TEXT("LD_FIRE_JET_DUMP users %s"), *Json(Users));
        for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles()) { Emitters.Add(Handle.GetName()); }
        for (const FName Emitter : Emitters)
        {
            const FNiagaraExt_StackItemReference Ref(System, Emitter);
            FNiagaraExt_EmitterTopology Topology;
            UNiagaraExternalEditUtilities::GetEmitterTopology(Ref, Topology, Context);
            UE_LOG(LogLDEditor, Display, TEXT("LD_FIRE_JET_DUMP topology %s %s"), *Emitter.ToString(), *Json(Topology));
            FNiagaraExt_EmitterData Data;
            UNiagaraExternalEditUtilities::GetEmitterData(Ref, Data, Context);
            UE_LOG(LogLDEditor, Display, TEXT("LD_FIRE_JET_DUMP data %s %s"), *Emitter.ToString(), *Data.PropertyValues);
            TArray<FNiagaraExt_ModuleInputValues> Values;
            UNiagaraExternalEditUtilities::GetEmitterInputValues(Ref, Values, Context);
            for (const FNiagaraExt_ModuleInputValues& Each : Values) { UE_LOG(LogLDEditor, Display, TEXT("LD_FIRE_JET_DUMP inputs %s %s"), *Emitter.ToString(), *Json(Each)); }
        }
        if (Context.HasErrors()) { UE_LOG(LogLDEditor, Warning, TEXT("LD_FIRE_JET_DUMP errors %s"), *Errors(Context)); }
    }
    if (FParse::Param(*Params, TEXT("Dump"))) { return 0; }
    if (System->GetExposedParameters().IndexOf(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), Spread)) != INDEX_NONE)
    {
        UE_LOG(LogLDEditor, Display, TEXT("LD_FIRE_JET_DONE already holds %s"), Spread);
        return 0;
    }
    {
        FNiagaraExternalEditContext Context(System);
        FNiagaraExt_UserVariable Variable;
        Variable.Name = Spread;
        Variable.Type = FNiagaraTypeDefinition::GetFloatDef();
        Variable.Description = FText::FromString(TEXT("Lockdown: scales every new particle's sprite size, speed and offset from the system (1 = as authored)."));
        const float One = 1.f;
        FNiagaraVariant Value;
        Value.SetBytes(reinterpret_cast<const uint8*>(&One), sizeof(One));
        Variable.DefaultValue.Set(Variable.Type, Value);
        UNiagaraExternalEditUtilities::AddUserVariable(System, Variable, Context);
        if (Context.HasErrors()) { UE_LOG(LogLDEditor, Error, TEXT("LD_FIRE_JET_FAILED user parameter %s"), *Errors(Context)); return 1; }
    }
    // The jet's shape (dump of 2026-12-20): an invisible "dummy" emitter shoots particles out under gravity, and where each
    // lands its death event spawns the visible "fire_ground" and "smoke_ground" puffs. A dummy's reach grows with the square of
    // its speed, so its speed takes the square root of the spread and its spawn offset the spread; each puff's size and
    // speed take the spread. Disabled emitters are left as they are.
    for (const FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
    {
        const FName Emitter = Handle.GetName();
        if (!Handle.GetIsEnabled() || !Handle.GetEmitterData()) { continue; }
        const bool bLocal = Handle.GetEmitterData()->bLocalSpace;
        const bool bCarrier = Handle.GetEmitterData()->GetRenderers().IsEmpty();
        const FString Position = bLocal ? TEXT("Particles.Position * User.Spread")
            : TEXT("Engine.Owner.Position + (Particles.Position - Engine.Owner.Position) * User.Spread");
        const bool bOk = bCarrier
            ? Append(System, Emitter, TEXT("Particles.Velocity"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("Particles.Velocity * sqrt(User.Spread)"))
                && Append(System, Emitter, TEXT("Particles.Position"), FNiagaraTypeDefinition::GetPositionDef(), Position)
            : Append(System, Emitter, TEXT("Particles.SpriteSize"), FNiagaraTypeDefinition::GetVec2Def(), TEXT("Particles.SpriteSize * User.Spread"))
                && Append(System, Emitter, TEXT("Particles.Velocity"), FNiagaraTypeDefinition::GetVec3Def(), TEXT("Particles.Velocity * User.Spread"));
        if (!bOk) { return 1; }
    }
    System->RequestCompile(false);
    System->WaitForCompilationComplete(true, false);
    FNiagaraExternalEditContext Diagnose(System);
    FNiagaraExt_SystemCompileState State;
    UNiagaraExternalEditUtilities::GetSystemCompileState(System, State, Diagnose);
    for (const FNiagaraExt_ScriptCompileInfo& Script : State.Scripts)
    {
        for (const FNiagaraExt_CompileEvent& Event : Script.CompileEvents)
        { UE_LOG(LogLDEditor, Display, TEXT("LD_FIRE_JET_COMPILE %s/%s %d %s"), *Script.EmitterName.ToString(), *Script.ScriptName.ToString(), int32(Event.Severity), *Event.Message); }
    }
    if (State.bHasErrors) { UE_LOG(LogLDEditor, Error, TEXT("LD_FIRE_JET_FAILED compile")); return 1; }
    System->MarkPackageDirty();
    const FString File = FPackageName::LongPackageNameToFilename(System->GetOutermost()->GetName(), FPackageName::GetAssetPackageExtension());
    FSavePackageArgs Args;
    Args.TopLevelFlags = RF_Public | RF_Standalone;
    if (!UPackage::SavePackage(System->GetOutermost(), System, *File, Args)) { UE_LOG(LogLDEditor, Error, TEXT("LD_FIRE_JET_FAILED save %s"), *File); return 1; }
    UE_LOG(LogLDEditor, Display, TEXT("LD_FIRE_JET_DONE saved %s"), *File);
    return 0;
}
