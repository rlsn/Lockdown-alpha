#if WITH_DEV_AUTOMATION_TESTS
#include "Art/LDArtSubsystem.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDHitVfx.h"
#include "Character/LDImpactFx.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Framework/LDPlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "ShaderCompiler.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"

namespace
{
struct FLDWallContactRecording
{
    FString Output, Last, Proof;
    TWeakObjectPtr<UWorld> World;
    ACameraActor* Camera=nullptr;
    AActor* Actor=nullptr;
    UCapsuleComponent* Capsule=nullptr;
    ULDHumanoidVisualComponent* Body=nullptr;
    ALDPlayerController* Listener=nullptr;
    UStaticMeshComponent* Wall=nullptr;
    int32 Warm=0, Frame=0, TouchFrame=-1;
    const FVector Focus{0.,0.,2800.};
    void End(bool Good)
    {
        FFileHelper::SaveStringToFile(Proof+FString::Printf(TEXT("result=%d final=%s\n"),Good,*GetNameSafe(Actor)),*(Output/TEXT("contact.txt")));
        FPlatformMisc::RequestExitWithStatus(false,Good?0:2);
    }
    void Tick(UWorld* W,ELevelTick,float)
    {
        if (W!=World.Get() || !GEngine || !GEngine->GameViewport) { return; }
        auto* PC=W->GetFirstPlayerController();
        if (!PC) { return; }
        if (!Camera)
        {
            Camera=W->SpawnActor<ACameraActor>();
            const FVector At=Focus+FVector(0,0,86), Eye=At+FVector(-580,-220,215);
            Camera->SetActorLocationAndRotation(Eye,(At-Eye).Rotation());
            auto* View=Camera->GetCameraComponent();
            View->FieldOfView=46.f;
            View->bConstrainAspectRatio=false;
            View->PostProcessSettings.bOverride_AutoExposureBias=true;
            View->PostProcessSettings.AutoExposureBias=-.5f;
            PC->SetViewTarget(Camera); PC->bShowMouseCursor=false;
            GEngine->GameViewport->RemoveAllViewportWidgets();
            UStaticMesh* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
            const auto Box=[&](const FVector& AtBox,const FVector& Size,const FLinearColor& Tint)
            {
                auto* A=W->SpawnActor<AStaticMeshActor>();
                auto* Mesh=A->GetStaticMeshComponent();
                Mesh->SetMobility(EComponentMobility::Movable); Mesh->SetStaticMesh(Cube);
                Mesh->SetCollisionProfileName(TEXT("BlockAll"));
                A->SetActorLocation(AtBox); A->SetActorScale3D(Size/100.);
                if (auto* M=Mesh->CreateDynamicMaterialInstance(0)) { M->SetVectorParameterValue(TEXT("Color"),Tint); }
                return Mesh;
            };
            Box(Focus+FVector(0,0,-16),FVector(1900,1900,32),FLinearColor(.24f,.29f,.33f));
            Wall=Box(Focus+FVector(55,124,97),FVector(225,20,194),FLinearColor(.24f,.32f,.41f));
            Actor=W->SpawnActor<AActor>();
            Capsule=NewObject<UCapsuleComponent>(Actor); Actor->SetRootComponent(Capsule);
            Capsule->InitCapsuleSize(28,90); Capsule->SetCollisionProfileName(TEXT("Pawn")); Capsule->RegisterComponent();
            Actor->SetActorLocationAndRotation(Focus+FVector(0,-185,90.8),FRotator(0,90,0));
            Body=NewObject<ULDHumanoidVisualComponent>(Actor); Body->SetupAttachment(Capsule); Body->RegisterComponent(); Body->ApplyPalette(0);
            Body->SetVisibility(true,true);
            Listener=Cast<ALDPlayerController>(PC);
            if (!Listener) { Listener=W->SpawnActor<ALDPlayerController>(); }
            if (!Listener || !ULDArtSubsystem::Get(Actor)) { End(false);return; }
            Listener->SetDevArtCaptureCamera(Camera);
            // Warm the very same cooked VFX label far outside the camera.
            Listener->ClientBodyHitFx_Implementation(ELDObservedBodyHitFx::PlayerWallImpact,Focus+FVector(0,8000,0),FGuid(),0,0);
            FApp::SetFixedDeltaTime(1./30.); FApp::SetUseFixedTimeStep(true);
            return;
        }
        PC->SetViewTarget(Camera);
        GEngine->GameViewport->bDisableWorldRendering=false;
        if (!Frame && ((GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) || ++Warm<150)) { return; }
        if (!Last.IsEmpty() && IFileManager::Get().FileSize(*Last)<=0) { return; }
        if (Frame>=112) { End(TouchFrame>=0 && Proof.Contains(TEXT("NS_Destruction_Concrete1"))); return; }
        FVector Delta=FVector::ZeroVector;
        if (Frame>=12 && Frame<66 && TouchFrame<0)
        {
            FHitResult Hit;
            const FVector Before=Actor->GetActorLocation();
            Capsule->MoveComponent(FVector(0,8,0),Capsule->GetComponentQuat(),true,&Hit);
            Delta=Actor->GetActorLocation()-Before;
            if (Hit.IsValidBlockingHit() && Hit.GetComponent()==Wall)
            {
                TouchFrame=Frame;
                Listener->ClientBodyHitFx_Implementation(ELDObservedBodyHitFx::PlayerWallImpact,Hit.ImpactPoint,FGuid(),0,0);
                Proof=FString::Printf(TEXT("frame=%d\nfps=30\nwall=%s\npoint=%s\nnormal=%s\n"),Frame,*Wall->GetName(),*Hit.ImpactPoint.ToString(),*Hit.ImpactNormal.ToString());
                for (TObjectIterator<UNiagaraComponent> It;It;++It)
                {
                    if (It->GetWorld()==W && It->IsActive() && It->GetAsset() && FVector::Dist(It->GetComponentLocation(),Hit.ImpactPoint)<3.)
                    { Proof+=FString::Printf(TEXT("effect=%s at %s\n"),*It->GetAsset()->GetName(),*It->GetComponentLocation().ToString()); }
                }
            }
        }
        Body->Animate(Delta*30.,1.f/30.f);
        Last=Output/FString::Printf(TEXT("%03d.png"),Frame++);
        FScreenshotRequest::RequestScreenshot(Last,false,false);
    }
};
static FLDWallContactRecording WallContactProbeRecording;
static FAutoConsoleCommandWithWorld StartWallRecording(TEXT("ld.RecordWallContactProof"),TEXT("Record an offscreen player wall contact proof."),
    FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* W)
    {
        if (!W || !W->IsGameWorld() || WallContactProbeRecording.World.IsValid()
            || !FParse::Value(FCommandLine::Get(),TEXT("WallProofOutput="),WallContactProbeRecording.Output)) { return; }
        WallContactProbeRecording.World=W; IFileManager::Get().MakeDirectory(*WallContactProbeRecording.Output,true);
        FWorldDelegates::OnWorldPostActorTick.AddRaw(&WallContactProbeRecording,&FLDWallContactRecording::Tick);
    }));
}
#endif
